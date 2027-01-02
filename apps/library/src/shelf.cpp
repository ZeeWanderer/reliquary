#include "shelf.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QFile>
#include <QCoreApplication>
#include <QFileSystemWatcher>
#include <QThread>
#include <QProcess>
#include <QStandardPaths>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <optional>
#include <stop_token>
#include <utility>

import library.covers;
import library.rendering;
import reliquary.jobs;
import reliquary.settings;

namespace jobs = reliquary::jobs;

static QString shelfError(const std::exception &error)
{
    if (dynamic_cast<const Catalog::Busy *>(&error))
        return "The library is busy. Try again in a moment.";
    return QString::fromUtf8(error.what());
}

// Watch registration and removal can wait on the mount. Share an event
// thread across shelves, with lifetime independent of any particular view.
class WatchThread final : public QThread {
public:
    WatchThread() : QThread(qApp) { start(); }
    ~WatchThread() override { quit(); wait(); }
};

class CatalogWatch final : public QObject {
    Q_OBJECT
public:
    explicit CatalogWatch(Shelf *owner)
    {
        static auto *thread = new WatchThread;
        moveToThread(thread);
        connect(owner,&QObject::destroyed,this,&QObject::deleteLater);
        connect(thread,&QThread::finished,this,&QObject::deleteLater);
        connect(this,&CatalogWatch::changed,owner,&Shelf::requestRefresh);
    }

    void observe(const QString &folder)
    {
        QMetaObject::invokeMethod(this,[this,path=QDir(folder).filePath("catalog.sqlite")] {
            if (!watcher) {
                watcher = new QFileSystemWatcher(this);
                connect(watcher,&QFileSystemWatcher::fileChanged,this,&CatalogWatch::changed);
            }
            if (watcher->files().contains(path)) return;
            if (!watcher->files().isEmpty()) watcher->removePaths(watcher->files());
            watcher->addPath(path);
            // Reconcile any commit between the snapshot and arming the watch.
            emit changed();
        });
    }
signals:
    void changed();
private:
    QFileSystemWatcher *watcher = nullptr;
};

struct Shelf::Index {
    static constexpr qsizetype inlineLimit = 128;
    struct Row { QString section; qsizetype offset; };
    struct Matches {
        QString query;
        QVariantList rows;
        QHash<QString,qsizetype> offsets;
    } matches;
    QHash<QString,QVariantList> pages;
    QHash<QString,Row> positions;
    QHash<QString,QString> works;
    QHash<QString,QStringList> terms;
    QStringList order;
    QSet<QString> read;

    void build(const QList<Book> &books, bool partial, std::stop_token stop)
    {
        // The preferred edition supplies the tile. Every edition remains
        // searchable by original filename, in stable catalog order.
        for (const auto &book : books) {
            if (stop.stop_requested()) return;
            const auto &id = book.workId;
            works.insert(book.fileId,id);
            if (!book.locator.isEmpty()) read.insert(id);
            if (positions.contains(id)) {
                terms[id].append(book.originalPath);
                continue;
            }
            auto &page = pages[book.section];
            positions.insert(id,{book.section,page.size()});
            order.append(id);
            terms.insert(id,{book.title,book.author,book.section,book.series,book.tags,book.originalPath});
            page.append(QVariantMap{{"title",book.title},{"author",book.author},{"fileId",book.fileId},
                                    {"workId",id},{"revision",book.revision},{"section",book.section},
                                    {"coverKey",book.coverKey},{"customCover",book.customCover},
                                    {"lookupId",book.lookupId},{"series",book.series},{"sequence",book.sequence},
                                    {"epub",book.path.endsWith(".epub",Qt::CaseInsensitive)},
                                    {"pending",partial && book.path.isEmpty()},
                                    {"available",!book.path.isEmpty()},{"isNew",false}});
        }
    }

    QVariant tile(const QString &work) const
    {
        const auto row = positions.value(work);
        return pages.value(row.section).value(row.offset);
    }

    void mark(const QString &work, bool fresh)
    {
        const auto row = positions.value(work);
        auto &value = pages[row.section][row.offset];
        auto entry = value.toMap();
        entry.insert("isNew",fresh);
        value = entry;
        const auto hit = matches.offsets.constFind(work);
        if (hit != matches.offsets.cend()) matches.rows[*hit] = value;
    }

