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
module tracker.domain;

namespace tracker {
QString Episode::text() const
{
    return *this ? QString("S%1E%2").arg(season).arg(episode) : QString{};
}

Episode parseEpisode(const QString &text)
{
    static const QRegularExpression pattern(R"(^(?:[sS]\s*([1-9]\d{0,5})\s*[eE]\s*(\d{1,7})|([1-9]\d{0,5})\s*[xX]\s*(\d{1,7}))$)");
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
        return Episode{i->season, i->offset + i->watched}.text();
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
                return Episode{it->season, it->offset + released}.text();
        }
        return {};
    }
    const auto value = card["latest"].toString();
    if (episodic(card) && parseEpisode(value).episode == 0) return {};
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
    const auto imdb = card["imdb"].toString(), tmdb = card["tmdb"].toString();
    if (!imdb.isEmpty()) result << "https://www.imdb.com/title/" + imdb + "/";
    if (!tmdb.isEmpty()) result << "https://www.themoviedb.org/" +
        QString(card["kind"] == "movie" ? "movie/" : "tv/") + tmdb;
    const QString base = card["kind"] == "anime" ? "https://anilist.co/anime/" : "https://anilist.co/manga/";
    for (const auto &part : card["parts"].toArray())
        result << base + part.toObject()["id"].toString();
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
    const auto parts = card["parts"].toArray();
    QJsonArray result;
    QHash<QString,int> counts;
    for (const auto &url : addresses(card)) {
        const QUrl parsed(url);
        auto host = parsed.host();
        if (host.startsWith("www.")) host.remove(0,4);
        const auto name = names.value(host,host);
        QString detail;
        if (host=="anilist.co" && parts.size()>1) {
            const auto id = parsed.path().section('/',2,2);
            int season=0, extra=0, cour=1;
            for (const auto &value : parts) {
                const auto part = value.toObject();
                const auto role = part["role"].toString();
                if (role=="season") { ++season; cour=1; }
                else if (role=="cour") ++cour;
                else ++extra;
                if (part["id"]!=id) continue;
                detail = part["name"].toString();
                if (detail.isEmpty()) {
                    if (!card["trackParts"].toBool()) detail = "№ "+id;
                    else if (role=="extra") detail = "Extra "+QString::number(extra);
                    else if (role=="cour") detail = QString("S%1 · Cour %2").arg(season).arg(cour);
                    else detail = "Season "+QString::number(season);
                }
                break;
            }
        }
        const int number = ++counts[name];
        if (detail.isEmpty() && number>1) detail = QString::number(number);
        result << Card{{"url",url},{"name",name},{"detail",detail},{"host",host}};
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
    static const QRegularExpression anilist(R"(^(?:anilist:|(?:https?://)?(?:www\.)?anilist\.co/(?:anime|manga)/)(\d+)(?:[/?#].*)?$)");
    const auto result = anilist.match(text);
    if (result.hasMatch()) {
        provider = "anilist";
        id = result.captured(1);
    } else if (text.startsWith("tmdb:") || text.startsWith("imdb:")) {
        provider = text.left(4);
        id = text.mid(5);
    }
}

bool CardQuery::matches(const Card &card, QString *cachedText) const
{
    if (text.isEmpty() || card["id"] == text) return true;
    if (provider == "anilist") {
        for (const auto part : card["parts"].toArray())
            if (part.toObject()["id"] == id) return true;
        return false;
    }
    if (!provider.isEmpty()) return !id.isEmpty() && card[provider] == id;
    if (!cachedText) return searchable(card).contains(text);
    if (cachedText->isNull()) *cachedText = searchable(card);
    return cachedText->contains(text);
}

static bool validId(const QString &id)
{
    return id.toInt() > 0 && id == QString::number(id.toInt());
}

