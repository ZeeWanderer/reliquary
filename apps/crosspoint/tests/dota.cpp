#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QTest>
#include <QVariantMap>
#include <stdexcept>
#include <string_view>
#include <variant>

import crosspoint.effects;
import crosspoint.gamestate;
import crosspoint.profiles;

using namespace crosspoint;

namespace
{
constexpr qint64 now = 1000;
const QString token(32, 'a');

QJsonObject report()
{
    return {{"auth", QJsonObject{{"token", token}}},
            {"provider", QJsonObject{{"timestamp", now}, {"appid", 570}}},
            {"map", QJsonObject{}},
            {"player", QJsonObject{{"team_name", "radiant"}}},
            {"hero", QJsonObject{{"health_percent", 50}, {"mana_percent", 50}, {"alive", true}}},
            {"abilities", QJsonObject{
                {"ability0", QJsonObject{{"level", 1}, {"passive", false}, {"can_cast", false}, {"cooldown", 0}}},
                {"ability1", QJsonObject{{"level", 2}, {"passive", false}, {"cooldown", 3}}},
                {"ability2", QJsonObject{{"level", 0}, {"passive", false}}},
                {"ability3", QJsonObject{{"level", 1}, {"passive", true}}}}},
            {"items", QJsonObject{
                {"slot0", QJsonObject{{"name", "empty"}, {"passive", false}}},
                {"slot1", QJsonObject{{"name", "item_boots"}}},
                {"slot5", QJsonObject{{"name", "item_blink"}, {"passive", false}}}}}};
}

Lighting settings(const QVariantMap &overrides = {})
{
    auto values = factory().value("values").toMap();
    values.insert(commandDefaults("570"));
    values.insert(overrides);
    return lighting(values, keyPalette({}, overrides));
}

QByteArray color(const Frame &frame, std::string_view name)
{
    for (const auto &key : keyboard())
        if (name == key.name)
            return frame.value(key.zone).toHex();
    return {};
}
} // namespace

