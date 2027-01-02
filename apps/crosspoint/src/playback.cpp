module;
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QVariantMap>
#include <QFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>

module crosspoint.playback;
import :graph_p;
import crosspoint.acoustics;
import crosspoint.profiles;
import crosspoint.audiolink;

namespace crosspoint::audio
{
int writeHeadphoneFilters()
{
    // Even loopback rendering can start OpenAL's PipeWire hotplug monitor.
    // Keep backend selection local to this process so shortcuts inherit
    // the desktop settings.
    QJsonObject filters;
    try {
        if (!qputenv("ALSOFT_DRIVERS", "null"))
            throw QStringLiteral("Cannot prepare the offline headphone renderer.");
        Renderer renderer;
        for (size_t i = 0; i < channels.size(); ++i) {
            const QString channel = channels[i];
            if (channel == "LFE")
                continue;
            const auto response = renderer.impulse(angles[i]);
            for (int ear = 0; ear < 2; ++ear) {
                QString samples = "/ir:48000";
                for (const float sample : response[ear])
                    samples += "," + QString::number(sample, 'g', 8);
                filters.insert(channel + (ear ? "R" : "L"), samples);
            }
        }
    } catch (const QString &problem) {
        filters = {{"error", problem}};
    }
    return std::puts(QJsonDocument(filters).toJson(QJsonDocument::Compact).constData()) < 0 ? 1 : 0;
}

namespace
{
using helper::start;
using helper::stop;
using helper::run;

QJsonObject headphoneFilters()
{
    QByteArray bytes;
    try {
        bytes = run(QCoreApplication::applicationFilePath(), {"--session-filters"});
    } catch (const QString &) {
        throw QStringLiteral("Could not run the headphone renderer. Restart Crosspoint and retry.");
    }
    const auto filters = QJsonDocument::fromJson(bytes).object();
    if (const auto problem = filters.value("error").toString(); !problem.isEmpty())
        throw problem;
    return filters;
}

QJsonObject properties(const QJsonObject &node)
{
    return node.value("info").toObject().value("props").toObject();
}
Controls readControls(const QJsonObject &node)
{
    Controls result;
    const auto props = node.value("info").toObject().value("params").toObject().value("Props").toArray();
    for (const auto &prop : props) {
        const auto params = prop.toObject().value("params").toArray();
        for (int i = 0; i + 1 < params.size(); i += 2)
            if (params[i + 1].isDouble())
                result[params[i].toString()] = params[i + 1].toDouble();
    }
    return result;
}

bool matches(const Controls &observed, const Controls &requested)
{
    for (auto it = requested.cbegin(); it != requested.cend(); ++it)
        if (!observed.contains(it.key()) || std::abs(observed.value(it.key()) - it.value()) > .00001)
            return false;
    return true;
}

QString equalizerName(const Controls &confirmed)
{
    // controls() sends identical gains to both ears and matches() confirms
    // both. Saved user curves are snapshots, with no identity in a profile.
    std::array<int, bands.size()> gains;
    for (size_t i = 0; i < bands.size(); ++i)
        gains[i] = int(confirmed.value("eq" + QString::number(bands[i]) + "L:Gain"));
    for (const auto &curve : equalizerCurves)
        if (curve.gains == gains)
            return QString::fromLatin1(curve.name);
    return QStringLiteral("Custom");
}

// PipeWire can link a stereo player to all eight ports after remixing.
// Classify the original formats upstream of those links. The sink mixes
// its inputs before the filter, so a game needs priority over stereo music.
struct Sources
{
    QSet<int> stereo, multichannel;
    QMap<int, int> links;

    bool stereoOnly() const
    {
        return !links.isEmpty() && std::ranges::all_of(links, [this](int id) { return stereo.contains(id); });
    }

    // Unknown formats use the conservative multichannel graph. Only mark
    // a room when a multichannel source has actually joined the mix.
    QString selection() const
    {
        if (stereoOnly()) return "stereoStage";
        if (std::ranges::any_of(links, [this](int id) { return multichannel.contains(id); }))
            return "surroundRoom";
        return {};
    }

