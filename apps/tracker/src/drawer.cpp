#include "drawer.h"
#include "drafts.h"
#include "gitpanel.h"
#include <QSettings>
#include <QClipboard>
#include <QSortFilterProxyModel>
#include <QUuid>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <atomic>
#include <QSaveFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSet>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <optional>
#include <stdexcept>
import reliquary.finish;
import tracker.store;
import tracker.catalogue;
import tracker.providers;
import tracker.comparison;

using namespace tracker;

namespace {
// Only the visual tray folds cards. Refresh, comparison and progress still
// operate on the full filtered catalogue, in its original order.
class LooseCards final : public QSortFilterProxyModel {
public:
    void exclude(const QJsonArray &folders, const QString &editing)
    {
        QSet<QString> hidden;
        for (const auto entry : folders) {
            const auto folder = entry.toObject();
            if (folder["id"].toString()==editing) continue;
            const auto ids = folder["orders"].toArray().first().toObject()["ids"].toArray();
            for (const auto id : ids) hidden.insert(id.toString());
        }
        if (hidden==excluded) return;
        beginFilterChange();
        excluded = std::move(hidden);
        endFilterChange(Direction::Rows);
    }
private:
    QSet<QString> excluded;
    bool filterAcceptsRow(int row, const QModelIndex &) const override
    {
        if (excluded.isEmpty()) return true;
        const auto *drawer = static_cast<const Drawer *>(sourceModel());
        const auto id = drawer->rowId(row);
        return !excluded.contains(id) || drawer->member(id)["unavailable"].toBool();
    }
};
QString scopeFor(const QString &kind, const QString &status)
{
    return status=="archive" ? "archive:"+kind : kind;
}
}

struct Drawer::State {
    explicit State(QString path) : store(path) {}
    Store store;
    Folders folders;
    LooseCards loose;
    QString picking;
    QHash<QString,QString> picks;
    Drafts drafts;
    GitPanel history;
    QList<Record> rows;
    QList<int> visible, beforeArchive;
    CatalogueIndex catalogue;
    QList<int> visiblePosition;
    QList<QVariantMap> summaries;
    std::shared_ptr<std::atomic_bool> cancel;
    bool applying = false;
    QString selectedId, text, status, kind, order = "Recent";
    CardQuery query;
    void clearFilters() {
        text.clear();
        status.clear();
        kind.clear();
        order = "Recent";
        query = CardQuery{};
    }
    QNetworkAccessManager *network = nullptr;
    QPointer<QNetworkReply> pending;
    QTimer timer, debounce;
    std::unique_ptr<QFileSystemWatcher> watcher;
    bool suspended = false, dirty = false, reading = false;
    int finishRequest = 0;
    quint64 generation = 0;
    QList<QList<Record>> batches;
    int jobSize = 0, processed = 0, updated = 0;
    QStringList failures;
    int selected = -1;
    bool busy = false, loading = false;
    bool accepts(int source) {
        return catalogue.accepts(source,rows.at(source).card,kind,status,query);
    }
    void positions() {
        visiblePosition.fill(-1,rows.size());
        for (int i=0; i<visible.size(); ++i) visiblePosition[visible.at(i)] = i;
    }
    const Record &at(int row) const { return rows.at(visible.at(row)); }
    const Record &current() const {
        if (selected < 0) fail("Select a card first.");
        return at(selected);
    }
    void save(int index, Card card)
    {
        if (index >= 0 && rows.at(index).card == card) return;
        card["updated"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        // Never sleep on another writer's lock on the GUI thread.
        auto record = store.save(card,index < 0 ? QByteArray{} : rows.at(index).revision,0);
        ++generation;
        selectedId = record.card["id"].toString();
        if (index < 0) rows.append(record);
        else rows[index] = record;
    }
};

Drawer::Drawer(const QString &root, QNetworkAccessManager *network) : d(std::make_unique<State>(root))
{
    d->network = network;
    d->loose.setSourceModel(this);
    connect(&d->loose,&QAbstractItemModel::modelReset,this,&Drawer::looseChanged);
    connect(&d->loose,&QAbstractItemModel::rowsInserted,this,&Drawer::looseChanged);
    connect(&d->loose,&QAbstractItemModel::rowsRemoved,this,&Drawer::looseChanged);
    connect(&d->drafts,&Drafts::warning,this,&Drawer::notice,Qt::QueuedConnection);
    connect(&d->history,&GitPanel::warning,this,&Drawer::notice);
    connect(&d->history,&GitPanel::openRequested,this,[this](const QString &directory) {
        if (!busy()) readCatalogue(directory,Read::Choose);
    });
    d->debounce.setSingleShot(true);
    d->debounce.setInterval(150);
    connect(&d->debounce,&QTimer::timeout,this,&Drawer::checkExternalChanges);
    connect(this,&Drawer::busyChanged,this,&Drawer::checkExternalChanges);
    d->timer.setSingleShot(true);
    connect(&d->timer,&QTimer::timeout,this,&Drawer::nextBatch);
}
Drawer::~Drawer()
{
    if (d->cancel) d->cancel->store(true);
}
QString Drawer::path() const { return d->store.path(); }
bool Drawer::tmdbConfigured() const { return !tmdbKey().isEmpty(); }

QVariantMap Drawer::preferences() const
{
    QSettings settings("tracker","tracker");
    const auto valid = [&](const QString &key, const QStringList &values) {
        const auto value = settings.value(key).toString();
        return values.contains(value) ? value : values.first();
    };
    return {{"finish",settings.value("appearance/finish","classic").toString()},
            {"stock",valid("appearance/stock",{"Manila","Primrose","Sage","Sky"})},
            {"compact",settings.value("appearance/compact",false).toBool()},
            {"tab",valid("startup/tab",QStringList{""}+kinds)},
            {"order",valid("startup/order",{"Recent","Title","Type"})}};
}

namespace {
const reliquary::finish::Definition &finishes()
{
    using namespace reliquary::finish;
    static const Definition definition{
        "tracker", {"classic","lamplight","carbon"},
        {{"cabinet.enamel",{Field::Ink}}, {"sheet.paper",{Field::Ink}},
         {"sheet.ink",{Field::Ink}}, {"sheet.handwriting",{Field::Ink}},
         {"sheet.action",{Field::Ink}}, {"paper.grain",{Field::Amount,0,1}}}};
    return definition;
}
}

QVariantMap Drawer::decodeFinish(const QString &source) const
{
    return reliquary::finish::decode(source.toUtf8(),finishes());
}

int Drawer::importFinish(const QUrl &url)
{
    const auto ticket=++d->finishRequest;
    auto *job=new QFutureWatcher<QVariantMap>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,ticket] {
        job->deleteLater();
        emit finishReady(ticket,job->result());
    });
    job->setFuture(QtConcurrent::run([url]() -> QVariantMap {
        using namespace reliquary::finish;
        QFile file(url.toLocalFile());
        if (!url.isLocalFile() || !url.host().isEmpty() || !QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
            return {{"error","Choose a readable local finish file."}};
        const auto bytes=file.read(byteLimit+1);
        if (file.error()!=QFile::NoError) return {{"error","Could not read the finish."}};
        return decode(bytes,finishes());
    }));
    return ticket;
}

