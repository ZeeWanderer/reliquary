#include "drawer.h"
#include "account.h"
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#define check(condition) do { if (!(condition)) qFatal("Tab check failed at %d: %s",__LINE__,#condition); } while (false)

QQuickItem *visibleButton(QQuickItem *root, const QString &label)
{
    if (!root->isVisible()) return nullptr;
    if (root->property("text").toString()==label && root->property("down").isValid()) return root;
    for (auto *child : root->childItems())
        if (auto *found = visibleButton(child,label)) return found;
    return nullptr;
}
namespace {
void addSamples(Drawer &drawer)
{
    for (const auto &kind : {"series","novel","manga","movie","anime"}) {
        QVariantMap card{{"kind",kind},{"title",QString("Example ")+kind},{"status","active"}};
        if (card["kind"]=="anime") {
            QVariantList parts;
            for (const auto &id : {"8","9"})
                parts << QVariantMap{{"id",id},{"role","season"},{"total",12},{"watched",0}};
            card["parts"] = parts;
        }
        check(drawer.edit(card,true));
    }
}
}

void checkTabs(QQuickWindow *window, Drawer &drawer)
{
    drawer.reload();
    if (!drawer.total()) addSamples(drawer);
    auto find = [&](QString label) {return visibleButton(window->contentItem(),label);};
    auto click = [&](QString label) {
        auto *key = find(label);
        if (!key) qFatal("Missing button: %s",qPrintable(label));
        QTest::mouseClick(window,Qt::LeftButton,{},key->mapToScene(key->boundingRect().center()).toPoint());
        qInfo() << label << drawer.rowCount() << drawer.current()["kind"].toString();
    };
    auto checkJoin = [&](const QString &raised, const QString &lowered) {
        auto *strip = window->findChild<QQuickItem *>("filterStrip");
        check(strip);
        const auto frame = window->grabWindow();
        const auto scale = window->devicePixelRatio();
        const int top = qRound(strip->mapToScene({0,0}).y()*scale);
        // The top rule stays visible behind the other tabs. Sample its
        // full depth so a single leftover pixel at fractional DPI fails.
        auto joined = [&](QQuickItem *tab) {
            const int x = qRound(tab->mapToScene(tab->boundingRect().center()).x()*scale);
            for (int y=top; y<top+2*scale; ++y)
                if (frame.pixelColor(x,y).green()<200) return false;
            return true;
        };
        check(joined(find(raised)) && !joined(find(lowered)));
    };
    const auto totals = drawer.kindCounts();
    const int total = drawer.total();
    auto expectKind = [&](QString kind) {
        check(drawer.rowCount()==totals.value(kind).toInt());
        check(drawer.current().isEmpty());
        auto *list = window->findChild<QQuickItem *>("catalogueList");
        check(list && QTest::qWaitFor([&]{
            return list->property("count").toInt()==drawer.rowCount() &&
                   list->property("currentIndex").toInt()==-1;
        }));
    };
    check(drawer.rowCount()==total && totals.size()==5);
    check(!find("Compare AniList…"));
    click("Anime");
    expectKind("anime");
    check(QTest::qWaitFor([&]{return find("Anime")->y()==0 && find("All media")->y()==6;}));
    checkJoin("Anime","All media");
    const int review = drawer.reviews();
    check(review>0 && find("Compare AniList…"));
    click(QString("Review  %1").arg(review));
    check(drawer.rowCount()==review);
    click("Novels");
    expectKind("novel");
    click("New releases");
    click("Series");
    expectKind("series");
    check(!find("Compare AniList…"));
    drawer.selectRow(0);
    const auto selected = drawer.current()["id"];
    click("Anime");
    check(drawer.selected()==-1);
    click("Series");
    check(drawer.current()["id"]==selected);
    auto *search = window->findChild<QQuickItem *>("searchBox");
    search->setProperty("text","no such sample 876123");
    check(QTest::qWaitFor([&]{ return drawer.selected()<0; }));
    search->setProperty("text","");
    check(QTest::qWaitFor([&]{ return drawer.current()["id"]==selected; }));
    QTest::keyClick(window,Qt::Key_N,Qt::ControlModifier);
    check(window->property("writing").toBool());
    check(window->findChild<QQuickItem *>("cardImdb")->isVisible());
    check(window->findChild<QQuickItem *>("cardProgress")->property("placeholderText")=="S01E02");
    check(!window->findChild<QQuickItem *>("cardAniList")->isVisible());
    QTest::keyClick(window,Qt::Key_Escape);
    check(!window->property("writing").toBool() && drawer.current()["id"]==selected);
    QTest::keyClick(window,Qt::Key_Escape);
    expectKind("series");
    click("On hold");
    click("Movies");
    expectKind("movie");
    click("Manga");
    expectKind("manga");
    click("All media");
    check(drawer.rowCount()==total);
    check(QTest::qWaitFor([&]{return find("All media")->y()==0 && find("Manga")->y()==6;}));
    checkJoin("All media","Anime");

    auto *close = window->findChild<QQuickItem *>("closeButton");
    check(close);
    auto *hint = close->findChild<QObject *>("cardHint");
    check(hint);
    QTest::mouseMove(window,close->mapToScene(close->boundingRect().center()).toPoint());
    check(QTest::qWaitFor([&]{return hint->property("visible").toBool();}));
    auto *label = hint->property("contentItem").value<QQuickItem *>();
    check(label && label->window()==window && label->property("text")=="Close");
    check(window->contentItem()->boundingRect().contains(label->mapRectToScene(label->boundingRect())));
    QTest::mouseMove(window,{100,40});
    check(QTest::qWaitFor([&]{return !hint->property("visible").toBool();}));
}

