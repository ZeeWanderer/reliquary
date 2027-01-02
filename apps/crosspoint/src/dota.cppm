module;
#include <QJsonObject>
#include <QVariantMap>
#include <array>
#include <optional>

export module crosspoint.dota;

export namespace crosspoint::dota
{
const QVariantMap &defaults();
const QVariantMap &commands();
const QVariantMap &categories();
QString binding(int index);
enum class Side { none, radiant, dire };
enum class Light { dark, ready, cooldown };
struct Match {
    bool connected = false, menu = false;
    Side team = Side::none;
    int health = -1, mana = -1;
    std::array<Light, 10> actions{};
    struct Warning {
        quint8 reports = 0;
        bool dark = false;
        bool operator==(const Warning &) const = default;
    };
    // Every keyboard can have a different threshold. Keep the finite
    // warning state for each percentage without retaining game reports.
    std::array<Warning, 101> warnings{};
    bool operator==(const Match &) const = default;
};
std::optional<Match> decode(const QJsonObject &message, const Match *previous);
Match preview(int scene, int elapsed);
}
