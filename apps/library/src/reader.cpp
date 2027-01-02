#include "reader.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QProcess>
#include <QPainter>
#include <QSettings>
#include <QUuid>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QPromise>
#include <QScopeGuard>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <stop_token>
#include <sys/stat.h>
#include <unistd.h>

import library.catalog;
import library.epub;
import reliquary.jobs;
import reliquary.settings;

namespace jobs = reliquary::jobs;

namespace {
// Conservative, reversible whitespace trim. Sample the rendered page on the
// worker and leave a small guard around ink. A blank page keeps its size.
QRectF paperBounds(const QImage &page)
{
    const int w = page.width(), h = page.height();
    int l=w, t=h, r=0, b=0;
    for (int y=0;y<h;++y) {
        const auto *p = page.constScanLine(y);
        for (int x=0;x<w;++x,p+=4) {
            if (p[3] < 16 || std::min({p[0],p[1],p[2]})+12 >= p[3]) continue;
            l=std::min(l,x); t=std::min(t,y); r=std::max(r,x+1); b=y+1;
        }
    }
    if (r<=l || b<=t) return {0,0,1,1};
    return QRectF(double(l)/w,double(t)/h,double(r-l)/w,double(b-t)/h)
        .adjusted(-0.012,-0.012,0.012,0.012).intersected({0,0,1,1});
}

struct ManagedFile { QString root, libraryId, fileId; };

struct Batch {
    QHash<int,QImage> pages;
    int total = 0, resume = 1;
    PageLayout layout;
    bool preview = false, embeddedProgress = false;
    bool rtl = false, single = false, fixed = false;
    QString error, cursor, localState, title, author, warning;
    QString viewFile;
    QVariantMap view, point;
    QHash<int,QVariantList> links;
    QHash<int,QRectF> margins;
    Catalog::Position upgrade;
    ManagedFile managed;
    ReadingIndex index;
    QVariantList marks;
};

// Open With can reach a managed file before the shelf does. Only recognize
// the configured library, and only when its catalog confirms the exact file.
// Never discover a catalog by walking up from an arbitrary loose ebook.
ManagedFile recognizeManagedFile(const QString &source, const QString &configured, const QStringList &known)
{
    const QFileInfo file(QFileInfo(source).canonicalFilePath());
    const auto id = file.completeBaseName();
    if (QUuid(id).isNull()) return {};
    if (configured.isEmpty()) return {};
    const auto root = QFileInfo(configured).canonicalFilePath();
    if (root.isEmpty() || file.absolutePath() != root + "/books/" + id.left(2)) return {};
    Catalog db(root,Catalog::Access::ReadOnly);
    if (!known.contains("shelf/knownWorks/"+db.id()) || db.filePath(id) != file.filePath())
        return {};
    return {root,db.id(),id};
}

// Key private state and printed page numbers by exact content. Moving a
// file retains progress and replacing an edition cannot transfer a page.
QString looseState(const QString &path, const QString &directory, const std::atomic_bool &stop)
{
    QFile source(path);
    if (!QFileInfo(path).isFile() || !source.open(QIODevice::ReadOnly))
        throw std::runtime_error("Cannot read this ebook.");
    QCryptographicHash digest(QCryptographicHash::Sha256);
    while (!source.atEnd()) {
        if (stop) return {};
        const auto bytes = source.read(256*1024);
        if (bytes.isEmpty()) throw std::runtime_error("Could not read the entire ebook.");
        digest.addData(bytes);
    }
    return directory+"/"+digest.result().toHex()+".ini";
}

void saveMarks(const QString &file, const QVariantList &marks)
{
    QSettings settings(file,QSettings::IniFormat);
    settings.setValue("marks",marks);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        throw std::runtime_error("Could not save local reader data.");
}

// Only at close, after the ordered local saves. Never race the renderer
// against its own source changing or rewrite a large archive per page turn.
void saveEmbedded(const QString &source, const QString &state, const TextAnchor &point, const QString &timestamp)
{
    const QFileInfo file(QFileInfo(source).canonicalFilePath());
    if (!file.isFile() || !file.isWritable()) return;
    // Even a different, unconfigured Library's managed copy is private.
    if (!QUuid(file.completeBaseName()).isNull() &&
        file.absolutePath().endsWith("/books/" + file.completeBaseName().left(2))) return;
    const auto target = QFile::encodeName(file.filePath());
    struct stat original{}, now{};
    if (::lstat(target,&original) || !S_ISREG(original.st_mode) || original.st_nlink != 1) return;
    QTemporaryDir stage(file.absolutePath()+"/.reader-XXXXXX");
    const auto copy = stage.filePath("book.epub");
    const auto directory = QFileInfo(state).absolutePath();
    if (!stage.isValid() || !QFile::copy(file.filePath(),copy) ||
        looseState(copy,directory,false) != state || !updateEpubPosition(copy,point,timestamp)) return;
    // A new byte digest must keep private notes and the exact reflow cursor.
    const auto next = looseState(copy,directory,false);
    QFile staged(copy);
    if (!staged.open(QIODevice::ReadOnly) || ::fsync(staged.handle()) || !QFile::copy(state,next)) return;
    if (::lstat(target,&now) || now.st_dev != original.st_dev || now.st_ino != original.st_ino ||
        now.st_ctim.tv_sec != original.st_ctim.tv_sec || now.st_ctim.tv_nsec != original.st_ctim.tv_nsec ||
        ::rename(QFile::encodeName(copy),target)) {
        QFile::remove(next);
        qWarning("Could not publish the updated EPUB. Progress is saved locally.");
    }
}

TextAnchor passage(const ReadingIndex &index, const QString &cursor, int page)
{
    const auto parts = cursor.split(':');
    if (parts.size() != 7 || parts.first() != "text-v2") return {};
    const int section = parts[1].toInt();
    if (section < 1 || section > index.spinePages.size()) return {};
    const auto range = index.sectionText(section);
    auto point = TextAnchor::at(range,section,parts[2].toInt());
    const int first = index.spinePages[section-1];
    if (range.isEmpty()) {
        const int count = index.spinePages.value(section,index.pages.size()+1)-first;
        point.vertical = 100.0 * (page-first) / count;
    } else if (parts[4].toInt() > 0) {
        // This leaf shares the following page's text offset. Only the first
        // leaf has a known DOM position. Keep a local cursor for later plates.
        if (page != first) return {};
        point.bodyStart = true;
    }
    return point;
}

// A full-height SVG can leave a blank leaf on either side of the
// illustration. Inspect only that bounded case, and only when the DOM
// identified one image. Coordinates on the image are local to that image.
int platePage(ReaderRenderer &worker, Batch &batch, int first, int count, const std::atomic_bool &stop)
{
    if (count == 1) return first;
    if (count > 3) return 0;
    QList<int> candidates;
    for (int page = first; page < first+count; ++page) {
        if (!batch.index.pages[page-1].isEmpty()) return 0;
        candidates << page;
    }
    auto pages = worker.paint(candidates,batch.layout,stop);
    if (pages.size() != count) return 0;
    int found = 0;
    for (auto it = pages.cbegin(); it != pages.cend(); ++it) {
        const auto &image = it.value();
        // Premultiplied RGBA is entirely zero on an untouched page.
        const auto pixels = image.constBits();
        if (std::any_of(pixels,pixels+image.sizeInBytes(),[](uchar b) { return b != 0; })) {
            if (found) return 0;
            found = it.key();
        }
    }
    if (found) batch.pages = std::move(pages);
    return found;
}

int resolveAnchor(const TextAnchor &anchor, ReaderRenderer &worker, Batch &result, const std::atomic_bool &stop)
{
    if (anchor.section <= 0) return 0;
    const auto &index = result.index;
    const auto range = index.sectionText(anchor.section);
    if (anchor.before.isEmpty() && anchor.after.isEmpty()) {
        if (anchor.section > index.spinePages.size()) return 0;
        const int first = index.spinePages[anchor.section-1];
        const int count = index.spinePages.value(anchor.section,result.total+1)-first;
        if (anchor.singleImage)
            return range.isEmpty() ? platePage(worker,result,first,count,stop) : 0;
        return first + std::min(count-1,qRound(anchor.vertical*count/100));
    }
    const int pos = anchor.resolve(range);
    if (pos < 0 || range.isEmpty()) return 0;
    const int cursor = int(range.data()-index.text.constData()) + std::min(pos,int(range.size())-1);
    const int page = index.pageFor(cursor);
    result.cursor = index.location(page,cursor-index.starts[page-1]);
    return page;
}

Batch render(ReaderRenderer &worker, const QString &path, QList<int> requested,
             const std::atomic_bool &stop, QList<ReadingPosition> positions, PageLayout layout,
             QSize singlePage, bool initial, QPromise<Batch> &updates, const QString &edition)
{
    Batch result;
    if (requested.isEmpty() && layout.pageOnly) {
        result.layout = layout;
        result.fixed = true;
        result.index = worker.open(path,layout,{},stop,{},{});
        result.index.edition = edition;
        result.total = result.index.pageCount;
        if (stop) return {};
        if (!positions.isEmpty()) {
            result.resume = result.index.pageAt(positions.first().locator);
            if (!result.resume) {
                result.resume = 1;
                result.warning = "The saved page does not match this edition. The book is open at the beginning.";
            }
        }
        if (result.total) requested << result.resume;
    } else if (requested.isEmpty()) {
        Publication book;
        const bool epub = path.endsWith(".epub",Qt::CaseInsensitive);
        if (epub) {
            book = readEpub(path,false,true);
            result.title = book.title;
            result.author = book.author;
            result.rtl = book.rightToLeft;
            result.fixed = book.fixedLayout;
            result.single = book.singlePages;
            if (initial) {
                result.embeddedProgress = !book.locator.isEmpty() || book.legacyProgress;
                includeEpubPositions(positions,path,book);
            }
        }
        // Spine restrictions are known only after reading the package.
        // Pick the matching viewport before asking the renderer for any pixels.
        if (initial && result.single) layout.size = singlePage;
        if (result.fixed) layout = {.fixed = true};
        result.layout = layout;
        const auto show = [&](int page, const ReaderRenderer::Pages &pages) {
            result.pages = pages;
            // The direction and spread restrictions of an opening book
            // must agree with the visible geometry before revealing it.
            if (!stop && !(initial && (result.single || result.rtl || result.fixed))) {
                Batch visible;
                visible.preview = true;
                visible.resume = page;
                visible.pages = result.pages;
                updates.addResult(std::move(visible));
            }
        };
        // The fast preview may use a cached offset only for the same chapter.
        const auto primary = positions.value(0);
        bool compatible = true;
        TextAnchor anchor;
        if (primary.locator.startsWith("epubcfi("))
            anchor = savedAnchor(path,book,primary,compatible);
        QString preview = primary.locator;
        if (compatible && anchor.section && primary.fallback.section(':',1,1).toInt() == anchor.section)
            preview = primary.fallback;
        result.index = worker.open(path,layout,book.spine,stop,preview,show);
        if (stop) return {};
        result.total = result.index.pages.size();
        if (result.total > 0) {
            result.resume = 0;
            for (int i = 0; i < positions.size() && !stop; ++i) {
                const auto &saved = positions[i];
                const bool portable = saved.locator.startsWith("epubcfi(");
                if (portable) {
                    if (i) anchor = savedAnchor(path,book,saved,compatible);
                    result.resume = resolveAnchor(anchor,worker,result,stop);
                    // Bookmarks and notes keep the original cursor as their
                    // key. A different fallback page after reflow alone must
                    // not give the same passage a different identity.
                    if (result.resume && !result.cursor.isEmpty() && compatible
                        && result.cursor.section(':',0,4) == saved.fallback.section(':',0,4)
                        && result.cursor.section(':',6) == saved.fallback.section(':',6))
                        result.cursor = saved.fallback;
                    if (!result.resume && compatible && !saved.fallback.isEmpty()
                        && saved.fallback.section(':',1,1).toInt() == anchor.section)
                        result.resume = result.index.pageAt(saved.fallback,&result.cursor,true);
                } else {
                    result.resume = result.index.pageAt(saved.locator,&result.cursor,initial && epub);
                }
                if (result.resume > 0 && result.resume <= result.total) {
                    if (i) result.warning = "The latest position could not be verified. An earlier saved position is shown.";
                    else if (initial && epub && saved.source == "library" && saved.locator.startsWith("text-v"))
                        result.upgrade = saved;
                    break;
                }
                result.resume = 0;
                result.cursor.clear();
            }
            if (stop) return {};
            if (!result.resume && !positions.isEmpty())
                result.warning = "The saved position could not be verified. The book is open at the beginning.";
            result.resume = std::clamp(result.resume,1,result.total);
            const int start = result.resume - (result.resume-1)%2;
            if (result.pages.contains(start) && (start == result.total || result.pages.contains(start+1))) {
                result.pages.remove(result.total+1);
                return result;
            }
            requested << start;
            if (start < result.total) requested << start+1;
        }
        result.pages.clear();
    }
    if (!requested.isEmpty()) {
        // Yield to the scheduler after each pair, so a new jump can
        // supersede speculative work.
        const auto batch = requested.mid(0,2);
        result.pages = worker.paint(batch,layout,stop);
        // A broken neighbor cannot repeatedly trigger background requests.
        // Keep the failure local to that leaf until it is actually needed.
        if (layout.pageOnly && !initial && !stop)
            for (int page : batch)
                if (!result.pages.contains(page)) result.pages.insert(page,QImage{});
    }
    if (result.pages.isEmpty() && !stop)
        result.error = "This edition could not be rendered. Try Open in… from the book menu.";
    return result;
}
}

