module;
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <optional>
#include <stdexcept>
#include <utility>

module crosspoint.inspection:bindings_p;
import :revision_p;
import crosspoint.assignments;
import crosspoint.mousebuttons;
import crosspoint.profiles;

namespace crosspoint::inspection::bindings
{
QJsonObject catalog(const QString &panel)
{
    const bool mouse = panel == "buttons";
    QJsonObject primary, secondary, actionsByGroup;
    for (const auto &field : actions::fields(mouse))
        (field.startsWith("layer:") ? secondary : primary).insert(field, actions::fallback(field));
    for (const auto &item : actions::catalog()) {
        const auto entry = item.toMap();
        const auto group = entry.value("group").toString();
        auto codes = actionsByGroup.value(group).toObject();
        codes.insert(entry.value("action").toString(), entry.value("title").toString());
        actionsByGroup.insert(group, codes);
    }
    const auto choices = [&](bool shifted) {
        QJsonObject result;
        for (const auto &code : actions::specials(mouse, shifted))
            result.insert(code, actions::label(code));
        return result;
    };
    QJsonObject result{{"panel", panel}, {"primary", primary}, {"shifted", secondary},
            {"sharedShift", actions::shiftField(mouse)}, {"actions", actionsByGroup},
            {"primaryActions", choices(false)}, {"shiftedActions", choices(true)}};
    if (mouse) {
        QJsonObject locations;
        QJsonObject quick;
        for (const auto &button : mousebuttons::controls)
            if (button.location)
                locations.insert(button.field, QString::fromLatin1(button.location));
        for (const auto &field : mousebuttons::fields())
            quick.insert(field, QJsonArray::fromStringList(actions::quickChoices(field)));
        result.insert("quickActions", quick);
        result.insert("locations", locations);
        result.insert("wheelInputs", QJsonObject{{"fields", QJsonArray{"scrollUp", "scrollDown"}},
            {"groups", QJsonArray{"Keys", "Media", "Mouse", "Shortcuts", "Plasma"}}, {"primaryActions", QJsonArray{"native", "off"}},
            {"shiftedActions", QJsonArray{"base", "off"}}, {"trial", "CROSSPOINT_WHEEL_TEST=1"}});
    }
    return result;
}

namespace
{
CyclePlan cycle(const QJsonObject &index, const QJsonObject &profiles, const QString &name, const QString &key)
{
    auto plan = planCycle(index, name, key, [&](const QString &profile) -> std::optional<QJsonObject> {
        if (!profiles.contains(profile)) return {};
        return profiles.value(profile).toObject();
    });
    if (!plan.error.isEmpty()) throw std::runtime_error(plan.error.toStdString());
    return plan;
}

// Keep the maps sparse. Storing even the original F-key as an explicit
// binding can require diverting the row. A hidden edit must also be safe
// when the panel is unlocked later.
QVariantMap settings(const QJsonObject &profiles, const QString &owner, const QString &unit, bool mouse)
{
    const auto defaults = profiles.value("Defaults").toObject(), local = profiles.value(owner).toObject();
    QVariantMap values;
    auto fields = actions::fields(mouse);
    fields.append(actions::shiftField(mouse));
    for (const auto &field : std::as_const(fields)) {
        const auto key = unit + "/" + field;
        const auto value = (local.contains(key) ? local : defaults).value(key);
        if (!value.isUndefined()) values.insert(field, value.toVariant());
    }
    return values;
}

QStringList selectors(const QVariantMap &values)
{
    QStringList result;
    for (auto it = values.begin(); it != values.end(); ++it)
        if (it.value().toString() == "layer") result.append(it.key());
    return result;
}

bool allowsLayer(const QVariantMap &values, const QString &field, bool mouse)
{
    const auto primary = mouse ? field.sliced(6) : "assign:" + field.sliced(6);
    return mousebuttons::allowsLayer(values.value(primary, actions::fallback(primary)), primary);
}

QStringList overrides(const QVariantMap &values, bool mouse)
{
    QStringList result;
    if (selectors(values).isEmpty() && !values.value(actions::shiftField(mouse)).toBool()) return result;
    for (const auto &field : actions::fields(mouse)) {
        if (!field.startsWith("layer:") || values.value(field, "base") == "base") continue;
        if (allowsLayer(values, field, mouse)) result.append(field);
    }
    return result;
}

// Only previously enabled receivers can react to another device's
// selector. Compare their dispatch with and without this source.
QJsonArray receivers(const QJsonObject &index, const QJsonObject &profiles, const QString &profile,
                     const QString &unit, const QMap<QString, bool> &peers)
{
    QJsonArray result;
    for (auto it = peers.begin(); it != peers.end(); ++it) {
        if (it.key() == unit) continue;
        const auto option = actions::shiftField(it.value());
        const auto owner = editOwner(index, profile, it.key() + "/" + option);
        const auto effective = settings(profiles, owner, it.key(), it.value());
        if (!effective.value(option).toBool()) continue;
        auto isolated = effective;
        isolated.remove(option);
        if (!actions::reviewableTransition(isolated, effective, it.value()))
            throw std::runtime_error("G-Shift affects a protected action on another device. Review it in the editor.");
        const auto targets = overrides(effective, it.value());
        if (!targets.isEmpty())
            result.append(QJsonObject{{"device", it.key()}, {"fields", QJsonArray::fromStringList(targets)}});
    }
    return result;
}
}

QJsonArray expand(const QJsonObject &index, const QJsonObject &profiles, const QString &device,
                  const QString &panel, const QJsonArray &changes, QJsonObject &result)
{
    panelCounts(index, profiles, {device + "/" + panel});
    for (const QJsonValue item : changes) {
        if (item["op"] != "cycle") continue;
        if (changes.size() != 1 || !item["value"].isUndefined())
            throw std::runtime_error("Review Profile Cycle separately, without a value.");
        const auto field = item["field"].toString();
        const auto plan = cycle(index, profiles, item["profile"].toString(), device + "/" + field);
        result.insert("cycle", QJsonObject{{"game", plan.game}, {"enabled", plan.enabled},
            {"members", QJsonArray::fromStringList(plan.members)}, {"changed", plan.changed}});
        QJsonArray expanded;
        for (const auto &name : plan.members)
            expanded.append(QJsonObject{{"profile", name}, {"field", field}, {"op", "store_local"}, {"value", "profileCycle"}});
        return expanded;
    }
    return changes;
}

QJsonArray review(const QString &directory, const QJsonObject &index, const QJsonObject &before,
                  const QJsonObject &after, const QString &device, const QString &panel,
                  const QJsonArray &input, const QJsonArray &writes)
{
    const bool mouse = panel == "buttons";
    // The editor cannot assign a second action to the selector itself or
    // to a mouse slot still sending its own HID event. Check the completed
    // batch so setting the primary in the same request works in any order.
    // Explicit local stores can also restore previously dormant overrides.
    for (const QJsonValue edit : input) {
        const auto field = edit["field"].toString();
        if (!field.startsWith("layer:") || (edit["op"] != "set" && edit["op"] != "keep")) continue;
        const auto owner = editOwner(index, edit["profile"].toString(), device + "/" + field);
        if (!allowsLayer(settings(after, owner, device, mouse), field, mouse))
            throw std::runtime_error("Choose a primary software action on this control before assigning its G-Shift action.");
    }
    if (writes.isEmpty()) return {};
    QMap<QString, bool> peers;
    for (const auto &profile : before) {
        const auto edits = profile.toObject();
        for (auto it = edits.begin(); it != edits.end(); ++it) {
            const auto field = it.key().section('/', 1);
            if (field != actions::shiftField(false) && field != actions::shiftField(true)) continue;
            const auto unit = it.key().section('/', 0, 0);
            const bool buttons = field == actions::shiftField(true);
            if (!unitId(unit) || peers.value(unit, buttons) != buttons)
                throw std::runtime_error("Repair the saved G-Shift device identities in the editor first.");
            peers.insert(unit, buttons);
        }
    }

    // Revalidate expanded cycles and their inverse here. A client can also
    // supply raw store_local rows, so expansion alone cannot authorize them.
    QSet<QPair<QString, QString>> checked;
    for (const QJsonValue write : writes) {
        const auto key = device + "/" + write["field"].toString(), profile = write["owner"].toString();
        const auto pair = qMakePair(gameOwner(index, profile), key);
        if (checked.contains(pair)) continue;
        for (const bool reverse : {false, true}) {
            if (write[reverse ? "before" : "after"] != "profileCycle") continue;
            const auto &target = reverse ? before : after;
            const auto plan = cycle(index, reverse ? after : before, profile, key);
            for (const auto &name : plan.members)
                if (target.value(name).toObject().value(key) != "profileCycle")
                    throw std::runtime_error("Use cycle for the entire game. Review individual cycle repairs in the editor.");
            for (const QJsonValue row : writes)
                if (device + "/" + row["field"].toString() != key)
                    throw std::runtime_error("Review Profile Cycle separately from other controls.");
            checked.insert(pair);
        }
    }

    QJsonArray impact;
    for (const auto &name : before.keys()) {
        const auto owner = editOwner(index, name, device + "/" + actions::shiftField(mouse));
        const auto compare = [&](const QString &source, bool hidden) {
            const auto old = settings(before, source, device, mouse), next = settings(after, source, device, mouse);
            if (old == next) return;
            if (!actions::reviewableTransition(old, next, mouse))
                throw std::runtime_error("Review protected actions in the editor. Move an existing G-Shift selector in the same batch.");
            const auto from = selectors(old), to = selectors(next);
            QJsonObject row{{"profile", name}, {"owner", source}, {"hidden", hidden},
                            {"selectorsBefore", QJsonArray::fromStringList(from)},
                            {"selectorsAfter", QJsonArray::fromStringList(to)},
                            {"shiftedBefore", QJsonArray::fromStringList(overrides(old, mouse))},
                            {"shiftedAfter", QJsonArray::fromStringList(overrides(next, mouse))}};
            if (from != to)
                row.insert("receivers", receivers(index, before, name, device, peers));
            if (!hidden && name != "Defaults") {
                const auto custom = [&](const QJsonObject &data) {
                    const auto values = activeAssignments(directory, index, name, device, data.value("Defaults").toObject(),
                                                          data.value(source).toObject(), mouse);
                    const auto compiled = values ? actions::compile(*values, mouse) : std::nullopt;
                    if (!compiled) throw std::runtime_error("Repair the affected assignments in the editor first.");
                    return compiled->custom;
                };
                const bool was = custom(before), now = custom(after);
                if (!mouse) {
                    row.insert("customRowBefore", was);
                    row.insert("customRowAfter", now);
                    row.insert("savedAccess", keyboardGrants(index, "assignments").contains(device));
                }
            }
            impact.append(row);
        };
        compare(owner, false);
        if (owner != name) compare(name, true);
    }
    return impact;
}
}
