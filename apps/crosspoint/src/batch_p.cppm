module;
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>
#include <stdexcept>
#include <string>

module crosspoint.inspection:batch_p;
import :revision_p;
import :fields_p;
import :bindings_p;
import :lifecycle_p;
import crosspoint.assignments;
import crosspoint.effects;
import crosspoint.keycontrols;
import crosspoint.profiles;
import crosspoint.lightsync;
import crosspoint.typing;
import crosspoint.voice;
import crosspoint.acoustics;

namespace crosspoint::inspection
{
namespace
{
// Keep the advertised fields and the actual mutation boundary identical.
// Bindings have a separate review that checks both layers and other devices.
QString editableGroup(const GameFields &catalog, const QString &field)
{
    const auto panel = panelFor(field);
    if (panel == "assignments" || panel == "buttons" || field == "sampler" || field == "syncLighting")
        return {};
    if (!panel.isEmpty())
        return panel;
    const auto overlay = catalog.overlay(field);
    if (!overlay.isEmpty())
        return overlay == catalog.panel ? overlay : QString{};
    if (catalog.commands.contains(field) || (!catalog.commands.isEmpty() && commandField(field)))
        return "commands";
    return {};
}

struct Change {
    QString profile, field, op, owner;
    QJsonValue value;
    // A set is relative to the final parent, independent of request order.
    int rank() const
    {
        const int base = owner == "Defaults" ? 0 : 10;
        if (field.startsWith("k:")) return base + 4;
        if (field.startsWith("g:") || typing::press(field)) return base + 3;
        if (typing::rest(field)) return base + 2;
        return base + 1;
    }
};

struct Plan {
    QJsonObject index;
    QString device;
    QString directory;
    QString panel;
    mutable QMap<QString, GameFields> loaded;

    const GameFields &catalog(const QString &profile) const
    {
        auto it = loaded.constFind(profile);
        if (it != loaded.cend()) return it.value();
        return loaded.insert(profile, GameFields(directory, index, profile)).value();
    }

    QJsonObject fields(const QJsonObject &profiles, const QString &name, const QStringList &requested) const
    {
        const auto local = profiles.value(name).toObject();
        const auto active = resolvePanels(index, name, local, device, [&](const QString &owner) {
            return profiles.value(owner).toObject();
        });
        if (!active)
            throw std::runtime_error("Invalid panel lock. Review the locked profiles.");
        const auto defaults = name == "Defaults" ? QJsonObject{} : profiles.value("Defaults").toObject();
        // Two animations can have identical timing and different paint.
        // Compare validated frames, even when the inspector would show a summary.
        return inspectFields(catalog(name), name, device, index, local, *active, defaults, requested, true, true);
    }

    QJsonValue effective(const QJsonObject &profiles, const Change &change) const
    {
        const auto &field = change.field;
        const auto detail = fields(profiles, change.profile, {field}).value(field);
        if (detail.isNull())
            return QJsonValue::Undefined;
        const auto value = detail.toObject().value("value");
        if (!validProfileValue(field, value))
            throw std::runtime_error("Cannot resolve a valid inherited setting.");
        return value;
    }

