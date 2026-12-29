#include "historymodel.h"
#include <QTimer>
#include <algorithm>
#include <stdexcept>

import refspec.git;
import refspec.requests;

namespace jobs = reliquary::jobs;

using refspec::batchSize;

struct HistoryModel::Seed {
    QString path;
    refspec::Cursor start;
    refspec::Page page;
    QList<refspec::HistoryBlock> blocks;
    QMap<int,refspec::Page> pinned;
};

HistoryModel::Result HistoryModel::read(const QString &path,const QStringList &tips,const QString &mode,
                                        const QString &query,std::stop_token token,const QStringList &anchors,
                                        const QHash<QString,int> &tipsByOrigin,bool tracked,bool firstParent,bool topology)
{
    refspec::Cursor cursor{tips.value(0)};
    if (tips.size()>1) {
        cursor.tips = tips;
        cursor.merged = true;
    }
    if (mode.isEmpty()) cursor.reach = {tipsByOrigin,tracked};
    cursor.firstParent=firstParent;
    cursor.topology=topology;
    cursor.mode = mode;
    cursor.query = query;
    auto seed = std::make_shared<Seed>(Seed{path,cursor,refspec::history(path,cursor,token)});
    // A refresh may move either endpoint outside the initial page. Read only
    // the needed blocks and reuse the walk for the full-range scroll rail.
    for (const auto &oid : anchors) {
        if (oid.isEmpty() || seed->page.next.start.isEmpty()) continue;
        if (std::ranges::any_of(seed->page.rows,[&](const QVariant &row){ return row.toMap()["id"]==oid; })) continue;
        if (seed->blocks.isEmpty()) seed->blocks = refspec::historyIndex(path,cursor,token);
        const auto id = QByteArray::fromHex(oid.toLatin1());
        for (int i=1;i<seed->blocks.size();++i) {
            const auto &block = seed->blocks.at(i);
            const auto pos = block.ids.indexOf(id);
            if (pos<0 || pos%id.size()) continue;
            if (!seed->pinned.contains(i)) seed->pinned.insert(i,refspec::history(path,cursor,token,block));
            break;
        }
    }
    return seed;
}

struct HistoryModel::State {
    HistoryModel &model;
    QString path;
    refspec::Cursor start;
    QList<refspec::HistoryBlock> blocks;
    // Sequential cursors keep scrolling available while the full walk is running
    // or if it exceeds the time or memory budget.
    QList<refspec::Cursor> cursors;
    QMap<int,QVariantList> cache;
    QList<int> age;
    int count = 0, total = -1, tracks = 1;
    int opening = -1;
    int first = 0, last = 0, selected = 0, base = -1, fetching = -1;
    qreal offset = 0;
    bool active = false, counting = false, countFailed = false;
    std::stop_source countStop, readStop;
    QTimer delay;
    QString error;

    State(HistoryModel &owner,Seed &seed) : model(owner), path(seed.path), start(seed.start)
    {
        delay.setSingleShot(true);
        QObject::connect(&delay,&QTimer::timeout,&model,[this]{ request(); });
        cursors.append(start);
    }

    ~State() { countStop.request_stop(); readStop.request_stop(); }

    void extend(int size)
    {
        if (size<=count) return;
        model.beginInsertRows({},count,size-1);
        count = size;
        model.endInsertRows();
    }

    void countHistory()
    {
        if (!active || counting || total>=0 || countFailed) return;
        counting = true;
        countStop = {};
        const auto token = countStop.get_token();
        using Blocks = QList<refspec::HistoryBlock>;
        auto publish=[this,token](Blocks result) {
            if (token.stop_requested()) return;
            counting = false;
            const int size = result.isEmpty() ? 0 :
                (result.size()-1)*batchSize+result.constLast().ids.size()*2/start.start.size();
            if (size<count || result.isEmpty()) {
                countFailed = true;
                emit model.extentChanged();
                return;
            }
            blocks = std::move(result);
            cursors.clear();
            total = size;
            extend(total);
            emit model.extentChanged();
            plan();
        };
        auto read=[path=path,cursor=start,token]() -> Blocks {
            try { return refspec::historyIndex(path,cursor,token); }
            catch (const std::exception &) { return {}; }
        };
        if (!refspec::request(&model,"refspec.history.index",jobs::Priority::Prefetch,std::move(read),publish,{},countStop))
            publish({});
    }

