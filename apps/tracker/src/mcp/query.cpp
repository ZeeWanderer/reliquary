module;
#include <QCryptographicHash>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
module tracker.mcp;
import :service_p;
import tracker.store;
import reliquary.retrieval;
namespace agent = reliquary::mcp;

namespace tracker::mcp {
namespace {
QString rev(const Record &r)
{
    return QString::fromLatin1(r.revision.toHex());
}
QString id(const Record &r)
{
    return r.card["id"].toString();
}
int size(const Object &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact).size();
}

struct Index {
    QHash<QString, int> occurrences;
    explicit Index(const QList<Record> &rows)
    {
        for (const auto &row : rows)
            if (!row.card["archived"].toBool())
                for (const auto p : row.card["parts"].toArray())
                    ++occurrences[p.toObject()["id"].toString()];
    }
    bool duplicate(const Card &card) const
    {
        for (const auto p : card["parts"].toArray())
            if (occurrences.value(p.toObject()["id"].toString()) > 1) return true;
        return false;
    }
    bool review(const Card &card) const { return needsReview(card) || duplicate(card); }
};

Object describe(const QList<Record> &rows, const Index &index, bool readOnly)
{
    Object types, statuses;
    int archived = 0, fresh = 0, review = 0;
    for (const auto &r : rows) {
        if (r.card["archived"].toBool()) {
            ++archived;
            continue;
        }
        const auto kind = r.card["kind"].toString(), state = r.card["status"].toString();
        types[kind] = types[kind].toInt() + 1;
        statuses[state] = statuses[state].toInt() + 1;
        fresh += hasNew(r.card);
        review += index.review(r.card);
    }
    return {{"readOnly", readOnly}, {"total", rows.size()}, {"archived", archived}, {"byKind", types},
            {"byStatus", statuses}, {"fresh", fresh},       {"review", review}};
}

// Field continuations bind the card, revision and field independently of the enclosing query.
void section(Object &out, const Card &card, const QString &key, const QString &scope, const Object &args, bool expand)
{
    const agent::Page page(scope+"/section",{{"id",out["id"]},{"section",key},{"cursor",args.value("cursor")}},
                           out["revision"].toString().toUtf8());
    const int offset=agent::compatibility() ? args["offset"].toInt() : page.position();
    int end, total;
    if (key == "notes") {
        const auto notes = card[key].toString();
        total = notes.size();
        if (offset > total || (offset < total && notes[offset].isLowSurrogate())) fail("Invalid note offset.");
        end = std::min(total, offset + (expand ? 8192 : 512));
        if (end < total && notes[end].isLowSurrogate()) --end;
        out[key] = notes.mid(offset, end - offset);
    } else {
        const auto values = key == "sites" ? sites(card) : card[key].toArray();
        total = values.size();
        if (offset > total) fail("Invalid list offset.");
        Array page;
        end = offset;
        int used = 0;
        while (end < total && page.size() < (expand ? 50 : 6)) {
            const auto item = values.at(end);
            const auto bytes = QJsonDocument(Array{item}).toJson(QJsonDocument::Compact).size();
            if (bytes > 48000) fail("One " + key + " item is too large. Inspect the card in Tracker.");
            if (!page.isEmpty() && used + bytes > (expand ? 48000 : 4096)) break;
            page << item;
            used += bytes;
            ++end;
        }
        out[key] = page;
    }
    if (end < total) {
        auto next = out.value("next").toObject();
        next[key] = agent::compatibility() ? QJsonValue(end) : QJsonValue(page.after(QString::number(end)));
        out["next"] = next;
    }
}

Object project(const Record &r, const Index &index, const Array &fields, const QString &scope)
{
    Object out{{"id", id(r)}, {"revision", rev(r)}};
    const auto &c = r.card;
    for (const auto &field : fields) {
        const auto f = field.toString();
        if (sections.contains(f))
            section(out, c, f, scope, {}, false);
        else if (f == "position")
            out[f] = position(c);
        else if (f == "label")
            out[f] = progressLabel(c);
        else if (f == "latest")
            out[f] = latest(c);
        else if (f == "fresh")
            out[f] = hasNew(c);
        else if (f == "review")
            out[f] = index.review(c);
        else if (f == "duplicate")
            out[f] = index.duplicate(c);
        else if (f == "archived" || f == "trackParts" || f == "partsReviewed")
            out[f] = c[f].toBool();
        else if (c.contains(f))
            out[f] = c[f];
        else
            out[f] = QJsonValue::Null;
    }
    return out;
}

Object query(const QList<Record> &rows, const Index &index, Object args, const QString &scope, const QStringList &issues)
{
    const auto ids = args.value("ids").toArray();
    const auto term = args.value("query").toString().trimmed().toCaseFolded();
    if (args.contains("query") && term.isEmpty()) fail("Supply a non-empty search or omit query.");
    const CardQuery search(term);
    const agent::Query words(term);
    QHash<const Record *,int> scores;
    QHash<const Record *,QString> reasons;
    QList<const Record *> matchesList;
    Array missing;
    for (const auto &r : rows) {
        const auto &c = r.card;
        if (!ids.isEmpty() && !ids.contains(id(r))) continue;
        if ((ids.isEmpty() || args.contains("archived")) &&
            c["archived"].toBool() != args.value("archived").toBool())
            continue;
        if (args.contains("kind") && args["kind"] != c["kind"]) continue;
        if (args.contains("status") && args["status"] != c["status"]) continue;
        if (args.contains("fresh") && args["fresh"].toBool() != hasNew(c)) continue;
        if (args.contains("review") && args["review"].toBool() != index.review(c)) continue;
        if (term.isEmpty() || search.exactProvider() || agent::compatibility()) {
            if (!search.matches(c)) continue;
        } else {
            QStringList values{c["title"].toString(),c["author"].toString(),c["year"].toString()};
            values << c["aliases"].toVariant().toStringList();
            for (const QJsonValue part:c["parts"].toArray()) values << part["name"].toString();
            values << addresses(c);
            int score=id(r)==term ? 100000 : words.rank(values);
            if (!score) continue;
            scores.insert(&r,score);
            if (!c["title"].toString().contains(term,Qt::CaseInsensitive)) {
                for (const auto &v:c["aliases"].toArray())
                    if (words.rank({v.toString()})) reasons[&r]="alias "+v.toString();
                for (const QJsonValue part:c["parts"].toArray())
                    if (words.rank({part["name"].toString()})) reasons[&r]="part "+part["name"].toString();
            }
        }
        matchesList << &r;
    }
    if (!ids.isEmpty()) {
        for (const auto &key : ids)
            if (std::none_of(matchesList.begin(), matchesList.end(), [&](auto r) { return id(*r) == key; }))
                missing << key;
    }
    const bool recent = args.value("order") != "title";
    std::sort(matchesList.begin(), matchesList.end(), [&](auto a, auto b) {
        if (!args.contains("order") && scores.value(a)!=scores.value(b)) return scores.value(a)>scores.value(b);
        const auto &x = a->card, &y = b->card;
        if (recent && x["updated"].toString() != y["updated"].toString())
            return x["updated"].toString() > y["updated"].toString();
        const int cmp = x["title"].toString().compare(y["title"].toString(), Qt::CaseInsensitive);
        return cmp ? cmp < 0 : id(*a) < id(*b);
    });

    const auto supplied=args;
    const auto cursor = args.take("cursor").toString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QJsonDocument(args).toJson(QJsonDocument::Compact));
    for (const auto &r : rows)
        hash.addData(r.revision);
    if (!agent::compatibility()) hash.addData(issues.join('\n').toUtf8());
    const auto snapshot=hash.result();
    const agent::Page page(scope+"/cards",supplied,snapshot);
    const auto prefix = QString::fromLatin1(snapshot.toHex().left(24)) + "-";
    int start = 0;
    if (!cursor.isEmpty() && !agent::compatibility()) {
        const auto key=page.boundary();
        while (start<matchesList.size() && id(*matchesList[start])!=key) ++start;
        if (start>=matchesList.size()) fail("Card boundary changed. Repeat without cursor.");
        ++start;
    } else if (!cursor.isEmpty()) {
        start = cursor.mid(prefix.size()).toInt();
        if (start <= 0 || start >= matchesList.size() || cursor != prefix + QString::number(start))
            fail("Query or catalogue changed. Repeat the search without cursor.");
    }
    const auto fields = args.value("fields").toArray(!agent::compatibility() && !ids.isEmpty()
        ? Array{"title","kind","status","label","latest"} : Array{"title", "kind", "status", "label", "latest", "review"});
    const int limit = args.value("limit").toInt(ids.isEmpty() ? 10 : 50);
    Array cards;
    int bytes = 0;
    for (int i = start; i < matchesList.size() && cards.size() < limit; ++i) {
        auto card = project(*matchesList.at(i), index, fields,scope);
        if (reasons.contains(matchesList.at(i))) card["matched"]=reasons.value(matchesList.at(i));
        const auto length = size(card);
        if (length > 64000)
            fail("Card " + id(*matchesList.at(i)) + " exceeds the result budget. Select fewer fields.");
        if (!cards.isEmpty() && bytes+length>(agent::compatibility() ? 64000 : 8000)) break;
        cards << card;
        bytes += length;
    }
    Object result{{"matched", matchesList.size()}, {"cards", cards}};
    if (!missing.isEmpty()) result["unmatched"] = missing;
    if (start + cards.size() < matchesList.size())
        result["cursor"] = agent::compatibility() ? prefix + QString::number(start + cards.size())
                                                   : page.after(cards.at(cards.size()-1)["id"].toString());
    return result;
}
}