ReaderDocument::~ReaderDocument()
{
    flushProgress();
    *stopped = true;
    if (finding) *finding = true;
    if (worker) worker->thread()->quit();
}

void ReaderDocument::flushProgress()
{
    if (!pendingExport) return;
    write([task = std::exchange(pendingExport,{})] {
        try { task(); }
        catch (const std::exception &error) { qWarning("EPUB position stayed local: %s",error.what()); }
    });
}

void ReaderDocument::open(const QString &source, const QString &id,
                          const QString &libraryRoot, const QString &expectedId)
{
    if (!path.isEmpty() || !QFileInfo(source).isAbsolute()) return;
    path = source;
    if (pageDocument(path)) {
        // A stable raster is reusable across resizes, zooms and page pairings.
        wanted = {.size={1440,2000},.fixed=true,.pageOnly=true};
        fixed = true;
        connect(this,&ReaderDocument::groupingChanged,this,[this] {
            emit pagesChanged();
            prepare();
        },Qt::QueuedConnection);
    }
    fileId = id;
    root = libraryRoot;
    libraryId = expectedId;
    connect(qApp,&QCoreApplication::aboutToQuit,this,&ReaderDocument::flushProgress);
    waitingForSettings = true;
    reliquary::settingsReady(this,[this] {
        waitingForSettings = false;
        prepare();
    });
}

