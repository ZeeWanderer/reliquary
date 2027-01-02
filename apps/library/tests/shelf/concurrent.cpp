#include "desktopinstance.h"
#include "reader.h"
#include "shelf.h"
#include "../epub_fixture.h"
#include "../mcp/session.h"
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QQmlApplicationEngine>
#include <QQuickAsyncImageProvider>
#include <QQuickTextureFactory>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QTimer>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtConcurrent/QtConcurrentRun>

#include <memory>
#include <utility>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

import library.shelfimages;
import reliquary.jobs;
import reliquary.settings;
import reliquary.sqlite;

class ConcurrentTest final : public QObject {
    Q_OBJECT

    static void launch(QProcess &process, const QStringList &arguments)
    {
        process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process.start(QCoreApplication::arguments().at(2),arguments);
        QVERIFY(process.waitForStarted());
    }

    static void forward(const QStringList &arguments)
    {
        QProcess other;
        launch(other,arguments);
        QTRY_COMPARE_WITH_TIMEOUT(other.state(),QProcess::NotRunning,5000);
        QCOMPARE(other.exitStatus(),QProcess::NormalExit);
        QCOMPARE(other.exitCode(),0);
    }

    static QList<uint> readers()
    {
        auto *bus = QDBusConnection::sessionBus().interface();
        QList<uint> result;
        for (const auto &name : bus->registeredServiceNames().value())
            if (name.startsWith("org.library.Reader."))
                result << bus->servicePid(name).value();
        return result;
    }

private slots:
    void reuse()
    {
        QTemporaryDir tmp;
        const auto root = tmp.filePath("One.library");
        const auto second = tmp.filePath("Two.library");
        Catalog::create(root);
        Catalog::create(second);
        auto *covers = new Covers;
        Shelf shelf(covers);
        QQmlApplicationEngine engine;
        installShelfImages(engine, covers);
        DesktopInstance instance;
        QCOMPARE(instance.prepare()({},{}),DesktopInstance::Start::Primary);
        engine.setInitialProperties({{"shelf",QVariant::fromValue(&shelf)}});
        engine.load(QUrl::fromLocalFile(QCoreApplication::arguments().at(3)));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        instance.attach(window,&shelf);
        shelf.open(QUrl::fromLocalFile(root));
        QTRY_COMPARE(shelf.root(),root);

        // A shelf hidden while a book remains open must reappear as-is.
        window->hide();
        forward({});
        QTRY_VERIFY(window->isVisible());
        QCOMPARE(shelf.root(),root);
        window->showMinimized();
        forward({second});
        QTRY_VERIFY(window->visibility() != QWindow::Minimized);
        QTRY_COMPARE(shelf.root(),second);
    }

    void sameBook()
    {
        QTemporaryDir tmp;
        const auto root = tmp.filePath("Books.library");
        const auto id = Catalog::create(root);
        const auto source = tmp.filePath("Example.epub");
        writeNovel(source);
        Catalog db(root);
        const auto file = db.importFile({source,"Books"});
        const auto path = db.filePath(file);
        const auto alias = tmp.filePath("Alias.epub");
        QVERIFY(QFile::link(path,alias));
        const Object book{{"fileId",file},{"libraryId",id},{"libraryRoot",root},{"path",path}};
        const QStringList args{"--managed-reader",QString::fromUtf8(QJsonDocument(book).toJson(QJsonDocument::Compact))};
        QProcess first, second;
        auto cleanup = qScopeGuard([&] {
            for (auto *p : {&first,&second}) {
                if (p->state() == QProcess::NotRunning) continue;
                p->terminate();
                p->waitForFinished();
            }
        });
        launch(first,args);
        QTRY_VERIFY(readers().contains(first.processId()));
        forward(args);
        forward({"--reader",alias});
        forward({alias}); // Ambiguous positional file resolves to the same reader.
        QCOMPARE(readers().size(),1);
        // The standalone picker already owns a visible window. Its result
        // must come back through the event loop even for a local alias.
        {
            DesktopInstance picker;
            QSignalSpy resolved(&picker,&DesktopInstance::selectionResolved);
            picker.claimSelection(alias);
            QVERIFY(resolved.isEmpty());
            QTRY_COMPARE(resolved.size(),1);
            QVERIFY(resolved.first().first().toString().isEmpty());
            QCOMPARE(readers().size(),1);
        }
        {
            DesktopInstance picker;
            QSignalSpy resolved(&picker,&DesktopInstance::selectionResolved);
            picker.claimSelection(source);
            QTRY_COMPARE(resolved.size(),1);
            QCOMPARE(resolved.first().first().toString(),source);
            QCOMPARE(readers().size(),2);
        }
        // Independent files may have identical contents.
        launch(second,{"--reader",source});
        QTRY_VERIFY(readers().contains(second.processId()));
        QCOMPARE(readers().size(),2);
        first.kill();
        QVERIFY(first.waitForFinished());
        launch(first,args);
        QTRY_VERIFY(readers().contains(first.processId()));
        QCOMPARE(readers().size(),2);
    }

