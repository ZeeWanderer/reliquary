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

bool CatalogueIndex::before(int a, int b) const
{
    const auto &x = keys.at(a), &y = keys.at(b);
    if (ordering == "Recent") {
        if (x.updated != y.updated) return x.updated > y.updated;
        if (x.rank != y.rank) return x.rank < y.rank;
    }
    if (ordering == "Type" && x.kind != y.kind) return x.kind < y.kind;
    const int cmp = x.title.compare(y.title,Qt::CaseInsensitive);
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

void CatalogueIndex::update(int source, const Card &card)
{
    auto &old = keys[source];
    Key next(card,old.duplicate);
    if (old.title != next.title || (ordering == "Recent" &&
        (old.updated != next.updated || old.rank != next.rank))) ordered.clear();
    old = std::move(next);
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
