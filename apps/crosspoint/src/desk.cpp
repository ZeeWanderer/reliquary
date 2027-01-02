#include "desk.h"
#include "gamecatalog.h"
#include "session.h"
#include <algorithm>
#include <optional>
#include <stop_token>
#include <utility>
#include <variant>
#include <QCoreApplication>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTime>
#include <QElapsedTimer>
#include <QUuid>
#include <QRegularExpression>
import crosspoint.devices;
import crosspoint.support;
import crosspoint.roster;
import crosspoint.mousebuttons;
import crosspoint.receivers;
import crosspoint.device_names;
import crosspoint.alerts;
import crosspoint.mixer;
import crosspoint.headset;
import crosspoint.centurion;
import crosspoint.voice;
import crosspoint.acoustics;
import crosspoint.profiles;
import crosspoint.login;
import crosspoint.effects;
import crosspoint.animationpreview;
import crosspoint.gamestate;
import crosspoint.animations;
import crosspoint.keycontrols;
import crosspoint.power;
import crosspoint.idle;
import reliquary.jobs;

namespace jobs = reliquary::jobs;

void Desk::adjustSidetone(const QString &unit, int expected, int requested)
{
    queryHeadset(HeadsetPanel::Mixer, unit, expected, requested);
}

void Desk::adjustHeadsetPower(const QString &unit, int expected, int requested)
{
    queryHeadset(HeadsetPanel::Power, unit, expected, requested);
}

void Desk::retireHeadset(const QString &unit, bool receiverChanged)
{
    emit headsetConnectionChanged(unit);
    // Losing the radio link invalidates headset readings, but the USB
    // mixer and receiver firmware still belong to the same attachment.
    if (nextHeadsetRead && nextHeadsetRead->unit == unit)
        nextHeadsetRead.reset();
    if (headsetState.value("unit") == unit) {
        headsetRequest.request_stop();
        receiverConnection.clear();
        const bool busy = headsetState.value("busy").toBool();
        headsetState = {{"unit", unit}, {"error", "Connection changed. Refresh to check the headset."}};
        if (busy)
            headsetState["busy"] = true;
        emit headsetStateChanged();
    }
    if (headsetInfo.value("unit") == unit) {
        noiseRequest.request_stop();
        infoConnection.clear();
        if (receiverChanged) {
            jobs::cancel(this, "crosspoint.headsetInfo");
            headsetInfo.clear();
        } else {
            headsetInfo.remove("headset");
            headsetInfo.remove("noise");
            headsetInfo.remove("noiseError");
            headsetInfo["offline"] = true;
        }
        emit headsetInfoChanged();
    }
    if (receiverChanged) {
        if (watchedUnit == unit)
            watchMixer({});
        if (nextMixRead == unit)
            nextMixRead.clear();
        if (levels.value("unit") == unit) {
            mixRequest.request_stop();
            levels.clear();
            emit levelsChanged();
        }
    }
}

void Desk::checkHeadset(const QString &unit, int expected, int requested)
{
    // Preserve the underlying Mixer, Power or EQ reading and its draft.
    // The receiver lock also covers reads made by the resident monitor.
    const bool apply = expected != -1 || requested != -1;
    if (unit.isEmpty() || headsetInfo.value("applying").toBool() ||
        (headsetInfo.value("unit") == unit && headsetInfo.value("busy").toBool()))
        return;
    if (apply && ((expected != 0 && expected != 1) || requested != 1 - expected ||
                  headsetInfo.value("unit") != unit || !headsetInfo.contains("noise") ||
                  headsetInfo.value("noise").toBool() != bool(expected) ||
                  (!sample && (!connected || !output.value("unlocked").toBool() || infoConnection.isEmpty()))))
        return;
    QString path;
    bool found = false;
    for (const auto &item : std::as_const(units)) {
        const auto d = item.toMap();
        if (d["uid"] == unit && crosspoint::headsetAudio(crosspoint::hardware::traits(d)) && d["online"].toBool()) {
            if (apply && d["presence"] == "receiverOnly")
                return;
            found = true;
            path = d["usbPath"].toString();
        }
    }
    if (sample) {
        if (!found)
            return;
        if (apply) {
            if (requested)
                demoNoise.insert(unit);
            else
                demoNoise.remove(unit);
        }
        headsetInfo = {{"unit", unit}, {"time", "Preview"}, {"noise", demoNoise.contains(unit)},
                       {"headset", "1.12.259"}, {"receiver", "1.2.2"}};
        emit headsetInfoChanged();
        return;
    }
    const auto connection = std::exchange(infoConnection, {});
    noiseRequest = std::stop_source{};
    const auto stop = noiseRequest.get_token();
    const auto issue = unit + "/noise";
    if (path.isEmpty()) {
        headsetInfo = {{"unit", unit}, {"error", "Reconnect the USB receiver and refresh."}};
    } else if (jobs::submit(this, "crosspoint.headsetInfo", jobs::Lane::Io, jobs::Priority::Visible,
                            [this, unit, path, apply, expected, requested, connection, stop, issue](std::stop_token) {
        auto result = apply ? crosspoint::setHeadsetNoise(unit, path, expected, requested, connection, stop)
                            : crosspoint::headsetInfo(unit, path);
        result["unit"] = unit;
        result["time"] = QTime::currentTime().toString("HH:mm:ss");
        return [this, apply, stop, issue, result = std::move(result)]() mutable {
            if (headsetInfo.value("unit") != result.value("unit"))
                return;
            if (apply) {
                const auto failure = result.take("error").toString();
                for (const auto key : {"receiver", "headset", "error"})
                    if (headsetInfo.contains(key))
                        result.insert(key, headsetInfo.value(key));
                if (!result.contains("noise") || stop.stop_requested()) {
                    result.remove("noise");
                    result["noiseError"] = failure.isEmpty() ?
                        QStringLiteral("Noise reduction unconfirmed. Refresh to check the headset.") : failure;
                }
            }
            if (headsetInfo.value("offline").toBool()) {
                result.remove("headset");
                result.remove("noise");
                result.remove("noiseError");
                result["offline"] = true;
            }
            infoConnection = result.take("connection").toString();
            headsetInfo = std::move(result);
            if (headsetInfo.contains("noise") && headsetIssues.remove(issue))
                emit headsetStateChanged();
            emit headsetInfoChanged();
        };
    }, {.resource="crosspoint.headsetInfo"})) {
        if (apply) {
            headsetInfo["applying"] = true;
            headsetIssues[issue] = true;
            emit headsetStateChanged();
        } else {
            headsetInfo = {{"unit", unit}, {"busy", true}};
        }
    } else {
        headsetInfo = {{"unit", unit}, {"error", "Device checks are busy. Refresh in a moment."}};
    }
    emit headsetInfoChanged();
}

void Desk::refreshHeadsetPresence()
{
    if (connected && !sample)
        emit deviceRefreshRequested(true);
}

void Desk::readHeadsetEq(const QString &unit)
{
    queryHeadset(HeadsetPanel::OnboardEq, unit);
}

