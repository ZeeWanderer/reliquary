module;
#include <optional>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QVariantMap>
#include <algorithm>
#include <csignal>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <sys/prctl.h>
#include <unistd.h>

module crosspoint.voiceroute;
import crosspoint.audiolink;
import crosspoint.profiles;
import crosspoint.voice;
import crosspoint.voicegate;

namespace crosspoint::audio
{
namespace
{
using voicegate::Gate;

// Mirror the processing gates in Chain, Pitch and Ambience using only
// confirmed LADSPA controls. A neutral band or a dry mix skips its stage.
QStringList confirmedStages(const QJsonObject &actual)
{
    if (actual.value("voiceBypass").toInt()) return {"voiceBypass"};
    QStringList enabled;
    for (const auto &control : voice::controls()) {
        if (!control.toggle()) continue;
        const auto key = QString::fromStdString(control.name);
        if (!actual.value(key).toInt()) continue;
        if ((key == "voiceLow" || key == "voiceMid" || key == "voiceHigh") && !actual.value(key + "Gain").toInt())
            continue;
        if (key == "voiceOutput" && actual.value("voiceOutputLevel").toInt() == 100) continue;
        if (key == "voiceFxChorus" && (!actual.value("voiceFxSecondary").toInt() ||
            (!actual.value("voiceFxChorusDelay").toInt() && !actual.value("voiceFxChorusCents").toInt()))) continue;
        if (key == "voiceFxPhaser" && !actual.value("voiceFxPhaserDepth").toInt()) continue;
        if ((key == "voiceFxRing" || key == "voiceFxDelay" || key == "voiceFxReverb") &&
            !actual.value(key + "Mix").toInt()) continue;
        enabled.append(key);
    }
    return enabled;
}

QJsonObject controls(const ProfileSnapshot &inputs, const QString &unit)
{
    const auto layers = inputs.layers(unit);
    if (!layers)
        throw QStringLiteral("Cannot read the active microphone settings.");
    QJsonObject result;
    const auto &defaults = voice::defaults();
    for (auto it = defaults.cbegin(); it != defaults.cend(); ++it) {
        const auto path = unit + "/" + it.key();
        auto value = QJsonValue::fromVariant(it.value());
        for (const auto *layer : {&layers->base, &layers->active})
            if (layer->contains(path))
                value = layer->value(path);
        if (!voice::valid(it.key(), value))
            throw QStringLiteral("Invalid microphone settings. Check the active profile.");
        result.insert(it.key(), value.toVariant().toInt());
    }
    result.insert("armed", 0);
    return result;
}

QByteArray configuration(qint64 serial, const QString &name, const QString &session,
                         const QString &plugin, const QJsonObject &values)
{
    const QJsonObject filter{{"type", "ladspa"}, {"name", "voice"}, {"plugin", plugin},
                             {"label", "crosspoint_voice"}, {"control", values}};
    const QJsonObject graph{{"nodes", QJsonArray{filter}}, {"inputs", QJsonArray{"voice:In"}},
                            {"outputs", QJsonArray{"voice:Out"}}};
    // A serial pins this particular connection. Keep a silent source after
    // unplug so WirePlumber won't move a game to another microphone.
    const QJsonObject capture{{"node.name", name + ".input"}, {"crosspoint.route", session},
                              {"target.object", QString::number(serial)}, {"node.passive", true},
                              {"node.dont-move", true}, {"node.dont-fallback", true},
                              {"node.linger", true}, {"node.latency", "256/48000"}};
    const QJsonObject playback{{"node.name", name}, {"crosspoint.route", session},
                               {"node.virtual", true}, {"media.class", "Audio/Source"},
                               {"priority.session", 1}, {"node.latency", "256/48000"}};
    const auto label = QStringLiteral("Crosspoint Voice");
    const QJsonObject args{{"node.description", label}, {"media.name", label}, {"audio.rate", 48000},
                           {"audio.channels", 1}, {"audio.position", QJsonArray{"MONO"}},
                           {"filter.graph", graph}, {"capture.props", capture}, {"playback.props", playback}};
    return R"pw(context.spa-libs = {
    audio.convert.* = audioconvert/libspa-audioconvert
    support.* = support/libspa-support
}
context.modules = [
    { name = libpipewire-module-rt flags = [ ifexists nofail ] }
    { name = libpipewire-module-protocol-native }
    { name = libpipewire-module-client-node }
    { name = libpipewire-module-adapter }
    { name = libpipewire-module-filter-chain args = )pw" +
        QJsonDocument(args).toJson(QJsonDocument::Compact) + " }\n]\n";
}

using helper::stop;
using helper::start;

void launch(QProcess &process, const QString &program, const QStringList &args, int gateFd = -1)
{
    if (QThread::currentThread()->isInterruptionRequested())
        throw QStringLiteral("Microphone stopped.");
    const auto path = QStandardPaths::findExecutable(program);
    if (path.isEmpty())
        throw QStringLiteral("Install %1 for live microphone processing.").arg(program);
    if (program == "pipewire") {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(voicegate::descriptor, QString::number(gateFd));
        process.setProcessEnvironment(environment);
    }
    process.setChildProcessModifier([parent = getpid(), gateFd] {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent ||
            (gateFd >= 3 && fcntl(gateFd, F_SETFD, 0) < 0))
            _exit(1);
    });
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(path, args, QIODevice::ReadOnly);
}

bool muted(const QJsonValue &info, bool previous)
{
    const auto properties = info.toObject().value("params").toObject().value("Props").toArray();
    for (const auto &property : properties) {
        const auto data = property.toObject();
        if (!data.value("mute").isBool())
            continue;
        if (data.value("mute").toBool() || data.value("softMute").toBool() ||
            data.value("volume").toDouble(1) <= 0)
            return true;
        for (const auto key : {"channelVolumes", "softVolumes"}) {
            const auto channels = data.value(key).toArray();
            if (!channels.isEmpty() && std::none_of(channels.begin(), channels.end(), [](const auto &value) {
                    return value.toDouble() > 0;
                }))
                return true;
        }
        return false;
    }
    return previous;
}

class Route final : public QObject
{
public:
    const QString unit, name, plugin;
    const QString session = QUuid::createUuid().toString(QUuid::WithoutBraces);
    AudioLink link;
    quint64 requestedGeneration = 0, appliedGeneration = 0;
    VoiceRoute::Report report;
    std::function<void(QString)> launchGraph;
    QProcess watcher, control;
    QTimer settle, deadline;
    std::unique_ptr<QTemporaryDir> files;
    QString profile;
    std::optional<ProfileSnapshot> requested;
    QJsonObject desired, written;
    QStringList confirmed;
    enum class Step { Read, Write, Verify };
    Step step = Step::Read;
    QByteArray event;
    HeadsetSink receiver;
    int target = -1, input = -1, source = -1;
    qint64 serial = 0, inputSerial = 0;
    QSet<int> listeners;
    QHash<int, qint64> captureRequests;
    bool linked = false, ready = false, armed = false, lost = false, stopped = false;
    voicegate::State *buffer;
    bool receiverMuted = true, sourceMuted = true, inputMuted = true;