    void cancelLookup()
    {
        // A loopback proxy holds the CONNECT request open. No provider or
        // real library data is needed to check cancellation during I/O.
        QTcpServer proxy;
        QVERIFY(proxy.listen(QHostAddress::LocalHost));
        const auto original = QNetworkProxy::applicationProxy();
        const auto restore = qScopeGuard([&] { QNetworkProxy::setApplicationProxy(original); });
        QNetworkProxy::setApplicationProxy({QNetworkProxy::HttpProxy,"127.0.0.1",proxy.serverPort()});
        BookLookup lookup;
        QSignalSpy results(&lookup,&BookLookup::results);
        lookup.search("openlibrary","The Lantern",0);
        QTRY_VERIFY(proxy.hasPendingConnections());
        auto *socket = proxy.nextPendingConnection();
        QTRY_VERIFY(socket->bytesAvailable());
        lookup.cancel();
        QVERIFY(!lookup.busy());
        QTRY_COMPARE_WITH_TIMEOUT(socket->state(),QAbstractSocket::UnconnectedState,1500);
        QVERIFY(lookup.error().isEmpty());
        QVERIFY(results.isEmpty());
    }

    void busyCovers()
    {
        // Hold all three source reads in real kernel I/O. No disk worker
        // can service a memory hit, respond to cancellation or drain on close.
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto resident = QString(64,'a');
        const auto path = tmp.filePath("resident.png");
        QImage image(400,520,QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QVERIFY(image.save(path));
        QStringList visible, speculative;
        Covers::Sources sources;
        sources.paths.insert(resident,path);
        for (int n=0; n<3; ++n) {
            const auto key = QString(64,QChar('b'+n));
            const auto fifo = tmp.filePath(key);
            QCOMPARE(::mkfifo(QFile::encodeName(fifo),0600),0);
            sources.paths.insert(key,fifo);
            visible.append(key);
        }
        for (int n=0; n<100; ++n) {
            const auto key = QString::number(n).rightJustified(64,'0');
            speculative.append(key);
            sources.paths.insert(key,path);
        }
        auto provider = std::make_unique<Covers>();
        provider->install(sources);
        provider->viewport({},{resident},{100,135});
        Covers::waitForDone();
        QCOMPARE(provider->stats().warmed,1);

        QList<int> writers;
        QList<QQuickImageResponse *> clients;
        const auto release = qScopeGuard([&] {
            for (int fd : writers) ::close(fd);
            Covers::waitForDone();
            qDeleteAll(clients);
        });
        provider->viewport(visible,{},{100,135});
        for (const auto &key : visible) {
            clients.append(provider->requestImageResponse(key+"-100x135",{}));
            const auto fifo = QFile::encodeName(sources.paths.value(key));
            int writer = -1;
            QTRY_VERIFY_WITH_TIMEOUT(writer >= 0 || (writer=::open(fifo,O_WRONLY|O_NONBLOCK)) >= 0,2000);
            writers.append(writer);
        }
        QCOMPARE(provider->stats().active,3);
        provider->viewport(visible,speculative,{100,135});
        clients.append(provider->requestImageResponse(resident+"-100x135",{}));
        QTRY_COMPARE_WITH_TIMEOUT(provider->stats().memory,1,500);
        QVERIFY(provider->stats().queued <= 3 + 64);
        QScopedPointer<QQuickTextureFactory> texture(clients.last()->textureFactory());
        QVERIFY(texture);
        QCOMPARE(texture->textureSize(),QSize(100,130));

        // Reversing direction discards speculative keys immediately.
        provider->viewport(visible,{},{100,135});
        QTRY_COMPARE_WITH_TIMEOUT(provider->stats().queued,3,500);
        QSignalSpy terminal(clients.first(),&QQuickImageResponse::finished);
        clients.first()->cancel();
        provider.reset();
        QTRY_COMPARE_WITH_TIMEOUT(terminal.size(),1,500);
        for (int fd : std::exchange(writers,{})) ::close(fd);
        Covers::waitForDone();
        QCOMPARE(terminal.size(),1);
    }

    void largeShelf()
    {
        // Use one fixture transaction instead of 130 durable imports.
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto root = tmp.filePath("Large.library");
        Catalog::create(root);
        QVERIFY(QDir(root).mkpath("books/aa"));
        namespace sql = reliquary::sqlite;
        sql::Connection db(root+"/catalog.sqlite",sql::Open::ReadWrite);
        auto transaction = db.begin(sql::Begin::Immediate);
        db.query("INSERT INTO section(id,name,name_key) VALUES ('s','Reading','reading')");
        for (int i=0; i<130; ++i) {
            const auto id = QString("aa000000-0000-4000-8000-%1").arg(i,12,10,QChar('0'));
            const auto title = QString("Volume %1").arg(i,3,10,QChar('0'));
            const auto relative = "books/aa/"+id+".pdf";
            QFile file(root+'/'+relative);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("%PDF-1.7"),8);
            db.query("INSERT INTO work(id,section_id,title) VALUES (?,'s',?)",{id,title});
            db.query("INSERT INTO edition(id,work_id) VALUES (?,?)",{id,id});
            db.query("INSERT INTO book_file(id,edition_id,path,original_name,sha256,size) "
                     "VALUES (?,?,?,?,zeroblob(32),8)",{id,id,relative,title+".pdf"});
        }
        transaction.commit();

        Covers covers;
        Shelf shelf(&covers);
        QVariantList initial;
        connect(&shelf,&Shelf::changed,&shelf,[&] {
            if (initial.isEmpty()) initial = shelf.entries();
        });
        shelf.open(QUrl::fromLocalFile(root));
        QTRY_COMPARE(initial.size(),130);
        QVERIFY(initial.first().toMap()["available"].toBool());
        QVERIFY(initial.last().toMap()["pending"].toBool());
        QVERIFY(!initial.last().toMap()["available"].toBool());
        shelf.filter("Reading","Volume 00");
        shelf.filter("Reading","volume 129");
        QVERIFY(shelf.searching());
        shelf.viewport({},{},{100,135},4,32);
        QTRY_VERIFY(shelf.entries().size() == 1 && shelf.entries().first().toMap()["available"].toBool());
        QCOMPARE(shelf.entries().first().toMap()["title"].toString(),"Volume 129");
        QVERIFY(!shelf.searching());

        // The grid drops its selection when a refresh publishes an empty
        // list, even if the next event restores the very same work.
        bool lostMatch = false;
        const auto observe = connect(&shelf,&Shelf::changed,&shelf,[&] {
            lostMatch |= shelf.entries().size() != 1;
        });
        const auto generation = shelf.version();
        db.query("UPDATE library SET generation=generation+1");
        shelf.requestRefresh();
        QTRY_COMPARE(shelf.version(),generation+1);
        disconnect(observe);
        QVERIFY(!lostMatch);
        QCOMPARE(shelf.entries().first().toMap()["title"].toString(),"Volume 129");

        // Change the query while a real catalog read is blocked. Once the
        // second search settles, the delayed refresh must keep it intact.
        const auto baseline = QSqlDatabase::connectionNames().size();
        db.query("BEGIN EXCLUSIVE");
        db.query("UPDATE library SET generation=generation+1");
        shelf.requestRefresh();
        QTRY_VERIFY_WITH_TIMEOUT(QSqlDatabase::connectionNames().size() > baseline,1500);
        shelf.filter("Reading","Volume 00");
        QTRY_COMPARE_WITH_TIMEOUT(shelf.entries().size(),10,1000);
        const auto changedQuery = connect(&shelf,&Shelf::changed,&shelf,[&] {
            lostMatch |= shelf.entries().size() != 10;
        });
        db.query("COMMIT");
        QTRY_COMPARE(shelf.version(),generation+2);
        disconnect(changedQuery);
        QVERIFY(!lostMatch);
        shelf.filter("Reading","nothing");
        shelf.filter("Reading",{});
        QVERIFY(!shelf.searching());
        QCOMPARE(shelf.entries().size(),130);
        QVERIFY(!shelf.entries().last().toMap()["pending"].toBool());
        QVERIFY(shelf.entries().last().toMap()["available"].toBool());
    }

