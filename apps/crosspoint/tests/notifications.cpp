#include "../src/controller.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
import reliquary.jobs;
import crosspoint.alerts;
import crosspoint.profiles;
import crosspoint.publication;
import crosspoint.devices;

class Screen final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")
public:
    bool locked = false;
    Q_INVOKABLE Q_SCRIPTABLE bool GetActive() const { return locked; }
};

class DeferredScreen final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.ScreenSaver")
public:
    QDBusMessage request;
    Q_INVOKABLE Q_SCRIPTABLE bool GetActive()
    {
        request = message();
        setDelayedReply(true);
        return false;
    }
};

static QDBusMessage sleepSignal(bool active, const QString &path = "/org/freedesktop/login1")
{
    auto event = QDBusMessage::createSignal(path, "org.freedesktop.login1.Manager", "PrepareForSleep");
    event << active;
    return event;
}

class Script final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Script")
public:
    int runs = 0;
    Q_INVOKABLE Q_SCRIPTABLE void run() { ++runs; }
};

class Scripting final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Scripting")
public:
    Script script;
    QString observer;
    int loads = 0;
    bool busy = false, missing = false;
    bool publish(QDBusConnection bus)
    {
        return bus.registerObject("/Scripting", this, QDBusConnection::ExportScriptableInvokables) &&
               bus.registerObject("/Scripting/Script1", &script, QDBusConnection::ExportScriptableInvokables);
    }
    Q_INVOKABLE Q_SCRIPTABLE int loadScript(const QString &path, const QString &)
    {
        observer = QFileInfo(path).fileName();
        ++loads;
        if (std::exchange(busy, false))
            return -1;
        return std::exchange(missing, false) ? 2 : 1;
    }
    Q_INVOKABLE Q_SCRIPTABLE bool unloadScript(const QString &) { return true; }
};

class FocusWindow final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString desktopFileName MEMBER desktop NOTIFY desktopFileNameChanged)
    Q_PROPERTY(QString resourceClass MEMBER resource NOTIFY windowClassChanged)
public:
    explicit FocusWindow(QString id) : desktop(std::move(id)) {}
    QString desktop, resource;
signals:
    void desktopFileNameChanged();
    void windowClassChanged();
};

class FocusWorkspace final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *activeWindow MEMBER active NOTIFY windowActivated)
public:
    QObject *active = nullptr;
    int calls = 0;
    void activate(FocusWindow &window)
    {
        active = &window;
        emit windowActivated(active);
    }
    Q_INVOKABLE void callDBus(const QString &service, const QString &path, const QString &interface,
                              const QString &method, const QString &app, const QString &observer, bool inspecting)
    {
        ++calls;
        auto call = QDBusMessage::createMethodCall(service, path, interface, method);
        call << app << observer << inspecting;
        QCOMPARE(QDBusConnection::sessionBus().call(call).type(), QDBusMessage::ReplyMessage);
    }
signals:
    void windowActivated(QObject *window);
    void windowRemoved(QObject *window);
};

class Desktop final : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    struct Alert {
        QString title, body;
        QVariantMap hints;
        int duration;
    };
    QList<Alert> received;
    Q_INVOKABLE Q_SCRIPTABLE uint Notify(const QString &app, uint replace, const QString &icon, const QString &title,
                                        const QString &body, const QStringList &actions, const QVariantMap &hints, int duration)
    {
        if (app == "Crosspoint" && !replace && icon == "test-icon" && actions.isEmpty())
            received.append({title, body, hints, duration});
        return received.size();
    }
};

class NotificationTest final : public QObject
{
    Q_OBJECT
    QDBusConnection bus = QDBusConnection::sessionBus();
    Screen screen;
    Desktop desktop;
    const QString saver = "org.freedesktop.ScreenSaver";
    const QString service = "org.freedesktop.Notifications";
    const QString provider = "org.freedesktop.UPower";
    const QString mouse = QString(24, 'a'), headset = QString(24, 'b');

    int mouseRevision(const Controller &owner) const
    {
        QVariantMap report;
        owner.describeMouseReviews(report);
        return report.value(mouse + "/mouseReview").toInt();
    }
    QVariantMap measuredMouse() const
    {
        return {{mouse + "/enabled", true}, {mouse + "/appliedDpi", 1600}};
    }

private slots:
    void initTestCase()
    {
        QVERIFY(qEnvironmentVariableIsSet("CROSSPOINT_PRIVATE_BUS"));
        QVERIFY(!qgetenv("DBUS_SESSION_BUS_ADDRESS").isEmpty());
        QCOMPARE(qgetenv("DBUS_SYSTEM_BUS_ADDRESS"), qgetenv("DBUS_SESSION_BUS_ADDRESS"));
        QVERIFY(bus.registerObject("/ScreenSaver", &screen, QDBusConnection::ExportScriptableInvokables));
        QVERIFY(bus.registerObject("/org/freedesktop/Notifications", &desktop, QDBusConnection::ExportScriptableInvokables));
        QVERIFY(bus.registerService(saver));
        QVERIFY(bus.registerService(service));
    }

    void init() { desktop.received.clear(); }

    void renamedApprovals()
    {
        using namespace crosspoint::publication;
        const QString profile = "Play / Left", renamed = "Play / Right";
        const QJsonObject approved{{"games", QJsonObject{{profile, "730"}}},
            {"profileOutputs", QJsonObject{{profile, QJsonObject{{mouse, "lighting"}}}}}};
        auto disk = approved;
        crosspoint::setOutputPlan(disk, profile, headset, "typing");
        auto next = disk;
        QCOMPARE(crosspoint::planGame(next, renamed, {"730"}, profile), 0);
        const QJsonArray moves{QJsonArray{profile, renamed}};
        const auto notice = append({}, receipt(disk, next, moves));
        QJsonObject held;
        const auto prior = restrictAccess(access(approved), next, &held);
        QVERIFY(prior.value("profileOutputs").toObject().isEmpty());
        const auto result = reviewed(routingFields(approved), prior, next, notice, held);
        const QJsonObject expected{{renamed, QJsonObject{{mouse, "lighting"}}}};
        QCOMPARE(crosspoint::outputPlans(result), expected);
        const auto both = append(append({}, receipt(approved, disk)), receipt(disk, next, moves));
        QCOMPARE(crosspoint::outputPlans(reviewed(routingFields(approved), prior, next, both, held)),
                 crosspoint::outputPlans(next));
    }

