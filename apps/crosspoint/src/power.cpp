module;
#include <QByteArray>
#include <QJsonObject>
#include <QStringList>
#include <QVariantMap>
#include <optional>

module crosspoint.power;
import crosspoint.effects;

namespace crosspoint
{
std::optional<PowerPlan> PowerPlan::read(const QJsonValue &stored)
{
    if (stored.isUndefined())
        return PowerPlan{};
    return stored.isObject() ? parse(stored.toObject()) : std::nullopt;
}

std::optional<PowerPlan> PowerPlan::parse(const QJsonObject &fields)
{
    PowerPlan plan;
    const auto defaults = plan.fields();
    for (auto it = fields.begin(); it != fields.end(); ++it)
        if (!defaults.contains(it.key()) || it.value().type() != defaults.value(it.key()).type())
            return std::nullopt;
    plan.idle = fields.value("idle").toInt(fields.contains("idle") ? -1 : 0);
    plan.dark = fields.value("dark").toInt(fields.contains("dark") ? -1 : 0);
    plan.level = fields.value("level").toInt(fields.contains("level") ? -1 : plan.level);
    plan.effect = fields.value("effect").toString(plan.effect);
    plan.color = fields.value("color").toString(plan.color).toLower();
    plan.low = fields.value("low").toString(plan.low);
    const auto hex = plan.color.mid(1).toLatin1();
    if (!QList<int>{0, 1, 2, 5, 10, 15}.contains(plan.idle) ||
        !QList<int>{0, 1, 2, 5, 10, 15, 30, 60}.contains(plan.dark) ||
        (plan.dark && plan.dark <= plan.idle) || plan.level < 1 || plan.level > 100 ||
        !QStringList{"dim", "fixed", "breathe"}.contains(plan.effect) ||
        !QStringList{"none", "off", "red", "pulse"}.contains(plan.low) ||
        !plan.color.startsWith('#') || hex.size() != 6 || QByteArray::fromHex(hex).toHex() != hex)
        return std::nullopt;
    return plan;
}

QJsonObject PowerPlan::fields() const
{
    return {{"idle", idle}, {"dark", dark}, {"level", level}, {"effect", effect}, {"color", color}, {"low", low}};
}

bool PowerPlan::store(QJsonObject &index, const QString &unit, const QJsonObject &fields)
{
    const auto raw = index.value("keyboardPower");
    if (unit.isEmpty() || (!raw.isUndefined() && !raw.isObject()) || !parse(fields))
        return false;
    auto plans = raw.toObject();
    if (fields.isEmpty())
        plans.remove(unit);
    else
        plans.insert(unit, fields);
    if (plans.isEmpty())
        index.remove("keyboardPower");
    else
        index.insert("keyboardPower", plans);
    return true;
}

static constexpr int lowThreshold = 15;

bool PowerPlan::batteryRecovered(const QVariantMap &device)
{
    const auto direction = device.value("discharging");
    return device.value("charge", -1).toInt() >= lowThreshold || (direction.isValid() && !direction.toBool());
}

QString PowerPlan::stage(bool inactive, bool blackout, const QVariantMap &device) const
{
    if (dark && blackout)
        return "dark";
    const int charge = device.value("charge", -1).toInt();
    if (low != "none" && charge >= 0 && charge < lowThreshold && device.value("discharging").toBool())
        return "low";
    return idle && inactive ? QStringLiteral("idle") : QString{};
}

Lighting powerLighting(QVariantMap values, QVariantMap palette, const PowerPlan &plan, const QString &stage,
                       KeyLayout layout)
{
    const bool low = stage == "low" && plan.low != "none";
    if (stage != "idle" && stage != "dark" && !low)
        return lighting(values, palette, 0, layout);
    const int normal = values.value("brightness").toInt();
    // Power saving can never wake a dark keyboard or brighten a dim one.
    const bool dark = stage == "dark" || (low && plan.low == "off") || values.value("pattern") == "off";
    values["brightness"] = dark ? 0 : (normal * plan.level + 50) / 100;
    values["typing"] = "off";
    if (dark) {
        values["pattern"] = "off";
    } else if (low || plan.effect != "dim") {
        const bool breathe = low ? plan.low == "pulse" : plan.effect == "breathe";
        values["pattern"] = breathe ? "breathe" : "fixed";
        values["period"] = 5000;
        palette["background"] = low ? QStringLiteral("#ff0000") : plan.color;
        palette.remove("colors");
        palette.remove("painted");
    }
    auto result = lighting(values, palette, 0, layout);
    result.saving = true;
    return result;
}
} // namespace crosspoint
