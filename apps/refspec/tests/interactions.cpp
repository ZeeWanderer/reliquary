#include "browser.h"
#include "pagereader.h"
#include "testhome.h"
#ifdef Q_OS_MACOS
#include "windowcontrols_macos.h"
#endif
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "repositories.h"
#include "workspace.h"
#include <algorithm>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QDropEvent>
#include <QJSValue>
#include <QImage>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QStyleHints>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QSemaphore>
#include <QTimer>

import reliquary.jobs;
import reliquary.settings;

#define check(condition) do { if (!(condition)) qFatal("Failed line %d: %s",__LINE__,#condition); } while (false)

static QByteArray git(QStringList args, bool fail=false)
{
    QProcess p;
    p.start("git",args);
    p.closeWriteChannel();
    check(p.waitForFinished(10000));
    if ((p.exitCode()!=0)!=fail) qFatal("%s: %s",qPrintable(args.first()),p.readAllStandardError().constData());
    return p.readAllStandardOutput();
}

static void save(const QString &path,const QByteArray &data)
{
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(data)==data.size());
}

static QQuickItem *visibleChild(QQuickItem *parent,const QString &name)
{
    if (!parent->isVisible()) return nullptr;
    if (parent->objectName()==name) return parent;
    for (auto *item : parent->childItems())
        if (auto *match=visibleChild(item,name)) return match;
    return nullptr;
}

