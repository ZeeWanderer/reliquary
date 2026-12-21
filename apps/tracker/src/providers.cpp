module;
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QUrlQuery>
#include <atomic>
#include <memory>
#include <stdexcept>
module tracker.providers;
import tracker.store;

namespace tracker {
QString keyPath()
{
    return QFileInfo(QSettings("tracker","tracker").fileName()).dir().filePath("tmdb.key");
}

QString tmdbKey()
{
    QFile file(keyPath());
    if (file.symLinkTarget().isEmpty() && file.open(QIODevice::ReadOnly))
        return QString::fromUtf8(file.readAll()).trimmed();
    return {};
}

Request accountPage(const QString &name,bool anime,int page)
{
    const auto query = "query($name:String!, $type:MediaType!, $chunk:Int!) { "
        "MediaListCollection(userName:$name, type:$type, chunk:$chunk, perChunk:50) { "
        "hasNextChunk lists { entries { mediaId status progress progressVolumes media {" + mediaFields + "} } } } }";
    const Card vars{{"name",name},{"type",anime?"ANIME":"MANGA"},{"chunk",page}};
    return {QUrl("https://graphql.anilist.co"),QJsonDocument(Card{{"query",query},{"variables",vars}}).toJson(QJsonDocument::Compact)};
}

QJsonArray accountEntries(const Card &collection,bool anime)
{
    if (!collection["lists"].isArray() || !collection["hasNextChunk"].isBool()) fail("Incomplete account page.");
    QJsonArray entries;
    for (const auto list : collection["lists"].toArray()) {
        const auto values = list.toObject()["entries"];
        if (!values.isArray()) fail("Incomplete account list.");
        for (const auto entry : values.toArray()) {
            if (entry.toObject()["media"].toObject()["type"] != (anime ? "ANIME" : "MANGA"))
                fail("Unexpected AniList media type.");
            entries.append(entry);
        }
    }
    if (entries.isEmpty() && collection["hasNextChunk"].toBool()) fail("Empty AniList page.");
    return entries;
}

Request metadataRequest(const Card &card, const QString &key)
{
    if (card["kind"] == "series") {
        if (card["tmdb"].toString().isEmpty()) fail("Enter a TMDB series ID in Edit.");
        if (key.isEmpty()) fail("Add your TMDB API key in Settings to refresh series.");
        QUrl url("https://api.themoviedb.org/3/tv/" + card["tmdb"].toString());
        url.setQuery(QUrlQuery{{"api_key",key}});
        return {url,{}};
    }
    QJsonArray ids;
    for (const auto &p : card["parts"].toArray()) ids.append(p.toObject()["id"].toString().toInt());
    if (ids.isEmpty() || ids.size() > 50) fail("Add 1–50 AniList IDs to refresh releases.");
    const QString query = R"(query($ids:[Int]) {
        Page(page:1,perPage:50) { media(id_in:$ids) {
            id type format title { english romaji } episodes chapters status nextAiringEpisode { episode airingAt }
        } }
    })";
    const QJsonObject payload{{"query",query},{"variables",Card{{"ids",ids}}}};
    return {QUrl("https://graphql.anilist.co"), QJsonDocument(payload).toJson(QJsonDocument::Compact)};
}

QList<QList<Record>> releaseBatches(const QList<Record> &rows)
{
    QList<QList<Record>> groups, shows;
    int used = 0;
    for (const auto &row : rows) {
        if (row.card["kind"] == "series") {
            shows.append(QList<Record>{row});
            continue;
        }
        const int count = row.card["parts"].toArray().size();
        if (groups.isEmpty() || used + count > 50) {
            groups.append(QList<Record>{});
            used = 0;
        }
        groups.last().append(row);
        used += count;
    }
    return groups + shows;
}

Request batchRequest(const QList<Record> &batch, const QString &key)
{
    if (batch.isEmpty()) fail("Empty release batch.");
    if (batch.size() == 1) return metadataRequest(batch.first().card,key);
    QJsonArray parts;
    for (const auto &record : batch)
        for (const auto part : record.card["parts"].toArray()) parts.append(part);
    return metadataRequest(Card{{"parts",parts}},key);
}

Card applyMetadata(Card card, const QJsonObject &reply)
{
    if (card["kind"] == "series") {
        if (reply["id"].toInt() != card["tmdb"].toString().toInt() || !reply["seasons"].isArray()
            || !reply.contains("last_episode_to_air")) fail("Unexpected series response.");
        const auto item = reply["last_episode_to_air"].toObject();
        const Episode last{item["season_number"].toInt(),item["episode_number"].toInt()};
        QJsonObject seasons;
        for (const auto &s : reply["seasons"].toArray()) {
            const auto season = s.toObject();
            seasons[QString::number(season["season_number"].toInt())] = season["episode_count"].toInt();
        }
        card["latest"] = last.text();
        card["seasons"] = seasons;
        return card;
    }
    const auto results = reply["data"].toObject()["Page"].toObject()["media"].toArray();
    if (results.isEmpty() || !reply["errors"].toArray().isEmpty()) fail("AniList lookup failed.");
    auto parts = card["parts"].toArray();
    for (int i = 0; i < parts.size(); ++i) {
        auto part = parts.at(i).toObject();
        Card media;
        for (const auto &value : results)
            if (value.toObject()["id"].toInt() == part["id"].toString().toInt()) media = value.toObject();
        const bool anime = card["kind"] == "anime";
        if (media.isEmpty() || media["type"] != (anime ? "ANIME" : "MANGA"))
            fail("AniList did not return all matching entries. No changes made.");
        const auto title = media["title"].toObject();
        part["name"] = title["english"].toString(title["romaji"].toString());
        part["format"] = media["format"];
        const int next = media["nextAiringEpisode"].toObject()["episode"].toInt();
        const int length = media["episodes"].toInt();
        const int released = next ? next-1 : media["status"] == "FINISHED" ? length : 0;
        part["released"] = released;
        part["providerTotal"] = length;
        if (anime && !part["total"].toInt() && length >= part["watched"].toInt()) part["total"] = length;
        if (parts.size() == 1) {
            if (anime && released) card["latest"] = Episode{1,released}.text();
            if (!anime && media["chapters"].toInt()) card["latest"] = QString::number(media["chapters"].toInt());
        }
        parts[i] = part;
    }
    card["parts"] = parts;
    return card;
}

RefreshResult commitRefresh(const Store &store,const QList<Record> &batch,const QByteArray &bytes,
                            const std::shared_ptr<std::atomic_bool> &cancel)
{
    RefreshResult result;
    const auto response = QJsonDocument::fromJson(bytes).object();
    for (const auto &record : batch) {
        if (cancel->load()) break;
        ++result.checked;
        try {
            auto updated = applyMetadata(record.card,response);
            if (updated != record.card)
                result.saved << store.save(std::move(updated),record.revision);
        } catch (const std::exception &e) {
            result.failures << record.card["title"].toString()+" — "+e.what();
        }
    }
    return result;
}
}
