#include "desk.h"
#include <QCryptographicHash>
#include <QJsonObject>
#include <QUuid>
#include <algorithm>
#include <utility>
#include <stop_token>
import reliquary.jobs;
import crosspoint.profiles;
import crosspoint.assignments;

namespace jobs = reliquary::jobs;

namespace
{
QString uuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString revisionOf(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

template<class Read>
QVariantList summarize(const QStringList &ids, const QString &identity, const QJsonObject &current,
                       Read read, std::stop_token stop)
{
    QVariantList rows;
    for (const auto &id : ids) {
        if (stop.stop_requested()) break;
        const auto bytes = read(id);
        if (bytes.isNull())
            continue;
        const auto data = crosspoint::parseBackup(bytes);
        const bool own = !identity.isEmpty() && data["identity"] == identity;
        const auto edits = data["edits"].toObject();
        rows.append(QVariantMap{{"id", id}, {"revision", revisionOf(bytes)}, {"own", own},
            {"matches", own && edits == current},
            {"valid", !data.isEmpty()}, {"name", data["name"].toString()},
            {"description", data["description"].toString()}, {"created", data["created"].toString()},
            {"count", int(edits.size())}});
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        return a.toMap().value("created").toString() > b.toMap().value("created").toString();
    });
    return rows;
}
}

QByteArray Desk::backupBytes(const QString &id) const
{
    return cached() ? sampleBackups.value(id) : crosspoint::readBackup(directory, id);
}

QJsonObject Desk::checkedBackup(const QString &id, const QString &revision) const
{
    if (storage) {
        if (saving() || reviewedBackup.id != id || reviewedBackup.revision != revision) return {};
        return reviewedBackup.document;
    }
    const auto bytes = backupBytes(id);
    if (bytes.isEmpty() || revisionOf(bytes) != revision)
        return {};
    return crosspoint::parseBackup(bytes);
}

QString Desk::backUp(int profile, QString description)
{
    if ((storage && saving()) || invalid || profile < 0 || profile >= names.size() || description.size() > 100)
        return {};
    const auto name = names.at(profile);
    const auto fields = editsFor(name);
    if (unreadable.contains(name))
        return {};

    // Allocate an identity only when a profile is first backed up. A rename
    // keeps this identifier. A subsequent reuse of a deleted name does not.
    auto identities = state.value("backupIds").toObject();
    auto identity = identities.value(name).toString();
    const bool fresh = identity.isEmpty();
    if (fresh)
        identity = uuid();
    // A restore must still reproduce the steps after a definition has been
    // edited, moved or deleted. Freeze macro steps independently of shortcut IDs.
    const auto snapshot = frozenEdits(name, QJsonObject::fromVariantMap(fields));
    if (!snapshot)
        return {};
    const auto bytes = crosspoint::backupDocument(identity, name, description.trimmed(), *snapshot);
    if (bytes.isEmpty())
        return {};
    const auto id = uuid();
    if (!cached() && !crosspoint::saveBackup(directory, id, bytes))
        return {};
    if (fresh) {
        identities.insert(name, identity);
        auto next = state;
        next.insert("backupIds", identities);
        if (!save(next)) {
            if (!cached())
                crosspoint::discardBackup(directory, id, bytes);
            return {};
        }
    }
    if (storage)
        pendingBackup = BackupChange{BackupChange::Create, id, bytes};
    else if (sample)
        sampleBackups.insert(id, bytes);
    retainCopySource(name);
    stage();
    return id;
}

QVariantList Desk::backups(int profile, const QVariantMap &stored) const
{
    if (storage) return backupRows;
    const auto identity = state.value("backupIds").toObject().value(names.value(profile)).toString();
    return summarize(sample ? sampleBackups.keys() : crosspoint::backupIds(directory),
                     identity, QJsonObject::fromVariantMap(stored),
                     [this](const QString &id) { return backupBytes(id); }, {});
}

// Sample and immediate desks already have a synchronous source. In the
// live editor only metadata crosses the worker boundary for browsing.
int Desk::requestBackups(int profile, const QVariantMap &stored)
{
    if (!storage) return 0;
    backupRows.clear();
    const auto identity = state.value("backupIds").toObject().value(names.value(profile)).toString();
    const auto fail = [this] { emit backupListingFailed(); };
    return jobs::request(this, "crosspoint.backups", jobs::Lane::Io, jobs::Priority::Visible,
        [dir=directory, identity, stored](std::stop_token stop) {
            bool complete;
            const auto ids = crosspoint::backupIds(dir, &complete);
            auto rows = summarize(ids, identity, QJsonObject::fromVariantMap(stored),
                [&](const QString &id) { return crosspoint::readBackup(dir, id); }, stop);
            // A single unreadable file must not hide healthy copies.
            complete = complete && rows.size() == ids.size();
            return std::pair{std::move(rows), complete};
        }, [this](std::pair<QVariantList, bool> result) {
            backupRows = std::move(result.first);
            emit backupsReady();
            if (!result.second) emit backupListingFailed();
        }, {.resource="crosspoint.files", .onFailure=fail}) ? 1 : -1;
}

