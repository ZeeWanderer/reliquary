module;
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <stdexcept>

module crosspoint.inspection:routing_p;
import :revision_p;
import crosspoint.profiles;

namespace crosspoint::inspection
{
namespace
{
// A profile switch can make an existing assignment active. Cover its
// linked library even if the sparse profile still contains the same ID.
QJsonObject routingInputs(const QString &directory, const QJsonObject &index)
{
    const auto profiles = profileSnapshot(directory, index);
    QJsonObject libraries;
    for (auto it = profiles.begin(); it != profiles.end(); ++it) {
        const auto fields = it.value().toObject();
        for (auto field = fields.begin(); field != fields.end(); ++field) {
            const auto reference = field.value().toObject();
            if (!macroReference(reference)) continue;
            const auto library = reference.value("library").toString();
            if (libraries.contains(library) || library != macroLibrary(index, it.key())) continue;
            const auto entries = readMacroLibrary(directory, library);
            if (!entries)
                throw std::runtime_error("Repair the linked macro library before changing profiles.");
            libraries.insert(library, revisionOf(*entries));
        }
    }
    return {{"profiles", profiles}, {"libraries", libraries}};
}

QString routingRevision(const QJsonObject &index, const QJsonObject &inputs, const QJsonArray &changes)
{
    return revisionOf({{"routing", changes}, {"index", routingState(index)}, {"inputs", inputs}});
}

QJsonObject step(const QString &op, const QString &profile)
{
    QJsonObject change{{"op", op}};
    if (!profile.isEmpty()) change.insert("profile", profile);
    return change;
}

// Keep the public inverse in the same restricted language as the request.
// No client can supply a replacement index or a serialized set of permissions.
struct Routing {
    QJsonObject index;
    QJsonArray undo;
    QSet<QString> groups;
    QSet<QString> panels;

