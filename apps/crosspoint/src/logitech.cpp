module;
#include <QByteArray>
#include <QString>
#include <optional>

module crosspoint.logitech;
import crosspoint.hardware;

namespace crosspoint::logitech
{
const Family *family(HidppModel model)
{
    const Family *match = nullptr;
    for (const auto &entry : products) {
        if (entry.family.hidpp != model)
            continue;
        if (entry.family.identity.isEmpty() || (match && match != &entry.family))
            return nullptr;
        match = &entry.family;
    }
    return match;
}

const Product *product(UsbId id)
{
    for (const auto &entry : products)
        if (entry.id == id)
            return &entry;
    return nullptr;
}

const Product *endpoint(const QString &path, Kind kind)
{
    const auto id = hardware::deviceAt(path);
    const auto *entry = id ? product(*id) : nullptr;
    return entry && entry->family.kind == kind ? entry : nullptr;
}

const Product &commandDevice(const QString &path, std::optional<HidppModel> expected)
{
    const auto id = hardware::deviceAt(path);
    const auto *entry = id ? product(*id) : nullptr;
    if (!entry || !entry->family.hidpp || (expected && entry->family.hidpp != expected) ||
        family(*entry->family.hidpp) != &entry->family)
        throw QStringLiteral("The device changed. Reconnect and try again.");
    return *entry;
}

namespace
{
QString cableSerial(const QString &serial)
{
    // hid-logitech-hidpp can publish aa-bb-cc-dd on the control
    // interface while the USB siblings publish AABBCCDD.
    if (serial.size() != 8 && serial.size() != 11)
        return serial;
    const auto text = serial.toLatin1();
    const auto unit = QByteArray::fromHex(text);
    if (unit.size() != 4 || unit.toHex(text.size() == 8 ? '\0' : '-').compare(text, Qt::CaseInsensitive))
        return serial;
    return QString::fromLatin1(unit.toHex().toUpper());
}
}

QString interfaceSerial(const Product &entry, const QString &serial)
{
    return entry.cable() ? cableSerial(serial) : serial;
}

hardware::Peripheral Product::description() const
{
    using hardware::Transport;
    const auto transport = cable() ? Transport::Cable : wireless() ? Transport::Radio : Transport::Receiver;
    auto services = family.services;
    services.cableBattery &= cable();
    return {.kind = family.kind, .transport = transport, .family = family.key, .name = name,
            .link = cable() ? "USB" : wireless() ? "LIGHTSPEED" : "USB receiver",
            .connectedLink = link == Link::Receiver ? "LIGHTSPEED" : "",
            .services = services,
            .savedRouteKey = legacyRoute ? QString::number(id.product, 16).rightJustified(4, '0').toUpper() : QString{},
            .savedUnitKey = QString::fromLatin1(family.savedUnitKey),
            .allowDuplicateCableSerial = cable() && family.allowDuplicateCableSerial};
}

QString Product::routeKey() const
{
    return hardware::routeKey(id, description());
}

std::optional<hardware::Route> route(UsbId id)
{
    if (id == receiverFirmware)
        return hardware::Route{.role = hardware::Role::ReceiverFirmware};
    const auto *entry = product(id);
    if (!entry)
        return {};
    return hardware::Route{.order = int(entry - products), .command = entry->family.hidpp ? 2 : -1,
                           .keys = entry->keys, .needsUsbPath = entry->link == Link::Receiver,
                           .serial = entry->cable() ? cableSerial : nullptr,
                           .role = entry->wireless() ? hardware::Role::ReceiverChild : hardware::Role::Device,
                           .model = entry->description()};
}

const char *batteryDriver(UsbId id)
{
    return id.vendor == vendor ? "logitech-hidpp-device" : nullptr;
}
}
