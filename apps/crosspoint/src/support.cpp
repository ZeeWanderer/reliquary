module;
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QVariantList>

module crosspoint.support;
import crosspoint.devices;
import crosspoint.profiles;

namespace crosspoint
{
QJsonObject KeyboardAccess::fields() const
{
    return {{"lighting", lighting}, {"typing", typing}, {"assignments", assignments},
            {"gameMode", gameMode}, {"visualizer", visualizer}};
}

QMap<QString, KeyboardAccess> savedKeyboardAccess(const QJsonObject &index)
{
    QMap<QString, KeyboardAccess> saved;
    const auto lighting = keyboardSettings(index);
    for (auto it = lighting.cbegin(); it != lighting.cend(); ++it)
        saved[it.key()] = {.lighting=true, .typing=it.value()};
    for (const auto &id : keyboardGrants(index, "assignments"))
        saved[id].assignments = true;
    for (const auto &id : gameModeSettings(index))
        saved[id].gameMode = true;
    for (const auto &id : keyboardGrants(index, "visualizers"))
        saved[id].visualizer = true;
    return saved;
}

bool rosterSettingsChanged(const QJsonObject &before, const QJsonObject &after)
{
    for (const auto *field : {"keyboards", "profileOutputs", "games", "assignments", "gameMode",
                              "visualizers", "keyboardLinks", "unit"})
        if (before.value(field) != after.value(field))
            return true;
    return false;
}

namespace
{
bool supportsPanel(const hardware::Services &services, const QString &panel)
{
    if (panel == "lighting")
        return services.lighting;
    if (panel == "gameMode")
        return services.gameMode;
    if (panel == "assignments" || panel == "buttons")
        return services.assignments;
    if (panel == "sensitivity")
        return services.sensitivity;
    if (panel == "rate")
        return services.reportRate;
    return services.audio && (panel == "surround" || panel == "eq" || panel == "voice");
}
}

QString deviceInstrument(const QVariantMap &row)
{
    if (row.value("provisional").toBool())
        return {};
    const auto info = hardware::traits(row);
    switch (deviceAdapter(info)) {
    case DeviceAdapter::Hidpp:
        if (info.kind == hardware::Kind::Keyboard)
            return QStringLiteral("keyboard");
        if (info.kind == hardware::Kind::Mouse)
            return QStringLiteral("mouse");
        break;
    case DeviceAdapter::Centurion:
        if (info.kind == hardware::Kind::Headset)
            return QStringLiteral("headset");
        break;
    case DeviceAdapter::None:
        break;
    }
    return {};
}

QVariantList devicePanels(const QVariantMap &row, const QStringList &remembered)
{
    const auto info = hardware::traits(row);
    if (row.value("provisional").toBool())
        return {};
    auto panels = profilePanels(info.page());
    // A previously observed unit keeps its exact services when unplugged.
    // At a cold start, expose only panels already known for this saved unit.
    const bool saved = !info.id.vendor && !row.value("online").toBool();
    panels.removeIf([&](const QVariant &item) {
        const auto id = item.toMap().value("id").toString();
        return saved ? !remembered.contains(id) : !supportsPanel(info.services, id);
    });
    return panels;
}

QJsonObject deviceSummary(const QVariantMap &row)
{
    // Passive inspection describes profile support. Neither endpoint paths
    // nor private attachment identifiers belong in the CLI or MCP.
    QJsonArray panels, lockable;
    for (const auto &item : devicePanels(row)) {
        const auto id = item.toMap().value("id").toString();
        panels.append(id);
        if (routingPanel(id))
            lockable.append(id);
    }
    QJsonObject result{{"detected", true}, {"profilePanels", panels}, {"lockablePanels", lockable}};
    for (const auto field : {"name", "kind", "link", "identified", "online", "presence",
                             "charge", "battery", "discharging"})
        if (row.contains(field))
            result.insert(field, QJsonValue::fromVariant(row.value(field)));
    return result;
}
}