void Drawer::reloadPreferences()
{
    QSettings("tracker","tracker").sync();
    emit settingsChanged();
}

QVariantMap Drawer::savePreferences(const QVariantMap &values, const QVariantMap &expected)
{
    QSettings settings("tracker","tracker");
    settings.sync();
    if (settings.status()!=QSettings::NoError) return {{"error","Could not read settings."}};
    if (preferences()!=expected) return {{"stale",true},{"error","Settings changed. Reload before saving."}};
    if (values==expected) return {};
    const auto source=values.value("finish").toString();
    if (source!=expected.value("finish") && !finishes().bases.contains(source) && decodeFinish(source).contains("error"))
        return {{"error","Choose a valid finish."}};
    static const QMap<QString,QString> fields{
        {"stock","appearance/stock"}, {"compact","appearance/compact"}, {"finish","appearance/finish"},
        {"tab","startup/tab"}, {"order","startup/order"}};
    QVariantMap before;
    for (auto it=fields.begin();it!=fields.end();++it) {
        if (values.value(it.key())==expected.value(it.key())) continue;
        before.insert(it.value(),settings.value(it.value()));
        settings.setValue(it.value(),values.value(it.key()));
    }
    settings.sync();
    if (settings.status()!=QSettings::NoError) {
        // QSettings shares pending values in-process even on a failed sync.
        for (auto it=before.begin();it!=before.end();++it) {
            if (it.value().isValid()) settings.setValue(it.key(),it.value());
            else settings.remove(it.key());
        }
        return {{"error","Could not save settings."}};
    }
    emit settingsChanged();
    return {};
}

bool Drawer::saveTmdbKey(const QString &key)
{
    const auto path = keyPath();
    const auto bytes = key.trimmed().toUtf8();
    if (bytes.isEmpty()) {
        if (QFile::exists(path) && !QFile::remove(path)) return false;
    } else {
        QSaveFile output(path);
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !output.open(QIODevice::WriteOnly) ||
            !output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
            output.write(bytes)!=bytes.size() || !output.commit()) return false;
    }
    emit settingsChanged();
    return true;
}

void Drawer::openCatalogue(const QString &directory)
{
    if (!busy() && !directory.isEmpty()) readCatalogue(directory,Read::Reload);
}
int Drawer::selected() const { return d->selected; }
int Drawer::reviews() const { return d->catalogue.reviews(d->kind); }
int Drawer::total() const { return d->catalogue.total; }
QVariantMap Drawer::kindCounts() const { return d->catalogue.counts; }
QVariantMap Drawer::archivedCounts() const { return d->catalogue.archivedCounts; }
bool Drawer::busy() const { return d->busy || d->loading; }
bool Drawer::loading() const { return d->loading; }
int Drawer::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : d->visible.size(); }
QHash<int,QByteArray> Drawer::roleNames() const { return {{Qt::UserRole,"summary"}}; }

static QVariantMap describe(const Card &card, bool duplicate)
{
    // Do not marshal full notes, URLs or release graphs for scrolling rows.
    QVariantMap map;
    for (const auto *key : {"id","title","kind","archived","author","year","status","repeat"})
        map.insert(key,card[key].toVariant());
    auto trial = card;
    map["canStep"] = advance(trial);
    trial = card;
    map["canRetreat"] = retreat(trial);
    if (card.contains("repeat")) {
        trial = card;
        map["canRepeatStep"] = advance(trial,true);
        trial = card;
        map["canRepeatRetreat"] = retreat(trial,true);
    }
    map["canRefresh"] = canRefresh(card);
    map["label"] = progressLabel(card);
    map["position"] = position(card);
    map["available"] = latest(card);
    map["fresh"] = hasNew(card);
    map["review"] = needsReview(card);
    map["duplicate"] = duplicate;
    return map;
}