    QList<Change> parse(const QJsonObject &before, const QJsonArray &input) const
    {
        QList<Change> changes;
        QSet<QPair<QString, QString>> targets;
        for (const auto &item : input) {
            const auto row = item.toObject();
            Change c{row.value("profile").toString(), row.value("field").toString(),
                     row.value("op").toString(), {}, row.value("value")};
            if (!before.contains(c.profile))
                throw std::runtime_error("Unknown profile. Use list_profiles for exact names.");
            const auto &field = c.field;
            const auto key = device + "/" + field;
            if (!panel.isEmpty()) {
                if (panelFor(field) != panel || (field != actions::shiftField(panel == "buttons") &&
                    !actions::fields(panel == "buttons").contains(field)))
                    throw std::runtime_error("Choose a control on this panel from list_bindings.");
            } else if (editableGroup(catalog(c.profile), field).isEmpty())
                throw std::runtime_error("Unsupported edit. Choose lighting, Game Mode, sensitivity, rate or audio.");
            c.owner = c.op.endsWith("_local") ? c.profile : editOwner(index, c.profile, key);
            if (!before.contains(c.owner) || (c.owner == "Defaults" && c.profile != c.owner))
                throw std::runtime_error("Invalid panel lock. Review the locked profiles.");
            if (targets.contains({c.owner, field}))
                throw std::runtime_error("Duplicate destination. Specify a shared field only once across locked profiles.");
            targets.insert({c.owner, field});
            const auto old = before.value(c.owner).toObject().value(key);
            if (!panel.isEmpty() && !old.isUndefined() && old != "profileCycle" &&
                !actions::reviewable(field, old.toVariant()))
                throw std::runtime_error("Review the existing binding in the editor first.");
            if (!old.isUndefined() && !validProfileValue(field, old))
                throw std::runtime_error("A stored value is invalid. Repair it in the editor first.");
            if (c.op == "set" || c.op == "store_local") {
                if (c.op == "set" && c.value.isString() && c.value.toString().startsWith('#'))
                    c.value = c.value.toString().toLower();
                if (!validProfileValue(field, c.value))
                    throw std::runtime_error("Invalid value for change " + std::to_string(changes.size() + 1) + ".");
                if (commandField(field) || importedCommand(field)) {
                    auto keys = c.value.toString().split('+');
                    if (keys.removeDuplicates())
                        throw std::runtime_error("Choose each key only once in a command.");
                }
            } else {
                if (!c.value.isUndefined())
                    throw std::runtime_error("Only set and store_local accept a value.");
                if (c.op == "keep") {
                    if (c.owner == "Defaults")
                        throw std::runtime_error("Defaults cannot pin a built-in value.");
                    c.value = effective(before, c);
                    if (c.value.isUndefined())
                        throw std::runtime_error("Cannot keep an unbound command.");
                } else if (c.op != "clear" && c.op != "clear_local")
                    throw std::runtime_error("Unsupported change operation.");
                else
                    fields(before, c.profile, {field}); // Reject unknown names even on a no-op.
            }
            if (!panel.isEmpty() && !c.value.isUndefined() &&
                !(c.value == "profileCycle" && c.op == "store_local") && !actions::reviewable(field, c.value.toVariant()))
                throw std::runtime_error("Use cycle for Profile Cycle. Review protected bindings in the editor.");
            changes.append(c);
        }
        std::stable_sort(changes.begin(), changes.end(), [](const auto &a, const auto &b) { return a.rank() < b.rank(); });
        return changes;
    }

    void checkCommands(const QJsonObject &after, const QList<Change> &changes) const
    {
        QSet<QString> checked;
        for (const auto &c : changes) {
            if (!commandField(c.field) || checked.contains(c.profile))
                continue;
            checked.insert(c.profile);
            auto names = catalog(c.profile).commands.keys();
            for (const auto &key : after.value(c.profile).toObject().keys())
                if (key.startsWith(device + "/cmd:"))
                    names.append(key.sliced(device.size() + 1));
            names.removeDuplicates();
            QSet<QString> folded;
            for (const auto &name : names) {
                if (folded.contains(name.toCaseFolded()))
                    throw std::runtime_error("Command names must be unique within the profile.");
                folded.insert(name.toCaseFolded());
            }
        }
    }

