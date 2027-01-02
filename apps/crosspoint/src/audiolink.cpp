module;
#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#include <csignal>
#include <functional>
#include <sys/prctl.h>
#include <unistd.h>
#include <utility>

module crosspoint.audiolink;
import crosspoint.devices;
import crosspoint.mixer;

namespace crosspoint::audio
{
namespace helper
{
// pw-dump -m -i 2 writes one JSON array per snapshot or change batch.
// Only the closing bracket of the root array starts in the first column.
bool nextBatch(QProcess &process, QByteArray &pending, QJsonArray &batch)
{
    while (process.canReadLine()) {
        const auto line = process.readLine();
        pending.append(line);
        if (!line.startsWith(']'))
            continue;
        const auto document = QJsonDocument::fromJson(pending);
        pending.clear();
        if (!document.isArray())
            throw QStringLiteral("Cannot verify the headset connections.");
        batch = document.array();
        return true;
    }
    return false;
}

void stop(QProcess &process)
{
    process.blockSignals(true);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(350);
    }
}
void start(QProcess &process, const QString &program, const QStringList &args)
{
    if (QThread::currentThread()->isInterruptionRequested())
        throw QStringLiteral("Audio stopped.");
    const auto path = QStandardPaths::findExecutable(program);
    if (path.isEmpty())
        throw QStringLiteral("Install %1 for headset audio.").arg(program);
    process.setChildProcessModifier([parent = getpid()] {
        if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != parent)
            _exit(1);
    });
    process.blockSignals(false);
    process.start(path, args, QIODevice::ReadOnly);
    if (!process.waitForStarted(1000))
        throw QStringLiteral("Could not start %1.").arg(program);
}
QByteArray run(const QString &program, const QStringList &args)
{
    QProcess process;
    start(process, program, args);
    QDeadlineTimer deadline(1400);
    while (process.state() != QProcess::NotRunning && !deadline.hasExpired() &&
           !QThread::currentThread()->isInterruptionRequested())
        process.waitForFinished(25);
    if (process.state() != QProcess::NotRunning || process.exitCode() || process.exitStatus() != QProcess::NormalExit) {
        stop(process);
        if (program == "pw-link")
            throw QStringLiteral("Could not connect the headset channels. Reconnect the receiver or restart audio.");
        throw QStringLiteral("PipeWire did not respond. Check the audio service.");
    }
    return process.readAllStandardOutput();
}

}

namespace
{
QJsonObject properties(const QJsonObject &node)
{
    return node.value("info").toObject().value("props").toObject();
}
struct Port {
    int id = -1;
    QString address;
    bool linked = false;
};

// A receiver may stay present while PipeWire removes one of its channels.
// Retain only the ports on this path and links on the filter's private side.
// A client of the virtual device is independent of that wiring.
bool collect(QMap<int, QJsonObject> &wiring, const QJsonArray &batch, int from, int to, bool voice)
{
    bool changed = false;
    for (const auto &item : batch) {
        const auto object = item.toObject();
        const int id = object.value("id").toInt(-1);
        if (id < 0)
            continue;
        const auto info = object.value("info");
        if (info.isNull()) {
            changed |= wiring.remove(id) > 0;
            continue;
        }
        const auto type = object.value("type");
        if (type == "PipeWire:Interface:Port") {
            const auto props = properties(object);
            const auto parent = props.value("node.id").toInt(-1);
            const auto direction = props.value("port.direction");
            if (parent < 0 || !((parent == from && direction == "out") || (parent == to && direction == "in")))
                continue;
        } else if (type == "PipeWire:Interface:Link") {
            const int stream = voice ? to : from;
            if (stream < 0 || info.toObject().value(voice ? "input-node-id" : "output-node-id").toInt(-1) != stream)
                continue;
        } else {
            continue;
        }
        wiring.insert(id, object);
        changed = true;
    }
    return changed;
}

// Only a fresh, independent inventory may supply addresses for repairs.
// The event stream uses the same validation without permission to add links.
bool connected(const QMap<int, QJsonObject> &wiring, int from, int to, bool voice,
               AudioLink::Path *repair = nullptr, const QString &originName = {}, const QString &endName = {})
{
    if (from < 0 || to < 0)
        return false;
    QMap<QString, Port> sources, destinations;
    for (const auto &object : wiring) {
        if (object.value("type") != "PipeWire:Interface:Port")
            continue;
        const auto props = properties(object);
        const bool source = props.value("node.id").toInt(-1) == from;
        const auto channel = props.value("audio.channel").toString();
        const auto port = props.value("port.name").toString();
        auto &ports = source ? sources : destinations;
        if (ports.contains(channel) || port.isEmpty())
            return false;
        ports.insert(channel, {object.value("id").toInt(), port});
    }
    if (sources.keys() != destinations.keys() ||
        !(sources.keys() == QStringList{"FL", "FR"} || (voice && sources.keys() == QStringList{"MONO"})))
        return false;
    for (const auto &link : wiring) {
        if (link.value("type") != "PipeWire:Interface:Link")
            continue;
        const auto info = link.value("info").toObject();
        bool valid = false;
        for (auto it = sources.begin(); it != sources.end(); ++it) {
            if (it->id == info.value("output-port-id").toInt(-1) && !it->linked &&
                destinations.value(it.key()).id == info.value("input-port-id").toInt(-1)) {
                valid = true;
                it->linked = true;
                break;
            }
        }
        if (!valid || info.value("output-node-id").toInt(-1) != from || info.value("input-node-id").toInt(-1) != to ||
            info.value("state") == "error") {
            if (repair)
                throw QStringLiteral("Check the headset connections in PipeWire.");
            return false;
        }
        if (info.value("state") != "paused" && info.value("state") != "active")
            return false;
    }
    for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
        if (it->linked)
            continue;
        if (!repair)
            return false;
        repair->missing.append({originName + ":" + it->address, endName + ":" + destinations.value(it.key()).address});
    }
    return true;
}
}

