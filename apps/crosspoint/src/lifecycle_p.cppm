module;
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QScopeGuard>
#include <QStringList>
#include <QUuid>
#include <functional>
#include <optional>
#include <stdexcept>

module crosspoint.inspection:lifecycle_p;
import :revision_p;
import crosspoint.assignments;
import crosspoint.lightsync;
import crosspoint.profiles;

namespace crosspoint::inspection
{
namespace profileOps
{
[[noreturn]] void staleProfile()
{
    throw std::runtime_error("The profiles or macro libraries changed. Review the current settings and preview again.");
}

// Library identities have application scope. An unused definition in the
// target can still change the name assigned to an incoming macro.
struct Snapshot {
    QJsonObject index, profiles, libraries;

    QString revision(const QJsonObject &request, const QJsonObject &creation = {}) const
    {
        return revisionOf({{"profileOperation", request}, {"index", routingState(index)},
                           {"profiles", profiles}, {"libraries", libraries}, {"creation", creation}});
    }

    bool operator==(const Snapshot &) const = default;
};

Snapshot snapshot(const QString &dir, const QJsonObject &index)
{
    Snapshot result{index, profileSnapshot(dir, index)};
    for (const auto &id : index.value("macroLibraries").toObject()) {
        const auto entries = readMacroLibrary(dir, id.toString());
        if (!entries)
            throw std::runtime_error("Repair the saved macro library before changing profiles.");
        result.libraries.insert(id.toString(), revisionOf(*entries));
    }
    return result;
}

bool needsReview(const QJsonValue &value)
{
    if (value.isString()) {
        const auto code = value.toString();
        return code == "script" || !actions::shortcutId(code).isEmpty();
    }
    if (!value.isObject()) return false;
    const auto macro = actions::macro(value.toObject());
    if (!macro || actions::usesText(*macro))
        return true;
    for (const auto *lane : {&macro->press, &macro->hold, &macro->release})
        for (const auto &step : *lane)
            if (!step.shortcut.isEmpty()) return true;
    return false;
}

// Inspect the stored assignments, including those dormant behind a lock.
// Never send their contents or the linked definitions to the client.
void checkCopy(const QJsonObject &edits, const QJsonObject &library)
{
    if (!lightsync::valid(edits))
        throw std::runtime_error("Repair the lighting group before duplicating this profile.");
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        const auto slash = it.key().indexOf('/');
        const auto field = it.key().section('/', 1);
        QJsonValue value = it.value();
        const auto link = value.toObject();
        if (macroReference(link))
            value = library.value(link.value("id").toString());
        if (slash <= 0 || slash > 128 || it.key().contains(QChar::Null) || field.contains('/') ||
            !validProfileValue(field, value))
            throw std::runtime_error("A saved setting cannot be copied. Review this profile in the editor.");
        const auto panel = panelFor(field);
        if ((panel == "assignments" || panel == "buttons") && needsReview(value))
            throw std::runtime_error("Copy this profile in the editor to review its protected actions.");
    }
}

QJsonObject describe(const Snapshot &state, const QString &name)
{
    if (!state.profiles.contains(name)) return {};
    const auto &index = state.index;
    const auto owner = gameOwner(index, name);
    const auto selected = selectedProfile(index, owner);
    const auto editing = index.value("last").toString();
    const auto ids = applicationIds(index, owner);
    const auto pin = index.value("pin").toString();
    const bool paused = index.value("paused").toArray().contains(owner);
    const bool follows = index.value("follow").toBool() && !paused && !ids.isEmpty();
    const auto locks = index.value("locks").toObject();
    int shared = 0, hidden = 0;
    for (const auto &lock : locks)
        if (lock == name) ++shared;
    const auto edits = state.profiles.value(name).toObject();
    QJsonObject counts;
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        const auto panel = panelFor(it.key().section('/', 1));
        const auto key = panel.isEmpty() ? QStringLiteral("other") : panel;
        counts.insert(key, counts.value(key).toInt() + 1);
        if (editOwner(index, name, it.key()) != name) ++hidden;
    }
    return {{"name", name}, {"owner", owner}, {"selected", selected},
            {"ids", QJsonArray::fromStringList(ids)}, {"paused", paused}, {"disabled", disabledProfile(index, name)},
            {"pin", pin}, {"onFocus", !pin.isEmpty() ? pin : follows ? selected : QStringLiteral("Desktop")},
            {"editing", state.profiles.contains(editing) ? editing : QStringLiteral("Desktop")}, {"overrides", edits.size()},
            {"panels", counts}, {"sharedPanels", shared}, {"hiddenOverrides", hidden},
            {"scriptAccess", !index.value("scriptAccess").toObject().value(name).toObject().isEmpty()},
            {"hasBackupIdentity", index.value("backupIds").toObject().contains(name)}};
}

