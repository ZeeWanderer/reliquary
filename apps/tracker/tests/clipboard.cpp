#include "drawer.h"
#include "account.h"
#include <QQmlApplicationEngine>
#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QFileInfo>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>

#define check(condition) do { if (!(condition)) qFatal("Clipboard check failed at %d: %s",__LINE__,#condition); } while (false)

QQuickItem *visibleButton(QQuickItem *root, const QString &label);

class LinkTarget final : public QObject {
    Q_OBJECT
public:
    QUrl last;
public slots:
    void opened(const QUrl &url) { last=url; }
};

void checkClipboard(QQuickWindow *window, Drawer &drawer)
{
    auto item = [window](const char *name) {
        auto *result = window->findChild<QQuickItem *>(name);
        if (!result) qFatal("No item %s",name);
        return result;
    };
    const auto capture = QCoreApplication::arguments().value(3);
    auto snapshot = [&](const QString &name) {
        if (capture.isEmpty()) return;
        QTest::qWait(80);
        check(window->grabWindow().save(capture+name+".png"));
    };
    auto click = [window](QQuickItem *key,Qt::MouseButton button = Qt::LeftButton) {
        check(key);
        // Saving a draft or opening a menu changes the next target's geometry.
        QSignalSpy rendered(window,&QQuickWindow::frameSwapped);
        window->update();
        check(QTest::qWaitFor([&]{return !rendered.isEmpty();}));
        if (!key->isVisible() || !key->isEnabled())
            qFatal("Unavailable control %s %s",qPrintable(key->objectName()),qPrintable(key->property("text").toString()));
        QTest::mouseClick(window,button,{},key->mapToScene(key->boundingRect().center()).toPoint());
    };
    auto clickText = [window,click](QString text) {
        auto *key = visibleButton(window->contentItem(),text);
        if (!key) qFatal("No visible button %s",qPrintable(text));
        click(key);
    };
    auto writing = [window] {return window->property("writing").toBool();};
    auto *title = item("cardTitle");
    auto *notes = item("cardNotes");
    auto *menu = item("menuKey");
    auto *create = item("newCardButton");
    auto *list = item("catalogueList");
    check(create->height()==menu->height());
    for (auto *key : {create,menu}) {
        check(key->property("legend").isValid() && !key->property("legend").toBool());
        check(!key->findChild<QQuickItem *>("paperImpression"));
    }
    // On Wayland the first exposed frame can precede keyboard activation.
    check(QTest::qWaitForWindowActive(window));
    drawer.reload();
    click(create);
    check(writing() && title->hasActiveFocus());
    QTest::keyClick(window,Qt::Key_B);
    check(title->property("text")=="b");
    title->setProperty("text","By Lantern Light");
    // Live appearance changes must leave a partly written sheet intact.
    title->setProperty("cursorPosition",4);
    const auto bounds=title->mapRectToScene(title->boundingRect());
    const auto ink=title->property("color").value<QColor>();
    QTest::keyClick(window,Qt::Key_Comma,Qt::ControlModifier);
    auto *appearance=window->findChild<QQuickWindow *>("preferences");
    check(appearance && QTest::qWaitForWindowActive(appearance));
    auto *carbon=visibleButton(appearance->contentItem(),"Carbon");
    auto *classic=visibleButton(appearance->contentItem(),"Classic");
    check(carbon && classic);
    for (int i=0; i<100; ++i) {
        check(QMetaObject::invokeMethod(i%2 ? classic : carbon,"click"));
        check((title->property("color").value<QColor>()==ink)==bool(i%2));
    }
    check(QMetaObject::invokeMethod(carbon,"click"));
    snapshot("-carbon-draft");
    check(writing() && title->mapRectToScene(title->boundingRect())==bounds);
    QTest::keyClick(appearance,Qt::Key_Escape);
    check(QTest::qWaitForWindowActive(window));
    check(item("cardTitle")==title && title->property("cursorPosition")==4);
    check(title->property("text")=="By Lantern Light" && title->property("color").value<QColor>()==ink);
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier);
    check(!writing() && drawer.current()["title"]=="By Lantern Light");
    click(item("progressLabel"));
    auto *mark = item("cardProgress");
    check(writing() && mark->hasActiveFocus());
    mark->setProperty("text","12.4");
    QTest::keyClick(window,Qt::Key_Return);
    check(!writing() && drawer.current()["progress"]=="12.4");

    auto *row = list->property("currentItem").value<QQuickItem *>();
    check(row);
    auto *plus = row->findChild<QQuickItem *>("rowStep");
    check(plus);
    check(plus->property("symbol")=="advance");
    for (auto *key : {plus,item("cardStep"),visibleButton(window->contentItem(),"Edit card")}) {
        check(key && key->findChild<QQuickItem *>("paperImpression"));
        check(!key->property("legend").isValid());
    }
    click(plus);
    check(drawer.current()["progress"]=="12.5");
    click(plus,Qt::RightButton);
    auto *context = window->findChild<QObject *>("rowMenu");
    check(drawer.current()["progress"]=="12.4" && context && !context->property("visible").toBool());
    click(item("cardStep"),Qt::RightButton);
    check(drawer.current()["progress"]=="12.3");
    click(item("cardStep"));
    check(drawer.current()["progress"]=="12.4");
    QTest::qWait(50);
    snapshot("-read");
    const auto originalHeight = notes->height();
    const auto notesAt = notes->mapToScene({0,0});
    const auto markAt = mark->mapToScene({0,0});
    click(notes);
    check(writing() && notes->hasActiveFocus());
    QTest::qWait(50);
    snapshot("-edit");
    check(notes->mapToScene({0,0})==notesAt && mark->mapToScene({0,0})==markAt);
    check(!item("cardAniList")->isVisible());
    const auto before = drawer.current()["updated"];
    // Pressing printed text must not displace its baseline or its frame.
    auto *save = visibleButton(window->contentItem(),"Save card");
    check(save);
    auto *caption = save->property("contentItem").value<QQuickItem *>();
    check(caption);
    const auto baseline = [&]{return caption->mapToScene({0,caption->baselineOffset()});};
    const auto resting = baseline();
    const auto savePoint = save->mapToScene(save->boundingRect().center()).toPoint();
    QTest::mousePress(window,Qt::LeftButton,{},savePoint);
    check(save->property("down").toBool() && resting==baseline());
    QTest::mouseRelease(window,Qt::LeftButton,{},savePoint);
    check(!writing() && drawer.current()["updated"]==before);
    click(notes);
    const auto body = QString("A line written on the paper.\n").repeated(60);
    notes->setProperty("text",body);
    notes->setProperty("cursorPosition",body.size());
    auto *scroll = item("detailScroll");
    check(QTest::qWaitFor([&]{return notes->height()>originalHeight*10 && scroll->property("offset").toDouble()>0;}));
    snapshot("-long-note");
    auto reactivate = [&](bool updated) {
        check(QMetaObject::invokeMethod(window,"activatedFromDesktop",Q_ARG(QVariant,QString{}),Q_ARG(QVariant,updated)));
        check(notes->property("text").toString()==body && writing());
    };
    reactivate(false);
    auto *notice = item("noticeText");
    check(!notice->isVisible());
    reactivate(true);
    check(notice->isVisible() && notice->property("text").toString().contains("reopen Tracker"));
    clickText("Save card");
    check(scroll->property("offset").toDouble()>0);
    drawer.reload();
    check(drawer.current()["notes"]==body);
    check(QMetaObject::invokeMethod(scroll,"home"));
    QTest::qWait(50);
    click(title);
    title->setProperty("text","Discard");
    QTest::keyClick(window,Qt::Key_Escape);
    check(!writing() && title->property("text")=="By Lantern Light");
    QTest::qWait(50);
    clickText("+  Add link");
    auto *links = item("cardLinks");
    check(writing() && links->hasActiveFocus());
    links->setProperty("text","https://www.royalroad.com/fiction/123");
    QTest::qWait(50);
    clickText("Done");
    check(!links->isVisible() && item("linkPreview")->isVisible());
    const auto preview = item("linkPreview")->property("sites").toList();
    check(preview.size()==1 && preview[0].toMap()["name"]=="Royal Road");
    check(drawer.current()["links"].toList().isEmpty());
    clickText("Save card");
    check(drawer.current()["sites"].toList()==preview);

    auto choose = [&](const QString &kind) {
        auto *selector = item("cardType");
        auto *types = window->findChild<QObject *>("cardTypes");
        check(types && !types->property("visible").toBool());
        click(selector);
        check(QTest::qWaitFor([&]{return types->property("opened").toBool();}));
        auto *menuList = types->property("contentItem").value<QQuickItem *>();
        check(menuList);
        auto *entries = menuList->property("contentItem").value<QQuickItem *>();
        check(entries);
        for (auto *entry : entries->childItems()) {
            if (entry->property("modelData").toString()!=kind) continue;
            click(entry);
            if (!QTest::qWaitFor([&]{return !types->property("visible").toBool();}) || selector->property("text")!=kind)
                qFatal("Could not select %s from the media type menu",qPrintable(kind));
            return;
        }
        qFatal("Missing media type");
    };
    click(create);
    QTest::qWait(50);
    auto *imdb = item("cardImdb");
    auto *types = window->findChild<QObject *>("cardTypes");
    click(item("cardType"));
    check(types && types->property("visible").toBool());
    click(item("cardType"));
    check(!types->property("visible").toBool() && writing());
    click(item("cardType"));
    QTest::keyClick(window,Qt::Key_Escape);
    check(!types->property("visible").toBool() && writing());
    check(item("cardAuthor")->isVisible() && !imdb->isVisible());
    clickText("Save card");
    check(writing() && title->hasActiveFocus() && item("draftError")->isVisible());
    title->setProperty("text","Night Ferry");
    mark->setProperty("text","21.5");
    choose("movie");
    check(!mark->isVisible() && item("cardYear")->isVisible() && imdb->isVisible());
    choose("series");
    check(!item("cardAuthor")->isVisible() && !item("cardTmdb")->isVisible() && !item("cardYear")->isVisible());
    check(mark->property("text")=="" && title->property("text")=="Night Ferry");
    QTest::keyClick(window,Qt::Key_Return);
    check(mark->hasActiveFocus());
    mark->setProperty("text","S01");
    clickText("Save card");
    check(writing() && mark->hasActiveFocus() && item("draftError")->isVisible());
    mark->setProperty("text","S01E02");
    QTest::keyClick(window,Qt::Key_Return);
    check(writing() && imdb->hasActiveFocus());
    choose("anime");
    check(item("cardAniList")->isVisible() && imdb->isVisible());
    item("cardAniList")->setProperty("text","https://anilist.co/anime/12/Example");
    choose("manga");
    check(item("cardAniList")->property("text")=="" && !imdb->isVisible());
    choose("novel");
    check(mark->property("text")=="21.5");
    choose("series");
    check(mark->property("text")=="S01E02");
    imdb->setProperty("text","https://example.org/title/tt1234567");
    clickText("Save card");
    check(writing() && imdb->hasActiveFocus() && !item("draftError")->property("text").toString().isEmpty());
    imdb->setProperty("text","https://www.imdb.com/title/tt1234567/");
    title->forceActiveFocus();
    QTest::qWait(60);
    check(!item("draftError")->isVisible());
    if (!capture.isEmpty()) check(window->grabWindow().save(capture));
    clickText("Save card");
    check(!writing() && drawer.current()["imdb"]=="tt1234567" && drawer.current()["progress"]=="S01E02");
    check(drawer.current()["canRefresh"].toBool() && !drawer.current().contains("tmdb"));
    check(!drawer.current().contains("parts") && !drawer.current().contains("year"));
    QTest::keyClick(window,Qt::Key_N,Qt::ControlModifier);
    QTest::qWait(50);
    choose("series");
    title->setProperty("text","Duplicate");
    imdb->setProperty("text","tt1234567");
    clickText("Save card");
    check(writing() && imdb->hasActiveFocus() && item("draftError")->property("text").toString().contains("Night Ferry"));
    QTest::keyClick(window,Qt::Key_Escape);
    check(!writing() && drawer.current()["title"]=="Night Ferry" && drawer.total()==2);
    QTest::qWait(80);
    QTest::mouseClick(window,Qt::RightButton,{},list->mapToScene({120,95}).toPoint());
    check(context && QTest::qWaitFor([&]{return context->property("visible").toBool();}));
    snapshot("-context");
    check(drawer.current()["title"]=="By Lantern Light");
    check(visibleButton(window->contentItem(),"Open Royal Road") && !visibleButton(window->contentItem(),"Open link"));
    QTest::qWait(40);
    click(item("editRow"));
    check(writing() && title->property("text")=="By Lantern Light");
    clickText("Cancel");
    click(menu);
    auto *commands = window->findChild<QObject *>("catalogueMenu");
    check(commands && commands->property("visible").toBool());
    click(menu);
    check(!commands->property("visible").toBool());
    click(menu);
    QTest::qWait(40);
    auto *content = commands->property("contentItem").value<QQuickItem *>();
    check(content && content->mapToScene({0,0}).y()>=menu->mapToScene({0,menu->height()}).y());
    clickText("Settings…");
    QTest::qWait(40);
    auto *settings = window->findChild<QQuickWindow *>("preferences");
    check(settings && settings!=window && settings->isVisible() && settings->transientParent()==window);
    auto setting = [&](QString label) {
        QTest::qWait(40);
        auto *button = visibleButton(settings->contentItem(),label);
        if (!button) qFatal("No setting %s",qPrintable(label));
        QTest::mouseClick(settings,Qt::LeftButton,{},button->mapToScene(button->boundingRect().center()).toPoint());
    };
    setting("Providers");
    QTest::qWait(50);
    auto *key = item("tmdbKey");
    check(key->hasActiveFocus() && key->property("echoMode").toInt()!=0);
    key->setProperty("text","sample-key");
    setting("Save");
    check(drawer.tmdbConfigured() && key->property("text").toString().isEmpty());
    auto file = QFileInfo(QSettings("tracker","tracker").fileName()).dir().filePath("tmdb.key");
    check(!file.startsWith(drawer.path()) && QFileInfo(file).isFile());
    check(!(QFileInfo(file).permissions() & (QFile::ReadOther|QFile::ReadGroup)));
    check(QTest::qWaitForWindowActive(window));
    QTest::keyClick(window,Qt::Key_Comma,Qt::ControlModifier);
    QTest::qWait(40);
    check(QTest::qWaitForWindowActive(settings));
    setting("Remove key");
    setting("Save");
    check(!drawer.tmdbConfigured());
    drawer.selectRow(0);
    drawer.refresh();
    QTest::qWait(40);
    check(key->hasActiveFocus());
    key->setProperty("text","sample-key");
    setting("Save and refresh");
    check(QTest::qWaitFor([&]{return !drawer.busy() && drawer.current()["available"]=="S02E04";}));
    check(drawer.current()["tmdb"]=="32");
    check(QTest::qWaitForWindowActive(window));
    clickText("Edit links");
    check(imdb->isVisible() && !item("cardTmdb")->isVisible());
    imdb->setProperty("text","https://m.imdb.com/title/tt7654321/?ref_=example");
    clickText("Save card");
    check(drawer.current()["imdb"]=="tt7654321" && !drawer.current().contains("tmdb"));
    check(drawer.current()["available"].toString().isEmpty() && drawer.current()["progress"]=="S01E02");
    check(drawer.saveTmdbKey(""));

    clickText("Archive");
    check(drawer.total()==1 && drawer.archivedCounts()["series"]==1);
    check(drawer.current().isEmpty() && !visibleButton(window->contentItem(),"Archive"));
    clickText("Novels");
    drawer.selectRow(0);
    const auto selected = drawer.current()["id"];
    item("searchBox")->setProperty("text","Lantern");
    QTest::qWait(150);
    click(menu);
    clickText("Archived cards");
    check(drawer.current().isEmpty());
    drawer.selectRow(0);
    check(drawer.current()["title"]=="Night Ferry" && !item("cardStep")->isVisible());
    clickText("Novels");
    check(!drawer.rowCount());
    snapshot("-empty");
    clickText("Clear filters");
    check(drawer.current()["archived"].toBool());
    snapshot("-archive");
    click(list->property("currentItem").value<QQuickItem *>(),Qt::RightButton);
    check(QTest::qWaitFor([&]{return context->property("opened").toBool();}));
    check(!visibleButton(window->contentItem(),"Set status") && visibleButton(window->contentItem(),"Open IMDb"));
    QTest::keyClick(window,Qt::Key_Escape);
    clickText("Restore");
    check(drawer.total()==2 && !drawer.rowCount());
    clickText("Back to catalogue");
    check(drawer.rowCount()==1 && drawer.current()["id"]==selected);
    check(item("searchBox")->property("text")=="Lantern");

    // If the first click removes a planned card, the next plus at the
    // very same screen position now belongs to a different card.
    for (const auto *name : {"One","Two"})
        check(drawer.edit({{"title",name},{"kind","novel"},{"status","planned"}},true));
    clickText("Planned");
    check(drawer.rowCount()==2);
    QTest::qWait(80);
    drawer.selectRow(0);
    row = list->property("currentItem").value<QQuickItem *>();
    check(row);
    plus = row->findChild<QQuickItem *>("rowStep");
    check(plus);
    const auto point = plus->mapToScene(plus->boundingRect().center()).toPoint();
    click(plus);
    check(drawer.rowCount()==1);
    QTest::qWait(55);
    QTest::mouseClick(window,Qt::LeftButton,{},point);
    check(drawer.rowCount()==1 && drawer.current().isEmpty());
    check(drawer.member(drawer.rowId(0))["status"]=="planned");

    // A named second season keeps its title for accessibility and its
    // own URL in both menus, regardless of the order of the other links.
    LinkTarget target;
    QDesktopServices::setUrlHandler("https",&target,"opened");
    const QVariantList seasons{
        QVariantMap{{"id","10001"},{"role","season"},{"total",12},{"watched",12}},
        QVariantMap{{"id","10002"},{"role","season"},{"total",12},{"watched",4},{"name","Return to Port"}}};
    const QStringList addresses{"https://youtube.com/","https://patreon.com/","https://glassairship.example/"};
    check(drawer.edit({{"title","The Glass Airship"},{"status","active"},{"kind","anime"},{"year","2025"},
                       {"links",addresses},{"imdb","tt0000001"},{"tmdb","24680"},{"author","Studio Aster"},
                       {"trackParts",true},{"parts",seasons},{"notes","Watch the winter special after episode six."}},true));
    auto *sheet = item("linkPreview");
    auto stamp = [&](QString label) {
        auto *button = visibleButton(sheet,label);
        if (!button) qFatal("Missing stamp %s",qPrintable(label));
        return button;
    };
    check(QTest::qWaitFor([&]{return visibleButton(sheet,"AniList · Return to Port")!=nullptr;}));
    check(!stamp("YouTube")->property("builtIn").toBool() && stamp("IMDb")->property("builtIn").toBool());
    snapshot("-stamps");
    click(stamp("AniList · Return to Port"));
    check(target.last==QUrl("https://anilist.co/anime/10002"));
    auto openRow = [&] {
        check(QTest::qWaitFor([&]{return list->property("currentItem").value<QQuickItem *>()!=nullptr;}));
        click(list->property("currentItem").value<QQuickItem *>(),Qt::RightButton);
        check(QTest::qWaitFor([&]{return context->property("opened").toBool();}));
    };
    auto branch = [&](const QString &title) {
        clickText(title);
        check(QTest::qWaitFor([&]{return visibleButton(window->contentItem(),"AniList · S2")!=nullptr;}));
    };
    openRow();
    branch("Open link");
    snapshot("-open");
    QTest::keyClick(window,Qt::Key_Escape);
    check(context->property("visible").toBool() && drawer.suspended());
    branch("Open link");
    clickText("AniList · S1");
    check(target.last==QUrl("https://anilist.co/anime/10001"));
    check(QTest::qWaitFor([&]{return !drawer.suspended();}));
    if (QGuiApplication::platformName()=="offscreen") {
        openRow();
        branch("Copy");
        snapshot("-copy");
        clickText("AniList · S2");
        check(QGuiApplication::clipboard()->text()=="https://anilist.co/anime/10002");
        click(stamp("YouTube"),Qt::RightButton);
        clickText("Copy address");
        check(QGuiApplication::clipboard()->text()==addresses.first());
    }
    QDesktopServices::unsetUrlHandler("https");
    openRow();
    clickText("Set status");
    auto *states = window->findChild<QObject *>("rowStatus");
    check(states && QTest::qWaitFor([&]{return states->property("opened").toBool();}));
    click(visibleButton(states->property("contentItem").value<QQuickItem *>(),"On hold"));
    check(drawer.current()["status"]=="on-hold");
    check(drawer.edit({{"title","No links"},{"kind","novel"},{"status","active"}},true));
    openRow();
    check(!visibleButton(window->contentItem(),"Open link"));
    QTest::keyClick(window,Qt::Key_Escape);

    auto changed = [window] {return window->property("hasChanges").toBool();};
    auto draftsOnly = [window] {return window->property("showingDrafts").toBool();};
    auto *drafts = item("draftsKey");
    auto currentRow = [&] {
        return list->property("currentItem").value<QQuickItem *>();
    };
    auto clickRow = [&](int index) {
        check(currentRow());
        QTest::mouseClick(window,Qt::LeftButton,{},list->mapToScene({110,(index+0.5)*currentRow()->height()}).toPoint());
    };
    // An unchanged field, reverted text, blank new card and untouched Parts
    // should all yield to an ordinary click without a detour through Cancel.
    QTest::qWait(50);
    check(drawer.selected()==0);
    const auto origin = drawer.current()["id"].toString();
    click(title);
    check(writing() && !changed() && create->isEnabled());
    clickRow(1);
    check(!writing() && drawer.selected()==1 && title->property("text")=="The Glass Airship");
    click(title);
    QTest::keyClick(window,Qt::Key_X);
    check(changed());
    QTest::keyClick(window,Qt::Key_Z,Qt::ControlModifier);
    check(!changed());
    clickRow(0);
    check(!writing() && drawer.current()["id"]==origin);
    click(create);
    check(writing() && !changed());
    choose("series");
    mark->setProperty("text","S2E1");
    choose("novel");
    check(changed());
    choose("series");
    check(mark->property("text")=="S2E1");
    mark->setProperty("text","");
    choose("novel");
    check(!changed());
    clickRow(1);
    check(!writing() && drawer.selected()==1);
    clickText("2 parts  ›");
    check(writing() && !changed());
    clickRow(0);
    check(!writing() && drawer.current()["id"]==origin);

    click(title);
    title->setProperty("text","Last light");
    check(changed() && create->isEnabled() && !currentRow()->findChild<QQuickItem *>("rowStep")->isEnabled());
    openRow();
    check(!visibleButton(window->contentItem(),"Archive card")->isEnabled());
    check(!visibleButton(window->contentItem(),"Advance progress")->isEnabled());
    QTest::keyClick(window,Qt::Key_Escape);
    QTest::keyClick(window,Qt::Key_Plus);
    check(changed() && drawer.current()["progress"].toString().isEmpty());
    QTest::keyClick(window,Qt::Key_Down);
    check(!writing() && drawer.selected()==1 && title->isVisible());
    click(title);
    title->setProperty("text","Another voyage");
    check(changed() && drafts->property("text")=="Drafts  2");
    snapshot("-two-edits");
    click(drafts);
    check(draftsOnly() && list->property("count").toInt()==2);
    title->setProperty("text","The Glass Airship");
    check(QTest::qWaitFor([&]{ return list->property("count").toInt()==1; }));
    title->setProperty("text","Another voyage");
    check(QTest::qWaitFor([&]{ return list->property("count").toInt()==2; }));
    click(drafts);
    check(!draftsOnly() && title->property("text")=="Another voyage");
    clickRow(0);
    check(changed() && drawer.current()["id"]==origin && title->property("text")=="Last light");
    clickRow(1);
    check(changed() && title->property("text")=="Another voyage");
    clickText("Cancel");
    check(!writing() && drafts->property("text")=="Drafts  1");
    clickRow(0);
    check(changed() && title->property("text")=="Last light");
    click(menu);
    check(visibleButton(window->contentItem(),"Reload from disk")->isEnabled());
    clickText("Settings…");
    check(QTest::qWaitFor([&]{return QGuiApplication::focusWindow()==settings && key->hasActiveFocus();}));
    QTest::keyClick(settings,Qt::Key_Escape);
    check(QTest::qWaitForWindowActive(window));
    check(changed() && drawer.suspended() && !settings->isVisible());
    QTest::keyClick(window,Qt::Key_F,Qt::ControlModifier);
    auto *search = item("searchBox");
    check(search->hasActiveFocus());
    search->setProperty("text","Airship");
    check(QTest::qWaitFor([&]{return drawer.rowCount()==1 && !currentRow();}));
    drawer.selectRow(0);
    check(changed() && title->property("text")=="Last light");
    click(currentRow()->findChild<QQuickItem *>("rowStep"));
    check(drawer.current()["position"]=="S2E5" && changed());
    snapshot("-filtered-draft");
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier);
    check(!writing() && drawer.current()["title"]=="The Glass Airship" && drawer.rowCount()==1);
    click(item("clearSearchButton"));
    check(QTest::qWaitFor([&]{return drawer.rowCount()==drawer.total();}));
    drawer.selectCard(origin);
    check(drawer.current()["title"]=="Last light" && title->property("text")=="Last light");

    clickText("Anime");
    drawer.selectRow(0);
    clickText("2 parts  ›");
    clickText("↓");
    check(changed());
    clickText("Cancel");
    clickText("2 parts  ›");
    clickText("+  Release");
    check(changed());
    clickText("Novels");
    check(!writing() && drafts->isEnabled());
    drawer.selectCard(origin);
    check(!writing() && drawer.current()["kind"]=="novel");
    click(drafts);
    check(draftsOnly() && changed() && item("partsScroll")->isVisible());
    clickText("Cancel");
    check(!draftsOnly() && !writing() && drawer.current()["kind"]=="novel");

    // Leaving a standalone progress field commits the one change.
    drawer.selectCard(origin);
    click(item("progressLabel"));
    mark->setProperty("text","14");
    click(search);
    check(QTest::qWaitFor([&]{return !writing() && drawer.current()["progress"]=="14";}));
    click(item("progressLabel"));
    mark->setProperty("text","15");
    QTest::keyClick(window,Qt::Key_Escape);
    check(!writing() && drawer.current()["progress"]=="14");
    click(item("progressLabel"));
    mark->setProperty("text","16");
    click(title);
    check(QTest::qWaitFor([&]{return drawer.current()["progress"]=="16";}));
    check(title->hasActiveFocus() && writing() && !changed());
    QTest::keyClick(window,Qt::Key_Escape);

    // Invalid input stays in Drafts, even as another new card is saved.
    const int total = drawer.total();
    click(create);
    choose("series");
    title->setProperty("text","Night train");
    mark->setProperty("text","S3E");
    click(create);
    title->setProperty("text","Stone and sky");
    click(drafts);
    check(draftsOnly() && list->property("count").toInt()==2);
    snapshot("-drafts");
    clickRow(1);
    check(title->property("text")=="Night train");
    click(item("saveAll"));
    check(drawer.total()==total+1 && draftsOnly() && drafts->property("text")=="Drafts  1"
          && list->property("count").toInt()==1);
    QTest::keyClick(window,Qt::Key_Escape);
    check(title->property("text")=="Night train" && mark->property("text")=="S3E");
    mark->setProperty("text","S3E5");
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier|Qt::ShiftModifier);
    check(!draftsOnly() && !writing() && drawer.total()==total+2 && !drafts->isEnabled());

    // Check both counters and the latest release using the local test provider.
    window->setProperty("demo",false);
    check(drawer.saveTmdbKey("sample-key"));
    check(drawer.edit({{"title","The Lantern Keeper"},{"kind","series"},{"status","active"},
                       {"tmdb","32"},{"progress","S2E4"}},true));
    auto *latest = item("latestRelease");
    auto *primary = item("cardStep");
    auto *repeat = item("repeatStep");
    auto *again = item("repeatProgress");
    auto topLeft = [](QQuickItem *key) {return key->mapToScene({0,0});};
    clickText("Refresh");
    check(QTest::qWaitFor([&]{return !drawer.busy() && drawer.current()["available"]=="S2E4";}));
    check(latest->isVisible() && !repeat->isVisible());
    clickText("Repeat");
    check(drawer.current()["repeat"]=="S1E0");
    click(repeat);
    click(repeat);
    check(drawer.current()["repeat"]=="S1E2" && drawer.current()["position"]=="S2E4");
    click(repeat,Qt::RightButton);
    check(drawer.current()["repeat"]=="S1E1");
    click(repeat);
    for (auto size : {QSize(2560,1100), window->minimumSize()}) {
        window->resize(size);
        check(QTest::qWaitFor([&]{
            return topLeft(primary).y()==topLeft(repeat).y() &&
                (size.width()==2560 ? topLeft(latest).x()>topLeft(repeat).x() :
                                      topLeft(latest).y()>=topLeft(repeat).y()+repeat->height());
        }));
        check(primary->size()==repeat->size() && topLeft(mark).y()==topLeft(again).y());
        for (auto [field,step] : {std::pair{mark,primary}, std::pair{again,repeat}}) {
            const auto gap = topLeft(step).x()-topLeft(field).x()-field->width();
            check(gap>=0 && gap<=12 && field->width()>=field->property("contentWidth").toReal());
        }
        snapshot(size.width()==2560 ? "-wide" : "-narrow");
    }
    clickText("Stop");
    check(!repeat->isVisible() && drawer.current()["position"]=="S2E4");
    clickText("Repeat");
    click(again);
    check(again->hasActiveFocus() && writing());
    again->setProperty("text","S2E3");
    QTest::keyClick(window,Qt::Key_Return);
    check(!writing() && drawer.current()["repeat"]=="S2E3");
    click(repeat);
    check(!repeat->isVisible() && drawer.current()["position"]=="S2E4");
    snapshot("-caught-up");

    // Neither the first entry nor an extra episode digit moves the target.
    check(drawer.progress("",false));
    check(QTest::qWaitFor([&]{return mark->property("text")=="" && primary->isEnabled();}));
    snapshot("-unstarted");
    const auto firstStep = topLeft(primary);
    click(primary);
    check(drawer.current()["position"]=="S1E1" && topLeft(primary)==firstStep);
    check(drawer.progress("S1E9",false));
    click(primary);
    check(drawer.current()["position"]=="S1E10" && topLeft(primary)==firstStep);

    // Long custom units need a second ruled line on the smallest paper.
    check(drawer.edit({{"title","Clockwork"},{"kind","novel"},{"status","active"},
                       {"unit","Chapter"},{"progress","12345"},{"repeat","999"}},true));
    check(QTest::qWaitFor([&]{return topLeft(repeat).y()>topLeft(primary).y();}));
    check(!latest->isVisible() && topLeft(primary).x()==topLeft(repeat).x());
    for (auto *field : {mark,again})
        check(field->width()>=field->property("contentWidth").toReal());
    snapshot("-chapters");

    window->resize(1450,1024);
    const QVariantList split{
        QVariantMap{{"id","810"},{"role","season"},{"total",11},{"watched",0},{"name","The High Road"}},
        QVariantMap{{"id","811"},{"role","season"},{"total",12},{"watched",0},{"name","The High Road Part 2"}}};
    check(drawer.edit({{"title","The High Road"},{"kind","anime"},{"status","active"},{"progress","S1E9"},
                       {"aliases",QStringList{"Road","Through the high mountain passes"}},{"parts",split}},true));
    auto *aliases = item("cardAliases");
    check(QTest::qWaitFor([&]{return aliases->height()>30 && aliases->width()>400;}));
    auto hitTitle = [&](int x,int y){
        QTest::mouseClick(window,Qt::LeftButton,{},aliases->mapToScene({qreal(x),qreal(y)}).toPoint());
    };
    hitTitle(140,8);
    hitTitle(aliases->width()-5,28);
    check(!writing());
    hitTitle(12,8);
    check(writing() && aliases->hasActiveFocus());
    QTest::keyClick(window,Qt::Key_Escape);
    check(!writing());
    clickText("Refresh");
    check(QTest::qWaitFor([&]{return !drawer.busy() && drawer.current()["available"]=="S2E3";}));
    clickText("Review parts");
    auto *summary = item("partsSummary");
    auto *counts = item("usePartCounts");
    check(summary->property("text").toString().contains("S2E3"));
    auto *releases = item("partsScroll")->property("view").value<QQuickItem *>();
    QQuickItem *continuation = nullptr;
    check(QTest::qWaitFor([&]{
        return QMetaObject::invokeMethod(releases,"itemAtIndex",Q_RETURN_ARG(QQuickItem *,continuation),
                                         Q_ARG(int,1)) && continuation;
    }));
    click(visibleButton(continuation,"season ▾"));
    clickText("cour");
    check(QTest::qWaitFor([&]{return summary->property("text").toString().contains("S1E14");}));
    check(drawer.current()["available"]=="S2E3" && !counts->property("checked").toBool());
    snapshot("-parts");
    clickText("Save parts");
    check(!writing() && drawer.current()["available"]=="S1E14" && !drawer.current()["review"].toBool());
    check(drawer.current()["position"]=="S1E9" && !drawer.current()["trackParts"].toBool());
    clickText("2 parts  ›");
    click(counts);
    check(counts->property("checked").toBool());
    snapshot("-part-counts");
    click(counts);
    check(!changed());
    click(counts);
    window->resize(window->minimumSize());
    QTest::qWait(80);
    snapshot("-small-parts");
    clickText("Cancel");
    check(!drawer.current()["trackParts"].toBool() && drawer.current()["position"]=="S1E9");
}