    void observe(int sink, int id, const QJsonObject &object)
    {
        if (object.value("info").isNull()) {
            links.remove(id);
            stereo.remove(id);
            multichannel.remove(id);
            return;
        }
        const auto info = object.value("info").toObject();
        if (object.value("type") == "PipeWire:Interface:Link") {
            const int output = info.value("output-node-id").toInt(-1);
            if (output >= 0 && info.value("input-node-id").toInt(-1) == sink && info.value("state") == "active")
                links[id] = output;
            else
                links.remove(id);
        } else if (object.value("type") == "PipeWire:Interface:Node") {
            const auto formats = info.value("params").toObject().value("Format").toArray();
            const auto format = formats.at(0).toObject();
            const bool audio = info.value("state") == "running" && formats.size() == 1 && format.value("mediaType") == "audio";
            if (audio && format.value("channels").toInt() == 2 && format.value("position").toArray() == QJsonArray{"FL", "FR"})
                stereo.insert(id);
            else
                stereo.remove(id);
            if (audio && format.value("channels").toInt() > 2) multichannel.insert(id);
            else multichannel.remove(id);
        }
    }
};

class Route final : public QObject
{
public:
    QString unit, name;
    std::optional<ProfileSnapshot> profile;
    // Keep the sink name stable for games. During a fast restart the old
    // graph may still be leaving PipeWire when the new one appears.
    const QString session = QUuid::createUuid().toString(QUuid::WithoutBraces);
    AudioLink link;
    quint64 requestedGeneration = 0, appliedGeneration = 0;
    Playback::Report report;
    bool bypass = false, lost = false;
    QProcess graph, watcher;
    QByteArray event;
    bool watching = false, receiverSeen = false;
    qint64 receiverSerial = 0;
    qint64 serial = 0;
    int node = -1, target = -1, stream = -1;
    Controls applied, stereo, multichannel;
    QString stereoStage, surroundRoom, lastMode;
    Sources sources;
    QTimer settle, layout;