    void change(const QJsonObject &action)
    {
        const auto op = action.value("op").toString(), profile = action.value("profile").toString();
        const auto unit = action.value("device").toString(), panel = action.value("panel").toString();
        const bool share = op == "lock" || op == "unlock";
        const bool needsProfile = op != "unpin" && op != "unlock";
        if (needsProfile != action.contains("profile") || share != action.contains("panel") ||
            share != action.contains("device"))
            throw std::runtime_error("Use profile for pin and variant operations, no profile for unpin or unlock, and device and panel only for locks.");
        if (share) {
            const auto key = unit + "/" + panel;
            const auto old = index.value("locks").toObject().value(key);
            if (!routingPanel(panel))
                throw std::runtime_error("This panel requires the editor.");
            if (old == profile && op == "lock") return;
            if (!setPanelOwner(index, unit, panel, profile))
                throw std::runtime_error("Check the panel owner. Unlock an existing panel before locking it to another profile.");
            panels.insert(key);
            auto inverse = step(op == "lock" ? "unlock" : "lock", old.toString());
            inverse.insert("device", unit);
            inverse.insert("panel", panel);
            undo.prepend(inverse);
            return;
        }

        const auto pin = index.value("pin").toString();
        const auto owner = gameOwner(index, profile);
        if (op == "pin" || op == "unpin") {
            if (!setPin(index, profile))
                throw std::runtime_error("Pin Desktop or an enabled game profile.");
            if (pin == profile) return;
            if (!pin.isEmpty()) groups.insert(gameOwner(index, pin));
            groups.insert(owner);
            undo.prepend(step(pin.isEmpty() ? "unpin" : "pin", pin));
            return;
        }

        const auto selected = selectedProfile(index, profile);
        if (!changeVariant(index, profile, op))
            throw std::runtime_error("Check the variant and operation. Enable a variant before selecting it. The default cannot be disabled.");
        groups.insert(owner);
        if (op == "default") {
            undo.prepend(step("default", owner));
        } else if (op == "use") {
            if (profile != selected) undo.prepend(step("use", selected));
        } else if (op == "enable") {
            undo.prepend(step("disable", profile));
        } else {
            // Disabling a selected, pinned variant can clear both decisions.
            if (pin == profile) undo.prepend(step("pin", pin));
            if (selected == profile) undo.prepend(step("use", selected));
            undo.prepend(step("enable", profile));
        }
    }
};

QJsonObject describeRouting(const QJsonObject &index, const QStringList &roots)
{
    const auto pin = index.value("pin").toString();
    const bool follow = index.value("follow").toBool();
    const auto fallback = pin.isEmpty() ? QStringLiteral("Desktop") : pin;
    const auto paused = index.value("paused").toArray();
    QMap<QString, QJsonArray> members, disabled;
    for (const auto &name : index.value("games").toObject().keys()) {
        const auto owner = gameOwner(index, name);
        members[owner].append(name);
        if (disabledProfile(index, name)) disabled[owner].append(name);
    }
    QJsonArray groups;
    for (const auto &root : roots) {
        const auto owner = gameOwner(index, root);
        const auto ids = applicationIds(index, owner);
        const auto selected = selectedProfile(index, owner);
        const bool match = pin.isEmpty() && follow && !ids.isEmpty() && !paused.contains(owner);
        groups.append(QJsonObject{{"owner", owner}, {"selected", selected}, {"profiles", members.value(owner)},
                                  {"disabled", disabled.value(owner)}, {"ids", QJsonArray::fromStringList(ids)},
                                  {"paused", paused.contains(owner)}, {"onFocus", match ? selected : fallback}});
    }
    return {{"pin", pin}, {"follow", follow}, {"unmatched", fallback}, {"games", groups}};
}

// Include both old and proposed locks. Even when no device is present,
// accepting an impossible combination would also break the inverse.
QJsonArray panelChanges(const QJsonObject &before, const QJsonObject &after,
                        const QJsonObject &profiles, const QSet<QString> &panels)
{
    if (panels.isEmpty()) return {};
    const auto old = before.value("locks").toObject(), next = after.value("locks").toObject();
    const auto counts = panelCounts(before, profiles, panels);
    QJsonArray result;
    QStringList keys = panels.values();
    keys.sort();
    for (const auto &key : keys) {
        if (old.value(key) == next.value(key)) continue;
        result.append(QJsonObject{{"device", key.section('/', 0, 0)}, {"panel", key.section('/', 1)},
                                  {"before", old.value(key).toString()}, {"after", next.value(key).toString()},
                                  {"localOverrides", counts.value(key)}});
    }
    return result;
}
}

QJsonObject editRouting(const QString &directory, const QJsonObject &index, const QJsonObject &args, bool apply)
{
    if ((!index.isEmpty() && index.value("version") != 2) || index.contains("profiles"))
        throw std::runtime_error("Save the old profile format in the editor before editing routing.");
    if (!validRouting(index))
        throw std::runtime_error("Repair invalid profile routing metadata before editing.");
    const auto inputs = routingInputs(directory, index);
    const auto profiles = inputs.value("profiles").toObject();
    const auto changes = args.value("changes").toArray();
    const auto revision = routingRevision(index, inputs, changes);
    if (apply && args.value("revision") != revision)
        throw std::runtime_error("Stale profiles or different routing choices. Preview the changes again.");
    Routing plan{index};
    for (const auto &entry : changes) plan.change(entry.toObject());
    auto &next = plan.index;
    const bool changed = routingState(next) != routingState(index);
    if (changed && index.isEmpty()) {
        next.insert("version", 2);
        next.insert("games", QJsonObject{});
    }
    const auto panels = panelChanges(index, next, profiles, plan.panels);
    const bool pinChanged = index.value("pin").toString() != next.value("pin").toString();
    const bool global = !panels.isEmpty() || pinChanged;
    QStringList roots;
    for (const auto &name : index.value("games").toObject().keys())
        if (gameOwner(index, name) == name && (pinChanged || plan.groups.contains(name)))
            roots.append(name);
    QJsonArray affected, scripts;
    const auto access = index.value("scriptAccess").toObject();
    for (const auto &profile : profiles.keys()) {
        if (!changed || profile == "Defaults" || (!global && !plan.groups.contains(gameOwner(index, profile))))
            continue;
        affected.append(profile);
        if (!access.value(profile).toObject().isEmpty()) scripts.append(profile);
    }
    const auto editing = index.value("last").toString();
    QJsonObject result{{"before", describeRouting(index, roots)}, {"after", describeRouting(next, roots)},
                       {"editing", profiles.contains(editing) ? editing : QStringLiteral("Desktop")},
                       {"panels", panels}, {"affected", affected}, {"profilesWithScriptAccess", scripts},
                       {"revision", revision}, {"changed", changed}, {"saved", false}};
    QJsonObject inverse;
    if (changed) {
        if (plan.undo.size() > 128)
            throw std::runtime_error("Too many inverse operations. Split the routing changes into smaller batches.");
        Routing restored{next};
        for (const auto &entry : plan.undo) restored.change(entry.toObject());
        auto original = index;
        if (original.isEmpty()) original = {{"version", 2}, {"games", QJsonObject{}}};
        if (!validRouting(next) || routingState(restored.index) != routingState(original))
            throw std::runtime_error("Cannot reverse these changes safely. Check variant membership and shared panels.");
        inverse = {{"changes", plan.undo}, {"revision", routingRevision(next, inputs, plan.undo)}};
        requireReplayable(inverse);
    }
    if (routingInputs(directory, index) != inputs || readIndex(directory) != index)
        throw std::runtime_error("Profiles changed during review. Preview the changes again.");
    if (apply && changed) {
        if (!saveIndex(directory, next))
            throw std::runtime_error("Could not save profile routing. Check storage and retry.");
        result.insert("saved", true);
        result.insert("undo", inverse);
    }
    return result;
}
} // namespace crosspoint::inspection
