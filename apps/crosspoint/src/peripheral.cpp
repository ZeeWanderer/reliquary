module;
#include <QString>
#include <QVariantMap>

module crosspoint.hardware;

namespace crosspoint::hardware
{
QString Traits::routeSlot() const
{
    // File-format keys. The radio slot predates support for other providers.
    if (cable())
        return QStringLiteral("USB");
    if (radio())
        return legacyRadio ? QStringLiteral("LIGHTSPEED") : QStringLiteral("radio");
    return {};
}

int Traits::page() const
{
    switch (kind) {
    case Kind::Keyboard: return 0;
    case Kind::Mouse: return 1;
    case Kind::Headset: return 2;
    case Kind::Unknown: return -1;
    }
    return -1;
}

Traits traits(const QVariantMap &row)
{
    return row.value("deviceTraits").value<Traits>();
}

namespace
{
QString provider(int vendor)
{
    return QStringLiteral("usb:%1:").arg(vendor, 4, 16, QChar('0'));
}

QVariantMap presentation(const Traits &info)
{
    const auto label = info.kind == Kind::Keyboard ? "Keyboard" : info.kind == Kind::Mouse ? "Mouse" :
                       info.kind == Kind::Headset ? "Headset" : "Peripheral";
    return {{"page", info.page()}, {"kind", label}, {"deviceTraits", QVariant::fromValue(info)}};
}
}

QString routeKey(UsbId id, const Peripheral &model)
{
    if (!model.savedRouteKey.isEmpty())
        return model.savedRouteKey;
    return provider(id.vendor) + "route:" + QString::number(id.product, 16);
}

Traits traits(UsbId id, const Peripheral &model)
{
    const QString unit = model.savedUnitKey.isEmpty() ? provider(id.vendor) + "unit:" + model.family
                                                      : model.savedUnitKey;
    return {id, model.kind, model.transport, model.services, unit,
            !model.savedRouteKey.isEmpty() && model.transport == Transport::Radio};
}

QVariantMap describe(UsbId id, const Peripheral &model)
{
    auto row = presentation(traits(id, model));
    row.insert("name", model.name);
    row.insert("product", model.name);
    row.insert("link", model.link);
    if (!model.connectedLink.isEmpty())
        row.insert("connectedLink", model.connectedLink);
    // A cable can have a charge reader but no current sample. The
    // editor offers the action on that route once the tray has a value.
    row.insert("batteryAction", model.transport == Transport::Radio &&
                                model.services.battery && model.services.assignments);
    return row;
}

QVariantMap saved(Kind kind)
{
    // A saved profile has no live interface or verified operations.
    return presentation({.kind = kind});
}
}
