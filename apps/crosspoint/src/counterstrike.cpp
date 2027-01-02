module;
#include <QJsonObject>
#include <QVariantMap>
#include <optional>

module crosspoint.counterstrike;

namespace crosspoint::cs
{
QVariantMap defaults()
{
    return {{"csT", "#a35600"}, {"csCT", "#0000ff"}, {"csMenu", "#ffffff"},
            {"csAmmo", "#ffffff"}, {"csChat", "#ffffff"}, {"csFlashWin", true}, {"csShowChat", true},
            {"csShowHealth", true}, {"csFlashHealth", true}, {"csHealthLimit", 30},
            {"csSmooth", false}, {"csFunctions", false}, {"csFlashAmmo", true},
            {"csAmmoLimit", 20}, {"csReloadOnly", false}};
}

// Keyboard defaults, separate from the user's bindings in the game.
// The renderer and command picker share these identities.
namespace
{
const QMap<QString, QVariantMap> &groups()
{
    static const QMap<QString, QVariantMap> table{
        {"Movement", {{"cmd:Forward", "W"},
                       {"cmd:Back", "S"},
                       {"cmd:Left", "A"},
                       {"cmd:Right", "D"},
                       {"cmd:Walk", "LSHIFT"},
                       {"cmd:Jump", "SPACEBAR"},
                       {"cmd:Crouch", "LCTRL"}}},
        {"Weapons", {{"cmd:Reload", "R"},
                       {"cmd:Last weapon", "Q"},
                       {"cmd:Inspect weapon", "F"},
                       {"cmd:Drop", "G"},
                       {"cmd:Primary", "1"},
                       {"cmd:Sidearm", "2"},
                       {"cmd:Knife", "3"},
                       {"cmd:Grenades", "4"},
                       {"cmd:Bomb", "5"},
                       {"cmd:HE grenade", "6"},
                       {"cmd:Flashbang", "7"},
                       {"cmd:Smoke", "8"},
                       {"cmd:Decoy", "9"},
                       {"cmd:Fire grenade", "0"}}},
        {"Skills", {{"cmd:Use", "E"}}},
        {"Comms", {{"cmd:Radio orders", "Z"},
                       {"cmd:Radio replies", "X"},
                       {"cmd:Radio reports", "C"},
                       {"cmd:Team chat", "U"},
                       {"cmd:Chat", "Y"},
                       {"cmd:Voice", "K"}}},
        {"Interface", {{"cmd:Buy", "B"},
                       {"cmd:Auto-buy", "F1"},
                       {"cmd:Rebuy", "F2"},
                       {"cmd:Scoreboard", "TAB"},
                       {"cmd:Team", "M"},
                       {"cmd:Console", "TILDE"},
                       {"cmd:Inventory", "I"}}}};
    return table;
}
}

const QVariantMap &commands()
{
    static const auto keys = [] {
        QVariantMap result;
        for (const auto &group : groups())
            result.insert(group);
        return result;
    }();
    return keys;
}

const QVariantMap &categories()
{
    static const auto byCommand = [] {
        QVariantMap result;
        const auto &groupsByName = groups();
        for (auto group = groupsByName.begin(); group != groupsByName.end(); ++group)
            for (const auto &command : group.value().keys())
                result.insert(command, group.key());
        return result;
    }();
    return byCommand;
}

namespace
{
Team team(const QJsonValue &value)
{
    return value == "CT" ? Team::ct : value == "T" ? Team::t : Team::none;
}
int slot(const QString &type)
{
    if (type == "Pistol") return 2;
    if (type == "Knife") return 3;
    if (type == "Grenade") return 4;
    if (type == "C4") return 5;
    if (type == "Rifle" || type == "SniperRifle" || type == "Submachine Gun" ||
        type == "Machine Gun" || type == "Shotgun") return 1;
    return 0;
}
} // namespace

std::optional<Match> decode(const QJsonObject &message, const Match *previous)
{
    // A menu can omit the player. A malformed section must not clear a
    // valid match or extend the lifetime of its lights.
    if ((message.contains("player") && !message.value("player").isObject()) ||
        (message.contains("round") && !message.value("round").isObject()))
        return std::nullopt;
    const auto provider = message.value("provider").toObject();
    const auto player = message.value("player").toObject();
    if ((player.contains("state") && !player.value("state").isObject()) ||
        (player.contains("weapons") && !player.value("weapons").isObject()))
        return std::nullopt;
    const auto activity = player.value("activity").toString();
    Match result;
    result.connected = true;
    result.menuSeen = (previous && previous->menuSeen) || activity == "menu" || player.isEmpty();
    if (activity == "playing" || activity == "textinput") {
        const auto owner = provider.value("steamid").toString();
        if (owner.isEmpty() || player.value("steamid") != owner)
            return std::nullopt;
        result.team = team(player.value("team"));
        result.chat = activity == "textinput";
        const auto round = message.value("round").toObject();
        result.winner = team(round.value("win_team"));
        const auto health = player.value("state").toObject().value("health");
        result.health = health.toInt(-1);
        if (!health.isUndefined() && (result.health < 0 || result.health > 100))
            return std::nullopt;
        const auto weapons = player.value("weapons").toObject();
        for (const auto &item : weapons) {
            if (!item.isObject())
                return std::nullopt;
            const auto weapon = item.toObject();
            if (weapon.contains("state") && !weapon.value("state").isString())
                return std::nullopt;
            if (weapon.value("state") != "active")
                continue;
            if (weapon.contains("type") && !weapon.value("type").isString())
                return std::nullopt;
            result.slot = slot(weapon.value("type").toString());
            const auto clip = weapon.value("ammo_clip").toInt(-1);
            const auto capacity = weapon.value("ammo_clip_max").toInt(-1);
            if ((clip < 0 && weapon.contains("ammo_clip")) ||
                (capacity < 0 && weapon.contains("ammo_clip_max")))
                return std::nullopt;
            if (capacity > 0 && clip >= 0 && clip <= capacity)
                result.ammo = int(qint64(clip) * 100 / capacity);
            break;
        }
    } else if (activity != "menu" && !player.isEmpty()) {
        return std::nullopt;
    }
    return result;
}
} // namespace crosspoint::cs
