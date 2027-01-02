module;
#include <QJsonObject>
#include <QString>
#include <QVariantMap>
#include <optional>

export module crosspoint.power;
import crosspoint.effects;

export namespace crosspoint
{
// Device preferences. A zero timeout means Never, in both columns.
// Both clocks measure from the last activity on the seat.
struct PowerPlan {
    int idle = 0, dark = 0, level = 25;
    QString effect = "dim", color = "#00ffff", low = "none";
    // Only an absent plan means defaults. Never coerce a damaged entry to {}.
    static std::optional<PowerPlan> read(const QJsonValue &stored);
    static std::optional<PowerPlan> parse(const QJsonObject &fields);
    // Empty clears the device. Preserve the stored shape of every other plan.
    static bool store(QJsonObject &index, const QString &unit, const QJsonObject &fields);
    QJsonObject fields() const;
    bool enabled() const { return idle || dark || low != "none"; }
    static bool batteryRecovered(const QVariantMap &device);
    QString stage(bool inactive, bool blackout, const QVariantMap &device) const;
    bool operator==(const PowerPlan &) const = default;
};

Lighting powerLighting(QVariantMap values, QVariantMap palette, const PowerPlan &plan, const QString &stage,
                       KeyLayout layout = KeyLayout::US);
} // namespace crosspoint