int ReaderDocument::firstOf(int page, Grouping mode) const
{
    if (mode == Single || page <= 1) return page;
    const int base = mode == CoverFirst ? 2 : 1;
    return page - (page-base)%2;
}

int ReaderDocument::spanAt(int start, Grouping mode) const
{
    return mode == Single || (mode == CoverFirst && start == 1) || start == total ? 1 : 2;
}

bool ReaderDocument::spreadReady(int page) const
{
    const auto mode = pageBook() ? grouping : Paired;
    const int start = firstOf(page,mode);
    return ready(start,spanAt(start,mode));
}

namespace {
QVariantMap validated(QVariantMap values)
{
    for (auto key : {"cover","strip","rtl","continuous","fitWidth","trim"})
        values[key] = values.value(key).toBool();
    values["columns"] = std::clamp(values.value("columns").toInt(),0,2);
    values["gap"] = std::clamp(values.value("gap").toInt(),0,50);
    values["rotation"] = std::clamp(values.value("rotation").toInt(),0,3);
    values["tone"] = std::clamp(values.value("tone").toInt(),0,2);
    values["zoom"] = std::clamp(values.value("zoom").toInt(),100,400);
    return values;
}

QString formatKey(bool comic)
{
    return comic ? "document/comics" : "document/pdf";
}
}

