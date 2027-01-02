module;
#include <QCoreApplication>
#include <QDebug>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QScopeGuard>
#include <QSocketNotifier>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <atomic>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

module crosspoint.output;
import crosspoint.hid;
import :keycontrols_p;
import :press_p;
import :mouse_p;
import :radio_p;
import crosspoint.mouse;
import crosspoint.mousebuttons;
import crosspoint.assignments;
import crosspoint.scripts;
import crosspoint.hidpp;
import crosspoint.zone;
import :routes_p;
import crosspoint.effects;
import crosspoint.animationpreview;
import crosspoint.keycontrols;
import crosspoint.power;
import crosspoint.feed;
import crosspoint.monitor;
import crosspoint.screencast;
import crosspoint.devices;
import crosspoint.profiles;
import crosspoint.playback;
import crosspoint.voiceroute;

namespace crosspoint
{
std::optional<GameModeQueue::Request> GameModeQueue::take(bool deferWrites)
{
    const bool check = !checks.isEmpty();
    if (!check && (deferWrites || writes.isEmpty()))
        return {};
    auto &pending = check ? checks : writes;
    const auto first = pending.cbegin();
    Request request{*first, check};
    pending.erase(first);
    return request;
}

static void clearSwitch(QVariantMap &status, const QString &id)
{
    for (const auto *field : {"/switch", "/switchLocked", "/checked", "/unavailable", "/checkError", "/switchWatch"})
        status.remove(id + field);
}

static void showSwitch(QVariantMap &status, const QString &id, const gameMode::State &sample)
{
    status[id + "/switch"] = sample.active ? "On" : "Off";
    status[id + "/switchLocked"] = sample.locked;
    status[id + "/checked"] = QTime::currentTime().toString("HH:mm:ss");
}

bool GameModeQueue::drain(QVariantMap &status, const QString &id, int fd, int address, int feature) const
{
    std::optional<gameMode::State> last;
    const auto result = hidpp::clearPending(fd, address, [&](const QByteArray &packet) {
        if (const auto sample = gameMode::switchEvent(packet, address, feature))
            last = sample;
        return false;
    });
    // Never publish a sample from a replaced receiver slot or a queue
    // that could have dropped a disconnect. Only Refresh can restart it.
    if (result != hidpp::Readiness::Ready) {
        clearSwitch(status, id);
        status[id + "/checkError"] = "Switch reading expired. Wake the keyboard and refresh.";
        return false;
    }
    if (last)
        showSwitch(status, id, *last);
    return true;
}

void GameModeQueue::report(QVariantMap &status, const Request &request,
                           const std::optional<gameMode::State> &sample, const QString &error) const
{
    const auto &id = request.id;
    // A map job reads the switch before it sends its write. Its eventual
    // acknowledgement cannot update or revive an expired editor observation.
    if (request.check && (sample || !error.isEmpty())) {
        clearSwitch(status, id);
        if (sample) {
            showSwitch(status, id, *sample);
            status[id + "/unavailable"] = sample->unavailable.join(',');
        } else {
            status[id + "/checkError"] = error;
        }
    }
    // An explicit check can arrive while a background sync is running.
    if (!checks.contains(id))
        status.remove(id + "/checking");
}

void GameModeQueue::interrupt(QVariantMap &status, const QString &id)
{
    checks.remove(id);
    writes.remove(id);
    clearSwitch(status, id);
    status.remove(id + "/checking");
    status.remove(id + "/modeProfile");
}

void Stages::configure(const QVariantMap &table)
{
    QList<int> next;
    for (const auto &value : table.value("levels").toList())
        next.append(value.toInt());
    if (normal != table.value("defaultDpi").toInt() || levels != next) {
        levels = next;
        normal = selected = table.value("defaultDpi").toInt();
    }
    shift = table.value("shiftDpi").toInt();
    const auto bind = [](Layer &layer, int bit, const QString &action) {
        if (action == "shift") layer.hold |= bit;
        else if (action == "up") layer.up |= bit;
        else if (action == "down") layer.down |= bit;
        else if (action == "cycle") layer.cycle |= bit;
        else if (action == "default") layer.reset |= bit;
        else if (action == "goToShift") layer.goToShift |= bit;
    };
    Layer first, second;
    int keys = 0;
    for (const auto &button : mousebuttons::controls) {
        const auto action = table.value(button.field, button.fallback);
        if (action == "layer")
            keys |= button.bit();
        if (!mousebuttons::allowsLayer(action))
            continue;
        const auto other = table.value(QStringLiteral("layer:") + button.field, "base");
        bind(first, button.bit(), action.toString());
        bind(second, button.bit(), (other == "base" ? action : other).toString());
    }
    const bool sharing = table.value(actions::shiftField(true)).toBool();
    if (keys != selectors || first != primary || second != alternate || sharing != sharedShift)
        cancel();
    sharedShift = sharing;
    selectors = keys;
    primary = first;
    alternate = second;
}
bool Stages::update(int buttons, bool enabled, bool other)
{
    const int before = speed();
    report.update(buttons, selectors, enabled, sharedShift && other);
    const auto &layer = report.shifted() ? alternate : primary;
    const int pressed = report.pressed;
    // Hold the choice made on press even if G-Shift is released first.
    heldShift = enabled ? (heldShift & buttons) | (pressed & layer.hold) : 0;
    const auto index = levels.indexOf(selected);
    const bool up = pressed & (layer.up | layer.cycle);
    const bool down = pressed & layer.down;
    if (pressed & layer.reset)
        selected = normal;
    else if (pressed & layer.goToShift)
        selected = shift;
    else if (up && !down && index >= 0) {
        if (index + 1 < levels.size())
            selected = levels[index + 1];
        else if (pressed & layer.cycle)
            selected = levels.first();
    } else if (down && !up && index > 0) {
        selected = levels[index - 1];
    }
    return before != speed();
}
namespace
{
struct Profile {
    QJsonObject base, local;
    QString prefix;
    QVariantMap commands, categories;
    QVariantMap defaults = factory();
    QVariant value(const QString &name) const
    {
        const auto id = prefix + name;
        if (local.contains(id))
            return local[id].toVariant();
        if (base.contains(id))
            return base[id].toVariant();
        return defaults["values"].toMap().value(name);
    }
    Lighting colors(const QJsonObject &power, KeyLayout layout) const
    {
        const auto fields = [&](const QJsonObject &source) {
            QVariantMap values;
            for (auto it = source.begin(); it != source.end(); ++it)
                if (it.key().startsWith(prefix))
                    values.insert(it.key().mid(prefix.size()), it.value().toVariant());
            return values;
        };
        const auto parent = fields(base), edits = fields(local);
        auto values = defaults.value("values").toMap();
        values.insert(commands);
        values.insert(parent);
        // A per-profile effect takes precedence over a synchronized default.
        if (edits.contains("pattern"))
            values.remove("syncLighting");
        values.insert(edits);
        const auto palette = keyPalette(parent, edits, commands, categories);
        if (power.value("powerStage").toString().isEmpty())
            return lighting(values, palette, 0, layout);
        const auto plan = PowerPlan::parse(power.value("plan").toObject());
        return plan ? powerLighting(values, palette, *plan, power.value("powerStage").toString(), layout)
                    : lighting(values, palette, 0, layout);
    }
};

mouse::Request exchange(Hid &hid, bool *waiting = nullptr)
{
    return [&hid, waiting](int index, int function, const QByteArray &data) {
        try {
            return hid.request(index, function, data);
        } catch (const QString &) {
            // A receiver can keep the same sysfs node across a radio loss.
            // Only a confirmed session may follow the device back.
            if (waiting && hid.interrupted())
                *waiting = true;
            throw;
        }
    };
}

// One lease is tied to one enumerated endpoint. Reconnecting creates a new
// sysfs path. Never replay an old restore operation on the replacement.
struct Lease {
    hardware::Traits hardwareInfo;
    QString endpoint, inputDirectory;
    mouse::Session sensor;
    std::shared_ptr<Hid> listener;
    std::shared_ptr<WheelLease> wheel;
    bool mouse = false, identified = false, suspended = false, radio = false, silent = false;
    bool verified = false;
    QString selected;
    zone::Session lighting;
    KeyLayout layout = KeyLayout::US;

    bool suspendKeyboard(zone::Session::Loss cause)
    {
        // A dropped read can also happen on a cable. Only a receiver can
        // retain its node across a genuine link change.
        if (mouse || (!radio && cause != zone::Session::Loss::SilentRead) ||
            !identified || !QFileInfo::exists(endpoint) || !lighting.suspend(cause))
            return false;
        suspended = true;
        silent = cause == zone::Session::Loss::SilentRead;
        return true;
    }

    bool suspendMouse(bool quiet = false)
    {
        // A sleeping radio can leave the same HID child in sysfs, even
        // after the listener disappears. Keep only the identity and
        // verified settings for comparison on this exact attachment.
        if (!mouse || !sensor.acquired() || !QFileInfo::exists(endpoint))
            return false;
        if (wheel) wheel->active = false;
        wheel.reset();
        listener.reset();
        suspended = true;
        silent = quiet;
        return true;
    }

    bool releaseLighting()
    {
        Hid hid(endpoint, Hid::Model::ProXTkl, selected);
        return lighting.restore(exchange(hid)) && hid.attached();
    }

    void restore(mouse::Restore policy = mouse::Restore::Once)
    {
        if (suspended && !silent)
            return;
        if (mouse) {
            if (wheel) wheel->active = false;
            wheel.reset();
            listener.reset();
            if (sensor.acquired()) {
                Hid hid(endpoint, Hid::Model::G502X, identified ? selected : QString{});
                if (suspended) {
                    // Stop or Quit can win the race with the next wake
                    // check. Restore only if our settings are still there.
                    sensor.confirmAfterSilence(exchange(hid), hid.paired());
                    suspended = false;
                }
                sensor.restore(exchange(hid), hid.paired(), policy);
            }
        } else if (lighting.acquired()) {
            releaseLighting();
        }
    }
    struct Request {
        int trial = 0;
        Stages stages;
        qint64 now = 0, origin = 0;
        std::optional<Keyframes> sequence;
        std::shared_ptr<const Effects> previous;
        Frame composite;
        game::Report match;
        QJsonObject power;
        bool wheelReady = false, wheelTrial = false;
        std::shared_ptr<WheelLease> wheelCheck;
        bool mouseLost = false, recheck = false;
        mouse::Update mouseUpdate = mouse::Update::Edit;
        bool software = false, keyboard = false, deviceEffects = false, unlocked = false, redraw = false, wake = false;
    };
    struct Response {
        Lighting lighting;
        bool delegated = false, waitingForKeyboard = false, waitingForMouse = false, replaced = false;
        bool interruptedLighting = false, pauseLighting = false, releasedFrame = false;
        QString lightingIssue;
        qint64 origin = 0;
        QVariantMap table;
        actions::Map mouseActions;
        scripts::Program program;
        int buttons = 0, modeFeature = 0, appliedDpi = 0, appliedRate = 0;
        QStringList supportedRates;
        bool wheelConfirmed = false;
        std::shared_ptr<WheelLease> wheel;
        QString inputDirectory;
        std::shared_ptr<Hid> listener, quietRadio;
    };
    void mouseCommand(Response &answer, auto command)
    {
        auto hid = std::make_shared<Hid>(endpoint, Hid::Model::G502X, identified ? selected : QString{});
        try {
            command(*hid, exchange(*hid, sensor.acquired() ? &answer.waitingForMouse : nullptr));
        } catch (const QString &) {
            if (identified && radio && hid->timedOut() && sensor.canWaitForReply()) {
                answer.waitingForMouse = true;
                answer.quietRadio = std::move(hid);
            }
            throw;
        }
    }