void checkPlan(int code)
{
    switch (code) {
    case 0: return;
    case -2: throw std::runtime_error("Enter a Steam ID or a valid application ID.");
    case -3: throw std::runtime_error("An application ID belongs to another game. Check list_profiles.");
    case -5: throw std::runtime_error("An application ID appears more than once.");
    case -6: throw std::runtime_error("Use separate profiles for games with built-in lighting.");
    case -7: throw std::runtime_error("Crosspoint windows cannot activate a profile. Use the game's window ID.");
    default: throw std::runtime_error("Use a unique profile name and an existing game for a variant or rename.");
    }
}

} // namespace profileOps
namespace
{
using namespace profileOps;

void removeMapping(QJsonObject &index, const QString &key, const QString &name)
{
    auto values = index.value(key).toObject();
    if (!values.contains(name)) return;
    values.remove(name);
    if (values.isEmpty() && key != "games") index.remove(key);
    else index.insert(key, values);
}

// The receipt belongs to the new file, outside the editable settings. It
// contains no profile contents. Only an unchanged creation can be undone.
// The client cannot submit a replacement profile, macro list or permissions.
QJsonObject receiptFor(const MacroCopy &copy)
{
    QJsonObject receipt{{"ticket", QUuid::createUuid().toString(QUuid::WithoutBraces)}};
    if (!copy.library.isEmpty()) {
        QJsonArray added;
        for (const auto &id : copy.after.keys())
            if (!copy.before.contains(id)) added.append(id);
        receipt.insert("added", added);
        receipt.insert("fresh", copy.fresh);
    }
    return receipt;
}

MacroCopy reverseCreation(const QString &dir, Snapshot &next, const QString &name, const QJsonObject &receipt)
{
    auto &index = next.index;
    if (!macroId(receipt.value("ticket").toString()) || !index.value("games").toObject().contains(name))
        throw std::runtime_error("Only an unchanged profile created by this tool can be undone.");
    const auto owner = gameOwner(index, name);
    MacroCopy copy;
    if (receipt.contains("added")) {
        copy.library = macroLibrary(index, name);
        copy.fresh = receipt.value("fresh").toBool();
        const auto current = readMacroLibrary(dir, copy.library);
        if (!current || next.libraries.value(copy.library) != revisionOf(*current)) staleProfile();
        copy.after = copy.before = *current;
        for (const auto &id : receipt.value("added").toArray())
            if (copy.before.take(id.toString()).isUndefined()) staleProfile();
        if (copy.fresh) {
            if (!copy.before.isEmpty()) staleProfile();
            next.libraries.remove(copy.library);
            removeMapping(index, "macroLibraries", owner);
        } else {
            next.libraries.insert(copy.library, revisionOf(copy.before));
        }
    }
    for (const auto key : {"games", "variantOf", "alternateIds"})
        removeMapping(index, key, name);
    next.profiles.remove(name);
    return copy;
}

// The editor lease covers the entire publication. Install definitions before
// their first reference, then publish the index. Only remove the old file
// after success. On failure, roll back just the versions we wrote.
void publish(const QString &dir, const Snapshot &before, const Snapshot &next, const MacroCopy &copy,
             const QString &destination, const QString &retire, const QJsonObject &oldDocument,
             const QJsonObject &creation, bool undo)
{
    const auto retireMacros = [&] {
        return copy.library.isEmpty() || (copy.fresh ? discardMacroLibrary(dir, copy.library, copy.after)
                                                     : saveMacroLibrary(dir, copy.library, copy.after, copy.before));
    };
    // In both directions a published reference must have a definition.
    // Add definitions before their first reference. On undo leave them in
    // place until the new index has removed the last reference.
    if (!undo && !copy.library.isEmpty() && !saveMacroLibrary(dir, copy.library, copy.before, copy.after))
        throw std::runtime_error("Could not stage the copied macros. Check the library and retry.");
    std::function<void()> removeDestination;
    auto rollback = qScopeGuard([&] {
        if (removeDestination) removeDestination();
        if (!undo) retireMacros();
    });
    if (!destination.isEmpty()) {
        removeDestination = stageOverrides(dir, before.index, destination, std::nullopt,
                                            next.profiles.value(destination).toObject(), creation);
        if (!removeDestination)
            throw std::runtime_error("Could not create the destination file. Check the profile directory and retry.");
    }
    if (readIndex(dir) != before.index || (!retire.isEmpty() && overrideDocument(dir, retire) != oldDocument))
        staleProfile();
    if (!saveIndex(dir, next.index))
        throw std::runtime_error("Could not save the profile index. Check storage and retry.");
    if (undo && !retireMacros()) {
        if (readIndex(dir) != next.index || !saveIndex(dir, before.index))
            throw std::runtime_error("Profile removed but macro cleanup failed. Review the library before retrying.");
        throw std::runtime_error("Could not retire the copied macros. Check the library and retry.");
    }
    if (!retire.isEmpty() && !oldDocument.isEmpty() && !discardOverrides(dir, retire, oldDocument)) {
        const bool restored = !undo || copy.library.isEmpty() ||
            saveMacroLibrary(dir, copy.library, copy.before, copy.after);
        if (!restored || readIndex(dir) != next.index || !saveIndex(dir, before.index)) {
            rollback.dismiss();
            throw std::runtime_error("Index saved but cleanup failed. Review the old profile file before retrying.");
        }
        throw std::runtime_error("The previous file could not be retired. Review the profile directory and retry.");
    }
    rollback.dismiss();
}
}