int Desk::reviewBackup(const QString &id, const QString &revision)
{
    if (!storage) return 0;
    reviewedBackup = {};
    jobs::cancel(this, "crosspoint.backupReview");
    if (id.isEmpty()) return 0;
    return jobs::request(this, "crosspoint.backupReview", jobs::Lane::Io, jobs::Priority::Visible,
        [dir=directory, id, revision](std::stop_token) {
            auto bytes = crosspoint::readBackup(dir, id);
            if (bytes.isNull() || revisionOf(bytes) != revision) return ReviewedBackup{};
            auto data = crosspoint::parseBackup(bytes);
            // Damaged documents still support a revision-checked delete.
            return ReviewedBackup{id, revision, std::move(bytes), std::move(data)};
        }, [this](ReviewedBackup result) {
            reviewedBackup = std::move(result);
            emit backupReviewed(!reviewedBackup.id.isEmpty());
        }, {.resource="crosspoint.files", .onFailure=[this] { emit backupReviewed(false); }}) ? 1 : -1;
}

void Desk::releaseBackups()
{
    if (!storage) return;
    jobs::cancel(this, "crosspoint.backups");
    jobs::cancel(this, "crosspoint.backupReview");
    backupRows.clear();
    reviewedBackup = {};
}

// Backups carry only shortcut IDs. Restoring a backup must never recreate a
// deleted executable or redirect a binding to a new shortcut of the same name.
std::optional<QJsonObject> Desk::recoverShortcuts(QJsonObject edits) const
{
    std::optional<QJsonObject> entries;
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        const auto id = crosspoint::actions::shortcutId(it.value().toString());
        if (id.isEmpty())
            continue;
        if (!entries)
            entries = shortcutEntries();
        if (!entries)
            return std::nullopt;
        if (!entries->contains(id))
            it.value() = crosspoint::actions::fallback(it.key().section('/', 1));
    }
    return edits;
}

QVariantMap Desk::restoreBackup(int profile, const QString &id, const QString &revision, const QVariantMap &expected)
{
    if (invalid || profile < 0 || profile >= names.size())
        return {};
    const auto data = checkedBackup(id, revision);
    const auto &name = names.at(profile);
    const auto identity = state.value("backupIds").toObject().value(name);
    if (data.isEmpty() || data["identity"] != identity ||
        QJsonObject::fromVariantMap(editsFor(name)) != QJsonObject::fromVariantMap(expected) || unreadable.contains(name))
        return {};
    const auto restored = recoverShortcuts(data["edits"].toObject());
    if (!restored)
        return {};
    if (restored == QJsonObject::fromVariantMap(expected))
        return {{"unchanged", true}};
    // Keep missing IDs inside macros for repair. Playback checks all targets
    // before the first output, including those in the release sequence.
    const auto result = writeEdit(profile, expected, restored->toVariantMap(), EditSource::Backup);
    if (storage && result.contains("owner"))
        pendingBackup = BackupChange{BackupChange::Check, id, reviewedBackup.bytes};
    return result;
}

int Desk::copyBackup(int target, const QString &id, const QString &revision, QString name)
{
    if (target < 0 || target >= names.size())
        return -1;
    const auto data = checkedBackup(id, revision);
    if (data.isEmpty())
        return -4;
    const auto fields = recoverShortcuts(data["edits"].toObject());
    if (!fields)
        return -4;
    const auto result = writeGame(std::move(name), {}, -1, -1, -1, target > desktop() ? target : -1, &*fields);
    if (storage && result >= 0)
        pendingBackup = BackupChange{BackupChange::Check, id, reviewedBackup.bytes};
    return result;
}

bool Desk::deleteBackup(const QString &id, const QString &revision)
{
    if (storage) {
        if (saving() || reviewedBackup.id != id || reviewedBackup.revision != revision ||
            reviewedBackup.bytes.isNull()) return false;
        pendingBackup = BackupChange{BackupChange::Remove, id, reviewedBackup.bytes};
        stage();
        return true;
    }
    const auto bytes = backupBytes(id);
    if (bytes.isNull() || revisionOf(bytes) != revision)
        return false;
    if (!cached())
        return crosspoint::discardBackup(directory, id, bytes);
    if (!sampleBackups.remove(id))
        return false;
    stage();
    return true;
}
