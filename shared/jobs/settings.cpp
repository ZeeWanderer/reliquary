module;
#include <QCoreApplication>
#include <QPointer>
#include <atomic>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <memory>
#include <stop_token>
#include <utility>

module reliquary.settings;
import reliquary.jobs;

namespace reliquary {
namespace {
struct Initial {
    QVariantMap values;
    QString path;
    std::atomic_bool available=false;
};

void patch(QVariantMap &values, const QString &key, const QVariant &value)
{
    if (value.isValid()) {
        values.insert(key,value);
        return;
    }
    values.remove(key);
    const auto prefix=key+"/";
    auto it=values.lowerBound(prefix);
    while (it!=values.end() && it.key().startsWith(prefix)) it=values.erase(it);
}

struct Change {
    QString name;
    QVariant value;
};

void merge(QList<Change> &changes, const QString &key, const QVariant &value)
{
    // A drag can change several settings repeatedly while storage is busy.
    // Keep one patch per key without moving it across a subtree removal.
    for (auto it=changes.rbegin();it!=changes.rend();++it) {
        if (it->name==key && it->value.isValid()) {
            it->value=value;
            return;
        }
        if (!it->value.isValid() || !value.isValid()) break;
    }
    changes.append({key,value});
}

// Only the serial settings lane touches this state. An unsuccessful patch
// must be replayed *before* later edits, including children of removed groups.
struct Writer {
    QList<Change> pending;

    bool apply(const QList<Change> &changes)
    {
        for (const auto &change:changes) merge(pending,change.name,change.value);
        if (pending.isEmpty()) return true;
        QSettings file;
        for (const auto &change:std::as_const(pending)) {
            if (change.value.isValid()) file.setValue(change.name,change.value);
            else file.remove(change.name);
        }
        file.sync();
        if (file.status()!=QSettings::NoError) return false;
        pending.clear();
        return true;
    }
};

struct Receipt { bool saved=false; };

struct Projection final : QObject {
    std::shared_ptr<Initial> initial=std::make_shared<Initial>();
    QVariantMap values;
    QString path;
    QList<Change> overrides;
    QList<Change> dirty;
    bool queued=false;
    std::shared_ptr<Writer> writer=std::make_shared<Writer>();
    std::shared_ptr<Receipt> latest;
    int outstanding=0;
    struct Waiter { QPointer<QObject> owner; std::function<void()> ready; };
    QList<Waiter> waiting;

    Projection():QObject(qApp)
    {
        connect(qApp,&QCoreApplication::aboutToQuit,this,[this]{flush();});
    }

    void load()
    {
        bool accepted=jobs::submit(this,"settings.read",jobs::Lane::Settings,jobs::Priority::Control,
            [this,start=initial](std::stop_token) {
                QSettings file;
                start->path=file.fileName();
                for (const auto &key:file.allKeys()) start->values.insert(key,file.value(key));
                start->available=true;
                return [this]{adopt();};
            },{.resource="settings",.onFailure=[this] {
                initial=std::make_shared<Initial>();
                adopt();
            }});
        if (!accepted) initial.reset();
    }

    void adopt()
    {
        if (!initial) return;
        values=std::move(initial->values);
        path=std::move(initial->path);
        initial.reset();
        for (auto &change:overrides) patch(values,change.name,change.value);
        overrides.clear();
        for (auto &waiter:std::exchange(waiting,{}))
            if (waiter.owner) waiter.ready();
    }

    void change(QString key,QVariant value,bool persist)
    {
        patch(values,key,value);
        if (initial) merge(overrides,key,value);
        if (!persist) return;
        merge(dirty,key,value);
        if (!std::exchange(queued,true))
            QTimer::singleShot(0,this,[this] { if (queued) flush(); });
    }

    void flush(bool force=false,bool exiting=false)
    {
        queued=false;
        if (outstanding && !force) return;
        // A retry with no changes is cheap if the worker already succeeded.
        // During teardown the event loop can no longer deliver its receipt.
        if (dirty.isEmpty() && !(force && latest && !latest->saved && (!outstanding || exiting))) return;
        const auto changes=std::exchange(dirty,{});
        latest=std::make_shared<Receipt>();
        const auto complete=[this,receipt=latest](bool saved) {
            --outstanding;
            receipt->saved=saved;
            flush();
        };
        const bool accepted=jobs::request(this,"settings.patch",jobs::Lane::Settings,jobs::Priority::Control,
            [writer=writer,changes](std::stop_token) { return writer->apply(changes); },
            complete,{.resource="settings",.onFailure=[complete] { complete(false); }});
        if (accepted) ++outstanding;
        else dirty=changes;
    }
};

QPointer<Projection> active;
}

void startSettings()
{
    if (active) return;
    active=new Projection;
    jobs::beforeDrain([] { if (active) active->flush(true,true); });
    active->load();
}

bool settingsLoaded() { return !active || !active->initial; }

bool adoptReadySettings()
{
    // Startup only. A late load may update untouched preferences, never
    // re-map a visible window or overwrite edits made with defaults.
    jobs::dispatch();
    if (!active || !active->initial) return true;
    if (!active->initial->available.load()) return false;
    active->adopt();
    return true;
}

void settingsReady(QObject *owner,std::function<void()> ready)
{
    if (!active || !active->initial) ready();
    else active->waiting.append({owner,std::move(ready)});
}

void saveSettings(QObject *owner,std::function<void(bool)> done)
{
    if (!active) { done(true); return; }
    active->flush(true);
    // A later save may finish before this queued callback gets a turn.
    jobs::fence(owner,[done=std::move(done),receipt=active->latest] {
        done(!receipt || receipt->saved);
    },"settings");
}

QVariant Settings::value(const QString &key,const QVariant &fallback) const
{
    if (!active) return QSettings().value(prefix+key,fallback);
    return active->values.value(prefix+key,fallback);
}
bool Settings::contains(const QString &key) const
{
    if (!active) return QSettings().contains(prefix+key);
    return active->values.contains(prefix+key);
}
QStringList Settings::keys(const QString &start) const
{
    const auto match=prefix+start;
    QStringList result;
    if (active) {
        const auto &values=std::as_const(active->values);
        for (auto it=values.lowerBound(match); it!=values.end() && it.key().startsWith(match); ++it)
            result.append(it.key().mid(prefix.size()));
    } else {
        for (const auto &key:QSettings().allKeys())
            if (key.startsWith(match)) result.append(key.mid(prefix.size()));
    }
    return result;
}
void Settings::setValue(const QString &key,const QVariant &value)
{
    if (!active) QSettings().setValue(prefix+key,value);
    else active->change(prefix+key,value,true);
}
void Settings::adopt(const QString &key,const QVariant &value)
{
    if (active) active->change(prefix+key,value,false);
}
void Settings::remove(const QString &key)
{
    if (!active) QSettings().remove(prefix+key);
    else active->change(prefix+key,{},true);
}
QString Settings::fileName() const {return active ? active->path : QSettings().fileName();}
void Settings::beginGroup(const QString &name) { prefix+=name+"/"; }
void Settings::endGroup()
{
    if (!prefix.isEmpty()) prefix.truncate(prefix.lastIndexOf('/',-2)+1);
}
}
