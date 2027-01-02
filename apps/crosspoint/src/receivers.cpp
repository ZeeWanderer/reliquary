module;
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QScopeGuard>
#include <QStringList>
#include <QVariantList>
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <optional>
#include <poll.h>
#include <stop_token>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>

module crosspoint.receivers;
import crosspoint.firmware;
import crosspoint.hidpp;
import crosspoint.hardware;
import crosspoint.logitech;

namespace crosspoint::receivers
{
namespace
{
struct Receiver {
    QString node;
    QByteArray controlPath;
    Children children;
    QMap<int, QString> attachments;
    QStringList instances;
    bool ambiguous = false;
    bool firmwareInterface = false;
};

QString model(int id)
{
    if (!id)
        return "Conflicting devices";
    const auto *entry = logitech::product({logitech::vendor, id});
    if (entry && entry->wireless())
        return entry->name;
    return "Device " + QString::number(id, 16).rightJustified(4, '0').toUpper();
}

// Each request is addressed to the parent. Register reads echo the
// selector. Feature replies echo the function and software ID instead.
bool matches(const QByteArray &packet, const QByteArray &request)
{
    if (packet.size() != 7 && packet.size() != 20)
        return false;
    const bool shortReport = packet.size() == 7;
    if (packet[0] != (shortReport ? 0x10 : 0x11) || quint8(packet[1]) != 0xff)
        return false;
    const auto command = quint8(packet[2]);
    if (command == 0x8f || command == 0xff)
        return shortReport == (command == 0x8f) && packet[3] == request[2] && packet[4] == request[3];
    if (command != quint8(request[2]) || packet[3] != request[3])
        return false;
    if (command == 0x81 || command == 0x83)
        return shortReport == (command == 0x81) && packet[4] == request[4];
    return !command || !shortReport;
}

// The parent can report a new association before a Linux child changes.
// A connection report can also announce sleep. Either invalidates the
// comparison, including the aggregate connection count.
bool associationChanged(const QByteArray &frame)
{
    if (!((frame.size() == 7 && frame[0] == 0x10) || (frame.size() == 20 && frame[0] == 0x11)))
        return false;
    const int address = quint8(frame[1]);
    if (address == 0xff)
        return frame[2] == 0x4a; // Pairing lock opened or closed.
    return address >= 1 && address <= 6 &&
           ((frame[2] == 0x40 && frame[3] == 2) || (frame[2] == 0x41 && frame[3] != 2));
}

// Talk only to the parent interface. hid-logitech-dj rewrites the register
// selector on a virtual child, even for a request addressed to the receiver.
QByteArray readInfo(int fd, const QByteArray &request, std::stop_token stop, bool &changed)
{
    if (stop.stop_requested() || ::write(fd, request.constData(), request.size()) != request.size())
        return {};
    const QDeadlineTimer deadline(300);
    while (!stop.stop_requested()) {
        const auto left = deadline.remainingTime();
        if (left <= 0)
            break;
        pollfd channel{fd, POLLIN, 0};
        const int status = ::poll(&channel, 1, int(left));
        if (status < 0 && errno == EINTR)
            continue;
        if (status <= 0 || (channel.revents & (POLLERR | POLLHUP | POLLNVAL)))
            break;
        char bytes[21];
        const auto size = ::read(fd, bytes, sizeof bytes);
        if (size < 0 && (errno == EAGAIN || errno == EINTR))
            continue;
        if (size <= 0)
            break;
        const QByteArray packet(bytes, size);
        if (associationChanged(packet)) {
            changed = true;
            return {};
        }
        if (matches(packet, request))
            return packet;
    }
    return {};
}

struct ReceiverInfo {
    QString version;
    std::optional<quint8> variant{};
};

// ROOT returns index zero for an absent feature. Keep a malformed or
// unanswered lookup distinct from that explicit result.
int featureIndex(const QByteArray &root, int maxVersion)
{
    if (root.isEmpty() || root[2] || quint8(root[4]) >= 0x40 || (quint8(root[5]) & 0xe0) ||
        quint8(root[6]) > maxVersion || (!root[4] && (root[5] || root[6])))
        return -1;
    return quint8(root[4]);
}

QByteArray readFeature(const Read &exchange, int index, int fn, int sequence, int argument)
{
    auto packet = QByteArray::fromHex("10ff0000000000");
    packet[2] = char(index);
    packet[3] = char((fn << 4) | sequence);
    packet[4] = char(argument);
    const auto reply = exchange(packet);
    return reply.size() == 20 && reply[2] == packet[2] ? reply.mid(4) : QByteArray{};
}

ReceiverInfo receiverInfo(const Read &exchange, int index)
{
    if (index < 0)
        return {};
    if (index) {
        int sequence = 0;
        const auto get = [&](int fn, int argument) {
            sequence = sequence % 14 + 1;
            return readFeature(exchange, index, fn, sequence, argument);
        };
        const auto info = get(0, 0);
        if (info.isEmpty() || !firmware::validCount(quint8(info[0])))
            return {};
        const auto version = firmware::application(quint8(info[0]), [&](int entity) { return get(1, entity); });
        return {version, quint8(info[13])};
    }

    // Only an explicit absence of 0003 permits the primary MCU's HID++ 1
    // register reads. A timeout or broken entity must not switch protocols.
    const auto version = exchange(QByteArray::fromHex("10ff81f1010000"));
    if (!version.startsWith("\x10\xff\x81") || version.endsWith("\xff\xff"))
        return {};
    const auto build = exchange(QByteArray::fromHex("10ff81f1020000"));
    if (!build.startsWith("\x10\xff\x81") || build.endsWith("\xff\xff"))
        return {};
    const int major = quint8(version[5]), minor = quint8(version[6]);
    const int revision = quint8(build[5]) * 256 + quint8(build[6]);
    if (!major && !minor && !revision)
        return {};
    return {QStringLiteral("%1.%2.%3").arg(major, 0, 16).arg(minor, 0, 16).arg(revision, 0, 16)};
}

// C547 defaults to the mouse model only on a confirmed zero. A missing
// field, an unknown derivative or disagreeing sources cannot identify it.
QString receiverRole(std::optional<quint8> fromRegister, std::optional<quint8> fromFeature)
{
    if (fromRegister && fromFeature && fromRegister != fromFeature)
        return {};
    const auto model = fromRegister ? fromRegister : fromFeature;
    if (!model)
        return {};
    switch (*model) {
    case 0: return "mouse";
    case 2:
    case 3: return "keyboard";
    case 4:
    case 5: return "combo";
    default: return {};
    }
}

bool sameReceiver(int fd, const QString &path, const QByteArray &physical)
{
    hidraw_devinfo info{};
    char port[256]{};
    if (::ioctl(fd, HIDIOCGRAWINFO, &info) < 0 ||
        info.bustype != BUS_USB || info.vendor != 0x046d || quint16(info.product) != 0xc547 ||
        ::ioctl(fd, HIDIOCGRAWPHYS(sizeof port - 1), port) <= 0 || physical != port)
        return false;
    return hardware::matchesDevice(fd, path);
}

QVariantMap probe(const Receiver &receiver, std::stop_token stop, const Read &transport)
{
    const auto fallback = [&](const QString &reason) {
        auto result = inspect(receiver.children, {});
        result.insert("issue", reason);
        return result;
    };
    if (receiver.ambiguous)
        return fallback("Multiple receiver interfaces found. Reconnect the receiver.");
    if (transport)
        return inspect(receiver.children, transport, stop);
    const QDir hid(receiver.node + "/hidraw");
    const auto names = hid.entryList({"hidraw[0-9]*"}, QDir::Dirs | QDir::NoSymLinks);
    if (names.size() != 1)
        return fallback("Receiver controls unavailable. Reconnect and refresh.");
    const auto path = QFileInfo(hid.filePath(names.first())).canonicalFilePath();
    if (!path.startsWith("/sys/devices/"))
        return fallback("Receiver path unavailable. Reconnect and refresh.");
    const auto device = QFile::encodeName("/dev/" + names.first());
    const int fd = ::open(device.constData(), O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return fallback("Cannot open receiver. Check HID permissions and refresh.");
    const auto close = qScopeGuard([fd] { ::close(fd); });
    if (!sameReceiver(fd, path, receiver.controlPath))
        return fallback("Receiver changed. Refresh to check again.");
    if (::flock(fd, LOCK_EX | LOCK_NB))
        return fallback("Receiver busy. Refresh in a moment.");
    auto result = inspectChannel(receiver.children, fd, stop);
    if (!sameReceiver(fd, path, receiver.controlPath))
        return {{"issue", "Receiver disconnected. Refresh to check again."}};
    return result;
}
} // namespace

QVariantMap inspectChannel(const Children &children, int fd, std::stop_token stop)
{
    const auto ready = [fd] {
        return hidpp::clearPending(fd, 0xff, associationChanged) == hidpp::Readiness::Ready;
    };
    bool changed = false;
    auto result = inspect(children, [&](const QByteArray &request) {
        if (changed || !ready()) {
            changed = true;
            return QByteArray{};
        }
        return readInfo(fd, request, stop, changed);
    }, stop);
    if (stop.stop_requested())
        return {};
    // Check behind the final reply too. Do not join stale rows to names or
    // charge readings even when a replacement has the same product ID.
    if (changed || !ready())
        return {{"issue", "Receiver state changed or is busy. Refresh to check again."}};
    return result;
}

QVariantMap inspect(const Children &children, const Read &read, std::stop_token stop)
{
    const Read exchange = [&](const QByteArray &packet) {
        if (stop.stop_requested() || !read)
            return QByteArray{};
        const auto reply = read(packet);
        return matches(reply, packet) ? reply : QByteArray{};
    };
    const auto root = exchange(QByteArray::fromHex("10ff000b000300"));
    const bool legacy = root.startsWith("\x10\xff\x8f") && quint8(root[5]) == 1;
    const int firmwareIndex = legacy ? 0 : featureIndex(root, 4);
    // A missing or newer firmware feature says nothing about the directory.
    // Only an explicit HID++ 1 reply rules out a second ROOT lookup.
    const auto pairing = legacy ? QByteArray{} : exchange(QByteArray::fromHex("10ff000c189400"));
    const int pairingIndex = featureIndex(pairing, 0);
    // Two different features cannot own the same index. Never dispatch
    // either getter through an ambiguous mapping.
    const bool collision = !root.isEmpty() && !root[2] && root[4] &&
                           !pairing.isEmpty() && !pairing[2] && pairing[4] == root[4];
    const bool usePairing = pairingIndex > 0 && !collision;

    // HID++ 1.0 GET_LONG_REGISTER 0xb5. Validate the echoed subregister.
    const auto query = [&](int selector) {
        auto packet = QByteArray::fromHex("10ff83b5000000");
        packet[4] = char(selector);
        return exchange(packet);
    };
    // Keep a single directory throughout the survey. The 1894 getters
    // use one-based slots and different offsets from the B5 registers.
    const auto payload = [](const QByteArray &reply) {
        return reply.startsWith("\x11\xff\x83") ? reply.mid(4) : QByteArray{};
    };
    const auto info = usePairing ? readFeature(exchange, pairingIndex, 1, 1, 0) : payload(query(0x03));
    const int limit = info.isEmpty() ? 0 : quint8(info[usePairing ? 2 : 6]);
    const int capacity = limit >= 1 && limit <= 6 ? limit : 0;
    struct Pairing {
        int product = 0;
        bool unreported = false;
    };
    const auto storedProduct = [&](int slot) -> Pairing {
        // With no capacity reading the caller only visits slots seen by
        // Linux. Their individual directory records can still be readable.
        if (capacity && slot > capacity)
            return {};
        QByteArray record;
        if (usePairing) {
            record = readFeature(exchange, pairingIndex, 6, slot + 1, slot);
        } else {
            const auto reply = query(0x1f + slot);
            // C547 returns RESOURCE_ERROR for a position with no visible
            // device. This does not prove that the position is free.
            if (reply.startsWith("\x10\xff\x8f") && reply[5] == 9)
                return {.unreported = true};
            record = payload(reply);
        }
        if (record.isEmpty() || (usePairing && quint8(record[0]) != slot))
            return {};
        const int offset = usePairing ? 2 : 3;
        return {(quint8(record[offset]) << 8) | quint8(record[offset + 1])};
    };
    QVariantList rows;
    bool conflict = false, incomplete = !capacity;
    for (int index = 1; index <= 6 && !stop.stop_requested(); ++index) {
        const auto child = children.constFind(index);
        if (index > capacity && child == children.cend())
            continue;
        const auto [id, unreported] = storedProduct(index);
        const bool known = id && id != 0xffff;
        if (!known && child == children.cend()) {
            incomplete |= !unreported;
            continue;
        }
        const bool mismatch = child != children.cend() &&
            (!child.value() || (capacity && index > capacity) || (known && id != child.value()));
        rows.append(QVariantMap{{"position", index}, {"stored", known ? model(id) : QString()},
                                {"detected", child == children.cend() ? QString() : model(child.value())},
                                {"conflict", mismatch}});
        incomplete |= !known;
        conflict |= mismatch;
    }
    // GET_REGISTER 02 reports a total, independently of the B5 directory.
    // The last byte is a different counter. Neither identifies an awake
    // peripheral or establishes that a pairing slot can be used.
    const auto connections = exchange(QByteArray::fromHex("10ff8102000000"));
    const auto receiver = collision ? ReceiverInfo{} : receiverInfo(exchange, firmwareIndex);
    if (stop.stop_requested())
        return {};
    QVariantMap result{{"capacity", capacity}, {"records", rows}};
    if (connections.startsWith("\x10\xff\x81") && quint8(connections[5]) <= (capacity ? capacity : 6)) {
        result.insert("connections", int(quint8(connections[5])));
        incomplete |= quint8(connections[5]) > rows.size();
    }
    // B5 includes the echoed selector at byte zero. Feature 0003 does not.
    std::optional<quint8> variant;
    if (!usePairing && !info.isEmpty())
        variant = quint8(info[9]);
    const auto role = receiverRole(variant, receiver.variant);
    if (!role.isEmpty())
        result.insert("role", role);
    if (!receiver.version.isEmpty())
        result.insert("firmware", receiver.version);
    if (conflict)
        result.insert("issue", "Receiver and Linux disagree. Reconnect and refresh.");
    else if (incomplete)
        result.insert("issue", "Some pairing records are unavailable. Wake the device and refresh.");
    return result;
}

namespace
{
QMap<QByteArray, Receiver> inventory(const QDir &bus, const QStringList &names, std::stop_token stop)
{
    QMap<QByteArray, Receiver> receivers;
    const auto firmware = logitech::receiverFirmware.prefix();
    for (const auto &name : names) {
        if (stop.stop_requested())
            return {};
        const auto node = bus.filePath(name);
        QFile file(node + "/uevent");
        if (!file.open(QIODevice::ReadOnly))
            continue;
        QByteArray physical;
        for (const auto &line : file.readAll().split('\n'))
            if (line.startsWith("HID_PHYS="))
                physical = line.mid(9);
        const auto slash = physical.lastIndexOf('/');
        if (!physical.startsWith("usb-") || slash <= 4)
            continue;
        const auto port = physical.first(slash);
        const auto interface = QByteArrayView(physical).sliced(slash + 1);
        if (name.startsWith(firmware)) {
            // C547's alternate firmware interface can appear before the old
            // children disappear. It is never a source of pairing records.
            if (hardware::usbInterfacePort(physical).isEmpty())
                continue;
            auto &entry = receivers[port];
            entry.firmwareInterface = true;
            entry.instances.append(name);
        } else if (interface == "input2" && name.startsWith("0003:046D:C547.")) {
            auto &entry = receivers[port];
            entry.ambiguous |= !entry.node.isEmpty();
            entry.node = node;
            entry.controlPath = physical;
            entry.instances.append(name);
        } else if (const int index = slotAddress(physical)) {
            auto &entry = receivers[port];
            entry.instances.append(name);
            auto &children = entry.children;
            children[index] = children.contains(index) ? 0 : name.mid(10, 4).toInt(nullptr, 16);
            if (children[index])
                entry.attachments.insert(index, name);
            else
                entry.attachments.remove(index);
        }
    }
    return receivers;
}
} // namespace

QVariantList scan(const QString &root, std::stop_token stop, const Read &transport)
{
    const auto names = [&] { return QDir(root).entryList({"0003:046D:????.*"}, QDir::Dirs); };
    const auto before = names();
    const auto receivers = inventory(QDir(root), before, stop);
    QMap<QByteArray, QVariantMap> reports;
    for (auto it = receivers.cbegin(); it != receivers.cend() && !stop.stop_requested(); ++it)
        if (!it->node.isEmpty() && !it->firmwareInterface)
            reports.insert(it.key(), probe(*it, stop, transport));
    if (stop.stop_requested())
        return {};

    // A receiver can stay open while its virtual children are replaced.
    // HID instance numbers distinguish even a replug of the same model.
    const auto after = names();
    const auto current = before == after ? receivers : inventory(QDir(root), after, stop);
    QVariantList result;
    for (auto it = current.cbegin(); it != current.cend(); ++it) {
        if (stop.stop_requested())
            return {};
        if (it->firmwareInterface) {
            result.append(QVariantMap{{"firmwareInterface", true}});
            continue;
        }
        if (it->node.isEmpty())
            continue;
        auto report = reports.value(it.key());
        if (it->instances != receivers.value(it.key()).instances) {
            report = inspect(it->children, {});
            report.insert("issue", "Receiver connections changed. Refresh to check again.");
        }
        // Only the current, unique kernel child can supply a local name or
        // battery reading. Never resolve a stored pairing by model or slot.
        auto rows = report.value("records").toList();
        for (auto &row : rows) {
            auto record = row.toMap();
            const auto instance = it->attachments.value(record.value("position").toInt());
            if (!instance.isEmpty() && !record.value("conflict").toBool()) {
                record.insert("instance", instance);
                row = record;
            }
        }
        report.insert("records", rows);
        result.append(report);
    }
    return result;
}
}
