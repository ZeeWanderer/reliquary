module;
#include <QMap>
#include <QMutex>
#include <QVariantList>
#include <stop_token>
#include <utility>

module crosspoint.devices;
import crosspoint.paths;

namespace crosspoint
{
QVariantMap batteryReading(int percent, ChargeState state)
{
    if (percent < 0 || percent > 100)
        return {};
    auto label = QString::number(percent) + "%";
    if (state == ChargeState::Charging)
        label += " charging";
    else if (state == ChargeState::Full)
        label += " full";
    QVariantMap reading{{"charge", percent}, {"battery", label}};
    // A low percentage alone cannot establish direction or rearm a dismissed warning.
    if (state != ChargeState::Unknown)
        reading.insert("discharging", state == ChargeState::Discharging);
    return reading;
}

namespace
{
Inventory &inventory()
{
    static Inventory instance({logitechProvider()});
    return instance;
}
}

Inventory::Inventory(QList<DeviceProvider> entries) : providers(std::move(entries)) {}

const DeviceProvider *Inventory::provider(hardware::UsbId id) const
{
    const DeviceProvider *found = nullptr;
    for (const auto &entry : providers) {
        if (entry.vendor != id.vendor)
            continue;
        if (found)
            return nullptr; // Two providers claiming one vendor cannot authorize a route.
        found = &entry;
    }
    return found;
}

DeviceAdapter Inventory::adapter(const hardware::Traits &info) const
{
    const auto *entry = provider(info.id);
    return entry && entry->adapter ? entry->adapter(info) : DeviceAdapter::None;
}

DeviceAdapter deviceAdapter(const hardware::Traits &info)
{
    return inventory().adapter(info);
}

bool acceptsGrant(const QVariantMap &row, hardware::Kind kind, InputGrant grant)
{
    if (row.value("uid").toString().isEmpty() || !row.value("online").toBool() ||
        !row.value("identified").toBool() || row.value("provisional").toBool() ||
        row.value("unconfirmed").toBool())
        return false;
    const auto info = hardware::traits(row);
    if (info.kind != kind || deviceAdapter(info) != DeviceAdapter::Hidpp)
        return false;
    switch (grant) {
    case InputGrant::Lighting: return kind == hardware::Kind::Keyboard && info.services.lighting;
    case InputGrant::GameMode: return kind == hardware::Kind::Keyboard && info.services.gameMode;
    case InputGrant::Assignments: return info.services.assignments;
    case InputGrant::Sensitivity: return info.mouseOutput(false);
    }
    return false;
}

bool headsetAudio(const hardware::Traits &info)
{
    return info.services.audio && deviceAdapter(info) == DeviceAdapter::Centurion;
}

bool headsetBatteryReader(const hardware::Traits &info)
{
    return info.services.battery && deviceAdapter(info) == DeviceAdapter::Centurion;
}

QVariantList Inventory::scan(const QString &root, hardware::Survey survey, QVariantList *batteryOnly) const
{
    const bool details = survey != hardware::Survey::Basic;
    const bool power = survey == hardware::Survey::Power;
    QVariantList result;
    hardware::OtherBatteries other{[this](hardware::UsbId id) {
        const auto *entry = provider(id);
        return entry && entry->batteryDriver ? entry->batteryDriver(id) : nullptr;
    }, {}};
    const auto ports = hardware::scan(root, [this](hardware::UsbId id) {
        const auto *entry = provider(id);
        return entry && entry->route ? entry->route(id) : std::optional<hardware::Route>{};
    }, survey, batteryOnly ? &other : nullptr);
    if (batteryOnly) {
        batteryOnly->clear();
        for (const auto &battery : std::as_const(other.readings)) {
            auto reading = batteryReading(battery.percent, battery.state);
            reading.insert("name", battery.model);
            batteryOnly->append(reading);
        }
    }
    QMap<QString, int> copies;
    for (const auto &port : ports)
        ++copies[hardware::routeKey(port.id, port.model)];
    for (const auto &port : ports) {
        const auto &model = port.model;
        if (model.family.isEmpty() || model.kind == hardware::Kind::Unknown)
            continue;
        const auto key = hardware::routeKey(port.id, model);
        const auto id = deviceId(key, port.unique ? port.serial : QString(), port.port);
        auto item = hardware::describe(port.id, model);
        const auto info = hardware::traits(item);
        item.insert("uid", id);
        item.insert("online", true);
        if (copies.value(key) > 1)
            item.insert("name", model.name + " · " + id.left(4));
        item.insert("identified", port.unique);
        // A cable with no usable serial can still prove its unit. Never
        // admit an ambiguous input interface or anonymous radio route.
        const bool cable = info.cable() && (model.allowDuplicateCableSerial || port.serial.isEmpty());
        if (!power && !port.ambiguous && (cable || port.unique) && model.services.identity)
            item.insert("endpoint", port.endpoint);
        if (!power && model.services.identity && (port.unique || cable) && !port.inputDirectory.isEmpty())
            item.insert("inputDirectory", port.inputDirectory);
        if (details) {
            item.insert("instance", port.instance);
            if (port.offline && info.radio()) {
                item.insert("online", false);
            } else {
                if ((power || root == "/sys/bus/hid/devices") && port.awake)
                    item.insert("powerOnline", true);
                item.insert(batteryReading(port.percent, port.state));
            }
            // Only the bridge can confirm that the headset is awake.
            item.insert("presence", !item.value("online").toBool() ? "offline" :
                                    info.receiver() ? "receiver" : "online");
        }
        if (!port.usbPath.isEmpty())
            item.insert("usbPath", port.usbPath);
        result.append(item);
    }
    return result;
}

QVariantList discover(const QString &root, bool details, QVariantList *batteryOnly)
{
    return inventory().scan(root, details ? hardware::Survey::Detailed : hardware::Survey::Basic, batteryOnly);
}

QVariantList Inventory::connected(const QString &root, const QString &directory,
                                  QVariantList *batteryOnly, const QString &recheckEndpoint, const QString &controlOwner)
{
    // Cache identity only for a whole attachment. Reads stay on the worker.
    QMutexLocker guard(&mutex);
    auto rows = scan(root, hardware::Survey::Detailed, batteryOnly);
    QMap<QString, UnitFacts> current;
    QMap<QString, int> layouts;
    auto result = resolveConnections(std::move(rows), directory, [&](const QVariantMap &row) -> QString {
        const auto info = hardware::traits(row);
        const auto *entry = provider(info.id);
        if (!entry || !entry->identify)
            return {};
        const auto endpoint = row.value("endpoint").toString();
        const auto key = endpoint + '/' + row.value("instance").toString() + '/' + row.value("uid").toString();
        auto facts = attached.value(key);
        // Fresh control may follow a device from cable to radio without
        // knowing the endpoint. Never use a cached pairing as its proof.
        const bool checkRadio = info.radio() && !controlOwner.isEmpty() && recheckEndpoint.isEmpty() &&
                                (!radioOwners.contains(endpoint) || radioOwners.value(endpoint) == controlOwner);
        if (facts.serial.isEmpty() || endpoint == recheckEndpoint || checkRadio) {
            const auto route = row.value("identified").toBool() ? row.value("uid").toString() : QString{};
            try {
                facts = entry->identify(endpoint, route, info.services.layout);
            } catch (const QString &) {
                return {};
            }
        }
        if (facts.serial.isEmpty())
            return {};
        if (!info.services.layout || facts.layout)
            current.insert(key, facts);
        if (info.services.layout)
            layouts.insert(endpoint, facts.layout.value_or(-1));
        return facts.serial;
    });
    radioOwners.clear();
    for (auto &item : result) {
        auto row = item.toMap();
        if (!row.value("verified").toBool())
            continue;
        const auto info = hardware::traits(row);
        if (info.radio())
            radioOwners.insert(row.value("endpoint").toString(), row.value("uid").toString());
        if (!info.services.layout)
            continue;
        const int layout = layouts.value(row.value("endpoint").toString(), -1);
        if (layout < 0)
            row["retryIdentity"] = true;
        else
            row["keyboardLayout"] = layout;
        item = row;
    }
    attached = std::move(current);
    return result;
}

QVariantList connectedDevices(const QString &root, const QString &directory)
{
    return root == "/sys/bus/hid/devices" ? inventory().connected(root, directory) : discover(root, true);
}

bool keyboardLayoutPending(const QVariantMap &unit)
{
    return hardware::traits(unit).services.layout && unit.value("verified").toBool() && !unit.contains("keyboardLayout");
}

namespace
{
QVariantMap target(const QVariantList &devices, const QString &id, const QString &expectedEndpoint)
{
    for (const auto &item : devices) {
        const auto unit = item.toMap();
        if (unit.value("uid") != id)
            continue;
        const auto endpoint = unit.value("endpoint").toString();
        if (unit.value("online").toBool() && !endpoint.isEmpty() &&
            (expectedEndpoint.isEmpty() || expectedEndpoint == endpoint))
            return unit;
        break;
    }
    return {};
}
}

QVariantMap Inventory::control(const QString &root, const QString &directory, const QString &id,
                               const QString &expectedEndpoint)
{
    return target(connected(root, directory, nullptr, expectedEndpoint, id), id, expectedEndpoint);
}

QVariantMap controlDevice(const QString &root, const QString &id, const QString &expectedEndpoint)
{
    // Disposable sysfs fixtures have no device descriptors.
    const auto unit = root == "/sys/bus/hid/devices"
        ? inventory().control(root, configDirectory(), id, expectedEndpoint)
        : target(discover(root, true), id, expectedEndpoint);
    if (deviceAdapter(hardware::traits(unit)) != DeviceAdapter::Hidpp)
        return {};
    return unit;
}

QVariantList powerDevices(const QString &root, QVariantList *batteryOnly)
{
    if (root != "/sys/bus/hid/devices")
        return inventory().scan(root, hardware::Survey::Power, batteryOnly);
    return inventory().power(root, configDirectory(), batteryOnly);
}

QVariantList Inventory::power(const QString &root, const QString &directory, QVariantList *batteryOnly)
{
    auto rows = connected(root, directory, batteryOnly);
    for (auto &item : rows) {
        auto row = item.toMap();
        if (hardware::traits(row).cable() && row.value("verified").toBool() && row.value("route").toString().isEmpty())
            row.insert("usbObservation", usbObservation(directory, row.value("instance").toString(),
                                                        row.value("uid").toString()));
        for (const auto *field : {"endpoint", "inputDirectory", "route"})
            row.remove(field);
        item = row;
    }
    return rows;
}

QVariantMap wiredBattery(const QString &instance, std::stop_token stop)
{
    return inventory().wiredBattery("/sys/bus/hid/devices", instance, stop);
}

QVariantMap Inventory::wiredBattery(const QString &root, const QString &instance, std::stop_token stop) const
{
    // The Linux HID++ supply may mark its cached percentage offline
    // throughout charging. Never promote that value or poll a sleeping radio.
    if (instance.isEmpty() || stop.stop_requested())
        return {};
    for (const auto &item : scan(root, hardware::Survey::Detailed)) {
        const auto row = item.toMap();
        const auto info = hardware::traits(row);
        if (row.value("instance") != instance || !info.cable() || !info.services.cableBattery)
            continue;
        const auto path = row.value("endpoint").toString();
        if (path.isEmpty() || stop.stop_requested())
            return {};
        if (row.contains("charge")) {
            QVariantMap reading{{"charge", row.value("charge")}, {"battery", row.value("battery")}};
            if (row.contains("discharging"))
                reading.insert("discharging", row.value("discharging"));
            return reading;
        }
        const auto *entry = provider(info.id);
        if (!entry || !entry->battery)
            return {};
        try {
            const auto route = row.value("identified").toBool() ? row.value("uid").toString() : QString{};
            return entry->battery(path, route, stop);
        } catch (const QString &) {
            // A busy or departing interface has no confirmed level.
            return {};
        }
    }
    return {};
}
} // namespace crosspoint
