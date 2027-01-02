module;
#include "http.h"
#include <QJsonArray>
#include <QCryptographicHash>
module tracker.mcp;
import :service_p;
import tracker.store;
import reliquary.retrieval;

import reliquary.sibling;
import tracker.providers;
import tracker.comparison;

namespace tracker::mcp {
namespace {
Object fetch(QNetworkAccessManager *network, const Request &query)
{
    static const auto request = reinterpret_cast<decltype(&trackerHttpV2)>(
        reliquary::sibling(TRACKER_HTTP, "trackerHttpV2"))();
    reliquary::mcp::checkCancelled();
    return request(network, query.url, query.body, reliquary::mcp::cancellation());
}
}

Card Service::refresh(const Card &card)
{
    if (card["archived"].toBool()) fail("Restore the card before refreshing.");
    const auto key = usesTmdb(card) ? tmdbKey() : QString{};
    const auto request = metadataRequest(card, key);
    const auto reply = fetch(network, request);
    if (!request.lookup) return applyMetadata(card, reply);
    const auto resolved = resolveSeries(card, reply);
    return applyMetadata(resolved, fetch(network, metadataRequest(resolved, key)));
}

Object Service::compareList(const QList<Record> &rows, const Object &args)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const auto &r:rows) hash.addData(r.revision);
    const reliquary::mcp::Page next(store.path()+"/anilist",args,hash.result());
    const int page = reliquary::mcp::compatibility() ? args["page"].toInt(1) : std::max(1,next.position());
    const bool anime = args["media"] == "anime";
    const auto user = args["username"].toString().trimmed();
    if (user.isEmpty()) fail("Supply a public AniList username.");
    const auto response = fetch(network, accountPage(user, anime, page));
    if (!response["errors"].toArray().isEmpty()) fail("Check the AniList username and list visibility.");
    const auto collection = response["data"].toObject()["MediaListCollection"].toObject();
    const auto entries = accountEntries(collection, anime);
    Array differences;
    for (const auto &offer : compareAccount(rows, entries)) {
        auto row = Object::fromVariantMap(offer.description);
        row["anilistId"] = row.take("id");
        if (offer.row >= 0) row["revision"] = QString::fromLatin1(rows.at(offer.row).revision.toHex());
        differences << row;
    }
    Object result{{"checked", entries.size()}, {"differences", differences}};
    if (collection["hasNextChunk"].toBool()) {
        if (reliquary::mcp::compatibility()) result["nextPage"] = page + 1;
        else result["cursor"]=next.after(QString::number(page+1));
    }
    if (!reliquary::mcp::compatibility()) result["coverage"]="Live AniList results may change between pages.";
    return result;
}
}
