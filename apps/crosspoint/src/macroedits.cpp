#include "desk.h"
#include <QJsonObject>
#include <QMap>
#include <QScopeGuard>
#include <QSet>
#include <QUuid>
#include <utility>
import crosspoint.profiles;
import crosspoint.assignments;

namespace
{
QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QJsonObject reference(const QString &library, const QString &id)
{
    return {{"type", "macroLink"}, {"library", library}, {"id", id}};
}

QVariantMap problem(const QString &reason)
{
    return {{"error", reason}};
}
}

int Desk::macroGap(int delay, int pause, bool last, bool loops, bool entersHold) const
{
    return crosspoint::actions::macroGap(delay, pause, last, loops, entersHold);
}

QVariantMap Desk::macroInput(const QString &action) const
{
    const auto input = crosspoint::actions::macroInput(action);
    if (!input) return {};
    return {{"cost", input->cost}, {"hold", input->hold}};
}

int Desk::maxMacroSteps() const
{
    return crosspoint::actions::maxMacroSteps;
}

int Desk::maxMacroTime() const
{
    return crosspoint::actions::maxMacroTime;
}

QString Desk::macroProblem(const QVariantMap &draft) const
{
    QString reason;
    if (crosspoint::actions::macro(QJsonObject::fromVariantMap(draft), &reason))
        return {};
    return reason.isEmpty() ? QStringLiteral("Check the name and timings. Include a key, mouse, media, text or launch step.") : reason;
}

std::optional<QJsonObject> Desk::macroEntries(const QString &library) const
{
    if (missingLibraries.contains(library))
        return std::nullopt;
    if (cached())
        return sampleMacros.value(library);
    return crosspoint::readMacroLibrary(directory, library);
}

bool Desk::validLink(const QString &profile, const QJsonObject &link) const
{
    const auto library = crosspoint::macroLibrary(state, profile);
    if (library.isEmpty() || !crosspoint::macroReference(link) || link["library"] != library)
        return false;
    const auto entries = macroEntries(library);
    const auto definition = entries ? entries->value(link["id"].toString()).toObject() : QJsonObject{};
    return !definition.isEmpty() && validMacroTargets(definition);
}

// Keep links intact in the edit and undo maps. Only resolve the definitions
// the current view actually references, including hidden and locked slots.
QVariantMap Desk::assignedMacros(const QString &profile, const QVariantMap &raw,
                                const QVariantMap &projected, const QVariantMap &base) const
{
    QMap<QString, QJsonObject> fetched;
    QVariantMap definitions;
    const auto collect = [&](const QVariantMap &fields, const QString &source, bool locked) {
        for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
            if (it->typeId() != QMetaType::QVariantMap)
                continue;
            const auto link = it->toMap();
            if (link.value("type") != "macroLink")
                continue;
            const auto key = link.value("id").toString();
            const auto name = locked ? crosspoint::editOwner(state, source, it.key()) : source;
            const auto library = crosspoint::macroLibrary(state, name);
            if (library.isEmpty() || link.value("library") != library)
                continue;
            if (!fetched.contains(library))
                fetched.insert(library, macroEntries(library).value_or(QJsonObject{}));
            const auto item = fetched.value(library).value(key);
            if (item.isObject())
                definitions.insert(library + "/" + key, item.toVariant());
        }
    };
    collect(raw, profile, false);
    if (projected != raw)
        collect(projected, profile, true);
    collect(base, "Defaults", false);
    return definitions;
}

std::optional<QJsonObject> Desk::frozenEdits(const QString &profile, QJsonObject edits) const
{
    return crosspoint::freezeBackup(state, profile, std::move(edits),
        [this](const QString &id) { return macroEntries(id); });
}

// Only opening or confirming a library edit needs to inventory assignments.
// Read the stored fields, including disabled profiles and hidden slots.
QVariantMap Desk::assignmentSnapshot(const QJsonObject &entries, const QString &owner,
                                     const std::function<QString(const QJsonValue &)> &identify,
                                     const MacroVisitor &visitMacro) const
{
    QVariantMap uses;
    if (!entries.isEmpty()) {
        QMap<QString, QString> devices;
        for (const auto &candidate : units) {
            const auto unit = candidate.toMap();
            devices.insert(unit.value("uid").toString(), unit.value("name").toString());
        }
        for (int i = 0; i < names.size(); ++i) {
            if (!owner.isEmpty() && crosspoint::gameOwner(state, names[i]) != owner)
                continue;
            const auto values = readProfile(names[i]);
            if (!values)
                return problem("Cannot check references in " + names[i] + ". Repair the profile first.");
            for (auto it = values->begin(); it != values->end(); ++it) {
                const auto id = identify(it.value());
                const auto nested = visitMacro ? it.value().toObject() : QJsonObject{};
                if (id.isEmpty() && nested["type"] != "macro")
                    continue;
                const auto unit = it.key().section('/', 0, 0);
                auto device = devices.value(unit);
                if (device.isEmpty())
                    device = "Saved device · " + unit.right(6);
                if (id.isEmpty()) {
                    visitMacro(nested, names[i], it.key(), device);
                    continue;
                }
                auto list = uses.take(id).toList();
                list.append(QVariantMap{{"profile", i}, {"key", it.key()}, {"device", device}});
                uses.insert(id, list);
            }
        }
    }
    return {{"entries", entries.toVariantMap()}, {"uses", uses}};
}

