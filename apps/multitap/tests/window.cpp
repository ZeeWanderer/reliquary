#include "panel.h"
#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSemaphore>
#include <atomic>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTest>
#include <stop_token>
import reliquary.jobs;
import reliquary.settings;

class WindowTest : public QObject
{
    Q_OBJECT
    static QQuickItem *findItem(QQuickItem *parent, const QString &name)
    {
        if (!parent->isVisible()) return nullptr;
        if (parent->objectName() == name) return parent;
        for (auto child : parent->childItems())
            if (auto result = findItem(child, name)) return result;
        return nullptr;
    }

    static void waitForLayout(QQuickWindow *window)
    {
        // A just-created row needs a layout pass before its switches have
        // distinct hit targets. Wait for the actual window to render.
        QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
        window->update();
        QTRY_VERIFY_WITH_TIMEOUT(!rendered.isEmpty(), 1000);
    }

    static void click(QQuickWindow *window, const QString &name)
    {
        QTRY_VERIFY_WITH_TIMEOUT(findItem(window->contentItem(), name), 1500);
        waitForLayout(window);
        auto item = findItem(window->contentItem(), name);
        QVERIFY(item);
        QVERIFY(item->isEnabled());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          item->mapToScene(item->boundingRect().center()).toPoint());
    }

