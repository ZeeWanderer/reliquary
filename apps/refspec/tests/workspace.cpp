#include "browser.h"
#include "foldreader.h"
#include "testhome.h"
#ifdef Q_OS_MACOS
#include "windowcontrols_macos.h"
#endif
#include "repositories.h"
#include "workspace.h"
#include <algorithm>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJSValue>
#include <QImage>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QProcess>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QKeySequence>
#include <QStyleHints>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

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

class FileHandler final : public QObject {
    Q_OBJECT
public:
    QUrl last;
public slots:
    void opened(const QUrl &url) { last=url; }
};

int main(int argc,char **argv)
{
    QTemporaryDir sandbox;
    const auto home=testHome(sandbox);
    QGuiApplication app(argc,argv);
    app.setOrganizationName("refspec-test");
    Browser::configureUi();
    check(QDir().mkdir("Soundroom") && QDir::setCurrent("Soundroom"));
    const auto root=QDir::currentPath();
    git({"init","-q","-b","master"});
    git({"config","user.name","Test"});
    git({"config","user.email","test@example.invalid"});
    QSettings().setValue("recent",QStringList{home.filePath("Offline/Archive"),root,root});
    Browser browser;
    browser.remember(true);
    auto &catalog=*qobject_cast<Repositories *>(browser.repositories());
    check(catalog.entries().size()==2 && !browser.busy() && browser.tabs().isEmpty());
    check(!QSettings().contains("recent"));
    catalog.forget(home.filePath("Offline/Archive"));
    auto &work=*qobject_cast<Workspace *>(browser.workspace());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"browser",QVariant::fromValue(&browser)},{"rememberWindow",false}});
    engine.load(QUrl::fromLocalFile(app.arguments().at(1)));
    auto *window=qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    check(window && QTest::qWaitForWindowExposed(window));
    window->resize(1400,850);
    const auto click=[&](const QString &name) {
        QTest::qWait(45);
        auto *button=visibleChild(window->contentItem(),name);
        if (!button || !button->isEnabled()) qFatal("Missing or disabled button %s",qPrintable(name));
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,button->mapToScene(button->boundingRect().center()).toPoint());
    };
    const auto menu=[&](QQuickItem *item,const QString &action,double fraction=0.5) {
        // A section arriving on the event loop can replace every delegate.
        // Map and dispatch while this exact item is still alive.
        check(item);
        const auto name=item->objectName();
        const auto point=item->mapToScene({item->width()*fraction,item->height()/2}).toPoint();
        QContextMenuEvent request(QContextMenuEvent::Mouse,point,window->mapToGlobal(point));
        QGuiApplication::sendEvent(window,&request);
        if (name.startsWith("revision-")) {
            if (action.endsWith(" date")) click("menu-Copy");
            if (action.startsWith("Create ")) click("menu-Create");
            if (action.startsWith("Compare with ")) click("menu-Compare");
        }
        if (!QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"menu-"+action);},1500))
            qFatal("Missing menu action %s on %s",qPrintable(action),qPrintable(name));
    };
    const auto wait=[&](bool failure=false) {
        check(QTest::qWaitFor([&]{return !work.busy() && !work.writing() && !browser.busy();},15000));
        if (!browser.error().isEmpty()) qFatal("Browser: %s",qPrintable(browser.error()));
        if (failure==work.error().isEmpty()) qFatal("Unexpected operation state: %s",qPrintable(work.error()));
    };
    const auto shot=[&](const QString &name) {
        if (!qEnvironmentVariableIsSet("REFSPEC_SHOTS")) return;
        QTest::qWait(280);
        check(window->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/"+name+".png"));
    };
    const auto transferText=[&](const QString &field) {
        auto *label=visibleChild(window->contentItem(),field);
        check(label);
        return label->property("text").toString();
    };
    if (app.arguments().value(2)=="stability") {
        const auto ui=[&](const QString &name){return visibleChild(window->contentItem(),name);};
        auto *selected=ui("selectedRevision");
        check(selected && !selected->property("illuminated").toBool());
        save("review.cpp","int oldValue;\n");
        git({"add","."}); git({"commit","-qm","Base"});
        git({"init","-q","--bare","-b","master","../remote"});
        git({"remote","add","origin",home.filePath("remote")});
        git({"push","-qu","origin","master"});
        save("review.cpp","int newValue;\n");
        browser.open(root); wait();
        click("changesPage"); wait();
        check(!work.lines().isEmpty());
        QPointer<QQuickItem> syntax=ui("diff-syntax"),pull=ui("command-pull"),tab=ui("tab-0");
        check(syntax && pull && tab);
        QSignalSpy lists(&work,&Workspace::filesChanged);
        QSignalSpy histories(&browser,&Browser::historyChanged);
        QObject checks;
        QObject::connect(&work,&Workspace::previewChanged,&checks,[&] {
            check(!work.lines().isEmpty());
        });
        QObject::connect(pull,&QQuickItem::enabledChanged,&checks,[&] {
            check(pull->property("lift").toInt()==-1);
        });
        for (const auto *mode:{"wrap","split","syntax","marks","contextMore","full","full","syntax"}) {
            click(QString("diff-")+mode); wait();
            check(syntax && syntax==ui("diff-syntax"));
        }
        QSignalSpy patches(&work,&Workspace::previewChanged);
        QSignalSpy completed(&work,&Workspace::completed);
        const auto sync=[&] {
            click("command-pull"); wait();
            click("confirmCommand"); wait();
            check(completed.size()==1 && completed.last().at(0)=="pull" && completed.last().at(1).toBool());
            completed.clear();
            check(pull && syntax && tab && ui("command-pull")==pull && ui("diff-syntax")==syntax && ui("tab-0")==tab);
            check(lists.isEmpty() && patches.isEmpty() && work.file()==0 && !work.lines().isEmpty());
        };
        sync();
        check(histories.isEmpty());
        git({"clone","-q","../remote","../peer"});
        save("../peer/other","unrelated\n");
        git({"-C","../peer","add","."});
        git({"-C","../peer","-c","user.name=Peer","-c","user.email=peer@example.invalid","commit","-qm","Advance"});
        git({"-C","../peer","push","-q"});
        sync();
        check(!histories.isEmpty() && browser.head()==git({"rev-parse","HEAD"}).trimmed());
        check(QFile::exists("other") && work.files().at(0).toMap()["path"]=="review.cpp");
        shot("stable-after-pull");
        QObject::disconnect(&work,nullptr,&checks,nullptr);
        QObject::disconnect(pull,nullptr,&checks,nullptr);

        // A file request moves list focus immediately but leaves the previous
        // comparison intact and non-actionable until the winning read arrives.
        save("second.txt","second\n");
        save("third.txt","third\n");
        work.refresh(); wait(); QTest::qWait(80);
        check(work.file()==0 && work.files().size()==3);
        auto *state=ui("operationState");
        auto *button=ui("operation-discard"), *apply=ui("applyHunk");
        check(state && selected && button && apply);
        const auto bounds=[](QQuickItem *item){return item->mapRectToScene(item->boundingRect());};
        const auto fixed=[&]{return QList<QRectF>{bounds(state),bounds(selected),bounds(button),bounds(apply),
                                                   bounds(ui("changePosition")),bounds(ui("hunkPosition"))};};
        const auto initial=fixed();
        check(state->width()==100 && selected->property("illuminated").toBool());
        check(ui("operation-discardDisplay")->property("backlight").toInt()==3);
        const auto old=work.lines();
        patches.clear();
        QSignalSpy moved(button,&QQuickItem::widthChanged);
        work.choose(1);
        check(work.pendingFile()==1 && work.file()==0 && work.lines()==old);
        check(ui("unstaged")->property("currentIndex")==1 && work.patchTarget().isEmpty());
        check(!button->isEnabled() && !apply->isEnabled() && state->property("text")=="READY");
        work.choose(2);
        check(work.pendingFile()==2 && patches.isEmpty());
        wait(); QTest::qWait(55);
        check(work.pendingFile()<0 && work.file()==2 && patches.size()==1);
        check(ui("operation-ignore")==button && ui("operation-ignoreDisplay")->property("backlight").toInt()==2);
        check(apply==ui("applyFile") && apply->isEnabled() && apply->property("text")=="Stage file");
        check(fixed()==initial && moved.isEmpty());
        shot("stable-ignore");
        work.choose(0); wait(); QTest::qWait(55);
        check(ui("operation-discard")==button && ui("applyHunk")==apply && fixed()==initial && moved.isEmpty());
        shot("stable-discard");
        click("dashboardPage"); wait();
        // The readout follows this tab's History selection, even away from
        // Dashboard. Use a commit other than HEAD to catch accidental resets.
        browser.select(1); wait();
        const auto parent=QString::fromLatin1(git({"rev-parse","HEAD^"}).trimmed());
        const auto reading=[&](const QString &id) {
            check(bounds(state)==initial.at(0) && bounds(selected)==initial.at(1));
            check(selected->property("text").toString()=="SELECTED   "+id.left(10));
        };
        reading(parent);
        shot("stable-status");
        click("changesPage"); wait(); reading(parent);
        shot("stable-changes");
        click("stashesPage"); wait(); reading(parent);
        shot("stable-stashes");
        // The next repository has identical preferences, but must not inherit
        // transient comparison switches from this worktree.
        check(work.diffOptions()["marks"].toBool());
        QSignalSpy options(&work,&Workspace::diffOptionsChanged);
        browser.open(home.filePath("peer")); wait();
        check(options.size()==1 && !work.diffOptions()["marks"].toBool());
        reading(browser.head());
        browser.closeTab(browser.current()); wait();
        reading(parent);
        browser.closeTab(browser.current()); wait();
        check(!selected->property("illuminated").toBool());
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="recovery") {
        auto ui=[&](QString id){return visibleChild(window->contentItem(),id);};
        const auto linked=home.filePath("Other");
        save("code","base\n"); git({"add","code"}); git({"commit","-qm","Base"});
        git({"worktree","add","-qb","other",linked});
        save(linked+"/code","incoming\n"); git({"-C",linked,"commit","-qam","Incoming"});
        browser.open(root); wait(); click("changesPage"); wait();
        work.setDraft("Local message");
        browser.open(linked); wait(); click("changesPage"); wait();
        check(work.draft().isEmpty());
        work.setDraft("Linked message");
        save("code","ours\n"); git({"commit","-qam","Local"});
        git({"merge","other"},true);
        browser.closeTab(0);
        browser.open(root); wait();
        check(work.operation()=="merge" && work.recovered() && work.draft()=="Local message");
        check(ui("operation-abort") && ui("operation-continue") && !ui("operation-skip"));
        click("dashboardPage"); wait();
        check(ui("recovery"));
        click("tab-0"); wait();
        check(!ui("recovery") && work.draft()=="Linked message" && !work.recovered());
        check(ui("tab-1")->property("recovery")=="merge");
        click("tab-1"); wait();
        if (work.section()=="dashboard") {click("recovery"); wait();}
        check(work.section()=="changes");
        shot("recovery");
        click("operation-abort"); click("confirmCommand"); wait();
        check(!ui("recovery") && git({"status","--porcelain"}).isEmpty());
        {
            Browser restored;
            restored.remember(true);
            restored.open(root);
            auto &r=*qobject_cast<Workspace *>(restored.workspace());
            check(QTest::qWaitFor([&]{return !r.busy() && !restored.busy() && r.root()==root;}));
            check(r.recovered() && r.draft()=="Local message");
        }
        const auto previous=git({"rev-parse","HEAD"});
        click("commit"); wait();
        check(!work.recovered() && git({"rev-parse","HEAD"})==previous);
        git({"remote","add","origin",home.filePath("missing")});
        browser.refresh(); wait(); click("command-fetch"); wait();
        click("confirmCommand"); wait(true);
        click("transferDetails");
        check(transferText("transferReport")==work.error());
        QTest::keyClick(window,Qt::Key_Escape);
        check(!visibleChild(window->contentItem(),"transferReport"));
        click("syncCancel");
        const auto record=work.incidents().value(root).toMap()["record"].toString();
        check(record.contains("fetch") && record.contains(root));
        click("tab-0"); wait();
        save(linked+"/new","change\n"); work.refresh(); wait(); work.run("stageAll"); wait();
        check(git({"-C",linked,"diff","--cached","--name-only"})=="new\n");
        check(ui("tab-1")->property("issue").toString().contains("fetch"));
        click("tab-1"); wait(); click("operations"); click("copyOperation");
        check(app.clipboard()->text()==record);
        click("recoverIncident"); wait();
        check(ui("sheet-fetch") && !work.writing());
        click("syncCancel"); click("operations"); click("dismissIncident");
        check(!work.incidents().contains(root));
        QTest::keyClick(window,Qt::Key_Escape);
        check(QTest::qWaitFor([&]{return !ui("sheet-log");}));
        check(ui("operations")->hasActiveFocus());
        click("dashboardPage"); wait();
        QTest::keyClick(window,Qt::Key_F,Qt::ControlModifier);
        QTest::keyClick(window,Qt::Key_Q);
        QTest::keyClick(window,Qt::Key_Escape);
        check(ui("search")->property("text").toString().isEmpty());
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="folds") {
        window->resize(1600,900);
        QByteArray original;
        for (int i=1;i<=140;++i) {
            QByteArray line="    // Frame "+QByteArray::number(i);
            switch (i) {
            case 12: line="void Mixer::process(Block& block) {"; break;
            case 13: line="    const auto channels = block.channels();"; break;
            case 14: line="    const auto frames = block.frames();"; break;
            case 15: case 25: case 29: case 100: case 104: line.clear(); break;
            case 16: line="    float peak = lastPeak;"; break;
            case 17: line="    for (int ch = 0; ch < channels; ++ch) {"; break;
            case 18: line="        auto* out = block.data(ch);"; break;
            case 19: line="        const float gain = gains[ch];"; break;
            case 20: line="        for (int i = 0; i < frames; ++i) {"; break;
            case 21: line="            out[i] *= gain;"; break;
            case 22: line="            peak = std::max(peak, std::abs(out[i]));"; break;
            case 23: line="        }"; break;
            case 24: line="    }"; break;
            case 26: line="    lastPeak = peak;"; break;
            case 27: line="    meter.setLevel(peak);"; break;
            case 28: case 103: line="}"; break;
            case 30: line="void Mixer::reset() {}"; break;
            case 97: line="void Mixer::setGain(int ch, float gain) {"; break;
            case 98: line="    if (ch < 0 || ch >= channelCount)"; break;
            case 99: line="        return;"; break;
            case 101: line="    gains[ch] = gain;"; break;
            case 102: line="    notifyListeners(ch);"; break;
            }
            original+=line+'\n';
        }
        const auto path=QStringLiteral("mixer.cpp");
        save(path,original);
        git({"add",path}); git({"commit","-qm","Mixer"});
        auto edited=original;
        edited.replace("= lastPeak;","= 0.0f;").replace("setLevel(peak)","setLevel(std::min(peak, 1.0f))")
              .replace("= gain;\n    notify","= std::clamp(gain, 0.0f, 2.0f);\n    notify");
        save(path,edited);
        browser.open(root); wait();
        click("changesPage"); wait();
        const auto ui=[&](const QString &name){return visibleChild(window->contentItem(),name);};
        auto *diff=ui("workDiff");
        auto *list=ui("patch");
        check(diff && list && work.lines().size()==27);
        QTest::qWait(80);
        const auto contextLine=[&](int number) {
            auto *reader=diff->findChild<FoldReader *>();
            check(reader);
            return reader->lines().value(reader->position(-number,0,false)).toMap();
        };
        const auto rows=[&]{return list->property("count").toInt();};
        const auto fold=[&](const QString &id) {
            click("fold-"+id);
            check(QTest::qWaitFor([&]{return !diff->property("foldBusy").toBool();}));
            QTest::qWait(50);
            check(diff->property("failedGap").toInt()==-1);
        };
        const auto initial=rows();
        const auto patch=work.patchTarget();
        check(initial==25 && ui("fold-up-0") && ui("fold-both-9") && ui("fold-down-18"));
        const auto pos=ui("fold-both-9")->mapToScene(QPointF());
        shot("folded");
        fold("both-9");
        check(rows()==initial+3 && work.patchTarget()==patch);
        check(ui("diffText--20") && ui("diffText--20")->property("text").toString().contains("frames"));
        check(ui("fold-close-9") && ui("fold-close-9")->mapToScene(QPointF())==pos);
        shot("expanded");
        click("diff-split");
        check(rows()==initial+6 && ui("fold-close-9"));
        shot("unified");
        fold("close-9");
        check(rows()==initial+3 && ui("fold-both-9"));
        click("diff-split");
        fold("down-18");
        check(rows()==initial+20 && ui("diffText--31"));
        click("diff-lastChange");
        check(diff->property("block")==2 && diff->property("hunk")==2);
        fold("up-18");
        check(rows()==initial+40);
        check(contextLine(50)["left"]=="50" && contextLine(51).isEmpty());
        check(contextLine(78)["left"]=="78" && contextLine(77).isEmpty());
        click("diff-lastChange");
        fold("down-27");
        check(rows()==initial+60);
        check(contextLine(124)["right"]=="124" && contextLine(125).isEmpty());
        check(QMetaObject::invokeMethod(list,"positionViewAtBeginning"));
        QTest::qWait(70);
        fold("up-0");
        check(rows()==initial+71 && ui("diffText--1"));
        click("diff-syntax"); wait();
        check(QTest::qWaitFor([&]{return !diff->property("foldBusy").toBool();}));
        check(work.diffOptions()["colors"]==false);
        check(rows()==initial+71 && ui("fold-close-0") && contextLine(124)["right"]=="124");
        // Re-read without any syntax inputs to exercise the lazy blob path.
        click("diff-spaces"); wait();
        click("diff-spaces"); wait();
        click("diff-firstChange");
        fold("both-9");
        check(ui("diffText--22") && ui("diffText--22")->property("text").toString().contains("std::abs"));
        click("diff-spaces"); wait();
        check(!ui("fold-both-9") && !ui("fold-up-0"));
        click("diff-spaces"); wait();
        click("diff-firstChange");
        click("diffCell-13");
        fold("both-9");
        click("diff-marks"); wait();
        check(QTest::qWaitFor([&]{return !diff->property("foldBusy").toBool();}));
        check(ui("fold-close-9") && ui("diffCell-13")->property("chosen").toBool());
        check(diff->property("hunk")==1 && ui("applyHunk")->property("text").toString().contains("1 line"));
        click("diffCell-14");
        click("applyHunk"); wait();
        auto staged=original;
        staged.replace("setLevel(peak)","setLevel(std::min(peak, 1.0f))");
        check(git({"show",":mixer.cpp"})==staged);
        for (const auto &file : work.files()) if (file.toMap()["staged"].toBool()) {
            work.choose(file.toMap()["index"].toInt()); wait(); break;
        }
        check(ui("fold-up-0"));
        fold("up-0");
        check(ui("diffText--23"));
        click("applyHunk"); wait();
        check(git({"show",":mixer.cpp"})==original);
        git({"stash","push","-qm","Gain"});
        work.show("stashes"); wait();
        fold("both-9");
        check(ui("diffText--20") && !ui("applyHunk"));
        // A revision with an insertion has different line numbers on each side.
        // The same omitted text must be anchored to the right line on both.
        edited.replace("float peak = 0.0f;","float peak = 0.0f;\n    // Apply gain");
        save(path,edited);
        git({"commit","-qam","Gain"});
        click("dashboardPage"); wait();
        browser.refresh(); wait();
        browser.select(0); wait();
        browser.compare(0); wait();
        diff=ui("review");
        check(diff);
        diff->setProperty("expanded",true);
        QTest::qWait(80);
        fold("both-10");
        check(ui("diffCell--20"));
        const auto line=contextLine(20);
        check(line["left"]=="20" && line["right"]=="21" && line["line"].toString().contains("frames"));
        window->close();
        return 0;
    }
    if (app.arguments().value(2)=="scroll") {
        app.styleHints()->setWheelScrollLines(3);
        save("short.txt","short\n");
        browser.open(root); wait();
        click("changesPage"); wait();
        const auto selectFile=[&](const QString &file) {
            for (const auto &f : work.files()) {
                if (f.toMap()["path"]==file) {
                    work.choose(f.toMap()["index"].toInt()); wait(); return;
                }
            }
            qFatal("File missing from diff");
        };
        // The same file has long runs of plain lines and tall wrapped lines.
        // Crossing that boundary must not change the grab point or grip size.
        for (bool split : {true,false}) for (int count : {180,12}) {
            QByteArray content;
            for (int i=0;i<count;++i) {
                const bool tall=i>=count/3 && i<2*count/3;
                content+=QByteArray::number(i)+" "+QByteArray("item ").repeated(tall ? (count<20 ? 640 : 130) : 1)+"\n";
            }
            save("Mixed.txt",content);
            work.refresh(); wait(); selectFile("Mixed.txt");
            auto *diff=visibleChild(window->contentItem(),"workDiff");
            if (diff->property("paired").toBool()!=split) click("diff-split");
            auto *list=visibleChild(diff,"patch");
            auto *grip=visibleChild(diff,"mapGlass");
            auto *track=visibleChild(diff,"scrollRail");
            check(list && grip && track);
            QTest::qWait(70);
            const auto top=[&]{return grip->mapToScene(QPointF()).y();};
            const auto start=top(), length=grip->height(), run=track->property("run").toReal();
            check(run>10 && list->property("atYBeginning").toBool());
            const auto grab=grip->mapToScene({grip->width()/2,length*0.3}).toPoint();
            QTest::mouseMove(window,grab);
            QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,grab);
            check(track->property("pressed").toBool());
            auto drag=[&](double fraction) {
                const int dy=qRound(run*fraction);
                const auto p=grab+QPoint(0,dy);
                QTest::mouseMove(window,p);
                QTest::qWait(35);
                if (grip->height()!=length || qAbs(top()-start-dy)>1.5)
                    qFatal("Map at %g, %d rows, split %d: length %g -> %g, moved %g instead of %d",
                           fraction,count,split,length,grip->height(),top()-start,dy);
                if (count==180 && fraction>0 && fraction<1) {
                    const auto progress=dy/run;
                    const auto index=qFloor(progress*count);
                    auto *row=visibleChild(diff,"diffCell-"+QString::number(index));
                    check(row);
                    const auto anchor=row->mapToItem(list,{0,(progress*count-index)*row->height()});
                    check(qAbs(anchor.y()-progress*list->height())<=1.5);
                }
                return p;
            };
            for (double portion : {0.22,0.35,0.36,0.37,0.5,0.7,0.92,1.0}) drag(portion);
            check(list->property("atYEnd").toBool());
            drag(0);
            check(list->property("atYBeginning").toBool());
            auto p=drag(0.46);
            QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,p);
            QTest::qWait(90);
            check(qAbs(top()-start-(p.y()-grab.y()))<1.5 && grip->height()==length);
            const auto target=list->mapToScene({list->width()*0.68,list->height()*0.44}).toPoint();
            const auto released=top();
            for (int i=0;i<12;++i) {
                const auto previous=top();
                QWheelEvent event(target,window->mapToGlobal(target),{0,-68},{},Qt::NoButton,{},Qt::NoScrollPhase,false);
                QGuiApplication::sendEvent(window,&event);
                check(event.isAccepted());
                QTest::qWait(20);
                check(grip->height()==length && top()>=previous-0.5);
            }
            check(top()>released+1);
            selectFile("short.txt");
        }
        for (bool split : {true,false}) for (bool wrapped : {false,true}) {
            QByteArray content;
            for (int i=0;i<1100;++i) {
                const int words=wrapped && (i%8==3 || i%17==6) ? 12+7*(i%8) : 1;
                content+=QByteArray::number(i)+" "+QByteArray("data item ").repeated(words)+"\n";
            }
            save("Scroll.txt",content);
            work.refresh(); wait(); selectFile("Scroll.txt");
            auto ui=[&](const char *name) {
                auto *item=visibleChild(window->contentItem(),name);
                if (!item) qFatal("Missing %s",name);
                return item;
            };
            if (ui("workDiff")->property("paired").toBool()!=split) click("diff-split");
            auto *patch=ui("patch");
            auto *rail=ui("diffRail");
            auto y=[&]{return patch->property("contentY").toDouble();};
            auto settle=[&]{
                check(QTest::qWaitFor([&]{return !rail->property("coasting").toBool();},1500));
            };
            auto tick=[&](int angle,int pixels=0) {
                const auto p=patch->mapToScene({patch->width()*0.68,patch->height()*0.44}).toPoint();
                QWheelEvent event(p,window->mapToGlobal(p),{0,pixels},{0,angle},Qt::NoButton,{},
                                  pixels ? Qt::ScrollUpdate : Qt::NoScrollPhase,false);
                QGuiApplication::sendEvent(window,&event);
                check(event.isAccepted());
            };
            QTest::qWait(140);
            patch->setProperty("contentY",patch->property("originY"));
            QTest::qWait(40);
            if (!wrapped) click("diffCell-1");
            for (int i=0;i<14;++i) {
                // ListView revises originY. The change in contentY is the visible displacement.
                const double before=y();
                tick(-120); settle();
                if (std::abs(y()-before-96)>1)
                    qFatal("Wheel travel %g at tick %d, split %d, mixed rows %d",y()-before,i,split,wrapped);
            }
            const double before=y();
            tick(-120); tick(-120); settle();
            check(std::abs(y()-before-192)<=1);
            tick(120); settle();
            check(std::abs(y()-before-96)<=1);
            tick(-120); tick(-8,-13); settle();
            check(std::abs(y()-before-109)<=1);
            if (wrapped) {
                click("diff-wrap");
                check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"horizontalRail");}));
                patch->setProperty("contentX",85);
                QTest::qWait(50);
                check(patch->property("contentX").toDouble()>=84);
                shot(split?"split-unwrapped":"unified-unwrapped");
                click("diff-wrap");
                check(QTest::qWaitFor([&]{return patch->property("contentX").toDouble()==0;}));
            } else {
                // The selected line is off screen. Uniform rows in an added
                // file make the expected offset identical in both layouts.
                const auto offset=[&]{return y()-patch->property("originY").toDouble();};
                const auto prior=offset();
                for (const auto *mode:{"diff-wrap","diff-wrap","diff-split","diff-split"}) {
                    click(mode);
                    check(std::abs(offset()-prior)<=1);
                    check(ui("workDiff")->property("markedRow").toInt()==1);
                }
            }
            tick(-120); selectFile("short.txt");
            check(!rail->property("coasting").toBool());
            check(std::abs(y()-patch->property("originY").toDouble())<=1);
        }
        window->close();
        return 0;
    }
