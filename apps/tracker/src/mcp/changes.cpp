module;
#include <QDateTime>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <stdexcept>
module tracker.mcp;
import :service_p;
import tracker.store;
import reliquary.retrieval;

namespace tracker::mcp {
namespace {
void combine(Card &patch, const Card &card, const Object &change, QString field, QString add, QString remove)
{
    if (!change.contains(add) && !change.contains(remove)) return;
    auto values = card[field].toArray();
    const auto additions = change[add].toArray();
    for (const auto &item : change[remove].toArray()) {
        if (additions.contains(item)) fail("Cannot add and remove the same " + field + " value.");
        if (!values.contains(item)) fail("Value to remove is absent from " + field + ". Read the card again.");
        for (int i = values.size() - 1; i >= 0; --i)
            if (values.at(i) == item) values.removeAt(i);
    }
    for (const auto &item : additions)
        if (!values.contains(item)) values << item;
    patch[field] = values;
}

Card changeCard(const Card &card, const Object &change)
{
    auto patch = change["set"].toObject();
    if (card["archived"].toBool() && (!patch.contains("archived") || patch.value("archived").toBool()))
        fail("This card is archived. Restore it with archived false.");
    if (change.contains("appendNote")) {
        if (patch.contains("notes")) fail("Choose set.notes or appendNote.");
        auto notes = card["notes"].toString();
        if (!notes.isEmpty() && !notes.endsWith('\n')) notes += '\n';
        patch["notes"] = notes + change["appendNote"].toString();
    }
    combine(patch, card, change, "links", "addLinks", "removeLinks");
    combine(patch, card, change, "aliases", "addAliases", "removeAliases");
    if (patch.isEmpty() && !change.contains("advance")) fail("Specify a card change.");
    if (card["kind"] == "movie" &&
        (patch.contains("progress") || patch.contains("repeat") || change["advance"] == "repeat"))
        fail("Movies use status. Set completed to mark watched.");
    auto updated = editCard(card, patch);
    if (change.contains("advance")) {
        if (patch.contains("progress") || patch.contains("repeat") || patch.contains("status"))
            fail("Choose advance or explicit progress and status.");
        if (!advance(updated, change["advance"] == "repeat"))
            fail("Cannot advance this mark. Check the position or part counts.");
    }
    return updated;
}

Card arrange(const Card &card, const Object &args)
{
    if (card["archived"].toBool()) fail("Restore the card before editing its releases.");
    const bool anime = card["kind"] == "anime";
    if (!anime && card["kind"] != "manga" && card["kind"] != "novel")
        fail("Only anime, manga and novels can have AniList releases.");
    QHash<QString, Card> retained;
    for (const auto p : card["parts"].toArray())
        retained.insert(p.toObject()["id"].toString(), p.toObject());
    const bool map = args["mapProgress"].toBool();
    const bool track = args["trackParts"].toBool(map || card["trackParts"].toBool());
    if (map && (!track || !anime || card["trackParts"].toBool()))
        fail("Map a group mark only when switching an anime to part tracking.");
    Array parts;
    for (const auto &value : args["parts"].toArray()) {
        const auto input = value.toObject();
        const auto id = providerId("anilist", input["id"].toString(), card["kind"].toString());
        if (id.isEmpty()) fail("Use an AniList link for this media type or a numeric ID.");
        auto part = retained.take(id);
        if (part.isEmpty()) part = {{"id", id}, {"role", "season"}, {"watched", 0}, {"total", 0}};
        for (auto key : {"role", "total", "watched"})
            if (input.contains(key)) part[key] = input[key];
        if (map && input.contains("watched") && part["role"] != "extra")
            fail("Choose mapProgress or explicit numbered watched counts.");
        if (!anime && (part["role"] != "season" || part["watched"].toInt()))
            fail("Use chapter progress for manga and novels.");
        parts << part;
    }
    for (const auto &key : args["removeIds"].toArray())
        if (!retained.remove(key.toString())) fail("removeIds must name only existing IDs omitted from parts.");
    if (!retained.isEmpty()) fail("Missing existing parts. Keep them or explicitly supply removeIds.");
    if (map) {
        const auto mark = parseEpisode(card["progress"].toString());
        if (!mark) fail("No season and episode mark to map.");
        parts = distribute(parts, mark);
    }
    Card patch{{"parts", parts}, {"partsReviewed", anime && card.contains("id")}};
    if (track || card.contains("trackParts")) patch["trackParts"] = track;
    const auto updated = editCard(card, patch);
    if (args["preserveRecency"].toBool()) {
        const auto counts = [](const Card &record) {
            QHash<QString,int> watched;
            for (const auto &part : record["parts"].toArray()) {
                const auto p = part.toObject();
                if (const auto n = p["watched"].toInt()) watched.insert(p["id"].toString(), n);
            }
            return watched;
        };
        if (track!=card["trackParts"].toBool() || position(updated)!=position(card) ||
            updated["repeat"]!=card["repeat"] || counts(updated)!=counts(card))
            fail("Keep progress, watched counts and tracking mode unchanged when preserving recency.");
    }
    return updated;
}

Object receipt(const Store &store, const Record &before, Card after, bool apply, bool personal = true,
               const QList<Record> *candidates=nullptr)
{
    validate(after);
    const auto &old = before.card;
    Array fields;
    for (const auto &key : after.keys())
        if (old[key] != after.value(key)) fields << key;
    for (const auto &key : old.keys())
        if (!after.contains(key)) fields << key;
    Object result{{"title", after.value("title").toString().left(200)},
                  {"changed", fields},
                  {"position", position(after).left(160)},
                  {"status", after.value("status")},
                  {"archived", after.value("archived").toBool()}};
    if (after.contains("repeat")) result["repeat"] = after.value("repeat").toString().left(160);
    if (!old.isEmpty()) {
        result["id"] = old["id"];
        result["revision"] = QString::fromLatin1(before.revision.toHex());
        result["previousPosition"] = position(old).left(160);
    }
    if (fields.isEmpty())
        result["outcome"] = "unchanged";
    else if (!apply)
        result["outcome"] = "preview";
    else {
        if (personal) after["updated"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        reliquary::mcp::checkCancelled();
        const auto saved = store.save(after, before.revision, 2000, candidates, reliquary::mcp::cancellation());
        result["id"] = saved.card["id"];
        result["revision"] = QString::fromLatin1(saved.revision.toHex());
        result["outcome"] = old.isEmpty() ? "created" : "saved";
    }
    return result;
}

Object create(const Store &store, const QList<Record> &rows, const Object &args)
{
    auto input = args["card"].toObject();
    input["title"] = input.value("title").toString().trimmed();
    if (!input.contains("status")) input["status"] = "planned";
    if (input["kind"] == "movie" && (input.contains("progress") || input.contains("repeat")))
        fail("Movies use status instead of a progress mark.");
    const bool grouped = input.value("trackParts").toBool();
    if (grouped && input.contains("progress")) fail("Use watched counts when creating a part-tracked card.");
    auto base = input;
    if (input.contains("parts")) base["parts"] = Array{};
    base.remove("trackParts");
    auto card = editCard({}, base);
    if (input.contains("parts")) {
        card = arrange(card, input);
    } else if (grouped)
        fail("Part tracking requires AniList releases.");
    validate(card);
    if (!reliquary::mcp::compatibility()) {
        const auto requested=args["request_id"].toString();
        if (args["apply"].toBool() && requested.isEmpty()) fail("Preview first and supply the same request_id on apply.");
        const auto target=requested.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : requested;
        if (QUuid(target).isNull()) fail("Supply a non-null request_id.");
        card["id"]=target;
        for (const auto &r:rows) {
            if (r.card["id"]!=target) continue;
            auto existing=r.card;
            existing.remove("updated");
            if (card!=existing) fail("This request_id already exists with different data. Inspect that card.");
            return {{"outcome","already saved"},{"id",target},{"revision",QString::fromLatin1(r.revision.toHex())}};
        }
    }
    if (!args["allowDuplicate"].toBool()) {
        QSet<QString> ids;
        for (const auto &p : card.value("parts").toArray())
            ids.insert(p.toObject()["id"].toString());
        const auto imdb = linkedId(card,"imdb"), tmdb = linkedId(card,"tmdb");
        Array candidates;
        for (const auto &row : rows) {
            const auto &c = row.card;
            bool match = c["kind"] == card.value("kind") &&
                         !c["title"].toString().compare(card.value("title").toString(), Qt::CaseInsensitive);
            if (!imdb.isEmpty() && imdb == linkedId(c,"imdb")) match = true;
            if (!tmdb.isEmpty() && tmdb == linkedId(c,"tmdb") &&
                (c["kind"] == "movie") == (card.value("kind") == "movie")) match = true;
            for (const auto &link : card.value("links").toArray())
                if (c["links"].toArray().contains(link)) match = true;
            for (const auto &p : c["parts"].toArray())
                if (ids.contains(p.toObject()["id"].toString())) match = true;
            if (!match) continue;
            candidates << Object{{"id", c["id"]},
                                 {"title", c["title"].toString().left(200)},
                                 {"kind", c["kind"]},
                                 {"archived", c["archived"].toBool()},
                                 {"status", c["status"]}};
            if (candidates.size() >= 10) break;
        }
        if (!candidates.isEmpty())
            return {{"outcome", "review"},
                    {"candidates", candidates},
                    {"next", "Check these cards. Set allowDuplicate only for a distinct entry."}};
    }
    const bool check=!reliquary::mcp::compatibility() && !args["allowDuplicate"].toBool();
    auto result=receipt(store, {}, card, args["apply"].toBool(), true, check ? &rows : nullptr);
    if (!reliquary::mcp::compatibility()) result["request_id"]=card["id"];
    return result;
}
}

Object Service::mutate(const QList<Record> &rows, const QString &tool, const Object &args)
{
    if (tool == "create_card") return create(store, rows, args);
    const bool batch = tool == "change_cards";
    const auto changes = batch ? args["changes"].toArray() : Array{args};
    QHash<QString, const Record *> byId;
    for (const auto &row : rows)
        byId[row.card["id"].toString()] = &row;
    QSet<QString> seen;
    for (const auto &item : changes) {
        const auto id = item.toObject()["id"].toString();
        if (seen.contains(id)) fail("A card may appear only once per batch.");
        seen.insert(id);
    }
    Array results;
    int failed = 0;
    for (const auto &item : changes) {
        reliquary::mcp::checkCancelled();
        const auto change = item.toObject();
        const auto id = change["id"].toString();
        try {
            const auto *row = byId.value(id);
            if (!row) fail("Card not found. Query the catalogue again.");
            if (change["revision"] != QString::fromLatin1(row->revision.toHex()))
                fail("Stale revision. Query this card and reconcile changes before retrying.");
            Card updated;
            if (batch)
                updated = changeCard(row->card, change);
            else if (tool == "arrange_parts")
                updated = arrange(row->card, change);
            else if (tool == "refresh_releases")
                updated = refresh(row->card);
            else
                fail("Unknown operation.");
            QString token;
            if (!batch && !reliquary::mcp::compatibility()) {
                auto review=args;
                review.remove("apply");
                review.remove("preview_token");
                const auto bytes=QJsonDocument(Object{{"root",store.path()},{"operation",tool},
                                                      {"input",review},{"effect",updated}}).toJson(QJsonDocument::Compact);
                token=QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
                if (args["apply"].toBool() && args["preview_token"]!=token)
                    fail("Preview again. The input or provider result differs from the reviewed change.");
            }
            const bool maintenance = tool=="arrange_parts" && args["preserveRecency"].toBool();
            auto result = receipt(store, *row, updated, args["apply"].toBool(), tool != "refresh_releases" && !maintenance);
            if (!batch) {
                if (!token.isEmpty() && !args["apply"].toBool()) result["preview_token"]=token;
                result["latest"] = latest(updated);
                result["trackParts"] = updated.value("trackParts").toBool();
                result["partsReviewed"] = updated.value("partsReviewed").toBool();
                Array parts;
                for (const auto &p : updated.value("parts").toArray()) {
                    Object summary;
                    for (auto key : {"id", "role", "total", "watched", "released"})
                        summary[key] = p.toObject().value(key);
                    parts << summary;
                }
                result["parts"] = parts;
                return result;
            }
            results << result;
        } catch (const std::exception &e) {
            if (!batch) throw;
            ++failed;
            results << Object{
                {"id", id}, {"outcome", "failed"}, {"error", QString::fromUtf8(e.what()).left(512)}};
        }
    }
    return {{"results", results}, {"failed", failed}};
}
}