QVariantMap ReaderDocument::defaults(bool comic) const
{
    QVariantMap base{{"columns",comic ? 0 : 1},{"cover",comic},{"rtl",false},{"strip",true},
                     {"continuous",true},{"gap",12},{"zoom",100},{"fitWidth",false}};
    base.insert(reliquary::Settings().value(formatKey(comic)).toMap());
    return validated(base);
}

void ReaderDocument::resolveView()
{
    auto options = defaults(path.endsWith(".cbz",Qt::CaseInsensitive));
    options.insert(overrides);
    view = validated(options);
    emit pageViewChanged();
}

void ReaderDocument::setDefaults(bool comic, const QVariantMap &changes)
{
    reliquary::Settings settings;
    const auto key = formatKey(comic);
    if (changes.isEmpty()) settings.remove(key);
    else {
        auto values = settings.value(key).toMap();
        values.insert(changes);
        settings.setValue(key,values);
    }
    if (comic == path.endsWith(".cbz",Qt::CaseInsensitive)) resolveView();
}

void ReaderDocument::resetPageView()
{
    if (!pageBook() || viewFile.isEmpty()) return;
    overrides.clear();
    resolveView();
    write([file=viewFile] { QSettings(file,QSettings::IniFormat).remove("pageView"); });
}

void ReaderDocument::rememberPoint(const QVariantMap &anchor)
{
    if (!pageBook() || !warning.isEmpty() || viewFile.isEmpty() || anchor == point ||
        anchor.value("page").toInt() != current || !available()) return;
    point = anchor;
    write([file=viewFile,anchor] { QSettings(file,QSettings::IniFormat).setValue("viewport",anchor); });
}

void ReaderDocument::setPageView(const QVariantMap &changes)
{
    if (!pageBook() || viewFile.isEmpty()) return;
    QVariantMap patch;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it)
        if (view.contains(it.key())) patch.insert(it.key(),it.value());
    if (patch.isEmpty()) return;
    overrides.insert(patch);
    resolveView();
    // Changing zoom or hiding thumbnails must not pin an unrelated
    // scrolling default to this edition.
    write([file=viewFile,overrides=patch] {
        QSettings settings(file,QSettings::IniFormat);
        auto options = settings.value("pageView").toMap();
        options.insert(overrides);
        settings.setValue("pageView",options);
        settings.sync();
        if (settings.status() != QSettings::NoError)
            throw std::runtime_error("Could not save page settings.");
    });
}

bool ReaderDocument::ready(int page, int columns) const
{
    return page > 0 && page <= total && pages.contains(page) &&
           (columns == 1 || page == total || pages.contains(page + 1));
}

void ReaderDocument::choose(const QUrl &url)
{
    if (!url.isLocalFile()) return;
    const auto app = QCoreApplication::applicationFilePath();
    const auto failed = [this] {
        failure = "Could not launch Library Reader.";
        emit pagesChanged();
    };
    if (!jobs::submit(this,"library.reader.launch",jobs::Lane::Write,jobs::Priority::Foreground,
            [app,url,failed](std::stop_token) -> jobs::Delivery {
                if (!QProcess::startDetached(app,{"--reader",url.toLocalFile()})) return failed;
                return {};
            },{.onFailure=failed})) failed();
}

void ReaderDocument::search(const QString &term)
{
    if (pageBook()) return searchPdf(term);
    jobs::cancel(this,"library.reader.search");
    if (term.trimmed().isEmpty()) return emit found({});
    if (!jobs::submit(this,"library.reader.search",jobs::Lane::Cpu,jobs::Priority::Visible,
            [this,index=index,term](std::stop_token stop) {
                return [this,hits=index.search(term,stop)] { emit found(hits); };
            })) emit found({});
}

