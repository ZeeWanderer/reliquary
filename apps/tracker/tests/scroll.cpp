#include "drawer.h"
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTest>
#include <QUuid>
#include <algorithm>
#include <cmath>

#define check(condition) do { if (!(condition)) qFatal("Scroll check failed at %d: %s",__LINE__,#condition); } while (false)

namespace {
QQuickItem *item(QObject *parent, const char *name)
{
    auto *result = parent->findChild<QQuickItem *>(name);
    check(result);
    return result;
}

QPoint center(QQuickItem *object)
{
    return object->mapToScene(object->boundingRect().center()).toPoint();
}

double offset(QQuickItem *pane) { return pane->property("offset").toDouble(); }
bool coasting(QQuickItem *pane) { return pane->property("coasting").toBool(); }

void checkEdges(QQuickItem *pane, bool above, bool below)
{
    auto *view = pane->property("view").value<QQuickItem *>();
    auto *upper = item(pane,"upperEdge"), *lower = item(pane,"lowerEdge");
    check(view && view->clip());
    check(upper->mapToItem(view,{0,0}).y()==0);
    check(lower->mapToItem(view,{0,0}).y()==view->height());
    check(upper->property("continues").toBool()==above);
    check(lower->property("continues").toBool()==below);
}

// A new sheet can have positive scroll travel before its focused field
// and column layout finish positioning the viewport on the first frame.
void waitForSheet(QQuickWindow *window)
{
    QSignalSpy frame(window,&QQuickWindow::frameSwapped);
    window->update();
    check(frame.wait(3000));
}

void settle(QQuickItem *pane, double expected)
{
    if (!QTest::qWaitFor([&]{return !coasting(pane) && std::abs(offset(pane)-expected)<0.001;},1500))
        qFatal("%s stopped at %.6f, expected %.6f",qPrintable(pane->objectName()),offset(pane),expected);
}
}

QQuickItem *visibleButton(QQuickItem *root, const QString &label);