    Matches matching(const QString &query, std::stop_token stop) const
    {
        Matches result;
        if (query.isEmpty()) return result;
        result.query = query;
        for (const auto &id : order) {
            if (stop.stop_requested()) return {};
            if (std::ranges::any_of(terms.value(id),[&](const QString &value) {
                return value.contains(query,Qt::CaseInsensitive);
            })) {
                result.offsets.insert(id,result.rows.size());
                result.rows.append(tile(id));
            }
        }
        return result;
    }
};

Shelf::Shelf(Covers *covers) : covers(covers), index(std::make_shared<Index>()), updates(new CatalogWatch(this))
{
    // SQLite uses a rollback journal. Coalesce database writes until the
    // transaction has settled, including changes from a separate MCP client.
    debounce.setSingleShot(true);
    connect(&debounce,&QTimer::timeout,this,[this] {
        if (loading || refreshing || folder.isEmpty()) return;
        refreshPending = false;
        load(folder,false,{},{},true);
    });
    // Notifications can be dropped, especially on mounted storage. Only
    // materialize a shelf when its generation actually changed.
    recheck.setTimerType(Qt::VeryCoarseTimer);
    recheck.setInterval(5000);
    connect(&recheck,&QTimer::timeout,this,&Shelf::requestRefresh);
}

void Shelf::viewport(QStringList visible, QStringList ahead, QSize box, int columns, int firstRow)
{
    if (incomplete && firstRow > 0) {
        if (remainder && debounce.isActive()) debounce.start(0);
        else jobs::prioritize(this,"library.catalog",jobs::Priority::Visible);
    }
    covers->viewport(std::move(visible),std::move(ahead),box,columns,firstRow);
}

void Shelf::requestRefresh()
{
    if (folder.isEmpty()) return;
    refreshPending = true;
    // The first event sets a deadline. Ongoing writes must not postpone it.
    if (!loading && !refreshing && !debounce.isActive()) debounce.start(180);
}

QStringList Shelf::collections() const
{
    QStringList names;
    for (const auto &section : sections)
        names.append(section.name);
    return names;
}

void Shelf::updateNewBooks()
{
    // Existing libraries have no acquisition date. Establish a baseline only
    // on a first visit, without synthesizing reading positions.
    reliquary::Settings settings;
    const QString key = "shelf/knownWorks/" + libraryId;
    newBooks.clear();
    if (!settings.contains(key)) {
        settings.setValue(key,index->order);
        return;
    }
    const auto ids = settings.value(key).toStringList();
    QSet<QString> known(ids.begin(),ids.end());
    known.unite(index->read);
    for (const auto &id : std::as_const(index->order)) {
        if (known.contains(id)) continue;
        newBooks.insert(id);
        index->mark(id,true);
    }
    if (known.size() != ids.size()) settings.setValue(key,known.values());
}

QVariantList Shelf::entriesFor(const QString &section) const
{
    return search.isEmpty() ? index->pages.value(section) : index->matches.rows;
}

void Shelf::projectFilter()
{
    jobs::cancel(this,"library.shelf.search");
    searchPending = false;
    if (index->matches.query == search) return;
    index->matches = {};
    if (search.isEmpty()) return;
    if (index->order.size() <= Index::inlineLimit) {
        index->matches = index->matching(search,{});
        return;
    }
    const auto deliver = [this](Index::Matches rows) {
        searchPending = false;
        index->matches = std::move(rows);
        emit changed();
    };
    searchPending = jobs::submit(this,"library.shelf.search",jobs::Lane::Cpu,jobs::Priority::Visible,
            [data=*index,query=search,deliver](std::stop_token token) {
                auto rows = data.matching(query,token);
                return [deliver,rows=std::move(rows)]() mutable { deliver(std::move(rows)); };
            });
    if (!searchPending) emit problem("The library is busy. Try searching again in a moment.");
}

