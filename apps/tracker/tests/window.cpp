#include "account.h"
#include "drawer.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScreen>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
import reliquary.jobs;
import tracker.mcp;

#define check(condition) do { if (!(condition)) qFatal("Failed line %d: %s",__LINE__,#condition); } while (false)

void checkResponsiveness(const QString &path, const QUrl &source);
void checkScrolling(QQuickWindow *window, Drawer &drawer);
void checkFolders(QQuickWindow *window, Drawer &drawer, const QString &capture);
void checkTabs(QQuickWindow *window, Drawer &drawer);
void checkComparison(QQuickWindow *window, Drawer &drawer, Account &account, const QString &capture);
void checkMcpSync(QQuickWindow *window, Drawer &drawer, const QString &executable);
void checkClipboard(QQuickWindow *window, Drawer &drawer);
void checkDraftRecovery(const QString &path, const QUrl &source, Account &account);
void checkGit(QQuickWindow *window, Drawer &drawer, const QString &capture);
QNetworkAccessManager *testProvider();
void checkRefresh(QQuickWindow *window, Drawer &drawer);

// Exercise real bindings against a disposable copy. Times cover synchronous
// GUI work up to return, excluding event processing and frame presentation.
static void profileDrawer(Drawer &drawer)
{
    int resets = 0;
    const auto listener = QObject::connect(&drawer,&Drawer::modelReset,[&]{ ++resets; });
    auto measure = [&](const char *label,int repetitions,auto action) {
        QList<qint64> micros;
        resets = 0;
        for (int n=0; n<repetitions; ++n) {
            QCoreApplication::processEvents();
            QElapsedTimer timer;
            timer.start();
            action(n);
            micros << timer.nsecsElapsed()/1000;
        }
        std::sort(micros.begin(),micros.end());
        qInfo() << label << "median us" << micros.at(micros.size()/2) << "resets" << resets << "/" << repetitions;
    };
    measure("reload",5,[&](int){drawer.reload();});
    qInfo() << drawer.rowCount() << "cards";
    measure("switch tab",24,[&](int n){ drawer.filter("","",n%2 ? "" : "anime","Recent"); });
    measure("search",24,[&](int n){ drawer.filter(n%2 ? "the" : "th","","","Recent"); });
    drawer.filter("","","","Recent");
    check(drawer.edit({{"title","Sample counter"},{"kind","novel"},{"status","active"},{"progress","0"}},true));
    measure("step",20,[&](int){drawer.step(drawer.selected(),false);});
    check(drawer.current()["progress"]=="20");
    drawer.watch();
    QElapsedTimer timer;
    timer.start();
    drawer.reload();
    const auto dispatched = timer.nsecsElapsed()/1000;
    check(QTest::qWaitFor([&]{return !drawer.loading();}));
    qInfo() << "desktop reload dispatch us" << dispatched << "completion ms" << timer.elapsed();
    QObject::disconnect(listener);
}

