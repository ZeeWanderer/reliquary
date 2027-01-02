module;
#include "session.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QLockFile>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>
#include <optional>
#include <stdexcept>
#include <utility>

module crosspoint.inspection;
import :revision_p;
import :owner_p;
import :fields_p;
import :batch_p;
import :bindings_p;
import :routing_p;
import :lifecycle_p;
import :matches_p;
import :archive_p;
import :power_p;
import :preset_p;
import crosspoint.assignments;
import crosspoint.devices;
import crosspoint.support;
import crosspoint.device_names;
import crosspoint.effects;
import crosspoint.gamestate;
import crosspoint.power;
import crosspoint.profiles;
import crosspoint.lightsync;
import crosspoint.ledcheck;

namespace crosspoint::inspection
{
namespace
{
QStringList names(const QJsonObject &index)
{
    QStringList result{"Defaults", "Desktop"};
    result.append(index.value("games").toObject().keys());
    return result;
}

QJsonObject profiles(const QJsonObject &index, const QJsonObject &args)
{
    const auto all = names(index);
    const auto access = game::catalog().gameAccess(index);
    const auto offset = args.value("offset").toInt();
    const auto limit = args.value("limit").toInt(50);
    QJsonArray rows;
    for (int i = offset; i < all.size() && i < offset + limit; ++i) {
        const auto &name = all.at(i);
        const auto owner = gameOwner(index, name);
        const auto ids = applicationIds(index, name);
        const auto primary = ids.value(0);
        rows.append(QJsonObject{{"name", name}, {"owner", owner}, {"selected", selectedProfile(index, name)},
            {"ids", QJsonArray::fromStringList(ids)},
            {"ledSdkAllowed", validMatch(primary) && !access.native.contains(primary) &&
                              index.value("ledGames").toObject().value(primary).toBool()},
            {"paused", index.value("paused").toArray().contains(owner)}, {"disabled", disabledProfile(index, name)}});
    }
    const auto editing = index.value("last").toString();
    auto pin = index.value("pin").toString();
    if (pin == "Defaults" || !all.contains(pin) || disabledProfile(index, pin))
        pin.clear();
    const auto link = [&](const QString &id) {
        const auto state = access.native.value(id).state;
        return state == game::NativeLink::Missing ? "none" :
               state == game::NativeLink::Configured ? "configured" : "invalid";
    };
    QJsonObject sources;
    for (const auto &source : game::catalog().all())
        sources.insert(source.appId(), QJsonObject{{"name", source.name}, {"panel", source.key},
                                                   {"link", link(source.appId())}});
    return {{"gameIntegrations", sources}, {"profiles", rows}, {"total", all.size()}, {"offset", offset},
            {"editing", all.contains(editing) ? editing : QStringLiteral("Desktop")},
            {"pin", pin}, {"follow", index.value("follow").toBool()},
            {"gameLighting", access.permissions},
            {"savedCs2Link", link("730")}, {"savedDota2Link", link("570")}};
}

QJsonObject devices(const QString &directory, const QJsonObject &index)
{
    // Only this operation enumerates sysfs. Report receiver presence, never
    // infer that a paired device is awake or has accepted a configuration.
    QMap<QString, QJsonObject> rows;
    const auto attachments = [] {
        const auto data = sessionRequest({"--session-usb"});
        return data.value("usb").toVariant().toStringList();
    };
    QVariantList batteries;
    QSet<QString> keyboardIds;
    const auto detected = discover("/sys/bus/hid/devices", true, &batteries);
    for (const auto &item : inspectConnections(detected, directory, attachments)) {
        const auto info = item.toMap();
        const auto id = info.value("uid").toString();
        if (hardware::traits(info).kind == hardware::Kind::Keyboard)
            keyboardIds.insert(id);
        rows.insert(id, deviceSummary(info));
    }
    const auto remember = [&](const QString &id) {
        if (unitId(id))
            rows[id].insert("saved", true);
    };
    const auto labels = index.value("deviceNames").toObject();
    for (const auto &id : labels.keys())
        if (!deviceName(labels, id).isEmpty())
            remember(id);
    remember(index.value("unit").toString());
    for (const auto key : {"keyboards", "assignments", "visualizers", "gameMode", "keyboardPower", "locks"})
        for (const auto &keyName : index.value(key).toObject().keys())
            remember(keyName.section('/', 0, 0));
    QMap<QString, QJsonObject> outputByUnit;
    const auto requests = outputPlans(index);
    for (auto p = requests.begin(); p != requests.end(); ++p) {
        const auto devices = p.value().toObject();
        for (auto it = devices.begin(); it != devices.end(); ++it) {
            remember(it.key());
            outputByUnit[it.key()].insert(p.key(), it.value());
        }
    }
    QJsonArray unreadable;
    for (const auto &profile : names(index)) {
        const auto edits = readOverrides(directory, profile, index);
        if (!edits) {
            unreadable.append(profile);
            continue;
        }
        for (auto it = edits->begin(); it != edits->end(); ++it)
            remember(it.key().section('/', 0, 0));
    }
    QJsonArray result;
    const auto access = savedKeyboardAccess(index);
    const auto power = index.value("keyboardPower");
    const auto plans = power.toObject();
    QMap<QString, QJsonObject> owners;
    const auto locks = index.value("locks").toObject();
    for (auto it = locks.begin(); it != locks.end(); ++it) {
        const auto unit = it.key().section('/', 0, 0), panel = it.key().section('/', 1);
        const auto name = it.value().toString();
        if (panelPage(panel) >= 0 && (name == "Desktop" || index.value("games").toObject().contains(name)))
            owners[unit].insert(panel, name);
    }
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
        auto row = it.value();
        const auto &id = it.key();
        if (const auto label = deviceName(labels, id); !label.isEmpty()) {
            if (row.contains("name"))
                row.insert("model", row.value("name"));
            row.insert("name", label);
        }
        row.insert("id", id);
        row.insert("locks", owners.value(id));
        if (outputByUnit.contains(id)) row.insert("profileOutputs", outputByUnit.value(id));
        row.insert("detected", row.value("detected").toBool());
        row.insert("saved", row.value("saved").toBool());
        if (!row.value("detected").toBool())
            row.insert("presence", "saved");
        if (keyboardIds.contains(id) || access.contains(id) || plans.contains(id)) {
            const auto link = savedKeyboardLink(index, id);
            if (!row.value("detected").toBool() && !link.isEmpty())
                row.insert("savedLink", link);
            row.insert("savedAccess", access.value(id).fields());
            const auto raw = plans.value(id);
            const auto plan = PowerPlan::read(raw);
            if (plan && (power.isUndefined() || power.isObject()))
                row.insert("power", QJsonObject{{"configured", !raw.isUndefined()}, {"settings", plan->fields()}});
            else
                row.insert("power", QJsonObject{{"invalid", true}});
        }
        result.append(row);
    }
    return {{"devices", result}, {"batteryOnly", QJsonArray::fromVariantList(batteries)}, {"unreadableProfiles", unreadable}};
}

// Keep each read scoped to one device and its contributing files. A
// revision covers even shadowed edits and referenced macro definitions.
QJsonObject inspect(const QString &directory, const QJsonObject &index, const QJsonObject &args)
{
    const auto profile = args.value("profile").toString(), device = args.value("device").toString();
    if (profile != "Defaults" && profile != "Desktop" && !index.value("games").toObject().contains(profile))
        throw std::runtime_error("Unknown profile. Use list_profiles for exact names.");
    QMap<QString, QJsonObject> loaded;
    const auto read = [&](const QString &name) -> QJsonObject {
        const auto found = loaded.constFind(name);
        if (found != loaded.cend())
            return found.value();
        auto data = readOverrides(directory, name, index);
        if (!data)
            throw std::runtime_error("Cannot read profile overrides. Repair the affected settings and retry.");
        loaded.insert(name, *data);
        return *data;
    };
    const auto local = read(profile);
    const auto active = resolvePanels(index, profile, local, device, read);
    if (!active)
        throw std::runtime_error("Invalid panel lock. Review the locked profiles.");
    const auto base = profile == "Defaults" ? QJsonObject{} : read("Defaults");
    const auto requested = args.value("fields").toVariant().toStringList();
    auto fields = inspectFields(GameFields(directory, index, profile), profile, device, index, local, *active, base, requested, args.value("frames").toBool());

    auto group = QStringList{};
    if (active->value(device + "/syncLighting").toBool()) {
        const auto owner = editOwner(index, profile, device + "/pattern");
        const auto settings = read(owner);
        if (!lightsync::valid(settings))
            throw std::runtime_error("Inconsistent lighting group. Review Sync in the editor.");
        group = lightsync::members(settings);
    }

    // The revision must be identical when asking about another field.
    // Include every reachable definition for this unit, even if this
    // particular response omits it. A shadowed link grants no access.
    QMap<QString, QJsonObject> libraries;
    QJsonObject linked;
    for (const auto &field : actions::fields(false) + actions::fields(true)) {
        const auto key = device + "/" + field;
        const bool own = active->contains(key);
        auto value = (own ? *active : base).value(key).toObject();
        if (!macroReference(value))
            continue;
        const auto owner = own ? editOwner(index, profile, key) : QStringLiteral("Defaults");
        const auto library = value.value("library").toString(), id = value.value("id").toString();
        if (library == macroLibrary(index, owner)) {
            if (!libraries.contains(library))
                libraries.insert(library, readMacroLibrary(directory, library).value_or(QJsonObject{}));
            const auto definition = libraries.value(library).value(id).toObject();
            if (!definition.isEmpty())
                linked.insert(field, definition);
        }
        if (!fields.contains(field))
            continue;
        auto detail = fields.value(field).toObject();
        value.insert("resolved", linked.contains(field));
        if (linked.contains(field))
            value.insert("summary", macroSummary(linked.value(field).toObject()));
        detail.insert("value", value);
        fields.insert(field, detail);
    }

    // QSaveFile protects individual files. Recheck the inputs before
    // returning a multi-file view while the editor can be saving changes.
    const auto changed = [] { throw std::runtime_error("Profile changed during inspection. Read it again."); };
    for (auto it = loaded.cbegin(); it != loaded.cend(); ++it)
        if (readOverrides(directory, it.key(), index) != it.value())
            changed();
    for (auto it = libraries.cbegin(); it != libraries.cend(); ++it)
        if (readMacroLibrary(directory, it.key()).value_or(QJsonObject{}) != it.value())
            changed();
    if (readIndex(directory) != index)
        changed();
    QJsonObject snapshot{{"profile", profile}, {"device", device}, {"index", index},
                               {"local", local}, {"active", *active}, {"base", base}, {"links", linked}};
    if (!group.isEmpty())
        snapshot.insert("lightingGroup", QJsonArray::fromStringList(group));
    const auto revision = revisionOf(snapshot);
    if (args.contains("revision") && args.value("revision") != revision)
        throw std::runtime_error("Stale revision. Inspect the profile again before comparing changes.");
    QJsonObject result{{"profile", profile}, {"device", device}, {"revision", revision}, {"fields", fields}};
    if (!group.isEmpty())
        result.insert("lightingGroup", QJsonArray::fromStringList(group));
    return result;
}
} // namespace