void Shelf::publishRefresh(const std::shared_ptr<Index> &next, quint64 serial, const std::function<void()> &apply)
{
    if (serial != loadSerial) return;
    // A catalog read can outlast a change of query. Keep the current grid
    // usable while matching the replacement against the latest text.
    if (next->order.size() > Index::inlineLimit && !search.isEmpty() && next->matches.query != search) {
        if (jobs::submit(this,"library.catalog",jobs::Lane::Cpu,jobs::Priority::Visible,
                [this,next,query=search,serial,apply](std::stop_token stop) {
                    next->matches = next->matching(query,stop);
                    return [this,next,serial,apply] { publishRefresh(next,serial,apply); };
                })) return;
        refreshing = false;
        requestRefresh();
        return;
    }
    apply();
}

void Shelf::filter(const QString &section, const QString &query)
{
    if (selected == section && search == query)
        return;
    if (section != selected) {
        const auto row = std::ranges::find(sections, section, &Collection::name);
        if (row == sections.end())
            return;
        reliquary::Settings().setValue("shelf/collection/" + libraryId, row->id);
    }
    selected = section;
    search = query;
    if (incomplete) jobs::prioritize(this,"library.catalog",jobs::Priority::Visible);
    projectFilter();
    emit changed();
}

void Shelf::open(const QUrl &directory)
{
    if (directory.isLocalFile())
        load(directory.toLocalFile(), false);
    else
        emit problem("Choose a local library folder.");
}

void Shelf::create(const QUrl &directory, const QString &name)
{
    auto leaf = name.trimmed();
    if (!directory.isLocalFile() || leaf.isEmpty() || leaf.contains('/') || (leaf.startsWith('.') && leaf != ".library")) {
        emit problem("Choose a local parent folder and a valid library name.");
        return;
    }
    if (!leaf.endsWith(".library"))
        leaf += ".library";
    load(QDir(directory.toLocalFile()).filePath(leaf), true);
}

void Shelf::add(const QList<QUrl> &files, const QString &section, bool checkIsbn)
{
    if (!folder.isEmpty() && !files.isEmpty())
        load(folder, false, files, section, false, {}, checkIsbn && files.size() == 1);
}