void checkScrolling(QQuickWindow *window, Drawer &drawer)
{
    // Populate the temporary drawer at realistic scale without issuing 1,311 model resets.
    for (int i = 0; i < 1311; ++i) {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QJsonObject card{{"version",1},{"id",id},{"title",QString("Book %1").arg(i)},
                         {"kind","novel"},{"status","active"},{"progress","2"}};
        if (i==0) card["notes"] = QString("A line of text\n").repeated(100);
        QFile file(drawer.path()+"/cards/"+id+".json");
        check(file.open(QIODevice::WriteOnly));
        check(file.write(QJsonDocument(card).toJson())>0);
    }
    drawer.reload();
    check(drawer.rowCount()==1311);
    auto *pane = item(window,"catalogueScroll");
    auto *list = item(window,"catalogueList");
    auto *rail = item(pane,"scrollRail");
    auto *grip = item(rail,"scrollGrip");
    auto *detail = item(window,"detailScroll");
    check(QTest::qWaitFor([&]{return pane->property("travel").toDouble()>80000 && grip->isVisible();}));
    check(list->mapToScene({list->width(),0}).x()<rail->mapToScene({0,0}).x());
    check(grip->height()>=48 && grip->width()>=18);
    checkEdges(pane,false,true);
    const auto point = center(list);
    auto wheel = [&](QPoint pos, int angle, int pixels=0, Qt::ScrollPhase phase=Qt::NoScrollPhase) {
        QWheelEvent event(pos,window->mapToGlobal(pos),{0,pixels},{0,angle},
                          Qt::NoButton,Qt::NoModifier,phase,false);
        QCoreApplication::sendEvent(window,&event);
        check(event.isAccepted());
    };

    auto *hints = QGuiApplication::styleHints();
    const int lines = hints->wheelScrollLines();
    const double step = lines * 32.;
    qInfo() << QGuiApplication::platformName() << lines << "wheel lines," << step << "logical pixels per notch";
    check(lines>0);
    // KWin can supply simultaneous angle and pixel deltas. Count them once.
    wheel(list->mapToScene({list->width()-28,35}).toPoint(),-120,-15);
    check(coasting(pane));
    settle(pane,step);
    checkEdges(pane,true,true);
    for (int i=0; i<8; ++i) wheel(center(rail),-15,-2);
    settle(pane,step*2);
    for (int i=0; i<120; ++i) wheel(point,1);
    settle(pane,step);
    hints->setWheelScrollLines(1);
    wheel(point,-120);
    settle(pane,step+32);
    hints->setWheelScrollLines(lines);

    // A reversal starts at the visible offset. A finger takes over immediately.
    wheel(point,-120);
    check(QTest::qWaitFor([&]{return offset(pane)>step+32 && coasting(pane);}));
    const double turn = offset(pane);
    wheel(point,15,2);
    settle(pane,turn-step/8);
    wheel(point,-120);
    const double start = offset(pane);
    wheel(point,-32,-7,Qt::ScrollUpdate);
    check(!coasting(pane));
    settle(pane,start+7);
    wheel(point,-1,0,Qt::ScrollUpdate);
    wheel(point,0,0,Qt::ScrollEnd);
    wheel(point,0,3);
    settle(pane,start+4);

    // Grab off centre without jumping, then traverse the entire catalogue.
    const double before = offset(pane);
    const QPoint grab = grip->mapToScene({7,8}).toPoint();
    QTest::mousePress(window,Qt::LeftButton,{},grab);
    check(rail->property("pressed").toBool());
    settle(pane,before);
    const QPoint bottom = rail->mapToScene({9,rail->height()-2}).toPoint();
    QTest::mouseMove(window,bottom);
    QTest::mouseRelease(window,Qt::LeftButton,{},bottom);
    const double end = pane->property("travel").toDouble();
    settle(pane,end);
    check(list->property("atYEnd").toBool());
    checkEdges(pane,true,false);
    wheel(point,-120);
    wheel(point,15);
    settle(pane,end-step/8);
    QTest::mouseClick(window,Qt::LeftButton,{},center(rail));
    check(std::abs(offset(pane)/end-0.5)<0.002);
    // A second click halfway down Recent must hit the same card.
    waitForSheet(window);
    const auto middle = offset(pane);
    auto *rows = list->property("contentItem").value<QQuickItem *>();
    check(rows);
    QQuickItem *counter = nullptr;
    for (auto *row : rows->childItems()) {
        const auto y = row->mapToItem(list,row->boundingRect().center()).y();
        if (y<=list->height()/3 || y>=2*list->height()/3) continue;
        counter = row->findChild<QQuickItem *>("rowStep");
        if (counter) break;
    }
    check(counter);
    const QPoint target = center(counter);
    QTest::mouseClick(window,Qt::LeftButton,{},target);
    const auto id = drawer.current()["id"];
    const int selected = drawer.selected();
    check(drawer.selected()>500 && drawer.current()["progress"]=="3");
    waitForSheet(window);
    QTest::mouseClick(window,Qt::LeftButton,{},target);
    check(drawer.current()["id"]==id && drawer.current()["progress"]=="4");
    waitForSheet(window);
    // ListView rounds a fractional rail drag to logical pixels on selection.
    check(std::abs(offset(pane)-middle)<1 && center(counter)==target);
    QTest::mouseClick(window,Qt::LeftButton,{},center(item(window,"menuKey")));
    for (const auto &label : {"Archived cards","Back to catalogue"}) {
        waitForSheet(window);
        auto *key = visibleButton(window->contentItem(),label);
        check(key);
        QTest::mouseClick(window,Qt::LeftButton,{},center(key));
    }
    QTest::qWait(180);
    check(drawer.current()["id"]==id && drawer.selected()==selected && std::abs(offset(pane)-middle)<1);
    QTest::mouseClick(window,Qt::LeftButton,{},rail->mapToScene({9,1}).toPoint());
    settle(pane,0);
    drawer.selectRow(0);
    check(drawer.selected()==0 && drawer.current()["title"]=="Book 0");
    waitForSheet(window);

    // The folded tab shares the writing margin. Its exposed lip beyond
    // the sheet must handle both wheel input and dragging.
    auto *board = item(window,"clipboard");
    auto *notes = item(window,"cardNotes");
    auto *paper = item(board,"paperSheet");
    const auto paperRight = paper->mapToScene({paper->width(),0}).x();
    const auto writingWidth = notes->width();
    check(std::abs(paperRight - notes->mapToScene({writingWidth,0}).x() - 24) < 1);
    auto *edge = item(detail,"scrollRail");
    auto *tab = item(edge,"scrollGrip");
    check(QTest::qWaitFor([&]{return tab->isVisible();}));
    auto *heading = item(board,"headingRule"), *footer = item(board,"footerRule");
    check(heading->mapToItem(detail,{0,heading->height()}).y()==0);
    check(footer->mapToItem(detail,{0,0}).y()==detail->height());
    check(heading->width()==paper->width() && footer->width()==paper->width());
    checkEdges(detail,false,true);
    auto lip = [paperRight](QQuickItem *grip) {
        check(grip->isVisible());
        check(grip->mapToScene({0,0}).x() < paperRight);
        check(grip->mapToScene({grip->width(),0}).x() >= paperRight+5);
        return QPoint(qRound(paperRight+3),center(grip).y());
    };
    wheel(lip(tab),-120);
    settle(detail,step);
    checkEdges(detail,true,true);
    const auto capture = QCoreApplication::arguments().value(3);
    if (!capture.isEmpty()) {
        waitForSheet(window);
        check(window->grabWindow().save(capture+"-scroll.png"));
    }
    settle(pane,0);
    QTest::mousePress(window,Qt::LeftButton,{},lip(tab));
    check(edge->property("pressed").toBool());
    settle(detail,step);
    const QPoint last = edge->mapToScene({edge->width()/2,edge->height()-1}).toPoint();
    QTest::mouseMove(window,last);
    QTest::mouseRelease(window,Qt::LeftButton,{},last);
    settle(detail,detail->property("travel").toDouble());
    checkEdges(detail,true,false);
    QTest::mouseClick(window,Qt::LeftButton,{},edge->mapToScene({edge->width()/2,1}).toPoint());
    settle(detail,0);
    settle(pane,0);
    QTest::mouseClick(window,Qt::LeftButton,{},list->mapToScene({120,93}).toPoint());
    check(drawer.selected()==1);
    settle(detail,0);
    check(notes->width()==writingWidth);

    // A new filter cancels pending wheel movement and hides an idle grip.
    wheel(point,-120);
    item(window,"searchBox")->setProperty("text","Book 0");
    check(QTest::qWaitFor([&]{return drawer.rowCount()==1 && !grip->isVisible();}));
    settle(pane,0);
    checkEdges(pane,false,false);
    QTest::mouseDClick(window,Qt::LeftButton,{},list->mapToScene({120,30}).toPoint());
    auto *editor = item(window,"detailScroll");
    check(QTest::qWaitFor([&]{return editor->isVisible() && editor->property("travel").toDouble()>0;}));
    waitForSheet(window);
    wheel(center(editor),-120);
    settle(editor,std::min(step,editor->property("travel").toDouble()));
    settle(pane,0);
    QTest::keyClick(window,Qt::Key_Escape);

    QVariantList parts;
    for (int i=1; i<=12; ++i)
        parts << QVariantMap{{"id",QString::number(i)},{"role","season"},{"total",12},{"watched",0}};
    check(drawer.edit({{"title","Series"},{"kind","anime"},{"status","active"},{"parts",parts}},true));
    check(QMetaObject::invokeMethod(board,"parts"));
    auto *releases = item(board,"partsScroll");
    auto *partsTab = item(releases,"scrollGrip");
    check(QTest::qWaitFor([&]{return partsTab->isVisible();}));
    waitForSheet(window);
    auto *partRows = releases->property("view").value<QQuickItem *>();
    check(partRows && std::abs(partRows->width()-writingWidth)<1);
    wheel(lip(partsTab),-120);
    settle(releases,step);
    checkEdges(releases,true,true);
    if (!capture.isEmpty()) {
        waitForSheet(window);
        check(window->grabWindow().save(capture+"-parts.png"));
    }
}