QJsonObject editProfile(const QString &dir, const QJsonObject &index, QJsonObject request, bool apply,
                        const std::optional<QJsonObject> &restored = std::nullopt)
{
    using namespace profileOps;
    if ((!index.isEmpty() && index.value("version") != 2) || index.contains("profiles") || !validRouting(index))
        throw std::runtime_error("Review the profile index in the editor before managing games.");
    for (const auto key : {"scriptLinks", "backupIds"})
        if (index.contains(key) && !index.value(key).isObject())
            throw std::runtime_error("Repair the saved profile metadata before editing.");

    const auto supplied = request.take("revision");
    const auto op = request.value("op").toString(), name = request.value("name").toString();
    const bool rename = op == "rename", duplicate = op == "duplicate", undo = op == "undo";
    const auto source = request.value("profile").toString(), group = request.value("group").toString();
    if ((rename || duplicate) != request.contains("profile") ||
        ((rename || undo) && (request.contains("ids") || request.contains("group"))) ||
        (request.contains("ids") && request.contains("group")) || (undo && !apply) ||
        (duplicate && source == "Defaults"))
        throw std::runtime_error("Provide a source only for duplicate or rename. Use either ids or group when creating a profile.");

    const auto before = snapshot(dir, index);
    if ((duplicate || rename) && !before.profiles.contains(source))
        throw std::runtime_error("Choose an existing source from list_profiles.");
    const auto retire = undo ? name : rename ? source : QString{};
    QJsonObject oldDocument, creation;
    if (!retire.isEmpty()) {
        const auto doc = overrideDocument(dir, retire);
        if (!doc) throw std::runtime_error("The original profile file is unreadable.");
        oldDocument = *doc;
        creation = oldDocument.value("creation").toObject();
    }
    const auto revision = before.revision(request, creation);
    if (apply && supplied != revision) staleProfile();
    auto next = before;
    if (next.index.isEmpty()) next.index = {{"version", 2}, {"games", QJsonObject{}}};
    MacroCopy macros;
    const bool changed = !rename || source != name;
    if (undo) {
        macros = reverseCreation(dir, next, name, creation);
    } else {
        QStringList ids;
        if (rename)
            ids = applicationIds(index, source);
        else
            for (const auto &id : request.value("ids").toArray())
                ids.append(id.toString());
        checkPlan(planGame(next.index, name, ids, rename ? source : QString{}, -1, group));
        if (!rename && group.isEmpty() && protectedMatch(index, applicationIds(next.index, name).value(0)))
            throw std::runtime_error("Review this application's existing game connection in the editor first.");
        if (changed && overrideDocument(dir, name) != QJsonObject{})
            throw std::runtime_error("The destination profile file already exists or cannot be checked. Choose a different name.");
        auto edits = restored.value_or(before.profiles.value(source).toObject());
        if (restored) checkCopy(edits, {});
        if (duplicate) {
            const auto owner = gameOwner(next.index, name);
            QMap<QString, QJsonObject> books;
            const auto read = [&](const QString &id) -> std::optional<QJsonObject> {
                const auto book = readMacroLibrary(dir, id);
                if (!book || before.libraries.value(id) != revisionOf(*book)) staleProfile();
                books.insert(id, *book);
                return book;
            };
            auto plan = planMacroCopy(next.index, source, owner, edits, read);
            if (!plan)
                throw std::runtime_error("Repair the macro references in the source or destination before copying.");
            checkCopy(before.profiles.value(source).toObject(), books.value(macroLibrary(index, source)));
            macros = *plan;
            if (!macros.library.isEmpty()) {
                if (macros.fresh) {
                    auto libraries = next.index.value("macroLibraries").toObject();
                    libraries.insert(owner, macros.library);
                    next.index.insert("macroLibraries", libraries);
                }
                next.libraries.insert(macros.library, revisionOf(macros.after));
            }
        }
        if (rename) next.profiles.remove(source);
        else creation = receiptFor(macros);
        next.profiles.insert(name, edits);
    }
    if (!validRouting(next.index))
        throw std::runtime_error("The operation would leave invalid profile settings.");
    QJsonObject result{{"op", op}, {"name", name}, {"revision", revision}, {"saved", false},
                       {"changed", changed}, {"before", describe(before, undo ? name : source)},
                       {"after", describe(next, name)},
                       {undo ? "removedMacros" : "copiedMacros", macros.after.size() - macros.before.size()}};
    if (snapshot(dir, index) != before || readIndex(dir) != index) staleProfile();
    if (!apply || !changed) return result;
    if (!undo) {
        QJsonObject inverse = rename ? QJsonObject{{"op", "rename"}, {"profile", name}, {"name", source}}
                                     : QJsonObject{{"op", "undo"}, {"name", name}};
        inverse.insert("revision", next.revision(inverse, creation));
        result.insert("undo", inverse);
    }
    // A renamed profile with no override file should remain fileless.
    const auto destination = undo || (rename && oldDocument.isEmpty()) ? QString{} : name;
    publish(dir, before, next, macros, destination, retire, oldDocument, creation, undo);
    result.insert("saved", true);
    return result;
}
} // namespace crosspoint::inspection
