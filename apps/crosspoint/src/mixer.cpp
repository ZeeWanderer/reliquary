module;
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <deque>
#include <functional>
#include <memory>
#include <stop_token>
#include <utility>

module crosspoint.mixer;
import crosspoint.hardware;
import crosspoint.logitech;

namespace crosspoint
{
namespace
{
struct Endpoint {
    QString name;
    QList<int> volumes;
    bool muted = false;
    qint64 serial = 0;
    qint64 index = -1;
    int peak() const { return std::ranges::max(volumes); }
};

bool selectable(const QJsonObject &node, bool input)
{
    const auto name = node.value("name").toString();
    // pactl also accepts numeric indexes and symbolic default aliases. Only
    // literal endpoint names from the expected device class may be selected.
    static const QRegularExpression literal(QStringLiteral("\\A(?![0-9]+\\z)[a-zA-Z0-9_.][a-zA-Z0-9_.-]*\\z"));
    const auto props = node.value("properties").toObject();
    // Both Crosspoint endpoints are temporary. Cycling the system default
    // to one of them would affect unrelated apps and break on Stop.
    if (!literal.match(name).hasMatch() || name.startsWith("crosspoint_") ||
        props.value("media.class") != (input ? "Audio/Source" : "Audio/Sink"))
        return false;
    if (input) {
        if (name.endsWith(".monitor") || props.value("device.class") == "monitor")
            return false;
        for (const auto *key : {"monitor_of_sink", "monitor_source"}) {
            const auto monitor = node.value(key);
            if (!monitor.isUndefined() && !monitor.isNull() && monitor != "n/a" && monitor != "")
                return false;
        }
    }
    // SUSPENDED is normal for an unused device. A disconnected active port
    // or a disabled node should not become the default.
    const auto state = node.value("state");
    if (!state.isUndefined() && state != "RUNNING" && state != "IDLE" && state != "SUSPENDED")
        return false;
    for (const auto *key : {"node.disabled", "device.disabled"}) {
        const auto flag = props.value(key);
        if (!flag.isUndefined() && flag != false && flag != "false" && flag != "0")
            return false;
    }
    const auto ports = node.value("ports").toArray();
    if (ports.isEmpty())
        return true;
    const auto active = node.value("active_port").toString();
    for (const auto &entry : ports) {
        const auto port = entry.toObject();
        if (port.isEmpty() || (!active.isEmpty() && active != "n/a" && port.value("name") != active))
            continue;
        const auto availability = port.value("availability");
        if (availability != "not available" && availability != "no" && availability != false)
            return true;
    }
    return false;
}

QByteArray request(const QString &program, const QStringList &args, std::stop_token stop = {})
{
    auto *thread = QThread::currentThread();
    if (thread->isInterruptionRequested() || stop.stop_requested())
        throw QStringLiteral("The audio request was cancelled.");
    QProcess command;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("LC_ALL", "C");
    command.setProcessEnvironment(environment);
    command.start(program, args, QIODevice::ReadOnly);
    const bool started = command.waitForStarted(1000);
    QDeadlineTimer deadline(1800);
    while (started && command.state() != QProcess::NotRunning && !deadline.hasExpired() &&
           !thread->isInterruptionRequested() && !stop.stop_requested())
        command.waitForFinished(25);
    if (!started || command.state() != QProcess::NotRunning) {
        command.kill();
        command.waitForFinished(500);
        throw QStringLiteral("The audio service did not respond.");
    }
    if (command.exitStatus() != QProcess::NormalExit || command.exitCode())
        throw QStringLiteral("The audio service could not complete the request.");
    return command.readAllStandardOutput();
}

Endpoint find(const QString &program, const QString &usbPath, const QString &kind, std::stop_token stop = {})
{
    const auto data = request(program, {"--format=json", "list", kind + "s"}, stop);
    const auto list = QJsonDocument::fromJson(data);
    if (!list.isArray())
        throw QStringLiteral("This version of pactl cannot list audio devices.");
    Endpoint found;
    for (const auto &entry : list.array()) {
        const auto node = entry.toObject();
        const auto p = node.value("properties").toObject();
        // A sink monitor also appears among the sources. Never treat it as a microphone.
        if (p.value("device.vendor.id").toString().toInt(nullptr, 16) != logitech::headset.vendor ||
            p.value("device.product.id").toString().toInt(nullptr, 16) != logitech::headset.product ||
            p.value("device.class") != "sound" ||
            p.value("media.class") != (kind == "sink" ? "Audio/Sink" : "Audio/Source") ||
            !p.value("sysfs.path").toString().startsWith(usbPath))
            continue;
        if (!found.name.isEmpty())
            return {};
        const auto name = node.value("name").toString();
        if (!name.startsWith(kind == "sink" ? "alsa_output." : "alsa_input.") || !node.value("mute").isBool() ||
            !selectable(node, kind == "source"))
            return {};
        for (const auto *key : {"node.virtual", "device.virtual"}) {
            const auto flag = p.value(key);
            if (!flag.isUndefined() && flag != false && flag != "false" && flag != "0")
                return {};
        }
        found.name = name;
        found.index = node.value("index").toInteger(-1);
        const auto serial = p.value("object.serial");
        found.serial = serial.isString() ? serial.toString().toLongLong() : serial.toInteger();
        found.muted = node.value("mute").toBool();
        const auto volume = node.value("volume").toObject();
        for (const auto &channel : node.value("channel_map").toString().split(',')) {
            const auto level = volume.value(channel.trimmed()).toObject().value("value").toInt(-1);
            if (channel.trimmed().isEmpty() || level < 0)
                return {};
            found.volumes.append(level);
        }
    }
    return found;
}

Endpoint headsetEndpoint(const QString &usbPath, bool input)
{
    if (!usbPath.startsWith("/devices/") || !usbPath.endsWith('/') || usbPath.size() <= 9)
        throw QStringLiteral("Cannot identify this USB receiver.");
    const auto program = QStandardPaths::findExecutable("pactl");
    if (program.isEmpty())
        throw QStringLiteral("Install pactl for headset audio.");
    const auto endpoint = find(program, usbPath, input ? "source" : "sink");
    const auto channels = endpoint.volumes.size();
    if (endpoint.serial <= 0 || (channels != 2 && !(input && channels == 1)))
        throw input ? QStringLiteral("Check the headset microphone in Plasma and retry.")
                    : QStringLiteral("Select a stereo output for this headset in Plasma and retry.");
    return endpoint;
}

void stopCommand(QProcess *command)
{
    if (command->state() == QProcess::NotRunning)
        return;
    command->disconnect(command->parent());
    command->setParent(nullptr);
    QObject::connect(command, &QProcess::finished, command, &QObject::deleteLater);
    QObject::connect(command, &QProcess::errorOccurred, command, [command](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            command->deleteLater();
    });
    command->kill();
}

class MixerEvents final : public QObject
{
public:
    MixerEvents(QObject *owner, const QString &program, std::function<QVariantMap()> levels, std::function<void()> refresh)
        : QObject(owner), snapshot(std::move(levels))
    {
        changes.setSingleShot(true);
        connect(&changes, &QTimer::timeout, this, std::move(refresh));
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("LC_ALL", "C");
        command->setProcessEnvironment(env);
        command->setProgram(program);
        command->setArguments({"--format=json", "subscribe"});
        command->setStandardErrorFile(QProcess::nullDevice());
        connect(command, &QProcess::readyReadStandardOutput, this, &MixerEvents::receive);
        connect(command, &QProcess::started, this, [this] {
            // Subscribe before taking the initial snapshot, including when
            // the server returns without a USB hotplug.
            changes.start(25);
            uptime.start();
        });
        connect(command, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                changes.start(0);
        });
        connect(command, &QProcess::finished, this, [this] {
            changes.start(120);
            if (uptime.elapsed() > 10000)
                failures = 0;
            if (failures < 4)
                QTimer::singleShot(400 << failures++, this, [this] { command->start(); });
        });
        command->start();
    }

