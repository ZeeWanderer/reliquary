#include "drawer.h"
#include "account.h"
#include "drafts.h"
#include "gitpanel.h"
#include <QSettings>
#include <QClipboard>
#include <QUuid>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <sys/inotify.h>
#include <unistd.h>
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
#include <functional>
#include <vector>
#include <stop_token>
import reliquary.jobs;
import reliquary.settings;
import reliquary.finish;
import tracker.store;
import tracker.catalogue;
import tracker.providers;
import tracker.comparison;

using namespace tracker;
using namespace reliquary::jobs;

namespace {
// Only the visual tray folds cards. Refresh, comparison and progress still
// operate on the full filtered catalogue, in its original order.
class TrayModel final : public QAbstractListModel {
public:
    const Drawer *cards = nullptr;
    TrayLayout layout;
    enum Role { Summary = Qt::UserRole, IsFolder, FolderId };

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : layout.rows.size();
    }
    QHash<int,QByteArray> roleNames() const override
    {
        return {{Summary,"summary"},{IsFolder,"isFolder"},{FolderId,"folderId"}};
    }
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row()>=rowCount()) return {};
        const auto &row = layout.rows.at(index.row());
        if (role==IsFolder) return !row.folder.isEmpty();
        if (role==FolderId) return row.folder;
        if (role==Summary && row.card>=0) return cards->data(cards->index(row.card),Qt::UserRole);
        return {};
    }
    void replace(TrayLayout next, bool replaced, int removed)
    {
        // A loose card leaving the filter only removes one tray row.
        // Preserve the viewport just as the ordinary card model does.
        const int at = layout.positions.value(removed,-1);
        if (at>=0 && layout.rows.at(at).card==removed) {
            beginRemoveRows({},at,at);
            layout = std::move(next);
            endRemoveRows();
            return;
        }
        const bool reset = replaced || layout.rows!=next.rows;
        if (reset) beginResetModel();
        layout = std::move(next);
        if (reset) endResetModel();
    }
    void updated(const QModelIndex &first, const QModelIndex &last)
    {
        if (layout.rows.isEmpty()) return;
        for (int card=first.row();card<=last.row();++card) {
            const int row = layout.positions.value(card,-1);
            if (row>=0 && layout.rows.at(row).card==card)
                emit dataChanged(index(row),index(row),{Summary});
        }
    }
};
QString scopeFor(const QString &kind, const QString &status)
{
    return status=="archive" ? "archive:"+kind : kind;
}

// Register both directories on the scan worker before enumerating cards.
// Changes during the initial scan wait in the kernel queue until publication.
struct CatalogueWatch {
    int fd = ::inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
    bool valid = false;
    explicit CatalogueWatch(const QString &directory)
    {
        if (fd<0) return;
        const auto add = [&](const QString &path) {
            return ::inotify_add_watch(fd,QFile::encodeName(path).constData(),
                IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO|IN_CLOSE_WRITE|IN_DELETE_SELF|IN_MOVE_SELF)>=0;
        };
        valid = add(directory) && add(directory+"/cards");
    }
    ~CatalogueWatch() { if (fd>=0) ::close(fd); }
    CatalogueWatch(const CatalogueWatch &) = delete;
    void drain() {
        // Bound work per activation even during a sustained import.
        alignas(inotify_event) char buffer[16384];
        const auto bytes = ::read(fd,buffer,sizeof buffer);
        for (qsizetype at=0;at<bytes;) {
            const auto *event = reinterpret_cast<const inotify_event *>(buffer+at);
            if (event->mask & (IN_IGNORED|IN_DELETE_SELF|IN_MOVE_SELF|IN_Q_OVERFLOW)) valid = false;
            at += sizeof(inotify_event)+event->len;
        }
    }
};

bool shouldInitialize(const Store &store)
{
    return store.created() && !QFileInfo::exists(store.path()+"/.git") &&
           !QStandardPaths::findExecutable("git").isEmpty();
}
}

struct Drawer::Scan {
    std::optional<Store> store;
    QList<Record> rows;
    std::optional<CatalogueIndex> index;
    Folders folders;
    QStringList errors;
    bool failed = false;
    Drafts::Snapshot drafts;
    std::shared_ptr<CatalogueWatch> watch;
    bool initialize = false;
};