    QString apply(const Profile &profile, Request request, Response &answer)
    {
        if (mouse) {
            const auto table = profile.value("dpi").toMap();
            if (!validSensitivity(QJsonObject::fromVariantMap(table)))
                throw QStringLiteral("Invalid DPI stages. Reset sensitivity before enabling live control.");
            answer.table.insert(table);
            for (const auto &button : mousebuttons::controls)
                if (!answer.table.contains(button.field))
                    answer.table[button.field] = profile.value(button.field);
            // Reconcile the physical selection with the same profile revision
            // as the bindings before writing. An old speed may still be in
            // the table after a change to Default or a held Shift.
            request.stages.configure(answer.table);
            const bool temporary = request.trial && request.stages.levels.contains(request.trial);
            const int value = temporary ? request.trial
                              : request.software ? request.stages.speed() : request.stages.normal;
            const int rate = request.software ? profile.value("rate").toInt() : 0;
            if (request.software && !rate)
                throw QStringLiteral("Missing mouse report rate.");
            const int assigned = rate ? mousebuttons::assigned(answer.table) : 0;
            const bool divert = rate && request.wheelTrial && request.unlocked && request.wheelReady &&
                                answer.mouseActions.usesWheelInputs();
            const bool waking = request.mouseUpdate != mouse::Update::Edit;
            if ((!divert || waking) && wheel) {
                wheel->active = false;
                wheel.reset();
            }
            const bool changing = waking || sensor.needs(value, rate, assigned, divert);
            if (changing) {
                if (rate && (!listener || waking))
                    listener = std::make_shared<Hid>(endpoint, Hid::Model::G502X, identified ? selected : QString{});
                if (!rate)
                    listener.reset();
                mouseCommand(answer, [&](Hid &hid, const mouse::Request &send) {
                    sensor.apply(send, value, rate, hid.paired(), assigned, divert, request.mouseUpdate);
                });
                if (!wheel && sensor.wheelFeature())
                    wheel = std::make_shared<WheelLease>(sensor.wheelFeature(), sensor.wheelMultiplier());
            }
            if (wheel && wheel == request.wheelCheck) {
                mouseCommand(answer, [&](Hid &hid, const mouse::Request &send) {
                    sensor.confirmWheel(send, hid.paired());
                });
                answer.wheelConfirmed = true;
            } else if (!changing && rate && request.recheck) {
                mouseCommand(answer, [&](Hid &hid, const mouse::Request &send) {
                    sensor.confirmSoftware(send, hid.paired());
                });
            }
            answer.wheel = wheel;
            answer.appliedDpi = value;
            answer.appliedRate = sensor.reportRate();
            for (int hz : sensor.supportedRates())
                answer.supportedRates.append(QString::number(hz));
            answer.buttons = sensor.buttonFeature();
            answer.modeFeature = sensor.modeFeature();
            answer.listener = listener;
            const QString speed = QStringLiteral("%1 DPI").arg(value);
            QString state = QStringLiteral(" confirmed");
            if (answer.buttons) {
                state = QStringLiteral(" · %1 Hz · Software control").arg(answer.appliedRate);
                if (answer.appliedRate != rate)
                    state += QStringLiteral(" · Saved %1 Hz unavailable").arg(rate);
            }
            return speed + state + (wheel ? " · Scroll trial" : "") + (temporary ? " · Testing stage" : "");
        }
        answer.lighting = profile.colors(request.power, layout);
        const auto &next = answer.lighting.sequence;
        const bool continuous = next && request.sequence ? next->sameTiming(*request.sequence)
                                                         : !next && !request.sequence;
        answer.origin = continuous ? request.origin : request.now;
        // Keep the first write consistent with the resident's next tick.
        // A held lamp or static screen sample can sleep indefinitely.
        const auto *previous = lighting.acquired() ? request.previous.get() : nullptr;
        const auto colors = [&] {
            if (!previous && std::holds_alternative<cs::Match>(request.match) && game::connected(request.match))
                return Effects(answer.lighting, answer.origin).render(request.now, request.match);
            if (!previous)
                return gameFrame(answer.lighting, request.match, request.now, answer.origin);
            if (previous->settings() == answer.lighting)
                return request.composite;
            return previous->withSettings(answer.lighting, answer.origin).render(request.now, request.match);
        };
        const bool overlay = answer.lighting.hasGameColors(request.match) || (previous && previous->flashing(request.now));
        const auto pattern = request.deviceEffects
            ? zone::effect(answer.lighting, overlay, request.unlocked) : std::nullopt;
        answer.delegated = display(answer, colors(), pattern,
                                   {.refresh = true, .packed = request.deviceEffects, .redraw = request.redraw,
                                    .wake = request.wake});
        return QStringLiteral("Key colors sent");
    }
    bool display(Response &answer, const Frame &frame, const std::optional<zone::Effect> &pattern, zone::Options options)
    {
        options.layout = layout;
        if (!options.refresh && !pattern && lighting.unchanged(frame))
            return false;
        auto hid = std::make_shared<Hid>(endpoint, Hid::Model::ProXTkl, selected);
        // Firmware effect slots are checked on the current connection.
        // Only LIGHTSPEED uses the optional packed per-key encoding.
        if (hid->address() == 0xff)
            options.packed = false;
        else if (options.refresh)
            options.resumeRadio = radio && identified && verified && !selected.isEmpty();
        try {
            return lighting.display(exchange(*hid, &answer.interruptedLighting), frame, pattern, options);
        } catch (const QString &) {
            if (hid->timedOut()) {
                using Pending = zone::Session::Pending;
                switch (lighting.pendingCommand()) {
                case Pending::None: answer.lightingIssue = "readTimeout"; break;
                case Pending::Claim: answer.lightingIssue = "claimTimeout"; break;
                case Pending::Release: answer.lightingIssue = "releaseUnconfirmed"; break;
                case Pending::Colors:
                case Pending::Delta: answer.lightingIssue = "frameTimeout"; break;
                }
            }
            if (hid->timedOut() && hid->attached() && suspendKeyboard(zone::Session::Loss::SilentRead)) {
                answer.waitingForKeyboard = true;
                answer.quietRadio = std::move(hid);
            } else {
                // No edit or timer can replay an unacknowledged command.
                answer.pauseLighting = lighting.unconfirmed() || !hid->timedOut();
            }
            throw;
        }
    }
};
} // namespace

class Output::Impl final : public QObject
{
public:
    struct Live {
        QString inputDirectory;
        Effects effects;
        AnimationPreview preview;
        qint64 due = 0;
        bool switching = false, delegated = false;
        std::shared_ptr<KeyLights> listener;
    };
    const bool deviceEffects = qgetenv("CROSSPOINT_DEVICE_EFFECTS") == "1";
    QMap<QString, Live> boards;
    bool canPreview(const QString &id, const Live &board) const
    {
        const auto &lights = board.effects.settings();
        return unlocked && !board.switching && !dirty.contains(id) && keyboards.contains(id) &&
            enabled.contains(id) && !status.value(id + "/busy").toBool() &&
            lights.brightness && !lights.saving && lights.pattern != "off" && sharing != id &&
            !lights.hasGameColors(feed.match());
    }
    bool syncPreview(const QString &id, Live &board)
    {
        const bool playing = board.preview.playing();
        if (!board.preview.allow(canPreview(id, board)))
            return false;
        if (playing && !board.switching && !dirty.contains(id))
            enqueue(id);
        return true;
    }
    QMap<QString, std::shared_ptr<audio::Playback>> headphones;
    std::unique_ptr<audio::VoiceRoute> voice;
    // Only the editor needs the per-stage lamps. Keep these away from the
    // resident notification, diagnostics and public device reports.
    QVariantMap audioActivity;
    void clearListening(const QString &id)
    {
        audioActivity.remove(id + "/listeningStages");
        audioActivity.remove(id + "/listeningMode");
    }
    void stopVoice(const QString &id)
    {
        voice.reset();
        status.remove("voiceOwner");
        status.remove(id + "/voiceError");
        status.remove(id + "/voiceInUse");
        audioActivity.remove(id + "/voiceStages");
        status[id + "/voiceStatus"] = "Voice input stopped";
    }
    void voiceInput(const QString &id, bool enable)
    {
        if (id.size() != 24 || QByteArray::fromHex(id.toLatin1()).toHex() != id.toLatin1())
            return;
        if (!enable) {
            if (status.value("voiceOwner") != id)
                return;
            stopVoice(id);
        } else {
            if (!unlocked || voice)
                return;
            status["voiceOwner"] = id;
            status.remove(id + "/voiceError");
            status[id + "/voiceStatus"] = "Starting voice input…";
            voice = std::make_unique<audio::VoiceRoute>(id,
                QCoreApplication::applicationDirPath() + "/" CROSSPOINT_VOICE, [this, id](const QVariantMap &report) {
                    if (status.value("voiceOwner") != id)
                        return;
                    if (report.contains("voiceStages")) audioActivity[id + "/voiceStages"] = report.value("voiceStages");
                    else audioActivity.remove(id + "/voiceStages");
                    if (report.value("activityOnly").toBool()) {
                        changed();
                        return;
                    }
                    status[id + "/voiceError"] = report.value("error").toBool();
                    status[id + "/voiceInUse"] = report.value("inUse").toBool();
                    status[id + "/voiceStatus"] = report.value("status").toString();
                    if (!report.value("enabled").toBool()) {
                        status.remove("voiceOwner");
                        voice.reset();
                    }
                    changed();
                });
            voice->apply(settings);
        }
        changed();
    }
    void playback(const QString &id, bool enable)
    {
        if (enable == headphones.contains(id) || id.size() != 24 || id.contains('/'))
            return;
        if (!enable) {
            headphones.remove(id);
            clearListening(id);
            for (const auto key : {"/enabled", "/error", "/serial", "/bypass", "/busy", "/audio",
                                   "/surroundActive", "/equalizerName"})
                status.remove(id + key);
            status[id + "/status"] = "7.1 output stopped";
        } else {
            status[id + "/busy"] = true;
            status[id + "/error"] = false;
            status[id + "/audio"] = true;
            auto route = std::make_shared<audio::Playback>(id, [this, id](const QVariantMap &values) {
                clearListening(id);
                for (const auto key : {"listeningStages", "listeningMode"})
                    if (values.contains(key)) audioActivity[id + "/" + key] = values.value(key);
                if (values.value("activityOnly").toBool()) {
                    changed();
                    return;
                }
                status[id + "/busy"] = false;
                status.remove(id + "/surroundActive");
                status.remove(id + "/equalizerName");
                for (auto it = values.cbegin(); it != values.cend(); ++it)
                    if (it.key() != "listeningStages" && it.key() != "listeningMode")
                        status[id + "/" + it.key()] = it.value();
                if (!values.value("enabled").toBool()) {
                    status.remove(id + "/audio");
                    QTimer::singleShot(0, this, [this, id] {
                        if (!status.value(id + "/audio").toBool())
                            headphones.remove(id);
                    });
                }
                changed();
            });
            headphones.insert(id, route);
            route->apply(settings, false);
        }
        changed();
    }
    struct Mouse {
        bool software = false;
        Stages stages;
        std::shared_ptr<MouseButtons> buttons;
    };
    QMap<QString, Mouse> mice;
    QSet<QString> lostMice, wakingMice;
    // Only the session choice and last physical bitmap follow the same
    // unit. Never transfer a listener, held action, trial or restore data.
    struct MouseSession {
        bool software = false;
        int interruptedButtons = 0;
    };
    QMap<QString, MouseSession> mouseSessions;
    QMap<QString, std::shared_ptr<RadioWait>> quietRadios;
    QMap<QString, int> trials;
    QElapsedTimer clock;
    QTimer tick;
    QJsonObject link;
    game::Feed feed{[this] {
        const bool notify = updateGameStatus();
        repaintGame();
        if (notify)
            changed();
    }};

    QSet<QString> visualizers, viewers;
    Spectrum spectrum;
    Monitor monitor{[this](const QByteArray &chunk) {
        if (chunk.isEmpty()) {
            clearSpectrum();
            return;
        }
        const auto bands = spectrum.append(chunk);
        if (!bands)
            return;
        for (const auto &id : std::as_const(viewers))
            if (boards[id].effects.audio(*bands))
                enqueue(id);
        schedule();
    }, [this](const QString &message) {
        if (status.value("monitor") == message)
            return;
        status["monitor"] = message;
        changed();
    }};

    void clearSpectrum()
    {
        spectrum = {};
        for (const auto &id : std::as_const(viewers))
            if (boards[id].effects.clearAudio())
                enqueue(id);
        if (monitor.enabled() && !motion.isEmpty())
            schedule();
    }

    // A portal session belongs to one live keyboard. Never transfer a
    // monitor grant to another device or the next foreground profile.
    QString sharing;
    ScreenCast capture{[this](const QByteArray &frame) {
        auto board = boards.find(sharing);
        if (board == boards.end())
            return;
        if (frame.isEmpty() ? board->effects.clearScreen() : board->effects.screen(frame)) {
            enqueue(sharing);
            schedule();
        }
    }, [this](const QString &message) {
        if (sharing.isEmpty())
            return;
        status[sharing + "/screenStatus"] = message;
        if (!capture.active()) {
            const auto id = std::exchange(sharing, {});
            status.remove("screenOwner");
            if (auto board = boards.find(id); board != boards.end())
                syncPreview(id, *board);
        }
        changed();
    }};

    QString screenUnavailable(const QString &id) const
    {
        const auto board = boards.constFind(id);
        if (board == boards.cend() || !keyboards.contains(id) || !enabled.contains(id))
            return "Apply lighting before sharing";
        if (!unlocked)
            return "Unlock Plasma and share again";
        const auto &lights = board->effects.settings();
        if (board->switching || lights.hasGameColors(feed.match()) || !lights.followsScreen())
            return "Sharing stopped · No visible screen lighting";
        return {};
    }

    void stopSampler()
    {
        if (sharing.isEmpty())
            return;
        const auto id = std::exchange(sharing, {});
        capture.stop();
        status.remove("screenOwner");
        status.remove(id + "/screenStatus");
        auto board = boards.find(id);
        if (board != boards.end())
            syncPreview(id, *board);
        if (board != boards.end() && board->effects.clearScreen())
            enqueue(id);
        changed();
    }

    void startSampler(const QString &id)
    {
        if (!sharing.isEmpty())
            return;
        if (const auto reason = screenUnavailable(id); !reason.isEmpty()) {
            status[id + "/screenStatus"] = reason;
            changed();
            return;
        }
        sharing = id;
        status["screenOwner"] = id;
        if (auto board = boards.find(id); board != boards.end() && syncPreview(id, *board)) {
            changed();
            schedule();
        }
        capture.start();
    }