QVariant Drawer::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount() || role != Qt::UserRole) return {};
    const int source = d->visible.at(index.row());
    auto &summary = d->summaries[source];
    if (summary.isEmpty()) {
        const auto &card = d->rows.at(source).card;
        summary = describe(card,d->catalogue.duplicate(source));
    }
    return summary;
}
QVariantList Drawer::folders() const { return d->folders.items.toVariantList(); }
QAbstractItemModel *Drawer::loose() const { return &d->loose; }
int Drawer::looseCount() const { return d->loose.rowCount(); }
int Drawer::sourceRow(int row) const { return d->loose.mapToSource(d->loose.index(row,0)).row(); }
int Drawer::looseRow(int row) const { return d->loose.mapFromSource(index(row)).row(); }
void Drawer::pickingFolder(const QString &id)
{
    d->picking = id;
    d->loose.exclude(d->folders.items,id);
    emit looseChanged();
}

QVariantMap Drawer::member(const QString &id) const
{
    const int source = d->catalogue.byId.value(id,-1);
    if (source<0) return {{"id",id},{"title","Missing card"},{"unavailable",true}};
    auto &summary = d->summaries[source];
    if (summary.isEmpty()) summary = describe(d->rows.at(source).card,d->catalogue.duplicate(source));
    auto result = summary;
    result["unavailable"] = result["archived"].toBool() || result["kind"]!="anime";
    result["shown"] = d->visiblePosition.at(source)>=0;
    return result;
}

QString Drawer::saveFolder(QVariantMap folder, bool remove)
{
    if (busy()) return {};
    try {
        auto next = d->folders;
        QString id = folder["id"].toString();
        int at = -1;
        for (int i=0; i<next.items.size(); ++i)
            if (next.items.at(i).toObject()["id"]==id) { at=i; break; }
        if (at<0 && (remove || !id.isEmpty())) fail("This folder no longer exists.");
        if (remove) next.items.removeAt(at);
        else {
            if (id.isEmpty()) id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            folder["id"] = id;
            const auto value = QJsonObject::fromVariantMap(folder);
            const auto ids = value["orders"].toArray().at(0).toObject()["ids"].toArray();
            const auto prior = next.items.at(at).toObject()["orders"].toArray().at(0).toObject()["ids"].toArray();
            for (const auto entry : ids)
                if (!prior.contains(entry) && member(entry.toString())["unavailable"].toBool())
                    fail("Only available anime cards can be added to a folder.");
            if (at<0) next.items.prepend(value);
            else next.items[at] = value;
        }
        d->store.saveFolders(next);
        ++d->generation;
        d->folders = std::move(next);
        pickingFolder({});
        emit foldersChanged();
        return id;
    } catch (const std::exception &e) { emit notice(e.what()); return {}; }
}

bool Drawer::markComplete(const QString &id, bool completed)
{
    if (busy()) return false;
    const auto source = d->catalogue.byId.value(id,-1);
    if (source<0 || member(id)["unavailable"].toBool()) return false;
    const auto selection = d->selectedId;
    try {
        auto card = d->rows.at(source).card;
        card["status"] = completed ? "completed" : position(card).isEmpty() ? "planned" : "active";
        d->save(source,card);
        d->selectedId = selection;
        d->summaries[source].clear();
        d->catalogue.update(source,card);
        const int row = d->visiblePosition.at(source);
        if (row>=0 && !d->accepts(source)) removeVisible(row);
        else if (row>=0) emit dataChanged(index(row),index(row),{Qt::UserRole});
        else projectRows();
        if (selection==id) emit selectionChanged();
        return true;
    } catch (const std::exception &e) { emit notice(e.what()); return false; }
}

QVariantMap Drawer::current() const
{
    if (selected() < 0) return {};
    auto result = d->current().card.toVariantMap();
    result["revision"] = QString::fromLatin1(d->current().revision.toHex());
    const auto summary = data(index(selected()),Qt::UserRole).toMap();
    for (auto it=summary.cbegin(); it!=summary.cend(); ++it)
        if (it.value().isValid()) result.insert(it.key(),it.value());
    result["sites"] = sites(d->current().card).toVariantList();
    return result;
}

void Drawer::reload()
{
    if (!busy()) readCatalogue(path(),Read::Reload);
}

QObject *Drawer::gitPanel() const { return &d->history; }
QObject *Drawer::drafts() const { return &d->drafts; }

// Watch the directory, because each save atomically replaces a file. A scan
// that overlaps a local edit must never install its older snapshot.
void Drawer::watch()
{
    d->drafts.attach(path());
    d->history.attach(path(),d->store.created());
    d->watcher = std::make_unique<QFileSystemWatcher>();
    connect(d->watcher.get(),&QFileSystemWatcher::directoryChanged,this,[this] {
        d->dirty = true;
        d->debounce.start();
    });
    d->watcher->addPath(path());
    if (!d->watcher->addPath(path()+"/cards"))
        QMetaObject::invokeMethod(this,[this] {
            emit notice("Automatic updates unavailable. Use Reload from disk.");
        },Qt::QueuedConnection);
}