    QJsonArray affected(const QJsonObject &before, const QJsonObject &after, const QList<Change> &changes) const
    {
        // A Defaults edit can change the same lamp colors in hundreds of
        // games. Send each distinct set of changed fields and keys once.
        QMap<QPair<QStringList, QStringList>, QStringList> groups;
        for (const auto &name : before.keys()) {
            QStringList requested;
            bool colors = false;
            for (const auto &c : changes) {
                if (name != c.owner && c.owner != "Defaults" &&
                    editOwner(index, name, device + "/" + c.field) != c.owner)
                    continue;
                requested.append(c.field);
                const auto &field = c.field;
                colors |= field.startsWith("g:") || field.startsWith("cmd") || field == "commandLighting" ||
                          field == "baseColor" || typing::rest(field) || field == "skyColor" || field == "rippleColor" ||
                          field == "pattern" || field == "typing";
            }
            if (requested.isEmpty())
                continue;
            if (colors) {
                for (const auto *reaction : {&typing::echo, &typing::ripple}) {
                    requested.append(reaction->rest);
                    requested.append(reaction->press);
                }
                for (const auto &key : lamps())
                    requested.append("k:" + QString::fromLatin1(key.name));
            }
            const auto old = fields(before, name, requested), next = fields(after, name, requested);
            QStringList modified, keys;
            for (auto it = old.begin(); it != old.end(); ++it) {
                if (it.value() == next.value(it.key()))
                    continue;
                if (it.key().startsWith("k:"))
                    keys.append(it.key().sliced(2));
                else
                    modified.append(it.key());
            }
            if (!modified.isEmpty() || !keys.isEmpty())
                groups[{modified, keys}].append(name);
        }
        QJsonArray rows;
        for (auto it = groups.cbegin(); it != groups.cend(); ++it)
            rows.append(QJsonObject{{"profiles", QJsonArray::fromStringList(it.value())},
                                    {"fields", QJsonArray::fromStringList(it.key().first)},
                                    {"keys", QJsonArray::fromStringList(it.key().second)}});
        return rows;
    }
};

QJsonValue nullable(const QJsonValue &value)
{
    return value.isUndefined() ? QJsonValue(QJsonValue::Null) : value;
}
}

QJsonObject listFields(const QString &directory, const QJsonObject &index, const QString &profile, const QString &panel)
{
    const GameFields catalog(directory, index, profile);
    const auto model = factory();
    auto names = model.value("values").toMap().keys() + catalog.commands.keys();
    names.append(typing::echo.rest);
    names.append(typing::ripple.rest);
    const auto groups = model.value("groups").toStringList();
    QJsonObject groupNames;
    for (qsizetype i = 0; i < groups.size(); ++i) {
        const auto field = "g:" + QString::number(i);
        names.append(field);
        groupNames.insert(field, groups.at(i));
    }
    for (const auto &key : lamps()) {
        const auto code = QString::fromLatin1(key.name);
        names.append("k:" + code);
        if (gameMode::editable(code))
            names.append("block:" + code);
    }
    QMap<QString, QStringList> byGroup;
    for (const auto &name : names) {
        const auto group = editableGroup(catalog, name);
        if (!group.isEmpty() && (panel.isEmpty() || panel == group))
            byGroup[group].append(name);
    }
    QJsonObject result;
    for (auto it = byGroup.cbegin(); it != byGroup.cend(); ++it)
        result.insert(it.key(), QJsonArray::fromStringList(it.value()));
    if (!panel.isEmpty() && result.isEmpty())
        throw std::runtime_error("Unknown or unavailable panel. Use list_fields without a panel for the available names.");
    QJsonObject reply{{"profile", profile}, {"editable", result}};
    if (panel.isEmpty() || panel == "lighting") {
        reply.insert("keyGroups", groupNames);
        reply.insert("waveDirections", QJsonArray::fromStringList(waveNames()));
    }
    if (result.contains("commands") && !catalog.categories.isEmpty()) {
        reply.insert("commandCategories", QJsonObject::fromVariantMap(catalog.categories));
        if (!catalog.labels.isEmpty())
            reply.insert("commandLabels", QJsonObject::fromVariantMap(catalog.labels));
    }
    if (result.contains("surround"))
        reply.insert("listeningModes", QJsonObject::fromVariantMap(audio::listeningModes()));
    if (panel == "voice") {
        reply.insert("bypass", "voiceBypass");
        reply.insert("stages", QJsonArray::fromVariantList(voice::stages()));
    }
    return reply;
}

QJsonObject editProfiles(const QString &directory, const QJsonObject &args, bool apply)
{
    const auto index = readIndex(directory);
    if (!index)
        throw std::runtime_error("Cannot read the Crosspoint profile index.");
    const auto input = args.value("changes").toArray();
    const Plan plan{*index, args.value("device").toString(), directory, args.value("panel").toString()};
    const bool binding = !plan.panel.isEmpty();
    if (binding && ((!index->isEmpty() && index->value("version") != 2) || index->contains("profiles") || !validRouting(*index)))
        throw std::runtime_error("Review the profile index in the editor before changing assignments.");
    const auto state = binding ? profileOps::snapshot(directory, *index)
                               : profileOps::Snapshot{*index, profileSnapshot(directory, *index)};
    const auto &before = state.profiles;
    const auto fingerprint = [&](const QJsonObject &data, const QJsonArray &edits) {
        return revisionOf({{"version", 2}, {"index", validRouting(*index) ? routingState(*index) : *index},
                           {"profiles", data}, {"device", plan.device}, {"changes", edits},
                           {"panel", plan.panel}, {"libraries", state.libraries}});
    };
    const auto revision = fingerprint(before, input);
    if (apply && args.value("revision") != revision)
        throw std::runtime_error("Stale revision or different edits. Preview the changes again.");
    QJsonObject result{{"device", plan.device}, {"revision", revision}, {"saved", false}};
    if (binding) result.insert("panel", plan.panel);
    const auto changes = plan.parse(before, binding ? bindings::expand(*index, before, plan.device, plan.panel, input, result) : input);
    auto after = before;
    QJsonArray writes, undo;
    QMap<QString, QList<Change>> peers;
    for (const auto &c : changes) {
        const auto key = plan.device + "/" + c.field;
        auto edits = after.value(c.owner).toObject();
        const auto old = edits.value(key);
        if (old == c.value)
            continue; // In particular, preserve an already explicit Keep.
        auto value = c.value;
        const auto shared = edits.value(plan.device + "/syncLighting").toBool()
            ? lightsync::fields(edits.value(plan.device + "/pattern").toString()) : QStringList{};
        const auto mirror = shared.contains(c.field);
        if (mirror) {
            // Switching between cycle and wave remains reversible if all
            // members already own identical destination directions. Never
            // overwrite a peer's dormant settings to make that true.
            const bool changesFields = c.field == "pattern" && lightsync::fields(value.toString()) != shared;
            if (changesFields) {
                const auto oldPattern = old.toString();
                const bool spectrum = (oldPattern == "cycle" && value == "wave") ||
                                      (oldPattern == "wave" && value == "cycle");
                const bool editsDirection = std::any_of(changes.begin(), changes.end(), [&](const Change &other) {
                    return other.owner == c.owner && (other.field == "waveDirection" || other.field == "reverse");
                });
                if (!spectrum || editsDirection)
                    throw std::runtime_error("Review the lighting group in Effects → Sync before changing presets.");
            }
            if (!lightsync::valid(edits) || value.isUndefined())
                throw std::runtime_error("This edit changes the lighting group. Use Effects → Sync in the editor first.");
            for (const auto &peer : lightsync::members(edits)) {
                if (peer == plan.device)
                    continue;
                edits.insert(peer + "/" + c.field, value);
                peers[peer].append(c);
                writes.append(QJsonObject{{"profile", c.profile}, {"owner", c.owner}, {"field", c.field},
                                          {"device", peer}, {"before", old}, {"after", value}});
            }
        } else if (c.op == "set") {
            edits.remove(key);
            after.insert(c.owner, edits);
            if (plan.effective(after, c) == value)
                value = QJsonValue::Undefined;
        }
        edits.insert(key, value); // Undefined removes a sparse override.
        if (mirror && c.field == "pattern" && !lightsync::valid(edits))
            throw std::runtime_error("The keyboards have different direction settings. Switch presets in the editor.");
        after.insert(c.owner, edits);
        if (old == value)
            continue;
        writes.append(QJsonObject{{"profile", c.profile}, {"owner", c.owner}, {"field", c.field},
                                  {"before", nullable(old)}, {"after", nullable(value)}});
        QJsonObject inverse{{"profile", c.owner}, {"field", c.field},
                            {"op", old.isUndefined() ? "clear_local" : "store_local"}};
        if (!old.isUndefined())
            inverse.insert("value", old);
        undo.append(inverse);
    }
    result.insert("writes", writes);
    if (binding) {
        result.insert("impact", bindings::review(directory, *index, before, after, plan.device, plan.panel, input, writes));
        if (profileOps::snapshot(directory, *index) != state) profileOps::staleProfile();
    }
    if (!writes.isEmpty()) {
        plan.checkCommands(after, changes);
        // Legacy command labels can be readable but fail today's binding
        // checks. Never promise an undo that this same API would reject.
        plan.checkCommands(before, plan.parse(after, undo));
        auto affected = plan.affected(before, after, changes);
        for (auto it = peers.cbegin(); it != peers.cend(); ++it) {
            const Plan linked{*index, it.key()};
            for (const auto entry : linked.affected(before, after, it.value())) {
                auto row = entry.toObject();
                row.insert("device", it.key());
                affected.append(row);
            }
        }
        result.insert("affected", affected);
        if (undo.size() > 128)
            throw std::runtime_error("This edit affects too many controls for one undo. Review it in the editor.");
        QJsonObject reverse{{"device", plan.device}, {"changes", undo}, {"revision", fingerprint(after, undo)}};
        if (binding) reverse.insert("panel", plan.panel);
        requireReplayable(reverse);
        if (apply) {
            result.insert("undo", reverse);
            result.insert("saved", true);
            if (!publishOverrides(directory, *index, before, after))
                throw std::runtime_error("Cannot publish this batch. Check for concurrent changes and filesystem support.");
            return result;
        }
    } else {
        result.insert("affected", QJsonArray{});
    }
    if (readIndex(directory) != index || profileSnapshot(directory, *index) != before)
        throw std::runtime_error("Profiles changed during preview. Retry with current settings.");
    return result;
}
} // namespace crosspoint::inspection
