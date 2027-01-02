module;
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <stdexcept>

module crosspoint.inspection:power_p;
import :revision_p;
import :owner_p;
import crosspoint.power;
import crosspoint.profiles;

namespace crosspoint::inspection
{
namespace
{
QString powerRevision(const QJsonObject &index, const QString &unit, const QJsonObject &input, bool replace)
{
    const QJsonObject request{{"keyboardPower", input}, {"device", unit}, {"replace", replace}, {"index", index}};
    return revisionOf(request);
}
}

QJsonObject keyboardStatus(const QJsonObject &index, const QString &unit)
{
    const auto choices = keyboardSettings(index);
    const QJsonObject saved{{"lighting", choices.contains(unit)}, {"typing", choices.value(unit)}};
    return {{"device", unit}, {"savedAccess", saved}, {"live", sessionRequest({"--session-keyboard", unit})}};
}

QJsonObject keyboardPower(const QString &directory, const QJsonObject &index, const QString &tool,
                          const QJsonObject &args)
{
    const auto unit = args.value("device").toString();
    const auto plans = index.value("keyboardPower");
    const auto stored = plans.toObject().value(unit);
    const auto current = PowerPlan::read(stored);
    if ((!plans.isUndefined() && !plans.isObject()) || !current)
        throw std::runtime_error("Cannot read the saved keyboard power plan. Repair it before editing.");
    QJsonObject result{{"device", unit}, {"scope", "allProfiles"},
                       {"savedLightingAccess", keyboardSettings(index).contains(unit)}};
    const QJsonObject before{{"configured", !stored.isUndefined()}, {"settings", current->fields()}};
    if (tool == "power_status") {
        result.insert("plan", before);
        result.insert("live", sessionRequest({"--session-power", unit}));
    } else {
        if ((!index.isEmpty() && index.value("version") != 2) || index.contains("profiles"))
            throw std::runtime_error("Save the old profile format in the editor before editing power settings.");
        const bool replace = args.value("replace").toBool();
        const auto input = args.value("settings").toObject();
        if (!replace && input.isEmpty())
            throw std::runtime_error("Provide at least one power setting or use replace with empty settings to reset.");
        const auto revision = powerRevision(index, unit, input, replace);
        if (tool == "apply_power" && args.value("revision") != revision)
            throw std::runtime_error("Stale keyboard settings or different edits. Preview the power plan again.");
        auto fields = replace ? QJsonObject{} : stored.toObject();
        for (auto it = input.begin(); it != input.end(); ++it)
            fields.insert(it.key(), it.value());
        const auto next = PowerPlan::parse(fields);
        if (!next)
            throw std::runtime_error("Invalid power settings. Choose supported delays in minutes and set dark later than idle or to zero.");
        // Normal patches preserve sparse plans on no-op. A replacement
        // carries the exact saved fields, including when replaying undo.
        if (!replace) {
            if (*next == *current)
                fields = stored.toObject();
            else if (*next == PowerPlan{})
                fields = {};
            else if (input.contains("color"))
                fields.insert("color", next->color);
        }
        auto after = index;
        if (!PowerPlan::store(after, unit, fields))
            throw std::runtime_error("Cannot update the saved keyboard power plan.");
        const bool changed = after.value("keyboardPower").toObject().value(unit) != stored;
        result.insert("revision", revision);
        result.insert("before", before);
        result.insert("after", QJsonObject{{"configured", !fields.isEmpty()}, {"settings", next->fields()}});
        result.insert("changed", changed);
        result.insert("saved", false);
        if (tool == "apply_power" && changed) {
            if (index.isEmpty()) {
                after.insert("games", QJsonObject{});
                after.insert("version", 2);
            }
            if (readIndex(directory) != index || !saveIndex(directory, after))
                throw std::runtime_error("Could not save the keyboard plan. Review current settings and retry.");
            result.insert("saved", true);
            result.insert("undo", QJsonObject{{"device", unit}, {"replace", true}, {"settings", stored.toObject()},
                {"revision", powerRevision(after, unit, stored.toObject(), true)}});
            return result;
        }
    }
    if (readIndex(directory) != index)
        throw std::runtime_error("Keyboard preferences changed while reading. Retry with current settings.");
    return result;
}
} // namespace crosspoint::inspection