bool Drawer::suspended() const { return d->suspended; }

void Drawer::setSuspended(bool value)
{
    d->suspended = value;
    if (!value && d->dirty) d->debounce.start();
}

void Drawer::checkExternalChanges()
{
    if (!d->dirty || d->reading || busy() || suspended()) return;
    readCatalogue(path(),Read::Watch);
}

struct Drawer::Scan {
    Store store;
    QList<Record> rows;
    std::optional<CatalogueIndex> index;
    Folders folders;
    QStringList errors;
    bool failed = false;
};

void Drawer::readCatalogue(const QString &directory, Read reason)
{
    const bool background = reason == Read::Watch;
    const bool switching = QDir(directory) != QDir(path());
    // Background scans are optimistic. A foreground read keeps the old
    // catalogue available for browsing but prevents edits until it finishes.
    if (background) d->reading = true;
    else {
        d->loading = true;
        emit busyChanged();
        emit activityChanged();
    }
    if (!switching) d->dirty = false;
    auto read = [store=d->store,directory,switching,previous=switching ? QList<Record>{} : d->rows,
                 byId=d->catalogue.byId,order=d->order] {
        Scan scan{store};
        try {
            if (switching) scan.store = Store(directory);
            scan.rows = scan.store.load(scan.errors,previous);
            try { scan.folders = scan.store.folders(); }
            catch (const std::exception &e) { scan.errors << e.what(); }
            const auto differs = [&](const Record &row) {
                const int i = byId.value(row.card["id"].toString(),-1);
                return i < 0 || previous.at(i).revision != row.revision;
            };
            // Build and sort changed snapshots on the reader thread. Apply
            // the current filter only after the generation check on the GUI.
            if (switching || scan.rows.size() != previous.size() ||
                std::any_of(scan.rows.cbegin(),scan.rows.cend(),differs)) {
                scan.index.emplace(scan.rows);
                scan.index->sorted(switching ? "Recent" : order);
            }
        } catch (const std::exception &e) {
            scan.failed = true;
            scan.errors << e.what();
        }
        return scan;
    };
    auto apply = [this,switching,reason,background,generation=d->generation](Scan scan) {
        if (background) {
            d->reading = false;
            if (d->dirty || generation != d->generation || busy() || suspended()) {
                d->dirty = true;
                d->debounce.start();
                return;
            }
        }
        if (!scan.failed) {
            if (switching) {
                emit catalogueChanging();
                if (!d->drafts.flush()) {
                    d->loading = false;
                    emit busyChanged();
                    emit activityChanged();
                    return;
                }
                d->store = std::move(scan.store);
                d->selectedId.clear();
                d->picks.clear();
                d->picking.clear();
                d->clearFilters();
                if (d->watcher) watch();
                else d->drafts.attach({});
            }
            const bool changed = switching || scan.folders.revision!=d->folders.revision;
            if (changed) d->folders = std::move(scan.folders);
            if (scan.index) {
                ++d->generation;
                rebuild(&scan);
            } else if (reason==Read::Reload && d->order=="Recent") projectRows();
            if (changed) {
                pickingFolder(d->picking);
                emit foldersChanged();
            }
            if (switching) emit pathChanged();
            if (reason == Read::Choose) {
                QSettings settings("tracker","tracker");
                settings.setValue("catalogue",path());
                settings.sync();
                if (settings.status()!=QSettings::NoError) emit notice("Opened for this session. Could not save the location.");
            }
        }
        if (!background) {
            d->loading = false;
            emit busyChanged();
            emit activityChanged();
        }
        if (!scan.errors.isEmpty()) emit report(scan.errors.join('\n'));
    };
    // Unwatched sample and capture sessions need a populated first frame.
    if (!d->watcher) return apply(read());
    auto *task = new QFutureWatcher<Scan>(this);
    connect(task,&QFutureWatcher<Scan>::finished,this,[task,apply] {
        task->deleteLater();
        apply(task->future().takeResult());
    });
    task->setFuture(QtConcurrent::run(std::move(read)));
}

void Drawer::filter(const QString &text, const QString &status, const QString &kind, const QString &order, bool reapply)
{
    const auto term = text.trimmed().toCaseFolded();
    if (!reapply && d->text == term && d->status == status && d->kind == kind && d->order == order) return;
    if (status=="archive" && d->status!="archive" && d->order=="Recent") d->beforeArchive = d->visible;
    const auto prior = scopeFor(d->kind,d->status);
    const auto next = scopeFor(kind,status);
    if (prior!=next) {
        d->picks.insert(prior,d->selectedId);
        d->selectedId = d->picks.value(next);
    }
    d->text = term;
    d->query = CardQuery(term);
    d->status = status;
    d->kind = kind;
    d->order = order;
    projectRows();
}

void Drawer::rebuild(Scan *scan)
{
    // Qt consumers may still inspect the old rows during modelAboutToBeReset.
    beginResetModel();
    d->beforeArchive.clear(); // Source indices belong to this catalogue snapshot.
    if (scan) {
        d->rows = std::move(scan->rows);
        d->catalogue = std::move(*scan->index);
    } else {
        d->catalogue = CatalogueIndex(d->rows);
    }
    d->summaries.fill({},d->rows.size());
    projectRows(true);
}

