#include "shelf.h"
#include "../epub_fixture.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QQuickAsyncImageProvider>
#include <QSettings>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimer>
#include <QElapsedTimer>
#include <QTemporaryDir>

import library.covers;

// Run on a private session bus. No real desktop handler sees the fixture.
class Portal final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.OpenURI")
public:
    int count = 0;
    bool ask = false;
    QByteArray contents;
    QString request;
    bool fast = false;
public slots:
    QDBusObjectPath OpenFile(const QString &, const QDBusUnixFileDescriptor &fd,
                             const QVariantMap &options)
    {
        ++count;
        ask = options.value("ask").toBool();
        QFile f;
        if (f.open(fd.fileDescriptor(),QIODevice::ReadOnly)) contents = f.readAll();
        request = "/org/freedesktop/portal/desktop/request/test/r" + QString::number(count);
        if (fast) {
            auto sender = message().service().mid(1).replace('.','_');
            request = "/org/freedesktop/portal/desktop/request/"+sender+"/"+options.value("handle_token").toString();
            const auto bus = connection();
            const auto reply = message().createReply(QVariant::fromValue(QDBusObjectPath(request)));
            setDelayedReply(true);
            auto signal = QDBusMessage::createSignal(request,"org.freedesktop.portal.Request","Response");
            signal << 0u << QVariantMap{};
            bus.send(signal);
            QTimer::singleShot(240,this,[bus,reply] { bus.send(reply); });
        }
        return QDBusObjectPath(request);
    }
};

class ChooserTest final : public QObject {
    Q_OBJECT
private slots:
    void busyBackgroundRefresh()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
        const auto root = temp.filePath("refresh.library");
        Catalog::create(root);
        const auto path = temp.filePath("book.epub");
        writeNovel(path);
        const auto id = Catalog(root).importFile({path,"Books"});
        Covers covers;
        Shelf shelf(&covers);
        QSignalSpy problems(&shelf,&Shelf::problem);
        QSignalSpy refreshed(&shelf,&Shelf::refreshed);
        QSignalSpy requests(&shelf,&Shelf::readerRequested);
        shelf.open(QUrl::fromLocalFile(root));
        QTRY_COMPARE(shelf.root(),root);
        const auto generation = shelf.version();
        const auto entries = shelf.entries();
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE","refresh-writer");
            db.setDatabaseName(root+"/catalog.sqlite");
            QVERIFY(db.open());
            QSqlQuery writer(db);
            QVERIFY(writer.exec("BEGIN EXCLUSIVE"));
            QVERIFY(writer.exec("UPDATE library SET generation=generation+1"));
            shelf.requestRefresh();
            // Outlast the debounce and SQLite's three-second busy timeout.
            QTest::qWait(3650);
            QVERIFY(problems.isEmpty());
            QVERIFY(refreshed.isEmpty());
            QVERIFY(!shelf.busy());
            QCOMPARE(shelf.version(),generation);
            QCOMPARE(shelf.entries(),entries);

            // An explicit launch must still report failure and must never
            // be replayed by the automatic retry after the lock clears.
            shelf.launch(id);
            QTRY_COMPARE_WITH_TIMEOUT(problems.count(),1,8000);
            QCOMPARE(problems.first().first().toString(),"The library is busy. Try again in a moment.");
            QVERIFY(writer.exec("COMMIT"));
            QTRY_COMPARE(shelf.version(),generation+1);
            QCOMPARE(refreshed.count(),1);
            QCOMPARE(problems.count(),1);
            QVERIFY(requests.isEmpty());

