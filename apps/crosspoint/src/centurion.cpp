module;
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <stop_token>

module crosspoint.centurion;
import crosspoint.centurion.link;
import crosspoint.centurion.wire;

namespace crosspoint::centurion
{
namespace
{
using link::functionOne;
using link::identify;
using link::lookup;
using link::Match;
using link::Operation;
using link::query;
using link::Bridge;
using link::read;
using link::verify;
using wire::trayRead;

bool validBattery(QByteArrayView data)
{
    return data.size() == 3 && quint8(data[0]) <= 100;
}

Battery decodeBattery(QByteArrayView data)
{
    if (!validBattery(data))
        throw QStringLiteral("Invalid battery reading from the headset.");
    const int status = quint8(data[2]);
    return {quint8(data[0]), status <= 3 ? status : -1};
}

int change(Bridge &bridge, int feature, int expected, int requested, QByteArrayView arguments,
           int (*decode)(const QByteArray &), std::stop_token stop, bool allowEcho = false)
{
    const int current = decode(bridge.request(feature, read));
    if (expected >= 0 && expected != current)
        throw QStringLiteral("The headset setting changed since the last reading. Read it again before applying.");
    if (requested < 0 || requested == current)
        return current;
    // A radio reconnect can preserve both the USB path and the value.
    // Check after the final GET, before dispatching the one allowed SET.
    if (stop.stop_requested())
        throw QStringLiteral("Headset change cancelled. Read the setting again.");
    try {
        const auto reply = bridge.request(feature, functionOne, arguments, {Operation::Write}, stop);
        if (!reply.isEmpty() && !(allowEcho && reply.size() == 1 && quint8(reply[0]) == requested))
            throw QStringLiteral("Unexpected acknowledgment from the headset.");
        // A different software ID excludes a delayed first GET.
        const auto confirmed = bridge.request(feature, verify, {}, {Operation::Verify, functionOne, reply});
        if (decode(confirmed) != requested)
            throw QStringLiteral("The headset did not confirm the requested setting.");
    } catch (const QString &error) {
        throw error + QStringLiteral(" Read the setting again before another change.");
    }
    return requested;
}
}

int sidetone(const Exchange &exchange, int expected, int requested, std::stop_token stop)
{
    if (expected < -1 || expected > 100 || requested < -1 || requested > 100 ||
        (requested >= 0 && expected < 0))
        throw QStringLiteral("Read sidetone first and choose a level from 0 to 100.");
    const auto level = [](const QByteArray &data) {
        if (data.size() != 3 || data[0] != 1 || data[1] != 1 || quint8(data[2]) > 100)
            throw QStringLiteral("The headset returned an invalid sidetone reading.");
        return int(quint8(data[2]));
    };
    Bridge bridge(exchange);
    return change(bridge, bridge.resolve(0x0604, 1), expected, requested, std::array{char(1), char(requested)}, level, stop);
}

Battery battery(const Exchange &exchange)
{
    Bridge bridge(exchange);
    return decodeBattery(bridge.request(bridge.resolve(0x0104, 2), read));
}

namespace
{
QString version(const QByteArray &data)
{
    // Centurion 0100 v5 uses binary numbers and no entity selector.
    // Only the unqualified release format is verified on this receiver.
    if (data.size() != 5 || data[4])
        throw QStringLiteral("Unrecognized firmware version.");
    return QStringLiteral("%1.%2.%3").arg(quint8(data[0])).arg(quint8(data[1]))
        .arg((quint8(data[2]) << 8) | quint8(data[3]));
}
}

QString receiverVersion(const Exchange &exchange)
{
    const int index = lookup(exchange, 0, read, 0x0100, 5);
    return version(query(exchange, 0, index, functionOne));
}

namespace
{
int noiseFlag(const QByteArray &data)
{
    // Only allow editing a state that can be restored byte for byte.
    if (data.size() != 1 || quint8(data[0]) > 1)
        throw QStringLiteral("Unrecognized microphone noise reduction setting.");
    return int(data[0]);
}
}

HeadsetDetails headsetDetails(const Exchange &exchange)
{
    Bridge bridge(exchange);
    HeadsetDetails result;
    if (!bridge.capacity()) {
        result.offline = true;
        return result;
    }
    try {
        result.firmware = version(bridge.request(bridge.resolve(0x0100, 5), functionOne));
    } catch (const QString &message) {
        result.firmwareError = message;
    }
    bridge.radio.check(bridge.index);
    try {
        // A late firmware lookup cannot identify the microphone feature.
        constexpr int noiseRead = 0x0c;
        const int feature = bridge.resolve(0x0602, 1, noiseRead);
        result.noiseReduction = noiseFlag(bridge.request(feature, noiseRead)) != 0;
    } catch (const QString &message) {
        result.noiseError = message;
    }
    bridge.radio.check(bridge.index);
    return result;
}

bool setNoiseReduction(const Exchange &exchange, bool expected, bool requested, std::stop_token stop)
{
    Bridge bridge(exchange);
    return change(bridge, bridge.resolve(0x0602, 1), expected, requested, std::array{char(requested)},
                  noiseFlag, stop, true) != 0;
}

Charge pollCharge(const Exchange &exchange)
{
    // On the first poll there is no previous monitor to invalidate a
    // stale reading. Keep the bridge for wake events even on radio loss.
    link::Radio radio;
    const int bridge = lookup(exchange, 0, trayRead, 0x0003, 1, &radio);
    const Charge offline{bridge, 0, std::nullopt};
    try {
        radio.check(bridge);
        if (!wire::connectedMtu(query(exchange, 0, bridge, trayRead, {}, &radio)))
            return offline;
        const int feature = lookup(exchange, bridge, trayRead, 0x0104, 2, &radio);
        return {bridge, feature, decodeBattery(query(exchange, bridge, feature, trayRead, {}, &radio))};
    } catch (const QString &) {
        if (radio.offline.test(bridge))
            return offline;
        throw;
    }
}

ChargeEvent chargeEvent(const QByteArray &frame, int bridge, int feature)
{
    if (bridge <= 0 || bridge >= 0xff)
        return ChargeEvent::Ignore;
    const auto link = identify(frame, 0, bridge, 0);
    if (link.match == Match::Reply && link.data.size() == 2 && link.data[0] == 0) {
        if (link.data[1] == 0)
            return ChargeEvent::Offline;
        if (link.data[1] == 1)
            return ChargeEvent::Refresh;
    }
    if (feature <= 0 || feature >= 0xff)
        return ChargeEvent::Ignore;
    const auto event = identify(frame, bridge, feature, 0);
    if (event.match == Match::Reply && validBattery(event.data) && quint8(event.data[2]) <= 3)
        return ChargeEvent::Refresh;
    return ChargeEvent::Ignore;
}

OnboardEq onboardEq(const Exchange &exchange)
{
    return link::EqReader(exchange).curves();
}

bool powerOffChoice(int minutes)
{
    constexpr std::array choices{0, 1, 2, 5, 10, 15, 30};
    return std::ranges::find(choices, minutes) != choices.end();
}

namespace
{
void validateTimer(int expected, int requested)
{
    if (expected < -1 || expected > 255 || (requested != -1 && (expected < 0 || !powerOffChoice(requested))))
        throw QStringLiteral("Read the headset timer first and choose a supported power-off delay.");
}

int timer(Bridge &bridge, int expected, int requested, std::stop_token stop)
{
    const auto minutes = [](const QByteArray &data) {
        if (data.size() != 1)
            throw QStringLiteral("Invalid power-off delay from the headset.");
        return int(quint8(data[0]));
    };
    return change(bridge, bridge.resolve(0x0108, 1), expected, requested, std::array{char(requested)}, minutes, stop, true);
}
}

int autoPowerOff(const Exchange &exchange, int expected, int requested, std::stop_token stop)
{
    validateTimer(expected, requested);
    Bridge bridge(exchange);
    return timer(bridge, expected, requested, stop);
}

PowerReading power(const Exchange &exchange, int expected, int requested, std::stop_token stop)
{
    validateTimer(expected, requested);
    Bridge bridge(exchange);
    PowerReading result;
    // Keep the write deadline independent of battery support. Late timer
    // replies must not satisfy the battery lookup after a timeout.
    try {
        result.minutes = timer(bridge, expected, requested, stop);
    } catch (const QString &error) {
        result.timerError = error;
    }
    if (!stop.stop_requested()) {
        constexpr int batteryRead = 0x0c;
        try {
            const int index = bridge.resolve(0x0104, 2, batteryRead);
            result.battery = decodeBattery(bridge.request(index, batteryRead));
        } catch (const QString &error) {
            result.batteryError = error;
        }
    }
    // An unsupported feature can leave a partial reading. A reconnect
    // invalidates both, even if it happened after timer verification.
    bridge.radio.check(bridge.index);
    return result;
}
}
