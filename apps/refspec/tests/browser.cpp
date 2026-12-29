#include "browser.h"
#include "workspace.h"
#include "repositories.h"
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QProcess>
#include <QTest>
#include <QSettings>
#include <QSignalSpy>

#define check(condition) do { if (!(condition)) qFatal("Failed line %d: %s",__LINE__,#condition); } while (false)

int main(int argc,char **argv)
{
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,qEnvironmentVariable("HOME"));
    QGuiApplication app(argc,argv);
    app.setOrganizationName("refspec");
    Browser::configureUi();
    Browser browser;
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{"browser",QVariant::fromValue(&browser)},{"rememberWindow",false}});
    engine.load(QUrl::fromLocalFile(app.arguments().at(1)));
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    check(window && QTest::qWaitForWindowExposed(window));
    const auto ready = [&] {
        check(QTest::qWaitFor([&]{ return !browser.busy(); }));
        if (!browser.error().isEmpty()) qFatal("%s",qPrintable(browser.error()));
    };
    const auto file = [&](const QString &name) {
        auto rows = browser.files();
        for (int i=0; i<rows.size(); ++i)
            if (rows[i].toMap().value("path")==name) return i;
        qFatal("Missing path %s",qPrintable(name));
    };
    browser.open("sample");
    ready();
    QFile expected("../expected");
    check(expected.open(QIODevice::ReadOnly));
    auto ids=expected.readAll().trimmed().split('\n');
    check(browser.branch()=="master");
    check(QTest::qWaitFor([&]{return browser.history()->total()==ids.size();}));
    check(browser.history()->rowCount()==ids.size() && browser.history()->cached().size()==128);
    check(browser.message().trimmed()=="Details");
    check(browser.files().size()==7);
    QFile trace(qEnvironmentVariable("GIT_TRACE2_EVENT"));
    auto &work=*qobject_cast<Workspace *>(browser.workspace());
    if (!trace.fileName().isEmpty()) {
        // One tracked edit plus .gitmodules and the nested repository.
        check(QTest::qWaitFor([&]{return work.changeCount()==3 && work.stashCount()==0;}));
        check(trace.open(QIODevice::ReadOnly));
        const auto data = trace.readAll();
        check(!data.contains("cat-file") && !data.contains("objecttype"));
        check(data.count("\"--show-stash\"")==1);
        QTest::qWait(700);
        check(trace.size()==data.size());
    }
    auto *navigation=window->findChild<QQuickItem *>("navigation");
    auto *filter=window->findChild<QQuickItem *>("filterRefs");
    check(navigation && filter);
    check(QTest::qWaitFor([&]{return browser.sections().size()==2;}));
    const auto collapsed=browser.sections();
    for (const auto &group:{"worktrees","submodules"}) {
        const auto section=collapsed.value(group).toMap();
        check(section.value("count")==3 && !section.contains("rows"));
    }
    if (trace.isOpen()) {
        check(trace.seek(0));
        const auto data=trace.readAll();
        check(!data.contains("--resolve-git-dir") && !data.contains("\"worktree\",\"list\""));
        check(data.count("\"--no-includes\"")==1);
    }
    const auto navRows=[&]{return navigation->property("entries").toList();};
    const auto hasRow=[&](const QString &id) {
        for (const auto &v : navRows()) if (v.toMap()["id"]==id) return true;
        return false;
    };
    navigation->forceActiveFocus();
    const auto currentRow=[&]{return navRows().value(navigation->property("currentIndex").toInt()).toMap().value("id");};
    check(hasRow("pins") && hasRow("heads/master"));
    for (int i=0, count=navRows().size(); i<count && currentRow()!="heads"; ++i)
        QTest::keyClick(window,Qt::Key_Down);
    check(currentRow()=="heads");
    QTest::keyClick(window,Qt::Key_Left);
    check(!hasRow("heads/master") && hasRow("remotes") && hasRow("submodules"));
    filter->setProperty("text","topic");
    check(QTest::qWaitFor([&]{return hasRow("remotes/up/topic/remote") &&
        browser.sections()["worktrees"].toMap().contains("rows") &&
        browser.sections()["submodules"].toMap().contains("rows");}));
    const auto trees=browser.sections()["worktrees"].toMap()["rows"].toList();
    check(trees.size()==3 && trees.first().toMap()["detail"].toString().contains("Current"));
    QString types;
    for (const auto &item : trees) types+=item.toMap()["detail"].toString();
    check(types.contains("Locked") && types.contains("Detached") && types.contains("Missing") && types.contains("Prunable"));
    const auto modules=browser.sections()["submodules"].toMap()["rows"].toList();
    check(modules.size()==3 && modules.first().toMap()["detail"]=="Initialized" &&
          modules.at(1).toMap()["detail"]=="Uninitialized" && modules.at(2).toMap()["detail"]=="Unavailable");
    if (trace.isOpen()) {
        check(trace.seek(0));
        const auto data=trace.readAll();
        check(data.count("\"--no-includes\"")==1); // Count and rows share the same declarations.
        check(data.count("\"--is-bare-repository\"")==1);
        check(data.contains("\"--absolute-git-dir\",\"--path-format=absolute\",\"--git-common-dir\",\"--show-toplevel\""));
    }
    filter->setProperty("text","");
    check(!hasRow("heads/master") && !hasRow("remotes/up/topic/remote"));
    browser.disclose("heads",true);
    check(hasRow("heads/master"));