void Drawer::projectRows(bool replaced)
{
    QList<int> visible;
    visible.reserve(d->rows.size());
    for (int source : d->catalogue.sorted(d->order))
        if (d->accepts(source)) visible << source;
    if (!d->beforeArchive.isEmpty() && d->status!="archive") {
        // Back resumes the same Recent list, including personal edits that
        // have not been re-sorted. Append newly restored matches below it.
        if (d->order=="Recent") {
            QSet<int> remaining(visible.cbegin(),visible.cend());
            d->beforeArchive.removeIf([&](int source){return !remaining.remove(source);});
            for (int source : std::as_const(visible))
                if (remaining.contains(source)) d->beforeArchive << source;
            visible.swap(d->beforeArchive);
        }
        d->beforeArchive.clear();
    }
    if (!replaced && visible == d->visible) {
        const int row = d->visiblePosition.value(d->catalogue.byId.value(d->selectedId,-1),-1);
        if (row!=d->selected) { d->selected=row; emit selectionChanged(); }
        emit resultsChanged();
        return;
    }
    if (!replaced) beginResetModel();
    d->visible = std::move(visible);
    d->positions();
    const int source = d->catalogue.byId.value(d->selectedId,-1);
    d->selected = d->visiblePosition.value(source,-1);
    if (source<0) d->selectedId.clear();
    endResetModel();
    emit resultsChanged();
    emit selectionChanged();
}

void Drawer::removeVisible(int row)
{
    beginRemoveRows({},row,row);
    d->visible.removeAt(row);
    d->positions();
    const int source = d->catalogue.byId.value(d->selectedId,-1);
    d->selected = d->visiblePosition.value(source,-1);
    if (source<0 || d->rows.at(source).card["archived"].toBool()!=(d->status=="archive"))
        d->selectedId.clear();
    endRemoveRows();
    emit resultsChanged();
}

void Drawer::updateSource(int source)
{
    const int row = d->visiblePosition.at(source);
    d->summaries[source].clear();
    d->catalogue.update(source,d->rows.at(source).card);
    if (row<0) {
        // A filtered draft may have become a match after the edit.
        if (d->accepts(source)) projectRows();
        return;
    } else if (!d->accepts(source)) {
        removeVisible(row);
    } else if (d->order=="Recent") {
        // Save recency now, but keep a repeat click on the same card. The next
        // filter, explicit sort or reload takes a fresh ordering snapshot.
        d->selected = row;
        emit dataChanged(index(row),index(row),{Qt::UserRole});
    } else {
        // The remaining rows are sorted. Find the insertion point on
        // either side without searching through the changed key itself.
        auto before = [this](int a,int b){return d->catalogue.before(a,b);};
        const auto begin = d->visible.cbegin(), here = begin+row;
        const auto target = row && before(source,*(here-1))
            ? std::lower_bound(begin,here,source,before)
            : std::lower_bound(here+1,d->visible.cend(),source,before);
        const int insertion = target-begin;
        const int next = insertion > row ? insertion-1 : insertion;
        if (next != row) {
            beginMoveRows({},row,row,{},insertion);
            d->visible.move(row,next);
            d->positions();
            d->selected = next;
            endMoveRows();
        } else d->selected = row;
        emit dataChanged(index(next),index(next),{Qt::UserRole});
    }
    emit selectionChanged();
}

QString Drawer::rowId(int row) const
{
    if (row<0 || row>=rowCount()) return {};
    return d->at(row).card["id"].toString();
}

void Drawer::selectCard(const QString &id)
{
    if (id.isEmpty()) {
        d->selectedId.clear();
        if (d->selected<0) return;
        d->selected = -1;
        emit selectionChanged();
    } else selectRow(d->visiblePosition.value(d->catalogue.byId.value(id,-1),-1));
}

void Drawer::selectRow(int row)
{
    if (row < 0 || row >= rowCount() || row == selected()) return;
    d->selected = row;
    d->selectedId = d->current().card["id"].toString();
    emit selectionChanged();
}

void Drawer::step(int row, bool repeat, bool back)
{
    if (busy() || row < 0 || row >= rowCount() || d->at(row).card["archived"].toBool()) return;
    try {
        auto card = d->at(row).card;
        if (!(back ? retreat(card,repeat) : advance(card,repeat))) fail("Edit the position manually for this card.");
        const int source = d->visible.at(row);
        d->save(source,card);
        updateSource(source);
    } catch (const std::exception &e) { emit notice(e.what()); }
}

bool Drawer::progress(QString text, bool repeat)
{
    if (busy() || selected()<0 || d->current().card["archived"].toBool()) return false;
    try {
        auto card = d->current().card;
        setProgress(card,text,repeat);
        const int source = d->visible.at(selected());
        d->save(source,card);
        updateSource(source);
        return true;
    } catch (const std::exception &e) { emit notice(e.what()); return false; }
}

QString Drawer::aniListId(const QString &input, const QString &kind) const
{
    return providerId("anilist",input,kind);
}