void Desk::queryHeadset(HeadsetPanel panel, const QString &unit, int expected, int requested)
{
    const bool power = panel == HeadsetPanel::Power;
    const bool eq = panel == HeadsetPanel::OnboardEq;
    const bool read = expected == -1 && requested == -1;
    if (unit.isEmpty() || (eq && !read))
        return;
    if (!read) {
        const bool valid = power ? crosspoint::centurion::powerOffChoice(requested) : requested >= 0 && requested <= 100;
        if (!valid || expected < 0 || expected == requested || headsetState.value("unit") != unit ||
            headsetState.value(power ? "minutes" : "level", -1) != expected)
            return;
    }
    // All panels use the same Centurion channel. On a quick switch
    // refresh just the latest view after the in-flight request ends.
    if (headsetState.value("busy").toBool()) {
        if (read)
            nextHeadsetRead = HeadsetRead{panel, unit};
        return;
    }
    const auto selected = std::ranges::find_if(units, [&](const auto &item) {
        const auto d = item.toMap();
        return d.value("uid") == unit && crosspoint::headsetAudio(crosspoint::hardware::traits(d)) && d.value("online").toBool();
    });
    if (selected == units.end() || selected->toMap().value("presence") == "receiverOnly") {
        if (read && connected && selected != units.end())
            emit deviceRefreshRequested(false);
        headsetState = {{"unit", unit}, {"error", "Turn on or reconnect the headset, then refresh."}};
        emit headsetStateChanged();
        return;
    }
    if (sample) {
        if (!read)
            (power ? demoTimers : demoSidetone)[unit] = requested;
        if (eq)
            headsetState = {{"unit", unit}, {"gains", QVariantList{-1, 2, 1, 3, 3}}, {"widths", QVariantList{2, 2, 2, 2, 2}},
                            {"savedGains", QVariantList{0, 2, 1, 3, 0}}, {"savedWidths", QVariantList{2, 2, 2, 2, 2}}};
        else if (power)
            headsetState = {{"unit", unit}, {"chargeReading", crosspoint::headsetBattery(76, 0)},
                            {"minutes", demoTimers.value(unit, 30)}};
        else
            headsetState = {{"unit", unit}, {"level", demoSidetone.value(unit)}};
        emit headsetStateChanged();
        return;
    }

    auto *job = new QFutureWatcher<QVariantMap>(this);
    const auto path = selected->toMap().value("usbPath").toString();
    const auto connection = read ? QString{} : receiverConnection;
    headsetRequest = std::stop_source{};
    const auto stop = headsetRequest.get_token();
    connect(job, &QFutureWatcher<QVariantMap>::finished, this, [this, job, unit, power, eq, read, stop] {
        if (!stop.stop_requested()) {
            headsetState = job->result();
            receiverConnection = headsetState.take("connection").toString();
            headsetState.insert("unit", unit);
        } else {
            // A SET already sent may finish verification. Never reuse its reading.
            headsetState.remove("busy");
        }
        // A queued read replaces the visible panel state. Keep an
        // unconfirmed write visible until that same setting is read.
        if (!eq) {
            const auto key = unit + (power ? "/power" : "/sidetone");
            if (headsetState.contains(power ? "minutes" : "level"))
                headsetIssues.remove(key);
            else if (!read)
                headsetIssues.insert(key, true);
        }
        job->deleteLater();
        if (const auto next = std::exchange(nextHeadsetRead, std::nullopt))
            queryHeadset(next->panel, next->unit);
        else
            emit headsetStateChanged();
    });
    headsetState = {{"unit", unit}, {"busy", true}};
    emit headsetStateChanged();
    if (eq) {
        job->setFuture(QtConcurrent::run(crosspoint::headsetEq, unit, path));
    } else {
        const auto operation = power ? crosspoint::headsetPower : crosspoint::headsetSidetone;
        job->setFuture(QtConcurrent::run(operation, unit, path, expected, requested, connection, stop));
    }
}

void Desk::watchMixer(const QString &unit)
{
    delete std::exchange(mixerEvents, nullptr);
    watchedUnit.clear();
    watchedPath.clear();
    mixerHolds = 0;
    mixPending = readingMix = false;
    if (unit.isEmpty())
        return;
    for (const auto &item : std::as_const(units)) {
        const auto receiver = item.toMap();
        if (receiver.value("uid") != unit || !crosspoint::headsetAudio(crosspoint::hardware::traits(receiver)) || !receiver.value("online").toBool())
            continue;
        const auto path = receiver.value("usbPath").toString();
        if (!sample) {
            // A new HID row can appear before its USB parent resolves.
            // Leave the previous reading retired until the target exists.
            if (path.isEmpty() || receiver.value("instance").toString().isEmpty())
                return;
            watchedUnit = unit;
            watchedPath = path;
            mixerEvents = crosspoint::watchMixer(this, [this] { return levels; }, [this, initial = true]() mutable {
                if (std::exchange(initial, false)) {
                    mix(watchedUnit);
                    return;
                }
                mixPending = true;
                followMixer();
            });
        }
        if (!mixerEvents)
            mix(unit);
        else if (!adjusting && !levels.isEmpty()) {
            levels.clear();
            emit levelsChanged();
        }
        return;
    }
}

void Desk::holdMixer(bool pressed)
{
    mixerHolds = std::max(0, mixerHolds + (pressed ? 1 : -1));
    if (!mixerHolds)
        followMixer();
}

void Desk::followMixer()
{
    // Passive reads never disable a control, change a held fader's target,
    // refresh HID settings or queue a write. Keep one trailing read per burst.
    if (!mixerEvents || !mixPending || adjusting || mixerHolds || readingMix || levels.contains("writeFailed"))
        return;
    mixPending = false;
    readingMix = jobs::submit(mixerEvents, "crosspoint.mixer", jobs::Lane::Io, jobs::Priority::Visible,
        [this, unit = watchedUnit, path = watchedPath](std::stop_token stop) {
            auto result = crosspoint::headsetMix(path, {}, stop);
            result["unit"] = unit;
            return [this, result = std::move(result)] {
                readingMix = false;
                if (mixerHolds)
                    mixPending = true;
                else if (result != levels) {
                    levels = result;
                    emit levelsChanged();
                }
                followMixer();
            };
        });
}

void Desk::mix(const QString &unit, const QString &control, int level)
{
    if (adjusting) {
        if (control.isEmpty())
            nextMixRead = unit;
        return;
    }
    const auto selected = std::ranges::find_if(units, [&](const auto &item) {
        const auto d = item.toMap();
        return d.value("uid") == unit && crosspoint::headsetAudio(crosspoint::hardware::traits(d)) && d.value("online").toBool();
    });
    if (selected == units.end())
        return;
    if (sample) {
        if (levels.value("unit") != unit)
            levels = {{"unit", unit}, {"sink", 70}, {"source", 50}, {"sinkMute", false}, {"sourceMute", true}};
        if (!control.isEmpty())
            levels[control] = level;
        emit levelsChanged();
        return;
    }
    const auto receiver = selected->toMap();
    const auto path = receiver.value("usbPath").toString();
    const auto instance = receiver.value("instance").toString();
    if (readingMix) {
        jobs::cancel(mixerEvents, "crosspoint.mixer");
        readingMix = false;
    }
    mixPending = false;
    adjusting = true;
    if (levels.value("unit") != unit)
        levels = {{"unit", unit}};
    mixRequest = std::stop_source{};
    const auto stop = mixRequest.get_token();
    crosspoint::MixerChange edit{control, level, levels, [root=deviceRoot, unit, path, instance] {
        // Check at dispatch on the worker. The editor's hotplug scan may
        // still be waiting for the USB device list to settle.
        if (instance.isEmpty())
            return false;
        return std::ranges::any_of(crosspoint::discover(root, true), [&](const auto &item) {
            const auto device = item.toMap();
            return crosspoint::headsetAudio(crosspoint::hardware::traits(device)) && device.value("uid") == unit &&
                   device.value("instance") == instance && device.value("usbPath") == path;
        });
    }};
    emit levelsChanged();
    auto *job = new QFutureWatcher<QVariantMap>(this);
    connect(job, &QFutureWatcher<QVariantMap>::finished, this, [this, job, unit, stop, writing = !control.isEmpty()] {
        if (!stop.stop_requested() && levels.value("unit") == unit) {
            levels = job->result();
            levels["unit"] = unit;
            // A delayed event from our own write cannot dismiss an
            // unconfirmed result. An explicit read or reopen clears it.
            if (writing && levels.contains("error"))
                levels["writeFailed"] = true;
        }
        adjusting = false;
        job->deleteLater();
        if (!nextMixRead.isEmpty())
            mix(std::exchange(nextMixRead, {}));
        if (!adjusting) {
            emit levelsChanged();
            followMixer();
        }
    });
    job->setFuture(QtConcurrent::run(crosspoint::headsetMix, path, std::move(edit), stop));
}

