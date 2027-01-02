module;
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <algorithm>
#include <cstring>
#include <optional>

export module crosspoint.centurion.wire;

export namespace crosspoint::centurion::wire
{
inline constexpr int reportSize = 64;
inline constexpr char reportId = 0x51;
inline constexpr int trayRead = 0x0d;

// Keep the tray's software ID separate on both layers. The editor's
// verification uses a different ID on the inner request only.
constexpr int sendToHeadset(int command)
{
    return command == trayRead ? 0x1d : 0x1a;
}

// Bridge 0003 v1 reports a big-endian MTU followed by a 16-bit mask
// of connected subdevices. This receiver has only subdevice zero.
// An offline report can omit the trailing capability byte.
int connectedMtu(QByteArrayView status)
{
    if (status.size() < 4 || status.size() > 5 || status[2] != 0 || quint8(status[3]) > 1)
        throw QStringLiteral("Invalid headset connection status from the receiver.");
    if (!status[3])
        return 0;
    const int mtu = (quint8(status[0]) << 8) | quint8(status[1]);
    if (!mtu)
        throw QStringLiteral("The receiver reports no capacity for headset messages. Reconnect the headset.");
    return mtu;
}

// Encode one radio packet into contiguous, padded USB reports. A longer
// packet needs a fresh bridge MTU. Never split across radio transactions.
QByteArray reports(int bridge, int feature, int command, QByteArrayView arguments, std::optional<int> mtu = {})
{
    constexpr int payload = 60; // 0AF7 adapter size 0x3d includes the sequence byte.
    constexpr int radioHeader = 3; // radio sequence, feature, function
    constexpr int bridgeHeader = 4; // feature, function, subdevice and 12-bit length
    constexpr int largestPacket = 0xfff;
    if (bridge < 0 || bridge >= 0xff || feature < 0 || feature >= 0xff || command < 0 || command > 0xff ||
        arguments.size() > largestPacket - radioHeader)
        throw QStringLiteral("Invalid Centurion request.");
    const int size = int(arguments.size());
    const int nested = radioHeader + size;
    const int total = bridge ? bridgeHeader + nested : 2 + size;
    if (bridge && nested > mtu.value_or(payload - bridgeHeader))
        throw QStringLiteral("Headset message exceeds the available radio packet size.");

    const int count = (total + payload - 1) / payload;
    QByteArray frames(count * reportSize, '\0');
    auto *out = frames.data();
    int offset = 3;
    if (bridge) {
        out[offset++] = char(bridge);
        out[offset++] = char(sendToHeadset(command));
        out[offset++] = char(nested >> 8);
        out[offset++] = char(nested);
        out[offset++] = 0; // The radio packet is complete.
    }
    out[offset++] = char(feature);
    out[offset++] = char(command);
    for (int i = 0; i < count; ++i) {
        const int bytes = std::min(payload, total - i * payload);
        out[0] = reportId;
        out[1] = char(bytes + 1);
        out[2] = char((i << 1) | (i + 1 < count));
        const int copy = bytes + 3 - offset;
        if (copy) {
            std::memcpy(out + offset, arguments.data(), copy);
            arguments = arguments.sliced(copy);
        }
        out += reportSize;
        offset = 3;
    }
    return frames;
}
}
