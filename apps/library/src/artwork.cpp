module;

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlQuery>
#include <QTemporaryFile>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <cstdio>
#include <unistd.h>
#endif

module library.catalog;
import :storage_p;
import library.coverimage;
import library.epub;

using namespace storage;

bool Catalog::hasCoverChoices() const
{
    return query("SELECT 1 FROM sqlite_master WHERE type='table' AND name='cover_choice'").next();
}

QJsonObject Catalog::coverDetails(const QString &work) const
{
    if (hasCoverChoices()) {
        auto choice = query("SELECT metadata FROM cover_choice WHERE work_id=?", {work});
        if (choice.next())
            return QJsonDocument::fromJson(choice.value(0).toByteArray()).object();
    }
    return {};
}

void Catalog::storeAttachment(const CoverImage &image)
{
    const auto path = image.path();
    const auto dir = makeDirectory(root, path.section('/',0,-2));
    const auto target = root.absoluteFilePath(path);
    const QFileInfo info(target);
    if (info.isSymLink())
        fail("Cannot replace a redirected cover.");
    if (info.exists()) {
        QFile existing(target);
        if (!info.isFile() || info.size() != image.bytes().size() || !existing.open(QIODevice::ReadOnly)
            || existing.read(CoverImage::maxBytes + 1) != image.bytes())
            fail("The existing cover is damaged. It was left untouched.");
    } else {
        QTemporaryFile stage(dir + "/.cover-XXXXXX");
        if (!stage.open() || stage.write(image.bytes()) != image.bytes().size() || !stage.flush())
            fail("Cannot stage the cover. Check available space.");
#ifdef Q_OS_UNIX
        if (::fsync(stage.handle()) != 0)
            fail("Cannot synchronize the cover.");
#endif
        stage.close();
        if (!stage.rename(target))
            fail("Could not publish the cover.");
        stage.setAutoRemove(false);
        syncDirectory(dir);
        syncDirectory(root.filePath("attachments/covers"));
    }
}

namespace {
QString fileDigest(const QString &path)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) fail("Cannot verify the book file.");
    return QString::fromLatin1(hash.result().toHex());
}

void exchange(const QString &path, const QString &stage)
{
    if (::renameat2(AT_FDCWD,QFile::encodeName(path),AT_FDCWD,QFile::encodeName(stage),RENAME_EXCHANGE))
        fail("This filesystem could not exchange the cover copy safely.");
    syncDirectory(QFileInfo(path).absolutePath());
    syncDirectory(QFileInfo(stage).absolutePath());
}
}

QJsonObject Catalog::planCover(const QString &work, const QString &preferred, CoverImage &image, CoverEdit &edit) const
{
    auto file = query("SELECT f.id,f.path FROM book_file f JOIN edition e ON e.id=f.edition_id "
                      "WHERE e.work_id=? ORDER BY (f.id=?) DESC,f.id LIMIT 1",{work,preferred});
    if (!file.next()) fail("This work has no files.");
    const auto id = file.value(0).toString();
    const auto relative = file.value(1).toString();
    QJsonObject plan{{"action","shelf_only"},{"reason","Non-EPUB format"}};
    if (relative.endsWith(".epub")) {
        const auto path = checkedFile(id,relative);
        if (path.isEmpty()) fail("The selected EPUB is unavailable.");
        const auto digest = fileDigest(path);
        edit.slot = planEpubCover(path,image.details()["format"].toString());
        const auto &slot = edit.slot;
        if (slot.reason.isEmpty()) {
            image = image.forSlot(slot.format);
            plan = {{"action",slot.add ? "add_epub_cover" : "replace_epub_cover"},
                    {"file_id",id},{"source_sha256",digest},{"member",slot.member},
                    {"update_manifest",!slot.updatedPackage.isEmpty()}};
        } else plan["reason"] = slot.reason;
    }
    plan["sha256"] = image.key();
    plan["bytes"] = image.bytes().size();
    plan["format"] = image.details()["format"];
    return plan;
}

