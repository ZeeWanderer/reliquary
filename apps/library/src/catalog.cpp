module;

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>
#include <QVariant>

module library.catalog;
import :storage_p;
import library.coverimage;
import library.epub;

using namespace storage;

[[noreturn]] static void failSql(const QSqlError &error)
{
    // QSQLITE reports extended SQLite result codes. Only SQLITE_BUSY
    // indicates contention with another connection. Keep SQLITE_LOCKED
    // and other failures visible so a local query bug cannot be hidden.
    constexpr int sqliteBusy = 5;
    if ((error.nativeErrorCode().toInt() & 0xff) == sqliteBusy)
        throw Catalog::Busy{};
    fail(error.text());
}

Catalog::Connection::Connection(const QString &path, bool initialize, bool readOnly)
{
    if (!initialize && !QFileInfo(path).isFile())
        fail("No catalog.sqlite found. Select a managed .library folder.");
    db = QSqlDatabase::addDatabase("QSQLITE", uuid());
    // SQLite mode=rw prevents a vanished library from being silently recreated.
    auto uri = QUrl::fromLocalFile(path);
    uri.setQuery(initialize ? "mode=rwc" : readOnly ? "mode=ro" : "mode=rw");
    db.setDatabaseName(uri.toString(QUrl::FullyEncoded));
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=3000")
                         + (readOnly ? ";QSQLITE_OPEN_READONLY" : ""));
    if (!db.open()) {
        const auto name = db.connectionName();
        const auto error = db.lastError();
        db = {};
        QSqlDatabase::removeDatabase(name);
        failSql(error);
    }
}

Catalog::Connection::~Connection()
{
    const auto name = db.connectionName();
    db.close();
    db = {};
    QSqlDatabase::removeDatabase(name);
}

QSqlQuery Catalog::query(const QString &sql, const QVariantList &args) const
{
    QSqlQuery q(connection.db);
    if (!q.prepare(sql))
        failSql(q.lastError());
    for (const auto &arg : args)
        q.addBindValue(arg);
    if (!q.exec())
        failSql(q.lastError());
    return q;
}

QString Catalog::create(const QString &path)
{
    const QFileInfo info(path);
    if (path.isEmpty() || info.exists() || info.isSymLink() || !info.dir().exists())
        fail("Choose a new library name in an existing directory.");
    QTemporaryDir stage(info.dir().absoluteFilePath(".library-create-XXXXXX"));
    if (!stage.isValid())
        fail(stage.errorString());
    QString id;
    {
        Catalog fresh(stage.path(), true);
        fresh.refreshInstructions();
        id = fresh.id();
    }
    if (!info.dir().rename(stage.path(), info.absoluteFilePath()))
        fail("Could not publish the new library.");
    stage.setAutoRemove(false);
    return id;
}

Catalog::Catalog(const QString &path, Access access, const QString &expectedId)
    : Catalog(path, false, access, expectedId) {}

Catalog::Catalog(const QString &path, bool initialize, Access access, const QString &expectedId)
    : root(QFileInfo(path).canonicalFilePath()),
      connection(databasePath(path), initialize, access == Access::ReadOnly), mode(access)
{
    databaseIdentity = fileIdentity(root.filePath("catalog.sqlite"));
    query("PRAGMA foreign_keys=ON");
    if (initialize) {
        makeDirectory(root, "books");
        makeDirectory(root, "attachments/covers");
        makeDirectory(root, "attachments/files");
        QFile schema(":/catalog.sql");
        if (!schema.open(QIODevice::ReadOnly))
            fail(schema.errorString());
        query("BEGIN IMMEDIATE");
        for (const auto &statement : QString::fromUtf8(schema.readAll()).split(';')) {
            if (!statement.trimmed().isEmpty())
                query(statement);
        }
        query("INSERT INTO library VALUES (1, ?)", {uuid()});
        query("COMMIT");
    }
    const auto format = inspectFormat();
    libraryId = format.id;
    if (!expectedId.isEmpty() && libraryId != expectedId)
        fail("The library at this location changed. Reopen it first.");
    if (format.version < currentFormat) {
        if (access != Access::Desktop)
            fail("Open the library in the desktop application to upgrade its catalog first.");
        upgradeCatalog();
    }
    const QFileInfo pending(root.filePath(pendingName));
    if (access == Access::Desktop && (pending.exists() || pending.isSymLink())) {
        QLockFile lock(root.filePath(".publish.lock"));
        if (!lock.tryLock(3000))
            fail("The library is busy.");
        checkIdentity();
        recoverPublication();
    }
}

Catalog::Format Catalog::inspectFormat() const
{
    if (root.canonicalPath() != root.absolutePath()
        || fileIdentity(root.filePath("catalog.sqlite")) != databaseIdentity)
        fail("The library folder changed. Reopen it first.");
    auto scalar = [this](const QString &sql) {
        auto result = query(sql);
        if (!result.next())
            fail("Missing catalog metadata.");
        return result.value(0);
    };
    const auto version = scalar("PRAGMA user_version").toInt();
    if (scalar("PRAGMA application_id").toInt() != 0x4c494252 || version < 1 || version > currentFormat)
        fail("Unrecognized or unsupported library format.");
    if (!scalar("PRAGMA foreign_keys").toBool())
        fail("SQLite foreign keys are unavailable.");
    const auto id = scalar("SELECT id FROM library WHERE singleton=1").toString();
    if (QUuid(id).isNull())
        fail("Invalid library identity.");
    return {version, id};
}