// The assignment picker needs names and stable snapshots, never a scan
// of the controls using each definition across all application variants.
QVariantList Desk::macroChoices(int profile) const
{
    QVariantList result;
    if (invalid || profile < 0 || profile >= names.size())
        return result;
    const auto library = crosspoint::macroLibrary(state, names[profile]);
    if (library.isEmpty())
        return result;
    const auto entries = macroEntries(library);
    if (!entries)
        return result;
    for (auto it = entries->begin(); it != entries->end(); ++it) {
        const auto definition = it.value().toObject();
        result.append(QVariantMap{{"title", definition["name"].toString()}, {"group", "Macros"},
                                   {"action", "macro:" + it.key()}, {"link", reference(library, it.key()).toVariantMap()},
                                   {"definition", definition}});
    }
    return result;
}

bool Desk::canLinkMacro(int profile, const QVariantMap &link, const QVariantMap &expected) const
{
    if (invalid || profile < 0 || profile >= names.size() || expected.isEmpty())
        return false;
    const auto library = crosspoint::macroLibrary(state, names[profile]);
    const auto id = link.value("id").toString();
    if (library.isEmpty() || reference(library, id) != QJsonObject::fromVariantMap(link))
        return false;
    const auto entries = macroEntries(library);
    const auto current = entries ? entries->value(id).toObject() : QJsonObject{};
    return current == QJsonObject::fromVariantMap(expected) && validMacroTargets(current);
}

QVariantMap Desk::macros(int profile) const
{
    if (invalid || profile < 0 || profile >= names.size())
        return problem("No editable application.");
    const auto owner = crosspoint::gameOwner(state, names[profile]);
    const auto library = crosspoint::macroLibrary(state, owner);
    const auto groups = state.value("macroLibraries");
    if ((!groups.isUndefined() && !groups.isObject()) ||
        (groups.toObject().contains(owner) && library.isEmpty()))
        return problem("Cannot identify this macro library. Check profiles.json.");
    const auto data = library.isEmpty() ? std::optional{QJsonObject{}} : macroEntries(library);
    if (!data)
        return problem("Cannot read the macro library. Repair it before saving.");
    auto result = assignmentSnapshot(*data, owner, [&](const QJsonValue &value) {
        const auto link = value.toObject();
        return link["type"] == "macroLink" && link["library"] == library ? link["id"].toString() : QString{};
    });
    if (!result.contains("error")) {
        result.insert("owner", owner);
        result.insert("library", library);
    }
    return result;
}

QVariantMap Desk::updateMacro(int profile, const QVariantMap &expected, const QString &id,
                              const QVariantMap &definition)
{
    const auto current = macros(profile);
    if (current.contains("error"))
        return current;
    if (QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(expected))
        return problem("The library or its assignments changed. Reopen it to review them.");
    const auto owner = current.value("owner").toString();
    auto group = current.value("library").toString();
    const auto before = QJsonObject::fromVariantMap(current.value("entries").toMap());
    const auto sites = current.value("uses").toMap().value(id).toList();
    if (!id.isEmpty() && !before.contains(id))
        return problem("That macro is no longer available.");
    const auto key = id.isEmpty() ? newId() : id;
    auto after = before;
    if (definition.isEmpty()) {
        if (id.isEmpty())
            return problem("Choose a macro to delete.");
        after.remove(id);
    } else {
        after.insert(key, QJsonObject::fromVariantMap(definition));
        if (!crosspoint::validMacroLibrary(after))
            return problem("Check the steps and choose a unique name for this application.");
        if (!validMacroTargets(after.value(key).toObject()))
            return problem("A launch shortcut is missing. Replace or remove its step.");
    }
    const bool fresh = group.isEmpty();
    if (fresh)
        group = newId();
    const auto link = reference(group, key).toVariantMap();
    auto previous = before.value(key).toObject();
    auto updated = after.value(key).toObject();
    for (auto field : {"name", "color"}) {
        previous.remove(field);
        updated.remove(field);
    }
    const auto error = commitLibraryEdit(sites, definition.isEmpty() ? QVariant(link) : QVariant{},
                                         previous != updated, [&]() -> QString {
        if (!cached() && !crosspoint::saveMacroLibrary(directory, group, before, after))
            return "Cannot update the macro library. Reopen it and try again.";
        if (fresh) {
            auto next = state;
            auto groups = state.value("macroLibraries").toObject();
            groups.insert(owner, group);
            next.insert("macroLibraries", groups);
            if (!save(next)) {
                if (!cached())
                    crosspoint::discardMacroLibrary(directory, group, after);
                return "Cannot add the macro library to this application.";
            }
        }
        if (cached())
            sampleMacros.insert(group, after);
        return {};
    });
    if (!error.isEmpty())
        return problem(error);
    // Script calls use the exact name even when no physical control is
    // bound to this macro. Recheck all affected variants after publication.
    if (!sample && (previous != updated || before.value(key)["name"] != after.value(key)["name"])) {
        const auto access = state.value("scriptAccess").toObject();
        for (auto it = access.begin(); it != access.end(); ++it) {
            for (const auto &entry : it.value().toObject()) {
                const auto grant = entry.toObject();
                if (grant.value("library") == group && grant.value("macros").toObject().contains(key)) {
                    reportSaved(it.key());
                    break;
                }
            }
        }
    }
    return {{"id", key}, {"ref", link}};
}