class DotaTest : public QObject
{
    Q_OBJECT
private slots:
    void integrationCatalog()
    {
        const auto &shipping = game::catalog();
        QVERIFY(shipping.find(570));
        QVERIFY(shipping.find(730));
        QVERIFY(!shipping.find("0570"));
        QVERIFY(!shipping.find(" 730"));
        QVERIFY(!shipping.find(0));
        const QJsonObject link{{"token", token}, {"port", 21111}};
        auto injected = link;
        injected.insert("appid", 570);
        const auto saved = shipping.gameAccess({{"cs2", injected}, {"dota2", link}});
        QCOMPARE(saved.native.value("730").registration, link);
        QCOMPARE(saved.native.value("570").registration, injected);
        QVERIFY(!saved.native.contains("0570"));
        QCOMPARE(game::registeredSource(link), shipping.find(730));
        QCOMPARE(game::registeredSource(injected), shipping.find(570));
        for (const QJsonValue &invalid : {QJsonValue("730"), QJsonValue(0), QJsonValue(), QJsonValue(570.2)}) {
            injected.insert("appid", invalid);
            QVERIFY(!game::registeredSource(injected));
        }

        // Reuse an existing wire format and renderer for a third game.
        // The fixture never enters the production registry.
        auto third = *shipping.find(570);
        third.id = 999991;
        third.key = "gsi-fixture";
        third.name = third.shortName = "Fixture";
        third.configPath = "game/fixture/cfg";
        auto entries = shipping.all();
        entries.append(third);
        const game::Catalog catalog(entries);
        QVERIFY(!shipping.find(third.id));
        QCOMPARE(catalog.find(third.appId())->key, third.key);
        QCOMPARE(catalog.find(third.id)->configuration(link), game::configuration(570, link));
        const QJsonObject access{{"gameLighting", QJsonObject{{third.appId(), false}}}};
        QVERIFY(!catalog.lightingAccess(access).value(third.appId()).toBool());
        QVERIFY(catalog.lightingAccess(access).value("570").toBool());
        QVERIFY(!shipping.lightingAccess(access).contains(third.appId()));
        auto thirdLink = link;
        thirdLink.insert("appid", third.id);
        auto index = access;
        index.insert(third.key, link);
        index.insert("dota2", "invalid");
        const auto denied = catalog.gameAccess(index);
        QCOMPARE(denied.native.value("730").state, game::NativeLink::Missing);
        QCOMPARE(denied.native.value("570").state, game::NativeLink::Invalid);
        QVERIFY(denied.native.value("570").registration.isEmpty());
        QCOMPARE(denied.native.value(third.appId()).state, game::NativeLink::Configured);
        QVERIFY(denied.native.value(third.appId()).registration.isEmpty());
        index.insert("gameLighting", QJsonObject{{"enabled", false}});
        QVERIFY(catalog.gameAccess(index).native.value(third.appId()).registration.isEmpty());
        index.remove("gameLighting");
        QCOMPARE(catalog.gameAccess(index).native.value(third.appId()).registration, thirdLink);
        QVERIFY(!shipping.gameAccess(index).native.contains(third.appId()));
        auto data = report();
        qint64 latest = 0;
        QVERIFY(!catalog.parse(third.id, data, token, now, latest));
        data.insert("provider", QJsonObject{{"timestamp", now}, {"appid", third.id}});
        QVERIFY(!shipping.parse(third.id, data, token, now, latest));
        QVERIFY(!catalog.parse(third.id, data, "wrong", now, latest));
        QVERIFY(!catalog.parse(third.id, data, token, now + 10, latest));
        QCOMPARE(latest, 0);
        const auto match = catalog.parse(third.id, data, token, now, latest);
        QVERIFY(match && std::holds_alternative<dota::Match>(*match));
        QCOMPARE(latest, now);
        QVERIFY(game::connected(third.preview(0, 0)));
        QVERIFY(!gameFrame(settings(), *match, 0).isEmpty());

        auto collision = third;
        collision.key = "gsi-other";
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, game::Catalog({third, collision}));
        collision = third;
        ++collision.id;
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, game::Catalog({third, collision}));
        collision.key = "games";
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, game::Catalog({collision}));
        collision.key = "gsi-safe";
        collision.configPath = "game/../other";
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, game::Catalog({collision}));
    }

    void editorContracts()
    {
        for (const auto &source : game::catalog().all()) {
            const auto editor = source.editor();
            const auto pages = editor.value("pages").toList();
            const auto labels = editor.value("labels").toMap();
            QCOMPARE(pages.size(), editor.value("tabs").toStringList().size());
            QStringList fields;
            for (const auto &page : pages)
                fields.append(page.toStringList());
            fields.sort();
            QCOMPARE(fields, labels.keys());
            QCOMPARE(fields, source.defaults().keys());
            for (const auto &key : source.keyFields())
                QVERIFY(fields.contains(key));
            const auto scenes = editor.value("scenes").toStringList();
            QVERIFY(!scenes.isEmpty());
            for (int i = 0; i < scenes.size(); ++i)
                QVERIFY(game::connected(source.preview(i, 0)));
        }
    }

    void defaultsAndCommands()
    {
        const auto base = factory().value("values").toMap();
        QVERIFY(!base.contains("dotaRadiant") && !base.contains("csT"));
        QVERIFY(!lighting(base, keyPalette({}, {})).dota);
        QVERIFY(!commandDefaults("730").contains("dotaAbility1"));
        const auto values = commandDefaults("570");
        const auto &defaults = dota::defaults();
        QCOMPARE(defaults.size(), 20);
        for (auto it = defaults.cbegin(); it != defaults.cend(); ++it)
            QCOMPARE(values.value(it.key()), it.value());
        QCOMPARE(defaults.value("dotaHealthLimit").toInt(), 30);
        for (const auto *field : {"dotaShowHealth", "dotaShowMana", "dotaFlashHealth"})
            QVERIFY(defaults.value(field).toBool());
        for (const auto *field : {"dotaSmooth", "dotaFunctions", "dotaNumbers"})
            QVERIFY(!defaults.value(field).toBool());
        for (int i = 0; i < 10; ++i)
            QCOMPARE(defaults.value(dota::binding(i)).toString(), QString(QChar("QWERZXCVBN"[i])));

        const auto &commands = values;
        QVERIFY(!commands.contains("cmd:Reload"));
        QCOMPARE(dota::commands().size(), 51);
        QCOMPARE(dota::categories().keys(), dota::commands().keys());
        QCOMPARE(commands.value("cmd:Ability 4").toString(), "D");
        QCOMPARE(commands.value("cmd:Ultimate Ability").toString(), "R");
        QCOMPARE(commands.value("cmd:Chat to Everyone").toString(), "LSHIFT+ENTER");
        QCOMPARE(commands.value("cmd:Console").toString(), "BACKSLASH");
        QCOMPARE(commandDefaults("730").value("cmd:Console").toString(), "TILDE");
        const QVariantMap palette{{"Abilities", "#d20f0f"}, {"Items", "#c816d4"},
                                  {"Unit Actions", "#1d19e6"}, {"Shop Actions", "#14dee1"},
                                  {"Chat", "#14e121"}, {"Camera Actions", "#e7e023"},
                                  {"Interface", "#c96d22"}, {"Control Groups", "#8e17de"}};
        QVERIFY(keyPalette({}, {}, commands)["categories"].toMap().isEmpty());
        const auto mapped = keyPalette({}, {{"commandLighting", true}}, commands);
        const auto categories = mapped["categories"].toMap();
        const auto colors = mapped["colors"].toMap();
        for (auto it = dota::commands().cbegin(); it != dota::commands().cend(); ++it) {
            QVERIFY(!it.key().contains('/'));
            QCOMPARE(commands.value(it.key()), it.value());
            const auto category = dota::categories().value(it.key()).toString();
            QVERIFY(palette.contains(category));
            for (const auto &key : it->toString().split('+')) {
                QCOMPARE(categories.value("k:" + key).toString(), category);
                QCOMPARE(colors.value("k:" + key), palette.value(category));
            }
        }
        const auto edited = keyPalette({}, {{"commandLighting", true}, {"cmd:Ability 1", "X"},
                                            {"cmdColor:Abilities", "#4499cc"}, {"k:W", "#118800"}}, commands);
        const auto custom = edited["colors"].toMap();
        QCOMPARE(custom.value("k:X").toString(), "#4499cc");
        QCOMPARE(custom.value("k:W").toString(), "#118800");
        QVERIFY(!edited["categories"].toMap().contains("k:Q"));
    }

    void gameIdentity()
    {
        const QJsonObject link{{"port", 12345}, {"token", token}};
        const auto config = game::configuration(570, link);
        QVERIFY(config.contains("http://127.0.0.1:12345/"));
        for (const auto *field : {"provider", "map", "player", "hero", "abilities", "items"})
            QVERIFY(config.contains(QByteArray("\"") + field + "\" \"1\""));
        QVERIFY(!config.contains("player_weapons"));
        QVERIFY(game::configuration(570, {}).isEmpty());
        QVERIFY(game::configuration(0, link).isEmpty());
        QCOMPARE(game::linkKey("570"), "dota2");
        QCOMPARE(game::linkKey("730"), "cs2");

        auto event = report();
        qint64 latest = 0;
        QVERIFY(!game::parse(730, event, token, now, latest));
        QVERIFY(!game::parse(570, event, "wrong", now, latest));
        QVERIFY(!game::parse(570, event, token, now + 6, latest));
        QVERIFY(!game::parse(570, event, token, now - 3, latest));
        event["provider"] = QJsonObject{{"appid", 730}, {"timestamp", now}};
        QVERIFY(!game::parse(570, event, token, now, latest));
        QCOMPARE(latest, 0);
        const auto parsed = game::parse(570, report(), token, now, latest);
        QVERIFY(parsed && game::connected(*parsed) && std::holds_alternative<dota::Match>(*parsed));
        QCOMPARE(latest, now);
        event["provider"] = QJsonObject{{"appid", 570}, {"timestamp", now - 1}};
        QVERIFY(!game::parse(570, event, token, now, latest));
        QCOMPARE(latest, now);
    }

    void invalidReportsDoNotAdvanceTime()
    {
        auto event = report();
        event["provider"] = QJsonObject{{"appid", 570}, {"timestamp", now}, {"steamid", "local"}};
        qint64 latest = now - 1;
        const auto rejects = [&](const QString &section, const QJsonValue &value) {
            auto bad = event;
            bad[section] = value;
            return !game::parse(570, bad, token, now, latest) && latest == now - 1;
        };
        for (const auto *section : {"map", "player", "hero", "abilities", "items"})
            QVERIFY(rejects(section, false));
        QVERIFY(rejects("player", QJsonObject{{"steamid", "spectator"}}));
        for (const auto *section : {"player", "hero", "abilities", "items"})
            for (const auto *team : {"team2", "team3", "radiant", "dire"})
                QVERIFY(rejects(section, QJsonObject{{team, QJsonObject{{"player0", QJsonObject{}}}}}));
        QVERIFY(rejects("hero", QJsonObject{{"health_percent", 101}}));
        QVERIFY(rejects("hero", QJsonObject{{"health_percent", -1}}));
        QVERIFY(rejects("hero", QJsonObject{{"health_percent", QJsonValue::Null}}));
        QVERIFY(rejects("hero", QJsonObject{{"mana_percent", "0"}}));
        QVERIFY(rejects("hero", QJsonObject{{"mana_percent", -1}}));
        QVERIFY(rejects("hero", QJsonObject{{"alive", "true"}}));
        QVERIFY(rejects("abilities", QJsonObject{{"ability0", false}}));
        QVERIFY(rejects("abilities", QJsonObject{{"ability0", QJsonObject{{"level", 1}, {"passive", 1}}}}));
        QVERIFY(rejects("items", QJsonObject{{"slot5", QJsonObject{{"name", "item_blink"}, {"cooldown", "0"}}}}));
    }

    void heroSelection()
    {
        const auto lights = settings();
        auto event = report();
        event.remove("items");
        event.remove("abilities");
        event["hero"] = QJsonObject{{"id", -1}};
        auto previous = dota::preview(2, 0);
        for (int reportIndex = 0; reportIndex < 3; ++reportIndex) {
            const auto picking = dota::decode(event, &previous);
            QVERIFY(picking && !picking->menu);
            QCOMPARE(picking->health, -1);
            QCOMPARE(picking->mana, -1);
            for (const auto &warning : picking->warnings)
                QVERIFY(!warning.dark && !warning.reports);
            const auto frame = gameFrame(lights, *picking, 0);
            QCOMPARE(frame.size(), lamps().size());
            for (const auto &rgb : frame)
                QCOMPARE(rgb.toHex(), "000000");
            previous = *picking;
        }

        event["hero"] = QJsonObject{{"mana_percent", 0}};
        const auto emptyMana = dota::decode(event, &previous);
        QVERIFY(emptyMana);
        QCOMPARE(emptyMana->health, -1);
        QCOMPARE(emptyMana->mana, 0);
        QCOMPARE(emptyMana->warnings[30].reports, 0);
        const auto mana = gameFrame(lights, *emptyMana, 0);
        QCOMPARE(color(mana, "TILDE"), "ffffff");
        QCOMPARE(color(mana, "F12"), "000000");

        event["hero"] = QJsonObject{{"health_percent", 20}};
        const auto hurt = dota::decode(event, &*emptyMana);
        QVERIFY(hurt);
        QCOMPARE(hurt->mana, -1);
        QCOMPARE(hurt->warnings[30].reports, 1);
        QVERIFY(hurt->warnings[30].dark);
        const auto health = gameFrame(lights, *hurt, 0);
        QCOMPARE(color(health, "TILDE"), "000000");
        QCOMPARE(color(health, "ESCAPE"), "00ff00");

        event["hero"] = QJsonObject{{"alive", false}};
        const auto dead = dota::decode(event, &*hurt);
        QVERIFY(dead);
        QCOMPARE(dead->health, 0);
        QCOMPARE(dead->mana, -1);
        QCOMPARE(dead->warnings[30].reports, 2);
        QCOMPARE(color(gameFrame(lights, *dead, 0), "ESCAPE"), "ff0000");
    }

    void gameStates()
    {
        auto event = report();
        const auto match = dota::decode(event, nullptr);
        QVERIFY(match && match->connected && !match->menu);
        QCOMPARE(match->team, dota::Side::radiant);
        // Mana shortage can block casting even though the cooldown is over.
        QCOMPARE(match->actions[0], dota::Light::ready);
        QCOMPARE(match->actions[1], dota::Light::cooldown);
        QCOMPARE(match->actions[2], dota::Light::dark);
        QCOMPARE(match->actions[3], dota::Light::cooldown);
        QCOMPARE(match->actions[4], dota::Light::dark);
        QCOMPARE(match->actions[5], dota::Light::cooldown);
        QCOMPARE(match->actions[9], dota::Light::ready);
        const auto lights = settings();
        const auto frame = gameFrame(lights, *match, 0);
        QCOMPARE(color(frame, "Q"), "32ff32");
        QCOMPARE(color(frame, "W"), "ffffff");
        QCOMPARE(color(frame, "E"), "000000");
        QCOMPARE(color(frame, "R"), "ffffff");
        QCOMPARE(color(frame, "Z"), "000000");
        QCOMPARE(color(frame, "X"), "ffffff");
        QCOMPARE(color(frame, "N"), "32ff32");

        event["player"] = QJsonObject{{"team_name", "dire"}};
        event["hero"] = QJsonObject{{"alive", false}, {"health_percent", 92}, {"mana_percent", 63}};
        const auto dead = dota::decode(event, &*match);
        QVERIFY(dead);
        QCOMPARE(dead->team, dota::Side::dire);
        QCOMPARE(dead->health, 0);
        QCOMPARE(dead->mana, 63);
        const auto death = gameFrame(lights, *dead, 0);
        QCOMPARE(color(death, "ESCAPE"), "000000");
        QCOMPARE(color(death, "TILDE"), "0000ff");
        event.remove("hero");
        const auto picking = dota::decode(event, &*dead);
        QVERIFY(picking && !picking->menu);
        QCOMPARE(picking->health, -1);
        QCOMPARE(picking->mana, -1);
        QCOMPARE(color(gameFrame(lights, *picking, 0), "Q"), "ff1919");
        event.remove("map");
        const auto menu = dota::decode(event, &*picking);
        QVERIFY(menu && menu->menu && menu->connected);
        QCOMPARE(menu->actions[0], dota::Light::dark);
        const auto waiting = gameFrame(lights, *menu, 0);
        QCOMPARE(waiting.size(), lamps().size());
        for (const auto &rgb : waiting)
            QCOMPARE(rgb.toHex(), "4d0803");
        QCOMPARE(gameFrame(lights, dota::Match{}, 0), background(lights, 0));
    }

    void healthAndManaRows()
    {
        auto match = dota::preview(0, 0);
        match.health = match.mana = 50;
        const auto regular = gameFrame(settings(), match, 0);
        QCOMPARE(color(regular, "ESCAPE"), "00ff00");
        QCOMPARE(color(regular, "F7"), "00ff00");
        QCOMPARE(color(regular, "F8"), "ff0000");
        QCOMPARE(color(regular, "PAUSE"), "ff0000");
        QCOMPARE(color(regular, "TILDE"), "0000ff");
        QCOMPARE(color(regular, "7"), "0000ff");
        QCOMPARE(color(regular, "8"), "ffffff");
        QCOMPARE(color(regular, "PAGEUP"), "ffffff");

        const auto compact = settings({{"dotaFunctions", true}, {"dotaNumbers", true}});
        const auto half = gameFrame(compact, match, 0);
        QCOMPARE(color(half, "F6"), "00ff00");
        QCOMPARE(color(half, "F7"), "ff0000");
        QCOMPARE(color(half, "6"), "0000ff");
        QCOMPARE(color(half, "7"), "ffffff");
        match.health = match.mana = 100;
        const auto full = gameFrame(compact, match, 0);
        for (const auto *key : {"ESCAPE", "PRINTSCREEN", "PAUSE", "TILDE", "INSERT", "HOME", "PAGEUP"})
            QCOMPARE(color(full, key), "000000");
        QCOMPARE(color(full, "F1"), "00ff00");
        QCOMPARE(color(full, "F12"), "00ff00");
        for (const auto *key : {"1", "0", "MINUS", "EQUAL", "BACKSPACE"})
            QCOMPARE(color(full, key), "0000ff");

        match.health = 11;
        const auto smooth = settings({{"dotaSmooth", true}, {"dotaFlashHealth", false}, {"dotaShowMana", false}});
        const auto partial = gameFrame(smooth, match, 0);
        QCOMPARE(color(partial, "ESCAPE"), "00ff00");
        QCOMPARE(color(partial, "F1"), "3dc100");
        QCOMPARE(color(partial, "F2"), "ff0000");
        QCOMPARE(color(partial, "1"), "000000");
        const auto mana = gameFrame(settings({{"dotaShowHealth", false}}), match, 0);
        QCOMPARE(color(mana, "F1"), "000000");
        QCOMPARE(color(mana, "PAGEUP"), "0000ff");
    }

    void warningAcrossHealthChanges()
    {
        const auto regular = settings();
        const auto lower = settings({{"dotaHealthLimit", 20}});
        game::Report previous;
        qint64 stamp = 0;
        auto event = report();
        const auto step = [&](int hp, bool dark30, bool dark20) {
            event["hero"] = QJsonObject{{"health_percent", hp}};
            const auto next = game::parse(570, event, token, now, stamp, previous);
            QVERIFY(next);
            previous = *next;
            QCOMPARE(color(gameFrame(regular, previous, 0), "F12"), dark30 ? "000000" : "ff0000");
            QCOMPARE(color(gameFrame(lower, previous, 0), "F12"), dark20 ? "000000" : "ff0000");
        };
        step(31, false, false);
        step(28, true, false);
        step(19, false, true);
        step(20, true, false);
        step(21, false, false);
        step(18, true, true);
        step(17, false, false);
        step(33, false, false);
        step(15, true, true);
        for (int i = 1; i <= 20; ++i)
            step(15, i < 20 && i % 2 == 0, i < 20 && i % 2 == 0);
        step(16, false, false);
        step(16, false, false);
        step(15, true, true);
    }

    void warningFollowsReports()
    {
        auto event = report();
        event["hero"] = QJsonObject{{"health_percent", 30}, {"mana_percent", 100}};
        const auto lights = settings();
        qint64 latest = 0;
        game::Report previous;
        for (int i = 0; i <= 21; ++i) {
            const auto next = game::parse(570, event, token, now, latest, previous);
            QVERIFY(next);
            QVERIFY(std::holds_alternative<dota::Match>(*next));
            QCOMPARE(nextFlash(lights, *next, 0), 0);
            const auto frame = gameFrame(lights, *next, 0);
            QCOMPARE(color(frame, "F12"), i < 20 && i % 2 == 0 ? "000000" : "ff0000");
            QCOMPARE(color(frame, "ESCAPE"), "00ff00");
            QCOMPARE(color(frame, "PAGEUP"), "0000ff");
            QCOMPARE(gameFrame(lights, *next, 750), frame);
            previous = *next;
        }
        event["hero"] = QJsonObject{{"health_percent", 31}};
        const auto recovered = game::parse(570, event, token, now, latest, previous);
        QVERIFY(recovered);
        QCOMPARE(color(gameFrame(lights, *recovered, 0), "F12"), "ff0000");
        event["hero"] = QJsonObject{{"health_percent", 29}};
        const auto hurt = game::parse(570, event, token, now, latest, previous);
        QVERIFY(hurt);
        QCOMPARE(color(gameFrame(lights, *hurt, 0), "F12"), "000000");
        const auto lower = settings({{"dotaHealthLimit", 28}});
        QCOMPARE(color(gameFrame(lower, *hurt, 0), "F12"), "ff0000");
    }

    void bindingOrderAndBrightness()
    {
        auto match = dota::preview(0, 0);
        match.health = match.mana = 100;
        match.actions[0] = dota::Light::cooldown;
        match.actions[1] = dota::Light::ready;
        match.actions[4] = dota::Light::cooldown;
        match.actions[9] = dota::Light::ready;
        QVariantMap edits{{"dotaAbility1", "F1"}, {"dotaAbility2", "F1"},
                          {"dotaItem1", "1"}, {"dotaRadiant", "#3c78b4"},
                          {"dotaCooldown", "#f08c28"}, {"brightness", 50}};
        const auto remapped = gameFrame(settings(edits), match, 0);
        QCOMPARE(color(remapped, "F1"), "1e3c5a");
        QCOMPARE(color(remapped, "Q"), "000000");
        QCOMPARE(color(remapped, "1"), "784614");
        edits["dotaItem1"] = "F1";
        QCOMPARE(color(gameFrame(settings(edits), match, 0), "F1"), "784614");
        edits["dotaItem6"] = "F1";
        QCOMPARE(color(gameFrame(settings(edits), match, 0), "F1"), "1e3c5a");
        match.actions[9] = dota::Light::dark;
        QCOMPARE(color(gameFrame(settings(edits), match, 0), "F1"), "784614");
        for (const auto &off : {settings({{"brightness", 0}}), settings({{"pattern", "off"}})}) {
            const auto dark = gameFrame(off, match, 0);
            QCOMPARE(dark.size(), lamps().size());
            for (const auto &rgb : dark)
                QCOMPARE(rgb, QByteArray(3, 0));
        }
    }
};

QTEST_GUILESS_MAIN(DotaTest)
#include "dota.moc"
