#include "controller.h"
#include "resident.h"
#include "session.h"
#include <QByteArrayView>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QSocketNotifier>
#include <QTimer>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <QSet>
#include <utility>
#include <sys/eventfd.h>
#include <unistd.h>
import reliquary.instance;
import reliquary.jobs;
import reliquary.mcp_entry;
import crosspoint.profiles;
import crosspoint.output;
import crosspoint.playback;

namespace
{
// The resident can be stopped by the login manager without a tray action.
// Keep the descriptor until process exit. No signal mask is inherited by
// the editor or audio helpers, and all cleanup stays on the Qt thread.
volatile std::sig_atomic_t stopEvent = -1;
void requestStop(int)
{
    const int saved = errno;
    const std::uint64_t one = 1;
    while (::write(stopEvent, &one, sizeof(one)) < 0 && errno == EINTR) {}
    errno = saved;
}

QString ownerError(const QDBusError &error)
{
    if (error.type() == QDBusError::ServiceUnknown ||
        error.name() == "org.freedesktop.DBus.Error.NameHasNoOwner") return "offline";
    return error.type() == QDBusError::UnknownMethod ? "unsupported" : "unavailable";
}

int sessionMatches()
{
    // This short-lived process can speak for the headless writer only
    // while its parent owns the editor lease. Never start a tray here.
    qint64 writer = 0;
    QString host, application;
    QLockFile lease(crosspoint::editorLockPath());
    if (!lease.getLockInfo(&writer, &host, &application) || writer != ::getppid() ||
        QFileInfo(QString("/proc/%1/exe").arg(writer)).canonicalFilePath() !=
            QCoreApplication::applicationDirPath() + "/" CROSSPOINT_MCP)
        return 1;
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly)) return 1;
    const auto data = QJsonDocument::fromJson(input.read(2048)).object();
    const auto profile = data.value("profile").toString(), revision = data.value("revision").toString();
    if (profile.isEmpty() || profile.size() > 80 || revision.size() != 64) return 1;
    auto request = QDBusMessage::createMethodCall(crosspoint::service, crosspoint::path,
                                                   crosspoint::service, "MatchesSaved");
    request.setAutoStartService(false);
    request << profile << revision;
    const QDBusReply<bool> reply = QDBusConnection::sessionBus().call(request, QDBus::Block, 1300);
    const QString owner = reply.isValid() ? (reply.value() ? "running" : "conflict") : ownerError(reply.error());
    const auto result = QJsonDocument(QJsonObject{{"owner", owner}}).toJson(QJsonDocument::Compact);
    return std::fputs(result.constData(), stdout) < 0 ? 1 : 0;
}

int sessionUsb()
{
    auto request = QDBusMessage::createMethodCall(crosspoint::service, crosspoint::path,
                                                   crosspoint::service, "UsbAttachments");
    request.setAutoStartService(false);
    const QDBusReply<QStringList> reply = QDBusConnection::sessionBus().call(request, QDBus::Block, 800);
    if (!reply.isValid())
        return 1;
    const QJsonObject data{{"usb", QJsonArray::fromStringList(reply.value())}};
    return std::fputs(QJsonDocument(data).toJson(QJsonDocument::Compact).constData(), stdout) < 0 ? 1 : 0;
}

int sessionStatus(const QString &unit, bool keyboard)
{
    const auto method = keyboard ? QStringLiteral("KeyboardStatus") : QStringLiteral("PowerStatus");
    auto request = QDBusMessage::createMethodCall(crosspoint::service, crosspoint::path, crosspoint::service, method);
    request.setAutoStartService(false);
    request << unit;
    const QDBusReply<QVariantMap> reply = QDBusConnection::sessionBus().call(request, QDBus::Block, 800);
    QJsonObject data;
    if (reply.isValid()) {
        const auto state = reply.value();
        data["owner"] = "running";
        const auto include = [&](const char *key) {
            if (state.contains(key))
                data[key] = QJsonValue::fromVariant(state.value(key));
        };
        if (keyboard) {
            for (const auto *key : {"lighting", "effect", "listening", "reason"})
                include(key);
        } else {
            data["monitoring"] = state.value("monitoring").toBool();
            for (const auto *key : {"stage", "idleNotifications", "charge", "battery", "discharging"})
                include(key);
        }
    } else {
        data["owner"] = ownerError(reply.error());
    }
    return std::fputs(QJsonDocument(data).toJson(QJsonDocument::Compact).constData(), stdout) < 0 ? 1 : 0;
}

