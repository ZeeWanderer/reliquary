module;
#include <QJsonObject>
#include <QJsonArray>
module tracker.mcp;
import :service_p;
import reliquary.retrieval;
import tracker.store;

namespace tracker::mcp {
namespace {
Object text(int max = 512, int min = 0)
{
    return {{"type", "string"}, {"minLength", min}, {"maxLength", max}};
}
Object values(const QStringList &names)
{
    return {{"type", "string"}, {"enum", Array::fromStringList(names)}};
}
Object integer(int min, int max)
{
    return {{"type", "integer"}, {"minimum", min}, {"maximum", max}};
}
Object list(Object item, int max, int min = 1)
{
    Object array{{"type", "array"}, {"items", item}, {"minItems", min}, {"maxItems", max}};
    if (item.value("type") == "string") array["uniqueItems"] = true;
    return array;
}
Object object(Object props, Array required = {})
{
    Object schema{{"type", "object"}, {"properties", props}, {"additionalProperties", false}};
    if (!required.isEmpty()) schema["required"] = required;
    return schema;
}
}

Array tools(bool readOnly)
{
    Array result;
    auto add = [&](QString name, QString description, Object schema, bool writes = false, bool online = false) {
        if (writes && readOnly) return;
        if (!reliquary::mcp::compatibility()) {
            auto props=schema["properties"].toObject();
            props.remove("offset");
            if (name=="read_card_section")
                description="Expand one field by card ID and revision. Pass its next cursor to continue.";
            if (name=="compare_anilist") props.remove("page");
            if (name=="compare_anilist" || name=="read_card_section" || name=="query_cards")
                props["cursor"]=reliquary::mcp::cursorSchema();
            if (name=="query_cards")
                description="Rank words across titles, aliases, authors and parts. Accepts exact provider IDs or URLs. Use ids for precise reads, including archived cards. Select fields to expand. Repeat arguments with cursor.";
            if (name=="create_card") {
                props["request_id"]=Object{{"type","string"},{"pattern","^[a-f0-9]{8}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{12}$"}};
                description+=" Reuse the preview request_id when applying or retrying.";
            }
            if (name=="arrange_parts" || name=="refresh_releases") {
                props["preview_token"]=Object{{"type","string"},{"pattern","^[a-f0-9]{64}$"}};
                description+=" Repeat with the preview_token and apply=true to save the reviewed result.";
            }
            schema["properties"]=props;
        }
        result << Object{{"name", name},
                         {"description", description},
                         {"inputSchema", schema},
                         {"annotations", Object{{"readOnlyHint", !writes},
                                                {"destructiveHint", writes && name != "create_card"},
                                                {"idempotentHint", !writes},
                                                {"openWorldHint", online}}}};
    };
    const Object flag{{"type", "boolean"}};
    const Object id{{"type", "string"},
                    {"pattern", "^[a-f0-9]{8}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{12}$"}};
    const Object revision{{"type", "string"}, {"pattern", "^[a-f0-9]{64}$"}};
    const Object apply{{"type", "boolean"},
                       {"default", false},
                       {"description", "Omit to preview. True commits to the local catalogue."}};
    const auto fields =
        QStringList{"title",     "kind",       "author",  "year", "status", "archived", "progress",
                    "position",  "label",      "repeat",  "unit", "latest", "fresh",    "review",
                    "duplicate", "trackParts", "updated", "imdb", "tmdb", "seasons", "partsReviewed"} +
        sections;
    add("describe_catalogue",
        "Count cards by type and status, see review and release totals, skipped files and access mode.",
        object({}));
    add("query_cards",
        "Search titles, authors, aliases, links or exact anilist:123, imdb:tt1234567 and tmdb:123. "
        "Use ids to expand known cards. Select fields for several cards at once. Position is projected, progress "
        "is the saved group mark. "
        "Archived cards are excluded unless requested or addressed by id. Repeat the same query with cursor to "
        "continue.",
        object({{"query", text(1000, 1)},
                {"ids", list(id, 50)},
                {"kind", values(kinds)},
                {"status", values(states)},
                {"archived", flag},
                {"fresh", flag},
                {"review", flag},
                {"fields", list(values(fields), fields.size())},
                {"order", values({"recent", "title"})},
                {"limit", integer(1, 50)},
                {"cursor", text(96, 1)}}));
    add("read_card_section",
        "Expand notes or a related list on one card. Pass the next offset and revision from query_cards or this "
        "tool.",
        object({{"id", id},
                {"revision", revision},
                {"section", values(sections)},
                {"offset", integer(0, 100000000)}},
               {"id", "revision", "section"}));
    add("compare_anilist",
        "Look up one public AniList account page online. Returns differences, local references and review "
        "warnings. "
        "Manga includes novels. Does not change either list.",
        object({{"username", text(100, 1)}, {"media", values({"anime", "manga"})}, {"page", integer(1, 1000)}},
               {"username", "media"}),
        false, true);

    const auto links = list(text(4096, 1), 40), aliases = list(text(512, 1), 40);
    const auto partId = Object{{"type", "string"}, {"pattern", "^[1-9][0-9]{0,9}$"}};
    const auto part = object({{"id", text(4096, 1)},
                              {"role", values({"season", "cour", "extra"})},
                              {"total", integer(0, 9999)},
                              {"watched", integer(0, 9999)}},
                             {"id"});
    Object scalars{{"title", text(512, 1)}, {"status", values(states)}, {"author", text()},
                   {"year", text(32)},      {"unit", text(40)},         {"progress", text(128)},
                   {"repeat", text(128)},   {"notes", text(65536)},     {"imdb", text(4096)},
                   {"tmdb", text(4096)}};
    Object create = scalars;
    create["kind"] = values(kinds);
    create["links"] = links;
    create["aliases"] = aliases;
    create["parts"] = list(part, 500);
    create["trackParts"] = flag;
    add("create_card",
        "Add one planned card or specify status. Use S01E02 for episodes. IMDb and TMDB accept IDs or links. "
        "An IMDb title suffices for TV refresh. Each part accepts an AniList link or ID. Duplicate titles, links or "
        "provider IDs "
        "return candidates unless allowDuplicate is explicit. Preview by default.",
        object({{"card", object(create, {"title", "kind"})}, {"allowDuplicate", flag}, {"apply", apply}},
               {"card"}),
        true);
    scalars["archived"] = flag;
    const auto change = object({{"id", id},
                                {"revision", revision},
                                {"set", object(scalars)},
                                {"advance", values({"main", "repeat"})},
                                {"appendNote", text(65536, 1)},
                                {"addLinks", links},
                                {"removeLinks", links},
                                {"addAliases", aliases},
                                {"removeAliases", aliases}},
                               {"id", "revision"});
    add("change_cards",
        "Preview or apply independent edits by id and revision. Use advance for one step, set for exact fields "
        "(archived false restores), appendNote for a new line. Use S02E04 or 2x4 for episodes. Omitted fields stay "
        "intact. "
        "Check each receipt. Query stale or uncertain targets again before retrying.",
        object({{"changes", list(change, 20)}, {"apply", apply}}, {"changes"}), true);
    add("arrange_parts",
        "Preview an ordered AniList mapping for one card. Give the complete order. Each retained ID keeps its "
        "watched count, length, role and metadata unless edited. List omitted IDs in removeIds. Anime roles are "
        "season, "
        "cour or extra. mapProgress distributes the saved group mark across numbered parts and enables part "
        "tracking. Saving confirms the anime layout independently of tracking mode. For layout maintenance "
        "without changing progress or tracking mode, preserveRecency keeps the personal edit time.",
        object({{"id", id},
                {"revision", revision},
                {"parts", list(part, 500, 0)},
                {"removeIds", list(partId, 500)},
                {"trackParts", flag},
                {"mapProgress", flag},
                {"preserveRecency", flag},
                {"apply", apply}},
               {"id", "revision", "parts"}),
        true);
    add("refresh_releases",
        "Check a card online via AniList or TMDB. Resolve IMDb titles to TV series when needed. Preview or save locally. "
        "Configure TMDB in Tracker Settings. Never sends notes or personal progress.",
        object({{"id", id}, {"revision", revision}, {"apply", apply}}, {"id", "revision"}), true, true);
    return result;
}
}