void ReaderDocument::repaginate(QSize page, QSize singlePage, int font, qreal pixelsPerUnit)
{
    if (fixed) return;
    openingSingle = singlePage.expandedTo(QSize(300,300));
    const PageLayout target{page.expandedTo(QSize(300,300)),std::clamp(font,13,31),pixelsPerUnit};
    if (target == wanted) return;
    wanted = target;
    if (path.isEmpty()) return;
    if (working) *stopped = true;
    if (wanted == previous.layout && !previous.index.pages.isEmpty()) {
        const int page = previous.index.pageAt(cursor);
        const int first = page - (page-1)%2;
        // If the reader moved meanwhile, reuse the index and fetch just
        // the missing pair. Keep the old spread visible until it arrives.
        if (previous.pages.contains(first) &&
            (first == previous.index.pages.size() || previous.pages.contains(first+1))) {
            std::swap(layout,previous.layout);
            std::swap(index,previous.index);
            const int visible = current - (current-1)%2;
            std::swap(pages,previous.pages);
            previous.pages.removeIf([visible](auto it) {
                return it.key() != visible && it.key() != visible+1;
            });
            total = index.pages.size();
            current = page;
            if (pending) pending = std::clamp(index.pageAt(pendingLocation),1,total);
            jobs::cancel(this,"library.reader.search");
            emit indexChanged();
        }
    }
    if (total && wanted == layout) preview = {};
    emit pagesChanged();
    prepare();
}

QVariantList ReaderDocument::marks() const
{
    auto list = annotations;
    for (auto &row : list) {
        auto mark = row.toMap();
        mark["page"] = index.pageAt(mark["location"].toString());
        row = mark;
    }
    if (pageBook())
        list.removeIf([](const QVariant &row) { return !row.toMap().value("page").toInt(); });
    return list;
}

void ReaderDocument::mark(int page, const QString &kind, const QString &body, const QString &existing)
{
    if (page < 1 || page > total || !available()) return;
    const auto key = !existing.isEmpty() ? existing : page == current ? cursor : index.location(page);
    const bool remove = body.isEmpty();
    annotations.removeIf([&](const QVariant &row) {
        auto item = row.toMap();
        return item["location"] == key && item["kind"] == kind;
    });
    if (!remove) annotations << QVariantMap{{"location",key},{"kind",kind},{"label",body}};
    emit indexChanged();
    if (!localState.isEmpty())
        return write([file=localState,list=annotations] { saveMarks(file,list); });
    write([root=root,libraryId=libraryId,id=fileId,key,kind,body,remove] {
        Catalog(root,Catalog::Access::Desktop,libraryId).setReaderMark(id,key,kind,body,remove);
    });
}

void ReaderDocument::previewRange(int first, int last)
{
    if (!pageBook()) return;
    previewFirst = std::max(1,first);
    previewLast = std::min({last,total,previewFirst+39});
    thumbnails.removeIf([this](auto it) { return it.key() < previewFirst || it.key() > previewLast; });
    prepare();
}

// Continuous scrolling changes render demand before the viewport rests.
// No cursor or reading timestamp is written for an intermediate page.
void ReaderDocument::visibleRange(int first, int last)
{
    if (!pageBook() || (first == visibleFirst && last == visibleLast)) return;
    visibleFirst = first;
    visibleLast = last;
    prepare();
}

void ReaderDocument::browse(int page)
{
    if (!pageBook() || pending || page < 1 || page > total || !warning.isEmpty()) return;
    browsing = page;
    prepare();
}

void ReaderDocument::jump(int page, const QString &location)
{
    if (page < 1 || page > total || previewing()) return;
    if (!warning.isEmpty()) return;
    browsing = 0;
    pending = page;
    pendingLocation = location.isEmpty() ? index.location(page) : location;
    emit pagesChanged();
    prepare();
}

void ReaderDocument::settle(int page)
{
    if (!warning.isEmpty() || !ready(page,1)) return;
    if (pageBook() && image(page).isNull()) {
        pendingLocation.clear();
        failure = "Cannot render this page. Try Open in… from the book menu.";
        emit pagesChanged();
        return;
    }
    browsing = 0;
    current = page;
    cursor = pendingLocation.isEmpty() ? index.location(current) : std::exchange(pendingLocation,{});
    const auto timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const auto point = passage(index,cursor,current);
    if (embeddedProgress && !localState.isEmpty()) {
        pendingExport = {};
        if (point.section > 0)
            pendingExport = [path=path,state=localState,point,timestamp] {
                saveEmbedded(path,state,point,timestamp);
            };
    }
    write([root=root,libraryId=libraryId,id=fileId,location=cursor,file=localState,timestamp,point,path=path] {
        ReadingPosition saved{location,timestamp};
        if (point.section > 0) {
            try { saved = portablePosition(path,point,location,timestamp); }
            catch (const std::exception &e) { qWarning("Saved a local cursor: %s",e.what()); }
        }
        if (!file.isEmpty()) {
            QSettings settings(file,QSettings::IniFormat);
            settings.setValue("location",saved.locator);
            settings.setValue("timestamp",saved.timestamp);
            settings.setValue("fallback",saved.fallback);
            settings.setValue("spinePath",saved.spinePath);
            settings.setValue("sectionHash",saved.sectionHash);
            settings.setValue("quoteBefore",saved.quoteBefore);
            settings.setValue("quoteAfter",saved.quoteAfter);
            settings.sync();
            if (settings.status() != QSettings::NoError) throw std::runtime_error("Could not save reader data.");
            return;
        }
        Catalog(root,Catalog::Access::Desktop,libraryId).saveLocation(id,saved);
    });
    emit pagesChanged();
    prepare();
}