QString Desk::commitLibraryEdit(const QVariantList &sites, const QVariant &removed, bool notify,
                                const std::function<QString()> &commit)
{
    // Restore affected controls before removing the definition. A reader
    // always sees either a valid binding or the ordinary control. On failure
    // roll back our own writes, leaving concurrent edits alone.
    QMap<int, QVariantMap> originals, resets;
    QSet<int> written;
    auto revert = qScopeGuard([&] {
        for (const int i : std::as_const(written)) {
            if (editsFor(names[i]) == resets[i])
                store(i, originals[i]);
        }
    });
    if (removed.isValid() && !sites.isEmpty()) {
        const auto base = editsFor(names.first());
        if (unreadable.contains(names.first()))
            return "Repair Defaults before resetting linked controls.";
        for (const auto &site : sites) {
            const auto entry = site.toMap();
            const int i = entry.value("profile").toInt();
            const auto field = entry.value("key").toString();
            if (!originals.contains(i))
                resets[i] = originals[i] = editsFor(names[i]);
            const auto standard = crosspoint::actions::fallback(field.section('/', 1));
            if (standard.isEmpty() || originals[i].value(field) != removed)
                return "A linked control changed. Reopen the library to review it.";
            // Defaults may itself lose this shortcut in the same edit.
            // Pin the ordinary action only when a different override survives.
            if (i && base.contains(field) && base.value(field) != removed && base.value(field) != standard)
                resets[i].insert(field, standard);
            else
                resets[i].remove(field);
        }
    }
    if (!cached()) {
        const auto index = crosspoint::readIndex(directory);
        if (!index || index->value("macroLibraries") != state.value("macroLibraries") ||
            index->value("games").toObject() != state.value("games").toObject() ||
            index->value("variantOf") != state.value("variantOf"))
            return "The application list changed. Reopen the editor.";
    }
    for (auto it = resets.cbegin(); it != resets.cend(); ++it) {
        const int i = it.key();
        if (editsFor(names[i]) != originals[i] || !store(i, it.value()))
            return "Cannot reset the linked controls. Reopen the library and check the profiles.";
        written.insert(i);
    }
    const auto error = commit();
    if (!error.isEmpty())
        return error;
    revert.dismiss();
    stage();
    // ProfileSaved already understands Defaults, the active variant and
    // cross-game panel locks. A rename alone cannot change the output.
    if (!sample && !removed.isValid() && notify) {
        QSet<int> notified;
        for (const auto &item : sites) {
            const int index = item.toMap().value("profile").toInt();
            if (!notified.contains(index)) {
                notified.insert(index);
                reportSaved(names[index]);
            }
        }
    }
    return {};
}

QVariantMap Desk::detachMacro(int profile, const QString &key, const QVariantMap &link, const QVariantMap &definition)
{
    if (profile < 0 || profile >= names.size() || definition.isEmpty())
        return {};
    const auto owner = names.at(profile);
    const auto library = crosspoint::macroLibrary(state, owner);
    const auto id = link.value("id").toString();
    if (library.isEmpty() || reference(library, id) != QJsonObject::fromVariantMap(link))
        return {};
    const auto entries = macroEntries(library);
    if (!entries || entries->value(id).toObject() != QJsonObject::fromVariantMap(definition))
        return {};
    return storeEdit(profile, {{key, link}}, {{key, definition}}, true);
}

bool Desk::copyMacroLinks(const QString &source, const QString &target, QJsonObject &next,
                          QJsonObject &edits, std::function<void()> &rollback)
{
    const auto plan = crosspoint::planMacroCopy(next, source, target, edits,
        [this](const QString &id) { return macroEntries(id); });
    if (!plan)
        return false;
    if (plan->library.isEmpty())
        return true;

    const auto &[group, fresh, before, after] = *plan;
    if (fresh) {
        auto groups = next.value("macroLibraries").toObject();
        groups.insert(target, group);
        next.insert("macroLibraries", groups);
    }
    if (cached())
        sampleMacros.insert(group, after);
    else if (!crosspoint::saveMacroLibrary(directory, group, before, after))
        return false;
    rollback = [this, fresh, group, before, after] {
        if (cached()) {
            if (fresh)
                sampleMacros.remove(group);
            else
                sampleMacros[group] = before;
        } else if (fresh)
            crosspoint::discardMacroLibrary(directory, group, after);
        else
            crosspoint::saveMacroLibrary(directory, group, after, before);
    };
    return true;
}
