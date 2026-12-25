module;
#include <QJsonArray>
#include <QHash>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QSet>
#include <algorithm>
#include <compare>
#include <stdexcept>
#include <utility>
module tracker.domain;

namespace tracker {
QString Episode::text(const QString &style) const
{
    if (!*this) return {};
    static const QRegularExpression padded(R"((?:^|[sSeExX])\s*0\d)");
    const int width = padded.match(style).hasMatch() ? 2 : 1;
    return QString("S%1E%2").arg(season,width,10,QChar('0')).arg(episode,width,10,QChar('0'));
}

Episode parseEpisode(const QString &text)
{
    static const QRegularExpression pattern(R"(^(?:[sS]\s*(\d{1,6})\s*[eE]\s*(\d{1,7})|(\d{1,6})\s*[xX]\s*(\d{1,7}))$)");
    const auto match = pattern.match(text.trimmed());
    if (!match.hasMatch()) return {};
    const int start = match.hasCaptured(1) ? 1 : 3;
    return {match.captured(start).toInt(), match.captured(start+1).toInt()};
}

bool safeUrl(const QString &address)
{
    const QUrl url(address);
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
        && (url.scheme() == "https" || url.scheme() == "http");
}

bool episodic(const Card &card)
{
    return card["kind"] == "anime" || card["kind"] == "series";
}

static bool validId(const QString &id)
{
    return id.toInt() > 0 && id == QString::number(id.toInt());
}

QString providerId(const QString &provider, const QString &input, const QString &kind)
{
    auto value = input.trimmed().toLower();
    if (value.isEmpty()) return {};
    if (value.startsWith(provider + ":")) value.remove(0,provider.size()+1);
    static const QRegularExpression title(R"(^tt\d{7,}$)");
    if (provider == "imdb" && title.match(value).hasMatch()) return value;
    if (provider != "imdb" && validId(value)) return value;
    if (!value.contains('/') || (provider=="imdb" && !value.contains("imdb.com"))
        || (provider=="anilist" && !value.contains("anilist.co"))
        || (provider=="tmdb" && !value.contains("tmdb.org") && !value.contains("themoviedb.org"))) return {};
    const QUrl url(value.contains("://") ? value : "https://" + value,QUrl::StrictMode);
    if (!url.isValid() || !url.userInfo().isEmpty() || (url.scheme() != "https" && url.scheme() != "http")) return {};
    const auto at = [&](const QString &site) { return url.host()==site || url.host().endsWith("." + site); };
    const auto path = url.path(QUrl::FullyEncoded);
    const auto type = path.section('/',1,1);
    auto id = path.section('/',2,2);
    if (provider == "imdb" && at("imdb.com") && type=="title" && title.match(id).hasMatch()) return id;
    if (provider == "tmdb" && (at("themoviedb.org") || at("tmdb.org"))) {
        if (type!="tv" && type!="movie") return {};
        if (!kind.isEmpty() && (type=="movie") != (kind=="movie")) return {};
        id = id.section('-',0,0);
        if (validId(id)) return id;
    }
    if (provider == "anilist" && at("anilist.co") && (type=="anime" || type=="manga") && validId(id)
        && (kind.isEmpty() || (type=="anime") == (kind=="anime"))) return id;
    return {};
}

QString linkedId(const Card &card, const QString &provider)
{
    const auto kind = card["kind"].toString();
    const auto direct = providerId(provider,card[provider].toString(),kind);
    const bool cached = provider=="tmdb" && card.contains("tmdbFromImdb");
    if (!direct.isEmpty() && !cached) return direct;
    for (const auto &link : card["links"].toArray()) {
        const auto id = providerId(provider,link.toString(),kind);
        if (!id.isEmpty()) return id;
    }
    if (cached && linkedId(card,"imdb")==card["tmdbFromImdb"].toString()) return direct;
    return {};
}

QList<Slot> layout(const QJsonArray &parts)
{
    QList<Slot> slotsByPart;
    int season = 0, offset = 0;
    for (int i = 0; i < parts.size(); ++i) {
        const auto p = parts[i].toObject();
        const bool extra = p["role"] == "extra";
        if (p["role"] == "season") {
            ++season;
            offset = 0;
        } else if (!extra && (p["role"] != "cour" || !season)) {
            fail("A continuation needs a preceding season.");
        }
        const int total = p["total"].toInt(), watched = p["watched"].toInt();
        slotsByPart.append(Slot{i, extra ? 0 : season, extra ? 0 : offset, total, watched});
        if (!extra) offset = offset < 0 || !total ? -1 : offset + total;
    }
    return slotsByPart;
}

QJsonArray distribute(const QJsonArray &parts, Episode mark)
{
    auto result = parts;
    bool found = false;
    const auto entries = layout(parts);
    for (const auto &slot : entries) {
        if (!slot.season) continue;
        auto part = parts[slot.index].toObject();
        int count = 0;
        if (slot.season < mark.season) {
            if (!slot.total) fail("Enter episode counts for earlier seasons first.");
            count = slot.total;
        } else if (slot.season == mark.season) {
            if (slot.offset < 0) fail("Enter the earlier cour length to locate this episode.");
            const int remaining = std::max(0, mark.episode - slot.offset);
            count = slot.total ? std::min(remaining, slot.total) : remaining;
            found |= remaining == count;
        }
        part["watched"] = count;
        result[slot.index] = part;
    }
    if (!found) fail("The saved position falls outside these parts. Check their order and lengths.");
    return result;
}

bool needsReview(const Card &card)
{
    return card["kind"] == "anime" && !card.value("trackParts").toBool() && card["parts"].toArray().size() > 1;
}

QString position(const Card &card)
{
    if (!card.value("trackParts").toBool()) return card["progress"].toString();
    const auto entries = layout(card["parts"].toArray());
    for (auto i = entries.crbegin(); i != entries.crend(); ++i) {
        if (!i->season || !i->watched) continue;
        if (i->offset < 0) return QString("Part %1 · E%2").arg(i->index+1).arg(i->watched);
        return Episode{i->season, i->offset + i->watched}.text(card["progress"].toString());
    }
    return {};
}

QString progressLabel(const Card &card)
{
    if (card["kind"] == "movie") return card["status"] == "completed" ? "Watched" : "Unwatched";
    auto value = position(card);
    if (value.isEmpty()) return "Not started";
    if (episodic(card) || !value.front().isDigit()) return value;
    const auto unit = card["unit"].toString();
    return (unit.isEmpty() ? "Ch" : unit) + " " + value;
}

QString latest(const Card &card)
{
    if (card.value("trackParts").toBool()) {
        const auto parts = card["parts"].toArray();
        const auto entries = layout(parts);
        for (auto it = entries.crbegin(); it != entries.crend(); ++it) {
            const int released = parts[it->index].toObject()["released"].toInt();
            if (it->season && released > 0 && it->offset >= 0)
                return Episode{it->season, it->offset + released}.text(card["progress"].toString());
        }
        return {};
    }
    const auto value = card["latest"].toString();
    if (episodic(card)) {
        const auto mark = parseEpisode(value);
        return mark.episode > 0 ? mark.text(card["progress"].toString()) : QString{};
    }
    return value;
}

bool hasNew(const Card &card)
{
    const auto value = position(card), release = latest(card);
    if (release.isEmpty()) return false;
    if (episodic(card)) return (value.isEmpty() || parseEpisode(value)) && parseEpisode(value) < parseEpisode(release);
    bool ok = false;
    const int chapter = value.toInt(&ok);
    return (value.isEmpty() || ok) && chapter < release.toInt();
}

QStringList addresses(const Card &card)
{
    auto result = card["links"].toVariant().toStringList();
    const auto kind = card["kind"].toString();
    QSet<QString> present;
    for (const auto &link : std::as_const(result))
        for (auto key : {"imdb","tmdb","anilist"}) {
            const auto id = providerId(key,link,kind);
            if (!id.isEmpty()) { present.insert(key+id); break; }
        }
    const auto imdb = providerId("imdb",card["imdb"].toString());
    const auto tmdb = providerId("tmdb",card["tmdb"].toString(),card["kind"].toString());
    if (!imdb.isEmpty() && !present.contains("imdb"+imdb)) result << "https://www.imdb.com/title/" + imdb + "/";
    if (!tmdb.isEmpty() && !present.contains("tmdb"+tmdb)) result << "https://www.themoviedb.org/" +
        QString(card["kind"] == "movie" ? "movie/" : "tv/") + tmdb;
    const QString base = card["kind"] == "anime" ? "https://anilist.co/anime/" : "https://anilist.co/manga/";
    for (const auto &part : card["parts"].toArray()) {
        const auto id = providerId("anilist",part.toObject()["id"].toString(),card["kind"].toString());
        if (!id.isEmpty() && !present.contains("anilist"+id)) result << base + id;
    }
    result.removeDuplicates();
    return result;
}

QJsonArray sites(const Card &card)
{
    // Resolve locally. Simply looking at a card must never contact its sites.
    static const QHash<QString,QString> names{
        {"imdb.com","IMDb"},{"anilist.co","AniList"},{"themoviedb.org","TMDB"},
        {"royalroad.com","Royal Road"},{"patreon.com","Patreon"},{"comick.dev","Comick"},
        {"comix.to","Comix"},{"kemono.cr","Kemono"},{"miruro.tv","Miruro"},
        {"pawchive.pw","Pawchive"},{"pawchive.st","Pawchive"},{"rezka-ua.pub","HDRezka"},
        {"archiveofourown.org","Archive of Our Own"},{"fanfiction.net","FanFiction.net"},
        {"fanfox.net","FanFox"},{"mangadex.org","MangaDex"},{"youtube.com","YouTube"},
        {"youtu.be","YouTube"},{"scribblehub.com","Scribble Hub"},{"webnovel.com","Webnovel"}
    };
    // The address list can be in a different order from the release list.
    // Number only confirmed seasons, independently of any provider titles.
    const auto parts = card["parts"].toArray();
    QHash<QString,Card> releases;
    if (parts.size()>1) {
        const bool tracked = card["trackParts"].toBool();
        int season=0, extra=0, cour=1;
        for (const auto &value : parts) {
            const auto part = value.toObject();
            const auto id = part["id"].toString(), role = part["role"].toString();
            if (role=="season") { ++season; cour=1; }
            else if (role=="cour") ++cour;
            else ++extra;
            auto detail = part["name"].toString();
            if (detail.isEmpty()) {
                if (!tracked) detail = "№ "+id;
                else if (role=="extra") detail = "Extra "+QString::number(extra);
                else if (role=="cour") detail = QString("S%1 · Cour %2").arg(season).arg(cour);
                else detail = "Season "+QString::number(season);
            }
            auto &release = releases[id];
            release["detail"] = detail;
            if (tracked && role=="season") release["season"] = season;
        }
    }
    const auto kind = card["kind"].toString();
    QJsonArray result;
    QHash<QString,int> counts;
    for (const auto &url : addresses(card)) {
        auto host = QUrl(url).host();
        if (host.startsWith("www.")) host.remove(0,4);
        auto name = names.value(host,host);
        Card site;
        if (const auto id = providerId("anilist",url,kind); !id.isEmpty()) {
            site = releases.value(id);
            site["provider"] = "anilist";
            name = "AniList";
        } else if (!providerId("imdb",url).isEmpty()) {
            site["provider"] = "imdb";
            name = "IMDb";
        } else if (!providerId("tmdb",url,kind).isEmpty()) {
            site["provider"] = "tmdb";
            name = "TMDB";
        }
        const int number = ++counts[name];
        if (!site.contains("detail")) site["detail"] = number>1 ? QString::number(number) : QString{};
        site["url"] = url;
        site["name"] = name;
        site["host"] = host;
        result << site;
    }
    return result;
}

static QString searchable(const Card &card)
{
    auto words = addresses(card) + card["aliases"].toVariant().toStringList();
    words << card["title"].toString() << card["author"].toString() << card["year"].toString();
    for (const auto &p : card["parts"].toArray()) words << p.toObject()["name"].toString();
    return words.join('\n').toCaseFolded();
}

CardQuery::CardQuery(QString foldedText) : text(foldedText)
{
    if (text.isEmpty()) return;
    if (!text.contains('/') && !text.contains(':') && !text.startsWith("tt")) return;
    for (auto key : {"anilist","imdb","tmdb"}) {
        id = providerId(key,text);
        if (!id.isEmpty()) { provider = key; return; }
    }
}

bool CardQuery::matches(const Card &card, QString *cachedText) const
{
    if (text.isEmpty() || card["id"] == text) return true;
    if (provider == "anilist") {
        for (const auto part : card["parts"].toArray())
            if (part.toObject()["id"] == id) return true;
        return linkedId(card,"anilist")==id;
    }
    if (provider=="tmdb" && text.contains('/') && providerId(provider,text,card["kind"].toString()).isEmpty()) return false;
    if (!provider.isEmpty()) return linkedId(card,provider) == id;
    if (!cachedText) return searchable(card).contains(text);
    if (cachedText->isNull()) *cachedText = searchable(card);
    return cachedText->contains(text);
}

void validate(const Card &card)
{
    if (card["version"].toInt() != 1 || card["title"].toString().trimmed().isEmpty()
        || !kinds.contains(card["kind"].toString()) || !states.contains(card["status"].toString()))
        fail("Check the title, type, status and format version.");
    for (auto key : {"links", "parts", "aliases"})
        if (card.contains(key) && !card[key].isArray()) fail("Invalid list field.");
    for (auto key : {"progress", "repeat","notes","unit","imdb","tmdb","tmdbFromImdb","author","year","latest"})
        if (card.contains(key) && !card[key].isString()) fail("Expected a text field for " + QString(key));
    if (card.contains("archived") && !card["archived"].isBool()) fail("Invalid archive flag.");
    if (card.contains("updated") && !card["updated"].isString()) fail("Invalid update time.");
    for (const auto alias : card["aliases"].toArray())
        if (!alias.isString()) fail("Aliases must be text.");
    if (card.contains("trackParts") && !card["trackParts"].isBool()) fail("Invalid part tracking mode.");
    for (auto key : {"progress", "repeat"}) {
        const QString value = card[key].toString();
        if (!value.isEmpty() && episodic(card) && !parseEpisode(value))
            fail("Use a season and episode such as S02E05.");
    }
    for (const auto link : card["links"].toArray())
        if (!safeUrl(link.toString())) fail("Each link must be a full http or https address.");
    static const QRegularExpression imdb(R"(^tt\d{7,}$)");
    if (!card["imdb"].toString().isEmpty() && !imdb.match(card["imdb"].toString()).hasMatch())
        fail("IMDb IDs start with tt followed by at least seven digits.");
    if (!card["tmdb"].toString().isEmpty() && !validId(card["tmdb"].toString())) fail("Check the TMDB ID.");
    const auto parts = card["parts"].toArray();
    if (parts.size() > 500) fail("Too many releases on one card.");
    if (card.value("trackParts").toBool() && (parts.isEmpty() || card["kind"] != "anime"))
        fail("Choose at least one anime release to track by part.");
    QSet<QString> ids;
    for (const auto part : parts) {
        const auto p = part.toObject();
        const auto id = p["id"].toString();
        if (!validId(id) || ids.contains(id)) fail("Each part needs a different numeric AniList ID.");
        ids.insert(id);
        for (auto key : {"total","watched"}) {
            const int n = p[key].toInt(-1);
            if (n < 0 || n > 9999) fail("Counts must be whole numbers between 0 and 9999.");
        }
        if (p["total"].toInt() && p["watched"].toInt() > p["total"].toInt())
            fail("Watched episodes exceed the length of a release.");
    }
    layout(parts);
}

static void reconcileRepeat(Card &card)
{
    const auto repeat = card.value("repeat").toString();
    if (repeat.isEmpty()) return;
    const auto main = position(card);
    if (episodic(card)) {
        if (parseEpisode(main) && parseEpisode(repeat) >= parseEpisode(main)) card.remove("repeat");
    } else {
        static const QRegularExpression numeric(R"(^(\d+)(?:\.(\d+))?$)");
        const auto m = numeric.match(main), r = numeric.match(repeat);
        if (m.hasMatch() && r.hasMatch() &&
            std::pair(r.captured(1).toLongLong(),r.captured(2).toLongLong()) >=
            std::pair(m.captured(1).toLongLong(),m.captured(2).toLongLong())) card.remove("repeat");
    }
}

void setProgress(Card &card, QString text, bool repeat)
{
    text = text.trimmed();
    if (episodic(card) && !text.isEmpty()) {
        const auto mark = parseEpisode(text);
        if (!mark) fail("Use S02E05 or 2x5 for a season and episode.");
        text = mark.text(text);
    }
    if (!repeat && card.value("trackParts").toBool()) fail("Edit watched counts in Parts.");
    const QString field = repeat ? "repeat" : "progress";
    if (text.isEmpty()) card.remove(field);
    else card[field] = text;
    reconcileRepeat(card);
}

Card editCard(Card old, const Card &patch)
{
    Card card = old.isEmpty() ? Card{{"version",1}} : old;
    for (auto key : {"title","kind","author","year","aliases","status","unit","notes","links",
                     "imdb","tmdb","parts","trackParts","archived"})
        if (patch.contains(key)) card[key] = patch[key];
    const auto kind = card.value("kind").toString();
    for (auto key : {"imdb","tmdb"}) {
        if (!patch.contains(key) || !patch[key].isString()) continue;
        const auto value = patch[key].toString().trimmed();
        if (value.isEmpty()) card.remove(key);
        else {
            const auto id = providerId(key,value,kind);
            if (id.isEmpty()) fail(QString(key)=="imdb" ? "Enter an IMDb title link or tt ID." : "Enter a matching TMDB link or numeric ID.");
            card[key] = id;
        }
    }
    if (old.isEmpty() && !patch.contains("parts") && (kind=="anime" || kind=="manga" || kind=="novel")) {
        const auto id = linkedId(card,"anilist");
        if (!id.isEmpty()) card["parts"] = QJsonArray{Card{{"id",id},{"role","season"},{"total",0},{"watched",0}}};
    }
    if (patch["parts"].isArray()) {
        auto parts = patch["parts"].toArray();
        for (int i=0; i<parts.size(); ++i) {
            auto part = parts.at(i).toObject();
            const auto id = providerId("anilist",part.value("id").toString(),kind);
            if (id.isEmpty()) fail("Enter an AniList link for this media type or a numeric ID.");
            part["id"] = id;
            parts[i] = part;
        }
        card["parts"] = parts;
    }
    if (old.contains("tmdbFromImdb")) {
        if (patch.contains("tmdb")) card.remove("tmdbFromImdb");
        else if (linkedId(card,"imdb") != old.value("tmdbFromImdb").toString() ||
                 linkedId(card,"tmdb") != old.value("tmdb").toString()) {
            card.remove("tmdb");
            card.remove("tmdbFromImdb");
        }
    }
    if (!old.isEmpty()) {
        const auto ids = [](const Card &record) {
            QStringList result;
            for (auto p : record["parts"].toArray()) result << p.toObject()["id"].toString();
            return result;
        };
        if ((linkedId(old,"tmdb")!=linkedId(card,"tmdb") && episodic(card)) ||
            ids(card)!=ids(old)) {
            card.remove("latest");
            card.remove("seasons");
        }
    }
    if (patch.contains("progress")) setProgress(card,patch["progress"].toString());
    if (patch.contains("repeat")) setProgress(card,patch["repeat"].toString(),true);
    if (patch.contains("parts") || patch.contains("trackParts")) reconcileRepeat(card);
    return card;
}

static int seasonLength(const Card &card, int season)
{
    if (!card["trackParts"].toBool()) return card["seasons"].toObject().value(QString::number(season)).toInt();
    int total = 0;
    for (const auto &s : layout(card["parts"].toArray()))
        if (s.season == season && s.season) total = s.offset >= 0 && s.total ? s.offset+s.total : 0;
    return total;
}

static bool moveProgress(Card &card, bool repeat, bool back)
{
    if (card["kind"] == "movie") {
        if (back || repeat || card["status"] == "completed") return false;
        card["status"] = "completed";
        return true;
    }
    auto value = card.value(repeat ? "repeat" : "progress").toString();
    if (repeat && value.isEmpty()) return false;
    if (card.value("trackParts").toBool() && !repeat) {
        auto parts = card["parts"].toArray();
        const auto entries = layout(parts);
        int start = -1;
        for (const auto &s : entries) if (s.season && s.watched) start = s.index;
        for (const auto &s : entries) {
            if (!s.season) continue;
            if (back ? s.index!=start : (s.index < start || (s.total && s.watched >= s.total))) continue;
            if (!back && s.watched == 9999) return false;
            auto p = parts[s.index].toObject();
            p["watched"] = s.watched + (back ? -1 : 1);
            parts[s.index] = p;
            card["parts"] = parts;
            reconcileRepeat(card);
            if (!back && card["status"] == "planned") card["status"] = "active";
            return true;
        }
        return false;
    }
    if (back && value.isEmpty()) return false;
    if (episodic(card)) {
        auto mark = value.isEmpty() ? Episode{1,0} : parseEpisode(value);
        if (!mark) return false;
        if (back) {
            if (!mark.episode) return false;
            if (--mark.episode==0 && mark.season>1) {
                const int previous = seasonLength(card,mark.season-1);
                if (previous<=0) return false;
                mark = {mark.season-1,previous};
            }
        } else {
            const int total = seasonLength(card,mark.season);
            if (mark.season==0 && total<=0) return false;
            if (total && mark.episode >= total && seasonLength(card,mark.season+1)>0)
                mark = {mark.season+1, 1};
            else ++mark.episode;
        }
        if (mark.episode > 9999999 || mark.season > 999999) return false;
        value = back && !repeat && !mark.episode ? QString{} : mark.text(value);
    } else {
        static const QRegularExpression pattern(R"(^(\d{1,10})(?:\.(\d{1,9}))?$)");
        const auto m = pattern.match(value.isEmpty() ? "0" : value);
        if (!m.hasMatch()) return false;
        const bool half = card["kind"] == "manga" && m.captured(2) == "5";
        if (back && half) value = m.captured(1);
        else if (!m.hasCaptured(2) || half) {
            const auto n = m.captured(1).toLongLong() + (back ? -1 : 1);
            if (n<0 || n>9999999999LL) return false;
            value = !repeat && !n ? QString{} : QString::number(n);
        } else {
            const int n = m.captured(2).toInt() + (back ? -1 : 1);
            if (n<0 || n>999999999) return false;
            value = m.captured(1) + "." + QString::number(n);
        }
    }
    setProgress(card, value, repeat);
    if (!back && !repeat && card["status"] == "planned") card["status"] = "active";
    return true;
}

bool advance(Card &card, bool repeat) { return moveProgress(card,repeat,false); }
bool retreat(Card &card, bool repeat) { return moveProgress(card,repeat,true); }
}