void ReaderDocument::write(std::function<void()> task)
{
    // Local position, annotations and the final embedded export must commit
    // in reading order, even when a window closes during an earlier save.
    const auto failed = [this](const QString &reason) {
        failure = "Could not save the reading position. " + reason;
        emit pagesChanged();
    };
    const bool accepted = jobs::submit(this,"library.reader.save",jobs::Lane::Write,jobs::Priority::Foreground,
        [task=std::move(task),failed](std::stop_token) -> jobs::Delivery {
            try {
                task();
                return {};
            } catch (const std::exception &e) {
                const auto error = QString::fromUtf8(e.what());
                qWarning("Reader save failed: %s",e.what());
                return [failed,error] { failed(error); };
            }
        },{.resource="library.reader.state",.onFailure=[failed]{failed("Save interrupted.");}});
    if (!accepted) failed("The save queue is full.");
}

void ReaderDocument::prepare()
{
    if (waitingForSettings || working || !failure.isEmpty()) return;
    QList<int> request;
    const auto format = wanted;
    bool miniature = false;
    const bool initial = !total;
    if (total && !reflowing()) {
        const int target = pending ? pending : browsing ? browsing : current;
        const auto mode = pageBook() ? grouping : Paired;
        const int start = firstOf(target,mode);
        if (pending && spreadReady(target)) {
            const int jump = std::exchange(pending,0);
            settle(jump);
            return;
        }
        const int visible = firstOf(current,mode);
        const int behind = pageBook() && mode == Single ? 1 : 2;
        const int ahead = !pageBook() ? 5 : mode == Single ? 1 : 3;
        // Several short strips may fit on screen at once. Keep that demand
        // separate from the thumbnail rail and from the saved page. Limit
        // each side even for malformed documents with tiny row heights.
        const int low = std::max(visibleFirst,start-8);
        const int high = std::min(visibleLast,start+9);
        for (auto it = pages.begin(); it != pages.end();) {
            if ((it.key() < start - behind || it.key() > start + ahead) &&
                (it.key() < low || it.key() > high) &&
                it.key() != visible && it.key() != visible+1) it = pages.erase(it);
            else ++it;
        }
        for (int delta : {0,1,2,3,-2,-1,4,5}) {
            if (delta < -behind || delta > ahead) continue;
            const int number = start + delta;
            if (number >= 1 && number <= total && !pages.contains(number)) request << number;
            if (request.size() == (pending ? 2 : 4)) break;
        }
        if (request.isEmpty() && low > 0 && high <= total)
            for (int i=low; i<=high && request.size()<2; ++i)
                if (!pages.contains(i)) request << i;
        if (request.isEmpty() && pageBook() && previewLast >= previewFirst && previewFirst > 0) {
            // Share the same open document. A new visible page can preempt
            // the strip after at most two small raster requests.
            for (int i=previewFirst; i<=previewLast && request.size()<2; ++i)
                if (!thumbnails.contains(i)) request << i;
            miniature = !request.isEmpty();
        }
        if (request.isEmpty()) return;
    }
    ReadingIndex reuse;
    if (reflowing()) {
        if (wanted.sameFlow(layout)) reuse = index;
        else if (wanted.sameFlow(previous.layout)) reuse = previous.index;
    }
    if (!reuse.pages.isEmpty()) {
        const int target = std::clamp(reuse.pageAt(cursor),1,int(reuse.pages.size()));
        const int first = target - (target-1)%2;
        request << first;
        if (first < reuse.pages.size()) request << first+1;
    }
    working = true;
    stopped = std::make_shared<std::atomic_bool>(false);
    auto *job = new QFutureWatcher<Batch>(this);
    connect(job,&QFutureWatcher<Batch>::resultReadyAt,this,[this,job](int i) {
        if (*stopped) return;
        const auto batch = job->resultAt(i);
        if (batch.preview) {
            preview = {batch.resume,batch.pages};
            emit pagesChanged();
        }
    });
    connect(job,&QFutureWatcher<Batch>::finished,this,[this,job,format,initial,miniature,request] {
        job->deleteLater();
        working = false;
        if (*stopped || format != wanted) return prepare();
        preview = {};
        const auto batch = job->resultAt(job->future().resultCount()-1);
        if (miniature) {
            for (int page : request)
                if (page >= previewFirst && page <= previewLast) thumbnails.insert(page,batch.pages.value(page));
            emit thumbnailsChanged();
            return prepare();
        }
        if (!batch.error.isEmpty()) failure = batch.error;
        if (failure.isEmpty()) {
            if (batch.total) {
                if (!initial) {
                    const int first = current - (current-1)%2;
                    previous = {layout,std::move(index),{}};
                    for (int page : {first,first+1})
                        if (pages.contains(page)) previous.pages.insert(page,pages.value(page));
                }
                pages.clear();
                if (initial) wanted = batch.layout;
                layout = wanted;
                index = batch.index;
                jobs::cancel(this,"library.reader.search");
                if (initial) {
                    annotations = batch.marks;
                    viewFile = batch.viewFile;
                    if (pageBook()) {
                        overrides = batch.view;
                        point = batch.point;
                        resolveView();
                    }
                    localState = batch.localState;
                    embeddedProgress = batch.embeddedProgress;
                    warning = batch.warning;
                    if (!batch.managed.root.isEmpty()) {
                        root = batch.managed.root;
                        libraryId = batch.managed.libraryId;
                        fileId = batch.managed.fileId;
                    }
                    bookTitle = batch.title;
                    bookAuthor = batch.author;
                    rtl = batch.rtl;
                    single = batch.single;
                    fixed = batch.fixed;
                }
                if (!batch.upgrade.locator.isEmpty() && !batch.managed.root.isEmpty()) {
                    // Conversion is opportunistic. A failed conversion cannot stop
                    // reading, advance the clock or overwrite a concurrent save.
                    auto location = batch.cursor;
                    if (location.startsWith("text-v1:"))
                        location = batch.index.location(batch.resume,location.section(':',1,1).toInt()-batch.index.starts[batch.resume-1]);
                    const auto point = passage(batch.index,location,batch.resume);
                    if (point.section) {
                        write([managed=batch.managed,path=path,point,location,old=batch.upgrade] {
                            try {
                                const auto saved = portablePosition(path,point,location,old.timestamp);
                                if (!saved.fallback.isEmpty())
                                    Catalog(managed.root,Catalog::Access::Desktop,managed.libraryId)
                                        .upgradeLocation(managed.fileId,old,saved);
                            } catch (const std::exception &e) {
                                qWarning("Kept the original reading position: %s",e.what());
                            }
                        });
                    }
                }
                total = batch.total;
                current = std::clamp(batch.resume,1,total);
                cursor = batch.cursor.isEmpty() ? index.location(current) : batch.cursor;
                if (pending) pending = std::clamp(index.pageAt(pendingLocation),1,total);
                emit indexChanged();
            }
            if (pageBook()) {
                for (auto it=batch.pages.cbegin(); it!=batch.pages.cend(); ++it)
                    if (!it.value().isNull()) aspects.insert(it.key(),qreal(it->width())/it->height());
                hotspots.insert(batch.links);
                margins.insert(batch.margins);
                hotspots.removeIf([&](auto it) { return !pages.contains(it.key()) && !batch.pages.contains(it.key()); });
            }
            pages.insert(batch.pages);
        }
        emit pagesChanged();
        if (!announced && available() && failure.isEmpty()) {
            announced = true;
            emit opened();
        }
        prepare();
    });
    if (!worker) worker = ReaderRenderer::create();
    QPromise<Batch> promise;
    job->setFuture(promise.future());
    const auto configured = initial && root.isEmpty() ? reliquary::Settings().value("lastLibrary").toString() : QString{};
    const auto known = configured.isEmpty() ? QStringList{} : reliquary::Settings().keys("shelf/knownWorks/");
    const auto config = initial ? reliquary::Settings().fileName() : QString{};
    QMetaObject::invokeMethod(worker,[worker = worker,updates = std::move(promise),configured,known,config,
                                      path = path,request,miniature,stop = stopped,root = root,
                                      libraryId = libraryId,id = fileId,format,initial,cursor = cursor,reuse,singlePage = openingSingle]() mutable {
        updates.start();
        const auto finish = qScopeGuard([&] { updates.finish(); });
        if (*stop) return;
        try {
            QList<ReadingPosition> positions;
            if (!cursor.isEmpty()) positions.append(ReadingPosition{cursor,{}});
            QVariantList marks;
            QString local, state;
            ManagedFile managed{root,libraryId,id};
            if (initial && root.isEmpty()) managed = recognizeManagedFile(path,configured,known);
            if (initial && !managed.root.isEmpty()) {
                Catalog db(managed.root,Catalog::Access::ReadOnly,managed.libraryId);
                const auto expected = db.filePath(managed.fileId);
                if (expected.isEmpty() || expected != (root.isEmpty() ? QFileInfo(path).canonicalFilePath() : path))
                    throw std::runtime_error("The book has moved or been replaced.");
                positions = db.readingPositions(managed.fileId);
                marks = db.readerMarks(managed.fileId);
            }
            if (initial && managed.root.isEmpty()) {
                const auto ext = QFileInfo(path).suffix().toLower();
                if (!format.pageOnly && ext != "epub" && ext != "fb2" && ext != "mobi" && ext != "prc")
                    throw std::runtime_error("Choose an EPUB, FB2, MOBI, CBZ or PDF book.");
            }
            if (initial && (managed.root.isEmpty() || format.pageOnly)) {
                if (config.isEmpty()) throw std::runtime_error("Cannot locate the reader settings.");
                state = looseState(path,QFileInfo(config).absolutePath()+"/reader",*stop);
                if (*stop) return;
            }
            if (initial && managed.root.isEmpty()) {
                local = state;
                QSettings settings(local,QSettings::IniFormat);
                const auto locator = settings.value("location").toString();
                if (!locator.isEmpty())
                    positions.append(ReadingPosition{locator,settings.value("timestamp").toString(),
                        settings.value("fallback").toString(),settings.value("spinePath").toString(),
                        settings.value("sectionHash").toByteArray(),"local",
                        settings.value("quoteBefore").toString(),settings.value("quoteAfter").toString()});
                marks = settings.value("marks").toList();
            }
            auto raster = format;
            if (miniature) raster.size = {132,174};
            auto batch = *stop ? Batch{} : render(*worker,path,request,*stop,std::move(positions),raster,singlePage,initial,
                                                 updates,QFileInfo(state).completeBaseName());
            if (initial && format.pageOnly && !*stop) {
                batch.viewFile = state;
                QSettings saved(state,QSettings::IniFormat);
                batch.view = saved.value("pageView").toMap();
                batch.point = saved.value("viewport").toMap();
                if (!batch.warning.isEmpty() || batch.point.value("page").toInt() != batch.resume)
                    batch.point.clear();
            }
            if (format.pageOnly && !miniature) {
                for (auto it=batch.pages.cbegin(); it!=batch.pages.cend(); ++it) {
                    if (it->isNull() || *stop) continue;
                    batch.margins.insert(it.key(),paperBounds(*it));
                    if (path.endsWith(".pdf",Qt::CaseInsensitive)) {
                        try { batch.links.insert(it.key(),worker->links(it.key(),*stop)); }
                        catch (const std::exception &) {} // A bad link must not hide a readable page.
                    }
                }
            }
            if (!reuse.pages.isEmpty()) {
                batch.index = reuse;
                batch.total = reuse.pages.size();
                batch.resume = reuse.pageAt(cursor);
                batch.cursor = cursor;
            }
            batch.marks = marks;
            batch.localState = local;
            batch.managed = managed;
            updates.addResult(std::move(batch));
        } catch (const std::exception &e) {
            if (*stop) return;
            Batch batch;
            batch.error = QString::fromUtf8(e.what());
            updates.addResult(std::move(batch));
        }
    },Qt::QueuedConnection);
}

