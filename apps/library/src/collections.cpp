module;

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLockFile>
#include <QSet>
#include <QTimeZone>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#include <functional>
#include <optional>
#include <stop_token>

module library.catalog;
import :storage_p;

using namespace storage;

qint64 Catalog::generation() const
{
    auto result = query("SELECT generation FROM library WHERE singleton=1");
    if (!result.next())
        fail("Missing library generation.");
    return result.value(0).toLongLong();
}

void Catalog::editShelf(qint64 expectedGeneration, const std::function<bool()> &edit)
{
    QLockFile lock(root.absoluteFilePath(".publish.lock"));
    if (!lock.tryLock(3000))
        fail("The library is busy.");
    auto transaction = connection.begin(sql::Begin::Immediate);
    checkIdentity();
    if (generation() != expectedGeneration)
        fail("The library changed. Review the selection and try again.");
    if (edit())
        query("UPDATE library SET generation=generation+1");
    transaction.commit();
}

void Catalog::shiftCollection(const QString &name, int offset, qint64 expectedGeneration)
{
    editShelf(expectedGeneration,[&] {
        auto ordered = collections();
        const auto found = std::ranges::find(ordered, name, &Collection::name);
        const auto index = found - ordered.begin();
        if (found == ordered.end() || index == 0 || index+offset < 1 || index+offset >= ordered.size())
            fail("Choose a valid collection position.");
        if (!offset)
            return false;
        ordered.move(index,index+offset);
        // Newly created and older collections can have null or tied positions.
        // Assign stable slots, leaving unaffected revisions intact.
        for (qsizetype i = 1; i < ordered.size(); ++i) {
            const qint64 slot = i * 1024;
            query("UPDATE section SET position=?,revision=revision+1 WHERE id=? AND position IS NOT ?",
                  {slot,ordered[i].id,slot});
        }
        return true;
    });
}

void Catalog::reorderWork(const QString &work, const QString &target, qint64 expectedGeneration)
{
    editShelf(expectedGeneration,[&] {
        // Match books() and the MCP order, once per work regardless of variants.
        auto rows = query("SELECT id,position FROM work WHERE section_id="
                          "(SELECT section_id FROM work WHERE id=?) "
                          "ORDER BY position NULLS LAST,title COLLATE NOCASE,id", {work});
        QStringList ids;
        QList<QVariant> slotsInOrder;
        while (rows.next()) {
            ids.append(rows.value(0).toString());
            slotsInOrder.append(rows.value(1));
        }
        const auto from = ids.indexOf(work), to = ids.indexOf(target);
        if (from < 0 || to < 0)
            fail("Reorder books within one collection. Use Move to change collections.");
        if (from == to)
            return false;
        ids.move(from,to);
        // Preserve existing slots wherever possible. Tied and null positions
        // in older catalogs need distinct values to retain manual order.
        bool distinct = true;
        for (qsizetype i = 0; i < ids.size(); ++i)
            if (slotsInOrder[i].isNull() || (i && slotsInOrder[i] == slotsInOrder[i-1]))
                distinct = false;
        for (qsizetype i = 0; i < ids.size(); ++i) {
            if (distinct && (i < std::min(from,to) || i > std::max(from,to)))
                continue;
            const qint64 slot = distinct ? slotsInOrder[i].toLongLong() : (i+1)*1024;
            query("UPDATE work SET position=?,revision=revision+1 WHERE id=? AND position IS NOT ?",
                  {slot,ids[i],slot});
        }
        return true;
    });
}

// Imports and Move both insert at the head. Leave a gap for future additions
// when the leading slots are full, preserving the existing relative order.
qint64 Catalog::reserveFront(const QString &sectionId, qsizetype count)
{
    auto rows = query("SELECT id,position FROM work WHERE section_id=? AND position IS NOT NULL "
                      "ORDER BY position,title COLLATE NOCASE,id", {sectionId});
    if (!rows.next())
        return 1024;
    const auto first = rows.value(1).toLongLong();
    if (first >= count)
        return first - count;
    QList<QPair<QString,qint64>> displaced;
    qint64 next = 1024 + count;
    do {
        if (rows.value(1).toLongLong() >= next)
            break;
        displaced.append({rows.value(0).toString(),next++});
    } while (rows.next());
    rows.finish();
    for (const auto &[id,slot] : displaced)
        query("UPDATE work SET position=?,revision=revision+1 WHERE id=?", {slot,id});
    return 1024;
}