    Route(QString unit, QString plugin, VoiceRoute::Resolve resolve, VoiceRoute::Report report,
          std::function<void(QString)> launchGraph, voicegate::State *buffer)
        : unit(unit), name("crosspoint_voice_" + unit),
          plugin(std::move(plugin)), link(this, AudioLink::Direction::Voice, this->unit, name, session, std::move(resolve)),
          report(std::move(report)),
          launchGraph(std::move(launchGraph)), buffer(buffer)
    {
        watcher.setParent(this);
        control.setParent(this);
        deadline.setParent(this);
        deadline.setSingleShot(true);
        const auto failed = [this] {
            fail("Cannot confirm microphone settings. Check the audio service.");
        };
        connect(&deadline, &QTimer::timeout, this, failed);
        connect(&control, &QProcess::errorOccurred, this, [failed](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                failed();
        });
        connect(&control, &QProcess::finished, this, [this, failed](int code, QProcess::ExitStatus status) {
            deadline.stop();
            if (code || status != QProcess::NormalExit)
                return failed();
            try {
                advance(control.readAllStandardOutput());
            } catch (const QString &error) {
                fail(error);
            }
        });
        settle.setParent(this);
        settle.setSingleShot(true);
        connect(&settle, &QTimer::timeout, this, [this] {
            try {
                loadControls();
                if (ready || (serial > 0 && linked))
                    update();
                else if (!files && !serial)
                    open();
            } catch (const QString &error) {
                fail(error);
            }
        });
        connect(&watcher, &QProcess::finished, this, [this] {
            fail("Cannot monitor the microphone. Check PipeWire and restart the input.");
        });
        connect(&watcher, &QProcess::readyReadStandardOutput, this, [this] {
            try {
                QJsonArray batch;
                while (!stopped && !lost && !QThread::currentThread()->isInterruptionRequested() &&
                       helper::nextBatch(watcher, event, batch))
                    observe(batch);
            } catch (const QString &error) {
                fail(error);
            }
        });
    }

