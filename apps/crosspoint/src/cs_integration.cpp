module;
#include <QJsonObject>
#include <QStringList>
#include <QVariantMap>
#include <optional>
#include <variant>

module crosspoint.gamestate;

namespace crosspoint::game
{
namespace
{
QVariantMap palette()
{
    return {{"cmdColor:Movement", "#e40c0c"}, {"cmdColor:Weapons", "#3705eb"},
            {"cmdColor:Skills", "#d80bf4"}, {"cmdColor:Interface", "#12fb0e"},
            {"cmdColor:Comms", "#edf109"}};
}

QStringList keyFields()
{
    return QStringList{};
}

QVariantMap editor()
{
    return {
        {"tabs", QStringList{"Setup", "Colors", "Health", "Ammo"}},
        {"pages", QVariantList{
            QStringList{"csFlashWin", "csShowChat"},
            QStringList{"csT", "csCT", "csMenu", "csAmmo", "csChat"},
            QStringList{"csShowHealth", "csFunctions", "csSmooth", "csFlashHealth", "csHealthLimit"},
            QStringList{"csFlashAmmo", "csReloadOnly", "csAmmoLimit"},
        }},
        {"labels", QVariantMap{
            {"csT", "Terrorists"},
            {"csCT", "Counter-Terrorists"},
            {"csMenu", "Main menu"},
            {"csAmmo", "Low ammo"},
            {"csChat", "Chat"},
            {"csFlashWin", "Flash winning team"},
            {"csShowChat", "Show chat color"},
            {"csShowHealth", "Show health"},
            {"csFlashHealth", "Flash low health"},
            {"csHealthLimit", "Health warning"},
            {"csSmooth", "Blend partial keys"},
            {"csFunctions", "F-keys only"},
            {"csFlashAmmo", "Flash low ammo"},
            {"csAmmoLimit", "Ammo warning"},
            {"csReloadOnly", "Reload key only"},
        }},
        {"thresholds", QStringList{"csHealthLimit", "csAmmoLimit"}},
        {"comparison", "Below "},
        {"scenes", QStringList{"CT · 73 HP", "T · 73 HP", "Low health · 17 HP", "Low ammo · 5%", "Bomb equipped", "Typing in chat", "T wins the round", "Main menu"}},
        {"description", "Use a Counter-Strike 2 profile for team colors, chat, round wins, health and ammo warnings."},
        {"connectHint", "Connect creates gamestate_integration_crosspoint.cfg in CS2’s game/csgo/cfg folder. CS2 sends match updates to this computer. Apply keyboard lighting in the game profile."},
        {"linkedHint", "Restart CS2 after connecting. Apply keyboard lighting in the CS2 profile to see match events."}
    };
}

Report preview(int scene, int time)
{
    cs::Match match{true, cs::Team::ct, cs::Team::none, 73, 1, 85};
    switch (scene) {
    case 1: match.team = cs::Team::t; break;
    case 2: match.health = 17; break;
    case 3: match.ammo = 5; match.reloadLit = (time / 500) % 2 == 0; break;
    case 4: match.team = cs::Team::t; match.slot = 5; match.ammo = -1; break;
    case 5: match.chat = true; break;
    case 6: match.winner = cs::Team::t; break;
    case 7: match = {true}; break;
    }
    return match;
}

std::optional<Report> decode(const QJsonObject &message, const Report &previous, int reloadThreshold)
{
    const auto *prior = std::get_if<cs::Match>(&previous);
    auto next = cs::decode(message, prior);
    // Each repeated low-ammo report is a blink of the reload key.
    if (next && prior && prior->slot == next->slot && prior->team == next->team &&
        next->ammo >= 0 && next->ammo < reloadThreshold && prior->ammo >= 0 && prior->ammo < reloadThreshold)
        next->reloadLit = !prior->reloadLit;
    return next;
}

const QVariantMap &defaults()
{
    static const auto values = cs::defaults();
    return values;
}

// Keep the bytes stable. Removal compares the complete file before unlinking.
constexpr char subscription[] = R"cfg("Crosspoint"
{
    "uri" "http://127.0.0.1:%1/"
    "timeout" "2.0"
    "buffer" "0.1"
    "throttle" "0.1"
    "heartbeat" "1.0"
    "auth" { "token" "%2" }
    "data"
    {
        "provider" "1"
        "round" "1"
        "player_id" "1"
        "player_state" "1"
        "player_weapons" "1"
    }
}
)cfg";
}

Integration csIntegration()
{
    return {730, "cs2", "Counter-Strike 2", "CS2", "game/csgo/cfg", false,
            subscription, defaults, cs::commands, cs::categories, palette, keyFields, editor, preview, decode};
}
}