    void closeDuringContention()
    {
        QTemporaryDir tmp;
        const auto root = tmp.filePath("Held.library");
        const auto library = Catalog::create(root);
        const auto source = tmp.filePath("Example.epub");
        writeNovel(source);
        Catalog db(root);
        const auto id = db.importFile({source,"Books"});
        auto reader = std::make_unique<ReaderDocument>();
        reader->open(db.filePath(id),id,root,library);
        QTRY_VERIFY(reader->available());

        reliquary::sqlite::Connection holder(root+"/catalog.sqlite",reliquary::sqlite::Open::ReadWrite);
        holder.query("BEGIN EXCLUSIVE");
        auto provider = std::make_unique<Covers>();
        auto shelf = std::make_unique<Shelf>(provider.get());
        const auto baseline = QSqlDatabase::connectionNames().size();
        shelf->open(QUrl::fromLocalFile(root));
        reader->mark(1,"note","First");
        reader->mark(1,"note","Last");
        reader->settle(1);
        // Both the shelf and the first save are waiting on real storage.
        QTRY_VERIFY_WITH_TIMEOUT(QSqlDatabase::connectionNames().size() >= baseline + 2,1200);
        QVERIFY(shelf->busy());
        QElapsedTimer time;
        time.start();
        shelf.reset();
        provider.reset();
        reader.reset();
        QObject probe;
        bool tick = false;
        QTimer::singleShot(0,&probe,[&tick] { tick = true; });
        QTRY_VERIFY_WITH_TIMEOUT(tick,500);
        QVERIFY(time.elapsed() < 500);
        holder.query("COMMIT");
        bool saved = false;
        reliquary::jobs::fence(&probe,[&saved] { saved = true; });
        QTRY_VERIFY(saved);
        QCOMPARE(db.readerMarks(id).first().toMap()["label"].toString(),"Last");
        QVERIFY(!db.readingPosition(id).locator.isEmpty());
    }

