module;
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <array>
#include <bitset>
#include <functional>
#include <span>
#include <stop_token>

export module crosspoint.centurion.link;
import crosspoint.acoustics;
import crosspoint.centurion;
import crosspoint.centurion.wire;

export namespace crosspoint::centurion::link
{
inline constexpr int fromHeadset = 0x10;
inline constexpr int read = 0x0a, functionOne = 0x1a, verify = 0x0b;
struct ReadReply {
    int bridge, feature, command;
    QByteArray data;

    void check(QByteArrayView frame) const;
};

struct Operation {
    enum Phase { Read, Write, Verify } phase = Read;
    int previous = 0;
    QByteArrayView acknowledgment{};
    std::span<const ReadReply> priorReads{};
};

enum class Match { Ignore, Rejected, Reply };
struct Candidate {
    Match match = Match::Ignore;
    QByteArrayView data;
};

Candidate identify(QByteArrayView frame, int bridge, int feature, int command)
{
    if (frame.size() != wire::reportSize || frame[0] != wire::reportId || frame[2] != 0)
        return {};
    const int length = quint8(frame[1]) - 1;
    if (length < 2 || length > wire::reportSize - 3)
        return {};
    auto body = frame.sliced(3, length);
    const auto rejected = [](QByteArrayView data, int index, int operation) {
        return data.size() >= 4 && quint8(data[0]) == 0xff && quint8(data[1]) == index &&
               quint8(data[2]) == operation;
    };
    if (bridge) {
        if (rejected(body, bridge, wire::sendToHeadset(command)))
            return {Match::Rejected, {}};
        // The bridge can acknowledge forwarding before the headset
        // answers. Accept only a nested message from the sole subdevice.
        if (body.size() < 7 || quint8(body[0]) != bridge || body[1] != fromHeadset ||
            body[2] != 0 || quint8(body[3]) != body.size() - 4 || body[4] != 0)
            return {};
        body = body.sliced(5);
    }
    if (rejected(body, feature, command))
        return {Match::Rejected, {}};
    // The low nibble is the software ID. Automatic notifications have
    // ID zero and cannot stand in for a reply.
    if (quint8(body[0]) != feature || quint8(body[1]) != command)
        return {};
    return {Match::Reply, body.sliced(2)};
}

void ReadReply::check(QByteArrayView frame) const
{
    const auto late = identify(frame, bridge, feature, command);
    if (late.match == Match::Rejected || (late.match == Match::Reply && late.data != data))
        throw QStringLiteral("Conflicting headset replies. Refresh the reading.");
}

// The bridge index is unknown until the root lookup completes. Remember
// disconnects by index even during that lookup. A reconnect cannot restore
// the validity of an earlier reading.
struct Radio {
    std::bitset<256> offline;

    void observe(const QByteArray &frame)
    {
        if (frame.size() == wire::reportSize) {
            const auto index = quint8(frame[3]);
            if (chargeEvent(frame, index, 0) == ChargeEvent::Offline)
                offline.set(index);
        }
    }

    void check(int bridge) const
    {
        if (offline.test(bridge))
            throw QStringLiteral("The headset disconnected.");
    }
};

QByteArray query(const Exchange &exchange, int bridge, int feature, int command,
                 QByteArrayView arguments = {}, Radio *radio = nullptr, std::stop_token stop = {},
                 Operation operation = {})
{
    if (!exchange)
        throw QStringLiteral("Cannot communicate with the headset receiver.");
    if (radio && operation.phase != Operation::Verify)
        radio->check(bridge);
    const auto frame = wire::reports(bridge, feature, command, arguments);
    if (frame.size() != wire::reportSize)
        throw QStringLiteral("This receiver operation requires a single report.");
    // Stop before a SET on link loss. Once sent, collect the ACK and
    // verify it once, but never present a value across a radio reconnect.
    bool conflict = false;
    const auto observe = [&](const QByteArray &candidate, bool checkNow) {
        for (const auto &prior : operation.priorReads)
            prior.check(candidate);
        if (radio) {
            radio->observe(candidate);
            if (checkNow)
                radio->check(bridge);
        }
        if (operation.phase == Operation::Verify) {
            // The SET can still be contradicted while either GET is in flight.
            const auto prior = identify(candidate, bridge, feature, operation.previous);
            if (prior.match == Match::Rejected ||
                (prior.match == Match::Reply && prior.data != operation.acknowledgment))
                conflict = true;
        }
    };
    const auto queued = [&](const QByteArray &candidate) {
        observe(candidate, operation.phase != Operation::Verify);
    };
    // Channel drains reports queued behind the first match. Compare the
    // declared payloads, ignoring padding, and still process radio events.
    QByteArray first;
    const auto matches = [&](const QByteArray &candidate) {
        observe(candidate, operation.phase == Operation::Read);
        const auto reply = identify(candidate, bridge, feature, command);
        if (reply.match == Match::Ignore)
            return false;
        if (first.isEmpty()) {
            first = candidate;
        } else {
            const auto prior = identify(first, bridge, feature, command);
            if (reply.match != prior.match || reply.data != prior.data)
                conflict = true;
        }
        return true;
    };
    const auto response = exchange(frame, {queued, matches, stop});
    if (radio && operation.phase == Operation::Verify)
        radio->check(bridge);
    if (conflict)
        throw QStringLiteral("Conflicting headset replies. Refresh the reading.");
    const auto result = identify(response, bridge, feature, command);
    if (result.match == Match::Rejected)
        throw QStringLiteral("The receiver rejected the request. Check that the headset is on.");
    if (result.match != Match::Reply)
        throw QStringLiteral("Invalid headset response. Check the receiver connection.");
    return result.data.toByteArray();
}

int lookup(const Exchange &exchange, int bridge, int command, int id, int version, Radio *radio = nullptr)
{
    const auto metadata = query(exchange, bridge, 0, command, std::array{char(id >> 8), char(id)}, radio);
    if (metadata.size() != 3 || !metadata[0] || quint8(metadata[0]) == 0xff)
        throw QStringLiteral("This feature is unavailable. Check that the headset is connected.");
    if (metadata[1] != 0 || quint8(metadata[2]) != version)
        throw QStringLiteral("The headset reports an unsupported feature version.");
    return quint8(metadata[0]);
}

// A single editor request may read several features under one receiver
// lock. Retain link loss across all of them, never across operations.
struct Bridge {
    const Exchange &exchange;
    Radio radio;
    int index;