void Shelf::patch(const QString &tool, QJsonObject arguments)
{
    arguments["library_id"] = libraryId;
    const auto art = editor.selected();
    load(folder, false, {}, {}, false, [path = folder, tool, arguments, art](Catalog &) mutable {
        Curation client(path, false);
        client.stage(art);
        const auto preview = client.call(tool, arguments);
        arguments["preview_token"] = preview["preview_token"];
        arguments["request_id"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
        client.call(tool, arguments);
    });
}

void Shelf::saveCollection(const QString &original, const QString &name, qint64 snapshot)
{
    if (snapshot != generation) {
        emit problem("The library changed. Review the collections and try again.");
        return;
    }
    QJsonObject arguments{{"expected_revision", snapshot}, {"patch", QJsonObject{{"name",name}}}};
    if (!original.isEmpty()) {
        for (const auto &section : sections) {
            if (section.name == original) {
                arguments["section_id"] = section.id;
                arguments["expected_revision"] = section.revision;
                break;
            }
        }
        if (!arguments.contains("section_id")) {
            emit problem("That collection no longer exists.");
            return;
        }
    }
    patch("manage_collections", arguments);
}

void Shelf::move(const QStringList &works, const QString &destination, qint64 snapshot)
{
    if (works.isEmpty())
        return;
    for (const auto &section : sections) {
        if (section.name == destination && snapshot == generation) {
            load(folder, false, {}, {}, false, [works,id = section.id,snapshot](Catalog &catalog) {
                catalog.moveWorks(works, id, snapshot);
            });
            return;
        }
    }
    emit problem("The library changed. Review the destination and try again.");
}

void Shelf::reorderWork(const QString &work, const QString &target, qint64 snapshot)
{
    if (work == target || !search.isEmpty() || folder.isEmpty())
        return;
    load(folder, false, {}, {}, false, [work,target,snapshot](Catalog &catalog) {
        catalog.reorderWork(work,target,snapshot);
    });
}

void Shelf::shiftCollection(const QString &name, int offset, qint64 snapshot)
{
    load(folder, false, {}, {}, false, [name,offset,snapshot](Catalog &catalog) {
        catalog.shiftCollection(name,offset,snapshot);
    });
}

void Shelf::editBook(const QString &work, qint64 revision, const QVariantMap &changes)
{
    patch("update_metadata", {{"work_id",work}, {"expected_revision",revision},
                              {"patch",QJsonObject::fromVariantMap(changes)}});
}

void Shelf::load(QString path, bool create, QList<QUrl> files, QString section, bool refresh, Edit edit, bool checkIsbn)
{
    if (loading)
        return;
    // An explicit open or import can supersede a background read. A refresh
    // should neither disable the UI nor consume a user's request silently.
    const auto serial = ++loadSerial;
    refreshing = refresh;
    if (!refresh) {
        loading = true;
        emit busyChanged();
    }
    struct Result {
        QString id;
        QString imported;
        QString isbn;
        std::optional<Catalog::Snapshot> snapshot;
        std::shared_ptr<Catalog::Snapshot> remainder;
        Covers::Sources sources;
        std::shared_ptr<Index> index = std::make_shared<Index>();
        QStringList errors;
        bool retryRefresh = false;
    };
    const QString expected = files.isEmpty() && !refresh && !edit ? QString{} : libraryId;
    // A superseded tail must never leave a partial shelf looking current.
    const auto previous = incomplete ? -1 : generation;
    const auto tail = refresh ? std::exchange(remainder,{}) : nullptr;
    const bool opening = !refresh && !create && !edit && files.isEmpty();
    QHash<QString,QString> preferences;
    if (opening) {
        const reliquary::Settings settings;
        for (const auto &key : settings.keys("shelf/collection/"))
            preferences.insert(key,settings.value(key).toString());
    }
    const auto data = std::make_shared<Result>();
    const auto apply = [this,data,path,refresh,serial,opening,editing=bool(edit)] {
        auto &result = *data;
        if (serial != loadSerial)
            return;
        refreshing = false;
        if (result.retryRefresh) {
            // A progress commit can outlast SQLite's busy timeout. Keep the
            // last snapshot and coalesce new notifications into one retry.
            refreshPending = true;
            debounce.start(1000);
            return;
        }
        if (refresh && result.snapshot) emit aboutToRefresh();
        if (result.snapshot) {
            const QString key = "shelf/collection/" + result.id;
            const auto current = std::ranges::find(sections, selected, &Collection::name);
            const auto retained = libraryId == result.id && current != sections.end()
                ? current->id : reliquary::Settings().value(key).toString();
            sections = std::move(result.snapshot->sections);
            generation = result.snapshot->generation;
            folder = path;
            libraryId = result.id;
            // The job retires the old projection off-thread.
            index.swap(result.index);
            remainder = std::move(result.remainder);
            incomplete = bool(remainder);
            // An existing curated library can have an empty Books shelf.
            // On first open show its first populated collection.
            const auto active = std::ranges::find(sections, retained, &Collection::id);
            selected = active != sections.end() ? active->name
                : index->order.isEmpty() ? sections.first().name : index->positions.value(index->order.first()).section;
            if (!result.imported.isEmpty()) {
                const auto added = index->works.value(result.imported);
                if (!added.isEmpty()) {
                    selected = index->positions.value(added).section;
                    const auto target = std::ranges::find(sections, selected, &Collection::name);
                    if (target != sections.end())
                        reliquary::Settings().setValue(key, target->id);
                }
            }
            updateNewBooks();
            projectFilter();
            covers->install(std::move(result.sources));
            if (!refresh && !editing) {
                updates->observe(folder);
                if (opening) {
                    // Instructions are maintenance. A read-only folder can
                    // still open, and the first shelf never waits on a write.
                    jobs::submit(this,"library.instructions",jobs::Lane::Io,jobs::Priority::Idle,
                        [path,id=result.id](std::stop_token stop) -> jobs::Delivery {
                            try {
                                if (!stop.stop_requested())
                                    Catalog(path,Catalog::Access::ReadOnly,id).refreshInstructions();
                            } catch (const std::exception &e) { qWarning("%s",e.what()); }
                            return {};
                        });
                }
                recheck.start();
                refreshError.clear();
                reliquary::Settings().setValue("lastLibrary", folder);
                if (opening && !reliquary::settingsLoaded()) {
                    reliquary::settingsReady(this,[this,id=libraryId,key] {
                        if (libraryId!=id) return;
                        // Earlier edits already override the incoming preference.
                        const auto saved=reliquary::Settings().value(key).toString();
                        const auto row=std::ranges::find(sections,saved,&Collection::id);
                        if (row!=sections.end()) filter(row->name,search);
                    });
                }
            }
        }
        if (loading) {
            loading = false;
            emit busyChanged();
        }
        if (result.snapshot) {
            emit changed();
            if (refresh) emit refreshed();
            if (editing)
                emit edited();
            if (!result.isbn.isEmpty() && !result.imported.isEmpty()) {
                const auto entry = index->tile(index->works.value(result.imported)).toMap();
                if (entry["fileId"] == result.imported) emit imported(entry,result.isbn);
            }
        }
        // A rejected edit may have superseded a read of the winning edit.
        if (remainder || refreshPending || (!refresh && !result.snapshot)) requestRefresh();
        const auto message = result.errors.join('\n');
        if (!refresh || message != refreshError) {
            if (refresh) refreshError = message;
            if (!message.isEmpty()) emit problem(message);
        }
    };
    const auto read = [=](std::stop_token stop) -> jobs::Delivery {
        auto &result = *data;
        try {
            if (tail) tail->resolve(stop);
            if (stop.stop_requested()) return {};
            if (create)
                Catalog::create(path);
            Catalog catalog(path, refresh ? Catalog::Access::ReadOnly : Catalog::Access::Desktop, expected);
            if (edit)
                edit(catalog);
            // Each import goes to the front. Reverse the batch to preserve
            // the file picker's order, including after partial failures.
            for (auto it = files.crbegin(); it != files.crend(); ++it) {
                try {
                    result.imported = catalog.importFile({it->toLocalFile(), section},checkIsbn ? &result.isbn : nullptr);
                } catch (const std::exception &e) {
                    result.errors.prepend(it->fileName() + " — " + shelfError(e));
                }
            }
            result.id = catalog.id();
            if (stop.stop_requested()) return {};
            if (tail && catalog.generation() == tail->generation)
                result.snapshot = std::move(*tail);
            else
                result.snapshot = catalog.snapshot(refresh ? previous : -1,true);
            if (result.snapshot && !stop.stop_requested()) {
                // Keep the first checks local to the retained collection.
                // The next pass reuses the exact SQL rows unless a newer
                // generation has committed while the files were inspected.
                const auto sectionId = preferences.value("shelf/collection/" + result.id);
                result.snapshot->resolve(stop,opening ? 64 : 0,sectionId);
                if (result.snapshot->incomplete())
                    result.remainder = std::make_shared<Catalog::Snapshot>(*result.snapshot);
                if (!stop.stop_requested())
                    result.sources = Covers::prepareSources(path,result.snapshot->books);
            }
        } catch (const Catalog::Busy &e) {
            if (refresh) result.retryRefresh = true;
            else result.errors.append(shelfError(e));
        } catch (const std::exception &e) {
            result.errors.append(QString::fromUtf8(e.what()));
        }
        return {};
    };
    const auto project = [this,data,apply,query=search,refresh,serial](std::stop_token stop) -> jobs::Delivery {
        if (data->snapshot && !stop.stop_requested()) {
            data->index->build(data->snapshot->books,data->snapshot->incomplete(),stop);
            data->snapshot->books.clear();
            // Swap a filtered snapshot in one notification. Publishing an
            // empty grid first would discard selection and the scroll anchor.
            data->index->matches = data->index->matching(query,stop);
        }
        if (refresh && data->snapshot)
            return [this,data,serial,apply] { publishRefresh(data->index,serial,apply); };
        return apply;
    };
    const jobs::Options options{.resource=path,.onFailure=[data,apply] {
        data->snapshot.reset();
        data->errors.append("Library operation interrupted. Check the catalogue.");
        apply();
    }};
    bool accepted;
    if (refresh || opening) {
        accepted = jobs::submitGraph(this,"library.catalog",
            refresh ? jobs::Priority::Prefetch : jobs::Priority::Foreground,
            {{"library.catalog.read",jobs::Lane::Io,{},read},
             {"library.catalog.tiles",jobs::Lane::Cpu,{0},project}},
            options);
    } else {
        // A mutation owns the catalog until its post-commit snapshot is
        // complete. A later refresh must not supersede an accepted edit.
        jobs::cancel(this,"library.catalog");
        accepted = jobs::submit(this,"library.catalog.edit",jobs::Lane::Write,jobs::Priority::Foreground,
            [read,project](std::stop_token stop) {
                read(stop);
                return project(stop);
            },options);
    }
    if (!accepted) {
        data->retryRefresh = refresh;
        if (!refresh) data->errors.append("The library is busy. Try again in a moment.");
        apply();
    }
}

static bool openCalibreViewer(const QString &path)
{
#ifdef Q_OS_LINUX
    // Calibre keys its external annotations by filename. Give the viewer the
    // stable managed path, without a file URL or a portal document alias.
    if (path.endsWith(".epub", Qt::CaseInsensitive)) {
        const auto flatpak = QStandardPaths::findExecutable("flatpak");
        const QString desktop = "com.calibre_ebook.calibre.ebook-viewer.desktop";
        if (!flatpak.isEmpty() &&
            (!QStandardPaths::locate(QStandardPaths::ApplicationsLocation, desktop).isEmpty() ||
             QFile::exists("/var/lib/flatpak/exports/share/applications/" + desktop) ||
             QFile::exists(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                           + "/flatpak/exports/share/applications/" + desktop))) {
            if (QProcess::startDetached(flatpak, {"run", "--command=ebook-viewer",
                                                 "com.calibre_ebook.calibre", path}))
                return true;
        }
        const auto viewer = QStandardPaths::findExecutable("ebook-viewer");
        if (!viewer.isEmpty() && QProcess::startDetached(viewer, {path}))
            return true;
    }
#endif
    return false;
}

// The portal may send Response before its method reply reaches us. Subscribe
// using the prescribed handle_token path first, then support older portals
// that assigned their own request path.
class ReaderChooser : public QObject {
    Q_OBJECT
public:
    ReaderChooser(Shelf *owner, const QString &fileId)
        : QObject(owner), shelf(owner), id(fileId), library(owner->identity()) {}

    void show(const QDBusUnixFileDescriptor &fd, bool writable)
    {
        const QString token = "library_" + QUuid::createUuid().toString(QUuid::Id128);
        const QString sender = bus.baseService().mid(1).replace('.','_');
        if (!bus.isConnected() || !subscribe("/org/freedesktop/portal/desktop/request/"+sender+"/"+token))
            return failed();
        auto message = QDBusMessage::createMethodCall(service,"/org/freedesktop/portal/desktop",
                                                       "org.freedesktop.portal.OpenURI","OpenFile");
        message << QString{} << QVariant::fromValue(fd)
                << QVariantMap{{"ask",true},{"writable",writable},{"handle_token",token}};
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message),this);
        connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,watcher] {
            QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            watcher->deleteLater();
            if (reply.isError() || (reply.value().path() != request && !subscribe(reply.value().path())))
                failed();
        });
    }