QString editorPath()
{
    return QCoreApplication::applicationDirPath() + "/" CROSSPOINT_EDITOR;
}

// The process owner never initializes Qt GUI. A child owns all editor-only
// state, including the platform plugin, Vulkan allocations and input watches.
class Session final : public QObject
{
    Controller &controller;
    reliquary::Resident tray{"Crosspoint", CROSSPOINT_ICON, true, "Profiles…"};
    crosspoint::Output output{crosspoint::configDirectory(), [this] {
        const auto state = output.state();
        controller.observeOutput(state);
        controller.setOutputLockWatch(output.needsLockWatch());
        controller.setSampling(state.contains("screenOwner"));
        controller.setVoiceActive(state.contains("voiceOwner"));
        send();
    }, [this](const QString &profile) { controller.cycleProfile(profile); },
       [this](const QString &id, std::function<bool()> current) { controller.checkBattery(id, std::move(current)); }};
    QProcess *const child = new QProcess(this);
    QTimer fallback;
    QString token;
    quint64 request = 0, starting = 0, delivered = 0;
    QString destination;
    bool quitPending = false, stopping = false;
    bool lookingForDraft = false;
    bool unlocked = false;
    bool updating = false, reportPending = false, refreshPending = false;
    std::optional<QSet<QString>> pendingAssignments;

