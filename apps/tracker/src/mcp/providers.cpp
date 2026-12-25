module;
#include "http.h"
#include <QJsonArray>
module tracker.mcp;
import :service_p;
import tracker.store;
import reliquary.sibling;
import tracker.providers;
import tracker.comparison;

namespace tracker::mcp {
namespace {
Object fetch(QNetworkAccessManager *network, const Request &query)
{
    static const auto request = reinterpret_cast<decltype(&trackerHttpV1)>(
        reliquary::sibling(TRACKER_HTTP, "trackerHttpV1"))();
    return request(network, query.url, query.body);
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
    const int page = args["page"].toInt(1);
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
    if (collection["hasNextChunk"].toBool()) result["nextPage"] = page + 1;
    return result;
}
}