    ~MixerEvents() override { stopCommand(command); }

private:
    QProcess *command = new QProcess(this);
    QTimer changes;
    QElapsedTimer uptime;
    int failures = 0;
    std::function<QVariantMap()> snapshot;

    void receive()
    {
        while (command->canReadLine()) {
            const auto message = QJsonDocument::fromJson(command->readLine()).object();
            const auto kind = message.value("on").toString();
            // Reads themselves create client events. Ignore those and all
            // streams. Topology changes can introduce or resolve ambiguity.
            if (kind != "sink" && kind != "source")
                continue;
            const auto event = message.value("event").toString();
            const auto index = snapshot().value(kind + "Index", -1).toLongLong();
            if (event == "new" || event == "remove" ||
                (event == "change" && (index < 0 || index == message.value("index").toInteger(-1)))) {
                if (!changes.isActive())
                    changes.start(120);
            }
        }
    }
};
}

QObject *watchMixer(QObject *owner, std::function<QVariantMap()> levels, std::function<void()> refresh)
{
    const auto program = QStandardPaths::findExecutable("pactl");
    return program.isEmpty() ? nullptr : new MixerEvents(owner, program, std::move(levels), std::move(refresh));
}

class AudioCycle::Impl final : public QObject
{
public:
    struct Request {
        bool input;
        std::function<bool()> current;
        std::function<void(QString)> done;
    };