#include "clipboard.moc"

// Recreate the model, controls and QML engine with the same disposable
// catalogue and XDG state. Only the private file survives the window.
void checkDraftRecovery(const QString &path, const QUrl &source, Account &account)
{
    const auto notes = QString("A long note with an unfinished thought.\n").repeated(70);
    qreal offset = 0;
    for (int pass=0; pass<3; ++pass) {
        Drawer drawer(path,Drawer::Mode::Fixture);
        if (!pass) check(drawer.edit({{"title","Original"},{"kind","series"},{"status","active"}},true));
        drawer.watch();
        drawer.reload();
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"drawer",QVariant::fromValue(&drawer)},{"account",QVariant::fromValue(&account)},
                                     {"demo",false},{"rememberWindow",false}});
        engine.load(source);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        check(window && QTest::qWaitForWindowActive(window));
        check(QTest::qWaitFor([&]{return !drawer.busy() && drawer.total()==(pass==2 ? 2 : 1);}));
        auto *title = window->findChild<QQuickItem *>("cardTitle");
        auto *body = window->findChild<QQuickItem *>("cardNotes");
        auto *scroll = window->findChild<QQuickItem *>("detailScroll");
        auto *drafts = window->findChild<QQuickItem *>("draftsKey");
        check(title && body && scroll && drafts);
        if (!pass) {
            title->forceActiveFocus();
            title->setProperty("text","Changed");
            body->forceActiveFocus();
            body->setProperty("text",notes);
            body->setProperty("cursorPosition",notes.size());
            check(QTest::qWaitFor([&]{return scroll->property("offset").toReal()>100;}));
            offset = scroll->property("offset").toReal();
            QTest::keyClick(window,Qt::Key_N,Qt::ControlModifier);
            title->setProperty("text","New entry");
            check(drafts->property("text")=="Drafts  2" && drawer.current()["title"]=="Original");
        } else if (pass==1) {
            check(drawer.current().isEmpty());
            drawer.selectRow(0);
            check(drafts->property("text")=="Drafts  2" && drawer.current()["title"]=="Original");
            check(title->property("text")=="Changed" && body->property("text")==notes);
            check(QTest::qWaitFor([&]{return qAbs(scroll->property("offset").toReal()-offset)<2;}));
            QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier|Qt::ShiftModifier);
            check(!drafts->isEnabled() && drawer.total()==2);
        } else {
            check(!drafts->isEnabled());
            drawer.filter("Changed","","","Recent");
            drawer.selectRow(0);
            check(drawer.rowCount()==1 && drawer.current()["notes"]==notes);
            drawer.filter("New entry","","","Recent");
            check(drawer.rowCount()==1);
        }
        check(window->close());
    }
}