Object Service::invoke(const QString &tool, const Object &args)
{
    QStringList issues;
    const QString scope=store.path()+(readOnly ? "/ro" : "/rw");
    auto ids=args["ids"].toVariant().toStringList();
    if (tool=="read_card_section") ids << args["id"].toString();
    const auto fields=args["fields"].toArray();
    const bool direct=!agent::compatibility() && !ids.isEmpty() && !args.contains("review")
                      && !fields.contains("review") && !fields.contains("duplicate");
    if (tool=="query_cards" && !direct && !agent::compatibility() && args.contains("query")) {
        return agent::cachedRead(scope+"/cards",args,[&]() -> QByteArray {
            const auto marker=agent::fileStamp(store.path()+"/tracker.json");
            if (marker.isEmpty()) return {};
            const auto cards=agent::directoryStamp(store.path()+"/cards",".json");
            return cards.isEmpty() ? QByteArray{} : marker+cards;
        },[&] {
            const auto rows=store.load(issues,{},agent::cancellation());
            agent::checkCancelled();
            auto result=query(rows,Index(rows),args,scope,issues);
            if (!issues.isEmpty()) result["skipped"]=issues.size();
            return result;
        });
    }
    const auto rows=direct ? store.selected(ids,issues) : store.load(issues,{},agent::cancellation());
    agent::checkCancelled();
    Object result;
    if (tool == "describe_catalogue") {
        result = describe(rows, Index(rows), readOnly);
        if (agent::compatibility()) result["directory"] = store.path();
    } else if (tool == "query_cards")
        result = query(rows, Index(rows), args,scope,issues);
    else if (tool == "read_card_section") {
        const auto it =
            std::find_if(rows.begin(), rows.end(), [&](const auto &r) { return id(r) == args["id"]; });
        if (it == rows.end()) fail("Card not found. Query the catalogue again.");
        if (rev(*it) != args["revision"]) fail("Card changed. Query it again before continuing.");
        result = {{"id", id(*it)}, {"revision", rev(*it)}};
        section(result, it->card, args["section"].toString(), scope, args, true);
    } else if (tool == "compare_anilist")
        result = compareList(rows, args);
    else {
        if (readOnly) fail("Read-only catalogue.");
        if (!issues.isEmpty() && tool == "create_card")
            fail("Resolve unreadable cards before checking for duplicates.");
        result = mutate(rows, tool, args);
    }
    if (!issues.isEmpty()) {
        result["skipped"] = issues.size();
        if (tool == "describe_catalogue" || direct) result["issues"] = Array::fromStringList(issues.mid(0, 5));
    }
    return result;
}
}