    Route(QString unit, Playback::Resolve resolve, Playback::Report report)
        : unit(unit), name("crosspoint_" + unit),
          link(this, AudioLink::Direction::Playback, unit, name, session, std::move(resolve)), report(std::move(report))
    {
        graph.setParent(this);
        watcher.setParent(this);
        // Long-lived helpers must not accumulate a session's worth of
        // diagnostics in QProcess. The watcher emits only its JSON stream.
        graph.setStandardOutputFile(QProcess::nullDevice());
        graph.setStandardErrorFile(QProcess::nullDevice());
        watcher.setStandardErrorFile(QProcess::nullDevice());
        settle.setParent(this);
        settle.setSingleShot(true);
        connect(&settle, &QTimer::timeout, this, [this] { update(); });
        layout.setParent(this);
        layout.setSingleShot(true);
        connect(&layout, &QTimer::timeout, this, [this] {
            if (!serial || lost || applied.isEmpty() || settle.isActive())
                return;
            const auto &desired = sources.stereoOnly() ? stereo : multichannel;
            try {
                if (desired != applied) {
                    change(desired);
                    applied = desired;
                }
                // Gaming and Front can share coefficients. A change of
                // input still changes which setting controls this graph.
                if (listeningMode() != lastMode) {
                    QVariantMap state{{"enabled", true}, {"activityOnly", true}};
                    activity(state);
                    this->report(state);
                }
            } catch (const QString &error) {
                unconfirmed(error);
            }
        });
        connect(&graph, &QProcess::finished, this, [this] {
            if (serial)
                fail("PipeWire stopped the output. Restart it to reconnect.");
        });
        connect(&watcher, &QProcess::readyReadStandardOutput, this, [this] {
            try {
                QJsonArray updates;
                while (helper::nextBatch(watcher, event, updates))
                    if (!observe(updates))
                        return disconnected();
            } catch (const QString &) {
                disconnected();
            }
        });
        connect(&watcher, &QProcess::finished, this, [this] {
            if (serial && !lost)
                disconnected();
        });
    }
    ~Route() override
    {
        serial = 0;
        link.cancel();
        stop(watcher);
        stop(graph);
    }
    bool observe(const QJsonArray &updates)
    {
        const auto previous = sources.selection();
        for (const auto &item : updates) {
            const auto object = item.toObject();
            const int id = object.value("id").toInt(-1);
            if (object.value("info").isNull() && (id == target || (stream >= 0 && id == stream)))
                return false;
            sources.observe(node, id, object);
            if (object.value("type") != "PipeWire:Interface:Node")
                continue;
            const auto props = properties(object);
            if (props.value("crosspoint.route") == session && props.value("node.name") == name + ".output")
                stream = id;
            if (id == target && props.contains("object.serial")) {
                if (props.value("object.serial").toInteger() != receiverSerial)
                    return false;
                receiverSeen = true;
            }
        }
        const bool linked = link.observe(updates, target, stream);
        if (watching && !linked)
            return false;
        watching = receiverSeen && linked;
        // Coalesce the format and per-port link notifications. No profile
        // reload, desktop alerts or helper commands for an unchanged mix.
        if (previous != sources.selection())
            layout.start(15);
        return true;
    }
    void disconnected()
    {
        watching = false;
        if (!serial || lost)
            return;
        lost = true;
        settle.stop();
        layout.stop();
        stop(watcher);
        applied.clear();
        // Never let a game fall back to a different physical device. Keep
        // its input alive and wait for a verified receiver behind the graph.
        auto problem = [this](const QString &error) {
            report({{"enabled", true}, {"error", true}, {"serial", 0}, {"status", error}});
        };
        const auto silence = [this] {
            change({{"modeL:Gain 1", 0}, {"modeL:Gain 2", 0}, {"modeR:Gain 1", 0}, {"modeR:Gain 2", 0}});
        };
        link.wait(serial, silence, [this](const HeadsetSink &sink, int id) {
            monitor(id, sink.serial);
            lost = false;
            update();
        }, problem);
        // The other channel can still be carrying game audio. Silence it
        // now, then verify again before relinking. A failed command must
        // not drop the virtual sink and send the game to another device.
        try {
            silence();
        } catch (const QString &error) {
            problem(error);
        }
    }
    void fail(const QString &error)
    {
        serial = 0;
        link.cancel();
        stop(watcher);
        stop(graph);
        report({{"enabled", false}, {"error", true}, {"serial", 0}, {"status", error}});
    }
    void schedule(const ProfileSnapshot &title, std::optional<bool> direct)
    {
        profile = title;
        if (direct)
            bypass = *direct;
        if (!lost)
            settle.start(serial ? 60 : 0);
    }
    QString listeningMode() const
    {
        if (bypass || multichannel.value("modeL:Gain 2") <= 0) return {};
        const auto field = sources.selection();
        return field.isEmpty() ? QString{} : field == "stereoStage" ? stereoStage : surroundRoom;
    }
    void activity(QVariantMap &state)
    {
        lastMode = listeningMode();
        if (bypass) return;
        QStringList stages;
        // The master can stay on for a future multichannel source while
        // the current stereo path is direct.
        if (applied.value("modeL:Gain 2") > 0) stages.append("spatial");
        if (!lastMode.isEmpty()) {
            stages.append(sources.selection());
            state.insert("listeningMode", lastMode);
        }
        for (const auto channel : channels) {
            const auto key = QString("trim") + channel;
            if (applied.value(key + ":Gain 1") != 1.) stages.append(key);
        }
        for (const int hz : bands) {
            const auto key = "eq" + QString::number(hz);
            if (applied.value(key + "L:Gain") != 0.) stages.append(key);
        }
        state.insert("listeningStages", stages);
    }
    void update()
    {
        try {
            if (!profile)
                return;
            appliedGeneration = requestedGeneration;
            auto values = defaults();
            const auto prefix = unit + "/";
            const auto layers = profile->layers(unit);
            if (!layers)
                throw QStringLiteral("Cannot read the active headphone settings.");
            for (const auto *edits : {&layers->base, &layers->active}) {
                for (auto it = edits->begin(); it != edits->end(); ++it)
                    if (it.key().startsWith(prefix) && values.contains(it.key().sliced(prefix.size())))
                        values[it.key().sliced(prefix.size())] = it.value().toVariant();
            }
            multichannel = controls(values, bypass, false);
            stereo = controls(values, bypass, true);
            if (!serial)
                open(multichannel);
            const auto &desired = sources.stereoOnly() ? stereo : multichannel;
            if (desired != applied)
                change(desired);
            applied = desired;
            stereoStage = values.value("stereoStage").toString();
            surroundRoom = values.value("surroundRoom").toString();
            // The ring sends a discrete 7.1 stream even if music currently
            // uses Stereo Off. Alerts describe the master surround switch.
            const bool surround = multichannel.value("modeL:Gain 2") > 0;
            const auto mode = bypass ? "Bypass" : surround ? "Spatial" : "Stereo";
            QVariantMap state{{"enabled", true}, {"error", false}, {"serial", serial}, {"bypass", bypass},
                              {"surroundActive", surround},
                              {"status", profile->name() + " · " + mode + " · Choose Crosspoint 7.1 in the game or Plasma."}};
            if (!bypass)
                state.insert("equalizerName", equalizerName(applied));
            activity(state);
            report(state);
        } catch (const QString &error) {
            unconfirmed(error);
        }
    }

    void unconfirmed(const QString &error)
    {
        // A failed readback may follow a partially applied update.
        // Verify the next request even if it matches our old cache.
        applied.clear();
        if (serial)
            report({{"enabled", true}, {"error", true}, {"status", error}});
        else
            fail(error);
    }