// Run the published interface in a separate process while the QML
// clipboard has a draft. A stale save must leave that draft editable.
void checkMcpSync(QQuickWindow *window, Drawer &drawer, const QString &executable)
{
    using Object = QJsonObject;
    drawer.watch();
    drawer.reload();
    QProcess server;
    server.start(executable,{drawer.path()});
    check(server.waitForStarted());
    auto rpc = [&](QString method,Object params,bool notify=false) {
        Object message{{"jsonrpc","2.0"},{"method",method},{"params",params}};
        if (!notify) message["id"]=1;
        server.write(QJsonDocument(message).toJson(QJsonDocument::Compact)+'\n');
        if (notify) return Object{};
        while (!server.canReadLine()) check(server.waitForReadyRead(5000));
        const auto reply = QJsonDocument::fromJson(server.readLine()).object();
        check(reply.contains("result"));
        return reply["result"].toObject();
    };
    rpc("initialize",{{"protocolVersion","2025-11-25"}});
    rpc("notifications/initialized",{},true);
    auto call = [&](QString name,Object args) {
        args["apply"]=true;
        args["output"]="json";
        if (name=="create_card") args["request_id"]="74acd1f9-9bba-4e5d-94f1-92f412db2644";
        const auto r=rpc("tools/call",{{"name",name},{"arguments",args}});
        check(!r["isError"].toBool());
        return r["structuredContent"].toObject();
    };
    const auto created=call("create_card",{{"card",Object{{"title","First"},{"kind","novel"}}}});
    check(QTest::qWaitFor([&]{return drawer.total()==1;}));
    check(drawer.current().isEmpty());
    drawer.selectRow(0);
    check(drawer.current()["title"]=="First");
    auto *title=window->findChild<QQuickItem *>("cardTitle");
    check(title);
    QTest::mouseClick(window,Qt::LeftButton,{},title->mapToScene(title->boundingRect().center()).toPoint());
    check(drawer.suspended());
    title->setProperty("text","My draft");
    Object change{{"id",created["id"]},{"revision",created["revision"]},{"set",Object{{"title","External"}}}};
    call("change_cards",{{"changes",QJsonArray{change}}});
    QTest::qWait(350);
    check(drawer.current()["title"]=="First" && title->property("text")=="My draft");
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier);
    check(window->property("writing").toBool() && title->property("text")=="My draft");
    QTest::keyClick(window,Qt::Key_Escape);
    check(QTest::qWaitFor([&]{return title->property("text")=="External";}));
    check(!drawer.suspended() && drawer.current()["id"].toString()==created["id"].toString());
    server.closeWriteChannel();
    check(server.waitForFinished() && server.exitCode()==0);
}
