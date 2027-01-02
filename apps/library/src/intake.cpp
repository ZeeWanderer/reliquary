module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QVariant>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

module library.catalog;
import :storage_p;
import library.epub;
import reliquary.retrieval;

namespace {
using namespace storage;

void openSource(QFile &file,const QString &inbox,const QString &relative)
{
    if (inbox.isEmpty() || relative.isEmpty() || QDir::isAbsolutePath(relative) ||
        relative!=QDir::cleanPath(relative) || relative.startsWith("../"))
        fail("Choose a regular book relative to the approved intake folder.");
    const auto dir=::open(QFile::encodeName(inbox).constData(),O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW|O_PATH);
    if (dir<0) fail("The intake folder is unavailable.");
    const open_how how{.flags=O_RDONLY|O_NONBLOCK|O_CLOEXEC,
                       .resolve=RESOLVE_BENEATH|RESOLVE_NO_SYMLINKS|RESOLVE_NO_XDEV};
    const int fd=::syscall(SYS_openat2,dir,QFile::encodeName(relative).constData(),&how,sizeof(how));
    ::close(dir);
    struct stat info{};
    if (fd<0 || ::fstat(fd,&info)!=0 || !S_ISREG(info.st_mode) || info.st_nlink!=1 ||
        info.st_size<=0 || info.st_size>1024LL*1024*1024 ||
        !file.open(fd,QIODevice::ReadOnly,QFileDevice::AutoCloseHandle)) {
        if (fd>=0) ::close(fd);
        fail("Choose a nonempty, independent regular book up to 1 GiB in the intake folder. Links are excluded.");
    }
}
}

