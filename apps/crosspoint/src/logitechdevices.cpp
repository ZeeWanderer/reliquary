module;
#include <QByteArray>
#include <QString>
#include <QVariantList>
#include <stop_token>

module crosspoint.devices;
import crosspoint.hid;
import crosspoint.hidpp;
import crosspoint.logitech;

namespace crosspoint
{
namespace
{
DeviceAdapter adapter(const hardware::Traits &info)
{
    const auto *entry = logitech::product(info.id);
    if (!entry)
        return DeviceAdapter::None;
    const auto model = hardware::traits(entry->id, entry->description());
    if (info.kind != model.kind || info.transport != model.transport || info.unitKey != model.unitKey)
        return DeviceAdapter::None;
    if (entry->family.hidpp && logitech::family(*entry->family.hidpp) == &entry->family)
        return DeviceAdapter::Hidpp;
    return entry->id == logitech::headset ? DeviceAdapter::Centurion : DeviceAdapter::None;
}

UnitFacts identify(const QString &endpoint, const QString &route, bool layout)
{
    Hid hid(endpoint, {}, route, Hid::Purpose::Identify);
    const hidpp::Request get = [&](int index, int command, const QByteArray &data) {
        return hid.request(index, command, data, 240);
    };
    const auto info = hidpp::deviceInfo(get, hidpp::feature(get, 0x0003, 4), hid.model(), hid.paired());
    UnitFacts facts{QString::fromLatin1(info.mid(1, 4).toHex())};
    if (layout && hid.model() == hidpp::Model::ProXTkl) {
        try {
            facts.layout = hidpp::keyboardLayout(get);
        } catch (const QString &) {
            // Retry the region independently of the unit read.
        }
    }
    return hid.attached() ? facts : UnitFacts{};
}

QVariantMap battery(const QString &endpoint, const QString &route, std::stop_token stop)
{
    Hid hid(endpoint, {}, route, Hid::Purpose::Identify);
    auto level = hidpp::unifiedBattery([&](int index, int function, const QByteArray &args) {
        if (stop.stop_requested())
            throw QStringLiteral("Battery check cancelled.");
        return hid.request(index, function, args, 240);
    });
    return hid.attached() && !stop.stop_requested() ? level : QVariantMap{};
}
}

QVariantMap logitechBattery(int percent, int status)
{
    // HID++ Unified Battery and Centurion 0104 share these four states.
    // Other codes must not create or dismiss a discharge warning.
    const auto state = status == 0 ? ChargeState::Discharging
                     : status == 1 || status == 2 ? ChargeState::Charging
                     : status == 3 ? ChargeState::Full : ChargeState::Unknown;
    return batteryReading(percent, state);
}

DeviceProvider logitechProvider()
{
    return {logitech::vendor, logitech::route, logitech::batteryDriver, identify, battery, adapter};
}

QVariantList samples()
{
    QVariantList list;
    for (int i = 0; i < 12; ++i) {
        const auto &sample = logitech::products[i == 3 ? 1 : i == 4 ? 0 : i % 3];
        auto item = hardware::describe(sample.id, sample.description());
        item.insert("uid", QString("sample-%1").arg(i));
        if (i >= 3)
            item.insert("name", QString(sample.name) + QString(" · %1").arg(1 + i / 3));
        item.insert("online", i != 4 && i != 8);
        list.append(item);
    }
    return list;
}
}