QObject *Desk::gameCatalog()
{
    if (!libraryModel) {
        auto *catalog = new GameCatalog(directory, steam, sample, this);
        libraryModel = catalog;
        connect(catalog, &GameCatalog::savingChanged, this, [this](bool saving) {
            editingLibrary = saving;
            if (storage && !saving)
                settleStorage();
            else
                emit storageChanged();
        });
    }
    return libraryModel;
}

QVariantList Desk::keyboardLayout(int code) const
{
    QVariantList result;
    for (const auto &key : crosspoint::lamps(crosspoint::keyLayout(code)))
        result.append(QVariantMap{{"code", QString::fromLatin1(key.name)}, {"x", key.x},
                                  {"y", key.y}, {"w", key.width}, {"h", key.height}, {"notch", key.notch},
                                  {"round", key.round()}, {"block", crosspoint::gameMode::role(QString::fromLatin1(key.name))}});
    return result;
}
int Desk::hitDuration() const { return crosspoint::damageDuration; }

QVariantMap Desk::effectTiming(const QString &field) const
{
    const auto limits = crosspoint::lightingTime(field);
    if (!limits) return {};
    return {{"minimum", limits->minimum}, {"maximum", limits->maximum}, {"step", limits->step}};
}
QVariantList Desk::voiceStages() const { return crosspoint::voice::stages(); }
double Desk::damage(double x, double phase) const { return crosspoint::damageLevel(x, phase); }
QColor Desk::echoColor(QColor rest, QColor accent, double amount) const
{
    const auto rgb = crosspoint::pulseColor({rest.red(), rest.green(), rest.blue()},
                                           {accent.red(), accent.green(), accent.blue()}, float(amount));
    return QColor(rgb[0], rgb[1], rgb[2]);
}

void Desk::perform(const QString &id, const QString &action, int value)
{
    if (!sample && connected && (action == "stopSampler" || action == "playback" ||
        action == "watchFn" || action == "readFn" || action == "applyFn" ||
        action == "readDevice" || action == "setDeviceBrightness" || action == "readSlot" ||
        action == "activateSlot" || action == "readStoredLighting" || action == "closeDevice" ||
        action == "checkGameMode" || action == "watchGameMode" || action == "retryGameMode" ||
        action == "retryActions" || action == "stopMacros" || action == "resumeScript" || action == "stopScript" ||
        action == "startText" || action == "stopText" || action == "micTest" || action == "headsetInfo" ||
        action == "animationEditor" || action == "reviewMouse" || action == "voice" ||
        output.value(id + "/enabled").toBool() ||
        (action == "retryKeyboard" && output.value(id + "/saved").toBool())))
        emit effectRequested(id, action, value);
}


Desk::Desk(const QString &directory, bool demo, QString root, QString steam, Access access)
    : sample(demo), directory(directory), deviceRoot(std::move(root)), steam(std::move(steam))
{
    if (sample) {
        names << "HELLDIVERS 2" << "V Rising" << "Counter-Strike 2"
              << "Deep Rock Galactic";
        state.insert("last", names.at(2));
        QJsonObject games;
        for (int i = desktop() + 1; i < names.size(); ++i)
            games.insert(names.at(i), i == 4 ? "730" : "");
        state.insert("games", games);
    } else if (access == Access::Editor) {
        startStorage();
    } else {
        const auto index = crosspoint::readIndex(directory);
        invalid = !index;
        if (!index)
            failure = "Cannot read profiles.json. Saving is disabled.";
        else {
            state = *index;
            names.append(state.value("games").toObject().keys());
        }
    }
    connect(this, &Desk::preferencesChanged, this, &Desk::outputAccessChanged);
    connect(this, &Desk::outputChanged, this, [this] {
        if (draftRun.isEmpty())
            return;
        const auto playing = output.value(draftUnit + "/animationRun").toString();
        if (!connected || output.value(draftUnit + "/animationOffer").toString() != draftOffer ||
            (animationRoute == "playing" && playing != draftRun)) {
            stopDraftOutput(true);
        } else if (playing == draftRun && animationRoute == "pending") {
            animationRoute = "playing";
            emit animationRouteChanged();
        }
    });
    connect(this, &Desk::routingChanged, this, &Desk::outputAccessChanged);
    settle.setSingleShot(true);
    settle.setInterval(180);
    connect(&changes, &QFileSystemWatcher::directoryChanged, this, [this] { settle.start(); });
    connect(&settle, &QTimer::timeout, this, &Desk::scanDevices);
    connect(&settle, &QTimer::timeout, this, &Desk::scanReceivers);
    identityTimer.setSingleShot(true);
    connect(&identityTimer, &QTimer::timeout, this, &Desk::scanDevices);
}

Desk::~Desk()
{
    cancelPicture(pictureTicket);
    watchMixer({});
    noiseRequest.request_stop();
    headsetRequest.request_stop();
    mixRequest.request_stop();
}

void Desk::open()
{
    if (!sample && changes.directories().isEmpty())
        changes.addPath("/dev");
    scanDevices();
}
void Desk::refresh()
{
    identityAttempts.clear();
    // The resident owns battery and receiver status. Refresh its observations
    // as well, or a missed power event can hide a newly awake device.
    if (!sample && connected)
        emit deviceRefreshRequested(false);
    scanDevices();
}
void Desk::scanDevices()
{
    identityTimer.stop();
    if (!storage)
        return applyDevices(sample ? crosspoint::samples() : crosspoint::discover(deviceRoot, true));
    if (!jobs::submit(this, "crosspoint.devices", jobs::Lane::Io, jobs::Priority::Visible,
                      [this, root=deviceRoot, config=directory](std::stop_token) {
            return [this, next=crosspoint::connectedDevices(root, config)] { applyDevices(next); };
        }, {.resource="crosspoint.devices"}))
        settle.start();
}

void Desk::watchReceivers(bool visible)
{
    if (surveying == visible || sample)
        return;
    surveying = visible;
    if (visible) {
        refreshReceivers();
    } else {
        jobs::cancel(this, "crosspoint.receivers");
        receiverSurvey.clear();
        emit surveyChanged();
    }
}

void Desk::refreshReceivers()
{
    if (!surveying)
        return;
    // Refresh both halves of the comparison after a missed hotplug or
    // power event. Automatic settle must not ask the owner to refresh again.
    identityAttempts.clear();
    if (connected)
        emit attachmentRefreshRequested();
    scanDevices();
    scanReceivers();
}

void Desk::scanReceivers()
{
    if (!surveying)
        return;
    // A hotplug supersedes any pending result, even when only the
    // receiver changed and the list of supported peripherals did not.
    if (jobs::submit(this, "crosspoint.receivers", jobs::Lane::Io, jobs::Priority::Visible,
                     [this, root=deviceRoot](std::stop_token stop) {
        return [this, list=crosspoint::receivers::scan(root, stop)] {
            receiverSurvey = {{"list", list}};
            emit surveyChanged();
        };
    }, {.resource="crosspoint.receivers", .onFailure=[this] {
        receiverSurvey = {{"error", "Receiver check failed. Refresh to try again."}};
        emit surveyChanged();
    }})) {
        receiverSurvey = {{"busy", true}};
    } else {
        jobs::cancel(this, "crosspoint.receivers");
        receiverSurvey = {{"error", "Device checks are busy. Refresh in a moment."}};
    }
    emit surveyChanged();
}