    void syncMedia()
    {
        if (!sharing.isEmpty() && !screenUnavailable(sharing).isEmpty())
            stopSampler();
        QSet<QString> next;
        for (const auto &id : std::as_const(visualizers)) {
            auto board = boards.find(id);
            if (board == boards.end() || !board->effects.settings().visual) {
                status.remove(id + "/audioStatus");
                continue;
            }
            QString reason;
            if (!unlocked)
                reason = "Audio paused · Waiting for unlocked Plasma";
            else if (board->switching)
                reason = "Switching profile";
            else if (board->preview.playing())
                reason = "Audio paused · Previewing animation";
            else if (board->effects.settings().hasGameColors(feed.match()))
                reason = "Game lighting active";
            else if (!board->effects.settings().followsAudio())
                reason = "Audio paused · No visible bars";
            else
                next.insert(id);
            status[id + "/audioStatus"] = reason;
        }
        if (viewers == next)
            return;
        for (const auto &id : std::as_const(viewers)) {
            if (!next.contains(id) && boards.contains(id) && boards[id].effects.clearAudio())
                enqueue(id);
        }
        viewers = std::move(next);
        if (viewers.isEmpty())
            status.remove("monitor");
        monitor.setEnabled(!viewers.isEmpty());
    }

    bool updateGameStatus()
    {
        // The feed can receive a valid update for just one keyboard layout.
        // Only that board gives up its sampler or audio visualizer.
        bool notify = false;
        for (auto it = boards.begin(); it != boards.end(); ++it) {
            notify |= syncPreview(it.key(), *it);
            const auto key = it.key() + "/gameLighting";
            const bool active = it->effects.settings().hasGameColors(feed.match());
            if (active != status.value(key).toBool()) {
                status[key] = active;
                notify = true;
            }
        }
        if (feed.source().isEmpty()) {
            notify |= status.contains("gameSource");
            status.remove("gameSource");
            status.remove("gameReceiving");
            status.remove("gameStatus");
            return notify;
        }
        const auto message = feed.status();
        const bool receiving = game::connected(feed.match());
        notify |= feed.source() != status.value("gameSource").toString() ||
                  message != status.value("gameStatus").toString() || receiving != status.value("gameReceiving").toBool();
        status["gameReceiving"] = receiving;
        status["gameSource"] = feed.source();
        status["gameStatus"] = message;
        return notify;
    }

    void syncGame()
    {
        const bool playing = game::connected(feed.match());
        int reloadLimit = 0;
        for (const auto &board : std::as_const(boards)) {
            const auto &lights = board.effects.settings();
            if (lights.game.reloadOnly && lights.game.flashAmmo && lights.brightness &&
                !lights.saving && lights.pattern != "off")
                reloadLimit = std::max(reloadLimit, lights.game.ammoLimit);
        }
        feed.select(link, !boards.isEmpty(), unlocked, reloadLimit);
        updateGameStatus();
        // Selection resets the match without a notification. Queue a
        // replacement even for a static or device-driven background.
        if (playing && !game::connected(feed.match()))
            for (auto it = boards.cbegin(); it != boards.cend(); ++it)
                enqueue(it.key());
        syncMedia();
    }
    void repaintGame()
    {
        const bool wasPlaying = !viewers.isEmpty();
        syncMedia();
        if (wasPlaying != !viewers.isEmpty())
            changed();
        for (auto it = boards.cbegin(); it != boards.cend(); ++it)
            enqueue(it.key());
        schedule();
    }
    // One pending frame per keyboard, in arrival order. A slow receiver
    // must not jump ahead of another board after every tick.
    QStringList motion;
    void enqueue(const QString &id)
    {
        if (!motion.contains(id))
            motion.append(id);
    }

    Impl(QString dir, std::function<void()> callback)
        : directory(std::move(dir)), changed(std::move(callback))
    {
        modeTimer.setSingleShot(true);
        connect(&modeTimer, &QTimer::timeout, this, &Impl::schedule);
        if (deviceEffects)
            status["deviceEffects"] = true;
        pool.setMaxThreadCount(1);
        if (wheelTrial) {
            routes.shiftChanged = [this](const QString &id) {
                const auto mouse = mice.constFind(id);
                if (mouse != mice.cend() && mouse->buttons)
                    mouse->buttons->resetMotion();
            };
            routes.wheelChanged = [this] {
                for (auto it = mice.cbegin(); it != mice.cend(); ++it)
                    if (it->software && routes.wantsWheel(it.key()) != bool(it->buttons && it->buttons->tracking()))
                        dirty.insert(it.key());
                schedule();
            };
        }
        clock.start();
        tick.setSingleShot(true);
        tick.setTimerType(Qt::PreciseTimer);
        reconnect.setSingleShot(true);
        routes.rowReconnect = [this] { reconnect.start(350); };
        rowRefresh.setSingleShot(true);
        connect(&rowRefresh, &QTimer::timeout, this, [this] { functionRow(); });
        routes.invalidateFn = [this](const QString &id) {
            // A receiver notice is not proof of removal. Discard the
            // preview, but let a pending change verify its own readback.
            if (id == rowEditor && !rowJob && row) {
                cancelRow();
                functionRow();
            }
        };
        // Run after the failing input callback has returned. A failed
        // virtual keyboard must not leave the native mouse buttons muted.
        routes.restoreButtons = [this](const QString &id) {
            if (enabled.contains(id) && mice.contains(id) && mice[id].software)
                useMouseButtons(id, false, true);
        };
        // A receiver can announce /dev/hidraw before input nodes are ready.
        connect(&reconnect, &QTimer::timeout, this, [this] {
            for (auto it = keyboards.cbegin(); it != keyboards.cend(); ++it) {
                if (!enabled.contains(it.key()) && !pausedKeyboards.contains(it.key())) {
                    enabled.insert(it.key());
                    dirty.insert(it.key());
                }
            }
            for (const auto &id : std::as_const(modeAbsent))
                modePaused.remove(id);
            // A sibling interface or duplicate serial may have appeared
            // while the previous control node still exists.
            recheck = enabled;
            for (auto it = mouseSessions.cbegin(); it != mouseSessions.cend(); ++it) {
                if (!enabled.contains(it.key()) && !lostMice.contains(it.key()))
                    resumeMouse(it.key());
            }
            routes.reconnected();
            refresh();
        });
        connect(&tick, &QTimer::timeout, this, &Impl::schedule);
    }
    ~Impl() override
    {
        voice.reset();
        sharing.clear();
        capture.stop();
        viewers.clear();
        motion.clear();
        monitor.setEnabled(false);
        mice.clear();
        boards.clear();
        if (modeCancel)
            *modeCancel = true;
        cancelRow();
        cancelDeviceInfo();
        routes.shutdown();
        for (auto &lease : leases) {
            try {
                lease.restore(mouse::Restore::Shutdown);
            } catch (const QString &error) {
                qWarning("Crosspoint: %s", qPrintable(error));
            }
        }
    }
    QString directory, active = "Desktop";
    ProfileSnapshot settings{directory, active, {}};
    QVariantMap scriptApprovals;
    std::function<void()> changed;
    QVariantMap status;
    QMap<QString, bool> keyboards;
    QJsonObject power;
    bool unlocked = false;
    const bool wheelTrial = qEnvironmentVariableIntValue("CROSSPOINT_WHEEL_TEST") == 1;
    QTimer reconnect;
    QSet<QString> retryOnce, wakingKeyboards, pausedKeyboards;
    QHash<QString, qint64> frameRestartAfter;
    QHash<QString, quint64> delayedRetries;
    quint64 retryGeneration = 0;
    QSet<QString> enabled;
    QSet<QString> dirty, recheck;
    QThreadPool pool;
    ActionRoutes routes{pool, directory, active, settings, unlocked, status, changed};
    std::unique_ptr<QFileSystemWatcher> watcher;
    bool running = false;
    bool updating = false;
    bool pendingDispatch = false;
    // The worker owns these until all queued I/O has stopped.
    QMap<QString, Lease> leases;

    QString apply(const QString &id, const QString &profile, const ProfileSnapshot &inputs,
                  Lease::Request request, Lease::Response &answer)
    {
        auto &device = leases[id];
        if (profile.isEmpty()) {
            const bool missing = request.mouseLost && controlDevice("/sys/bus/hid/devices", id, device.endpoint).isEmpty();
            if (!missing)
                device.restore();
            if (!missing || !device.suspendMouse())
                leases.remove(id);
            if (request.mouseLost)
                return QStringLiteral("Mouse connection interrupted.");
            return "Live output stopped";
        }
        if (device.suspended || request.recheck || request.redraw || device.endpoint.isEmpty() || !QFileInfo::exists(device.endpoint) || (request.keyboard &&
                (device.inputDirectory.isEmpty() || !QFileInfo::exists(device.inputDirectory)))) {
            // Follow a verified device for continuous output. One-shot
            // commands below are still pinned to the reviewed endpoint.
            const auto unit = controlDevice("/sys/bus/hid/devices", id);
            if (request.keyboard && keyboardLayoutPending(unit)) {
                answer.waitingForKeyboard = true;
                throw QStringLiteral("Waiting for the keyboard layout.");
            }
            const auto info = hardware::traits(unit);
            if (unit.isEmpty() || (request.keyboard && (info.kind != hardware::Kind::Keyboard || !info.services.lighting))) {
                answer.waitingForKeyboard = request.keyboard;
                answer.waitingForMouse = !request.keyboard;
                throw request.keyboard ? QStringLiteral("Waiting for the saved keyboard. Wake or reconnect it.")
                                       : QStringLiteral("Waiting for the mouse. Wake or reconnect it.");
            }
            if (!request.keyboard && !info.mouseOutput(false))
                throw QStringLiteral("This device does not support DPI control.");
            const auto endpoint = unit.value("endpoint").toString();
            const auto selected = unit.value("route", id).toString();
            if (!device.endpoint.isEmpty() && (endpoint != device.endpoint || selected != device.selected)) {
                if (device.wheel)
                    device.wheel->active = false;
                device = Lease{};
                answer.replaced = true;
                request.stages = {};
                request.trial = 0;
                request.wheelCheck.reset();
                request.previous.reset();
                request.match = {};
                request.redraw = true;
            } else if (device.suspended) {
                device.suspended = false;
                if (device.mouse) {
                    if (request.mouseUpdate != mouse::Update::Wake)
                        request.mouseUpdate = device.silent ? mouse::Update::AfterSilence : mouse::Update::Wake;
                } else {
                    request.redraw = true;
                    request.previous.reset();
                }
            }
            device.selected = selected;
            device.endpoint = endpoint;
            device.hardwareInfo = info;
            device.radio = info.radio();
            device.verified = unit.value("verified").toBool();
            device.layout = keyLayout(unit.value("keyboardLayout").toInt());
            device.inputDirectory = unit.value("inputDirectory").toString();
            device.mouse = !request.keyboard;
            device.identified = unit.value("identified").toBool();
        }
        // Changing from sensitivity alone to software control can reuse a
        // lease. Recheck the additional operations before opening a listener.
        if (device.mouse && !device.hardwareInfo.mouseOutput(request.software))
            throw QStringLiteral("This device does not support software control.");
        const auto *index = &inputs.index();
        const auto layers = inputs.layers(id);
        if (!layers)
            throw QStringLiteral("Cannot read the active profile.");
        if (device.mouse && request.software) {
            auto bindings = activeAssignments(directory, *index, profile, id, layers->base, layers->active, true);
            if (!bindings)
                throw QStringLiteral("Missing mouse macro. Repair or reset the assignment before using software control.");
            // Validate and resolve every action on the worker before suppressing
            // native clicks. The resident can use the same immutable map.
            if (!request.wheelTrial)
                for (const auto &input : mousebuttons::rotationInputs) {
                    bindings->remove(input.field);
                    bindings->remove(QStringLiteral("layer:") + input.field);
                }
            auto compiled = actions::compile(*bindings, true);
            if (!compiled)
                throw QStringLiteral("Invalid mouse action. Check the selected profile.");
            if (device.identified)
                answer.program = scripts::program(directory, *index, profile, id, compiled->scriptControls(true), true);
            answer.mouseActions = std::move(*compiled);
            answer.table = *bindings;
        }
        answer.inputDirectory = device.inputDirectory;
        const auto games = index->value("games").toObject();
        // No catalog reads for idle devices, unrelated games or a disabled layer.
        QVariantMap commands, categories;
        if (request.keyboard && games.contains(profile)) {
            const auto app = games.value(gameOwner(*index, profile)).toString();
            const auto revision = layers->active.value(id + "/commandLighting").toBool()
                ? commandRevision(*index, app) : QString{};
            const auto book = readCommands(directory, revision);
            commands = commandDefaults(app, book);
            categories = commandCategories(app, book);
        }
        return profile + " · " + device.apply({layers->base, layers->active, id + "/", commands, categories}, request, answer);
    }

    void useMouseButtons(const QString &id, bool allow, bool outputFailed = false)
    {
        auto &mouse = mice[id];
        mouse.software = allow;
        if (auto session = mouseSessions.find(id); session != mouseSessions.end()) {
            session->software = allow;
            if (!allow)
                session->interruptedButtons = 0;
        }
        if (!allow) {
            routes.stopMouse(id, outputFailed);
            mouse.buttons.reset();
            mouse.stages = {};
        } else {
            status.remove(id + "/actionError");
        }
        trials.remove(id);
        dirty.insert(id);
        status[id + "/busy"] = true;
        changed();
        schedule();
    }

    void interruptMouse(const QString &id)
    {
        status.remove(id + "/supportedRates");
        status.remove(id + "/appliedRate");
        auto mouse = mice.find(id);
        if (mouse == mice.end())
            return;
        // A second interruption can occur while waiting for a new
        // listener. Only a reader that received reports owns a bitmap.
        const auto session = mouseSessions.find(id);
        if (session != mouseSessions.end() && mouse->buttons)
            session->interruptedButtons = mouse->stages.report.down;
        mice.erase(mouse);
        if (session != mouseSessions.end() && session->software)
            routes.interruptMouse(id);
        else
            routes.stopMouse(id);
    }