    void editorPublication()
    {
        using crosspoint::publication::receipt;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QString first(24, '1'), second(24, '2');
        QJsonObject index{{"games", QJsonObject{{"Arena", "730"}}},
                          {"keyboards", QJsonObject{{first, "lighting"}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        QSignalSpy keyboards(&owner, &Controller::keyboardsChanged);
        QSignalSpy assignments(&owner, &Controller::assignmentsChanged);
        QSignalSpy blocks(&owner, &Controller::gameModeChanged);
        owner.reload();
        QCOMPARE(keyboards.size(), 1); // login honors saved access
        owner.editor = bus.baseService();
        QVERIFY(bus.registerObject("/Receipt", &owner, QDBusConnection::ExportScriptableSlots));
        auto cleanup = qScopeGuard([&] { bus.unregisterObject("/Receipt"); });
        auto notify = [&](const QByteArray &saved) {
            auto call = QDBusMessage::createMethodCall(owner.editor, "/Receipt",
                                                       "org.reliquary.Crosspoint", "PreferencesChanged");
            call << saved;
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
        };
        // A second writer replaced a successful save before its delivery.
        auto edit = index;
        edit["closeToTray"] = false;
        QVERIFY(crosspoint::saveIndex(path, edit));
        auto foreign = edit;
        foreign["keyboards"] = QJsonObject{{first, "typing"}};
        foreign["assignments"] = QJsonObject{{first, true}};
        foreign["gameMode"] = QJsonObject{{first, true}};
        foreign["pin"] = "Arena";
        foreign["cs2"] = QJsonObject{{"token", QString(32, 'a')}, {"port", 12345}};
        foreign["scriptAccess"] = QJsonObject{{"Arena", QJsonObject{{first, QJsonObject{{"keys", true}}}}}};
        QVERIFY(crosspoint::saveIndex(path, foreign));
        notify(receipt(index, edit));
        QVERIFY(owner.closeToTray());
        QCOMPARE(owner.active(), "Desktop");
        QCOMPARE(keyboards.size(), 1);
        QVERIFY(assignments.isEmpty() && blocks.isEmpty());

        // Reopening that file and editing an unrelated setting cannot adopt
        // its ignored pin, script or hardware grants.
        auto reopened = foreign;
        reopened["deviceNames"] = QJsonObject{{second, "Guest keyboard"}};
        QVERIFY(crosspoint::saveIndex(path, reopened));
        notify(receipt(foreign, reopened));
        QCOMPARE(owner.active(), "Desktop");
        QVERIFY(owner.approvedIndex().value("scriptAccess").toObject().isEmpty());
        QCOMPARE(keyboards.size(), 1);
        QVERIFY(assignments.isEmpty() && blocks.isEmpty());

        // The next commit was already on disk. Preserve both legitimate
        // edits, including only the changed device inside each map.
        auto keys = reopened;
        keys["keyboards"] = QJsonObject{{first, "typing"}, {second, "typing"}};
        keys["assignments"] = QJsonObject{{first, true}, {second, true}};
        auto latest = keys;
        latest["gameMode"] = QJsonObject{{first, true}, {second, true}};
        QVERIFY(crosspoint::saveIndex(path, latest));
        notify(receipt(reopened, keys));
        QCOMPARE(keyboards.size(), 1);
        notify(receipt(keys, latest));
        QCOMPARE(keyboards.size(), 2);
        const auto choices = keyboards.last().first().value<QMap<QString, bool>>();
        QCOMPARE(choices.size(), 2);
        QVERIFY(!choices.value(first) && choices.value(second));
        QCOMPARE(assignments.size(), 1);
        QCOMPARE(blocks.size(), 1);
        QCOMPARE(assignments.last().first().value<QSet<QString>>(), QSet<QString>{second});
        QCOMPARE(blocks.last().first().value<QSet<QString>>(), QSet<QString>{second});
        auto removePin = latest;
        removePin.remove("pin");
        QVERIFY(crosspoint::saveIndex(path, removePin));
        notify(receipt(latest, removePin));
        QVERIFY(crosspoint::saveIndex(path, latest));
        notify(receipt(removePin, latest));
        QCOMPARE(owner.active(), "Arena");
        QVERIFY(owner.gameLink().isEmpty());
        auto linked = latest;
        linked["cs2"] = QJsonObject{{"token", QString(32, 'b')}, {"port", 23456}};
        const auto link = receipt(latest, linked);
        QVERIFY(!link.contains(QByteArray(32, 'b')));
        QVERIFY(crosspoint::saveIndex(path, linked));
        notify(link);
        QCOMPARE(owner.gameLink(), linked.value("cs2").toObject());
    }

    void publishedRouting()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto runtime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", dir.path().toUtf8());
        Scripting kwin;
        QVERIFY(bus.registerService("org.kde.KWin"));
        auto cleanup = qScopeGuard([&] {
            bus.unregisterObject("/Scripting", QDBusConnection::UnregisterTree);
            bus.unregisterObject("/Routing");
            bus.unregisterService("org.kde.KWin");
            if (runtime.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", runtime);
        });
        QVERIFY(kwin.publish(bus));
        const auto path = dir.filePath("config");
        const QJsonObject cs{{"token", QString(32, 'a')}, {"port", 23456}};
        QJsonObject index{
            {"games", QJsonObject{{"Arena", "730"}, {"Practice", ""}, {"Quiet", ""}}},
            {"variantOf", QJsonObject{{"Practice", "Arena"}, {"Quiet", "Arena"}}},
            {"disabledProfiles", QJsonArray{"Quiet"}},
            {"alternateIds", QJsonObject{{"Arena", QJsonArray{"launcher"}}}},
            {"macroLibraries", QJsonObject{{"Arena", QString(32, 'e')}}},
            {"follow", true}, {"cs2", cs}};
        crosspoint::setOutputPlan(index, "Practice", mouse, "dpi");
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        QVERIFY(bus.registerObject("/Routing", &owner, QDBusConnection::ExportScriptableSlots));
        owner.start();
        QTRY_COMPARE(kwin.loads, 1);
        auto notify = [&](const QString &method, const QVariantList &args = {}) {
            auto call = QDBusMessage::createMethodCall(bus.baseService(), "/Routing",
                                                       "org.reliquary.Crosspoint", method);
            call.setArguments(args);
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
        };
        notify("Foreground", {"launcher", kwin.observer, false});
        QTRY_COMPARE(owner.active(), "Arena");
        QSignalSpy changed(&owner, &Controller::changed);
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        QSignalSpy speed(&owner, &Controller::outputRequested);
        // Pinning the already active automatic choice and clearing it
        // must reach the editor without reapplying any device settings.
        QVERIFY(owner.following() && !owner.activePinned());
        QVERIFY(crosspoint::setPin(index, "Arena"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_VERIFY(owner.activePinned());
        QCOMPARE(owner.active(), "Arena");
        QCOMPARE(changed.size(), 1);
        QVERIFY(crosspoint::setPin(index, {}));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_VERIFY(!owner.activePinned());
        QCOMPARE(changed.size(), 2);
        QVERIFY(speed.isEmpty() && refresh.isEmpty());
        changed.clear();
        QVERIFY(crosspoint::changeVariant(index, "Practice", "use"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Practice");
        QCOMPARE(speed.size(), 1);
        QCOMPARE(speed.takeFirst(), QVariantList({mouse, true}));
        QVERIFY(crosspoint::setPin(index, "Arena"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Arena");
        QCOMPARE(speed.size(), 1);
        QCOMPARE(speed.takeFirst(), QVariantList({mouse, false}));
        QCOMPARE(owner.gameLink(), cs);
        QVERIFY(crosspoint::changeVariant(index, "Practice", "default"));
        QVERIFY(crosspoint::changeVariant(index, "Quiet", "enable"));
        QVERIFY(crosspoint::setPin(index, "Quiet"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Quiet");
        QVERIFY(speed.isEmpty());
        QCOMPARE(owner.gameLink(), cs);
        QVERIFY(crosspoint::changeVariant(index, "Quiet", "disable"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Practice");
        QVERIFY(!owner.activePinned());
        QCOMPARE(speed.size(), 1);
        QCOMPARE(speed.takeFirst(), QVariantList({mouse, true}));
        QCOMPARE(changed.size(), 4);
        QVERIFY(refresh.isEmpty());

        QVERIFY(crosspoint::setPanelOwner(index, mouse, "rate", "Quiet"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(refresh.size(), 1);
        owner.editor = bus.baseService();
        QVERIFY(crosspoint::writeOverrides(path, "Quiet", {{mouse + "/rate", 500}}));
        notify("ProfileSaved", {"Quiet"});
        QTRY_COMPARE(refresh.size(), 2);
        const auto before = index;
        index["commandSets"] = QJsonObject{{"730", QString(64, 'a')}};
        index["scriptRevision"] = "11111111-1111-1111-1111-111111111111";
        QVERIFY(crosspoint::setPin(index, "Arena"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTest::qWait(80);
        QCOMPARE(owner.active(), "Practice");
        notify("PreferencesChanged", {crosspoint::publication::receipt(before, index)});
        QTRY_COMPARE(owner.active(), "Arena");
        owner.editor.clear();

        // Saturate admission behind an index writer. The refused press must
        // report once. A press admitted before screen lock must not execute.
        namespace jobs = reliquary::jobs;
        auto held = std::make_shared<QSemaphore>();
        const auto release = qScopeGuard([held] { held->release(); });
        QVERIFY(jobs::submit(&owner, "test.writer", jobs::Lane::Write, jobs::Priority::Control,
            [held](std::stop_token) {
                held->tryAcquire(1, 5000);
                return jobs::Delivery{};
            }, {.resource="crosspoint.index"}));
        QSignalSpy refusal(&owner, &Controller::cycleFailed);
        owner.cycleProfile("Arena");
        emit owner.screenAvailable(false);
        int admitted = 0;
        while (jobs::submit(&owner, "test.queue", jobs::Lane::Write, jobs::Priority::Control,
                [](std::stop_token) { return jobs::Delivery{}; }, {.resource="crosspoint.index"})) {
            QVERIFY(++admitted < 1024);
        }
        QVERIFY(admitted > 0);
        emit owner.screenAvailable(true);
        owner.cycleProfile("Arena");
        QCOMPARE(refusal.size(), 1);
        bool retired = false;
        jobs::fence(&owner, [&] { retired = true; }, "crosspoint.index");
        held->release();
        QTRY_VERIFY(retired);
        QCOMPARE(owner.active(), "Arena");
        QCOMPARE(refusal.size(), 1);

        // A cycle and its own inotify event must not replay the switch.
        changed.clear();
        owner.cycleProfile("Arena");
        QTRY_COMPARE(owner.active(), "Practice");
        QTest::qWait(80);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(refresh.size(), 2);
        QCOMPARE(kwin.loads, 1);
        QVERIFY(grants.isEmpty());

        // A changed endpoint invalidates the previous authorization. Neither
        // another file update nor cycling through siblings can restore it.
        auto cycled = crosspoint::readIndex(path);
        QVERIFY(cycled);
        cycled->insert("cs2", QJsonObject{{"token", QString(32, 'b')}, {"port", 23457}});
        QVERIFY(crosspoint::saveIndex(path, *cycled));
        QTRY_VERIFY(owner.gameLink().isEmpty());
        cycled->insert("cs2", cs);
        cycled->insert("keyboards", QJsonObject{{mouse, "typing"}});
        QVERIFY(crosspoint::saveIndex(path, *cycled));
        owner.cycleProfile("Practice");
        QTRY_COMPARE(owner.active(), "Arena");
        QVERIFY(owner.gameLink().isEmpty() && grants.isEmpty());
    }

    void reviewedForegroundMatches()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto runtime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", dir.path().toUtf8());
        Scripting kwin;
        QVERIFY(bus.registerService("org.kde.KWin"));
        auto cleanup = qScopeGuard([&] {
            bus.unregisterObject("/Scripting", QDBusConnection::UnregisterTree);
            bus.unregisterObject("/Matches");
            bus.unregisterService("org.kde.KWin");
            if (runtime.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", runtime);
        });
        QVERIFY(kwin.publish(bus));
        const auto path = dir.filePath("config");
        const QJsonObject cs{{"port", 23456}, {"token", QString(32, 'a')}};
        const QJsonObject dota{{"port", 23457}, {"token", QString(32, 'b')}};
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}, {"Solo", ""}, {"Arena", "730"}, {"Dota", "570"}}},
                          {"cs2", cs}, {"dota2", dota},
                          {"variantOf", QJsonObject{{"Solo", "Game"}}},
                          {"paused", QJsonArray{"Game"}}, {"follow", true},
                          {"ledGames", QJsonObject{{"123", true}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        QVERIFY(bus.registerObject("/Matches", &owner, QDBusConnection::ExportScriptableSlots));
        owner.start();
        QTRY_COMPARE(kwin.loads, 1);
        auto focus = [&](const QString &id) {
            auto call = QDBusMessage::createMethodCall(bus.baseService(), "/Matches",
                                                       "org.reliquary.Crosspoint", "Foreground");
            call << id << kwin.observer << false;
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
        };
        focus("steam_app_123");
        QTRY_VERIFY(owner.listening());
        QCOMPARE(owner.active(), "Desktop");
        QVERIFY(owner.gameLink().isEmpty()); // No SDK standby while paused.
        focus("730");
        QTRY_COMPARE(owner.gameLink(), cs);
        focus("123");
        QTRY_COMPARE(owner.active(), "Desktop");
        QCOMPARE(crosspoint::planMatches(index, "Solo", {"123", "launcher"}, 0), 0);
        QVERIFY(crosspoint::saveIndex(path, index));
        QTest::qWait(60);
        QCOMPARE(owner.active(), "Desktop"); // A plain file event cannot resume.
        QVERIFY(owner.gameLink().isEmpty());
        QVERIFY(owner.acceptMatches(index, "Solo"));
        QCOMPARE(owner.active(), "Game");
        QCOMPARE(owner.gameLink().value("sdk").toString(), "123");
        // Automatic native game selection suspends SDK painting without
        // closing registration. An explicit pin still limits the listener.
        auto native = cs;
        native.insert("sdkStandby", true);
        focus("730");
        QTRY_COMPARE(owner.gameLink(), native);
        QVERIFY(crosspoint::setPin(index, "Arena"));
        QVERIFY(owner.acceptMatches(index, "Game"));
        QCOMPARE(owner.gameLink(), cs);
        QVERIFY(crosspoint::setPin(index, ""));
        QVERIFY(owner.acceptMatches(index, "Game"));
        QCOMPARE(owner.gameLink(), native);
        native = dota;
        native.insert("appid", 570);
        native.insert("sdkStandby", true);
        focus("570");
        QTRY_COMPARE(owner.gameLink(), native);
        auto paused = native;
        paused.remove("sdkStandby");
        paused.insert("sdkPaused", true);
        auto stopped = index;
        stopped.insert("gameLighting", QJsonObject{{"sdk", false}});
        QVERIFY(owner.acceptMatches(stopped, "Game"));
        QCOMPARE(owner.gameLink(), paused);
        focus("123");
        QTRY_COMPARE(owner.active(), "Game");
        QCOMPARE(owner.gameLink(), QJsonObject({{"sdkPaused", true}}));
        focus("570");
        QTRY_COMPARE(owner.gameLink(), paused);
        QVERIFY(owner.acceptMatches(index, "Game"));
        QCOMPARE(owner.gameLink(), paused); // A file event cannot resume.
        owner.reload();
        QTRY_COMPARE(owner.gameLink(), native);
        // A malformed switch cannot leave the socket open. Removing the
        // last grant while paused must retire its cached instance too.
        stopped.insert("gameLighting", QJsonObject{{"sdk", "true"}});
        QVERIFY(owner.acceptMatches(stopped, "Game"));
        QCOMPARE(owner.gameLink(), paused);
        QSignalSpy changed(&owner, &Controller::changed);
        auto revoked = stopped;
        revoked.remove("ledGames");
        QVERIFY(owner.acceptMatches(revoked, "Game"));
        QCOMPARE(changed.size(), 1);
        native.remove("sdkStandby");
        QCOMPARE(owner.gameLink(), native);
        owner.reload();
        QTRY_VERIFY(owner.gameLink().value("sdkStandby").toBool());
        focus("123");
        QTRY_COMPARE(owner.gameLink().value("sdk").toString(), "123");
        focus("launcher");
        QTRY_VERIFY(owner.gameLink().value("sdkStandby").toBool());
        QCOMPARE(owner.active(), "Game");
        QCOMPARE(crosspoint::planMatches(index, "Game", {"123"}), 0);
        QVERIFY(owner.acceptMatches(index, "Game"));
        QCOMPARE(owner.active(), "Desktop");
        QVERIFY(owner.gameLink().value("sdkStandby").toBool());

        // A new sibling, selection and alias can all precede delivery of
        // the first file event. Re-evaluate the already focused launcher.
        QCOMPARE(crosspoint::planGame(index, "Co-op", {}, {}, -1, "Solo"), 0);
        QVERIFY(crosspoint::changeVariant(index, "Co-op", "use"));
        QCOMPARE(crosspoint::planMatches(index, "Co-op", {"123", "launcher"}), 0);
        QVERIFY(owner.acceptMatches(index, "Co-op"));
        QCOMPARE(owner.active(), "Co-op");
        focus("123");
        QTRY_COMPARE(owner.gameLink().value("sdk").toString(), "123");
        QVERIFY(crosspoint::setPin(index, "Solo"));
        QCOMPARE(crosspoint::planMatches(index, "Game", {"123"}, 1), 0);
        QVERIFY(owner.acceptMatches(index, "Game"));
        QCOMPARE(owner.active(), "Solo");
        QVERIFY(owner.gameLink().isEmpty());
        index.remove("ledGames");
        QVERIFY(owner.acceptMatches(index, "Solo"));
        index["ledGames"] = QJsonObject{{"123", true}};
        QCOMPARE(crosspoint::planMatches(index, "Solo", {"123"}, 0), 0);
        QVERIFY(owner.acceptMatches(index, "Solo"));
        QVERIFY(owner.gameLink().isEmpty()); // Resume cannot regrant access.
        QCOMPARE(kwin.loads, 1);
    }

    void reviewedPausedRegistration()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QJsonObject link{{"port", 23456}, {"token", QString(32, 'c')}};
        QJsonObject index{{"games", QJsonObject{{"Arena", "730"}, {"Team", ""}}},
                          {"variantOf", QJsonObject{{"Team", "Arena"}}}, {"cs2", link},
                          {"paused", QJsonArray{"Arena"}}, {"pin", "Team"}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QVERIFY(owner.gameLink().isEmpty());
        QCOMPARE(crosspoint::planMatches(index, "Team", {"730", "launcher"}, 0), 0);
        QVERIFY(owner.acceptMatches(index, "Team"));
        QCOMPARE(owner.gameLink(), link);
        QCOMPARE(crosspoint::planMatches(index, "Arena", {"730"}, 1), 0);
        QVERIFY(owner.acceptMatches(index, "Arena"));
        QCOMPARE(owner.active(), "Team");
        QVERIFY(owner.gameLink().isEmpty());
        // A changed credential is still revoked while the registration
        // is dormant. The ordinary pin change confirms event delivery.
        index["cs2"] = QJsonObject{{"port", 23457}, {"token", QString(32, 'd')}};
        index["pin"] = "Arena";
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Arena");
        index["cs2"] = link;
        QCOMPARE(crosspoint::planMatches(index, "Team", {"730"}, 0), 0);
        QVERIFY(owner.acceptMatches(index, "Team"));
        QVERIFY(owner.gameLink().isEmpty());
        index.remove("cs2");
        QCOMPARE(crosspoint::planMatches(index, "Team", {"321"}), 0);
        QVERIFY(!owner.acceptMatches(index, "Team"));
    }

    void reviewedMatchGuards()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        QJsonObject index{{"games", QJsonObject{{"Game", "101"}, {"Solo", ""}, {"Other", "103"}}},
                          {"variantOf", QJsonObject{{"Solo", "Game"}}}, {"pin", "Solo"},
                          {"commandSets", QJsonObject{{"101", QString(64, 'a')}, {"102", QString(64, 'b')}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QSignalSpy changed(&owner, &Controller::changed);
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        auto linked = index;
        linked["ledGames"] = QJsonObject{{"102", true}};
        QCOMPARE(crosspoint::planMatches(linked, "Game", {"102"}), 0);
        QVERIFY(!owner.acceptMatches(linked, "Solo"));
        linked["cs2"] = QJsonObject{};
        QCOMPARE(crosspoint::planMatches(linked, "Game", {"730"}), 0);
        QVERIFY(!owner.acceptMatches(linked, "Game"));
        QCOMPARE(crosspoint::planMatches(index, "Game", {"102", "steam_app_steam_app_alt"}), 0);
        QVERIFY(!owner.acceptMatches(index, "Other"));
        QVERIFY(!owner.acceptMatches(index, "Missing"));
        owner.editor = bus.baseService();
        QVERIFY(!owner.acceptMatches(index, "Game"));
        owner.editor.clear();
        auto extra = index;
        QCOMPARE(crosspoint::planMatches(extra, "Other", {"456"}), 0);
        QVERIFY(!owner.acceptMatches(extra, "Solo"));
        extra = index;
        extra["scriptAccess"] = QJsonObject{{"Solo", QJsonObject{{mouse, true}}}};
        QVERIFY(!owner.acceptMatches(extra, "Solo"));
        extra = index;
        extra["locks"] = QJsonObject{{mouse + "/assignments", "Game"}};
        QVERIFY(!owner.acceptMatches(extra, "Solo"));
        QVERIFY(changed.isEmpty() && refresh.isEmpty());
        index["keyboards"] = QJsonObject{{mouse, "typing"}};
        index["follow"] = true;
        QVERIFY(crosspoint::changeVariant(index, "Solo", "default"));
        QVERIFY(owner.acceptMatches(index, "Game"));
        QCOMPARE(owner.active(), "Solo");
        QCOMPARE(refresh.size(), 1); // Same pin, different command source.
        QVERIFY(owner.acceptMatches(index, "Solo"));
        QCOMPARE(refresh.size(), 1);
        QCOMPARE(crosspoint::planMatches(index, "Solo", {}, 0), 0);
        QVERIFY(owner.acceptMatches(index, "Game"));
        QCOMPARE(refresh.size(), 2);
        QVERIFY(changed.isEmpty() && grants.isEmpty() && !owner.listening());
    }

    void publishedProfileLifecycle()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QJsonObject link{{"port", 23456}, {"token", QString(32, 'a')}};
        const auto buttons = mouse + "/buttons";
        QJsonObject index{
            {"games", QJsonObject{{"Arena", "730"}}}, {"pin", "Arena"}, {"cs2", link},
            {"alternateIds", QJsonObject{{"Arena", QJsonArray{"launcher"}}}},
            {"backupIds", QJsonObject{{"Arena", "backup"}}},
            {"scriptLinks", QJsonObject{{"Arena", "script"}}},
            {"scriptAccess", QJsonObject{{"Arena", QJsonObject{{"script", true}}}}},
            {"locks", QJsonObject{{buttons, "Arena"}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QCOMPARE(owner.active(), "Arena");
        QCOMPARE(owner.gameLink(), link);
        QSignalSpy changed(&owner, &Controller::changed);
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);

        // A rename must carry the complete identity, including protected
        // locks. An unsolicited event cannot replace those records.
        QCOMPARE(crosspoint::planGame(index, "Ranked", {"730", "launcher"}, "Arena"), 0);
        auto reject = [&](const QString &key, const QJsonObject &value) {
            auto forged = index;
            forged[key] = value;
            QVERIFY(crosspoint::saveIndex(path, forged));
            QTest::qWait(60);
            QCOMPARE(owner.active(), "Arena");
        };
        reject("backupIds", {{"Ranked", "different"}});
        QVERIFY(!owner.approvedIndex().contains("scriptAccess"));
        reject("scriptAccess", {{"Ranked", QJsonObject{{"other", true}}}});
        reject("locks", {{buttons, "Desktop"}});
        reject("alternateIds", {{"Ranked", QJsonArray{"other"}}});
        QVERIFY(changed.isEmpty() && refresh.isEmpty());

        // One final snapshot may include several creations and a rename.
        // Stored IDs must not lose a second Steam prefix during replay.
        QCOMPARE(crosspoint::planGame(index, "Practice", {}, {}, -1, "Ranked"), 0);
        QCOMPARE(crosspoint::planGame(index, "Manual", {}), 0);
        QCOMPARE(crosspoint::planGame(index, "Other", {"steam_app_steam_app_x", "alt"}), 0);
        QCOMPARE(crosspoint::planGame(index, "Dota", {"570"}), 0);
        index["dota2"] = link;
        index["keyboards"] = QJsonObject{{mouse, "typing"}};
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Ranked");
        QVERIFY(!owner.approvedIndex().contains("scriptAccess"));
        QCOMPARE(owner.gameLink(), link);
        QCOMPARE(changed.size(), 1);
        QVERIFY(refresh.isEmpty() && grants.isEmpty());

        auto pin = [&](const QString &name) {
            QVERIFY(crosspoint::setPin(index, name));
            QVERIFY(crosspoint::saveIndex(path, index));
            QTRY_COMPARE(owner.active(), name);
        };
        pin("Dota");
        QVERIFY(owner.gameLink().isEmpty());
        pin("Manual");
        pin("Other");
        pin("Practice");
        QCOMPARE(owner.gameLink(), link);
        QVERIFY(crosspoint::changeVariant(index, "Practice", "use"));
        QCOMPARE(crosspoint::planGame(index, "Solo", {"730", "launcher"}, "Practice"), 0);
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Solo");
        QCOMPARE(owner.gameLink(), link);

        // Revocation still takes effect alongside an invalid catalog edit,
        // and another legitimate rename cannot reinstate the grant.
        auto revoked = index;
        revoked.remove("cs2");
        revoked["commandSets"] = QJsonObject{{"730", QString(64, 'c')}};
        QVERIFY(crosspoint::saveIndex(path, revoked));
        QTRY_VERIFY(owner.gameLink().isEmpty());
        QCOMPARE(crosspoint::planGame(index, "Solo 2", {"730", "launcher"}, "Solo"), 0);
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Solo 2");
        QVERIFY(owner.gameLink().isEmpty() && grants.isEmpty() && refresh.isEmpty());
    }

    void publishedCopyUndo()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QString id = "12345678-1234-1234-1234-123456789abc";
        const QJsonObject base{{"games", QJsonObject{{"Source", "123"}, {"Target", "234"}}},
                               {"pin", "Source"}};
        auto copy = base;
        QCOMPARE(crosspoint::planGame(copy, "Copy", {}, {}, -1, "Target"), 0);
        copy["macroLibraries"] = QJsonObject{{"Target", id}};
        QVERIFY(crosspoint::saveIndex(path, base));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        auto forged = copy;
        forged["macroLibraries"] = QJsonObject{{"Source", id}};
        forged["pin"] = "Copy";
        QVERIFY(crosspoint::saveIndex(path, forged));
        QTest::qWait(60);
        QCOMPARE(owner.active(), "Source");
        forged["macroLibraries"] = QJsonObject{{"Target", id}, {"Source", id}};
        QVERIFY(crosspoint::saveIndex(path, forged));
        QTest::qWait(60);
        QCOMPARE(owner.active(), "Source");
        auto selected = copy;
        selected["pin"] = "Copy";
        QVERIFY(crosspoint::saveIndex(path, selected));
        QTRY_COMPARE(owner.active(), "Copy");

        // Removing the currently pinned sibling cannot masquerade as Undo.
        QVERIFY(crosspoint::saveIndex(path, base));
        QTest::qWait(60);
        QCOMPARE(owner.active(), "Copy");
        QVERIFY(crosspoint::saveIndex(path, copy));
        QTRY_COMPARE(owner.active(), "Source");
        owner.reload();
        // After login no in-memory history exists. Undo removes only the
        // fresh sibling and its family's first, now unused library. The
        // source's first backup may be published alongside that Undo.
        auto next = base;
        next["backupIds"] = QJsonObject{{"Source", "a1234567-0000-0000-0000-000000000001"}};
        QVERIFY(crosspoint::saveIndex(path, next));
        QTest::qWait(60);
        next["pin"] = "Target";
        QVERIFY(crosspoint::saveIndex(path, next));
        QTRY_COMPARE(owner.active(), "Target");
    }

    void publishedBackupIdentities()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QString desktopId = "a1234567-0000-0000-0000-000000000001";
        const QString defaultsId = "a1234567-0000-0000-0000-000000000002";
        const QString siblingId = "a1234567-0000-0000-0000-000000000003";
        const QString fresh = "a1234567-0000-0000-0000-000000000004";
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}, {"Practice", ""}}},
                          {"variantOf", QJsonObject{{"Practice", "Game"}}}, {"pin", "Game"}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QSignalSpy changed(&owner, &Controller::changed);
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        const QJsonObject ids{{"Desktop", desktopId}, {"Defaults", defaultsId}, {"Practice", siblingId}};
        index["backupIds"] = ids;
        index["keyboards"] = QJsonObject{{mouse, "typing"}};
        QVERIFY(crosspoint::saveIndex(path, index));
        QTest::qWait(60);
        auto reject = [&](const QString &key, const QJsonValue &value, bool move = false) {
            auto candidate = index;
            auto entries = ids;
            if (move)
                entries.remove("Practice");
            entries.insert(key, value);
            candidate["backupIds"] = entries;
            candidate["pin"] = "Practice";
            QVERIFY(crosspoint::saveIndex(path, candidate));
            QTest::qWait(60);
            QCOMPARE(owner.active(), "Game");
        };
        reject("Practice", fresh);
        reject("Game", siblingId, true);
        reject("Game", siblingId);
        reject("Defaults", QJsonValue::Undefined);
        reject("Unknown", fresh);
        reject("Game", fresh.toUpper());
        reject("Game", "00000000-0000-0000-0000-000000000000");
        QVERIFY(changed.isEmpty() && refresh.isEmpty() && grants.isEmpty());

        // The sibling keeps its old ID. Both the newly named root and a
        // new standalone game receive their first IDs in this same event.
        QCOMPARE(crosspoint::planGame(index, "Ranked", {"123"}, "Game"), 0);
        QCOMPARE(crosspoint::planGame(index, "Solo", {"123"}, "Practice"), 0);
        QCOMPARE(crosspoint::planGame(index, "Other", {}), 0);
        auto entries = index.value("backupIds").toObject();
        entries.insert("Ranked", fresh);
        entries.insert("Other", "a1234567-0000-0000-0000-000000000005");
        index["backupIds"] = entries;
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Ranked");

        // Once backed up, the new game cannot be removed as a fresh
        // creation, then silently reintroduced with a different identity.
        auto removed = index;
        entries.remove("Other");
        removed["backupIds"] = entries;
        removed["games"] = QJsonObject{{"Ranked", "123"}, {"Solo", ""}};
        QVERIFY(crosspoint::saveIndex(path, removed));
        QTest::qWait(60);
        auto replaced = index;
        entries.insert("Other", "a1234567-0000-0000-0000-000000000006");
        replaced["backupIds"] = entries;
        replaced["pin"] = "Other";
        QVERIFY(crosspoint::saveIndex(path, replaced));
        QTest::qWait(60);
        QCOMPARE(owner.active(), "Ranked");
        index["pin"] = "Solo";
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Solo");
        QVERIFY(refresh.isEmpty() && grants.isEmpty());
    }

    void profileNameGuards()
    {
        QJsonObject index{{"games", QJsonObject{{"Arena", "730"}}}, {"pin", "Arena"},
                          {"scriptAccess", QJsonObject{{"Old", QJsonObject{{"script", true}}}}},
                          {"locks", QJsonObject{{mouse + "/buttons", "Other"}}}};
        const auto before = index;
        QVERIFY(crosspoint::planGame(index, "Old", {"730"}, "Arena") < 0);
        QVERIFY(crosspoint::planGame(index, "Other", {}, {}, -1, "Arena") < 0);
        QVERIFY(crosspoint::planStoredGame(index, "Manual", {"other", "570"}) < 0);
        QCOMPARE(index, before);
        QCOMPARE(crosspoint::planGame(index, "Arena", {"730"}, "Arena"), 0);
        QCOMPARE(index, before);
    }

    void pinnedCommandCatalog()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        QJsonObject games{{"Arena", "101"}, {"Practice", ""}, {"Other", "103"}};
        QJsonObject catalogs{{"101", QString(64, 'a')}, {"102", QString(64, 'b')}};
        QJsonObject index{{"games", games}, {"pin", "Practice"}, {"commandSets", catalogs},
                          {"variantOf", QJsonObject{{"Practice", "Arena"}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QCOMPARE(owner.active(), "Practice");
        QVERIFY(owner.gameLink().isEmpty());
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        auto publish = [&] {
            index["games"] = games;
            index["commandSets"] = catalogs;
            QVERIFY(crosspoint::saveIndex(path, index));
            owner.reload();
            QCOMPARE(owner.active(), "Practice");
            QVERIFY(owner.gameLink().isEmpty());
        };
        games["Arena"] = "102";
        publish();
        QCOMPARE(refresh.size(), 1);
        catalogs["102"] = QString(64, 'c');
        publish();
        QCOMPARE(refresh.size(), 2);
        catalogs["103"] = QString(64, 'd');
        publish();
        QCOMPARE(refresh.size(), 2);
        catalogs.remove("102");
        publish();
        QCOMPARE(refresh.size(), 3);
        // An untrusted revision and a simultaneous pin must both be ignored.
        catalogs["102"] = QString(64, 'e');
        index["commandSets"] = catalogs;
        index["pin"] = "Other";
        QVERIFY(crosspoint::saveIndex(path, index));
        QTest::qWait(80);
        QCOMPARE(owner.active(), "Practice");
        QCOMPARE(refresh.size(), 3);
        QVERIFY(grants.isEmpty());
    }

    void publicationGuards()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QJsonObject link{{"port", 23456}, {"token", QString(32, 'c')}};
        QJsonObject index{
            {"games", QJsonObject{{"Game", "730"}, {"Second", ""}, {"Other", "123"}}},
            {"variantOf", QJsonObject{{"Second", "Game"}}},
            {"paused", QJsonArray{"Game"}}, {"cs2", link},
            {"keyboards", QJsonObject{{mouse, "lighting"}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QSignalSpy changed(&owner, &Controller::changed);
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        auto extra = index;
        extra["keyboards"] = QJsonObject{{mouse, "typing"}, {headset, "lighting"}};
        extra["follow"] = true;
        extra["closeToTray"] = false;
        extra["keyboardPower"] = QJsonObject{{mouse, QJsonObject{{"low", "pulse"}}}};
        QVERIFY(crosspoint::saveIndex(path, extra));
        QTRY_VERIFY(owner.PowerStatus(mouse)["monitoring"].toBool());
        QVERIFY(grants.isEmpty() && changed.isEmpty() && refresh.isEmpty());
        QVERIFY(owner.closeToTray());
        QVERIFY(crosspoint::changeVariant(index, "Second", "default"));
        QVERIFY(crosspoint::setPin(index, "Second"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Second");
        QVERIFY(owner.gameLink().isEmpty());
        changed.clear();
        auto reject = [&](const QString &field, const QJsonValue &value) {
            auto tampered = index;
            tampered[field] = value;
            tampered["pin"] = "Other";
            QVERIFY(crosspoint::saveIndex(path, tampered));
            QTest::qWait(60);
            QCOMPARE(owner.active(), "Second");
        };
        reject("games", QJsonObject{{"Game", ""}, {"Second", "570"}, {"Other", "123"}});
        reject("alternateIds", QJsonObject{{"Second", QJsonArray{"other"}}});
        reject("paused", QJsonArray{});
        reject("macroLibraries", QJsonObject{{"Second", QString(32, 'a')}});
        reject("locks", QJsonObject{{mouse + "/buttons", "Game"}});
        QVERIFY(changed.isEmpty() && refresh.isEmpty());
        index.remove("keyboards");
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(grants.size(), 1);
        index["keyboards"] = QJsonObject{{mouse, "typing"}};
        QVERIFY(crosspoint::setPin(index, "Other"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Other");
        QCOMPARE(grants.size(), 1);
    }

    void unchangedFallback()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}, {"Second", ""}}},
                          {"variantOf", QJsonObject{{"Second", "Game"}}}, {"paused", QJsonArray{}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QCOMPARE(owner.active(), "Desktop");
        QVERIFY(crosspoint::changeVariant(index, "Second", "default"));
        QVERIFY(crosspoint::changeVariant(index, "Game", "default"));
        QVERIFY(!index.contains("paused"));
        QVERIFY(crosspoint::setPin(index, "Second"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Second");
        // The same equivalence must work in reverse on a subsequent save.
        index["paused"] = QJsonArray{};
        QVERIFY(crosspoint::setPin(index, {}));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Desktop");
    }

    void acceptedProfileSnapshot()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QString rate = mouse + "/rate", color = headset + "/baseColor";
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}, {"Other", "456"}}},
                          {"locks", QJsonObject{{rate, "Game"}, {headset + "/lighting", "Game"}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        QVERIFY(crosspoint::writeOverrides(path, "Game", {{rate, 500}, {color, "#345678"}}));
        QVERIFY(crosspoint::writeOverrides(path, "Other", {{rate, 250}}));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        owner.editor = bus.baseService();
        // An unapproved edit changes the saved index while the editor owns it.
        index["locks"] = QJsonObject{{rate, "Other"}};
        index["assignments"] = QJsonObject{{headset, true}};
        QVERIFY(crosspoint::saveIndex(path, index));
        const crosspoint::ProfileSnapshot frame(path, owner.active(), owner.approvedIndex());
        QVERIFY(crosspoint::keyboardGrants(frame.index(), "assignments").isEmpty());
        const auto mouseSettings = frame.layers(mouse);
        QVERIFY(mouseSettings);
        QCOMPARE(mouseSettings->active.value(rate).toInt(), 500);
        // Subsequent consumers of this revision still get the same layers.
        auto second = frame;
        QVERIFY(crosspoint::writeOverrides(path, "Game", {{rate, 1000}, {color, "#123456"}}));
        const auto lights = second.layers(headset);
        QVERIFY(lights);
        QCOMPARE(lights->active.value(color).toString(), "#345678");
        const crosspoint::ProfileSnapshot next(path, owner.active(), owner.approvedIndex());
        const auto changed = next.layers(mouse);
        QVERIFY(changed);
        QCOMPARE(changed->active.value(rate).toInt(), 1000);
        owner.editor.clear();
        owner.reload();
        const crosspoint::ProfileSnapshot accepted(path, owner.active(), owner.approvedIndex());
        const auto redirected = accepted.layers(mouse);
        QVERIFY(redirected);
        QCOMPARE(redirected->active.value(rate).toInt(), 250);
    }

    void scopedProfilePublication_data()
    {
        QTest::addColumn<bool>("asynchronous");
        QTest::newRow("direct") << false;
        QTest::newRow("resident") << true;
    }

    void scopedProfilePublication()
    {
        QFETCH(bool, asynchronous);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QString rate = mouse + "/rate", key = mouse + "/g4";
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}, {"Other", "456"}}},
                          {"locks", QJsonObject{{mouse + "/rate", "Game"}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        index = *crosspoint::readIndex(path);
        Controller owner(path, dir.filePath("empty"));
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        QSignalSpy grants(&owner, &Controller::assignmentsChanged);
        if (asynchronous) owner.start();
        else owner.reload();
        QTRY_COMPARE(refresh.size(), 1); // Initial lock.
        QTest::qWait(60);
        QJsonObject current{{"Defaults", QJsonObject{}}, {"Desktop", QJsonObject{}},
                            {"Game", QJsonObject{}}, {"Other", QJsonObject{}}};
        const auto publish = [&](const QString &name, const QString &field, const QJsonValue &value) {
            auto next = current;
            auto data = current.value(name).toObject();
            data.insert(field, value);
            next.insert(name, data);
            QVERIFY(crosspoint::publishOverrides(path, index, current, next));
            current = next;
        };
        publish("Other", key, "key:A"); // Inactive.
        publish("Game", key, "key:B");  // Owns report rate only.
        publish("Desktop", rate, 500);  // Hidden behind the lock.
        QTest::qWait(80);
        QCOMPARE(refresh.size(), 1);
        publish("Game", rate, 250);
        QTRY_COMPARE(refresh.size(), 2);
        QCOMPARE(refresh.last().first().value<QSet<QString>>(), QSet<QString>{rate});
        publish("Defaults", key, "key:C");
        QTRY_COMPARE(refresh.size(), 3);
        QCOMPARE(refresh.last().first().value<QSet<QString>>(), QSet<QString>{mouse + "/buttons"});
        publish("Desktop", key, "key:D");
        QTRY_COMPARE(refresh.size(), 4);
        QVERIFY(crosspoint::setPin(index, "Other"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Other");
        QTest::qWait(60);
        publish("Desktop", key, "off");
        QTest::qWait(80);
        QCOMPARE(refresh.size(), 4);
        // External writes have no trusted ProfileSaved signal. The next
        // exchange must catch up even when it only changed another game.
        auto external = current.value("Other").toObject();
        external.insert(key, "key:F");
        QVERIFY(crosspoint::writeOverrides(path, "Other", external));
        current.insert("Other", external);
        publish("Desktop", key, "key:E");
        QTRY_COMPARE(refresh.size(), 5);
        QVERIFY(grants.isEmpty());
    }

    void linkedMacroPublication()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        const QString library = "00000000-0000-4000-8000-00000000000c";
        const QString id = "10000000-0000-4000-8000-00000000000a";
        const auto entries = [&](const QString &action) {
            QJsonObject step{{"action", action}, {"hold", 40}, {"pause", 0}};
            QJsonObject macro{{"type", "macro"}, {"name", "Test"}, {"mode", "once"}, {"delay", 0},
                              {"press", QJsonArray{step}}, {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
            return QJsonObject{{id, macro}};
        };
        const QJsonObject link{{"type", "macroLink"}, {"library", library}, {"id", id}};
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}}},
                          {"macroLibraries", QJsonObject{{"Game", library}}},
                          {"locks", QJsonObject{{mouse + "/buttons", "Game"}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        index = *crosspoint::readIndex(path);
        QVERIFY(crosspoint::saveMacroLibrary(path, library, {}, entries("key:A")));
        const QJsonObject bindings{{mouse + "/g4", link}};
        QVERIFY(crosspoint::writeOverrides(path, "Game", bindings));
        Controller owner(path, dir.filePath("empty"));
        owner.reload();
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        const QJsonObject first{{"Defaults", QJsonObject{}}, {"Desktop", QJsonObject{}}, {"Game", bindings}};
        auto second = first;
        second.insert("Desktop", QJsonObject{{mouse + "/g4", "off"}});
        QVERIFY(crosspoint::publishOverrides(path, index, first, second));
        QTest::qWait(80);
        QVERIFY(refresh.isEmpty());
        QVERIFY(crosspoint::saveMacroLibrary(path, library, entries("key:A"), entries("key:B")));
        QVERIFY(crosspoint::publishOverrides(path, index, second, first));
        QTRY_COMPARE(refresh.size(), 1);
        QVERIFY(crosspoint::saveMacroLibrary(path, library, entries("key:B"), {}));
        QVERIFY(crosspoint::publishOverrides(path, index, first, second));
        QTRY_COMPARE(refresh.size(), 2);
        QVERIFY(crosspoint::saveMacroLibrary(path, library, {}, entries("key:B")));
        QVERIFY(crosspoint::publishOverrides(path, index, second, first));
        QTRY_COMPARE(refresh.size(), 3);
    }

    void firstRoutingPublication()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("config");
        Controller owner(path, dir.filePath("empty"));
        QSignalSpy changed(&owner, &Controller::changed);
        QSignalSpy refresh(&owner, &Controller::refreshOutput);
        owner.start();
        QTRY_COMPARE(changed.size(), 1);
        QJsonObject index;
        QVERIFY(crosspoint::setPanelOwner(index, mouse, "sensitivity", "Desktop"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(refresh.size(), 1);
        QVERIFY(crosspoint::saveIndex(path, index));
        QTest::qWait(80);
        QCOMPARE(refresh.size(), 1);
    }

    void mouseLockWatch()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Controller owner(dir.path(), dir.path());
        QJsonObject index;
        crosspoint::setOutputPlan(index, "Desktop", mouse, "dpi");
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        owner.reload();
        owner.editor = bus.baseService();
        QVERIFY(bus.registerObject("/Mouse", &owner, QDBusConnection::ExportScriptableSlots));
        auto cleanup = qScopeGuard([&] { bus.unregisterObject("/Mouse"); });
        QSignalSpy access(&owner, &Controller::screenAvailable);
        const auto start = [&] {
            auto call = QDBusMessage::createMethodCall(owner.editor, "/Mouse", "org.reliquary.Crosspoint", "Perform");
            owner.observeOutput(measuredMouse());
            call.setArguments({mouse, "reviewMouse", 1});
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
            QTRY_VERIFY(!access.isEmpty() && access.last().first().toBool());
            access.clear();
            const auto revision = mouseRevision(owner);
            QVERIFY(revision > 0);
            call.setArguments({mouse, "allowMouse", revision});
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
            QCOMPARE(mouseRevision(owner), 0);
            owner.observeOutput({{mouse + "/enabled", true}, {mouse + "/software", false}, {mouse + "/busy", true}});
            call.setArguments({mouse, "reviewMouse", 0});
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
            QVERIFY(access.isEmpty());
        };
        start();
        owner.observeOutput({{mouse + "/enabled", false}, {mouse + "/busy", false}, {mouse + "/error", true}});
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.takeFirst().first().toBool());
        start();
        owner.observeOutput({{mouse + "/enabled", true}, {mouse + "/software", true}});
        owner.observeOutput({});
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.first().first().toBool());
    }

    void endSoftwareControl_data()
    {
        QTest::addColumn<bool>("keepDpi");
        QTest::addColumn<bool>("listenerLost");
        QTest::newRow("user-stop") << false << false;
        QTest::newRow("user-downgrade") << true << false;
        QTest::newRow("listener-stop") << false << true;
        QTest::newRow("listener-downgrade") << true << true;
    }

    void endSoftwareControl()
    {
        QFETCH(bool, keepDpi);
        QFETCH(bool, listenerLost);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Controller owner(dir.path(), dir.path());
        QJsonObject index{{"games", QJsonObject{{"Arena", "123"}}}, {"pin", "Arena"}};
        crosspoint::setOutputPlan(index, "Arena", mouse, "dpi");
        if (keepDpi)
            crosspoint::setOutputPlan(index, "Desktop", mouse, "dpi");
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        owner.reload();
        owner.editor = bus.baseService();
        QVERIFY(bus.registerObject("/Software", &owner, QDBusConnection::ExportScriptableSlots));
        auto cleanup = qScopeGuard([&] { bus.unregisterObject("/Software"); });
        auto send = [&](const QString &action, int value = 0) {
            auto call = QDBusMessage::createMethodCall(owner.editor, "/Software", "org.reliquary.Crosspoint", "Perform");
            call.setArguments({mouse, action, value});
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
        };
        QSignalSpy speed(&owner, &Controller::outputRequested);
        QSignalSpy effects(&owner, &Controller::effectRequested);
        owner.observeOutput(measuredMouse());
        QSignalSpy access(&owner, &Controller::screenAvailable);
        send("reviewMouse", 1);
        QTRY_VERIFY(!access.isEmpty() && access.last().first().toBool());
        send("allowMouse", mouseRevision(owner));
        QCOMPARE(effects.size(), 1);
        owner.observeOutput({{mouse + "/enabled", true}, {mouse + "/software", true}});
        send("reviewMouse");
        index.remove("pin");
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        owner.reload();
        QCOMPARE(owner.active(), "Desktop");
        QVERIFY(speed.isEmpty());
        effects.clear();
        if (listenerLost)
            owner.observeOutput({{mouse + "/enabled", true}, {mouse + "/software", false}});
        else
            send("stopMouse");
        QCoreApplication::sendPostedEvents(&owner, QEvent::MetaCall);
        if (keepDpi) {
            QVERIFY(speed.isEmpty());
            QCOMPARE(effects.size(), listenerLost ? 0 : 1);
        } else {
            QCOMPARE(speed.size(), 1);
            QCOMPARE(speed.last(), QVariantList({mouse, false}));
            send("allowMouse");
            QVERIFY(effects.isEmpty());
        }
    }

    void mouseReview()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Controller owner(dir.path(), dir.path());
        QJsonObject index{{"games", QJsonObject{{"Arena", "123"}}}};
        for (auto name : {"Arena", "Desktop"})
            crosspoint::setOutputPlan(index, name, mouse, "dpi");
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        owner.reload();
        owner.editor = bus.baseService();
        QVERIFY(bus.registerObject("/Review", &owner, QDBusConnection::ExportScriptableSlots));
        auto cleanup = qScopeGuard([&] { bus.unregisterObject("/Review"); });
        auto send = [&](const QString &action, int value) {
            auto call = QDBusMessage::createMethodCall(owner.editor, "/Review", "org.reliquary.Crosspoint", "Perform");
            call.setArguments({mouse, action, value});
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
        };
        QSignalSpy effects(&owner, &Controller::effectRequested);
        QSignalSpy access(&owner, &Controller::screenAvailable);
        owner.observeOutput(measuredMouse());
        auto revision = mouseRevision(owner);
        QVERIFY(revision > 0);
        send("allowMouse", revision);
        QVERIFY(effects.isEmpty());
        send("reviewMouse", 1);
        QTRY_VERIFY(!access.isEmpty() && access.last().first().toBool());
        owner.observeOutput(measuredMouse());
        QCOMPARE(mouseRevision(owner), revision);
        send("allowMouse", 0);
        QVERIFY(effects.isEmpty());

        auto changed = [&] {
            owner.observeOutput(measuredMouse());
            QVERIFY(mouseRevision(owner) > 0);
            QVERIFY(mouseRevision(owner) != revision);
            send("allowMouse", revision);
            QVERIFY(effects.isEmpty());
            revision = mouseRevision(owner);
        };
        owner.attachmentChanged(mouse);
        changed();
        auto busy = measuredMouse();
        busy.insert(mouse + "/busy", true);
        owner.observeOutput(busy);
        changed();
        index.insert("pin", "Arena");
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        owner.reload();
        QCOMPARE(owner.active(), "Arena");
        index.remove("pin");
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        owner.reload();
        QCOMPARE(owner.active(), "Desktop");
        changed();
        QVERIFY(QMetaObject::invokeMethod(&owner, "screenLocked", Q_ARG(bool, true)));
        send("allowMouse", mouseRevision(owner));
        QVERIFY(effects.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(&owner, "screenLocked", Q_ARG(bool, false)));
        changed();
        send("allowMouse", revision);
        send("allowMouse", revision);
        QCOMPARE(effects.size(), 1);
        send("reviewMouse", 0);
    }

    void dpiTrialGuard_data()
    {
        QTest::addColumn<QString>("transition");
        for (auto name : {"active", "locked", "release", "disable", "allowMouse", "stopMouse", "profile", "return", "reattach"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void dpiTrialGuard()
    {
        QFETCH(QString, transition);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Controller owner(dir.path(), dir.path());
        QJsonObject index;
        crosspoint::setOutputPlan(index, "Desktop", mouse, "dpi");
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        owner.reload();
        owner.editor = bus.baseService();
        QVERIFY(bus.registerObject("/Trial", &owner, QDBusConnection::ExportScriptableSlots));
        auto cleanup = qScopeGuard([&] {
            screen.locked = false;
            bus.unregisterObject("/Trial");
        });
        screen.locked = transition == "locked";
        QList<int> trials;
        connect(&owner, &Controller::effectRequested, this, [&](const QString &, const QString &action, int value) {
            if (action == "stage") trials.append(value);
        });
        auto send = [&](const QString &method, const QVariantList &arguments) {
            auto call = QDBusMessage::createMethodCall(owner.editor, "/Trial", "org.reliquary.Crosspoint", method);
            call.setArguments(arguments);
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
        };
        // Change the request while the lock check still owns its continuation.
        bool checked = false;
        connect(&owner, &Controller::screenAvailable, &owner, [&](bool available) {
            checked = true;
            QCOMPARE(available, !screen.locked);
            if (transition == "release")
                send("Perform", {mouse, "stage", 0});
            else if (transition == "disable")
                send("Control", {mouse, false});
            else if (transition == "allowMouse" || transition == "stopMouse")
                send("Perform", {mouse, transition, 0});
            else if (transition == "reattach")
                owner.attachmentChanged(mouse);
            else if (transition == "profile" || transition == "return") {
                QVERIFY(crosspoint::saveIndex(dir.path(), {{"games", QJsonObject{{"Game", "730"}}}, {"pin", "Game"}}));
                owner.reload();
                QCOMPARE(owner.active(), "Game");
                if (transition == "return") {
                    QVERIFY(crosspoint::saveIndex(dir.path(), index));
                    owner.reload();
                    QCOMPARE(owner.active(), "Desktop");
                }
            }
        }, Qt::SingleShotConnection);
        send("Perform", {mouse, "stage", 800});
        QTRY_VERIFY(checked);
        if (transition == "active")
            QCOMPARE(trials, QList<int>{800});
        else if (transition == "release")
            QCOMPARE(trials, QList<int>{0});
        else
            QVERIFY(trials.isEmpty());
    }

    void alertOptions()
    {
        QJsonObject settings{{"follow", true}};
        QVERIFY(!crosspoint::Alerts::store(settings, "unknown", false));
        QVERIFY(!crosspoint::Alerts::store(settings, "dpi", true));
        QVERIFY(crosspoint::Alerts::store(settings, "dpi", false));
        QVERIFY(crosspoint::Alerts::store(settings, "desktop", false));
        QVERIFY(crosspoint::Alerts::store(settings, "desktop", true));
        auto enabled = crosspoint::Alerts::read(settings);
        QVERIFY(enabled.desktop && !enabled.dpi && enabled.surround && enabled.equalizer && enabled.battery);
        QVERIFY(crosspoint::Alerts::store(settings, "dpi", true));
        QVERIFY(!settings.contains("alerts"));
        QVERIFY(settings.value("follow").toBool());
        QVERIFY(!crosspoint::Alerts::read({{"alerts", "bad"}}).desktop);
    }

    void desktopAlerts()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Controller owner(dir.path(), dir.path());
        owner.enableNotifications("test-icon");
        owner.reload();
        QVariantMap output{{mouse + "/enabled", true}, {headset + "/enabled", true},
                           {mouse + "/appliedDpi", 800}, {mouse + "/appliedRate", 1000},
                           {headset + "/surroundActive", false},
                           {headset + "/equalizerName", "Flat"}};
        owner.observeOutput(output);
        auto change = [&](const QString &name, const QVariant &value) {
            output[name] = value;
            owner.observeOutput(output);
        };
        auto &rows = desktop.received;
        change(mouse + "/stage", 3);
        change(mouse + "/appliedDpi", 1000);
        QTest::qWait(370);
        change(mouse + "/appliedDpi", 1200);
        change(mouse + "/appliedRate", 500);
        QTest::qWait(760);
        QVERIFY(rows.isEmpty());
        QTRY_COMPARE(rows.size(), 1);
        QCOMPARE(rows.last().title, "Mouse");
        QCOMPARE(rows.last().body, "1200 DPI · 500 Hz");
        QCOMPARE(rows.last().hints.value("desktop-entry").toString(), "crosspoint");
        QVERIFY(rows.last().hints.value("suppress-sound").toBool());
        QVERIFY(rows.last().hints.value("transient").toBool());
        change(mouse + "/appliedDpi", 1600);
        change(mouse + "/error", true);
        change(headset + "/surroundActive", true);
        QTRY_COMPARE(rows.size(), 2);
        QCOMPARE(rows.last().title, "Headset");
        QCOMPARE(rows.last().body, "Surround on");
        QCOMPARE(rows.last().duration, 4000);
        change(headset + "/equalizerName", "FPS");
        QTRY_COMPARE(rows.size(), 3);
        QCOMPARE(rows.last().body, "EQ FPS");
        output.remove(headset + "/equalizerName");
        output[headset + "/surroundActive"] = false;
        change(headset + "/bypass", true);
        QTRY_COMPARE(rows.size(), 4);
        QCOMPARE(rows.last().body, "Bypass on");
        change(headset + "/bypass", false);
        owner.observeOutput({});
        QTest::qWait(430);
        QCOMPARE(rows.size(), 4);
        owner.observeOutput(output);
        change(headset + "/surroundActive", true);
        QJsonObject options;
        QVERIFY(crosspoint::Alerts::store(options, "desktop", false));
        QVERIFY(crosspoint::saveIndex(dir.path(), options));
        owner.reload();
        QTest::qWait(450);
        QCOMPARE(rows.size(), 4);
        QVERIFY(crosspoint::Alerts::store(options, "desktop", true));
        QVERIFY(crosspoint::saveIndex(dir.path(), options));
        owner.reload();
        owner.observeOutput(output);
        screen.locked = true;
        change(headset + "/surroundActive", false);
        QTest::qWait(460);
        screen.locked = false;
        QVERIFY(bus.unregisterService(saver));
        change(headset + "/surroundActive", true);
        QTest::qWait(460);
        QVERIFY(bus.registerService(saver));
        QVERIFY(bus.unregisterService(service));
        change(headset + "/surroundActive", false);
        QTest::qWait(460);
        QVERIFY(bus.registerService(service));
        QCOMPARE(rows.size(), 4);
        change(headset + "/surroundActive", true);
        QTRY_COMPARE(rows.size(), 5);
        QVERIFY(crosspoint::Alerts::store(options, "surround", false));
        QVERIFY(crosspoint::saveIndex(dir.path(), options));
        owner.reload();
        owner.observeOutput(output);
        change(headset + "/surroundActive", false);
        change(headset + "/equalizerName", "Flat");
        QTRY_COMPARE(rows.size(), 6);
        QCOMPARE(rows.last().body, "EQ Flat");
        change(headset + "/equalizerName", "FPS");
        change(headset + "/equalizerName", "Flat");
        QTest::qWait(430);
        QCOMPARE(rows.size(), 6);
    }

    void requestedCharge()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto root = dir.filePath("hid");
        const auto config = dir.filePath("profiles");
        const auto node = root + "/0003:046D:409F.01";
        QVERIFY(QDir().mkpath(node + "/power_supply/fixture"));
        QFile info(node + "/uevent");
        QVERIFY(info.open(QIODevice::WriteOnly));
        info.write("HID_PHYS=usb-01/input2:1\nHID_UNIQ=01\n");
        info.close();
        QFile charge(node + "/power_supply/fixture/uevent");
        QVERIFY(charge.open(QIODevice::WriteOnly));
        charge.write("POWER_SUPPLY_CAPACITY=76\nPOWER_SUPPLY_STATUS=Charging\n");
        charge.close();
        const auto unit = crosspoint::deviceId("409F", "01");
        QJsonObject index{{"deviceNames", QJsonObject{{unit, "Studio mouse"}}}};
        QVERIFY(crosspoint::Alerts::store(index, "battery", false));
        QVERIFY(crosspoint::saveIndex(config, index));
        bool active = true;
        const auto current = [&] { return active; };
        Controller owner(config, root);
        owner.enableNotifications("test-icon");
        owner.reload();
        owner.setDeviceMonitoring(true);
        QTRY_VERIFY(owner.connectionStatus().contains("76% charging"));
        const auto power = owner.PowerStatus(unit);
        QVERIFY(!power.value("monitoring").toBool());
        QCOMPARE(power.value("charge").toInt(), 76);
        QCOMPARE(power.value("battery").toString(), "76% charging");
        QVERIFY(!power.contains("stage") && !power.contains("idleNotifications"));
        QVERIFY(!owner.PowerStatus("other").contains("charge"));
        owner.checkBattery(unit, current);
        QTRY_COMPARE(desktop.received.size(), 1);
        QCOMPARE(desktop.received.last().title, "Studio mouse");
        QCOMPARE(desktop.received.last().body, "76% charging");
        owner.checkBattery(unit, current);
        active = false;
        QTest::qWait(80);
        QCOMPARE(desktop.received.size(), 1);
        active = true;
        screen.locked = true;
        owner.checkBattery(unit, current);
        QTest::qWait(80);
        screen.locked = false;
        QCOMPARE(desktop.received.size(), 1);
        // The action can still be authorized while its observation has
        // already been retired. Do not send the earlier charging level.
        owner.checkBattery(unit, current);
        owner.setDeviceMonitoring(false);
        QTest::qWait(80);
        QCOMPARE(desktop.received.size(), 1);
        owner.checkBattery(unit, current);
        QTRY_COMPARE(desktop.received.size(), 2);
        QCOMPARE(desktop.received.last().body, "Charge unavailable");
        QVERIFY(crosspoint::Alerts::store(index, "desktop", false));
        QVERIFY(crosspoint::saveIndex(config, index));
        owner.reload();
        owner.checkBattery(unit, current);
        QTest::qWait(80);
        QCOMPARE(desktop.received.size(), 2);
    }

    void unlistedBattery()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto root = dir.filePath("hid");
        const auto node = root + "/0003:046D:EE01.0001";
        const auto supply = node + "/power_supply/fixture";
        QVERIFY(QDir().mkpath(supply));
        QVERIFY(QDir().mkpath(node + "/hidraw/hidraw1"));
        const auto write = [](const QString &path, const QByteArray &data) {
            QFile file(path + "/uevent");
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QCOMPARE(file.write(data), data.size());
        };
        const QByteArray hid = "DRIVER=logitech-hidpp-device\nHID_PHYS=usb-test/input2:1\nHID_UNIQ=synthetic\n";
        const QByteArray battery = "POWER_SUPPLY_SCOPE=Device\nPOWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_ONLINE=1\n"
                                   "POWER_SUPPLY_MODEL_NAME=Wireless <A>\nPOWER_SUPPLY_CAPACITY=51\n";
        write(node, hid);
        write(supply, battery);
        QVariantList readings;
        QVERIFY(crosspoint::discover(root, true, &readings).isEmpty());
        const QVariantList expected{QVariantMap{{"name", "Wireless <A>"}, {"charge", 51}, {"battery", "51%"}}};
        QCOMPARE(readings, expected);
        QVERIFY(crosspoint::powerDevices(root, &readings).isEmpty());
        QCOMPARE(readings, expected);
        QVERIFY(crosspoint::discover(root, false, &readings).isEmpty());
        QVERIFY(readings.isEmpty());
        for (const auto &invalid : {QByteArray(battery).replace("Device", "System"),
                                    QByteArray(battery).replace("ONLINE=1", "ONLINE=0"),
                                    QByteArray(battery).replace("51", "102"),
                                    QByteArray(battery).replace("51", "unknown"),
                                    QByteArray(battery).replace("TYPE=Battery", "TYPE=Mains")}) {
            write(supply, invalid);
            QVERIFY(crosspoint::powerDevices(root, &readings).isEmpty());
            QVERIFY(readings.isEmpty());
        }
        write(supply, battery);
        write(node, "DRIVER=logitech-djreceiver\n");
        QVERIFY(crosspoint::powerDevices(root, &readings).isEmpty());
        QVERIFY(readings.isEmpty());
        write(node, hid);

        Controller owner(dir.filePath("settings"), root);
        QSignalSpy tips(&owner, &Controller::traySummaryChanged);
        owner.setDeviceMonitoring(true);
        QTRY_VERIFY(!tips.isEmpty());
        QCOMPARE(tips.last().first().toString(), "Wireless &lt;A&gt; · <b>51%</b>");
        owner.setDeviceMonitoring(false);
        write(supply, QByteArray(battery).replace("Wireless <A>", "Wireless keyboard with long model 12345")
                          + "POWER_SUPPLY_STATUS=Charging\n");
        owner.setDeviceMonitoring(true);
        QTRY_COMPARE(tips.last().first().toString(), "Wireless keyboa…12345 · <b>51%</b> charging");
        QVERIFY(QJsonDocument::fromJson(owner.connectionStatus()).object().isEmpty());
        QVERIFY(QDir(node).removeRecursively());
        QTRY_COMPARE(tips.last().first().toString(), "No devices connected");
        owner.setDeviceMonitoring(false);
    }

    void trayCharge()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto root = dir.filePath("hid");
        const auto config = dir.filePath("profiles");
        QVERIFY(QDir().mkpath(root));
        QJsonObject index;
        QVERIFY(crosspoint::Alerts::store(index, "battery", false));
        QVERIFY(crosspoint::saveIndex(config, index));
        Controller owner(config, root);
        owner.enableNotifications("test-icon");
        owner.reload();
        QSignalSpy tips(&owner, &Controller::traySummaryChanged);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        auto summary = [&] { return tips.isEmpty() ? QString() : tips.last().first().toString(); };
        owner.setDeviceMonitoring(true);
        QVERIFY(tips.isEmpty());
        QTRY_COMPARE(summary(), "No devices connected");

        auto attach = [&](QByteArray code, QByteArray serial, QByteArray battery = {}) {
            const auto node = root + "/0003:046D:" + code + "." + serial;
            const auto power = node + "/power_supply/fixture";
            QVERIFY(QDir().mkpath(power));
            QFile info(node + "/uevent");
            QVERIFY(info.open(QIODevice::WriteOnly));
            info.write("HID_PHYS=usb-" + serial + "/input2:1\nHID_UNIQ=" + serial + "\n");
            QFile charge(power + "/uevent");
            QVERIFY(charge.open(QIODevice::WriteOnly | QIODevice::Truncate));
            charge.write(battery);
        };
        attach("40B0", "01", "POWER_SUPPLY_CAPACITY=99\n");
        attach("409F", "02", "POWER_SUPPLY_CAPACITY=3\nPOWER_SUPPLY_STATUS=Charging\n");
        // A USB receiver supply cannot vouch for its headset's charge.
        attach("0AF7", "03", "POWER_SUPPLY_CAPACITY=12\nPOWER_SUPPLY_STATUS=Discharging\n");
        attach("C098", "04");
        QTRY_COMPARE(summary(), "PRO X TKL · <b>99%</b><br/>G502 X · USB<br/>PRO X 2 · Charge unavailable<br/>G502 X · LIGHTSPEED · <b>3%</b> charging");
        QVERIFY(bus.registerService(provider));
        owner.setDeviceMonitoring(true);
        owner.reload();
        QTest::qWait(300);
        QCOMPARE(tips.size(), 2);
        const auto keyboard = crosspoint::powerDevices(root).first().toMap().value("uid").toString();
        const auto observations = [&] { return QJsonDocument::fromJson(owner.connectionStatus()).object(); };
        QCOMPARE(observations().size(), 4);
        QCOMPARE(observations()[keyboard].toObject()["battery"].toString(), "99%");
        QCOMPARE(owner.PowerStatus(keyboard).value("charge").toInt(), 99);
        QVERIFY(!owner.PowerStatus(keyboard).contains("discharging"));
        QVERIFY(!observations()[keyboard].toObject().contains("discharging"));
        const auto mouse = crosspoint::deviceId("409F", "02");
        QCOMPARE(observations()[mouse].toObject()["discharging"], QJsonValue(false));
        const auto headset = crosspoint::deviceId("0AF7", "03");
        QCOMPARE(observations()[headset].toObject()["presence"].toString(), "receiver");
        QVERIFY(!observations()[headset].toObject().contains("charge"));
        QVERIFY(!owner.connectionStatus().contains("usb-"));
        QVERIFY(!owner.connectionStatus().contains("hidraw"));
        index["deviceNames"] = QJsonObject{{keyboard, "A & <B>"}};
        QVERIFY(crosspoint::saveIndex(config, index));
        owner.reload();
        QTRY_VERIFY(summary().startsWith("A &amp; &lt;B&gt; · <b>99%</b>"));
        auto signal = QDBusMessage::createSignal("/org/freedesktop/UPower/devices/fixture",
                                                  "org.freedesktop.DBus.Properties", "PropertiesChanged");
        signal << QStringLiteral("org.freedesktop.UPower.Device") << QVariantMap{{"State", 1u}} << QStringList{};
        // The provider can change direction without changing the percentage.
        // Full must be reported explicitly, never inferred from a level.
        attach("40B0", "01", "POWER_SUPPLY_CAPACITY=99\nPOWER_SUPPLY_STATUS=Full\n");
        attach("409F", "02", "POWER_SUPPLY_CAPACITY=100\nPOWER_SUPPLY_STATUS=Unknown\n");
        QVERIFY(bus.send(signal));
        QTRY_VERIFY(summary().startsWith("A &amp; &lt;B&gt; · <b>99%</b> full"));
        QVERIFY(summary().endsWith("G502 X · LIGHTSPEED · <b>100%</b>"));
        QCOMPARE(observations()[keyboard].toObject()["discharging"], QJsonValue(false));
        QVERIFY(!observations()[mouse].toObject().contains("discharging"));
        attach("409F", "02", "POWER_SUPPLY_CAPACITY=100\nPOWER_SUPPLY_STATUS=Full\n");
        QVERIFY(bus.send(signal));
        QTRY_VERIFY(summary().endsWith("G502 X · LIGHTSPEED · <b>100%</b> full"));
        QCOMPARE(observations()[mouse].toObject()["discharging"], QJsonValue(false));
        attach("40B0", "01", "POWER_SUPPLY_ONLINE=0\n");
        attach("409F", "02", "POWER_SUPPLY_CAPACITY=3\nPOWER_SUPPLY_ONLINE=0\n");
        QVERIFY(bus.send(signal));
        QTRY_VERIFY(summary().endsWith("G502 X · LIGHTSPEED · Offline"));
        QVERIFY(summary().startsWith("A &amp; &lt;B&gt; · Offline"));
        QCOMPARE(observations()[mouse].toObject()["presence"].toString(), "offline");
        QVERIFY(!observations()[mouse].toObject().contains("charge"));
        QVERIFY(!summary().contains("3%"));
        // A failed sample is not a wake, including units without a live grant.
        // Removing the local name witnesses the next complete observation.
        attach("409F", "02");
        attach("40B0", "01");
        index.remove("deviceNames");
        QVERIFY(crosspoint::saveIndex(config, index));
        owner.reload();
        QTRY_VERIFY(summary().startsWith("PRO X TKL · Offline"));
        QVERIFY(summary().endsWith("G502 X · LIGHTSPEED · Offline"));
        attach("40B0", "01", "POWER_SUPPLY_CAPACITY=99\n");
        attach("409F", "02", "POWER_SUPPLY_CAPACITY=1\nPOWER_SUPPLY_STATUS=Discharging\n");
        QVERIFY(bus.send(signal));
        QTRY_VERIFY(summary().endsWith("G502 X · LIGHTSPEED · <b>1%</b>"));
        QVERIFY(summary().startsWith("PRO X TKL · <b>99%</b>"));
        QVERIFY(QDir(root + "/0003:046D:409F.02").removeRecursively());
        QTRY_VERIFY(!summary().contains("1%"));
        owner.setDeviceMonitoring(false);
        QVERIFY(summary().isEmpty());
        QVERIFY(owner.connectionStatus().isEmpty());
        attach("40B0", "05", "POWER_SUPPLY_CAPACITY=101\n");
        QVERIFY(bus.send(signal));
        QTest::qWait(280);
        QVERIFY(summary().isEmpty());
        owner.setDeviceMonitoring(true);
        QTRY_VERIFY(!summary().isEmpty());
        const auto rows = summary().split("<br/>");
        QCOMPARE(rows.size(), 4);
        QVERIFY(rows[0].startsWith("PRO X TKL · ") && rows[0].endsWith("<b>99%</b>"));
        QVERIFY(rows[1].startsWith("PRO X TKL · ") && rows[1].endsWith("Charge unavailable"));
        QVERIFY(rows[0].section(" · ", 1, 1) != rows[1].section(" · ", 1, 1));
        for (int i = 10; i < 14; ++i)
            attach("40B0", QByteArray::number(i));
        QTRY_COMPARE(summary().split("<br/>").size(), 8);
        QVERIFY(!summary().contains("more"));
        attach("40B0", "14");
        attach("40B0", "15");
        QTRY_VERIFY(summary().endsWith("<br/>+ 3 more"));
        QCOMPARE(summary().split("<br/>").size(), 8);
        QCOMPARE(observations().size(), 10);
        QVERIFY(desktop.received.isEmpty() && grants.isEmpty());
        // Use the detected model even beyond the visible tooltip rows.
        QVariantMap output{{headset + "/enabled", true}, {headset + "/surroundActive", false}};
        owner.observeOutput(output);
        output[headset + "/surroundActive"] = true;
        owner.observeOutput(output);
        QTRY_COMPARE(desktop.received.size(), 1);
        QCOMPARE(desktop.received.last().title, "PRO X 2");
        index["deviceNames"] = QJsonObject{{headset, "Studio headphones"}};
        QVERIFY(crosspoint::saveIndex(config, index));
        owner.reload();
        output[headset + "/surroundActive"] = false;
        owner.observeOutput(output);
        QTRY_COMPARE(desktop.received.size(), 2);
        QCOMPARE(desktop.received.last().title, "Studio headphones");
        QVERIFY(bus.unregisterService(provider));
    }

    void standaloneVoiceSuspend()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString login = "org.freedesktop.login1";
        QVERIFY(bus.registerService(login));
        Controller owner(dir.path(), dir.path());
        auto cleanup = qScopeGuard([&] {
            bus.unregisterObject("/Voice");
            bus.unregisterService(login);
        });
        QVERIFY(bus.registerObject("/Voice", &owner, QDBusConnection::ExportScriptableSlots));
        QSignalSpy access(&owner, &Controller::screenAvailable);
        QSignalSpy expired(&owner, &Controller::deviceReadingsExpired);
        bool recording = false;
        connect(&owner, &Controller::effectRequested, &owner, [&](const QString &, const QString &action, int value) {
            if (action == "voice" && value) {
                recording = true;
                owner.setVoiceActive(true);
            }
        });
        connect(&owner, &Controller::screenAvailable, &owner, [&](bool unlocked) {
            if (!unlocked && recording) {
                recording = false;
                owner.setVoiceActive(false);
            }
        });
        const auto start = [&] {
            owner.editor = bus.baseService();
            auto call = QDBusMessage::createMethodCall(owner.editor, "/Voice", "org.reliquary.Crosspoint", "Perform");
            call.setArguments({headset, "voice", 1});
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
            QTRY_VERIFY(recording);
        };
        owner.setDeviceMonitoring(true);
        start();
        // Closing to the tray and then losing the host drops the device
        // watcher. The capture still needs its own suspend protection.
        owner.editor.clear();
        owner.setDeviceMonitoring(false);
        QVERIFY(recording);
        access.clear();
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_VERIFY(!recording);
        QCOMPARE(expired.size(), 1);
        QVERIFY(bus.send(sleepSignal(false)));
        QVERIFY(bus.send(sleepSignal(true)));
        QVERIFY(bus.send(sleepSignal(false)));
        QTest::qWait(60);
        QCOMPARE(expired.size(), 1);
        QVERIFY(!access.isEmpty());
        for (const auto &event : access) QVERIFY(!event.first().toBool());
        // Only an explicit request after wake can start a new session.
        start();
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_VERIFY(!recording);
        QCOMPARE(expired.size(), 2);
        QVERIFY(bus.send(sleepSignal(false)));
    }

    void mouseResume()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString login = "org.freedesktop.login1";
        QVERIFY(bus.registerService(login));
        auto cleanup = qScopeGuard([&] { bus.unregisterService(login); });
        Controller owner(dir.path(), dir.path());
        QSignalSpy resume(&owner, &Controller::deviceResumed);
        QSignalSpy access(&owner, &Controller::screenAvailable);
        const auto wired = crosspoint::deviceId("C098", "wired");
        const auto radio = crosspoint::deviceId("409F", "radio");
        const QVariantMap live{{wired + "/appliedDpi", 800}, {radio + "/waitingForMouse", true}};
        owner.observeOutput(live);
        QVERIFY(bus.send(sleepSignal(false)));
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.takeFirst().first().toBool());
        QVERIFY(resume.isEmpty());
        QVERIFY(bus.send(sleepSignal(false)));
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(resume.size(), 2);
        QVERIFY(resume.contains(QVariantList{wired}));
        QVERIFY(resume.contains(QVariantList{radio}));
        resume.clear();
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        owner.observeOutput({}); // Stop during suspend cancels both sessions.
        QVERIFY(bus.send(sleepSignal(false)));
        QVERIFY(bus.send(sleepSignal(true)));
        QVERIFY(bus.send(sleepSignal(false)));
        QTest::qWait(60);
        QVERIFY(resume.isEmpty());
        QCOMPARE(access.size(), 1);
    }

    void keyboardControlResume()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString login = "org.freedesktop.login1";
        QVERIFY(bus.registerService(login));
        auto cleanup = qScopeGuard([&] { bus.unregisterService(login); });
        const auto id = crosspoint::deviceId("40B0", "fixture");
        const QJsonObject grant{{id, true}};
        Controller owner(dir.path(), dir.path());
        QSignalSpy lighting(&owner, &Controller::effectRequested);
        QSignalSpy resume(&owner, &Controller::deviceResumed);
        QSignalSpy replacements(&owner, &Controller::attachmentChanged);
        QSignalSpy access(&owner, &Controller::screenAvailable);
        QVERIFY(crosspoint::saveIndex(dir.path(), {{"gameMode", grant}}));
        owner.reload();
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.takeFirst().first().toBool());
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(resume.size(), 1);
        QCOMPARE(resume.takeFirst(), QVariantList{id});
        QVERIFY(access.isEmpty());

        // The same keyboard can have a Game Mode mask and live lighting.
        // Waking must refresh both without discarding the SDK binding.
        QVERIFY(crosspoint::saveIndex(dir.path(), {{"gameMode", grant},
                                                   {"keyboards", QJsonObject{{id, "lighting"}}}}));
        owner.reload();
        access.clear();
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        access.clear();
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(resume.size(), 1);
        QCOMPARE(resume.takeFirst(), QVariantList{id});
        QVERIFY(lighting.isEmpty());
        QVERIFY(replacements.isEmpty());

        // Replace Game Mode while suspended. Only the current grant resumes.
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(crosspoint::saveIndex(dir.path(), {{"assignments", grant}}));
        owner.reload();
        access.clear();
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_VERIFY(!access.isEmpty() && access.last().first().toBool());
        access.clear();
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.takeFirst().first().toBool());
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_VERIFY(!access.isEmpty() && access.last().first().toBool());
        QVERIFY(resume.isEmpty() && lighting.isEmpty());
    }

    void keyboardResume()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString login = "org.freedesktop.login1";
        auto unlock = QDBusMessage::createSignal("/ScreenSaver", saver, "ActiveChanged");
        unlock << false;
        const auto wired = crosspoint::deviceId("C352", "wired");
        const auto paired = crosspoint::deviceId("40B0", "paired");
        QJsonObject choices{{wired, "lighting"}, {paired, "typing"}};
        QVERIFY(crosspoint::saveIndex(dir.path(), {{"keyboards", choices}}));
        QVERIFY(bus.registerService(login));
        auto cleanup = qScopeGuard([&] { bus.unregisterService(login); });
        Controller owner(dir.path(), dir.path());
        QSignalSpy attempts(&owner, &Controller::deviceResumed);
        QSignalSpy access(&owner, &Controller::screenAvailable);
        owner.reload();
        QTRY_VERIFY(!access.isEmpty() && access.last().first().toBool());
        access.clear();
        // Both connections use this private bus. Only the session connection
        // owns the mock login manager. An identical signal from another peer
        // or a different object must not suspend the controller.
        QVERIFY(QDBusConnection::systemBus().send(sleepSignal(true)));
        QVERIFY(bus.send(sleepSignal(true, "/org/freedesktop/login1/other")));
        QVERIFY(bus.send(sleepSignal(false)));
        QTest::qWait(60);
        QVERIFY(access.isEmpty() && attempts.isEmpty());
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.takeFirst().first().toBool());
        QVERIFY(bus.send(unlock));
        QVERIFY(bus.send(sleepSignal(true)));
        QTest::qWait(60);
        QVERIFY(access.isEmpty() && attempts.isEmpty());
        QVERIFY(bus.send(sleepSignal(false)));
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(attempts.size(), 2);
        QVERIFY(attempts.contains(QVariantList{wired}));
        QVERIFY(attempts.contains(QVariantList{paired}));
        QTRY_VERIFY(!access.isEmpty() && access.last().first().toBool());
        attempts.clear();
        access.clear();
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        choices.remove(paired);
        QVERIFY(crosspoint::saveIndex(dir.path(), {{"keyboards", choices}}));
        owner.reload();
        access.clear();
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(attempts.size(), 1);
        QCOMPARE(attempts.takeFirst(), QVariantList{wired});
        QVERIFY(access.isEmpty());
        QVERIFY(crosspoint::saveIndex(dir.path(), {}));
        owner.reload();
        QVERIFY(bus.send(sleepSignal(true)));
        QVERIFY(bus.send(sleepSignal(false)));
        QTest::qWait(60);
        QVERIFY(access.isEmpty() && attempts.isEmpty());
    }

    void sleepInvalidatesUnlock()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto id = crosspoint::deviceId("40B0", "fixture");
        QVERIFY(crosspoint::saveIndex(dir.path(), {{"keyboards", QJsonObject{{id, "typing"}}}}));
        const QString login = "org.freedesktop.login1";
        QVERIFY(bus.registerService(login));
        DeferredScreen delayed;
        auto peer = QDBusConnection::systemBus();
        QVERIFY(bus.unregisterService(saver));
        auto cleanup = qScopeGuard([&] {
            peer.unregisterObject("/ScreenSaver");
            peer.unregisterService(saver);
            bus.registerService(saver);
            bus.unregisterService(login);
        });
        QVERIFY(peer.registerObject("/ScreenSaver", &delayed, QDBusConnection::ExportScriptableInvokables));
        QVERIFY(peer.registerService(saver));
        Controller owner(dir.path(), dir.path());
        QSignalSpy access(&owner, &Controller::screenAvailable);
        owner.reload();
        QTRY_COMPARE(delayed.request.type(), QDBusMessage::MethodCallMessage);
        const auto previous = std::exchange(delayed.request, QDBusMessage{});
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.takeFirst().first().toBool());
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(delayed.request.type(), QDBusMessage::MethodCallMessage);
        // The older unlock cannot restart typing after a full sleep cycle.
        QVERIFY(peer.send(previous.createReply(QVariant(false))));
        QVERIFY(peer.send(delayed.request.createReply(QVariant(true))));
        QTRY_COMPARE(access.size(), 1);
        QVERIFY(!access.takeFirst().first().toBool());
    }

    void keyboardWake()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto config = dir.filePath("config");
        const auto root = dir.filePath("hid");
        QString node = root + "/0003:046D:40B0.01";
        const auto id = crosspoint::deviceId("40B0", "fixture");
        QVERIFY(QDir().mkpath(node + "/power_supply/device"));
        QFile info(node + "/uevent");
        QVERIFY(info.open(QIODevice::WriteOnly));
        info.write("HID_PHYS=usb-test/input2:1\nHID_UNIQ=fixture\n");
        info.close();
        auto write = [&](int level) {
            QFile charge(node + "/power_supply/device/uevent");
            QVERIFY(charge.open(QIODevice::WriteOnly | QIODevice::Truncate));
            charge.write(level ? "POWER_SUPPLY_CAPACITY=" + QByteArray::number(level) + "\n"
                               : QByteArray("POWER_SUPPLY_ONLINE=0\n"));
        };
        write(0);
        // During disconnect an old capacity may survive in another supply.
        // It must not wake the receiver, publish a charge or retry output.
        const auto stale = node + "/power_supply/old";
        QVERIFY(QDir().mkpath(stale));
        QFile previous(stale + "/uevent");
        QVERIFY(previous.open(QIODevice::WriteOnly));
        previous.write("POWER_SUPPLY_CAPACITY=83\nPOWER_SUPPLY_ONLINE=1\n");
        previous.close();
        QVERIFY(crosspoint::saveIndex(config, {{"keyboards", QJsonObject{{id, "typing"}}}}));
        QVERIFY(bus.registerService(provider));
        auto cleanup = qScopeGuard([&] { bus.unregisterService(provider); });
        Controller owner(config, root);
        owner.reload();
        QSignalSpy attempts(&owner, &Controller::deviceResumed);
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        owner.setDeviceMonitoring(true);
        auto status = [&] { return QJsonDocument::fromJson(owner.connectionStatus()).object()[id].toObject(); };
        auto report = [&](int level) {
            write(level);
            auto event = QDBusMessage::createSignal("/org/freedesktop/UPower/devices/fixture",
                                                     "org.freedesktop.DBus.Properties", "PropertiesChanged");
            event << QStringLiteral("org.freedesktop.UPower.Device")
                  << QVariantMap{{"Online", bool(level)}} << QStringList{};
            QVERIFY(bus.send(event));
        };
        QTRY_COMPARE(status()["presence"].toString(), "offline");
        QVERIFY(!status().contains("charge"));
        QVERIFY(QDir(stale).removeRecursively());
        QVERIFY(attempts.isEmpty());
        // A missing supply while the HID node remains cannot count as a
        // wake. The new mouse entry witnesses completion of this scan.
        QVERIFY(QFile::remove(node + "/power_supply/device/uevent"));
        const auto mousePath = root + "/0003:046D:C098.01";
        QVERIFY(QDir().mkpath(mousePath));
        QFile mouseInfo(mousePath + "/uevent");
        QVERIFY(mouseInfo.open(QIODevice::WriteOnly));
        mouseInfo.write("HID_PHYS=usb-mouse/input2:1\nHID_UNIQ=mouse\n");
        mouseInfo.close();
        QTRY_COMPARE(QJsonDocument::fromJson(owner.connectionStatus()).object().size(), 2);
        QCOMPARE(status()["presence"].toString(), "offline");
        QVERIFY(attempts.isEmpty());
        report(51);
        QTRY_COMPARE(attempts.size(), 1);
        QCOMPARE(attempts.first(), QVariantList{id});
        report(52);
        QTRY_COMPARE(status()["charge"].toInt(), 52);
        QCOMPARE(attempts.size(), 1);
        report(0);
        QTRY_COMPARE(status()["presence"].toString(), "offline");
        // An explicit check also resamples the owner's copy if UPower missed the wake.
        QVERIFY(bus.registerObject("/Wake", &owner, QDBusConnection::ExportScriptableSlots));
        owner.editor = bus.baseService();
        QFile awake(node + "/power_supply/device/uevent");
        QVERIFY(awake.open(QIODevice::WriteOnly | QIODevice::Truncate));
        awake.write("POWER_SUPPLY_ONLINE=1\n");
        awake.close();
        auto refresh = QDBusMessage::createMethodCall(owner.editor, "/Wake", "org.reliquary.Crosspoint", "RefreshDevices");
        QVERIFY(bus.send(refresh));
        QTRY_COMPARE(status()["presence"].toString(), "online");
        QVERIFY(!status().contains("charge"));
        QCOMPARE(attempts.size(), 2);
        // Settings → Receivers refreshes Linux supplies even without a
        // UPower signal. It does not require a new device attachment.
        write(47);
        auto attachments = QDBusMessage::createMethodCall(owner.editor, "/Wake", "org.reliquary.Crosspoint",
                                                          "RefreshAttachments");
        QVERIFY(bus.send(attachments));
        QTRY_COMPARE(status()["charge"].toInt(), 47);
        QCOMPARE(attempts.size(), 2);
        report(0);
        QTRY_COMPARE(status()["presence"].toString(), "offline");
        const auto replacement = root + "/0003:046D:40B0.02";
        QVERIFY(QDir().rename(node, replacement));
        node = replacement;
        report(54);
        QTRY_COMPARE(status()["charge"].toInt(), 54);
        QCOMPARE(attempts.size(), 2);
        QVERIFY(grants.isEmpty());
        report(0);
        QTRY_COMPARE(status()["presence"].toString(), "offline");
        QVERIFY(crosspoint::saveIndex(config, {}));
        owner.reload();
        QTRY_COMPARE(grants.size(), 1);
        report(55);
        QTRY_COMPARE(status()["charge"].toInt(), 55);
        QCOMPARE(attempts.size(), 2);
    }

    void lateCharge()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto root = dir.filePath("hid");
        const auto node = root + "/0003:046D:40B0.01";
        const auto supply = node + "/power_supply/fixture";
        QVERIFY(QDir().mkpath(supply));
        QFile info(node + "/uevent");
        QVERIFY(info.open(QIODevice::WriteOnly));
        info.write("HID_PHYS=usb-fixture/input2:1\nHID_UNIQ=first\n");
        info.close();

        // Hold a real sysfs-shaped read across removal. A fresh scan must
        // reach the tray before the detached reader is allowed to finish.
        const auto pipe = QFile::encodeName(supply + "/uevent");
        QVERIFY(::mkfifo(pipe.constData(), 0600) == 0);
        Controller owner(dir.filePath("profiles"), root);
        QSignalSpy tips(&owner, &Controller::traySummaryChanged);
        int writer = -1;
        auto finish = qScopeGuard([&] { if (writer >= 0) ::close(writer); });
        owner.setDeviceMonitoring(true);
        QTRY_VERIFY(writer >= 0 || (writer = ::open(pipe.constData(), O_WRONLY | O_NONBLOCK | O_CLOEXEC)) >= 0);
        QVERIFY(QDir().rename(node, dir.filePath("gone")));
        QTRY_COMPARE(tips.size(), 1);
        QCOMPARE(tips.first().first().toString(), "No devices connected");
        const QByteArray report("POWER_SUPPLY_CAPACITY=42\n");
        QCOMPARE(::write(writer, report.constData(), report.size()), report.size());
        ::close(writer);
        writer = -1;
        QTest::qWait(300);
        QCOMPARE(tips.size(), 1);
    }

    void chargeWarnings()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto node = dir.filePath("0003:046D:40B0.01");
        const auto power = node + "/power_supply/fixture";
        QVERIFY(QDir().mkpath(power));
        QFile info(node + "/uevent");
        QVERIFY(info.open(QIODevice::WriteOnly));
        info.write("HID_PHYS=usb-test/input2:1\nHID_UNIQ=fixture\n");
        info.close();
        auto report = [&](int percent, QByteArray state = "Discharging") {
            QFile charge(power + "/uevent");
            QVERIFY(charge.open(QIODevice::WriteOnly | QIODevice::Truncate));
            charge.write("POWER_SUPPLY_STATUS=" + state + "\nPOWER_SUPPLY_CAPACITY=" + QByteArray::number(percent) + "\n");
            charge.close();
            auto event = QDBusMessage::createSignal("/org/freedesktop/UPower/devices/fixture",
                                                     "org.freedesktop.DBus.Properties", "PropertiesChanged");
            event << QStringLiteral("org.freedesktop.UPower.Device")
                  << QVariantMap{{"Percentage", double(percent)}} << QStringList{};
            QVERIFY(bus.send(event));
        };
        Controller owner(dir.filePath("profiles"), dir.path());
        QSignalSpy grants(&owner, &Controller::keyboardsChanged);
        QSignalSpy lighting(&owner, &Controller::powerChanged);
        auto &rows = desktop.received;
        owner.enableNotifications("test-icon");
        owner.reload();
        report(30);
        QTest::qWait(250);
        QVERIFY(rows.isEmpty());
        QVERIFY(bus.registerService(provider));
        QTRY_COMPARE(rows.size(), 1);
        QCOMPARE(rows.last().title, "PRO X TKL");
        QCOMPARE(rows.last().body, "Battery low · 30%");
        report(16);
        QTest::qWait(280);
        QCOMPARE(rows.size(), 1);
        report(15);
        QTRY_COMPARE(rows.size(), 2);
        QCOMPARE(rows.last().body, "Battery critical · 15%");
        QVERIFY(bus.unregisterService(provider));
        QTest::qWait(250);
        QVERIFY(bus.registerService(provider));
        QTest::qWait(250);
        QCOMPARE(rows.size(), 2);
        report(11, "Charging");
        QTest::qWait(280);
        report(0);
        QTest::qWait(280);
        QCOMPARE(rows.size(), 2);
        report(14);
        QTest::qWait(280);
        QCOMPARE(rows.size(), 2);
        screen.locked = true;
        report(28);
        QTest::qWait(280);
        QCOMPARE(rows.size(), 2);
        screen.locked = false;
        report(26);
        QTRY_COMPARE(rows.size(), 3);
        QJsonObject index;
        QVERIFY(crosspoint::Alerts::store(index, "battery", false));
        QVERIFY(crosspoint::saveIndex(dir.filePath("profiles"), index));
        owner.reload();
        report(14);
        QTest::qWait(280);
        QCOMPARE(rows.size(), 3);
        QVERIFY(lighting.isEmpty() && grants.isEmpty());
        QVERIFY(bus.unregisterService(provider));
    }

    void observerIdentity()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto runtime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", dir.path().toUtf8());
        Scripting kwin;
        const QString service = "org.reliquary.Crosspoint";
        auto cleanup = qScopeGuard([&] {
            bus.unregisterObject("/Scripting", QDBusConnection::UnregisterTree);
            bus.unregisterObject("/Crosspoint");
            bus.unregisterService(service);
            bus.unregisterService("org.kde.KWin");
            if (runtime.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", runtime);
        });
        QVERIFY(bus.registerService("org.kde.KWin"));
        QVERIFY(bus.registerService(service));
        QVERIFY(kwin.publish(bus));
        const auto path = dir.filePath("config");
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}, {"Launcher", "org.example.menu"}}},
                          {"follow", true}, {"ledGames", QJsonObject{{"123", true}}}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        QVERIFY(bus.registerObject("/Crosspoint", &owner, QDBusConnection::ExportScriptableSlots));
        owner.reload();
        QTRY_COMPARE(kwin.script.runs, 1);
        QFile file(dir.filePath(kwin.observer));
        QVERIFY(file.open(QIODevice::ReadOnly));

        // Exercise the observer delivered to KWin, including its actual Qt
        // signal subscriptions and the resident's D-Bus routing decisions.
        FocusWindow game("steam_app_123"), latest("steam_app_123");
        FocusWindow editor("org.reliquary.Crosspoint.desktop"), settings("crosspoint-editor");
        FocusWorkspace workspace;
        workspace.active = &game;
        QJSEngine js;
        QJSEngine::setObjectOwnership(&workspace, QJSEngine::CppOwnership);
        for (auto *window : {&game, &latest, &editor, &settings})
            QJSEngine::setObjectOwnership(window, QJSEngine::CppOwnership);
        auto api = js.newQObject(&workspace);
        js.globalObject().setProperty("workspace", api);
        js.globalObject().setProperty("callDBus", api.property("callDBus"));
        const auto result = js.evaluate(QString::fromUtf8(file.readAll()));
        QVERIFY2(!result.isError(), qPrintable(result.toString()));
        QCOMPARE(owner.active(), "Game");
        QCOMPARE(owner.gameLink().value("sdk").toString(), "123");
        workspace.activate(latest);
        QCOMPARE(workspace.calls, 1);
        workspace.activate(editor);
        workspace.activate(settings);
        game.setProperty("desktopFileName", "org.example.menu");
        emit workspace.windowRemoved(&game);
        latest.setProperty("resourceClass", "org.example.menu");
        QCOMPARE(workspace.calls, 2);
        QCOMPARE(owner.active(), "Game");
        QVERIFY(owner.gameLink().value("sdkStandby").toBool());

        // The retained window loses its ID. Its class now identifies a
        // different application, which must not activate in the background.
        latest.setProperty("desktopFileName", QString{});
        QCOMPARE(owner.active(), "Desktop");
        latest.setProperty("resourceClass", "steam_app_123");
        QCOMPARE(workspace.calls, 3);
        QCOMPARE(owner.active(), "Desktop");
        workspace.activate(latest);
        QCOMPARE(owner.active(), "Game");
        QCOMPARE(owner.gameLink().value("sdk").toString(), "123");
        latest.setProperty("resourceClass", "org.example.menu");
        QCOMPARE(owner.active(), "Launcher");
        latest.setProperty("desktopFileName", "steam_app_123");
        QCOMPARE(owner.active(), "Game");
        workspace.activate(editor);
        QVERIFY(crosspoint::setPin(index, "Game"));
        QVERIFY(crosspoint::saveIndex(path, index));
        owner.reload();
        latest.setProperty("desktopFileName", "org.example.menu");
        QCOMPARE(owner.active(), "Game");
        QVERIFY(owner.gameLink().value("sdkStandby").toBool());
        QVERIFY(crosspoint::setPin(index, {}));
        QVERIFY(crosspoint::saveIndex(path, index));
        owner.reload();
        QCOMPARE(owner.active(), "Desktop");
        workspace.activate(latest);
        QCOMPARE(owner.active(), "Launcher");
        workspace.activate(editor);
        emit workspace.windowRemoved(&latest);
        QCOMPARE(owner.active(), "Desktop");
    }

