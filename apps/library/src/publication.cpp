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
import reliquary.retrieval;
import library.coverimage;
import library.epub;

using namespace storage;

QString Catalog::importFile(const Import &request, QString *isbn)
{
    if (mode != Access::Desktop)
        fail("Only the desktop application can import books.");
    QFile input(request.source);
    if (!QFileInfo(input).isFile() || QFileInfo(input).isSymLink() || !input.open(QIODevice::ReadOnly))
        fail("Choose a readable book.");
    return publish(request,isbn,input);
}

QByteArray Catalog::importIntent(const Import &request,const QString &title,const QString &author)
{
    QJsonArray intent{request.section.trimmed().normalized(QString::NormalizationForm_C),request.editionId,
                      request.releaseId,request.releaseRevision};
    // Preserve receipts produced by desktop imports before overrides existed.
    if (!title.isEmpty() || !author.isEmpty()) intent.append(QJsonObject{{"title",title},{"author",author}});
    if (!request.series.isEmpty()) intent.append(QJsonObject{{"series",request.series},{"sequence",request.sequence}});
    return sha(QJsonDocument(intent).toJson(QJsonDocument::Compact));
}

QString Catalog::publish(const Import &request,QString *isbn,QFile &input,const QByteArray &expected,
                         qint64 reviewed,const QString &title,const QString &author)
{
    if (mode!=Access::Desktop && (mode!=Access::Curation || expected.size()!=32 || reviewed<0))
        fail("Import requires a reviewed source.");
    const QFileInfo src(request.source);
    const auto absolute = src.canonicalFilePath();
    const auto format = src.suffix().toLower();
    const QString section = request.section.trimmed().normalized(QString::NormalizationForm_C);
    if (section.isEmpty() || !src.isFile() || src.isSymLink() || !formats.contains(format)
        || absolute.startsWith(root.absolutePath() + "/"))
        fail("Choose a supported book outside this library and a collection.");

    checkIdentity();
    QTemporaryFile stage(root.absoluteFilePath(".import-XXXXXX"));
    if (!input.seek(0) || !stage.open())
        fail("Cannot read the book or stage a copy.");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray block(256 * 1024, Qt::Uninitialized);
    while (true) {
        if (!expected.isEmpty()) reliquary::mcp::checkCancelled();
        const auto n = input.read(block.data(), block.size());
        if (n>0 && stage.size()+n>src.size()) fail("The source grew during import.");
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
    if (!expected.isEmpty() && expected!=bytes) fail("Source changed. Preview again.");
    const auto intent=importIntent(request,title,author);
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

    if (!title.isEmpty()) book.title=title;
    if (!author.isEmpty()) book.author=author;
    QLockFile lock(root.absoluteFilePath(".publish.lock"));
    if (!lock.tryLock(3000))
        fail("The library is busy.");
    checkIdentity();
    recoverPublication();
    auto transaction = connection.begin(sql::Begin::Immediate);
    auto prior = query("SELECT source_sha256, intent, file_id FROM import_receipt WHERE source_key=?", {key});
    if (prior.next()) {
        const auto file = prior.value(2).toString();
        if (prior.value(0).toByteArray() != bytes || prior.value(1).toByteArray() != intent)
            fail("This source was already imported with different contents or settings.");
        if (filePath(file).isEmpty())
            fail("The earlier import is missing from disk.");
        prior.finish();
        transaction.commit();
        return file;
    }
    if (reviewed>=0 && generation()!=reviewed) fail("Library changed. Preview the import again.");
    reliquary::mcp::checkCancelled();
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
        query("INSERT INTO work(id,section_id,title,author,position,series,sequence) VALUES (?,?,?,?,?,?,?)",
              {work, destination, book.title, book.author.isEmpty() ? QStringLiteral("") : book.author,
               reserveFront(destination, 1),request.series.isEmpty() ? QStringLiteral("") : request.series,
               request.sequence.isEmpty() ? QStringLiteral("") : request.sequence});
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
    transaction.commit();
    // A leftover record after a successful commit is safe to replay.
    QFile::remove(root.filePath(pendingName));
    return file;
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