    void monitor(int id, qint64 expected)
    {
        stop(watcher);
        sources = {};
        event.clear();
        watching = false;
        receiverSeen = false;
        stream = -1;
        link.resetObservation();
        target = id;
        receiverSerial = expected;
        start(watcher, "pw-dump", {"-N", "-m", "-i", "2"});
        QDeadlineTimer firstSnapshot(500);
        while (!watching && !firstSnapshot.hasExpired() && !QThread::currentThread()->isInterruptionRequested() &&
               watcher.state() == QProcess::Running)
            watcher.waitForReadyRead(25);
        if (!watching || watcher.state() != QProcess::Running)
            throw QStringLiteral("Cannot monitor the receiver. Check the connection and retry.");
    }

    void open(const Controls &desired)
    {
        const auto sink = link.endpoint();
        QTemporaryDir files(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/crosspoint-XXXXXX");
        const auto bytes = configuration(sink.serial, name, session, desired, headphoneFilters());
        QFile file(files.filePath("headphones.conf"));
        if (!files.isValid() || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            file.write(bytes) != bytes.size() || !file.flush())
            throw QStringLiteral("Cannot prepare the PipeWire filter.");
        file.close();
        start(graph, "pipewire", {"-c", file.fileName()});
        QElapsedTimer deadline;
        deadline.start();
        while (deadline.elapsed() < 2000 && !QThread::currentThread()->isInterruptionRequested() &&
               !graph.waitForFinished(65)) {
            const auto path = link.inspect(sink);
            if (!path.complete())
                continue;
            if (!matches(readControls(path.device), desired))
                throw QStringLiteral("PipeWire did not confirm the headphone filters.");
            node = path.device.value("id").toInt(-1);
            monitor(path.target, sink.serial);
            serial = properties(path.device).value("object.serial").toInteger();
            if (serial > 0) {
                applied = desired;
                return;
            }
        }
        throw QStringLiteral("Could not link the 7.1 filter. Check PipeWire and the receiver.");
    }

    QJsonObject current()
    {
        const auto list = QJsonDocument::fromJson(run("pw-dump", {"-N", name})).array();
        for (const auto &item : list) {
            const auto object = item.toObject();
            const auto props = properties(object);
            if (object.value("id").toInt(-1) == node && props.value("node.name") == name &&
                props.value("crosspoint.route") == session &&
                props.value("object.serial").toInteger() == serial)
                return object;
        }
        throw QStringLiteral("The 7.1 output disappeared. Stop and restart it.");
    }
    void change(const Controls &desired)
    {
        const auto actual = readControls(current());
        QStringList params;
        for (auto it = desired.cbegin(); it != desired.cend(); ++it) {
            if (actual.contains(it.key()) && std::abs(actual.value(it.key()) - it.value()) <= .00001)
                continue;
            params << '"' + it.key() + '"' << QString::number(it.value(), 'f', 7);
        }
        if (!params.isEmpty()) {
            run("pw-cli", {"set-param", QString::number(node), "Props", "{ params = [ " + params.join(' ') + " ] }"});
            if (!matches(readControls(current()), desired))
                throw QStringLiteral("Headphone settings were not confirmed. Retry or stop the output.");
        }
    }
};
} // namespace

class Playback::Impl final : public QObject
{
public:
    QThread thread;
    Route *route;
    quint64 generation = 0;
    Report deliver;
    Impl(QString unit, Report report, Resolve resolve) : deliver(std::move(report))
    {
        route = new Route(unit, resolve, [this](const QVariantMap &state) {
            QMetaObject::invokeMethod(this, [this, state, applied = route->appliedGeneration] {
                // A terminal disconnect belongs to the route itself. Only
                // publish confirmed settings for the current request.
                if (state.value("enabled").toBool() && !state.value("error").toBool() && applied != generation)
                    return;
                if (auto send = deliver)
                    send(state);
            });
        });
        route->moveToThread(&thread);
        connect(&thread, &QThread::finished, route, &QObject::deleteLater);
        thread.start();
    }
    void retire()
    {
        // Detach callbacks first. Lock handling and device releases share
        // this event loop and cannot wait for a stalled PipeWire helper.
        deliver = {};
        thread.requestInterruption();
        thread.quit();
        setParent(QCoreApplication::instance());
        reap();
    }
    void reap()
    {
        if (thread.wait(0))
            deleteLater();
        else
            QTimer::singleShot(20, this, &Impl::reap);
    }
    ~Impl() override { thread.wait(); }
};

Playback::Playback(QString unit, Report report, Resolve resolve)
    : impl(std::make_unique<Impl>(unit, std::move(report), std::move(resolve)))
{
}
Playback::~Playback() { impl.release()->retire(); }
void Playback::apply(const ProfileSnapshot &profile, std::optional<bool> bypass)
{
    auto *route = impl->route;
    QMetaObject::invokeMethod(route, [route, profile, bypass, revision = ++impl->generation] {
        route->requestedGeneration = revision;
        route->schedule(profile, bypass);
    });
}
} // namespace crosspoint::audio
