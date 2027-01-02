#include "desk.h"
#include "editor.h"
#include "session.h"
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QIcon>
#include <QLockFile>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QStandardPaths>
#include <QTimer>
#include <optional>
#include <stop_token>
import reliquary.application;
import reliquary.jobs;
import reliquary.settings;
import crosspoint.profiles;

class EditorConnection final : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.reliquary.Crosspoint.Editor")
public:
    QString owner;
    Desk &desk;
    QWindow *window;
    EditorConnection(QString peer, Desk &desk, QWindow *window)
        : owner(std::move(peer)), desk(desk), window(window)
    {
        if (owner.isEmpty())
            return;
        watchEditorRecovery(desk, window);
        connect(&desk, &Desk::deviceRefreshRequested, this, [this] { notify("RefreshDevices"); });
        connect(&desk, &Desk::attachmentRefreshRequested, this, [this] { notify("RefreshAttachments"); });
        connect(&desk, &Desk::effectRequested, this, [this](const QString &id, const QString &action, int value) {
            notify("Perform", {id, action, value});
        });
        connect(&desk, &Desk::animationRequested, this,
                [this](const QString &id, const QString &offer, const QString &run, const QByteArray &data) {
                    notify("PreviewAnimation", {id, offer, run, data});
                });
        connect(&desk, &Desk::outputRequested, this, [this](const QString &id, bool enable) {
            notify("Control", {id, enable});
        });
        connect(&desk, &Desk::profileSaved, this,
                [this](const QString &name) { notify("ProfileSaved", {name}); });
        connect(&desk, &Desk::preferencesSaved, this,
                [this](const QByteArray &receipt) { notify("PreferencesChanged", {receipt}); });
    }
    void notify(const QString &method, const QVariantList &args = {})
    {
        if (desk.serviceStopped) return;
        auto call = QDBusMessage::createMethodCall(owner, crosspoint::path, crosspoint::service, method);
        call.setArguments(args);
        QDBusConnection::sessionBus().send(call);
    }
public slots:
    Q_SCRIPTABLE bool CycleProfile(const QString &active)
    {
        // Acknowledge acceptance only. The editor owns persistence and recovery.
        return !desk.serviceStopped && calledFromDBus() && message().service() == owner &&
               desk.cycleProfile(active);
    }
    Q_SCRIPTABLE void Update(const QString &active, bool listening, bool tray, const QString &action,
                             const QString &token, const QVariantMap &output)
    {
        if (desk.serviceStopped || !calledFromDBus() || message().service() != owner)
            return;
        desk.sessionState(active, listening, tray, output.value("activePinned").toBool(),
                          output.value("followingGames").toBool());
        desk.setOutput(output);
        if (action.isEmpty())
            return;
        if (!window->isVisible()) {
            sendErrorReply(QDBusError::Failed, "Closing");
            return;
        }
        if (!presentEditor(window, action, token))
            sendErrorReply(QDBusError::Failed, "Editor action unavailable");
    }
};

namespace {
struct EditorSession {
    Desk desk;
    QQmlApplicationEngine engine;
    std::optional<EditorConnection> connection;

    explicit EditorSession(bool demo)
        : desk(demo ? QString() : crosspoint::configDirectory(), demo, "/sys/bus/hid/devices", {}, Desk::Access::Editor)
    {}

    bool open(const QCommandLineParser &cli, const QString &owner, int page)
    {
        const bool demo = page >= 0;
        if (!demo) reliquary::jobs::dispatch();
        if (!demo) reliquary::adoptReadySettings();
        loadEditor(engine, desk, page);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        if (!window)
            return false;
        // The resident service owns the tray independently of this editor.
        reliquary::watchClose(window, false);
        QObject::connect(&desk, &Desk::exitRequested, &desk, &reliquary::finishClose);
        if (!owner.isEmpty()) {
            auto &link = connection.emplace(owner, desk, window);
            auto bus = QDBusConnection::sessionBus();
            if (!bus.registerObject(crosspoint::editorPath, &link, QDBusConnection::ExportScriptableSlots))
                return false;
            auto watcher =
                new QDBusServiceWatcher(owner, bus, QDBusServiceWatcher::WatchForUnregistration, &link);
            QObject::connect(watcher, &QDBusServiceWatcher::serviceUnregistered, &desk, &Desk::lostService);
            bus.connect({}, "/org/freedesktop/DBus/Local", "org.freedesktop.DBus.Local", "Disconnected",
                        &desk, SLOT(lostService()));
            auto name = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                        "org.freedesktop.DBus", "NameHasOwner");
            name << owner;
            auto *active = new QDBusPendingCallWatcher(bus.asyncCall(name, 2000), &link);
            QObject::connect(active, &QDBusPendingCallWatcher::finished, &link,
                             [this, &link](auto *call) {
                call->deleteLater();
                const QDBusPendingReply<bool> reply = *call;
                if (reply.isError() || !reply.value()) desk.lostService();
                else link.notify("Ready");
            });
        }
        if (cli.isSet("settings"))
            presentEditor(window, "settings", {});
        else if (cli.isSet("profiles"))
            presentEditor(window, "profiles", {});
        if (cli.isSet("capture"))
            QTimer::singleShot(650, window,
                               [window, path = cli.value("capture")] { QCoreApplication::exit(window->grabWindow().save(path) ? 0 : 1); });
        return true;
    }
};
}

int main(int argc, char **argv)
{
    auto app = reliquary::desktopApplication(argc, argv);
    app.setOrganizationName("crosspoint");
    app.setApplicationName("crosspoint");
    app.setApplicationDisplayName("Crosspoint");
    app.setDesktopFileName("crosspoint");
    app.setWindowIcon(QIcon(":/crosspoint.svg"));
    QCommandLineParser cli;
    cli.addOption({"tray", "Open without a tray host."});
    cli.addOption({"login", "Open without a tray host at login."});
    cli.addOption({"settings", "Open settings."});
    cli.addOption({"profiles", "Open the profile picker."});
    cli.addOption({"demo", "Open sample devices."});
    cli.addOption({"capture", "Capture an isolated sample editor and exit.", "file"});
    cli.addOption({"page", "Select a sample device.", "device", "keyboard"});
    cli.process(app);
    const bool demo = cli.isSet("demo") || cli.isSet("capture") || cli.isSet("page");
    const int page = QStringList{"keyboard", "mouse", "headset"}.indexOf(cli.value("page"));
    if (page < 0)
        return 2;
    const auto owner = qEnvironmentVariable("CROSSPOINT_OWNER");
    qunsetenv("CROSSPOINT_OWNER");
    QLockFile lock(crosspoint::editorLockPath());
    // Keep the lease through accepted writes and worker retirement. A replacement
    // resident can acquire its bus name before the old editor finishes closing.
    reliquary::jobs::DrainOnExit drain;
    std::optional<EditorSession> session;
    if (!demo) reliquary::startSettings();
    const int result=reliquary::jobs::launch([&lock,demo](std::stop_token) {
        return demo || lock.tryLock(2000);
    },[&](bool acquired) {
        if (!acquired) {
            qWarning("Cannot open Crosspoint. Finish any pending edits in the previous window and try again.");
            return app.exit(1);
        }
        if (!session.emplace(demo).open(cli,owner,demo ? page : -1)) app.exit(1);
    });
    if (owner.isEmpty()) return result == crosspoint::quitSession ? 0 : result;
    return !result && session ? session->desk.closeResult() : result;
}
#include "ui.moc"