    int wanted() const
    {
        if (!active || !count || !error.isEmpty()) return -1;
        const auto available = blocks.isEmpty() ? cursors.size() : blocks.size();
        const auto missing = [&](int i) { return i>=0 && i<available && !cache.contains(i); };
        if (opening>=0 && missing(opening/batchSize)) return opening/batchSize;
        for (int i=first/batchSize;i<=last/batchSize;++i)
            if (missing(i)) return i;
        // One lead-in in either direction, with visible rows taking priority.
        if (missing((last+24)/batchSize)) return (last+24)/batchSize;
        if (first>=24 && missing((first-24)/batchSize)) return (first-24)/batchSize;
        return -1;
    }

    jobs::Priority pagePriority(int batch) const
    {
        if (opening>=0 && opening/batchSize==batch) return jobs::Priority::Foreground;
        if (first/batchSize<=batch && batch<=last/batchSize) return jobs::Priority::Visible;
        return jobs::Priority::Prefetch;
    }

    void plan()
    {
        const int next = wanted();
        if (next==fetching) {
            if (next>=0) jobs::prioritize(&model,"refspec.history.page",pagePriority(next));
            return;
        }
        readStop.request_stop();
        jobs::cancel(&model,"refspec.history.page");
        fetching = -1;
        delay.stop();
        if (next>=0) {
            fetching = next;
            delay.start(22);
        }
    }

    void request()
    {
        const int batch = fetching;
        if (!active || batch<0) return;
        readStop = {};
        const auto token = readStop.get_token();
        using Answer = std::pair<refspec::Page,QString>;
        auto publish=[this,token,batch](Answer result) {
            if (token.stop_requested()) return;
            fetching = -1;
            auto [page,reason] = std::move(result);
            if (page.rows.isEmpty() || (total>=0 && page.rows.size()!=qMin(batchSize,total-batch*batchSize))) {
                error = reason.isEmpty() ? "History changed. Refresh the project." : reason;
                emit model.extentChanged();
                return;
            }
            install(batch,std::move(page));
            plan();
        };
        const auto cursor = blocks.isEmpty() ? cursors.at(batch) : start;
        const auto block = blocks.value(batch);
        auto read=[path=path,cursor,block,token]() -> Answer {
            try { return {refspec::history(path,cursor,token,block),{}}; }
            catch (const std::exception &e) { return {{},QString::fromUtf8(e.what())}; }
        };
        if (!refspec::request(&model,"refspec.history.page",pagePriority(batch),std::move(read),publish,{},readStop))
            publish({{},"Busy. Retry loading this page."});
    }

    void install(int batch,refspec::Page page)
    {
        const int begin = batch*batchSize;
        const int end = begin+page.rows.size();
        if (blocks.isEmpty() && batch+1==cursors.size()) {
            if (page.next.start.isEmpty()) total = end;
            else cursors.append(page.next);
        }
        for (const auto &row : std::as_const(page.rows))
            tracks = qMax(tracks,row.toMap().value("tracks").toInt());
        cache.insert(batch,std::move(page.rows));
        age.append(batch);
        extend(end);
        if (end>begin) emit model.dataChanged(model.index(begin),model.index(end-1));
        emit model.extentChanged();
        // Keep the inspector and comparison endpoints valid when scrubbing away.
        for (int i=0;age.size()>6 && i<age.size();) {
            const int old = age.at(i);
            if (old==batch || (old==selected/batchSize) || (base>=0 && old==base/batchSize) ||
                (old>=first/batchSize && old<=last/batchSize)) { ++i; continue; }
            age.removeAt(i);
            cache.remove(old);
            emit model.dataChanged(model.index(old*batchSize),model.index(qMin(count,(old+1)*batchSize)-1));
        }
    }
};