void ReaderLeaf::setDocument(ReaderDocument *value)
{
    if (book == value) return;
    if (book) disconnect(book,nullptr,this,nullptr);
    book = value;
    if (book) {
        connect(book,&ReaderDocument::pagesChanged,this,[this] { if (!small) refresh(); });
        connect(book,&ReaderDocument::thumbnailsChanged,this,[this] { if (small) refresh(); });
    }
    refresh();
    emit documentChanged();
}

void ReaderLeaf::setNumber(int value)
{
    if (value == page) return;
    page = value;
    refresh();
    emit numberChanged();
}

qreal ReaderLeaf::aspect() const
{
    if (book && !small && book->pageBook()) return book->aspects.value(page,0.72);
    return sheet.isNull() ? 1.0 : qreal(sheet.width())/sheet.height();
}

void ReaderLeaf::detail(QRectF region, QSize pixels)
{
    if (refining) *refining = true;
    if (!sheet.isNull()) {
        sheet = {};
        dirty = true;
        emit aspectChanged();
        update();
    }
    if (!book || !book->worker || !region.isValid() || pixels.isEmpty() ||
        page < 1 || page > book->count()) return;
    refining = std::make_shared<std::atomic_bool>(false);
    auto *job = new QFutureWatcher<QImage>(this);
    connect(job,&QFutureWatcher<QImage>::finished,this,[this,job,cancel=refining] {
        job->deleteLater();
        if (*cancel) return;
        sheet = job->result();
        dirty = true;
        emit aspectChanged();
        update();
    });
    QPromise<QImage> promise;
    job->setFuture(promise.future());
    auto *worker = book->worker;
    QMetaObject::invokeMethod(worker,[worker,result=std::move(promise),page=page,region,pixels,cancel=refining]() mutable {
        result.start();
        QImage image;
        try {
            const std::atomic_bool running = false;
            if (!*cancel) image = worker->detail(page,region,pixels,running);
        } catch (const std::exception &) {} // Retain the base image.
        result.addResult(image);
        result.finish();
    },Qt::QueuedConnection);
}