    void endMouseSession(const QString &id)
    {
        // Stop can arrive while there is no physical reader left.
        if (mouseSessions.remove(id) && !mice.contains(id))
            routes.stopMouse(id);
    }

    void updateMouse(const QString &id, const Lease::Response &answer)
    {
        if (answer.replaced) {
            interruptMouse(id);
            trials.remove(id);
        }
        auto &mouse = mice[id];
        auto &session = mouseSessions[id];
        session.software = mouse.software = answer.appliedRate != 0;
        // Keep reports received while the worker was applying the profile.
        // A speed change during that time already queued a new request.
        mouse.stages.configure(answer.table);

        if (answer.buttons && !mouse.buttons) {
            // Reports are complete snapshots. Suppress only old presses,
            // even if the first snapshot also contains a new button.
            mouse.stages.update(std::exchange(session.interruptedButtons, 0), false);
            mouse.buttons = std::make_shared<MouseButtons>(
                answer.listener, answer.buttons, answer.modeFeature,
                [this, id](int mask) {
                    auto &mouse = mice[id];
                    if (!mouse.software)
                        return;
                    const auto previous = mouse.stages.selected;
                    const auto held = mouse.stages.held();
                    const auto shifts = mouse.stages.report.shifts;
                    const auto changedSpeed = mouse.stages.update(mask, unlocked && !mouse.stages.levels.isEmpty(),
                                                                  routes.otherSelector(id));
                    if (shifts != mouse.stages.report.shifts && mouse.buttons)
                        mouse.buttons->resetMotion();
                    routes.update(id, mask, &mouse.stages.report);
                    if (changedSpeed) {
                        dirty.insert(id);
                        schedule();
                    } else if (previous != mouse.stages.selected || held != mouse.stages.held()) {
                        status[id + "/stage"] = mouse.stages.selected;
                        status[id + "/held"] = mouse.stages.held();
                        changed();
                    }
                },
                [this, id](int detents) {
                    const auto mouse = mice.constFind(id);
                    if (mouse != mice.cend() && mouse->software && !mouse->stages.levels.isEmpty())
                        routes.turn(id, detents, mouse->stages.report.shifts != 0);
                },
                [this, id] {
                    if (!enabled.contains(id)) return;
                    recheck.insert(id);
                    dirty.insert(id);
                    schedule();
                },
                [this, id] {
                    lostMice.insert(id);
                    enabled.remove(id);
                    clearDevice(id);
                    dirty.insert(id);
                    schedule();
                });
        }
        if (!answer.buttons) {
            session.interruptedButtons = 0;
            // DPI refreshes must leave a virtual input failure visible
            // until software control is explicitly requested again.
            routes.stopMouse(id, true);
            mouse.buttons.reset();
            mouse.stages.cancel();
            mouse.stages.report = {};
            mouse.stages.selected = mouse.stages.normal;
        } else if (!mouse.stages.levels.contains(trials.value(id)) && mouse.stages.speed() != answer.appliedDpi) {
            // A press can start or end a hold without changing the speed
            // until the new table arrives.
            dirty.insert(id);
        }
        status[id + "/appliedDpi"] = answer.appliedDpi;
        if (answer.appliedRate) {
            status[id + "/appliedRate"] = answer.appliedRate;
            status[id + "/supportedRates"] = answer.supportedRates;
        } else {
            status.remove(id + "/appliedRate");
            status.remove(id + "/supportedRates");
        }
        status[id + "/software"] = mouse.software;
        if (wheelTrial && mouse.buttons && !routes.sameScrollActions(id, answer.mouseActions))
            mouse.buttons->resetMotion();
        if (answer.buttons && mouse.software)
            routes.mouse(id, answer.mouseActions, answer.program, mouse.stages.report.shifts != 0);
        if (wheelTrial && mouse.buttons && mouse.software) {
            const bool wanted = routes.wantsWheel(id);
            mouse.buttons->wheel(wanted ? answer.wheel : nullptr, answer.wheelConfirmed);
            if (wanted != bool(answer.wheel) || mouse.buttons->awaitingCheck())
                dirty.insert(id);
        }
        status[id + "/stage"] = mouse.stages.selected;
        status[id + "/held"] = mouse.stages.held();
    }

    void animate(const QString &id)
    {
        enqueue(id);
        schedule();
    }

    void listen(const QString &id, QString problem = {})
    {
        auto &board = boards[id];
        const auto &mode = board.effects.settings().mode;
        if (board.switching || !unlocked || !keyboards.value(id) || mode == "off" || !problem.isEmpty()) {
            board.listener.reset();
            board.effects.clearTyping();
        } else if (!board.listener || board.listener->echo() != (mode == "echo")) {
            board.listener.reset();
            try {
                board.listener = std::make_shared<KeyLights>(
                    board.inputDirectory, mode == "echo",
                    [this, id](int code, int value) {
                        if (boards[id].effects.keyEvent(code, value, clock.elapsed()))
                            animate(id);
                    },
                    [this, id] {
                        boards[id].effects.clearTyping();
                        animate(id);
                    },
                    [this, id] {
                        listen(id, "Keyboard input disconnected");
                        animate(id);
                        changed();
                    });
            } catch (const QString &why) {
                problem = why;
            }
        }
        status[id + "/listening"] = bool(board.listener);
        status[id + "/mode"] = mode;
        status[id + "/status"] = active + " · " +
                                 (!problem.isEmpty() ? problem
                                  : board.listener   ? (mode == "echo" ? "Echo live" : "Ripple live")
                                  : board.delegated  ? "Keyboard effect active"
                                  : mode == "off" && board.effects.settings().pattern == "keyboardRipple"
                                      ? "Ripple paused · Background only"
                                  : mode == "off"    ? "Key colors sent"
                                  : keyboards.value(id) && !unlocked ? "Typing paused · Waiting for unlocked Plasma"
                                                     : "Key colors sent · Typing preview only");
    }

    // Fn and Game Mode use independent HID features. Each task owns one
    // nonblocking queue, opened before GET and retired with its attachment.
    using Notice = std::unique_ptr<QSocketNotifier>;
    template<typename Drain>
    void listen(Notice &owner, const KeyboardListener &listener, const QString &key, Drain drain)
    {
        if (!listener.channel || !drain(listener))
            return;
        status[key] = true;
        owner = std::make_unique<QSocketNotifier>(listener.channel->descriptor(), QSocketNotifier::Read, this);
        connect(owner.get(), &QSocketNotifier::activated, owner.get(), [this, &owner, listener, drain] {
            const auto before = status;
            if (!drain(listener)) {
                owner->setEnabled(false);
                owner.release()->deleteLater();
            }
            if (status != before)
                changed();
        });
    }

    // Only one editor can review a host setting. Neither opening the
    // task nor taking a new reading authorizes programmable key input.
    struct RowReading {
        QString endpoint, route;
        fnRow::Preview preview;
    };
    QString rowEditor;
    Notice rowEvents;
    std::optional<RowReading> row;
    std::shared_ptr<std::atomic_bool> rowJob;
    QTimer rowRefresh;
    int rowRevision = 0;
    void clearRow()
    {
        row.reset();
        for (const auto *field : {"/fnBusy", "/fnRevision", "/fnInverted", "/fnDefault", "/fnTime", "/fnWatch", "/fnError"})
            status.remove(rowEditor + field);
    }
    void cancelRow()
    {
        rowRefresh.stop();
        if (rowJob)
            *std::exchange(rowJob, {}) = true;
        rowEvents.reset();
        clearRow();
    }
    // A single editor owns the device sheet. Sample once per opening or
    // manual refresh, serialized with live commands. No polling or grants.
    QString inspected, inspectedEndpoint;
    hidpp::Directory slotDirectory;
    QByteArray reviewedSlot;
    std::optional<hidpp::Brightness> observedBrightness;
    std::shared_ptr<std::atomic_bool> inspection;
    static QString effectIDs(const QList<int> &effects)
    {
        QStringList ids;
        for (int effect : effects)
            ids.append(QStringLiteral("%1").arg(effect, 4, 16, QChar('0')).toUpper());
        return ids.join(' ');
    }
    void clearDeviceDetails()
    {
        reviewedSlot.clear();
        if (inspected.isEmpty())
            return;
        const QString prefix = inspected + "/slotLight/";
        for (auto it = status.lowerBound(prefix); it != status.end() && it.key().startsWith(prefix);)
            it = status.erase(it);
        for (auto field : {"/readingSlot", "/slotNumber", "/slotError", "/slotName", "/slotRate",
                           "/slotLevels", "/slotDefault", "/slotShift", "/slotPrimary",
                           "/slotButtons", "/slotShifted", "/slotLighting", "/slotSelectable",
                           "/lightingNames", "/specialEffects", "/sleepFade", "/lightingError"})
            status.remove(inspected + field);
    }
    void cancelDeviceInfo()
    {
        clearDeviceDetails();
        slotDirectory = {};
        inspectedEndpoint.clear();
        observedBrightness.reset();
        if (inspection)
            *inspection = true;
        inspection.reset();
        if (!inspected.isEmpty()) {
            for (const auto *field : {"/readingDevice", "/deviceDpi", "/deviceRate", "/deviceControl",
                                      "/deviceMemory", "/deviceSlot", "/deviceSlots", "/deviceFirmware", "/deviceBattery", "/deviceTime", "/deviceError",
                                      "/deviceBrightness", "/settingBrightness", "/brightnessNotice", "/activatingSlot", "/slotNotice",
                                      "/deviceFn", "/deviceGame", "/deviceLocked", "/deviceZones", "/deviceWholeEffects"})
                status.remove(inspected + field);
            inspected.clear();
        }
    }

