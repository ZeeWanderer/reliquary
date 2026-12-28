module;
#include <QHash>
#include <QJsonArray>
#include <QVariantMap>
#include <algorithm>
#include <numeric>

module tracker.catalogue;
import tracker.store;

namespace tracker {
CatalogueIndex::CatalogueIndex(const QList<Record> &rows)
{
    QHash<QString,int> occurrences;
    for (const auto &row : rows) {
        if (row.card["archived"].toBool()) {
            auto &all = archivedCounts[QString{}];
            all = all.toInt()+1;
            auto &count = archivedCounts[row.card["kind"].toString()];
            count = count.toInt()+1;
            continue;
        }
        ++total;
        auto &count = counts[row.card["kind"].toString()];
        count = count.toInt()+1;
        for (const auto part : row.card["parts"].toArray())
            ++occurrences[part.toObject()["id"].toString()];
    }
    keys.reserve(rows.size());
    byId.reserve(rows.size());
    for (const auto &row : rows) {
        const auto &card = row.card;
        byId.insert(card["id"].toString(),keys.size());
        const auto parts = card["parts"].toArray();
        const bool shared = std::any_of(parts.cbegin(),parts.cend(),[&](const auto &part) {
            return occurrences.value(part.toObject()["id"].toString()) > 1;
        });
        const auto &key = keys.emplaceBack(card,shared);
        if (key.review && !key.archived) {
            ++reviewCounts[key.kind];
            ++reviewCounts[QString{}];
        }
    }
}

int CatalogueIndex::compareTitle(const Key &card, const QString &kind, const QString &title) const
{
    if (ordering=="Type" && card.kind!=kind) return card.kind.compare(kind);
    return card.title.compare(title,Qt::CaseInsensitive);
}

bool CatalogueIndex::before(int a, int b) const
{
    const auto &x = keys.at(a), &y = keys.at(b);
    if (ordering == "Recent") {
        if (x.updated != y.updated) return x.updated > y.updated;
        if (x.rank != y.rank) return x.rank < y.rank;
    }
    const int cmp = compareTitle(x,y.kind,y.title);
    return cmp ? cmp < 0 : a < b;
}

const QList<int> &CatalogueIndex::sorted(const QString &order)
{
    if (ordered.size() != keys.size() || ordering != order) {
        ordering = order;
        ordered.resize(keys.size());
        std::iota(ordered.begin(),ordered.end(),0);
        std::sort(ordered.begin(),ordered.end(),[this](int a,int b){ return before(a,b); });
    }
    return ordered;
}

TrayLayout CatalogueIndex::tray(const QList<int> &visible, const QList<int> &positions,
                                const QJsonArray &folders, const QString &text, const QString &status,
                                bool picking, const QString &editing) const
{
    struct Cover { int at; QString id, title; };
    QList<Cover> covers;
    QList<QString> owner(visible.size());
    for (const auto &entry : folders) {
        const auto folder = entry.toObject();
        const auto id = folder["id"].toString();
        if (picking && id==editing) continue;
        const auto ids = folder["orders"].toArray().first().toObject()["ids"].toArray();
        int at = visible.size();
        for (const auto &member : ids) {
            const int source = byId.value(member.toString(),-1);
            const int row = positions.value(source,-1);
            if (row<0 || keys.at(source).kind!="anime") continue;
            owner[row] = id;
            at = std::min(at,row);
        }
        if (picking) continue;
        const auto title = folder["title"].toString();
        if (at==visible.size() && (!status.isEmpty() || !title.toCaseFolded().contains(text))) continue;

        // In Recent, replace the first matching member in the existing
        // snapshot. No second clock, and no resort after a progress click.
        // A title-only match without a visible member has no recent activity.
        if (ordering!="Recent") {
            const auto point = std::lower_bound(visible.cbegin(),visible.cend(),title,
                [this](int source,const QString &name) {
                    return compareTitle(keys.at(source),QStringLiteral("anime"),name)<0;
                });
            at = point-visible.cbegin();
        }
        covers.push_back({at,id,title});
    }
    std::sort(covers.begin(),covers.end(),[](const Cover &a,const Cover &b) {
        if (a.at!=b.at) return a.at<b.at;
        const int title = a.title.compare(b.title,Qt::CaseInsensitive);
        return title ? title<0 : a.id<b.id;
    });
    TrayLayout result;
    result.positions.fill(-1,visible.size());
    result.rows.reserve(visible.size()+covers.size());
    auto cover = covers.cbegin();
    for (int row=0; row<=visible.size(); ++row) {
        while (cover!=covers.cend() && cover->at==row) {
            result.covers.insert(cover->id,int(result.rows.size()));
            result.rows.push_back({-1,cover->id});
            ++cover;
        }
        if (row<visible.size() && owner.at(row).isEmpty()) {
            result.positions[row] = result.rows.size();
            result.rows.push_back({row,{}});
        }
    }
    if (!picking)
        for (int row=0; row<owner.size(); ++row)
            if (!owner.at(row).isEmpty()) result.positions[row] = result.covers.value(owner.at(row)).toInt();
    return result;
}

bool CatalogueIndex::update(int source, const Card &card)
{
    auto &old = keys[source];
    Key next(card,old.duplicate);
    const bool renamed = old.title != next.title;
    if (renamed || (ordering == "Recent" &&
        (old.updated != next.updated || old.rank != next.rank))) ordered.clear();
    old = std::move(next);
    return renamed;
}

bool CatalogueIndex::accepts(int source, const Card &card, const QString &kind, const QString &status, const CardQuery &query)
{
    auto &key = keys[source];
    if (!kind.isEmpty() && key.kind != kind) return false;
    if (key.archived != (status == "archive")) return false;
    if (status == "review") { if (!key.review) return false; }
    else if (status == "new") { if (!hasNew(card)) return false; }
    else if (!status.isEmpty() && status != "archive" && key.status != status) return false;
    return query.matches(card,&key.search);
}
}