AudioLink::AudioLink(QObject *parent, Direction direction, QString unit, QString name, QString session, Resolve resolve)
    : QObject(parent), voice(direction == Direction::Voice), unit(std::move(unit)), name(std::move(name)),
      session(std::move(session)), resolve(std::move(resolve))
{
    arrivals.setParent(this);
    arrivals.setStandardErrorFile(QProcess::nullDevice());
    retry.setParent(this);
    retry.setSingleShot(true);
    connect(&retry, &QTimer::timeout, this, [this] { recover(); });
    connect(&arrivals, &QProcess::readyReadStandardOutput, this, [this] {
        try {
            QJsonArray batch;
            while (serial && helper::nextBatch(arrivals, updates, batch))
                observeRecovery(batch);
        } catch (const QString &error) {
            retry.stop();
            helper::stop(arrivals);
            problem(error);
        }
    });
    connect(&arrivals, &QProcess::finished, this, [this] {
        retry.stop();
        if (serial)
            problem("Cannot monitor audio devices. Restart the route after reconnecting.");
    });
}

AudioLink::~AudioLink() { cancel(); }

bool AudioLink::observe(const QJsonArray &batch, int receiver, int stream)
{
    filter = stream;
    const int from = voice ? receiver : stream, to = voice ? stream : receiver;
    if (collect(wiring, batch, from, to, voice))
        complete = connected(wiring, from, to, voice);
    return complete;
}

void AudioLink::observeRecovery(const QJsonArray &batch)
{
    // Removing a duplicate name, port or crossed link can make a path
    // unambiguous again without any new device or channel appearing.
    // Ignore ordinary activity on existing links.
    bool changed = false;
    for (const auto &item : batch) {
        const auto object = item.toObject();
        const int id = object.value("id").toInt(-1);
        if (id < 0)
            continue;
        const auto info = object.value("info");
        if (info.isNull()) {
            changed |= available.remove(id) > 0;
            continue;
        }
        if (available.contains(id))
            continue;
        const auto type = object.value("type");
        if (type == "PipeWire:Interface:Node") {
            if (properties(object).value("media.class") != (voice ? "Audio/Source" : "Audio/Sink"))
                continue;
            available.insert(id, Observed::Device);
        } else if (type == "PipeWire:Interface:Port") {
            const auto props = properties(object);
            const int parent = props.value("node.id").toInt(-1);
            if (parent < 0 || (parent != filter && available.value(parent) != Observed::Device))
                continue;
            const bool outgoing = parent == filter ? !voice : voice;
            if (props.value("port.direction") != (outgoing ? "out" : "in"))
                continue;
            available.insert(id, Observed::Port);
        } else if (type == "PipeWire:Interface:Link") {
            const auto link = info.toObject();
            if (filter < 0 || link.value(voice ? "input-node-id" : "output-node-id").toInt(-1) != filter ||
                (link.value("state") != "active" && link.value("state") != "paused" && link.value("state") != "error"))
                continue;
            available.insert(id, Observed::Link);
        } else {
            continue;
        }
        changed = true;
    }
    if (changed && !retry.isActive()) {
        attempts = 0;
        retry.start(180);
    }
}

HeadsetSink AudioLink::endpoint()
{
    // An injected resolver stands in for the complete physical identity check.
    // A port-derived profile ID can be selected explicitly but cannot establish
    // that a receiver appearing on that port later is the same unit.
    if (resolve) {
        identified = true;
        return resolve();
    }
    const auto devices = discover("/sys/bus/hid/devices", true);
    for (const auto &entry : devices) {
        const auto device = entry.toMap();
        if (!headsetAudio(hardware::traits(device)) || device.value("uid") != unit)
            continue;
        const bool known = device.value("identified").toBool();
        if (serial && !known)
            break;
        identified = known;
        const auto usb = device.value("usbPath").toString();
        if (voice)
            return serial ? headsetSource(usb) : headsetMicrophone(usb);
        return headsetSink(usb);
    }
    throw QStringLiteral("Reconnect the headset receiver.");
}