int main(int argc,char **argv)
{
    QTemporaryDir sandbox;
    const auto home=testHome(sandbox);
    const bool folders=argc>2 && QByteArrayView(argv[2])=="folders";
    if (!folders || !qEnvironmentVariableIsSet("REFSPEC_TEST_VIRTUAL"))
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QGuiApplication app(argc,argv);
    app.setOrganizationName("refspec-test");
    Browser::configureUi();
#ifdef Q_OS_MACOS
    if (app.arguments().value(2)=="external") {
        // Create a composed APFS name without going through QFile::encodeName.
        check(::mkdir("Café",0700)==0 && QDir::setCurrent("Café"));
    }
#endif
    check(QDir().mkdir("Session Files") && QDir::setCurrent("Session Files"));
    const auto root=QDir::currentPath();
    git({"init","-q","-b","master"});
    git({"config","user.name","Test"});
    git({"config","user.email","test@example.invalid"});
    save("score.txt","first\n");
    git({"add","score.txt"}); git({"commit","-qm","First"});
    const bool reads=app.arguments().value(2)=="reads";
    if (app.arguments().value(2)=="cabinet" || app.arguments().value(2)=="external" || reads) {
        check(QDir().mkpath("engine/audio"));
        save("engine/audio/mix.cpp","first\n");
        git({"add","engine/audio/mix.cpp"}); git({"commit","-qm","Nested file"});
    }
    if (app.arguments().value(2)=="external") {
        git({"init","-q","--bare","-b","master","../origin"});
        git({"remote","add","origin",QFileInfo("../origin").absoluteFilePath()});
        git({"push","-qu","origin","master"});
        git({"clone","-q","../origin","../peer"});
    }
    if (reads) {
        git({"worktree","add","-q","--detach","../linked"});
        git({"branch","upstream"});
        git({"branch","--set-upstream-to=upstream","master"});
        save(".gitmodules","[submodule \"one\"]\n path = one\n");
    }
    reliquary::jobs::DrainOnExit drain;
    const bool pressure=app.arguments().value(2)=="responsiveness";
    const auto startup=std::make_shared<QSemaphore>();
    if (pressure) {
        QSettings().setValue("session/tabs",QStringList{home.filePath("Slow")});
        namespace jobs=reliquary::jobs;
        check(jobs::submit(&app,"test.startup",jobs::Lane::Settings,jobs::Priority::Control,
                           [startup](std::stop_token) -> jobs::Delivery {
            check(startup->tryAcquire(1,30000));
            return {};
        }));
        reliquary::startSettings();
    }
    Browser browser;
    browser.remember(true);
    auto &work=*qobject_cast<Workspace *>(browser.workspace());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"browser",QVariant::fromValue(&browser)},{"rememberWindow",pressure}});
    engine.load(QUrl::fromLocalFile(app.arguments().at(1)));
    auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    check(window && QTest::qWaitForWindowExposed(window));
    window->resize(1400,850);
    const auto wait=[&](bool failure=false) {
        check(QTest::qWaitFor([&]{return !work.busy() && !work.writing() && !browser.busy();},15000));
        if (!browser.error().isEmpty()) qFatal("Browser: %s",qPrintable(browser.error()));
        if (failure==work.error().isEmpty()) qFatal("Unexpected operation state: %s · %s",qPrintable(work.error()),qPrintable(work.log().value(0)));
    };
    const auto shot=[&](const QString &name) {
        if (!qEnvironmentVariableIsSet("REFSPEC_SHOTS")) return;
        QTest::qWait(280);
        check(window->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/"+name+".png"));
    };
    const bool counts=app.arguments().value(2)=="counts";
    const auto countTrace=home.filePath("count-commands");
    if (counts || reads) qputenv("GIT_TRACE2_EVENT",countTrace.toUtf8());
    // Simulate first activation as the checkout becomes visible. Waiting for
    // all startup reads can cross the normal refocus interval on a slow disk.
    if (counts) QObject::connect(&browser,&Browser::projectChanged,&work,[&] {
        check(work.root()==root && work.tallyVisible() && work.changeCount()<0);
        work.checkUpdates();
    },Qt::SingleShotConnection);
    if (pressure) {
        // Hold the first checkout inside the filesystem read of sequencer/todo.
        // Unlike a stopped Git process this read cannot observe its stop token.
        const auto slow=home.filePath("Slow");
        git({"init","-q","-b","master",slow});
        check(QDir(slow).mkpath(".git/sequencer"));
        const auto fifo=QFile::encodeName(slow+"/.git/sequencer/todo");
        check(::mkfifo(fifo.constData(),0600)==0);
        browser.open(slow);
        int writer=-1;
        check(QTest::qWaitFor([&] {
            writer=::open(fifo.constData(),O_WRONLY|O_NONBLOCK|O_CLOEXEC);
            return writer>=0;
        }));
        check(browser.busy());
        browser.open(root);
        wait();
        check(work.root()==root && browser.tabs()==QStringList{root});
        ::close(writer);
        check(QFile::remove(slow+"/.git/sequencer/todo"));
        // Closing an inactive saved tab before the snapshot arrives must
        // keep it closed without disturbing the active checkout or draft.
        check(browser.openProjects({root,slow}));
        check(browser.tabs().size()==2);
        browser.closeTab(1);
        check(browser.tabs()==QStringList{root});
    } else if (!folders) { browser.open(root); wait(); }
    if (pressure) {
        check(!reliquary::settingsLoaded() && work.root()==root);
        work.setDraft("typed during startup");
        check(work.needsSave());
        startup->release();
        check(QTest::qWaitFor([&]{return reliquary::settingsLoaded();}));
        check(work.root()==root && browser.tabs()==QStringList{root});
        check(work.draft()=="typed during startup");
        work.setDraft({});
        check(QTest::qWaitFor([&]{return !work.needsSave();}));
    }
    if (app.arguments().value(2)=="previews") {
        const auto item=[&](const QString &name) {
            auto *found=visibleChild(window->contentItem(),name);
            if (!found) qFatal("Missing %s",qPrintable(name));
            return found;
        };
        const auto press=[&](const QString &name) {
            QTest::qWait(45);
            auto *key=item(name);
            check(key->isEnabled());
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,key->mapToScene(key->boundingRect().center()).toPoint());
            wait();
        };
        const auto index=[&](const QString &path) {
            const auto files=work.files();
            for (int i=0;i<files.size();++i)
                if (files.at(i).toMap()["path"]==path) return i;
            qFatal("Missing %s",qPrintable(path));
        };
        const auto ready=[&] {
            check(work.error().isEmpty() && item("operationState")->property("text")=="READY");
        };
        const auto paged=[&] {
            ready();
            check(work.lines().isEmpty() && work.split().isEmpty() && work.patchTarget().isEmpty());
            check(work.previewLimit().isEmpty() && work.media()["type"]=="paged");
            check(QTest::qWaitFor([&]{return !item("pagedReview")->property("loading").toBool();}));
            check(item("pagedReview")->property("problem").toString().isEmpty());
            return item("pagedText")->property("text").toString();
        };
        window->resize(1600,850);
        const auto first=QByteArray(4095,'a')+"€"+QByteArray(4093,'b')+"\r\n🎵é\r\n";
        save("a-large",first+QByteArray(1024*1024,'c')+"last byte");
        save("b-text","ordinary\n");
        save("c-lines",QByteArray("line\n").repeated(8001));
        const auto record=QByteArray("{\"body\":\"")+QByteArray(24156,'x')+"\"}";
        save("d-long.jsonl",record+"\n");
        save("e-image",QByteArray("a\0b",3));
        press("changesPage");
        check(work.file()==index("a-large"));
        check(paged().startsWith(QString::fromUtf8(first).replace("\r\n","\n")));
        // Guard bytes move split UTF-8 and CRLF into the preceding block.
        auto *reader=item("pagedReview")->findChild<PageReader *>();
        check(reader && reader->byteOffset(0,4096)==4098 && reader->byteOffset(1,4094)==4095);
        check(reader->byteOffset(2,2)==4 && reader->byteOffset(2,3)==6 && reader->byteOffset(2,4)==8);
        const auto endOfFile=[&] {
            item("pagedText")->forceActiveFocus();
            QTest::keyClick(window,Qt::Key_End);
        };
        const auto goLine=[&](int n) {
            press("diff-line");
            auto *field=item("diffLine");
            field->forceActiveFocus();
            field->setProperty("text",QString::number(n));
            QTest::keyClick(window,Qt::Key_Return);
        };
        check(!visibleChild(window->contentItem(),"byteOffset"));
        // A short prefix must not make it possible to strand a multi-page
        // record in a viewport with no vertical travel.
        check(!item("diff-wrap")->isEnabled() && item("diff-marks")->isEnabled() && item("diff-syntax")->isEnabled());
        goLine(2);
        check(paged().contains("🎵é"));
        check(item("pagedReview")->property("center").toInt()==8192);
        endOfFile();
        check(paged().endsWith("last byte"));
        auto atEnd=[&] {
            auto *viewport=item("pageViewport");
            const auto visibleEnd=viewport->property("contentY").toReal()+viewport->height();
            check(qAbs(visibleEnd-viewport->property("contentHeight").toReal())<1);
            check(item("pagedReview")->property("at")==item("pagedReview")->property("bytes"));
        };
        atEnd();
        check(item("diff-external")->isEnabled() && item("diff-external")->property("hint")=="Open in editor");
        check(item("changePosition")->property("fullText")=="File 1/5");
        check(item("hunkPosition")->property("fullText")=="Untracked");
        shot("large");
        press("path-1");
        ready();
        check(work.file()==index("b-text") && work.lines().size()==1 && work.previewLimit().isEmpty());
        check(!visibleChild(window->contentItem(),"openOriginal"));
        press("path-0"); check(!paged().contains("last byte"));
        press("path-2"); ready();
        check(work.lines().size()==8001 && work.lines().last().toMap()["right"]=="8001");
        press("path-3"); ready();
        check(work.lines().size()==1 && work.lines().first().toMap()["line"]==QString::fromUtf8(record));
        shot("record");
        check(item("diff-external")->isEnabled());
        press("path-4"); ready();
        check(item("diffSummary")->property("text")=="+3 B");
        shot("binary");
        work.choose(index("a-large"));
        work.choose(index("b-text")); wait();
        ready();
        check(work.lines().size()==1 && work.file()==index("b-text"));
        press("applyFile");
        check(git({"show",":b-text"})=="ordinary\n");
        check(item("applyFile")->property("text")=="Unstage file");
        press("operation-copyPath");
        check(app.clipboard()->text()=="b-text");
        shot("added");
        press("applyFile");
        check(git({"diff","--cached","--name-only"}).isEmpty());
        // A genuine file/index race is an error. A newer successful preview
        // clears just that diagnostic, including when an older read loses.
        work.setReviewHeld(true);
        save("c-lines","changed since scan\n");
        work.choose(index("c-lines")); wait(true);
        check(item("operationState")->property("text")=="ERROR" && work.lines().isEmpty());
        work.choose(index("b-text")); wait();
        ready();
        work.setReviewHeld(false);
        // Even a read that succeeds must leave a failed write visible.
        work.run("unstage",{{"file",index("b-text")}}); wait(true);
        check(!work.incidents().isEmpty());
        work.choose(index("b-text")); wait(true);
        check(item("operationState")->property("text")=="ERROR" && !work.incidents().isEmpty());
        work.clearNotice();
        ready();
        // A different client can replace the index before events are drained.
        // The requested path must survive both reordering and a stale index.
        save("aa-first","new file\n");
        git({"add","aa-first"});
        work.choose(index("c-lines")); wait();
        check(work.file()==index("c-lines") && work.lines().size()==1);
        check(work.files().size()==6 && work.error().isEmpty());

        // Exercise the Git object path and a generated patch which cannot
        // be materialized as a single row. Require the end of both.
        git({"add","a-large"});
        work.refresh(); wait();
        work.choose(index("a-large")); wait();
        check(paged().startsWith(QString::fromUtf8(first).replace("\r\n","\n")));
        endOfFile();
        check(paged().endsWith("last byte"));
        atEnd();
        save("score.txt",QByteArray(4*1024*1024+1,'t')+"spooled end\n");
        work.refresh(); wait();
        work.choose(index("score.txt")); wait();
        check(paged().startsWith("@@ "));
        check(item("diff-firstChange")->isEnabled() && !item("applyHunk")->isEnabled());
        press("diff-firstChange");
        check(paged().contains("+tttt"));
        shot("streamed");
        endOfFile();
        check(paged().endsWith("spooled end\n"));
        atEnd();
        // A very large modified file exposes its two sources, with no
        // hunk target. The old index blob must still be accessible.
        QFile modified("score.txt");
        check(modified.open(QIODevice::WriteOnly));
        check(modified.write(QByteArray(12288,'v'))==12288);
        check(modified.seek(33*1024*1024) && modified.write("large end")==9);
        modified.close();
        work.refresh(); wait();
        check(paged().startsWith("vvv"));
        auto *viewport=item("pageViewport");
        viewport->setProperty("contentY",viewport->property("contentHeight").toReal()-viewport->height());
        check(QTest::qWaitFor([&]{return item("pagedReview")->property("center").toReal()>0;}));
        const auto sideWidth=item("pageSide")->width();
        press("pageSide");
        check(paged()=="first\n");
        check(item("pageSide")->width()==sideWidth);
        press("pageSide");
        check(paged().startsWith("vvv"));
        // A missing line on the other side leaves the current view intact.
        auto *review=item("pagedReview");
        check(QMetaObject::invokeMethod(review,"gotoLine",Q_ARG(QVariant,2),Q_ARG(QVariant,true)));
        check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"diffLine")!=nullptr;}));
        check(review->property("side").toInt()==1 && paged().startsWith("vvv"));
        QTest::keyClick(window,Qt::Key_Escape);

        // An untracked sparse file must not be scanned, indexed or staged.
        constexpr qint64 end=qint64(1)<<40;
        QFile sparse("sparse");
        check(sparse.open(QIODevice::WriteOnly));
        check(sparse.write(QByteArray(12288,'z'))==12288);
        check(sparse.seek(end/2) && sparse.write(QByteArray(4096,'m'))==4096);
        check(sparse.seek(end-4096) && sparse.write(QByteArray(4096,'t'))==4096);
        sparse.close();
        work.refresh(); wait();
        work.choose(index("sparse")); wait();
        check(paged().startsWith("zzz") && item("pagedReview")->property("bytes").toLongLong()==end);
        auto *mapping=item("pageRail")->property("mapping").value<QObject *>();
        check(mapping && QMetaObject::invokeMethod(mapping,"seek",Q_ARG(QVariant,0.5)));
        check(paged().contains(QString(4096,'m')));
        endOfFile();
        check(paged().endsWith(QString(4096,'t')));
        atEnd();
        check(item("pagedReview")->property("at").toLongLong()==end);
        // The last record straddles the initial read. Its end must already be
        // present when first shown, and independent of the next window.
        const auto header=QByteArray("{\"title\":\"")+QByteArray(4301,'a')+"\"}\n";
        const auto wide=QByteArray("{\"text\":\"")+QByteArray("The meter shows the highest level across all channels. ").repeated(1255)+"end of record\"}\n";
        save("window.jsonl",header+wide+QByteArray("{\"body\":\"test\"}\n").repeated(80000));
        work.refresh(); wait();
        work.choose(index("window.jsonl")); wait();
        check(paged()==QString::fromUtf8(header+wide));
        goLine(2);
        check(paged().contains(QString::fromUtf8(wide)));
        goLine(70000);
        check(paged().startsWith("{\"body\":") && paged().endsWith("}\n"));
        // The first line starts partway through a block. Scrolling to it
        // pulls in earlier lines without moving the one at the top.
        review=item("pagedReview");
        const auto center=review->property("center").toLongLong();
        item("pageViewport")->setProperty("contentY",0);
        const auto pinned=review->property("at").toLongLong();
        check(pinned>0 && pinned%4096!=0);
        check(QTest::qWaitFor([&]{return review->property("center").toLongLong()<center && !review->property("loading").toBool();}));
        check(review->property("at").toLongLong()==pinned);
        press("diff-marks"); check(!paged().isEmpty());
        press("diff-syntax"); check(!paged().isEmpty());
        press("diff-wrap"); check(!paged().isEmpty());
        press("diff-wrap"); press("diff-syntax"); press("diff-marks");
        // An edit near the end of a very long record remains an ordinary
        // selectable delta, with syntax on the following record as well.
        const auto path=QStringLiteral("records.jsonl");
        const auto context=QByteArray("{\"title\":\"Mixer\"}\n");
        const auto original=context+wide+context;
        save(path,original); git({"add",path}); git({"commit","-qm","Records"});
        auto changed=original;
        changed.replace("end of record","end of change");
        save(path,changed);
        work.refresh(); wait();
        work.choose(index(path)); wait();
        check(work.media().isEmpty() && !work.patchTarget().isEmpty() && work.lines().size()==5);
        const auto addition=work.lines().at(3).toMap();
        check(addition["line"].toString().size()>65536 && addition["start"].toInt()>65000);
        check(addition["rich"].toString().contains("change") && work.lines().last().toMap()["rich"].toString().contains("<font"));
        check(item("diff-split")->isEnabled() && item("applyHunk")->isEnabled());
        QTest::mouseMove(window,QPoint(600,64));
        shot("long-change");
        press("showLine-3");
        check(item("diffText-3")->property("length").toInt()==addition["line"].toString().size());
        press("showLine-3");
        check(item("diffText-3")->property("length").toInt()<=512);
        press("diff-split");
        check(item("showLine-3"));
        press("diffCell-2"); press("diffCell-3");
        press("applyHunk");
        check(git({"show",":records.jsonl"})==changed);
        // Syntax for a small hunk in a large document does not depend
        // on loading both entire versions into the lexer cache.
        const auto many=context.repeated(64000);
        save(path,many+context);
        git({"add",path});
        save(path,many+"{\"title\":\"Recorder\"}\n");
        work.refresh(); wait();
        work.choose(index(path)); wait();
        check(work.media().isEmpty() && !work.patchTarget().isEmpty());
        check(work.lines().last().toMap()["rich"].toString().contains("<font"));
        // A row-dense patch can also be paged from memory. Ctrl+G takes
        // a source line on the selected side, excluding Git's preamble.
        save(path,context.repeated(11000));
        git({"add",path});
        save(path,QByteArray("{\"title\":\"Monitor\"}\n").repeated(10000)+
                  "{\"title\":\"Last take\"}\n");
        work.refresh(); wait();
        work.choose(index(path)); wait();
        check(paged().startsWith("@@ ") && !item("applyHunk")->isEnabled());
        goLine(10001);
        check(paged().endsWith("+{\"title\":\"Last take\"}\n"));
        return 0;
    }
    if (pressure) {
        // Gate the same lane as the real session writer. A watchdog turns a
        // synchronous wait into a deterministic failure, even on fast SSDs.
        namespace jobs=reliquary::jobs;
        struct Gate { QSemaphore entered,release; };
        const auto gate=std::make_shared<Gate>();
        check(jobs::submit(&app,"test.settings",jobs::Lane::Settings,jobs::Priority::Control,
                           [gate](std::stop_token) -> jobs::Delivery {
            gate->entered.release();
            check(gate->release.tryAcquire(1,10000));
            return {};
        }));
        check(QTest::qWaitFor([&]{return gate->entered.available()>0;}));
        check(!work.needsSave());
        work.setDraft("first");
        check(work.needsSave());
        window->close();
        check(window->isVisible() && window->property("closingSoon").toBool());
        bool posted=false;
        QTimer::singleShot(0,&app,[&]{work.setDraft("latest"); posted=true;});
        check(QTest::qWaitFor([&]{return posted && !window->property("closingSoon").toBool();}));
        work.show("changes"); wait();
        check(work.section()=="changes" && work.draft()=="latest");
        work.show("dashboard"); wait();
        QSignalSpy saved(&work,&Workspace::settingsSaved);
        check(work.saveSettings(root,work.preferenceSnapshot(root),{{"tabWidth",7}},{}));
        window->close();
        QTest::qWait(100);
        check(window->isVisible() && saved.isEmpty() && window->property("closingSoon").toBool());
        gate->release.release();
        check(QTest::qWaitFor([&]{return !window->isVisible() && saved.count()==1;}));
        check(work.prefs()["tabWidth"]==7 && !work.needsSave());
        window->show();
        check(QTest::qWaitForWindowExposed(window));
        check(jobs::submit(&app,"test.unrelated",jobs::Lane::Settings,jobs::Priority::Control,
            [gate](std::stop_token) -> jobs::Delivery {
                gate->entered.release();
                check(gate->release.tryAcquire(1,10000));
                return {};
            },{.resource="settings"}));
        check(QTest::qWaitFor([&]{return gate->entered.available()==2;}));
        reliquary::Settings{}.setValue("layout/local",0.24);
        window->close();
        check(!window->isVisible() && !window->property("closingSoon").toBool());
        gate->release.release();
        QSettings persisted;
        bool found=false;
        for (const auto &key:persisted.allKeys())
            if (key.endsWith("/message") && persisted.value(key)=="latest") found=true;
        check(found);
        return 0;
    }
    if (reads) {
        const auto trace=[&] {
            QFile file(countTrace);
            check(file.open(QIODevice::ReadOnly));
            return file.readAll();
        };
        const auto until=[&](auto condition) {
            check(QTest::qWaitFor([&]{return !browser.busy() && !work.busy() && condition();},10000));
            wait();
        };
        const auto reported=[&](int n) {
            return browser.sections().value("submodules").toMap().value("count",-1).toInt()==n;
        };
        until([&]{return work.changeCount()==1 && reported(1);});
        const auto cold=trace();
        check(cold.count("\"--no-includes\"")==1);
        Repositories saved;
        saved.opened(root,true);
        saved.refresh(root);
        until([&]{return !saved.scanning();});
        check(saved.message().contains("master") && saved.message().contains("↑0  ↓0"));
        const auto summary=trace().sliced(cold.size());
        check(!summary.contains("show-ref") && !summary.contains("--sort=refname") &&
              !summary.contains("--show-stash") && !summary.contains("ls-files"));
        browser.open("../linked"); wait();
        until([&]{return work.changeCount()==0 && reported(0);});
        const auto first=trace();
        // A hidden tab retains names only. Files can change without touching the index.
        save("engine/audio/mix.cpp","different\n");
        browser.activate(0);
        until([&]{return work.changeCount()==2 && reported(1);});
        const auto warm=trace().sliced(first.size());
        check(!warm.contains("ls-files") && !warm.contains("--no-includes") && warm.contains("--show-stash"));
        save("engine/audio/mix.cpp","first\n");
        until([&]{return work.changeCount()==1;}); // A fresh native subscription saw the nested save.

        browser.activate(1);
        until([&]{return work.root()!=root && work.changeCount()==0;});
        check(QDir().mkpath("new/clean"));
        save("new/clean/file","initial");
        git({"add","new/clean/file"});
        git({"commit","-qm","New subtree"});
        save(".gitmodules","[submodule \"one\"]\n path = one\n[submodule \"two\"]\n path = two\n");
        const auto second=trace().size();
        browser.activate(0);
        until([&]{return work.root()==root && reported(2) && trace().sliced(second).contains("--show-stash");});
#ifdef Q_OS_LINUX
        check(trace().sliced(second).count("\"ls-files\",\"--cached\"")==1);
#endif
        save("new/clean/file","modified");
        until([&]{return work.changeCount()==2;});
        const auto refreshed=trace().size();
        browser.refresh();
        until([&]{return reported(2) && trace().sliced(refreshed).contains("--no-includes");});
        git({"rm","--cached","-q","new/clean/file"});
        work.show("changes"); wait();
        check(work.files().size()==3 && work.changeCount()==2);
        work.show("dashboard"); wait();
        git({"add","new/clean/file"});
        const auto a=git({"stash","create","first"}).trimmed();
        const auto b=git({"stash","create","second"}).trimmed();
        check(!a.isEmpty() && !b.isEmpty() && a!=b);
        QByteArray commands;
        for (int i=0;i<501;++i)
            commands+="start\nupdate refs/stash "+(i%2 ? a : b)+"\ncommit\n";
        QProcess updates;
        updates.start("git",{"-c","core.fsync=none","update-ref","--stdin","--create-reflog","-m","Fixture"});
        updates.write(commands);
        updates.closeWriteChannel();
        check(updates.waitForFinished(30000) && !updates.exitCode());
        until([&]{return work.stashCount()==501;});
        work.show("stashes"); wait();
        check(work.stashes().size()==500 && work.stashCount()==501);
        check(visibleChild(window->contentItem(),"stashesTally")->property("text")=="501");
        check(visibleChild(window->contentItem(),"workPageCount")->property("text")=="500 of 501");
        work.show("dashboard"); wait();
        // A bare repository and paths with ambiguous line boundaries require
        // separate identity reads. Both must still open correctly.
        const auto unusual=home.filePath("name\nwith newline");
        git({"init","-q","-b","master",unusual});
        browser.open(unusual); wait();
        check(work.root()==unusual && !work.bare());
        git({"init","-q","--bare","../empty.git"});
        browser.open("../empty.git"); wait();
        check(work.bare() && work.root()==home.filePath("empty.git"));
        return 0;
    }
    if (counts) {
        const auto trace=[&] {
            QFile file(countTrace);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        const auto reading=[&](const QString &group,const QString &expected) {
            auto *number=visibleChild(window->contentItem(),"count-"+group);
            return number && number->property("text")==expected;
        };
        const auto totals=[&](const QString &trees,const QString &modules) {
            check(QTest::qWaitFor([&]{return reading("worktrees",trees) && reading("submodules",modules);},8000));
            for (auto group:{"worktrees","submodules"})
                check(!browser.sections().value(group).toMap().contains("rows"));
        };
        totals("1","0");
        check(QTest::qWaitFor([&]{return work.changeCount()==0;}));
        check(trace().count("\"--sort=refname\"")==1 && !trace().contains("\".gitmodules\""));
        shot("collapsed-empty");
        const auto *history=browser.history();
        QSignalSpy rebuilt(visibleChild(window->contentItem(),"navigation"),SIGNAL(referenceEntriesChanged()));
        check(rebuilt.isValid());
        const QByteArray module="[submodule \"First\"]\n path = vendor/first\n";
        for (int i=0;i<12;++i) save(".gitmodules",module);
        totals("1","1");
        check(browser.history()==history && rebuilt.isEmpty() && trace().count("\"--sort=refname\"")==1);
        check(trace().count("\"--no-includes\"")==1 && !trace().contains("--resolve-git-dir"));
        git({"worktree","add","-q","--detach","../linked"});
        totals("2","1");
        shot("collapsed-populated");
        const auto calls=trace().count("\"--no-includes\"");
        save("score.txt","another edit\n");
        check(QTest::qWaitFor([&]{return work.changeCount()==2;}));
        check(trace().count("\"--no-includes\"")==calls);
        const auto permissions=QFile::permissions(".gitmodules");
        check(QFile::setPermissions(".gitmodules",QFileDevice::WriteOwner));
        if (!QFileInfo(".gitmodules").isReadable()) {
            totals("2","");
            check(browser.sections()["submodules"].toMap().contains("error"));
        }
        check(QFile::setPermissions(".gitmodules",permissions));
        totals("2","1");
        QByteArray many;
        for (int i=0;i<513;++i) many+="[submodule \"m"+QByteArray::number(i)+"\"]\n path = m"+QByteArray::number(i)+"\n";
        save(".gitmodules",many);
        totals("2","512+");
        save(".gitmodules","[broken\n");
        totals("2","");
        check(browser.sections().value("submodules").toMap().contains("error"));
        check(QFile::remove(".gitmodules"));
        totals("2","0");
        git({"worktree","remove","../linked"});
        totals("1","0");
        // A manual refresh can satisfy the file event while the Dashboard
        // still needs to invalidate the submodule count. Share that status.
        work.show("changes"); wait();
        work.setReviewHeld(true);
        save(".gitmodules",module);
        check(QTest::qWaitFor([&]{return work.stale();}));
        QSignalSpy invalidated(&work,&Workspace::modulesChanged);
        const auto statuses=trace().count("\"--show-stash\"");
        work.refresh(); wait();
        work.setReviewHeld(false);
        check(QTest::qWaitFor([&]{return !invalidated.isEmpty();}));
        work.show("dashboard"); wait();
        totals("1","1");
        check(trace().count("\"--show-stash\"")==statuses+1);
        check(!trace().contains("\"worktree\",\"list\"") && !trace().contains("--resolve-git-dir"));
        return 0;
    }
    if (app.arguments().value(2)=="external") {
        const auto until=[&](auto condition) {
            check(QTest::qWaitFor([&]{return !browser.busy() && !work.busy() && condition();},8000));
            wait();
        };
        until([&]{return work.changeCount()==0 && !browser.tracking().isEmpty();});
        const auto first=browser.head();
        auto *history=browser.history();
        const auto tracePath=home.path()+"/commands";
        qputenv("GIT_TRACE2_EVENT",tracePath.toUtf8());
        const auto trace=[&] {
            QFile file(tracePath);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        const QString path="engine/audio/mix.cpp";
        for (int i=0;i<30;++i) save(path,QByteArray::number(i)+"\n");
        until([&]{return work.changeCount()==1;});
        QTest::qWait(550);
        check(trace().count("\"--show-stash\"")==1 && !trace().contains("for-each-ref"));
        check(browser.history()==history && work.section()=="dashboard");
        work.show("changes"); wait();
        save("engine/audio/new.cpp","new\n");
        until([&]{return work.files().size()==2 && work.changeCount()==2;});
        check(QFile::remove("engine/audio/new.cpp"));
        until([&]{return work.files().size()==1 && work.changeCount()==1;});
        work.setDraft("Still composing");
        const auto before=work.lines();
        check(!before.isEmpty());
        auto *diff=visibleChild(window->contentItem(),"workDiff");
        check(diff);
        diff->setProperty("chosen",QVariantList{1});
        save(path,"external change\n");
        until([&]{return work.stale();});
        check(work.lines()==before);
        shot("held");
        diff->setProperty("chosen",QVariantList{});
        until([&]{return !work.stale() && work.lines()!=before;});
        check(work.draft()=="Still composing");
        git({"add",path});
        until([&]{return work.files().value(work.file()).toMap()["staged"].toBool();});
        git({"commit","-qm","Outside"});
        until([&]{return browser.head()!=first && work.files().isEmpty() && work.changeCount()==0;});
        check(browser.divergence().contains("↑1") && work.draft()=="Still composing" && work.recovered());
        work.show("dashboard");
        git({"push","-q"});
        until([&]{return browser.tracking()==browser.head();});
        git({"-C","../peer","pull","-q","--ff-only"});
        save("../peer/score.txt","incoming\n");
        git({"-C","../peer","-c","user.name=Peer","-c","user.email=peer@example.invalid","commit","-qam","Incoming"});
        git({"-C","../peer","push","-q"});
        const auto prior=browser.commit()["id"];
        const auto counts=trace().count("\"--show-stash\"");
        git({"fetch","-q"});
        until([&]{return browser.divergence().contains("↓1");});
        check(browser.commit()["id"]==prior && trace().count("\"--show-stash\"")==counts);
        shot("fetched");
        git({"pull","-q","--ff-only"});
        until([&]{return browser.tracking()==browser.head();});
        git({"branch","level/one/nested"});
        const auto hasBranch=[&] {
            for (const auto &ref:browser.refs()) if (ref.toMap()["name"]=="level/one/nested") return true;
            return false;
        };
        until(hasBranch);
        git({"branch","-D","level/one/nested"});
        until([&]{return !hasBranch();});
        work.show("stashes"); wait();
        save(path,"first stash\n"); git({"stash","push","-qm","stash A"});
        until([&]{return work.stashes().size()==1 && work.stashCount()==1;});
        const auto saved=work.stashes().first().toMap()["id"];
        save(path,"second stash\n"); git({"stash","push","-qm","stash B"});
        until([&]{return work.stashes().size()==2 && work.stash()==1;});
        check(work.stashes().at(1).toMap()["id"]==saved);
        git({"stash","drop","-q"});
        until([&]{return work.stashes().size()==1 && work.stash()==0;});
        git({"switch","-qc","topic"});
        until([&]{return browser.branch()=="topic";});
        check(work.draft().isEmpty());
        git({"switch","-q","master"});
        until([&]{return browser.branch()=="master" && work.draft()=="Still composing";});
        // New directories can arrive already clean, with no untracked rows.
        git({"worktree","add","-qb","linked","../linked"});
        browser.open("../linked"); wait();
        until([&]{return browser.branch()=="linked" && work.changeCount()==0;});
        git({"-C","../linked","branch","elsewhere"});
        until([&] {
            for (const auto &ref:browser.refs()) if (ref.toMap()["name"]=="elsewhere") return true;
            return false;
        });
        check(QDir().mkpath("added/after"));
        save("added/after/file","initial\n");
        git({"add","added"}); git({"commit","-qm","New directory"});
        const auto latest=QString::fromLatin1(git({"rev-parse","HEAD"}).trimmed());
        browser.activate(0);
        until([&]{return browser.head()==latest && work.changeCount()==0;});
        save("added/after/file","edited\n");
        until([&]{return work.changeCount()==1;});
        check(work.root()==root);
        check(QDir().mkpath("clean/subtree"));
        save("clean/subtree/file","clean\n");
        git({"add","clean"}); git({"commit","-qm","New clean subtree"});
        until([&]{return browser.head()!=latest;});
        save("clean/subtree/file","edited\n");
        until([&]{return work.changeCount()==2;});
        QTest::qWait(750);
        const auto idle=trace().size();
        check(idle>0);
        QTest::qWait(800);
        check(trace().size()==idle);
        // Bare repositories have no worktree. Only the shared refs can wake this tab.
        browser.open("../origin"); wait();
        until([&]{return work.bare() && !browser.head().isEmpty();});
        const auto tip=browser.head();
        git({"-C","../origin","update-ref","refs/heads/master","HEAD^"});
        until([&]{return browser.head()!=tip && !browser.head().isEmpty();});
        check(browser.head()==QString::fromLatin1(git({"-C","../origin","rev-parse","HEAD"}).trimmed()));
        return 0;
    }
    QQuickWindow *active=window;
    const auto item=[&](const QString &id) {
        QQuickItem *result=nullptr;
        if (!QTest::qWaitFor([&]{return (result=visibleChild(active->contentItem(),id)) && result->isEnabled();},2200))
            qFatal("Missing %s in %s",qPrintable(id),qPrintable(active->title()));
        return result;
    };
    const auto click=[&](QString id) {
        auto *target=item(id);
        target->forceActiveFocus(Qt::TabFocusReason); QTest::qWait(45);
        target=item(id);
        auto point=target->mapToScene(target->boundingRect().center()).toPoint();
        if (!active->geometry().size().isEmpty() && !QRect(QPoint(),active->size()).contains(point))
            qFatal("Outside window %s",qPrintable(id));
        QTest::mouseClick(active,Qt::LeftButton,Qt::NoModifier,point);
        QTest::qWait(55);
    };
    const auto type=[&](QString id,QString value) {
        click(id);
        QTest::keyClick(active,Qt::Key_A,Qt::ControlModifier);
        QGuiApplication::clipboard()->setText(value);
        QTest::keyClick(active,Qt::Key_V,Qt::ControlModifier);
        if (!QTest::qWaitFor([&]{return item(id)->property("text").toString()==value;},900))
            qFatal("Cannot enter %s",qPrintable(id));
    };
    const auto choose=[&](QString id,QString value) {
        click(id);
        if (visibleChild(active->contentItem(),"choiceSearch")) type("choiceSearch",value);
        else {
            const auto data=item(id)->property("options");
            const auto options=data.canConvert<QJSValue>() ? data.value<QJSValue>().toVariant().toStringList() : data.toStringList();
            const auto target=options.indexOf(value);
            if (target<0) qFatal("Cannot choose %s from %s",qPrintable(value),qPrintable(options.join(",")));
            int delta=target-item("pickerRows")->property("currentIndex").toInt();
            for (int i=0;i<qAbs(delta);++i) QTest::keyClick(active,delta<0?Qt::Key_Up:Qt::Key_Down);
        }
        QTest::keyClick(active,Qt::Key_Return);
        QTest::qWait(80);
    };
    const auto settings=[&](bool resize=true) {
        window->requestActivate();
        check(QTest::qWaitForWindowActive(window));
        QTest::keyClick(window,Qt::Key_Comma,Qt::ControlModifier);
        active=window->findChild<QQuickWindow *>("settingsWindow");
        check(active && QTest::qWaitForWindowActive(active));
        if (resize) active->resize(930,885);
    };
    const auto closeSettings=[&](bool save=true) {
        if (save) click("saveSettings");
        else click("cancelSettings");
        // A disk receipt can outlast the button transition under load.
        // Wait only while the request is still outstanding.
        if (save && !QTest::qWaitFor([&]{return !active->property("saving").toBool();},10000))
            qFatal("Settings write did not finish");
        if (!QTest::qWaitFor([&]{return !active->isVisible();},1200))
            qFatal("Settings: %s",qPrintable(active->property("invalid").toString()));
        active=window;
        window->requestActivate();
        check(QTest::qWaitForWindowActive(window));
        wait();
    };
    const auto contents=[](const QString &path) {
        QFile f(path); if (!f.open(QIODevice::ReadOnly)) qFatal("Cannot read %s: %s",qPrintable(path),qPrintable(f.errorString())); return f.readAll();
    };
    const auto menu=[&](QString row,QString entry) {
        auto *owner=item(row);
        const auto p=owner->mapToScene(owner->boundingRect().center()).toPoint();
        QContextMenuEvent event(QContextMenuEvent::Mouse,p,active->mapToGlobal(p));
        QGuiApplication::sendEvent(active,&event);
        QTest::qWait(40);
        if (row.startsWith("revision-")) {
            if (entry=="Revert commit…") click("menu-Integrate");
            if (entry=="Reset to this commit…") click("menu-Rewrite history");
            if (entry=="Add worktree here…") click("menu-Create");
            if (entry=="Open score.txt" || entry=="Containing branches and tags…") click("menu-Navigate");
            if (entry=="Save archive…" || entry=="Save as patch…") click("menu-Export");
            if (entry=="Record Commit…") click("menu-Custom actions");
        }
        auto *action=visibleChild(window->contentItem(),"menu-"+entry);
        if (!action || action->mapToScene(action->boundingRect().bottomLeft()).y()>window->height()-12) {
            QTest::keyClick(active,Qt::Key_End);
            QTest::qWait(460);
        }
        if (entry=="Reset to this commit…") {
            QTest::keyClick(active,Qt::Key_End);
            QTest::keyClick(active,Qt::Key_Return);
            QTest::qWait(80);
        } else click("menu-"+entry);
    };
    const auto browse=[&](QString key,QString path,QString dialogName="settingsFile") {
        if (!key.isEmpty()) click(key);
        QObject *dialog=nullptr;
        for (auto *candidate : active->findChildren<QObject *>(dialogName))
            if (candidate->property("visible").toBool()) dialog=candidate;
        if (!dialog) qFatal("No %s while selecting %s",qPrintable(dialogName),qPrintable(path));
        QTest::qWait(140);
        auto *picker=qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
        check(picker);
        const bool folder=dialogName=="settingsFolder";
        if (!path.isEmpty()) {
            if (folder) path=QFileInfo(path).absolutePath();
            QTest::keyClick(picker,Qt::Key_L,Qt::ControlModifier);
            QTest::qWait(75);
            QTest::keyClick(picker,Qt::Key_A,Qt::ControlModifier);
            QGuiApplication::clipboard()->setText(path);
            QTest::keyClick(picker,Qt::Key_V,Qt::ControlModifier);
            QTest::keyClick(picker,Qt::Key_Return);
            QTest::qWait(180);
            if (folder) {
                const auto select=[&](QString label) {
                    const auto find=[&](auto self,QQuickItem *parent)->QQuickItem * {
                        if (!parent->isVisible() || !parent->isEnabled()) return nullptr;
                        if (parent->property("text").toString()==label) return parent;
                        for (auto *child : parent->childItems())
                            if (auto *match=self(self,child)) return match;
                        return nullptr;
                    };
                    QQuickItem *entry=nullptr;
                    if (!QTest::qWaitFor([&]{return (entry=find(find,picker->contentItem()))!=nullptr;},800)) {
                        if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
                            picker->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/folder.png");
                        qFatal("No folder item %s",qPrintable(label));
                    }
                    QTest::mouseClick(picker,Qt::LeftButton,Qt::NoModifier,entry->mapToScene(entry->boundingRect().center()).toPoint());
                    QTest::qWait(100);
                };
                select("Local Projects"); select("Open");
            }
            if (!folder && dialog->property("visible").toBool()) QTest::keyClick(picker,Qt::Key_Return);
        } else QTest::keyClick(picker,Qt::Key_Escape);
        if (!QTest::qWaitFor([&]{return !dialog->property("visible").toBool();},900)) {
            if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
                picker->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/dialog.png");
            qFatal("Could not finish %s",qPrintable(key));
        }
        active->requestActivate();
        check(QTest::qWaitForWindowActive(active));
    };
    if (folders) {
        window->requestActivate();
        check(QTest::qWaitForWindowActive(window));
        const auto dismiss=[&](const QString &name) {
            QObject *dialog=nullptr;
            if (!QTest::qWaitFor([&] {
                dialog=window->findChild<QObject *>(name);
                return dialog && dialog->property("visible").toBool();
            },2500)) qFatal("Missing %s from %s",qPrintable(name),qPrintable(window->title()));
            check(dialog->property("parentWindow").value<QWindow *>()==window);
#ifdef Q_OS_MACOS
            if (app.platformName()=="cocoa") cancelFolderSheet(window);
            else
#endif
                check(QMetaObject::invokeMethod(dialog,"reject"));
            check(QTest::qWaitFor([&]{return !dialog->property("visible").toBool();}));
        };
        QTest::keyClick(window,Qt::Key_O,Qt::ControlModifier);
        dismiss("repositoryFolder");
        click("openRepository"); dismiss("repositoryFolder");
        click("scanRepositories"); dismiss("scanFolder");
        browser.open(root); wait();
        click("openTab"); dismiss("repositoryFolder");
        click("showRepositories"); click("openRepository"); dismiss("repositoryFolder");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="chrome") {
        const bool native=app.platformName()=="cocoa";
        const auto verify=[&](QQuickWindow *host) {
            check(host && QTest::qWaitForWindowExposed(host));
            if (app.platformName().startsWith("wayland")) {
                // KWin can still send the opening size with its activation
                // configure. Present that frame before testing a user resize.
                QSignalSpy frames(host,&QQuickWindow::frameSwapped);
                check(QTest::qWaitFor([&]{host->update(); return frames.size()>=2;}));
            }
            check(host->flags().testFlag(Qt::FramelessWindowHint)==!native);
            for (auto name : {"windowMinimize","windowMaximize","windowClose"})
                check(bool(visibleChild(host->contentItem(),name))==!native);
#ifdef Q_OS_MACOS
            if (native) {
                check(host->flags().testFlag(Qt::ExpandedClientAreaHint));
                auto *row=visibleChild(host->contentItem(),"headerControls");
                check(row);
                checkTrafficLights(host,row->mapToScene({0,0}).x());
            }
#endif
        };
        verify(window);
        window->resize(window->minimumSize());
        QTest::qWait(100);
        verify(window);
#ifdef Q_OS_MACOS
        if (native) {
            checkFullScreenShortcut(window);
            verify(window);
        }
#endif
        settings(false);
        const auto opening=QSize(835,715).boundedTo(active->screen()->availableGeometry().size())
                                         .expandedTo(active->minimumSize());
        verify(active);
        check(active->size()==opening);
        auto *preferences=active;
        if (!native) closeSettings(false);
#ifdef Q_OS_MACOS
        else {
            check(nativeWindowAction(active,"windowMaximize"));
            check(QTest::qWaitFor([&]{return active->visibility()==QWindow::Maximized;}));
            verify(active);
            check(nativeWindowAction(active,"windowMaximize"));
            check(QTest::qWaitFor([&]{return active->visibility()==QWindow::Windowed && active->size()==opening;}));
            check(nativeWindowAction(active,"windowMinimize"));
            check(QTest::qWaitFor([&]{return active->visibility()==QWindow::Minimized;}));
            active->showNormal();
            check(QTest::qWaitForWindowExposed(active));
            verify(active);
            check(nativeWindowAction(active,"windowClose"));
            check(QTest::qWaitFor([&]{return !active->isVisible();}));
            active=window;
        }
#endif
        // Closing tears down the platform surface, but the Settings loader
        // retains the same window. Test the default and a user-sized reopen.
        settings(false);
        verify(active);
        check(active==preferences && active->size()==opening);
        const QSize resized(752,580);
        active->resize(resized);
        check(QTest::qWaitFor([&]{return active->size()==resized;}));
        closeSettings(false);
        settings(false);
        verify(active);
        check(active==preferences && active->size()==resized);
        closeSettings(false);
        window->requestActivate();
        check(QTest::qWaitForWindowActive(window));
        click("detachCommit"); wait();
        auto *snapshot=window->findChild<QQuickWindow *>("snapshotWindow");
        verify(snapshot);
        snapshot->close();
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="menus") {
        git({"tag","start"});
        save("score.txt","second\n");
        git({"commit","-qam","Second","-m","Extra body"});
        save("score.txt","third\n");
        git({"commit","-qam","Third"});
        git({"init","-q","--bare","-b","master","../origin"});
        git({"remote","add","origin",home.filePath("origin")});
        git({"push","-qu","origin","master"});
        git({"push","-q","origin","HEAD:refs/heads/spare"});
        browser.refresh(); wait();
        const auto head=browser.head();
        const auto second=QString::fromLatin1(git({"rev-parse","HEAD~"}).trimmed());
        const auto context=[&](int row,double fraction=0.35) {
            auto *owner=item("revision-"+QString::number(row));
            const auto point=owner->mapToScene({owner->width()*fraction,owner->height()/2}).toPoint();
            QContextMenuEvent event(QContextMenuEvent::Mouse,point,window->mapToGlobal(point));
            QGuiApplication::sendEvent(window,&event);
            QTest::qWait(55);
        };
        const auto has=[&](QString label){return visibleChild(window->contentItem(),"menu-"+label)!=nullptr;};
        const auto key=[&](Qt::Key code){QTest::keyClick(window,code); QTest::qWait(45);};
        const auto center=[&](QString name) {
            auto *row=item(name);
            return row->mapToScene(row->boundingRect().center()).toPoint();
        };
        context(1);
        check(has("Review commit") && !has("Copy message"));
        key(Qt::Key_End); key(Qt::Key_Right);
        check(has("Copy message"));
        shot("copy");
        key(Qt::Key_Left); check(!has("Copy message"));
        key(Qt::Key_Right); key(Qt::Key_Escape);
        check(has("Review commit") && !has("Copy message"));
        key(Qt::Key_Escape); check(!has("Review commit"));
        // Cross the next row on the way into a child. Then move straight
        // through the parent list with that same child open.
        context(1);
        const auto opener=center("menu-Rewrite history");
        QTest::mouseMove(window,opener);
        const auto highlighted=[](QQuickItem *row) {
            return row->parentItem()->parentItem()->property("currentItem").value<QQuickItem *>();
        };
        const auto child=center("menu-Drop commit…");
        check(!highlighted(item("menu-Drop commit…")));
        QTest::mouseMove(window,opener+(child-opener)/4);
        QTest::qWait(35);
        QTest::mouseMove(window,child);
        QTest::qWait(190);
        auto *pointed=item("menu-Drop commit…");
        check(highlighted(pointed)==pointed);
        QTest::mouseMove(window,opener);
        QList<qint64> delays;
        for (const auto &name : QStringList{"Push revision…","Export","Copy commit ID","Copy"}) {
            auto *row=item("menu-"+name);
            const auto point=row->mapToScene(row->boundingRect().center()).toPoint();
            QElapsedTimer elapsed;
            elapsed.start();
            QTest::mouseMove(window,point,1);
            check(QTest::qWaitFor([&]{return highlighted(row)==row;},800));
            delays<<elapsed.elapsed();
            QTest::qWait(15);
        }
        if (qEnvironmentVariableIsSet("REFSPEC_SHOTS")) qInfo()<<"Pointer to menu selection (ms)"<<delays;
        check(delays.first()<130);
        check(!has("Drop commit…"));
        check(QTest::qWaitFor([&]{return has("Copy message");},1000));
        click("menu-Copy message"); wait();
        check(QGuiApplication::clipboard()->text()=="Second\n\nExtra body" && browser.head()==head);
        context(1); click("menu-Copy"); click("menu-Copy committer"); wait();
        check(QGuiApplication::clipboard()->text()=="Test <test@example.invalid>");
        context(0,0.98);
        click("menu-References"); click("menu-Remote  ·  origin/spare");
        check(has("Check out tracking branch…") && has("Delete remote branch…"));
        check(center("menu-Copy name").x()<center("menu-References").x());
        shot("refs");
        key(Qt::Key_Escape); check(has("Remote  ·  origin/spare") && !has("Copy name"));
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,{12,12});
        check(!has("References"));
        context(2); click("menu-Tag  ·  start"); click("menu-Copy name");
        check(QGuiApplication::clipboard()->text()=="start");
        for (auto mode:QStringList{"edit","squash","fixup"}) {
            context(1); click("menu-Rewrite history");
            if (mode=="edit") shot("rewrite");
            click(mode=="edit" ? "menu-Edit commit…" : mode=="squash" ? "menu-Squash into parent…" : "menu-Fix up parent…");
            wait();
            check(item("area-message")->property("text").toString().contains(mode+" "+second));
            key(Qt::Key_Escape);
        }
        click("revision-0"); wait();
        QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,center("revision-1"));
        context(2);
        check(has("Review commit") && !has("Revert 2 commits…"));
        key(Qt::Key_Escape);
        item("history")->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_C,Qt::ControlModifier); wait();
        check(QGuiApplication::clipboard()->text()==head.left(10)+" - Third\n"+second.left(10)+" - Second");
        context(1);
        check(has("Revert 2 commits…") && !has("Rewrite history") && !has("Create"));
        shot("range");
        click("menu-Copy"); click("menu-Copy subjects"); wait();
        check(QGuiApplication::clipboard()->text()=="Third\nSecond");
        context(0); click("menu-Save as patches…");
        const auto patch=home.filePath("series.patch");
        browse("",patch,"revisionSave"); wait();
        check(contents(patch).startsWith("From "+second.toUtf8()));
        git({"clone","-q",".","../replay"});
        git({"-C","../replay","reset","-q","--hard","start"});
        git({"-C","../replay","-c","user.name=Test","-c","user.email=test@example.invalid","am","-q",patch});
        check(git({"-C","../replay","rev-parse","HEAD^{tree}"})==git({"rev-parse","HEAD^{tree}"}));
        click("revision-0"); wait();
        const auto remote=[&] {
            context(0,0.95); click("menu-References"); click("menu-Remote  ·  origin/spare");
        };
        remote(); click("menu-Check out tracking branch…"); wait();
        check(item("input-value")->property("text")=="spare");
        click("toggle-switchAfter"); click("confirmCommand"); wait();
        check(git({"rev-parse","spare@{upstream}"}).trimmed()==head.toLatin1());
        remote(); click("menu-Delete remote branch…"); wait();
        git({"--git-dir=../origin","update-ref","refs/heads/spare",second});
        click("confirmCommand"); wait(true);
        check(git({"--git-dir=../origin","rev-parse","spare"}).trimmed()==second.toLatin1());
        work.clearNotice();
        git({"--git-dir=../origin","update-ref","refs/heads/spare",head});
        remote(); click("menu-Delete remote branch…"); wait(); click("confirmCommand"); wait();
        git({"--git-dir=../origin","rev-parse","--verify","spare"},true);
        check(git({"rev-parse","spare"}).trimmed()==head.toLatin1());

        // Exercise a real multi-head merge. Neither tip contains the other.
        for (const auto &name : QStringList{"left","right"}) {
            git({"switch","-qc",name,"master"}); save(name,name.toUtf8());
            git({"add",name}); git({"commit","-qm",name});
        }
        git({"switch","-q","master"});
        browser.refresh(); wait();
        click("revision-0"); wait();
        QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,center("revision-1"));
        context(1); click("menu-Merge 2 commits…"); wait();
        check(work.context()["order"].toString().split('\n').size()==2);
        click("confirmCommand"); wait();
        check(contents("left")=="left" && contents("right")=="right");
        const auto parents=git({"show","-s","--format=%P","HEAD"}).trimmed().split(' ');
        check(parents.size()==3 && parents.first()==head.toLatin1());
        for (const auto &name : QStringList{"left","right"}) check(parents.contains(git({"rev-parse",name}).trimmed()));
        click("revision-0"); wait();
        menu("revision-0","Save as patch…");
        const auto merged=home.filePath("merge.patch");
        browse("",merged,"revisionSave"); wait();
        check(contents(merged).contains("diff --git a/left b/left") && contents(merged).contains("diff --git a/right b/right"));

        // Optional Git Flow is an external tool. Record its actual argument
        // vector and ensure stale target refs prevent invoking it.
        const auto helper=home.filePath("git-flow");
        save(helper,"#!/bin/sh\nprintf '%s\\n' \"$@\" > \"$HOME/recorded-flow\"\n");
        check(QFile::setPermissions(helper,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
        qputenv("PATH",home.path().toUtf8()+":"+qgetenv("PATH"));
        git({"branch","develop","master"});
        git({"config","gitflow.branch.master","master"});
        git({"config","gitflow.branch.develop","develop"});
        git({"config","gitflow.prefix.feature","feature/"});
        git({"switch","-qc","feature/mixer"}); git({"commit","--allow-empty","-qm","Mixer"});
        browser.refresh(); wait(); click("revision-0"); wait();
        const auto finish=[&] {
            context(0); click("menu-Current  ·  feature/mixer"); click("menu-Finish feature…"); wait();
        };
        finish();
        git({"branch","-f","develop","HEAD~2"});
        click("confirmCommand"); wait(true);
        check(!QFile::exists(home.filePath("recorded-flow")));
        work.clearNotice(); browser.refresh(); wait();
        finish(); click("toggle-squash"); click("confirmCommand"); wait();
        check(contents(home.filePath("recorded-flow"))=="feature\nfinish\n--squash\n--keep\nmixer\n");
        return 0;
    }
    if (app.arguments().value(2)=="tabs") {
        window->resize(1640,820);
        QTest::qWait(90);
        const auto linked=home.filePath("mix");
        const auto library=home.filePath("audio-library");
        git({"worktree","add","-qb","editing",linked});
        git({"clone","-q",root,library});
        git({"-c","protocol.file.allow=always","submodule","add","-q",library,"vendor/fx"});
        git({"commit","-qm","Add fx"});
        browser.refresh(); wait();
        click("stashesPage"); wait();
        check(work.stashCount()==0);
        click("dashboardPage"); wait();
        click("nav-worktrees");
        click("nav-worktrees/"+linked); wait();
        check(QTest::qWaitFor([&]{return work.stashCount()==0 && work.changeCount()==0;}));
        const auto title=[&](int i){return item("tabTitle-"+QString::number(i))->property("text").toString();};
        check(title(0)=="Session Files" && title(1)=="Session Files: mix");
        click("tab-0"); wait();
        click("nav-submodules"); click("nav-submodules/vendor/fx"); wait();
        check(title(2)=="Session Files: fx");
        check(QTest::qWaitFor([&]{return work.stashCount()==0 && work.changeCount()==0;}));
        // Only the immediate owner participates, even in a nested submodule.
        const auto fx=root+"/vendor/fx";
        git({"-C",fx,"-c","protocol.file.allow=always","submodule","add","-q",library,"dsp"});
        browser.open(fx+"/dsp"); wait();
        check(title(3)=="fx: dsp");
        const auto geometry=[&] {
            QList<QRectF> bounds;
            for (int i=0;i<4;++i) {
                auto *name=item("tabTitle-"+QString::number(i));
                auto *tab=item("tab-"+QString::number(i));
                check(name->x()*2+name->width()==tab->width());
                check(name->property("horizontalAlignment").toInt()==Qt::AlignHCenter);
                const auto width=name->property("contentWidth").toReal();
                bounds.append(QRectF(name->mapToScene(name->boundingRect().center()),QSizeF(width,tab->width())));
            }
            return bounds;
        };
        const auto fixed=geometry();
        shot("tabs-fixed");
        click("tab-0"); wait(); check(browser.current()==0 && geometry()==fixed);
        settings(); click("settings-Appearance"); click("setting-fixedTabs"); closeSettings();
        const auto fitted=geometry();
        check(fitted!=fixed);
        click("tab-1"); wait(); check(browser.current()==1 && geometry()==fitted);
        shot("tabs-fit");
        window->resize(890,560); QTest::qWait(90);
        click("allProjects"); type("projectSearch","fx: dsp"); QTest::keyClick(window,Qt::Key_Return); wait();
        check(browser.current()==3);
        window->resize(1640,820); QTest::qWait(90);
        browser.moveTab(1,2);
        check(title(1)=="Session Files: fx" && title(2)=="Session Files: mix");
        Browser restored;
        restored.remember(true,false);
        check(restored.current()==-1 && restored.tabs()==browser.tabs() && restored.tabOwners()==browser.tabOwners());
        const auto plain=root+"/plain";
        git({"clone","-q",root,plain});
        browser.open(plain); wait();
        check(!browser.tabOwners().contains(plain));
        browser.closeTab(browser.current());
        git({"-c","protocol.file.allow=always","submodule","add","-q","./plain","plain"});
        browser.activate(0); wait(); browser.refresh(); wait();
        click("nav-submodules/plain"); wait();
        check(work.root()==plain && browser.tabOwners().value(plain)=="Session Files");
        browser.refresh(); wait();
        check(browser.tabOwners().value(plain)=="Session Files");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="cabinet") {
        check(item("count-tags")->property("text")=="0" && item("count-remotes")->property("text")=="0");
        check(QTest::qWaitFor([&]{return item("count-worktrees")->property("text")=="1" &&
                                        item("count-submodules")->property("text")=="0";}));
        check(item("countLens-worktrees")->property("illuminated").toBool());
        check(item("countLens-submodules")->property("illuminated").toBool());
        check(item("countLens-tags")->property("illuminated").toBool());
        git({"remote","add","origin",home.filePath("origin.git")});
        git({"remote","add","studio",home.filePath("studio.git")});
        git({"branch","render"}); git({"branch","mastering"}); git({"tag","v1.0"});
        for (auto name : {"master","render","feature/crossfade"})
            git({"update-ref","refs/remotes/origin/"+QString(name),"HEAD"});
        git({"branch","--set-upstream-to=origin/master","master"});
        browser.refresh(); wait();
        const auto exerciseHistory=[&](const QString &size) {
            auto *field=item("search");
            auto *focus=item("branchFocus");
            // TextInput's painted bounds depend on the text. Measure the control's seat.
            const auto bounds=[](QQuickItem *control) {
                return control->mapRectToScene(QRectF(0,0,control->width(),control->height()));
            };
            const auto original=bounds(field), key=bounds(focus);
            check(key.top()==original.top() && key.bottom()==original.bottom());
            check(original.left()>=key.right() && original.left()-key.right()<12);
            check(focus->property("symbol")=="branch" && focus->property("text").toString().isEmpty());
            check(!visibleChild(window->contentItem(),"clearHistorySearch"));
            click("branchFocus"); wait();
            check(browser.branchFocused() && focus->property("lit").toBool());
            type("search","First");
            check(bounds(field)==original && original.contains(bounds(item("clearHistorySearch"))));
            click("clearHistorySearch");
            check(field->hasActiveFocus() && field->property("text").toString().isEmpty());
            type("search","First");
            QTest::keyClick(window,Qt::Key_Return); wait();
            check(browser.scope()=="message · First" && browser.history()->rowCount()==1);
            check(bounds(field)==original && original.contains(bounds(item("clearHistorySearch"))));
            QTest::mouseMove(window,QPoint(12,12));
            shot("history-search-"+size);
            click("clearHistorySearch"); wait();
            check(browser.scope()==browser.reference() && browser.branchFocused());
            check(!visibleChild(window->contentItem(),"clearHistorySearch"));
            click("branchFocus"); wait();
            check(!browser.branchFocused() && bounds(field)==original && bounds(focus)==key);
        };
        exerciseHistory("wide");
        click("nav-remote/origin"); click("nav-tags");
        check(item("count-remotes")->property("text")=="2" && item("count-remote/origin")->property("text")=="3");
        check(item("nav-remotes/origin/render")->property("child").toBool());
        check(item("nav-tags/v1.0")->property("glyph")=="tags");
        shot("sections");
        click("nav-remote/origin");
        check(!visibleChild(window->contentItem(),"nav-remotes/origin/render"));
        click("nav-submodules");
        check(QTest::qWaitFor([&]{return item("count-submodules")->property("text")=="0";}));
        click("command-fetch"); wait();
        auto *all=item("toggle-allRemotes");
        all->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window,Qt::Key_Space);
        check(all->property("checked").toBool());
        shot("fetch-panel");
        click("syncCancel");
#ifdef Q_OS_MACOS
        if (window->flags().testFlag(Qt::FramelessWindowHint)) {
            // Queued pointer events can still use the old local coordinates.
            // The second event at the same screen position must not move us again.
            const auto beforeDrag=window->geometry();
            const QPoint grip(9,9), move(50,30);
            QTest::mousePress(window,Qt::LeftButton,{},grip);
            QTest::mouseMove(window,grip+move);
            const auto original=beforeDrag.adjusted(move.x(),move.y(),0,0);
            check(window->geometry()==original);
            QMouseEvent queued(QEvent::MouseMove,grip+move,beforeDrag.topLeft()+grip+move,
                               Qt::NoButton,Qt::LeftButton,{});
            QCoreApplication::sendEvent(window,&queued);
            check(window->geometry()==original);
            QTest::mouseRelease(window,Qt::LeftButton,{},grip);
            // Clamp the other corner on release even without a final move.
            const QPoint corner(window->width()-8,window->height()-8);
            QTest::mousePress(window,Qt::LeftButton,{},corner);
            QTest::mouseMove(window,corner-QPoint(60,40));
            check(window->geometry()==original.adjusted(0,0,-60,-40));
            QTest::mouseRelease(window,Qt::LeftButton,{},QPoint(200,200));
            check(window->size()==window->minimumSize() && window->position()==original.topLeft());
        }
#endif
        window->resize(860,540);
        QTest::qWait(200);
        click("command-push"); wait();
        // The Git reply populates the form before Qt Quick has laid out the
        // footer. Compare the actual rendered positions on both sides.
        QSignalSpy frames(window,&QQuickWindow::frameSwapped);
        check(QTest::qWaitFor([&]{window->update(); return frames.size()>=2;}));
        shot("small-push");
        const auto dismiss=item("syncCancel")->mapRectToScene(item("syncCancel")->boundingRect());
        check(dismiss.bottom()<window->height());
        click("toggle-noVerify");
        check(item("toggle-noVerify")->property("checked").toBool());
        const auto scrollY=item("transferForm")->property("contentY");
        item("transferDetails")->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window,Qt::Key_Return);
        auto *report=item("transferReport");
        const auto bounds=report->mapRectToScene(report->boundingRect());
        check(bounds.top()>dismiss.bottom() && bounds.bottom()<window->height());
        check(item("syncCancel")->mapRectToScene(item("syncCancel")->boundingRect())==dismiss);
        shot("small-details");
        QTest::keyClick(window,Qt::Key_Escape);
        check(item("toggle-noVerify")->property("checked").toBool());
        check(item("transferForm")->property("contentY")==scrollY);
        click("syncCancel"); shot("small-cabinet");
        exerciseHistory("narrow");
        const auto totals=[&](int changes,int stashes) {
            // A slow status scan can defer the next read by up to five seconds.
            if (!QTest::qWaitFor([&]{return work.changeCount()==changes && work.stashCount()==stashes;},10000))
                qFatal("Expected %d changes and %d stashes, saw %d and %d",changes,stashes,work.changeCount(),work.stashCount());
            check(work.section()=="dashboard" && work.files().isEmpty() && work.stashes().isEmpty());
        };
        totals(0,0);
        check(item("changesTally")->property("text")=="0" && item("stashesTally")->property("text")=="0");
        for (auto name:{"changesCounter","stashesCounter"}) {
            auto *counter=item(name);
            check(counter->property("illuminated").toBool() && !counter->property("dimmed").toBool());
            check(counter->property("ink")==counter->property("mint"));
        }
        shot("empty-tallies");
        save("engine/audio/mix.cpp","updated\n");
        totals(1,0);
        save("engine/audio/mix.cpp","first\n");
        totals(0,0);
        check(QDir().mkpath("new/scores"));
        save("new/scores/draft","untracked\n");
        totals(1,0);
        save("new/scores/alternate","second\n");
        totals(2,0);
        check(QFile::remove("new/scores/draft") && QFile::remove("new/scores/alternate"));
        totals(0,0);
        // The two totals and both directions must fit together at minimum width.
        git({"commit","--allow-empty","-qm","Incoming"});
        git({"update-ref","refs/remotes/origin/master","HEAD"});
        git({"reset","--soft","HEAD^"});
        git({"commit","--allow-empty","-qm","Outgoing"});
        const auto outgoing=QString::fromLatin1(git({"rev-parse","HEAD"}).trimmed());
        save("score.txt","draft\n");
        // The edit and ref notifications arrive together. Discovery must
        // publish the new HEAD before the dashboard can reconcile its counts.
        check(QTest::qWaitFor([&]{return browser.head()==outgoing;},15000));
        totals(1,0);
        git({"stash","push","-qm","Sketch"});
        totals(0,1);
        save("score.txt","another draft\n");
        git({"add","score.txt"});
        save("score.txt","new edits\n");
        save("mix.txt","Mix\n");
        totals(2,1);
        browser.refresh(); wait();
        totals(2,1);
        check(item("changesTally")->property("text")=="2" && item("stashesTally")->property("text")=="1");
        check(item("command-pull")->property("illuminated").toBool() && item("command-push")->property("illuminated").toBool());
        auto *fetchKey=item("command-fetch");
        check(!fetchKey->property("illuminated").toBool());
        check(!visibleChild(fetchKey,"command-fetchLens"));
        for (const auto name : {"command-pull","command-push"}) {
            auto *key=item(name);
            check(key->property("kind")==fetchKey->property("kind") && !key->property("pilot").toBool());
            auto *lens=item(key->objectName()+"Lens");
            const auto corner=[&]{return lens->mapToItem(key,QPointF(lens->width()-10,10));};
            const QPointF raised(key->width()-2,1);
            check(corner()==raised);
            key->setProperty("down",true);
            check(corner()==raised+QPointF(0,1));
            key->setProperty("down",false);
            check(corner()==raised);
        }
        auto *history=item("history");
        history->setProperty("contentY",history->property("originY"));
        const auto checkArrow=[&](const QString &tip,const QString &symbol,const QString &direction) {
            const auto id=QString::fromLatin1(git({"rev-parse",tip}).trimmed());
            const int index=browser.history()->find(id);
            check(index>=0);
            auto *row=item("revision-"+QString::number(index));
            check(row->property("marker")==symbol && row->property("stateName")==direction);
            return row->property("ink");
        };
        check(checkArrow("HEAD","↑","outgoing")!=checkArrow("origin/master","↓","incoming"));
        shot("diverged");
        git({"stash","drop","-q"});
        totals(2,0);
        auto *page=item("changesPage"), *face=visibleChild(page,"keyFace");
        check(face && page->property("pilot").toBool() && page->property("lift")==-1);
        auto partRect=[](QQuickItem *part){return part->mapRectToScene(part->boundingRect());};
        const auto socket=partRect(page), opening=partRect(face->parentItem());
        const auto raised=partRect(face), counter=partRect(item("changesTally"));
        auto travel=[&](int distance,const QString &name){
            check(partRect(page)==socket && page->property("lift")==distance-1);
            check(partRect(face->parentItem())==opening && face->parentItem()->clip()==(distance>1));
            check(partRect(face)==raised.translated(0,distance));
            check(partRect(item("changesTally"))==counter.translated(0,distance));
            shot(name);
        };
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,socket.center().toPoint());
        travel(1,"page-held");
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,socket.center().toPoint());
        wait(); travel(2,"page-latched");
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,socket.center().toPoint());
        travel(3,"page-latched-held");
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,socket.center().toPoint());
        wait(); travel(2,"page-released");
        check(work.files().size()==3 && work.changeCount()==2);
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="avatars") {
        save("score.txt","second\n"); git({"commit","-qam","Second"});
        save("score.txt","third\n"); git({"commit","-qam","Third","--author","Test <other@example.invalid>"});
        browser.refresh(); wait();
        check(!item("historyMark-0")->property("active").toBool());
        settings(); click("settings-General"); click("setting-authorMarks"); closeSettings();
        auto mark=[&](QString name) {
            auto *loader=item(name);
            check(loader->property("active").toBool());
            return loader->property("item").value<QObject *>()->property("pattern").toString();
        };
        click("revision-0"); wait();
        check(mark("historyMark-0").size()==6 && mark("historyMark-0")==mark("commitMark"));
        check(mark("historyMark-0")!=mark("historyMark-1") && mark("historyMark-1")==mark("historyMark-2"));
        shot("authors");
        settings(); click("settings-General"); click("setting-authorMarks"); closeSettings();
        check(!item("historyMark-0")->property("active").toBool());
        return 0;
    }
    if (app.arguments().value(2)=="lfs") {
        if (QStandardPaths::findExecutable("git-lfs").isEmpty()) return 77;
        const auto remote=home.filePath("upstream.git");
        git({"init","-q","--bare",remote}); git({"remote","add","origin",remote});
        browser.refresh(); wait();
        const auto lfs=[&](QString command) {
            click("repositoryMenu"); click("menu-Git LFS"); wait();
            click("pick-lfs"+command); wait();
        };
        const auto confirm=[&](bool fail=false){click("confirmCommand"); wait(fail);};
        lfs("Setup-0"); confirm();
        check(git({"config","--local","--get","filter.lfs.clean"}).contains("git-lfs"));
        lfs("Track-0"); type("input-path","*.bin"); confirm();
        save(".gitattributes","# outside\n");
        confirm(true); check(contents(".gitattributes")=="# outside\n"); work.clearNotice();
        lfs("Track-0"); type("input-path","*.bin"); confirm(); confirm();
        check(git({"check-attr","filter","--","take.bin"}).endsWith("filter: lfs\n"));
        save("take.bin","sound sample\n"); git({"add",".gitattributes","take.bin"}); git({"commit","-qm","Track asset"});
        const auto pointer=git({"show","HEAD:take.bin"});
        check(pointer.startsWith("version https://git-lfs.github.com/"));
        const auto oid=QString::fromLatin1(pointer.split('\n')[1].split(':').last());
        const auto object="lfs/objects/"+oid.left(2)+"/"+oid.mid(2,2)+"/"+oid;
        browser.refresh(); wait();
        lfs("Push-3"); confirm();
        check(work.context()["text"].toString().contains("13 bytes"));
        git({"remote","set-url","origin",home.filePath("changed")}); confirm(true);
        check(!QFileInfo::exists(remote+"/"+object)); work.clearNotice();
        git({"remote","set-url","origin",remote});
        lfs("Push-3"); confirm(); shot("lfs-review"); confirm();
        check(contents(remote+"/"+object)=="sound sample\n" && git({"--git-dir="+remote,"for-each-ref"}).isEmpty());
        check(QFile::remove(".git/"+object)); save("take.bin",pointer);
        QProcess server;
        server.setWorkingDirectory(home.path());
        server.start("python3",{QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir().filePath("lfs-locks.py")});
        check(server.waitForReadyRead(5000));
        const auto address=QString::fromUtf8(server.readLine().trimmed());
        check(address.startsWith("http://127.0.0.1:"));
        save(".lfsconfig","[lfs]\n\turl = "+address.toUtf8()+"/store?token=fixture-secret\n");
        lfs("Fetch-1"); confirm();
        check(work.context()["text"].toString().contains(address+"/store") &&
              !work.context()["text"].toString().contains("fixture-secret"));
        check(QFile::remove(".lfsconfig")); confirm(true);
        check(!QFileInfo::exists(".git/"+object)); work.clearNotice();
        check(!QFileInfo::exists(home.filePath("contact")));
        lfs("Fetch-1"); confirm(); confirm();
        check(contents(".git/"+object)=="sound sample\n" && contents("take.bin")==pointer);
        lfs("Pull-2"); confirm(); check(work.context()["pointers"]==1); confirm();
        check(contents("take.bin")=="sound sample\n");
        lfs("Prune-4"); check(work.context()["text"].toString().contains("retained")); confirm();
        check(contents(".git/"+object)=="sound sample\n");
        git({"config","lfs.url",address});
        lfs("Push-3"); confirm();
        check(work.context()["text"].toString().contains(address));
        QTest::keyClick(window,Qt::Key_Escape); QTest::qWait(90);
        check(!QFileInfo::exists(home.filePath("contact")));
        save("take.bin","modified\n"); click("changesPage"); wait();
        menu("path-0","Git LFS…"); wait(); click("pick-lfsLock-6");
        check(item("input-path")->property("text")=="take.bin"); confirm(); confirm();
        check(contents(home.filePath("locked"))=="take.bin");
        lfs("List-5"); confirm();
        const auto lock=work.context()["locks"].toList().first().toMap();
        check(lock["owner"]=="Operator" && lock["path"]=="take.bin");
        click("pick-lfsUnlock-0"); confirm(); confirm();
        check(contents(home.filePath("released"))=="False");
        const auto relock=[&] {
            lfs("Lock-6"); type("input-path","take.bin"); confirm(); confirm();
            check(QFile::remove(home.filePath("released")));
        };
        relock();
        lfs("List-5"); confirm(); click("pick-lfsUnlock-0"); click("toggle-force");
        confirm(); check(work.context()["text"].toString().contains("Force release"));
        confirm(); check(contents(home.filePath("released"))=="True");
        relock();
        lfs("List-5"); click("toggle-mine"); confirm(); click("pick-releaseMine-0"); wait();
        check(work.context()["owned"].toList().size()==1); confirm();
        check(contents(home.filePath("released"))=="False");
        server.closeWriteChannel(); check(server.waitForFinished(3000));
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="tools") {
        const auto helper=home.filePath("record args");
        const auto trace=home.filePath("received");
        save(helper,"#!/bin/sh\n{ pwd; printf '%s\\n' \"$@\"; } > \"$HOME/received\"\n");
        check(QFile::setPermissions(helper,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
        settings();
        click("settings-Tools");
        const auto gitPath=QStandardPaths::findExecutable("git");
        browse("browse-gitProgram",gitPath);
        check(item("preference-gitProgram")->property("text")==gitPath);
        click("resetGit");
        check(item("preference-gitProgram")->property("text").toString().isEmpty());
        choose("choose-terminalPreset","Konsole");
        check(item("preference-terminalArgs")->property("text")=="--workdir {repo}");
        browse("browse-terminal",{});
        check(item("preference-terminal")->property("text")=="konsole");
        click("preference-terminal");
        QTest::keyClick(active,Qt::Key_A,Qt::ControlModifier);
        QTest::keyClick(active,Qt::Key_Backspace);
        check(item("choose-terminalPreset")->property("value")=="Automatic");
        check(item("preference-terminalArgs")->property("readOnly").toBool());
        check(item("preference-terminalArgs")->property("text").toString().isEmpty());
        if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
            active->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/automatic-terminal.png");
        browse("browse-terminal",helper);
        check(item("preference-terminalArgs")->property("text").toString().isEmpty());
        type("preference-terminalArgs","--path {repo} \"a b\"");
        browse("browse-difftool",helper);
        type("preference-diffArgs","--right {right} --left {left}");
        choose("choose-mergeMode","Custom");
        browse("browse-mergeProgram",helper);
        type("preference-mergeArgs","{local} {remote} {merged}");
        closeSettings();
        check(work.prefs()["mergeProgram"]==helper && work.prefs()["difftool"]==helper);
        click("projectTools"); click("menu-Open terminal");
        check(QTest::qWaitFor([&]{return QFileInfo(trace).size()>0;}));
        check(contents(trace)==root.toUtf8()+"\n--path\n"+root.toUtf8()+"\na b\n");
        check(QFile::remove(trace));
        settings(); click("settings-Git"); choose("gitKey","gpg.program");
        browse("browseGitValue",helper);
        check(item("gitValue")->property("text")==helper && git({"config","--global","--get","gpg.program"},true).isEmpty());
        click("reviewGit"); click("applyGit"); wait();
        check(git({"config","--global","--get","gpg.program"}).trimmed()==helper.toUtf8());
        click("settings-Actions");
        for (const auto &name : QStringList{"public","private"}) {
            click("add-actions"); type("collectionName","Create "+name);
            browse("browseAction",helper);
            type("collectionBody","create\n--"+name+"\n{repo}\n{value1}");
            click("addInput");
            type("inputLabel-0","Project name");
        }
        click("up-actions");
        check(item("collectionName")->property("text")=="Create private");
        click("down-actions");
        check(!visibleChild(active->contentItem(),"down-actions")->isEnabled());
        closeSettings();
        const auto original=work.prefs()["actions"].toList();
        check(original.size()==2 && original[0].toMap()["uid"]!=original[1].toMap()["uid"]);
        const auto run=[&](bool second) {
            click("command-actions");
            item("pickerRows");
            if (second) QTest::keyClick(window,Qt::Key_Down);
            QTest::keyClick(window,Qt::Key_Return);
            type("input-value1","Test {branch} ; literal");
            check(item("actionPreview")->property("text").toString().contains("Test {branch} ; literal"));
            shot(second?"private-review":"public-review");
            click("confirmCommand"); wait();
            check(QTest::qWaitFor([&]{return QFileInfo(trace).size()>0;}));
            check(contents(trace)==root.toUtf8()+"\ncreate\n--"+(second?"private":"public")+"\n"+root.toUtf8()+"\nTest {branch} ; literal\n");
            check(QFile::remove(trace));
        };
        run(false); run(true);
        settings(); click("settings-Actions"); click("remove-actions"); closeSettings(false);
        check(work.prefs()["actions"].toList()==original);
        settings(); click("repositorySettings"); click("settings-Actions");
        click("down-actions"); click("up-actions"); click("actionWait"); browse("browseAction",helper);
        closeSettings();
        check(!work.prefs()["actions"].toList().first().toMap()["wait"].toBool());
        run(false);
        check(work.notice().contains("independently"));
        const auto linked=home.filePath("linked");
        git({"worktree","add","-qb","dev",linked});
        browser.open(linked); wait();
        check(work.prefs()["actions"].toList()==original);
        click("tab-0"); wait();
        settings(); click("repositorySettings"); click("settings-Actions");
        click("remove-actions"); click("remove-actions"); closeSettings();
        check(work.prefs()["actions"].toList().isEmpty());
        settings(); click("repositorySettings"); click("settings-Actions");
        click("inheritActions"); closeSettings();
        check(work.prefs()["actions"].toList()==original);
        settings(); click("settings-Actions"); click("remove-actions"); closeSettings();
        check(work.prefs()["actions"].toList().size()==1);
        // Project files for one editor cannot exhaust another editor's menu.
        check(QFile::copy(helper,home.filePath("code")));
        check(QFile::copy(helper,home.filePath("kdevelop")));
        const auto oldPath=qgetenv("PATH");
        qputenv("PATH",home.path().toUtf8()+":"+oldPath);
        QStringList codeProjects;
        for (int i=0;i<13;++i) {
            const auto name=QString("audio-%1.code-workspace").arg(i,2,10,QChar('0'));
            save(name,"{}");
            codeProjects<<name;
        }
        save("z.kdev4","");
        QSignalSpy destinations(&work,&Workspace::destinationsReady);
        work.loadDestinations(false);
        check(QTest::qWaitFor([&]{return !destinations.isEmpty();}));
        qputenv("PATH",oldPath);
        QMap<QString,QStringList> projects;
        for (const auto &entry : destinations.first().first().toMap()["editors"].toList()) {
            const auto tool=entry.toMap();
            projects[tool["program"].toString()]=tool["projects"].toStringList();
        }
        check(projects["code"]==codeProjects.first(12));
        check(projects["kdevelop"]==QStringList{"z.kdev4"});
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="navigation") {
        const auto base=browser.head();
        const auto linked=home.filePath("Linked");
        git({"worktree","add","-qb","side",linked});
        git({"tag","-a","v1","-m","Base"});
        git({"mv","score.txt","new score.txt"});
        git({"commit","-qm","Rename score"});
        save(linked+"/score.txt","other\n");
        git({"-C",linked,"commit","-qam","Side work"});
        browser.refresh(); wait();
        const auto top=browser.head();
        const auto side=QString::fromLatin1(git({"rev-parse","side"}).trimmed());
        browser.reveal(top); wait();
        check(browser.commit()["id"]==top);
        menu("nav-heads/master","Include in history"); wait();
        check(browser.history()->rowCount()==2 && browser.filters().contains("heads/master"));
        menu("nav-heads/side","Exclude from history"); wait();
        check(browser.history()->rowCount()==1 && browser.commit()["id"]==top);
        QTest::keyClick(window,Qt::Key_F,Qt::ControlModifier|Qt::ShiftModifier);
        type("input-query","Side work"); choose("choice-scope","All refs"); click("confirmCommand"); wait();
        check(browser.commit()["id"]==side);
        browser.clearSearch(); wait();
        check(browser.filters().size()==2 && browser.commit()["id"]==top);
        shot("filters");
        click("resetFilter"); wait();
        check(browser.history()->rowCount()==3);
        browser.reveal(top); wait(); click("revisionFiles"); wait();
        check(browser.revision()["items"].toList().size()==1);
        browser.readFile("new score.txt",false); wait();
        click("followRenames"); wait();
        check(browser.history()->rowCount()==2);
        check(browser.history()->row(1)["fileAtCommit"]=="score.txt");
        menu("revision-1","Open score.txt"); wait();
        check(browser.revision()["content"]=="first\n");
        QTest::keyClick(window,Qt::Key_Escape);
        browser.clearSearch(); wait();
        check(browser.commit()["id"]==top);
        menu("nav-heads/side","Mark as comparison base");
        menu("nav-heads/master","Compare with side");
        click("confirmCommand"); wait();
        check(browser.comparisonBase()==side && browser.commit()["id"]==top);
        click("compareCommits"); wait();
        check(browser.range()["common"].toStringList().contains(base));
        check(browser.range()["left"]=="1" && browser.range()["right"]=="1");
        check(item("rangeCommits")->property("count")==2);
        shot("range");
        git({"-C",linked,"commit","--allow-empty","-qm","Advance"});
        browser.refresh(); wait();
        check(browser.comparisonBase()==side && browser.commit()["id"]==top);
        click("swapComparison"); wait();
        check(browser.comparisonBase()==top && browser.commit()["id"]==side);
        browser.compareTo(""); wait();
        browser.reveal(top); wait();
        click("revisionFiles"); wait(); click("detachFiles");
        auto *snapshot=window->findChild<QQuickWindow *>("snapshotWindow");
        check(snapshot && QTest::qWaitForWindowExposed(snapshot));
        auto &copy=*snapshot->property("browser").value<Browser *>();
        check(QTest::qWaitFor([&]{return !copy.revision()["items"].toList().isEmpty();}));
        browser.reveal(base); wait();
        check(copy.commit()["id"]==top && copy.revision()["items"].toList().first().toMap()["name"]=="new score.txt");
        snapshot->close(); QTest::qWait(80);
        const auto alias=home.filePath("alias");
        check(QFile::link(linked,alias));
        QMimeData paths;
        paths.setUrls({QUrl::fromLocalFile(linked+"/score.txt"),QUrl::fromLocalFile(root),
                       QUrl::fromLocalFile(alias),QUrl::fromLocalFile(home.filePath("gone")),QUrl("https://example.invalid")});
        const QPoint p=window->contentItem()->boundingRect().center().toPoint();
        QDragEnterEvent enter(QPointF(p),Qt::CopyAction,&paths,Qt::LeftButton,{});
        QGuiApplication::sendEvent(window,&enter);
        QDropEvent drop(p,Qt::CopyAction,&paths,Qt::LeftButton,{});
        QGuiApplication::sendEvent(window,&drop); wait();
        check(drop.isAccepted() && browser.dropFailures().size()==2);
        check(browser.tabs()==QStringList({root,linked}) && work.root()==linked);
        const auto first=item("tab-0")->mapToScene({45,15}).toPoint();
        const auto last=item("tab-1")->mapToScene({70,15}).toPoint();
        QTest::mousePress(window,Qt::LeftButton,{},first);
        QTest::mouseMove(window,first+QPoint(35,0)); QTest::mouseMove(window,last);
        QTest::mouseRelease(window,Qt::LeftButton,{},last); wait();
        check(browser.tabs()==QStringList({linked,root}) && browser.current()==0 && work.root()==linked);
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="changes") {
        click("changesPage"); wait();
        work.setDraft("Empty snapshot");
        click("commitOptions"); wait();
        click("toggle-option"); choose("choice-extra","Do not sign"); click("confirmCommand"); wait();
        check(git({"log","-1","--format=%s"})=="Empty snapshot\n");
        check(git({"rev-parse","HEAD^{tree}"})==git({"rev-parse","HEAD~^{tree}"}));
        save("score.txt","before stash\n"); git({"add","score.txt"}); save("score.txt","after stash\n");
        work.refresh(); wait();
        click("command-stash"); wait(); click("toggle-keep"); click("confirmCommand"); wait();
        check(contents("score.txt")=="before stash\n" && git({"show",":score.txt"})=="before stash\n");
        git({"restore","--staged","--worktree","--source=HEAD","score.txt"});
        click("stashesPage"); wait(); click("stash-0"); wait();
        click("operation-apply"); click("toggle-option"); click("confirmCommand"); wait();
        check(contents("score.txt")=="after stash\n" && git({"show",":score.txt"})=="before stash\n");
        check(!git({"stash","list"}).isEmpty());
        git({"restore","--staged","--worktree","--source=HEAD","score.txt"});
        if (work.section()!="stashes") { click("stashesPage"); wait(); }
        work.refresh(); wait();
        click("stash-0"); wait(); click("operation-pop"); click("toggle-option"); click("confirmCommand"); wait();
        check(git({"stash","list"}).isEmpty() && git({"show",":score.txt"})=="before stash\n");
        click("changesPage"); wait();
        const auto patch=home.filePath("index.patch");
        save(patch,git({"diff","--cached"}));
        git({"restore","--staged","--worktree","--source=HEAD","score.txt"});
        work.refresh(); wait();
        const auto review=[&]{
            click("command-patch"); wait(); type("input-file",patch);
            choose("choice-destination","Index"); click("confirmCommand"); wait();
            check(work.context()["text"].toString().contains("score.txt"));
        };
        review();
        shot("patch-review");
        save(patch,contents(patch).replace("before stash","unexpected"));
        click("confirmCommand"); wait(true);
        check(git({"diff","--cached"}).isEmpty()); work.clearNotice();
        review(); click("confirmCommand"); wait();
        check(git({"show",":score.txt"})=="unexpected\n" && contents("score.txt")=="first\n");
        git({"restore","--staged","--","score.txt"});
        check(QDir().mkdir("samples"));
        save("samples/a[1].dat","1\n"); save("samples/b.dat","2\n");
        work.refresh(); wait(); click("path-0"); wait();
        click("operation-ignore"); choose("choice-type","Directory"); click("toggle-local");
        click("confirmCommand"); wait();
        check(work.context()["text"].toString().contains("samples/b.dat"));
        shot("ignore-review");
        click("confirmCommand"); wait();
        check(git({"check-ignore","samples/b.dat"})=="samples/b.dat\n" && !QFile::exists(".gitignore"));
        save("keep.txt","safe\n");
        work.refresh(); wait();
        menu("path-0","Move untracked file to Trash…"); QTest::keyClick(window,Qt::Key_Escape);
        check(contents("keep.txt")=="safe\n");
        const auto hook=".git/hooks/pre-commit";
        save(hook,"#!/bin/sh\necho 'Hook blocked this commit' >&2\nexit 1\n");
        check(QFile::setPermissions(hook,QFile::ReadOwner|QFile::ExeOwner));
        work.run("stageAll"); wait(); work.setDraft("Keep this message");
        click("commit"); wait(true);
        check(work.draft()=="Keep this message" && work.error().contains("Hook blocked"));
        check(QFile::remove(hook)); work.clearNotice();
        click("commit"); wait();
        check(git({"log","-1","--format=%s"})=="Keep this message\n");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="integration") {
        const auto id=[&](QString name="HEAD") { return QString::fromLatin1(git({"rev-parse",name}).trimmed()); };
        const auto base=id();
        git({"switch","-qc","topic"});
        save("score.txt","first\nsecond\n"); git({"commit","-qam","Second"});
        const auto one=id();
        save("score.txt","first\nsecond\nthird\n"); git({"commit","-qam","Third"});
        const auto two=id();
        git({"switch","-q","master"}); browser.refresh(); wait();
        const auto confirm=[&](bool failure=false) {click("confirmCommand"); wait(failure);};
        menu("nav-heads/topic","Create branch here…"); wait(); type("input-value","copy");
        click("toggle-switchAfter"); confirm();
        check(id("copy")==two && id()==base && contents("score.txt")=="first\n");
        menu("nav-heads/topic","Create tag here…"); wait(); type("input-value","release");
        choose("choice-type","Annotated"); type("area-message","Release notes"); confirm();
        check(id("release^{}")==two && git({"cat-file","-t","release"})=="tag\n" &&
              git({"cat-file","-p","release"}).contains("Release notes"));
        menu("nav-heads/master","Create tag here…"); wait(); type("input-value","light"); confirm();
        check(id("light")==base);
        menu("nav-heads/copy","Branch description…"); wait(); type("area-value","For later"); confirm();
        check(git({"config","branch.copy.description"}).trimmed()=="For later");
        menu("nav-heads/copy","Branch description…"); wait(); QTest::keyClick(window,Qt::Key_Escape); QTest::qWait(250);
        check(git({"config","branch.copy.description"}).trimmed()=="For later");
        menu("nav-heads/copy","Branch description…"); wait(); click("area-value");
        QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier); QTest::keyClick(window,Qt::Key_Backspace); confirm();
        check(git({"config","branch.copy.description"},true).isEmpty());
        menu("nav-heads/copy","Reset branch…"); wait();
        choose("choice-tip","heads/master   "+base.left(10)); confirm(); confirm();
        check(id("copy")==base && git({"write-tree"}).trimmed()==id("master^{tree}").toLatin1());
        const auto range=[&](QString label) {
            browser.reveal(browser.head()); wait(); QTest::qWait(200);
            click("revision-0"); wait();
            auto *row=item("revision-1");
            QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,row->mapToScene(row->boundingRect().center()).toPoint());
            wait(); menu("revision-1",label+" 2 commits…"); wait();
        };
        range("Cherry-pick");
        const auto order=item("area-order")->property("text").toString();
        check(order.startsWith(one) && order.contains(two)); shot("pick"); confirm();
        check(id("HEAD^{tree}")==id("topic^{tree}") && id("HEAD~2")==base);
        range("Revert"); confirm();
        check(id("HEAD^{tree}")==id("master~4^{tree}") && id("HEAD~4")==base);
        git({"reset","--hard",base}); browser.refresh(); wait();
        menu("nav-heads/topic","Merge into current branch…"); wait();
        choose("choice-policy","Merge commit"); type("area-message","Reviewed merge"); shot("merge"); confirm();
        const auto merged=id();
        check(id("HEAD^1")==base && id("HEAD^2")==two && git({"log","-1","--format=%s"})=="Reviewed merge\n");
        browser.reveal(merged); wait();
        menu("revision-0","Revert commit…"); wait();
        choose("choice-mainline","1"); confirm(); check(id("HEAD^{tree}")==id("copy^{tree}"));
        save("local","user file"); browser.refresh(); wait();
        menu("nav-heads/topic","Switch to this branch…"); wait();
        choose("choice-changes","Stash and reapply"); confirm();
        check(id()==two && contents("local")=="user file" && git({"stash","list"}).isEmpty());
        save("score.txt","uncommitted"); browser.refresh(); wait();
        menu("nav-heads/copy","Switch to this branch…"); wait();
        choose("choice-changes","Leave stashed"); confirm();
        check(id()==base && !QFileInfo::exists("local") && git({"stash","list"}).contains("Refspec"));
        menu("nav-heads/topic","Merge into current branch…"); wait(); choose("choice-policy","Squash"); confirm();
        check(id()==base && git({"write-tree"}).trimmed()==id("topic^{tree}").toLatin1());
        git({"commit","-qm","Squashed"}); browser.refresh(); wait(); browser.reveal(browser.head()); wait();
        save("score.txt","partial"); git({"add","score.txt"}); save("score.txt","more");
        menu("revision-1","Reset to this commit…"); wait(); choose("choice-extra","hard"); confirm();
        click("toggle-confirmLoss"); save("score.txt","keep this"); confirm(true);
        check(contents("score.txt")=="keep this" && git({"show",":score.txt"})=="partial" && id()!=base);
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="linked") {
        const auto confirm=[&](bool fail=false){ click("confirmCommand"); wait(fail); };
        const auto refresh=[&]{browser.refresh(); wait(); QTest::qWait(230);};
        const auto tip=browser.head();
        git({"branch","available"});
        refresh(); browser.disclose("worktrees",true);
        for (const auto &mode : QStringList{"Existing branch","New branch","Detached"}) {
            menu("revision-0","Add worktree here…"); wait(); choose("choice-mode",mode);
            if (mode=="New branch") type("input-branch","created");
            const auto path=home.filePath(mode);
            type("input-value",path); confirm();
            check(git({"-C",path,"rev-parse","HEAD"}).trimmed()==tip.toLatin1());
            check(git({"-C",path,"branch","--show-current"}).trimmed()==
                  (mode=="Detached"?"":mode=="New branch"?"created":"available"));
            check(git({"worktree","list","--porcelain"}).contains(path.toUtf8()));
        }
        const auto path=home.filePath("New branch");
        const auto row="nav-worktrees/"+path;
        refresh();
        menu(row,"Lock worktree…"); wait(); type("input-value","Keep local"); confirm();
        const auto locks=git({"worktree","list","--porcelain"});
        check(locks.count("locked ")==1 && locks.contains("locked Keep local"));
        refresh(); menu(row,"Unlock worktree…"); wait();
        git({"worktree","unlock",path}); git({"worktree","lock","--reason","Replacement",path}); confirm(true);
        check(git({"worktree","list","--porcelain"}).contains("locked Replacement"));
        work.clearNotice(); refresh(); menu(row,"Unlock worktree…"); wait(); confirm();
        check(!git({"worktree","list","--porcelain"}).contains("locked "));
        refresh(); menu(row,"Remove worktree…"); wait();
        save(path+"/score.txt","after review"); confirm(true);
        check(contents(path+"/score.txt")=="after review" && git({"worktree","list","--porcelain"}).contains(path.toUtf8()));
        git({"-C",path,"restore","score.txt"}); work.clearNotice(); refresh(); menu(row,"Remove worktree…"); wait(); confirm();
        check(!QFileInfo::exists(path) && !git({"worktree","list","--porcelain"}).contains(path.toUtf8()) &&
              git({"rev-parse","created"}).trimmed()==tip.toLatin1());
        const auto kept=home.filePath("Existing branch"), expired=home.filePath("Detached");
        git({"worktree","lock",kept});
        check(QDir(expired).removeRecursively() && QDir().rename(kept,kept+" offline"));
        git({"config","gc.worktreePruneExpire","now"});
        refresh(); menu("nav-worktrees","Prune expired registrations…"); wait(); confirm();
        const auto remaining=git({"worktree","list","--porcelain"});
        check(remaining.contains(kept.toUtf8()) && !remaining.contains(expired.toUtf8()));
        click("repositoryMenu"); click("menu-Contributors"); wait();
        check(work.context()["text"].toString().isEmpty());
        type("input-since","1990-01-01"); type("input-until","2099-01-01"); confirm();
        check(work.context()["text"].toString().startsWith("1 non-merge commits"));
        type("input-until","1991-01-01"); confirm();
        check(work.context()["text"].toString().startsWith("0 non-merge commits")); shot("stats");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="modules") {
        const auto child=home.filePath("child");
        const auto leaf=home.filePath("leaf");
        git({"clone","-q",root,child}); git({"clone","-q",root,leaf});
        git({"-C",child,"config","user.email","child@example.invalid"});
        git({"-C",child,"config","user.name","Child"});
        git({"-C",child,"-c","protocol.file.allow=always","submodule","add","-q",leaf,"nested"});
        git({"-C",child,"commit","-qm","Add nested"});
        const auto first=git({"-C",child,"rev-parse","HEAD"}).trimmed();
        const auto refresh=[&]{ browser.refresh(); wait(); QTest::qWait(225); };
        const auto confirm=[&](bool failure=false){click("confirmCommand"); wait(failure);};
        const auto group=QString("nav-submodules");
        auto row=group+"/vendor/child";
        browser.disclose("submodules",true); QTest::qWait(200);
        menu(group,"Add submodule…"); wait(); type("input-value",child); type("input-extra","vendor/child");
        type("input-message","master"); confirm();
        check(git({"ls-files","--stage","vendor/child"}).startsWith("160000 "+first) &&
              git({"config","-f",".gitmodules","submodule.vendor/child.branch"})=="master\n");
        git({"commit","-qm","Add vendor"}); refresh();
        const auto address=QString("submodule.vendor/child.url");
        git({"remote","add","origin",home.filePath("parent")});
        menu(row,"Change module URL…"); wait(); type("input-value","../child"); confirm();
        check(git({"config","-f",".gitmodules",address})=="../child\n" && git({"config",address}).trimmed()==child.toUtf8());
        refresh(); menu(row,"Sync local URL…"); wait();
        check(work.context()["resolved"]==child);
        git({"config",address,"override"}); confirm(true);
        check(git({"config",address})=="override\n"); work.clearNotice(); refresh();
        menu(row,"Sync local URL…"); wait(); confirm();
        check(git({"config",address}).trimmed()==child.toUtf8());
        refresh(); menu(row,"Set tracked branch…"); wait(); click("input-value");
        QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier); QTest::keyClick(window,Qt::Key_Backspace); confirm();
        check(git({"config","-f",".gitmodules","submodule.vendor/child.branch"},true).isEmpty());
        git({"commit","-qam","Update module metadata"}); refresh();
        menu(row,"Update submodule…"); wait(); click("toggle-option"); confirm();
        check(QFileInfo::exists("vendor/child/nested/.git"));
        save(child+"/score.txt","child change"); git({"-C",child,"commit","-qam","Change child"});
        git({"-C","vendor/child","pull","--ff-only"}); git({"add","vendor/child"}); git({"commit","-qm","Advance pointer"});
        const auto moved=git({"-C",child,"rev-parse","HEAD"}).trimmed();
        const auto review=[&](int side,const QString &expected) {
            refresh(); browser.reveal(browser.head()); wait(); click("revision-0"); wait();
            auto *paths=item("changes");
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,paths->mapToScene(QPointF(66,14)).toPoint()); wait();
            check(browser.media()["type"]=="gitlink" &&
                  item("linkCommits-"+QString::number(side))->property("text").toString().contains(expected));
        };
        review(1,"Change child"); shot("gitlink");
        git({"-C","vendor/child","checkout","-q",QString::fromLatin1(first)});
        git({"commit","-qam","Reverse pointer"}); review(0,"Change child");
        check(git({"-C","vendor/child","rev-parse","HEAD"}).trimmed()!=moved);
        menu(row,"Pointer history"); wait();
        check(browser.history()->rowCount()==git({"rev-list","HEAD","--","vendor/child"}).count('\n'));
        browser.search("",""); wait(); refresh();
        save("vendor/child/local","retain"); menu(row,"Move submodule…"); wait(true);
        check(contents("vendor/child/local")=="retain" && QFile::remove("vendor/child/local"));
        work.clearNotice(); refresh(); menu(row,"Move submodule…"); wait(); type("input-value","moved"); confirm();
        check(!QFileInfo::exists("vendor/child") && git({"ls-files","-s","moved"}).startsWith("160000 "+first) &&
              git({"-C","moved","rev-parse","HEAD"}).trimmed()==first);
        git({"commit","-qm","Move module"}); row=group+"/moved"; refresh();
        const auto before=contents(".gitmodules");
        menu(row,"Deinitialize submodule…"); wait(); confirm();
        check(!QFileInfo::exists("moved/.git") && git({"ls-files","-s","moved"}).startsWith("160000 "+first) &&
              contents(".gitmodules")==before && git({"config",address},true).isEmpty());
        save("score.txt","unrelated"); git({"add","score.txt"}); refresh();
        menu(row,"Remove submodule…"); wait(); confirm();
        check(git({"ls-files","moved"}).isEmpty() && git({"show",":score.txt"})=="unrelated" &&
              git({"diff","--cached","--name-status"}).contains("D\tmoved"));
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="remotes") {
        const auto upstream=home.filePath("Upstream"), fork=home.filePath("Fork");
        const auto base=browser.head().toLatin1();
        const auto refresh=[&] {browser.refresh(); wait(); QTest::qWait(150);};
        const auto confirm=[&](bool failure=false){click("confirmCommand"); wait(failure);};
        git({"clone","-q","--bare",root,upstream});
        git({"clone","-q","--bare",root,fork});
        menu("nav-remotes","Add remote…"); wait(); type("input-extra",fork); type("input-push",upstream);
        click("toggle-option"); confirm();
        check(git({"remote","get-url","origin"}).trimmed()==fork.toUtf8() &&
              git({"remote","get-url","--push","origin"}).trimmed()==upstream.toUtf8() &&
              git({"rev-parse","origin/master"}).trimmed()==base);
        git({"branch","copy","master"}); refresh();
        menu("nav-heads/copy","Set upstream…"); wait(); choose("choice-value","refs/remotes/origin/master"); confirm();
        check(git({"config","branch.copy.remote"})=="origin\n" && git({"config","branch.copy.merge"})=="refs/heads/master\n");
        menu("nav-remote/origin","Edit remote…"); wait();
        type("input-name","team"); type("area-value",upstream+"\n"+fork);
        type("area-push",fork+"\n"+upstream); shot("edit-remote"); confirm();
        check(git({"config","--get-all","remote.team.url"})==(upstream+"\n"+fork+"\n").toUtf8() &&
              git({"config","--get-all","remote.team.pushurl"})==(fork+"\n"+upstream+"\n").toUtf8() &&
              git({"config","branch.copy.remote"})=="team\n" && git({"rev-parse","team/master"}).trimmed()==base);
        refresh();
        menu("nav-remote/team","Change push URL…"); wait(); type("area-value",fork); confirm();
        check(git({"remote","get-url","--push","team"}).trimmed()==fork.toUtf8());
        menu("nav-remote/team","Change push URL…"); wait(); click("area-value");
        QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier); QTest::keyClick(window,Qt::Key_Backspace); confirm();
        check(git({"remote","get-url","--push","team"}).trimmed()==upstream.toUtf8());
        git({"remote","add","origin",fork}); git({"fetch","-q","origin"});
        git({"branch","--set-upstream-to=team/master","master"}); git({"config","branch.master.pushRemote","origin"});
        save("score.txt","update"); git({"commit","-qam","Update"});
        git({"push","-q",upstream,"HEAD:master"}); git({"push","-q",fork,"HEAD:master"});
        git({"config","remote.origin.skipFetchAll","true"}); refresh();
        click("command-fetch"); wait(); click("toggle-allRemotes"); confirm();
        const auto head=git({"rev-parse","HEAD"});
        check(git({"rev-parse","team/master"})==head && git({"rev-parse","origin/master"}).trimmed()==base);
        refresh(); menu("nav-heads/copy","Fast-forward to upstream…"); wait(); confirm();
        check(git({"rev-parse","copy"})==head && git({"rev-parse","HEAD"})==head);
        menu("nav-heads/copy","Set upstream…"); wait(); click("toggle-option"); confirm();
        check(git({"config","branch.copy.remote"},true).isEmpty() && git({"config","branch.copy.merge"},true).isEmpty());
        git({"update-ref","refs/remotes/team/gone","HEAD"}); refresh();
        menu("nav-remote/team","Review stale tracking refs…"); wait();
        git({"update-ref","refs/remotes/team/later","HEAD"}); confirm(true);
        check(git({"rev-parse","team/gone"})==head); work.clearNotice(); refresh();
        menu("nav-remote/team","Review stale tracking refs…"); wait(); confirm();
        check(git({"branch","-r","--list","team/gone","team/later"}).isEmpty() && git({"rev-parse","team/master"})==head);
        settings(); click("repositorySettings"); click("settings-General");
        choose("choose-fetchRemote","team"); closeSettings();
        click("command-fetch"); wait(); click("toggle-allRemotes"); check(item("choice-value")->property("value")=="team"); click("syncCancel");
        click("command-pull"); wait(); check(item("choice-value")->property("value")=="team"); click("syncCancel");
        click("command-push"); wait(); check(item("choice-value")->property("value")=="origin"); click("syncCancel");
        git({"config","remote.origin.push","refs/heads/master:refs/heads/publish"});
        git({"update-ref","refs/remotes/origin/publish","HEAD"}); refresh();
        click("command-push"); wait();
        check(item("choice-value")->property("value")=="origin" && item("syncDestination")->property("value")=="publish");
        click("syncCancel");
        git({"config","--unset","remote.origin.push"});
        settings(); click("repositorySettings"); click("settings-General"); choose("choose-pullMethod","Rebase"); closeSettings();
        click("command-pull"); wait(); check(item("syncMethod")->property("value")=="Rebase"); click("syncCancel");
        menu("nav-remote/team","Remove remote…"); wait();
        git({"update-ref","refs/remotes/team/changed","HEAD"}); confirm(true);
        check(git({"remote"}).contains("team")); work.clearNotice(); refresh();
        menu("nav-remote/team","Remove remote…"); wait(); confirm();
        check(git({"remote"})=="origin\n" && git({"rev-parse","origin/master"}).trimmed()==base &&
              git({"for-each-ref","refs/remotes/team"}).isEmpty());
        menu("nav-remotes","Add remote…"); wait(); type("input-value","missing"); type("input-extra",home.filePath("absent"));
        click("toggle-option"); confirm(true);
        check(git({"remote"}).contains("missing") && work.incidents()[root].toMap()["remote"]=="missing");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="appearance") {
        const auto date=[&] {return item("historyDate-0")->property("text").toString();};
        const auto original=date();
        settings(); click("settings-General");
        check(item("choose-timeStyle")->property("value")=="Date");
        check(item("choose-pullMethod")->property("placeholder")=="Last used per repository");
        choose("choose-timeStyle","Date and time"); closeSettings();
        const auto longDate=date();
        check(longDate.contains(':') && longDate!=original);
        settings(); click("repositorySettings"); click("settings-General");
        click("setting-clock12"); closeSettings();
        check(date().endsWith("AM") || date().endsWith("PM"));
        settings(); click("repositorySettings"); click("settings-General");
        click("inherit-clock12"); closeSettings(); check(date()==longDate);
        settings(); click("settings-General"); choose("choose-timeStyle","Relative"); closeSettings();
        check(date()=="Now" || date().contains("min ago"));
        settings(); click("settings-General"); choose("choose-timeStyle","Regional"); type("preference-region","en_US"); closeSettings();
        check(!date().isEmpty() && !date().contains("ago"));
        settings(); click("settings-General"); choose("choose-timeStyle","Date"); closeSettings(); check(date()==original);
        const auto pullTint=[&]{return item("command-pullLens")->property("tint").value<QColor>();};
        const auto originalLight=pullTint();
        settings(); click("settings-Appearance");
        type("color-pullLight","#xyz"); click("saveSettings");
        check(active->isVisible() && active->property("invalid").toString().contains("RRGGBB"));
        type("color-pullLight","#00cc88");
        check(item("sample-pullLightLens")->property("tint").value<QColor>()==QColor("#00cc88"));
        closeSettings(false); check(pullTint()==originalLight);
        settings(); click("settings-Appearance");
        type("color-pullLight","#00cc88"); closeSettings();
        check(pullTint()==QColor("#00cc88"));
        settings(); click("repositorySettings"); click("settings-Appearance");
        type("color-pullLight","#ff8c11"); closeSettings(); check(pullTint()==QColor("#ff8c11"));
        settings(); click("repositorySettings"); click("settings-Appearance");
        click("reset-pullLight"); closeSettings(); check(pullTint()==QColor("#00cc88"));
        settings(); click("settings-Appearance"); click("reset-pullLight"); closeSettings();
        check(pullTint()==originalLight);
        const auto theme=home.filePath("colors.json");
        const auto importTheme=[&](const QByteArray &json){
            save(theme,json); browse("importProfile",theme);
            check(QTest::qWaitFor([&]{ return active->property("profileRequest").toInt()<0; }));
        };
        settings(); click("settings-Appearance");
        importTheme(R"({"BasicColors":{"Window":"#222222","FG1":"#222222"}})");
        check(!active->property("contrast").toString().isEmpty()); click("resetImport");
        importTheme(R"({"BasicColors":{"Window":"#131820","Unknown":"#b0b0b0"},"GraphColors":["#51bdbb"],"GraphPenThickness":3})");
        check(active->property("imported").toString().contains("Unknown") && item("themePreview"));
        if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
            active->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/preview.png");
        browse("importProfile",""); closeSettings();
        check(QFile::remove(theme) && work.prefs()["themeOverrides"].toMap()["pen"].toInt()==3);
        settings(); click("settings-Appearance"); click("resetImport"); closeSettings(false);
        check(work.prefs()["themeOverrides"].toMap()["pen"].toInt()==3);
        settings(); click("settings-Appearance"); click("resetImport");
        importTheme("{"); check(!active->property("invalid").toString().isEmpty()); closeSettings(false);
        save("score.txt",QByteArray("tab\t  value\n").repeated(120)); git({"commit","-qam","Mixed columns"}); browser.refresh(); wait();
        browser.reveal(browser.head()); wait();
        auto *paths=item("changes");
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,paths->mapToScene(QPointF(66,14)).toPoint()); wait();
#ifdef Q_OS_MACOS
        const QString uiFont="Helvetica Neue",codeFont="Monaco";
#else
        const QString uiFont="DejaVu Sans",codeFont="Liberation Mono";
#endif
        for (int size : {12,16}) {
            settings(); click("settings-Appearance"); if (size==12) click("resetImport");
            choose("choose-finish",size==12?"Blue steel":"Bronze");
            type("preference-uiFont",uiFont); type("preference-uiSize",QString::number(size));
            if (size==12) click("setting-hideRails");
            click("settings-Comparison"); type("preference-codeFont",codeFont);
            type("preference-tabWidth",size==12?"2":"8"); type("preference-fontSize",size==12?"10":"25");
            if (size==16) click("setting-split");
            closeSettings();
            check(work.prefs()["uiSize"].toInt()==size && work.prefs()["uiFont"]==uiFont);
            if (!browser.media().isEmpty() || browser.file()<0) browser.compare(0);
            wait(); QTest::qWait(260);
            auto *line=item("diffText-1");
            const auto font=line->property("font").value<QFont>();
            check(font.family()==codeFont && font.pixelSize()==(size==12?10:25));
            check(qAbs(line->property("tabStopDistance").toReal()-QFontMetricsF(font).horizontalAdvance(' ')*(size==12?2:8))<1.0);
            auto *rail=item("diffRail");
            auto *grip=visibleChild(rail,"scrollRail");
            check(grip && rail->property("fade").toBool());
            const auto width=rail->width();
            QTest::mouseMove(window,{5,5}); QTest::qWait(1300); check(grip->opacity()<0.1);
            auto *glass=item("mapGlass");
            const auto over=glass->mapToScene(glass->boundingRect().center()).toPoint();
            QTest::mouseMove(window,over); QTest::qWait(260);
            check(grip->opacity()>0.95 && rail->width()==width);
            QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,over);
            QTest::mouseMove(window,over+QPoint(0,28));
            check(grip->property("pressed").toBool() && rail->property("offset").toReal()>0);
            check(glass->mapToScene(glass->boundingRect().center()).y()>over.y()+1);
            QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,over+QPoint(0,28));
            check(!grip->property("pressed").toBool() && width==rail->width());
            shot("size-"+QString::number(size));
        }
        click("revisionFiles"); wait(); click("treeFile-score.txt"); wait();
        auto *reader=item("revisionReader")->property("editor").value<QQuickItem *>();
        check(reader && reader->property("font").value<QFont>().family()==codeFont);
        check(reader->property("text").toString().startsWith("tab\t  value"));
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="destinations") {
        const auto directory=home.filePath("Projects/Local Projects");
        const auto path=directory+"/Clone";
        check(QDir().mkpath(directory));
        git({"tag","-am","First release","release"});
        save("score.txt","next"); git({"commit","-qam","Next"}); browser.refresh(); wait();
        browser.disclose("tags",true);
        menu("revision-0","Save archive…"); browse("","","revisionSave");
        for (const auto &row : QStringList{"nav-tags/release","revision-0"}) {
            const auto ref=row.startsWith("nav")?"release^{}":"HEAD";
            for (const auto &format : QStringList{"zip","tar","tar.gz"}) {
                const auto output=home.filePath(QString(ref)+"."+format);
                menu(row,"Save archive…"); browse("",output,"revisionSave"); wait();
                check(contents(output)==git({"archive","--format="+format,ref}));
            }
        }
        settings(); click("settings-General");
        type("preference-cloneDir",home.filePath("Not created"));
        closeSettings();
        click("showRepositories"); click("cloneRepository");
        check(item("input-path")->property("text").toString().endsWith("Not created/"));
        QTest::keyClick(window,Qt::Key_Escape); QTest::qWait(240);
        settings(); click("settings-General"); browse("browse-cloneDir",directory,"settingsFolder");
        check(item("preference-cloneDir")->property("text")==directory);
        browse("browse-cloneDir","","settingsFolder"); click("setting-openChanges"); closeSettings();
        check(work.prefs()["cloneDir"]==directory && work.section()=="dashboard");
        click("showRepositories"); click("cloneRepository");
        check(item("input-path")->property("text")==directory+"/");
        type("input-path",path); type("input-url",QUrl::fromLocalFile(root).toString());
        type("input-branch","master"); type("input-depth","1"); type("input-group","Local/Audio");
        check(item("input-path")->property("text")==path); shot("clone");
        click("confirmCommand"); wait();
        check(QTest::qWaitFor([&]{return work.root()==path;})); wait();
        check(git({"-C",path,"rev-list","--count","HEAD"})=="1\n" &&
              git({"-C",path,"branch","--show-current"})=="master\n" && work.section()=="changes");
        const auto entries=qobject_cast<Repositories *>(browser.repositories())->entries();
        check(std::any_of(entries.begin(),entries.end(),[&](const QVariant &v){
            return v.toMap()["path"]==path && v.toMap()["group"]=="Local/Audio";
        }));
        click("tab-0"); wait(); check(work.section()=="dashboard");
        click("tab-1"); wait(); check(work.section()=="changes");
        const auto bare=home.filePath("bare.git");
        git({"clone","--bare","-q",root,bare}); browser.open(bare); wait();
        check(work.bare() && work.section()=="dashboard");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="artifacts") {
        const auto confirm=[&]{click("confirmCommand"); wait();};
        const auto original=browser.head();
        git({"tag","-am","Tag","base"}); git({"branch","other"});
        save("score.txt","second\n"); git({"commit","-qam","Second"}); browser.refresh(); wait();
        menu("revision-1","Containing branches and tags…"); wait();
        check(work.context()["refs"].toStringList().join('\n').toUtf8()+'\n'==git({"for-each-ref","--contains="+original,
              "--format=%(refname:short)","refs/heads","refs/remotes","refs/tags"}));
        QTest::keyClick(window,Qt::Key_Escape); QTest::qWait(180);
        const auto fixed=item("tab-0")->width();
        settings(); click("settings-General"); click("setting-openFirstChange"); click("setting-showTags");
        click("setting-compactRefs"); type("preference-subjectGuide","8");
        click("settings-Appearance"); click("setting-fixedTabs"); closeSettings();
        check(item("tab-0")->width()!=fixed && !work.prefs()["showTags"].toBool() && !work.prefs()["compactRefs"].toBool());
        click("revision-1"); wait(); click("revision-0"); wait();
        check(browser.file()==0 && browser.files().first().toMap()["name"]=="score.txt");
        menu("diffCell-1","Copy file as patch"); wait();
        const auto copied=QGuiApplication::clipboard()->text().toUtf8();
        check(copied.contains("-first\n+second\n"));
        const auto patch=home.filePath("history.patch");
        menu("diffCell-1","Save file patch…"); browse("",patch,"saveFilePatch"); wait();
        check(contents(patch)==copied); git({"apply","--reverse","--check",patch});
        save("score.txt","preserve stage\n"); git({"add","score.txt"});
        menu("path-0","Restore from parent…"); wait(); confirm();
        check(contents("score.txt")=="first\n" && git({"show",":score.txt"})=="preserve stage\n");
        menu("path-0","Restore from commit…"); wait(); confirm();
        check(contents("score.txt")=="second\n" && git({"show",":score.txt"})=="preserve stage\n");
        click("changesPage"); wait(); work.setDraft("New title\nbody");
        check(item("subjectMeter")->property("text")=="9/8");
        work.choose(0); wait();
        menu("diffCell-1","Copy file as patch"); wait();
        const auto local=QGuiApplication::clipboard()->text().toUtf8();
        check(local.contains("preserve stage"));
        const auto edit=home.filePath("edit.patch");
        // Local exports outlive their selection. Workspace idleness says
        // nothing about the write. Exercise input with the export held.
        namespace jobs=reliquary::jobs;
        const auto release=std::make_shared<QSemaphore>();
        check(jobs::submit(&app,"test.export",jobs::Lane::Write,jobs::Priority::Control,
                           [release](std::stop_token) -> jobs::Delivery {
            check(release->tryAcquire(1,15000));
            return {};
        },{.resource="refspec.export"}));
        menu("diffCell-1","Save file patch…"); browse("",edit,"saveFilePatch");
        bool exported=false;
        jobs::fence(&app,[&]{exported=true;},"refspec.export");
        work.setDraft("typing during export");
        check(work.draft()=="typing during export" && !exported && !QFile::exists(edit));
        release->release();
        check(QTest::qWaitFor([&]{return exported;},15000));
        wait();
        check(contents(edit)==local);
        settings(); click("settings-Comparison"); click("setting-ignoreCR"); closeSettings();
        check(work.prefs()["ignoreCR"].toBool() && item("patch"));
        git({"restore","--staged","--worktree","--source=HEAD","score.txt"});
        save("score.txt","saved\n"); save("untracked","untracked\n"); git({"stash","push","-qum","Saved changes"});
        click("stashesPage"); wait(); click("stash-0"); wait();
        const auto saved=home.filePath("stash.patch");
        menu("stash-0","Export patch…"); browse("",saved,"revisionSave"); wait();
        check(contents(saved)==git({"stash","show","-p","--binary","--include-untracked"}));
        menu("stash-0","Branch from stash…"); type("input-value","recovered"); confirm();
        check(git({"branch","--show-current"})=="recovered\n" && git({"stash","list"}).isEmpty() &&
              contents("untracked")=="untracked\n" && contents("score.txt")=="saved\n");
        save("empty",{}); save("binary",QByteArray("x\0y",3)); git({"add","empty","binary"});
        git({"commit","-qm","Binary and empty"}); browser.refresh(); wait(); click("dashboardPage"); wait();
        browser.reveal(browser.head()); wait(); click("revisionFiles"); wait();
        for (const auto &name : QStringList{"empty","binary"}) {
            const auto file=home.filePath("saved-"+name);
            menu("treeFile-"+name,"Save revision file…"); browse("",file,"revisionSave"); wait();
            check(contents(file)==contents(name));
        }
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="routes") {
        const auto base=browser.head();
        git({"tag","-a","v1","-m","Base"}); git({"branch","other"});
        git({"remote","add","origin",home.filePath("fixture")});
        save("score.txt","second\n"); git({"commit","-qam","Second"});
        browser.refresh(); wait(); browser.disclose("tags",true);
        const auto head=browser.head();
        const auto config=home.filePath("types.json");
        save(config,R"([{"Type":"fix","PrefillShortDesc":"Correct "},{"Type":"docs"}])");
        settings(); click("repositorySettings"); click("settings-General"); browse("importProfile",config);
        check(QTest::qWaitFor([&]{return active->property("profileRequest").toInt()<0;})); closeSettings();
        check(work.prefs()["commitTypes"].toList().first().toMap()["prefill"]=="Correct ");
        git({"tag","noncommit","HEAD:score.txt"}); browser.refresh(); wait();
        const auto selected=browser.commit()["id"];
        menu("nav-tags/noncommit","Mark as comparison base"); menu("nav-heads/master","Compare with noncommit");
        click("confirmCommand");
        check(QTest::qWaitFor([&]{return !browser.busy() && browser.error().contains("Trees and blobs");}));
        check(browser.commit()["id"]==selected && browser.endpoints().isEmpty());
        browser.refresh(); wait();
        const auto recorder=home.filePath("code"), trace=home.filePath("args");
        save(recorder,"#!/bin/sh\nprintf '%s\\n' \"$@\" >\"$HOME/args\"\n");
        check(QFile::setPermissions(recorder,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
        settings(); click("settings-Tools"); type("preference-editor",recorder);
        choose("choose-editorMode","New window"); closeSettings();
        save("score.txt","edits"); click("changesPage"); wait();
        menu("path-0","Open in editor");
        check(QTest::qWaitFor([&]{return QFileInfo(trace).size()>0;}));
        check(contents(trace)=="--new-window\n"+root.toUtf8()+"/score.txt\n" && QFile::remove(trace));
        git({"add","score.txt"}); work.refresh(); wait();
        click("amend"); wait();
        check(work.context()["author"].toString().contains("Test") && work.context()["staged"].toString().contains("score.txt"));
        type("area-message","Amended"); click("confirmCommand"); wait();
        check(browser.head()!=head && git({"log","-1","--format=%s"})=="Amended\n" && git({"show","HEAD:score.txt"})=="edits");
        click("dashboardPage"); wait();
        menu("nav-tags/v1","Mark as comparison base"); menu("nav-heads/master","Compare with v1");
        click("confirmCommand"); wait(); check(browser.comparisonBase()==base);
        browser.compareTo(""); wait(); browser.reveal(browser.head()); wait();
        const auto find=[&](const QString &cmd) {
            QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier|Qt::ShiftModifier);
            type("commandSearch",cmd); QTest::keyClick(window,Qt::Key_Return); QTest::qWait(240); wait();
        };
        find("Blame a file"); click("treeFile-score.txt"); wait();
        check(browser.revision()["blame"].toBool() && browser.revision()["content"].toString().contains("edits"));
        QTest::keyClick(window,Qt::Key_Escape); QTest::qWait(200);
        find("Switch branch"); type("commandSearch","other"); QTest::keyClick(window,Qt::Key_Return);
        QTest::qWait(160); wait(); check(work.context()["target"].toMap()["branch"]=="other");
        QTest::keyClick(window,Qt::Key_Escape); QTest::qWait(240);
        check(git({"branch","--show-current"})=="master\n");
        find("Merge selected revision"); type("commandSearch","other"); QTest::keyClick(window,Qt::Key_Return);
        QTest::qWait(160); wait(); check(work.context()["target"].toMap()["id"]==base);
        QTest::keyClick(window,Qt::Key_Escape); QTest::qWait(230);
        const auto actions=QStringList{"Commit","Tag","Branch","Remote","File"};
        settings(); click("settings-Actions");
        for (const auto &scope : actions) {
            click("add-actions"); type("collectionName","Record "+scope);
            type("actionProgram",recorder); choose("actionScope",scope);
            type("collectionBody",scope+"\n{"+(scope=="Commit"?"id":scope.toLower())+"}");
        }
        closeSettings();
        const auto exercise=[&](QString scope,QString row,QString target) {
            menu(row,"Record "+scope+"…"); wait(); click("confirmCommand"); wait();
            check(contents(trace)==(scope+"\n"+target+"\n").toUtf8() && QFile::remove(trace));
        };
        exercise("Commit","revision-1",base);
        exercise("Tag","nav-tags/v1","v1");
        exercise("Branch","nav-heads/other","other");
        exercise("Remote","nav-remote/origin","origin");
        menu("nav-heads/other","Record Branch…"); wait(); git({"branch","-f","other","HEAD"});
        click("confirmCommand"); wait(true); check(!QFileInfo::exists(trace)); work.clearNotice();
        save("score.txt","a file"); click("changesPage"); wait(); exercise("File","path-0","score.txt");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="sequencer") {
        const auto confirm=[&]{click("confirmCommand"); wait();};
        git({"switch","-qc","upstream"});
        save("side","unique"); git({"add","side"}); git({"commit","-qm","Upstream"});
        git({"switch","-q","master"});
        save("local","local"); git({"add","local"}); git({"commit","-qm","Local change"});
        browser.refresh(); wait(); work.setDraft("Preserve this draft");
        menu("nav-heads/upstream","Rebase onto this commit…"); wait();
        check(work.context()["text"].toString().contains("Replay 1")); confirm();
        check(git({"rev-parse","HEAD^"})==git({"rev-parse","upstream"}) && contents("local")=="local");
        check(work.draft()=="Preserve this draft");
        const auto before=browser.head();
        git({"switch","-qc","conflict"}); save("score.txt","theirs\n"); git({"commit","-qam","Their version"});
        git({"switch","-q","master"}); save("score.txt","ours\n"); git({"commit","-qam","Our version"});
        browser.refresh(); wait();
        const auto local=browser.head();
        const auto interrupt=[&] {
            menu("nav-heads/conflict","Rebase onto this commit…"); wait(); click("confirmCommand");
            check(QTest::qWaitFor([&]{return !work.writing() && !work.busy() && !browser.busy() && work.operation()=="rebase";},8000));
            work.clearNotice();
            if (work.section()!="changes") {click("changesPage"); wait();}
            auto *resume=visibleChild(window->contentItem(),"operation-continue");
            check(item("operation-skip") && item("operation-abort") && resume && !resume->isEnabled());
        };
        interrupt(); click("operation-abort"); confirm();
        check(work.operation().isEmpty() && browser.head()==local && contents("score.txt")=="ours\n");
        click("dashboardPage"); wait(); interrupt();
        save("score.txt","resolution\n"); git({"add","score.txt"}); work.refresh(); wait();
        click("operation-continue"); confirm();
        check(git({"rev-parse","HEAD^"})==git({"rev-parse","conflict"}) && contents("score.txt")=="resolution\n");
        git({"switch","-qc","input",before});
        save("alpha","first"); git({"add","alpha"}); git({"commit","-qm","Start batch"});
        save("score.txt","overlap"); git({"commit","-qam","Middle conflict"});
        save("omega","last"); git({"add","omega"}); git({"commit","-qm","End batch"});
        git({"switch","-q","master"}); browser.refresh(); wait();
        click("dashboardPage"); wait(); browser.filterRef("heads/input",1); wait();
        click("revision-0"); wait();
        auto *last=item("revision-2");
        QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,last->mapToScene(last->boundingRect().center()).toPoint());
        wait(); menu("revision-2","Cherry-pick 3 commits…"); wait(); click("confirmCommand");
        check(QTest::qWaitFor([&]{return !work.writing() && !work.busy() && !browser.busy() && work.operation()=="cherry-pick";},8000));
        work.clearNotice();
        if (work.section()!="changes") {click("changesPage"); wait();}
        check(contents("alpha")=="first" && !QFileInfo::exists("omega") && work.sequenceProgress().contains("remaining"));
        save("score.txt","resolved again"); git({"add","score.txt"}); work.refresh(); wait(); click("operation-continue"); confirm();
        check(work.operation().isEmpty() && contents("omega")=="last");
        check(git({"log","-3","--format=%s"})=="End batch\nMiddle conflict\nStart batch\n");
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="fileReview") {
        window->resize(1800,850);
        check(QDir().mkdir("Assets"));
        const auto data=QByteArray("Sound bank\0",11)+QByteArray("tone <&>\0\x01\x40\x7f\x80\xff\r\n",16).repeated(1575);
        save("Zed.bin",data);
        git({"add","Zed.bin"}); git({"commit","-qm","Bank"});
        check(QFile::remove("Zed.bin"));
        save("Assets/Take10.bin",data);
        save("Assets/take3.bin",data);
        save("Alpha.txt","staged\n");
        git({"add","Assets","Alpha.txt"});
        auto next=data;
        next.replace(8192,6,"SAMPLE");
        save("Assets/Take10.bin",next);
        save("Assets/take2.bin",data);
        save("score.txt","edit\n");
        click("changesPage"); wait();
        const QStringList paths{"Assets/take2.bin","Assets/Take10.bin","score.txt","Zed.bin",
                                "Alpha.txt","Assets/take3.bin","Assets/Take10.bin"};
        const auto rows=work.files();
        check(rows.size()==paths.size());
        for (int i=0;i<rows.size();++i) {
            const auto row=rows.at(i).toMap();
            check(row["path"]==paths[i] && row["staged"].toBool()==(i>=4) && row["index"]==i);
        }
        const auto step=[&](int by,int expected) {
            check(QMetaObject::invokeMethod(item("workDiff"),"stepFile",Q_ARG(int,by)));
            wait();
            check(work.file()==expected);
        };
        check(work.file()==0 && item("byteTitle-1")->property("text").toString().contains("Untracked"));
        check(!visibleChild(window->contentItem(),"byteTitle-0"));
        check(item("ascii-1-0")->property("text").toString().startsWith("Sound bank·"));
        shot("untracked");
        step(1,1);
        check(work.media()["firstChange"]==8192 && item("diffSummary")->property("text")=="Same size");
        check(QTest::qWaitFor([&]{return item("byteRows")->property("contentY").toReal()>0;}));
        const auto changed=item("ascii-1-8192")->property("text").toString();
        check(changed.startsWith("SAMPLE") && changed!=item("ascii-0-8192")->property("text"));
        shot("paired");
        // Smallest dashboard split at the largest code size. Both changed
        // values must fit, including when only a single row is fully visible.
        {
            const auto src=QFileInfo(app.arguments().at(1)).dir();
            QQmlComponent component(&engine,QUrl::fromLocalFile(src.filePath("ByteReview.qml")));
            const QVariantMap pane{{"work",QVariantMap{{"prefs",QVariantMap{{"fontSize",25}}}}},
                                   {"source",QVariantMap{{"media",work.media()}}},
                                   {"leftName","Base"},{"rightName","Head"}};
            std::unique_ptr<QQuickItem> table(qobject_cast<QQuickItem*>(component.createWithInitialProperties(
                {{"pane",pane},{"width",344},{"height",129}})));
            check(table);
            table->setParentItem(window->contentItem());
            table->setPosition({10,390});
            table->setZ(100);
            const auto viewport=visibleChild(table.get(),"byteRows");
            check(viewport);
            QRectF first;
            for (int side : {0,1}) {
                const auto name=QString("hex-%1-8192").arg(side);
                check(QTest::qWaitFor([&] {
                    const auto digits=visibleChild(viewport,name);
                    if (!digits) return false;
                    const auto rect=digits->mapRectToItem(viewport,digits->boundingRect());
                    if (rect.isEmpty() || !viewport->boundingRect().contains(rect)) return false;
                    if (!side) first=rect;
                    return !side || (rect.top()==first.top() && rect.left()>first.right());
                }));
            }
            shot("compact");
        }
        window->resize(960,710); QTest::qWait(100);
        check(item("byteRows")->property("contentY").toReal()>0);
        shot("narrow");
        window->resize(1800,850); QTest::qWait(100);
        step(1,2); step(1,3);
        check(item("byteTitle-0") && !visibleChild(window->contentItem(),"byteTitle-1"));
        shot("deleted");
        step(1,4); step(-1,3);
        work.choose(6); wait();
        check(item("byteTitle-1")->property("text").toString().contains("Index"));
        check(!visibleChild(window->contentItem(),"byteTitle-0"));
        QTest::qWait(60);
        auto *bytes=item("byteRows");
        check(bytes->setProperty("contentY",3600.0));
        save("a-first.txt","insert before selection\n");
        work.refresh(); wait();
        check(work.file()==7 && work.files().at(7).toMap()["staged"].toBool());
        QTest::qWait(60);
        check(item("byteRows")==bytes && bytes->property("contentY").toReal()==3600.0);
        step(1,0);
        check(work.files().first().toMap()["path"]=="a-first.txt");
        QImage cover(100,80,QImage::Format_RGB32);
        cover.fill(QColor("#376699"));
        check(cover.save("00-cover.png"));
        work.refresh(); wait();
        work.choose(0); wait();
        check(item("previewImage-1") && !visibleChild(window->contentItem(),"mediaSide-0"));
        click("showBytes");
        check(item("ascii-1-0")->property("text").toString().startsWith("·PNG"));
        save("0-before.txt","before image\n");
        work.refresh(); wait();
        check(work.file()==1 && item("ascii-1-0"));
        click("showImage");
        check(item("previewImage-1") && !visibleChild(window->contentItem(),"byteRows"));
        click("dashboardPage"); wait();
        browser.refresh(); wait();
        std::unique_ptr<Browser> inspector(browser.inspector(browser.history()->row(0),true));
        check(inspector && QTest::qWaitFor([&]{return !inspector->busy();}));
        const auto files=inspector->files();
        int deleted=-1;
        for (int i=0;i<files.size();++i)
            if (files.at(i).toMap()["path"]=="Zed.bin") deleted=i;
        check(deleted>=0);
        inspector->compare(deleted);
        check(QTest::qWaitFor([&]{return !inspector->busy();}));
        check(inspector->media()["type"]=="binary");
        const auto sides=inspector->media()["sides"].toList();
        check(sides.at(0).toMap()["bytes"]==data && sides.at(1).toMap()["absent"].toBool());
        const auto reread=[&](const QString &status) {
            inspector->compare(deleted);
            check(QTest::qWaitFor([&]{return !inspector->busy();}));
            check(inspector->error().isEmpty() && inspector->files().at(deleted).toMap()["status"]==status);
            return inspector->media()["sides"].toList();
        };
        save("Zed.bin",next);
        const auto restored=reread("M");
        check(restored.size()==2 && restored[0].toMap()["bytes"]==data && restored[1].toMap()["bytes"]==next);
        check(inspector->media()["firstChange"]==8192);
        check(QFile::remove("Zed.bin"));
        check(reread("D").value(1).toMap()["absent"].toBool());
        save("Zed.bin",data);
        check(reread("=").isEmpty() && inspector->summary().startsWith("No tracked differences"));
        git({"rm","--cached","-q","Zed.bin"});
        check(reread("D").value(1).toMap()["absent"].toBool());
        inspector.reset();

        // An incoming conflict hides ordinary unstaged paths. The first
        // staged path must step back to the conflict, skipping those paths.
        click("changesPage"); wait();
        work.choose(0); wait();
        check(!work.files().first().toMap()["staged"].toBool());
        QProcess merge;
        const auto ours=git({"rev-parse","HEAD:score.txt"}).trimmed();
        const auto theirs=git({"rev-parse",":Alpha.txt"}).trimmed();
        merge.start("git",{"update-index","--index-info"});
        merge.write("0 "+QByteArray(ours.size(),'0')+"\tscore.txt\n100644 "+ours+" 2\tscore.txt\n100644 "+theirs+" 3\tscore.txt\n");
        merge.closeWriteChannel();
        check(merge.waitForFinished(10000) && !merge.exitCode());
        work.refresh(); wait();
        check(work.file()==0 && work.files().first().toMap()["conflict"].toBool());
        int staged=0;
        while (staged<work.files().size() && !work.files().at(staged).toMap()["staged"].toBool()) ++staged;
        check(staged>1 && staged<work.files().size());
        work.choose(staged); wait();
        check(item("workDiff")->property("filePosition")==1);
        check(item("workDiff")->property("fileTotal")==work.files().size()-staged+1);
        step(-1,0);
        window->close();
        return 0;
    }
    qFatal("Unknown interaction suite");
}
