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

// Every truncated field carries its own continuation, valid only for this
// exact card revision. Keep offsets in UTF-16 units for Qt string slicing.
void section(Object &out, const Card &card, const QString &key, int offset, bool expand)
{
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
        next[key] = end;
        out["next"] = next;
    }
}

Object project(const Record &r, const Index &index, const Array &fields)
{
    Object out{{"id", id(r)}, {"revision", rev(r)}};
    const auto &c = r.card;
    for (const auto &field : fields) {
        const auto f = field.toString();
        if (sections.contains(f))
            section(out, c, f, 0, false);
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

Object query(const QList<Record> &rows, const Index &index, Object args)
{
    const auto ids = args.value("ids").toArray();
    const auto term = args.value("query").toString().trimmed().toCaseFolded();
    if (args.contains("query") && term.isEmpty()) fail("Supply a non-empty search or omit query.");
    const CardQuery search(term);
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
        if (search.matches(c)) matchesList << &r;
    }
    if (!ids.isEmpty()) {
        for (const auto &key : ids)
            if (std::none_of(matchesList.begin(), matchesList.end(), [&](auto r) { return id(*r) == key; }))
                missing << key;
    }
    const bool recent = args.value("order") != "title";
    std::sort(matchesList.begin(), matchesList.end(), [recent](auto a, auto b) {
        const auto &x = a->card, &y = b->card;
        if (recent && x["updated"].toString() != y["updated"].toString())
            return x["updated"].toString() > y["updated"].toString();
        const int cmp = x["title"].toString().compare(y["title"].toString(), Qt::CaseInsensitive);
        return cmp ? cmp < 0 : id(*a) < id(*b);
    });

    const auto cursor = args.take("cursor").toString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QJsonDocument(args).toJson(QJsonDocument::Compact));
    for (const auto &r : rows)
        hash.addData(r.revision);
    const auto prefix = QString::fromLatin1(hash.result().toHex().left(24)) + "-";
    int start = 0;
    if (!cursor.isEmpty()) {
        start = cursor.mid(prefix.size()).toInt();
        if (start <= 0 || start >= matchesList.size() || cursor != prefix + QString::number(start))
            fail("Query or catalogue changed. Repeat the search without cursor.");
    }
    const auto fields = args.value("fields").toArray({"title", "kind", "status", "label", "latest", "review"});
    const int limit = args.value("limit").toInt(ids.isEmpty() ? 10 : 50);
    Array cards;
    int bytes = 0;
    for (int i = start; i < matchesList.size() && cards.size() < limit; ++i) {
        const auto card = project(*matchesList.at(i), index, fields);
        const auto length = size(card);
        if (length > 64000)
            fail("Card " + id(*matchesList.at(i)) + " exceeds the result budget. Select fewer fields.");
        if (bytes + length > 64000) break;
        cards << card;
        bytes += length;
    }
    Object result{{"matched", matchesList.size()}, {"cards", cards}};
    if (!missing.isEmpty()) result["unmatched"] = missing;
    if (start + cards.size() < matchesList.size())
        result["cursor"] = prefix + QString::number(start + cards.size());
    return result;
}
}

Object Service::invoke(const QString &tool, const Object &args)
{
    QStringList issues;
    const auto rows = store.load(issues);
    Object result;
    if (tool == "describe_catalogue") {
        result = describe(rows, Index(rows), readOnly);
        result["directory"] = store.path();
    } else if (tool == "query_cards")
        result = query(rows, Index(rows), args);
    else if (tool == "read_card_section") {
        const auto it =
            std::find_if(rows.begin(), rows.end(), [&](const auto &r) { return id(r) == args["id"]; });
        if (it == rows.end()) fail("Card not found. Query the catalogue again.");
        if (rev(*it) != args["revision"]) fail("Card changed. Query it again before continuing.");
        result = {{"id", id(*it)}, {"revision", rev(*it)}};
        section(result, it->card, args["section"].toString(), args["offset"].toInt(), true);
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
        if (tool == "describe_catalogue") result["issues"] = Array::fromStringList(issues.mid(0, 5));
    }
    return result;
}
}