QVariantMap Drawer::draftIssue(const QVariantMap &draft, bool create) const
{
    const auto card = Card::fromVariantMap(draft);
    const auto issue = [](const QString &field, const QString &message) {
        return QVariantMap{{"field",field},{"message",message}};
    };
    if (card["title"].toString().trimmed().isEmpty()) return issue("title","Enter a title.");
    const auto kind = card["kind"].toString();
    if (episodic(card)) {
        for (auto key : {"progress","repeat"}) {
            const auto text = card[key].toString().trimmed();
            if (!text.isEmpty() && !parseEpisode(text)) return issue(key,"Enter an episode like S01E02 or 1x2.");
        }
    }
    const auto ani = card["parts"].toArray();
    const auto aniId = ani.isEmpty() ? linkedId(card,"anilist") : providerId("anilist",ani.first().toObject()["id"].toString(),kind);
    if (!ani.isEmpty() && aniId.isEmpty()) return issue("anilist","Use an AniList link for this type or a numeric ID.");
    if (!card["imdb"].toString().isEmpty() && providerId("imdb",card["imdb"].toString()).isEmpty())
        return issue("imdb","Use an IMDb title link or an ID like tt1234567.");
    if (!card["tmdb"].toString().isEmpty() && providerId("tmdb",card["tmdb"].toString(),kind).isEmpty())
        return issue("tmdb",kind=="movie" ? "Use a TMDB movie link or ID." : "Use a TMDB TV link or ID.");
    for (const auto &link : card["links"].toArray())
        if (!safeUrl(link.toString())) return issue("links","Enter one full http or https address per line.");
    if (create) {
        const auto imdb = linkedId(card,"imdb");
        const auto tmdb = linkedId(card,"tmdb");
        for (const auto &row : std::as_const(d->rows)) {
            const auto &other = row.card;
            const auto conflict = [&](const QString &field) {
                return issue(field,QString("Already linked to “%1”.").arg(other["title"].toString().left(60)));
            };
            if (!imdb.isEmpty() && linkedId(other,"imdb")==imdb)
                return conflict(card.contains("imdb") ? "imdb" : "links");
            if (!tmdb.isEmpty() && (other["kind"]=="movie") == (kind=="movie") && linkedId(other,"tmdb")==tmdb)
                return conflict(card.contains("tmdb") ? "tmdb" : "links");
            if (!aniId.isEmpty())
                for (const auto &part : other["parts"].toArray())
                    if (part.toObject()["id"]==aniId) return conflict(ani.isEmpty() ? "links" : "anilist");
        }
    }
    return {};
}

bool Drawer::edit(const QVariantMap &changes, bool create)
{
    if (!create && selected()<0) return false;
    return editSource(create ? -1 : d->visible.at(selected()),changes);
}

bool Drawer::saveDraft(const QString &id, const QString &revision, const QVariantMap &changes)
{
    // Selection can move while the paper is open. Check the snapshot here
    // and let Store check for a concurrent writer at the point of saving.
    const int source = d->catalogue.byId.value(id,-1);
    if (source<0 || d->rows.at(source).card["archived"].toBool() ||
        QString::fromLatin1(d->rows.at(source).revision.toHex())!=revision) {
        emit notice("This card changed. Copy your edits before cancelling and reloading.");
        return false;
    }
    return editSource(source,changes);
}

void Drawer::saveAllDrafts(const QVariantMap &patches)
{
    if (busy()) return;
    // Validate independently, then refresh the projection once. A failed
    // card keeps its raw input and never prevents the next save.
    const auto selection = d->selectedId;
    QStringList failures;
    int saved = 0;
    for (const auto &key : d->drafts.keys()) {
        const auto entry = d->drafts.get(key);
        const auto patch = patches.value(key).toMap();
        const bool create = entry["creating"].toBool();
        try {
            const int source = create ? -1 : d->catalogue.byId.value(key,-1);
            if (!create && (source<0 || d->rows.at(source).card["archived"].toBool() ||
                QString::fromLatin1(d->rows.at(source).revision.toHex())!=entry["card"].toMap()["revision"].toString()))
                fail("The original card changed or is missing.");
            if (!entry["partsEditor"].toBool()) {
                const auto issue = draftIssue(patch,create);
                if (!issue.isEmpty()) fail(issue["message"].toString());
            }
            const auto previous = create ? Card{} : d->rows.at(source).card;
            d->save(source,editCard(previous,Card::fromVariantMap(patch)));
            d->drafts.remove(key);
            ++saved;
        } catch (const std::exception &e) {
            failures << entry["title"].toString().left(65)+" — "+e.what();
        }
    }
    d->selectedId = selection;
    if (saved) rebuild();
    d->drafts.flush();
    const auto summary = QString("Saved %1. Remaining drafts: %2.").arg(saved).arg(failures.size());
    if (failures.isEmpty()) emit notice(summary);
    else emit report(summary+"\n\n"+failures.join('\n'));
}

bool Drawer::editSource(int source, const QVariantMap &changes)
{
    if (busy()) return false;
    try {
        const bool create = source<0;
        const auto previous = create ? Card{} : d->rows.at(source).card;
        const auto card = editCard(previous,QJsonObject::fromVariantMap(changes));
        if (!create && card==previous) return true;
        const bool archive = !create && card["archived"].toBool()!=previous["archived"].toBool();
        const bool structural = create || card["kind"]!=previous["kind"] ||
            card["parts"]!=previous["parts"] || needsReview(card)!=needsReview(previous) ||
            card["trackParts"]!=previous["trackParts"];
        const int row = d->visiblePosition.value(source,-1);
        const auto selection = d->selectedId;
        d->save(source,card);
        if (create) {
            d->clearFilters();
            emit locate(d->selectedId);
        } else if (row<0) d->selectedId = selection;
        if (archive && row>=0) {
            // Counts and duplicate flags change, but every other row stays put.
            d->catalogue = CatalogueIndex(d->rows);
            if (d->order!="Recent") d->catalogue.sorted(d->order);
            d->summaries.fill({},d->rows.size());
            removeVisible(row);
            if (rowCount()) emit dataChanged(index(0),index(rowCount()-1),{Qt::UserRole});
            emit selectionChanged();
        } else if (archive || structural) rebuild();
        else updateSource(source);
        return true;
    } catch (const std::exception &e) { emit notice(e.what()); return false; }
}