HistoryModel::HistoryModel(Result seed) : d(std::make_unique<State>(*this,*seed))
{
    d->install(0,std::move(seed->page));
    if (!seed->blocks.isEmpty()) {
        d->blocks = std::move(seed->blocks);
        d->cursors.clear();
        d->total = (d->blocks.size()-1)*batchSize+d->blocks.constLast().ids.size()*2/d->start.start.size();
        d->extend(d->total);
        for (auto [i,page] : seed->pinned.asKeyValueRange()) d->install(i,std::move(page));
    }
}
HistoryModel::~HistoryModel() = default;
int HistoryModel::rowCount(const QModelIndex &parent) const { return parent.isValid() || !d ? 0 : d->count; }
QHash<int,QByteArray> HistoryModel::roleNames() const { return {{Qt::UserRole,"entry"}}; }
QVariant HistoryModel::data(const QModelIndex &index,int role) const
{
    if (role!=Qt::UserRole || !index.isValid()) return {};
    return row(index.row());
}
void HistoryModel::restoreRowOffset(qreal offset) { d->offset = qMax(0.,offset); }
int HistoryModel::tracks() const { return d->tracks; }
int HistoryModel::total() const { return d->total; }
QString HistoryModel::problem() const { return d->error; }
QVariantMap HistoryModel::row(int index) const
{
    if (index<0 || index>=d->count) return {};
    return d->cache.value(index/batchSize).value(index%batchSize).toMap();
}
QVariantList HistoryModel::cached() const
{
    QVariantList result;
    for (const auto &rows : std::as_const(d->cache)) result.append(rows);
    return result;
}
int HistoryModel::find(const QString &id) const
{
    if (id.isEmpty()) return -1;
    for (auto it=d->cache.cbegin();it!=d->cache.cend();++it)
        for (int i=0;i<it.value().size();++i)
            if (it.value().at(i).toMap()["id"]==id) return it.key()*batchSize+i;
    return -1;
}
QStringList HistoryModel::orderedIds(int first,int last) const
{
    QStringList ids;
    if (first<0 || last>=d->count || last<first) return ids;
    const int size=d->start.start.size()/2;
    for (int i=first;i<=last;++i) {
        const int batch=i/batchSize;
        auto id=row(i)["id"].toString();
        if (id.isEmpty() && size && batch<d->blocks.size()) {
            const auto &block=d->blocks.at(batch).ids;
            const int offset=(i%batchSize)*size;
            if (offset+size<=block.size()) id=QString::fromLatin1(block.sliced(offset,size).toHex());
        }
        if (id.isEmpty()) return {};
        ids.append(id);
    }
    return ids;
}

int HistoryModel::position(const QString &id) const
{
    const int known = find(id);
    if (known>=0 || id.size()!=d->start.start.size() || id.isEmpty()) return known;
    const auto needle = QByteArray::fromHex(id.toLatin1());
    if (needle.toHex()!=id.toLatin1()) return -1;
    for (int i=0;i<d->blocks.size();++i) {
        const auto &ids = d->blocks.at(i).ids;
        for (auto pos=ids.indexOf(needle);pos>=0;pos=ids.indexOf(needle,pos+1))
            if (pos%needle.size()==0) return i*batchSize+pos/needle.size();
    }
    return -1;
}

bool HistoryModel::awaitOpening(const QString &head)
{
    if (d->countFailed || !d->error.isEmpty()) return false;
    if (d->total<0) return true;
    if (d->opening<0) d->opening=position(head);
    if (d->opening<0 || !row(d->opening).isEmpty()) return false;
    d->plan();
    return true;
}

void HistoryModel::pin(int selected,const QString &base)
{
    d->opening=-1;
    d->selected = selected;
    d->base = find(base);
}
void HistoryModel::setActive(bool active)
{
    if (active==d->active) return;
    d->active = active;
    if (active) d->countHistory();
    else {
        d->countStop.request_stop();
        jobs::cancel(this,"refspec.history.index");
        d->counting = false;
    }
    d->plan();
}
void HistoryModel::visit(qreal first,int last)
{
    if (!d->active || !d->count) return;
    d->first = qBound(0,int(first),d->count-1);
    d->last = qBound(d->first,last,d->count-1);
    d->offset = first;
    d->plan();
}
qreal HistoryModel::rowOffset() const { return d->offset; }
bool HistoryModel::awaitingCount() const { return d->counting; }
void HistoryModel::retry()
{
    d->error.clear();
    emit extentChanged();
    d->plan();
}