    void renderQueue()
    {
        QTemporaryDir tmp;
        const auto path = tmp.filePath("Passages.epub");
        writeNovel(path,false,24,12);
        ReaderDocument book;
        book.open(path,{},{},{});
        QTRY_VERIFY(book.ready(5,2));
        QVERIFY(book.count() >= 24);
        const auto first = book.image(1);
        book.jump(11);
        book.jump(17);
        book.jump(21);
        QTRY_COMPARE(book.position(),21);
        QTRY_VERIFY(book.ready(19,2));
        QVERIFY(book.image(21) != first);
        book.jump(1);
        QTRY_COMPARE(book.position(),1);
        QCOMPARE(book.image(1),first);
        book.repaginate({390,540},{390,540},23);
        book.repaginate({450,630},{450,630},21);
        QTRY_VERIFY(book.available());
        QVERIFY(book.image(1).size() != first.size());
        book.repaginate({500,694},{500,694},19);
        QTRY_VERIFY(book.available());
        QCOMPARE(book.image(1),first);
        book.jump(17);
        QTRY_COMPARE(book.position(),17);
        QCOMPARE(book.image(17).size(),first.size());
        const auto cursor = book.location();
        const int count = book.count();
        // Moving to a denser monitor changes the raster, never the passage.
        for (const auto density : {1.25,2.0,1.0}) {
            book.repaginate({500,694},{500,694},19,density);
            QTRY_VERIFY(book.available());
            QCOMPARE(book.position(),17);
            QCOMPARE(book.location(),cursor);
            QCOMPARE(book.count(),count);
            const QSize grid = QSize(500,694)*density;
            QCOMPARE(book.image(17).size(),density == 2 ? grid : grid*2);
        }
        QVERIFY(book.error().isEmpty());
    }