// PipeWire can recycle numeric IDs immediately. Resolve both endpoints in
// one snapshot, then check every channel and direction of the actual links.
AudioLink::Path AudioLink::inspect(const HeadsetSink &sink)
{
    const auto snapshot = QJsonDocument::fromJson(helper::run("pw-dump", {"-N"})).array();
    const auto streamName = name + (voice ? ".input" : ".output");
    Path path;
    int stream = -1;
    int streamNames = 0, endpointNames = 0;
    for (const auto &item : snapshot) {
        const auto object = item.toObject();
        if (object.value("type") != "PipeWire:Interface:Node")
            continue;
        const auto props = properties(object);
        const auto key = props.value("node.name");
        const bool ours = props.value("crosspoint.route") == session;
        // pw-link resolves names across node classes. During recovery also
        // watch for removal of matching streams and opposite-class nodes.
        // Their IDs only wake a fresh inspection, never authorize a link.
        if (serial && (key == streamName || key == sink.name))
            available.insert(object.value("id").toInt(), Observed::Device);
        streamNames += key == streamName;
        endpointNames += key == sink.name;
        if (ours && key == name && props.value("audio.channels").toInt() == (voice ? 1 : 8))
            path.device = object;
        if (ours && key == streamName)
            stream = object.value("id").toInt(-1);
        if (key == sink.name && props.value("object.serial").toInteger() == sink.serial &&
            props.value("media.class") == (voice ? "Audio/Source" : "Audio/Sink"))
            path.target = object.value("id").toInt(-1);
    }
    // pw-link uses addresses by name. During a rapid restart two streams
    // may briefly have the same address. Wait until it is unambiguous.
    if (path.target < 0)
        return {};
    const Path pending{{}, path.target, {}};
    if (streamNames != 1 || endpointNames != 1 || stream < 0 || path.device.isEmpty() ||
        (serial && properties(path.device).value("object.serial").toInteger() != serial))
        return pending;
    const int from = voice ? path.target : stream, to = voice ? stream : path.target;
    QMap<int, QJsonObject> channels;
    collect(channels, snapshot, from, to, voice);
    if (!connected(channels, from, to, voice, &path, voice ? sink.name : streamName, voice ? streamName : sink.name))
        return pending;
    return path;
}

void AudioLink::wait(qint64 current, std::function<void()> mute, std::function<void(HeadsetSink, int)> found,
                     std::function<void(QString)> failed)
{
    if (!identified || !current) {
        failed(voice ? "Cannot identify the receiver. Reconnect it and restart voice input."
                     : "Cannot identify the receiver. Reconnect it and restart the output.");
        return;
    }
    serial = current;
    silence = std::move(mute);
    resume = std::move(found);
    problem = std::move(failed);
    problem(voice ? "Microphone connection lost. Waiting for the headset."
                  : "Playback connection lost. Waiting for both channels.");
    attempts = 0;
    retry.start(180);
}

void AudioLink::recover()
{
    if (!serial)
        return;
    if (arrivals.state() == QProcess::NotRunning) {
        try {
            helper::start(arrivals, "pw-dump", {"-N", "-m", "-i", "2"});
        } catch (const QString &error) {
            problem(error);
            return;
        }
    }
    bool matched = false;
    try {
        const auto sink = endpoint();
        matched = true;
        const auto path = inspect(sink);
        matched = path.target >= 0;
        if (path.device.isEmpty())
            throw QStringLiteral("Cannot verify the audio channels. Check the headset in Plasma.");
        // The policy target remains pinned to the old serial. Only create
        // missing passive links while the filter is confirmed silent.
        if (silence)
            silence();
        for (const auto &[from, to] : path.missing)
            helper::run("pw-link", {"-P", "-w", from, to});
        const auto confirmed = endpoint();
        if (confirmed.serial != sink.serial || confirmed.name != sink.name || !inspect(sink).complete())
            throw QStringLiteral("Check the headset audio channels and retry.");
        resume(sink, path.target);
        cancel();
    } catch (const QString &error) {
        // USB, the sound card and its ports can arrive separately. After
        // settling, sleep until the wiring changes again. No idle polling.
        if (++attempts < 3)
            retry.start(450 * attempts);
        else if (matched)
            problem(error);
    }
}

void AudioLink::cancel()
{
    serial = 0;
    retry.stop();
    helper::stop(arrivals);
    updates.clear();
    available.clear();
}
}
