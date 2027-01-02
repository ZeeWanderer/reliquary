module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <algorithm>
#include <optional>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <tuple>
#include <utility>

module crosspoint.hardware;

namespace crosspoint::hardware
{
QString UsbId::prefix() const
{
    return QStringLiteral("0003:%1:%2.").arg(vendor, 4, 16, QChar('0')).arg(product, 4, 16, QChar('0')).toUpper();
}

namespace
{
std::optional<UsbId> parse(QStringView node)
{
    if (node.size() < 16 || !node.startsWith(u"0003:") || node[9] != ':' || node[14] != '.')
        return {};
    const auto part = [](QStringView value) {
        for (const auto c : value)
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')))
                return -1;
        return value.toInt(nullptr, 16);
    };
    const UsbId id{part(node.sliced(5, 4)), part(node.sliced(10, 4))};
    if (id.vendor < 1 || id.product < 0)
        return {};
    return id;
}

QString field(const QByteArray &record, const QByteArray &name)
{
    for (const auto &line : record.split('\n'))
        if (line.startsWith(name))
            return QString::fromUtf8(line.mid(name.size())).trimmed();
    return {};
}

void readPower(const QDir &supplies, Attachment *unit, OtherBatteries *other = nullptr)
{
    for (const auto &supply : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile record(supplies.filePath(supply + "/uevent"));
        if (!record.open(QIODevice::ReadOnly))
            continue;
        const auto info = record.readAll();
        const auto online = field(info, "POWER_SUPPLY_ONLINE=");
        if (field(info, "POWER_SUPPLY_PRESENT=") == "0" || online == "0") {
            if (unit)
                unit->offline = true;
            continue;
        }
        if (unit)
            unit->awake |= online == "1";
        bool valid = false;
        const auto level = field(info, "POWER_SUPPLY_CAPACITY=").toInt(&valid);
        if (!valid || level < 0 || level > 100)
            continue;
        const auto status = field(info, "POWER_SUPPLY_STATUS=");
        const auto state = status == "Charging" ? ChargeState::Charging
                   : status == "Discharging" ? ChargeState::Discharging
                   : status == "Full" ? ChargeState::Full : ChargeState::Unknown;
        if (unit) {
            unit->percent = level;
            unit->state = state;
        } else if (other && online == "1" && field(info, "POWER_SUPPLY_TYPE=") == "Battery" &&
                   field(info, "POWER_SUPPLY_SCOPE=") == "Device") {
            const auto name = field(info, "POWER_SUPPLY_MODEL_NAME=").simplified().left(48);
            if (!name.isEmpty() && std::ranges::all_of(name, [](QChar c) { return c.isPrint(); }))
                other->readings.append(Battery{name, level, state});
        }
    }
}

struct Group {
    Attachment unit{};
    QString inputSerial, controlSerial;
    bool control = false;
    bool receiverChild = false;
};
}

QByteArrayView usbInterfacePort(QByteArrayView physical)
{
    const auto slash = physical.lastIndexOf('/');
    if (!physical.startsWith("usb-") || slash <= 4)
        return {};
    const auto interface = physical.sliced(slash + 1);
    if (!interface.startsWith("input") || interface.size() == 5 ||
        !std::ranges::all_of(interface.sliced(5), [](char c) { return c >= '0' && c <= '9'; }))
        return {};
    return physical.first(slash);
}

bool matchesDevice(int fd, const QString &canonicalPath)
{
    struct stat st{};
    if (canonicalPath.isEmpty() || ::fstat(fd, &st) || !S_ISCHR(st.st_mode))
        return false;
    const auto link = QStringLiteral("/sys/dev/char/%1:%2").arg(major(st.st_rdev)).arg(minor(st.st_rdev));
    return QFileInfo(link).canonicalFilePath() == canonicalPath;
}

std::optional<UsbId> deviceAt(const QString &path)
{
    const int pos = path.lastIndexOf("/0003:");
    if (pos < 0)
        return {};
    const auto rest = QStringView(path).sliced(pos + 1);
    const auto end = rest.indexOf('/');
    return parse(end < 0 ? rest : rest.first(end));
}

QList<Attachment> scan(const QString &root, const Resolve &resolve, Survey survey, OtherBatteries *other)
{
    if (other)
        other->readings.clear();
    const QDir dir(root);
    // The order is a provider preference only. Always separate products
    // and vendors, including devices that reuse the same port or serial.
    using Key = std::tuple<int, int, int, QString>;
    QMap<Key, Group> ports;
    QSet<std::pair<int, QString>> firmwarePorts;
    const bool details = survey != Survey::Basic;
    const bool paths = survey != Survey::Power;
    for (const auto &node : dir.entryList({"0003:????:????.*"}, QDir::Dirs, QDir::Name)) {
        const auto id = parse(node);
        if (!id)
            continue;
        const auto route = resolve(*id);
        const char *driver = !route && details && other && other->driver ? other->driver(*id) : nullptr;
        if (!route && !driver)
            continue;
        QFile file(dir.filePath(node + "/uevent"));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const auto data = file.readAll();
        if (driver) {
            // Stop here, before reading identity, input or command paths.
            if (field(data, "DRIVER=") == driver)
                readPower(QDir(dir.filePath(node + "/power_supply")), nullptr, other);
            continue;
        }
        const auto physical = field(data, "HID_PHYS=");
        if (route->role == Role::ReceiverFirmware) {
            const auto bytes = physical.toUtf8();
            const auto port = usbInterfacePort(bytes);
            if (!port.isEmpty())
                firmwarePorts.insert({id->vendor, QString::fromUtf8(port)});
            continue;
        }
        const auto port = physical.section("/input", 0, 0);
        if (port.isEmpty())
            continue;
        auto &group = ports[{route->order, id->vendor, id->product, port}];
        group.receiverChild = route->role == Role::ReceiverChild;
        auto &unit = group.unit;
        unit.id = *id;
        unit.model = route->model;
        unit.port = port;
        if (details) {
            if (!unit.instance.isEmpty())
                unit.instance += '+';
            unit.instance += node;
        }
        auto serial = field(data, "HID_UNIQ=");
        if (route->serial)
            serial = route->serial(serial);
        if (!serial.isEmpty()) {
            unit.ambiguous |= !unit.serial.isEmpty() && unit.serial != serial;
            unit.serial = serial;
        }
        bool present = false;
        const int iface = physical.section("/input", 1).section(':', 0, 0).toInt(&present);
        if (present && iface >= 0 && iface == route->keys) {
            unit.ambiguous |= !unit.inputDirectory.isEmpty();
            unit.inputDirectory = dir.absoluteFilePath(node + "/input");
            group.inputSerial = serial;
        }
        if (present && iface >= 0 && iface == route->command) {
            unit.ambiguous |= group.control;
            group.control = true;
            group.controlSerial = serial;
            const QDir nodes(dir.filePath(node + "/hidraw"));
            const auto raw = nodes.entryList({"hidraw*"}, QDir::Dirs);
            unit.ambiguous |= raw.size() > 1;
            if (paths && raw.size() == 1)
                unit.endpoint = nodes.absoluteFilePath(raw.first());
        }
        if (details && route->needsUsbPath) {
            QDir usb(QDir(dir.filePath(node)).canonicalPath());
            if (usb.cdUp() && usb.cdUp() && usb.path().startsWith("/sys/devices/"))
                unit.usbPath = usb.path().mid(4) + "/";
        } else if (details) {
            readPower(QDir(dir.filePath(node + "/power_supply")), &unit);
        }
    }

    // Firmware and normal nodes may coexist in either enumeration order.
    // Retire stale children before counting identities or exposing paths.
    if (!firmwarePorts.isEmpty())
        ports.removeIf([&](auto it) {
            const auto &unit = it->unit;
            return it->receiverChild && firmwarePorts.contains({unit.id.vendor, unit.port});
        });
    const auto identity = [](const Attachment &unit) {
        return std::tuple(unit.id.vendor, unit.id.product, unit.serial);
    };
    QMap<std::tuple<int, int, QString>, int> counts;
    for (const auto &group : std::as_const(ports))
        ++counts[identity(group.unit)];
    QList<Attachment> result;
    for (auto &group : ports) {
        auto &unit = group.unit;
        unit.unique = !unit.serial.isEmpty() && !unit.ambiguous && counts.value(identity(unit)) == 1 &&
                      (!group.control || group.controlSerial == unit.serial);
        if (!paths || unit.ambiguous || group.inputSerial != unit.serial)
            unit.inputDirectory.clear();
        if (unit.ambiguous)
            unit.endpoint.clear();
        result.append(std::move(unit));
    }
    return result;
}
}