    enum class DeviceOp { Inspect, ReadSlot, ReadStoredLighting, ActivateSlot, Brightness };
    void deviceOperation(const QString &id, DeviceOp op, int value = 0)
    {
        if (id.size() != 24 || id.contains('/') || status.contains(inspected + "/settingBrightness") ||
            status.contains(inspected + "/activatingSlot"))
            return;
        const int number = op == DeviceOp::ReadSlot ? value : 0;
        const bool lighting = op == DeviceOp::ReadStoredLighting;
        const int activate = op == DeviceOp::ActivateSlot ? value : 0;
        const std::optional<int> adjust = op == DeviceOp::Brightness ? std::optional{value} : std::nullopt;
        const auto expected = op == DeviceOp::Inspect ? QString{} : inspectedEndpoint;
        const auto shown = slotDirectory;
        const auto reviewed = reviewedSlot;
        if (adjust) {
            if (inspection || id != inspected || !observedBrightness || !unlocked ||
                *adjust < 0 || *adjust > 100)
                return;
            status[id + "/settingBrightness"] = true;
            status.remove(id + "/brightnessNotice");
        } else if (number || lighting) {
            if (id != inspected || status.contains(id + "/readingDevice"))
                return;
            if (inspection)
                *inspection = true;
            clearDeviceDetails();
            if (number)
                status[id + "/readingSlot"] = number;
        } else {
            if (activate && (id != inspected || inspection || reviewed.isEmpty() || !unlocked ||
                             status.value(id + "/slotNumber").toInt() != activate ||
                             enabled.contains(id) || mouseSessions.contains(id) || status.value(id + "/busy").toBool()))
                return;
            cancelDeviceInfo();
            inspected = id;
            status[id + "/readingDevice"] = true;
            if (activate)
                status[id + "/activatingSlot"] = activate;
        }
        const auto cancelled = std::make_shared<std::atomic_bool>(false);
        inspection = cancelled;
        changed();
        pool.start([this, id, number, lighting, adjust, activate, expected,
                    prior = observedBrightness, shown, reviewed, cancelled] {
            if (*cancelled)
                return;
            QVariantMap result;
            hidpp::Directory snapshot;
            QByteArray selectable;
            std::optional<hidpp::Brightness> measured;
            QString endpoint;
            bool detached = false;
            try {
                const auto unit = controlDevice("/sys/bus/hid/devices", id, expected);
                endpoint = unit.value("endpoint").toString();
                if ((number || lighting || adjust || activate) && (expected.isEmpty() || endpoint.isEmpty())) {
                    detached = true;
                    throw QStringLiteral("Device connection changed. Refresh before trying again.");
                }
                if (endpoint.isEmpty())
                    throw QStringLiteral("Cannot identify this device. Reconnect and refresh.");
                if (*cancelled)
                    return;
                Hid hid(endpoint, {}, unit.value("identified").toBool() ? unit.value("route", id).toString() : QString{});
                // A queued reply can outlive its attachment. Do not wait
                // for the debounced inventory to invalidate that result.
                const auto attached = [&] { return !*cancelled && hid.attached(); };
                const auto check = qScopeGuard([&] { detached = !attached(); });
                const auto model = hid.model();
                const bool pointer = model == hidpp::Model::G502X;
                const hidpp::Request request = [&](int index, int function, const QByteArray &data) {
                    if (*cancelled)
                        throw QStringLiteral("Cancelled");
                    return hid.request(index, function, data);
                };
                if (adjust) {
                    if (pointer)
                        throw QStringLiteral("Reconnect the keyboard and refresh.");
                    measured = hidpp::setKeyboardBrightness(request, *prior, *adjust, attached);
                    result[id + "/brightnessNotice"] = measured->value == *adjust
                        ? QStringLiteral("Keyboard brightness verified at %1%.").arg(measured->value)
                        : QStringLiteral("Requested %1%. The keyboard reports %2%.").arg(*adjust).arg(measured->value);
                } else if (lighting) {
                    if (pointer)
                        throw QStringLiteral("Reconnect the keyboard and refresh.");
                    const auto stored = hidpp::storedLighting(request, hid.paired(), shown);
                    result[id + "/lightingNames"] = stored.customNames;
                    if (!stored.specialEffects.isEmpty())
                        result[id + "/specialEffects"] = effectIDs(stored.specialEffects);
                    if (stored.sleepFade)
                        result[id + "/sleepFade"] = *stored.sleepFade;
                } else if (number) {
                    if (model != shown.model)
                        throw QStringLiteral("Select the device again.");
                    const auto slot = hidpp::inspectSlot(request, hid.paired(), shown, number);
                    if (pointer) {
                        QStringList levels;
                        for (int dpi : slot.levels)
                            levels.append(QString::number(dpi));
                        result[id + "/slotLevels"] = levels;
                        result[id + "/slotDefault"] = slot.normal;
                        result[id + "/slotShift"] = slot.shift;
                        result[id + "/slotRate"] = slot.hz;
                        result[id + "/slotPrimary"] = slot.primary;
                        selectable = slot.selectableImage();
                        result[id + "/slotSelectable"] = !selectable.isEmpty();
                    } else {
                        result[id + "/slotLighting"] = slot.lighting;
                        for (auto it = slot.background.cbegin(); it != slot.background.cend(); ++it)
                            result[id + "/slotLight/" + it.key()] = it.value();
                    }
                    result[id + "/slotName"] = slot.name;
                    result[id + "/slotButtons"] = slot.buttons;
                    result[id + "/slotShifted"] = slot.shifted;
                } else {
                    if (activate && (!pointer || leases.contains(id)))
                        throw QStringLiteral("Select “Use hardware” and refresh before switching mouse slots.");
                    const auto reading = activate
                        ? hidpp::activateSlot(request, hid.paired(), shown, activate, reviewed, attached)
                        : hidpp::inspect(request, model, hid.paired(), !unit.contains("charge"));
                    if (activate)
                        result[id + "/slotNotice"] = QStringLiteral("Slot %1 is now active on the mouse.").arg(activate);
                    snapshot = reading.directory;
                    measured = reading.brightness;
                    if (pointer)
                        result[id + "/deviceDpi"] = reading.dpi;
                    if (reading.inverted)
                        result[id + "/deviceFn"] = *reading.inverted;
                    if (reading.gameMode) {
                        result[id + "/deviceGame"] = *reading.gameMode;
                        result[id + "/deviceLocked"] = reading.locked;
                    }
                    if (!reading.zones.isEmpty()) {
                        // One line of wire IDs per zone, in slot order. Keep
                        // nested data out of the Qt D-Bus variant map.
                        QStringList zones;
                        for (const auto &zone : reading.zones)
                            zones.append(effectIDs(zone.effects));
                        result[id + "/deviceZones"] = zones;
                    }
                    if (reading.wholeEffects)
                        result[id + "/deviceWholeEffects"] = effectIDs(*reading.wholeEffects);
                    result[id + "/deviceRate"] = reading.hz;
                    result[id + "/deviceControl"] = reading.mode;
                    result[id + "/deviceMemory"] = reading.capacity;
                    result[id + "/deviceSlot"] = reading.activeSlot;
                    if (reading.capacity) {
                        // Qt D-Bus decodes a nested string list directly. A
                        // QVariantList here arrives as an opaque QDBusArgument.
                        QStringList states;
                        for (const auto &entry : reading.directory.entries)
                            states.append(entry.enabled ? "enabled" : "disabled");
                        result[id + "/deviceSlots"] = states;
                    }
                    result[id + "/deviceFirmware"] = reading.firmware;
                    if (!reading.battery.isEmpty())
                        result[id + "/deviceBattery"] = reading.battery;
                    result[id + "/deviceTime"] = QTime::currentTime().toString("HH:mm:ss");
                }
            } catch (const QString &message) {
                result[id + (adjust ? "/brightnessNotice" : number ? "/slotError" :
                             lighting ? "/lightingError" : "/deviceError")] = message;
            }
            QMetaObject::invokeMethod(this, [this, id, number, lighting, adjust, endpoint, measured, cancelled, detached, result, snapshot, selectable] {
                if (*cancelled)
                    return;
                if (detached) {
                    cancelDeviceInfo();
                    inspected = id;
                    status[id + "/deviceError"] = QStringLiteral("Device connection changed. Refresh to check again.");
                    changed();
                    return;
                }
                inspection.reset();
                if (number) {
                    reviewedSlot = selectable;
                    status.remove(id + "/readingSlot");
                    status[id + "/slotNumber"] = number;
                } else if (!lighting) {
                    if (!adjust) {
                        status.remove(id + "/activatingSlot");
                        slotDirectory = snapshot;
                        if (!result.contains(id + "/deviceError"))
                            inspectedEndpoint = endpoint;
                    }
                    observedBrightness = measured;
                    status.remove(id + "/deviceBrightness");
                    if (measured)
                        status[id + "/deviceBrightness"] = measured->value;
                    status.remove(id + (adjust ? "/settingBrightness" : "/readingDevice"));
                }
                status.insert(result);
                changed();
            });
        });
    }

    void functionRow(std::optional<int> reviewed = {})
    {
        if (rowEditor.isEmpty() || !unlocked)
            return;
        const auto id = rowEditor;
        if (rowJob) {
            // A replacement read may already have started when Apply arrives.
            if (reviewed) {
                status[id + "/fnError"] = "The reading expired. Check the new setting before applying.";
                changed();
            }
            return;
        }
        FunctionJob job{id, {}, std::make_shared<std::atomic_bool>(false)};
        if (reviewed) {
            if (!row || !(job.change = row->preview.invert(*reviewed))) {
                status[id + "/fnError"] = "The reading expired. Refresh before applying.";
                changed();
                return;
            }
            job.endpoint = row->endpoint;
            job.route = row->route;
        }
        rowRefresh.stop();
        rowEvents.reset();
        clearRow();
        rowJob = job.cancelled;
        status[id + "/fnBusy"] = true;
        if (job.change)
            routes.mute(id);
        changed();
        pool.start([this, job = std::move(job)]() mutable {
            job.run();
            QMetaObject::invokeMethod(this, [this, job = std::move(job)] {
                const auto id = job.id;
                // A canceled SET could have reached the keyboard. Recheck
                // any existing grant, but never publish a retired preview.
                if (*job.cancelled) {
                    if (job.change)
                        routes.fnChecked(id, {}, true);
                    return;
                }
                rowJob.reset();
                status.remove(id + "/fnBusy");
                if (job.sample) {
                    rowRevision = rowRevision == std::numeric_limits<int>::max() ? 1 : rowRevision + 1;
                    row = RowReading{job.endpoint, job.route, {*job.sample, rowRevision}};
                    status[id + "/fnRevision"] = rowRevision;
                    status[id + "/fnInverted"] = job.sample->inverted;
                    status[id + "/fnDefault"] = job.sample->factory;
                    status[id + "/fnTime"] = QTime::currentTime().toString("HH:mm:ss");
                    listen(rowEvents, job.listener, id + "/fnWatch", [this, id](const KeyboardListener &listener) {
                        const auto state = listener.checkRow(row->preview.state);
                        if (state == KeyboardListener::Reading::Current)
                            return true;
                        clearRow();
                        if (state == KeyboardListener::Reading::Changed && rowEvents) {
                            // Finish draining before replacing the notifier.
                            // A notification never serves as readback.
                            rowRefresh.start(0);
                        } else {
                            status[id + "/fnError"] = "Fn reading expired. Wake the keyboard and refresh.";
                        }
                        return false;
                    });
                } else {
                    status[id + "/fnError"] = job.error;
                }
                if (job.change || row)
                    routes.fnChecked(id, row ? job.sample : std::nullopt, bool(job.change));
                changed();
            });
        });
    }

    // Physical key suppression has an independent grant and error state.
    QSet<QString> modeUnits, modePaused, modeAbsent;
    GameModeQueue modeQueue;
    QMap<QString, ModeUpdate> modeApplied;
    QTimer modeTimer;
    GameModeQueue::Request modeRunning{};
    bool modeInterrupted = false;
    std::shared_ptr<std::atomic_bool> modeCancel;
    QString modeEditor;
    Notice switchEvents;

    void stopReadingSwitch()
    {
        switchEvents.reset();
        if (modeEditor.isEmpty())
            return;
        if (modeRunning.check)
            cancelMode(modeEditor, true);
        modeQueue.checks.remove(modeEditor);
        status.remove(modeEditor + "/checking");
        clearSwitch(status, modeEditor);
    }

    void readSwitch()
    {
        stopReadingSwitch();
        if (!unlocked || modeEditor.isEmpty())
            return;
        modeQueue.checks.insert(modeEditor);
        status[modeEditor + "/checking"] = true;
        schedule();
    }

    void listenSwitch(const ModeJob &job)
    {
        listen(switchEvents, job.listener, job.id + "/switchWatch", [this, id = job.id](const KeyboardListener &listener) {
            return modeQueue.drain(status, id, listener.channel->descriptor(), listener.channel->address(), listener.feature);
        });
    }

    void cancelMode(const QString &id, bool revoke = false)
    {
        if (modeRunning.id == id && modeCancel) {
            *modeCancel = true;
            // Detach the old permission even if the same keyboard is
            // granted access again before its worker finishes.
            if (revoke)
                modeCancel.reset();
        }
    }
    void interruptMode(const QString &id)
    {
        if (modeEditor == id)
            switchEvents.reset();
        modeQueue.interrupt(status, id);
        modeApplied.remove(id);
        if (modeRunning.id == id && modeCancel) {
            modeInterrupted = true;
            cancelMode(id);
        }
    }
    void expireReadings(const QString &id)
    {
        if (id == inspected)
            cancelDeviceInfo();
        if (rowEditor == id)
            cancelRow();
        interruptMode(id);
    }
    void queueMode(const QString &id, bool force)
    {
        if (force) {
            modePaused.remove(id);
            modeAbsent.remove(id);
            modeApplied.remove(id);
        }
        if (modePaused.contains(id))
            return;
        modeQueue.writes.insert(id);
        modeTimer.start(force ? 0 : 120);
    }
    void startMode(const GameModeQueue::Request &request)
    {
        const auto &[id, check] = request;
        modeRunning = request;
        modeInterrupted = false;
        modeCancel = std::make_shared<std::atomic_bool>(false);
        running = true;
        ModeJob job{id, settings, check, modeCancel};
        job.observe = check && unlocked && id == modeEditor;
        if (modeApplied.contains(id))
            job.previous = modeApplied.value(id);
        pool.start([this, job = std::move(job)]() mutable {
            job.run();
            QMetaObject::invokeMethod(this, [this, job = std::move(job)] {
                running = false;
                const auto request = std::exchange(modeRunning, {});
                const auto completion = job.transfer.completion(*job.cancelled, modeCancel == job.cancelled,
                                                                 !modeInterrupted);
                modeCancel.reset();
                const auto id = job.id;
                using Completion = gameMode::Transfer::Completion;
                if (completion == Completion::Remember && job.applied) {
                    // The next profile may have the same list. Keep the
                    // confirmed map without publishing the old profile.
                    modeApplied.insert(id, *job.applied);
                } else if (completion == Completion::Report) {
                    const auto before = status;
                    modeQueue.report(status, request, job.sample, job.error);
                    if (job.sample && job.listener.channel && unlocked && id == modeEditor)
                        listenSwitch(job);
                    if (!request.check) {
                        const bool retrying = modeAbsent.remove(id);
                        status.remove(id + "/modeError");
                        if (job.error.isEmpty()) {
                            if (job.applied)
                                modeApplied.insert(id, *job.applied);
                            status[id + "/modeProfile"] = job.inputs.name();
                        } else {
                            modeApplied.remove(id);
                            using Recovery = gameMode::Transfer::Recovery;
                            const auto recovery = job.transfer.recovery(job.detached, retrying);
                            if (job.absent || recovery != Recovery::Pause)
                                modeAbsent.insert(id);
                            status.remove(id + "/modeProfile");
                            if (recovery == Recovery::Recheck) {
                                // The hotplug event may already have been delivered.
                                // Resolve identity, grant and active profile afresh.
                                modeQueue.writes.insert(id);
                                modeTimer.start(350);
                            } else {
                                modePaused.insert(id);
                                modeQueue.writes.remove(id);
                                status[id + "/modeError"] = job.error;
                            }
                        }
                    }
                    if (before != status)
                        changed();
                }
                schedule();
            });
        });
    }
    void retryKeyboard(const QString &id, bool allowDelay)
    {
        if (!keyboards.contains(id))
            return;
        delayedRetries.remove(id);
        if (allowDelay) {
            quietRadios.remove(id);
            pausedKeyboards.remove(id);
            retryOnce.insert(id);
        }
        if (auto board = boards.find(id); board != boards.end()) {
            // Releases can go missing while a wireless keyboard sleeps.
            // A fresh unlock can arrive before the redraw. Wait for the
            // worker to verify the endpoint before taking input again.
            board->switching = true;
            board->listener.reset();
            board->effects.clearTyping();
            status[id + "/listening"] = false;
            syncMedia();
        }
        enabled.insert(id);
        dirty.insert(id);
        status[id + "/busy"] = true;
        changed();
        schedule();
    }

