module;

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSqlQuery>
#include <QTemporaryFile>
#include <QVariant>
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

QString Catalog::importFile(const Import &request, QString *isbn)
{
    if (mode != Access::Desktop)
        fail("Only the desktop application can import books.");
    const QFileInfo src(request.source);
    const auto absolute = src.canonicalFilePath();
    const auto format = src.suffix().toLower();
    const QString section = request.section.trimmed().normalized(QString::NormalizationForm_C);
    if (section.isEmpty() || !src.isFile() || src.isSymLink() || !formats.contains(format)
        || absolute.startsWith(root.absolutePath() + "/"))
        fail("Choose a supported book outside this library and a collection.");

    checkIdentity();
    QFile input(absolute);
    QTemporaryFile stage(root.absoluteFilePath(".import-XXXXXX"));
    if (!input.open(QIODevice::ReadOnly) || !stage.open())
        fail("Cannot read the book or stage a copy.");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray block(256 * 1024, Qt::Uninitialized);
    while (true) {
        const auto n = input.read(block.data(), block.size());
        if (n < 0 || stage.write(block.constData(), n) != n)
            fail("Failed to copy the book. Check available space.");
        if (n == 0)
            break;
        hash.addData(QByteArrayView(block.constData(), n));
    }
    const QFileInfo after(absolute);
    if (stage.size() == 0 || stage.size() != src.size() || after.size() != src.size()
        || after.lastModified() != src.lastModified() || !stage.flush())
        fail("The source is empty or changed during import.");
#ifdef Q_OS_UNIX
    if (::fsync(stage.handle()) != 0)
        fail("Cannot synchronize the staged book.");
#endif
    stage.close();
    const auto bytes = hash.result();
    const auto key = sha(absolute.toUtf8());
    const auto intent = sha(QJsonDocument(QJsonArray{section, request.editionId, request.releaseId,
                                                      request.releaseRevision}).toJson(QJsonDocument::Compact));
    Publication book;
    ReadingPosition viewer;
    if (format == "epub") {
        book = readEpub(stage.fileName(),false,true);
        viewer = viewerPosition(absolute);
    }
    if (isbn)
        *isbn = book.isbn;
    if (book.title.isEmpty())
        book.title = src.completeBaseName();

    QLockFile lock(root.absoluteFilePath(".publish.lock"));
    if (!lock.tryLock(3000))
        fail("The library is busy.");
    checkIdentity();
    recoverPublication();
    query("BEGIN IMMEDIATE");
    try {
        auto prior = query("SELECT source_sha256, intent, file_id FROM import_receipt WHERE source_key=?", {key});
        if (prior.next()) {
            const auto file = prior.value(2).toString();
            if (prior.value(0).toByteArray() != bytes || prior.value(1).toByteArray() != intent)
                fail("This source was already imported with different contents or settings.");
            if (filePath(file).isEmpty())
                fail("The earlier import is missing from disk.");
            prior.finish();
            query("COMMIT");
            return file;
        }
        QString edition = request.editionId;
        if (edition.isEmpty()) {
            const auto nameKey = section.toCaseFolded();
            query("INSERT INTO section(id,name,name_key) VALUES (?,?,?) ON CONFLICT(name_key) DO NOTHING",
                  {nameKey == "books" ? booksId() : uuid(), nameKey == "books" ? QStringLiteral("Books") : section, nameKey});
            auto result = query("SELECT id FROM section WHERE name_key=?", {nameKey});
            if (!result.next())
                fail("Cannot find the import collection.");
            const auto destination = result.value(0).toString();
            result.finish();
            const auto work = uuid();
            query("INSERT INTO work(id,section_id,title,author,position) VALUES (?,?,?,?,?)",
                  {work, destination, book.title, book.author.isEmpty() ? QStringLiteral("") : book.author,
                   reserveFront(destination, 1)});
            edition = uuid();
            query("INSERT INTO edition VALUES (?,?)", {edition, work});
        } else {
            auto match = query("SELECT 1 FROM edition e JOIN work w ON e.work_id=w.id "
                               "JOIN section s ON s.id=w.section_id WHERE e.id=? AND s.name_key=?",
                               {edition, section.toCaseFolded()});
            if (!match.next())
                fail("The selected edition or collection changed.");
        }
        const QString file = uuid();
        const auto folder = "books/" + file.left(2);
        const auto destination = makeDirectory(root, folder);
        const auto relative = folder + "/" + file + "." + format;
        query("INSERT INTO book_file VALUES (?,?,?,?,?,?)",
              {file, edition, relative, src.fileName(), bytes, src.size()});
        if (!request.releaseId.isEmpty())
            recordAcquisition(request.releaseId, request.releaseRevision, file);
        if (!book.locator.isEmpty())
            query("INSERT INTO progress(file_id,source,locator,observed_at) VALUES (?, 'embedded', ?, ?)",
                  {file, book.locator, book.timestamp});
        if (!viewer.locator.isEmpty())
            query("INSERT INTO progress(file_id,source,locator,observed_at) VALUES (?, 'viewer', ?, ?)",
                  {file, viewer.locator, viewer.timestamp});
        query("INSERT INTO import_receipt VALUES (?,?,?,?)", {key, bytes, intent, file});
        query("UPDATE library SET generation=generation+1");
        // Atomically identify our copy before it becomes visible. After
        // rename SQLite is the authority even if COMMIT reports an I/O error.
        const auto record = QJsonDocument(QJsonObject{
            {"version",1}, {"library",libraryId}, {"file",file}, {"format",format},
            {"stage",QFileInfo(stage.fileName()).fileName()},
            {"identity",fileIdentity(stage.fileName())}, {"size",src.size()},
            {"sha256",QString::fromLatin1(bytes.toHex())}
        }).toJson(QJsonDocument::Compact);
        QSaveFile pending(root.filePath(pendingName));
        if (!pending.open(QIODevice::WriteOnly) || pending.write(record) != record.size() || !pending.commit())
            fail("Cannot record the pending import.");
        syncDirectory(root.absolutePath());
        if (!stage.rename(root.absoluteFilePath(relative)))
            fail(stage.errorString());
        stage.setAutoRemove(false);
        syncDirectory(destination);
        syncDirectory(root.filePath("books"));
        query("COMMIT");
        // A leftover record after a successful commit is safe to replay.
        QFile::remove(root.filePath(pendingName));
        return file;
    } catch (...) {
        connection.db.rollback();
        throw;
    }
}

void Catalog::recordAcquisition(const QString &release, qint64 revision, const QString &file)
{
    auto saved = query("INSERT INTO acquisition SELECT p.id,?,p.title,coalesce(d.metadata,'{}') "
                       "FROM pending_release p LEFT JOIN release_detail d ON d.release_id=p.id "
                       "WHERE p.id=? AND p.revision=?", {file, release, revision});
    if (saved.numRowsAffected() != 1)
        fail("The outstanding release changed. Review the match again.");
    query("DELETE FROM pending_release WHERE id=?", {release});
}