void Catalog::moveWorks(const QStringList &works, const QString &destination, qint64 expectedGeneration)
{
    editShelf(expectedGeneration,[&] {
        QStringList incoming;
        QSet<QString> seen;
        for (const auto &id : works) {
            if (seen.contains(id))
                continue;
            seen.insert(id);
            auto row = query("SELECT section_id FROM work WHERE id=?", {id});
            if (!row.next())
                fail("A selected book no longer exists.");
            if (row.value(0).toString() != destination)
                incoming.append(id);
        }
        if (incoming.isEmpty())
            return false;

        ensureDestination(destination);
        const auto first = reserveFront(destination, incoming.size());
        for (qsizetype i = 0; i < incoming.size(); ++i)
            query("UPDATE work SET section_id=?,position=?,revision=revision+1 WHERE id=?",
                  {destination,first+i,incoming[i]});
        return true;
    });
}

// Existing libraries may not have a Books row. Give the empty shelf a stable
// ID without writing on open, and reuse any existing Books row and its files.
QString Catalog::booksId() const
{
    return QUuid::createUuidV5(QUuid(libraryId), QByteArrayLiteral("shelf:books")).toString(QUuid::WithoutBraces);
}

sql::Query Catalog::queryShelves(const QString &sql, const QVariantList &args) const
{
    return query("WITH shelves AS (SELECT id,name,name_key,position,revision FROM section "
                 "UNION ALL SELECT ?,'Books','books',NULL,1 WHERE NOT EXISTS "
                 "(SELECT 1 FROM section WHERE name_key='books')) " + sql,
                 QVariantList{booksId()} + args);
}

void Catalog::ensureDestination(const QString &id)
{
    if (id == booksId())
        query("INSERT INTO section(id,name,name_key) VALUES (?,'Books','books') "
              "ON CONFLICT(name_key) DO NOTHING", {id});
    if (!query("SELECT 1 FROM section WHERE id=?", {id}).next())
        fail("The destination no longer exists.");
}

std::optional<Catalog::Snapshot> Catalog::snapshot(qint64 previous, bool deferFiles) const
{
    // A separate MCP process can commit between any two queries. Publish
    // collection names, placements and the edit guard from one SQLite view.
    auto transaction = connection.begin(sql::Begin::Deferred);
    const auto current = generation();
    std::optional<Snapshot> result;
    if (current != previous) {
        result.emplace();
        result->generation = current;
        result->sections = collections();
        describe(*result);
    }
    transaction.commit();
    // Checking every file can wait on unrelated storage. A coherent view
    // of the catalog no longer needs a live transaction by that point.
    if (result && !deferFiles) result->resolve();
    return result;
}

QList<Collection> Catalog::collections() const
{
    QList<Collection> result;
    auto rows = queryShelves("SELECT id,name,revision FROM shelves "
                             "ORDER BY name_key='books' DESC,position NULLS LAST,name_key");
    while (rows.next())
        result.append({rows.value(0).toString(), rows.value(1).toString(), rows.value(2).toLongLong()});
    return result;
}

// Existing v2 libraries, including read-only MCP sessions, need no upgrade on open.

QList<Book> Catalog::books() const
{
    Snapshot result;
    describe(result);
    result.resolve();
    return std::move(result.books);
}