void Desk::applyDevices(QVariantList next)
{
    identityTimer.stop();
    const auto delay = crosspoint::identityRetry(next, identityAttempts);
    if (delay)
        identityTimer.start(delay);
    for (auto &item : next) {
        auto row = item.toMap();
        if (!row.value("provisional").toBool())
            continue;
        // A port without a confirmed owner cannot receive profile edits.
        row["online"] = false;
        row["page"] = -1;
        row["presence"] = delay && row.value("retryIdentity").toBool() ? "identifying" : "unidentified";
        item = row;
    }
    detected = std::move(next);
    projectDevices();
}

void Desk::projectDevices()
{
    auto next = detected;
    // The owner already monitors UPower and the Centurion bridge. Never
    // apply an old sample to another attachment, even on the same port.
    if (!sample && !observations.isEmpty()) {
        for (auto &row : next) {
            auto device = row.toMap();
            const auto reading = observations.value(device.value("uid").toString()).toObject();
            const auto instance = reading.value("instance").toString();
            if (device.value("provisional").toBool() || instance.isEmpty() || device.value("instance") != instance)
                continue;
            const auto presence = reading.value("presence").toString();
            if (presence.isEmpty())
                continue;
            device["presence"] = presence;
            device["online"] = presence != "offline";
            for (const auto *field : {"battery", "charge", "batteryStatus", "discharging", "radioGeneration"}) {
                if (reading.contains(field))
                    device.insert(field, reading.value(field).toVariant());
                else
                    device.remove(field);
            }
            row = device;
        }
    }
    // Access to an absent device is a property of the committed index.
    // A dormant profile or a quiet resident must not hide its permissions.
    const auto &index = committedIndex();
    const auto access = crosspoint::savedKeyboardAccess(index);
    QSet<QString> mice;
    for (const auto &plan : crosspoint::outputPlans(index)) {
        const auto requests = plan.toObject();
        for (auto it = requests.begin(); it != requests.end(); ++it)
            if (it.value() == "dpi" && !access.contains(it.key()))
                mice.insert(it.key());
    }
    if (!sample && !units.isEmpty())
        next = crosspoint::editorRoster(units, std::move(next));
    QMap<QString, QStringList> remembered;
    for (const auto &id : mice)
        remembered[id].append("sensitivity");
    for (auto it = access.cbegin(); it != access.cend(); ++it) {
        auto &panels = remembered[it.key()];
        if (it->lighting) panels.append("lighting");
        if (it->gameMode) panels.append("gameMode");
        if (it->assignments) panels.append("assignments");
    }
    for (auto it = remembered.cbegin(); it != remembered.cend(); ++it) {
        if (std::ranges::none_of(next, [&](const auto &d) { return d.toMap().value("uid") == it.key(); })) {
            const bool mouse = mice.contains(it.key());
            auto row = crosspoint::hardware::saved(mouse ? crosspoint::hardware::Kind::Mouse
                                                          : crosspoint::hardware::Kind::Keyboard);
            row.insert(QVariantMap{{"uid", it.key()}, {"name", (mouse ? "Mouse · " : "Keyboard · ") + it.key().left(4)},
                        {"rememberedOnly", true}, {"presence", "saved"}, {"online", false}});
            next.append(row);
        }
    }
    for (auto it = output.cbegin(); it != output.cend(); ++it) {
        const bool voice = it.key() == "voiceOwner";
        const bool mouse = it.key().endsWith("/waitingForMouse") && it.value().toBool();
        if (!mouse && !voice && (!it.key().endsWith("/audio") || !it.value().toBool()))
            continue;
        const auto id = voice ? it.value().toString() : it.key().section('/', 0, 0);
        if (mouse || voice)
            remembered[id].append(mouse ? "sensitivity" : "voice");
        else
            remembered[id] << "surround" << "eq";
        if (std::ranges::none_of(next, [&](const auto &d) { return d.toMap().value("uid") == id; })) {
            auto row = crosspoint::hardware::saved(mouse ? crosspoint::hardware::Kind::Mouse
                                                          : crosspoint::hardware::Kind::Headset);
            row.insert(QVariantMap{{"uid", id}, {"name", (mouse ? "Mouse · " : "Headset · ") + id.left(4)},
                        {"link", ""}, {"presence", "detached"}, {"online", false}});
            next.append(row);
        }
    }
    // Match Session.selectionRow even when a stale or missing preference
    // put the first device on screen. Revoking its last grant must never
    // put the next device under the same pointer.
    if (!sample && !next.isEmpty()) {
        auto selected = index.value("unit").toString();
        if (std::ranges::none_of(next, [&](const auto &d) { return d.toMap().value("uid") == selected; }))
            selected = next.first().toMap().value("uid").toString();
        next.removeIf([&](const QVariant &item) {
            const auto row = item.toMap();
            const auto id = row.value("uid").toString();
            return row.value("rememberedOnly").toBool() && id != selected && !remembered.contains(id);
        });
    }
    const auto locks = state.value("locks").toObject();
    for (auto it = locks.begin(); it != locks.end(); ++it)
        remembered[it.key().section('/', 0, 0)].append(it.key().section('/', 1));
    crosspoint::labelDevices(next, state.value("deviceNames").toObject());
    for (auto &item : next) {
        auto row = item.toMap();
        const auto id = row.value("uid").toString();
        if (row.value("rememberedOnly").toBool())
            row.insert("link", crosspoint::savedKeyboardLink(index, id));
        row.insert("savedAccess", access.value(id).fields().toVariantMap());
        row.insert("savedDpi", mice.contains(id));
        row.insert("profilePanels", crosspoint::devicePanels(row, remembered.value(id)));
        row.insert("instrument", crosspoint::deviceInstrument(row));
        // Sync is a profile operation. Check for a confirmed lighting path
        // without requiring or granting live access to this keyboard.
        row.insert("lightingSyncReady", crosspoint::acceptsGrant(row,
            crosspoint::hardware::Kind::Keyboard, crosspoint::InputGrant::Lighting));
        row.insert("assignmentReady", crosspoint::acceptsGrant(row,
            crosspoint::hardware::Kind::Keyboard, crosspoint::InputGrant::Assignments));
        item = row;
    }
    if (units != next) {
        const auto previous = std::exchange(units, std::move(next));
        // Provisional rows can disappear before an existing headset.
        // A fast replug may skip the detached state entirely.
        if (!sample) {
            for (const auto &entry : previous) {
                const auto before = entry.toMap();
                if (!crosspoint::headsetAudio(crosspoint::hardware::traits(before)))
                    continue;
                const auto found = std::ranges::find_if(std::as_const(units), [&](const QVariant &unit) {
                    return unit.toMap().value("uid") == before.value("uid");
                });
                const auto after = found == units.cend() ? QVariantMap{} : found->toMap();
                const bool changed = before.value("instance") != after.value("instance") ||
                                     before.value("usbPath") != after.value("usbPath");
                // A brief radio outage can leave both snapshots online with
                // identical charge and the same receiver. Only retire the USB
                // mixer if the physical attachment changed.
                const bool radioReset = before.value("radioGeneration") != after.value("radioGeneration");
                if (changed || radioReset ||
                    (before.value("presence") == "receiverOnly") != (after.value("presence") == "receiverOnly")) {
                    retireHeadset(before.value("uid").toString(), changed);
                } else if (headsetState.value("unit") == before.value("uid") &&
                           (headsetState.contains("chargeReading") || headsetState.contains("batteryError")) &&
                           (before.value("charge") != after.value("charge") ||
                            before.value("batteryStatus") != after.value("batteryStatus"))) {
                    // A new radio sample updates only the meter. Preserve the
                    // independent timer read, pending edit and write guard.
                    headsetState["chargeReading"] = crosspoint::headsetBattery(
                        after.value("charge", -1).toInt(), after.value("batteryStatus", -1).toInt());
                    headsetState.remove("batteryError");
                    emit headsetStateChanged();
                }
            }
        }
        emit devicesChanged();
    }
}
int Desk::initial() const
{
    const auto index = names.indexOf(state.value("last").toString());
    return index < 0 ? desktop() : index;
}
QVariantMap Desk::guides() const
{
    return state.value("guides").toObject().toVariantMap();
}