void validate(const Card &card)
{
    if (card["version"].toInt() != 1 || card["title"].toString().trimmed().isEmpty()
        || !kinds.contains(card["kind"].toString()) || !states.contains(card["status"].toString()))
        fail("Check the title, type, status and format version.");
    for (auto key : {"links", "parts", "aliases"})
        if (card.contains(key) && !card[key].isArray()) fail("Invalid list field.");
    for (auto key : {"progress", "repeat","notes","unit","imdb","tmdb","author","year","latest"})
        if (card.contains(key) && !card[key].isString()) fail("Expected a text field for " + QString(key));
    if (card.contains("archived") && !card["archived"].isBool()) fail("Invalid archive flag.");
    if (card.contains("updated") && !card["updated"].isString()) fail("Invalid update time.");
    for (const auto alias : card["aliases"].toArray())
        if (!alias.isString()) fail("Aliases must be text.");
    if (card.contains("trackParts") && !card["trackParts"].isBool()) fail("Invalid part tracking mode.");
    for (auto key : {"progress", "repeat"}) {
        const QString value = card[key].toString();
        if (!value.isEmpty() && episodic(card) && !parseEpisode(value))
            fail("Use a season and episode such as S2E5.");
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
        if (!mark) fail("Use S2E5 or 2x5 for a season and episode.");
        text = mark.text();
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
    if (old.contains("id")) {
        const auto ids = [](const Card &record) {
            QStringList result;
            for (auto p : record["parts"].toArray()) result << p.toObject()["id"].toString();
            return result;
        };
        if ((old["tmdb"].toString()!=card.value("tmdb").toString() && card["kind"]=="series") ||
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

bool advance(Card &card, bool repeat)
{
    if (card["kind"] == "movie") {
        if (card["status"] == "completed") return false;
        card["status"] = "completed";
        return true;
    }
    auto value = card.value(repeat ? "repeat" : "progress").toString();
    if (repeat && value.isEmpty()) return false;
    if (card.value("trackParts").toBool() && !repeat) {
        auto parts = card["parts"].toArray();
        const auto entries = layout(parts);
        int start = 0;
        for (const auto &s : entries) if (s.season && s.watched) start = s.index;
        for (const auto &s : entries) {
            if (!s.season || s.index < start || (s.total && s.watched >= s.total)) continue;
            if (s.watched == 9999) return false;
            auto p = parts[s.index].toObject();
            p["watched"] = s.watched + 1;
            parts[s.index] = p;
            card["parts"] = parts;
            reconcileRepeat(card);
            if (card["status"] == "planned") card["status"] = "active";
            return true;
        }
        return false;
    }
    if (episodic(card)) {
        auto mark = value.isEmpty() ? Episode{1,0} : parseEpisode(value);
        if (!mark) return false;
        auto counts = card.value("seasons").toObject();
        if (card.value("trackParts").toBool()) {
            counts = {};
            for (const auto &s : layout(card["parts"].toArray()))
                if (s.season) counts[QString::number(s.season)] = s.offset >= 0 && s.total ? s.offset+s.total : 0;
        }
        const int total = counts[QString::number(mark.season)].toInt();
        if (total && mark.episode >= total && counts[QString::number(mark.season+1)].toInt() > 0)
            mark = {mark.season+1, 1};
        else ++mark.episode;
        if (mark.episode > 9999999 || mark.season > 999999) return false;
        value = mark.text();
    } else {
        static const QRegularExpression pattern(R"(^(\d{1,10})(?:\.(\d{1,9}))?$)");
        const auto m = pattern.match(value.isEmpty() ? "0" : value);
        if (!m.hasMatch()) return false;
        if (!m.hasCaptured(2) || (card["kind"] == "manga" && m.captured(2) == "5"))
            value = QString::number(m.captured(1).toLongLong() + 1);
        else value = m.captured(1) + "." + QString::number(m.captured(2).toInt()+1);
    }
    setProgress(card, value, repeat);
    if (!repeat && card["status"] == "planned") card["status"] = "active";
    return true;
}
}