// Only additive catalog changes are automatic. A change to
// managed files needs a separate, recoverable publication protocol.
void Catalog::upgradeCatalog()
{
    QLockFile lock(root.filePath(".publish.lock"));
    if (!lock.tryLock(3000))
        fail("The library is busy.");
    query("BEGIN IMMEDIATE");
    try {
        // A competing opener may have finished while we waited for either lock.
        const auto source = inspectFormat();
        if (source.id != libraryId)
            fail("The library changed before the upgrade. Reopen it first.");
        for (int version = source.version+1; version <= currentFormat; ++version) {
            QFile upgrade(QString(":/catalog-v%1.sql").arg(version));
            if (!upgrade.open(QIODevice::ReadOnly))
                fail(upgrade.errorString());
            for (const auto &statement : QString::fromUtf8(upgrade.readAll()).split(';'))
                if (!statement.trimmed().isEmpty())
                    query(statement);
            if (inspectFormat().version != version) fail("Incomplete catalog upgrade.");
        }
        if (source.version < currentFormat) {
            auto integrity = query("PRAGMA integrity_check");
            if (!integrity.next() || integrity.value(0).toString() != "ok"
                || query("PRAGMA foreign_key_check").next())
                fail("The catalog failed validation. The upgrade was rolled back.");
        }
        checkIdentity();
        query("COMMIT");
    } catch (...) {
        connection.db.rollback();
        throw;
    }
}

void Catalog::checkIdentity() const
{
    const auto format = inspectFormat();
    if (format.id != libraryId || format.version != currentFormat)
        fail("The library identity or format changed. Reopen it first.");
}

// The caller holds .publish.lock. Only one publication can be between
// rename and COMMIT. Never infer ownership by scanning books or .import-*.
void Catalog::recoverPublication()
{
    QFile pending(root.filePath(pendingName));
    const QFileInfo marker(pending);
    if (!marker.exists() && !marker.isSymLink())
        return;
    if (!marker.isFile() || marker.isSymLink() || marker.size() > 4096
        || !pending.open(QIODevice::ReadOnly))
        fail("Cannot read the interrupted import record.");
    const auto data = QJsonDocument::fromJson(pending.readAll()).object();
    pending.close();
    if (data["version"].toInt() == 2) {
        recoverCover(data);
        if (!pending.remove()) fail("Cannot clear the cover publication record.");
        syncDirectory(root.absolutePath());
        return;
    }
    const auto id = data["file"].toString();
    const auto format = data["format"].toString();
    const auto stage = data["stage"].toString();
    static const QRegularExpression stageName(QStringLiteral(R"(\A\.import-[a-zA-Z0-9]{6}\z)"));
    if (data["version"].toInt() != 1 || data["library"].toString() != libraryId
        || QUuid(id).isNull() || QUuid(id).toString(QUuid::WithoutBraces) != id
        || !formats.contains(format) || !stageName.match(stage).hasMatch() || data["identity"].toString().isEmpty()
        || data["sha256"].toString().size() != 64 || data["size"].toInteger() <= 0)
        fail("Unrecognized import record. The library files were left untouched.");

    const QString relative = "books/" + id.left(2) + "/" + id + "." + format;
    auto saved = query("SELECT id,path FROM book_file WHERE id=? OR path=?", {id,relative});
    if (saved.next()) {
        // A reader can already have updated a committed EPUB in place.
        if (saved.value(0).toString() != id || saved.value(1).toString() != relative)
            fail("The interrupted import conflicts with a catalog entry.");
    } else {
        const QFileInfo published(root.absoluteFilePath(relative));
        if (published.dir().canonicalPath() != published.absolutePath())
            fail("The interrupted import directory is unavailable or changed.");
        // The record can also survive a stop immediately before rename.
        // Only consider its own stage if the final path is absent.
        const auto target = published.exists() || published.isSymLink()
            ? published : QFileInfo(root.absoluteFilePath(stage));
        if (target.exists() || target.isSymLink()) {
            const auto path = target.absoluteFilePath();
            QFile copy(path);
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (!target.isFile() || target.canonicalFilePath() != path || target.size() != data["size"].toInteger()
                || fileIdentity(path) != data["identity"].toString()
                || !copy.open(QIODevice::ReadOnly) || !hash.addData(&copy)
                || hash.result().toHex() != data["sha256"].toString().toLatin1())
                fail("The interrupted copy changed. It was left untouched.");
            copy.close();
            checkIdentity();
            if (fileIdentity(path) != data["identity"].toString() || !copy.remove())
                fail("Cannot roll back the interrupted copy.");
            syncDirectory(target.absolutePath());
        }
    }
    checkIdentity();
    if (!pending.remove())
        fail("Cannot clear the interrupted import record.");
    syncDirectory(root.absolutePath());
}

QString Catalog::checkedFile(const QString &id, const QString &relative) const
{
    const QString path = root.absoluteFilePath(relative);
    const QFileInfo info(path);
    if (!isBookPath(id,relative) || !info.isFile() || info.canonicalFilePath() != path)
        return {};
    return path;
}

QString Catalog::filePath(const QString &fileId) const
{
    auto q = query("SELECT path FROM book_file WHERE id=?", {fileId});
    return q.next() ? checkedFile(fileId, q.value(0).toString()) : QString{};
}