private slots:
    void initTestCase()
    {
        // Construct a panel and begin searching before the GUI has had a
        // chance to receive the settings snapshot from the worker.
        QSettings{}.setValue("friends/startupFilter", 2);
        using namespace reliquary::jobs;
        auto gate=std::make_shared<QSemaphore>();
        QVERIFY(submit(this,"block",Lane::Settings,Priority::Control,[gate](std::stop_token) {
            gate->tryAcquire(1,10000);
            return Delivery{};
        }));
        auto release=qScopeGuard([gate]{gate->release();});
        reliquary::startSettings();
        auto probes=std::make_shared<std::atomic_int>();
        Panel searching({QDir::homePath(), {}, [probes] { return ++*probes==1 ? 123 : 0; }});
        Panel selectedAll({QDir::homePath(), {}, [] { return 0; }});
        Panel untouched({QDir::homePath(), {}, [] { return 0; }});
        QSignalSpy applySearch(&searching, &Panel::initialFilterLoaded);
        QSignalSpy applyAll(&selectedAll, &Panel::initialFilterLoaded);
        QSignalSpy applyDefault(&untouched, &Panel::initialFilterLoaded);
        QVERIFY(!reliquary::settingsLoaded());
        searching.search("Pip", 0);
        selectedAll.search({}, 0);
        QTRY_COMPARE(searching.session().value("title").toString(),QString("Steam detected"));
        searching.retry();
        QTRY_COMPARE(searching.session().value("title").toString(),QString("Loading settings"));
        QCOMPARE(probes->load(),2);
        QVERIFY(!reliquary::settingsLoaded());
        gate->release();
        QTRY_VERIFY(reliquary::settingsLoaded());
        QCOMPARE(searching.startupFilter(), 2);
        QCOMPARE(applySearch.size(), 0);
        QCOMPARE(selectedAll.startupFilter(), 2);
        QCOMPARE(applyAll.size(), 0);
        QCOMPARE(untouched.startupFilter(), 2);
        QCOMPARE(applyDefault.size(), 1);
        untouched.setStartupFilter(0);
    }

    void desktopReadout()
    {
        Panel panel(true, 2, true);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        auto *reading = findItem(window->contentItem(), "sessionCount");
        QVERIFY(reading);
        QTRY_VERIFY(reading->property("text").toString().contains("DESKTOP"));
        QCOMPARE(reading->property("color").value<QColor>(), QColor("#a6f9ca"));
    }

    void settingsPaths()
    {
        QCOMPARE(QSettings().fileName(), qEnvironmentVariable("XDG_CONFIG_HOME") + "/multitap/multitap.conf");
        QCOMPARE(QStandardPaths::writableLocation(QStandardPaths::CacheLocation),
                 qEnvironmentVariable("XDG_CACHE_HOME") + "/multitap/multitap");
    }

    void controllerSettings()
    {
        Panel panel(true, 2);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed());
        auto state = [&] { return panel.session().value("gamepad").toMap(); };
        QTRY_VERIFY(state().value("available").toBool());
        click(win, "sharedMode");
        QTRY_VERIFY(findItem(win->contentItem(), "confirm"));
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(win->grabWindow().save(frames + "/controller.png"));
        }
        click(win, "confirm");
        QTRY_VERIFY(state().value("enabled").toBool());
        QVERIFY(!state().value("active").toBool());
        click(win, "separateMode");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(win->grabWindow().save(frames + "/controller-waiting.png"));
        }
        click(win, "confirm");
        QTRY_VERIFY(!state().value("enabled").toBool());
    }

    void delayedHelper()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile helper(temp.filePath("helper"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"(#!/bin/sh
echo '{"friends":[{"id":"7","name":"Pip","presence":1}],"offset":0,"total":2,"owner":"755"}'
echo '{"connected":true,"players":[],"game":"42"}'
read line
echo '{"friends":[{"id":"9","name":"Arc","presence":0}],"offset":1,"total":2,"owner":"755"}'
while IFS= read -r line; do :; done
exec /usr/bin/sleep 1
)");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        auto panel = std::make_unique<Panel>(Panel::Environment{temp.path(),helper.fileName(),[] { return 1; }});
        QTRY_VERIFY(panel->session().value("connected").toBool());
        QVERIFY(panel->friends().isEmpty());
        panel->search("pip",0);
        panel->search("arc",0);
        QVERIFY(panel->filtering());
        panel->command({{"resume",true}});
        QTRY_COMPARE(panel->friends().size(),1);
        QCOMPARE(panel->friends().first().toMap().value("id").toString(),"9");
        panel->search({},0);
        QTRY_COMPARE(panel->friends().size(),2);
        panel->favorite("9");
        QTRY_COMPARE(QSettings().value("accounts/755/favorites").toStringList(),QStringList{"9"});
        // The process deliberately holds its pipe open after EOF. Destruction
        // must release the UI immediately while the child is being reaped.
        QElapsedTimer timer;
        timer.start();
        panel.reset();
        QVERIFY(timer.elapsed()<300);
        QTimer pulse;
        QSignalSpy ticks(&pulse,&QTimer::timeout);
        pulse.start(5);
        QTRY_VERIFY_WITH_TIMEOUT(ticks.size()>=4,400);
    }

    void controllerFocusLoss()
    {
        // Replay helper snapshots without opening the real game's socket.
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QFile helper(temp.filePath("helper"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"(#!/bin/sh
echo '{"connected":true,"players":[],"game":"42","gamepad":{"detected":true,"available":true,"enabled":false}}'
while IFS= read -r line; do printf '%s\n' "$line"; done
)");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        Panel panel({temp.path(), helper.fileName(), [] { return 1; }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed());
        auto *settings = findItem(win->contentItem(), "sharedMode");
        QVERIFY(settings);
        QTRY_VERIFY(settings->isEnabled());
        click(win, "sharedMode");
        QTRY_VERIFY(findItem(win->contentItem(), "confirm"));
        // Focus changes while confirming and before opening a second time.
        panel.command({{"connected", true}, {"players", QVariantList{}}, {"game", "42"},
                       {"gamepad", QVariantMap{{"detected", true}, {"available", false}, {"enabled", false}}}});
        QTRY_VERIFY(!panel.session().value("gamepad").toMap().value("available").toBool());
        QVERIFY(settings->isEnabled());
        QVERIFY(findItem(win->contentItem(), "confirm"));
        QTest::keyClick(win, Qt::Key_Escape);
        QTRY_VERIFY(!findItem(win->contentItem(), "confirm"));
        click(win, "sharedMode");
        QTRY_VERIFY(findItem(win->contentItem(), "confirm"));
        panel.command({{"connected", true}, {"players", QVariantList{}}, {"game", "43"}});
        QTRY_VERIFY(!settings->isEnabled());
        QTRY_VERIFY(!findItem(win->contentItem(), "confirm"));
    }

    void settingsWindow()
    {
        Panel panel(Panel::Environment{{}, {}, [] { return 0; }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed());
        const auto settings = [] {
            QList<QQuickWindow *> shown;
            for (auto *window : QGuiApplication::topLevelWindows())
                if (window->isVisible() && window->objectName() == "settingsWindow")
                    shown.append(qobject_cast<QQuickWindow *>(window));
            return shown;
        };
        QVERIFY(settings().isEmpty());
        click(win, "settings");
        QTRY_COMPARE(settings().size(), 1);
        auto *prefs = settings().first();
        QVERIFY(prefs);
        QTRY_VERIFY(prefs->isExposed());
        QCOMPARE(prefs->transientParent(), win);
        QCOMPARE(prefs->modality(), Qt::NonModal);
        click(win, "settings");
        QCOMPARE(settings().size(), 1);
        QCOMPARE(settings().first(), prefs);
        QTRY_COMPARE(panel.controllerSetup().value("game").toString(), "none");
        QVERIFY(!findItem(prefs->contentItem(), "copyLaunch"));
        QVERIFY(!findItem(prefs->contentItem(), "steamOrder"));
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/settings.png"));
        }
        click(prefs, "startupFilter");
        click(prefs, "startupFilterOption2");
        QCOMPARE(panel.startupFilter(), 2);
        QCOMPARE(findItem(win->contentItem(), "filter")->property("currentIndex").toInt(), 0);
        QVERIFY(!panel.autoGroup());
        click(prefs, "autoGroup");
        click(prefs, "autoGroupOption1");
        QVERIFY(panel.autoGroup());
        QVERIFY(!panel.checkSlots());
        click(prefs, "checkSlots");
        click(prefs, "checkSlotsOption1");
        QVERIFY(panel.checkSlots());
        click(prefs, "diagnostics");
        QTRY_VERIFY(findItem(prefs->contentItem(), "compatibilitySummary"));
        QTest::keyClick(prefs, Qt::Key_Escape);
        QTRY_VERIFY(!findItem(prefs->contentItem(), "compatibilitySummary"));
        QVERIFY(prefs->isVisible());
        click(prefs, "done");
        QTRY_VERIFY(settings().isEmpty());
        win->requestActivate();
        QTRY_VERIFY(win->isActive());
        QTest::keyClick(win, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_COMPARE(settings().size(), 1);
        QCOMPARE(settings().first(), prefs);
        QTest::keyClick(prefs, Qt::Key_Escape);
        QTRY_VERIFY(settings().isEmpty());
        Panel next(Panel::Environment{{}, {}, [] { return 0; }});
        QCOMPARE(next.startupFilter(), 2);
        next.setStartupFilter(0);
        QVERIFY(next.autoGroup());
        QVERIFY(next.checkSlots());
        next.setCheckSlots(false);
        next.setAutoGroup(false);
        Panel restored(Panel::Environment{{}, {}, [] { return 0; }});
        QVERIFY(!restored.autoGroup());
        QVERIFY(!restored.checkSlots());
    }

    void controllerOrder()
    {
        Panel panel(true, 6);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        auto pads = [&] { return panel.session().value("gamepad").toMap(); };
        QTRY_VERIFY(win->isExposed() && pads().value("detected").toBool());
        click(win, "settings");
        QQuickWindow *prefs = nullptr;
        for (auto *w : QGuiApplication::topLevelWindows())
            if (w->isVisible() && w->objectName() == "settingsWindow") prefs = qobject_cast<QQuickWindow *>(w);
        QVERIFY(prefs);
        QTRY_VERIFY(prefs->isExposed());
        click(prefs, "checkPads");
        QTRY_VERIFY(findItem(prefs->contentItem(), "padName0"));
        const auto player = panel.session().value("players").toList().first().toMap();
        QCOMPARE(findItem(prefs->contentItem(), "padName0")->property("text"), player.value("name"));
        click(prefs, "testPads");
        QTRY_VERIFY(pads().value("testing").toBool());
        QVERIFY(!pads().value("enabled").toBool());
        panel.command({{"action", "pad"}, {"request", "pulse"}, {"game", panel.session().value("game")},
                       {"target", player.value("token")},
                       {"control", "button_a"}, {"enabled", true}});
        QTRY_VERIFY(pads().value("order").toList().first().toMap().value("active").toBool());
        auto *lamp = findItem(prefs->contentItem(), "padLight0");
        QVERIFY(lamp);
        QTRY_COMPARE(lamp->property("color").value<QColor>(), QColor("#9bffbc"));
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/controllers.png"));
        }
        QTest::keyClick(prefs, Qt::Key_Escape);
        QTRY_VERIFY(!pads().value("testing").toBool());
        QVERIFY(prefs->isVisible());
        click(prefs, "checkPads");
        click(prefs, "testPads");
        QTRY_VERIFY(pads().value("testing").toBool());
        click(prefs, "done");
        QTRY_VERIFY(!prefs->isVisible() && !pads().value("testing").toBool());
    }

    void scopeBuddy()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        const auto config = qgetenv("XDG_CONFIG_HOME"), path = qgetenv("PATH");
        const auto restore = qScopeGuard([&] {
            qputenv("XDG_CONFIG_HOME", config);
            qputenv("PATH", path);
        });
        qputenv("XDG_CONFIG_HOME", home.path().toUtf8());
        qputenv("PATH", home.path().toUtf8());
        const auto put = [&](const QString &name, const QByteArray &data) {
            QFile file(home.filePath(name));
            return QDir().mkpath(QFileInfo(file).absolutePath()) && file.open(QIODevice::WriteOnly) &&
                   file.write(data) == data.size() && file.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
        };
        QVERIFY(put("helper", R"(#!/bin/sh
echo '{"friends":[],"owner":"22"}'
echo '{"connected":true,"players":[],"game":"3884860","title":"Fixture","gamepad":{}}'
while IFS= read -r line; do :; done
)"));
        QVERIFY(put("scb", "test") && put("bwrap", "test") && put("scopebuddy/noscope.conf", "# fixture"));
        QVERIFY(put("userdata/22/config/localconfig.vdf", R"vdf(
"UserLocalConfigStore" { "Software" { "Valve" { "Steam" { "apps" {
  "3884860" { "LaunchOptions" "SCB_NOSCOPE=1 scb -- %command%" }
} } } } }
)vdf"));
        Panel panel({home.path(), home.filePath("helper"), [] { return 1; }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed() && panel.session().value("connected").toBool());
        click(win, "settings");
        QQuickWindow *prefs = nullptr;
        for (auto *w : QGuiApplication::topLevelWindows())
            if (w->isVisible() && w->objectName() == "settingsWindow") prefs = qobject_cast<QQuickWindow *>(w);
        QVERIFY(prefs);
        QTRY_VERIFY(prefs->isExposed());
        const auto file = home.filePath("scopebuddy/AppID/3884860.conf");
        QTRY_COMPARE(panel.controllerSetup().value("scope").toString(), "available");
        click(prefs, "scopeProfile");
        QTRY_VERIFY(findItem(prefs->contentItem(), "scopeConfirm"));
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/scope.png"));
        }
        QTest::keyClick(prefs, Qt::Key_Escape);
        QTRY_VERIFY(!findItem(prefs->contentItem(), "scopeConfirm"));
        QVERIFY(!QFile::exists(file));
        click(prefs, "scopeProfile");
        click(prefs, "scopeConfirm");
        QTRY_COMPARE(panel.controllerSetup().value("scope").toString(), "linked");
        QVERIFY(QFile::exists(file));
        click(prefs, "scopeProfile");
        click(prefs, "scopeConfirm");
        QTRY_COMPARE(panel.controllerSetup().value("scope").toString(), "available");
        QVERIFY(!QFile::exists(file));
        click(prefs, "done");
    }

    void liveControls()
    {
        // Replay a full session so the shot and the input checks use
        // the same controls as Steam. No account or live links required.
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto path = qgetenv("PATH");
        const auto restorePath = qScopeGuard([&] { qputenv("PATH", path); });
        QVERIFY(QFile::link("/usr/bin/true", temp.filePath("bwrap")));
        qputenv("PATH", temp.path().toUtf8());
        QFile helper(temp.filePath("helper"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"(#!/bin/sh
echo '{"connected":true,"players":[],"game":"42"}'
while IFS= read -r line; do
    case "$line" in *'"action":"input"'*) printf '%s\n' "$line" >> "$0.inputs" ;; esac
    printf '%s\n' "$line"
done
)");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        Panel panel({temp.path(), helper.fileName(), [] { return 1; }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed() && panel.session().value("connected").toBool());
        const QStringList names{"Mira Moonlight", "Dax & the Satellites", "Sora", "Juno", "Pip", "Theo", "Kestrel", "Iris", "Tess", "Lark"};
        QVariantList friends, players;
        for (int i = 0; i < names.size(); ++i) {
            const auto id = QString::number(i + 1);
            friends.append(QVariantMap{{"name", names[i]}, {"id", id}, {"presence", i < 6 ? 1 : i % 4}});
            if (i < 3) {
                players.append(QVariantMap{{"name", names[i]}, {"id", id}, {"token", id},
                                           {"mask", i < 2 ? 1 : 0}, {"requested", i < 2 ? 1 : 0},
                                           {"pending", i == 2}, {"url", "private sample"}});
            }
        }
        panel.command({{"owner", "99"}, {"friends", friends}});
        QTRY_COMPARE(panel.friends().size(), names.size());
        panel.favorite("1");
        panel.favorite("2");
        const QVariantMap pads{{"available", true}, {"detected", true}, {"enabled", true},
                               {"active", true}, {"controllers", 3}, {"contributors", 3}};
        panel.command({{"connected", true}, {"ready", true}, {"steamPanel", true}, {"sessions", true},
                       {"game", "3884860"}, {"title", "The Wolf Among Us Remastered"}, {"gamepad", pads},
                       {"devices", 7}, {"players", players}});
        const auto item = [win](const QString &name) { return findItem(win->contentItem(), name); };
        QTRY_COMPARE(win->property("activeCount").toInt(), 2);
        QTRY_COMPARE(win->property("pending").toInt(), 1);
        QTRY_VERIFY(item("pendingLink2") && item("sharedMode")->property("latched").toBool());
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) {
            QTest::qWait(180);
            QVERIFY(win->grabWindow().save(frames + "/session.png"));
        }
        click(win, "settings");
        QQuickWindow *profile = nullptr;
        for (auto *w : QGuiApplication::topLevelWindows())
            if (w->isVisible() && w->objectName() == "settingsWindow") profile = qobject_cast<QQuickWindow *>(w);
        QVERIFY(profile);
        QTRY_COMPARE(panel.controllerSetup().value("files").toString(), "ready");
        click(profile, "copyLaunch");
        QVERIFY(panel.launchOption().endsWith("\" %command%"));
        QCOMPARE(QGuiApplication::clipboard()->text(), panel.launchOption());
        click(profile, "done");
        auto show = [&](QVariantMap input) {
            panel.command({{"connected", true}, {"ready", true}, {"game", "3884860"},
                           {"title", "The Wolf Among Us Remastered"}, {"gamepad", input},
                           {"devices", 7}, {"players", players}});
        };
        // A pending revoke retains the last confirmed position. A timeout
        // removes the grant. The same slot can then belong to another guest.
        auto guest = players.first().toMap();
        guest["requested"] = 0;
        guest["awaiting"] = 1;
        players[0] = guest;
        show(pads);
        // A restored compact window scrolls to the newest invitation.
        auto *slotsView = item("players");
        QVERIFY(slotsView && QMetaObject::invokeMethod(slotsView, "positionViewAtBeginning"));
        QTRY_VERIFY(item("input0_0"));
        auto *pad = item("input0_0");
        QTRY_VERIFY(pad->property("waiting").toBool());
        QVERIFY(pad->property("latched").toBool());
        guest["mask"] = 0;
        guest["awaiting"] = 0;
        guest["unknown"] = 1;
        players[0] = guest;
        show(pads);
        QTRY_VERIFY(pad->property("unknown").toBool());
        QVERIFY(!pad->property("latched").toBool());
        waitForLayout(win);
        const auto point = pad->mapToScene(pad->boundingRect().center()).toPoint();
        QVERIFY(slotsView->contains(slotsView->mapFromScene(point)));
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, point);
        QVERIFY(pad->property("down").toBool());
        guest["token"] = "new";
        guest["unknown"] = 0;
        players[0] = guest;
        show(pads);
        QTRY_VERIFY(!item("input0_0")->property("unknown").toBool());
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, point);
        // A second request arriving during a press must not be inverted.
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, point);
        QVERIFY(item("input0_0")->property("down").toBool());
        guest["requested"] = 1;
        guest["awaiting"] = 1;
        players[0] = guest;
        show(pads);
        QTRY_VERIFY(item("input0_0")->property("waiting").toBool());
        QVERIFY(!item("input0_0")->property("latched").toBool());
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, point);
        // A fresh click must send exactly one request for the new token.
        click(win, "input0_0");
        guest["awaiting"] = 0;
        guest["mask"] = 1;
        players[0] = guest;
        show(pads);
        QTRY_VERIFY(item("input0_0")->property("latched").toBool());
        QFile commands(helper.fileName()+".inputs");
        QVERIFY(commands.open(QIODevice::ReadOnly));
        const auto inputs = commands.readAll();
        QCOMPARE(inputs.count('\n'), 1);
        QVERIFY(inputs.contains(R"("target":"new")"));
        QVERIFY(inputs.contains(R"("enabled":false)"));

        // An ordinary launch offers an explicit trial. Never carry that
        // confirmation over to a newly detected launch adapter.
        show({{"canLive", true}, {"enabled", false}});
        QTRY_VERIFY(!item("sharedMode")->property("latched").toBool());
        click(win, "sharedMode");
        QTRY_VERIFY(item("confirm"));
        QCOMPARE(item("confirm")->property("text").toString(), "Try live sharing");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(win->grabWindow().save(frames + "/live.png"));
        }
        auto live = pads;
        live["active"] = false;
        live["contributors"] = 0;
        live["live"] = "reorder";
        live["outputSlot"] = 4;
        live["order"] = QVariantList{
            QVariantMap{{"slot", 1}, {"player", 1}, {"model", "Xbox 360"}, {"permitted", true}},
            QVariantMap{{"slot", 2}, {"player", 1}, {"model", "PS4"}, {"permitted", true}},
            QVariantMap{{"slot", 3}, {"local", true}, {"model", "PS4"}, {"permitted", true}}};
        show(live);
        QTRY_VERIFY(!item("confirm"));
        QTRY_VERIFY(item("padStatus"));
        QTRY_COMPARE(item("padStatus")->property("text").toString(), "SHARE BLOCKED");
        click(win, "settings");
        QQuickWindow *orderWindow = nullptr;
        for (auto *w : QGuiApplication::topLevelWindows())
            if (w->isVisible() && w->objectName() == "settingsWindow") orderWindow = qobject_cast<QQuickWindow *>(w);
        QVERIFY(orderWindow);
        click(orderWindow, "checkPads");
        const auto control = [orderWindow](const QString &name) { return findItem(orderWindow->contentItem(), name); };
        QTRY_VERIFY(control("padName3"));
        QCOMPARE(control("padName3")->property("text").toString(), "Multitap · Xbox 360");
        QCOMPARE(control("padName2")->property("text").toString(), "Host · PS4");
        QVERIFY(!control("testPads")->isEnabled());
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(orderWindow->grabWindow().save(frames + "/reorder.png"));
        }
        live.remove("order");
        live.remove("outputSlot");
        live["live"] = "recovering";
        show(live);
        QTRY_COMPARE(item("padStatus")->property("text").toString(), "SYNCING PADS");
        QTRY_VERIFY(item("sharedMode")->property("latched").toBool());
        QTRY_VERIFY(control("padReceipt")->property("text").toString().contains("Input paused"));
        click(orderWindow, "done");
        QTRY_VERIFY(!orderWindow->isVisible());
        live["live"] = "focus";
        show(live);
        QTRY_COMPARE(item("padStatus")->property("text").toString(), "PAUSED");
        const auto lamp = [&] { return findItem(item("sharedMode"), "keyLamp")->property("color").value<QColor>(); };
        QVERIFY(item("sharedMode")->property("latched").toBool());
        QCOMPARE(lamp(), QColor("#ffbc69"));
        auto interrupted = live;
        interrupted["selected"] = true;
        interrupted["enabled"] = false;
        interrupted["issue"] = "Worker stopped.";
        show(interrupted);
        QTRY_COMPARE(lamp(), QColor("#ff857d"));
        QVERIFY(item("sharedMode")->property("latched").toBool());
        show(pads);
        QTRY_COMPARE(item("padStatus")->property("text").toString(), "3 PADS → 1");
        QCOMPARE(lamp(), QColor("#a9f4c5"));
        // At 2x scale the fourth socket is below the three visible rows.
        QVERIFY(QMetaObject::invokeMethod(item("players"), "positionViewAtEnd"));
        click(win, "port3");
        QTRY_VERIFY(item("search")->hasActiveFocus());
        click(win, "pendingLink2");
        QCOMPARE(QGuiApplication::clipboard()->text(), "private sample");
        QVERIFY(!win->close());
        QTRY_VERIFY(item("confirm"));
        QTest::keyClick(win, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirm"));
        QVERIFY(win->isVisible());
        const auto idle = [&](bool armed) {
            panel.command({{"connected", true}, {"game", "0"}, {"title", "Start a game"},
                           {"players", QVariantList{}}, {"gamepad", QVariantMap{{"canArm", true}, {"canArmLive", true}, {"armed", armed}}}});
        };
        idle(false);
        QTRY_COMPARE(win->property("activeCount").toInt(), 0);
        win->resize(796, 844);
        QTRY_COMPARE(slotsView->property("rows").toInt(), 6);
        QTRY_VERIFY(item("port5"));
        waitForLayout(win);
        for (int i=0; i<6; ++i) {
            const auto id = QString::number(i);
            auto *port = item("port"+id);
            QVERIFY(port);
            auto *plate = findItem(port, "nameplate");
            auto *first = item("input"+id+"_0");
            auto *last = item("input"+id+"_2");
            QVERIFY(plate && first && last);
            const auto field = plate->mapRectToScene(plate->boundingRect());
            const auto start = first->mapRectToScene(first->boundingRect());
            const auto end = last->mapRectToScene(last->boundingRect());
            QCOMPARE(start.left(), field.left());
            QCOMPARE(end.right(), field.right());
            QVERIFY(start.top() - field.bottom() >= 6);
            QVERIFY(!first->isEnabled() && !last->isEnabled());
        }
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(win->grabWindow().save(frames + "/open-ports.png"));
        }
        click(win, "settings");
        QTRY_COMPARE(panel.controllerSetup().value("game").toString(), "idle");
        auto *hint = findItem(profile->contentItem(), "controllerHint");
        QVERIFY(hint);
        QTRY_COMPARE(hint->property("lineCount").toInt(), 2);
        QVERIFY(!hint->property("truncated").toBool());
        const auto textBottom = hint->mapToScene({0, hint->property("contentHeight").toReal()}).y();
        for (auto key : {"copyLaunch", "checkPads"}) {
            auto *button = findItem(profile->contentItem(), key);
            QVERIFY(button);
            QVERIFY(button->mapToScene({0, 0}).y() - textBottom >= 10);
        }
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(profile->grabWindow().save(frames + "/idle-settings.png"));
        }
        click(profile, "done");
        win->resize(882, 648);
        QTRY_VERIFY(!item("sharedMode")->property("latched").toBool());
        click(win, "sharedMode");
        QTRY_VERIFY(item("confirm"));
        QCOMPARE(item("confirm")->property("text").toString(), "Share once");
        QTRY_VERIFY(item("launchChoice"));
        QCOMPARE(item("launchChoice")->property("currentIndex").toInt(), 0);
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(win->grabWindow().save(frames + "/share-next.png"));
        }
        click(win, "launchChoice");
        click(win, "launchChoiceOption1");
        QTRY_COMPARE(item("launchChoice")->property("currentIndex").toInt(), 1);
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(win->grabWindow().save(frames + "/share-next-live.png"));
        }
        QTest::keyClick(win, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirm"));
        click(win, "sharedMode");
        QTRY_VERIFY(item("launchChoice"));
        QCOMPARE(item("launchChoice")->property("currentIndex").toInt(), 0);
        idle(true);
        QTRY_VERIFY(!item("confirm"));
        QTRY_VERIFY(item("padStatus") && item("padStatus")->property("text") == "NEXT LAUNCH");
        click(win, "separateMode");
        QTRY_VERIFY(item("confirm"));
        QCOMPARE(item("confirm")->property("text").toString(), "Cancel sharing");
        QVERIFY(!item("launchChoice"));
        show({{"waiting", true}, {"enabled", true}, {"detected", false}});
        QTRY_VERIFY(!item("confirm"));
        click(win, "separateMode");
        QTRY_VERIFY(item("confirm"));
        QCOMPARE(item("confirm")->property("text").toString(), "Stop sharing");
        QTest::keyClick(win, Qt::Key_Escape);
        live["live"] = "ready";
        live["connectPads"] = true;
        live["controllers"] = 0;
        show(live);
        QTRY_VERIFY(!item("confirm"));
        QTRY_VERIFY(item("padStatus") && item("padStatus")->property("text") == "CONNECT PADS");
        live["live"] = "focus";
        show(live);
        QTRY_COMPARE(panel.session().value("gamepad").toMap().value("live").toString(), "focus");
        QTRY_VERIFY(item("padStatus") && item("padStatus")->property("text") == "CONNECT PADS");
        live.remove("connectPads");
        live["firstPad"] = true;
        live["controllers"] = 2;
        QVariantMap check{{"complete", true}, {"detected", 2}, {"sampled", 2}, {"peak", 2}, {"applied", true}};
        live["check"] = check;
        live["order"] = QVariantList{
            QVariantMap{{"local", true}, {"permitted", true}, {"seen", true}},
            QVariantMap{{"player", 1}, {"permitted", true}, {"seen", true}}};
        show(live);
        click(win, "settings");
        QQuickWindow *prefs = nullptr;
        for (auto *w : QGuiApplication::topLevelWindows())
            if (w->isVisible() && w->objectName() == "settingsWindow") prefs = qobject_cast<QQuickWindow *>(w);
        QVERIFY(prefs);
        QTRY_COMPARE(findItem(prefs->contentItem(), "adapterStatus")->property("text").toString(), "FIRST PAD");
        click(prefs, "checkPads");
        auto result = findItem(prefs->contentItem(), "padResult");
        QVERIFY(result);
        QTRY_VERIFY(result->property("text").toString().contains("2 of 2 detected · 2 at once"));
        auto receipt = findItem(prefs->contentItem(), "padReceipt");
        QVERIFY(receipt);
        QTRY_COMPARE(receipt->property("text").toString(), "The game read shared input during the test.");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/pad-result.png"));
        }
        check["applied"] = false;
        live["check"] = check;
        show(live);
        QTRY_COMPARE(receipt->property("text").toString(), "The game didn’t read shared input during the test.");
        show({{"detected", true}, {"enabled", true}, {"check", check}});
        QTRY_VERIFY(receipt->property("text").toString().contains("No other pad"));
        show({{"canCheck", true}, {"check", QVariantMap{{"complete", true}, {"sampled", 2}, {"detected", 2}, {"peak", 2}}},
              {"order", QVariantList{
                  QVariantMap{{"local", true}, {"model", "PS4"}, {"permitted", true}, {"seen", true}, {"gamepadSlot", 0}},
                  QVariantMap{{"player", 1}, {"model", "Xbox 360"}, {"permitted", true}, {"seen", true}, {"gamepadSlot", 1}},
                  QVariantMap{{"local", true}, {"permitted", true}, {"sampled", false}, {"gamepadSlot", -1}}}}});
        const auto slot = [prefs](int i) {
            auto *row = findItem(prefs->contentItem(), "padSlot" + QString::number(i));
            return row ? row->property("text").toString() : QString{};
        };
        QTRY_COMPARE(slot(0), "—");
        QTRY_COMPARE(slot(1), "01");
        QTRY_COMPARE(slot(2), "?");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/native-check.png"));
        }
        click(prefs, "done");
    }

    void steamOrder()
    {
        QTemporaryDir temp;
        QFile helper(temp.filePath("helper"));
        QVERIFY(helper.open(QIODevice::WriteOnly));
        helper.write(R"(#!/bin/sh
echo '{"connected":true,"players":[{"name":"Mira","external":true}],"canOrder":true,"game":"43","title":"Moon Rally"}'
while IFS= read -r line; do
    case "$line" in
    *'"action":"order"'*)
        echo '{"connected":true,"players":[],"canOrder":true,"game":"43","title":"Moon Rally","gamepad":{"instance":"first","canHandoff":true,"order":[{"local":true,"generation":1,"permitted":true},{"player":1,"generation":2,"permitted":true},{"player":2,"generation":3,"permitted":false}]},"steamOrder":{"token":"123","movable":true,"groupReady":true,"connected":3,"visible":2,"rows":[{"number":2,"type":31},{"number":1,"type":34},{},{},{"number":3,"type":34,"unassigned":true}]}}' ;;
    *'"action":"handoff"'*) printf '%s\n' "$line" > "$0.driver" ;;
    *'"action":"swap"'*) printf '%s\n' "$line" > "$0.move" ;;
    *) printf '%s\n' "$line" ;;
    esac