QJsonObject query(const QString &directory, const QString &tool, const QJsonObject &arguments)
{
    // Hold the same lease for every publication, from the first snapshot
    // through revision comparison, validation and atomic replacement.
    std::optional<QLockFile> lease;
    if (tool.startsWith("apply_")) {
        lease.emplace(editorLockPath());
        if (!lease->tryLock())
            throw std::runtime_error("Crosspoint is editing profiles. Close the editor and retry.");
    }
    if (tool == "list_presets" || tool == "read_preset" || tool == "preview_preset" || tool == "apply_preset")
        return presets(directory, tool, arguments);
    if (tool == "list_bindings")
        return bindings::catalog(arguments.value("panel").toString());
    if (tool == "preview_changes" || tool == "apply_changes" || tool == "preview_bindings" || tool == "apply_bindings")
        return editProfiles(directory, arguments, tool.startsWith("apply_"));
    const auto index = readIndex(directory);
    if (!index)
        throw std::runtime_error("Cannot read the Crosspoint profile index. Repair profiles.json and retry.");
    if (tool == "list_backups")
        return listBackups(directory, *index, arguments);
    if (tool == "preview_backup" || tool == "apply_backup")
        return editBackup(directory, *index, arguments, tool == "apply_backup");
    if (tool == "preview_profile" || tool == "apply_profile")
        return editProfile(directory, *index, arguments, tool == "apply_profile");
    if (tool == "preview_matches" || tool == "apply_matches")
        return editMatches(directory, *index, arguments, tool == "apply_matches");
    if (tool == "preview_routing" || tool == "apply_routing")
        return editRouting(directory, *index, arguments, tool == "apply_routing");
    if (tool == "keyboard_status")
        return keyboardStatus(*index, arguments.value("device").toString());
    if (tool == "power_status" || tool == "preview_power" || tool == "apply_power")
        return keyboardPower(directory, *index, tool, arguments);
    if (tool == "led_sdk_status") {
        const auto profile = arguments.value("profile").toString();
        if (!index->value("games").toObject().contains(profile))
            throw std::runtime_error("Choose a saved game profile from list_profiles.");
        const auto primary = applicationIds(*index, profile).value(0);
        if (!validMatch(primary) || !game::linkKey(primary).isEmpty())
            throw std::runtime_error("Choose a game with an application ID without a built-in game integration.");
        auto report = led::inspectSteam({}, primary);
        if (readIndex(directory) != index)
            throw std::runtime_error("Profile changed during the runtime check. Retry with the current game.");
        report.insert("ledSdkAllowed", index->value("ledGames").toObject().value(primary).toBool());
        const auto access = game::lightingAccess(*index);
        report.insert("gameLighting", access.value("enabled"));
        report.insert("ledSdkEnabled", access.value("sdk"));
        report.insert("follow", index->value("follow").toBool());
        report.insert("paused", index->value("paused").toArray().contains(gameOwner(*index, profile)));
        report.insert("disabled", disabledProfile(*index, profile));
        return report;
    }
    if (tool == "list_profiles")
        return profiles(*index, arguments);
    if (tool == "list_fields")
        return listFields(directory, *index, arguments.value("profile").toString(), arguments.value("panel").toString());
    if (tool == "list_devices")
        return devices(directory, *index);
    if (tool == "inspect_profile")
        return inspect(directory, *index, arguments);
    throw std::invalid_argument("Unknown Crosspoint tool.");
}
} // namespace crosspoint::inspection