struct Drawer::State {
    State(QString path,Mode mode) : directory(std::move(path)), live(mode==Mode::Desktop) {
        if (!live) {
            store.emplace(directory);
            directory = store->path();
            key = tmdbKey();
        }
    }
    QString directory, key;
    bool live, watching = false, saving = false, savingSettings = false;
    std::optional<Store> store;
    Folders folders;
    TrayModel tray;
    bool choosing = false;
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
    std::shared_ptr<CatalogueWatch> watch;
    std::unique_ptr<QSocketNotifier> notifier;
    void listen(Drawer *owner,std::shared_ptr<CatalogueWatch> next)
    {
        notifier.reset();
        watch = std::move(next);
        if (!watch || !watch->valid) {
            emit owner->notice("Automatic updates unavailable. Use Reload from disk.");
            return;
        }
        notifier = std::make_unique<QSocketNotifier>(watch->fd,QSocketNotifier::Read);
        QObject::connect(notifier.get(),&QSocketNotifier::activated,owner,[this] {
            watch->drain();
            dirty = true;
            if (!debounce.isActive()) debounce.start();
        });
    }
    bool suspended = false, dirty = false, reading = false;
    int finishRequest = 0;
    quint64 generation = 0, preferencesRead = 0;
    QList<QList<Record>> batches;
    int jobSize = 0, processed = 0, updated = 0;
    QStringList failures;
    int selected = -1;
    bool loading = false;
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
    // One destructive command at a time. Its projection and any associated
    // editor dismissal are published together, only after the store commits.
    using Receipt = std::function<bool()>;
    using Command = std::function<Receipt()>;
    bool write(Drawer *owner, const QString &label, Command command)
    {
        if (owner->busy() || !store) return false;
        auto work = [this,owner,command=std::move(command)](std::stop_token) -> Delivery {
            try {
                return [this,owner,apply=command()] {
                    ++generation;
                    const bool complete = apply();
                    saving = false;
                    emit owner->busyChanged();
                    emit owner->activityChanged();
                    emit owner->writeFinished(complete);
                };
            } catch (const std::exception &e) {
                return [this,owner,message=QString::fromUtf8(e.what())] {
                    saving = false;
                    emit owner->busyChanged();
                    emit owner->activityChanged();
                    emit owner->notice(message);
                    emit owner->writeFinished(false);
                };
            }
        };
        if (!live) {
            // Offline fixtures drive the same transaction without an event loop.
            const auto before = generation;
            work({})();
            return generation!=before;
        }
        saving = true;
        emit owner->busyChanged();
        emit owner->activityChanged();
        if (reliquary::jobs::submit(owner,label,Lane::Write,Priority::Control,std::move(work),
                {.resource=directory,.onFailure=[this,owner] {
                    saving=false;
                    emit owner->busyChanged();
                    emit owner->activityChanged();
                    emit owner->notice("Save interrupted. Check the catalogue before trying again.");
                    emit owner->writeFinished(false);
                }})) return true;
        saving = false;
        emit owner->busyChanged();
        emit owner->activityChanged();
        emit owner->notice("The save queue is busy. Retry your changes.");
        return false;
    }