bool Desk::bookmarkGuide(const QString &product, const QString &topic)
{
    // Guide progress belongs to the product, unlike grants or settings.
    // USB and LIGHTSPEED share it even when the user renames a device.
    if (loading() || invalid || saveFailed() || product.isEmpty() || topic.isEmpty() || topic.size() > 40)
        return false;
    if (product != "Crosspoint" && std::ranges::none_of(units, [&](const auto &row) {
            const auto device = row.toMap();
            return device.value("online").toBool() && device.value("product").toString() == product;
        }))
        return false;
    auto marks = state.value("guides").toObject();
    if (marks.value(product).toString() == topic)
        return true;
    marks.insert(product, topic);
    auto next = state;
    next.insert("guides", marks);
    if (!save(next))
        return false;
    emit guidesChanged();
    return true;
}

QString Desk::lastUnit() const
{
    return state.value("unit").toString();
}
void Desk::selectUnit(const QString &id)
{
    if (lastUnit() == id || id.isEmpty())
        return;
    auto next = state;
    next.insert("unit", id);
    save(next);
}
QString Desk::savedDeviceName(const QString &id) const
{
    return crosspoint::deviceName(state.value("deviceNames").toObject(), id);
}

QString Desk::renameDevice(const QString &id, const QString &value)
{
    if (id.isEmpty() || loading() || invalid || saveFailed())
        return "Wait for profile storage to be ready.";
    const auto unit = std::ranges::find_if(std::as_const(units), [&](const QVariant &row) {
        return row.toMap().value("uid") == id;
    });
    if (unit == units.cend() || unit->toMap().value("provisional").toBool())
        return "Reopen the list and select the device again.";
    const auto key = QStringLiteral("deviceNames");
    if (state.contains(key) && !state.value(key).isObject())
        return "Saved device names could not be read.";
    auto labels = state.value(key).toObject();
    const auto name = value.trimmed().normalized(QString::NormalizationForm_C);
    if (!value.isEmpty() && !crosspoint::validDeviceName(name))
        return "Use a single visible line of up to 21 characters.";
    const auto device = unit->toMap();
    // The suffix on the model is temporary when several units are present.
    // Returning to the product name should restore that disambiguation too.
    if (value.isEmpty() || name == device.value("model").toString() || name == device.value("product").toString()) {
        labels.remove(id);
    } else {
        for (auto it = labels.constBegin(); it != labels.constEnd(); ++it)
            if (it.key() != id && name.compare(it.value().toString().normalized(QString::NormalizationForm_C),
                                               Qt::CaseInsensitive) == 0)
                return "Another device already uses this name.";
        for (const auto &row : std::as_const(units)) {
            const auto other = row.toMap();
            if (other.value("uid") != id && (name.compare(other.value("model").toString(), Qt::CaseInsensitive) == 0 ||
                                            name.compare(other.value("product").toString(), Qt::CaseInsensitive) == 0))
                return "This is another device’s model name.";
        }
        labels.insert(id, name);
    }
    if (labels == state.value(key).toObject())
        return {};
    auto next = state;
    if (labels.isEmpty())
        next.remove(key);
    else
        next.insert(key, labels);
    if (!save(next))
        return "Could not save the device name.";
    projectDevices();
    emit preferencesChanged();
    return {};
}

bool Desk::save(const QJsonObject &next)
{
    if (invalid)
        return false;
    if (!cached() && !crosspoint::saveIndex(directory, next)) {
        failure = "Could not save profiles.json";
        emit errorChanged();
        return false;
    }
    if (!failure.isEmpty() && unreadable.isEmpty()) {
        failure.clear();
        emit errorChanged();
    }
    const bool refreshRoster = !cached() && crosspoint::rosterSettingsChanged(state, next);
    state = next;
    if (!cached())
        state.remove("profiles");
    if (refreshRoster)
        projectDevices();
    stage();
    return true;
}
bool Desk::remember(int index)
{
    if (index < 0 || index >= names.size())
        return false;
    auto next = state;
    next.insert("last", names[index]);
    return save(next);
}
QVariantMap Desk::load(int index)
{
    const auto title = names.value(index);
    auto result = crosspoint::factory();
    result.insert("waveDirections", crosspoint::waveNames());
    result.insert("listeningModes", crosspoint::audio::listeningModes());
    const bool wheel = sample || qEnvironmentVariableIntValue("CROSSPOINT_WHEEL_TEST") == 1;
    result.insert("mouseFields", crosspoint::mousebuttons::fields(wheel));
    QVariantMap labels, locations;
    QStringList positions{"G1", "G2"};
    positions.resize(crosspoint::mousebuttons::slotCount);
    for (const auto &button : crosspoint::mousebuttons::controls) {
        positions[button.slot] = QString::fromLatin1(button.label);
        labels.insert(button.field, positions[button.slot]);
        if (button.location)
            locations.insert(button.field, QString::fromLatin1(button.location));
    }
    if (wheel)
        for (const auto &input : crosspoint::mousebuttons::rotationInputs)
            labels.insert(input.field, QString::fromLatin1(input.label));
    result.insert("mouseLabels", labels);
    result.insert("mouseLocations", locations);
    result.insert("mousePositions", positions);
    const auto application = match(index);
    const auto revision = crosspoint::commandRevision(state, application);
    const auto book = cached() ? commandBooks.value(revision) : crosspoint::readCommands(directory, revision);
    const auto commands = index > desktop() ? crosspoint::commandDefaults(application, book) : QVariantMap{};
    result["categories"] = crosspoint::commandCategories(application, book);
    result["commandLabels"] = book.value("labels").toObject().toVariantMap();
    result["commandSource"] = book.value("title").toString();
    result["commandLinked"] = !revision.isEmpty();
    result["commands"] = commands;
    if (!commands.isEmpty()) {
        auto values = result.value("values").toMap();
        values.insert(commands);
        result["values"] = values;
    }
    result.insert("title", title);
    const auto raw = editsFor(title);
    const auto locks = state.value("locks").toObject();
    result.insert("locks", locks.toVariantMap());
    result.insert("edits", raw);
    result.insert("base", index ? editsFor(names.first()) : QVariantMap{});
    bool valid = !invalid && !unreadable.contains(title) && !unreadable.contains(names.first());
    if (index && !locks.isEmpty()) {
        const auto effective = crosspoint::resolvePanels(state, title, QJsonObject::fromVariantMap(raw), {},
            [this](const QString &name) -> std::optional<QJsonObject> {
                const auto edits = editsFor(name);
                if (unreadable.contains(name))
                    return std::nullopt;
                return QJsonObject::fromVariantMap(edits);
            });
        if (!effective) {
            valid = false;
            failure = "Cannot read a locked profile. Unlock its settings or repair the file.";
            emit errorChanged();
        }
        result.insert("effective", effective ? effective->toVariantMap() : QVariantMap{});
    } else {
        result.insert("effective", raw);
    }
    const auto effective = result["effective"].toMap(), base = result["base"].toMap();
    result.insert("macros", assignedMacros(title, raw, effective, base));
    const auto needsShortcuts = [](const QVariantMap &edits) {
        return std::any_of(edits.cbegin(), edits.cend(), [](const auto &value) {
            return value.typeId() == QMetaType::QString && value.toString().startsWith("launch:");
        });
    };
    if (needsShortcuts(raw) || needsShortcuts(effective) || needsShortcuts(base))
        result.insert("shortcuts", shortcutNames());
    if (valid && projectionFailed) {
        failure.clear();
        emit errorChanged();
    }
    projectionFailed = !valid;
    result.insert("valid", valid);
    return result;
}
QVariantMap Desk::editsFor(const QString &name)
{
    const auto data = readProfile(name);
    if (data) {
        unreadable.remove(name);
        return data->toVariantMap();
    }
    unreadable.insert(name);
    failure = "Cannot read saved overrides. Reopen after repair.";
    emit errorChanged();
    return {};
}
bool Desk::store(int index, const QVariantMap &edits)
{
    if (invalid || index < 0 || index >= names.size() || unreadable.contains(names[index]))
        return false;
    const auto values = QJsonObject::fromVariantMap(edits);
    if (cached()) {
        auto profiles = state.value("profiles").toObject();
        const auto previousCount = profiles.value(names.at(index)).toObject().size();
        profiles.insert(names[index], values);
        state.insert("profiles", profiles);
        if (previousCount != values.size())
            emit cachedFieldCountChanged(index, values.size());
    } else if (!crosspoint::writeOverrides(directory, names[index], values)) {
        failure = "Could not save this profile";
        emit errorChanged();
        return false;
    }
    stage();
    if (!sample)
        reportSaved(names[index]);
    if (!failure.isEmpty() && unreadable.isEmpty()) {
        failure.clear();
        emit errorChanged();
    }
    return true;
}
void Desk::lostService()
{
    // The editor belongs to one resident. Ignore late deliveries and use
    // the regular close path so a draft or failed write can still recover.
    if (serviceStopped) return;
    if (monitorStill) cancelPicture(pictureTicket);
    serviceStopped = true;
    connected = false;
    output.clear();
    sessionState({}, false, false);
    emit outputChanged();
    emit serviceStoppedChanged();
}

