module;
#include <QJsonObject>
#include <QVariantMap>
#include <optional>

export module crosspoint.counterstrike;

export namespace crosspoint::cs
{
QVariantMap defaults();
const QVariantMap &commands();
const QVariantMap &categories();

// The only part of a game report that survives the HTTP request.
enum class Team { none, t, ct };
enum class Alert { none, chat, tWin, ctWin, health, ammo };
struct Match {
    bool connected = false;
    Team team = Team::none, winner = Team::none;
    int health = -1, slot = 0, ammo = -1;
    bool chat = false, menuSeen = false;
    // The local reload reminder advances on reports, independently of
    // the SDK's timed whole-keyboard effects.
    bool reloadLit = true;
    bool operator==(const Match &) const = default;
};
std::optional<Match> decode(const QJsonObject &message, const Match *previous = nullptr);
} // namespace crosspoint::cs