    void resumeMouse(const QString &id)
    {
        if (!mouseSessions.contains(id) || enabled.contains(id))
            return;
        enabled.insert(id);
        mice[id].software = mouseSessions.value(id).software;
        dirty.insert(id);
        recheck.insert(id);
    }

    void releaseWatcherIfIdle()
    {
        if (enabled.isEmpty() && mouseSessions.isEmpty() && keyboards.isEmpty() &&
            modeUnits.isEmpty() && routes.grants.isEmpty()) {
            watcher.reset();
            reconnect.stop();
        }
    }

    // Keep at most one frame pending per device. Compose at dispatch time
    // so slow replies skip intermediate frames instead of extending a fade.
    void schedule()
    {
        // Profile activation can request a redraw before the old device
        // grants have been retired. Only dispatch the final selection.
        if (updating) {
            pendingDispatch = true;
            return;
        }
        if (running)
            return;
        // A held frame sleeps until its edge. The worker samples again at
        // dispatch, so overdue animation frames never build a backlog.
        tick.stop();
        if (const auto request = modeQueue.take(modeTimer.isActive())) {
            startMode(*request);
            return;
        }
        const auto now = clock.elapsed();
        qint64 next = 0;
        for (auto it = boards.cbegin(); it != boards.cend(); ++it) {
            if (!it->due)
                continue;
            if (it->due <= now)
                enqueue(it.key());
            else if (!next || it->due < next)
                next = it->due;
        }
        if (dirty.isEmpty() && motion.isEmpty()) {
            if (next)
                tick.start(int(next - now));
            return;
        }
        running = true;
        const bool painting = dirty.isEmpty();
        const auto id = painting ? *motion.cbegin() : *dirty.cbegin();
        dirty.remove(id);
        motion.removeOne(id);
        const auto profile = enabled.contains(id) ? active : QString();
        Lease::Request request;
        request.keyboard = keyboards.contains(id);
        request.recheck = !painting && recheck.remove(id);
        if (!painting && wakingMice.remove(id) && enabled.contains(id) && mouseSessions.contains(id)) {
            // Only a targeted wake invalidates the sensor cache. A sibling
            // hotplug or a mode reply is not permission to reclaim control.
            request.mouseUpdate = mouse::Update::Wake;
            request.recheck = true;
            trials.remove(id);
            interruptMouse(id);
            mice[id].software = mouseSessions.value(id).software;
        }
        request.deviceEffects = deviceEffects;
        request.unlocked = unlocked;
        request.now = clock.elapsed();
        request.match = feed.match();
        if (request.keyboard && !painting) {
            request.redraw = retryOnce.contains(id);
            request.wake = wakingKeyboards.remove(id);
            request.power = power.value(id).toObject();
            auto board = boards.find(id);
            if (board != boards.end()) {
                // No late preparation or reply can own a reloaded board.
                board->preview.allow(false);
                request.origin = board->effects.started();
                request.sequence = board->effects.settings().sequence;
                if (!board->switching && (board->listener || id == sharing || viewers.contains(id) ||
                                          (std::holds_alternative<cs::Match>(request.match) && game::connected(request.match)) ||
                                          board->effects.flashing(request.now) || !board->effects.settings().starZones.isEmpty())) {
                    request.previous = std::make_shared<const Effects>(board->effects);
                    request.composite = board->effects.render(request.now, request.match);
                }
            }
        }
        request.trial = trials.value(id);
        request.mouseLost = lostMice.remove(id);
        if (mice.contains(id)) {
            request.software = mice[id].software;
            request.wheelTrial = wheelTrial;
            request.wheelReady = wheelTrial && routes.wantsWheel(id);
            if (request.wheelReady && mice[id].buttons)
                request.wheelCheck = mice[id].buttons->awaitingCheck();
            if (request.software)
                request.stages = mice[id].stages;
        }
        Frame frame;
        std::optional<zone::Effect> pattern;
        QString previewRun;
        if (painting) {
            auto &board = boards[id];
            previewRun = board.preview.sample(frame, request.now, board.due);
            if (previewRun.isEmpty()) {
                frame = board.effects.render(request.now, request.match);
                if (deviceEffects) {
                    const auto &lights = board.effects.settings();
                    const bool overlay = lights.hasGameColors(request.match) || board.effects.flashing(request.now);
                    pattern = zone::effect(lights, overlay, request.unlocked);
                }
                board.due = board.effects.nextFrame(request.now, request.match);
            }
        }
        pool.start([this, id, profile, frame, pattern, request, previewRun, inputs = settings] {
            QString result;
            Lease::Response answer;
            bool error = false;
            try {
                if (frame.isEmpty()) {
                    result = apply(id, profile, inputs, request, answer);
                    error = request.mouseLost && profile.isEmpty();
                } else {
                    answer.delegated = leases[id].display(answer, frame, pattern, {.packed = request.deviceEffects});
                }
            } catch (const QString &failure) {
                result = failure;
                error = true;
                auto &failed = leases[id];
                if (answer.interruptedLighting)
                    answer.waitingForKeyboard = true;
                if (failed.mouse && !QFileInfo::exists(failed.endpoint))
                    answer.waitingForMouse = true;
                try {
                    // A sleeping receiver can still expose a descriptor.
                    // Restoration belongs only to the verified attachment.
                    if (failed.suspended && failed.silent && profile.isEmpty()) {
                        // Stop cancels the wait even if the final read failed.
                        // Never replay this snapshot on a later attachment.
                        result = (failed.mouse ? QStringLiteral("Stopped without restoring mouse settings. ")
                                               : QStringLiteral("Could not confirm keyboard lighting release. ")) + failure;
                        answer.waitingForMouse = false;
                    } else if (!answer.waitingForMouse && !answer.waitingForKeyboard) {
                        const bool stoppingMouse = profile.isEmpty() && !request.mouseLost &&
                                                   failed.mouse && failed.sensor.acquired();
                        // A profile refresh builds its frame inside Lease::apply.
                        // The interrupted command determines recovery for both
                        // refreshes and animation ticks.
                        if (failed.identified && answer.lightingIssue == "frameTimeout" &&
                            failed.lighting.pendingCommand() == zone::Session::Pending::Delta) {
                            // Never resend the delta. A new session is safe
                            // only after verifying ownership and the release.
                            answer.releasedFrame = failed.releaseLighting();
                            result = QStringLiteral("Keyboard did not confirm a color update. Retry lighting.");
                        } else {
                            failed.restore();
                        }
                        if (stoppingMouse)
                            result = QStringLiteral("Live DPI stopped after a retry. Check the current settings in Device.");
                    }
                    const auto loss = answer.interruptedLighting ? zone::Session::Loss::RadioChange
                                                                 : zone::Session::Loss::Sleep;
                    const bool sleeping = (answer.waitingForMouse && failed.suspendMouse(bool(answer.quietRadio))) ||
                                          (answer.waitingForKeyboard && (answer.quietRadio || failed.suspendKeyboard(loss)));
                    if (answer.interruptedLighting && sleeping)
                        answer.pauseLighting = false;
                    if (!sleeping)
                        leases.remove(id);
                } catch (const QString &recovery) {
                    if (!failed.mouse && !answer.lightingIssue.isEmpty())
                        answer.lightingIssue = "releaseUnconfirmed";
                    if (failed.lighting.unconfirmed())
                        answer.pauseLighting = true;
                    // A confirmed takeover ends our session. Reconnecting
                    // would not restore the old profile and is unnecessary.
                    if (failed.mouse && !failed.sensor.acquired()) {
                        result = recovery;
                        leases.remove(id);
                    } else {
                        result = QStringLiteral("Could not confirm restoration. ") + recovery;
                        if (!QFileInfo::exists(failed.endpoint))
                            leases.remove(id);
                    }
                }
            }
            QMetaObject::invokeMethod(this, [this, id, result, error, answer, frame, previewRun, sampled = request.now, wasUnlocked = request.unlocked,
                                             lost = request.mouseLost,
                                             mouseRequest = !request.keyboard && !profile.isEmpty()]() mutable {
                running = false;
                const bool waiting = error && mouseSessions.contains(id) && (lost || answer.waitingForMouse);
                // A queued edit cannot carry mouse control to a replacement
                // endpoint or replay an unconfirmed lighting command. Keep
                // a queued Stop or listener loss to retire the parked lease.
                if (error && (!dirty.contains(id) || ((mouseRequest || answer.pauseLighting) && enabled.contains(id)))) {
                    // Bound repeated failures even if every new baseline
                    // succeeds and only a subsequent update fails.
                    if (answer.releasedFrame && keyboards.contains(id) && boards.contains(id) &&
                        clock.elapsed() >= frameRestartAfter.value(id)) {
                        frameRestartAfter[id] = clock.elapsed() + 30000;
                        answer.pauseLighting = false;
                        answer.waitingForKeyboard = true;
                        result = QStringLiteral("Color update interrupted · Restarting keyboard lighting");
                    }
                    // A reconnect may precede the worker's error callback.
                    // Allow one settled retry only for a running keyboard.
                    if (answer.pauseLighting && keyboards.contains(id)) {
                        pausedKeyboards.insert(id);
                        wakingKeyboards.remove(id);
                        retryOnce.remove(id);
                        delayedRetries.remove(id);
                    } else if (answer.waitingForKeyboard && boards.contains(id))
                        retryOnce.insert(id);
                    enabled.remove(id);
                    dirty.remove(id);
                    if (mouseRequest && !waiting)
                        endMouseSession(id);
                    clearDevice(id);
                    if (answer.quietRadio && (waiting || keyboards.contains(id))) {
                        retryOnce.remove(id);
                        delayedRetries.remove(id);
                        auto &watch = quietRadios[id];
                        watch = std::make_shared<RadioWait>(answer.quietRadio, watch, [this, id, waiting] {
                            if (enabled.contains(id))
                                return;
                            if (waiting) {
                                resumeMouse(id);
                                schedule();
                            } else {
                                retryKeyboard(id, false);
                            }
                        });
                    } else {
                        quietRadios.remove(id);
                    }
                    if (waiting && !answer.quietRadio) {
                        // Re-enumeration may already have completed while the
                        // old reader was shutting down. Try once after settle,
                        // then wait for hotplug or radio wake without polling.
                        if (lost || !status.value(id + "/waitingForMouse").toBool())
                            reconnect.start(650);
                    }
                    // A serial can be visible before a receiver wakes up.
                    // Try once after enumeration settles, then wait for hotplug or Retry.
                    if (retryOnce.remove(id) && keyboards.contains(id)) {
                        const auto token = ++retryGeneration;
                        delayedRetries.insert(id, token);
                        QTimer::singleShot(1800, this, [this, id, token] {
                            if (delayedRetries.value(id) == token)
                                retryKeyboard(id, false);
                        });
                    }
                } else if (!error && frame.isEmpty() && !dirty.contains(id)) {
                    quietRadios.remove(id);
                    // A wake queued during this apply still needs its full
                    // redraw and its own chance to retry.
                    retryOnce.remove(id);
                    delayedRetries.remove(id);
                }
                if ((error || frame.isEmpty()) && !dirty.contains(id)) {
                    status[id + "/busy"] = false;
                    status[id + "/enabled"] = enabled.contains(id);
                    if (waiting)
                        status[id + "/waitingForMouse"] = true;
                    else
                        status.remove(id + "/waitingForMouse");
                    status[id + "/status"] = waiting ? QStringLiteral("Waiting for the mouse · Live DPI will resume")
                        : answer.quietRadio ? QStringLiteral("Waiting for the keyboard · Lighting will resume") : result;
                    status[id + "/error"] = error && !waiting;
                    if (answer.lightingIssue.isEmpty())
                        status.remove(id + "/lightingIssue");
                    else
                        status[id + "/lightingIssue"] = answer.lightingIssue;
                    if (answer.waitingForKeyboard && !answer.pauseLighting)
                        status[id + "/waitingForKeyboard"] = true;
                    else
                        status.remove(id + "/waitingForKeyboard");
                    if (!answer.table.isEmpty() && !error)
                        updateMouse(id, answer);
                    if (!answer.lighting.rest.isEmpty() && !error) {
                        // A /dev refresh can find a cable swap before the
                        // inventory signal. Retire the old inputs and grant.
                        if (answer.replaced && boards.contains(id))
                            clearDevice(id);
                        auto &board = boards[id];
                        if (board.listener && board.inputDirectory != answer.inputDirectory) {
                            board.listener.reset();
                            board.effects.clearTyping();
                            enqueue(id);
                        }
                        board.inputDirectory = answer.inputDirectory;
                        board.switching = false;
                        board.delegated = answer.delegated;
                        // A lock transition can race the very first profile load.
                        if (answer.lighting.pattern == "keyboardRipple" && wasUnlocked != unlocked)
                            enqueue(id);
                        // Use current samples here. A newer frame or a stop
                        // may have arrived while the worker sent its snapshot.
                        if (board.effects.settings() != answer.lighting)
                            board.effects = board.effects.withSettings(answer.lighting, answer.origin);
                        listen(id);
                        board.due = board.delegated ? 0 : board.effects.nextFrame(sampled, feed.match());
                        syncGame();
                        if (answer.replaced && game::connected(feed.match()))
                            enqueue(id);
                    }
                    changed();
                }
                // Only a confirmed zone effect can suspend the clock. A game
                // event or damage flash still enqueues an immediate frame.
                if (!error && !frame.isEmpty() && !dirty.contains(id) && boards.contains(id)) {
                    auto &board = boards[id];
                    const bool firstPreview = board.preview.acknowledge(previewRun);
                    if (answer.delegated)
                        board.due = 0;
                    if (board.delegated != answer.delegated) {
                        board.delegated = answer.delegated;
                        listen(id);
                        changed();
                    } else if (firstPreview)
                        changed();
                }
                releaseWatcherIfIdle();
                schedule();
            });
        });
    }
    void clearDevice(const QString &id)
    {
        wakingMice.remove(id);
        motion.removeOne(id);
        trials.remove(id);
        if (boards.remove(id))
            syncGame();
        interruptMouse(id);
        status.remove(id + "/gameLighting");
        status.remove(id + "/audioStatus");
        status.remove(id + "/screenStatus");
        status.remove(id + "/software");
        status.remove(id + "/appliedDpi");
        status.remove(id + "/stage");
        status.remove(id + "/held");
        status.remove(id + "/waitingForKeyboard");
        status.remove(id + "/lightingIssue");
        status.remove(id + "/listening");
        status.remove(id + "/mode");
    }
    void watch()
    {
        if (watcher)
            return;
        watcher = std::make_unique<QFileSystemWatcher>();
        watcher->addPath("/dev");
        watcher->addPath("/dev/input");
        connect(watcher.get(), &QFileSystemWatcher::directoryChanged, this,
                [this] { reconnect.start(350); });
    }
    void refresh(bool switching = false, const QSet<QString> &panels = {})
    {
        const auto affected = [&](const QString &id, const char *panel) {
            return panels.isEmpty() || panels.contains(id + panel);
        };
        routes.refresh(switching, panels);
        bool pending = false;
        // Keep ownership and Stop available, but retire observations of the
        // previous settings before announcing the new profile to the editor.
        for (auto it = headphones.cbegin(); it != headphones.cend(); ++it) {
            const auto &id = it.key();
            if (!affected(id, "/surround") && !affected(id, "/eq")) continue;
            pending = true;
            clearListening(id);
            for (const auto key : {"/serial", "/surroundActive", "/equalizerName"})
                status.remove(id + key);
            // A disconnected route queues the latest settings until relink.
            // Keep its recovery message visible throughout that interval.
            if (!status.value(id + "/error").toBool()) {
                status[id + "/busy"] = true;
                status[id + "/status"] = "Applying headphone settings…";
            }
            it.value()->apply(settings);
        }
        if (const auto id = status.value("voiceOwner").toString(); voice && affected(id, "/voice")) {
            pending = true;
            audioActivity.remove(id + "/voiceStages");
            status.remove(id + "/voiceInUse");
            if (!status.value(id + "/voiceError").toBool())
                status[id + "/voiceStatus"] = "Applying microphone settings…";
            voice->apply(settings);
        }
        for (const auto &id : std::as_const(modeUnits)) {
            if (!affected(id, "/gameMode")) continue;
            status.remove(id + "/modeProfile");
            pending = true;
            if (modeRunning.id == id && !modeRunning.check)
                cancelMode(id);
            queueMode(id, false);
        }
        for (const auto &id : std::as_const(enabled)) {
            if (!affected(id, "/lighting") && !affected(id, "/sensitivity") &&
                !affected(id, "/buttons") && !affected(id, "/rate")) continue;
            dirty.insert(id);
            pending = true;
            status.remove(id + "/appliedDpi");
            status.remove(id + "/appliedRate");
            status[id + "/busy"] = true;
            status[id + "/status"] = "Applying settings…";
        }
        if (pending)
            changed();
        schedule();
    }
};
Output::Output(QString directory, std::function<void()> changed, std::function<void(const QString &)> cycle,
               std::function<void(const QString &, std::function<bool()>)> battery)
    : impl(std::make_unique<Impl>(std::move(directory), std::move(changed)))
{
    impl->routes.cycle = std::move(cycle);
    impl->routes.battery = std::move(battery);
}
Output::~Output() = default;
QVariantMap Output::state() const
{
    return impl->status;
}
QVariantMap Output::editorState() const
{
    // Project live routes only for an open editor. Permission can outlive
    // a listener, a device connection or an entire login session.
    auto report = state();
    report.insert(impl->audioActivity);
    report["outputProfile"] = impl->active;
    report.insert(impl->scriptApprovals);
    impl->routes.scriptActivity(report);
    for (auto it = impl->boards.cbegin(); it != impl->boards.cend(); ++it) {
        if (it->switching)
            continue;
        const auto &lights = it->effects.settings();
        if (it->preview.available() && impl->canPreview(it.key(), *it)) {
            report[it.key() + "/animationOffer"] = it->preview.offer();
            if (const auto run = it->preview.confirmed(); !run.isEmpty()) {
                report[it.key() + "/animationRun"] = run;
                continue;
            }
        }
        if (lights.saving)
            report[it.key() + "/powerActive"] = true;
        else if (lights.brightness && lights.pattern != "off") {
            report[it.key() + "/appliedPattern"] = lights.pattern;
            if (impl->sharing == it.key() && impl->capture.sampling()) {
                report[it.key() + "/screenActive"] = true;
                report[it.key() + "/screenSmooth"] = lights.screenSmooth;
                report[it.key() + "/screenBoost"] = lights.screenBoost;
            }
            if (lights.synchronized)
                report[it.key() + "/syncActive"] = true;
            if (!lights.painted.isEmpty())
                report[it.key() + "/paintActive"] = true;
            if (lights.visual && impl->viewers.contains(it.key()) && impl->monitor.streaming()) {
                report[it.key() + "/audioActive"] = true;
                report[it.key() + "/audioMode"] = lights.visual->mode == Visualizer::Fixed ? "fixed" :
                    lights.visual->mode == Visualizer::Reactive ? "reactive" : "gradient";
                report[it.key() + "/audioFields"] = lights.visual->activeFields();
            }
        }
    }
    for (const auto &id : impl->routes.grants)
        if (impl->routes.ready(id, true)) {
            report[id + "/rowActive"] = true;
            if (impl->routes.acceptsSharedShift(id))
                report[id + "/acceptsSharedShift"] = true;
        }
    for (auto it = impl->mice.cbegin(); it != impl->mice.cend(); ++it)
        if (it->software && it->buttons && impl->routes.ready(it.key(), false)) {
            report[it.key() + "/buttonsActive"] = true;
            if (impl->routes.acceptsSharedShift(it.key()))
                report[it.key() + "/acceptsSharedShift"] = true;
        }
    return report;
}
void Output::setUpdating(bool updating)
{
    impl->updating = updating;
    if (!updating && std::exchange(impl->pendingDispatch, false))
        impl->schedule();
}
void Output::activate(const QString &profile, const QJsonObject &link, const QJsonObject &approved)
{
    bool accessChanged = false;
    if (profile != impl->active || approved != impl->settings.index()) {
        // Only an accepted snapshot can advance these identities. Cache
        // them here so frequent activity updates do not hash any grants.
        const auto grants = approved.value("scriptAccess").toObject().value(profile).toObject();
        if (profile != impl->active ||
            grants != impl->settings.index().value("scriptAccess").toObject().value(profile).toObject()) {
            impl->scriptApprovals.clear();
            for (auto it = grants.begin(); it != grants.end(); ++it) {
                const auto revision = scripts::accessRevision(profile, it.key(), it.value().toObject());
                if (!revision.isEmpty()) impl->scriptApprovals[it.key() + "/scriptApproval"] = revision;
            }
            accessChanged = true;
        }
        impl->settings = ProfileSnapshot(impl->directory, profile, approved);
    }
    if (profile == impl->active) {
        if (link != impl->link) {
            impl->link = link;
            impl->syncGame();
            impl->schedule();
            impl->changed();
        } else if (accessChanged) {
            impl->changed();
        }
        return;
    }
    impl->link = link;
    for (const auto &id : std::as_const(impl->modeUnits)) {
        // Physical switch checks do not depend on the active profile.
        if (impl->modeRunning.id == id && impl->modeRunning.check)
            continue;
        impl->cancelMode(id);
        if (!impl->modeQueue.checks.contains(id))
            impl->status.remove(id + "/checking");
    }
    impl->active = profile;
    impl->trials.clear();
    impl->motion.clear();
    for (auto &mouse : impl->mice) {
        if (mouse.buttons) mouse.buttons->resetMotion();
        mouse.stages.selected = mouse.stages.normal;
        mouse.stages.cancel();
        mouse.stages.levels.clear();
    }
    for (auto it = impl->boards.begin(); it != impl->boards.end(); ++it) {
        auto &board = it.value();
        board.listener.reset();
        impl->status[it.key() + "/listening"] = false;
        board.switching = true;
        board.due = 0;
        board.effects = Effects(board.effects.settings(), impl->clock.elapsed());
    }
    impl->syncGame();
    impl->refresh(true);
}
void Output::refresh(const QSet<QString> &panels)
{
    impl->settings = ProfileSnapshot(impl->directory, impl->active, impl->settings.index());
    impl->routes.invalidateCommands(panels);
    impl->refresh(false, panels);
}
void Output::stopMacros()
{
    impl->routes.stopAllMacros();
    impl->changed();
}
void Output::attachmentChanged(const QString &unit)
{
    impl->quietRadios.remove(unit);
    const auto before = impl->status;
    impl->expireReadings(unit);
    if (impl->modeEditor == unit)
        impl->readSwitch();
    if (before != impl->status)
        impl->changed();
    impl->routes.interruptRow(unit);
    if (unit == impl->rowEditor)
        impl->functionRow();
    // Waking on the same receiver can reset volatile settings even when
    // the kernel keeps every node. The next check must not reuse them.
    if (impl->keyboards.contains(unit)) {
        impl->pausedKeyboards.remove(unit);
        impl->wakingKeyboards.insert(unit);
        impl->retryOnce.insert(unit);
        if (impl->enabled.contains(unit)) {
            // Invalidate any outstanding reply before the replacement
            // settles. Only saved settings follow the physical keyboard.
            impl->dirty.insert(unit);
            impl->recheck.insert(unit);
            impl->clearDevice(unit);
            impl->status[unit + "/busy"] = true;
            impl->changed();
        }
    }
    if (impl->mouseSessions.contains(unit))
        impl->wakingMice.insert(unit);
    if (impl->mouseSessions.contains(unit) || impl->keyboards.contains(unit) ||
        impl->modeUnits.contains(unit) || impl->routes.grants.contains(unit))
        impl->reconnect.start(180);
}
void Output::expireDeviceReadings()
{
    const auto before = impl->status;
    // Include checks made without a live grant, even when there is no
    // longer a worker or a device sheet open to identify their owner.
    auto ids = impl->modeUnits | impl->modeQueue.checks;
    if (!impl->modeRunning.id.isEmpty())
        ids.insert(impl->modeRunning.id);
    impl->cancelDeviceInfo();
    impl->cancelRow();
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        const auto &key = it.key();
        if (key.endsWith("/checked") || key.endsWith("/checkError") || key.endsWith("/fnError"))
            ids.insert(key.left(key.lastIndexOf('/')));
    }
    for (const auto &id : ids)
        impl->expireReadings(id);
    if (before != impl->status)
        impl->changed();
}
void Output::resumeDevice(const QString &unit)
{
    if (impl->keyboards.contains(unit)) {
        impl->wakingKeyboards.insert(unit);
        impl->retryKeyboard(unit, true);
    }
    if (impl->mouseSessions.contains(unit)) {
        impl->wakingMice.insert(unit);
        impl->reconnect.start(180);
    }
    if (impl->modeUnits.contains(unit)) {
        const auto before = impl->status.size();
        impl->interruptMode(unit);
        if (before != impl->status.size())
            impl->changed();
        if (impl->modeAbsent.contains(unit))
            impl->modePaused.remove(unit);
        impl->queueMode(unit, false);
    }
    if (unit == impl->rowEditor)
        impl->functionRow();
    if (unit == impl->modeEditor) {
        impl->readSwitch();
        impl->changed();
    }
}
void Output::previewAnimation(const QString &unit, const QString &offer, const QString &run, const QByteArray &data)
{
    auto board = impl->boards.find(unit);
    if (board == impl->boards.end() || run.isEmpty() || run.size() > 64)
        return;
    auto &preview = board->preview;
    if (data.isEmpty()) {
        if (preview.stop(run)) {
            impl->syncMedia();
            impl->changed();
            impl->animate(unit);
        }
        return;
    }
    if (data.size() > AnimationPreview::maxBytes || !impl->canPreview(unit, *board) ||
        !preview.request(offer, run))
        return;
    const int brightness = board->effects.settings().brightness;
    // Compile once on the existing worker. A stop, handoff, lock or another
    // Play can win before this callback. Never acquire a new lease here.
    auto *owner = impl.get();
    owner->pool.start([owner, unit, offer, run, data, brightness] {
        QElapsedTimer clock;
        clock.start();
        auto clip = AnimationPreview::compile(data, brightness, clock.msecsSinceReference());
        QMetaObject::invokeMethod(owner, [owner, unit, offer, run, clip = std::move(clip)]() mutable {
            auto board = owner->boards.find(unit);
            if (board == owner->boards.end() || board->preview.offer() != offer)
                return;
            if (!clip || !owner->canPreview(unit, *board)) {
                if (board->preview.stop(run)) {
                    owner->syncMedia();
                    owner->animate(unit);
                }
                return;
            }
            clip->start -= owner->clock.msecsSinceReference();
            if (board->preview.install(offer, run, std::move(*clip))) {
                owner->syncMedia();
                owner->animate(unit);
            }
        });
    });
}