#ifdef Q_OS_MACOS
    check(file("unicode-♪")>=0);
#else
    check(file("[bytes] 62 61 64 ff")>=0);
#endif
    auto *graph=window->findChild<QQuickItem *>("history");
    check(graph && graph->isVisible());
    const auto anchor=graph->property("contentY");
    browser.compare(file("sample"));
    ready();
    check(browser.summary()=="+2   −2");
    check(graph->isVisible() && graph->property("contentY")==anchor);
    check(window->findChild<QQuickItem *>("changes")->isVisible());
    check(!window->findChild<QQuickItem *>("command-settings"));
    auto *review=window->findChild<QQuickItem *>("review");
    check(review && review->isVisible());
    review->setProperty("expanded",true);
    check(!graph->isVisible() && review->isVisible());
    QTest::keyClick(window,Qt::Key_Escape);
    check(graph->isVisible() && browser.file()==file("sample"));
    QTest::keyClick(window,Qt::Key_Up);
    ready();
    check(browser.file()==file("sample")-1 && graph->isVisible());
    QTest::keyClick(window,Qt::Key_Down);
    ready();
    check(browser.file()==file("sample"));
    check(ids.size()==1649);
    check(browser.lines().last().toMap()["line"]=="No newline at end of file");
    window->resize(1350,820);
    QTest::qWait(100);
    if (qEnvironmentVariableIsSet("REFSPEC_TEST_CAPTURE"))
        check(window->grabWindow().save(qEnvironmentVariable("REFSPEC_TEST_CAPTURE")));
    QTest::keyClick(window,Qt::Key_Escape);
    check(browser.file()==-1);
    browser.compare(file("-strange\\nname"));
    ready();
    check(browser.lines().first().toMap()["line"]=="<b>plain</b>");
    QSignalSpy comparisons(&browser,&Browser::comparisonChanged);
    const auto previous=browser.file();
    browser.compare(file("image"));
    browser.compare(file("old → new"));
    check(browser.file()==previous && browser.pendingFile()==file("old → new"));
    check(!browser.lines().isEmpty() && comparisons.isEmpty());
    ready();
    check(comparisons.size()==1 && browser.pendingFile()<0 && browser.file()==file("old → new"));
    check(browser.summary().startsWith("Renamed"));
    browser.compare(file("image"));
    ready();
    check(browser.summary().startsWith("Binary"));
    browser.compare(file("large"));
    ready();
    check(browser.media()["type"]=="paged" && browser.previewLimit().isEmpty());
    browser.compare(file("side"));
    ready();
    check(browser.summary()=="+0   −1");
    browser.back();

    auto *view=window->findChild<QQuickItem *>("history");
    check(view && view->isVisible());
    const auto rowHeight=view->property("rowHeight").toReal();
    check(rowHeight>0);
    const auto scroll=[&](int index) {
        // The model can publish its full count one layout before the rail
        // can actually reach it. Exercise the same range a user can drag.
        check(QTest::qWaitFor([&] {
            return !view->property("restoring").toBool() &&
                qAbs(view->property("contentHeight").toReal()-rowHeight*browser.history()->rowCount())<1;
        }));
        const auto top=view->property("originY").toReal();
        const auto y=qBound(0.,rowHeight*index,view->property("contentHeight").toReal()-view->height());
        check(view->setProperty("contentY",top+y));
        if (!QTest::qWaitFor([&]{return !browser.history()->row(index).isEmpty();}))
            qFatal("History row %d missing. Target %.0f, viewport %.0f, model %.0f, restoring %d, error %s",
                   index,y,view->property("contentY").toReal()-view->property("originY").toReal(),
                   browser.history()->rowOffset()*rowHeight,view->property("restoring").toBool(),qPrintable(browser.history()->problem()));
        check(browser.history()->row(index)["id"].toByteArray()==ids.at(index));
        check(browser.history()->cached().size()<=6*128);
        check(qAbs(view->property("contentY").toReal()-top-y)<1.);
    };
    check(qAbs(view->property("contentHeight").toReal()-rowHeight*ids.size())<1);
    auto *surface=window->findChild<QQuickItem *>("historyRail");
    check(surface);
    auto *rail=surface->findChild<QQuickItem *>("scrollRail");
    check(rail && rail->isVisible());
    auto *grip=rail->findChild<QQuickItem *>("scrollGrip");
    check(grip && grip->isVisible() && grip->width()>=10);
    const auto start=grip->mapToScene(grip->boundingRect().center()).toPoint();
    const auto middle=rail->mapToScene(rail->boundingRect().center()).toPoint();
    QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,start);
    check(grip->property("pressed").toBool());
    QTest::mouseMove(window,middle);
    QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,middle);
    check(!grip->property("pressed").toBool());
    check(QTest::qWaitFor([&]{return !browser.history()->row(ids.size()/2).isEmpty();}));
    const auto center=(view->property("contentY").toReal()-view->property("originY").toReal()+view->height()/2)/rowHeight;
    check(qAbs(center-ids.size()/2)<ids.size()*0.02);
    if (qEnvironmentVariableIsSet("REFSPEC_SHOTS")) {
        QTest::qWait(80);
        check(window->grabWindow().save(qEnvironmentVariable("REFSPEC_SHOTS")+"/middle.png"));
    }
    const auto beforeSearch=view->property("contentY").toReal()-view->property("originY").toReal();
    browser.search("message","On server only");
    ready();
    check(browser.history()->rowCount()==1 && browser.commit()["subject"]=="On server only");
    const auto remoteId=browser.commit()["id"].toByteArray();
    browser.clearSearch();
    ready();
    check(QTest::qWaitFor([&]{return browser.history()->total()==ids.size();}));
    check(QTest::qWaitFor([&] {
        return qAbs(view->property("contentY").toReal()-view->property("originY").toReal()-beforeSearch)<1;
    }));
    // Pin a real range while the refs move. Every page must still belong
    // to the original revision walk until the range is released.
    auto *panel=window->findChild<QQuickItem *>("historyPanel");
    check(panel && panel->setProperty("rangeEnd",1) && work.reviewHeld());
    auto env=QProcessEnvironment::systemEnvironment();
    for (const auto name : {"GIT_DIR","GIT_INDEX_FILE","GIT_TRACE2_EVENT"}) env.remove(name);
    QProcess move;
    move.setProcessEnvironment(env);
    for (const auto name : {"up/topic/remote","other/mirror"}) {
        move.start("git",{"update-ref",QString("refs/remotes/")+name,"HEAD"});
        check(move.waitForFinished() && move.exitCode()==0);
    }
    scroll(ids.size()/2);
    check(browser.history()->cached().size()<=3*128);
    check(browser.selected()==0 && browser.files().size()==7);
    scroll(ids.size()-1);
    for (int begin=0;begin<ids.size();begin+=128) {
        scroll(begin);
        for (int i=begin;i<qMin(begin+128,ids.size());++i)
            check(browser.history()->row(i)["id"].toByteArray()==ids.at(i));
        if (begin>0) check(browser.history()->row(begin)["edges"].toList().first().toMap()["upper"].toBool());
    }
    check(browser.commit()["id"].toByteArray()==ids.first());
    scroll(ids.size()-1);
    browser.select(browser.history()->rowCount()-1);
    ready();
    check(browser.files().first().toMap()["status"]=="A");
    browser.compare(0); ready();
    check(QTest::qWaitFor([&]{return work.stale();}));
    check(panel->setProperty("rangeEnd",-1));
    check(QTest::qWaitFor([&]{return !work.stale() && !browser.busy() && browser.history()->total()==ids.size()-1;}));
    check(browser.history()->total()==ids.size()-1 && browser.selected()==ids.size()-2);
    check(browser.commit()["id"].toByteArray()==ids.last() && browser.file()==0);
    browser.back();
    check(ids.removeOne(remoteId));
    scroll(0);
    browser.select(2,0);
    ready();
    check(browser.files().size()==1 && file("side")==0);
    browser.select(2,1);
    ready();
    check(browser.files().isEmpty());
    browser.search("message","Revision ");
    ready();
    check(QTest::qWaitFor([&]{return browser.history()->total()==1643;}));
    check(QTest::qWaitFor([&]{return qAbs(view->property("contentY").toReal()-view->property("originY").toReal())<1;}));
    view->setProperty("contentY",view->property("originY").toReal()+rowHeight*1200);
    check(QTest::qWaitFor([&]{return browser.history()->row(1200)["subject"]=="Revision 442";}));
    browser.clearSearch();
    ready();
    // Return to the inspected merge and parent, even after paging far into a search.
    check(browser.scope()=="All branches" && browser.selected()==2);
    check(browser.commit()["id"].toByteArray()==ids.at(2) && browser.parentIndex()==1 && browser.files().isEmpty());
    for (int i=0; i<browser.refs().size(); ++i) {
        if (browser.refs()[i].toMap()["name"]=="v1") browser.browse(i);
    }
    ready();
    check(browser.scope()=="tags/v1" && browser.commit()["subject"]=="Join");
    browser.open("../alias");
    ready();
    check(browser.tabs().size()==1);
    check(QTest::qWaitFor([&]{return browser.history()->total()==ids.size();}));
    scroll(680);
    const auto priorOffset=680*rowHeight+7;
    check(view->setProperty("contentY",view->property("originY").toReal()+priorOffset));
    check(QTest::qWaitFor([&]{return qAbs(browser.history()->rowOffset()*rowHeight-priorOffset)<1.;}));
    browser.open("../linked");
    ready();
    check(browser.tabs().size()==2 && browser.branch()=="Detached");
    browser.focusBranch(true); ready();
    check(browser.branchFocused() && browser.tracking().isEmpty() && browser.commit()["id"]==browser.head());
    browser.activate(0);
    ready();
    check(QTest::qWaitFor([&]{return qAbs(view->property("contentY").toReal()-view->property("originY").toReal()-priorOffset)<1;}));
    browser.compare(file("sample"));
    browser.activate(1);
    browser.activate(0);
    ready();
    check(browser.file()==file("sample") && !browser.lines().isEmpty());
    review->setProperty("expanded",true);
    browser.activate(1); ready();
    check(graph->isVisible());
    browser.activate(0); ready();
    check(!graph->isVisible() && browser.file()==file("sample"));
    QTest::keyClick(window,Qt::Key_Escape);
    check(graph->isVisible());
    browser.back();
    for (int i=0; i<50; ++i) browser.select(i);
    browser.select(0);
    ready();
    check(browser.files().size()==7);
    browser.open("../empty");
    ready();
    browser.focusBranch(true); ready();
    check(!browser.branchFocused() && !browser.history()->rowCount() && browser.files().isEmpty() && browser.branch()=="new");
    browser.open("../bare");
    ready();
    check(browser.branch().startsWith("Bare"));
    window->resize(865,550);
    QTest::qWait(80);
    auto *all = window->findChild<QQuickItem *>("allProjects");
    check(all && all->isVisible());
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,all->mapToScene(all->boundingRect().center()).toPoint());
    check(QTest::qWaitFor([&]{ return window->activeFocusItem() && window->activeFocusItem()->objectName()=="projectSearch"; }));
    QTest::keyClick(window,Qt::Key_L);
    QTest::keyClick(window,Qt::Key_I);
    QTest::keyClick(window,Qt::Key_N);
    QTest::keyClick(window,Qt::Key_Return);
    ready();
    check(browser.current()==1);
    browser.open("../missing");
    check(QTest::qWaitFor([&]{ return !browser.busy(); }));
    check(!browser.error().isEmpty() && browser.tabs().size()==4);
    browser.open("../shallow");
    ready();
    check(browser.boundary() && browser.files().isEmpty() && browser.history()->rowCount()==1);
    auto &catalog=*qobject_cast<Repositories *>(browser.repositories());
    check(catalog.entries().size()==5);
    if (trace.isOpen()) {
        check(QTest::qWaitFor([&]{return work.changeCount()>=0 && work.stashCount()>=0;}));
        const auto size=trace.size();
        QTest::keyClick(window,Qt::Key_R,Qt::ControlModifier);
        check(QTest::qWaitFor([&]{return window->activeFocusItem() && window->activeFocusItem()->objectName()=="repositorySearch";}));
        window->activeFocusItem()->setProperty("text","missing");
        QTest::keyClick(window,Qt::Key_Return);
        QTest::keyClick(window,Qt::Key_Escape);
        QTest::qWait(100);
        check(browser.current()==4 && trace.size()==size);
    }
    catalog.scan(QUrl::fromLocalFile(QDir::current().absoluteFilePath("..")));
    check(QTest::qWaitFor([&]{return !catalog.scanning();}));
    check(catalog.entries().size()==5 && catalog.message().contains("Found 5"));
    browser.open("../.many");
    ready();
    check(browser.refsTruncated() && browser.refs().size()==4096);
    check(QTest::qWaitFor([&]{return browser.history()->total()==1649;}));
    browser.search("message","On server only"); ready();
    check(browser.commit()["id"].toByteArray()==remoteId);
    browser.open("../.behind"); ready();
    check(QTest::qWaitFor([&]{return browser.selected()>360 && !browser.busy();}));
    check(browser.commit()["id"]==browser.head() && browser.commit()["status"].toString().isEmpty());
    check(browser.history()->row(0)["status"]=="incoming");
    check(browser.history()->row(browser.selected()-1)["status"]=="incoming");
    check(browser.history()->cached().size()<=4*128);
    const auto headRow=browser.selected();
    browser.focusBranch(true); ready();
    check(browser.branchFocused() && browser.selected()==headRow && browser.commit()["id"]==browser.head());
    check(QTest::qWaitFor([&]{return view->property("contentY").toReal()-view->property("originY").toReal()>rowHeight*(headRow-16);}));
    view->forceActiveFocus();
    QTest::keyClick(window,Qt::Key_End);
    check(QTest::qWaitFor([&]{return browser.selected()==browser.history()->total()-1 && !browser.busy();}));
#ifdef Q_OS_MACOS
    QTest::keyClick(window,Qt::Key_H,Qt::ControlModifier|Qt::ShiftModifier);
#else
    QTest::keyClick(window,Qt::Key_H,Qt::ControlModifier);
#endif
    check(QTest::qWaitFor([&]{return browser.selected()==headRow && !browser.busy();}));
    check(browser.branchFocused() && browser.commit()["id"]==browser.head());
    browser.focusBranch(false); ready();
    check(browser.scope()=="All branches" && browser.commit()["id"]==browser.head());
    while (browser.current()>=0) browser.closeTab(browser.current());
    ready();
    check(!browser.history() && browser.tabs().isEmpty());
    QTest::keyClick(window,Qt::Key_Q,Qt::ControlModifier);
    check(QTest::qWaitFor([&]{return !window->isVisible();}));
}