QVariantList Drawer::project(const QVariantList &parts, const QString &progress)
{
    try {
        const auto mark = parseEpisode(progress);
        if (!mark) fail("There is no saved season position.");
        return distribute(QJsonArray::fromVariantList(parts),mark).toVariantList();
    } catch (const std::exception &e) { emit notice(e.what()); return {}; }
}

QVariantMap Drawer::previewParts(const QVariantMap &base, const QVariantMap &changes) const
{
    try {
        const auto card = editCard(Card::fromVariantMap(base),Card::fromVariantMap(changes));
        validate(card);
        const auto parts = card["parts"].toArray();
        QVariantList labels;
        for (const auto &slot : layout(parts)) {
            const auto part = parts[slot.index].toObject();
            QString label;
            if (!slot.season) label = "Extra";
            else if (slot.offset<0) label = QString("S%1 · Set earlier length").arg(slot.season);
            else {
                label = QString("S%1 E%2").arg(slot.season).arg(slot.offset+1);
                if (!slot.total) label += "–?";
                else if (slot.total>1) label += "–"+QString::number(slot.offset+slot.total);
            }
            const int aired = part["released"].toInt(-1);
            const int length = part["providerTotal"].toInt();
            if (aired>=0) label += QString("   ·   %1 aired").arg(aired);
            else label += "   ·   Aired count unknown";
            if (length && length!=slot.total) label += QString("   ·   AniList length %1").arg(length);
            labels.append(label);
        }
        return {{"position",position(card)},{"latest",latest(card)},{"labels",labels}};
    } catch (const std::exception &e) {
        return {{"error",QString::fromUtf8(e.what())}};
    }
}

QVariantList Drawer::previewSites(const QVariantMap &draft) const
{
    return sites(QJsonObject::fromVariantMap(draft)).toVariantList();
}

bool Drawer::checkLinks(const QStringList &links)
{
    for (const auto &address : links) {
        if (safeUrl(address)) continue;
        emit notice("Each link must be a full http or https address.");
        return false;
    }
    return true;
}

void Drawer::openLink(const QString &address)
{
    if (!safeUrl(address) || !QDesktopServices::openUrl(QUrl(address))) emit notice("Could not open this address.");
}
void Drawer::copy(const QString &text) { QGuiApplication::clipboard()->setText(text); emit notice("Copied."); }

void Drawer::refresh()
{
    if (busy() || selected() < 0 || d->current().card["archived"].toBool()) return;
    beginRefresh(false);
}

void Drawer::refreshVisible(bool skipSeries)
{
    if (!busy()) beginRefresh(true,skipSeries);
}

void Drawer::beginRefresh(bool all, bool skipSeries)
{
    QList<Record> records;
    QStringList skipped;
    if (!all) records << d->current();
    else for (int index : std::as_const(d->visible)) {
        const auto &row = d->rows.at(index);
        if (d->drafts.contains(row.card["id"].toString())) continue;
        if (row.card["archived"].toBool() || (skipSeries && usesTmdb(row.card)) || !canRefresh(row.card)) continue;
        if (!usesTmdb(row.card) && row.card["parts"].toArray().size()>50) {
            skipped << row.card["title"].toString()+" — More than 50 AniList IDs. Skipped this card.";
        } else records << row;
    }
    if (records.isEmpty()) {
        if (skipped.isEmpty()) emit notice("No linked releases in these results.");
        else emit report(skipped.join('\n'));
        return;
    }
    if (std::any_of(records.cbegin(),records.cend(),[](const Record &row) {
        return usesTmdb(row.card) && canRefresh(row.card);
    }) && !tmdbConfigured()) {
        emit tmdbRequired(all);
        return;
    }
    d->batches = releaseBatches(records);
    d->jobSize = records.size();
    d->processed = d->updated = 0;
    d->failures = std::move(skipped);
    d->busy = true;
    d->cancel = std::make_shared<std::atomic_bool>(false);
    emit busyChanged();
    emit activityChanged();
    nextBatch();
}

void Drawer::stopRefresh()
{
    if (!d->jobSize) return;
    d->cancel->store(true);
    d->timer.stop();
    if (auto *reply = d->pending.data()) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        d->pending.clear();
    }
    d->batches.clear();
    // The worker returns all revisions already committed, even after Stop.
    if (!d->applying) nextBatch();
}

QString Drawer::activity() const
{
    if (d->loading) return "Reading catalogue…";
    if (!d->busy) return {};
    return QString("%1 / %2 checked").arg(d->processed).arg(d->jobSize);
}