void Desk::setOutput(const QVariantMap &state)
{
    if (serviceStopped || (connected && output == state))
        return;
    const bool initial = !connected;
    const bool updated = output.value("connections") != state.value("connections");
    output = state;
    connected = true;
    if (monitorStill && !output.value("unlocked").toBool())
        cancelPicture(pictureTicket);
    if (headsetInfo.value("applying").toBool() && !output.value("unlocked").toBool())
        noiseRequest.request_stop();
    if (!sample && (updated || initial)) {
        const auto prior = observations;
        observations = QJsonDocument::fromJson(output.value("connections").toByteArray()).object();
        projectDevices();
        if (storage && updated) {
            for (auto it = observations.begin(); it != observations.end(); ++it) {
                const auto before = prior.value(it.key()).toObject();
                const auto now = it.value().toObject();
                if (now.value("presence") != "online")
                    continue;
                const auto instance = now.value("instance").toString();
                if (before.value("instance") == instance) {
                    if (before.value("presence") == "online")
                        continue;
                    // A wake can reset the device without replacing its node.
                } else if (!instance.isEmpty()) {
                    const auto seen = std::ranges::find_if(std::as_const(detected), [&](const auto &item) {
                        const auto row = item.toMap();
                        return row.value("uid") == it.key() && row.value("instance") == instance;
                    });
                    if (seen != detected.cend()) {
                        // The editor already found this attachment. A late
                        // identity needs no second receiver directory read.
                        if (!seen->toMap().value("online").toBool() && !identityTimer.isActive())
                            identityTimer.start(settle.interval());
                        continue;
                    }
                }
                settle.start();
                break;
            }
        }
    }
    if (initial && !sample)
        for (auto it = state.cbegin(); it != state.cend(); ++it)
            if (it.key().endsWith("/audio") || it.key() == "voiceOwner") {
                scanDevices();
                break;
            }
    emit outputChanged();
}
QVariantMap Desk::keyPalette(const QVariantMap &base, const QVariantMap &local, const QVariantMap &commands,
                             const QVariantMap &categories) const
{
    return crosspoint::keyPalette(base, local, commands, categories);
}

bool Desk::powerReadable() const
{
    const auto plans = state.value("keyboardPower");
    return plans.isUndefined() || plans.isObject();
}

QVariantMap Desk::power() const
{
    const auto plans = state.value("keyboardPower").toObject();
    QVariantMap result;
    for (auto it = plans.begin(); it != plans.end(); ++it) {
        const auto plan = crosspoint::PowerPlan::read(it.value());
        if (!plan)
            result[it.key()] = QVariantMap{{"invalid", true}};
        else if (*plan != crosspoint::PowerPlan{})
            result[it.key()] = plan->fields().toVariantMap();
    }
    return result;
}
QVariantMap Desk::powerDefaults() const { return crosspoint::PowerPlan{}.fields().toVariantMap(); }
bool Desk::idleSupported() const { return crosspoint::Idle::supported(); }

bool Desk::setPower(const QString &uid, const QVariantMap &fields)
{
    if (!powerReadable() || uid.isEmpty() || std::ranges::none_of(units, [&](const auto &entry) {
        const auto d = entry.toMap();
        return d.value("uid") == uid && crosspoint::hardware::traits(d).services.lighting && (sample || d.value("identified").toBool());
    }))
        return false;
    const auto plan = crosspoint::PowerPlan::parse(QJsonObject::fromVariantMap(fields));
    const auto current = crosspoint::PowerPlan::read(state.value("keyboardPower").toObject().value(uid));
    if (!plan || (!current && !fields.isEmpty()))
        return false;
    if (plan == current)
        return true;
    auto next = state;
    const auto values = *plan == crosspoint::PowerPlan{} ? QJsonObject{} : plan->fields();
    if (!crosspoint::PowerPlan::store(next, uid, values) || !save(next))
        return false;
    emit preferencesChanged();
    return true;
}

bool Desk::sameObject(const QVariantMap &a, const QVariantMap &b) const
{
    return QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b);
}

QVariantMap Desk::animationTemplates() const
{
    QVariantMap result;
    for (const auto &name : crosspoint::animations::names())
        result.insert(name, crosspoint::animations::create(name).toVariantMap());
    return result;
}

bool Desk::validAnimation(const QVariantMap &data) const
{
    return crosspoint::Keyframes::parse(QJsonObject::fromVariantMap(data)).has_value();
}

namespace
{
QVariantMap previewColors(const crosspoint::Frame &frame)
{
    QVariantMap colors;
    for (const auto &key : crosspoint::lamps())
        colors[QString::fromLatin1(key.name)] = "#" + QString::fromLatin1(frame.value(key.zone).toHex());
    return colors;
}
}

bool Desk::prepareDraft(const QVariantMap &draft, const QVariantMap &palette, int first, const QString &keyboard)
{
    stopDraft();
    auto values = crosspoint::factory()["values"].toMap();
    values["pattern"] = draft;
    try {
        const auto settings = crosspoint::lighting(values, palette, first);
        if (!settings.sequence)
            return false;
        QElapsedTimer clock;
        clock.start();
        const auto offer = output.value(keyboard + "/animationOffer").toString();
        if (!keyboard.isEmpty() && !sample && connected && !offer.isEmpty() &&
            output.value(keyboard + "/enabled").toBool() && output.value("unlocked").toBool()) {
            draftUnit = keyboard;
            draftOffer = offer;
            draftRun = QUuid::createUuid().toString(QUuid::WithoutBraces);
            animationRoute = "pending";
            emit animationRouteChanged();
            QTimer::singleShot(3000, this, [this, run = draftRun] {
                if (run == draftRun && animationRoute == "pending")
                    stopDraftOutput(true);
            });
            emit animationRequested(keyboard, offer, draftRun,
                crosspoint::AnimationPreview::pack(draft, settings, first, clock.msecsSinceReference()));
        }
        draftPreview = [settings, clock](qint64 elapsed) {
            if (elapsed < 0)
                elapsed = clock.elapsed();
            auto frame = settings.rest;
            const int index = settings.sequence->paint(frame, elapsed);
            return QVariantMap{{"index", index}, {"colors", previewColors(frame)},
                               {"delay", settings.sequence->delay(elapsed)}};
        };
        return true;
    } catch (const QString &) {
        return false;
    }
}
QVariantMap Desk::sampleDraft(qint64 elapsed) const
{
    return draftPreview ? draftPreview(elapsed) : QVariantMap{};
}
void Desk::stopDraft()
{
    stopDraftOutput(false);
    draftPreview = {};
}
void Desk::stopDraftOutput(bool interrupted)
{
    if (animationRoute.isEmpty())
        return;
    const auto run = std::exchange(draftRun, {});
    animationRoute = interrupted ? "interrupted" : "";
    if (!run.isEmpty() && connected)
        emit animationRequested(draftUnit, draftOffer, run, {});
    emit animationRouteChanged();
}