void Catalog::writeCover(const QString &work, const CoverImage &image, const QJsonObject &plan,
                         const QString &request, CoverEdit &edit)
{
    checkIdentity();
    query("CREATE TABLE IF NOT EXISTS cover_choice (work_id TEXT PRIMARY KEY REFERENCES work,"
          "original_path TEXT,metadata TEXT NOT NULL CHECK(json_type(metadata)='object')) STRICT");
    auto old = query("SELECT w.cover_path,c.original_path FROM work w LEFT JOIN cover_choice c "
                     "ON w.id=c.work_id WHERE w.id=?",{work});
    if (old.next()) edit.retire << old.value(0).toString() << old.value(1).toString();
    old.finish();
    auto details = image.details();
    const auto id = plan["file_id"].toString();
    if (id.isEmpty()) {
        storeAttachment(image);
        details["storage"] = "shelf";
        details["reason"] = plan["reason"];
    } else {
        const auto path = filePath(id);
        auto &source = edit.original;
        source.setFileName(path);
        if (!source.open(QIODevice::ReadOnly) || ::flock(source.handle(),LOCK_EX | LOCK_NB))
            fail("Close the book in Reader before changing its EPUB cover.");
        const auto original = fileIdentity(path);
        QTemporaryFile stage(root.filePath(".cover-XXXXXX"));
        if (!stage.open()) fail("Cannot stage the new EPUB.");
        while (!source.atEnd()) {
            const auto bytes = source.read(1024*1024);
            if (bytes.isEmpty() || stage.write(bytes) != bytes.size()) fail("Cannot copy the EPUB.");
        }
        const auto copy = stage.fileName();
        stage.close();
        const auto before = plan["source_sha256"].toString();
        if (fileDigest(copy) != before) fail("EPUB changed. Preview the cover again.");
        writeEpubCover(copy,edit.slot,image.bytes());
        auto &replacement = edit.replacement;
        replacement.setFileName(copy);
        if (!replacement.open(QIODevice::ReadOnly) || ::flock(replacement.handle(),LOCK_EX | LOCK_NB)
            || ::fsync(replacement.handle())) fail("Cannot synchronize the staged EPUB.");
        const auto after = fileDigest(copy);
        details["file_id"] = id;
        details["storage"] = "epub";
        details["epub_sha256"] = after;
        // book_file.sha256 is the import fingerprint, also used by the
        // original import receipt. Keep it independent of later edits.
        query("UPDATE book_file SET size=? WHERE id=?",{replacement.size(),id});
        if (before != after) {
            checkIdentity();
            if (filePath(id) != path || fileIdentity(path) != original || fileDigest(path) != before)
                fail("The managed EPUB changed during the edit.");
            const auto record = QJsonDocument(QJsonObject{
                {"version",2},{"library",libraryId},{"file",id},{"request",request},
                {"stage",QFileInfo(copy).fileName()},{"original",original},{"replacement",fileIdentity(copy)},
                {"before",before},{"after",after}}).toJson(QJsonDocument::Compact);
            QSaveFile marker(root.filePath(pendingName));
            if (!marker.open(QIODevice::WriteOnly) || marker.write(record) != record.size() || !marker.commit())
                fail("Cannot record the pending cover change.");
            stage.setAutoRemove(false);
            syncDirectory(root.absolutePath());
            exchange(path,copy);
        }
    }
    query("INSERT INTO cover_choice VALUES (?,NULL,?) ON CONFLICT(work_id) DO UPDATE SET "
          "original_path=NULL,metadata=excluded.metadata",
          {work,QString::fromUtf8(QJsonDocument(details).toJson(QJsonDocument::Compact))});
    query("UPDATE work SET cover_path=? WHERE id=?", {id.isEmpty() ? image.path() : QString{},work});
}

// Under the publication lock, the request receipt decides which side of
// the exchange survived COMMIT. A crash during recovery is replayable too.
void Catalog::recoverCover(const QJsonObject &record)
{
    const auto id = record["file"].toString();
    const auto request = record["request"].toString();
    const auto name = record["stage"].toString();
    static const QRegularExpression stageName(R"(\A\.cover-[a-zA-Z0-9]{6}\z)");
    const auto path = filePath(id);
    if (record["library"] != libraryId || request.isEmpty() || !stageName.match(name).hasMatch() ||
        !path.endsWith("/" + id + ".epub") || QUuid(id).isNull())
        fail("Unrecognized cover publication. No files were removed.");
    const auto stage = root.filePath(name);
    const bool committed = query("SELECT 1 FROM curation_receipt WHERE request_id=?",{request}).next();
    const auto original = record["original"].toString();
    const auto replacement = record["replacement"].toString();
    const auto target = fileIdentity(path);
    const auto wanted = committed ? replacement : original;
    const QFileInfo copy(stage);
    if (copy.exists() || copy.isSymLink()) {
        const auto other = fileIdentity(stage);
        if (original == replacement || !((target == original && other == replacement) ||
            (target == replacement && other == original)) ||
            fileDigest(stage) != record[other == original ? "before" : "after"].toString())
            fail("The interrupted EPUB edit changed. Both files were retained.");
        checkIdentity();
        if (target != wanted) {
            if (fileDigest(path) != record[target == original ? "before" : "after"].toString())
                fail("The EPUB changed after an interrupted edit. Both files were retained.");
            exchange(path,stage);
        }
        if (fileIdentity(path) != wanted || !QFile::remove(stage)) fail("Cannot clear the temporary EPUB.");
        syncDirectory(root.absolutePath());
    } else if (target != wanted) fail("Cannot resolve an interrupted EPUB edit.");
}

// Only reclaim the exact superseded objects, after COMMIT. Shared legacy
// attachments, redirected paths and externally changed data stay untouched.
void Catalog::releaseCovers(const QStringList &paths)
{
    static const QRegularExpression managed(R"(\Aattachments/covers/([0-9a-f]{2})/([0-9a-f]{64})\.(jpg|png)\z)");
    for (const auto &relative : paths) {
        const auto match = managed.match(relative);
        if (!match.hasMatch() || !match.captured(2).startsWith(match.captured(1))) continue;
        if (query("SELECT 1 FROM work WHERE cover_path=? UNION ALL SELECT 1 FROM cover_choice WHERE original_path=? "
                  "UNION ALL SELECT 1 FROM attachment WHERE path=?",{relative,relative,relative}).next()) continue;
        const QFileInfo file(root.absoluteFilePath(relative));
        if (file.isFile() && file.canonicalFilePath() == file.absoluteFilePath() &&
            file.size() <= CoverImage::maxBytes && fileDigest(file.absoluteFilePath()) == match.captured(2))
            QFile::remove(file.absoluteFilePath());
    }
}
