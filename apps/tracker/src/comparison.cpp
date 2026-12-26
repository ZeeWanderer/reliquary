module;
#include <QJsonObject>
#include <QJsonArray>
#include <QHash>
#include <QSet>
#include <QRegularExpression>
#include <QVariant>
#include <algorithm>
module tracker.comparison;
import tracker.store;

namespace tracker {
namespace {
const QStringList statuses{"CURRENT","PLANNING","COMPLETED","DROPPED","PAUSED","REPEATING"};
const QStringList localNames{"active","planned","completed","dropped","on-hold","active"};
QString normal(QString text)
{
    static const QRegularExpression punctuation(R"([^\p{L}\p{N}])");
    return text.normalized(QString::NormalizationForm_KC).toCaseFolded().remove(punctuation);
}

QString compareAnime(Offer &offer, const QString &id, int count)
{
    auto &card = offer.change;
    auto &view = offer.description;
    auto parts = card.value("parts").toArray();
    for (const auto &slot : layout(parts)) {
        auto part = parts.at(slot.index).toObject();
        if (part.value("id")!=id) continue;
        if (parts.size()>1) view["part"]=slot.index+1;
        if (count>9999 || (slot.total && count>slot.total)) return "Check part length";
        if (card.value("trackParts").toBool()) {
            view["localProgress"]="Ep "+QString::number(slot.watched);
            if (count>slot.watched) {
                part["watched"]=count;
                parts[slot.index]=part;
                card["parts"]=parts;
            }
            return {};
        }
        if (!count) return {};
        if (!slot.season) return "Extra · review manually";
        if (slot.offset<0) return "Set earlier cour length";
        const auto text = position(card);
        const auto mark = parseEpisode(text);
        if (!text.isEmpty() && (!mark || mark.season==0 || (parts.size()==1 && mark.season!=1)))
            return "Review season number";
        const auto remote = slot.episode(count);
        if (parts.size()>1) view["remotePosition"]=remote.text(text);
        if (remote>mark) setProgress(card,remote.text(text));
        return {};
    }
    return "Review mapping first";
}
}

QJsonArray parseExport(const QJsonObject &data)
{
    if (!data["lists"].isArray()) fail("Choose an AniList JSON export containing lists.");
    QJsonArray entries;
    for (const auto &value : data["lists"].toArray()) {
        const auto row = value.toObject();
        const int id = row["series_id"].toInt(), status = row["status"].toInt(-1);
        if (id <= 0 || status < 0 || status >= statuses.size() || row["progress"].toInt(-1) < 0 ||
            row["progress_volume"].toInt(-1) < 0) fail("Invalid AniList export row.");
        entries.append(Card{{"mediaId",id},{"progress",row["progress"]},{"status",statuses[status]},
                            {"progressVolumes",row["progress_volume"]}});
    }
    return entries;
}

QList<Offer> compareAccount(const QList<Record> &rows, const QJsonArray &entries)
{
    QHash<QString,QList<int>> byId;
    QSet<QString> titles;
    for (int i = 0; i < rows.size(); ++i) {
        const auto &card = rows[i].card;
        for (const auto p : card["parts"].toArray()) byId[p.toObject()["id"].toString()].append(i);
        titles.insert(normal(card["title"].toString()));
        for (const auto a : card["aliases"].toArray()) titles.insert(normal(a.toString()));
    }
    QList<Offer> offers;
    QSet<int> seen;
    for (const auto &value : entries) {
        const auto entry = value.toObject(), media = entry["media"].toObject();
        const auto status = entry["status"].toString();
        const int number = entry["mediaId"].toInt(), amount = entry["progress"].toInt(-1);
        const auto id = QString::number(number);
        if (number <= 0 || !statuses.contains(status) || amount < 0 || media["id"].toInt()!=number ||
            (media["type"]!="ANIME" && media["type"]!="MANGA")) fail("Incomplete AniList response.");
        if (seen.contains(number)) continue;
        seen.insert(number);
        const auto names = media["title"].toObject();
        auto name = names["english"].toString(names["romaji"].toString(names["native"].toString()));
        if (name.isEmpty()) name = "AniList " + id;
        const QString kind = media["type"]=="ANIME" ? "anime" : media["format"]=="NOVEL" ? "novel" : "manga";
        const bool anime = kind == "anime";
        const int total = media[anime ? "episodes" : "chapters"].toInt();
        const auto state = localNames[statuses.indexOf(status)];
        const int progress = amount == 0 && status == "COMPLETED" ? total : amount;
        const auto matches = byId.value(id);
        Offer offer;
        auto &view = offer.description;
        view = {{"id",id},{"name",name},{"kind",kind},{"remote",progress},{"state",state},
                {"url",QString("https://anilist.co/")+(anime ? "anime/" : "manga/")+id}};
        QString warning;
        if (matches.size() > 1) warning = "Shared ID · review cards";
        else if (status == "REPEATING") warning = "Repeat · review manually";
        else if (!anime && entry["progressVolumes"].toInt() > 0 && !progress) warning = "Volume-only progress";
        else if (anime && total && amount > total) warning = "Check episode count";
        else if (matches.isEmpty()) {
            QStringList aliases;
            for (auto key : {"english","romaji","native"}) aliases << names[key].toString();
            aliases.append(media["synonyms"].toVariant().toStringList());
            aliases.removeAll(""); aliases.removeAll(name); aliases.removeDuplicates();
            for (const auto &title : aliases + QStringList{name})
                if (titles.contains(normal(title))) warning = "Possible title match";
            Card part{{"id",id},{"name",name},{"role","season"},{"total",anime ? total : 0},
                      {"watched",anime ? progress : 0},{"format",media["format"]}};
            offer.change = Card{{"version",1},{"title",name},{"kind",kind},{"status",state},
                {"parts",QJsonArray{part}},{"aliases",QJsonArray::fromStringList(aliases)},{"links",QJsonArray{}}};
            if (anime) offer.change["trackParts"]=true;
            else if (progress) offer.change["progress"]=QString::number(progress);
            view["action"]="Add card";
        } else {
            offer.row = matches.first();
            const auto &local = rows[offer.row].card;
            offer.change = local;
            view["cardId"]=local["id"].toString();
            view["localName"]=local["title"].toString();
            view["localProgress"]=progressLabel(local);
            view["localState"]=local["status"].toString();
            if (local["archived"].toBool()) warning = "Already archived";
            else if (local["kind"]!=kind || needsReview(local)) warning = "Review mapping first";
            else if (anime) warning = compareAnime(offer,id,progress);
            else {
                const auto text = position(local);
                bool ok;
                const auto chapter = text.toInt(&ok);
                const auto unit = local["unit"].toString().toLower();
                if ((!ok && !text.isEmpty()) || (!unit.isEmpty() && unit != "ch" && unit != "chapter"))
                    warning = "Review chapter format";
                else if (progress > chapter) offer.change["progress"] = QString::number(progress);
            }
            if (offer.change != local) view["action"]="Keep furthest";
            if (local["parts"].toArray().size()==1 && local["status"]!=state)
                view["statusChoice"]=true;
        }
        if (!warning.isEmpty()) {
            view.remove("action"); view.remove("statusChoice");
            view["warning"]=warning;
        }
        if (!view.contains("action") && warning.isEmpty() && !view.contains("statusChoice")) continue;
        offers << offer;
    }
    return offers;
}
}
