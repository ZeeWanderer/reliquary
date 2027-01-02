#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QList>
#include <QMap>
#include <QTest>
#include <QScopeGuard>
#include <sys/socket.h>
#include <unistd.h>
#include <QVariantMap>
#include <array>
#include <optional>
#include <random>
import crosspoint.effects;
import crosspoint.animationpreview;
import crosspoint.devices;
import crosspoint.hidpp;
import crosspoint.keycontrols;
import crosspoint.output;
import crosspoint.profiles;
import crosspoint.zone;

using namespace crosspoint;

namespace
{
QByteArray hex(const char *text) { return QByteArray::fromHex(text); }

// Only the volatile lighting requests used on the paired PRO X TKL are
// accepted here. Unknown operations, including all flash writes, fail.
struct Board {
    QByteArray identity = hex("0312345678000eb38240b0c352");
    QByteArray ids = hex("00010a151617");
    int mode = 0, version = 3, claims = 0, releases = 0, samples = 0, commits = 0, paints = 0;
    QList<QByteArray> commands, reports;
    Frame pending, shown, last, interrupted;
    int failOn = 0, missing = -1, lampVersion = 2, events = 0;
    bool allowPacked = false;
    bool measuredLayout = false;

    void decode(int fn, const QByteArray &data)
    {
        const auto write = [&](int id, const QByteArray &color) {
            if (id <= 0 || id > 255 || color.size() != 3 || pending.contains(id))
                qFatal("Invalid or duplicate zone");
            pending[id] = color;
        };
        const int start = quint8(data[0]);
        if (fn == 1) {
            for (int i = 0; i < 16 && data[i]; i += 4)
                write(quint8(data[i]), data.mid(i + 1, 3));
        } else if (fn == 2) {
            for (int i = 0; i < 5; ++i)
                write(start + i, data.mid(1 + 3 * i, 3));
        } else if (fn == 3 || fn == 4) {
            int offset = 8;
            const int width = fn == 3 ? 5 : 4;
            for (int id = start; offset < 128; ++id) {
                auto rgb = shown.value(id);
                if (rgb.size() != 3)
                    qFatal("Relative update without a baseline");
                for (char &channel : rgb) {
                    int delta = 0;
                    for (int j = 0; j < width; ++j, ++offset)
                        delta = delta * 2 + ((quint8(data[offset / 8]) >> (7 - offset % 8)) & 1);
                    if (delta >= (1 << (width - 1)))
                        delta -= 1 << width;
                    channel = char(quint8(channel) + delta);
                }
                write(id, rgb);
            }
        } else if (fn == 5) {
            for (int i = 0; i < 15 && data[i]; i += 5)
                for (int id = quint8(data[i]); id <= quint8(data[i + 1]); ++id)
                    write(id, data.mid(i + 2, 3));
        } else if (fn == 6) {
            for (int i = 3; i < 16 && data[i]; ++i)
                write(quint8(data[i]), data.left(3));
        }
    }
    bool brokenTable = false, noLamps = false;
    bool loseClaim = false, loseRelease = false, loseEffect = false;

    QByteArray reply(int index, int fn, const QByteArray &data)
    {
        if (!index && !fn) {
            if (data == hex("0003")) return hex("020004");
            if (data == hex("8071")) return hex("0800") + char(version);
            if (data == hex("8081")) return hex("0900") + char(lampVersion);
        }
        if (index == 2 && !fn)
            return identity;
        if (index == 8 && !fn) {
            if (data == hex("ffff00")) return hex("ff000100220004");
            if (data == hex("00ff00")) return hex("00000001") + char(ids.size());
            if (data.size() == 3 && !data[0] && !data[2] && quint8(data[1]) < ids.size()) {
                ++samples;
                if (brokenTable && data[1] == 2)
                    return hex("0003000a");
                return data + ids[data[1]];
            }
        }
        if (index == 8 && fn == 5) {
            if (data.isEmpty())
                return QByteArray(1, 0) + char(mode) + char(events);
            if (data == hex("010300") && !mode) {
                mode = 3;
                ++claims;
                if (loseClaim)
                    throw QStringLiteral("Missing control reply");
                return {};
            }
            if (data == hex("010000") && mode == 3) {
                ++releases;
                mode = 0;
                if (loseRelease)
                    throw QStringLiteral("Missing release reply");
                return {};
            }
        }
        if (index == 8 && fn == 1 && mode == 3 && data.size() == 13 && !data[0] && data.back() == 1) {
            commands.append(data);
            shown.clear();
            pending.clear();
            interrupted.clear();
            if (loseEffect)
                throw QStringLiteral("Missing effect reply");
            return {};
        }
        if (index == 9 && !fn) {
            auto mask = data + QByteArray(14, noLamps ? 0 : char(0xff));
            if (measuredLayout) {
                const auto pages = hex("ffffffffffffffffffff0000feff"
                                       "00000000400f0000000000000000"
                                       "0000000000000000000000000000");
                mask = data + pages.mid(14 * data[1], 14);
            }
            if (missing >= 0 && missing / 112 == data[1])
                mask[2 + (missing / 8) % 14] &= char(~(1 << (missing % 8)));
            return mask;
        }
        if (index == 9 && mode == 3) {
            if ((fn == 1 || fn == 6 || (allowPacked && fn >= 2 && fn <= 5)) && data.size() >= 4 && data.size() <= 16) {
                ++paints;
                const auto packet = data.leftJustified(16, 0);
                reports.append(char(fn) + packet);
                decode(fn, packet);
                if (failOn == fn) {
                    // Even accepted writes may have lost their reply. Keep
                    // this partial buffer separate to detect duplicate IDs
                    // within the next frame and verify it overwrites them.
                    interrupted = pending;
                    pending.clear();
                    throw QStringLiteral("Lost paint reply");
                }
                return {};
            }
            if (fn == 7 && data.isEmpty()) {
                ++commits;
                if (pending.isEmpty())
                    qFatal("Empty frame");
                for (int id : interrupted.keys())
                    if (!pending.contains(id))
                        qFatal("Partial frame reused after interruption");
                interrupted.clear();
                last = pending;
                shown.insert(pending);
                pending.clear();
                if (failOn == 7)
                    throw QStringLiteral("Lost frame end");
                return {};
            }
        }
        qFatal("Unexpected lighting report");
    }
    hidpp::Request transport()
    {
        return [this](int index, int fn, const QByteArray &data) {
            return reply(index, fn, data).leftJustified(16, 0);
        };
    }
};

Lighting settings(QString name, QVariantMap edits = {})
{
    auto values = factory()["values"].toMap();
    edits["pattern"] = name;
    values.insert(edits);
    return lighting(values, keyPalette({}, edits));
}
}