int main(int argc, char **argv)
{
    QTemporaryDir config;
    check(config.isValid());
    qputenv("XDG_CONFIG_HOME",config.path().toUtf8());
    qputenv("XDG_STATE_HOME",config.path().toUtf8());
    if (argc==2 && QByteArrayView(argv[1])=="--mcp-provider") {
        QCoreApplication app(argc,argv);
        QTemporaryDir catalogue;
        check(catalogue.isValid());
        Drawer setup(catalogue.path(),Drawer::Mode::Fixture);
        check(setup.saveTmdbKey("sample-key"));
        std::unique_ptr<QNetworkAccessManager> mock(testProvider());
        return tracker::mcp::serve(catalogue.path(),false,mock.get());
    }
    QGuiApplication app(argc,argv);
    reliquary::jobs::DrainOnExit drain;
    // The interactive window, demo and captures share the baked cabinet.
    check(QImageReader(":/materials/oak.png").size()==QSize(1536,768));
    check(QImageReader(":/materials/steel.png").size()==QSize(320,320));
    check(QImageReader(":/materials/paper.png").size()==QSize(320,320));
    app.setDesktopFileName("tracker");
    QQuickStyle::setStyle("Basic");
    if (app.platformName()=="wayland")
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Vulkan);
    QTemporaryDir temp;
    check(temp.isValid());
    if (app.arguments().contains("--responsiveness")) {
        qputenv("HOME",config.path().toUtf8());
        app.setApplicationName("tracker");
        app.setOrganizationName("tracker");
        checkResponsiveness(temp.path(),QUrl::fromLocalFile(app.arguments().at(1)));
        return 0;
    }
    std::unique_ptr<QNetworkAccessManager> provider(testProvider());
    Drawer drawer(temp.path(),Drawer::Mode::Fixture,provider.get());
    Account account(provider.get());
    if (app.arguments().contains("--draft-recovery")) {
        checkDraftRecovery(temp.path(),QUrl::fromLocalFile(app.arguments().at(1)),account);
        return 0;
    }
    const bool comparing = app.arguments().contains("--comparison");
    const bool testingGit = app.arguments().contains("--git");
    QQmlApplicationEngine engine;
    const bool folders = app.arguments().contains("--folders");
    engine.setInitialProperties({{"drawer",QVariant::fromValue(&drawer)},{"account",QVariant::fromValue(&account)},{"demo",!comparing && !testingGit && !folders}});
    engine.load(QUrl::fromLocalFile(app.arguments().at(1)));
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    check(window && QTest::qWaitForWindowExposed(window));
    check(!window->findChild<QObject *>("comparison") && !window->findChild<QObject *>("preferences"));
    check(window->flags().testFlag(Qt::FramelessWindowHint));
    const auto area = window->screen()->availableGeometry().size();
    const auto scale = std::min({2.,area.width()*0.90/1320,area.height()*0.81/842});
    const auto opening = (QSize(1320,842)*scale).expandedTo(window->minimumSize());
    qInfo() << "Available" << area << "DPR" << window->devicePixelRatio()
            << "opening" << window->size() << "expected" << opening;
    check(window->size()==opening);
    if (testingGit) {
        checkGit(window,drawer,app.arguments().value(3));
        return 0;
    }
    if (app.arguments().contains("--mcp-sync")) {
        checkMcpSync(window,drawer,app.arguments().at(3));
        return 0;
    }
    if (comparing) {
        checkComparison(window,drawer,account,app.arguments().value(3));
        return 0;
    }
    if (folders) {
        checkFolders(window,drawer,app.arguments().value(3));
        return 0;
    }
    if (app.arguments().contains("--clipboard")) {
        checkClipboard(window,drawer);
        return 0;
    }
    if (app.arguments().contains("--refresh")) {
        checkRefresh(window,drawer);
        return 0;
    }
    if (app.arguments().contains("--tabs") || app.arguments().contains("--profile")) {
        // An optional sample set is copied into the disposable catalogue.
        if (argc > 3) {
            const QDir sample(app.arguments().at(3));
            const auto files = sample.entryList({"*.json"},QDir::Files | QDir::NoSymLinks);
            check(!files.isEmpty());
            for (const auto &file : files)
                check(QFile::copy(sample.filePath(file),temp.filePath("cards/"+file)));
        }
        if (app.arguments().contains("--profile")) profileDrawer(drawer);
        else checkTabs(window,drawer);
        return 0;
    }
    if (app.arguments().contains("--scroll")) {
        checkScrolling(window,drawer);
        return 0;
    }
    drawer.reload();
    check(drawer.edit({{"title","Test card"},{"status","active"},{"kind","series"},{"progress","S1E2"}},true));

    auto item = [window](const char *name) {
        auto *result = window->findChild<QQuickItem *>(name);
        check(result);
        return result;
    };
    auto press = [&](const char *name) {
        auto *button = item(name);
        QTest::mouseClick(window,Qt::LeftButton,{},button->mapToScene(button->boundingRect().center()).toPoint());
    };
    auto *grips = item("resizeGrips");
    auto *wood = item("oakSurface");
    auto checkState = [&](QWindow::Visibility state) {
        qInfo() << "Checking" << state;
        const bool framed = state == QWindow::Windowed;
        check(QTest::qWaitFor([&]{
            return window->visibility()==state && window->isExposed() && grips->isVisible()==framed &&
                   (wood->x()>0)==framed && wood->width()==window->width()-2*wood->x() &&
                   wood->y()==item("titleBar")->height() && (wood->y()+wood->height()<window->height())==framed;
        }));
        QTest::qWait(100);
        const auto frame = window->grabWindow();
        check(!frame.isNull());
        if (argc > 2 && state == QWindow::Maximized) check(frame.save(app.arguments().at(2)));
        check(frame.pixelColor(0,0).alpha()==(framed ? 0 : 255));
        check(frame.pixelColor(frame.width()-1,frame.height()-1).alpha()==(framed ? 0 : 255));
    };
    checkState(QWindow::Windowed);
    auto edge = [grips](int x, int y) {
        const auto *area = grips->childAt(x,y);
        return area ? area->property("modelData").toInt() : 0;
    };
    const int w=window->width(), h=window->height();
    check(edge(4,50)==Qt::LeftEdge && edge(w-4,50)==Qt::RightEdge);
    check(edge(50,4)==Qt::TopEdge && edge(50,h-4)==Qt::BottomEdge);
    check(edge(6,6)==int(Qt::TopEdge|Qt::LeftEdge));
    check(edge(w-6,6)==int(Qt::TopEdge|Qt::RightEdge));
    check(edge(6,h-6)==int(Qt::BottomEdge|Qt::LeftEdge));
    check(edge(w-6,h-6)==int(Qt::BottomEdge|Qt::RightEdge));
    check(!edge(25,28) && !edge(14,60));

    if (app.platformName()=="offscreen") {
        // The offscreen platform leaves pointer grabs with Qt, so check that
        // both the edges and the header receive their actual press gestures.
        auto *drag = window->findChild<QObject *>("headerDrag");
        check(drag);
        const QPoint corner(w-6,h-6);
        QTest::mousePress(window,Qt::LeftButton,{},corner);
        check(grips->childAt(corner.x(),corner.y())->property("pressed").toBool());
        QTest::mouseRelease(window,Qt::LeftButton,{},corner);
        const QPoint title(120,40), moved(180,65);
        QTest::mousePress(window,Qt::LeftButton,{},title);
        QTest::mouseMove(window,moved);
        check(drag->property("active").toBool());
        QTest::mouseRelease(window,Qt::LeftButton,{},moved);
        window->resize(window->minimumSize());
        checkState(QWindow::Windowed);
        check(item("closeButton")->mapToScene({0,0}).x()+item("closeButton")->width() < window->width()-8);
        window->resize(w,h);
        checkState(QWindow::Windowed);
    }
    press("searchBox");
    auto *search = item("searchBox");
    check(search->hasActiveFocus());
    search->setProperty("text","Find a story by title");
    auto *headerDrag = window->findChild<QObject *>("headerDrag");
    check(headerDrag);
    const QPoint start = search->mapToScene({45,search->height()/2}).toPoint();
    QTest::mousePress(window,Qt::LeftButton,{},start);
    for (int x=8; x<=128; x+=8) {
        QTest::mouseMove(window,start+QPoint(x,0));
        check(!headerDrag->property("active").toBool());
    }
    QTest::mouseRelease(window,Qt::LeftButton,{},start+QPoint(128,0));
    check(search->property("selectedText").toString().startsWith("Find a story"));
    QTest::mouseDClick(window,Qt::LeftButton,{},start+QPoint(10,0));
    check(search->property("selectedText").toString()=="Find");
    checkState(QWindow::Windowed);
    // Some platforms arbitrate the grab differently. The window handlers
    // should never be candidates on a text field or header button.
    auto *surface = qobject_cast<QQuickItem *>(headerDrag->parent());
    check(surface && surface->contains(surface->mapFromScene(QPointF(120,40))));
    for (auto *control : {search,item("draftsKey"),item("newCardButton"),item("menuKey"),item("maximizeButton")})
        check(!surface->contains(surface->mapFromItem(control,control->boundingRect().center())));
    auto *clear = item("clearSearchButton");
    auto *highlight = item("clearHighlight");
    check(clear->isVisible() && clear->height() == search->height());
    const auto box = highlight->mapRectToItem(search, highlight->boundingRect());
    check(box.center().y() == search->height()/2);
    check(box.top() >= 4 && box.right() <= search->width()-4);
    QTest::mouseMove(window,highlight->mapToScene(highlight->boundingRect().center()).toPoint());
    check(QTest::qWaitFor([&]{return clear->property("hovered").toBool();}));
    press("clearSearchButton");
    check(search->property("text").toString().isEmpty() && search->hasActiveFocus() && !clear->isVisible());
    search->setProperty("text","Second search");
    QTest::keyClick(window,Qt::Key_Tab);
    check(clear->hasActiveFocus());
    QTest::keyClick(window,Qt::Key_Space);
    check(!clear->isVisible() && search->hasActiveFocus());

    // A flush key meets both edges of its opening in the same frame.
    auto bounds = [](QQuickItem *part) { return part->mapRectToScene(part->boundingRect()); };
    for (const auto *name : {"minimizeButton","maximizeButton","closeButton","newCardButton","menuKey"}) {
        auto *key = item(name);
        auto *opening = key->findChild<QQuickItem *>("keyOpening");
        auto *face = key->findChild<QQuickItem *>("keyFace");
        auto *shade = key->findChild<QQuickItem *>("keyShade");
        auto *legend = key->findChild<QQuickItem *>("keyLegend");
        if (!legend) legend = key->property("contentItem").value<QQuickItem *>();
        check(opening && face && shade && legend && legend->isVisible());
        const auto target = bounds(key), seat = bounds(opening);
        const auto raised = bounds(face), mark = bounds(legend);
        const auto travel = seat.topLeft() - raised.topLeft();
        check(travel==QPointF(0,2) && raised.translated(travel)==seat);
        check(bounds(shade)==raised && target.contains(raised) && target.contains(seat));
        QTest::mousePress(window,Qt::LeftButton,{},target.center().toPoint());
        check(key->property("down").toBool() && bounds(key)==target && bounds(opening)==seat);
        check(bounds(face)==seat && bounds(shade)==seat && bounds(legend)==mark.translated(travel));
        const auto outside = target.bottomLeft().toPoint()+QPoint(0,12);
        QTest::mouseMove(window,outside);
        QTest::mouseRelease(window,Qt::LeftButton,{},outside);
        check(!key->property("down").toBool() && bounds(key)==target && bounds(opening)==seat);
        check(bounds(face)==raised && bounds(shade)==raised && bounds(legend)==mark);
    }
    press("maximizeButton");
    checkState(QWindow::Maximized);
    QTest::keyClick(window,Qt::Key_F11);
    checkState(QWindow::FullScreen);
    if (app.platformName()=="offscreen") {
        press("minimizeButton");
        check(QTest::qWaitFor([&]{return window->visibility()==QWindow::Minimized;}));
        check(!grips->isVisible() && wood->x()==0);
        window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
        checkState(QWindow::FullScreen);
    }
    QTest::keyClick(window,Qt::Key_F11);
    checkState(QWindow::Maximized);
    press("maximizeButton");
    checkState(QWindow::Windowed);
    QTest::mouseDClick(window,Qt::LeftButton,{},QPoint(126,37));
    checkState(QWindow::Maximized);
    press("maximizeButton");
    checkState(QWindow::Windowed);
    // Wayland has no client-side unminimize request. Test that pair on QPA.
    if (app.platformName()=="offscreen") {
        press("minimizeButton");
        check(QTest::qWaitFor([&]{return window->visibility()==QWindow::Minimized;}));
        window->showNormal();
        checkState(QWindow::Windowed);
    }
    press("closeButton");
    check(QTest::qWaitFor([&]{return !window->isVisible();}));
}
