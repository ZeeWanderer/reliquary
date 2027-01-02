module;
#include <QJsonObject>
#include <QVariantMap>
#include <algorithm>
#include <array>
#include <optional>

module crosspoint.dota;

namespace crosspoint::dota
{
QString binding(int index)
{
    return index < 4 ? QStringLiteral("dotaAbility%1").arg(index + 1)
                     : QStringLiteral("dotaItem%1").arg(index - 3);
}

const QVariantMap &defaults()
{
    static const auto values = [] {
        QVariantMap result{{"dotaDire", "#ff1919"}, {"dotaRadiant", "#32ff32"}, {"dotaCooldown", "#ffffff"},
                           {"dotaShowHealth", true}, {"dotaSmooth", false}, {"dotaFunctions", false},
                           {"dotaFlashHealth", true}, {"dotaHealthLimit", 30},
                           {"dotaShowMana", true}, {"dotaNumbers", false}};
        // The applet has four ability positions. Dota's separate command
        // catalogue has six and must not redefine these overlays.
        for (int i = 0; i < 10; ++i)
            result.insert(binding(i), QString(QChar("QWERZXCVBN"[i])));
        return result;
    }();
    return values;
}

std::optional<Match> decode(const QJsonObject &message, const Match *previous)
{
    // Keep only local gameplay state. Spectator reports contain nested
    // rosters, and provider.steamid is optional in Dota.
    for (const auto *section : {"map", "player", "hero", "abilities", "items"})
        if (message.contains(section) && !message.value(section).isObject())
            return std::nullopt;
    const auto player = message.value("player").toObject();
    const auto hero = message.value("hero").toObject();
    const auto abilities = message.value("abilities").toObject();
    const auto items = message.value("items").toObject();
    // During transitions some sections can be empty. A team roster in
    // any player-specific section still describes a spectator report.
    for (const auto &section : {player, hero, abilities, items})
        if (section.contains("team2") || section.contains("team3") ||
            section.contains("radiant") || section.contains("dire"))
            return std::nullopt;
    const auto provider = message.value("provider").toObject();
    const auto owner = provider.value("steamid").toString();
    if (!owner.isEmpty() && player.contains("steamid") && player.value("steamid") != owner)
        return std::nullopt;
    Match result;
    result.connected = true;
    if (!message.contains("map")) {
        result.menu = true;
        return result;
    }
    const auto team = player.value("team_name").toString();
    result.team = team == "radiant" ? Side::radiant : team == "dire" ? Side::dire : Side::none;
    // Hero selection can report only an ID. Keep absent bars unlit and
    // start the warning sequence only when a health reading arrives.
    const auto readBar = [&](const char *field, int &percent) {
        const auto value = hero.value(field);
        if (value.isUndefined())
            return true;
        percent = value.toInt(-1);
        return percent >= 0 && percent <= 100;
    };
    const auto alive = hero.value("alive");
    if (!readBar("health_percent", result.health) || !readBar("mana_percent", result.mana) ||
        (!alive.isUndefined() && !alive.isBool()))
        return std::nullopt;
    if (!alive.toBool(true))
        result.health = 0;
    if (result.health >= 0) {
        // The applet toggles on each report, including when taking damage
        // or healing. Recovery above the threshold stops it. A spent
        // warning stays quiet until the next hit.
        const bool continuing = previous && previous->team == result.team && previous->health >= 0;
        for (int limit = result.health; limit <= 100; ++limit) {
            auto &warning = result.warnings[limit];
            if (!continuing || previous->health > limit) {
                warning = {1, true};
                continue;
            }
            const auto last = previous->warnings[limit];
            if (last.reports == 0 || last.reports >= 20) {
                if (result.health < previous->health)
                    warning = {1, true};
            } else {
                warning = {quint8(last.reports + (result.health <= previous->health)), !last.dark};
            }
        }
    }
    for (int i = 0; i < 10; ++i) {
        const auto value = i < 4 ? abilities.value("ability" + QString::number(i)) :
                                   items.value("slot" + QString::number(i - 4));
        if (value.isUndefined())
            continue;
        if (!value.isObject())
            return std::nullopt;
        const auto row = value.toObject();
        if (i < 4 ? row.value("level").toInt() <= 0 :
            row.value("name").toString().isEmpty() || row.value("name") == "empty")
            continue;
        if ((row.contains("passive") && !row.value("passive").isBool()) ||
            (row.contains("cooldown") && !row.value("cooldown").isDouble()))
            return std::nullopt;
        // The reference uses cooldown and passive. A mana shortage can
        // clear can_cast even when the ability itself is ready.
        result.actions[i] = !row.value("passive").toBool(true) && row.value("cooldown").toDouble() == 0
            ? Light::ready : Light::cooldown;
    }
    return result;
}

Match preview(int scene, int elapsed)
{
    Match result;
    result.connected = true;
    result.team = scene == 1 ? Side::dire : Side::radiant;
    result.health = scene == 2 ? 23 : scene == 4 ? 0 : 82;
    result.mana = scene == 3 ? 12 : 64;
    result.menu = scene == 5;
    for (int limit = result.health; limit <= 100; ++limit)
        result.warnings[limit].dark = elapsed / 500 % 2 == 0;
    result.actions = {Light::ready, Light::cooldown, Light::ready, Light::ready,
                      Light::cooldown, Light::ready, Light::ready, Light::ready, Light::cooldown, Light::ready};
    return result;
}
}