    static Record commit(const Store &store, const Record &previous, Card card)
    {
        if (previous.card==card) return previous;
        card["updated"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        return store.save(card,previous.revision,0);
    }

    bool save(Drawer *owner, int source, Card card, Delivery apply, bool select=true,
              const std::shared_ptr<Scan> &scan={})
    {
        if (!store) return false;
        if (scan) scan->rows = rows;
        return write(owner,"tracker.card",
            [this,source,card,apply,select,store=*store,previous=rows.value(source),scan,
             selection=selectedId,scope=kind,filter=text,state=status,sort=order] {
                const auto record = commit(store,previous,card);
                // Only structural edits rebuild membership and duplicate keys.
                // Ordinary progress changes still update a single in-memory row.
                if (scan) {
                    if (source<0) scan->rows.append(record);
                    else scan->rows[source] = record;
                    scan->index.emplace(scan->rows);
                    scan->index->sorted(source<0 ? "Recent" : sort);
                }
                return [this,source,record,apply,select,selection,scope,filter,state,sort,scan] {
                    if (!scan) rows[source] = record;
                    if (select && selection==selectedId && scope==kind && filter==text && state==status && sort==order)
                        selectedId = record.card["id"].toString();
                    apply();
                    return true;
                };
            });
    }
};

Drawer::Drawer(const QString &root, Mode mode, QNetworkAccessManager *network)
    : d(std::make_unique<State>(root,mode))
{
    d->network = network;
    if (d->live) {
        if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
            connect(app,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state) {
                if (state==Qt::ApplicationActive && d->watching && d->watch && !d->watch->valid) {
                    d->dirty = true;
                    checkExternalChanges();
                }
            });
    }
    d->tray.cards = this;
    connect(this,&Drawer::dataChanged,&d->tray,&TrayModel::updated);
    connect(this,&Drawer::selectionChanged,this,&Drawer::traySelectionChanged);
    connect(this,&Drawer::trayChanged,this,&Drawer::traySelectionChanged);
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
QString Drawer::path() const { return d->directory; }
bool Drawer::tmdbConfigured() const { return !d->key.isEmpty(); }

static QVariantMap readPreferences(const auto &settings)
{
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

QVariantMap Drawer::preferences() const
{
    if (d->live) return readPreferences(reliquary::Settings{});
    return readPreferences(QSettings("tracker","tracker"));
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
    const auto ticket = ++d->finishRequest;
    if (!reliquary::jobs::submit(this,"tracker.finish",Lane::Io,Priority::Foreground,[this,url,ticket](std::stop_token) {
            const auto read = [&]() -> QVariantMap {
                using namespace reliquary::finish;
                QFile file(url.toLocalFile());
                if (!url.isLocalFile() || !url.host().isEmpty() || !QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
                    return {{"error","Choose a readable local finish file."}};
                const auto bytes = file.read(byteLimit+1);
                if (file.error()!=QFile::NoError) return {{"error","Could not read the finish."}};
                return decode(bytes,finishes());
            };
            return [this,ticket,data=read()] { emit finishReady(ticket,data); };
        })) QTimer::singleShot(0,this,[this,ticket] { emit finishReady(ticket,{{"error","Import queue busy. Try again."}}); });
    return ticket;
}

namespace {
const QMap<QString,QString> fields{
        {"stock","appearance/stock"}, {"compact","appearance/compact"}, {"finish","appearance/finish"},
        {"tab","startup/tab"}, {"order","startup/order"}};

QVariantMap writePreferences(const QVariantMap &values, const QVariantMap &expected)
{
    QSettings settings("tracker","tracker");
    settings.sync();
    if (settings.status()!=QSettings::NoError) return {{"error","Could not read settings."}};
    if (readPreferences(settings)!=expected) return {{"stale",true},{"error","Settings changed. Reload before saving."}};
    if (values==expected) return {};
    const auto source=values.value("finish").toString();
    if (source!=expected.value("finish") && !finishes().bases.contains(source) && reliquary::finish::decode(source.toUtf8(),finishes()).contains("error"))
        return {{"error","Choose a valid finish."}};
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
    return {};
}

bool writeKey(const QString &key)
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
    return true;
}
}

void Drawer::reloadPreferences()
{
    // The settings lane delivers every read. Only the newest one may
    // populate a settings window that closed and reopened in the meantime.
    const auto request = ++d->preferencesRead;
    auto work = [this,request](std::stop_token) -> Delivery {
        QSettings settings("tracker","tracker");
        settings.sync();
        if (settings.status()!=QSettings::NoError)
            return [this,request] {
                if (request==d->preferencesRead) emit preferencesLoaded("Could not read settings.");
            };
        QVariantMap snapshot;
        for (const auto &key : fields) snapshot.insert(key,settings.value(key));
        return [this,request,snapshot,key=tmdbKey()] {
            if (request!=d->preferencesRead) return;
            if (d->live)
                for (auto it=snapshot.cbegin();it!=snapshot.cend();++it)
                    reliquary::Settings{}.adopt(it.key(),it.value());
            d->key = key;
            emit settingsChanged();
            emit preferencesLoaded({});
        };
    };
    if (!d->live) return work({})();
    if (!reliquary::jobs::submit(this,"tracker.preferences.read",Lane::Settings,Priority::Foreground,work,
            {.onFailure=[this,request] {
                if (request==d->preferencesRead) emit preferencesLoaded("Settings read interrupted.");
            }}))
        emit preferencesLoaded("Settings queue busy. Retry loading.");
}

void Drawer::applyPreferences(const QVariantMap &values, const QVariantMap &expected,
                              bool changeKey, const QString &key)
{
    if (d->savingSettings) return;
    ++d->preferencesRead;
    d->savingSettings = true;
    emit busyChanged();
    auto work = [this,values,expected,changeKey,key=key.trimmed()](std::stop_token) {
        auto result = writePreferences(values,expected);
        if (result.isEmpty() && changeKey && !writeKey(key)) result["keyFailed"] = true;
        return [this,result,values,changeKey,key] {
            d->savingSettings = false;
            emit busyChanged();
            if (!result.contains("error")) {
                if (d->live)
                    for (auto it=fields.cbegin();it!=fields.cend();++it)
                        reliquary::Settings{}.adopt(it.value(),values.value(it.key()));
                if (changeKey && !result.contains("keyFailed")) d->key = key;
                emit settingsChanged();
            }
            emit preferencesSaved(result);
            emit writeFinished(result.isEmpty());
        };
    };
    if (!d->live) return work({})();
    if (!reliquary::jobs::submit(this,"tracker.preferences.save",Lane::Settings,Priority::Control,work,
            {.onFailure=[this] {
                d->savingSettings=false;
                emit busyChanged();
                emit preferencesSaved({{"error","Save interrupted. Check settings."}});
                emit writeFinished(false);
            }})) {
        d->savingSettings = false;
        emit busyChanged();
        emit preferencesSaved({{"error","Settings queue busy. Try again."}});
    }
}

// Synchronous fixture helpers are never exposed to the desktop.
QVariantMap Drawer::savePreferences(const QVariantMap &values, const QVariantMap &expected)
{
    Q_ASSERT(!d->live);
    const auto result = writePreferences(values,expected);
    if (result.isEmpty()) emit settingsChanged();
    return result;
}

bool Drawer::saveTmdbKey(const QString &key)
{
    Q_ASSERT(!d->live);
    if (!writeKey(key)) return false;
    d->key = key.trimmed();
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
bool Drawer::saving() const { return d->saving || d->savingSettings; }
bool Drawer::refreshing() const { return d->jobSize>0; }
bool Drawer::busy() const { return refreshing() || d->loading || d->saving; }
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
QAbstractItemModel *Drawer::trayModel() const { return &d->tray; }
int Drawer::trayCount() const { return d->tray.rowCount(); }
QVariantMap Drawer::folderRows() const { return d->tray.layout.covers; }
int Drawer::traySelection() const { return d->tray.layout.positions.value(d->selected,-1); }
int Drawer::sourceRow(int row) const { return d->tray.layout.rows.value(row).card; }
QString Drawer::folderAt(int row) const { return d->tray.layout.rows.value(row).folder; }

void Drawer::pickingFolder(bool picking, const QString &id)
{
    d->choosing = picking;
    d->picking = id;
    rebuildTray();
}

void Drawer::rebuildTray(bool replaced, int removed)
{
    TrayLayout layout;
    if (!d->folders.items.isEmpty() && d->status!="archive" && (d->kind.isEmpty() || d->kind=="anime"))
        layout = d->catalogue.tray(d->visible,d->visiblePosition,d->folders.items,
                                   d->text,d->status,d->choosing,d->picking);
    else if (d->tray.layout.rows.isEmpty() && d->tray.layout.positions.isEmpty()) return;
    d->tray.replace(std::move(layout),replaced,removed);
    emit trayChanged();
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
    if (busy() || !d->store) return {};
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
        const bool accepted = d->write(this,"tracker.folder",[this,store=*d->store,next,id,remove]() mutable {
            store.saveFolders(next);
            return [this,next,id,remove] {
                d->folders = next;
                rebuildTray();
                emit foldersChanged();
                emit folderSaved(id,remove);
                return true;
            };
        });
        return accepted ? id : QString{};
    } catch (const std::exception &e) { emit notice(e.what()); return {}; }
}

bool Drawer::markComplete(const QString &id, bool completed)
{
    if (busy()) return false;
    const auto source = d->catalogue.byId.value(id,-1);
    if (source<0 || member(id)["unavailable"].toBool()) return false;
    try {
        auto card = d->rows.at(source).card;
        card["status"] = completed ? "completed" : position(card).isEmpty() ? "planned" : "active";
        return d->save(this,source,card,[this,source,id] {
            d->summaries[source].clear();
            d->catalogue.update(source,d->rows.at(source).card);
            const int row = d->visiblePosition.at(source);
            if (row>=0 && !d->accepts(source)) removeVisible(row);
            else if (row>=0) emit dataChanged(index(row),index(row),{Qt::UserRole});
            else projectRows();
            if (d->selectedId==id) emit selectionChanged();
        },false);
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
    d->watching = true;
    if (!d->live) {
        d->drafts.attach(path());
        d->history.attach(path(),shouldInitialize(*d->store));
        d->listen(this,std::make_shared<CatalogueWatch>(path()));
        return;
    }
    d->loading = true;
    const bool explicitPath=!d->directory.isEmpty();
    if (explicitPath) readCatalogue(path(),Read::Reload);
    reliquary::settingsReady(this,[this,explicitPath] {
        if (d->directory.isEmpty())
            d->directory = reliquary::Settings{}.value("catalogue",QDir::homePath()+"/.tracker").toString();
        if (d->kind.isEmpty() && d->status.isEmpty() && d->order=="Recent") {
            const auto order=preferences().value("order").toString();
            if (order!=d->order) {
                d->order=order;
                if (d->store) projectRows();
            }
        }
        emit settingsChanged();
        if (!explicitPath) readCatalogue(path(),Read::Reload);
        // Provider credentials are independent of catalogue publication.
        // A newer settings read or edit owns the resulting configuration.
        const auto config=reliquary::Settings{}.fileName();
        if (!config.isEmpty() && !d->preferencesRead) {
            using namespace reliquary::jobs;
            request(this,"tracker.provider",Lane::Io,Priority::Visible,
                [config](std::stop_token) {
                    return tmdbKey(QFileInfo(config).dir().filePath("tmdb.key"));
                },[this](QString key) {
                    if (d->preferencesRead || d->key==key) return;
                    d->key=std::move(key);
                    emit settingsChanged();
                });
        }
        reliquary::jobs::dispatch();
    });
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

void Drawer::readCatalogue(const QString &directory, Read reason)
{
    const bool background = reason==Read::Watch;
    const bool switching = !d->store || QDir::cleanPath(directory)!=path();
    if (background) d->reading = true;
    else {
        // A manual read supersedes a speculative reconciliation.
        d->reading = false;
        d->loading = true;
        emit busyChanged();
        emit activityChanged();
    }
    if (!switching) d->dirty = false;
    auto scan = std::make_shared<Scan>();
    scan->store = d->store;
    const auto previous = switching ? QList<Record>{} : d->rows;
    const bool attaching = switching && d->watching;
    const bool rearm = d->watching && (attaching || !d->watch || !d->watch->valid);
    auto open = [scan,directory,switching,rearm](std::stop_token) -> Delivery {
        try {
            if (switching) scan->store.emplace(directory);
            if (rearm) scan->watch = std::make_shared<CatalogueWatch>(scan->store->path());
        } catch (const std::exception &e) {
            scan->failed = true;
            scan->errors << e.what();
        }
        return {};
    };
    auto read = [scan,previous](std::stop_token stop) -> Delivery {
        if (!scan->store || scan->failed) return {};
        try {
            scan->rows = scan->store->load(scan->errors,previous,stop);
            if (stop.stop_requested()) return {};
            try { scan->folders = scan->store->folders(); }
            catch (const std::exception &e) { scan->errors << e.what(); }
        } catch (const std::exception &e) {
            scan->failed = true;
            scan->errors << e.what();
        }
        return {};
    };
    auto attach = [scan,attaching](std::stop_token) -> Delivery {
        if (attaching && scan->store) {
            scan->drafts = Drafts::read(scan->store->path());
            scan->initialize = shouldInitialize(*scan->store);
        }
        return {};
    };
    auto sort = [scan,previous,byId=d->catalogue.byId,switching,order=d->order](std::stop_token) -> Delivery {
        if (scan->failed) return {};
        const auto differs = [&](const Record &row) {
            const int i = byId.value(row.card["id"].toString(),-1);
            return i<0 || previous.at(i).revision!=row.revision;
        };
        if (switching || scan->rows.size()!=previous.size() ||
            std::any_of(scan->rows.cbegin(),scan->rows.cend(),differs)) {
            scan->index.emplace(scan->rows);
            scan->index->sorted(order);
        }
        return {};
    };
    auto apply = [this,scan,switching,attaching,reason,background,generation=d->generation](bool ready) {
        if (background) {
            d->reading = false;
            if (d->dirty || generation!=d->generation || busy() || suspended()) {
                d->dirty = true;
                d->debounce.start();
                return;
            }
        }
        if (ready && !scan->failed) {
            if (switching) {
                const bool initial = !d->store;
                d->store = std::move(scan->store);
                d->directory = d->store->path();
                d->selectedId.clear();
                d->picks.clear();
                d->choosing = false;
                d->picking.clear();
                if (!initial) d->clearFilters();
                if (attaching) {
                    d->drafts.install(std::move(scan->drafts),d->live);
                    d->history.attach(path(),scan->initialize);
                } else d->drafts.attach({});
            }
            if (scan->watch) d->listen(this,std::move(scan->watch));
            const bool changed = switching || scan->folders.revision!=d->folders.revision;
            if (changed) d->folders = std::move(scan->folders);
            if (scan->index) {
                ++d->generation;
                rebuild(scan.get());
            } else if (reason==Read::Reload && d->order=="Recent") projectRows();
            if (changed) {
                if (!scan->index) rebuildTray();
                emit foldersChanged();
            }
            if (switching) emit pathChanged();
            if (reason==Read::Choose) {
                if (!reliquary::jobs::submit(this,"tracker.location",Lane::Settings,Priority::Control,
                        [this,root=path()](std::stop_token) {
                            QSettings settings("tracker","tracker");
                            settings.setValue("catalogue",root);
                            settings.sync();
                            return [this,root,ok=settings.status()==QSettings::NoError] {
                                if (ok) reliquary::Settings{}.adopt("catalogue",root);
                                else emit notice("Opened for this session. Could not save the location.");
                            };
                        },{.onFailure=[this]{ emit notice("Could not confirm the saved location."); }}))
                    emit notice("Opened for this session. Could not save the location.");
            }
        }
        if (!background) {
            d->loading = false;
            emit busyChanged();
            emit activityChanged();
        }
        if (!scan->errors.isEmpty()) emit report(scan->errors.join('\n'));
    };
    auto publish = [this,scan,switching,apply] {
        if (switching && d->store && !scan->failed) {
            emit catalogueChanging();
            if (!d->drafts.flush()) {
                if (d->drafts.inFlight())
                    connect(&d->drafts,&Drafts::settled,this,apply,Qt::SingleShotConnection);
                else apply(false);
                return;
            }
        }
        apply(true);
    };
    if (!d->watching && !d->live) {
        open({}); read({}); attach({}); sort({}); publish();
        return;
    }
    std::vector<Step> plan{
        {"open",Lane::Io,{},open},
        {"cards",Lane::Io,{0},read},
        {"index",Lane::Cpu,{1},sort}
    };
    std::vector<unsigned> inputs{2};
    if (attaching) {
        plan.push_back({"drafts",Lane::Io,{0},attach});
        inputs.push_back(3);
    }
    plan.push_back({"publish",Lane::Cpu,inputs,[publish](std::stop_token) { return publish; }});
    if (!submitGraph(this,"tracker.catalogue",background ? Priority::Idle : Priority::Foreground,std::move(plan),
            {.onFailure=[this,background] {
                if (background) d->reading=false;
                else {
                    d->loading=false;
                    emit busyChanged();
                    emit activityChanged();
                }
                emit notice("Catalogue read interrupted. Reload to try again.");
            }})) {
        if (background) {
            d->reading = false;
            d->dirty = true;
            d->debounce.start();
        } else {
            d->loading = false;
            emit busyChanged();
            emit activityChanged();
            emit notice("Read queue busy. Reload to try again.");
        }
    }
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
    d->rows = std::move(scan->rows);
    d->catalogue = std::move(*scan->index);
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
        rebuildTray();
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
    rebuildTray(true);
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
    rebuildTray(true,row);
    emit resultsChanged();
}

void Drawer::updateSource(int source)
{
    const int row = d->visiblePosition.at(source);
    d->summaries[source].clear();
    const bool renamed = d->catalogue.update(source,d->rows.at(source).card);
    if (row<0) {
        // A filtered draft may have become a match after the edit.
        if (d->accepts(source)) projectRows();
        return;
    } else if (!d->accepts(source)) {
        removeVisible(row);
    } else if (d->order=="Recent") {
        // Save recency now, but keep a repeat click on the same card. The next
        // filter, explicit sort or reload takes a fresh ordering snapshot.
        d->selected = d->visiblePosition.value(d->catalogue.byId.value(d->selectedId,-1),-1);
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
            d->selected = d->visiblePosition.value(d->catalogue.byId.value(d->selectedId,-1),-1);
            endMoveRows();
        } else d->selected = d->visiblePosition.value(d->catalogue.byId.value(d->selectedId,-1),-1);
        // A rename may cross a cover without crossing another card.
        if (renamed || next!=row) rebuildTray(next!=row);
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
        d->save(this,source,card,[this,source] { updateSource(source); });
    } catch (const std::exception &e) { emit notice(e.what()); }
}

bool Drawer::progress(QString text, bool repeat)
{
    if (busy() || selected()<0 || d->current().card["archived"].toBool()) return false;
    try {
        auto card = d->current().card;
        setProgress(card,text,repeat);
        const int source = d->visible.at(selected());
        return d->save(this,source,card,[this,source] { updateSource(source); });
    } catch (const std::exception &e) { emit notice(e.what()); return false; }
}

QString Drawer::aniListId(const QString &input, const QString &kind) const
{
    return providerId("anilist",input,kind);
}

static QVariantMap validateDraft(const QVariantMap &draft, bool create, const QList<Record> &rows)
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
        for (const auto &row : rows) {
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

QVariantMap Drawer::draftIssue(const QVariantMap &draft, bool create) const
{
    return validateDraft(draft,create,d->rows);
}

bool Drawer::edit(const QVariantMap &changes, bool create, const QString &key)
{
    if (!create && selected()<0) return false;
    return editSource(create ? -1 : d->visible.at(selected()),changes,key);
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
    return editSource(source,changes,id);
}

void Drawer::saveAllDrafts(const QVariantMap &patches)
{
    if (busy() || !d->store) return;
    const auto keys = d->drafts.keys();
    QHash<QString,QVariantMap> entries;
    QHash<QString,quint64> versions;
    for (const auto &key : keys) {
        entries.insert(key,d->drafts.get(key));
        versions.insert(key,d->drafts.version(key));
    }
    d->write(this,"tracker.drafts.commit",
        [this,store=*d->store,keys,entries,versions,patches,rows=d->rows,byId=d->catalogue.byId,sort=d->order]() mutable {
            // Validate each against earlier successes. One conflicting card
            // never rolls back another or discards its raw input.
            QStringList failures, saved;
            for (const auto &key : keys) {
                const auto entry = entries.value(key);
                const auto patch = patches.value(key).toMap();
                const bool create = entry["creating"].toBool();
                try {
                    const int source = create ? -1 : byId.value(key,-1);
                    if (!create && (source<0 || rows.at(source).card["archived"].toBool() ||
                        QString::fromLatin1(rows.at(source).revision.toHex())!=entry["card"].toMap()["revision"].toString()))
                        fail("The original card changed or is missing.");
                    if (!entry["partsEditor"].toBool()) {
                        const auto issue = validateDraft(patch,create,rows);
                        if (!issue.isEmpty()) fail(issue["message"].toString());
                    }
                    const auto previous = rows.value(source);
                    const auto record = State::commit(store,previous,editCard(previous.card,Card::fromVariantMap(patch)));
                    if (create) rows.append(record);
                    else rows[source] = record;
                    saved << key;
                } catch (const std::exception &e) {
                    failures << entry["title"].toString().left(65)+" — "+e.what();
                }
            }
            auto scan = std::make_shared<Scan>();
            if (!saved.isEmpty()) {
                scan->rows = std::move(rows);
                scan->index.emplace(scan->rows);
                scan->index->sorted(sort);
            }
            return [this,scan,versions,saved,failures] {
                if (scan->index) rebuild(scan.get());
                QStringList cleared;
                for (const auto &key : saved)
                    if (d->drafts.version(key)==versions.value(key)) {
                        d->drafts.remove(key);
                        cleared << key;
                    }
                emit draftsSaved(cleared);
                d->drafts.flush();
                const auto summary = QString("Saved %1. Remaining drafts: %2.").arg(saved.size()).arg(d->drafts.keys().size());
                if (failures.isEmpty()) emit notice(summary);
                else emit report(summary+"\n\n"+failures.join('\n'));
                return failures.isEmpty();
            };
        });
}

bool Drawer::editSource(int source, const QVariantMap &changes, const QString &key)
{
    if (busy()) return false;
    try {
        const bool create = source<0;
        const auto previous = create ? Card{} : d->rows.at(source).card;
        const auto card = editCard(previous,QJsonObject::fromVariantMap(changes));
        const bool archive = !create && card["archived"].toBool()!=previous["archived"].toBool();
        const bool structural = create || card["kind"]!=previous["kind"] ||
            card["parts"]!=previous["parts"] || needsReview(card)!=needsReview(previous) ||
            card["trackParts"]!=previous["trackParts"];
        const auto scan = archive || structural ? std::make_shared<Scan>() : nullptr;
        return d->save(this,source,card,
            [this,source,key,create,archive,scan,submitted=d->drafts.version(key)] {
                const int row = d->visiblePosition.value(source,-1);
                if (create && d->selectedId==scan->rows.last().card["id"].toString()) {
                    d->clearFilters();
                    emit locate(d->selectedId);
                }
                if (archive && row>=0) {
                    d->rows = std::move(scan->rows);
                    d->catalogue = std::move(*scan->index);
                    d->summaries.fill({},d->rows.size());
                    removeVisible(row);
                    if (rowCount()) emit dataChanged(index(0),index(rowCount()-1),{Qt::UserRole});
                    emit selectionChanged();
                } else if (scan) rebuild(scan.get());
                else updateSource(source);
                if (!key.isEmpty() && d->drafts.version(key)==submitted) {
                    d->drafts.remove(key);
                    emit draftsSaved({key});
                    d->drafts.flush();
                }
            },create || d->visiblePosition.value(source,-1)>=0,scan);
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
    d->cancel = std::make_shared<std::atomic_bool>(false);
    emit busyChanged();
    emit activityChanged();
    nextBatch();
}

void Drawer::stopRefresh()
{
    if (!refreshing()) return;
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
    if (d->saving) return "Saving…";
    if (!refreshing()) return {};
    return QString("%1 / %2 checked").arg(d->processed).arg(d->jobSize);
}

void Drawer::nextBatch()
{
    if (d->batches.isEmpty()) {
        const int count = d->jobSize;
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
        const auto query = batchRequest(batch,series ? d->key : QString{});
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
            auto apply = [this,series](const RefreshResult &result) {
                d->applying = false;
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
            };
            if (!reliquary::jobs::submit(this,"tracker.refresh",Lane::Write,Priority::Foreground,
                    [store=*d->store,batch,payload=reply->readAll(),cancel=d->cancel,apply](std::stop_token) {
                        return [apply,result=commitRefresh(store,batch,payload,cancel)] { apply(result); };
                    },{.resource=path(),.onFailure=[this] {
                        d->applying=false;
                        d->failures << "Refresh interrupted. Check the catalogue.";
                        d->batches.clear();
                        nextBatch();
                    }})) {
                d->applying = false;
                d->failures << "The save queue is busy. Retry the refresh.";
                d->batches.clear();
                nextBatch();
            }
        });
    } catch (const std::exception &e) {
        d->failures << e.what();
        d->batches.clear();
        nextBatch();
    }
}

void Drawer::compare(QObject *service)
{
    const auto *account = qobject_cast<Account *>(service);
    const auto entries = account ? account->snapshot() : QJsonArray{};
    cancel(this,"tracker.compare");
    if (entries.isEmpty()) return emit comparisonReady({});
    auto work = [this,rows=d->rows,entries](std::stop_token) -> Delivery {
        try {
            QVariantList results;
            for (const auto &offer : compareAccount(rows,entries)) results << offer.description;
            return [this,results] { emit comparisonReady(results); };
        } catch (const std::exception &e) {
            return [this,error=QString::fromUtf8(e.what())] {
                emit comparisonReady({});
                emit notice(error);
            };
        }
    };
    if (!d->live) return work({})();
    if (!reliquary::jobs::submit(this,"tracker.compare",Lane::Cpu,Priority::Visible,work)) {
        emit comparisonReady({});
        emit notice("Comparison queue busy. Retry opening the list.");
    }
}

bool Drawer::applyEntry(QObject *service, QString id, bool changeStatus)
{
    const auto *account = qobject_cast<Account *>(service);
    if (busy() || !d->store || !account) return false;
    return d->write(this,"tracker.compare.apply",
        [this,id,changeStatus,entries=account->snapshot(),rows=d->rows,store=*d->store,
         sort=d->order,selection=d->selectedId]() mutable -> State::Receipt {
            // Re-evaluate against the admitted snapshot, including previous
            // changes to other parts. Store guards the actual disk revision.
            for (auto offer : compareAccount(rows,entries)) {
                const auto &view = offer.description;
                if (view["id"]!=id || view.contains("warning")) continue;
                if (changeStatus && view["statusChoice"].toBool()) offer.change["status"]=view["state"].toString();
                else if (!view.contains("action")) break;
                const auto record = State::commit(store,rows.value(offer.row),offer.change);
                if (offer.row<0) rows.append(record);
                else rows[offer.row] = record;
                auto scan = std::make_shared<Scan>();
                scan->rows = std::move(rows);
                scan->index.emplace(scan->rows);
                scan->index->sorted(sort);
                return [this,scan,selection,target=record.card["id"].toString()] {
                    if (d->selectedId==selection) d->selectedId = target;
                    rebuild(scan.get());
                    emit comparisonApplied();
                    return true;
                };
            }
            fail("No applicable change. Refresh the comparison.");
        });
}