void Output::perform(const QString &unit, const QString &action, int value)
{
    if (action == "stopScript" || action == "resumeScript") {
        impl->routes.scriptPause(unit, action == "stopScript");
        if (action == "resumeScript") impl->refresh();
        return;
    }
    if (action == "startText" || action == "stopText") {
        impl->routes.allowText(unit, action == "startText");
        return;
    }
    if (action == "stopSampler" && !unit.isEmpty() && impl->sharing == unit) {
        impl->stopSampler();
        impl->schedule();
        return;
    }
    if (action == "stopMacros") {
        impl->routes.stopMacros(unit);
        return;
    }
    if (action == "retryActions") {
        impl->routes.retry(unit);
        return;
    }
    if (action == "readDevice") {
        impl->deviceOperation(unit, Impl::DeviceOp::Inspect);
        return;
    }
    if (action == "readStoredLighting") {
        impl->deviceOperation(unit, Impl::DeviceOp::ReadStoredLighting);
        return;
    }
    if (action == "setDeviceBrightness") {
        impl->deviceOperation(unit, Impl::DeviceOp::Brightness, value);
        return;
    }
    if (action == "readSlot" || action == "activateSlot") {
        if (value >= 1 && value <= 5)
            impl->deviceOperation(unit, action == "readSlot" ? Impl::DeviceOp::ReadSlot : Impl::DeviceOp::ActivateSlot, value);
        return;
    }
    if (action == "closeDevice") {
        if (unit == impl->inspected) {
            impl->cancelDeviceInfo();
            impl->changed();
        }
        return;
    }
    if (action == "watchFn") {
        if (unit.size() != 24 || unit.contains('/') || (value != 0 && value != 1) ||
            (value ? unit == impl->rowEditor : unit != impl->rowEditor))
            return;
        impl->cancelRow();
        impl->rowEditor = value ? unit : QString{};
        if (value && impl->unlocked)
            impl->functionRow();
        else
            impl->changed();
        return;
    }
    if (action == "readFn" || action == "applyFn") {
        if (unit == impl->rowEditor)
            impl->functionRow(action == "applyFn" ? std::optional<int>{value} : std::nullopt);
        return;
    }
    if (action == "watchGameMode") {
        if (unit.size() != 24 || unit.contains('/') || (value != 0 && value != 1) ||
            (value ? unit == impl->modeEditor : unit != impl->modeEditor))
            return;
        impl->stopReadingSwitch();
        impl->modeEditor = value ? unit : QString{};
        if (value)
            impl->readSwitch();
        impl->changed();
        return;
    }
    if (action == "checkGameMode" || action == "retryGameMode") {
        if (unit.size() != 24 || unit.contains('/') || impl->status.value(unit + "/checking").toBool())
            return;
        if (action == "retryGameMode") {
            if (!impl->modeUnits.contains(unit))
                return;
            impl->queueMode(unit, true);
        } else if (unit == impl->modeEditor) {
            if (!impl->unlocked)
                return;
            impl->readSwitch();
        } else {
            impl->modeQueue.checks.insert(unit);
        }
        impl->status[unit + "/checking"] = true;
        impl->changed();
        impl->schedule();
        return;
    }
    if (action == "voice" && (value == 0 || value == 1)) {
        impl->voiceInput(unit, value != 0);
        return;
    }
    if (action == "playback") {
        impl->playback(unit, value != 0);
        return;
    }
    if (action == "bypass" && impl->headphones.contains(unit)) {
        impl->clearListening(unit);
        if (!impl->status.value(unit + "/error").toBool())
            impl->status[unit + "/busy"] = true;
        impl->headphones.value(unit)->apply(impl->settings, value != 0);
        impl->changed();
        return;
    }
    if (action == "retryKeyboard") {
        impl->retryKeyboard(unit, true);
        return;
    }
    if (!impl->enabled.contains(unit) || !impl->status.value(unit + "/enabled").toBool())
        return;
    if (impl->mice.contains(unit)) {
        if (action == "allowMouse" || action == "stopMouse") {
            impl->useMouseButtons(unit, action == "allowMouse");
        } else if (action == "stage" && impl->trials.value(unit) != value &&
                   (!value || (impl->unlocked && impl->mice[unit].stages.levels.contains(value)))) {
            if (value)
                impl->trials[unit] = value;
            else
                impl->trials.remove(unit);
            impl->dirty.insert(unit);
            impl->changed();
            impl->schedule();
        }
        return;
    }
    if (!impl->boards.contains(unit))
        return;
    if (action == "startSampler") {
        impl->startSampler(unit);
        return;
    }
    auto &board = impl->boards[unit];
    if (action == "damage" && !board.effects.settings().saving && board.effects.settings().pattern != "off" && board.effects.settings().brightness) {
        board.effects.damage(impl->clock.elapsed());
        impl->animate(unit);
    }
}
void Output::setPower(const QJsonObject &settings)
{
    const auto before = std::exchange(impl->power, settings);
    QSet<QString> devices;
    for (const auto &state : {before, settings})
        for (auto it = state.begin(); it != state.end(); ++it)
            devices.insert(it.key());
    for (const auto &id : std::as_const(devices)) {
        const auto old = before.value(id).toObject(), next = settings.value(id).toObject();
        if (old == next)
            continue;
        const auto stage = next.value("powerStage").toString();
        for (const auto *key : {"powerStage", "idleUnavailable", "battery"}) {
            if (next.contains(key))
                impl->status[id + "/" + key] = next.value(key).toVariant();
            else
                impl->status.remove(id + "/" + key);
        }
        // Charge changes above the threshold only update the indicator.
        if (impl->keyboards.contains(id) && impl->enabled.contains(id) &&
            (old.value("powerStage").toString() != stage || (!stage.isEmpty() && old.value("plan") != next.value("plan"))))
            impl->dirty.insert(id);
    }
    impl->changed();
    QTimer::singleShot(0, impl.get(), [this] { impl->schedule(); });
}
bool Output::needsLockWatch() const
{
    // Neither a one-off hardware adjustment nor device-local Ripple
    // requires a typing grant. Watch only while a consumer exists.
    if (!impl->rowEditor.isEmpty() || !impl->modeEditor.isEmpty() || !impl->trials.isEmpty() || impl->observedBrightness || !impl->reviewedSlot.isEmpty() ||
        impl->status.contains(impl->inspected + "/activatingSlot") || !impl->feed.source().isEmpty())
        return true;
    if (impl->deviceEffects)
        for (const auto &board : std::as_const(impl->boards))
            if (board.effects.settings().pattern == "keyboardRipple")
                return true;
    return false;
}