class ZoneTest : public QObject
{
    Q_OBJECT
private slots:
    void regionalLamps()
    {
        auto attachment = samples().first().toMap();
        attachment.insert(QVariantMap{{"instance", "same-node"}, {"verified", true}, {"retryIdentity", true}});
        QVERIFY(keyboardLayoutPending(attachment));
        QMap<QString, int> attempts;
        QCOMPARE(identityRetry({attachment}, attempts), 350);
        attachment.remove("retryIdentity");
        attachment.insert("keyboardLayout", 2);
        QVERIFY(!keyboardLayoutPending(attachment));
        QCOMPARE(identityRetry({attachment}, attempts), 0);
        QVERIFY(!keyboardLayoutPending({{"page", 1}, {"verified", true}}));
        const int code = hidpp::keyboardLayout([](int index, int fn, const QByteArray &data) -> QByteArray {
            if (!index && !fn && data == hex("4540"))
                return hex("0d0000").leftJustified(16, 0);
            if (index == 13 && !fn && data.isEmpty())
                return hex("02").leftJustified(16, 0);
            throw QStringLiteral("Unexpected layout request");
        });
        QCOMPARE(keyLayout(code), KeyLayout::International);
        QCOMPARE(keyLayout(1), KeyLayout::US);
        QVERIFY_THROWS_EXCEPTION(QString, hidpp::keyboardLayout([](int, int, const QByteArray &) {
            return QByteArray(1, 0);
        }));
        for (bool packed : {true, false}) {
            for (auto layout : {KeyLayout::International, KeyLayout::US}) {
                Board board;
                board.allowPacked = packed;
                const bool tall = layout == KeyLayout::International;
                const int lamp = tall ? 47 : 46;
                const int absent = tall ? 46 : 47;
                zone::Session session;
                auto logical = settings("fixed").rest;
                logical[46] = hex("22ccbb");
                logical[37] = hex("ff9271");
                session.display(board.transport(), logical, {}, {.packed = packed, .layout = layout});
                QCOMPARE(board.shown.size(), 92);
                QCOMPARE(board.shown.value(lamp), logical.value(46));
                QCOMPARE(board.shown.value(37), logical.value(37));
                QVERIFY(!board.shown.contains(absent));
                QVERIFY(!board.shown.contains(97));
                logical[46] = hex("004477");
                session.display(board.transport(), logical, {}, {.packed = packed, .layout = layout});
                QCOMPARE(board.last.size(), 1);
                QCOMPARE(board.last.value(lamp), logical.value(46));
                session.restore(board.transport());
                board.missing = lamp;
                QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), logical, {}, {.layout = layout}));
                QCOMPARE(board.claims, 1);
            }
        }
    }

    void gameModeCheckDuringSync()
    {
        const QString id = "keyboard";
        GameModeQueue queue;
        QVariantMap status{{id + "/checking", true}};
        queue.writes.insert(id);
        QVERIFY(!queue.take(true));
        // Another job kept the worker occupied beyond the sync debounce.
        // The sync can be a no-op, so the check still needs its own read.
        queue.checks.insert(id);
        const auto check = queue.take(false);
        QVERIFY(check && check->check && check->id == id);
        queue.report(status, *check, gameMode::State{true, true, {"W"}}, {});
        QVERIFY(!status.contains(id + "/checking"));
        const auto fresh = status;
        const auto sync = queue.take(false);
        QVERIFY(sync && !sync->check && sync->id == id);
        queue.report(status, *sync, {}, {});
        QCOMPARE(status, fresh);
        QVERIFY(!queue.take(false));

        // A check requested when the write is already running stays busy
        // until its own fresh sample, even if the write returns a sample.
        queue.writes.insert(id);
        const auto writing = queue.take(false);
        QVERIFY(writing && !writing->check);
        status[id + "/checking"] = true;
        queue.checks.insert(id);
        queue.report(status, *writing, gameMode::State{}, {});
        QVERIFY(status.value(id + "/checking").toBool());
        const auto pending = queue.take(true);
        QVERIFY(pending && pending->check);
        queue.report(status, *pending, gameMode::State{true, true, {"W"}}, {});
        QCOMPARE(status.value(id + "/switch").toString(), "On");
        QVERIFY(!status.contains(id + "/checking"));
        QVERIFY(!queue.take(false));
    }

    void gameModeReadingsExpire()
    {
        const QString id = "keyboard";
        GameModeQueue queue;
        const GameModeQueue::Request check{id, true};
        // Never let a check or interruption unpause an ambiguous write.
        const QVariantMap initial{{id + "/modeError", "Unconfirmed"}, {"other/checked", "10:20:30"}};
        auto status = initial;
        const gameMode::State locked{true, true, {"W"}};
        queue.report(status, check, locked, {});
        QVERIFY(status.value(id + "/switchLocked").toBool());
        QCOMPARE(status.value(id + "/unavailable").toString(), "W");
        QVERIFY(status.contains(id + "/checked"));
        queue.report(status, check, {}, "No reply");
        QCOMPARE(status.take(id + "/checkError").toString(), "No reply");
        QCOMPARE(status, initial);

        queue.report(status, check, {}, "Disconnected");
        queue.interrupt(status, id);
        QCOMPARE(status, initial);
        queue.report(status, check, locked, {});
        status[id + "/checking"] = true;
        queue.checks.insert(id);
        queue.writes.insert(id);
        queue.interrupt(status, id);
        QCOMPARE(status, initial);
        QVERIFY(!queue.take(false));
        QCOMPARE(gameMode::Transfer{}.completion(false, true, false), gameMode::Transfer::Completion::Ignore);
    }

    void gameModeNotifications()
    {
        for (int flags = 0; flags <= 255; ++flags) {
            for (const int address : {1, 6, 255}) {
                for (const int length : {7, 20}) {
                    QByteArray packet(length, 0);
                    packet[0] = length == 7 ? 0x10 : 0x11;
                    packet[1] = char(address);
                    packet[2] = 0x13;
                    packet[4] = char(flags);
                    const auto event = gameMode::switchEvent(packet, address, 0x13);
                    QVERIFY(event);
                    QCOMPARE(event->active, bool(flags & 1));
                    QCOMPARE(event->locked, bool(flags & 2));
                    QVERIFY(!gameMode::switchEvent(packet, 2, 0x13));
                    QVERIFY(!gameMode::switchEvent(packet, address, 0x14));
                    QVERIFY(!gameMode::switchEvent(packet.chopped(1), address, 0x13));
                    packet[3] = 1; // Reply
                    QVERIFY(!gameMode::switchEvent(packet, address, 0x13));
                    packet[3] = 0x10; // Different event
                    QVERIFY(!gameMode::switchEvent(packet, address, 0x13));
                }
            }
        }
        int fd[2];
        QVERIFY(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fd) == 0);
        const auto cleanup = qScopeGuard([&] { ::close(fd[0]); ::close(fd[1]); });
        const auto send = [&](const char *bytes) {
            const auto packet = hex(bytes);
            QCOMPARE(::write(fd[1], packet.constData(), packet.size()), packet.size());
        };
        GameModeQueue queue;
        const QString id = "keyboard";
        const QVariantMap initial{{id + "/modeError", "Unconfirmed"}, {id + "/modeProfile", "Desktop"}};
        auto state = initial;
        send("10011300010000");
        send("10011300030000");
        send("10011301000000");
        send("10024000000000");
        queue.report(state, {id, true}, gameMode::State{false, false, {"W"}}, {});
        const auto drain = [&] { return queue.drain(state, id, fd[0], 1, 0x13); };
        QVERIFY(drain());
        state[id + "/switchWatch"] = true;
        queue.report(state, {id, false}, gameMode::State{}, {});
        QVERIFY(drain());
        QCOMPARE(state.value(id + "/switch"), "On");
        QVERIFY(state.value(id + "/switchLocked").toBool());
        QCOMPARE(state.value(id + "/unavailable"), "W");
        send("10011300000000");
        send("10014100000000"); // Slot replaced before notification dispatch
        QVERIFY(!drain());
        QVERIFY(!state.take(id + "/checkError").toString().isEmpty());
        QCOMPARE(state, initial);
        queue.report(state, {id, false}, gameMode::State{true, true, {"W"}}, {});
        QCOMPARE(state, initial);
        QVERIFY(!queue.take(false));
    }

    void gameModeWatchLifecycle()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString id(24, 'x'), other(24, 'y');
        Output output(directory.path(), [] {});
        const auto idle = output.state();
        output.perform(id, "watchGameMode", 1);
        QVERIFY(output.needsLockWatch());
        QCOMPARE(output.state(), idle);
        output.setUnlocked(true);
        QVERIFY(output.state().contains(id + "/checking"));
        output.setUnlocked(false);
        QCOMPARE(output.state(), idle);
        output.setUnlocked(true);
        output.perform(other, "watchGameMode", 1);
        output.perform(id, "watchGameMode", 0);
        QVERIFY(output.state().contains(other + "/checking"));
        QVERIFY(!output.state().contains(id + "/checking"));
        output.attachmentChanged(other);
        QVERIFY(output.state().contains(other + "/checking"));
        output.perform(other, "watchGameMode", 0);
        QVERIFY(!output.needsLockWatch());
        QCOMPARE(output.state(), idle);
        output.perform(id, "watchGameMode", 1);
        output.endTrials();
        QVERIFY(!output.needsLockWatch());
        QCOMPARE(output.state(), idle);
    }

    void fnObservationLifetime()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString id(24, 'x'), other(24, 'y');
        Output output(directory.path(), [] {});
        const auto idle = output.state();
        output.perform(id, "watchFn", 1);
        QVERIFY(output.needsLockWatch());
        output.perform(id, "applyFn", 17);
        QCOMPARE(output.state(), idle);
        output.setUnlocked(true);
        QVERIFY(output.state().contains(id + "/fnBusy"));
        output.perform(other, "watchFn", 1);
        output.perform(id, "watchFn", 0);
        QVERIFY(output.state().contains(other + "/fnBusy"));
        QVERIFY(!output.state().contains(id + "/fnBusy"));
        output.setUnlocked(false);
        QCOMPARE(output.state(), idle);
        output.setUnlocked(true);
        output.attachmentChanged(other);
        QVERIFY(output.state().contains(other + "/fnBusy"));
        output.perform(other, "applyFn", 17);
        QVERIFY(output.state().contains(other + "/fnError"));
        output.expireDeviceReadings();
        QCOMPARE(output.state(), idle);
        // A delayed Apply cannot be converted to an unreviewed write.
        output.perform(other, "applyFn", 17);
        QVERIFY(output.state().contains(other + "/fnError"));
        QVERIFY(!output.state().contains(other + "/fnBusy"));
        output.resumeDevice(other);
        QVERIFY(output.state().contains(other + "/fnBusy"));
        QVERIFY(!output.state().contains(other + "/fnError"));
        output.perform(other, "watchFn", 0);
        QVERIFY(!output.needsLockWatch());
        output.perform(other, "applyFn", 17);
        QCOMPARE(output.state(), idle);
        output.perform(id, "watchFn", 1);
        output.endTrials();
        QVERIFY(!output.needsLockWatch());
        QCoreApplication::processEvents();
        QCOMPARE(output.state(), idle);
    }

    void pendingSwitchCheckOnSuspend()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString id(24, 'x');
        bool suspend = true;
        int changes = 0;
        Output output(directory.path(), [&] {
            ++changes;
            // Expire the pending request as soon as it is announced, before
            // worker dispatch. No hardware or saved access is required.
            if (suspend && output.state().contains(id + "/checking")) {
                suspend = false;
                output.expireDeviceReadings();
            }
        });
        const auto before = output.state();
        output.perform(id, "checkGameMode");
        QVERIFY(!suspend);
        QCOMPARE(changes, 2);
        QCOMPARE(output.state(), before);
        output.expireDeviceReadings();
        QCOMPARE(changes, 2);
    }

    void pendingControlsOnHandoff()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString id(24, 'x'), other(24, 'y');
        bool handoff = false, unaffected = false;
        int changes = 0;
        Output output(directory.path(), [&] {
            ++changes;
            if (handoff) {
                handoff = false;
                const auto reading = output.state();
                output.attachmentChanged(other);
                unaffected = output.state() == reading;
                output.attachmentChanged(id);
            }
        });
        const auto before = output.state();
        for (const auto *action : {"readDevice", "checkGameMode"}) {
            handoff = true;
            changes = 0;
            output.perform(id, action);
            QVERIFY(!handoff && unaffected);
            QCOMPARE(changes, 2);
            QCOMPARE(output.state(), before);
        }
    }

    void reportedZones()
    {
        QMap<QByteArray, QByteArray> table{
            {"ffff00", "ff00020000000002"}, {"00ff00", "0000000103"}, {"000000", "00000000"},
            {"000100", "00010001"}, {"000200", "00020016"}, {"01ff00", "0100000202"},
            {"010000", "01000001"}, {"010100", "0101000f"}};
        const hidpp::Request query = [&](int index, int fn, const QByteArray &args) {
            if (index != 8 || fn || !table.contains(args.toHex()))
                QTest::qFail("Unexpected lighting command", __FILE__, __LINE__);
            return QByteArray::fromHex(table.value(args.toHex())).leftJustified(16, 0);
        };
        const auto zones = hidpp::lightingZones(query, 8);
        QCOMPARE(zones.size(), 2);
        QCOMPARE(zones[0].effects, QList<int>({0, 1, 22}));
        QCOMPARE(zones[1].location, 2);
        QCOMPARE(zones[1].effects, QList<int>({1, 15}));
        QVERIFY(hidpp::lightingZones(query, 8, 1).isEmpty());
        table["010100"] = "0001000f"; // Delayed reply from the other zone.
        QVERIFY(hidpp::lightingZones(query, 8).isEmpty());
        table["01ff00"] = "01000002ff";
        QVERIFY(hidpp::lightingZones(query, 8).isEmpty());
        table["ffff00"] = "ff00ff";
        QVERIFY(hidpp::lightingZones(query, 8).isEmpty());
    }

    void synchronizedPresets()
    {
        const auto a = settings("wave", {{"syncLighting", true}, {"period", 2500}});
        const auto b = settings("wave", {{"syncLighting", true}, {"period", 2500}});
        QVERIFY(!zone::effect(a, false));
        QVERIFY(!zone::effect(b, false));
        Effects first(a, 100), second(b, 800);
        for (qint64 time : {1230, 1350, 2180})
            QCOMPARE(first.render(time, {}), second.render(time, {}));
    }
    void parameters()
    {
        auto lights = settings("breathe", {{"baseColor", "#aafb03"}, {"brightness", 40}});
        auto effect = zone::effect(lights, false);
        QVERIFY(effect);
        QCOMPARE(effect->id, 10);
        QCOMPARE(effect->parameters, hex("aafb0313880028000000"));
        QCOMPARE(lights.rest.first(), hex("446401"));
        lights = settings("cycle", {{"period", 2400}, {"brightness", 65}, {"saturation", 50}});
        effect = zone::effect(lights, false);
        QVERIFY(effect);
        QCOMPARE(effect->id, 21);
        QCOMPARE(effect->parameters, hex("00800000000009604100"));
        QCOMPARE(background(lights, 0).first(), hex("a65353"));
        lights.reverse = true;
        QVERIFY(!zone::effect(lights, false));
        lights = settings("wave", {{"period", 2400}, {"brightness", 65}, {"saturation", 50}, {"waveDirection", "left"}});
        effect = zone::effect(lights, false);
        QVERIFY(effect);
        QCOMPARE(effect->id, 22);
        QCOMPARE(effect->parameters, hex("00800000000009604106"));
        lights.direction = WaveDirection::Right;
        QCOMPARE(zone::effect(lights, false)->parameters.back(), char(1));
        lights = settings("wave", {{"saturation", 0}, {"brightness", 50}});
        QCOMPARE(background(lights, 1234).first(), hex("808080"));
        const auto controls = background(lights, 1234);
        for (const auto &lamp : controlLamps())
            QCOMPARE(controls.value(lamp.zone), hex("808080"));
        QCOMPARE(background(lights, 1234), background(lights, 2567));
        QVERIFY(!lights.animated());
        QVERIFY(!zone::effect(lights, false));
        QVERIFY_THROWS_EXCEPTION(QString, settings("cycle", {{"saturation", 101}}));
    }
    void waveDirections()
    {
        const auto colors = [](const QString &name) {
            return background(settings("wave", {{"waveDirection", name}, {"reverse", true}}), 0);
        };
        const std::array names{"right", "down", "out", "in", "left", "up"};
        const std::array codes{1, 2, 3, 8, 6, 7};
        for (size_t i = 0; i < names.size(); ++i) {
            auto lights = settings("wave", {{"waveDirection", names[i]}});
            const auto effect = zone::effect(lights, false);
            QVERIFY(effect);
            QCOMPARE(effect->id, 0x16);
            QCOMPARE(int(effect->parameters.at(9)), codes[i]);
            QCOMPARE(waveName(lights.direction), names[i]);
            QCOMPARE(background(lights, 0), colors(names[i]));
            lights.synchronized = true;
            QVERIFY(!zone::effect(lights, false));
            QCOMPARE(background(lights, lights.period), colors(names[i]));
        }
        // Escape and Pause sit at opposite ends of the same row.
        // The right arrow is directly below Pause.
        const auto down = colors("down"), up = colors("up"), out = colors("out"), in = colors("in");
        QCOMPARE(down.value(38), down.value(69));
        QCOMPARE(down.value(69), up.value(76));
        QVERIFY(down.value(69) != down.value(76));
        QCOMPARE(colors("right").value(38), colors("left").value(69));
        QCOMPARE(out.value(38), out.value(69));
        QCOMPARE(in.value(38), in.value(69));
        QVERIFY(out.value(38) != in.value(38));
        QVERIFY(out.value(38) != out.value(62));
        auto painted = settings("wave", {{"waveDirection", "in"}, {"k:ESCAPE", "#112233"}});
        QCOMPARE(background(painted, 1234).value(38), hex("112233"));
        QVERIFY(!waveDirection("diagonal"));
        QVERIFY_THROWS_EXCEPTION(QString, settings("wave", {{"waveDirection", "diagonal"}}));
    }
    void splitDirections()
    {
        const QJsonObject old{{"k/pattern", "wave"}, {"k/reverse", true}};
        const QJsonObject index{{"profiles", QJsonObject{{"Desktop", old}}}};
        QTemporaryDir root;
        QVERIFY(root.isValid());
        auto edits = readOverrides(root.path(), "Desktop", index);
        QVERIFY(edits);
        QCOMPARE(edits->value("k/waveDirection").toString(), "left");
        QVERIFY(edits->value("k/reverse").toBool());
        QCOMPARE(readOverrides(root.path(), "Desktop", index)->size(), 3);
        const auto id = QStringLiteral("41ef8758-55db-42a3-85d6-d0439dc16fd3");
        auto data = QJsonDocument::fromJson(backupDocument(id, "Desktop", {}, old)).object();
        QCOMPARE(parseBackup(QJsonDocument(data).toJson())["edits"].toObject(), old);
        data["version"] = 1;
        QCOMPARE(parseBackup(QJsonDocument(data).toJson())["edits"].toObject(), *edits);
        QVERIFY(writeOverrides(root.path(), "Desktop", old));
        QCOMPARE(*readOverrides(root.path(), "Desktop", index), old);
        QVERIFY(backupDocument(id, "Desktop", {}, {{"k/waveDirection", "diagonal"}}).isEmpty());
    }
    void reactionStorage()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QJsonObject legacy{{"k/fade", 900}, {"k/restColor", "#112233"}, {"k/echoColor", "#abcdef"},
                                 {"k/reverse", true}, {"other/fade", 1200}};
        const QJsonObject index{{"profiles", QJsonObject{{"Desktop", legacy}}}};
        auto edits = readOverrides(root.path(), "Desktop", index);
        QVERIFY(edits);
        QCOMPARE(edits->value("k/typingRippleFade").toInt(), 900);
        QCOMPARE(edits->value("k/typingRippleRest").toString(), "#112233");
        QCOMPARE(edits->value("k/typingRipplePress").toString(), "#abcdef");
        QCOMPARE(edits->value("other/typingRippleFade").toInt(), 1200);
        QVERIFY(!edits->contains("other/typingRippleRest"));
        QCOMPARE(edits->value("k/waveDirection").toString(), "left");

        const auto id = QStringLiteral("41ef8758-55db-42a3-85d6-d0439dc16fd3");
        auto backup = QJsonDocument::fromJson(backupDocument(id, "Desktop", {}, legacy)).object();
        backup["version"] = 1;
        QCOMPARE(parseBackup(QJsonDocument(backup).toJson())["edits"].toObject(), *edits);
        backup["version"] = 2;
        edits->remove("k/waveDirection");
        QCOMPARE(parseBackup(QJsonDocument(backup).toJson())["edits"].toObject(), *edits);
        // A cleared Ripple value must not be re-created from Echo after reload.
        QVERIFY(writeOverrides(root.path(), "Desktop", legacy));
        QCOMPARE(*readOverrides(root.path(), "Desktop", index), legacy);
        QCOMPARE(parseBackup(backupDocument(id, "Desktop", {}, legacy))["edits"].toObject(), legacy);
        QVERIFY(backupDocument(id, "Desktop", {}, {{"k/typingRippleFade", 199}}).isEmpty());
        QVERIFY(backupDocument(id, "Desktop", {}, {{"k/typingRipplePress", "blue"}}).isEmpty());
    }

    void reactionSettings()
    {
        QVariantMap edits{{"typing", "echo"}, {"fade", 900}, {"restColor", "#112233"}, {"echoColor", "#abcdef"},
                          {"typingRippleFade", 2300}, {"typingRippleRest", "#123456"}, {"typingRipplePress", "#ff8855"}};
        const auto &key = keyboard().first();
        const auto echo = settings("fixed", edits);
        QCOMPARE(echo.fade, 900);
        QCOMPARE(echo.rest.value(key.zone), hex("112233"));
        QCOMPARE(echo.accent, hex("abcdef"));
        edits["typing"] = "ripple";
        const auto wave = settings("fixed", edits);
        QCOMPARE(wave.fade, 2300);
        QCOMPARE(wave.rest.value(key.zone), hex("123456"));
        QCOMPARE(wave.accent, hex("ff8855"));
        Effects fx(wave);
        QVERIFY(fx.keyEvent(key.input, 1, 100));
        QCOMPARE(fx.render(100).value(key.zone), wave.accent);
        fx.render(1100);
        QVERIFY(fx.running());
        QCOMPARE(fx.render(2400), wave.rest);
        QVERIFY(!fx.running());
        edits["fade"] = 5000;
        edits["echoColor"] = "#ff0000";
        edits["restColor"] = "#ff0000";
        QVERIFY(settings("fixed", edits) == wave);
        const auto firmware = settings("keyboardRipple", edits);
        QCOMPARE(firmware.period, 20);
        QCOMPARE(firmware.fade, 2300);
        QCOMPARE(firmware.accent, wave.accent);
        edits["typing"] = "off";
        QVERIFY(settings("fixed", edits) == settings("fixed"));
        const auto palette = keyPalette({{"typingRippleFade", 700}},
                                        {{"restColor", "#001122"}, {"typing", "ripple"}});
        QCOMPARE(palette["background"].toString(), "#00ffff");
        QCOMPARE(palette["typingRipplePress"].toString(), "#ff0000");
        QCOMPARE(palette["echoColor"].toString(), "#00ffff");
        const auto upper = keyPalette({{"restColor", "#00FFFF"}}, {{"typingRippleRest", "#00FfFf"}});
        QCOMPARE(upper["echoColor"].toString(), "#ff0000");
        QCOMPARE(upper["typingRipplePress"].toString(), "#ff0000");
    }

    void effectPeriods()
    {
        // Ordinary effects share a period. Their 16-bit protocol field
        // moves between Breathing and the two spectrum formats.
        const auto id = QStringLiteral("41ef8758-55db-42a3-85d6-d0439dc16fd3");
        for (const auto pattern : {"breathe", "wave", "cycle"}) {
            for (const int ms : {100, 350, 1000, 5000, 10000, 10100, 20000}) {
                const auto lights = settings(pattern, {{"period", ms}, {"baseColor", "#822334"}});
                QCOMPARE(lights.period, ms);
                const auto request = zone::effect(lights, false);
                QVERIFY(request);
                const auto packet = QByteArray(1, char(request->id)) + request->parameters;
                const int offset = lights.pattern == "breathe" ? 4 : 7;
                QCOMPARE(quint8(packet.at(offset)), ms >> 8);
                QCOMPARE(quint8(packet.at(offset + 1)), ms & 255);
                const auto fields = hidpp::slotBackground(packet);
                QCOMPARE(fields.value("period").toInt(), ms);
                QCOMPARE(fields.value("pattern").toString(), lights.pattern);
                QCOMPARE(background(lights, 0), background(lights, ms));
                QVERIFY(background(lights, 0) != background(lights, ms / 2));
                const QJsonObject stored{{"k/period", ms}};
                QCOMPARE(parseBackup(backupDocument(id, "Desktop", {}, stored))["edits"].toObject(), stored);
            }
        }
        for (const int ms : {99, 20001}) {
            QVERIFY_THROWS_EXCEPTION(QString, settings("cycle", {{"period", ms}}));
            QVERIFY(backupDocument(id, "Desktop", {}, {{"k/period", ms}}).isEmpty());
        }
        QVERIFY(hidpp::slotBackground(hex("160080000000004e216406")).isEmpty());
        QVERIFY_THROWS_EXCEPTION(QString, settings("starlight", {{"starPeriod", 10001}}));
        QVERIFY_THROWS_EXCEPTION(QString, settings("fixed", {{"typing", "echo"}, {"fade", 10001}}));
        QCOMPARE(settings("starlight", {{"period", 20000}, {"starPeriod", 500}}).period, 500);
        QCOMPARE(settings("keyboardRipple", {{"period", 20000}}).period, 20);
    }

    void keyboardRipple()
    {
        const auto lights = settings("keyboardRipple");
        QVERIFY(!lights.animated());
        QCOMPARE(lights.rest.first(), hex("5e5e5e"));
        QCOMPARE(background(lights, 1234), lights.rest);
        QVERIFY(!zone::effect(lights, false));
        const auto request = zone::effect(lights, false, true);
        QVERIFY(request);
        QCOMPARE(request->id, 23);
        QCOMPARE(request->parameters, hex("5e5e5eff000000140000"));

        // Agent reference with a 50% brightness multiplier. The two
        // software timers and direction have no effect on this command.
        const auto custom = settings("keyboardRipple", {{"rippleColor", "#41772f"}, {"ripplePeriod", 200},
            {"saturation", 39}, {"brightness", 50}, {"period", 1000}, {"fade", 4000}, {"reverse", true}});
        QCOMPARE(custom.rest.first(), hex("203b17"));
        QCOMPARE(zone::effect(custom, false, true)->parameters, hex("203b1763000000c80000"));
        auto exact = custom;
        exact.saturation = 100;
        QCOMPARE(zone::effect(exact, false, true)->parameters, hex("203b1764000000c80000"));
        for (int value : {1, 201})
            QVERIFY_THROWS_EXCEPTION(QString, settings("keyboardRipple", {{"ripplePeriod", value}}));
        QCOMPARE(settings("keyboardRipple", {{"ripplePeriod", 2}}).period, 2);

        Board board;
        zone::Session session;
        QVERIFY(session.display(board.transport(), lights.rest, request));
        QCOMPARE(board.commands.last(), hex("00055e5e5eff00000014000001"));
        QCOMPARE(board.commits, 0);
        QVERIFY(!session.display(board.transport(), lights.rest, zone::effect(lights, false, false)));
        QCOMPARE(board.commits, 1);
        QVERIFY(session.display(board.transport(), lights.rest, request));
        QCOMPARE(board.commands.size(), 3);
        session.restore(board.transport());
        QCOMPARE(board.mode, 0);
        board.ids = hex("00010a1516");
        QVERIFY(!session.display(board.transport(), lights.rest, request));
        QCOMPARE(board.shown, lights.rest);
        session.restore(board.transport());
    }
    void overlays()
    {
        for (const auto &name : {"breathe", "wave", "cycle", "keyboardRipple"}) {
            QVERIFY(!zone::effect(settings(name), true, true));
            for (const auto &edits : QList<QVariantMap>{{{"typing", "echo"}}, {{"typing", "ripple"}},
                        {{"k:A", "#ffffff"}}, {{"g:0", "#ffffff"}}, {{"brightness", 0}}})
                QVERIFY(!zone::effect(settings(name, edits), false, true));
            auto lights = settings(name);
            lights.saving = true;
            QVERIFY(!zone::effect(lights, false, true));
        }
        for (const auto &name : {"off", "fixed", "dual", "scanner", "starlight", "audio", "screen"})
            QVERIFY(!zone::effect(settings(name), false));
    }
    void handoff()
    {
        Board board;
        board.allowPacked = true;
        board.ids = hex("00011615170a");
        zone::Session session;
        Effects effects(settings("wave"));
        const auto display = [&](int now, bool game = false) {
            cs::Match match;
            match.connected = game;
            const auto frame = effects.render(now, match);
            return session.display(board.transport(), frame, zone::effect(effects.settings(), game || effects.flashing(now)),
                                   {.packed = true});
        };
        QVERIFY(display(0));
        QCOMPARE(board.commands, QList<QByteArray>{hex("000200ff000000001388640101")});
        const int reads = board.samples;
        QVERIFY(display(1250));
        QCOMPARE(board.commands.size(), 1);
        QCOMPARE(board.samples, reads);
        QCOMPARE(board.paints, 0);
        effects.damage(1300);
        QVERIFY(!display(1400));
        QCOMPARE(board.commits, 1);
        QCOMPARE(board.commands.last(), hex("00010000000000000000000001"));
        QVERIFY(!display(1600));
        QCOMPARE(board.commits, 2);
        QVERIFY(display(1300 + damageDuration));
        QVERIFY(!display(3000, true));
        QCOMPARE(board.commits, 3);
        QVERIFY(display(4000));
        QCOMPARE(board.claims, 1);
        QCOMPARE(board.commands.size(), 5);
        session.restore(board.transport());
        session.restore(board.transport());
        QCOMPARE(board.releases, 1);
        QCOMPARE(board.mode, 0);
    }
    void wake()
    {
        Board board;
        board.allowPacked = true;
        zone::Session session;
        const auto frame = settings("fixed").rest;
        auto display = [&](bool redraw, const std::optional<zone::Effect> &pattern = {}) {
            return session.display(board.transport(), frame, pattern, {.refresh = true, .packed = true, .redraw = redraw});
        };
        QVERIFY(!display(false));
        const auto first = board.shown;
        QVERIFY(!first.isEmpty());
        QVERIFY(!display(false));
        QCOMPARE(board.commits, 1);
        board.shown.clear();
        QVERIFY(!display(true));
        QCOMPARE(board.shown, first);
        QCOMPARE(board.commits, 2);
        const auto wave = zone::effect(settings("wave"), false);
        QVERIFY(display(false, wave));
        const auto count = board.commands.size();
        QVERIFY(display(false, wave));
        QCOMPARE(board.commands.size(), count);
        QVERIFY(display(true, wave));
        QCOMPARE(board.commands.size(), count + 1);
        QCOMPARE(board.claims, 1);
        board.identity[1] ^= 1;
        QVERIFY_THROWS_EXCEPTION(QString, display(true, wave));
        QCOMPARE(board.commands.size(), count + 1);
    }
    void firstFrame()
    {
        // A whole-zone fill would light the five deliberately dark
        // controls until the first per-key commit, or blink all keys off.
        for (bool packed : {false, true}) {
            Board board;
            board.allowPacked = packed;
            zone::Session session;
            Frame frame = settings("fixed").rest;
            for (auto &color : frame) color = hex("3567bc");
            for (const auto &lamp : controlLamps())
                frame[lamp.zone] = hex("000000");
            session.display(board.transport(), frame, {}, {.packed = packed});
            QVERIFY(board.commands.isEmpty());
            QCOMPARE(board.commits, 1);
            QCOMPARE(board.last, frame);
            QCOMPARE(board.shown, frame);
            session.display(board.transport(), frame, {}, {.refresh = true, .packed = packed});
            QCOMPARE(board.commits, 1);
            for (auto &color : frame) color = hex("000000");
            session.display(board.transport(), frame, {}, {.packed = packed, .wake = true});
            QVERIFY(board.commands.isEmpty());
            QCOMPARE(board.commits, 2);
            QCOMPARE(board.shown, frame);
        }
    }
    void receiverReplug()
    {
        const auto lights = settings("fixed", {{"typing", "echo"}, {"restColor", "#112233"},
                                                {"echoColor", "#aabbcc"}});
        Board board;
        // Unplugging the receiver retires the old session without being
        // able to send release. The keyboard itself stays powered.
        {
            zone::Session before;
            before.display(board.transport(), lights.rest, {});
        }
        QCOMPARE(board.mode, 3);
        for (int i = 0; i < 2; ++i) {
            zone::Session after;
            board.shown.clear();
            after.display(board.transport(), lights.rest, {}, {.refresh = true, .resumeRadio = true});
            QCOMPARE(board.claims, 1);
            QCOMPARE(board.shown, lights.rest);
            Effects effects(lights);
            const auto &key = keyboard().first();
            QVERIFY(effects.keyEvent(key.input, 1, 100));
            after.display(board.transport(), effects.render(100), {});
            QCOMPARE(board.shown.value(key.zone), lights.accent);
            QCOMPARE(board.commits, 3 + 2 * i);
            QVERIFY(board.commands.isEmpty());
            if (i == 1) QVERIFY(after.restore(board.transport()));
        }
        QCOMPARE(board.releases, 1);
        QCOMPARE(board.mode, 0);
        for (int flags : {0, 3, 5, 7}) {
            Board other;
            other.mode = 3;
            other.events = flags;
            if (!flags) other.lampVersion = 1;
            zone::Session session;
            QVERIFY_THROWS_EXCEPTION(QString, session.display(other.transport(), lights.rest, {},
                {.refresh = true, .resumeRadio = true}));
            QVERIFY(!session.restore(other.transport()));
            QCOMPARE(other.claims + other.releases + other.paints, 0);
        }
    }
    void radioSleep()
    {
        const auto frame = settings("fixed").rest;
        for (bool retained : {true, false}) {
            Board board;
            zone::Session session;
            QVERIFY(!session.suspend());
            QVERIFY(!session.display(board.transport(), frame, {}));
            QVERIFY(session.suspend());
            QVERIFY(session.suspend()); // Still asleep at the delayed retry.
            QVERIFY(!session.acquired());
            QVERIFY(!session.unchanged(frame));
            board.shown.clear();
            if (!retained)
                board.mode = 0;
            QVERIFY(!session.display(board.transport(), frame, {}));
            QCOMPARE(board.claims, retained ? 1 : 2);
            QCOMPARE(board.shown, frame);
            session.restore(board.transport());
            QCOMPARE(board.releases, 1);
        }

        Board board;
        zone::Session session;
        QVERIFY(!session.display(board.transport(), frame, {}));
        QVERIFY(session.suspend());
        const auto commits = board.commits;
        board.identity[1] ^= 1;
        QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), frame, {}));
        session.restore(board.transport());
        QCOMPARE(board.releases, 0);
        // Stop while offline forgets ownership even if the old unit returns.
        board.identity[1] ^= 1;
        QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), frame, {}));
        QCOMPARE(board.claims, 1);
        QCOMPARE(board.commits, commits);
    }
    void fallback()
    {
        const auto lights = settings("cycle");
        const auto frame = background(lights, 0);
        for (int i = 0; i < 5; ++i) {
            Board board;
            if (i == 1) board.version = 2;
            if (i == 2) board.ids = hex("00010a1617");
            if (i == 3) board.brokenTable = true;
            if (i == 4) board.ids = hex("00010a151615");
            zone::Session session;
            QVERIFY(!session.display(board.transport(), frame, zone::effect(lights, i == 0)));
            QCOMPARE(board.commits, 1);
            QCOMPARE(board.commands.size(), i == 1 ? 1 : 0);
            QVERIFY(session.unchanged(frame));
            if (i < 2) QCOMPARE(board.samples, 1);
            session.restore(board.transport());
            QCOMPARE(board.mode, 0);
        }
    }
    void referencePackets()
    {
        // Synthetic frames encoded by G HUB's Windows 8081 selector. The
        // first byte is the function, followed by the 16-byte payload.
        const auto check = [](const Frame &frame, const char *expected, const Frame &previous = {}) {
            Board board;
            board.allowPacked = true;
            zone::Session session;
            if (!previous.isEmpty())
                session.display(board.transport(), previous, {}, {.packed = true});
            board.reports.clear();
            session.display(board.transport(), frame, {}, {.packed = true});
            QCOMPARE(board.shown, frame);
            QCOMPARE(board.reports.size(), 1);
            for (const auto &report : board.reports)
                QCOMPARE(report.toHex(), QByteArray(expected));
            session.restore(board.transport());
        };
        Frame frame;
        for (int i = 0; i < 4; ++i)
            frame[10+i] = QByteArray(1, char(111+i)) + char(124+i) + char(142+i);
        check(frame, "010a6f7c8e0b707d8f0c717e900d727f91");
        frame[14] = hex("738092");
        check(frame, "020a6f7c8e707d8f717e90727f91738092");
        frame.clear();
        for (int i = 0; i < 13; ++i)
            frame[10 + 2*i] = hex("2d5464");
        check(frame, "062d54640a0c0e10121416181a1c1e2022");
        frame.clear();
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                frame[10 + 5*i + j] = QByteArray(1, char(20+i)) + char(30+i) + char(40+i);
        check(frame, "050a0c141e280f11151f29141616202a00");
        const auto deltas = [&](const QList<int> &channels, const char *expected) {
            Frame previous, next;
            for (int n = 0; n < channels.size(); ++n) {
                previous[20 + n/3] += char(100);
                next[20 + n/3] += char(100 + channels[n]);
            }
            check(next, expected, previous);
        };
        deltas({1,2,3, -1,-2,-3, 15,0,-16, -6,5,4, 0,1,2, 9,8,7, 13,-7,4, -11,10,7},
               "03140887ff75e0868a40044941db925547");
        deltas({1,2,3, -1,-2,-3, 7,0,-8, -6,5,4, 0,1,2, 1,2,3, -1,-2,-3, 7,0,-8, -6,5,4, 0,1,2},
               "0414123fed708a54012123fed708a54012");
    }

    void controlLights()
    {
        const auto lights = settings("fixed", {{"typing", "echo"}, {"restColor", "#328963"},
                                               {"echoColor", "#00ffff"}, {"k:F4", "#080910"}});
        const std::array<int, 5> order{150, 155, 152, 154, 153};
        for (size_t i = 0; i < order.size(); ++i)
            QCOMPARE(controlLamps()[i].zone, order[i]);
        QCOMPARE(keyboard().size(), 87);
        QCOMPARE(lamps().size(), 92);
        Effects fx(lights);
        auto rest = fx.render(0);
        QCOMPARE(rest.size(), 92);
        QCOMPARE(rest.value(58), hex("080910"));
        QVERIFY(fx.keyEvent(keyboard()[4].input, 1, 0));
        auto held = fx.render(50);
        QCOMPARE(held.value(58), lights.accent);
        for (int id : order) {
            QCOMPARE(rest.value(id), hex("328963"));
            QCOMPARE(held.value(id), rest.value(id));
        }
        QVERIFY(!fx.keyEvent(0, 1, 100));
        for (const auto &button : controlLamps()) {
            if (!button.input)
                continue;
            Effects active(lights);
            QVERIFY(active.keyEvent(button.input, 1, 100));
            auto expected = rest;
            expected[button.zone] = lights.accent;
            QCOMPARE(active.render(8000), expected);
            QVERIFY(active.keyEvent(button.input, 0, 8000));
            QCOMPARE(active.render(12000), rest);
        }
        for (bool packed : {false, true}) {
            Board board;
            board.allowPacked = packed;
            board.measuredLayout = true;
            zone::Session session;
            session.display(board.transport(), rest, {}, {.packed = packed});
            QCOMPARE(board.shown, rest);
            session.display(board.transport(), held, {}, {.packed = packed});
            QCOMPARE(board.last.size(), 1);
            QCOMPARE(board.last.value(58), lights.accent);
            QVERIFY(session.unchanged(held));
            auto recolored = held;
            const auto dim = settings("fixed", {{"baseColor", "#517283"}, {"brightness", 50}});
            for (int id : order)
                recolored[id] = dim.rest.value(id);
            session.display(board.transport(), recolored, {}, {.packed = packed});
            QCOMPARE(board.last.size(), 5);
            for (int id : order)
                QCOMPARE(board.last.value(id), hex("293942"));
            board.missing = 154;
            session.display(board.transport(), rest, {}, {.packed = packed, .wake = true});
            // The simulator remembers the old bulb. Check exactly what
            // crossed the wire for the newly advertised set of lamps.
            auto supported = rest;
            supported.remove(154);
            QCOMPARE(board.last, supported);
            QVERIFY(board.commands.isEmpty());
            QVERIFY(session.unchanged(rest));
            board.missing = -1;
            session.display(board.transport(), rest, {}, {.packed = packed, .wake = true});
            QCOMPARE(board.shown, rest);
            board.lampVersion = 1;
            session.display(board.transport(), rest, {}, {.packed = packed, .wake = true});
            QCOMPARE(board.shown.size(), 87);
            for (const auto &key : keyboard())
                QCOMPARE(board.shown.value(key.zone), lights.rest.value(key.zone));
            session.restore(board.transport());
        }
        for (const auto *name : {"breathe", "wave", "cycle", "scanner", "dual", "off"}) {
            const auto pattern = settings(name, {{"waveDirection", "right"}});
            auto frame = background(pattern, 1358);
            const std::array<int, 5> neighbors{58, 63, 64, 65, 66};
            for (size_t i = 0; i < order.size(); ++i)
                QCOMPARE(frame.value(order[i]), frame.value(neighbors[i]));
        }
    }

    void echoPress()
    {
        // One lamp in the G HUB Echo renderer. The color reaches white
        // halfway through the default cyan-to-red fade.
        const auto lights = settings("fixed", {{"typing", "echo"}, {"restColor", "#ff0000"},
                                                {"echoColor", "#00ffff"}, {"fade", 4000}});
        const auto &a = keyboard()[0], &b = keyboard()[1];
        Effects fx(lights);
        QVERIFY(!fx.keyEvent(a.input, 0, 0));
        QVERIFY(fx.keyEvent(a.input, 1, 0));
        QVERIFY(!fx.keyEvent(a.input, 1, 1));
        QVERIFY(!fx.keyEvent(a.input, 2, 10));
        QVERIFY(fx.keyEvent(b.input, 1, 500));
        QCOMPARE(fx.render(9001)[a.zone], hex("00ffff"));
        QCOMPARE(fx.nextFrame(9001), 0);
        QVERIFY(fx.keyEvent(a.input, 0, 10000));
        QVERIFY(!fx.keyEvent(a.input, 0, 10001));
        QCOMPARE(fx.nextFrame(10000), 10033);
        QCOMPARE(fx.render(11000)[a.zone], hex("54ffff"));
        QCOMPARE(fx.render(12000)[a.zone], hex("ffffff"));
        QCOMPARE(fx.render(13000)[a.zone], hex("ff5454"));
        QCOMPARE(fx.render(14000)[a.zone], hex("ff0000"));
        QCOMPARE(fx.render(14000)[b.zone], lights.accent);
        QCOMPARE(fx.nextFrame(14000), 0);
        QVERIFY(fx.keyEvent(b.input, 0, 14000));
        QCOMPARE(fx.render(16000)[b.zone], hex("ffffff"));
        QVERIFY(fx.keyEvent(b.input, 1, 16001));
        QCOMPARE(fx.render(19000)[b.zone], lights.accent);
        QVERIFY(!fx.running());
        fx.clearTyping();
        QVERIFY(!fx.keyEvent(b.input, 0, 20000));
        QCOMPARE(fx.render(20000), lights.rest);
        using RGB = std::array<int, 3>;
        QCOMPARE(pulseColor({35, 69, 103}, {25, 221, 136}, .5f), (RGB{33, 162, 132}));
        QCOMPARE(pulseColor({34, 34, 34}, {238, 238, 238}, .5f), (RGB{136, 136, 136}));
    }
    void liveEdits()
    {
        const auto &a = keyboard()[0], &b = keyboard()[1];
        auto lights = settings("fixed", {{"typing", "echo"}, {"restColor", "#ff0000"},
                                          {"echoColor", "#00ffff"}, {"fade", 4000}});
        Effects fx(lights);
        QVERIFY(fx.keyEvent(a.input, 1, 10));
        QVERIFY(fx.keyEvent(b.input, 1, 20));
        QVERIFY(fx.keyEvent(b.input, 0, 30));
        // The worker may already have taken a snapshot when a release
        // arrives. Only the live state may decide if that lamp is held.
        const auto snapshot = fx;
        QVERIFY(fx.keyEvent(a.input, 0, 1030));
        lights.game.health = !lights.game.health;
        auto write = snapshot.withSettings(lights, 0);
        QCOMPARE(write.render(2030)[a.zone], lights.accent);
        QCOMPARE(write.render(2030)[b.zone], hex("ffffff"));
        fx = fx.withSettings(lights, 0);
        QCOMPARE(fx.render(2030)[a.zone], hex("54ffff"));
        QCOMPARE(fx.render(5030), lights.rest);
        QCOMPARE(fx.nextFrame(5030), 0);

        lights.accent = hex("00ff00");
        lights.fade = 700;
        fx = snapshot.withSettings(lights, 0);
        QCOMPARE(fx.render(2030)[a.zone], lights.accent);
        QCOMPARE(fx.nextFrame(2030), 0);
        QVERIFY(fx.keyEvent(a.input, 0, 2040));
        QCOMPARE(fx.render(2740), lights.rest);
        auto paused = lights;
        paused.saving = true;
        auto muted = snapshot.withSettings(paused, 0).withSettings(lights, 0);
        QCOMPARE(muted.render(3000), lights.rest);
        QVERIFY(!muted.keyEvent(a.input, 0, 3001));
        lights.mode = "ripple";
        fx = snapshot.withSettings(lights, 0);
        QCOMPARE(fx.render(100), lights.rest);
        QVERIFY(fx.keyEvent(a.input, 1, 100));
        lights.game.smooth = !lights.game.smooth;
        auto updated = fx.withSettings(lights, 0);
        QCOMPARE(updated.render(100)[a.zone], lights.accent);
        QCOMPARE(updated.render(220), fx.render(220));
        QCOMPARE(updated.render(800), lights.rest);
        updated.damage(900);
        auto flash = updated.withSettings(lights, 0);
        QVERIFY(flash.flashing(1000));
        QCOMPARE(flash.render(1050), updated.render(1050));
        QVERIFY(!flash.withSettings(settings("off"), 0).flashing(1050));
    }
    void starlightLamp()
    {
        auto lights = settings("starlight");
        // Isolate one unpainted LED. Waiting counts toward the quota,
        // and the resident can sleep until the first fade is due.
        const int id = lights.starZones.first();
        lights.starZones = {id};
        Effects fx(lights);
        QCOMPARE(fx.render(0), lights.rest);
        const auto start = fx.nextFrame(0);
        QVERIFY(start > 33 && start < 5000);
        QCOMPARE(fx.render(start - 1), lights.rest);
        QCOMPARE(fx.nextFrame(start - 1), start);
        // The two one-second ramps below come from G HUB's star renderer.
        QCOMPARE(fx.render(start)[id], hex("0000ff"));
        QCOMPARE(fx.render(start + 250)[id], hex("5454ff"));
        auto edited = lights;
        edited.game.health = !edited.game.health;
        fx = fx.withSettings(edited, 0);
        QCOMPARE(fx.nextFrame(start + 250), start + 283);
        QCOMPARE(fx.render(start + 500)[id], hex("ffffff"));
        QCOMPARE(fx.render(start + 750)[id], hex("ffff54"));
        QCOMPARE(fx.render(start + 1000)[id], hex("ffff00"));
        QCOMPARE(fx.render(start + 1500)[id], hex("ffffff"));
        QCOMPARE(fx.render(start + 2000), lights.rest);
        // Reservations retain their own start times but share a frame.
        Effects many(settings("starlight"));
        for (int now = 0; now < 12000; now += 33) {
            if (many.render(now) != many.settings().rest)
                QCOMPARE(many.nextFrame(now), now + 33);
        }
        Effects late(lights);
        late.render(0);
        QCOMPARE(late.render(start + 1250)[id], hex("ffff00"));
        QCOMPARE(late.render(start + 1750)[id], hex("ffffff"));
        QCOMPARE(late.render(start + 2250), lights.rest);
    }

    void replay()
    {
        Board basic, packed;
        packed.allowPacked = true;
        zone::Session standard, optimized;
        Frame previous;
        const auto check = [&](const Frame &frame) {
            const int commits = packed.commits;
            basic.reports.clear();
            packed.reports.clear();
            Frame changed;
            for (auto it = frame.cbegin(); it != frame.cend(); ++it)
                if (previous.value(it.key()) != it.value())
                    changed[it.key()] = it.value();
            standard.display(basic.transport(), frame, {});
            optimized.display(packed.transport(), frame, {}, {.packed = true});
            QCOMPARE(packed.shown, frame);
            QCOMPARE(basic.shown, frame);
            QCOMPARE(packed.commits, commits + (changed.isEmpty() ? 0 : 1));
            if (!changed.isEmpty())
                QCOMPARE(packed.last, changed);
            QVERIFY(packed.reports.size() <= basic.reports.size());
            previous = frame;
        };

        for (auto name : {"wave", "cycle", "starlight", "breathe", "scanner", "dual"}) {
            Effects effects(settings(name, {{"typing", "echo"}, {"k:A", "#123456"}, {"k:F1", "#654321"}}));
            for (int now = 0; now < 3000; now += 33) {
                if (now == 330)
                    effects.damage(now);
                if (now == 1650)
                    QVERIFY(effects.keyEvent(keyboard().first().input, 1, now));
                if (now == 1815)
                    QVERIFY(effects.keyEvent(keyboard().first().input, 0, now));
                const auto frame = effects.render(now);
                check(frame);
                check(frame);
            }
        }
        QVERIFY(packed.paints < basic.paints);
        std::minstd_rand gen(1234);
        auto frame = previous;
        for (int i = 0; i < 240; ++i) {
            for (auto &rgb : frame) {
                if (gen() % 5 < unsigned(i % 5))
                    continue;
                if (i % 3 == 0)
                    rgb = QByteArray(3, char(gen() % 4));
                else
                    for (auto &c : rgb)
                        c = char(quint8(c) + int(gen() % 33) - 16);
            }
            check(frame);
        }
        optimized.restore(packed.transport());
        standard.restore(basic.transport());
    }

    void boundsAndVersions()
    {
        const auto frame = settings("wave").rest;
        Frame keysOnly;
        for (const auto &key : keyboard())
            keysOnly.insert(key.zone, frame.value(key.zone));
        for (int alternate = 0; alternate < 2; ++alternate) {
            Board board;
            if (alternate)
                board.version = 2;
            else
                board.lampVersion = 1;
            zone::Session session;
            session.display(board.transport(), frame, {}, {.packed = true});
            // Neither older feature pair has a verified control bank.
            QCOMPARE(board.shown, keysOnly);
            QVERIFY(session.unchanged(frame));
            const int writes = board.paints;
            auto controlsOnly = frame;
            controlsOnly[150] = hex("fa7500");
            session.display(board.transport(), controlsOnly, {}, {.packed = true});
            QVERIFY(session.unchanged(controlsOnly));
            QCOMPARE(board.paints, writes);
            QCOMPARE(board.shown, keysOnly);
            session.restore(board.transport());
        }
        Board board;
        board.allowPacked = true;
        board.missing = 112;
        zone::Session session;
        Frame sparse{{1, hex("010203")}, {111, hex("010203")}, {113, hex("010203")}, {255, hex("010203")}};
        session.display(board.transport(), sparse, {}, {.packed = true});
        QCOMPARE(board.shown, sparse);
        const int writes = board.paints;
        for (int id : {-1, 0, 112, 256}) {
            auto invalid = sparse;
            invalid[id] = hex("456789");
            QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), invalid, {}, {.packed = true}));
        }
        sparse[1] = "bad size";
        QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), sparse, {}));
        QCOMPARE(board.paints, writes);
        session.restore(board.transport());
    }

    void lostFrame()
    {
        for (int failure : {4, 7}) {
            Board board;
            board.allowPacked = true;
            zone::Session session;
            Frame before, after;
            for (int i = 1; i <= 10; ++i) {
                before[i] = QByteArray(3, char(40 + i));
                after[i] = QByteArray(3, char(45 + i));
            }
            session.display(board.transport(), before, {}, {.packed = true});
            board.failOn = failure;
            QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), after, {}, {.packed = true}));
            QCOMPARE(session.pendingCommand(), zone::Session::Pending::Delta);
            QVERIFY(!session.unchanged(before));
            QVERIFY(!session.suspend());
            const int writes = board.paints;
            QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), after, {}, {.packed = true}));
            QCOMPARE(board.paints, writes);
            QVERIFY(session.restore(board.transport()));
            board.failOn = 0;
            board.reports.clear();
            session.display(board.transport(), after, {}, {.packed = true});
            for (const auto &data : board.reports)
                QVERIFY(data[0] != 3 && data[0] != 4);
            QCOMPARE(board.shown, after);
            session.restore(board.transport());
        }
    }

    void lostProfileFrame()
    {
        const auto desktop = settings("fixed").rest;
        auto game = desktop;
        game.first() = hex("aa0033");
        for (int failure : {1, 7}) {
            Board board;
            zone::Session session;
            session.display(board.transport(), desktop, {});
            board.failOn = failure;
            QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), game, {}, {.refresh = true}));
            QCOMPARE(session.pendingCommand(), zone::Session::Pending::Delta);
            QVERIFY(session.restore(board.transport()));
            QCOMPARE(board.releases, 1);

            // Focus returned to Desktop while the old update was in flight.
            // Rebuild the entire current frame even if the game color landed.
            board.failOn = 0;
            session.display(board.transport(), desktop, {}, {.refresh = true});
            QCOMPARE(board.claims, 2);
            QCOMPARE(board.last, desktop);
            QCOMPARE(board.shown, desktop);
            QVERIFY(session.restore(board.transport()));
        }
    }

    void frameRelease()
    {
        using Pending = zone::Session::Pending;
        const auto baseline = settings("fixed").rest;
        auto next = baseline;
        next.first() = hex("aa0033");
        for (int change : {0, 1, 2, 3, 4, 5}) {
            Board board;
            zone::Session session;
            if (change != 0)
                session.display(board.transport(), baseline, {});
            board.failOn = 7;
            QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), next, {}));
            QCOMPARE(session.pendingCommand(), change ? Pending::Delta : Pending::Colors);
            QVERIFY(!session.suspend(zone::Session::Loss::SilentRead));
            if (change == 1)
                board.mode = 0;
            if (change == 2)
                ++board.events;
            if (change == 3)
                board.identity[1] = 0;
            board.loseRelease = change == 4;
            if (change == 2 || change == 3 || change == 4)
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(board.transport()));
            else
                QCOMPARE(session.restore(board.transport()), change != 1);
            if (change == 4) {
                QCOMPARE(session.pendingCommand(), Pending::Release);
                QVERIFY(!session.restore(board.transport()));
            }
            QCOMPARE(board.releases, change == 0 || change >= 4 ? 1 : 0);
            QCOMPARE(board.claims, 1);
        }
    }

    void quietKeyboard()
    {
        const auto desktop = settings("fixed").rest;
        auto game = desktop;
        for (auto &rgb : game)
            rgb = hex("aa0033");
        for (bool stop : {false, true}) {
            Board board;
            zone::Session session;
            const hidpp::Request silent = [](int, int, const QByteArray &) -> QByteArray {
                throw QStringLiteral("No reply");
            };
            // A saved lighting preference can also meet a sleeping keyboard at login.
            QVERIFY_THROWS_EXCEPTION(QString, session.display(silent, desktop, {}));
            QVERIFY(session.suspend(zone::Session::Loss::SilentRead));
            QVERIFY(!session.acquired());
            session.display(board.transport(), desktop, {});
            QVERIFY_THROWS_EXCEPTION(QString, session.display(silent, game, {}, {.refresh = true}));
            QVERIFY(session.suspend(zone::Session::Loss::SilentRead));
            QVERIFY(session.acquired());
            QVERIFY(!session.unchanged(desktop));
            board.shown.clear();
            if (!stop) {
                QVERIFY_THROWS_EXCEPTION(QString, session.display(silent, game, {}, {.redraw = true}));
                QVERIFY(session.suspend(zone::Session::Loss::SilentRead));
                session.display(board.transport(), desktop, {}, {.redraw = true});
                QCOMPARE(board.shown, desktop);
            }
            session.restore(board.transport());
            QCOMPARE(board.claims, 1);
            QCOMPARE(board.commits, stop ? 1 : 2);
            QCOMPARE(board.releases, 1);
        }
    }

    void keyboardResetOnWake()
    {
        const auto frame = settings("fixed").rest;
        for (bool silent : {false, true}) {
            for (bool retained : {false, true}) {
                Board board;
                zone::Session session;
                session.display(board.transport(), frame, {});
                if (silent)
                    QVERIFY(session.suspend(zone::Session::Loss::SilentRead));
                board.shown.clear();
                if (!retained)
                    board.mode = 0;
                session.display(board.transport(), frame, {}, {.wake = true});
                QCOMPARE(board.shown, frame);
                QCOMPARE(board.claims, retained ? 1 : 2);
                QVERIFY(!session.unconfirmed());
                // A system wake never authorizes writing through another
                // controller, even on the same route in software mode.
                const auto paints = board.paints;
                board.events = 7;
                QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), frame, {}, {.wake = true}));
                session.restore(board.transport());
                QCOMPARE(board.paints, paints);
                QCOMPARE(board.releases, 0);
            }
        }
    }

    void previewLighting()
    {
        // The same lighting session must return to the current effect,
        // whether the background was host-rendered or delegated.
        for (const bool packed : {false, true}) {
            Board board;
            board.allowPacked = packed;
            zone::Session session;
            const auto wave = settings("wave");
            const auto background = packed ? zone::effect(wave, false) : std::nullopt;
            QCOMPARE(session.display(board.transport(), wave.rest, background, {.packed = packed}), packed);
            const QJsonObject red{{"color", "#ff0000"}, {"length", 2}, {"curve", "hold"}, {"keys", QJsonObject{}}};
            const QJsonObject blue{{"color", "#0000ff"}, {"length", 2}, {"curve", "hold"}, {"keys", QJsonObject{}}};
            const QJsonObject draft{{"type", "animation"}, {"direction", "cycle"}, {"speed", 100},
                                    {"frames", QJsonArray{red, blue}}};
            auto clip = AnimationPreview::compile(AnimationPreview::pack(draft.toVariantMap(), wave, 1, 1000),
                                                   wave.brightness, 1000);
            QVERIFY(clip);
            AnimationPreview trial;
            trial.allow(true);
            QVERIFY(trial.request(trial.offer(), "play"));
            QVERIFY(trial.install(trial.offer(), "play", *clip));
            Frame frame;
            qint64 due = 0;
            const auto run = trial.sample(frame, 1010, due);
            QVERIFY(!session.display(board.transport(), frame, {}, {.packed = packed}));
            QVERIFY(trial.acknowledge(run));
            QCOMPARE(board.shown, frame);
            QCOMPARE(board.shown.value(23), hex("0000ff"));
            QCOMPARE(due, 1200);
            trial.sample(frame, due, due);
            QVERIFY(!session.display(board.transport(), frame, {}, {.packed = packed}));
            QCOMPARE(board.shown.value(23), hex("ff0000"));
            trial.stop(run);
            const auto current = settings("fixed").rest;
            QCOMPARE(session.display(board.transport(), current, background, {.packed = packed}), packed);
            if (!packed)
                QCOMPARE(board.shown, current);
            else
                QCOMPARE(board.commands.first(), board.commands.last());
            QCOMPARE(board.claims, 1);
            session.restore(board.transport());
            QCOMPARE(board.releases, 1);
        }
    }

    void profileDuringWake()
    {
        const auto desktop = settings("fixed").rest;
        auto game = desktop;
        for (auto &rgb : game)
            rgb = hex("aa0033");
        for (bool late : {false, true}) {
            Board board;
            zone::Session session;
            session.display(board.transport(), desktop, {});
            board.mode = 0;
            board.shown.clear();
            const auto transport = board.transport();
            const hidpp::Request silent = [&](int i, int f, const QByteArray &args) -> QByteArray {
                if (!late || (f == 5 && args.isEmpty()))
                    throw QStringLiteral("No reply");
                return transport(i, f, args);
            };
            QVERIFY_THROWS_EXCEPTION(QString, session.display(silent, desktop, {}, {.wake = true}));
            QVERIFY(session.suspend(zone::Session::Loss::SilentRead));
            session.display(transport, game, {}, {.redraw = true});
            QCOMPARE(board.shown, game);
            QCOMPARE(board.claims, 2);
            QCOMPARE(board.commits, 2);
            // Only that wake can reclaim from idle.
            board.mode = 0;
            QVERIFY_THROWS_EXCEPTION(QString, session.display(transport, desktop, {}, {.redraw = true}));
            QCOMPARE(board.claims, 2);
        }
    }

    void quietKeyboardOwnership()
    {
        const auto frame = settings("fixed").rest;
        for (int changed : {0, 1, 2, 3, 4}) {
            Board board;
            zone::Session session;
            session.display(board.transport(), frame, {});
            QVERIFY(session.suspend(zone::Session::Loss::SilentRead));
            const int writes = board.paints;
            if (changed == 0) board.identity[1] ^= 1;
            if (changed == 1) board.mode = 0;
            if (changed == 2) board.noLamps = true;
            if (changed >= 3) board.events = 7; // Same control mode, different event subscription.
            if (changed == 4)
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(board.transport()));
            else
                QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), frame, {}, {.redraw = true}));
            session.restore(board.transport());
            QCOMPARE(board.paints, writes);
            QCOMPARE(board.claims, 1);
            QCOMPARE(board.releases, changed == 2 ? 1 : 0);
        }
    }

    void interruptedLighting()
    {
        for (int failure : {6, 7}) {
            for (bool retained : {true, false}) {
                Board board;
                zone::Session session;
                auto desktop = settings("fixed").rest;
                auto game = desktop;
                for (auto &rgb : game)
                    rgb = hex("aa0033");
                session.display(board.transport(), desktop, {});
                board.failOn = failure;
                QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), game, {}));
                QVERIFY(!session.suspend()); // timeout alone cannot renew the claim
                QVERIFY(!session.suspend(zone::Session::Loss::SilentRead));
                QVERIFY(session.suspend(zone::Session::Loss::RadioChange));
                QVERIFY(!session.acquired());
                if (!retained)
                    board.mode = 0;
                board.failOn = 0;
                const auto commits = board.commits;
                // The game exited while offline. Discard all deltas, even
                // when the final commit may have reached the keyboard.
                board.shown.clear();
                session.display(board.transport(), desktop, {});
                QCOMPARE(board.claims, retained ? 1 : 2);
                QCOMPARE(board.commits, commits + 1);
                QCOMPARE(board.shown, desktop);
                session.restore(board.transport());
                QCOMPARE(board.releases, 1);
            }
        }
    }

    void ownership()
    {
        const auto lights = settings("breathe");
        const auto effect = zone::effect(lights, false);
        const auto frame = lights.rest;
        for (int i = 0; i < 3; ++i) {
            Board board;
            if (i == 0) board.mode = 3;
            if (i == 1) board.noLamps = true;
            if (i == 2) board.identity[8] = 0;
            zone::Session session;
            QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), frame, effect));
            session.restore(board.transport());
            QCOMPARE(board.claims + board.releases, 0);
        }
        Board board;
        zone::Session session;
        QVERIFY(session.display(board.transport(), frame, effect));
        board.identity[1] = 0x33;
        QVERIFY_THROWS_EXCEPTION(QString, session.restore(board.transport()));
        QCOMPARE(board.releases, 0);
        board.identity[1] = 0x12;
        board.mode = 0;
        QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), frame, effect, {.refresh = true}));
        session.restore(board.transport());
        QCOMPARE(board.releases, 0);
        QCOMPARE(board.claims, 1);
    }
    void ambiguousReply()
    {
        const auto lights = settings("cycle");
        const auto effect = zone::effect(lights, false);
        for (int i = 0; i < 3; ++i) {
            Board board;
            zone::Session session;
            board.loseClaim = i == 0;
            board.loseEffect = i == 1;
            board.loseRelease = i == 2;
            if (i < 2)
                QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), lights.rest, effect));
            else {
                QVERIFY(session.display(board.transport(), lights.rest, effect));
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(board.transport()));
            }
            if (board.loseClaim || board.loseRelease)
                QVERIFY(!session.suspend(zone::Session::Loss::RadioChange));
            QVERIFY(session.unconfirmed());
            QVERIFY_THROWS_EXCEPTION(QString, session.display(board.transport(), lights.rest, effect, {.wake = true}));
            QVERIFY(!session.suspend(zone::Session::Loss::SilentRead));
            session.restore(board.transport());
            QVERIFY(!session.unconfirmed());
            QCOMPARE(board.claims, 1);
            QCOMPARE(board.releases, 1);
            QCOMPARE(board.mode, 0);
            QCOMPARE(board.commands.size(), i ? 1 : 0);
        }
    }
};

QTEST_GUILESS_MAIN(ZoneTest)
#include "zone.moc"
