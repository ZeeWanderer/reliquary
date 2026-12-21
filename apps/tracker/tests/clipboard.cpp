#include "drawer.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>
#include <QFileInfo>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTest>

#define check(condition) do { if (!(condition)) qFatal("Clipboard check failed at %d: %s",__LINE__,#condition); } while (false)

void checkClipboard(QQuickWindow *window, Drawer &drawer)
{
    auto item = [window](const char *name) {
        auto *result = window->findChild<QQuickItem *>(name);
        if (!result) qFatal("No item %s",name);
        return result;
    };
    auto click = [window](QQuickItem *key) {
        check(key->isVisible() && key->isEnabled());
        QTest::mouseClick(window,Qt::LeftButton,{},key->mapToScene(key->boundingRect().center()).toPoint());
    };
    auto clickText = [window,click](QString text) {
        for (auto *key : window->findChildren<QQuickItem *>())
            if (key->isVisible() && key->property("down").isValid() && key->property("text").toString()==text) {
                click(key);
                return;
            }
        qFatal("No visible button %s",qPrintable(text));
    };
    auto writing = [window] {return window->property("writing").toBool();};
    auto *title = item("cardTitle");
    auto *notes = item("cardNotes");
    auto *menu = item("menuKey");
    auto *create = item("newCardButton");
    auto *list = item("catalogueList");
    check(create->height()==menu->height());
    for (auto *key : {create,menu})
        check(key->property("dark").toBool() && !key->property("flatInk").toBool());
    // On Wayland the first exposed frame can precede keyboard activation.
    check(QTest::qWaitForWindowActive(window));
    drawer.reload();
    click(create);
    check(writing() && title->hasActiveFocus());
    QTest::keyClick(window,Qt::Key_B);
    check(title->property("text")=="b");
    QTest::keyClick(window,Qt::Key_S,Qt::ControlModifier);
    check(!writing() && drawer.current()["title"]=="b");
    click(item("progressLabel"));
    auto *mark = item("cardProgress");
    check(writing() && mark->hasActiveFocus());
    mark->setProperty("text","12.4");
    QTest::keyClick(window,Qt::Key_Return);
    check(!writing() && drawer.current()["progress"]=="12.4");

    const auto originalHeight = notes->height();
    click(notes);
    check(writing() && notes->hasActiveFocus());
    const auto body = QString("A line written on the paper.\n").repeated(60);
    notes->setProperty("text",body);
    notes->setProperty("cursorPosition",body.size());
    auto *scroll = item("detailScroll");
    check(QTest::qWaitFor([&]{return notes->height()>originalHeight*10 && scroll->property("offset").toDouble()>0;}));
    check(QMetaObject::invokeMethod(window,"activatedFromDesktop",Q_ARG(QVariant,QString{})));
    check(notes->property("text").toString()==body && writing());
    clickText("Save card");
    drawer.reload();
    check(drawer.current()["notes"]==body);
    click(title);
    title->setProperty("text","Discard");
    QTest::keyClick(window,Qt::Key_Escape);
    check(!writing() && title->property("text")=="b");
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

    check(drawer.edit({{"title","Series"},{"kind","series"},{"tmdb","32"},{"status","active"}},true));
    QTest::qWait(80);
    QTest::mouseClick(window,Qt::RightButton,{},list->mapToScene({120,95}).toPoint());
    auto *context = window->findChild<QObject *>("rowMenu");
    check(context && QTest::qWaitFor([&]{return context->property("visible").toBool();}));
    check(drawer.current()["title"]=="b");
    QTest::qWait(40);
    click(item("editRow"));
    check(writing() && title->property("text")=="b");
    clickText("Cancel");
    click(menu);
    auto *commands = window->findChild<QObject *>("catalogueMenu");
    check(commands && commands->property("visible").toBool());
    QTest::qWait(40);
    auto *content = commands->property("contentItem").value<QQuickItem *>();
    check(content && content->mapToScene({0,0}).y()>=menu->mapToScene({0,menu->height()}).y());
    clickText("Settings…");
    QTest::qWait(40);
    auto *key = item("tmdbKey");
    check(key->hasActiveFocus() && key->property("echoMode").toInt()!=0);
    key->setProperty("text","sample-key");
    clickText("Save key");
    check(drawer.tmdbConfigured() && key->property("text").toString().isEmpty());
    auto file = QFileInfo(QSettings("tracker","tracker").fileName()).dir().filePath("tmdb.key");
    check(!file.startsWith(drawer.path()) && QFileInfo(file).isFile());
    check(!(QFileInfo(file).permissions() & (QFile::ReadOther|QFile::ReadGroup)));
    QTest::keyClick(window,Qt::Key_Comma,Qt::ControlModifier);
    QTest::qWait(40);
    clickText("Remove key");
    check(!drawer.tmdbConfigured());
    drawer.selectRow(0);
    drawer.refresh();
    QTest::qWait(40);
    check(key->hasActiveFocus());
    key->setProperty("text","sample-key");
    clickText("Save and refresh");
    check(QTest::qWaitFor([&]{return drawer.current()["available"]=="S2E4";}));
    check(drawer.saveTmdbKey(""));
}

// Run the published interface in a separate process while the QML
// clipboard has a draft. A stale save must leave that draft editable.
void checkMcpSync(QQuickWindow *window, Drawer &drawer, const QString &executable)
{
    using Object = QJsonObject;
    drawer.watch();
    drawer.reload();
    QProcess server;
    server.start(executable,{"--mcp",drawer.path()});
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
        const auto r=rpc("tools/call",{{"name",name},{"arguments",args}});
        check(!r["isError"].toBool());
        return r["structuredContent"].toObject();
    };
    const auto created=call("create_card",{{"card",Object{{"title","First"},{"kind","novel"}}}});
    check(QTest::qWaitFor([&]{return drawer.current()["title"]=="First";}));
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