    ~Route() override
    {
        link.cancel();
        stop(control);
        stop(watcher);
    }

    void loadControls()
    {
        if (!requested)
            throw QStringLiteral("Missing voice settings.");
        appliedGeneration = requestedGeneration;
        confirmed.clear();
        profile = requested->name();
        desired = controls(*requested, unit);
    }

    void schedule(const ProfileSnapshot &title)
    {
        if (stopped)
            return;
        requested = title;
        if (lost)
            return;
        settle.start(ready ? 60 : 0);
    }

    void open()
    {
        if (!buffer)
            throw QStringLiteral("Cannot prepare the microphone controls.");
        if (!QFileInfo(plugin).isAbsolute() || !QFileInfo(plugin).isFile())
            throw QStringLiteral("The Crosspoint voice plugin is missing.");
        receiver = link.endpoint();
        if (receiver.serial <= 0 || receiver.name.isEmpty() || receiver.name.startsWith("crosspoint_"))
            throw QStringLiteral("No headset microphone is available.");
        files = std::make_unique<QTemporaryDir>(
            QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/crosspoint-XXXXXX");
        const auto bytes = configuration(receiver.serial, name, session, plugin, desired);
        QFile file(files->filePath("voice.conf"));
        if (!files->isValid() || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            file.write(bytes) != bytes.size() || !file.flush())
            throw QStringLiteral("Cannot prepare the PipeWire microphone filter.");
        file.close();
        // One snapshot followed by deltas avoids a gap between initial
        // verification and monitoring unplug, rerouting and listener changes.
        start(watcher, "pw-dump", {"-N", "-m", "-i", "2"});
        launchGraph(file.fileName());
        QTimer::singleShot(2500, this, [this] {
            if (files && !ready && !stopped && !lost)
                fail("Could not link the microphone. Check PipeWire and the receiver.");
        });
    }

    void observeCaptureRequest(int id, qint64 number, const QJsonObject &props)
    {
        if (source < 0 || serial <= 0 || number <= 0 || props.value("media.class") != "Stream/Input/Audio")
            return;
        // A recording client can consume a block before the monitor reports
        // its link active. Invalidate history at stream creation for directed
        // requests and manual patching. Neither may arm the microphone.
        const bool legacy = !props.contains("target.object");
        const auto requested = props.value(legacy ? "node.target" : "target.object");
        const auto address = requested.toString();
        const auto numeric = requested.isString() ? address.toLongLong() : requested.toInteger(-1);
        const bool manual = requested.isUndefined() && !props.value("node.autoconnect").toVariant().toBool();
        if (!manual && address != name && numeric != (legacy ? source : serial)) {
            captureRequests.remove(id);
            return;
        }
        if (captureRequests.value(id) == number)
            return;
        captureRequests.insert(id, number);
        if (buffer && !listeners.isEmpty())
            buffer->permit(Gate::NoListener);
    }

    void observe(const QJsonArray &batch)
    {
        const bool wasOpen = buffer && buffer->gate.load() == Gate::Open;
        const auto previous = listeners;
        for (const auto &entry : batch) {
            const auto object = entry.toObject();
            const auto id = object.value("id").toInt(-1);
            if (id < 0)
                continue;
            const auto info = object.value("info");
            if (info.isNull()) {
                if (id == source || id == input)
                    throw QStringLiteral("The microphone filter disappeared. Restart the input.");
                if (id == target)
                    return disconnected();
                captureRequests.remove(id);
                if (listeners.remove(id) && buffer)
                    buffer->permit(Gate::NoListener);
                continue;
            }
            if (object.value("type") != "PipeWire:Interface:Node")
                continue;
            const auto props = info.toObject().value("props").toObject();
            const auto key = props.value("node.name");
            const auto number = props.value("object.serial").toInteger();
            observeCaptureRequest(id, number, props);
            // Object IDs may be reused. A changed serial never authorizes
            // replacing the physical microphone or either filter node.
            if (number > 0 && id == target && number != receiver.serial)
                return disconnected();
            if (number > 0 && ((id == input && number != inputSerial) || (id == source && number != serial)))
                throw QStringLiteral("The microphone filter changed. Restart the input.");
            if (key == receiver.name && number == receiver.serial)
                target = id;
            const bool ours = props.value("crosspoint.route") == session;
            if (ours && key == name + ".input") {
                input = id;
                inputSerial = number;
            }
            if (ours && key == name) {
                source = id;
                serial = number;
            }
            if (id == target)
                receiverMuted = muted(info, receiverMuted);
            if (id == source)
                sourceMuted = muted(info, sourceMuted);
            if (id == input)
                inputMuted = muted(info, inputMuted);
        }
        // A passive capture may run while a different app uses the physical
        // microphone. Only an active link FROM our source enables processing.
        for (const auto &entry : batch) {
            const auto object = entry.toObject();
            if (object.value("type") != "PipeWire:Interface:Link")
                continue;
            const auto info = object.value("info").toObject();
            const auto id = object.value("id").toInt(-1);
            const int from = info.value("output-node-id").toInt(-1), to = info.value("input-node-id").toInt(-1);
            const auto state = info.value("state");
            if (input >= 0 && to == input && (target < 0 || from != target))
                throw QStringLiteral("PipeWire chose a different microphone. Check the routing.");
            if (source >= 0 && from == source) {
                // A policy-routed client may have no explicit target.
                if (buffer && !previous.isEmpty() && (state == "negotiating" || state == "allocating"))
                    buffer->permit(Gate::NoListener);
                if (state == "active")
                    listeners.insert(id);
                else
                    listeners.remove(id);
            }
        }
        linked = link.observe(batch, target, input);
        if (!linked) {
            if (ready || (serial && !files) || control.state() != QProcess::NotRunning)
                disconnected();
            return;
        }
        // A new listener must never hear the previous listener’s delayed
        // speech. Close and reopen the gate even if the graph stays armed.
        if (buffer && !previous.isEmpty() && previous != listeners)
            buffer->permit(Gate::NoListener);
        updateGate();
        // Mute changes can close the gate while a game remains attached.
        // No control write or additional graph query is needed for this.
        const bool open = buffer && buffer->gate.load() == Gate::Open;
        if (wasOpen != open && armed && !confirmed.isEmpty())
            report({{"enabled", true}, {"activityOnly", true}, {"voiceStages", open ? confirmed : QStringList{}}});
        if (serial > 0 && (!ready || desired.value("armed").toInt() != int(!listeners.isEmpty())))
            update();
    }

    void updateGate()
    {
        if (!buffer)
            return;
        const bool listening = ready && !listeners.isEmpty() && armed;
        buffer->permit(!listening ? Gate::NoListener :
            (receiverMuted || sourceMuted || inputMuted) ? Gate::Muted : Gate::Open);
    }

    QJsonObject current(const QByteArray &snapshot) const
    {
        // Filter-chain publishes the LADSPA controls on the capture
        // stream, even for a graph exported as a virtual audio source.
        const auto list = QJsonDocument::fromJson(snapshot).array();
        for (const auto &entry : list) {
            const auto object = entry.toObject();
            const auto info = object.value("info").toObject();
            const auto props = info.value("props").toObject();
            if (object.value("id").toInt(-1) != input || props.value("crosspoint.route") != session ||
                props.value("object.serial").toInteger() != inputSerial)
                continue;
            QJsonObject result;
            const auto params = info.value("params").toObject().value("Props").toArray();
            for (const auto &prop : params) {
                const auto values = prop.toObject().value("params").toArray();
                for (int i = 0; i + 1 < values.size(); i += 2) {
                    const auto key = values.at(i).toString();
                    const auto value = values.at(i + 1);
                    if (key.startsWith("voice:") && (value.isDouble() || value.isBool()))
                        result.insert(key.sliced(6), value.isBool() ? int(value.toBool()) : value.toDouble());
                }
            }
            return result;
        }
        throw QStringLiteral("The virtual microphone disappeared. Restart the input.");
    }

    // Serialize control requests, never the watcher. A slow readback or
    // writer must not delay a mute, disconnect or audience revocation.
    void readControls(Step next)
    {
        step = next;
        deadline.start(1400);
        launch(control, "pw-dump", {"-N", name + ".input"});
    }

    void update()
    {
        const bool active = !lost && !listeners.isEmpty();
        desired.insert("armed", int(active));
        if (!active)
            armed = false;
        if (control.state() == QProcess::NotRunning)
            readControls(Step::Read);
    }

    void advance(const QByteArray &snapshot)
    {
        if (step == Step::Write)
            return readControls(Step::Verify);
        const auto actual = current(snapshot);
        if (step == Step::Verify && actual != written)
            throw QStringLiteral("PipeWire did not confirm the voice controls.");
        // The requested profile or listener set may have changed during
        // the last step. Compare the newest intent against this readback.
        QStringList params;
        for (auto it = desired.constBegin(); it != desired.constEnd(); ++it)
            if (actual.value(it.key()) != it.value())
                params << "\"voice:" + it.key() + "\"" << QString::number(it.value().toDouble(), 'f', 1);
        if (!params.isEmpty()) {
            written = desired;
            step = Step::Write;
            deadline.start(1400);
            launch(control, "pw-cli", {"set-param", QString::number(input), "Props",
                                       "{ params = [ " + params.join(' ') + " ] }"});
            return;
        }
        if (lost) {
            // The worker has now confirmed armed=0. The shared gate was
            // already closed at loss and stays closed through relinking.
            const auto problem = [this](const QString &error) {
                report({{"enabled", true}, {"error", true}, {"serial", 0}, {"inUse", false}, {"status", error}});
            };
            link.wait(serial, {}, [this](HeadsetSink sink, int id) {
                // Start with a fresh monitor snapshot. Discard old listeners,
                // mute state and DSP history even on a rapid replug.
                receiver = std::move(sink);
                target = id;
                event.clear();
                listeners.clear();
                captureRequests.clear();
                link.resetObservation();
                linked = false;
                receiverMuted = sourceMuted = inputMuted = true;
                loadControls();
                ready = false;
                lost = false;
                try {
                    start(watcher, "pw-dump", {"-N", "-m", "-i", "2"});
                } catch (const QString &) {
                    lost = true;
                    throw;
                }
            }, problem);
            return;
        }
        ready = true;
        armed = desired.value("armed").toInt();
        updateGate();
        confirmed = armed ? confirmedStages(actual) : QStringList{};
        files.reset();
        const auto status = armed ? "In use" : "Choose Crosspoint Voice in your game or chat app.";
        report({{"enabled", true}, {"error", false}, {"serial", serial}, {"inUse", armed},
                {"voiceStages", buffer && buffer->gate.load() == Gate::Open ? confirmed : QStringList{}},
                {"status", profile + " · " + status}});
    }

    void disconnected()
    {
        if (buffer)
            buffer->permit(Gate::Unavailable);
        if (!serial || files)
            throw QStringLiteral("The receiver disconnected. Reconnect it and start the input again.");
        lost = true;
        ready = false;
        settle.stop();
        stop(watcher);
        update();
    }

    void fail(const QString &message)
    {
        if (buffer)
            buffer->permit(Gate::Unavailable);
        stopped = true;
        link.cancel();
        deadline.stop();
        settle.stop();
        report({{"enabled", false}, {"error", true}, {"serial", 0}, {"inUse", false}, {"status", message}});
        stop(control);
        stop(watcher);
        files.reset();
    }
};
}

class VoiceRoute::Impl final : public QObject
{
public:
    // The session can kill the audio process immediately, even while
    // receiver discovery or a control readback is blocked in the worker.
    QProcess graph;
    QThread thread;
    Route *route;
    quint64 generation = 0;
    Report report;
    voicegate::Mapping gate;

