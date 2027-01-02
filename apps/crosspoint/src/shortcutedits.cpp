#include "desk.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <stop_token>
import reliquary.jobs;
import crosspoint.assignments;
import crosspoint.profiles;
import crosspoint.shortcuts;

namespace
{
// One reference per definition even if several rows use the same target.
// Templates have the same lanes but keep their name outside the definition.
QSet<QString> launchIds(const QJsonObject &definition)
{
    QSet<QString> ids;
    for (const auto *part : {"press", "hold", "release"}) {
        const auto steps = definition.value(part).toArray();
        for (const auto &step : steps) {
            const auto id = crosspoint::actions::shortcutId(step.toObject().value("action").toString());
            if (!id.isEmpty())
                ids.insert(id);
        }
    }
    return ids;
}
}

bool Desk::validMacroTargets(const QJsonObject &definition) const
{
    const auto ids = launchIds(definition);
    if (ids.isEmpty())
        return true;
    const auto entries = shortcutEntries();
    for (const auto &id : ids)
        if (!entries || !entries->contains(id))
            return false;
    return true;
}

std::optional<QJsonObject> Desk::shortcutEntries() const
{
    if (shortcutsMissing)
        return std::nullopt;
    if (cached())
        return sampleShortcuts;
    return crosspoint::shortcuts::read(directory);
}

// Ordinary profile views only need labels. Discover every binding when
// the shortcut library opens and again before committing a reviewed edit.
QVariantMap Desk::shortcutNames() const
{
    QVariantMap labels;
    const auto entries = shortcutEntries();
    if (entries)
        for (auto it = entries->begin(); it != entries->end(); ++it)
            labels.insert("launch:" + it.key(), it.value().toObject().value("name").toString());
    return labels;
}

QVariantMap Desk::shortcuts() const
{
    if (invalid)
        return {{"error", "Cannot check assignments. Repair profiles.json first."}};
    const auto entries = shortcutEntries();
    if (!entries)
        return {{"error", "Cannot read shortcuts.json. Check the file and its permissions."}};
    QVariantMap macroUses;
    const auto record = [&](const QJsonObject &definition, const QString &name, const QString &owner,
                            const QString &kind, const QString &key = {}, const QString &device = {}) {
        for (const auto &id : launchIds(definition)) {
            if (!entries->contains(id))
                continue;
            auto list = macroUses.take(id).toList();
            list.append(QVariantMap{{"name", name}, {"owner", owner}, {"kind", kind}, {"key", key}, {"device", device}});
            macroUses.insert(id, list);
        }
    };
    auto result = assignmentSnapshot(*entries, {}, [](const QJsonValue &value) {
        return crosspoint::actions::shortcutId(value.toString());
    }, [&](const QJsonObject &definition, const QString &profile, const QString &key, const QString &device) {
        record(definition, definition.value("name").toString(), profile, "slot", key, device);
    });
    if (result.contains("error"))
        return result;
    if (!entries->isEmpty()) {
        // Inventory shared definitions once per application, including
        // unassigned entries. Linked slots never contain a private copy.
        const auto groups = state.value("macroLibraries");
        if (!groups.isUndefined() && !groups.isObject())
            return {{"error", "Cannot check macro libraries. Repair profiles.json first."}};
        const auto libraries = groups.toObject();
        for (auto it = libraries.begin(); it != libraries.end(); ++it) {
            const auto library = crosspoint::macroLibrary(state, it.key());
            if (library.isEmpty() || it.value() != library)
                return {{"error", "Cannot identify the macro library for " + it.key() + "."}};
            const auto data = macroEntries(library);
            if (!data)
                return {{"error", "Cannot check the macro library for " + it.key() + "."}};
            for (const auto &entry : *data) {
                const auto definition = entry.toObject();
                record(definition, definition.value("name").toString(), it.key(), "shared");
            }
        }
        if (storage && !collections.contains("macro"))
            return {{"error", "Cannot check templates. Repair macros.json first."}};
        const auto templates = cached() ? std::optional{collections.value("macro")} :
                                       crosspoint::readPresets(directory, crosspoint::Preset::Macro);
        if (!templates)
            return {{"error", "Cannot check templates. Repair macros.json first."}};
        for (auto it = templates->begin(); it != templates->end(); ++it)
            record(it.value().toObject(), it.key(), "Templates", "template");
    }
    result.insert("macroUses", macroUses);
    return result;
}

// Probe the filesystem before a draft can enter the shared save queue.
// The editor may keep typing or close the picker while a mount responds.
int Desk::checkShortcut(const QVariantMap &definition)
{
    if (!storage) return 0;
    const auto ticket = ++shortcutTicket;
    const auto entry = QJsonObject::fromVariantMap(definition);
    const auto done = [this, ticket](const QString &error) { emit shortcutChecked(ticket, error); };
    namespace jobs = reliquary::jobs;
    if (!jobs::request(this, "crosspoint.shortcutTarget", jobs::Lane::Io, jobs::Priority::Visible,
                       [entry](std::stop_token) { return crosspoint::shortcuts::validate(entry, true); },
                       done, {.onFailure=[done] { done("Could not check the target. Try again."); }}))
        return -1;
    return ticket;
}

QVariantMap Desk::updateShortcut(const QVariantMap &expected, const QString &id, const QVariantMap &definition)
{
    const auto current = shortcuts();
    if (current.contains("error"))
        return current;
    if (QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(expected))
        return {{"error", "Shortcuts or assignments changed. Reopen the library to review them."}};
    const auto before = QJsonObject::fromVariantMap(current.value("entries").toMap());
    if (!id.isEmpty() && !before.contains(id))
        return {{"error", "That shortcut is no longer available."}};
    if (id.isEmpty() && definition.isEmpty())
        return {{"error", "Choose a shortcut to delete."}};
    const auto key = id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id;
    const auto link = "launch:" + key;
    auto after = before;
    if (definition.isEmpty()) {
        after.remove(id);
    } else {
        const auto entry = QJsonObject::fromVariantMap(definition);
        const auto issue = crosspoint::shortcuts::validate(entry, !cached());
        if (!issue.isEmpty())
            return {{"error", issue}};
        const auto name = entry.value("name").toString().toCaseFolded();
        for (auto it = before.begin(); it != before.end(); ++it)
            if (it.key() != key && it.value().toObject().value("name").toString().toCaseFolded() == name)
                return {{"error", "Another shortcut already uses this name."}};
        after.insert(key, entry);
    }
    // Only direct bindings reset on deletion. Retain the rest of each
    // macro for repair. The tray resolves IDs before any output on press.
    const auto sites = current.value("uses").toMap().value(id).toList();
    const auto error = commitLibraryEdit(sites, definition.isEmpty() ? QVariant(link) : QVariant{},
                                         false, [&]() -> QString {
        if (cached())
            sampleShortcuts = after;
        else if (!crosspoint::shortcuts::save(directory, before, after))
            return "Cannot save shortcuts.json. Reopen the library and try again.";
        return {};
    });
    if (!error.isEmpty())
        return {{"error", error}};
    return {{"id", key}, {"ref", link}};
}