private slots:
    void response(uint status, const QVariantMap &)
    {
        if (status == 0 && shelf->identity() == library) shelf->markOpened(id);
        if (status > 1) return failed();
        deleteLater();
    }
private:
    bool subscribe(const QString &path)
    {
        if (!request.isEmpty())
            bus.disconnect(service,request,interface,"Response",this,SLOT(response(uint,QVariantMap)));
        request = path;
        return bus.connect(service,path,interface,"Response",this,SLOT(response(uint,QVariantMap)));
    }
    void failed()
    {
        if (shelf->identity() == library) emit shelf->problem("Could not open the KDE application chooser.");
        deleteLater();
    }
    Shelf *shelf;
    QString id, library, request;
    const QString service = "org.freedesktop.portal.Desktop";
    const QString interface = "org.freedesktop.portal.Request";
    QDBusConnection bus = QDBusConnection::sessionBus();
};

void Shelf::launch(const QString &fileId) { dispatch(fileId,Destination::Default); }
void Shelf::openIn(const QString &fileId) { dispatch(fileId,Destination::Chooser); }
void Shelf::openCalibre(const QString &fileId) { dispatch(fileId,Destination::Calibre); }

void Shelf::exportEpub(const QString &fileId, const QUrl &destination)
{
    const auto directory = folder, identity = libraryId;
    const auto report = [this,identity](const QString &error) {
        if (identity == libraryId) emit problem(error);
    };
    if (!jobs::submit(this,"library.export",jobs::Lane::Write,jobs::Priority::Foreground,
            [=](std::stop_token) -> jobs::Delivery {
                try {
                    Catalog(directory,Catalog::Access::ReadOnly,identity).exportEpub(fileId,destination.toLocalFile());
                    return {};
                } catch (const std::exception &e) {
                    return [report,error=shelfError(e)] { report(error); };
                }
            },{.resource=destination.toLocalFile(),.onFailure=[this] {
                emit problem("Export interrupted. Check the destination.");
            }}))
        emit problem("The library is busy. Try exporting again in a moment.");
}