void Output::setUnlocked(bool unlocked)
{
    if (impl->unlocked == unlocked)
        return;
    impl->unlocked = unlocked;
    if (!impl->rowEditor.isEmpty()) {
        impl->cancelRow();
        if (unlocked)
            impl->functionRow();
    }
    if (!impl->modeEditor.isEmpty())
        impl->readSwitch();
    if (!unlocked && (impl->status.contains(impl->inspected + "/settingBrightness") ||
                      impl->status.contains(impl->inspected + "/activatingSlot")))
        impl->cancelDeviceInfo();
    if (!unlocked && impl->voice)
        impl->stopVoice(impl->status.value("voiceOwner").toString());
    impl->routes.screenChanged();
    if (unlocked) {
        // Screen lock retires script ownership. Re-read authorized routes
        // before accepting events again, even if DPI stayed unchanged.
        for (auto it = impl->mice.cbegin(); it != impl->mice.cend(); ++it)
            if (it->software) impl->dirty.insert(it.key());
    } else {
        for (auto it = impl->mice.begin(); it != impl->mice.end(); ++it) {
            if (impl->trials.remove(it.key()) || it->stages.held() || (impl->wheelTrial && it->software)) {
                impl->dirty.insert(it.key());
                impl->status[it.key() + "/held"] = false;
            }
            it->stages.cancel();
        }
    }
    // Clear every protected layer before dispatching a frame on lock.
    for (const auto &id : impl->boards.keys()) {
        if (!impl->keyboards.value(id) && impl->boards[id].effects.settings().pattern != "keyboardRipple")
            continue;
        impl->listen(id);
        impl->enqueue(id);
    }
    impl->syncGame();
    impl->schedule();
    impl->changed();
}
void Output::syncAssignments(const QSet<QString> &choices)
{
    impl->routes.authorize(choices);
    if (!choices.isEmpty())
        impl->watch();
    else
        impl->releaseWatcherIfIdle();
}
void Output::syncGameMode(const QSet<QString> &choices)
{
    const auto old = std::exchange(impl->modeUnits, choices);
    for (const auto &id : old - choices) {
        if (!impl->modeRunning.check)
            impl->cancelMode(id, true);
        impl->modeApplied.remove(id);
        impl->modeQueue.writes.remove(id);
        impl->modeAbsent.remove(id);
        impl->modePaused.remove(id);
        if (!impl->modeQueue.checks.contains(id) && !(impl->modeRunning.id == id && impl->modeRunning.check))
            impl->status.remove(id + "/checking");
        for (const auto *field : {"/gameMode", "/modeProfile", "/modeError"})
            impl->status.remove(id + field);
    }
    for (const auto &id : choices - old) {
        impl->watch();
        impl->status[id + "/gameMode"] = true;
        impl->queueMode(id, true);
    }
    impl->releaseWatcherIfIdle();
    impl->changed();
}
void Output::syncKeyboards(const QMap<QString, bool> &choices, const QSet<QString> &audio)
{
    const auto old = std::exchange(impl->keyboards, choices);
    for (const auto &id : std::as_const(impl->visualizers)) {
        if (!audio.contains(id) || !choices.contains(id)) {
            impl->status.remove(id + "/visualizer");
            impl->status.remove(id + "/audioStatus");
        }
    }
    impl->visualizers.clear();
    for (const auto &id : audio) {
        if (choices.contains(id)) {
            impl->visualizers.insert(id);
            impl->status[id + "/visualizer"] = true;
        }
    }
    for (const auto &id : old.keys()) {
        if (choices.contains(id))
            continue;
        impl->retryOnce.remove(id);
        impl->frameRestartAfter.remove(id);
        impl->pausedKeyboards.remove(id);
        impl->wakingKeyboards.remove(id);
        impl->delayedRetries.remove(id);
        impl->quietRadios.remove(id);
        impl->status.remove(id + "/saved");
        impl->status.remove(id + "/typing");
        impl->enabled.remove(id);
        impl->clearDevice(id);
        impl->dirty.insert(id);
        impl->status[id + "/busy"] = true;
    }
    for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
        const QString id = it.key();
        if (old.contains(id) && old.value(id) == it.value())
            continue;
        impl->pausedKeyboards.remove(id);
        impl->delayedRetries.remove(id);
        impl->quietRadios.remove(id);
        impl->retryOnce.insert(id);
        impl->status[id + "/saved"] = true;
        impl->status[id + "/typing"] = it.value();
        if (impl->boards.contains(id) && !it.value())
            impl->listen(id);
        impl->watch();
        impl->enabled.insert(id);
        impl->dirty.insert(id);
        impl->status[id + "/busy"] = true;
    }
    impl->syncMedia();
    impl->changed();
    impl->schedule();
}
void Output::endTrials()
{
    if (!impl->modeEditor.isEmpty()) {
        impl->stopReadingSwitch();
        impl->modeEditor.clear();
        impl->changed();
    }
    for (auto it = impl->boards.begin(); it != impl->boards.end(); ++it) {
        const bool playing = it->preview.playing();
        it->preview.allow(false);
        impl->syncPreview(it.key(), *it);
        if (playing)
            impl->enqueue(it.key());
    }
    impl->syncMedia();
    impl->schedule();
    if (!impl->rowEditor.isEmpty()) {
        impl->cancelRow();
        impl->rowEditor.clear();
        impl->changed();
    }
    impl->cancelDeviceInfo();
    for (const auto &id : impl->trials.keys())
        perform(id, "stage", 0);
}
void Output::set(const QString &unit, bool enable)
{
    if (unit.size() != 24 || unit.contains('/') || impl->keyboards.contains(unit) ||
        impl->status.contains(unit + "/activatingSlot"))
        return;
    if (enable) {
        if (impl->enabled.contains(unit))
            return;
        if (impl->mouseSessions.contains(unit)) {
            // Retry a settled wait without treating it as a hardware reset.
            if (!impl->status.value(unit + "/waitingForMouse").toBool() || impl->lostMice.contains(unit))
                return;
            impl->resumeMouse(unit);
        } else {
            // A profile can become active before its mouse is attached. Keep
            // only a DPI request until the worker verifies this exact unit.
            // A terminal error ends the session, including any button grant.
            const auto key = unit.toLatin1();
            if (QByteArray::fromHex(key).toHex() == key)
                impl->mouseSessions.insert(unit, {});
            impl->enabled.insert(unit);
        }
        impl->watch();
    } else {
        if (!impl->enabled.contains(unit) && !impl->mouseSessions.contains(unit))
            return;
        impl->endMouseSession(unit);
        impl->quietRadios.remove(unit);
        impl->lostMice.remove(unit);
        impl->status.remove(unit + "/waitingForMouse");
        impl->enabled.remove(unit);
        impl->clearDevice(unit);
    }
    impl->status[unit + "/busy"] = true;
    impl->dirty.insert(unit);
    impl->changed();
    impl->schedule();
}
} // namespace crosspoint