void ReaderLeaf::refresh()
{
    fixedSheet = book && book->pageBook();
    if (patch || refining) return;
    const QImage next = !book ? QImage{} : small ? book->thumbnail(page) : book->image(page);
    if (sheet.cacheKey() == next.cacheKey()) return;
    sheet = next;
    emit aspectChanged();
    dirty = true;
    update();
}

QSGNode *ReaderLeaf::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(old);
    if (sheet.isNull() || dirty) {
        delete node;
        node = nullptr;
        dirty = false;
    }
    if (sheet.isNull()) return nullptr;
    if (!node) {
        QImage displayed = sheet;
        if (tone) {
            // Flatten transparent PDF paper before applying a display-only
            // color mode. Leave the cached original and controls untouched.
            displayed = QImage(sheet.size(),QImage::Format_RGB32);
            displayed.fill(Qt::white);
            QPainter(&displayed).drawImage(0,0,sheet);
            if (tone == 1) displayed.invertPixels();
            else displayed = displayed.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_RGB32);
        }
        auto *texture = window()->createTextureFromImage(displayed);
        if (!texture) return nullptr;
        node = new QSGSimpleTextureNode;
        node->setTexture(texture);
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }
    // The two axes can differ by a fraction of a logical pixel when the
    // enclosing spread is rounded to physical pixels. Don't letterbox that
    // fraction back into the text. Still fit old pages while resizing.
    auto size = QSizeF(sheet.size()).scaled(boundingRect().size(),Qt::KeepAspectRatio);
    if (fixedSheet || (width()-size.width() < 1 && height()-size.height() < 1))
        size = boundingRect().size();
    node->setRect(QRectF((width()-size.width())/2,(height()-size.height())/2,size.width(),size.height()));
    return node;
}