#ifdef Q_OS_MACOS
    const auto control=Qt::MetaModifier;
    const auto headModifiers=Qt::ControlModifier|Qt::ShiftModifier;
#else
    const auto control=Qt::ControlModifier;
    const auto headModifiers=Qt::ControlModifier;
#endif
    const auto helpSearch = [&](const QString &term,int count) {
        auto *filter=visibleChild(window->contentItem(),"shortcutSearch");
        auto *rows=visibleChild(window->contentItem(),"shortcutRows");
        check(filter && rows && filter->hasActiveFocus() && filter->setProperty("text",term));
        if (rows->property("count").toInt()!=count)
            qFatal("Unexpected help rows for %s: %d",qPrintable(term),rows->property("count").toInt());
    };
    // Application routes work without a project. Neither help nor focus restoration
    // should change the search being edited or start a repository operation.
    auto *query=visibleChild(window->contentItem(),"repositorySearch");
    check(query);
    query->forceActiveFocus();
    // The first Wayland expose can precede delivery of keyboard focus.
    check(QTest::qWaitFor([&]{return QGuiApplication::focusWindow()==window && query->hasActiveFocus();}));
    query->setProperty("text","keep this");
    QTest::keyClick(window,Qt::Key_F1);
    shot("shortcuts");
    helpSearch("Open selected project",1);
    helpSearch("Application menu F10",1);
    helpSearch(QKeySequence("Ctrl+Shift+Down").toString(QKeySequence::NativeText),0);
    helpSearch(QKeySequence(control|Qt::Key_Tab).toString(QKeySequence::NativeText),0);
    QTest::keyClick(window,Qt::Key_Escape);
    check(query->hasActiveFocus() && query->property("text")=="keep this");
    query->setProperty("text","");
    QTest::keyClick(window,Qt::Key_F10);
    check(visibleChild(window->contentItem(),"menu-Settings"));
    shot("application-menu");
    QTest::keyClick(window,Qt::Key_Down);
    QTest::keyClick(window,Qt::Key_Return);
    helpSearch("Keyboard shortcuts",1);
    click("closeReference");
    check(query->hasActiveFocus());
    click("applicationMenu"); click("menu-Keyboard shortcuts");
    helpSearch("Application menu F10",1);
    click("closeReference");
    check(query->hasActiveFocus());
    click("applicationMenu"); click("menu-About Refspec");
    auto *build=visibleChild(window->contentItem(),"buildVersion");
    check(build && !app.applicationVersion().isEmpty() && build->property("text").toString().endsWith(app.applicationVersion()));
    shot("about");
    click("closeReference");
    FileHandler files;
    QDesktopServices::setUrlHandler("file",&files,"opened");
    click("applicationMenu"); click("menu-Open configuration folder");
    check(QTest::qWaitFor([&]{return files.last.toLocalFile()==QFileInfo(QSettings().fileName()).absolutePath();}));
    click("applicationMenu"); click("menu-Open cache folder");
    check(QTest::qWaitFor([&]{return files.last.toLocalFile()==QStandardPaths::writableLocation(QStandardPaths::CacheLocation);}));
    QDesktopServices::unsetUrlHandler("file");
    QSignalSpy identities(&browser,&Browser::publicKeysReady);
    click("applicationMenu"); click("menu-SSH identities");
    check(QTest::qWaitFor([&]{return identities.size()==1;}));
    check(visibleChild(window->contentItem(),"emptyIdentities"));
    check(!QFileInfo::exists("../.ssh"));
    shot("ssh-empty");
    check(QDir(home.path()).mkdir(".ssh"));
    const QByteArray publicKey="ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAABAgMEBQYHCAkKCwwNDg8QERITFBUWFxgZGhscHR4f test@example.invalid";
    save("../.ssh/device.pub",publicKey+"\n");
    save("../.ssh/private","secret");
    check(QFile::link("private","../.ssh/link.pub"));
    save("../.ssh/invalid.pub","invalid key");
    click("reloadIdentities");
    check(QTest::qWaitFor([&]{return identities.size()==2;}));
    check(identities.last().at(0).toList().size()==1 && !identities.last().at(1).toString().isEmpty());
    auto *publicText=visibleChild(window->contentItem(),"publicKey");
    check(publicText && publicText->property("text").toByteArray()==publicKey);
    click("copyFingerprint");
    check(app.clipboard()->text()=="SHA256:ZkAslGjFiUHdGf/WUL8rQvkib4PTvQatUV0OUQSncCA");
    click("copyPublicKey");
    check(app.clipboard()->text()==publicKey);
    save("../.ssh/work.pub",publicKey+" work\n");
    check(QFile::remove("../.ssh/invalid.pub"));
    click("reloadIdentities");
    check(QTest::qWaitFor([&]{return identities.size()==3;}));
    click("identity-1");
    check(publicText->property("text").toByteArray()==publicKey+" work");
    shot("ssh-identities");
    click("closeReference");
    check(!browser.busy() && browser.tabs().isEmpty());
    // Without a repository, the welcome action must launch in the home directory.
    const auto savedPath=qgetenv("PATH");
    const auto welcomeTerminal=home.filePath("konsole");
    save(welcomeTerminal,"#!/bin/sh\nprintf '%s' \"$PWD\" > \"$HOME/welcome-dir\"\n");
    check(QFile::setPermissions(welcomeTerminal,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    qputenv("PATH",home.path().toUtf8()+":"+savedPath);
    check(QStandardPaths::findExecutable("konsole")==welcomeTerminal);
    const auto terminalCommand=[&](const QString &program,const QString &args) {
        QSignalSpy results(&work,&Workspace::programsReady);
        const auto ticket=work.inspectPrograms({{"terminal",program},{"terminalArgs",args}});
        check(QTest::qWaitFor([&]{return !results.isEmpty() && results.last()[0].toInt()==ticket;}));
        return results.last()[1].toMap()["terminal"].toMap();
    };
    const auto detected=terminalCommand({},"--directory {repo}");
    check(detected["program"]==welcomeTerminal && detected["arguments"]=="--workdir {repo}");
    check(terminalCommand(welcomeTerminal,{})["arguments"].toString().isEmpty());
    click("welcomeTerminal");
    QFile welcomeDir(home.filePath("welcome-dir"));
    check(QTest::qWaitFor([&]{return welcomeDir.size()>0;}));
    qputenv("PATH",savedPath);
    check(QFile::remove(welcomeTerminal));
    check(welcomeDir.open(QIODevice::ReadOnly) && welcomeDir.readAll()==home.path().toUtf8());
    check(browser.tabs().isEmpty() && work.root().isEmpty());
    const auto find=[&](const QString &name,bool staged=false) {
        for (const auto &item : work.files()) {
            auto row=item.toMap();
            if (row["path"]==name && row["staged"].toBool()==staged) return row["index"].toInt();
        }
        qFatal("Missing %s",qPrintable(name));
    };
    const auto choose=[&](const QString &name,bool staged=false) {work.choose(find(name,staged)); wait();};
    const auto command=[&](const QString &verb,QVariantMap params={}) {
        work.prepare(verb);
        wait();
        work.run(verb,params);
        wait();
    };

    QByteArray original="/* crossfade\n   sample-rate converter\n*/\nfloat mix(float a, float b) {\n    float t = 0.5f;\n";
    original+="    return a * (1-t) + b*t;\n}\n\n// Keep the clock stable\nstruct Clock {\n    int tick = 1;\n};\n\n";
    original+="int rate = 44100;\n";
    const auto name=QString("Mixer.cpp");
    save(name,original);
    save("old.txt","old\n");
    browser.open(root);
    wait();
    const auto tally=[&](const QString &name) {
        auto *item=visibleChild(window->contentItem(),name+"Tally");
        check(item);
        return item->property("text").toString();
    };
    const auto pageBounds=[&] {
        QList<QRectF> bounds;
        for (auto name : {"dashboardPage","changesPage","stashesPage","layouts"}) {
            auto *item=visibleChild(window->contentItem(),name);
            check(item);
            bounds.append(item->mapRectToScene(item->boundingRect()));
        }
        return bounds;
    };
    // Repository discovery can finish before the newly visible command bar is laid out.
    {
        QSignalSpy frames(window,&QQuickWindow::frameSwapped);
        window->update();
        check(QTest::qWaitFor([&]{return !frames.isEmpty();}));
    }
    check(QTest::qWaitFor([&]{return tally("changes")=="2" && tally("stashes")=="0";}));
    check(work.section()=="dashboard" && work.files().isEmpty() && work.stashes().isEmpty());
    const auto beforeCounts=pageBounds();
    QTest::keyClick(window,Qt::Key_2,Qt::AltModifier);
    wait();
    check(work.section()=="changes" && work.files().size()==2);
    click("stashesPage"); wait();
    check(work.section()=="stashes" && work.stashes().isEmpty());
    check(tally("changes")=="2" && tally("stashes")=="0" && beforeCounts==pageBounds());
    check(!visibleChild(window->contentItem(),"workDiff") && !visibleChild(window->contentItem(),"operation-apply"));
    shot("stashes-empty");
    click("emptyStashChanges"); wait();
    check(work.section()=="changes" && work.files().size()==2 && visibleChild(window->contentItem(),"workDiff"));
    click("dashboardPage"); wait();
    check(work.section()=="dashboard" && visibleChild(window->contentItem(),"history"));
    check(tally("changes")=="2" && tally("stashes")=="0");
    click("changesPage"); wait();
    check(work.section()=="changes" && work.files().size()==2);
    click("stagePath-0"); wait();
    check(git({"diff","--cached","--name-only"})=="Mixer.cpp\n");
    click("unstagePath-0"); wait();
    check(git({"diff","--cached","--name-only"}).isEmpty() && QFileInfo::exists(name));
    const auto pathMenu=[&](const QString &group,const QString &action) {
        auto *view=visibleChild(window->contentItem(),group);
        check(view);
        menu(visibleChild(view,"path-0"),action);
        click("menu-"+action); wait();
    };
    pathMenu("unstaged","Stage file");
    check(git({"ls-files"})=="Mixer.cpp\n" && git({"show",":Mixer.cpp"})==original);
    pathMenu("staged","Unstage file");
    check(git({"ls-files"}).isEmpty() && QFileInfo::exists(name));
    save("Z [literal].txt","later\n");
    work.refresh(); wait();
    const auto selectPath=[&](const QString &group,int index,Qt::KeyboardModifiers modifiers) {
        auto *view=visibleChild(window->contentItem(),group);
        check(view);
        auto *row=visibleChild(view,"path-"+QString::number(index));
        check(row);
        QTest::mouseClick(window,Qt::LeftButton,modifiers,row->mapToScene(row->boundingRect().center()).toPoint());
        wait();
    };
    QTest::qWait(75);
    selectPath("unstaged",0,Qt::NoModifier);
    selectPath("unstaged",1,Qt::ControlModifier);
    check(visibleChild(window->contentItem(),"stageGroup")->property("text")=="Stage 2");
    click("stageGroup"); wait();
    check(git({"diff","--cached","--name-only"})=="Mixer.cpp\nold.txt\n");
    selectPath("staged",0,Qt::NoModifier);
    selectPath("staged",1,Qt::ShiftModifier);
    QTest::keyClick(window,Qt::Key_Space); wait();
    check(git({"diff","--cached","--name-only"}).isEmpty());
    check(QFile::remove("Z [literal].txt"));
    work.refresh(); wait();
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier | Qt::ShiftModifier); wait();
    check(find(name,true)>=0);
    work.run("unstageAll"); wait();
    check(find(name)>=0);
    work.run("stageAll"); wait();
    work.setDraft("Initial mix");
    work.run("commit"); wait();
    check(!browser.head().isEmpty() && work.draft().isEmpty() && work.files().isEmpty());
    // Compare the index against edited bytes without changing history.
    {
        QImage sample(160,100,QImage::Format_RGB32);
        sample.fill(QColor("#5777a3"));
        check(sample.save("before.png"));
        git({"add","before.png"});
        sample.fill(QColor("#ad8734"));
        check(sample.save("before.png"));
        save("opaque.bin",QByteArray("abc\0def",7));
        work.refresh(); wait();
        auto *unstaged=visibleChild(window->contentItem(),"unstaged");
        check(unstaged);
        const auto selectMedia=[&](const QString &name) {
            auto *item=unstaged->property("contentItem").value<QQuickItem *>();
            const auto row=[&]() -> QQuickItem * {
                for (auto *path : item->childItems())
                    if (path->property("path")==name) return path;
                return nullptr;
            };
            check(QTest::qWaitFor([&]{return row();}));
            const auto button=row();
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                              button->mapToScene(button->boundingRect().center()).toPoint());
            wait();
            check(work.file()==find(name));
        };
        selectMedia("before.png");
        check(work.media()["type"]=="image" && work.media()["sides"].toList().size()==2);
        check(QTest::qWaitFor([&]{
            auto *image=visibleChild(window->contentItem(),"previewImage-1");
            return image && image->property("sourceSize").toSize()==sample.size();
        }));
        for (const auto *id:{"diff-syntax","diff-wrap","diff-split"}) {
            auto *key=visibleChild(window->contentItem(),id);
            check(key && !key->isEnabled() && !key->property("latched").toBool());
        }
        shot("image-diff");
        selectMedia("opaque.bin");
        check(work.media()["type"]=="binary");
        check(work.media()["sides"].toList().at(1).toMap()["bytes"].toByteArray()==QByteArray("abc\0def",7));
        shot("byte-diff");
        git({"restore","--staged","before.png"});
        check(QFile::remove("before.png") && QFile::remove("opaque.bin"));
        work.refresh(); wait();
    }
    {
        const auto data=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
#ifdef Q_OS_MACOS
        // Foundation may spell the physical /private/var path as /var.
        const auto support=home.filePath("Library/Application Support");
        check(QDir().mkpath(support) && QFileInfo(data)==QFileInfo(support));
#else
        check(data==home.path() || data.startsWith(home.path()+"/"));
#endif
        const auto syntax=QDir(data).filePath("org.kde.syntax-highlighting/syntax");
        check(QDir().mkpath(syntax));
        const auto language=[&](int version,QByteArray keyword,bool overrideLikeC4=false) {
            auto xml=QByteArray(R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE language>
<language name="Refspec Test" version="VERSION" kateversion="5.0" section="Other" extensions="*.rsdemo">
 <highlighting>
  <contexts><context name="Entry" attribute="Normal" lineEndContext="#stay">
   <StringDetect String="TOKEN" attribute="Keyword" context="#stay"/>
  </context></contexts>
  <itemDatas><itemData name="Normal" defStyleNum="dsNormal"/><itemData name="Keyword" defStyleNum="dsKeyword"/></itemDatas>
 </highlighting>
</language>)");
            if (overrideLikeC4) xml.replace("Refspec Test","LikeC4").replace("*.rsdemo","*.c4");
            save(syntax+(overrideLikeC4 ? "/likec4.xml" : "/test.xml"),xml.replace("VERSION",QByteArray::number(version)).replace("TOKEN",keyword));
        };
        const QString source="change.rsdemo";
        save(source,"ALPHA BETA\n");
        language(1,"ALPHA");
        work.refresh(); wait();
        choose(source);
        const auto before=work.lines().first().toMap();
        check(before["rich"].toString().contains(">ALPHA</font>"));
        language(2,"BETA");
        choose(source);
        const auto after=work.lines().first().toMap();
        check(after["rich"].toString().contains(">BETA</font>") && before["line"]==after["line"]);
        check(QFile::remove(source));
        // A newer user definition replaces the resource without a restart.
        // Removing it must restore the bundled grammar, including lexer state.
        const QString model="example.c4", architecture="example.daedalus";
        save(model,"model {\n  server = component 'API'\n  /*\n  model\n  */\n}\n");
        save(architecture,"model {\n  server = component 'API' { metadata { architectureState 'observed' } }\n  /*\n  model\n  */\n  a -[contains]-> b\n}\n");
        work.refresh(); wait(); choose(model);
        const auto rich=[&](int line){return work.lines().at(line).toMap()["rich"].toString();};
        check(rich(0).contains(">model</font>") && !rich(3).contains(">model</font>"));
        shot("likec4");
        language(42,"server",true);
        choose(model);
        check(!rich(0).contains(">model</font>") && rich(1).contains(">server</font>"));
        choose(architecture);
        check(rich(1).contains(">server</font>") && rich(1).contains(">architectureState</font>"));
        check(QFile::remove(syntax+"/likec4.xml"));
        choose(model);
        check(rich(0).contains(">model</font>"));
        choose(architecture);
        check(rich(0).contains(">model</font>") && !rich(3).contains(">model</font>"));
        check(rich(1).contains(">architectureState</font>") && rich(5).contains(">-[contains]-&gt;</font>"));
        check(QFile::remove(model) && QFile::remove(architecture));
    }
    {
        const QString file="Scope.cpp";
        const auto block=QByteArray("/*\n")+QByteArray("sample\n").repeated(120)+"int sample;\n*/\n";
        save(file,block);
        work.refresh(); wait();
        choose(file);
        check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"diffMap")!=nullptr;},1500));
        check(visibleChild(window->contentItem(),"operation-ignore"));
        auto *map=visibleChild(window->contentItem(),"diffMap");
        auto *left=visibleChild(window->contentItem(),"mapRunner0");
        auto *right=visibleChild(window->contentItem(),"mapRunner1");
        check(left && right && map->width()>=8);
        check(left->mapToItem(map,{left->width(),0}).x()<=0 && right->mapToItem(map,{0,0}).x()>=map->width());
        shot("diff-map");
        const auto comment=work.lines().at(121).toMap()["rich"].toString();
        check(comment.contains("<font") && !comment.contains(">int</font>"));
        save(file,QByteArray("//")+block.mid(2));
        work.refresh(); wait();
        choose(file);
        const auto code=work.lines().at(121).toMap()["rich"].toString();
        check(code.contains(">int</font>") && code!=comment);
        work.savePrefs({{"theme","Breeze Dark"}}); wait();
        check(work.lines().at(121).toMap()["rich"].toString()!=code);
        work.savePrefs({{"theme","Atom One Dark"}}); wait();
        check(work.lines().at(121).toMap()["rich"]==code);
        save(file,"// "+QByteArray("wide line ").repeated(32)+"\n"+block);
        work.refresh(); wait(); choose(file);
        click("diff-split");
        click("diff-wrap");
        shot("diff-scroll");
        check(QTest::qWaitFor([&]{
            auto *horizontal=visibleChild(window->contentItem(),"horizontalRail");
            return horizontal && visibleChild(horizontal,"scrollGrip") && visibleChild(window->contentItem(),"diffMap");
        }));
        click("diff-wrap");
        click("diff-split");
        check(QFile::remove(file));
    }
    auto edit=original;
    edit.replace("0.5f","0.25f").replace("44100","48000");
    save(name,edit);
    save("-odd \"path\"\nfoo","content\n");
    save("notes.md","# Release notes\n");
    const auto nested=QString("src/engine/processing/channels/track/Mixer.cpp");
    check(QDir().mkpath(QFileInfo(nested).path()));
    save(nested,original);
    work.refresh(); wait();
    choose(name);
    check(work.lines().size()>5 && work.split().size()<work.lines().size());
    auto *diff=visibleChild(window->contentItem(),"workDiff");
    check(diff);
    const auto changesTop=diff->mapToScene({0,0}).y();
    auto *discardFile=visibleChild(diff,"operation-discard");
    auto *stageHunk=visibleChild(diff,"applyHunk");
    check(discardFile && stageHunk && discardFile->property("kind")!=stageHunk->property("kind"));
    check(discardFile->mapToItem(diff,{0,0}).y()>diff->height()-50);
    QTest::keyClick(window,Qt::Key_End,Qt::ControlModifier|Qt::AltModifier);
    check(diff->property("block")==1 && diff->property("hunk")==1);
    auto *changeScreen=visibleChild(diff,"changePosition");
    auto *hunkScreen=visibleChild(diff,"hunkPosition");
    check(changeScreen && hunkScreen);
    const auto positions=[&]{return qMakePair(changeScreen->mapRectToScene(changeScreen->boundingRect()),
                                              hunkScreen->mapRectToScene(hunkScreen->boundingRect()));};
    const auto seats=positions();
    check(changeScreen->property("fullText")=="Change 2/2" && hunkScreen->property("fullText")=="Hunk 2/2");
    shot("diff-instruments");
    if (qEnvironmentVariableIsSet("REFSPEC_SHOTS")) {
        const auto size=window->size();
        window->resize(860,540);
        shot("diff-narrow");
        window->resize(size);
        QTest::qWait(200);
    }
    QTest::keyClick(window,Qt::Key_Home,Qt::ControlModifier|Qt::AltModifier);
    check(diff->property("block")==0);
    check(changeScreen->property("fullText")=="Change 1/2" && hunkScreen->property("fullText")=="Hunk 1/2");
    check(positions()==seats);
    click("diff-lastChange");
    check(diff->property("block")==1);
    click("diff-firstChange");
    check(diff->property("block")==0);
    click("diff-nextChange");
    check(diff->property("block")==1);
    click("diff-prevChange");
    check(diff->property("block")==0);
    click("diff-contextMore"); wait();
    check(work.diffOptions()["contextLines"]==4);
    click("diff-contextLess"); wait();
    check(work.diffOptions()["contextLines"]==3);
    click("diff-full"); wait();
    check(work.lines().size()>original.count('\n') && work.diffOptions()["fullText"].toBool());
    const auto fullPatch=work.lines();
    check(std::count_if(fullPatch.cbegin(),fullPatch.cend(),[](const auto &row){return row.toMap()["sign"]=="@";})==1);
    QTest::keyClick(window,Qt::Key_Down,Qt::ControlModifier|Qt::AltModifier);
    check(diff->property("block")==1 && diff->property("hunk")==0);
    click("diff-full"); wait();
    click("diff-spaces"); wait();
    check(!visibleChild(window->contentItem(),"applyHunk"));
    work.run("stage",{{"hunk",0}}); wait(true);
    check(git({"show",":Mixer.cpp"})==original);
    click("clearDiffFilters"); wait();
    work.copyPatch();
    check(QGuiApplication::clipboard()->text().toUtf8()==git({"diff","--full-index","--",name}));
    // A clipboard patch must apply without --recount. Select just one
    // added line of a replacement to exercise adjusted hunk ranges.
    QVariantList insert;
    for (const auto &item : work.lines()) {
        const auto line=item.toMap();
        if (line["sign"]=="+") insert << line["ordinal"];
    }
    check(insert.size()==2);
    work.copyPatch(0,insert);
    save("../selection.patch",QGuiApplication::clipboard()->text().toUtf8());
    git({"apply","--cached","--check","../selection.patch"});
    const auto compareTool=home.filePath("compare-snapshots");
    save(compareTool,"#!/bin/sh\nset -e\ncp \"$1\" \"$HOME/left\"\ncp \"$2\" \"$HOME/right\"\ntouch \"$HOME/done\"\n");
    check(QFile::setPermissions(compareTool,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    work.savePrefs({{"difftool",compareTool}}); wait();
    const auto external=[&](QByteArray left,QByteArray right){
        auto *pane=visibleChild(window->contentItem(),work.section()=="dashboard" ? "review" : "workDiff");
        check(pane && QTest::qWaitFor([&]{return pane->property("keys").toBool();}));
        check(work.prefs()["difftool"]==compareTool);
        QTest::keyClick(window,Qt::Key_D,Qt::ShiftModifier|Qt::ControlModifier);
        wait();
        if (!QTest::qWaitFor([&]{return QFileInfo::exists("../done");},3000))
            qFatal("External comparison in %s failed: %s",qPrintable(work.section()),qPrintable(work.error()));
        QFile a("../left"),b("../right");
        check(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
        check(a.readAll()==left && b.readAll()==right);
        check(a.remove() && b.remove() && QFile::remove("../done"));
    };
    external(original,edit);
    QTest::keyClick(window,Qt::Key_F1);
    helpSearch(QKeySequence("Ctrl+Shift+D").toString(QKeySequence::NativeText),1);
    helpSearch("Next hunk",1);
    helpSearch("First change",1);
    window->activeFocusItem()->setProperty("text","Diff");
    shot("shortcuts-diff");
    QTest::keyClick(window,Qt::Key_Escape);
    shot("diff-tools");
    click("operation-discard"); wait();
    check(visibleChild(window->contentItem(),"confirmCommand"));
    shot("discard-file");
    QTest::keyClick(window,Qt::Key_Escape);
    wait();
    menu(visibleChild(window->contentItem(),"diffCell-0"),"Discard hunk…");
    click("menu-Discard hunk…");
    shot("discard-hunk");
    click("diffConfirm"); wait();
    auto afterDiscard=original;
    afterDiscard.replace("44100","48000");
    QFile edited(name);
    check(edited.open(QIODevice::ReadOnly) && edited.readAll()==afterDiscard);
    edited.close();
    check(git({"show",":Mixer.cpp"})==original);
    auto blank=original;
    blank.replace("float t","float   t");
    save(name,blank);
    work.refresh(); wait(); choose(name);
    click("diff-spaces"); wait();
    check(work.lines().isEmpty() && work.summary().contains("whitespace"));
    click("clearDiffFilters"); wait();
    check(!work.lines().isEmpty());
    save(name,edit);
    work.refresh(); wait(); choose(name);
    work.run("stage",{{"hunk",0}}); wait();
    auto first=original;
    first.replace("0.5f","0.25f");
    check(git({"show",":Mixer.cpp"})==first);
    check(work.files().at(find(name)).toMap()["partial"].toBool());
    check(work.changeCount()==work.files().size()-1);
    work.setDraft("Prepare the crossfade API\n\nUse a shorter transition between channels.");
    choose(name,true);
    QTest::qWait(65);
    auto *pathView=visibleChild(window->contentItem(),"unstaged");
    check(pathView && find(nested)!=find(name));
    bool label=false;
    for (auto *item : pathView->property("contentItem").value<QQuickItem *>()->childItems()) {
        if (item->property("path")!=nested) continue;
        auto *caption=visibleChild(item,"pathLabel");
        label=caption && caption->property("text")==nested && item->property("cut").toInt()<0 && item->height()>=caption->implicitHeight();
    }
    check(label);
    check(diff->mapToScene({0,0}).y()==changesTop && !visibleChild(diff,"operation-discard"));
    shot("changes");
    menu(visibleChild(pathView,"path-0"),"Stage file");
    shot("path-menu");
    QTest::keyClick(window,Qt::Key_Escape);
    menu(visibleChild(window->contentItem(),"diffCell-0"),"Copy line");
    QTest::keyClick(window,Qt::Key_Escape);
    menu(visibleChild(window->contentItem(),"tab-0"),"Copy repository path");
    QTest::keyClick(window,Qt::Key_Escape);
    check(work.files().at(work.file()).toMap()["staged"].toBool());
    check(QFile::remove(nested));
    work.refresh(); wait();
    choose(name,true);
    QVariantList selection;
    for (const auto &line : work.lines()) {
        auto row=line.toMap();
        if (row["sign"]=="+" || row["sign"]=="-") selection << row["ordinal"];
    }
    work.run("unstage",{{"lines",selection}}); wait();
    check(git({"show",":Mixer.cpp"})==original);
    choose(name);
    work.run("stage",{{"lines",QVariantList{selection.last()}}}); wait();
    auto added=original;
    added.replace("    float t = 0.5f;\n","    float t = 0.5f;\n    float t = 0.25f;\n");
    check(git({"show",":Mixer.cpp"})==added);
    choose(name,true);
    work.run("unstage"); wait();
    choose(name);
    work.run("stage",{{"hunk",1}}); wait();
    auto second=original;
    second.replace("44100","48000");
    check(git({"show",":Mixer.cpp"})==second);
    choose(name);
    save(name,edit+"// outside\n");
    work.run("stage",{{"hunk",0}}); wait(true);
    check(git({"show",":Mixer.cpp"})==second);
    work.refresh(); wait();
    choose(name);
    // Four paths overflow the short inspector even with compact rows.
    save("release.txt","release\n");
    git({"add","notes.md","release.txt"});
    work.run("stage"); wait(true);
    check(git({"show",":Mixer.cpp"})==second);
    work.refresh(); wait();
    choose("-odd \"path\"\\nfoo");
    work.run("stage"); wait();
    check(git({"show",":-odd \"path\"\nfoo"})=="content\n");
    save(".git/hooks/pre-commit","#!/bin/sh\necho hook-edited >> old.txt\necho rejected >&2\nexit 1\n");
    check(QFile::setPermissions(".git/hooks/pre-commit",QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    work.run("commit"); wait(true);
    check(work.error().contains("rejected") && work.draft().startsWith("Prepare"));
    check(QFile::remove(".git/hooks/pre-commit"));
    work.refresh(); wait();
    work.run("commit"); wait();
    check(git({"show","HEAD:Mixer.cpp"})==second);
    check(git({"show","HEAD:old.txt"})=="old\n");
    check(!work.files().isEmpty());
    command("stash",{{"value","Before resampling"}});
    work.show("stashes"); wait();
    check(work.stashes().size()==1 && work.files().size()>=2);
    check(tally("stashes")=="1" && beforeCounts==pageBounds());
    check(visibleChild(window->contentItem(),"operation-apply") && visibleChild(window->contentItem(),"operation-drop"));
    check(!visibleChild(diff,"operation-discard"));
    shot("stashes");
    click("stash-0"); wait();
    menu(visibleChild(window->contentItem(),"stash-0"),"Copy message");
    click("menu-Copy message");
    check(QGuiApplication::clipboard()->text()==work.stashes().first().toMap()["title"]);
    click("stash-0"); wait();
    QTest::keyClick(window,Qt::Key_C,Qt::ControlModifier);
    check(QGuiApplication::clipboard()->text()==work.stashes().first().toMap()["title"].toString());
    QTest::keyClick(window,Qt::Key_Delete);
    check(visibleChild(window->contentItem(),"confirmCommand") && git({"stash","list"}).count('\n')==1);
    QTest::keyClick(window,Qt::Key_Escape);
    menu(visibleChild(window->contentItem(),"stash-0"),"Export patch…");
    QTest::keyClick(window,Qt::Key_Escape);
    QFile savedPatch(home.filePath("saved.patch"));
    browser.saveStash(work.root(),work.stashes().first().toMap()["id"].toString(),QUrl::fromLocalFile(savedPatch.fileName())); wait();
    check(savedPatch.open(QIODevice::ReadOnly) && savedPatch.readAll()==git({"stash","show","-p","--binary","--include-untracked"}));
    menu(visibleChild(window->contentItem(),"stash-0"),"Apply and keep…");
    QTest::keyClick(window,Qt::Key_Escape);
    work.run("apply"); wait();
    check(work.stashes().size()==1);
    git({"stash","push","-qm","Newer"});
    work.run("drop"); wait(true);
    check(git({"stash","list"}).count('\n')==2);
    work.refresh(); wait();
    work.chooseStash(0); wait();
    work.run("pop"); wait();
    check(work.stashes().size()==1);

    work.show("changes"); wait();
    work.run("stageAll"); wait();
    work.setDraft("Commit local changes");
    work.run("commit"); wait();
    command("branch",{{"value","feature/test"},{"extra",browser.head()}});
    check(browser.branch()=="feature/test");
    save("old.txt","side\n"); git({"commit","-qam","Side change"});
    work.refresh(); wait();
    const auto master=QString::fromLatin1(git({"rev-parse","master"}).trimmed());
    command("switch",{{"value","master"},{"extra",master}});
    save("old.txt","main\n"); git({"commit","-qam","Main change"});
    work.refresh(); wait();
    const auto feature=QString::fromLatin1(git({"rev-parse","feature/test"}).trimmed());
    work.prepare("merge"); wait();
    work.run("merge",{{"value",feature}}); wait(true);
    work.refresh(); wait();
    check(work.operation()=="merge" && work.conflict()["editable"].toBool());
    work.editResolution("draft\n");
    work.show("dashboard");
    work.show("changes"); wait();
    check(work.conflict()["edit"]=="draft\n");
    work.editResolution(work.conflict()["result"].toString());
    work.refresh(); wait();
    check(work.conflict()["ours"]=="main\n" && work.conflict()["theirs"]=="side\n");
    shot("resolve");
    click("bothBlocks"); click("menu-Stage 3 then 2");
    check(work.conflict()["edit"]=="side\nmain\n");
    click("undoBlock");
    click("bothBlocks"); click("menu-Stage 2 then 3");
    check(work.conflict()["edit"]=="main\nside\n");
    click("undoBlock");
    click("acceptIncomingBlock");
    check(work.conflict()["edit"]=="side\n");
    const auto merger=home.filePath("merge helper");
    save(merger,"#!/bin/sh\ncat \"$1\" \"$2\" > \"$3\"\n");
    check(QFile::setPermissions(merger,QFile::ReadOwner|QFile::ExeOwner));
    const auto unmerged=git({"ls-files","-u"});
    work.savePrefs({{"mergeProgram",merger},{"mergeArgs","{local} {remote} {merged}"}}); wait();
    click("externalMerge");
    QTest::keyClick(window,Qt::Key_Escape);
    check(work.conflict()["edit"]=="side\n");
    click("externalMerge");
    click("confirmCommand"); wait();
    QFile mergedResult("old.txt");
    check(mergedResult.open(QIODevice::ReadOnly) && mergedResult.readAll()=="main\nside\n");
    check(!unmerged.isEmpty() && git({"ls-files","-u"})==unmerged);
    check(work.conflict()["edit"]=="main\nside\n");
    work.savePrefs({{"mergeProgram",""},{"mergeArgs",""}}); wait();
    work.run("resolve",{{"message","main\nside\n"}}); wait();
    work.run("stage",{{"option",true}}); wait();
    click("operation-continue");
    click("confirmCommand"); wait();
    check(git({"show","HEAD:old.txt"})=="main\nside\n");
    git({"init","-q","--bare","../remote"});
    command("remote",{{"value","origin"},{"extra",home.filePath("remote")}});
    QTest::keyClick(window,Qt::Key_Up,Qt::ControlModifier|Qt::ShiftModifier); wait();
    check(visibleChild(window->contentItem(),"newRemoteBranch"));
    shot("push-new");
    QTest::keyClick(window,Qt::Key_Escape);
    work.prepare("push"); wait();
    git({"remote","set-url","origin",home.filePath("different")});
    work.run("push",{{"value","origin"},{"extra","master"}}); wait(true);
    check(work.error().contains("Remotes changed"));
    git({"remote","set-url","origin",home.filePath("remote")});
    command("push",{{"value","origin"},{"extra","master"},{"option",true}});
    check(git({"--git-dir=../remote","rev-parse","master"}).trimmed()==browser.head().toLatin1());
    command("fetch",{{"value","origin"}});
    command("pull",{{"value","origin"},{"extra","master"}});
    work.show("dashboard"); wait();
    auto *fetchButton=visibleChild(window->contentItem(),"command-fetch");
    check(fetchButton);
    QSignalSpy transfers(&work,&Workspace::completed);
    QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,fetchButton->mapToScene(fetchButton->boundingRect().center()).toPoint());
    wait();
    check(!visibleChild(window->contentItem(),"sheet-fetch") && transfers.size()==1 && transfers.last()[0]=="fetch");
    QTest::keyClick(window,Qt::Key_Down,Qt::ControlModifier|Qt::ShiftModifier); wait();
    check(transfers.size()==2 && transfers.last()[0]=="pull" && !visibleChild(window->contentItem(),"sheet-pull"));
    QTest::keyClick(window,Qt::Key_Up,Qt::ControlModifier|Qt::ShiftModifier); wait();
    check(transfers.size()==3 && transfers.last()[0]=="push" && !visibleChild(window->contentItem(),"sheet-push"));
    command("custom",{{"value","/usr/bin/printf"},{"arguments",QStringList{"%s","-user input; literal"}}});
    check(work.notice().contains("-user input; literal"));
    work.show("dashboard"); wait();
    const auto enterAction=[&](const QString &field,const QString &text) {
        auto *edit=visibleChild(window->contentItem(),"input-"+field);
        check(edit);
        edit->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier);
        QGuiApplication::clipboard()->setText(text);
        QTest::keyClick(window,Qt::Key_V,Qt::ControlModifier);
        check(QTest::qWaitFor([&]{return edit->property("text")==text;}));
    };
    const auto searchHistory=[&](const QString &mode,const QString &queryText) {
        QTest::keyClick(window,Qt::Key_F,Qt::ControlModifier|Qt::ShiftModifier);
        check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"sheet-search");}));
        const int steps=QStringList{"message","author","path","id","content"}.indexOf(mode);
        check(steps>=0);
        if (steps) {
            click("choice-mode");
            for (int i=0;i<steps;++i) QTest::keyClick(window,Qt::Key_Down);
            QTest::keyClick(window,Qt::Key_Return);
        }
        check(visibleChild(window->contentItem(),"input-mode")->property("text")==mode);
        enterAction("query",queryText);
        click("confirmCommand"); wait();
        check(!visibleChild(window->contentItem(),"sheet-search"));
    };
    searchHistory("author","test");
    check(browser.history()->rowCount()>=4);
    searchHistory("message","Side change");
    check(browser.history()->rowCount()==1 && browser.commit()["id"]==feature);
    searchHistory("content","0.25f");
    check(browser.history()->total()==git({"log","--format=%H","--no-patch","-S0.25f","HEAD","--branches","--remotes","--"}).trimmed().split('\n').size());
    searchHistory("path","Mixer.cpp");
    check(browser.history()->rowCount()==3);
    searchHistory("id",feature.left(12));
    check(browser.history()->rowCount()==1 && browser.commit()["id"]==feature);
    browser.browse(-1); wait();
    browser.compareTo(feature); wait();
    check(browser.comparisonBase()==feature && !browser.files().isEmpty());
    click("swapComparison"); wait();
    check(browser.comparisonBase()==browser.head() && browser.commit()["id"]==feature);
    browser.select(0); wait();
    browser.browse(-2); wait();
    click("nav-remote/origin");
    int mixer=-1;
    for (int i=0;i<browser.history()->rowCount();++i)
        if (browser.history()->row(i)["subject"]=="Prepare the crossfade API") mixer=i;
    check(mixer>=0);
    click("revision-"+QString::number(mixer)); wait();
    check(browser.commit()["id"]==browser.history()->row(mixer)["id"] && browser.file()==-1);
    auto *paths=visibleChild(window->contentItem(),"changes");
    check(paths && !browser.files().isEmpty());
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,paths->mapToScene(QPointF(68,52)).toPoint());
    wait();
    check(browser.file()==1 && browser.files().at(1).toMap()["path"]=="Mixer.cpp" && visibleChild(window->contentItem(),"history") && visibleChild(window->contentItem(),"review"));
    const auto inspectWindow=[&](bool working) {
        if (!working) click("detachCommit");
        else {
            menu(visibleChild(window->contentItem(),"revision-"+QString::number(mixer)),"Compare with working tree");
            click("menu-Compare with working tree");
        }
        QQuickWindow *inspector=nullptr;
        check(QTest::qWaitFor([&]{
            for (auto *candidate : QGuiApplication::topLevelWindows())
                if (candidate->objectName()=="snapshotWindow" && candidate->isVisible()) inspector=qobject_cast<QQuickWindow *>(candidate);
            return inspector && inspector->isExposed();
        }));
        auto *model=inspector->property("browser").value<Browser *>();
        check(model && model!=&browser && QTest::qWaitFor([&]{ return !model->busy(); }));
        check(model->commit()["id"]==browser.commit()["id"] && model->error().isEmpty() && !model->files().isEmpty());
        if (working) check(model->files().size()==git({"diff","--name-only","--no-renames",browser.commit()["id"].toString(),"--"}).count('\n'));
        else check(model->files().size()==browser.files().size() && model->file()==0 && browser.file()==1);
        if (qEnvironmentVariableIsSet("REFSPEC_SHOTS")) {
            QTest::qWait(180);
            check(inspector->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+(working?"/working-tree.png":"/inspector.png")));
        }
        inspector->close();
        window->requestActivate();
        check(QTest::qWaitForWindowActive(window));
    };
    inspectWindow(false); inspectWindow(true);
    auto *secondRow=visibleChild(window->contentItem(),"revision-"+QString::number(mixer-1));
    check(secondRow);
    QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,secondRow->mapToScene(secondRow->boundingRect().center()).toPoint());
    menu(secondRow,"Copy 2 commit IDs");
    click("menu-Copy 2 commit IDs");
    check(QGuiApplication::clipboard()->text()==browser.history()->row(mixer-1)["id"].toString()+"\n"+browser.commit()["id"].toString());
    check(browser.file()==1);
    // Row fills meet the panel, or the left edge of a visible scroll track.
    const auto verifyRows=[&](const QString &view,const QString &entry,bool overflow) {
        auto *list=visibleChild(window->contentItem(),view);
        check(list);
        if (!QTest::qWaitFor([&]{
            auto *row=visibleChild(list,entry);
            auto *rail=visibleChild(list->parentItem(),"scrollRail");
            if (!row || !!rail!=overflow) return false;
            const auto right=rail ? rail->mapToItem(list,QPointF()).x() : list->width();
            return row->mapToItem(list,QPointF()).x()==0 && row->width()==right;
        },1200)) qFatal("Incorrect row or rail bounds for %s: %.1f content, %.1f viewport, overflow expected %d",
                       qPrintable(view),list->property("contentHeight").toReal(),list->height(),int(overflow));
    };
    verifyRows("changes","path-1",false);
    verifyRows("navigation","nav-heads",false);
    shot("inline");
    const auto currentId=browser.commit()["id"].toString();
    external(git({"show",currentId+"^:Mixer.cpp"}),git({"show",currentId+":Mixer.cpp"}));
    work.savePrefs({{"difftool",""}}); wait();
    click("focusDiff");
    click("diff-split");
    auto *comparisonPane=visibleChild(window->contentItem(),"review");
    check(comparisonPane && !comparisonPane->property("paired").toBool());
    click("diff-wrap");
    check(!comparisonPane->property("wrap").toBool());
    click("diff-marks"); wait();
    check(browser.lines().last().toMap()["rich"].toString().contains("·"));
    click("diff-syntax"); wait();
    check(!work.diffOptions()["colors"].toBool());
    shot("diff-expanded");
    // Drag over part of a marked-up line. Copy must return original text.
    auto *rendered=visibleChild(comparisonPane,"diffText-1");
    check(rendered);
    const auto advance=QFontMetricsF(rendered->property("font").value<QFont>()).horizontalAdvance("M");
    const auto begin=rendered->mapToScene({advance,7}).toPoint();
    const auto end=rendered->mapToScene({advance*6,7}).toPoint();
    QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,begin);
    QTest::mouseMove(window,end,45);
    QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,end);
    QTest::keyClick(window,Qt::Key_C,Qt::ControlModifier);
    check(QGuiApplication::clipboard()->text()==browser.lines()[1].toMap()["line"].toString().mid(1,5));
    click("diffMore");
    check(visibleChild(window->contentItem(),"menu-Save file patch…"));
    QTest::keyClick(window,Qt::Key_Escape);
    const auto patchFile=home.filePath("version.patch");
    browser.exportPatch(browser.patchTarget(),QUrl::fromLocalFile(patchFile)); wait();
    QFile historical(patchFile);
    check(historical.open(QIODevice::ReadOnly));
    check(historical.readAll()==git({"diff","--binary","--full-index",currentId+"^",currentId,"--",name}));
    // Copy from the original lines with the display marks turned on.
    click("diffCell-1");
    auto *otherLine=visibleChild(comparisonPane,"diffCell-2");
    check(otherLine);
    QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,
                      otherLine->mapToScene(otherLine->boundingRect().center()).toPoint());
    QTest::keyClick(window,Qt::Key_C,Qt::ControlModifier);
    const auto copiedLines=browser.lines()[1].toMap()["line"].toString()+"\n"+browser.lines()[2].toMap()["line"].toString();
    check(QGuiApplication::clipboard()->text()==copiedLines);
    click("diff-syntax"); wait();
    click("diff-marks"); wait();
    click("diff-wrap");
    click("diff-split");
    QTest::keyClick(window,Qt::Key_G,Qt::ControlModifier);
    QTest::qWait(55);
    auto *input=visibleChild(window->contentItem(),"diffLine");
    check(input && input->setProperty("text","1"));
    shot("diff-line");
    click("diffConfirm"); wait();
    check(work.diffOptions()["fullText"].toBool());
    check(QTest::qWaitFor([&]{return comparisonPane->property("markedRow").toInt()>=0;}));
    click("diff-full"); wait();
    click("focusDiff");
    auto *badge=visibleChild(window->contentItem(),"badge-current-master");
    menu(badge,"Copy name",0.90);
    click("menu-Copy name");
    check(QGuiApplication::clipboard()->text()=="origin/master");
    menu(badge,"Copy name",0.15);
    click("menu-Copy name");
    check(QGuiApplication::clipboard()->text()=="master" && browser.file()==1);
    menu(visibleChild(window->contentItem(),"historyColumns"),"Tags");
    click("menu-Tags");
    menu(visibleChild(window->contentItem(),"historyColumns"),"Restore columns and labels");
    click("menu-Restore columns and labels");
    auto *searchField=visibleChild(window->contentItem(),"search");
    check(searchField && searchField->setProperty("text","Test"));
    menu(searchField,"Select all");
    click("menu-Select all");
    check(searchField->property("selectedText").toString()=="Test");
    searchField->setProperty("text","");
    {
        auto *subject=visibleChild(window->contentItem(),"revision-"+QString::number(mixer));
        check(subject);
        const auto pointer=[&](int x) {
            const auto pt=subject->mapToScene({qreal(x),subject->height()/2}).toPoint();
            QTest::mouseMove(window,pt);
            check(QTest::qWaitFor([&]{
                auto *plate=visibleChild(window->contentItem(),"hintPlate");
                if (!plate) return false;
                const auto rect=plate->mapRectToScene(plate->boundingRect());
                const auto distance=std::min(qAbs(rect.left()-pt.x()),qAbs(rect.right()-pt.x()));
                return distance>=18 && distance<=24 && (rect.left()>pt.x()+14 || rect.right()<pt.x()-14) &&
                        rect.left()>=0 && rect.right()<=window->width() &&
                        rect.top()>=0 && rect.bottom()<=window->height();
            },1300));
        };
        pointer(155);
        shot("hint");
        pointer(200);
        pointer(subject->width()-34);
        shot("hint-flipped");
        auto *header=visibleChild(window->contentItem(),"historyColumns");
        QTest::mouseMove(window,header->mapToScene(header->boundingRect().center()).toPoint());
        QTest::qWait(620);
        shot("legend");
        QTest::mouseMove(window,{2,2});
    }
    menu(visibleChild(paths,"path-0"),"Copy path");
    click("menu-Copy path");
    check(browser.file()==1 && QGuiApplication::clipboard()->text()==browser.files().first().toMap()["name"]);
    menu(visibleChild(window->contentItem(),"nav-heads/master"),"Pin branch");
    click("menu-Pin branch");
    check(browser.disclosures()["pin/heads/master"].toBool());
    menu(visibleChild(window->contentItem(),"nav-pin/heads/master"),"Unpin branch");
    click("menu-Unpin branch");
    check(!browser.disclosures()["pin/heads/master"].toBool() && git({"rev-parse","master"}).trimmed()==browser.head().toLatin1());
    menu(visibleChild(window->contentItem(),"nav-heads"),"Group by folder");
    click("menu-Group by folder");
    check(browser.disclosures()["treeRefs"].toBool());
    menu(visibleChild(window->contentItem(),"nav-heads"),"Natural sort");
    click("menu-Natural sort");
    check(browser.disclosures()["sortRefs"].toBool());
    menu(visibleChild(window->contentItem(),"nav-heads"),"Flat names"); click("menu-Flat names");
    menu(visibleChild(window->contentItem(),"nav-heads/master"),"Locate in history");
    QTest::keyClick(window,Qt::Key_Escape);
    // Start on the header or panel edge just outside the painted seam.
    auto *navigation=visibleChild(window->contentItem(),"navigationDivider");
    auto *rows=visibleChild(window->contentItem(),"historyDivider");
    check(navigation && rows);
    const auto dragDivider=[&](QQuickItem *divider,QPointF from,QPoint move) {
        const auto start=divider->mapToScene(from).toPoint();
        const auto original=divider->position();
        QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,start);
        QTest::mouseMove(window,start+move);
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,start+move);
        check(divider->position()==original+move && divider->hasActiveFocus());
        check(!divider->property("visualFocus").toBool());
        QTest::keyClick(window,Qt::Key_Home);
        check(divider->position()==original);
    };
    dragDivider(navigation,{-1,24},{24,0});
    dragDivider(rows,{24,-1},{0,24});
    const auto lower=rows->y()+rows->height();
    dragDivider(navigation,{navigation->width()/2,(lower+navigation->height())/2},{24,0});
    click("focusDiff");
    check(!visibleChild(window->contentItem(),"history"));
    QTest::keyClick(window,Qt::Key_Escape);
    check(visibleChild(window->contentItem(),"history") && paths->hasActiveFocus());
    // A repository command uses HEAD even while reviewing an earlier commit.
    check(browser.commit()["id"]!=browser.head());
    const auto pathCommit=browser.commit()["id"];
    const auto pathIndex=browser.file();
    check(pathIndex>=0);
    for (const bool focused : {true,false}) {
        click("branchFocus"); wait();
        check(browser.branchFocused()==focused && browser.commit()["id"]==pathCommit);
        check(browser.file()==pathIndex && !browser.lines().isEmpty());
    }
    click("layouts");
    check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"sheet-pages");}));
    shot("layouts");
    QTest::keyClick(window,Qt::Key_Escape);
    click("branchPicker"); wait();
    check(visibleChild(window->contentItem(),"sheet-switch"));
    shot("switch");
    QTest::keyClick(window,Qt::Key_Escape);
    click("command-branch"); wait();
    check(work.context()["target"].toMap()["id"]==browser.head());
    QTest::keyClick(window,Qt::Key_Escape);
    work.savePrefs({{"pinned","log head branch fetch pull push stats stash patch palette actions editor settings"}});
    for (const auto *id : {"head","log","stats","palette","editor","folder","terminal","settings"})
        check(!visibleChild(window->contentItem(),QString("command-")+id));
    auto *tools=visibleChild(window->contentItem(),"projectTools");
    check(tools && tools->property("symbol")=="external" && tools->property("text").toString().isEmpty());
    git({"config","remote.public.url","git@github.com:example/atlas.git"});
    git({"config","remote.alias.url","ssh://git@forge:2222/team/service.git"});
    git({"config","remote.docs.url","https://example.invalid/team/project.git"});
    git({"config","remote.private.url","https://name@example.invalid/hidden.git"});
    git({"config","remote.extra.url","https://example.invalid/team/other.git?key=omit"});
    browser.refresh(); wait();
    // Use a disposable editor to verify a single launch without touching desktop preferences.
    const auto programs=qgetenv("PATH");
    const auto editor=home.filePath("kate");
    save(editor,"#!/bin/sh\nprintf '%s' \"$1\" > \"$HOME/opened-project\"\n");
    check(QFile::setPermissions(editor,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    qputenv("PATH",home.path().toUtf8()+":"+programs);
    check(QStandardPaths::findExecutable("kate")==editor);
#ifdef Q_OS_LINUX
    check(QDir().mkpath(home.filePath("applications")));
    save(home.filePath("applications/org.kde.kate.desktop"),
         "[Desktop Entry]\nName=Kate\nIcon="+QFileInfo(app.arguments().at(1)).dir().absoluteFilePath("../resources/refspec.svg").toUtf8()+"\n");
#elif defined(Q_OS_MACOS)
    const auto bundled=home.filePath("Applications/Visual Studio Code.app/Contents/Resources/app/bin/code");
    check(QDir().mkpath(QFileInfo(bundled).absolutePath()));
    save("session.code-workspace","{}");
    save("session.sublime-project","{}");
    save(bundled,"#!/bin/sh\nprintf '%s' \"$1\" > \"$HOME/bundled-project\"\n");
    check(QFile::setPermissions(bundled,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    qputenv("PATH",home.path().toUtf8()+":/usr/bin:/bin:/usr/sbin:/sbin");
    const auto automatic=terminalCommand({},{});
    check(automatic["program"]=="/usr/bin/open" && automatic["arguments"]=="-a Terminal {repo}");
    check(terminalCommand({},"--workdir {repo}")==automatic);
    check(terminalCommand("/usr/bin/open",{})["arguments"].toString().isEmpty());
#endif
    const auto preferences=work.prefs();
    QSignalSpy destinations(&work,&Workspace::destinationsReady);
    click("projectTools");
    check(QTest::qWaitFor([&]{return !destinations.isEmpty();}));
    const auto links=destinations.first().first().toMap()["links"].toMap();
    check(links.size()==2 && links["docs"]=="https://example.invalid/team/project");
    check(links["public"]=="https://github.com/example/atlas");
    const auto firstEditor=destinations.first().first().toMap()["editors"].toList().first().toMap();
    check(firstEditor["name"]=="Kate" && firstEditor["program"]=="kate");
#ifdef Q_OS_LINUX
    check(firstEditor["image"].toString().startsWith("data:image/png;base64,"));
#elif defined(Q_OS_MACOS)
    const auto editors=destinations.first().first().toMap()["editors"].toList();
    check(std::any_of(editors.begin(),editors.end(),[&](const QVariant &entry) {
        const auto item=entry.toMap();
        return item["name"]=="Visual Studio Code" && QFileInfo(item["program"].toString())==QFileInfo(bundled)
            && !item["missing"].toBool() && item["projects"].toStringList()==QStringList{"session.code-workspace"}
            && item["modes"].toStringList()==work.editorModes(bundled);
    }));
    work.launch("editor","",bundled);
    QFile project(home.filePath("bundled-project"));
    check(QTest::qWaitFor([&]{return project.size()>0;}));
    check(project.open(QIODevice::ReadOnly) && project.readAll()==root.toUtf8());
    check(QFile::remove("session.code-workspace") && QFile::remove("session.sublime-project"));
    qputenv("PATH",home.path().toUtf8()+":"+programs);
#endif
    check(visibleChild(window->contentItem(),"menu-Set web address for alias…"));
    check(visibleChild(window->contentItem(),"menu-Visit docs in browser"));
    QDesktopServices::setUrlHandler("https",&files,"opened");
    click("menu-Visit docs in browser");
    check(QTest::qWaitFor([&]{return files.last==QUrl("https://example.invalid/team/project");}));
    files.last=QUrl();
    click("projectTools");
    check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"menu-Visit public in browser");}));
    click("menu-Visit public in browser");
    check(QTest::qWaitFor([&]{return files.last==QUrl("https://github.com/example/atlas");}));
    click("projectTools");
    check(QTest::qWaitFor([&]{return destinations.size()==3;}));
    git({"config","remote.public.url","git@github.com:example/changed.git"});
    files.last=QUrl();
    click("menu-Visit public in browser");
    check(QTest::qWaitFor([&]{return work.error().contains("Remote changed");}));
    check(files.last.isEmpty());
    work.clearNotice();
    QDesktopServices::unsetUrlHandler("https");
    click("projectTools");
    check(QTest::qWaitFor([&]{return destinations.size()==4;}));
    for (const auto key : {"docs","private","extra","public","alias"}) git({"config","--remove-section",QString("remote.")+key});
    check(visibleChild(window->contentItem(),"menu-Open terminal"));
    shot("tools");
    click("menu-Open in Kate");
    check(QTest::qWaitFor([&]{return QFileInfo(home.filePath("opened-project")).size()>0;}));
    qputenv("PATH",programs);
    QFile opened(home.filePath("opened-project"));
    check(opened.open(QIODevice::ReadOnly) && opened.readAll()==root.toUtf8());
    check(work.prefs()==preferences);
    git({"config","remote.alias.url","ssh://git@forge:2222/team/service.git"});
    work.savePrefs({{"webBases",QVariantMap{{"alias","https://forge.example/repos"}}}});
    wait();
    browser.refresh(); wait();
    click("projectTools");
    check(QTest::qWaitFor([&]{return destinations.size()==5;}));
    check(destinations.last().first().toMap()["links"].toMap()["alias"]=="https://forge.example/repos/team/service");
    QDesktopServices::setUrlHandler("https",&files,"opened");
    click("menu-Visit alias in browser");
    check(QTest::qWaitFor([&]{return files.last==QUrl("https://forge.example/repos/team/service");}));
    QDesktopServices::unsetUrlHandler("https");
    git({"config","--remove-section","remote.alias"});
    files.last=QUrl();
    QDesktopServices::setUrlHandler("file",&files,"opened");
    click("projectTools"); click("menu-Open folder");
    check(QTest::qWaitFor([&]{return files.last.toLocalFile()==root;}));
    files.last=QUrl();
    QTest::keyClick(window,Qt::Key_E,Qt::ControlModifier);
    check(QTest::qWaitFor([&]{return files.last.toLocalFile()==root;}));
    QDesktopServices::unsetUrlHandler("file");
    const auto terminal=home.filePath("test-terminal");
    save(terminal,"#!/bin/sh\nprintf '%s|%s' \"$PWD\" \"$1\" > \"$HOME/terminal-dir\"\n");
    check(QFile::setPermissions(terminal,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    work.savePrefs({{"terminal",terminal},{"terminalArgs","\"one argument\""}});
    wait();
    QTest::keyClick(window,Qt::Key_QuoteLeft,control);
    QFile launched(home.filePath("terminal-dir"));
    check(QTest::qWaitFor([&]{return launched.size()>0;}));
    check(launched.open(QIODevice::ReadOnly) && launched.readAll()==root.toUtf8()+"|one argument");
    check(launched.remove());
    click("projectTools"); click("menu-Open terminal");
    check(QTest::qWaitFor([&]{return launched.size()>0;}));
    check(launched.open(QIODevice::ReadOnly) && launched.readAll()==root.toUtf8()+"|one argument");
    QSignalSpy saved(&work,&Workspace::settingsSaved);
    check(work.saveSettings(root,work.preferenceSnapshot(root),preferences,{}));
    check(saved.wait() && !saved.last()[0].toBool() && saved.last()[1].toString().isEmpty()); wait();
    click("operations");
    check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"sheet-log");}));
    const auto operations=work.log();
    check(operations.size()>1);
    click("operation-1"); click("copyOperation");
    check(QGuiApplication::clipboard()->text()==operations[1]);
    click("removeOperation");
    check(work.log().size()==operations.size()-1 && work.log().first()==operations.first());
    auto *filter=visibleChild(window->contentItem(),"findOperation");
    check(filter && filter->setProperty("text","no-such-action"));
    check(QTest::qWaitFor([&]{return !visibleChild(window->contentItem(),"copyOperation")->isEnabled();}));
    filter->setProperty("text","");
    shot("operations");
    QTest::keyClick(window,Qt::Key_Escape);
    auto *custom=visibleChild(window->contentItem(),"command-actions");
    check(custom);
    custom->forceActiveFocus(Qt::TabFocusReason);
    window->resize(860,540);
    check(QTest::qWaitFor([&]{return !custom->isVisible();}));
    auto *more=visibleChild(window->contentItem(),"repositoryMenu");
    check(more && more->hasActiveFocus());
    verifyRows("navigation","nav-heads",true);
    verifyRows("changes","path-1",true);
    shot("compact");
    check(visibleChild(window->contentItem(),"review")->width()>=335 && paths->height()>50);
    window->resize(1400,850);
    check(QTest::qWaitFor([&]{return custom->isVisible() && custom->hasActiveFocus();}));
    verifyRows("navigation","nav-heads",false);
    verifyRows("changes","path-1",false);
    window->resize(860,540);
    check(QTest::qWaitFor([&]{return !custom->isVisible();}));
    click("repositoryMenu");
    check(visibleChild(window->contentItem(),"menu-Custom actions"));
    check(visibleChild(window->contentItem(),"menu-Contributors"));
    shot("overflow");
    click("menu-Custom actions");
    check(QTest::qWaitFor([&]{return window->activeFocusItem() && window->activeFocusItem()->objectName()=="createEntry";}));
    check(!visibleChild(window->contentItem(),"commandSearch"));
    shot("empty-actions");
    click("createEntry");
    auto *actionSettings=window->findChild<QQuickWindow *>("settingsWindow");
    check(actionSettings && QTest::qWaitForWindowActive(actionSettings));
    check(visibleChild(actionSettings->contentItem(),"actionProgram"));
    // A transient window can be active before Wayland gives its shortcuts focus.
    check(QTest::qWaitFor([&]{return actionSettings->contentItem()->hasActiveFocus();}));
    QTest::keyClick(actionSettings,Qt::Key_Escape);
    check(QTest::qWaitFor([&]{return !actionSettings->isVisible();}));
    window->requestActivate();
    check(QTest::qWaitForWindowActive(window));
    window->resize(1400,850);
    work.savePrefs({{"pinned",""}});
    browser.back();
    browser.select(0); wait();
    QTest::keyClick(window,Qt::Key_B,Qt::ControlModifier);
    QTest::qWait(100);
    wait();
    check(browser.revision()["items"].toList().size()>=3);
    browser.readFile(name,false); wait();
    check(browser.revision()["content"].toString().contains("0.25f"));
    QTest::keyClick(window,Qt::Key_F,Qt::ControlModifier);
    auto *inFile=visibleChild(window->contentItem(),"findRevision");
    check(inFile && inFile->setProperty("text","0.25f"));
    QTest::keyClick(window,Qt::Key_Return);
    auto *reader=visibleChild(window->contentItem(),"revisionReader")->property("editor").value<QObject *>();
    check(reader && reader->property("selectedText")=="0.25f");
    QTest::keyClick(window,Qt::Key_Escape);
    const auto revisionId=browser.commit()["id"].toString();
    const auto sourceBytes=git({"show",revisionId+":"+name});
    menu(visibleChild(window->contentItem(),"treeFile-"+name),"Save revision file…");
    QTest::keyClick(window,Qt::Key_Escape);
    QFile copy(home.filePath("export.cpp"));
    browser.saveRevision(work.root(),revisionId,name,QUrl::fromLocalFile(copy.fileName()),false); wait();
    check(copy.open(QIODevice::ReadOnly) && copy.readAll()==sourceBytes);
    QFile archive(home.filePath("snapshot.tar"));
    browser.saveRevision(work.root(),revisionId,"",QUrl::fromLocalFile(archive.fileName()),false); wait();
    check(archive.open(QIODevice::ReadOnly) && archive.readAll()==git({"archive","--format=tar",revisionId}));
    files.last=QUrl();
    QDesktopServices::setUrlHandler("file",&files,"opened");
    menu(visibleChild(window->contentItem(),"treeFile-"+name),"Open read-only copy");
    click("menu-Open read-only copy"); wait();
    QDesktopServices::unsetUrlHandler("file");
    QFile document(files.last.toLocalFile());
    check(document.fileName()!=QFileInfo(name).absoluteFilePath() && !(document.permissions()&QFile::WriteOwner));
    check(document.open(QIODevice::ReadOnly) && document.readAll()==sourceBytes);
    browser.readFile(name,true); wait();
    check(browser.revision()["content"].toString().contains("Test"));
    shot("revision");
    const auto editedLine=browser.revision()["content"].toString().indexOf("0.25f");
    check(editedLine>=0 && reader->setProperty("cursorPosition",int(editedLine)));
    click("previousBlame"); wait();
    check(browser.revision()["back"].toBool() && browser.revision()["id"]!=revisionId);
    check(browser.revision()["content"].toString().contains("0.5f"));
    click("backBlame"); wait();
    check(browser.revision()["id"]==revisionId && !browser.revision()["back"].toBool());
    check(browser.revision()["content"].toString().contains("0.25f"));
    menu(visibleChild(window->contentItem(),"treeFile-"+name),"Restore working file…");
    click("menu-Restore working file…"); wait();
    check(work.context()["target"].toMap()["path"]==name);
    const auto stagedBefore=git({"show",":"+name});
    save(name,"concurrent edit\n");
    click("confirmCommand"); wait(true);
    check(work.error().contains("reviewed target changed"));
    work.clearNotice();
    work.prepare("restoreFile",{{"id",revisionId},{"path",name}}); wait();
    click("confirmCommand"); wait();
    QFile restoredFile(name);
    check(restoredFile.open(QIODevice::ReadOnly) && restoredFile.readAll()==sourceBytes && git({"show",":"+name})==stagedBefore);
    QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier | Qt::ShiftModifier);
    QTest::qWait(140);
    check(window->activeFocusItem() && window->activeFocusItem()->objectName()=="commandSearch");
    shot("palette");
    window->activeFocusItem()->setProperty("text","missing-command");
    QTest::keyClick(window,Qt::Key_Return);
    check(visibleChild(window->contentItem(),"sheet-palette"));
    shot("empty-filter");
    QTest::keyClick(window,Qt::Key_Escape);
    QTest::keyClick(window,Qt::Key_Comma,Qt::ControlModifier);
    wait();
    check(QTest::qWaitFor([&]{return work.options()["languages"].toStringList().contains("Refspec Test");}));
    check(work.options()["languages"].toStringList().contains("LikeC4"));
    check(work.options()["themes"].toStringList().contains("Atom One Dark"));
    auto *settings = window->findChild<QQuickWindow *>("settingsWindow");
    check(settings && QTest::qWaitForWindowExposed(settings));
    check(settings->flags().testFlag(Qt::FramelessWindowHint)==(app.platformName()!="cocoa"));
    check(settings->transientParent()==window && settings->modality()==Qt::NonModal);
    QTest::qWait(120);
    if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
        check(settings->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/settings.png"));
    check(!visibleChild(window->contentItem(),"command-settings"));
    const auto preference = [&](const QString &id) {
        QTest::qWait(38);
#ifdef Q_OS_MACOS
        if (app.platformName()=="cocoa" && nativeWindowAction(settings,id)) return;
#endif
        auto *item=visibleChild(settings->contentItem(),id);
        if (!item || !item->isEnabled()) qFatal("Missing or disabled preference %s",qPrintable(id));
        QTest::mouseClick(settings,Qt::LeftButton,Qt::NoModifier,item->mapToScene(item->boundingRect().center()).toPoint());
    };
    check(QTest::qWaitForWindowActive(settings));
    check(QTest::qWaitFor([&]{return QGuiApplication::focusWindow()==settings;}));
    QTest::keyClick(settings,Qt::Key_F1);
    auto *help=visibleChild(settings->contentItem(),"shortcutSearch");
    check(help && help->setProperty("text","Save settings"));
    check(visibleChild(settings->contentItem(),"shortcutRows")->property("count")==1);
    QTest::keyClick(settings,Qt::Key_Escape);
    check(settings->isVisible());
    preference("repositorySettings");
    preference("settings-Git");
    const auto configured=[&](QString name) {
        return QTest::qWaitFor([&]{
            const auto *field=visibleChild(settings->contentItem(),"gitValue");
            return field && field->property("text")==name;
        });
    };
    check(configured("Test"));
    auto *gitValue=visibleChild(settings->contentItem(),"gitValue");
    check(gitValue->setProperty("text","New name"));
    preference("reviewGit");
    if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
        check(settings->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/settings-git.png"));
    preference("cancelGit");
    check(git({"config","--local","user.name"}).trimmed()=="Test");
    preference("reviewGit"); preference("applyGit"); wait();
    check(git({"config","--local","user.name"}).trimmed()=="New name");
    check(configured("New name"));
    check(QTest::qWaitFor([&]{return gitValue->isEnabled();}));
    git({"config","user.name","Test"});
    gitValue->setProperty("text","Stale edit");
    preference("reviewGit"); preference("applyGit"); wait(true);
    check(git({"config","--local","user.name"}).trimmed()=="Test");
    work.clearNotice();
    preference("applicationSettings");
    check(QTest::qWaitFor([&]{return visibleChild(settings->contentItem(),"gitValue")->isEnabled();}));
    gitValue->setProperty("text","Global name");
    preference("reviewGit"); preference("applyGit"); wait();
    check(git({"config","--global","user.name"}).trimmed()=="Global name");
    check(git({"config","user.name"}).trimmed()=="Test");
    check(QTest::qWaitFor([&]{return visibleChild(settings->contentItem(),"unsetGit")->isEnabled();}));
    preference("unsetGit"); preference("applyGit"); wait();
    check(git({"config","--global","user.name"},true).isEmpty());
    // Select each key from the corresponding scope, then compare what Git
    // actually stored, including the untouched scope and removal/inheritance.
    const auto gitOption=[&](bool local,const QString &key,const QString &value) {
        const QString scope=local?"--local":"--global";
        const QString opposite=local?"--global":"--local";
        const auto previous=git({"config",scope,"--list","-z"});
        const auto other=git({"config",opposite,"--list","-z"});
        const auto existing=[&] {
            for (const auto &field : previous.split('\0'))
                if (field.startsWith(key.toUtf8()+'\n')) return QString::fromUtf8(field.mid(key.size()+1));
            return QString{};
        }();
        check(QTest::qWaitFor([&]{return visibleChild(settings->contentItem(),"gitKey")->isEnabled();}));
        preference("gitKey");
        check(QTest::qWaitFor([&]{return settings->activeFocusItem() && settings->activeFocusItem()->objectName()=="choiceSearch";}));
        settings->activeFocusItem()->setProperty("text",key);
        QTest::keyClick(settings,Qt::Key_Return);
        check(QTest::qWaitFor([&]{return visibleChild(settings->contentItem(),"gitKey")->property("value")==key;}));
        check(configured(existing) && gitValue->setProperty("text",value));
        preference("reviewGit"); preference("applyGit"); wait();
        check(git({"config",scope,"--get",key}).trimmed()==value.toUtf8());
        check(git({"config",opposite,"--list","-z"})==other);
        check(QTest::qWaitFor([&]{return visibleChild(settings->contentItem(),"unsetGit")->isEnabled();}));
        if (existing.isEmpty()) preference("unsetGit");
        else {
            check(gitValue->setProperty("text",existing));
            preference("reviewGit");
        }
        preference("applyGit"); wait();
        check(git({"config",scope,"--list","-z"})==previous);
        check(QTest::qWaitFor([&]{return gitValue->isEnabled();}));
    };
    gitOption(false,"user.email","elsewhere@example.invalid");
    gitOption(false,"core.autocrlf","input");
    gitOption(false,"gpg.format","ssh");
    gitOption(false,"gpg.program","/usr/bin/false");
    for (bool local : {false,true}) {
        if (local) preference("repositorySettings");
        gitOption(local,"user.signingkey","test identity");
        gitOption(local,"commit.gpgsign","true");
        gitOption(local,"tag.gpgsign","true");
        gitOption(local,"fetch.prune","true");
    }
    gitOption(true,"user.email","project@example.invalid");
    gitOption(true,"http.proxy","http://proxy.invalid:3141");
    const auto importProfile=[&](QString kind,const QByteArray &contents) {
        const auto path=home.filePath("settings import.json");
        save(path,contents);
        check(QMetaObject::invokeMethod(settings,"importFile",Q_ARG(QVariant,kind),Q_ARG(QVariant,path)));
        check(QTest::qWaitFor([&]{return settings->property("profileRequest").toInt()<0;}));
        check(QFile::remove(path));
    };
    preference("settings-Appearance");
    files.last=QUrl();
    QDesktopServices::setUrlHandler("https",&files,"opened");
    preference("themeRepository");
    QDesktopServices::unsetUrlHandler("https");
    check(files.last==QUrl("https://github.com/sourcegit-org/sourcegit-theme"));
    preference("setting-hideRails");
    importProfile("themeOverrides",R"({"BasicColors":{"Window":"invalid"}})");
    check(!settings->property("invalid").toString().isEmpty());
    importProfile("themeOverrides",R"({"BasicColors":{"Window":"#1B2129"},"GraphColors":["#F6AC59","#76CEE7"],"GraphPenThickness":2})");
    check(settings->property("invalid").toString().isEmpty() && !work.prefs().contains("themeOverrides"));
    if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
        check(settings->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/settings-appearance.png"));
    preference("settings-General");
    importProfile("conventional",R"([{"Type":"fix"},{"Type":"fix"}])");
    check(!settings->property("invalid").toString().isEmpty());
    importProfile("conventional",R"([{"Type":"fix","PrefillShortDesc":"Adjust "},{"Type":"feat"}])");
    check(settings->property("invalid").toString().isEmpty() && !work.prefs().contains("commitTypes"));
    preference("settings-Templates");
    const auto typeSetting=[&](const QString &id,const QString &value) {
        auto *item=visibleChild(settings->contentItem(),id);
        check(item);
        QTest::mouseClick(settings,Qt::LeftButton,Qt::NoModifier,item->mapToScene(item->boundingRect().center()).toPoint());
        QTest::keyClick(settings,Qt::Key_A,Qt::ControlModifier);
        QGuiApplication::clipboard()->setText(value);
        QTest::keyClick(settings,Qt::Key_V,Qt::ControlModifier);
        if (!QTest::qWaitFor([&]{return item->property("text")==value;},1500))
            qFatal("Input failed for %s at y=%g",qPrintable(id),item->mapToScene(item->boundingRect().center()).y());
    };
    preference("add-templates"); QTest::qWait(60);
    typeSetting("collectionName","Release");
    typeSetting("collectionBody","Release notes");
    preference("add-templates");
    preference("up-templates");
    preference("down-templates");
    preference("remove-templates");
    check(visibleChild(settings->contentItem(),"collectionName")->property("text")=="Release");
    preference("settings-Issue links");
    preference("issuePreset");
    check(QTest::qWaitFor([&]{return settings->activeFocusItem() && settings->activeFocusItem()->objectName()=="choiceSearch";}));
    settings->activeFocusItem()->setProperty("text","GitHub issue");
    QTest::keyClick(settings,Qt::Key_Return);
    QTest::qWait(75);
    typeSetting("collectionBody","https://forge.example/issues/{id}");
    if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
        check(settings->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/settings-issues.png"));
    const auto reviewedRule=[&](const QString &action) {
        preference(action);
        check(QTest::qWaitFor([&]{
            auto *button=visibleChild(settings->contentItem(),"shareConfirm");
            return button && button->isEnabled();
        }));
    };
    reviewedRule("shareRule");
    preference("cancelShare");
    check(!QFileInfo::exists(".issuetracker"));
    reviewedRule("shareRule");
    save(".issuetracker","[unrelated]\n\tkeep = yes\n");
    preference("shareConfirm"); wait(true);
    check(work.error().contains("rules changed")); work.clearNotice();
    reviewedRule("shareRule");
    preference("shareConfirm"); wait();
    check(git({"config","-f",".issuetracker","issuetracker.GitHub issue.url"})=="https://forge.example/issues/$1\n");
    check(git({"ls-files","--",".issuetracker"}).isEmpty());
    preference("remove-issues");
    reviewedRule("readShared");
    preference("shareConfirm");
    check(visibleChild(settings->contentItem(),"issuePattern")->property("text")=="#([0-9]+)");
    reviewedRule("readShared");
    preference("unshareRule"); wait();
    check(git({"config","-f",".issuetracker","--list"})=="unrelated.keep=yes\n");
    check(QFile::remove(".issuetracker"));
    const auto tryRule=[&](const QString &sample,const QString &expected) {
        typeSetting("issueSample",sample);
        check(QTest::qWaitFor([&]{
            auto *preview=visibleChild(settings->contentItem(),"issuePreview");
            return preview && preview->property("address")==expected;
        }));
    };
    const auto preset=[&](const QString &name,const QString &sample,const QString &id) {
        preference("issuePreset");
        check(QTest::qWaitFor([&]{return settings->activeFocusItem() && settings->activeFocusItem()->objectName()=="choiceSearch";}));
        settings->activeFocusItem()->setProperty("text",name);
        QTest::keyClick(settings,Qt::Key_Return);
        QTest::qWait(65);
        check(visibleChild(settings->contentItem(),"collectionName")->property("text")==name);
        typeSetting("collectionBody","https://tracker.invalid/items/{id}");
        tryRule(sample,"https://tracker.invalid/items/"+id);
        preference("remove-issues");
        check(visibleChild(settings->contentItem(),"collectionName")->property("text")=="GitHub issue");
    };
    preset("GitLab issue","Fix #123","123");
    preset("GitLab merge request","Review !19","19");
    preset("Gitee issue","Fix #ABC123","ABC123");
    preset("Gitee pull request","Review !7","7");
    preset("Jira issue","Fix BUG-17","BUG-17");
    preset("Azure work item","Fix AB#19","19");
    preset("Gerrit change","Change-Id: I1234ab","I1234ab");
    preference("add-issues"); QTest::qWait(60);
    typeSetting("collectionName","Custom");
    typeSetting("issuePattern","TICKET-([a-z/]+)");
    typeSetting("collectionBody","https://tracker.invalid/view/{id}");
    tryRule("TICKET-one/two","https://tracker.invalid/view/one%2Ftwo");
    tryRule("No reference","");
    preference("pick-issues"); QTest::qWait(50);
    QTest::keyClick(settings,Qt::Key_Up);
    QTest::keyClick(settings,Qt::Key_Return);
    check(visibleChild(settings->contentItem(),"collectionName")->property("text")=="GitHub issue");
    preference("settings-Actions");
    preference("add-actions"); QTest::qWait(60);
    typeSetting("collectionName","Print id");
    typeSetting("actionProgram","/usr/bin/printf");
    preference("actionScope");
    check(QTest::qWaitFor([&]{return visibleChild(settings->contentItem(),"pickerRows");}));
    QTest::keyClick(settings,Qt::Key_Down);
    QTest::keyClick(settings,Qt::Key_Return);
    QTest::qWait(75);
    typeSetting("collectionBody","%s\n{id}");
    if (qEnvironmentVariableIsSet("REFSPEC_SHOTS"))
        check(settings->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/settings-actions.png"));
    preference("settings-Comparison");
    preference("choose-syntax");
    check(QTest::qWaitFor([&]{return settings->activeFocusItem() && settings->activeFocusItem()->objectName()=="choiceSearch";}));
    QTest::keyClick(settings,Qt::Key_Down);
    QTest::keyClick(settings,Qt::Key_Escape);
    check(settings->isVisible() && !settings->property("picking").toBool());
    preference("repositorySettings");
    preference("setting-stackedPaths");
    // KWin can send a windowed configure while the surface is still minimized.
    QSignalSpy visibility(settings,&QWindow::visibilityChanged);
    preference("windowMinimize");
    check(QTest::qWaitFor([&]{return visibility.contains({QVariant::fromValue(QWindow::Minimized)});}));
    click("applicationMenu"); click("menu-Settings");
    check(QTest::qWaitForWindowActive(settings) && settings->visibility()!=QWindow::Minimized);
    check(settings->property("overrides").toMap()["stackedPaths"].toBool());
    check(window->findChildren<QQuickWindow *>("settingsWindow").size()==1);
    preference("saveSettings");
    check(QTest::qWaitFor([&]{return !settings->isVisible();}));
    wait();
    check(!settings->isVisible() && work.prefs()["stackedPaths"].toBool());
    check(work.prefs()["hideRails"].toBool());
    check(work.prefs()["themeOverrides"].toMap()["graph"].toStringList()==QStringList({"#F6AC59","#76CEE7"}));
    check(window->property("skin").value<QJSValue>().property("Window").toString()=="#1B2129");
    check(work.prefs()["conventional"]=="fix, feat");
    check(work.prefs()["commitTypes"].toList().first().toMap()["prefill"]=="Adjust ");
    check(work.prefs()["actions"].toList().value(0).toMap()["scope"]=="Commit");
    check(work.issueLinks("Fix #35").value(0).toMap()["url"]=="https://forge.example/issues/35");
    check(work.issueLinks("Fix #").isEmpty());
    check(work.issueLinks("TICKET-one/two").first().toMap()["url"]=="https://tracker.invalid/view/one%2Ftwo");
    check(work.preferenceSnapshot(root)["defaults"].toMap().value("templates").toList().isEmpty());
    check(work.prefs()["templates"].toList().value(0).toMap()["message"]=="Release notes");
    check(QTest::qWaitForWindowActive(window));
    QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier | Qt::ShiftModifier);
    check(QTest::qWaitFor([&]{return window->activeFocusItem() && window->activeFocusItem()->objectName()=="commandSearch";}));
    window->activeFocusItem()->setProperty("text","Settings");
    QTest::keyClick(window,Qt::Key_Return);
    check(QTest::qWaitForWindowActive(settings));
    preference("repositorySettings");
    preference("setting-stackedPaths");
    work.savePrefs({{"fontSize",14}});
    wait();
    preference("saveSettings");
    check(settings->isVisible() && settings->property("stale").toBool());
    preference("reloadSettings");
    check(!settings->property("stale").toBool());
    QTest::keyClick(settings,Qt::Key_Escape);
    check(!settings->isVisible() && work.prefs()["stackedPaths"].toBool());
    check(QTest::qWaitForWindowActive(window));
    work.savePrefs({{"actions",QVariantList{QVariantMap{{"label","Print branch"},{"program","/usr/bin/printf"},
                    {"args","%s|%s\n{branch}\n$(no shell)"}}}}});
    QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier | Qt::ShiftModifier);
    check(QTest::qWaitFor([&]{return window->activeFocusItem() && window->activeFocusItem()->objectName()=="commandSearch";}));
    QTest::keyClick(window,Qt::Key_Escape);
    click("command-actions");
    check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"sheet-actions");}));
    check(!visibleChild(window->contentItem(),"commandSearch"));
    shot("actions");
    QTest::keyClick(window,Qt::Key_Return);
    check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"sheet-runAction");}));
    QTest::keyClick(window,Qt::Key_Escape);
    QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier | Qt::ShiftModifier);
    check(QTest::qWaitFor([&]{return window->activeFocusItem() && window->activeFocusItem()->objectName()=="commandSearch";}));
    window->activeFocusItem()->setProperty("text","Print branch");
    QTest::keyClick(window,Qt::Key_Return);
    wait();
    click("confirmCommand"); wait();
    check(work.notice()=="master|$(no shell)");
    work.show("changes"); wait();
    work.setDraft("Keep for review");
    click("messageTools"); click("menu-Release");
    check(work.draft()=="Release notes\nKeep for review");
    click("messageTools"); click("menu-feat: …");
    check(work.draft()=="feat: Release notes\nKeep for review");
    click("messageTools"); click("menu-fix: …");
    check(work.draft()=="fix: Adjust feat: Release notes\nKeep for review");
    work.setDraft("Keep for review");
    save("old.txt","saved\n");
    command("stash",{{"value","Conflicting stash"}});
    save("old.txt","later change\n");
    git({"commit","-qam","Advance HEAD externally"});
    browser.refresh(); wait();
    check(work.recovered() && work.draft()=="Keep for review");
    work.show("stashes"); wait();
    work.chooseStash(0); wait();
    const auto oldStash=git({"rev-parse","stash@{0}"});
    work.run("pop"); wait(true);
    check(work.section()=="changes" && work.operation().isEmpty() && work.conflict()["editable"].toBool());
    check(git({"rev-parse","stash@{0}"})==oldStash);
    {
        Browser secondWindow;
        secondWindow.remember(true);
        auto &restored=*qobject_cast<Workspace *>(secondWindow.workspace());
        check(QTest::qWaitFor([&]{return !restored.busy() && !secondWindow.busy();},15000));
        check(restored.section()=="changes" && restored.conflict()["editable"].toBool());
        check(restored.recovered() && restored.draft()=="Keep for review");
    }
    work.acceptDraft();
    work.run("resolve",{{"message","later change\n"}}); wait();
    work.run("stage",{{"option",true}}); wait();
    check(work.files().isEmpty());
    work.setDraft({});
    // A modify/delete conflict must never be represented as an empty text file.
    save("art.bin",QByteArray("base\0image",10));
    git({"add","art.bin"}); git({"commit","-qm","Add artwork"});
    git({"switch","-qc","art"});
    git({"rm","-q","old.txt"});
    const auto alternate=QByteArray("alternate\0image",15);
    save("art.bin",alternate);
    git({"commit","-qam","New artwork"});
    git({"switch","-q","master"});
    save("art.bin",QByteArray("other\0image",11));
    save("old.txt","main version\n");
    git({"commit","-qam","Other edition"});
    git({"merge","--no-edit","art"},true);
    browser.refresh(); wait();
    check(work.operation()=="merge");
    choose("art.bin");
    check(!work.conflict()["editable"].toBool() && work.conflict()["wholeFile"].toBool());
    work.run("chooseSide",{{"value","theirs"}}); wait();
    work.run("stage",{{"option",true}}); wait();
    check(git({"show",":art.bin"})==alternate);
    choose("old.txt");
    check(!work.conflict()["theirsPresent"].toBool() && !work.conflict()["editable"].toBool());
    work.run("chooseSide",{{"value","theirs"},{"option",true}}); wait();
    check(!QFile::exists("old.txt"));
    work.run("stage",{{"option",true}}); wait();
    click("operation-continue");
    click("confirmCommand"); wait();
    check(git({"show","HEAD:art.bin"})==alternate);
    check(git({"ls-files","old.txt"}).isEmpty());
    const auto base=browser.head();
    command("tag",{{"value","edition-1"},{"extra",base}});
    check(git({"rev-parse","edition-1"}).trimmed()==base.toLatin1());
    command("worktree",{{"value",home.filePath("linked")},{"extra",base}});
    check(git({"-C","../linked","rev-parse","HEAD"}).trimmed()==base.toLatin1());
    command("identity",{{"value","Tester"},{"extra","new@example.invalid"},{"message","Test\ntest@example.invalid"}});
    check(git({"config","user.name"})=="Tester\n");
    save("scratch [1]","untracked\n");
    save("notes.md","temporary\n");
    work.refresh(); wait();
    choose("scratch [1]");
    work.prepare("ignoreReview",{{"type","Exact path"},{"path","scratch [1]"}}); wait();
    click("confirmCommand"); wait();
    check(git({"check-ignore","scratch [1]"})=="scratch [1]\n");
    choose("notes.md");
    save("../edit.patch",git({"diff","--","notes.md"}));
    check(QMetaObject::invokeMethod(window,"command",Q_ARG(QVariant,"discard")));
    shot("confirm");
    click("confirmCommand"); wait();
    check(git({"diff","--","notes.md"}).isEmpty());
    work.prepare("patchReview",{{"file",home.filePath("edit.patch")},{"destination","Working tree"}}); wait();
    click("confirmCommand"); wait();
    choose("notes.md");
    work.run("stage"); wait();
    work.setDraft("Notes");
    work.run("commit"); wait();
    work.run("amend",{{"message","#42 Notes"}}); wait();
    check(git({"log","-1","--format=%s"})=="#42 Notes\n");
    const auto amended=browser.head();
    command("reset",{{"value",base},{"extra","soft"}});
    check(browser.head()==base && git({"show",":notes.md"})=="temporary\n");
    command("reset",{{"value",base},{"extra","mixed"}});
    choose("notes.md");
    work.run("discard"); wait();
    command("cherry-pick",{{"value",amended}});
    check(git({"show","HEAD:notes.md"})=="temporary\n");
    command("revert",{{"value",browser.head()}});
    check(git({"show","HEAD:notes.md"})=="# Release notes\n");
    command("detach",{{"value",base}});
    check(browser.branch()=="Detached");
    {
        const QString file="Large.cpp";
        const auto prefix=QByteArray("/* note\n")+QByteArray("context\n").repeated(70000);
        save(file,prefix+"int count = 1;\n*/\n");
        git({"add",file});
        git({"commit","-qm","Long comment"});
        browser.refresh(); wait();
        work.show("changes"); wait();
        save(file,prefix+"int count = 2;\n*/\n");
        work.refresh(); wait();
        choose(file);
        const auto lastComment=work.lines().last().toMap()["rich"].toString();
        check(lastComment.contains("<font") && lastComment.contains("*/"));
        save(file,prefix+"int count = 3;\n*/\n");
        work.refresh(); wait();
        choose(file);
        check(work.lines().last().toMap()["rich"]==lastComment);
        work.show("dashboard"); wait();
        const auto body=QByteArray("// omitted context\n").repeated(60000);
        save(file,body+"int count = 1;\n");
        git({"add",file});
        git({"commit","-qm","Large file"});
        browser.refresh(); wait();
        work.show("changes"); wait();
        save(file,body+"int count = 2;\n");
        work.refresh(); wait();
        choose(file);
        check(work.lines().last().toMap()["line"]=="int count = 2;");
        check(work.previewLimit().isEmpty());
        work.run("stage",{{"hunk",0}}); wait();
        check(git({"show",":"+file})==body+"int count = 2;\n");
        save(file,QByteArray(4*1024*1024+1,'x'));
        work.refresh(); wait();
        choose(file);
        check(work.lines().isEmpty() && work.previewLimit().isEmpty() && work.media()["mode"]=="Unified diff");
        check(work.snapshotLimited() && work.error().isEmpty() && work.patchTarget().isEmpty());
        git({"restore","--worktree","--",file});
        work.show("dashboard"); wait();
    }
    click("showRepositories"); click("cloneRepository");
    enterAction("url",home.filePath("remote"));
    enterAction("path",home.filePath("clone"));
    enterAction("branch","master");
    click("confirmCommand"); wait();
    check(browser.current()==1 && git({"-C","../clone","rev-parse","HEAD"})==git({"--git-dir=../remote","rev-parse","master"}));
    click("showRepositories"); click("initRepository");
    enterAction("path",home.filePath("created"));
    enterAction("branch","main");
    click("confirmCommand"); wait();
    check(browser.current()==2 && browser.branch()=="main");
    check(git({"-C","../created","symbolic-ref","HEAD"})=="refs/heads/main\n");
    QTest::keyClick(window,Qt::Key_Tab,control); wait();
    check(browser.current()==0 && work.root()==root);
    QTest::keyClick(window,Qt::Key_Tab,control|Qt::ShiftModifier); wait();
    check(browser.current()==2 && work.root()==home.filePath("created"));
    check(catalog.entries().size()==3);
    check(QFile::link(root,home.filePath("alias")));
    git({"init","-q","../Tools/Audio/Soundroom"});
    git({"init","-q","../Tools/Audio/Noise"});
    git({"init","-q","../Tools/Audio/Noise/nested"});
    git({"init","-q","../.hidden"});
    check(QDir().mkpath("../bad/.git"));
    const auto scan=[&] {
        catalog.scan(QUrl::fromLocalFile(home.path()));
        check(QTest::qWaitFor([&]{ return !catalog.scanning(); }));
    };
    catalog.scan(QUrl::fromLocalFile(home.path()));
    catalog.cancel();
    check(QTest::qWaitFor([&]{return !catalog.scanning();}));
    check(catalog.entries().size()==3);
    scan();
    check(catalog.entries().size()==7 && browser.tabs().size()==3);
    scan();
    check(catalog.entries().size()==7 && catalog.message().contains("Added 0"));
    catalog.group(home.filePath("Tools/Audio/Soundroom"),"Audio");
    catalog.group(home.filePath("Tools/Audio/Noise"),"Audio");
    catalog.group(home.filePath("linked"),"Studio");
    catalog.clearMessage();
    click("showRepositories");
    const auto search=[&](const QString &term) {
        check(QTest::qWaitFor([&]{return window->activeFocusItem() && window->activeFocusItem()->objectName()=="repositorySearch";}));
        window->activeFocusItem()->setProperty("text",term);
        QTest::keyClick(window,Qt::Key_Return);
        wait();
    };
    click("pinRepository-2");
    check(catalog.entries().at(2).toMap()["pinned"].toBool());
    click("manageRepository-0");
    auto *group=visibleChild(window->contentItem(),"repositoryGroup");
    check(group && group->setProperty("text","Studio"));
    shot("group");
    click("saveRepository");
    check(catalog.entries().at(2).toMap()["group"]=="Studio");
    shot("repositories");
    search("studio");
    check(browser.current()==0 && browser.tabs().size()==3);
    QTest::keyClick(window,Qt::Key_R,Qt::ControlModifier);
    search("Audio/Soundroom");
    check(browser.current()==3 && browser.tabs().size()==4);
    click("showRepositories");
    click("manageRepository-1");
    click("forgetRepository");
    click("saveRepository");
    QTest::keyClick(window,Qt::Key_Escape);
    browser.refresh(); wait();
    check(browser.current()==3 && catalog.entries().size()==6 && QFile::exists("../Tools/Audio/Soundroom/.git/HEAD"));
    while (browser.current()>=0) browser.closeTab(browser.current());
    wait();
    shot("index");
    menu(visibleChild(window->contentItem(),"repoRow-0"),"Copy repository path");
    QTest::keyClick(window,Qt::Key_Escape);
    {
        Browser restored;
        restored.remember(true);
        auto &saved=*qobject_cast<Repositories *>(restored.repositories());
        check(saved.entries()==catalog.entries() && !restored.busy() && restored.tabs().isEmpty());
    }
    menu(visibleChild(window->contentItem(),"repoRow-0"),"Refresh repository");
    click("menu-Refresh repository");
    check(QTest::qWaitFor([&]{return !catalog.scanning();}));
    for (const auto &row : catalog.entries())
        if (row.toMap()["pinned"].toBool()) check(catalog.message().contains(row.toMap()["path"].toString()));
    catalog.clearMessage();
    click("manageRepository-0");
    group=visibleChild(window->contentItem(),"repositoryGroup");
    check(group && group->setProperty("text","Audio / Mix"));
    click("saveRepository");
    check(visibleChild(window->contentItem(),"repoGroup-Audio/Mix"));
    menu(visibleChild(window->contentItem(),"repoGroup-Audio"),"Open group");
    click("menu-Open group");
    wait();
    const auto savedTabs=browser.tabs();
    check(savedTabs.size()==2 && savedTabs.contains(home.filePath("Tools/Audio/Noise")) && browser.current()==0);
    browser.activate(1); wait();
    click("applicationMenu"); click("menu-Workspaces");
    auto *workspaceName=visibleChild(window->contentItem(),"workspaceName");
    check(workspaceName && workspaceName->setProperty("text","Session A"));
    click("saveWorkspace");
    shot("workspaces");
    QTest::keyClick(window,Qt::Key_Escape);
    while (browser.current()>=0) browser.closeTab(browser.current());
    wait();
    click("applicationMenu"); click("menu-Workspaces");
    click("restoreWorkspace");
    check(browser.tabs().isEmpty());
    click("restoreWorkspace"); wait();
    check(browser.tabs()==savedTabs && browser.current()==1 && work.root()==savedTabs.at(1));
    while (browser.current()>=0) browser.closeTab(browser.current());
    wait();
    click("applicationMenu"); click("menu-Settings");
    check(settings->isVisible() && settings->property("project").toString().isEmpty());
    check(!visibleChild(settings->contentItem(),"repositorySettings"));
    check(QTest::qWaitForWindowActive(settings));
    const auto normalSize=settings->size();
    preference("windowMaximize");
    check(QTest::qWaitFor([&]{return settings->visibility()==QWindow::Maximized && settings->size()!=normalSize;}));
    preference("windowMaximize");
    check(QTest::qWaitFor([&]{return settings->visibility()==QWindow::Windowed && settings->size()==normalSize;}));
    preference("windowClose");
    check(!settings->isVisible());
    check(QTest::qWaitForWindowActive(window));
    search("linked");
    check(browser.tabs()==QStringList{home.filePath("linked")});
    // Fetch on an unborn branch first, then follow diverging remote histories.
    git({"init","-q","-b","master","../review"});
    check(QDir::setCurrent(home.filePath("review")));
    const auto review=QDir::currentPath();
    browser.open(review); wait();
    browser.disclose("tags",true);
    check(!work.prefs()["stackedPaths"].toBool());
    click("applicationMenu"); click("menu-Settings");
    preference("repositorySettings");
    preference("setting-stackedPaths");
    browser.activate(0); wait();
    check(settings->property("project")==review && !browser.disclosures().contains("tags"));
    preference("saveSettings");
    check(QTest::qWaitFor([&]{return !settings->isVisible();}));
    wait();
    check(!work.prefs()["stackedPaths"].toBool());
    browser.visitProject(review); wait();
    check(browser.tabs().size()==2 && work.prefs()["stackedPaths"].toBool());
    work.prepare("fetch"); wait();
    check(work.context()["remotes"].toStringList().isEmpty());
    work.run("fetch",{{"allRemotes",true}}); wait(true);
    check(work.error().contains("Add a remote"));
    work.clearNotice();
    git({"clone","-q","--bare","../remote","../backup"});
    for (const auto name : {"remote","backup"}) {
        git({"remote","add",name,home.filePath(name)});
        git({"clone","-q","-b","master",QString("../")+name,QString("../author-")+name});
    }
    const auto publish=[&](const QString &remote,const QString &subject) {
        const QString dir="../author-"+remote;
        git({"-C",dir,"-c","user.name=Test","-c","user.email=test@example.invalid","commit","--allow-empty","-qm",subject});
        git({"-C",dir,"push","-q","origin","master"});
        return git({"-C",dir,"rev-parse","HEAD"}).trimmed();
    };
    const auto remoteTip=publish("remote","New arrangement");
    const auto backupTip=publish("backup","New release");
    command("fetch",{{"value","remote"}});
    check(browser.head().isEmpty() && browser.commit()["id"].toByteArray()==remoteTip);
    check(!visibleChild(window->contentItem(),"branchFocus")->isEnabled());
    check(browser.history()->find(QString::fromLatin1(backupTip))<0);
    git({"checkout","-qb","master","--track","remote/master"});
    save("Mixer.cpp","untouched\n");
    git({"add","Mixer.cpp"});
    save("Mixer.cpp","local edits\n");
    browser.refresh(); wait();
    const auto oldHead=browser.head();
    const auto oldIndex=git({"ls-files","--stage"});
    const auto oldPatch=git({"diff"});
    const auto incoming=publish("remote","Update audio");
    git({"config","remote.backup.skipFetchAll","true"});
    work.prepare("fetch"); wait();
    check(work.context()["eligible"].toStringList()==QStringList{"remote"});
    work.run("fetch",{{"allRemotes",true}}); wait();
    check(browser.history()->find(QString::fromLatin1(backupTip))<0 && browser.divergence()=="↑0  ↓1");
    const auto illuminated=[&](const QString &verb) {
        auto *key=visibleChild(window->contentItem(),"command-"+verb);
        check(key);
        const bool on=key->property("illuminated").toBool();
        auto *lens=visibleChild(key,key->objectName()+"Lens");
        check(lens && lens->property("power").toReal()==(on ? 1. : 0.));
        check(lens->property("tint").value<QColor>()==QColor(verb=="pull" ? "#00c0ff" : "#ff1d6d"));
        return on;
    };
    check(illuminated("pull") && !illuminated("push"));
    work.prepare("fetch"); wait();
    git({"config","remote.backup.skipFetchAll","false"});
    work.run("fetch",{{"allRemotes",true}}); wait(true);
    check(work.error().contains("Remotes changed"));
    work.clearNotice();
    auto *header=visibleChild(window->contentItem(),"historyHeader");
    check(header);
    for (const auto &key : {"branchFocus","search"}) {
        auto *control=visibleChild(header,key);
        check(control);
        if (!QTest::qWaitFor([&]{return qAbs(control->y()+control->height()/2-header->height()/2)<=0.5;},1000))
            qFatal("Off-center header item %s at %f, height %f in %f",key,control->y(),control->height(),header->height());
    }
    click("command-fetch"); wait();
    click("choice-value");
    auto *remoteList=visibleChild(window->contentItem(),"pickerRows");
    check(remoteList && remoteList->property("currentIndex").toInt()==1);
    shot("remotes");
    QTest::keyClick(window,Qt::Key_Escape);
    click("toggle-allRemotes");
    check(transferText("transferAddress").contains("backup") && transferText("transferAddress").contains("remote"));
    shot("fetch");
    click("transferDetails");
    check(transferText("transferReport").contains(home.filePath("backup")) &&
          transferText("transferReport").contains(home.filePath("remote")));
    QTest::keyClick(window,Qt::Key_Escape);
    check(!visibleChild(window->contentItem(),"transferReport"));
    click("confirmCommand"); wait();
    check(browser.history()->find(QString::fromLatin1(backupTip))>=0 && browser.history()->find(QString::fromLatin1(incoming))>=0);
    check(browser.commit()["id"]==oldHead && browser.divergence()=="↑0  ↓1");
    check(browser.reference()=="All branches");
    click("command-pull"); wait();
    check(visibleChild(window->contentItem(),"syncChanges") && visibleChild(window->contentItem(),"syncMethod"));
    check(transferText("transferStatus").contains("remote/master") && transferText("transferAddress")==home.filePath("remote"));
    shot("pull");
    click("syncMethod");
    shot("pull-method");
    QTest::keyClick(window,Qt::Key_Down);
    QTest::keyClick(window,Qt::Key_Return);
    check(visibleChild(window->contentItem(),"syncMethod")->property("value")=="Merge");
    QTest::keyClick(window,Qt::Key_Escape);
    click("command-push"); wait();
    check(visibleChild(window->contentItem(),"syncSource")->property("value")=="master");
    check(visibleChild(window->contentItem(),"syncDestination")->property("value")=="master");
    check(!visibleChild(window->contentItem(),"toggle-tracking"));
    shot("push");
    click("choice-value");
    QTest::keyClick(window,Qt::Key_Up);
    QTest::keyClick(window,Qt::Key_Return);
    check(visibleChild(window->contentItem(),"choice-value")->property("value")=="backup");
    check(transferText("transferAddress")==home.filePath("backup"));
    check(visibleChild(window->contentItem(),"toggle-tracking"));
    click("newBranchMode");
    check(visibleChild(window->contentItem(),"newRemoteBranch") && !visibleChild(window->contentItem(),"toggle-force"));
    QTest::keyClick(window,Qt::Key_Escape);
    const auto remoteRow=browser.history()->find(QString::fromLatin1(incoming));
    check(browser.history()->row(remoteRow)["status"]=="incoming");
    check(browser.history()->row(browser.history()->find(QString::fromLatin1(backupTip)))["status"]=="remote");
    check(browser.commit()["status"].toString().isEmpty());
    check(browser.tracking().toLatin1()==incoming && browser.upstream()=="remote/master");
    QTest::qWait(100);
    auto *historyList=visibleChild(window->contentItem(),"history");
    check(historyList);
    historyList->forceActiveFocus();
    QTest::keyClick(window,Qt::Key_F1);
    helpSearch("Follow parent",1);
    helpSearch(QKeySequence("Alt+Down").toString(QKeySequence::NativeText),1);
    helpSearch(QKeySequence("Ctrl+Shift+Down").toString(QKeySequence::NativeText),1);
    helpSearch("Diff next hunk",0);
    window->activeFocusItem()->setProperty("text","History");
    shot("shortcuts-history");
    QTest::keyClick(window,Qt::Key_Escape);
    check(historyList->hasActiveFocus() && browser.commit()["id"]==oldHead);
    auto *remoteRevision=visibleChild(window->contentItem(),"revision-"+QString::number(remoteRow));
    menu(remoteRevision,"Copy commit ID");
    shot("commit-menu");
    click("menu-Copy commit ID");
    check(QGuiApplication::clipboard()->text().toLatin1()==incoming && browser.commit()["id"]==oldHead);
    menu(remoteRevision,"Copy author date");
    click("menu-Copy author date");
    check(QGuiApplication::clipboard()->text().toUtf8()==git({"show","--no-patch","--format=%aI",QString::fromLatin1(incoming)}).trimmed());
    menu(remoteRevision,"Copy committer date");
    click("menu-Copy committer date");
    check(QGuiApplication::clipboard()->text().toUtf8()==git({"show","--no-patch","--format=%cI",QString::fromLatin1(incoming)}).trimmed());
    menu(remoteRevision,"Create branch here…");
    click("menu-Create branch here…");
    browser.select(browser.history()->find(QString::fromLatin1(backupTip)));
    wait();
    check(work.context()["target"].toMap()["id"].toByteArray()==incoming);
    QTest::keyClick(window,Qt::Key_Escape);
    browser.reveal(oldHead); wait();
    menu(remoteRevision,"Compare with HEAD");
    click("menu-Compare with HEAD"); wait();
    check(browser.comparisonBase()==oldHead && browser.commit()["id"].toByteArray()==incoming);
    shot("pair");
    browser.reveal(oldHead); wait();
    QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,remoteRevision->mapToScene(remoteRevision->boundingRect().center()).toPoint());
    wait();
    check(browser.comparisonBase()==oldHead && browser.commit()["id"].toByteArray()==incoming);
    QTest::keyClick(window,Qt::Key_H,headModifiers); wait();
    check(browser.commit()["id"]==oldHead && browser.comparisonBase().isEmpty() && browser.scope()=="All branches");
    check(visibleChild(window->contentItem(),"revision-"+QString::number(browser.selected()))->property("head").toBool());
    const auto expected=git({"rev-list","--date-order","HEAD","--branches","--remotes"}).trimmed().split('\n');
    check(browser.history()->total()==expected.size());
    for (int i=0;i<expected.size();++i) check(browser.history()->row(i)["id"].toByteArray()==expected.at(i));
    // The checkout and its fetched upstream form one scope. A second remote is unrelated.
    const auto focused=git({"rev-list","--date-order","HEAD","@{upstream}"}).trimmed().split('\n');
    browser.reveal(QString::fromLatin1(backupTip)); wait();
    click("branchFocus"); wait();
    check(browser.branchFocused() && browser.commit()["id"]==oldHead);
    check(visibleChild(window->contentItem(),"branchFocus")->property("lit").toBool());
    check(browser.history()->total()==focused.size());
    for (int i=0;i<focused.size();++i) check(browser.history()->row(i)["id"].toByteArray()==focused.at(i));
    check(browser.history()->find(QString::fromLatin1(backupTip))<0);
    check(browser.history()->row(0)["status"]=="incoming");
    shot("focused-branch");
    browser.search("id",QString::fromLatin1(backupTip)); wait();
    check(!browser.history()->rowCount() && browser.branchFocused());
    browser.search("id",QString::fromLatin1(incoming)); wait();
    check(browser.history()->rowCount()==1 && browser.commit()["id"].toByteArray()==incoming);
    browser.search("message","New release"); wait();
    check(!browser.history()->rowCount() && browser.branchFocused());
    click("branchFocus"); wait();
    check(!browser.branchFocused() && browser.commit()["id"].toByteArray()==backupTip);
    click("branchFocus"); wait();
    browser.search("message","Update audio"); wait();
    check(browser.commit()["id"].toByteArray()==incoming && browser.branchFocused());
    browser.refresh(); wait();
    check(browser.scope()=="message · Update audio" && browser.branchFocused());
    browser.clearSearch(); wait();
    browser.reveal(QString::fromLatin1(incoming),oldHead); wait();
    check(browser.comparisonBase()==oldHead && browser.branchFocused());
    click("branchFocus"); wait();
    check(browser.comparisonBase()==oldHead && !browser.branchFocused());
    click("branchFocus"); wait();
    check(browser.comparisonBase()==oldHead && browser.branchFocused());
    QTest::keyClick(window,Qt::Key_H,headModifiers); wait();
    check(browser.branchFocused() && browser.commit()["id"]==oldHead && browser.comparisonBase().isEmpty());
    browser.disclose("heads",false);
    QTest::keyClick(window,Qt::Key_H,headModifiers); wait();
    check(browser.disclosures()["heads"].toBool() && browser.branchFocused());
    browser.activate(0); wait();
    check(!browser.branchFocused());
    browser.activate(1); wait();
    check(browser.branchFocused());
    browser.closeTab(browser.current()); wait();
    browser.open(review); wait();
    check(browser.branchFocused() && browser.commit()["id"]==oldHead);
    browser.browse(-1); wait();
    check(!browser.branchFocused() && browser.history()->find(QString::fromLatin1(incoming))<0);
    check(browser.history()->find(QString::fromLatin1(backupTip))<0);
    browser.browse(-2); wait();
    git({"remote","add","unavailable",home.filePath("missing-server")});
    const auto partialTip=publish("backup","Added tracks");
    work.prepare("fetch"); wait();
    work.run("fetch",{{"allRemotes",true}}); wait(true);
    check(work.error().contains("Fetch incomplete") && browser.history()->find(QString::fromLatin1(partialTip))>=0);
    work.clearNotice();
    work.prepare("pull"); wait();
    work.run("pull",{{"allRemotes",true},{"value","remote"},{"extra","master"}}); wait(true);
    check(work.error().contains("only available for Fetch"));
    check(browser.head()==oldHead && browser.branch()=="master" && git({"ls-files","--stage"})==oldIndex && git({"diff"})==oldPatch);
    while (browser.current()>=0) browser.closeTab(browser.current());
    browser.open(review);
    work.clearNotice(); wait();
    check(browser.commit()["id"]==oldHead && browser.selected()>0);
    shot("divergence");
    check(browser.disclosures()["tags"].toBool());

    // Pull with a dirty index must offer review even on the direct route.
    git({"remote","remove","unavailable"});
    git({"config","user.name","Test"});
    git({"config","user.email","test@example.invalid"});
    save("scratch","not tracked\n");
    QTest::keyClick(window,Qt::Key_Down,Qt::ControlModifier|Qt::ShiftModifier); wait();
    check(visibleChild(window->contentItem(),"syncChanges") && browser.head()==oldHead);
    for (const auto &field : {"syncMethod","syncChanges"}) {
        click(field);
        QTest::keyClick(window,Qt::Key_Down);
        QTest::keyClick(window,Qt::Key_Return);
    }
    click("confirmCommand"); wait();
    check(browser.head().toLatin1()==incoming && git({"ls-files","--stage"})==oldIndex && git({"diff"})==oldPatch);
    check(QFileInfo("scratch").size()==12 && git({"stash","list"}).isEmpty());
    click("command-pull"); wait();
    check(visibleChild(window->contentItem(),"syncMethod")->property("value")=="Merge");
    check(visibleChild(window->contentItem(),"syncChanges")->property("value")=="Keep in place");
    click("syncCancel");
    git({"commit","-qam","Edits"});
    check(QFile::remove("scratch"));
    const auto after=publish("remote","More audio");
    git({"-C","../author-remote","tag","incoming-tag"});
    git({"-C","../author-remote","push","-q","origin","--tags"});
    browser.refresh(); wait();
    click("command-fetch"); wait();
    check(visibleChild(window->contentItem(),"toggle-allRemotes")->property("checked").toBool());
    click("toggle-noTags");
    click("confirmCommand"); wait();
    git({"rev-parse","--verify","refs/tags/incoming-tag"},true);
    QTest::keyClick(window,Qt::Key_Down,Qt::ControlModifier); wait();
    check(!visibleChild(window->contentItem(),"sheet-fetch"));
    git({"rev-parse","--verify","refs/tags/incoming-tag"},true);
    command("fetch",{{"value","remote"}});
    check(git({"rev-parse","refs/tags/incoming-tag"}).trimmed()==after);
    command("pull",{{"value","remote"},{"extra","master"},{"method","rebase"}});
    check(git({"rev-parse","HEAD^"}).trimmed()==after && git({"show","HEAD:Mixer.cpp"})=="local edits\n");

    // Push a different branch, establish an upstream and include local tags.
    git({"branch","release","HEAD"});
    git({"tag","release-tag"});
    const QVariantMap publishBranch{{"value","remote"},{"source","release"},{"extra","other/release"},
        {"createBranch",true},{"option",true},{"allTags",true}};
    command("push",publishBranch);
    check(git({"rev-parse","--abbrev-ref","release@{u}"}).trimmed()=="remote/other/release");
    check(git({"--git-dir=../remote","rev-parse","refs/tags/release-tag"}).trimmed()==browser.head().toLatin1());
    const QVariantMap overwrite{{"value","remote"},{"extra","master"},{"force",true}};
    work.prepare("push"); wait();
    const auto advanced=publish("remote","Moved after review");
    work.run("push",overwrite); wait(true);
    check(git({"--git-dir=../remote","rev-parse","master"}).trimmed()==advanced);
    work.clearNotice();
    work.prepare("push"); wait();
    git({"branch","-f","release","HEAD^"});
    work.run("push",publishBranch); wait(true);
    check(work.error().contains("source branch changed"));
    work.clearNotice();
    command("fetch",{{"value","remote"}});
    command("push",overwrite);
    check(git({"--git-dir=../remote","rev-parse","master"}).trimmed()==browser.head().toLatin1());

    menu(visibleChild(window->contentItem(),"historyColumns"),"Topological order");
    click("menu-Topological order"); wait();
    menu(visibleChild(window->contentItem(),"historyColumns"),"First parent only");
    click("menu-First parent only"); wait();
    check(browser.firstParent() && browser.topology());
    const auto ordered=git({"rev-list","--first-parent","--topo-order","HEAD","--branches","--remotes"}).trimmed().split('\n');
    check(browser.history()->total()==ordered.size());
    for (int i=0;i<ordered.size();++i) check(browser.history()->row(i)["id"].toByteArray()==ordered.at(i));
    browser.historyOptions(false,false); wait();

    // Contextual transfers do not change the active branch, index or upstream.
    const auto currentTip=git({"rev-parse","HEAD"}).trimmed();
    const auto oldTip=git({"rev-parse","HEAD^"}).trimmed();
    git({"branch","--track","advance","remote/master"});
    git({"branch","-f","advance","HEAD^"});
    git({"tag","-a","-m","Selected tag","a-selected","HEAD^"});
    git({"tag","z-private"});
    browser.disclose("tags",true);
    browser.refresh(); wait();
    const auto point=[&](const QString &object,const QString &operation) {
        check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),object);}));
        QTest::qWait(60);
        menu(visibleChild(window->contentItem(),object),operation,object.startsWith("revision-") ? 0.93 : 0.5);
        click("menu-"+operation); wait();
    };
    point("nav-heads/advance","Fetch into advance…");
    check(visibleChild(window->contentItem(),"sheet-fetchInto"));
    shot("fetch-into");
    click("syncCancel");
    check(git({"rev-parse","advance"}).trimmed()==oldTip);
    point("nav-heads/advance","Fetch into advance…");
    click("confirmCommand"); wait();
    check(git({"rev-parse","advance"}).trimmed()==currentTip);
    git({"worktree","add","-q","../occupied","advance"});
    point("nav-heads/advance","Fetch into advance…");
    check(!visibleChild(window->contentItem(),"confirmCommand")->isEnabled());
    click("syncCancel");
    point("nav-tags/a-selected","Push tag…");
    check(visibleChild(window->contentItem(),"sheet-pushTag"));
    shot("push-tag");
    click("confirmCommand"); wait();
    const auto annotated=git({"rev-parse","a-selected"});
    check(git({"--git-dir=../remote","rev-parse","refs/tags/a-selected"})==annotated);
    git({"--git-dir=../remote","rev-parse","--verify","refs/tags/z-private"},true);
    git({"--git-dir=../remote","tag","-f","a-selected","master"});
    point("nav-tags/a-selected","Push tag…");
    click("toggle-allRemotes");
    click("confirmCommand"); wait(true);
    check(work.error().contains("Published to backup"));
    check(git({"--git-dir=../backup","rev-parse","refs/tags/a-selected"})==annotated);
    check(git({"--git-dir=../remote","rev-parse","refs/tags/a-selected"}).trimmed()==currentTip);
    click("syncCancel"); work.clearNotice();
    const auto pushRevision=[&] {
        browser.select(browser.history()->find(QString::fromLatin1(oldTip))); wait();
        auto *list=visibleChild(window->contentItem(),"history");
        check(list);
        list->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_Menu);
        click("menu-Push revision…"); wait();
    };
    pushRevision();
    check(visibleChild(window->contentItem(),"sheet-pushRevision"));
    check(visibleChild(window->contentItem(),"syncObject")->property("text").toString().startsWith(oldTip));
    shot("push-revision");
    click("toggle-force");
    git({"--git-dir=../remote","update-ref","refs/heads/master","master~2"});
    click("confirmCommand"); wait(true);
    check(git({"--git-dir=../remote","rev-parse","master"})==git({"rev-parse","HEAD~2"}));
    click("syncCancel"); work.clearNotice();
    command("fetch",{{"value","remote"},{"noTags",true}});
    pushRevision();
    click("confirmCommand"); wait();
    check(git({"--git-dir=../remote","rev-parse","master"}).trimmed()==oldTip);
    check(git({"rev-parse","HEAD"}).trimmed()==currentTip && git({"status","--porcelain"}).isEmpty());
    check(git({"rev-parse","--abbrev-ref","@{u}"}).trimmed()=="remote/master");
    command("push",overwrite);

    // Exercise administration against local fixtures with explicit targets.
    const auto beforeVisit=browser.tabs();
    browser.disclose("worktrees",true);
    browser.refresh(); wait();
    auto *refSearch=visibleChild(window->contentItem(),"filterRefs");
    check(refSearch && refSearch->setProperty("text","occupied"));
    check(QTest::qWaitFor([&]{return browser.sections()["worktrees"].toMap().contains("rows") &&
                                      browser.sections()["submodules"].toMap().contains("rows");}));
    point("nav-worktrees/"+home.filePath("occupied"),"Open worktree");
    check(work.root()==home.filePath("occupied") && browser.tabs().size()==beforeVisit.size()+1);
    QTest::keyClick(window,Qt::Key_W,Qt::ControlModifier); wait();
    check(browser.tabs()==beforeVisit && work.root()==review);
    refSearch->setProperty("text","");
    const auto linkedPath=home.filePath("occupied");
    const QVariantMap linkedTarget{{"path",linkedPath}};
    const auto manage=[&](const QString &verb,const QVariantMap &target,const QString &value=QString{}) {
        work.prepare(verb,target); wait();
        work.run(verb,{{"value",value}}); wait();
    };
    manage("lockWorktree",linkedTarget,"Keep this checkout");
    check(git({"worktree","list","--porcelain"}).contains("locked Keep this checkout"));
    work.prepare("workRemove",linkedTarget); wait(true);
    check(QFileInfo::exists(linkedPath)); work.clearNotice();
    manage("unlockWorktree",linkedTarget);
    save(linkedPath+"/keep","unsaved\n");
    work.prepare("workRemove",linkedTarget); wait(true);
    check(QFileInfo::exists(linkedPath+"/keep")); work.clearNotice();
    check(QFile::remove(linkedPath+"/keep"));
    manage("workRemove",linkedTarget);
    check(!QFileInfo::exists(linkedPath) && git({"rev-parse","advance"}).trimmed()==currentTip);
    point("nav-heads/advance","Rename local branch…");
    auto *rename=visibleChild(window->contentItem(),"input-value");
    check(rename && rename->setProperty("text","advanced"));
    check(QMetaObject::invokeMethod(rename,"textEdited"));
    click("confirmCommand"); wait();
    check(git({"rev-parse","advanced"}).trimmed()==currentTip);
    const QVariantMap named{{"branch","advanced"},{"id",QString::fromLatin1(currentTip)}};
    manage("branchDescription",named,"Reviewed separately");
    check(git({"config","--local","branch.advanced.description"}).trimmed()=="Reviewed separately");
    point("nav-heads/advanced","Delete merged branch…");
    QTest::keyClick(window,Qt::Key_Escape);
    check(git({"rev-parse","advanced"}).trimmed()==currentTip);
    point("nav-heads/advanced","Delete merged branch…");
    click("confirmCommand"); wait();
    git({"rev-parse","--verify","refs/heads/advanced"},true);
    point("nav-tags/a-selected","Delete local tag…");
    click("confirmCommand"); wait();
    git({"rev-parse","--verify","refs/tags/a-selected"},true);
    check(git({"--git-dir=../backup","rev-parse","refs/tags/a-selected"})==annotated);
    const QVariantMap spare{{"remote","spare"}};
    git({"remote","add","spare","../backup"});
    manage("pushURL",spare,"../remote");
    check(git({"remote","get-url","--push","spare"}).trimmed()=="../remote");
    check(git({"remote","get-url","spare"}).trimmed()=="../backup");
    work.prepare("remoteDelete",spare); wait();
    git({"remote","set-url","spare","../remote"});
    work.run("remoteDelete"); wait(true);
    check(git({"remote"}).contains("spare")); work.clearNotice();
    manage("remoteEdit",spare,"../backup");
    manage("remoteDelete",spare);
    check(!git({"remote"}).contains("spare"));
    check(git({"status","--porcelain"}).isEmpty());

    // Ctrl+click must actually publish to the tracked remote, with no transfer form.
    git({"commit","--allow-empty","-qm","Direct push"});
    browser.refresh(); wait();
    check(!illuminated("pull") && illuminated("push"));
    shot("tallies");
    auto *directPush=visibleChild(window->contentItem(),"command-push");
    check(directPush);
    QTest::mouseClick(window,Qt::LeftButton,Qt::ControlModifier,directPush->mapToScene(directPush->boundingRect().center()).toPoint());
    wait();
    check(!visibleChild(window->contentItem(),"sheet-push"));
    check(git({"--git-dir=../remote","rev-parse","master"}).trimmed()==browser.head().toLatin1());
    check(!illuminated("pull") && !illuminated("push"));

    // A real, sleeping pre-push hook makes the transfer interruptible on demand.
    const auto beforeStop=browser.head().toLatin1();
    // Keep the idle address short even when the suite runs under a long TMPDIR.
    git({"remote","set-url","--push","remote","../remote"});
    git({"commit","--allow-empty","-qm","Cancellable"});
    browser.refresh(); wait();
    const QString hook=".git/hooks/pre-push";
    save(hook,"#!/bin/sh\necho started > .git/in-hook\necho 'Writing objects:  42% (42/100)' >&2\nsleep 25\n");
    check(QFile::setPermissions(hook,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
    click("command-push"); wait();
    auto *display=visibleChild(window->contentItem(),"transferDisplay");
    check(display && display->property("percent")==-1 && !visibleChild(display,"transferMeter"));
    auto *address=visibleChild(display,"transferAddress");
    check(address && address->property("color")==display->property("mint"));
    auto *primaryLamp=visibleChild(window->contentItem(),"confirmCommandDisplay");
    auto *dismissLamp=visibleChild(window->contentItem(),"syncCancelDisplay");
    check(primaryLamp && dismissLamp);
    const auto mintGlass=display->property("glass");
    const auto whiteGlass=dismissLamp->property("glass");
    const auto whiteInk=dismissLamp->property("ink");
    check(primaryLamp->property("ink")==address->property("color") && whiteInk!=address->property("color"));
    const auto footerBounds=[&] {
        QList<QRectF> bounds;
        for (const auto name : {"transferDisplay","transferDetails","confirmCommand","syncCancel"}) {
            auto *item=visibleChild(window->contentItem(),name);
            check(item);
            bounds.append(item->mapRectToScene(item->boundingRect()));
        }
        return bounds;
    };
    const auto idleBounds=footerBounds();
    check(idleBounds[0].bottom()<idleBounds[1].top() && idleBounds[0].left()==idleBounds[1].left());
    check(idleBounds[1].top()==idleBounds[2].top() && idleBounds[1].right()<idleBounds[2].left() &&
          idleBounds[2].top()==idleBounds[3].top() && idleBounds[0].right()==idleBounds[3].right());
    check(!visibleChild(window->contentItem(),"transferDetails")->isEnabled());
    QTest::qWait(500); // The toolbar hint must not appear over the opened form.
    check(!visibleChild(window->contentItem(),"hintPlate"));
    shot("sync-idle");
    click("confirmCommand");
    check(QTest::qWaitFor([&]{return QFileInfo::exists(".git/in-hook");},5000));
    check(work.writing() && !work.transfer().isEmpty());
    check(QTest::qWaitFor([&]{return display->property("percent")==42;}));
    check(visibleChild(display,"transferMeter") && transferText("transferStatus").contains("42%"));
    check(primaryLamp->property("dimmed").toBool());
    check(dismissLamp->property("glass")!=whiteGlass && dismissLamp->property("ink")!=whiteInk);
    shot("sync-running");
    check(footerBounds()==idleBounds && !visibleChild(window->contentItem(),"confirmCommand")->isEnabled());
    click("syncCancel"); wait(true);
    check(work.error().contains("stopped") && work.transfer().isEmpty());
    check(!visibleChild(display,"transferMeter"));
    check(transferText("transferStatus")=="Transfer stopped.");
    check(address->property("color")==display->property("ink") && display->property("ink")!=display->property("mint"));
    check(display->property("glass")!=mintGlass && primaryLamp->property("ink")==display->property("ink"));
    check(dismissLamp->property("glass")==whiteGlass && dismissLamp->property("ink")==whiteInk);
    check(git({"--git-dir=../remote","rev-parse","master"}).trimmed()==beforeStop);
    shot("sync-stopped");
    check(footerBounds()==idleBounds);
    click("transferDetails");
    check(transferText("transferReport")==work.error());
    auto *detailsKey=visibleChild(window->contentItem(),"transferDetails");
    check(detailsKey && detailsKey->property("latched").toBool() && !detailsKey->property("pilot").toBool());
    auto *report=visibleChild(window->contentItem(),"transferReport");
    check(visibleChild(window->contentItem(),"transferForm") &&
          report->mapToScene({0,0}).y()>idleBounds.last().bottom());
    shot("sync-details");
    check(footerBounds()==idleBounds);
    const auto detailsCenter=detailsKey->mapToScene(detailsKey->boundingRect().center()).toPoint();
    QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,detailsCenter);
    check(detailsKey->property("lift")==2 && report->isVisible() && footerBounds()==idleBounds);
    QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,detailsCenter);
    check(detailsKey->property("lift")==-1 && footerBounds()==idleBounds);
    check(!visibleChild(window->contentItem(),"transferReport"));
    click("syncCancel");
    work.clearNotice();
    check(QFile::remove(".git/in-hook"));
    click("command-push"); wait();
    auto *pushKey=visibleChild(window->contentItem(),"confirmCommand");
    check(pushKey);
    const auto normalPush=pushKey->property("kind");
    click("toggle-noVerify");
    check(transferText("transferStatus").contains("Bypass"));
    check(pushKey->property("kind")!=normalPush);
    shot("push-caution");
    click("confirmCommand"); wait();
    check(!QFileInfo::exists(".git/in-hook"));
    check(git({"--git-dir=../remote","rev-parse","master"}).trimmed()==browser.head().toLatin1());
    click("command-push"); wait();
    check(!visibleChild(window->contentItem(),"toggle-noVerify")->property("checked").toBool());
    pushKey=visibleChild(window->contentItem(),"confirmCommand");
    check(pushKey && pushKey->property("kind")==normalPush);
    click("toggle-force");
    check(transferText("transferStatus").contains(browser.head().left(12)));
    check(pushKey->property("kind")!=normalPush);
    click("toggle-force");
    check(pushKey->property("kind")==normalPush);
    click("syncCancel");
    work.show("changes"); wait();
    save("one*","keep me\n"); save("one-more","unrelated\n");
    work.refresh(); wait();
    auto *workingPaths=visibleChild(window->contentItem(),"unstaged");
    const auto selectedPath=[&](const QString &name) {
        for (auto *item : workingPaths->property("contentItem").value<QQuickItem *>()->childItems())
            if (item->property("path")==name) return item;
        return static_cast<QQuickItem *>(nullptr);
    };
    check(QTest::qWaitFor([&]{return selectedPath("one*");}));
    menu(selectedPath("one*"),"Stash file…");
    click("menu-Stash file…"); click("confirmCommand"); wait();
    check(!QFileInfo::exists("one*") && QFileInfo::exists("one-more") && git({"show","stash^3:one*"})=="keep me\n");
    work.show("stashes"); wait();
    const auto savedFile=[&] { return visibleChild(visibleChild(window->contentItem(),"saved"),"path-0"); };
    menu(savedFile(),"Apply saved change…"); click("menu-Apply saved change…"); wait();
    click("confirmCommand"); wait();
    check(QFileInfo::exists("one*") && git({"diff","--cached"}).isEmpty());
    check(QFile::remove("one*"));
    menu(savedFile(),"Restore saved file…"); click("menu-Restore saved file…"); wait();
    click("confirmCommand"); wait();
    check(QFileInfo("one*").size()==8 && !git({"stash","list"}).isEmpty());
    click("clearStashes"); click("confirmCommand"); wait();
    check(git({"stash","list"}).isEmpty() && QFileInfo::exists("one-more"));
    check(visibleChild(window->contentItem(),"emptyStashChanges") && !visibleChild(window->contentItem(),"workDiff"));
    work.show("changes"); wait();
    git({"add","--","one-more"}); work.refresh(); wait();
    work.setDraft("Test publication");
    const auto oldRemote=git({"--git-dir=../remote","rev-parse","master"});
    click("commitPush"); wait();
    check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"syncCancel");}));
    check(git({"log","-1","--format=%s"})=="Test publication\n" && work.draft().isEmpty());
    click("syncCancel");
    check(git({"--git-dir=../remote","rev-parse","master"})==oldRemote && work.messages().first()=="Test publication");
    work.setDraft("Keep this draft");
    click("messageTools"); click("menu-Clear recent messages");
    check(work.messages().isEmpty() && work.draft()=="Keep this draft");
    work.show("dashboard"); wait();
    const auto localOrigin=QFileInfo("../remote").absoluteFilePath();
    work.prepare("moduleAdd"); wait();
    work.run("moduleAdd",{{"value",localOrigin},{"extra","vendor"},{"message","master"}}); wait();
    check(git({"ls-files","-s","vendor"}).startsWith("160000") && QFileInfo::exists("vendor/.git"));
    const QVariantMap linkedModule{{"path","vendor"}};
    manage("moduleBranch",linkedModule,"topic");
    check(git({"config","-f",".gitmodules","--get","submodule.vendor.branch"})=="topic\n");
    manage("moduleBranch",linkedModule,"master");
    manage("moduleURL",linkedModule,localOrigin);
    check(git({"config","-f",".gitmodules","--get","submodule.vendor.url"}).trimmed()==localOrigin.toUtf8());
    manage("moduleUpdate",linkedModule);
    save("vendor/local","keep this file");
    work.prepare("moduleDelete",linkedModule); wait(true);
    check(QFileInfo::exists("vendor/local") && work.error().contains("untracked"));
    check(QFile::remove("vendor/local")); work.clearNotice();
    git({"add",".gitmodules"});
    manage("moduleMove",linkedModule,"moved");
    check(!QFileInfo::exists("vendor") && git({"ls-files","-s","moved"}).startsWith("160000"));
    const QVariantMap movedModule{{"path","moved"}};
    work.prepare("moduleDeinit",movedModule); wait();
    work.run("moduleDeinit"); wait(true);
    check(git({"ls-files","-s","moved"}).startsWith("160000"));
    work.clearNotice();
    git({"commit","-qm","Record module move"});
    browser.refresh(); wait();
    const auto parentTip=QString::fromLatin1(git({"rev-parse","HEAD"}).trimmed());
    const auto childTip=git({"-C","moved","rev-parse","HEAD"});
    const auto olderChild=git({"-C","moved","rev-parse","HEAD^"});
    const auto parentBranch=browser.branch();
    git({"switch","-qc","older-module"});
    git({"-C","moved","switch","--detach","HEAD^"});
    git({"add","moved"});
    git({"commit","-qm","Point at earlier revision"});
    const auto olderTip=QString::fromLatin1(git({"rev-parse","HEAD"}).trimmed());
    browser.refresh(); wait();
    const auto policy=[&](const QString &mode) {
        check(work.root()==review);
        const auto before=work.preferenceSnapshot(review);
        auto local=before["overrides"].toMap();
        local["modulePolicy"]=mode;
        local["nestedModules"]=true;
        check(work.saveSettings(review,before,before["defaults"].toMap(),local));
        check(saved.wait() && !saved.last()[0].toBool() && saved.last()[1].toString().isEmpty()); wait();
        check(work.prefs()["modulePolicy"]==mode);
    };
    policy("Ask");
    command("switch",{{"value",parentBranch},{"extra",parentTip}});
    check(work.context()["paths"].toStringList()==QStringList{"moved"});
    check(visibleChild(window->contentItem(),"toggle-option")->property("checked").toBool());
    QTest::keyClick(window,Qt::Key_Escape);
    check(git({"-C","moved","rev-parse","HEAD"})==olderChild);
    command("switch",{{"value","older-module"},{"extra",olderTip}});
    command("switch",{{"value",parentBranch},{"extra",parentTip}});
    click("confirmCommand"); wait();
    check(git({"-C","moved","rev-parse","HEAD"})==childTip);
    policy("Update");
    command("switch",{{"value","older-module"},{"extra",olderTip}});
    check(git({"-C","moved","rev-parse","HEAD"})==olderChild);
    command("switch",{{"value",parentBranch},{"extra",parentTip}});
    check(git({"-C","moved","rev-parse","HEAD"})==childTip);
    policy("Manual");
    manage("moduleDeinit",movedModule);
    check(!QFileInfo::exists("moved/.git") && git({"ls-files","-s","moved"}).startsWith("160000"));
    manage("moduleDelete",movedModule);
    check(git({"ls-files","-s","moved"}).isEmpty());
    const auto revisionBeforeGC=git({"rev-parse","HEAD"});
    manage("cleanup",{});
    check(git({"rev-parse","HEAD"})==revisionBeforeGC && git({"fsck","--no-progress","--no-dangling"}).isEmpty());
    // Exercise replay on a dedicated branch with an isolated global Git file.
    git({"add","-A"});
    git({"commit","-qm","Before replay"});
    git({"switch","-qc","series"});
    git({"commit","-qm","First","--allow-empty"});
    git({"commit","-qm","Second","--allow-empty"});
    browser.refresh(); wait();
    const auto firstReplay=QString::fromLatin1(git({"rev-parse","HEAD^"}).trimmed());
    const auto replayMenu=[&](const QString &id,const QString &label) {
        browser.select(browser.history()->find(id)); wait();
        auto *list=visibleChild(window->contentItem(),"history");
        check(list && browser.commit()["id"]==id);
        list->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_Menu);
        click("menu-Rewrite history");
        click("menu-"+label); wait();
        check(work.context()["target"].toMap()["id"]==id);
    };
    const auto editPlan=[&](const QString &text) {
        auto *area=visibleChild(window->contentItem(),"area-message");
        check(area);
        auto *input=area->property("editor").value<QQuickItem *>();
        check(input);
        input->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier);
        QGuiApplication::clipboard()->setText(text);
        QTest::keyClick(window,Qt::Key_V,Qt::ControlModifier);
        check(QTest::qWaitFor([&]{return input->property("text")==text;}));
    };
    replayMenu(firstReplay,"Reword commit…");
    editPlan("Revised first");
    click("confirmCommand"); wait();
    check(git({"log","-2","--format=%s"})=="Second\nRevised first\n");
    const auto baseReplay=QString::fromLatin1(git({"rev-parse","HEAD^"}).trimmed());
    replayMenu(baseReplay,"Interactive rebase from here…");
    const auto plan=work.context()["plan"].toString().split('\n');
    check(plan.size()==2);
    editPlan("exec invalid\n"+plan.join('\n'));
    click("confirmCommand"); wait(true);
    check(work.section()=="dashboard" && work.operation().isEmpty() && git({"log","-1","--format=%s"})=="Second\n");
    work.clearNotice();
    replayMenu(baseReplay,"Interactive rebase from here…");
    editPlan(plan.last()+"\n"+plan.first());
    shot("replay");
    click("confirmCommand"); wait();
    check(git({"log","-2","--format=%s"})=="Revised first\nSecond\n");
    replayMenu(browser.head(),"Drop commit…");
    QTest::keyClick(window,Qt::Key_Escape);
    check(git({"log","-1","--format=%s"})=="Revised first\n");
    replayMenu(browser.head(),"Drop commit…");
    click("confirmCommand"); wait();
    check(git({"log","-2","--format=%s"})=="Second\nBefore replay\n");
    work.show("changes"); wait();
    save("one-more","keep local content\n");
    work.refresh(); wait();
    workingPaths=visibleChild(window->contentItem(),"unstaged");
    check(QTest::qWaitFor([&]{return selectedPath("one-more");}));
    menu(selectedPath("one-more"),"Assume unchanged…");
    click("menu-Assume unchanged…"); wait();
    click("confirmCommand"); wait();
    check(git({"ls-files","-v","--","one-more"})=="h one-more\n");
    work.show("changes"); wait();
    click("assumedPaths"); wait();
    check(work.context()["paths"].toStringList()==QStringList{"one-more"});
    QTest::qWait(70);
    QTest::keyClick(window,Qt::Key_Return); wait();
    click("confirmCommand"); wait();
    check(git({"ls-files","-v","--","one-more"})=="H one-more\n");
    QDesktopServices::setUrlHandler("https",&files,"opened");
    git({"remote","add","review","git@github.com:example/atlas.git"});
    git({"update-ref","refs/remotes/review/topic/one","HEAD"});
    git({"update-ref","refs/remotes/review/master","HEAD^"});
    work.show("dashboard");
    browser.disclose("remotes",true);
    browser.disclose("remote/review",true);
    browser.refresh(); wait();
    files.last=QUrl();
    point("nav-remote/review","Visit review in browser");
    check(QTest::qWaitFor([&]{return files.last==QUrl("https://github.com/example/atlas");}));
    files.last=QUrl();
    point("nav-remotes/review/topic/one","Create pull request…");
    check(visibleChild(window->contentItem(),"sheet-createPR"));
    shot("create-pr");
    click("confirmCommand"); wait();
    check(QTest::qWaitFor([&]{ return files.last.toEncoded().endsWith("/compare/master...topic%2Fone?expand=1"); }));
    files.last=QUrl();
    git({"branch","--track","local-review","review/topic/one"});
    browser.refresh(); wait();
    const auto localReview=[&] {
        point("nav-heads/local-review","Create pull request for review/topic/one…");
        check(visibleChild(window->contentItem(),"sheet-createPR"));
    };
    localReview();
    git({"branch","--set-upstream-to=review/master","local-review"});
    click("confirmCommand");
    check(QTest::qWaitFor([&]{return work.error().contains("branch changed");}));
    check(files.last.isEmpty());
    work.clearNotice();
    git({"branch","--set-upstream-to=review/topic/one","local-review"});
    browser.refresh(); wait();
    localReview();
    click("confirmCommand");
    check(QTest::qWaitFor([&]{return files.last.toEncoded()=="https://github.com/example/atlas/compare/master...topic%2Fone?expand=1";}));
    QDesktopServices::unsetUrlHandler("https");
    {
        const auto otherProject=home.filePath("Other owner");
        git({"init","-q","-b","master",otherProject});
        const auto beforeReview=browser.tabs();
        qputenv("GIT_TEST_ASSUME_DIFFERENT_OWNER","1");
        browser.open(otherProject);
        check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"sheet-trust");}));
        check(browser.tabs()==beforeReview);
        browser.trust("*");
        check(!browser.busy());
        QTest::keyClick(window,Qt::Key_Escape);
        check(git({"config","--global","--get-all","safe.directory"},true).isEmpty());
        browser.open(otherProject);
        check(QTest::qWaitFor([&]{return visibleChild(window->contentItem(),"sheet-trust");}));
        click("confirmCommand"); wait();
        qunsetenv("GIT_TEST_ASSUME_DIFFERENT_OWNER");
        check(work.root()==otherProject && git({"config","--global","--get-all","safe.directory"}).trimmed()==otherProject.toUtf8());
    }
    click("applicationMenu"); click("menu-Quit");
    check(!window->isVisible());
}

#include "workspace.moc"
