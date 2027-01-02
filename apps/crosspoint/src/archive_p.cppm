module;
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QScopeGuard>
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>

module crosspoint.inspection:archive_p;
import :revision_p;
import :lifecycle_p;
import crosspoint.profiles;

namespace crosspoint::inspection
{
namespace
{
QString archiveVersion(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool knownProfile(const QJsonObject &index, const QString &name)
{
    return name == "Defaults" || name == "Desktop" || index.value("games").toObject().contains(name);
}

QString backupOwner(const QJsonObject &index, const QString &identity)
{
    if (!macroId(identity)) return {};
    const auto ids = index.value("backupIds").toObject();
    QString owner;
    for (auto it = ids.begin(); it != ids.end(); ++it) {
        if (it.value() != identity) continue;
        if (!owner.isEmpty() || !knownProfile(index, it.key())) return {};
        owner = it.key();
    }
    return owner;
}

QJsonObject summary(const QJsonObject &index, const QString &id, const QString &version, const QJsonObject &data)
{
    // No assignments, key sequences, sample IDs or access grants in responses.
    return {{"id", id}, {"version", version}, {"valid", !data.isEmpty()},
            {"profile", data.value("name").toString()}, {"owner", backupOwner(index, data.value("identity").toString())},
            {"description", data.value("description").toString()}, {"created", data.value("created").toString()},
            {"count", data.value("edits").toObject().size()}};
}

void checkArguments(const QJsonObject &args, bool apply)
{
    const auto op = args.value("op").toString();
    const bool create = op == "create", undo = op == "undo", copy = op == "copy";
    if ((undo && !apply) || (!undo && args.contains("links")) ||
        (args.contains("backup") != !create) || (args.contains("version") != !create) ||
        (args.contains("profile") != (create || undo || op == "restore")) ||
        (!create && args.contains("description")) || (args.contains("name") != copy) ||
        (!copy && args.contains("group")))
        throw std::runtime_error("Use profile for create or restore, name and optional group for copy. "
                                 "Include backup and version for every operation except create.");
}

QString uuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// Re-establish sharing only on undo. The archive itself always remains
// self-contained, even if its original library is later removed.
void relink(QJsonObject &edits, const QString &library, const QJsonObject &book, const QJsonArray &links)
{
    for (const auto &link : links) {
        const auto id = link.toObject().value("id").toString();
        const auto field = link.toObject().value("field").toString();
        if (!macroId(id) || !book.contains(id) || book.value(id) != edits.value(field))
            throw std::runtime_error("The original macro links no longer match the recovery copy.");
        edits.insert(field, QJsonObject{{"type", "macroLink"}, {"library", library}, {"id", id}});
    }
}

QJsonObject changedDevices(const QJsonObject &before, const QJsonObject &after)
{
    QJsonObject devices;
    QSet<QString> seen;
    for (const auto &key : before.keys() + after.keys()) {
        if (seen.contains(key) || before.value(key) == after.value(key)) continue;
        seen.insert(key);
        const auto id = key.section('/', 0, 0);
        devices.insert(id, devices.value(id).toInt() + 1);
    }
    return devices;
}
}

QJsonObject listBackups(const QString &dir, const QJsonObject &index, const QJsonObject &args)
{
    const auto profile = args.value("profile").toString();
    if (!profile.isEmpty() && !knownProfile(index, profile))
        throw std::runtime_error("Choose a current owner from list_profiles or omit profile to list all backups.");
    QList<QJsonObject> rows;
    for (const auto &id : backupIds(dir)) {
        const auto bytes = readBackup(dir, id);
        if (bytes.isNull()) continue;
        const auto row = summary(index, id, archiveVersion(bytes), parseBackup(bytes));
        if (profile.isEmpty() || row.value("owner") == profile)
            rows.append(row);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a.value("created").toString() > b.value("created").toString();
    });
    const int offset = args.value("offset").toInt(), limit = args.value("limit").toInt(50);
    QJsonArray page;
    for (int i = offset; i < rows.size() && i < offset + limit; ++i)
        page.append(rows.at(i));
    return {{"total", rows.size()}, {"offset", offset}, {"backups", page}};
}

QJsonObject editBackup(const QString &dir, const QJsonObject &index, QJsonObject request, bool apply)
{
    using namespace profileOps;
    checkArguments(request, apply);
    const auto op = request.value("op").toString(), name = request.value("profile").toString();
    const auto id = request.value("backup").toString(), version = request.value("version").toString();
    const auto supplied = request.take("revision");
    const bool create = op == "create", undo = op == "undo";
    QJsonObject result{{"op", op}, {"saved", false}, {"changed", true}};
    QJsonObject data;
    QByteArray bytes;
    if (!create) {
        bytes = readBackup(dir, id);
        if (bytes.isNull() || archiveVersion(bytes) != version)
            throw std::runtime_error("The saved backup changed or is unavailable. Check list_backups.");
        data = parseBackup(bytes);
        const auto row = summary(index, id, version, data);
        result.insert("archive", row);
        if (op == "delete") {
            // A damaged backup can be retired by exact revision without
            // decoding its contents or touching the profile it came from.
            const auto revision = revisionOf({{"deleteBackup", request}, {"archive", row}});
            result.insert("revision", revision);
            if (apply) {
                if (supplied != revision || readIndex(dir) != index || !discardBackup(dir, id, bytes))
                    throw std::runtime_error("Could not remove the reviewed backup. Check list_backups and retry.");
                result.insert("saved", true);
            }
            return result;
        }
        if (data.isEmpty()) throw std::runtime_error("This backup is damaged. Choose a readable backup.");
        if (op == "copy") {
            if (apply) request.insert("revision", supplied);
            auto copy = editProfile(dir, index, request, apply, data.value("edits").toObject());
            copy.insert("archive", row);
            if (copy.contains("undo")) copy.insert("undoTool", "apply_profile");
            return copy;
        }
        if (row.value("owner") != name)
            throw std::runtime_error("Only the original profile can be restored in place. Use copy for a new profile.");
    }

    if (!knownProfile(index, name) || (!index.isEmpty() && index.value("version") != 2) ||
        index.contains("profiles") || !validRouting(index) ||
        (index.contains("backupIds") && !index.value("backupIds").isObject()))
        throw std::runtime_error("Review the profile and index in the editor before managing backups.");
    const auto before = snapshot(dir, index);
    const auto revision = before.revision(request);
    if (apply && revision != supplied) staleProfile();
    result.insert("revision", revision);
    result.insert("before", describe(before, name));
    const auto current = before.profiles.value(name).toObject();
    const auto library = macroLibrary(index, name);
    const auto frozen = freezeBackup(index, name, current, [&](const QString &key) {
        const auto entries = readMacroLibrary(dir, key);
        if (!entries || before.libraries.value(key) != revisionOf(*entries)) staleProfile();
        return entries;
    });
    if (!frozen)
        throw std::runtime_error("Repair the profile and linked macros before creating a recovery copy.");

    auto next = before;
    auto identities = index.value("backupIds").toObject();
    auto identity = identities.value(name).toString();
    if (!identities.contains(name)) {
        identity = uuid();
        identities.insert(name, identity);
        if (index.isEmpty()) next.index = {{"version", 2}, {"games", QJsonObject{}}};
        next.index.insert("backupIds", identities);
    } else if (backupOwner(index, identity) != name) {
        throw std::runtime_error("Repair the profile's backup identity before saving.");
    }

    if (!create) {
        auto edits = data.value("edits").toObject();
        checkCopy(*frozen, {});
        checkCopy(edits, {});
        if (undo) {
            const auto links = request.value("links").toArray();
            if (!links.isEmpty()) {
                const auto entries = readMacroLibrary(dir, library);
                if (!entries || before.libraries.value(library) != revisionOf(*entries)) staleProfile();
                relink(edits, library, *entries, links);
            }
        }
        next.profiles.insert(name, edits);
        result.insert("changed", current != edits);
        result.insert("changedDevices", changedDevices(current, edits));
    }
    result.insert("after", describe(next, name));
    const auto description = create ? request.value("description").toString().trimmed()
                                    : QStringLiteral("Before restore");
    const auto backup = backupDocument(identity, name, description, *frozen);
    if (backup.isEmpty())
        throw std::runtime_error("Cannot save the current profile as a backup. Check its fields and size.");
    if (snapshot(dir, index) != before || readIndex(dir) != index || (!create && readBackup(dir, id) != bytes))
        staleProfile();
    if (!apply || !result.value("changed").toBool()) return result;

    // Recovery snapshots are ordinary editor-readable backups. A client
    // receives only an ID and, for exact undo, the original link identities.
    const auto saved = uuid(), digest = archiveVersion(backup);
    if (!undo) {
        QJsonObject inverse{{"op", create ? "delete" : "undo"}, {"backup", saved}, {"version", digest}};
        if (create) {
            const auto row = summary(next.index, saved, digest, parseBackup(backup));
            inverse.insert("revision", revisionOf({{"deleteBackup", inverse}, {"archive", row}}));
        } else {
            inverse.insert("profile", name);
            QJsonArray links;
            for (auto it = current.begin(); it != current.end(); ++it)
                if (macroReference(it.value().toObject()))
                    links.append(QJsonObject{{"field", it.key()}, {"id", it.value().toObject().value("id")}});
            if (!links.isEmpty()) inverse.insert("links", links);
            inverse.insert("revision", next.revision(inverse));
        }
        requireReplayable(inverse);
        result.insert("undoTool", "apply_backup");
        result.insert("undo", inverse);
        if (!saveBackup(dir, saved, backup))
            throw std::runtime_error("Cannot save the backup. Check the backup directory and retry.");
        result.insert("backup", saved);
        result.insert("version", digest);
    }
    auto rollback = qScopeGuard([&] { if (!undo) discardBackup(dir, saved, backup); });
    if (readIndex(dir) != index || snapshot(dir, index) != before || (!create && readBackup(dir, id) != bytes))
        staleProfile();
    if (create) {
        if (next.index != index && !saveIndex(dir, next.index))
            throw std::runtime_error("Could not save this profile's backup identity.");
    } else if (!publishOverrides(dir, index, before.profiles, next.profiles)) {
        throw std::runtime_error("Could not publish the restored profile. Close the editor and check the files.");
    }
    rollback.dismiss();
    result.insert("saved", true);
    return result;
}
} // namespace crosspoint::inspection