QJsonObject Curation::intake(const QJsonObject &args) const
{
    using namespace storage;
    const bool apply=args.contains("preview_token");
    if (apply!=args.contains("generation") || (apply && readOnly))
        fail("Apply requires both preview_token and generation in writable mode.");
    if (args.contains("release_id")!=args.contains("release_revision"))
        fail("Supply both release_id and release_revision.");
    const auto relative=args["source"].toString();
    const auto format=QFileInfo(relative).suffix().toLower();
    if (!formats.contains(format)) fail("Unsupported book format.");
    QFile input;
    openSource(input,inbox,relative);
    const auto absolute=QDir(inbox).filePath(relative);
    const auto sourceKey=sha(absolute.toUtf8());
    const auto title=args["title"].toString().trimmed(),author=args["author"].toString().trimmed();
    Import request{absolute,args.value("collection").toString("Books").trimmed().normalized(QString::NormalizationForm_C),
                   args["edition_id"].toString(),args["release_id"].toString(),args["release_revision"].toInt()};
    request.series=args["series"].toString().trimmed();
    request.sequence=args["sequence"].toString().trimmed();
    if (!request.sequence.isEmpty() && request.series.isEmpty()) fail("Supply the series for this sequence label.");
    if (request.section.isEmpty()) fail("Supply a collection name.");
    if (!request.editionId.isEmpty() && (!title.isEmpty() || !author.isEmpty() || !request.series.isEmpty()))
        fail("Use update_metadata to change an existing work.");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    // A suffix alone is poor evidence. For external formats report the
    // actual check instead of claiming that another reader will open them.
    const auto header=input.peek(4096);
    if ((format=="pdf" && !header.left(1024).contains("%PDF-")) ||
        (format=="cbz" && !header.startsWith("PK\x03\x04")) ||
        (format=="cbr" && !header.startsWith("Rar!\x1a\x07")) ||
        (format=="djvu" && !header.startsWith("AT&TFORM")) ||
        ((format=="mobi" || format=="azw3") && header.mid(60,8)!="BOOKMOBI"))
        fail("The file header does not match the selected book format.");
    const auto size=input.size();
    qint64 read=0;
    while (!input.atEnd()) {
        reliquary::mcp::checkCancelled();
        const auto chunk=input.read(256*1024);
        read+=chunk.size();
        if (chunk.isEmpty() || read>size) fail("The source changed while reading.");
        hash.addData(chunk);
    }
    if (read!=size) fail("The source changed while reading.");
    const auto bytes=hash.result();
    Publication metadata;
    if (format=="epub") metadata=readEpub("/proc/self/fd/"+QString::number(input.handle()),false,true);
    const auto intent=Catalog::importIntent(request,title,author);
    Catalog db(root,apply ? Catalog::Access::Curation : Catalog::Access::ReadOnly,libraryId);
    const auto generation=apply ? args["generation"].toInteger() : db.generation();
    QJsonObject plan{{"library_id",libraryId},{"generation",generation},{"collection",request.section},
        {"sha256",QString::fromLatin1(bytes.toHex())},{"format",format},{"bytes",size},
        {"title",!title.isEmpty() ? title : metadata.title.isEmpty() ? QFileInfo(relative).completeBaseName() : metadata.title},
        {"author",author.isEmpty() ? metadata.author : author},
        {"title_source",!title.isEmpty() ? "override" : metadata.title.isEmpty() ? "filename" : "embedded"},
        {"embedded_title",metadata.title},{"embedded_author",metadata.author},{"isbn",metadata.isbn}};
    plan["original_name"]=QFileInfo(relative).fileName();
    plan["author_source"]=!author.isEmpty() ? "override" : metadata.author.isEmpty() ? "absent" : "embedded";
    plan["validation"]=format=="epub" ? "EPUB package" : format=="fb2" ? "extension only" : "file header";
    if (!request.series.isEmpty()) {
        plan["series"]=request.series;
        plan["sequence"]=request.sequence;
        plan["series_source"]="override";
    }
    auto signature=QJsonDocument(QJsonArray{1,libraryId,root,generation,QString::fromLatin1(sourceKey.toHex()),
        QString::fromLatin1(intent.toHex()),QString::fromLatin1(bytes.toHex()),args["allow_duplicate"].toBool()})
        .toJson(QJsonDocument::Compact);
    const auto token=QString::fromLatin1(sha(signature).toHex());
    if (apply && args["preview_token"]!=token) fail("Source or import options changed. Preview again.");
    QString file;
    {
        auto prior=db.query("SELECT source_sha256,intent,file_id FROM import_receipt WHERE source_key=?",{sourceKey});
        if (prior.next()) {
            if (prior.value(0).toByteArray()!=bytes || prior.value(1).toByteArray()!=intent)
                fail("This source was already imported with different contents or settings.");
            file=prior.value(2).toString();
            if (db.filePath(file).isEmpty()) fail("The previous managed copy is unavailable. Repair the library first.");
        }
    }
    // A receipt may outlive a title correction or a collection move. Read
    // the work and its revision together, keeping source metadata separate.
    const auto workFields=QStringLiteral(
        "SELECT w.id,w.revision,e.id,w.title,w.author,w.series,w.sequence,s.name FROM edition e "
        "JOIN work w ON w.id=e.work_id JOIN section s ON s.id=w.section_id ");
    const auto describeWork=[&](const auto &work,bool existing) {
        plan["work_id"]=work.value(0).toString();
        plan["revision"]=work.value(1).toLongLong();
        plan["edition_id"]=work.value(2).toString();
        plan["title"]=work.value(3).toString();
        plan["author"]=work.value(4).toString();
        if (existing || !work.value(5).toString().isEmpty()) {
            plan["series"]=work.value(5).toString();
            plan["sequence"]=work.value(6).toString();
        }
        plan["collection"]=work.value(7).toString();
        if (existing)
            for (auto field:{"title_source","author_source","series_source"}) plan[field]="existing work";
    };
    const bool replay=!file.isEmpty();
    if (!replay) {
        QJsonArray matches;
        auto existing=db.query("SELECT w.id,e.id,f.id,w.title,w.revision FROM book_file f JOIN edition e "
                               "ON f.edition_id=e.id JOIN work w ON w.id=e.work_id WHERE f.sha256=? ORDER BY f.id LIMIT 10",{bytes});
        while (existing.next()) matches.append(QJsonObject{{"work_id",existing.value(0).toString()},
            {"edition_id",existing.value(1).toString()},{"file_id",existing.value(2).toString()},
            {"title",existing.value(3).toString()},{"revision",existing.value(4).toLongLong()}});
        existing.finish();
        if (!matches.isEmpty()) {
            plan["same_content"]=matches;
            if (!args["allow_duplicate"].toBool()) {
                if (apply) fail("Review duplicates and preview with allow_duplicate before copying.");
                plan["outcome"]="review duplicate content";
                return plan;
            }
        }
        if (request.editionId.isEmpty()) {
            auto titles=db.query("SELECT id,title,author,revision FROM work WHERE title=? COLLATE NOCASE ORDER BY id LIMIT 10",
                                 {plan["title"].toString()});
            QJsonArray similar;
            while (titles.next()) similar.append(QJsonObject{{"work_id",titles.value(0).toString()},
                {"title",titles.value(1).toString()},{"author",titles.value(2).toString()},
                {"revision",titles.value(3).toLongLong()}});
            if (!similar.isEmpty()) plan["same_title"]=similar;
        }
        if (!request.editionId.isEmpty()) {
            auto target=db.query(workFields+"WHERE e.id=? AND s.name_key=?",
                                 {request.editionId,request.section.toCaseFolded()});
            if (!target.next()) fail("Choose an edition in this collection.");
            describeWork(target,true);
        }
        if (!request.releaseId.isEmpty()) {
            auto release=db.query("SELECT title FROM pending_release WHERE id=? AND revision=?",
                                  {request.releaseId,request.releaseRevision});
            if (!release.next()) fail("Refresh the pending release and its revision.");
            plan["closes_release"]=release.value(0).toString();
            plan["release_id"]=request.releaseId;
        }
        if (!apply) {
            plan["outcome"]="preview";
            plan["effect"]=request.editionId.isEmpty() ? "Copy as a new work and edition" : "Copy into this edition";
            if (!readOnly) plan["preview_token"]=token;
            return plan;
        }
        file=db.publish(request,nullptr,input,bytes,generation,title,author);
        plan["outcome"]="imported";
    } else plan["outcome"]="already imported";
    auto saved=db.query(workFields+"JOIN book_file f ON f.edition_id=e.id WHERE f.id=?",{file});
    if (!saved.next() || db.filePath(file).isEmpty()) fail("Could not verify the managed copy. Reconcile before retrying.");
    describeWork(saved,replay || !request.editionId.isEmpty());
    plan["file_id"]=file;
    plan["generation"]=db.generation();
    return plan;
}