    Impl(QString unit, QString plugin, Report notify, Resolve resolve)
        : report(std::move(notify))
    {
        graph.setStandardOutputFile(QProcess::nullDevice());
        connect(&graph, &QProcess::finished, this, [this] {
            fail("PipeWire stopped the microphone filter. Check the voice plugin and restart it.");
        });
        connect(&graph, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                fail("Could not start the PipeWire microphone filter.");
        });
        route = new Route(unit, plugin, std::move(resolve), [this](const QVariantMap &state) {
            QMetaObject::invokeMethod(this, [this, state, applied = route->appliedGeneration] {
                // A terminal disconnect belongs to the route itself. Only
                // publish confirmed settings for the current request.
                if (state.value("enabled").toBool() && !state.value("error").toBool() && applied != generation)
                    return;
                if (!state.value("enabled").toBool())
                    fail(state.value("status").toString());
                else if (auto send = report)
                    send(state);
            });
        }, [this](const QString &file) {
            QMetaObject::invokeMethod(this, [this, file] {
                if (!report)
                    return;
                try {
                    launch(graph, "pipewire", {"-c", file}, gate.handle());
                } catch (const QString &error) {
                    fail(error);
                }
            });
        }, gate.get());
        route->moveToThread(&thread);
        connect(&thread, &QThread::finished, route, &QObject::deleteLater);
        thread.start();
    }