    void observerRecovery()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto runtime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", dir.path().toUtf8());
        Scripting kwin;
        QVERIFY(bus.registerService("org.kde.KWin"));
        auto cleanup = qScopeGuard([&] {
            bus.unregisterObject("/Scripting", QDBusConnection::UnregisterTree);
            bus.unregisterObject("/Routing");
            bus.unregisterService("org.kde.KWin");
            if (runtime.isNull()) qunsetenv("XDG_RUNTIME_DIR");
            else qputenv("XDG_RUNTIME_DIR", runtime);
        });
        QVERIFY(kwin.publish(bus));
        const auto path = dir.filePath("config");
        QJsonObject index{{"games", QJsonObject{{"Arena", "123"}}}, {"follow", true}};
        QVERIFY(crosspoint::saveIndex(path, index));
        Controller owner(path, dir.filePath("empty"));
        QVERIFY(bus.registerObject("/Routing", &owner, QDBusConnection::ExportScriptableSlots));
        // A previous observer is still being destroyed, then the script
        // object disappears before run. Recover without an editor reload.
        kwin.busy = kwin.missing = true;
        owner.reload();
        QTRY_COMPARE(kwin.script.runs, 1);
        QCOMPARE(kwin.loads, 3);
        QVERIFY(!owner.listening());
        auto notify = QDBusMessage::createMethodCall(bus.baseService(), "/Routing",
                                                    "org.reliquary.Crosspoint", "Foreground");
        auto focus = [&](const QString &observer) {
            notify.setArguments({QStringLiteral("steam_app_123"), observer, false});
            QCOMPARE(bus.call(notify).type(), QDBusMessage::ReplyMessage);
        };
        const auto original = kwin.observer;
        focus(original);
        QTRY_COMPARE(owner.active(), "Arena");
        // A new owner starts its own recovery. Disabling follow retires
        // that attempt and prevents a late script from reactivating it.
        QVERIFY(bus.unregisterService("org.kde.KWin"));
        QTRY_VERIFY(!owner.listening());
        QCOMPARE(owner.active(), "Desktop");
        kwin.busy = true;
        QVERIFY(bus.registerService("org.kde.KWin"));
        QTRY_COMPARE(kwin.loads, 4);
        index["follow"] = false;
        QVERIFY(crosspoint::saveIndex(path, index));
        owner.reload();
        QTest::qWait(260);
        QCOMPARE(kwin.loads, 4);
        focus(original);
        QVERIFY(!owner.listening());
        QVERIFY(QDir(dir.path()).entryList({"crosspoint-*.js"}, QDir::Files).isEmpty());
        // The editor can exit between saving a revocation and notifying
        // the resident. A later file edit cannot start tracking again.
        index["follow"] = true;
        QVERIFY(crosspoint::saveIndex(path, index));
        owner.reload();
        QTRY_COMPARE(kwin.script.runs, 2);
        focus(original);
        QVERIFY(!owner.listening());
        focus(kwin.observer);
        QTRY_COMPARE(owner.active(), "Arena");
        index["follow"] = false;
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_VERIFY(!owner.listening());
        QCOMPARE(owner.active(), "Desktop");
        index["follow"] = true;
        QVERIFY(crosspoint::setPin(index, "Arena"));
        QVERIFY(crosspoint::saveIndex(path, index));
        QTRY_COMPARE(owner.active(), "Arena"); // The new index reached the resident.
        QCOMPARE(kwin.loads, 5);
        focus(kwin.observer);
        QVERIFY(!owner.listening());
        owner.reload();
        QTRY_COMPARE(kwin.script.runs, 3);
        focus(kwin.observer);
        QTRY_VERIFY(owner.listening());
        const auto moved = dir.filePath("moved");
        QVERIFY(QDir().rename(path, moved));
        QTRY_VERIFY(!owner.listening());
        const QString pin = owner.active() == "Arena" ? "Desktop" : "Arena";
        QVERIFY(crosspoint::setPin(index, pin));
        QVERIFY(crosspoint::saveIndex(moved, index));
        QVERIFY(QDir().rename(moved, path));
        QTRY_COMPARE(owner.active(), pin);
        QCOMPARE(kwin.loads, 6);
        QVERIFY(!owner.listening());
        owner.reload();
        QTRY_COMPARE(kwin.script.runs, 4);
        focus(kwin.observer);
        QTRY_VERIFY(owner.listening());
        QVERIFY(QFile::remove(path + "/profiles.json"));
        QTRY_VERIFY(!owner.listening());
        QVERIFY(QDir(dir.path()).entryList({"crosspoint-*.js"}, QDir::Files).isEmpty());
    }

    void animationChannel()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto id = crosspoint::deviceId("40B0", "fixture");
        QVERIFY(crosspoint::saveIndex(dir.path(), {{"keyboards", QJsonObject{{id, "lighting"}}}}));
        Controller owner(dir.path(), dir.filePath("hid"));
        owner.reload();
        owner.editor = bus.baseService();
        QVERIFY(bus.registerObject("/Animation", &owner, QDBusConnection::ExportScriptableSlots));
        auto cleanup = qScopeGuard([&] { bus.unregisterObject("/Animation"); });
        QSignalSpy requests(&owner, &Controller::animationRequested);
        auto send = [&](const QString &method, const QVariantList &args) {
            auto call = QDBusMessage::createMethodCall(bus.baseService(), "/Animation", "org.reliquary.Crosspoint", method);
            call.setArguments(args);
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
        };
        const QVariantList play{id, "offer", "one", QByteArray("draft")};
        send("PreviewAnimation", play);
        QCOMPARE(requests.size(), 0);
        send("Perform", {id, "animationEditor", 1});
        send("PreviewAnimation", {"unknown", "offer", "one", QByteArray("draft")});
        QCOMPARE(requests.size(), 0);
        send("PreviewAnimation", play);
        QCOMPARE(requests.size(), 1);
        QCOMPARE(requests.takeFirst(), play);
        owner.editor.clear();
        send("PreviewAnimation", play);
        QCOMPARE(requests.size(), 0);
        owner.editor = bus.baseService();
        send("Perform", {id, "animationEditor", 0});
        send("PreviewAnimation", play);
        QCOMPARE(requests.size(), 0);
        send("PreviewAnimation", {id, "offer", "one", QByteArray{}});
        QCOMPARE(requests.size(), 1);
        QVERIFY(requests.first().last().toByteArray().isEmpty());
    }

    void samplerApproval()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto id = crosspoint::deviceId("40B0", "fixture");
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}}},
                          {"keyboards", QJsonObject{{id, "lighting"}}}};
        QVERIFY(crosspoint::saveIndex(dir.path(), index));
        DeferredScreen delayed;
        auto peer = QDBusConnection::systemBus();
        QVERIFY(bus.unregisterService(saver));
        auto cleanup = qScopeGuard([&] {
            peer.unregisterObject("/ScreenSaver");
            peer.unregisterService(saver);
            bus.unregisterObject("/Sampler");
            bus.registerService(saver);
        });
        QVERIFY(peer.registerObject("/ScreenSaver", &delayed, QDBusConnection::ExportScriptableInvokables));
        QVERIFY(peer.registerService(saver));
        Controller owner(dir.path(), dir.filePath("hid"));
        owner.reload();
        owner.editor = bus.baseService();
        QVERIFY(bus.registerObject("/Sampler", &owner, QDBusConnection::ExportScriptableSlots));
        QSignalSpy effects(&owner, &Controller::effectRequested);
        QSignalSpy access(&owner, &Controller::screenAvailable);
        auto begin = [&] {
            auto call = QDBusMessage::createMethodCall(bus.baseService(), "/Sampler",
                                                        "org.reliquary.Crosspoint", "Perform");
            call << id << QStringLiteral("startSampler") << 0;
            QCOMPARE(bus.call(call).type(), QDBusMessage::ReplyMessage);
            QTRY_COMPARE(delayed.request.type(), QDBusMessage::MethodCallMessage);
        };
        auto finish = [&] {
            access.clear();
            const auto previous = std::exchange(delayed.request, QDBusMessage{});
            QVERIFY(peer.send(previous.createReply(QVariant(false))));
            QTRY_VERIFY(!access.isEmpty());
            QVERIFY(access.first().first().toBool());
        };
        auto publish = [&] {
            QVERIFY(crosspoint::saveIndex(dir.path(), index));
            owner.reload();
        };
        // Returning to the original state still requires a fresh click.
        begin();
        QVERIFY(crosspoint::setPin(index, "Game"));
        publish();
        QCOMPARE(owner.active(), "Game");
        QVERIFY(crosspoint::setPin(index, {}));
        publish();
        QCOMPARE(owner.active(), "Desktop");
        finish();
        QVERIFY(effects.isEmpty());
        begin();
        emit owner.attachmentChanged(id);
        finish();
        QVERIFY(effects.isEmpty());
        begin();
        index.remove("keyboards");
        publish();
        index["keyboards"] = QJsonObject{{id, "lighting"}};
        publish();
        finish();
        QVERIFY(effects.isEmpty());
        begin();
        emit owner.attachmentChanged(crosspoint::deviceId("40B0", "other"));
        finish();
        QCOMPARE(effects.size(), 1);
        QCOMPARE(effects.first(), QVariantList({id, "startSampler", 0}));
    }

    void sleepRetiresReadings()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto root = dir.filePath("hid");
        const auto node = root + "/0003:046D:40B0.01";
        const auto path = node + "/power_supply/fixture";
        QVERIFY(QDir().mkpath(path));
        QFile info(node + "/uevent");
        QVERIFY(info.open(QIODevice::WriteOnly));
        info.write("HID_PHYS=usb-test/input2:1\nHID_UNIQ=fixture\n");
        info.close();
        const auto report = [&](const QByteArray &level, const QByteArray &state) {
            QFile file(path + "/uevent");
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write("POWER_SUPPLY_STATUS=" + state + "\nPOWER_SUPPLY_CAPACITY=" + level + "\n");
        };
        report("12", "Discharging");
        const auto id = crosspoint::deviceId("40B0", "fixture");
        const auto config = dir.filePath("profiles");
        const QJsonObject plan{{"low", "red"}};
        QVERIFY(crosspoint::saveIndex(config, {{"keyboards", QJsonObject{{id, "lighting"}}},
                                               {"keyboardPower", QJsonObject{{id, plan}}}}));
        const QString login = "org.freedesktop.login1";
        QVERIFY(bus.registerService(provider));
        QVERIFY(bus.registerService(login));
        auto cleanup = qScopeGuard([&] {
            bus.unregisterService(login);
            bus.unregisterService(provider);
        });
        Controller owner(config, root);
        QSignalSpy expired(&owner, &Controller::deviceReadingsExpired);
        QSignalSpy tips(&owner, &Controller::traySummaryChanged);
        owner.enableNotifications("test-icon");
        owner.reload();
        owner.setDeviceMonitoring(true);
        const auto observed = [&] { return QJsonDocument::fromJson(owner.connectionStatus()).object()[id].toObject(); };
        QTRY_COMPARE(observed()["charge"].toInt(), 12);
        QTRY_COMPARE(owner.PowerStatus(id)["stage"].toString(), "low");
        QTRY_COMPARE(desktop.received.size(), 1);
        const auto instance = observed()["instance"].toString();
        QVERIFY(!instance.isEmpty());

        // A delayed alert must not survive system sleep even if the screen
        // service still answers unlocked and the USB paths never change.
        QVariantMap output{{headset + "/enabled", true}, {headset + "/surroundActive", false}};
        owner.observeOutput(output);
        output[headset + "/surroundActive"] = true;
        owner.observeOutput(output);
        QVERIFY(bus.send(sleepSignal(true)));
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(expired.size(), 1);
        QCOMPARE(observed()["instance"].toString(), instance);
        QVERIFY(!observed().contains("battery") && !observed().contains("charge"));
        QVERIFY(!tips.isEmpty() && !tips.last().first().toString().contains("12%"));
        QVERIFY(!owner.PowerStatus(id).contains("charge"));
        QCOMPARE(owner.PowerStatus(id)["stage"].toString(), "low");
        owner.checkBattery(id, [] { return true; });
        QTest::qWait(400);
        QCOMPARE(desktop.received.size(), 1);
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(observed()["charge"].toInt(), 12);
        // Re-read the same low band without repeating an acknowledged alert.
        QTest::qWait(100);
        QCOMPARE(desktop.received.size(), 1);
        QVERIFY(bus.send(sleepSignal(true)));
        QTRY_COMPARE(expired.size(), 2);
        report("53", "Charging");
        QVERIFY(bus.send(sleepSignal(false)));
        QTRY_COMPARE(observed()["battery"].toString(), "53% charging");
        QCOMPARE(owner.PowerStatus(id)["charge"].toInt(), 53);
        QCOMPARE(owner.PowerStatus(id)["stage"].toString(), "normal");
        owner.checkBattery(id, [] { return true; });
        QTRY_COMPARE(desktop.received.size(), 2);
        QCOMPARE(desktop.received.last().body, "53% charging");
    }

    void providerStandby()
    {
        using namespace crosspoint::hardware;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto root = dir.filePath("hid");
        const auto home = dir.filePath("profiles");
        const auto node = root + "/0003:1234:C098.0001";
        QVERIFY(QDir().mkpath(node + "/hidraw/hidraw1"));
        QVERIFY(QDir().mkpath(node + "/power_supply/fixture"));
        QFile event(node + "/uevent");
        QVERIFY(event.open(QIODevice::WriteOnly));
        event.write("HID_PHYS=usb-test/input2\nHID_UNIQ=12345678\n");
        event.close();
        const auto supply = [&](QByteArray state) {
            QFile file(node + "/power_supply/fixture/uevent");
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(state);
        };
        supply("POWER_SUPPLY_ONLINE=1\nPOWER_SUPPLY_CAPACITY=60\n");
        const crosspoint::DeviceProvider family{
            .vendor = 0x1234,
            .route = [](UsbId) -> std::optional<Route> {
                return Route{.command = 2, .model = {
                    .kind = Kind::Mouse, .transport = Transport::Radio,
                    .family = "pointer", .name = "G502 X", .link = "USB",
                    .services = {.identity = true, .battery = true, .sensitivity = true}}};
            },
            .identify = [](const QString &, const QString &, bool) {
                return crosspoint::UnitFacts{QStringLiteral("12345678")};
            }
        };
        const auto inventory = std::make_shared<crosspoint::Inventory>(QList{family});
        Controller owner(home, root, [inventory, home](const QString &path, QVariantList *batteries) {
            return inventory->power(path, home, batteries);
        });
        QSignalSpy tips(&owner, &Controller::traySummaryChanged);
        QSignalSpy changes(&owner, &Controller::attachmentChanged);
        const auto summary = [&] { return tips.isEmpty() ? QString{} : tips.last().first().toString(); };
        const auto states = [&] { return QJsonDocument::fromJson(owner.connectionStatus()).object(); };
        owner.setDeviceMonitoring(true);
        QTRY_COMPARE(summary(), "G502 X · <b>60%</b>");
        QCOMPARE(states().size(), 1);
        const auto id = states().keys().first();
        QVERIFY(id != crosspoint::deviceId("C098", "12345678"));
        QVERIFY(changes.isEmpty());
        supply("POWER_SUPPLY_ONLINE=0\n");
        QVERIFY(QMetaObject::invokeMethod(&owner, "batteryEvent"));
        QTRY_COMPARE(summary(), "G502 X · Offline");
        QCOMPARE(changes.size(), 1);
        QCOMPARE(changes.first().first(), id);
        QVERIFY(!states()[id].toObject().contains("charge"));
        supply("POWER_SUPPLY_ONLINE=1\nPOWER_SUPPLY_CAPACITY=57\n");
        QVERIFY(QMetaObject::invokeMethod(&owner, "batteryEvent"));
        QTRY_COMPARE(summary(), "G502 X · <b>57%</b>");
        QCOMPARE(changes.size(), 2);
        QCOMPARE(changes.last().first(), id);
        QCOMPARE(states()[id].toObject()["charge"].toInt(), 57);
    }
};

QTEST_GUILESS_MAIN(NotificationTest)
#include "notifications.moc"