void Shelf::markOpened(const QString &fileId)
{
    const auto id = index->works.value(fileId);
    if (!newBooks.remove(id)) return;
    index->mark(id,false);
    const auto key = "shelf/knownWorks/" + libraryId;
    auto ids = reliquary::Settings().value(key).toStringList();
    ids.append(id);
    reliquary::Settings().setValue(key,ids);
    projectFilter();
    emit changed();
}

void Shelf::dispatch(const QString &fileId, Destination destination)
{
    // A busy SQLite file can wait for seconds. Resolve the edition, open
    // its descriptor and locate any external viewer away from the event loop.
    struct Result {
        QString path, error;
        QDBusUnixFileDescriptor descriptor;
        bool writable = false;
    };
    const QString root = folder, library = libraryId;
    const auto deliver = [=,this](const Result &result) {
        if (library != libraryId || root != folder) return;
        if (!result.error.isEmpty()) return emit problem(result.error);
        if (destination == Destination::Calibre) return markOpened(fileId);
        if (result.descriptor.isValid())
            return (new ReaderChooser(this,fileId))->show(result.descriptor,result.writable);
        const auto row = index->tile(index->works.value(fileId)).toMap();
        if (row.isEmpty()) return emit problem("The book is no longer in this library.");
        emit readerRequested(fileId,result.path,row["title"].toString(),row["author"].toString(),root,library);
    };
    const auto resolve = [=] {
        Result result;
        try {
            Catalog catalog(root,Catalog::Access::ReadOnly,library);
            result.path = catalog.filePath(fileId);
            if (result.path.isEmpty()) {
                result.error = "Could not open the book. Check the library and the reader.";
            } else if (destination == Destination::Calibre) {
                if (!openCalibreViewer(result.path))
                    result.error = "Could not launch Calibre. Choose Open in… to use another reader.";
            } else {
                const auto format = QFileInfo(result.path).suffix().toLower();
                if (destination == Destination::Default &&
                    (format == "epub" || format == "fb2" || format == "mobi" ||
                     pageDocument(result.path))) return result;
                QFile file(result.path);
                result.writable = file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly);
                if (result.writable || file.open(QIODevice::ReadOnly))
                    result.descriptor.setFileDescriptor(file.handle());
                if (!result.descriptor.isValid()) result.error = "Could not open the book for the KDE chooser.";
            }
        } catch (const std::exception &e) {
            result.error = shelfError(e);
        }
        return result;
    };
    // Different books may be opened independently. Use a temporary owner
    // for each intent so their traces can share one operation name.
    auto *intent = new QObject(this);
    if (!jobs::submit(intent,"library.open",jobs::Lane::Io,jobs::Priority::Foreground,
            [resolve,deliver,intent](std::stop_token) {
                return [deliver,intent,result=resolve()] {
                    intent->deleteLater();
                    deliver(result);
                };
            })) {
        intent->deleteLater();
        emit problem("The library is busy. Try opening the book again in a moment.");
    }
}

#include "shelf.moc"