    void liveEdits()
    {
        QTemporaryDir tmp;
        const auto root = tmp.filePath("Live.library");
        const auto library = Catalog::create(root);
        const auto source = tmp.filePath("Book.epub");
        writeNovel(source);
        Catalog db(root);
        const auto file = db.importFile({source,"Novels"});
        const auto book = db.books().first();
        auto *covers = new Covers;
        Shelf shelf(covers);
        QSignalSpy problems(&shelf,&Shelf::problem);
        QQmlApplicationEngine engine;
        installShelfImages(engine, covers);
        engine.setInitialProperties({{"shelf",QVariant::fromValue(&shelf)}});
        engine.load(QUrl::fromLocalFile(QCoreApplication::arguments().at(3)));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
        shelf.open(QUrl::fromLocalFile(root));
        QTRY_COMPARE(shelf.selectedSection(),"Novels");
        auto *actions = window->findChild<QObject *>("bookActions");
        auto *title = window->findChild<QObject *>("bookTitle");
        auto *dialog = window->findChild<QObject *>("bookEditor");
        auto *grid = window->findChild<QObject *>("shelfGrid");
        QVERIFY(actions && title && dialog && grid);
        const auto rendered = [&] { return grid->property("model").toList().value(0).toMap(); };
        QTRY_COMPARE(rendered()["title"].toString(),book.title);
        QVERIFY(QMetaObject::invokeMethod(actions,"edit",Q_ARG(QVariant,shelf.entries().first())));
        QTRY_VERIFY(dialog->property("visible").toBool());
        title->setProperty("text","My unfinished draft");
        Session model(root);
        const auto edit = model.preview("update_metadata",{{"library_id",library},{"work_id",book.workId},
            {"expected_revision",book.revision},{"patch",Object{{"author","Edited by MCP"}}}});
        const auto generation = shelf.version();
        auto writer = QtConcurrent::run([=] {
            Catalog reader(root,Catalog::Access::Desktop,library);
            for (int i = 0; i < 12; ++i) {
                reader.saveLocation(file,{"text-v1:"+QString::number(i),"2026-01-01T00:00:00Z"});
                reader.setReaderMark(file,"anchor","note",QString::number(i),false);
            }
        });
        model.call("update_metadata",edit);
        writer.waitForFinished();
        QTRY_COMPARE_WITH_TIMEOUT(rendered()["author"].toString(),"Edited by MCP",2500);
        QCOMPARE(shelf.version(),generation+1);
        QCOMPARE(db.readingPosition(file).locator,"text-v1:11");
        QCOMPARE(db.readerMarks(file).first().toMap()["label"].toString(),"11");
        auto info = model.call("inspect_book",{{"work_ids",Array{book.workId}},{"include_quality",true},{"include_progress",true}});
        const auto details = info["items"][0]["files"][0];
        QVERIFY(details["quality"]["matches_import"].toBool());
        QCOMPARE(details["progress"][0]["locator"].toString(),"text-v1:11");
        // A later revision touching a different field can be merged.
        QCOMPARE(title->property("text").toString(),"My unfinished draft");
        QVERIFY(QMetaObject::invokeMethod(dialog,"save"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(db.books().first().author,"Edited by MCP");
        QCOMPARE(db.books().first().title,"My unfinished draft");
        QVERIFY(QMetaObject::invokeMethod(actions,"edit",Q_ARG(QVariant,shelf.entries().first())));
        QTRY_VERIFY(dialog->property("visible").toBool());
        title->setProperty("text","Second draft");

        const auto section = db.collections().last();
        const auto rename = model.preview("manage_collections",{{"library_id",library},{"section_id",section.id},
            {"expected_revision",section.revision},{"patch",Object{{"name","Renamed"}}}});
        model.call("manage_collections",rename);
        QTRY_COMPARE_WITH_TIMEOUT(shelf.selectedSection(),"Renamed",2500);
        QCOMPARE(rendered()["section"].toString(),"Renamed");
        // An actual collision must preserve the draft and refuse the stale write.
        const auto collision = model.preview("update_metadata",{{"library_id",library},{"work_id",book.workId},
            {"expected_revision",db.books().first().revision},{"patch",Object{{"title","Edited by MCP"}}}});
        model.call("update_metadata",collision);
        QTRY_COMPARE_WITH_TIMEOUT(rendered()["title"].toString(),"Edited by MCP",2500);
        QVERIFY(problems.isEmpty());
        QCOMPARE(title->property("text").toString(),"Second draft");
        QVERIFY(QMetaObject::invokeMethod(dialog,"save"));
        QTRY_COMPARE(problems.size(),1);
        QVERIFY(dialog->property("visible").toBool());
        QCOMPARE(title->property("text").toString(),"Second draft");
        QCOMPARE(db.books().first().title,"Edited by MCP");
    }

    void directManagedFile()
    {
        QTemporaryDir tmp;
        const auto root = tmp.filePath("Reader.library");
        Catalog::create(root);
        Catalog db(root);
        const auto source = tmp.filePath("Book.epub");
        writeNovel(source);
        const auto id = db.importFile({source,"Books"});
        const auto path = db.filePath(id);
        const auto alias = tmp.filePath("From Dolphin.epub");
        QVERIFY(QFile::link(path,alias));
        Covers covers;
        Shelf shelf(&covers);
        shelf.open(QUrl::fromLocalFile(root));
        QTRY_COMPARE(shelf.root(),root);
        const auto version = shelf.version();
        ReaderDocument reader;
        reader.open(alias,{},{},{});
        QTRY_VERIFY_WITH_TIMEOUT(reader.available(),8000);
        reader.mark(1,"note","Direct open");
        reader.settle(1);
        QTRY_VERIFY(!db.readingPosition(id).locator.isEmpty());
        QCOMPARE(db.readerMarks(id).first().toMap()["label"].toString(),"Direct open");
        QCOMPARE(db.generation(),version);
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir settings;
    if (!settings.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME",settings.path().toUtf8());
    QGuiApplication app(argc,argv);
    app.setQuitOnLastWindowClosed(false);
    app.setOrganizationName("library");
    app.setApplicationName("library");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
    reliquary::jobs::DrainOnExit drain;
    Covers::DrainOnExit drainCovers;
    reliquary::startSettings();
    ConcurrentTest test;
    return QTest::qExec(&test,QStringList{"concurrent-test"});
}

#include "concurrent.moc"