    void send(const QString &action = {})
    {
        if (controller.editor.isEmpty())
            return;
        if (updating && action.isEmpty()) {
            reportPending = true;
            return;
        }
        auto call = QDBusMessage::createMethodCall(controller.editor, crosspoint::editorPath,
                                                   crosspoint::editorInterface, "Update");
        auto report = output.editorState();
        controller.describeMouseReviews(report);
        report["supportsSampler"] = true;
        report["supportsGameMode"] = true;
        report["supportsModeWatch"] = true;
        report["supportsFnWatch"] = true;
        report["supportsDeviceInfo"] = true;
        report["supportsSlotDetails"] = true;
        report["supportsStoredLighting"] = true;
        report["supportsSlotActivation"] = true;
        report["supportsDeviceBrightness"] = true;
        report["supportsAssignments"] = true;
        report["supportsScripts"] = true;
        report["supportsText"] = true;
        report["supportsVoice"] = true;
        report["unlocked"] = unlocked;
        report["activePinned"] = controller.activePinned();
        report["followingGames"] = controller.following();
        report["closeToTray"] = controller.closeToTray();
        report["connections"] = controller.connectionStatus();
        call << controller.active() << controller.listening() << tray.available() << action
             << (action.isEmpty() ? QString() : token) << report;
        auto bus = QDBusConnection::sessionBus();
        if (action.isEmpty()) {
            bus.send(call);
            return;
        }
        // A launch racing window destruction is replayed only when the
        // outgoing editor did not acknowledge the activation.
        auto *reply = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
        connect(reply, &QDBusPendingCallWatcher::finished, this,
                [this, sequence = request, peer = controller.editor, quit = action == "quit"](auto *call) {
                    call->deleteLater();
                    if (peer != controller.editor || call->isError())
                        return;
                    if (quit) {
                        // The editor now owns the decision. It can keep a draft
                        // open or exit with quitSession after the last write.
                        if (!stopping) quitPending = false;
                        return;
                    }
                    delivered = qMax(sequence, delivered);
                    if (delivered == request)
                        token.clear();
                });
    }
    void launch()
    {
        fallback.stop();
        if (lookingForDraft) return;
        if (!QFileInfo::exists(crosspoint::editorLockPath()))
            return startEditor();

        // A previous resident can lose its name while its editor is
        // handling the close request. Coalesce launches during discovery.
        lookingForDraft = true;
        QTimer::singleShot(100, this, [this] {
            if (quitPending) return;
            // A timed-out Reveal may still have used its grant. Hand it
            // off once, only after the lease holder has been verified.
            controller.revealInterruptedEditor([this] { return std::exchange(token, {}); }, [this](bool shown) {
                lookingForDraft = false;
                if (quitPending) return;
                if (!shown)
                    return startEditor();
                token.clear();
                if (!tray.available())
                    QCoreApplication::quit();
            });
        });
    }
    void startEditor()
    {
        starting = request;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("CROSSPOINT_OWNER", QDBusConnection::sessionBus().baseService());
        if (!token.isEmpty()) {
            env.insert("XDG_ACTIVATION_TOKEN", token);
            token.clear();
        }
        child->setProcessEnvironment(env);
        QStringList arguments;
        if (destination == "settings" || destination == "profiles")
            arguments << "--" + destination;
        child->start(editorPath(), arguments);
    }
    void show(const QString &grant, const QString &mode)
    {
        if (quitPending)
            return;
        ++request;
        destination = mode;
        token = grant;
        if (child->state() == QProcess::NotRunning)
            launch();
        else
            send(destination);
    }
    void finish(int code, QProcess::ExitStatus status)
    {
        output.endTrials();
        controller.setOutputLockWatch(output.needsLockWatch());
        const bool attached = !controller.editor.isEmpty();
        child->setProcessEnvironment({});
        controller.editor.clear();
        controller.setDeviceMonitoring(tray.available());
        controller.editorPid = 0;
        controller.clearEditorWatches();
        bool keep = controller.closeToTray();
        if (status == QProcess::NormalExit && (code == crosspoint::keepAfterClose || code == crosspoint::exitAfterClose)) {
            keep = code == crosspoint::keepAfterClose;
            code = 0;
        }
        if (quitPending || code == crosspoint::quitSession) {
            QCoreApplication::quit();
        } else if (attached && request > delivered && code == 0 && status == QProcess::NormalExit) {
            launch();
        } else if (!attached || !keep || !tray.available()) {
            QCoreApplication::exit(status == QProcess::NormalExit ? code : 1);
        }
    }

public:
    ~Session() override
    {
        child->disconnect(this);
        if (stopping && child->state() != QProcess::NotRunning) {
            // Destroying a running QProcess kills its child. A slow write
            // or an unsaved draft must survive the resident stopping. The
            // editor observes owner loss itself and owns its recovery lock.
            child->setParent(nullptr);
            connect(child, &QProcess::finished, child, &QObject::deleteLater);
        }
        controller.readOutput = {};
    }
    void stop()
    {
        stopping = true;
        // Allow an attached editor to finish a pending save. A draft prompt
        // must not consume the service manager's entire restoration window.
        if (child->state() == QProcess::NotRunning)
            return QCoreApplication::quit();
        quitPending = true;
        fallback.stop();
        send("quit");
        QTimer::singleShot(1000, this, &QCoreApplication::quit);
    }
    explicit Session(Controller &owner) : controller(owner)
    {
        controller.readOutput = [this] { return output.state(); };
        child->setProcessChannelMode(QProcess::ForwardedChannels);
        connect(child, &QProcess::started, this, [this] { controller.editorPid = child->processId(); });
        connect(child, &QProcess::finished, this, &Session::finish);
        connect(child, &QProcess::errorOccurred, this, [this](auto reason) {
            if (reason == QProcess::FailedToStart) {
                qCritical() << "Cannot start Crosspoint editor:" << child->errorString();
                QCoreApplication::exit(1);
            }
        });
        connect(&controller, &Controller::requested, this, &Session::show);
        connect(&controller, &Controller::attached, this, [this] {
            controller.setDeviceMonitoring(true);
            // Initial presentation consumes the launch grant. Only activations
            // received while the editor was starting still need forwarding.
            delivered = starting;
            if (quitPending)
                send("quit");
            else if (request > delivered)
                send(destination);
            else
                send();
        });
        connect(&controller, &Controller::outputUpdate, this, [this](bool begin) {
            if (begin) {
                updating = true;
                output.setUpdating(true);
                return;
            }
            // Routing, permissions and the selected profile are published
            // together. No worker may start with the previous grant set.
            output.activate(controller.active(), controller.gameLink(), controller.approvedIndex());
            if (std::exchange(refreshPending, false))
                output.refresh();
            if (pendingAssignments) {
                output.syncAssignments(*pendingAssignments);
                pendingAssignments.reset();
            }
            output.setUpdating(false);
            controller.observeOutput(output.state());
            updating = false;
            if (std::exchange(reportPending, false))
                send();
        });
        connect(&controller, &Controller::changed, this, [this] {
            if (!updating) {
                output.activate(controller.active(), controller.gameLink(), controller.approvedIndex());
                controller.observeOutput(output.state());
            }
            send();
        });
        connect(&controller, &Controller::screenAvailable, this,
                [this](bool available) {
                    unlocked = available;
                    output.setUnlocked(available);
                });
        connect(&controller, &Controller::assignmentsChanged, this,
                [this](const auto &choices) {
                    if (updating) pendingAssignments = choices;
                    else output.syncAssignments(choices);
                });
        connect(&controller, &Controller::gameModeChanged, this,
                [this](const auto &choices) { output.syncGameMode(choices); });
        connect(&controller, &Controller::keyboardsChanged, this,
                [this](const auto &choices, const auto &audio) { output.syncKeyboards(choices, audio); });
        connect(&controller, &Controller::effectRequested, this,
                [this](const QString &id, const QString &action, int value) { output.perform(id, action, value); });
        connect(&controller, &Controller::animationRequested, this,
                [this](const QString &id, const QString &offer, const QString &run, const QByteArray &data) {
                    output.previewAnimation(id, offer, run, data);
                });
        connect(&controller, &Controller::attachmentChanged, this,
                [this](const QString &id) { output.attachmentChanged(id); });
        connect(&controller, &Controller::deviceReadingsExpired, this,
                [this] { output.expireDeviceReadings(); });
        connect(&controller, &Controller::deviceResumed, this,
                [this](const QString &id) { output.resumeDevice(id); });
        connect(&controller, &Controller::outputRequested, this, [this](const QString &id, bool enable) {
            output.set(id, enable);
        });
        connect(&controller, &Controller::powerChanged, this,
                [this](const QJsonObject &power) { output.setPower(power); });
        connect(&controller, &Controller::refreshOutput, this, [this](const QSet<QString> &panels) {
            // An enclosing routing transaction takes precedence over
            // individual panel deltas from sparse profile saves.
            if (updating) refreshPending = true;
            else output.refresh(panels);
        });
        connect(&controller, &Controller::traySummaryChanged, &tray, &reliquary::Resident::setToolTip);
        connect(&controller, &Controller::connectionsChanged, this, [this] { send(); });
        connect(&tray, &reliquary::Resident::availabilityChanged, this, [this](bool available) {
            controller.setDeviceMonitoring(available || !controller.editor.isEmpty());
        });
        connect(&tray, &reliquary::Resident::requested, this,
                [this](const QString &grant, bool settings) { show(grant, settings ? "settings" : "show"); });
        connect(&tray, &reliquary::Resident::shortcutRequested, this,
                [this](const QString &grant) { show(grant, "profiles"); });
        connect(&tray, &reliquary::Resident::secondary, this, [this] { output.stopMacros(); });
        connect(&tray, &reliquary::Resident::quitRequested, this, [this] {
            if (quitPending) return;
            quitPending = true;
            fallback.stop();
            if (child->state() == QProcess::NotRunning)
                QCoreApplication::quit();
            else
                send("quit"); // The editor owns its outstanding profile writes.
        });
        fallback.setSingleShot(true);
        connect(&fallback, &QTimer::timeout, this, [this] {
            if (!tray.available() && child->state() == QProcess::NotRunning)
                show({}, "show");
        });
        connect(&tray, &reliquary::Resident::availabilityChanged, this, [this](bool hosted) {
            if (hosted)
                fallback.stop();
            else if (child->state() == QProcess::NotRunning)
                fallback.start(12000);
            send();
        });
    }
    void start(bool hidden, bool login, const QString &mode, const QString &grant)
    {
        controller.enableNotifications(CROSSPOINT_ICON);
        controller.start();
        controller.setDeviceMonitoring(tray.available());
        if (!hidden || !tray.registered())
            show(grant, mode);
        else if (!tray.available())
            fallback.start(login ? 12000 : 1500);
    }
};
} // namespace

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArrayView(argv[1]) == "--session-filters")
        return crosspoint::audio::writeHeadphoneFilters();
    // Replace this process before initializing the bus, tray or editor.
    // An incomplete CLI invocation must never start reading an MCP pipe.
    if (argc > 1 && QByteArrayView(argv[1]) == "--cli") {
        if (argc < 3 || !*argv[2] || QByteArrayView(argv[2]) == "--read-only" || QByteArrayView(argv[2]) == "--allow-edits") {
            qCritical("Choose a command. See crosspoint --cli --help.");
            return 2;
        }
        return reliquary::mcp::forward(argv, 1, CROSSPOINT_MCP);
    }
    if (argc > 1 && QByteArrayView(argv[1]) == "--mcp") {
        if (argc > 2 && (argc != 3 || (QByteArrayView(argv[2]) != "--read-only" && QByteArrayView(argv[2]) != "--allow-edits"))) {
            qCritical("Usage: crosspoint --mcp [--read-only | --allow-edits]");
            return 2;
        }
        return reliquary::mcp::forward(argv, 1, CROSSPOINT_MCP);
    }
    QCoreApplication app(argc, argv);
    app.setOrganizationName("crosspoint");
    app.setApplicationName("crosspoint");
    if (argc == 2 && QByteArrayView(argv[1]) == "--session-matches")
        return sessionMatches();
    if (argc == 2 && QByteArrayView(argv[1]) == "--session-usb")
        return sessionUsb();
    if (argc == 3 && (QByteArrayView(argv[1]) == "--session-power" || QByteArrayView(argv[1]) == "--session-keyboard"))
        return sessionStatus(QString::fromLatin1(argv[2]), QByteArrayView(argv[1]) == "--session-keyboard");
    QCommandLineParser cli;
    cli.setApplicationDescription("To inspect saved profiles, run crosspoint --cli --help. "
                                  "Use crosspoint --mcp for stdio tools. Add --allow-edits to enable saves.");
    cli.addHelpOption();
    cli.addOption({"tray", "Start in the tray when available."});
    cli.addOption({"login", "Wait for the desktop tray at login."});
    cli.addOption({"settings", "Show Crosspoint settings."});
    cli.addOption({"profiles", "Open the profile picker."});
    cli.addOption({"demo", "Use a temporary sample inventory."});
    cli.addOption({"capture", "Save a sample editor frame.", "file"});
    cli.addOption({"page", "Select a sample device.", "device"});
    cli.process(app);
    const bool login = cli.isSet("login");
    const bool hidden = login || cli.isSet("tray");
    const auto mode = cli.isSet("settings") ? QStringLiteral("settings")
                    : cli.isSet("profiles") ? QStringLiteral("profiles") : QStringLiteral("show");
    const bool demo = cli.isSet("demo") || cli.isSet("capture") || cli.isSet("page");
    if ((hidden && (demo || mode != "show")) || (cli.isSet("settings") && cli.isSet("profiles")))
        return 2;
    auto bus = QDBusConnection::sessionBus();
    if (demo || !bus.isConnected()) {
        qunsetenv("CROSSPOINT_OWNER");
        execv(QFile::encodeName(editorPath()).constData(), argv);
        return 1;
    }
    const auto grant = qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
    qunsetenv("XDG_ACTIVATION_TOKEN");
    const auto directory = crosspoint::configDirectory();
    reliquary::jobs::DrainOnExit drain;
    Controller owner(directory);
    // Publish the activation path before claiming the public name. A
    // simultaneous launcher can then queue its request during startup.
    if (!bus.registerObject(crosspoint::path, &owner, QDBusConnection::ExportScriptableSlots))
        return 1;
    const reliquary::Activation instance{crosspoint::service, crosspoint::path, crosspoint::service, grant,
                                         hidden ? QStringLiteral("tray") : mode};
    const auto result = instance.claim(3000);
    if (result != reliquary::Start::Primary)
        return result == reliquary::Start::Forwarded ? 0 : 1;
    stopEvent = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (stopEvent < 0) return 1;
    struct sigaction action{};
    action.sa_handler = requestStop;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    if (::sigaction(SIGTERM, &action, nullptr) || ::sigaction(SIGINT, &action, nullptr))
        return 1;
    QSocketNotifier stop(stopEvent, QSocketNotifier::Read);
    Session session(owner);
    QObject::connect(&stop, &QSocketNotifier::activated, &session, [&] {
        stop.setEnabled(false);
        session.stop();
    });
    session.start(hidden, login, mode, grant);
    return app.exec();
}