    Impl()
    {
        deadline.setSingleShot(true);
        connect(&deadline, &QTimer::timeout, this, [this] {
            timedOut = true;
            command->kill();
        });
        command->setStandardErrorFile(QProcess::nullDevice());
        connect(command, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finish("Cannot start pactl. Check the audio tools.");
        }, Qt::QueuedConnection);
        connect(command, &QProcess::finished, this, &Impl::advance, Qt::QueuedConnection);
    }

    ~Impl() override
    {
        stopCommand(command);
    }

    void enqueue(Request request)
    {
        if (!request.current || !request.done || !request.current())
            return;
        if (requests.size() == 8)
            return request.done("Audio switching is busy. Try again.");
        requests.push_back(std::move(request));
        if (requests.size() == 1)
            QTimer::singleShot(0, this, &Impl::begin);
    }

private:
    enum class Step { List, Read, Set, Confirm };
    Step step = Step::List;
    std::deque<Request> requests;
    QProcess *command = new QProcess(this);
    QTimer deadline;
    bool timedOut = false;
    QString program, kind, device, target;
    QStringList names;

    void begin()
    {
        const bool input = requests.front().input;
        kind = input ? "source" : "sink";
        device = input ? "input" : "output";
        program = QStandardPaths::findExecutable("pactl");
        if (program.isEmpty())
            return finish("Install pactl to switch audio devices.");
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert("LC_ALL", "C");
        command->setProcessEnvironment(environment);
        names.clear();
        timedOut = false;
        deadline.start(2400);
        run(Step::List, {"--format=json", "list", kind + "s"});
    }

    void run(Step operation, const QStringList &arguments)
    {
        if (!requests.front().current())
            return finish({}, false);
        step = operation;
        command->start(program, arguments, QIODevice::ReadOnly);
    }

    void advance(int code, QProcess::ExitStatus status)
    {
        if (timedOut)
            return finish("The audio service did not respond.");
        if (code || status != QProcess::NormalExit)
            return finish("Could not switch the audio " + device + ". Check the audio service.");
        const auto data = command->readAllStandardOutput();
        if (step == Step::List) {
            const auto list = QJsonDocument::fromJson(data);
            if (!list.isArray())
                return finish("Could not read the audio " + device + " list.");
            for (const auto &item : list.array()) {
                const auto node = item.toObject();
                if (selectable(node, requests.front().input))
                    names.append(node.value("name").toString());
            }
            names.removeDuplicates();
            if (names.isEmpty())
                return finish("No available audio " + device + "s.");
            if (names.size() == 1)
                return finish("Only one audio " + device + " is available.");
            return run(Step::Read, {"get-default-" + kind});
        }
        if (step == Step::Set)
            return run(Step::Confirm, {"get-default-" + kind});
        const auto selected = QString::fromUtf8(data).trimmed();
        if (step == Step::Confirm)
            return finish(selected == target ? QString{} : "Could not confirm the new audio " + device + ".");
        const auto index = names.indexOf(selected);
        if (index < 0)
            return finish("Cannot identify the current audio " + device + ". Check the default in Plasma.");
        target = names.at((index + 1) % names.size());
        run(Step::Set, {"set-default-" + kind, target});
    }

    void finish(QString error, bool notify = true)
    {
        deadline.stop();
        auto job = std::move(requests.front());
        requests.pop_front();
        if (!requests.empty())
            QTimer::singleShot(0, this, &Impl::begin);
        if (notify && job.current())
            job.done(std::move(error));
    }
};

AudioCycle::AudioCycle() = default;
AudioCycle::~AudioCycle() = default;

void AudioCycle::next(bool input, std::function<bool()> current, std::function<void(QString)> done)
{
    if (!impl)
        impl = std::make_unique<Impl>();
    impl->enqueue({input, std::move(current), std::move(done)});
}

HeadsetSink headsetSink(const QString &usbPath)
{
    const auto sink = headsetEndpoint(usbPath, false);
    return {sink.name, sink.serial};
}

HeadsetSink headsetSource(const QString &usbPath)
{
    const auto source = headsetEndpoint(usbPath, true);
    return {source.name, source.serial};
}