struct Desk::Preview {
    crosspoint::Effects effect;
    QElapsedTimer clock;
};

void Desk::stopPreview()
{
    preview.reset();
}

bool Desk::previewPattern(QVariantMap values, const QVariantMap &palette, int layoutCode)
{
    // The regular preview applies the brightness dial in the key material.
    values["brightness"] = 100;
    return previewPower(values, palette, {}, {}, layoutCode);
}

bool Desk::previewPower(const QVariantMap &values, const QVariantMap &palette,
                        const QVariantMap &fields, const QString &stage, int layoutCode)
{
    const auto plan = crosspoint::PowerPlan::parse(QJsonObject::fromVariantMap(fields));
    if (!plan) {
        stopPreview();
        return false;
    }
    try {
        auto settings = crosspoint::powerLighting(values, palette, *plan, stage, crosspoint::keyLayout(layoutCode));
        if (!preview)
            preview = std::make_shared<Preview>();
        const auto &previous = preview->effect.settings();
        if (!preview->clock.isValid() || previous != settings) {
            if (previous.followsAudio() && settings.followsAudio()) {
                preview->effect = preview->effect.withSettings(settings, 0);
            } else {
                if (!previous.sequence || !settings.sequence || !previous.sequence->sameTiming(*settings.sequence))
                    preview->clock.start();
                preview->effect = crosspoint::Effects(settings);
            }
        }
        return settings.animated() || settings.followsAudio() || settings.followsScreen();
    } catch (const QString &error) {
        stopPreview();
        qWarning("Crosspoint preview: %s", qPrintable(error));
        return false;
    }
}

QVariantMap Desk::animation(qint64 elapsed) const
{
    if (!preview)
        return {};
    if (elapsed < 0)
        elapsed = preview->clock.elapsed();
    auto &effect = preview->effect;
    const auto &settings = effect.settings();
    if (settings.followsScreen())
        effect.screen(crosspoint::samplerPreview(elapsed));
    if (settings.followsAudio())
        effect.audio(crosspoint::Spectrum::preview(elapsed));
    const auto colors = previewColors(effect.render(elapsed));
    const auto due = effect.nextFrame(elapsed);
    const int delay = settings.followsScreen() ? 100 : settings.followsAudio() ? 33 :
                      due > elapsed ? int(due - elapsed) : 0;
    return {{"colors", colors}, {"delay", delay}};
}

QVariantMap Desk::gamePreview(QVariantMap values, int scene, int time, const QString &appId) const
{
    using namespace crosspoint;
    const auto *source = game::catalog().find(appId);
    if (!source)
        return {};
    values["brightness"] = 100;
    try {
        const auto commands = commandDefaults(appId);
        // A game can be previewed before its profile exists.
        auto fields = source->defaults();
        fields.insert(values);
        const auto settings = lighting(fields, keyPalette({}, fields, commands, commandCategories(appId)));
        const auto report = source->preview(scene, time);
        const auto frame = gameFrame(settings, report, time);
        const int delay = nextPreview(settings, report, time);
        QVariantMap colors;
        for (const auto &key : lamps())
            colors[QString::fromLatin1(key.name)] = "#" + QString::fromLatin1(frame.value(key.zone).toHex());
        return {{"colors", colors}, {"delay", delay}};
    } catch (const QString &) {
        return {};
    }
}

QVariantMap Desk::gameLighting() const
{
    return crosspoint::game::lightingAccess(state).toVariantMap();
}

bool Desk::setGameLighting(const QString &key, bool enabled)
{
    auto access = crosspoint::game::lightingAccess(state);
    if (sample || loading() || linking || !access.contains(key))
        return false;
    if (access.value(key).toBool() == enabled)
        return true;
    access.insert(key, enabled);
    auto next = state;
    next.insert("gameLighting", access);
    if (!save(next))
        return false;
    emit preferencesChanged();
    return true;
}

QVariantList Desk::integrations() const
{
    QVariantList result;
    for (const auto &source : crosspoint::game::catalog().all()) {
        auto item = source.editor();
        item.insert("appId", source.appId());
        item.insert("name", source.name);
        item.insert("shortName", source.shortName);
        item.insert("keyFields", source.keyFields());
        result.append(item);
    }
    return result;
}

QVariantMap Desk::gameLinks() const
{
    QVariantMap links;
    const auto access = crosspoint::game::catalog().gameAccess(state);
    // Keep malformed entries visible for Disconnect. Never expose credentials.
    for (auto it = access.native.cbegin(); it != access.native.cend(); ++it)
        if (it->state != crosspoint::game::NativeLink::Missing)
            links.insert(it.key(), it->state == crosspoint::game::NativeLink::Configured);
    return links;
}

QVariantMap Desk::outputAccess() const
{
    // Intent, effective request and the observed hardware state are distinct.
    // The latter is supplied by the resident in output, never inferred here.
    const auto plans = crosspoint::outputPlans(state);
    const auto activePlans = crosspoint::activeOutputPlans(plans, state.value("locks").toObject(), active());
    const auto audio = state.value("visualizers").toObject();
    const auto global = state.value("keyboards").toObject();
    QMap<QString, QStringList> owners;
    for (auto it = plans.begin(); it != plans.end(); ++it)
        for (const auto &id : it.value().toObject().keys())
            owners[id].append(it.key());
    QVariantMap result;
    const auto keyboards = crosspoint::keyboardSettings(state);
    for (auto it = keyboards.begin(); it != keyboards.end(); ++it) {
        const auto &id = it.key();
        const auto all = global.value(id).toString();
        auto mode = activePlans.value(id).toString();
        if (all == "typing" || (mode.isEmpty() && all == "lighting")) mode = all;
        result.insert(id, QVariantMap{{"saved", it.value() ? "typing" : "lighting"},
                                      {"active", mode}, {"audio", audio.value(id).toBool()},
                                      {"profiles", owners.take(id)}});
    }
    for (auto it = owners.begin(); it != owners.end(); ++it)
        result.insert(it.key(), QVariantMap{{"saved", "dpi"}, {"active", activePlans.value(it.key()).toString()},
                                            {"profiles", it.value()}});
    return result;
}

// Only deliberate editor gestures can start output. Restores, imports and
// noninteractive changes share the storage path but never call this method.
bool Desk::requestProfileOutput(int index, const QString &id, const QString &mode)
{
    if (sample || !connected || invalid || saveFailed() || index < 0 || index >= names.size() ||
        (mode != "dpi" && mode != "lighting" && mode != "typing"))
        return false;
    const bool mouse = mode == "dpi";
    for (const auto &entry : units) {
        const auto row = entry.toMap();
        if (row.value("uid") != id ||
            !crosspoint::acceptsGrant(row, mouse ? crosspoint::hardware::Kind::Mouse : crosspoint::hardware::Kind::Keyboard,
                                     mouse ? crosspoint::InputGrant::Sensitivity : crosspoint::InputGrant::Lighting))
            continue;
        const auto grant = state.value("keyboards").toObject().value(id);
        if (!mouse && (grant == "typing" || (grant == "lighting" && mode == "lighting")))
            return true;
        const auto owner = crosspoint::editOwner(state, names[index], id + (mouse ? "/dpi" : "/pattern"));
        auto next = state;
        crosspoint::setOutputPlan(next, owner, id, mode);
        if (!mouse) {
            auto links = next.value("keyboardLinks").toObject();
            links.insert(id, row.value("link").toString());
            next.insert("keyboardLinks", links);
        }
        if (next == state) return true;
        if (!save(next)) return false;
        emit preferencesChanged();
        return true;
    }
    return false;
}