    void fail(const QString &message)
    {
        if (auto send = std::exchange(report, {})) {
            if (graph.state() != QProcess::NotRunning)
                graph.kill();
            send({{"enabled", false}, {"error", true}, {"serial", 0}, {"inUse", false}, {"status", message}});
        }
    }

    void retire()
    {
        report = {};
        graph.blockSignals(true);
        if (graph.state() != QProcess::NotRunning)
            graph.kill();
        thread.requestInterruption();
        thread.quit();
        // Keep the queued invocation target alive until the worker can no
        // longer post to it. The application reaps it on final shutdown.
        setParent(QCoreApplication::instance());
        reap();
    }
    void reap()
    {
        // finished() precedes deferred deletion of the watcher's process.
        // Do not join from the session thread while that cleanup is pending.
        if (graph.state() == QProcess::NotRunning && thread.wait(0))
            deleteLater();
        else
            QTimer::singleShot(20, this, &Impl::reap);
    }

    ~Impl() override
    {
        thread.wait();
        if (graph.state() != QProcess::NotRunning)
            stop(graph);
    }
};

VoiceRoute::VoiceRoute(QString unit, QString pluginPath, Report report, Resolve resolve)
    : impl(std::make_unique<Impl>(unit, pluginPath, std::move(report), std::move(resolve)))
{
}
VoiceRoute::~VoiceRoute() { impl.release()->retire(); }
void VoiceRoute::apply(const ProfileSnapshot &profile)
{
    auto *route = impl->route;
    QMetaObject::invokeMethod(route, [route, profile, revision = ++impl->generation] {
        route->requestedGeneration = revision;
        route->schedule(profile);
    });
}
}