void Catalog::describe(Snapshot &result) const
{
    result.folder = root;
    const bool choices = hasCoverChoices();
    const bool bibliographic = query("SELECT 1 FROM sqlite_master WHERE type='table' AND name='bibliography'").next();
    const QString extra = (choices ? QString(",c.work_id,json_extract(c.metadata,'$.file_id'),json_extract(c.metadata,'$.sha256')") : QString(",NULL,NULL,NULL"))
        + (bibliographic ? ",(SELECT coalesce(json_extract(fields,'$.openlibrary_edition'),json_extract(fields,'$.isbn')) "
                           "FROM bibliography WHERE edition_id=e.id) " : ",NULL ");
    const QString join = choices ? "LEFT JOIN cover_choice c ON c.work_id=w.id " : "";
    auto rows = query("SELECT w.id, e.id, f.id, w.title, w.author, s.name, f.path, "
                      "(SELECT locator FROM progress WHERE file_id=f.id AND source IN "
                      "('embedded','viewer','legacy-cfi') ORDER BY julianday(observed_at) DESC,source LIMIT 1),"
                      "w.series,w.sequence,w.tags,coalesce(o.original_path,f.original_name),w.cover_path,w.revision,f.sha256 " + extra +
                      "FROM work w JOIN section s ON s.id=w.section_id JOIN edition e ON e.work_id=w.id "
                      "JOIN book_file f ON f.edition_id=e.id LEFT JOIN file_origin o ON o.file_id=f.id " + join +
                      "ORDER BY s.name_key='books' DESC,s.position NULLS LAST,s.name_key,"
                      "w.position NULLS LAST,w.title COLLATE NOCASE,"
                      "w.id,(f.id=w.preferred_file) DESC,f.id");
    while (rows.next()) {
        const auto col = [&](int i) { return rows.value(i).toString(); };
        result.books.append({col(0),col(1),col(2),col(3),col(4),col(5),{},col(7),
                             col(8),col(9),col(10),col(11),{},rows.value(13).toLongLong(),
                             {},!rows.isNull(15),col(18)});
        result.files.insert(col(2),{col(6),col(12),col(16),rows.value(14).toByteArray()+col(17).toUtf8()});
    }
}

void Catalog::Snapshot::resolve(std::stop_token stop, int limit, const QString &sectionId)
{
    if (files.isEmpty()) return;
    const bool partial = limit > 0 && books.size() > limit;
    const auto selected = std::ranges::find(sections,sectionId,&Collection::id);
    const auto target = selected == sections.end() ? books.first().section : selected->name;
    // Each snapshot shares the same few parent directories across many files.
    // Cache only their canonicality for this read. Always check the leaf and
    // keep the independent full path checks at launch and image decode.
    QHash<QString,bool> directories;
    const auto regularFile = [&](const QString &relative) -> QFileInfo {
        const QFileInfo file(folder.absoluteFilePath(relative));
        const QString parent = file.absolutePath();
        auto it = directories.constFind(parent);
        if (it == directories.cend())
            it = directories.insert(parent,QFileInfo(parent).canonicalFilePath() == parent);
        if (!it.value() || file.isSymLink() || !file.isFile()) return {};
        return file;
    };
    const auto managed = [&](const QString &id,const QString &relative) {
        return isBookPath(id,relative) ? regularFile(relative) : QFileInfo{};
    };
    QString previous;
    for (auto &book : books) {
        if (stop.stop_requested()) return;
        if (partial) {
            if (book.section != target || book.workId == previous) continue;
            previous = book.workId;
            if (!limit--) break;
        }
        const auto info = files.value(book.fileId);
        const auto file = managed(book.fileId,info.relative);
        book.path = file.filePath();
        const auto alternate = !info.embedded.isEmpty() && info.embedded != book.fileId;
        const auto embedded = alternate ? managed(info.embedded,files.value(info.embedded).relative) : file;
        const auto &art = info.artwork;
        QFileInfo source;
        if (art.startsWith("attachments/covers/") && QDir::cleanPath(art) == art)
            source = regularFile(art);
        book.coverPath = source.filePath();
        book.coverKey.clear();
        const auto custom = !book.coverPath.isEmpty();
        if (!custom) {
            if (!embedded.filePath().endsWith(".epub")) continue;
            source = embedded;
            if (alternate) book.coverPath = source.filePath();
        }
        // Calibre can rewrite an EPUB after import.
        auto identity = custom ? art.toUtf8() : info.digest;
        identity += ':' + QByteArray::number(source.size()) + ':'
                    + QByteArray::number(source.lastModified(QTimeZone::UTC).toMSecsSinceEpoch());
        book.coverKey = QString::fromLatin1(sha(identity).toHex());
    }
    if (!partial) files.clear();
}