bool Desk::releaseProfileOutput(const QString &id)
{
    if (sample || !connected || id.isEmpty()) return false;
    if (crosspoint::keyboardSettings(state).contains(id)) return keyboardMode(id, "off");
    auto next = state;
    crosspoint::forgetOutput(next, id);
    if (next != state) {
        if (!save(next)) return false;
        emit preferencesChanged();
    }
    control(id, false);
    return true;
}

bool Desk::keyboardMode(const QString &id, const QString &mode)
{
    if (sample || !connected)
        return false;
    const auto keyboard = std::ranges::find_if(units, [&](const auto &item) {
        const auto device = item.toMap();
        return device.value("uid") == id && crosspoint::hardware::traits(device).kind == crosspoint::hardware::Kind::Keyboard &&
               device.value("online").toBool() && device.value("identified").toBool();
    });
    const auto accepts = [&](crosspoint::InputGrant grant) {
        return keyboard != units.end() &&
               crosspoint::acceptsGrant(keyboard->toMap(), crosspoint::hardware::Kind::Keyboard, grant);
    };
    auto next = state;
    const auto publish = [&] {
        // A display hint only. The connection never identifies another keyboard
        // or authorizes it. Forget it with the last grant, even when offline.
        auto links = next.value("keyboardLinks").toObject();
        if (!crosspoint::savedKeyboardAccess(next).contains(id))
            links.remove(id);
        else if (keyboard != units.end())
            links.insert(id, keyboard->toMap().value("link").toString());
        if (links.isEmpty())
            next.remove("keyboardLinks");
        else
            next.insert("keyboardLinks", links);
        if (!save(next))
            return false;
        emit preferencesChanged();
        return true;
    };
    const bool assignments = mode == "assignments" || mode == "stopAssignments";
    if (assignments || mode == "gameMode" || mode == "stopGameMode") {
        const auto setting = assignments ? QStringLiteral("assignments") : QStringLiteral("gameMode");
        const bool enable = mode == setting;
        if (crosspoint::keyboardGrants(state, setting).contains(id) == enable)
            return false;
        if (enable && !accepts(assignments ? crosspoint::InputGrant::Assignments : crosspoint::InputGrant::GameMode))
            return false;
        auto choices = next.value(setting).toObject();
        if (enable)
            choices.insert(id, true);
        else
            choices.remove(id);
        if (choices.isEmpty())
            next.remove(setting);
        else
            next.insert(setting, choices);
        return publish();
    }
    const bool listen = mode == "visualizer", forget = mode == "stopVisualizer";
    if (mode != "stopTyping" && mode != "off" && mode != "lighting" && mode != "typing" && !listen && !forget)
        return false;
    const auto previous = crosspoint::keyboardSettings(state);
    if (forget && !crosspoint::keyboardGrants(state, "visualizers").contains(id))
        return false;
    if ((listen || mode == "typing" || (mode == "lighting" && !previous.contains(id))) &&
        !accepts(crosspoint::InputGrant::Lighting))
        return false;
    auto choices = next.value("keyboards").toObject();
    auto audio = next.value("visualizers").toObject();
    if (mode == "stopTyping") {
        if (!previous.value(id)) return false;
        crosspoint::forgetOutput(next, id, true);
        if (choices.value(id) == "typing") choices.insert(id, "lighting");
    } else if (listen) {
        audio.insert(id, true);
        if (!previous.contains(id))
            choices.insert(id, "lighting");
    } else if (mode == "off" || forget) {
        audio.remove(id);
        if (!forget) {
            crosspoint::forgetOutput(next, id);
            choices.remove(id);
        }
    } else {
        if (mode == "lighting") crosspoint::forgetOutput(next, id, true);
        choices.insert(id, mode);
    }
    if (audio.isEmpty())
        next.remove("visualizers");
    else
        next.insert("visualizers", audio);
    next.insert("keyboards", choices);
    return publish();
}

void Desk::control(const QString &id, bool enable)
{
    if (!sample && connected && !id.isEmpty())
        emit outputRequested(id, enable);
}
void Desk::sessionState(const QString &name, bool listening, bool available, bool pinActive, bool followEnabled)
{
    if (tray != available) {
        tray = available;
        emit trayChanged();
    }
    if (foreground == name && tracking == listening && reportedPin == pinActive && reportedFollow == followEnabled)
        return;
    const bool switched = connected && !foreground.isEmpty() && foreground != name;
    foreground = name;
    tracking = listening;
    reportedPin = pinActive;
    reportedFollow = followEnabled;
    emit routingChanged();
    if (switched)
        emit activeProfileChanged();
}
void Desk::follow(bool enable)
{
    if (sample || enable == automatic())
        return;
    auto next = state;
    next.insert("follow", enable);
    if (save(next)) {
        emit preferencesChanged();
        emit routingChanged();
    }
}
QVariantMap Desk::alerts() const
{
    return crosspoint::Alerts::read(state).fields();
}
void Desk::setAlert(const QString &key, bool enabled)
{
    auto next = state;
    if (!sample && crosspoint::Alerts::store(next, key, enabled) && save(next))
        emit preferencesChanged();
}
void Desk::setCloseToTray(bool enable)
{
    if (sample || enable == closeToTray())
        return;
    auto next = state;
    next.insert("closeToTray", enable);
    if (save(next))
        emit preferencesChanged();
}
QString Desk::paletteName() const
{
    return state.value("palette").toString("Vibrant");
}
void Desk::setPaletteName(const QString &name)
{
    if (!settingsReady() || name == paletteName())
        return;
    auto next = state;
    next.insert("palette", name);
    if (save(next))
        emit paletteChanged();
}

QStringList Desk::swatches() const
{
    QStringList colors;
    for (const auto &v : state.value("swatches").toArray()) {
        const auto hex = v.toString().toLatin1();
        if (hex.size() == 7 && hex.startsWith('#') && QByteArray::fromHex(hex.mid(1)).toHex() == hex.mid(1))
            colors.append(v.toString());
    }
    return colors;
}
bool Desk::setSwatch(const QString &color, bool keep)
{
    static const QRegularExpression rgb("\\A#[0-9a-f]{6}\\z");
    const auto saved = state.value("swatches");
    if (!settingsReady() || !rgb.match(color).hasMatch() || (!saved.isUndefined() && !saved.isArray()))
        return false;
    auto colors = saved.toArray();
    if (colors.contains(color) == keep)
        return true;
    if (keep) {
        colors.prepend(color);
    } else {
        for (auto i = colors.size(); i-- > 0;)
            if (colors.at(i) == color)
                colors.removeAt(i);
    }
    auto next = state;
    next.insert("swatches", colors);
    if (!save(next))
        return false;
    emit swatchesChanged();
    return true;
}
bool Desk::atLogin() const
{
    return storage ? loginEnabled : !sample && crosspoint::loginEntry().enabled();
}
void Desk::checkLogin()
{
    if (storage)
        return queryLogin({});
    emit loginChanged();
}
void Desk::setAtLogin(bool enable)
{
    if (sample)
        return;
    if (storage)
        return queryLogin(enable);
    loginError = crosspoint::loginEntry().set(enable);
    emit loginChanged();
}
