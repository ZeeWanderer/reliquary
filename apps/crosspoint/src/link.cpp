module;
#include <QByteArray>
#include <QByteArrayView>
#include <QDeadlineTimer>
#include <QString>
#include <QVariantMap>
#include <atomic>
#include <cerrno>
#include <functional>
#include <linux/hidraw.h>
#include <poll.h>
#include <unistd.h>

module crosspoint.hidpp;
import crosspoint.devices;
import crosspoint.receivers;
import crosspoint.hardware;
import crosspoint.logitech;

namespace crosspoint::hidpp
{
int address(int product, QByteArrayView physical)
{
    const auto *model = logitech::product({logitech::vendor, product});
    if (!model)
        return 0;
    if (model->cable() && physical.endsWith("/input2"))
        return 0xff;
    if (model->wireless())
        return receivers::slotAddress(physical);
    return 0;
}

bool radioChanged(QByteArrayView packet, int target)
{
    return target != 0xff && packet.size() == 7 && packet[0] == 0x10 &&
           quint8(packet[1]) == target && (packet[2] == 0x40 || packet[2] == 0x41);
}

Readiness clearPending(int fd, int target, const std::function<bool(const QByteArray &)> &changed)
{
    // An earlier response can match again when the four-bit software ID
    // wraps. Refuse a saturated or interrupted queue before starting a SET.
    for (int n = 0; n < HIDRAW_BUFFER_SIZE; ++n) {
        char data[64];
        const auto size = ::read(fd, data, sizeof data);
        if (size < 0 && errno == EINTR)
            continue;
        if (size < 0)
            return errno == EAGAIN || errno == EWOULDBLOCK ? Readiness::Ready : Readiness::Interrupted;
        if (!size || radioChanged({data, size}, target) ||
            (changed && changed(QByteArray::fromRawData(data, size))))
            return Readiness::Interrupted;
    }
    return Readiness::Busy;
}

QByteArray Channel::request(int index, int function, const QByteArray &args, int timeout)
{
    expired = false;
    if (args.size() > 16 || index < 0 || index >= 0xff || function < 0 || function > 15 || timeout < 0)
        throw QStringLiteral("Invalid HID++ request.");
    // A new attachment can use the same child slot. Even if a caller
    // catches the failure, this channel no longer proves the original unit.
    if (state == Readiness::Ready)
        state = clearPending(fd, target);
    if (interrupted())
        throw QStringLiteral("Device connection changed. Wake or reconnect the device.");
    if (state == Readiness::Busy)
        throw QStringLiteral("Device busy. Try again.");
    // Rotate per command across opens. A global sequence gives both
    // requests of a repeating lookup/read pair the same IDs every time
    // when discovery has only two IDs. Unrelated reads must not advance it.
    static std::atomic<unsigned> sequences[256][16][2]{};
    const bool discovery = purpose == Purpose::Identify;
    const auto serial = sequences[index][function][discovery].fetch_add(1, std::memory_order_relaxed);
    const int command = (function << 4) | (discovery ? 13 + serial % 2 : 1 + serial % 12);
    const auto report = (QByteArray::fromHex("11ff") + char(index) + char(command) + args).leftJustified(20, 0);
    // hid-logitech-dj replaces ff with the child slot. Never resend a
    // failed write here, as the device may already have applied it.
    const auto sent = ::write(fd, report.constData(), report.size());
    if (sent != report.size()) {
        if (sent < 0 && (errno == ENODEV || errno == ENXIO))
            state = Readiness::Interrupted;
        throw QStringLiteral("Device disconnected or rejected the request.");
    }
    const QDeadlineTimer expiry(timeout);
    while (const auto left = expiry.remainingTime()) {
        pollfd channel{fd, POLLIN, 0};
        const int ready = ::poll(&channel, 1, int(left));
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0)
            throw QStringLiteral("Cannot wait for the device reply.");
        if (!ready)
            break;
        if (channel.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            state = Readiness::Interrupted;
            break;
        }
        char data[64];
        const auto size = ::read(fd, data, sizeof data);
        if (size < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (size <= 0 || radioChanged({data, size}, target)) {
            state = Readiness::Interrupted;
            break;
        }
        if (auto payload = reply({data, size}, target, index, command); !payload.isEmpty())
            return payload;
    }
    expired = !interrupted();
    throw QStringLiteral("No device reply. Wake or reconnect the device.");
}

QByteArray reply(QByteArrayView packet, int target, int index, int command)
{
    const bool longReport = packet.size() == 20 && packet[0] == 0x11;
    const bool shortReport = packet.size() == 7 && packet[0] == 0x10;
    if ((!longReport && !shortReport) || quint8(packet[1]) != target)
        return {};
    if (quint8(packet[2]) == 0xff) {
        if (packet[3] == char(index) && packet[4] == char(command))
            throw QStringLiteral("Device rejected the command (HID++ %1).").arg(quint8(packet[5]));
        return {};
    }
    if (!longReport || packet[2] != char(index) || packet[3] != char(command))
        return {};
    return QByteArray(packet.data() + 4, 16);
}

int keyboardLayout(const Request &request)
{
    // Logitech Keyboard Layout 2, not a USB country code or the desktop
    // input language. The per-key bitmap also lists unpopulated positions.
    const auto info = request(0, 0, QByteArray::fromHex("4540"));
    if (info.size() != 16)
        throw QStringLiteral("Incomplete keyboard layout feature.");
    if (!info[0] || (quint8(info[1]) & 0xe0) || info[2])
        return 0;
    const auto reply = request(quint8(info[0]), 0, {});
    if (reply.size() != 16)
        throw QStringLiteral("Incomplete keyboard layout report.");
    return quint8(reply[0]);
}

QVariantMap unifiedBattery(const Request &request)
{
    const int battery = feature(request, 0x1004, 3);
    const auto flags = request(battery, 0, {});
    // With discrete levels only the first byte can be a placeholder.
    if (flags.size() != 16 || !(quint8(flags[1]) & 2))
        return {};
    const auto state = request(battery, 1, {});
    return state.size() == 16 ? logitechBattery(quint8(state[0]), quint8(state[2])) : QVariantMap{};
}

Feature resolve(const Request &request, int id)
{
    const auto info = request(0, 0, QByteArray(1, char(id >> 8)) + char(id));
    if (info.size() != 16 || !info[0] || (quint8(info[1]) & 0xe0))
        throw QStringLiteral("Unsupported device firmware.");
    return {quint8(info[0]), quint8(info[2])};
}

int feature(const Request &request, int id, int version)
{
    const auto info = resolve(request, id);
    if (info.version != version)
        throw QStringLiteral("Unsupported device firmware.");
    return info.index;
}

QByteArray deviceInfo(const Request &request, int index, Model model, const QByteArray &paired)
{
    // Both interfaces identify the same product family in HID++ 0003.
    // The receiver slot alone can be reused by a different unit.
    const auto *family = logitech::family(model);
    if (!family)
        throw QStringLiteral("Unsupported device family.");
    const auto identity = request(index, 0, {});
    const auto current = identity.mid(1, 4);
    // A TKL receiver's Linux pairing serial can differ from its HID++
    // unit. Check its pairing on the descriptor and its unit across reads.
    if (identity.size() != 16 || !QByteArrayView(identity).sliced(6).startsWith(family->identity) ||
        (family->pairingIdentifiesUnit && !paired.isEmpty() && current != paired) ||
        current == QByteArray(4, 0) || current == QByteArray(4, char(0xff)))
        throw QStringLiteral("The device changed. Reconnect and try again.");
    return identity;
}
} // namespace crosspoint::hidpp