done
)");
        helper.close();
        QVERIFY(helper.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
        Panel panel({temp.path(), helper.fileName(), [] { return 1; }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed() && panel.session().value("canOrder").toBool());
        QVERIFY(!win->property("ownsSession").toBool());
        QVERIFY(!findItem(win->contentItem(), "missingSlot"));
        panel.setCheckSlots(true);
        QTRY_VERIFY(findItem(win->contentItem(), "missingSlot"));
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(win->grabWindow().save(frames + "/missing-slot.png"));
        }
        click(win, "missingSlot");
        QQuickWindow *prefs = nullptr;
        for (auto *w : QGuiApplication::topLevelWindows())
            if (w->isVisible() && w->objectName() == "settingsWindow") prefs = qobject_cast<QQuickWindow *>(w);
        QVERIFY(prefs);
        QTRY_VERIFY(findItem(prefs->contentItem(), "padLayout4"));
        click(prefs, "done");
        panel.setCheckSlots(false);
        QVERIFY(!findItem(win->contentItem(), "missingSlot"));
        click(win, "settings");
        const auto item = [prefs](const QString &name) { return findItem(prefs->contentItem(), name); };
        QTRY_COMPARE(panel.controllerSetup().value("game").toString(), "current");
        QCOMPARE(item("profileTitle")->property("text").toString(), "Moon Rally");
        QVERIFY(item("copyLaunch") && !panel.launchOption().isEmpty());
        click(prefs, "steamOrder");
        QTRY_VERIFY(item("firstSlot1") && item("padLayout4"));
        QVERIFY(!item("firstSlot4"));
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/make-first.png"));
        }
        click(prefs, "firstSlot1");
        QFile quick(helper.fileName() + ".move");
        QTRY_VERIFY(quick.exists());
        QVERIFY(quick.open(QIODevice::ReadOnly));
        const auto first = quick.readAll();
        QVERIFY(first.contains(R"("from":1)") && first.contains(R"("to":0)"));
        QVERIFY(quick.remove());
        click(prefs, "handoffPage");
        QTRY_VERIFY(item("drivePad1") && item("drivePad2"));
        QVERIFY(!item("drivePad2")->isEnabled() && !item("moveSlot1"));
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/handoff.png"));
        }
        click(prefs, "drivePad1");
        QFile drive(helper.fileName() + ".driver");
        QTRY_VERIFY(drive.exists());
        QVERIFY(drive.open(QIODevice::ReadOnly));
        const auto selected = drive.readAll();
        QVERIFY(selected.contains(R"("instance":"first")"));
        QVERIFY(selected.contains(R"("slot":2)") && selected.contains(R"("generation":2)"));
        click(prefs, "handoffPage");
        click(prefs, "moveSlot0");
        QVERIFY(item("moveSlot0")->property("latched").toBool());
        QCOMPARE(item("moveSlot1")->property("text").toString(), "Swap");
        QVERIFY(item("moveSlot2"));
        QVERIFY(!item("moveSlot4"));
        if (!frames.isEmpty()) {
            QTest::qWait(120);
            QVERIFY(prefs->grabWindow().save(frames + "/steam-order.png"));
        }
        click(prefs, "moveSlot1");
        QFile moves(helper.fileName() + ".move");
        QTRY_VERIFY(moves.exists());
        QVERIFY(moves.open(QIODevice::ReadOnly));
        const auto command = moves.readAll();
        QVERIFY(command.contains("\"from\":0") && command.contains("\"to\":1") && command.contains("\"token\":\"123\""));
        click(prefs, "moveSlot0");
        panel.command({{"connected",true},{"players",QVariantList{}},{"game","44"}});
        QTRY_VERIFY(!item("steamBack") && !item("steamOrder"));
        click(prefs, "done");
    }

    void keyTravel()
    {
        Panel panel(true, 2);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed());
        QTRY_COMPARE(win->property("activeCount").toInt(), 2);
        auto rect = [](QQuickItem *item) { return item->mapRectToScene(item->boundingRect()); };
        const auto item = [win](const QString &name) { return findItem(win->contentItem(), name); };
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        auto capture = [&](const QString &stage) {
            if (frames.isEmpty()) return;
            QTest::qWait(90);
            QVERIFY(win->grabWindow().save(frames + "/" + stage + ".png"));
        };
        capture("rest");
        for (const auto name : {"settings", "link", "end", "input0_0", "input0_1", "separateMode", "sharedMode"}) {
            auto key = item(name);
            QVERIFY(key);
            auto face = findItem(key, "keyFace");
            auto opening = findItem(key, "keyOpening");
            auto legend = findItem(key, "keyLegend");
            auto lamp = findItem(key, "keyLamp");
            QVERIFY(face && opening && legend);
            const auto rest = rect(face), seat = rect(opening), target = rect(key);
            const auto label = rect(legend), lens = lamp ? rect(lamp) : QRectF{};
            const bool latched = key->property("latched").toBool();
            const int travel = latched ? 1 : 2;
            QCOMPARE(rest, seat.translated(0, latched ? 1 : -3));
            QCOMPARE(target.bottom(), seat.bottom());
            QCOMPARE(face->parentItem()->clip(), latched);
            QSignalSpy clicks(key, SIGNAL(clicked()));
            QVERIFY(clicks.isValid());
            QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, target.center().toPoint());
            QTRY_COMPARE(rect(face), rest.translated(0, travel));
            QCOMPARE(rect(opening), seat);
            QCOMPARE(rect(key), target);
            QCOMPARE(rect(legend), label.translated(0, travel));
            if (lamp) QCOMPARE(rect(lamp), lens.translated(0, travel));
            capture(QString("held-") + name);
            QTest::mouseMove(win, {5, 5});
            QTRY_COMPARE(rect(face), rest);
            QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, {5, 5});
            QCOMPARE(clicks.size(), 0);
            QCOMPARE(rect(face), rest);
            QCOMPARE(rect(legend), label);
            QCOMPARE(key->property("latched").toBool(), latched);
        }

        auto *vacant = item("input2_0");
        QVERIFY(vacant && !vacant->isEnabled());
        QSignalSpy disabled(vacant, SIGNAL(clicked()));
        const auto unused = rect(vacant).center().toPoint();
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, unused);
        QVERIFY(!vacant->property("down").toBool());
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, unused);
        QCOMPARE(disabled.size(), 0);

        auto *separate = item("separateMode"), *shared = item("sharedMode");
        QVERIFY(separate->property("latched").toBool());
        click(win, "separateMode");
        QVERIFY(!item("confirm"));
        const auto seat = rect(findItem(shared, "keyOpening"));
        const QPoint lip(qRound(seat.center().x()), qRound(seat.bottom())-1);
        QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, lip);
        QTRY_VERIFY(item("confirm"));
        QVERIFY(separate->property("latched").toBool());
        QTest::keyClick(win, Qt::Key_Escape);
        QTRY_VERIFY(!item("confirm"));
        QVERIFY(separate->property("latched").toBool());
        click(win, "sharedMode");
        click(win, "confirm");
        QTRY_VERIFY(shared->property("latched").toBool());
        QVERIFY(!separate->property("latched").toBool());
        shared->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyPress(win, Qt::Key_Space);
        QCOMPARE(rect(findItem(shared, "keyFace")), seat.translated(0, 2));
        capture("shared-space");
        QTest::keyRelease(win, Qt::Key_Space);
        QCOMPARE(rect(findItem(shared, "keyFace")), seat.translated(0, 1));
        QVERIFY(!item("confirm"));
        auto *pad = item("input0_0");
        const auto before = pad->property("latched").toBool();
        click(win, "input0_0");
        QTRY_COMPARE(pad->property("latched").toBool(), !before);
        pad->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(win, Qt::Key_Space);
        QTRY_COMPARE(pad->property("latched").toBool(), before);
        capture("released");
    }

    void rows()
    {
        Panel panel(true, 12);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        QVERIFY(!engine.rootObjects().isEmpty());
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(win);
        QTRY_COMPARE(panel.friends().size(), 768);
        auto grid = findItem(win->contentItem(), "players");
        auto list = findItem(win->contentItem(), "friends");
        QVERIFY(grid && list);
        QCOMPARE(win->size(), QSize(882, 648));
        QTRY_COMPARE(grid->property("rows").toInt(), 4);
        QCOMPARE(grid->property("count").toInt(), 12);
        QVERIFY(grid->mapRectToScene(grid->boundingRect()).right() < list->mapRectToScene(list->boundingRect()).left());
        const auto scrub = [win](QQuickItem *view) {
            const auto bottom = view->mapToScene({view->width()+6, view->height()-5}).toPoint();
            QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, bottom);
        };
        // The model can complete before the first layout has positioned
        // the rail. Wait for a rendered frame just like other pointer tests.
        QSignalSpy rendered(win, &QQuickWindow::frameSwapped);
        win->update();
        QTRY_VERIFY_WITH_TIMEOUT(!rendered.isEmpty(), 1000);
        scrub(list);
        QTRY_VERIFY_WITH_TIMEOUT(findItem(win->contentItem(), "invite767"), 1200);
        QCOMPARE(grid->property("contentY").toReal(), 0.);
        const auto bottom = list->property("contentY").toReal();
        scrub(grid);
        QTRY_VERIFY_WITH_TIMEOUT(findItem(win->contentItem(), "port11"), 1200);
        QVERIFY(grid->property("contentY").toReal()>0);
        QCOMPARE(list->property("contentY").toReal(), bottom);
        win->resize(980, 940);
        QTRY_COMPARE(grid->property("rows").toInt(), 7);
        win->resize(win->minimumSize());
        QTRY_COMPARE(grid->property("rows").toInt(), 2);
        QVERIFY(list->height() >= 4*48);
        panel.search("alvaro", 0);
        QTRY_COMPARE(panel.friends().size(), 1);
        QSignalSpy filtered(&panel, &Panel::filtered);
        panel.search("  ÁLVARO ", 0);
        QCOMPARE(filtered.size(), 0);
        panel.search("teddy", 2);
        QTRY_VERIFY(!panel.filtering());
        QCOMPARE(panel.friends().size(), 1);
        panel.favorite("3");
        QTRY_VERIFY(panel.friends().isEmpty());
        panel.favorite("3");
        QTRY_COMPARE(panel.friends().size(), 1);
        for (int i=0;i<20;++i) panel.search(QString::number(i),0);
        panel.search("last player", 0);
        QTRY_VERIFY(!panel.filtering());
        QCOMPARE(panel.friends().first().toMap().value("id").toString(), "768");
        panel.search("", 2);
        QTRY_COMPARE(panel.friends().size(), 3);
        QVERIFY(!win->grabWindow().isNull());
    }

    void multilingualNames()
    {
        Panel panel(true, 3);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed());
        QTRY_COMPARE(panel.friends().size(), 768);
        auto list = findItem(win->contentItem(), "friends");
        QVERIFY(list);

        // Use the same names in the directory and in the narrower player cells.
        const QStringList names{"Lark and the Satellites", "نجم", "千の星\nSecond line"};
        QVariantList friends;
        for (int i = 0; i < names.size(); ++i) {
            friends.append(QVariantMap{{"id", QString::number(i+1)}, {"name", names[i]},
                                       {"alias", i == 2 ? "قَمَر" : ""}, {"presence", 0}});
            auto port = findItem(win->contentItem(), "port" + QString::number(i));
            QVERIFY(port);
            auto seat = port->parentItem()->property("seat").toMap();
            seat["name"] = names[i];
            QVERIFY(port->parentItem()->setProperty("seat", seat));
        }
        QVERIFY(list->setProperty("model", friends));
        QTRY_COMPARE(list->property("count").toInt(), names.size());
        QSignalSpy rendered(win, &QQuickWindow::frameSwapped);
        win->update();
        QTRY_VERIFY(!rendered.isEmpty());
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty())
            QVERIFY(win->grabWindow().save(frames + "/names-" + QString::number(win->devicePixelRatio()) + ".png"));

        for (bool directory : {true, false}) {
            QRectF firstStatus;
            for (int i = 0; i < names.size(); ++i) {
                auto button = findItem(win->contentItem(), (directory ? "invite" : "port") + QString::number(i));
                QVERIFY(button);
                auto cell = directory ? button->parentItem() : button;
                auto name = findItem(cell, "rosterName");
                auto status = findItem(cell, "rosterStatus");
                QVERIFY(name && status);
                QCOMPARE(name->property("text").toString(), names[i]);
                QCOMPARE(name->property("lineCount").toInt(), 1);
                QCOMPARE(name->property("horizontalAlignment").toInt(), int(Qt::AlignLeft));
                // Text's natural bounds include the font's full ascent and
                // descent. The clipped item is the visible area of the line.
                QVERIFY(name->clip() && status->clip());
                const auto label = name->mapRectToItem(cell, QRectF({}, name->size()));
                const auto detail = status->mapRectToItem(cell, QRectF({}, status->size()));
                QVERIFY(cell->boundingRect().contains(label));
                QVERIFY(cell->boundingRect().contains(detail));
                QVERIFY(label.bottom() <= detail.top());
                if (!directory) {
                    QVERIFY(label.width() >= 220);
                    const auto input = findItem(win->contentItem(), "input" + QString::number(i) + "_0");
                    QVERIFY(input);
                    const auto key = input->mapRectToItem(cell, input->boundingRect());
                    QVERIFY(label.bottom() <= key.top() && detail.right() <= key.left());
                }
                if (!i) firstStatus = detail;
                QCOMPARE(detail, firstStatus);
            }
        }
    }

    void display()
    {
        Panel panel(true, 36);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_COMPARE(panel.friends().size(), 768);
        QTRY_VERIFY(win->isExposed());
        const auto steamPanel = findItem(win->contentItem(), "steamPanel");
        QVERIFY(steamPanel && !steamPanel->isEnabled());
        const auto area = win->screen()->availableGeometry().size();
        QCOMPARE(win->height(), qMin(648,area.height()));
        QVERIFY(win->height() <= area.height());
        QVERIFY(win->width() <= area.width());
        auto friends = findItem(win->contentItem(), "friendScroll");
        auto players = findItem(win->contentItem(), "playerScroll");
        QVERIFY(friends && players);
        QVERIFY(friends->height() >= 2 * 48);
        const auto offset = [](QQuickItem *pane) { return pane->property("offset").toReal(); };
        auto wheel = [&](QQuickItem *pane, QPoint angle, QPoint pixels, Qt::ScrollPhase phase,
                         bool rail = false) {
            const QPoint pt = pane->mapToScene({rail ? pane->width() - 11 : 60., 20.}).toPoint();
            QWheelEvent event(pt, win->mapToGlobal(pt), pixels, angle, Qt::NoButton, {}, phase, false);
            QCoreApplication::sendEvent(win, &event);
            QVERIFY(event.isAccepted());
        };
        // The helper can publish friends after the first window exposure.
        // Wait for the new model to paint before sampling the pixel art.
        QTRY_VERIFY(findItem(win->contentItem(), "friendBadge"));
        QSignalSpy rendered(win, &QQuickWindow::frameSwapped);
        win->update();
        QTRY_VERIFY(!rendered.isEmpty());
        const auto before = win->grabWindow();
        // Subpixel screen scaling must not blur the pixel art. The badge
        // interior has only foreground ink and the dark backing.
        auto badge = findItem(win->contentItem(), "friendBadge");
        QVERIFY(badge);
        const auto bounds = badge->mapRectToScene(badge->boundingRect());
        const auto scale = win->devicePixelRatio();
        const auto pixels = QRectF(bounds.topLeft() * scale, bounds.size() * scale)
                                .toAlignedRect().adjusted(2, 2, -2, -2);
        QVERIFY(before.rect().contains(pixels));
        int ink = 0;
        for (int y = pixels.top(); y <= pixels.bottom(); ++y) {
            for (int x = pixels.left(); x <= pixels.right(); ++x) {
                const auto color = before.pixelColor(x, y);
                const int peak = qMax(color.red(), qMax(color.green(), color.blue()));
                QVERIFY(peak < 100 || peak > 210);
                if (peak > 210) ++ink;
            }
        }
        QVERIFY(ink > 0 && ink < pixels.width() * pixels.height());
        auto hints = QGuiApplication::styleHints();
        const int original = hints->wheelScrollLines();
        hints->setWheelScrollLines(1);
        wheel(friends, {0, -120}, {0, -15}, Qt::NoScrollPhase);
        QTRY_COMPARE_WITH_TIMEOUT(offset(friends), 32., 1200);
        hints->setWheelScrollLines(3);
        for (int i = 0; i < 8; ++i)
            wheel(friends, {0, -15}, {0, -2}, Qt::NoScrollPhase, true);
        QTRY_COMPARE_WITH_TIMEOUT(offset(friends), 128., 1200);
        wheel(friends, {120, 8}, {15, 1}, Qt::NoScrollPhase);
        QVERIFY(!friends->property("coasting").toBool());
        wheel(friends, {0, -120}, {}, Qt::NoScrollPhase);
        wheel(friends, {0, -32}, {0, -7}, Qt::ScrollUpdate);
        wheel(friends, {0, 1}, {}, Qt::ScrollUpdate);
        wheel(friends, {}, {}, Qt::ScrollEnd);
        QVERIFY(!friends->property("coasting").toBool());
        QCOMPARE(offset(friends), 135.);
        QCOMPARE(offset(players), 0.);
        wheel(players, {0, -120}, {}, Qt::NoScrollPhase);
        QTRY_COMPARE_WITH_TIMEOUT(offset(players), 96., 1200);
        QCOMPARE(offset(friends), 135.);
        hints->setWheelScrollLines(original);
        const auto frame = win->grabWindow();
        // Cached delegates above the grid and below the directory must
        // never paint their icons outside the viewport, even mid-row.
        const auto ratio = win->devicePixelRatio();
        const auto display = QRect(0, 0, frame.width(), qRound(112 * ratio));
        const int footerY = qRound((win->height() - 65) * ratio);
        const auto footer = QRect(0, footerY, frame.width(), frame.height() - footerY);
        QVERIFY(before.copy(display) == frame.copy(display));
        QVERIFY(before.copy(footer) == frame.copy(footer));
        const auto physical = win->size() * win->devicePixelRatio();
        QVERIFY(qAbs(frame.width() - physical.width()) <= 1);
        QVERIFY(qAbs(frame.height() - physical.height()) <= 1);
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty())
            QVERIFY(frame.save(frames + "/scroll-" + QString::number(win->devicePixelRatio()) + ".png"));
        click(win, "filter");
        QTRY_VERIFY(findItem(win->contentItem(), "filterOption2"));
        if (!frames.isEmpty())
            QVERIFY(win->grabWindow().save(frames + "/menu-" + QString::number(win->devicePixelRatio()) +
                                           ".png"));
        click(win, "filterOption2");
        QTRY_COMPARE(panel.friends().size(), 3);
        QTRY_COMPARE(offset(friends), 0.);
    }

    void ordinary()
    {
        const auto root = qEnvironmentVariable("MULTITAP_FIXTURE");
        if (root.isEmpty()) QSKIP("Needs the isolated Steam fixture.");
        QCOMPARE(root, qEnvironmentVariable("PATH"));
        Panel panel({root, root + "/helper", [] { return 0; }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        panel.window = win;
        QTRY_VERIFY(win->isExposed());
        QTRY_VERIFY(panel.session().value("closed").toBool());
        QVERIFY(!win->findChild<QObject *>("profile"));
        QVERIFY(!win->findChild<QObject *>("confirm"));
        panel.Activate("test-token", {});
        QVERIFY(!qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN"));
        QVERIFY(findItem(win->contentItem(), "retry"));
        const auto steamPanel = findItem(win->contentItem(), "steamPanel");
        QVERIFY(steamPanel && !steamPanel->isEnabled());
        QVERIFY(!findItem(win->contentItem(), "openSteam") && !findItem(win->contentItem(), "hostGame"));
        QSignalSpy scans(&panel, &Panel::discovered);
        QSignalSpy states(&panel, &Panel::changed);
        click(win, "retry");
        panel.discover();
        panel.launch("", "ordinary");
        panel.launch("2", "ordinary");
        panel.launch("2", "native");
        panel.launch("", "native");
        QTest::qWait(100);
        QCOMPARE(scans.size(), 0);
        QCOMPARE(states.size(), 0);
        QVERIFY(!QFile::exists("launches") && !QFile::exists("display"));
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) QVERIFY(win->grabWindow().save(frames + "/ordinary.png"));
        QVERIFY(!QFile::exists("wrappers") && !QFile::exists("checks"));
    }

    void hosting()
    {
        const auto root = qEnvironmentVariable("MULTITAP_FIXTURE");
        if (root.isEmpty()) QSKIP("Run with the isolated guest mouse fixture.");
        QCOMPARE(root, qEnvironmentVariable("PATH"));
        QVERIFY(QFile::exists(root + "/helper"));
        const auto read = [](const char *path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        const auto write = [](const char *path, const QByteArray &text) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(text), text.size());
        };
        const auto pid = std::make_shared<std::atomic<int>>(0);
        Panel panel({root, root + "/helper", [pid] { return pid->load(); }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        panel.window = win;
        QTRY_VERIFY(win->isExposed());
        const auto item = [win](const QString &name) { return findItem(win->contentItem(), name); };
        const auto save = [win](const QString &name) {
            const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
            if (frames.isEmpty()) return;
            QTest::qWait(80);
            QVERIFY(win->grabWindow().save(frames + "/" + name + ".png"));
        };
        auto poll = panel.findChild<QTimer *>("presenceTimer");
        auto deadline = panel.findChild<QTimer *>("launchDeadline");
        auto watchdog = panel.findChild<QTimer *>("sessionWatchdog");
        QVERIFY(poll && deadline && watchdog);
        const auto tick = [&] {
            QTRY_VERIFY(poll->isActive());
            poll->stop();
            QVERIFY(QMetaObject::invokeMethod(poll, "timeout"));
        };
        QTRY_VERIFY(item("hostGame"));
        QCOMPARE(panel.display().value("size").toString(), "2560 × 1440");
        QVERIFY(!item("filter")->isEnabled() && !item("search")->isEnabled());
        save("closed");
        click(win, "retry");
        for (int i = 0; i < 20; ++i) panel.retry();
        QTRY_VERIFY(poll->isActive());
        QVERIFY(!QFile::exists("checks") && !QFile::exists("launches"));
        *pid = -1;
        tick();
        QTRY_VERIFY(!item("hostGame") && item("retry"));
        *pid = 0;
        click(win, "retry");
        click(win, "hostGame");
        QTRY_VERIFY(item("games") && item("games")->property("count").toInt() == 6);
        save("picker");
        for (auto key : {Qt::Key_A, Qt::Key_R, Qt::Key_C}) QTest::keyClick(win, key);
        QCOMPARE(item("gameSearch")->property("text").toString().toLower(), "arc");
        QTRY_COMPARE_WITH_TIMEOUT(item("games")->property("count").toInt(), 1, 1000);
        QTRY_VERIFY(item("game0") && item("game0")->property("chosen").toBool());
        QCOMPARE(item("game0")->property("text").toString(), "Árcade Rush");
        QTest::keyClick(win, Qt::Key_Z);
        QTRY_VERIFY(!item("launch")->isEnabled());
        QTest::keyClick(win, Qt::Key_Escape);
        QTRY_VERIFY(!item("gameSearch"));
        QVERIFY(!QFile::exists("launches"));

        // A changed installation must fail before dispatch.
        click(win, "hostGame");
        QTRY_VERIFY(item("game0"));
        QVERIFY(QFile::remove("steamapps/appmanifest_1.acf"));
        click(win, "launch");
        QTRY_VERIFY(item("hostGame"));
        QVERIFY(!QFile::exists("launches"));

        // If Steam starts during confirmation, attach to it and suppress
        // further attempts on permanent failures until the PID changes.
        click(win, "hostGame");
        QTRY_VERIFY(item("game0"));
        write("session", R"({"players":[],"connected":false,"message":"Incompatible","retryable":false})" "\n");
        *pid = 8;
        click(win, "launch");
        QTRY_COMPARE(panel.session().value("reason").toString(), "Incompatible");
        QVERIFY(!item("hostGame") && !item("gameSearch") && item("retry"));
        tick();
        QTRY_VERIFY(poll->interval() == 3000 && poll->isActive());
        QCOMPARE(read("checks").count('\n'), 1);
        QVERIFY(!QFile::exists("launches"));

        // A transient sign-in failure backs off to a finite budget. The
        // presence timer keeps running afterwards without starting helpers.
        write("session", R"({"players":[],"connected":false,"message":"Sign in","retryable":true})" "\n");
        *pid = 7;
        QSignalSpy states(&panel, &Panel::changed);
        QSignalSpy resets(&panel, &Panel::refreshing);
        for (int attempt = 1; attempt <= 6; ++attempt) {
            tick();
            QTRY_COMPARE(read("checks").count('\n'), 1 + attempt);
            QTRY_VERIFY(poll->isActive());
            QCOMPARE(states.size(), attempt == 6 ? 2 : 1);
            QCOMPARE(resets.size(), 0);
        }
        tick();
        QTRY_VERIFY(poll->interval() == 3000 && poll->isActive());
        QCOMPARE(read("checks").count('\n'), 7);
        for (int i = 0; i < 20; ++i) panel.retry();
        QTRY_VERIFY(poll->isActive());
        QCOMPARE(read("checks").count('\n'), 8);

        *pid = -2; // Running but no registered pipe yet.
        tick();
        QTRY_VERIFY(poll->isActive());
        QCOMPARE(read("checks").count('\n'), 8);
        *pid = 0;
        tick();
        QTRY_VERIFY(poll->isActive());
        QVERIFY(!item("openSteam"));
        tick();
        click(win, "openSteam");
        QTRY_COMPARE(read("launches"), "0 \n");
        QCOMPARE(read("wrappers"), "bazzite\n");
        QVERIFY(!item("openSteam") && !item("hostGame") && item("retry"));
        panel.launch("", "ordinary");
        // The detached stub exits without creating a Steam client. This
        // must recover before the 45 second client startup deadline.
        QTRY_VERIFY_WITH_TIMEOUT(item("openSteam"), 8500);
        QVERIFY(!deadline->isActive());
        panel.launch("0;bad", "ordinary");
        QTRY_VERIFY(item("openSteam"));
        QVERIFY(QFile::rename("Xwayland", "server-backup"));
        panel.launch("3", "native");
        QTRY_VERIFY(item("openSteam"));
        QVERIFY(QFile::rename("server-backup", "Xwayland"));
        panel.launch("3", "ordinary");
        QTRY_COMPARE(read("launches"), "0 \n2 -applaunch 3\n");
        QVERIFY(!QFile::exists("display"));
        deadline->start(1);
        QTRY_VERIFY(item("hostGame"));
        QVERIFY(!QSettings().contains("hosting/recent"));

        win->resize(win->minimumSize());
        save("compact");
        click(win, "hostGame");
        QTRY_VERIFY(item("game0"));
        click(win, "mouseFix");
        QTRY_VERIFY(item("profile"));
        save("custom");
        click(win, "profile");
        save("modes");
        const auto keys = panel.display().value("keys").toStringList();
        QVERIFY(keys.contains("1080p"));
        click(win, "profileOption" + QString::number(keys.indexOf("1080p")));
        click(win, "launch");
        QTRY_COMPARE(read("launches").count('\n'), 3);
        QVERIFY(read("launches").endsWith("2 -applaunch 2\n"));
        QVERIFY(read("display").startsWith("--backend wayland -f -W 2560 -H 1440 -w 1920 -h 1080 -r 60 -S fit -- "));
        QCOMPARE(read("server"), ":42 -rootless\n");
        QVERIFY(!QSettings().contains("hosting/recent"));
        write("session", R"({"players":[],"connected":false,"message":"Sign in","retryable":true})" "\n");
        *pid = 9;
        tick();
        QTRY_VERIFY(poll->isActive());
        QVERIFY(panel.session().contains("waiting"));
        save("waiting");
        QVERIFY(item("retry") && !item("hostGame"));
        const auto online = [&](const char *owner) {
            QJsonArray friends;
            for (int i = 0; i < 30; ++i)
                friends.append(QJsonObject{{"id", QString::number(i)}, {"name", "Player " + QString::number(i)},
                                           {"alias", ""}, {"presence", qstrcmp(owner, "43") == 0 && i % 2 ? 0 : 1}});
            write("session", QJsonDocument(QJsonObject{{"owner", owner}, {"friends", friends}})
                                 .toJson(QJsonDocument::Compact) +
                             "\n" R"({"players":[],"connected":true,"game":"2","ready":true,"title":"Sky Circuit"})" "\n");
            write("online", "");
        };
        online("42");
        tick();
        QTRY_COMPARE(panel.friends().size(), 30);
        QTRY_COMPARE(QSettings().value("hosting/2").toString(), "1080p");
        QCOMPARE(QSettings().value("hosting/recent").toString(), "2");
        QVERIFY(!poll->isActive() && !deadline->isActive());
        QVERIFY(!item("retry") && !item("hostGame"));
        win->resize(882, 648);
        click(win, "search");
        for (auto key : {Qt::Key_P, Qt::Key_L, Qt::Key_A, Qt::Key_Y}) QTest::keyClick(win, key);
        click(win, "filter");
        click(win, "filterOption1");
        panel.favorite("2");
        auto list = item("friends");
        QVERIFY(list->setProperty("contentY", 145.));
        watchdog->start(1);
        QTRY_VERIFY(panel.friends().isEmpty());
        tick();
        QTRY_COMPARE(panel.friends().size(), 30);
        QTRY_COMPARE(list->property("contentY").toReal(), 145.);
        QCOMPARE(item("filter")->property("currentIndex").toInt(), 1);
        QCOMPARE(item("search")->property("text").toString(), "play");
        QVERIFY(panel.friends().first().toMap().value("starred").toBool());
        online("43");
        watchdog->start(1);
        QTRY_VERIFY(panel.friends().isEmpty());
        tick();
        QTRY_COMPARE(panel.friends().size(), 30);
        QCOMPARE(item("filter")->property("currentIndex").toInt(), 0);
        QCOMPARE(item("search")->property("text").toString(), "");
        QVERIFY(!panel.friends().first().toMap().value("starred").toBool());
        panel.favorite("3");
        panel.favorite("6");
        // Online favorites, offline favorites, then each presence group
        // in its original order, even after changing favorites.
        QTRY_VERIFY(!panel.filtering());
        const auto ordered = panel.friends();
        const auto id = [&](int i) { return ordered.at(i).toMap().value("id").toString(); };
        QCOMPARE(id(0), "6");
        QCOMPARE(id(1), "3");
        QCOMPARE(id(2), "0");
        QCOMPARE(id(3), "2");
        QCOMPARE(id(16), "1");
        QCOMPARE(id(17), "5");
        panel.favorite("3");
        panel.favorite("6");
        *pid = 0;
        watchdog->start(1);
        QTRY_VERIFY(panel.friends().isEmpty());
        tick();
        QTRY_VERIFY(poll->isActive());
        tick();
        click(win, "hostGame");
        QTRY_VERIFY(item("profile") && item("profile")->property("displayText").toString().startsWith("1080p"));
        *pid = 12;
        tick();
        QTRY_VERIFY(!item("gameSearch") && panel.friends().size() == 30);
        QCOMPARE(read("launches").count('\n'), 3);
        QVERIFY(!QFile::exists("commands"));

        // Full native mode at fractional scale must use 2560x1440 twice.
        // A different reported title must leave the saved profile alone.
        *pid = 0;
        watchdog->start(1);
        QTRY_VERIFY(panel.friends().isEmpty());
        tick();
        QTRY_VERIFY(poll->isActive());
        tick();
        QTRY_VERIFY(item("hostGame"));
        QCOMPARE(read("wrappers").count('\n'), 3);
        QVERIFY(QFile::remove("bazzite-steam")); // Other distributions use steam directly.
        panel.launch("3", "native");
        QTRY_COMPARE(read("launches").count('\n'), 4);
        QVERIFY(read("display").contains("-f -W 2560 -H 1440 -w 2560 -h 1440 -r 60 -S fit -- "));
        *pid = 14;
        tick();
        QTRY_VERIFY(panel.session().value("connected").toBool());
        QVERIFY(!deadline->isActive());
        QCOMPARE(QSettings().value("hosting/recent").toString(), "2");
        QVERIFY(!QSettings().contains("hosting/3"));

        win->resize(882, 648);
        write("session", R"({"owner":"43","friends":[{"id":"1","name":"Pip","presence":1}]})" "\n"
                         R"({"players":[],"connected":true,"game":"2","ready":false,"sessions":false,"title":"Sky Circuit"})" "\n");
        watchdog->start(1);
        QTRY_VERIFY(panel.friends().isEmpty());
        tick();
        QTRY_VERIFY(win->property("friendsOnly").toBool());
        QTRY_VERIFY(item("invite0") && !item("invite0")->isEnabled());
        QVERIFY(item("filter")->isEnabled() && item("search")->isEnabled() && !item("link")->isEnabled());
        save("friends-only");
        write("session", R"({"owner":"43","friends":[{"id":"2","name":"Robin","presence":1}]})" "\n"
                         R"({"players":[{"name":"Pip","id":"1","mask":4,"token":"2","pending":false}],"connected":true,"game":"2","ready":true,"sessions":true,"devices":3,"title":"Sky Circuit"})" "\n");
        watchdog->start(1);
        QTRY_VERIFY(panel.friends().isEmpty());
        tick();
        QTRY_COMPARE(win->property("activeCount").toInt(), 1);
        QTRY_VERIFY(item("input0_0")->isEnabled() && item("input0_1")->isEnabled());
        QVERIFY(!item("input0_2")->isEnabled());
        save("partial");
        click(win, "invite0");
        QTRY_VERIFY(item("confirm"));
        save("partial-invite");
    }

    void compatibility_data()
    {
        QTest::addColumn<QByteArray>("fault");
        QTest::addColumn<bool>("critical");
        QTest::newRow("healthy") << QByteArray() << false;
        QTest::newRow("mouse") << QByteArray("mouse") << false;
        QTest::newRow("adapter") << QByteArray("adapter") << false;
        QTest::newRow("several") << QByteArray("several") << false;
        QTest::newRow("sessions") << QByteArray("sessions") << true;
        QTest::newRow("interface") << QByteArray("interface") << true;
    }

    void compatibility()
    {
        QFETCH(QByteArray, fault);
        QFETCH(bool, critical);
        QTemporaryDir runtime;
        const auto directory = qgetenv("XDG_RUNTIME_DIR");
        if (fault == "adapter") {
            QVERIFY(runtime.isValid());
            qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
            QFile stat("/proc/self/stat");
            QVERIFY(stat.open(QIODevice::ReadOnly));
            const auto row = stat.readAll();
            const auto start = row.mid(row.lastIndexOf(") ") + 2).split(' ').at(19);
            QFile marker(runtime.filePath("multitap-pad-3884860"));
            QVERIFY(marker.open(QIODevice::WriteOnly));
            marker.write(QByteArray::number(QCoreApplication::applicationPid()) + " " + start + " Proton Experimental");
        }
        const auto previous = qgetenv("MULTITAP_TEST_MISSING");
        const auto restore = qScopeGuard([&] {
            if (directory.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", directory);
            if (previous.isNull()) qunsetenv("MULTITAP_TEST_MISSING");
            else qputenv("MULTITAP_TEST_MISSING", previous);
        });
        qputenv("MULTITAP_TEST_MISSING", fault);
        Panel panel({{}, QCoreApplication::applicationDirPath() + "/" MULTITAP_TEST_HOST, [] { return 1; }});
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed());
        QTRY_VERIFY(panel.session().contains("apiIssues"));
        if (fault == "several") {
            win->resize(win->minimumSize());
        }
        // The offscreen surface can still contain the pre-resize image.
        // Compare hover against a frame from the same layout and scale.
        QSignalSpy rendered(win, &QQuickWindow::frameSwapped);
        win->update();
        QTRY_VERIFY(!rendered.isEmpty());
        auto item = [&](const QString &name) { return findItem(win->contentItem(), name); };
        const auto lamp = item("compatibilityLight");
        QVERIFY(lamp);
        QCOMPARE(lamp->isEnabled(), !fault.isEmpty());
        QCOMPARE(lamp->property("critical").toBool(), critical);
        QCOMPARE(item("link")->isEnabled(), !critical);
        const auto steamPanel = item("steamPanel");
        QVERIFY(steamPanel);
        QCOMPARE(steamPanel->isEnabled(), !critical && fault != "several");
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        auto save = [&](const QString &part) {
            if (frames.isEmpty()) return;
            const auto name = QString("%1/api-%2-%3-%4.png").arg(frames, QTest::currentDataTag(), part,
                                                                  QString::number(win->devicePixelRatio()));
            QVERIFY(win->grabWindow().save(name));
        };
        save("light");
        if (fault.isEmpty()) {
            QSignalSpy notices(&panel, &Panel::notice);
            if (!frames.isEmpty()) {
                QTest::mouseMove(win, steamPanel->mapToScene(steamPanel->boundingRect().center()).toPoint());
                QTest::qWait(750);
                save("hint");
            }
            click(win, "steamPanel");
            QTRY_COMPARE(notices.size(), 1);
            QVERIFY(notices.first().first().toString().contains("restart"));
            QVERIFY(panel.session().value("players").toList().isEmpty());
            QVERIFY(!panel.session().value("reserved").toBool());
            save("panel");
            return;
        }
        const auto area = lamp->mapRectToScene(lamp->boundingRect());
        const auto scale = win->devicePixelRatio();
        const auto pixels = QRectF(area.topLeft()*scale, area.size()*scale).toAlignedRect();
        const auto before = win->grabWindow().copy(pixels);
        rendered.clear();
        QTest::mouseMove(win, area.center().toPoint());
        win->update();
        QTRY_VERIFY(!rendered.isEmpty());
        QCOMPARE(win->grabWindow().copy(pixels), before);
        click(win, "compatibilityLight");
        QTRY_VERIFY(item("compatibilitySummary"));
        QTRY_VERIFY(item("dismissCompatibility"));
        // The popup exists before the column and scroll rail are laid out.
        rendered.clear();
        win->update();
        QTRY_VERIFY(!rendered.isEmpty());
        auto list = item("compatibilityList");
        QVERIFY(list && list->height()>0);
        QVERIFY(win->contentItem()->boundingRect().contains(list->mapRectToScene(list->boundingRect())));
        save("report");
        if (fault == "adapter") {
            QVERIFY(panel.session().value("gamepad").toMap().value("issue").toString().contains("Proton"));
            QVERIFY(lamp->property("adapterOnly").toBool());
            QCOMPARE(panel.session().value("gamepad").toMap().value("build").toString(), "Proton Experimental");
            QVERIFY(!item("sharedMode")->isEnabled());
        }
        if (fault == "several") {
            QVERIFY(list->property("contentHeight").toReal() > list->height());
            const auto pt = list->mapToScene(list->boundingRect().center()).toPoint();
            QWheelEvent wheel(pt, win->mapToGlobal(pt), {}, {0,-120}, Qt::NoButton,
                              Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(win, &wheel);
            QVERIFY(wheel.isAccepted());
            QTRY_VERIFY_WITH_TIMEOUT(list->property("contentY").toReal()>0, 1500);
        }
        if (QGuiApplication::platformName() == "offscreen") {
            click(win, "copyCompatibility");
            const auto text = QGuiApplication::clipboard()->text();
            for (const auto &issue : panel.session().value("apiIssues").toList()) {
                for (const auto &field : {"api", "reason", "feature"})
                    QVERIFY(text.contains(issue.toMap().value(field).toString()));
            }
            QVERIFY(!text.contains("Pip") && !text.contains("Robin") && !text.contains("https://"));
        }
        if (fault == "mouse") {
            qunsetenv("MULTITAP_TEST_MISSING");
            auto timer = panel.findChild<QTimer *>("sessionWatchdog");
            QVERIFY(timer);
            timer->start(1);
            QTRY_VERIFY(!lamp->isEnabled());
            QVERIFY(!steamPanel->isEnabled());
            QTRY_VERIFY(!item("compatibilitySummary"));
            QTRY_VERIFY_WITH_TIMEOUT((panel.retry(), panel.session().value("connected").toBool()), 3000);
            QVERIFY(!lamp->isEnabled());
        } else {
            QTest::keyClick(win, Qt::Key_Escape);
            QTRY_VERIFY(!item("compatibilitySummary"));
            if (fault == "adapter") {
                click(win, "settings");
                QQuickWindow *prefs = nullptr;
                for (auto *w : QGuiApplication::topLevelWindows())
                    if (w->isVisible() && w->objectName() == "settingsWindow") prefs = qobject_cast<QQuickWindow *>(w);
                QVERIFY(prefs);
                auto key = [&](const QString &name) { return findItem(prefs->contentItem(), name); };
                QTRY_COMPARE(key("adapterStatus")->property("text").toString(), "SKIPPED");
                QVERIFY(key("checkPads")->isEnabled());
                QVERIFY(!key("controllerHint")->property("truncated").toBool());
                if (!frames.isEmpty()) {
                    QTest::qWait(120);
                    QVERIFY(prefs->grabWindow().save(frames + "/skipped.png"));
                }
                click(prefs, "done");
            }
        }
    }

    void lostContact()
    {
        Panel panel(true, 1);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_VERIFY(win->isExposed());
        QTRY_COMPARE(win->property("activeCount").toInt(), 1);
        click(win,"port0");
        QTRY_VERIFY(findItem(win->contentItem(), "confirm"));
        auto timer = panel.findChild<QTimer *>("sessionWatchdog");
        QVERIFY(timer);
        timer->start(10);
        QTRY_VERIFY(panel.session().contains("reason"));
        QTRY_COMPARE(win->property("activeCount").toInt(), 0);
        QVERIFY(panel.friends().isEmpty());
        QTRY_VERIFY(!findItem(win->contentItem(), "confirm"));
        QVERIFY(!findItem(win->contentItem(), "input0_0")->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT((panel.retry(), panel.session().value("connected").toBool()), 3000);
    }

    void host()
    {
        Panel panel(true, 0);
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"panel", QVariant::fromValue(&panel)}});
        engine.loadFromModule("Multitap.Panel", "Main");
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        QVERIFY(win);
        QTRY_COMPARE(panel.friends().size(), 768);
        QTRY_VERIFY(win->isExposed());
        const auto players = [&] { return panel.session().value("players").toList(); };
        const auto first = [&] { return players().value(0).toMap(); };
        auto port = findItem(win->contentItem(), "port0");
        QVERIFY(port);
        const auto portSize = port->size();
        QVERIFY(!findItem(win->contentItem(), "end")->isEnabled());
        click(win, "invite0");
        QVERIFY(players().isEmpty());
        QTRY_VERIFY(findItem(win->contentItem(), "confirm"));
        const auto invite = win->grabWindow();
        QVERIFY(!invite.isNull());
        // The modal dimmer must stay inside the rounded case.
        for (int x : {1, invite.width()-2})
            for (int y : {1, invite.height()-2})
                QCOMPARE(qAlpha(invite.pixel(x, y)), 0);
        const auto frames = qEnvironmentVariable("MULTITAP_FRAMES");
        if (!frames.isEmpty()) QVERIFY(invite.save(frames + "/invite.png"));
        click(win, "confirm");
        QTRY_VERIFY(first().value("pending").toBool());
        QCOMPARE(first().value("name").toString(), "Pip");
        if (!frames.isEmpty()) QVERIFY(win->grabWindow().save(frames + "/pending.png"));
        click(win, "port0");
        click(win, "confirm");
        QTRY_VERIFY(!first().value("pending").toBool());
        for (int i = 0; i < 3; ++i) {
            click(win, "input0_" + QString::number(i));
            QTRY_COMPARE(first().value("mask").toInt(), (2 << i) - 1);
        }
        click(win, "input0_1");
        QTRY_COMPARE(first().value("mask").toInt(), 5);
        click(win, "link");
        click(win, "confirm");
        QTRY_VERIFY(panel.session().value("reserved").toBool());
        QCOMPARE(players().size(), 1);
        QCOMPARE(findItem(win->contentItem(), "port0")->size(), portSize);
        click(win, "end");
        QTRY_VERIFY(findItem(win->contentItem(), "confirm"));
        QTest::keyClick(win, Qt::Key_Escape);
        QTRY_VERIFY(!findItem(win->contentItem(), "confirm"));
        QCOMPARE(players().size(), 1);
        click(win, "end");
        click(win, "confirm");
        QTRY_VERIFY(players().isEmpty());
        QVERIFY(!panel.session().value("reserved").toBool());
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir home;
    if (!home.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("XDG_CACHE_HOME", home.filePath("cache").toUtf8());
    QGuiApplication app(argc, argv);
    Panel::configureUi();
    reliquary::jobs::DrainOnExit drain;
    WindowTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "window.moc"
