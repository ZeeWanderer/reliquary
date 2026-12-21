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
            else if (local["trackParts"].toBool()) {
                auto parts = local["parts"].toArray();
                for (int i = 0; i < parts.size(); ++i) {
                    auto part = parts[i].toObject();
                    if (part["id"] != id) continue;
                    const int watched = part["watched"].toInt();
                    if (parts.size()>1) view["part"]=i+1;
                    view["localProgress"]="Ep "+QString::number(watched);
                    if (part["total"].toInt() && progress > part["total"].toInt()) warning = "Check part length";
                    else if (progress > watched) {
                        part["watched"]=progress;
                        parts[i]=part;
                        offer.change["parts"]=parts;
                    }
                    break;
                }
            } else {
                const auto text = position(local);
                const auto mark = parseEpisode(text);
                bool ok;
                const auto chapter = text.toInt(&ok);
                const auto unit = local["unit"].toString().toLower();
                if (anime && !text.isEmpty() && mark.season != 1) warning = "Review season number";
                else if (!anime && ((!ok && !text.isEmpty()) || (!unit.isEmpty() && unit != "ch" && unit != "chapter")))
                    warning = "Review chapter format";
                else if (progress > (anime ? mark.episode : chapter))
                    offer.change["progress"] = anime ? Episode{1,progress}.text() : QString::number(progress);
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