            // Other background errors must remain visible.
            QVERIFY(writer.exec("PRAGMA user_version=999"));
            shelf.requestRefresh();
            QTRY_COMPARE(problems.count(),2);
            QVERIFY(problems.last().first().toString().contains("unsupported library format"));
            QCOMPARE(shelf.version(),generation+1);
        }
        QSqlDatabase::removeDatabase("refresh-writer");
    }

    void busyCatalog()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
        const auto root = temp.filePath("locked.library");
        Catalog::create(root);
        const auto path = temp.filePath("book.epub");
        writeNovel(path);
        const auto id = Catalog(root).importFile({path,"Books"});
        Portal portal;
        auto server = QDBusConnection::connectToBus(QDBusConnection::SessionBus,"lockedPortal");
        QVERIFY(server.registerService("org.freedesktop.portal.Desktop"));
        QVERIFY(server.registerObject("/org/freedesktop/portal/desktop",&portal,QDBusConnection::ExportAllSlots));
        Covers covers;
        Shelf shelf(&covers);
        shelf.open(QUrl::fromLocalFile(root));
        QTRY_VERIFY(!shelf.busy());
        QSignalSpy requests(&shelf,&Shelf::readerRequested);
        QSignalSpy problems(&shelf,&Shelf::problem);
        {
            auto db = QSqlDatabase::addDatabase("QSQLITE","busy");
            db.setDatabaseName(root+"/catalog.sqlite");
            QVERIFY(db.open());
            QSqlQuery lock(db);
            QVERIFY(lock.exec("BEGIN EXCLUSIVE"));
            QElapsedTimer time;
            time.start();
            QTimer::singleShot(320,&shelf,[&] { QVERIFY(lock.exec("ROLLBACK")); });
            shelf.openIn(id);
            shelf.launch(id);
            QVERIFY2(time.elapsed() < 150,qPrintable(QString("Launch blocked for %1 ms").arg(time.elapsed())));
            QTRY_COMPARE(portal.count,1);
            QVERIFY(portal.ask);
            QTRY_COMPARE(requests.size(),1);
            QVERIFY(problems.isEmpty());
        }
        QSqlDatabase::removeDatabase("busy");
        QVERIFY(server.unregisterService("org.freedesktop.portal.Desktop"));
    }
    void chooser()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
        Portal portal;
        auto server = QDBusConnection::connectToBus(QDBusConnection::SessionBus,"mockPortal");
        QVERIFY(server.registerService("org.freedesktop.portal.Desktop"));
        QVERIFY(server.registerObject("/org/freedesktop/portal/desktop",&portal,QDBusConnection::ExportAllSlots));
        const auto root = temp.filePath("test.library");
        Catalog::create(root);
        Covers covers;
        Shelf shelf(&covers);
        shelf.open(QUrl::fromLocalFile(root));
        QTRY_VERIFY(!shelf.busy());
        QSignalSpy problems(&shelf,&Shelf::problem);
        QSignalSpy requests(&shelf,&Shelf::readerRequested);
        for (const QString &ext : {"pdf","cbz","epub"}) {
            const auto path = temp.filePath("Book." + ext);
            QFile input(path);
            if (ext == "epub") writeNovel(path);
            else {
                QVERIFY(input.open(QIODevice::WriteOnly));
                input.write(ext.toUtf8());
                input.close();
            }
            QVERIFY(input.open(QIODevice::ReadOnly));
            const auto data = input.readAll();
            shelf.add({QUrl::fromLocalFile(path)},"Books");
            QTRY_VERIFY(!shelf.busy());
            const auto entry = [&] { return shelf.entries().first().toMap(); };
            const auto id = entry()["fileId"].toString();
            shelf.launch(id);
            QTRY_COMPARE(requests.size(),1);
            QCOMPARE(requests.takeFirst().first().toString(),id);
            for (const uint status : {1u,0u}) {
                QVERIFY(entry()["isNew"].toBool());
                const int previous = portal.count;
                portal.fast = ext == "epub" && status == 0;
                shelf.openIn(id);
                QTRY_COMPARE(portal.count,previous+1);
                QVERIFY(portal.ask);
                QCOMPARE(portal.contents,data);
                QVERIFY(requests.isEmpty());
                if (portal.fast) {
                    QTRY_VERIFY(!entry()["isNew"].toBool());
                    QTest::qWait(280);
                    continue;
                }
                QTest::qWait(50);
                auto reply = QDBusMessage::createSignal(portal.request,"org.freedesktop.portal.Request","Response");
                reply << status << QVariantMap{};
                QVERIFY(server.send(reply));
                if (status == 0) QTRY_VERIFY(!entry()["isNew"].toBool());
                else QTest::qWait(50);
            }
        }
        QVERIFY(problems.isEmpty());
    }
};

QTEST_GUILESS_MAIN(ChooserTest)
#include "chooser.moc"
