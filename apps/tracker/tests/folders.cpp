#include "drawer.h"
#include <QDir>
#include <QFile>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QTemporaryDir>
#include <QSettings>

#define check(condition) do { if (!(condition)) qFatal("Folder check failed at %d: %s",__LINE__,#condition); } while (false)
QQuickItem *visibleButton(QQuickItem *root,const QString &label);

void checkFolders(QQuickWindow *window, Drawer &drawer, const QString &capture)
{
    window->resize(1340,863);
    QQuickWindow *host = window;
    const auto shot = [&](QString name) {
        if (capture.isEmpty()) return;
        QTest::qWait(130);
        check(host->grabWindow().save(capture+"/"+name+".png"));
    };
    const auto item = [&](const QString &key) {
        const auto find = [&](auto &self,QQuickItem *node)->QQuickItem* {
            if (!node->isVisible()) return nullptr;
            if (node->objectName()==key) return node;
            for (auto *child : node->childItems()) if (auto *result=self(self,child)) return result;
            return nullptr;
        };
        auto *result = find(find,host->contentItem());
        if (!result) result = visibleButton(host->contentItem(),key);
        if (!result) qFatal("Missing control %s",qPrintable(key));
        return result;
    };
    const auto click = [&](QString name,Qt::KeyboardModifiers mods={},Qt::MouseButton mouse=Qt::LeftButton) {
        QTest::qWait(55);
        auto *button = item(name);
        if (!button->isEnabled()) qFatal("Disabled control %s",qPrintable(name));
        QTest::mouseClick(host,mouse,mods,button->mapToScene(button->boundingRect().center()).toPoint());
        QTest::qWait(50);
    };
    auto first = [&]{return drawer.folders().first().toMap();};
    auto ids = [&](int order) {return first()["orders"].toList().at(order).toMap()["ids"].toStringList();};
    QStringList keys;
    for (const auto *name : {"Lantern District","The Glass Airship: Homecoming","Clockwork Coast",
                             "The Glass Airship: Northbound","The Glass Airship","The Glass Airship: First Flight"}) {
        check(drawer.edit({{"title",name},{"kind","anime"},{"author","Studio Aster"},
                           {"status",keys.size()==5 ? "completed" : "active"},{"progress","S1E2"}},true));
        keys.prepend(drawer.current()["id"].toString());
        QTest::qWait(4);
    }
    click("tabanime");
    check(drawer.current().isEmpty());
    shot("empty");
    const auto card = drawer.member(keys[1]);
    click("select-"+keys[0],{},Qt::RightButton);
    click("fromRow");
    check(!item("saveFiling")->isEnabled());
    click("select-"+keys[2],Qt::ShiftModifier);
    auto *search = item("searchBox");
    search->setProperty("text","homecoming");
    check(QTest::qWaitFor([&]{return drawer.rowCount()==1;}));
    click("select-"+keys[4]);
    item("folderTitle")->setProperty("text","The Glass Airship");
    shot("filtered");
    search->setProperty("text","");
    check(QTest::qWaitFor([&]{return drawer.rowCount()==6;}));
    shot("select");
    click("saveFiling");
    check(drawer.folders().size()==1 && drawer.trayCount()==3);
    check(first()["stock"]=="Manila" && ids(0)==QStringList({keys[0],keys[1],keys[2],keys[4]}));
    check(drawer.member(keys[1])==card);
    shot("folder");
    const auto folderId = first()["id"].toString();
    const auto sort = [&](QString name) { click("sortKey"); click(name); };
    const auto loose = [&](int row) { return drawer.rowId(drawer.sourceRow(row)); };
    check(drawer.folderAt(0)==folderId && drawer.sourceRow(0)==-1);
    sort("Title");
    check(loose(0)==keys[3] && loose(1)==keys[5] && drawer.folderAt(2)==folderId);
    sort("Type");
    check(drawer.folderAt(2)==folderId && drawer.rowCount()==6);
    sort("Recent");
    drawer.step(drawer.sourceRow(1),false);
    check(drawer.folderAt(0)==folderId && loose(1)==keys[3]);
    sort("Recent");
    check(loose(0)==keys[3] && drawer.folderAt(1)==folderId && loose(2)==keys[5]);
    shot("mixed");
    auto *list = item("catalogueList");
    click("cardTitle");
    item("cardTitle")->setProperty("text","Coast draft");
    click("draftsKey");
    check(list->property("count")==1 && window->property("showingDrafts").toBool());
    click("draftsKey");
    check(list->property("count")==3 && item("cardTitle")->property("text")=="Coast draft");
    click("Cancel");
    list->forceActiveFocus();
    QTest::keyClick(window,Qt::Key_Down);
    check(drawer.current().isEmpty() && list->property("currentIndex")==1);
    QTest::keyClick(window,Qt::Key_Down);
    check(drawer.current()["id"]==keys[5]);
    QTest::keyClick(window,Qt::Key_Up);
    check(drawer.current().isEmpty() && list->property("currentIndex")==1);
    click("tabseries");
    check(drawer.current().isEmpty() && !visibleButton(window->contentItem(),"Edit folder"));
    click("tabanime");
    check(visibleButton(window->contentItem(),"Edit folder"));
    click("newOrder");
    click("moveDown"+keys[1]);
    shot("order");
    click("storeOrder");
    check(first()["order"]==1 && ids(1).at(1)==keys[2] && ids(0).at(1)==keys[1]);
    sort("Recent");
    check(drawer.folderAt(1)==folderId);
    click("openNext");
    check(drawer.current()["id"]==keys[2]);
    shot("member");
    click("tabseries");
    check(drawer.current().isEmpty());
    click("tabanime");
    check(drawer.current()["id"]==keys[2]);
    click("returnToFolder");
    click("tick"+keys[2]);
    check(drawer.member(keys[2])["status"]=="completed");
    check(drawer.folderAt(1)==folderId);
    sort("Recent");
    check(drawer.folderAt(0)==folderId);
    click("chooseOrder");
    click("order0");
    check(first()["order"]==0 && drawer.member(keys[2])["status"]=="completed");
    click("changeStock");
    click("useSage");
    click("editFolder");
    click("remove0");
    click("cancelFiling");
    check(ids(0).size()==4 && first()["stock"]=="Sage");
    click("editFolder");
    click("remove0");
    click("saveFiling");
    check(ids(1).size()==3 && !ids(1).contains(keys[0]) && drawer.trayCount()==4);
    Drawer reopened(drawer.path(),Drawer::Mode::Fixture);
    reopened.reload();
    check(reopened.folders()==drawer.folders() && reopened.selected()==-1);
    auto bad = first();
    bad["title"] = "";
    check(reopened.saveFolder(bad).isEmpty());
    click("changeStock");
    click("useSky");
    check(reopened.saveFolder(first()).isEmpty());
    // The ordinary menu opens the whole window even with a provider configured.
    check(drawer.saveTmdbKey("sample-key"));
    click("menuKey");
    click("Settings…");
    host = window->findChild<QQuickWindow *>("preferences");
    check(host && host!=window && host->transientParent()==window);
    check(QTest::qWaitForWindowExposed(host) && QTest::qWaitForWindowActive(host));
    auto *key = host->findChild<QQuickItem *>("tmdbKey");
    check(host->property("section")=="Appearance" && key && !key->isVisible());
    shot("appearance");
    const auto verifyFinish=[&](QString name) {
        check(window->property("finishName").toString()==name);
        check(host->property("finishName").toString()==name);
        check(first()["stock"]=="Sky");
    };
    verifyFinish("Classic");
    const auto originalSize=host->size();
    host->resize(host->minimumSize());
    click("finishLamplight");
    verifyFinish("Lamplight");
    shot("lamplight-settings");
    click("finishCarbon");
    verifyFinish("Carbon");
    check(reopened.preferences()["finish"]=="classic");
    shot("carbon-settings");
    host=window;
    check(item("ledgerTitle1")->property("color").value<QColor>().lightnessF()>0.65);
    host=window->findChild<QQuickWindow *>("preferences");
    if (!capture.isEmpty()) check(window->grabWindow().save(capture+"/carbon-window.png"));
    QTest::keyClick(host,Qt::Key_Escape);
    check(QTest::qWaitFor([&]{ return !host->isVisible(); }));
    check(window->property("finishName")=="Classic");
    const auto openSettings=[&] {
        check(QTest::qWaitForWindowActive(window));
        QTest::keyClick(window,Qt::Key_Comma,Qt::ControlModifier);
        check(QTest::qWaitForWindowActive(host));
        host->resize(originalSize);
    };
    openSettings();
    QTemporaryDir imports;
    check(imports.isValid());
    const auto submit=[&](const QByteArray &overrides,const QByteArray &base="carbon") {
        QFile json(imports.filePath("finish.json"));
        check(json.open(QFile::WriteOnly|QFile::Truncate));
        json.write(R"({"version":1,"app":"tracker","base":")"+base+R"(","name":"Ledger","overrides":)");
        json.write(overrides+"}");
        json.close();
        check(QMetaObject::invokeMethod(host,"loadFinish",Q_ARG(QVariant,QUrl::fromLocalFile(json.fileName()))));
    };
    const auto waitImport=[&] {
        check(QTest::qWaitFor([&] { return !host->property("pending").toBool(); }));
    };
    submit(R"({"sheet.ink":"#29333D"})");
    waitImport();
    check(!item("saveSettings")->isEnabled() && !host->property("finishError").toString().isEmpty());
    verifyFinish("Classic");
    for (const auto *base : {"classic","lamplight","carbon"}) {
        submit("{}",base);
        waitImport();
        if (!host->property("finishError").toString().isEmpty())
            qFatal("%s: %s",base,qPrintable(host->property("finishError").toString()));
        verifyFinish("Ledger");
    }
    click("finishCarbon");
    check(item("saveSettings")->isEnabled());
    submit(R"({"sheet.handwriting":"#96D1F4","paper.grain":0.3})");
    waitImport();
    if (!host->property("finishError").toString().isEmpty()) qFatal("%s",qPrintable(host->property("finishError").toString()));
    verifyFinish("Ledger");
    shot("custom-settings");
    click("saveSettings");
    check(QFile::remove(imports.filePath("finish.json")));
    check(drawer.decodeFinish(reopened.preferences()["finish"].toString())["name"]=="Ledger");
    openSettings();
    verifyFinish("Ledger");
    submit("{}");
    host->close();
    openSettings();
    click("finishLamplight");
    verifyFinish("Lamplight");
    const auto baseline=reopened.preferences();
    auto other=baseline;
    other["finish"]="classic";
    check(reopened.savePreferences(other,baseline).isEmpty());
    click("saveSettings");
    check(host->isVisible() && host->property("stale").toBool());
    click("Reload");
    verifyFinish("Classic");
    click("finishCarbon");
    click("stockPrimrose");
    click("Compact");
    click("Startup");
    click("Series");
    click("Title");
    shot("startup");
    click("Providers");
    shot("providers");
    // Force a provider failure after a successful appearance write.
    // A later Cancel must keep the confirmed finish.
    const auto path=QFileInfo(QSettings("tracker","tracker").fileName()).dir().filePath("tmdb.key");
    check(drawer.saveTmdbKey("") && QDir().mkdir(path));
    key->setProperty("text","sample-key");
    click("saveSettings");
    check(host->isVisible() && key->property("text")=="sample-key");
    verifyFinish("Carbon");
    check(QDir().rmdir(path));
    click("Appearance");
    click("finishLamplight");
    verifyFinish("Lamplight");
    click("Cancel");
    check(window->property("finishName")=="Carbon" && !drawer.tmdbConfigured());
    host = window;
    check(reopened.preferences()["finish"]=="carbon");
    check(reopened.preferences()["stock"]=="Primrose" && reopened.preferences()["compact"].toBool());
    check(reopened.preferences()["tab"]=="series" && reopened.preferences()["order"]=="Title");
    check(first()["stock"]=="Sky");
    window->resize(990,650);
    click("select-"+keys[0],Qt::ControlModifier);
    click("select-"+keys[3]);
    item("folderTitle")->setProperty("text","Short films");
    shot("small");
    click("saveFiling");
    check(drawer.folders().size()==2 && first()["stock"]=="Primrose");
    check(drawer.trayCount()==3 && drawer.folderAt(0)==folderId && drawer.folderAt(1)==first()["id"]);
    shot("two-folders");
    reopened.reload();
    reopened.filter("","active","","Recent");
    // The newest member of the first folder is completed. Only active
    // members compete with Clockwork Coast in the other folder here.
    check(reopened.folderAt(0)==first()["id"] && reopened.folderAt(1)==folderId);
    reopened.filter("short films","","","Recent");
    check(reopened.rowCount()==0 && reopened.trayCount()==1 && reopened.folderAt(0)==first()["id"]);
    reopened.filter("short films","completed","","Recent");
    check(reopened.trayCount()==0);
    reopened.filter("homecoming","","","Title");
    check(reopened.rowCount()==1 && reopened.trayCount()==1 && reopened.folderAt(0)==folderId);
    click("editFolder");
    click("ungroup");
    click("confirmUngroup");
    check(drawer.folders().size()==1 && drawer.total()==6 && drawer.trayCount()==4);
    check(drawer.member(keys[1])==card);
    // Reload and a change made by another writer update membership without
    // selecting the first card or overwriting unreadable folder metadata.
    reopened.reload();
    check(reopened.folders()==drawer.folders());
    const auto valid=first();
    check(!reopened.saveFolder(valid,true).isEmpty());
    drawer.reload();
    check(drawer.folders().isEmpty() && drawer.rowCount()==6 && drawer.current().isEmpty());
    QFile broken(drawer.path()+"/folders.json");
    check(broken.open(QIODevice::WriteOnly|QIODevice::Truncate));
    broken.write("{broken");
    broken.close();
    drawer.reload();
    check(drawer.rowCount()==6 && drawer.folders().isEmpty());
    auto replacement=valid;
    replacement.remove("id");
    check(drawer.saveFolder(replacement).isEmpty());
    check(broken.open(QIODevice::ReadOnly) && broken.readAll()=="{broken");
    QTest::keyClick(window,Qt::Key_Escape); // Dismiss the corrupt catalogue report.
    check(QTest::qWaitFor([&]{return window->property("available").toBool();}));

    // In All media a newer movie beats the cover in Recent. Type keeps
    // covers among anime, even when the movie title sorts before them.
    QTemporaryDir directory;
    Drawer all(directory.path(),Drawer::Mode::Fixture);
    all.reload();
    auto add = [&](QString title,QString kind) {
        check(all.edit({{"title",title},{"kind",kind},{"status","active"}},true));
        QTest::qWait(4);
        return all.current()["id"].toString();
    };
    const QStringList pair{add("Wharf","anime"),add("Pier","anime")};
    const auto gale = add("Gale","anime");
    const auto movie = add("Beacon","movie");
    const QVariantList sequence{QVariantMap{{"name","Release"},{"ids",pair}}};
    const auto id = all.saveFolder({{"title","Dock"},{"orders",sequence},{"order",0},{"stock","Manila"}});
    check(!id.isEmpty() && all.folderAt(2)==id && all.rowId(all.sourceRow(0))==movie);
    all.filter("","","","Title");
    check(all.folderAt(1)==id && all.rowId(all.sourceRow(2))==gale);
    all.filter("","","","Type");
    check(all.folderAt(0)==id && all.rowId(all.sourceRow(2))==movie);
    all.selectCard(gale);
    check(all.edit({{"title","Anchor"}},false));
    check(all.folderAt(1)==id && all.traySelection()==0);
    auto renamed = all.folders().first().toMap();
    renamed["title"] = "Aardvark";
    check(all.saveFolder(renamed)==id && all.folderAt(0)==id);
    all.filter("","","","Recent");
    check(all.folderAt(2)==id && all.traySelection()==0);

    // Returning to a tall folder must reveal the selected film even
    // when the cover and the film cannot fit in the tray together.
    auto films = pair;
    for (int i=0; i<14; ++i) films << add(QString("Voyage %1").arg(i),"anime");
    renamed["orders"] = QVariantList{QVariantMap{{"name","Release"},{"ids",films}}};
    check(all.saveFolder(renamed)==id);
    drawer.openCatalogue(directory.path());
    click("tabanime");
    drawer.selectCard(films.last());
    check(drawer.current()["id"]==films.last());
    click("tabseries");
    check(drawer.current().isEmpty());
    click("tabanime");
    check(drawer.current()["id"]==films.last());
    auto *film = item("chapter"+films.last());
    const auto y = film->mapToItem(list,{0,0}).y();
    check(y>=0 && y+film->height()<=list->height());
    shot("tall-folder");
}
