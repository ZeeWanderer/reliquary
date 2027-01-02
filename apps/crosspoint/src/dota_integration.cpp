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
    return {{"cmdColor:Abilities", "#d20f0f"}, {"cmdColor:Items", "#c816d4"},
            {"cmdColor:Unit Actions", "#1d19e6"}, {"cmdColor:Shop Actions", "#14dee1"},
            {"cmdColor:Chat", "#14e121"}, {"cmdColor:Camera Actions", "#e7e023"},
            {"cmdColor:Interface", "#c96d22"}, {"cmdColor:Control Groups", "#8e17de"}};
}

QStringList keyFields()
{
    return QStringList{"dotaAbility1", "dotaAbility2", "dotaAbility3", "dotaAbility4", "dotaItem1", "dotaItem2", "dotaItem3", "dotaItem4", "dotaItem5", "dotaItem6"};
}

QVariantMap editor()
{
    return {
        {"tabs", QStringList{"Setup", "Colors", "Health", "Skills", "Items"}},
        {"pages", QVariantList{
            QStringList{"dotaShowMana", "dotaNumbers"},
            QStringList{"dotaRadiant", "dotaDire", "dotaCooldown"},
            QStringList{"dotaShowHealth", "dotaFunctions", "dotaSmooth", "dotaFlashHealth", "dotaHealthLimit"},
            QStringList{"dotaAbility1", "dotaAbility2", "dotaAbility3", "dotaAbility4"},
            QStringList{"dotaItem1", "dotaItem2", "dotaItem3", "dotaItem4", "dotaItem5", "dotaItem6"},
        }},
        {"labels", QVariantMap{
            {"dotaRadiant", "Radiant"},
            {"dotaDire", "Dire"},
            {"dotaCooldown", "On cooldown"},
            {"dotaShowMana", "Show mana"},
            {"dotaNumbers", "Number row only"},
            {"dotaShowHealth", "Show health"},
            {"dotaFlashHealth", "Flash low health"},
            {"dotaHealthLimit", "Health warning"},
            {"dotaSmooth", "Blend partial keys"},
            {"dotaFunctions", "F-keys only"},
            {"dotaAbility1", "Ability 1"},
            {"dotaAbility2", "Ability 2"},
            {"dotaAbility3", "Ability 3"},
            {"dotaAbility4", "Ability 4"},
            {"dotaItem1", "Item 1"},
            {"dotaItem2", "Item 2"},
            {"dotaItem3", "Item 3"},
            {"dotaItem4", "Item 4"},
            {"dotaItem5", "Item 5"},
            {"dotaItem6", "Item 6"},
        }},
        {"thresholds", QStringList{"dotaHealthLimit"}},
        {"comparison", "≤ "},
        {"scenes", QStringList{"Radiant", "Dire", "Low health · 23 HP", "Low mana · 12%", "Defeated", "Main menu"}},
        {"description", "Use a Dota 2 profile for health, mana and cooldown lights on your ability and item keys."},
        {"connectHint", "Add -gamestateintegration to Dota 2’s Launch Options in Steam. Connect adds a local game state file in game/dota/cfg/gamestate_integration. Restart Dota 2 afterward."},
        {"linkedHint", "Add -gamestateintegration to Dota 2’s Launch Options in Steam. Restart Dota 2 and apply keyboard lighting in its profile."}
    };
}

Report preview(int scene, int time)
{
    return dota::preview(scene, time);
}

std::optional<Report> decode(const QJsonObject &message, const Report &previous, int)
{
    return dota::decode(message, std::get_if<dota::Match>(&previous));
}

// Keep the bytes stable. Removal compares the complete file before unlinking.
constexpr char subscription[] = R"cfg("Crosspoint"
{
    "uri" "http://127.0.0.1:%1/"
    "timeout" "5.0"
    "buffer" "0.1"
    "throttle" "0.5"
    "heartbeat" "1.0"
    "auth" { "token" "%2" }
    "data"
    {
        "provider" "1"
        "map" "1"
        "player" "1"
        "hero" "1"
        "abilities" "1"
        "items" "1"
    }
}
)cfg";
}

Integration dotaIntegration()
{
    return {570, "dota2", "Dota 2", "Dota 2", "game/dota/cfg", true,
            subscription, dota::defaults, dota::commands, dota::categories, palette, keyFields, editor, preview, decode};
}
}