void Drawer::nextBatch()
{
    if (d->batches.isEmpty()) {
        const int count = d->jobSize;
        d->busy = false;
        d->jobSize = 0;
        d->cancel.reset();
        emit busyChanged();
        emit activityChanged();
        // Only visible cards were checked. Drop any that stopped matching
        // without re-sorting Recent or resetting the viewport.
        if (d->updated && (d->status=="new" || !d->text.isEmpty())) {
            const int countBefore = rowCount();
            for (int i=countBefore-1; i>=0; --i)
                if (!d->accepts(d->visible.at(i))) removeVisible(i);
            if (rowCount()!=countBefore) emit selectionChanged();
        }
        const auto message = QString("%1 of %2 checked, %3 updated.").arg(d->processed).arg(count).arg(d->updated);
        if (d->failures.isEmpty()) emit notice(message);
        else emit report(message+"\n"+d->failures.join('\n'));
        return;
    }
    const auto batch = d->batches.takeFirst();
    const bool series = usesTmdb(batch.first().card);
    try {
        const auto query = batchRequest(batch,series ? tmdbKey() : QString{});
        QNetworkRequest request(query.url);
        if (series) request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
        request.setTransferTimeout(20000);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        if (!d->network) d->network = new QNetworkAccessManager(this);
        auto *reply = query.body.isEmpty() ? d->network->get(request) : d->network->post(request,query.body);
        d->pending = reply;
        connect(reply,&QNetworkReply::finished,this,[this,reply,batch,series,lookup=query.lookup] {
            reply->deleteLater();
            d->pending.clear();
            const auto code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (reply->error() != QNetworkReply::NoError) {
                if (series && code==404) {
                    d->failures << batch.first().card["title"].toString() +
                        (lookup ? " — Check the IMDb title link." : " — Check the TMDB TV link.");
                    ++d->processed;
                    emit activityChanged();
                    d->timer.start(d->batches.isEmpty() ? 0 : 250);
                    return;
                }
                d->failures << (series && (code==401 || code==403)
                    ? QString("TMDB rejected the API key. Check it in Settings.")
                    : QString("Provider unavailable. HTTP %1. Refresh stopped.").arg(code));
                d->batches.clear();
                nextBatch();
                return;
            }
            if (lookup) {
                try {
                    auto resolved = batch;
                    resolved.first().card = resolveSeries(batch.first().card,QJsonDocument::fromJson(reply->readAll()).object());
                    d->batches.prepend(resolved);
                } catch (const std::exception &e) {
                    d->failures << batch.first().card["title"].toString()+" — "+e.what();
                    ++d->processed;
                    emit activityChanged();
                }
                d->timer.start(d->batches.isEmpty() ? 0 : 250);
                return;
            }
            // One in-flight reply or commit, never a backlog of writes.
            // The worker receives value snapshots only. All model access
            // and notifications stay on the GUI thread.
            d->applying = true;
            auto *watcher = new QFutureWatcher<RefreshResult>(this);
            connect(watcher,&QFutureWatcher<RefreshResult>::finished,this,[this,watcher,series] {
                watcher->deleteLater();
                d->applying = false;
                const auto result = watcher->result();
                d->failures.append(result.failures);
                d->processed += result.checked;
                d->updated += result.saved.size();
                QList<int> changed;
                if (!result.saved.isEmpty()) ++d->generation;
                for (const auto &record : result.saved) {
                    const int source = d->catalogue.byId.value(record.card["id"].toString(),-1);
                    if (source<0) continue;
                    d->rows[source] = record;
                    d->catalogue.update(source,record.card);
                    d->summaries[source].clear();
                    const int row = d->visiblePosition.at(source);
                    if (row>=0) changed << row;
                }
                std::sort(changed.begin(),changed.end());
                for (int i=0; i<changed.size(); ++i) {
                    const int first = changed[i];
                    while (i+1<changed.size() && changed[i+1]==changed[i]+1) ++i;
                    emit dataChanged(index(first),index(changed[i]),{Qt::UserRole});
                }
                if (changed.contains(selected())) emit selectionChanged();
                emit activityChanged();
                d->timer.start(d->batches.isEmpty() ? 0 : series ? 250 : 2100);
            });
            watcher->setFuture(QtConcurrent::run(commitRefresh,d->store,batch,reply->readAll(),d->cancel));
        });
    } catch (const std::exception &e) {
        d->failures << e.what();
        d->batches.clear();
        nextBatch();
    }
}

QVariantList Drawer::differences(const QVariantList &entries)
{
    QVariantList result;
    try {
        for (const auto &offer : compareAccount(d->rows,QJsonArray::fromVariantList(entries)))
            result << offer.description;
    } catch (const std::exception &e) { emit notice(e.what()); }
    return result;
}

bool Drawer::applyEntry(const QVariantList &entries, QString id, bool changeStatus)
{
    if (busy()) return false;
    try {
        // Re-evaluate against current rows, including previous changes to a
        // different part of the same card. Store checks the on-disk revision.
        for (auto offer : compareAccount(d->rows,QJsonArray::fromVariantList(entries))) {
            const auto &view = offer.description;
            if (view["id"] != id || view.contains("warning")) continue;
            if (changeStatus && view["statusChoice"].toBool()) offer.change["status"]=view["state"].toString();
            else if (!view.contains("action")) break;
            d->save(offer.row,offer.change);
            rebuild();
            return true;
        }
        fail("No applicable change. Refresh the comparison.");
    } catch (const std::exception &e) { emit notice(e.what()); return false; }
}