static HeadsetSink confirmedEndpoint(const QString &usbPath, bool input)
{
    const auto endpoint = headsetEndpoint(usbPath, input);
    if (endpoint.muted || !endpoint.peak())
        throw input ? QStringLiteral("Unmute the microphone and raise its level in Mixer.")
                    : QStringLiteral("Unmute the headphones and raise their level in Mixer.");
    // Pulse can point at a different server. Only use the serial if the
    // same node still exists on the native PipeWire graph.
    const auto dump = QStandardPaths::findExecutable("pw-dump");
    if (dump.isEmpty())
        throw QStringLiteral("Install pw-dump to identify the headset.");
    const auto nodes = QJsonDocument::fromJson(request(dump, {"-N", "--", endpoint.name})).array();
    for (const auto &item : nodes) {
        const auto node = item.toObject();
        if (node.value("type") != "PipeWire:Interface:Node")
            continue;
        const auto props = node.value("info").toObject().value("props").toObject();
        if (props.value("node.name") == endpoint.name && props.value("object.serial").toInteger() == endpoint.serial &&
            props.value("media.class") == (input ? "Audio/Source" : "Audio/Sink"))
            return {endpoint.name, endpoint.serial};
    }
    throw QStringLiteral("The headset route changed. Refresh Mixer and retry.");
}

HeadsetSink headsetMicrophone(const QString &usbPath)
{
    return confirmedEndpoint(usbPath, true);
}

qint64 headsetTestTarget(const QString &usbPath, bool input)
{
    return confirmedEndpoint(usbPath, input).serial;
}

QVariantMap headsetMix(const QString &usbPath, const MixerChange &edit, std::stop_token stop)
{
    const auto program = QStandardPaths::findExecutable("pactl");
    if (program.isEmpty())
        return {{"error", "Install pactl to adjust this headset."}};
    if (!usbPath.startsWith("/devices/") || !usbPath.endsWith('/') || usbPath.size() <= 9)
        return {{"error", "Cannot identify this USB receiver."}};
    QVariantMap result;
    const auto &control = edit.control;
    const int value = edit.value;
    if (!control.isEmpty() && control != "source" && control != "sourceMute" &&
        control != "sink" && control != "sinkMute")
        return {{"error", "Unknown headset mixer control."}};
    try {
        const bool inputFirst = control.startsWith("source");
        for (const bool input : {inputFirst, !inputFirst}) {
            const QString kind = input ? QStringLiteral("source") : QStringLiteral("sink");
            const bool mute = control == kind + "Mute";
            Endpoint endpoint;
            try {
                endpoint = find(program, usbPath, kind, stop);
            } catch (const QString &failure) {
                // A missing list must not invalidate a verified change on
                // the other endpoint. Never continue a cancelled operation.
                if (control == kind || mute || stop.stop_requested() || QThread::currentThread()->isInterruptionRequested())
                    throw;
                result[kind + "Error"] = failure;
                continue;
            }
            const auto matchesReading = [&] {
                return endpoint.serial > 0 && edit.reading.value(kind + "Serial").toLongLong() == endpoint.serial &&
                       edit.reading.value(kind + "Name") == endpoint.name;
            };
            if (control == kind || mute) {
                if (!matchesReading() || value < 0 || value > (mute ? 1 : 100))
                    throw QStringLiteral("Check the headset connection and refresh the mixer.");
                QStringList args{"set-" + kind + (mute ? "-mute" : "-volume"), endpoint.name};
                if (mute) {
                    args.append(QString::number(value));
                } else {
                    // Preserve the latest balance even if Plasma changed it since the read.
                    const double peak = endpoint.peak();
                    for (int level : endpoint.volumes)
                        args.append(QString::number(qRound(65536.0 * value / 100 * (peak ? level / peak : 1))));
                }
                // Both the USB port and endpoint name may be reused on a fast replug.
                if (stop.stop_requested() || !edit.attached || !edit.attached())
                    throw QStringLiteral("The receiver changed. Refresh the mixer.");
                request(program, args, stop);
                endpoint = find(program, usbPath, kind, stop);
                if (!matchesReading() || (mute ? int(endpoint.muted) : qRound(endpoint.peak() * 100.0 / 65536)) != value)
                    throw QStringLiteral("Could not confirm the mixer change. Refresh and check the level.");
            }
            if (endpoint.serial > 0) {
                result[kind + "Name"] = endpoint.name;
                result[kind + "Serial"] = endpoint.serial;
                if (endpoint.index >= 0)
                    result[kind + "Index"] = endpoint.index;
                result[kind] = qRound(endpoint.peak() * 100.0 / 65536);
                result[kind + "Mute"] = endpoint.muted;
            }
        }
        if (!result.contains("sink") && !result.contains("source"))
            result["error"] = result.value("sinkError", result.value("sourceError",
                QStringLiteral("No matching audio endpoints. Check the receiver and refresh.")));
    } catch (const QString &failure) {
        return {{"error", failure}};
    }
    return result;
}
}
