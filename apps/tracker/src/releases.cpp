module;
#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <optional>

module tracker.domain;

namespace tracker {
namespace {
// A missing observation keeps the last group value. A known zero means
// nothing has aired. An extra never contributes to a numbered season.
std::optional<Episode> animeRelease(const Card &card, const QJsonArray &parts)
{
    const auto entries = layout(parts);
    const auto previous = parseEpisode(card["latest"].toString());
    const auto lengths = card["seasons"].toObject();
    const bool imported = needsReview(card) && !lengths.isEmpty() && parts.size()>lengths.size() &&
        std::all_of(parts.cbegin(),parts.cend(),[](const auto &p){return p.toObject()["role"]=="season";});
    Episode result;
    bool missing = false, observed = false, retain = false;
    for (const auto &slot : entries) {
        if (!slot.season) continue;
        const auto part = parts[slot.index].toObject();
        const int aired = part["released"].toInt(-1);
        if (aired < 0) {
            missing = true;
            if (previous && previous.season == slot.season &&
                (slot.offset<0 || (previous.episode>slot.offset &&
                 (!slot.total || previous.episode<=slot.offset+slot.total)))) retain = true;
            continue;
        }
        observed = true;
        if (!aired) continue;
        // Older imports labelled every ID as a season, even where several
        // IDs made up one saved season. Do not silently renumber a cour.
        if (imported) {
            const int expected = lengths.value(QString::number(slot.season)).toInt();
            if ((expected && slot.total && expected>slot.total) ||
                (slot.season>lengths.size() && previous && slot.season>previous.season))
                return std::nullopt;
        }
        result = slot.episode(aired);
    }
    if ((missing && !observed) || (retain && previous>result)) return std::nullopt;
    return result;
}

Episode release(const Card &card)
{
    const auto parts = card["parts"].toArray();
    if (card["kind"]=="anime" && !parts.isEmpty()) {
        if (auto observed = animeRelease(card,parts)) return *observed;
    }
    return parseEpisode(card["latest"].toString());
}
}

QString latest(const Card &card)
{
    if (!episodic(card)) return card["latest"].toString();
    const auto mark = release(card);
    return mark.episode>0 ? mark.text(card["progress"].toString()) : QString{};
}

// Keep the format-1 cache coherent for older readers. Reading an existing
// card uses the same projection immediately, without a migration or a write.
void syncReleases(Card &card)
{
    const auto parts = card["parts"].toArray();
    if (const auto mark = animeRelease(card,parts)) {
        if (*mark) card["latest"] = mark->text();
        else card.remove("latest");
    }
    if (needsReview(card)) return;
    QJsonObject lengths;
    for (const auto &slot : layout(parts)) {
        if (slot.season)
            lengths[QString::number(slot.season)] = slot.offset>=0 && slot.total ? slot.offset+slot.total : 0;
    }
    if (!lengths.isEmpty() && (lengths.size()>1 || lengths.value("1").toInt())) card["seasons"] = lengths;
    else card.remove("seasons");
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

}