    explicit Bridge(const Exchange &io)
        : exchange(io), index(lookup(io, 0, read, 0x0003, 1, &radio)) {}

    int resolve(int id, int version, int command = read)
    {
        return lookup(exchange, index, command, id, version, &radio);
    }

    int capacity(std::span<const ReadReply> priorReads = {})
    {
        const auto status = query(exchange, 0, index, read, {}, &radio, {}, {.priorReads = priorReads});
        radio.check(index);
        return wire::connectedMtu(status);
    }

    QByteArray request(int feature, int command, QByteArrayView arguments = {},
                       Operation operation = {}, std::stop_token stop = {})
    {
        return query(exchange, index, feature, command, arguments, &radio, stop, operation);
    }
};
}

namespace crosspoint::centurion::link
{
namespace
{
EqCurve decodeEq(QByteArrayView data)
{
    constexpr qsizetype count = audio::bands.size();
    static_assert(count == 5);
    // Both flag values occur for the same request. Only the request
    // selector identifies which curve was read.
    if (data.size() != 2 + 4 * count || (quint8(data[0]) & 0x7f) || data[1] != count)
        throw QStringLiteral("Invalid equalizer response from the headset.");
    EqCurve result;
    for (qsizetype i = 0; i < count; ++i) {
        const auto offset = 2 + 4 * i;
        const int frequency = (quint8(data[offset]) << 8) | quint8(data[offset + 1]);
        const int gain = qint8(data[offset + 2]);
        const int width = qint8(data[offset + 3]);
        if (frequency != audio::bands[i] || gain < -12 || gain > 12 || width <= 0)
            throw QStringLiteral("Unexpected headset equalizer frequency, gain or Q.");
        result.gains[i] = gain;
        result.widths[i] = width;
    }
    return result;
}
}

// One receiver session. A radio disconnect during any lookup, read or
// verification invalidates both curves even if the headset reconnects.
export struct EqReader {
    Bridge bridge;
    int feature;
    std::array<ReadReply, 2> pair{};

    explicit EqReader(const Exchange &io) : bridge(io), feature(bridge.resolve(0x0636, 1))
    {
        const auto description = bridge.request(feature, read);
        if (description.size() != 6 || quint8(description[0]) != 0x80 || description[1] != 24 ||
            qint8(description[2]) != -12 || description[3] != 12 || description[4] != audio::bands.size() || description[5] != 0)
            throw QStringLiteral("The headset reports an unsupported equalizer layout.");
    }

    OnboardEq curves(Operation operation = {})
    {
        const bool afterChange = operation.phase == Operation::Verify;
        // GET uses the opposite selectors from SET. Each read of the
        // same function needs a different software ID. D belongs to the tray.
        const auto get = [&](size_t index, int command, char selector) {
            // A late Current reply can still contradict the first half of
            // this pair while Saved is in flight. Verification starts a
            // new pair and must ignore the earlier pair's software IDs.
            operation.priorReads = std::span(pair).first(index);
            auto &reply = pair[index];
            reply = {bridge.index, feature, command,
                     bridge.request(feature, command, std::array{selector}, operation)};
            return decodeEq(reply.data);
        };
        return {get(0, afterChange ? 0x1c : 0x1a, char(0x80)), get(1, afterChange ? 0x1e : 0x1b, 0)};
    }
};
}
