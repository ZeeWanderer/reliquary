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
#include <optional>
#include <stdexcept>
module tracker.providers;
import tracker.store;

namespace tracker {
QString keyPath()
{
    return QFileInfo(QSettings("tracker","tracker").fileName()).dir().filePath("tmdb.key");
}

QString tmdbKey(const QString &path)
{
    QFile file(path.isEmpty() ? keyPath() : path);
    const QFileInfo info(file);
    if (!info.isSymLink() && info.isFile() && file.open(QIODevice::ReadOnly))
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

bool usesTmdb(const Card &card)
{
    return card["kind"]=="series" || (card["kind"]=="anime" && card["parts"].toArray().isEmpty());
}

bool canRefresh(const Card &card)
{
    if (usesTmdb(card)) return !linkedId(card,"tmdb").isEmpty() || !linkedId(card,"imdb").isEmpty();
    return !card["parts"].toArray().isEmpty();
}

Card resolveSeries(Card card, const QJsonObject &reply)
{
    const auto matches = reply["tv_results"].toArray();
    if (matches.size()!=1 || matches.first().toObject()["id"].toInt()<=0)
        fail("No unique TV series found. Check the IMDb link or add a TMDB TV link.");
    // This copy stays in the refresh queue until the details request succeeds.
    card["tmdb"] = QString::number(matches.first().toObject()["id"].toInt());
    card["tmdbFromImdb"] = linkedId(card,"imdb");
    card.remove("latest");
    card.remove("seasons");
    return card;
}

Request metadataRequest(const Card &card, const QString &key)
{
    if (usesTmdb(card)) {
        const auto tmdb = linkedId(card,"tmdb");
        const auto imdb = linkedId(card,"imdb");
        if (tmdb.isEmpty() && imdb.isEmpty()) fail("Add an IMDb title or TMDB TV link in Edit card.");
        if (key.isEmpty()) fail("Add your TMDB API key in Settings to refresh series.");
        QUrl url("https://api.themoviedb.org/3/" + (tmdb.isEmpty() ? "find/" + imdb : "tv/" + tmdb));
        QUrlQuery query{{"api_key",key}};
        if (tmdb.isEmpty()) query.addQueryItem("external_source","imdb_id");
        url.setQuery(query);
        return {url,{},tmdb.isEmpty()};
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
        if (usesTmdb(row.card)) {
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

// The announced length is not an airing count. A missing schedule during
// a run supplies no new observation, while a future premiere is a known 0.
static std::optional<int> airedEpisodes(const Card &media, int length)
{
    const auto status = media["status"].toString();
    if (status=="NOT_YET_RELEASED") return 0;
    if (status=="FINISHED" && length) return length;
    const auto next = media["nextAiringEpisode"];
    if (next.isNull() || next.isUndefined()) return std::nullopt;
    const auto episode = next.toObject()["episode"].toInt();
    if (episode<1 || episode>10000 || (length && episode>length+1))
        fail("Unexpected AniList airing schedule. No changes made.");
    return episode-1;
}

Card applyMetadata(Card card, const QJsonObject &reply)
{
    if (usesTmdb(card)) {
        if (reply["id"].toInt() <= 0 || reply["id"].toInt() != linkedId(card,"tmdb").toInt() || !reply["seasons"].isArray()
            || !reply.contains("last_episode_to_air")) fail("Unexpected series response.");
        const auto item = reply["last_episode_to_air"].toObject();
        const Episode last{item["season_number"].toInt(-1),item["episode_number"].toInt()};
        if (!reply["last_episode_to_air"].isNull() && (!last || last.episode<=0)) fail("Unexpected episode response.");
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
        const int id = part["id"].toString().toInt();
        for (const auto &value : results) {
            if (value.toObject()["id"].toInt()!=id) continue;
            if (!media.isEmpty()) fail("AniList returned a duplicate release. No changes made.");
            media = value.toObject();
        }
        const bool anime = card["kind"] == "anime";
        if (media.isEmpty() || media["type"] != (anime ? "ANIME" : "MANGA"))
            fail("AniList did not return all matching entries. No changes made.");
        const auto title = media["title"].toObject();
        // Missing provider fields are not an instruction to blank the last known values.
        const auto name = title["english"].toString(title["romaji"].toString());
        if (!name.isEmpty()) part["name"] = name;
        if (!media["format"].toString().isEmpty()) part["format"] = media["format"];
        if (anime) {
            const auto episodes = media["episodes"];
            const int length = episodes.isNull() || episodes.isUndefined() ? 0 : episodes.toInt(-1);
            if (length<0 || length>9999) fail("Unexpected AniList episode count. No changes made.");
            if (const auto aired = airedEpisodes(media,length)) part["released"] = *aired;
            if (length) {
                part["providerTotal"] = length;
                if (!part["total"].toInt() && length>=part["watched"].toInt()) part["total"] = length;
            }
        } else if (parts.size()==1 && media["chapters"].toInt()>0) {
            card["latest"] = QString::number(media["chapters"].toInt());
        }
        parts[i] = part;
    }
    card["parts"] = parts;
    if (card["kind"]=="anime") syncReleases(card);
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