void checkComparison(QQuickWindow *window, Drawer &drawer, Account &account, const QString &capture)
{
    auto click = [&](const QString &label) {
        auto *target = visibleButton(window->contentItem(),label);
        if (!target || !target->isEnabled()) qFatal("Unavailable button %s",qPrintable(label));
        QTest::mouseClick(window,Qt::LeftButton,{},target->mapToScene(target->boundingRect().center()).toPoint());
    };
    auto shot = [&](const QString &name) {
        QTest::qWait(100);
        if (!capture.isEmpty()) check(window->grabWindow().save(capture+"-"+name+".png"));
    };
    if (!capture.isEmpty()) window->resize(1220,778);
    drawer.reload();
    QVariantList parts{QVariantMap{{"id","1"},{"role","season"},{"total",12},{"watched",0}}};
    check(drawer.edit({{"title","The Glass Airship"},{"kind","anime"},{"parts",parts},
                       {"progress","S1E2"},{"status","planned"}},true));
    const auto linked = drawer.current()["id"].toString();
    QVariantList split{QVariantMap{{"id","20"},{"role","season"},{"total",11},{"watched",0}},
                       QVariantMap{{"id","2"},{"role","cour"},{"total",12},{"watched",0}}};
    check(drawer.edit({{"title","Night Ferry"},{"kind","anime"},{"status","active"},{"progress","S1E10"},
                       {"parts",split},{"partsReviewed",true}},true));
    QTest::qWait(100);
    click("Anime");
    QTest::qWait(150);
    click("Compare AniList…");
    auto *dialog = window->findChild<QObject *>("comparison");
    auto *list = window->findChild<QQuickItem *>("comparisonList");
    auto *username = window->findChild<QQuickItem *>("aniUsername");
    check(dialog && list && username && QTest::qWaitFor([&]{return username->hasActiveFocus();}));
    shot("entry");
    check(!visibleButton(window->contentItem(),"Read lists")->isEnabled());
    account.compareFile(QUrl::fromLocalFile(drawer.path()+"/absent.json"));
    check(QTest::qWaitFor([&]{return account.failed();}) && window->findChild<QQuickItem *>("comparisonStatus")->isVisible());
    shot("error");
    username->setProperty("text","reader");
    click("Read lists");
    check(account.running() && !account.failed());
    shot("reading");
    click("Cancel");
    check(!account.running() && dialog->property("visible").toBool());
    click("Read lists");
    check(QTest::qWaitFor([&]{return list->property("count").toInt()==8;},6000));
    shot("results");
    const auto second = dialog->property("results").toList().at(1).toMap();
    check(second["remote"]==5 && second["remotePosition"]=="S1E16" && second["localProgress"]=="S1E10");
    check(!account.failed() && !account.running());
    window->resize(window->minimumSize());
    shot("compact");
    check(dialog->property("height").toReal()<window->height());
    check(list->height()>100 && list->property("contentHeight").toReal()>list->height());
    auto *review = window->findChild<QQuickItem *>("comparisonScroll");
    check(review);
    auto *tab = review->findChild<QQuickItem *>("scrollGrip");
    check(tab && tab->isVisible());
    QTest::wheelEvent(window,tab->mapToScene({tab->width()-3,tab->height()/2}).toPoint(),{0,-120});
    check(QTest::qWaitFor([&]{return review->property("offset").toReal()>1;}));
    check(QMetaObject::invokeMethod(review,"home"));
    QTest::qWait(60);
    // The comparison remains usable while editing. Only the offer for
    // the original card must be protected from a competing write.
    QTest::keyClick(window,Qt::Key_Escape);
    drawer.selectCard(linked);
    QTest::qWait(60);
    click("Edit card");
    auto *title = window->findChild<QQuickItem *>("cardTitle");
    check(title && title->hasActiveFocus());
    title->setProperty("text","New title");
    click("Compare AniList…");
    check(QTest::qWaitFor([&]{return visibleButton(window->contentItem(),"Draft open")!=nullptr;}));
    check(!visibleButton(window->contentItem(),"Draft open")->isEnabled());
    check(visibleButton(window->contentItem(),"Add card")->isEnabled());
    QTest::keyClick(window,Qt::Key_Escape);
    check(window->property("hasChanges").toBool() && title->property("text")=="New title");
    click("Cancel");
    click("Compare AniList…");
    QTest::qWait(60);
    click("Use status");
    click("Keep furthest");
    check(QTest::qWaitFor([&]{return list->property("count").toInt()==7;}));
    check(drawer.current()["status"]=="active" && drawer.current()["progress"]=="S1E4");
    QTest::qWait(80);
    click("Add card");
    check(drawer.total()==3 && list->property("count").toInt()==6);
    QTest::qWait(80);
    click("Add card");
    check(drawer.total()==3 && list->property("count").toInt()==6);
    QTest::keyClick(window,Qt::Key_Escape);
    check(!dialog->property("visible").toBool());
}
