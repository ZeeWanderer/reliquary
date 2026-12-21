module;

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QVariant>
#include <functional>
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

Catalog::Position Catalog::readingPosition(const QString &fileId) const
{
    return readingPositions(fileId).value(0);
}

QList<Catalog::Position> Catalog::readingPositions(const QString &fileId) const
{
    auto q = query("SELECT locator,observed_at,fallback,spine_path,section_sha256,source,quote_before,quote_after FROM progress "
                   "WHERE file_id=? AND source IN ('library','embedded','viewer','legacy-cfi') "
                   "ORDER BY julianday(observed_at) DESC,source",{fileId});
    QList<Position> positions;
    while (q.next())
        positions.append(Position{q.value(0).toString(),q.value(1).toString(),q.value(2).toString(),
                                  q.value(3).toString(),q.value(4).toByteArray(),q.value(5).toString(),
                                  q.value(6).toString(),q.value(7).toString()});
    return positions;
}

// Reader state is not a shelf edit. Acquire SQLite's writer slot before
// validating the file, but leave work revisions and shelf generation alone.
void Catalog::writeReaderState(const QString &fileId, const std::function<void()> &write)
{
    // A busy timeout does not guarantee fairness. An uninterrupted stream
    // of turns can reacquire SQLite's writer slot before an editor wakes.
    // Yield to an announced publisher before BEGIN, never while holding SQL
    // locks. Ordinary page turns need no extra lock-file writes.
    const auto path = root.filePath(".publish.lock");
    QLockFile publisher(path);
    if (QFileInfo::exists(path) && !publisher.tryLock(3000))
        fail("The library is busy.");
    query("BEGIN IMMEDIATE");
    try {
        checkIdentity();
        if (filePath(fileId).isEmpty()) fail("The book is no longer available.");
        write();
        query("COMMIT");
    } catch (...) {
        connection.db.rollback();
        throw;
    }
}

void Catalog::saveLocation(const QString &fileId, const Position &position)
{
    if (mode != Access::Desktop || position.locator.isEmpty() || position.timestamp.isEmpty())
        fail("Cannot save this reading position.");
    writeReaderState(fileId,[&] {
        // A reread can move backwards. Preserve every other source independently.
        query("INSERT INTO progress(file_id,source,locator,observed_at,fallback,spine_path,section_sha256,quote_before,quote_after) "
              "VALUES (?,'library',?,?,?,?,?,?,?) ON CONFLICT(file_id,source) DO UPDATE SET "
              "locator=excluded.locator,observed_at=excluded.observed_at,fallback=excluded.fallback,"
              "spine_path=excluded.spine_path,section_sha256=excluded.section_sha256,"
              "quote_before=excluded.quote_before,quote_after=excluded.quote_after "
              "WHERE julianday(excluded.observed_at)>=julianday(progress.observed_at) OR julianday(progress.observed_at) IS NULL",
              {fileId,position.locator,position.timestamp,position.fallback,position.spinePath,position.sectionHash,
               position.quoteBefore,position.quoteAfter});
    });
}

// A read-time conversion is never a new reading event. A simultaneous
// turn wins even if the conversion was queued before it.
void Catalog::upgradeLocation(const QString &fileId, const Position &original, const Position &converted)
{
    if (mode != Access::Desktop || original.source != "library" || !original.locator.startsWith("text-v")
        || !converted.locator.startsWith("epubcfi(") || converted.sectionHash.size() != 32) return;
    writeReaderState(fileId,[&] {
        query("UPDATE progress SET locator=?,fallback=?,spine_path=?,section_sha256=?,quote_before=?,quote_after=? "
              "WHERE file_id=? AND source='library' AND locator=? AND observed_at=?",
              {converted.locator,original.locator,converted.spinePath,converted.sectionHash,
               converted.quoteBefore,converted.quoteAfter,fileId,original.locator,original.timestamp});
    });
}

void Catalog::exportEpub(const QString &fileId, const QString &destination) const
{
    checkIdentity();
    const auto path = filePath(fileId);
    const QFileInfo target(destination);
    const auto folder = target.dir().canonicalPath();
    if (!path.endsWith(".epub") || target.suffix().compare("epub",Qt::CaseInsensitive) != 0 ||
        !target.isAbsolute() || folder.isEmpty() || folder == root.path() || folder.startsWith(root.path()+"/"))
        fail("Choose a new EPUB file outside this library.");
    const auto output = QDir(folder).filePath(target.fileName());
    if (target.exists() || target.isSymLink()) fail("Choose a new filename. The destination already exists.");
    QTemporaryDir staging(folder+"/.library-export-XXXXXX");
    QFile original(path);
    if (!staging.isValid() || !original.open(QIODevice::ReadOnly) ||
        ::flock(original.handle(),LOCK_SH|LOCK_NB))
        fail("Cannot read the book or create a temporary export.");
    const auto identity = fileIdentity(path);
    const QFileInfo before(path);
    const auto changed = before.metadataChangeTime();
    const auto copy = staging.filePath("book.epub");
    if (!QFile::copy(path,copy)) fail("Could not copy the EPUB.");
    auto positions = readingPositions(fileId);
    includeEpubPositions(positions,path,readEpub(copy,false,true));
    if (!positions.isEmpty() && !embedExportPosition(copy,positions.first()))
        fail("Could not safely include the latest reading position. Open the book in Reader and check its location first.");
    checkIdentity();
    if (fileIdentity(path) != identity || QFileInfo(path).metadataChangeTime() != changed)
        fail("The source changed during export. Please try again.");
    QFile result(copy);
    if (!result.open(QIODevice::ReadOnly) || ::fsync(result.handle()) ||
        ::renameat2(AT_FDCWD,QFile::encodeName(copy),AT_FDCWD,QFile::encodeName(output),RENAME_NOREPLACE))
        fail("Could not publish the export. Choose an unused filename in a writable directory.");
    syncDirectory(folder);
}

QVariantList Catalog::readerMarks(const QString &fileId) const
{
    QVariantList marks;
    if (!query("SELECT 1 FROM sqlite_master WHERE type='table' AND name='reader_mark'").next()) return marks;
    auto q = query("SELECT locator,kind,body FROM reader_mark WHERE file_id=? ORDER BY rowid",{fileId});
    while (q.next())
        marks << QVariantMap{{"location",q.value(0)},{"kind",q.value(1)},{"label",q.value(2)}};
    return marks;
}

void Catalog::setReaderMark(const QString &fileId, const QString &location, const QString &kind,
                            const QString &body, bool remove)
{
    if (mode != Access::Desktop || location.isEmpty() || (kind != "bookmark" && kind != "note"))
        fail("Invalid reading mark.");
    writeReaderState(fileId,[&] {
        query("CREATE TABLE IF NOT EXISTS reader_mark (file_id TEXT NOT NULL REFERENCES book_file,"
              "locator TEXT NOT NULL,kind TEXT NOT NULL,body TEXT NOT NULL,"
              "PRIMARY KEY(file_id, locator, kind)) STRICT");
        if (remove)
            query("DELETE FROM reader_mark WHERE file_id=? AND locator=? AND kind=?",{fileId,location,kind});
        else
            query("INSERT INTO reader_mark VALUES(?,?,?,?) ON CONFLICT(file_id,locator,kind) "
                  "DO UPDATE SET body=excluded.body",{fileId,location,kind,body.left(8000)});
    });
}
