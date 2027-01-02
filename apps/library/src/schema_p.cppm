module;
#include <QJsonArray>
#include <QJsonObject>

module library.catalog:schema_p;
import reliquary.retrieval;

namespace curation {
using Object = QJsonObject;
using Array = QJsonArray;
Object object(const Object &fields, const Array &required = {})
{
    return {{"type","object"},{"properties",fields},{"required",required},{"additionalProperties",false}};
}
Object string(int max = 256, int min = 1)
{
    return {{"type","string"},{"maxLength",max},{"minLength",min}};
}
Object number(int maximum = 2147483647, int minimum = 0)
{
    return {{"type","integer"},{"minimum",minimum},{"maximum",maximum}};
}
Object boolean() { return {{"type","boolean"}}; }
Object combined(Object left, const Object &right)
{
    for (auto it = right.begin(); it != right.end(); ++it)
        left.insert(it.key(),it.value());
    return left;
}

Array toolSchemas(bool readOnly, bool intake=false)
{
    Array list;
    const auto add = [&](QString name, QString description, Object fields,
                         Array required = {}, bool edits = false) {
        if (!reliquary::mcp::compatibility()) {
            if (fields.contains("offset")) {
                fields.remove("offset");
                fields["cursor"]=reliquary::mcp::cursorSchema();
                description.replace("next_offset","cursor");
            }
            if (name=="search_library")
                description="Rank words across title, author, series, collection, tags, origin and publication IDs. Use exact work, edition or file IDs as query. Order by shelf or recent to browse in that order.";
            if (name=="inspect_book") {
                fields["file_id"]=string(96);
                fields["raw_progress"]=boolean();
                description="Inspect one work_id or up to 10 work_ids. include_progress verifies where Reader reopens. Choose file_id for one specific copy. raw_progress returns saved locators. include_quality checks file digests and artwork.";
            }
        }
        if (edits && name!="import_book")
            description += " Preview edits, then repeat with preview_token and a fresh request_id. Retry unchanged.";
        const bool online = name == "search_book_sources" || name == "preview_cover";
        list.append(Object{{"name",name},{"description",description},{"inputSchema",object(fields,required)},
                           {"annotations",Object{{"readOnlyHint",!edits},{"openWorldHint",online},
                                                {"destructiveHint",edits},{"idempotentHint",true}}}});
    };
    const auto id = string(96);
    const auto watch = combined(string(), {{"enum",Array{"yes","maybe","no"}}});
    const Object page{{"query",string(512,0)},{"offset",number()},{"limit",number(100,1)}};
    const Object change{{"library_id",id},{"expected_revision",number()},
                        {"preview_token",string(64,64)},{"request_id",string(128)}};
    const Array fields{"author","collection","series","sequence","tags","needs_review","position",
                       "section_id","release_watch","preferred_file"};
    add("search_library","Search titles, authors, collections, series, tags and paths. Returns 25 summaries by default. "
        "Set fields for columns beyond work_id, revision and title. Use [] for just those three. "
        "Order recent ranks by latest import receipt, including added formats.",
        combined(page,{{"section_id",id},{"tag",string()},{"needs_review",boolean()},
                       {"order",Object{{"type","string"},{"enum",Array{"shelf","recent"}}}},
                       {"fields",Object{{"type","array"},{"maxItems",fields.size()},
                                        {"items",Object{{"type","string"},{"enum",fields}}}}}}));
    add("inspect_book","Inspect work_id or up to 10 work_ids in order. include_quality checks file digests, import order, EPUB ISBN and image sizes. "
        "Notes, progress and imported metadata are opt-in.",
        {{"work_id",id},{"work_ids",Object{{"type","array"},{"minItems",1},{"maxItems",10},{"items",id}}},
         {"include_notes",boolean()},{"include_progress",boolean()},{"include_origin",boolean()},{"include_quality",boolean()}});
    add("search_book_sources","Send only query to one public catalog. Use openlibrary for ISBN, title and author or exact OL…M ID. "
        "Pass OL…W to covers for distinct jackets from 50 editions per page or editions for all records. "
        "Follow next_offset even on empty pages. Crossref has metadata only.",
        {{"provider",Object{{"type","string"},{"enum",Array{"openlibrary","editions","covers","crossref"}}}},
         {"query",string()},{"offset",number(9990)}},{"provider","query"});
    add("preview_cover","Show current art by work_id, an embedded EPUB cover by work_id and file_id, or download an Open Library "
        "cover_id. For a local JPEG/PNG place a copy at cache/cover-candidates/<sha256> and pass candidate_sha256. "
        "Optional max_edge or jpeg_quality stages a JPEG (defaults 8192, 85). Check staging before reusing a digest across sessions. "
        "Use its sha256 in update_metadata.patch.cover.",
        {{"cover_id",number(2147483647,1)},{"work_id",id},{"file_id",id},{"candidate_sha256",string(64,64)},
         {"max_edge",number(8192,256)},{"jpeg_quality",number(100,30)}});
    add("list_release_watches","List pending releases (default), shelves or books with explicit watches. Filter by watch for shelves/books. Request a shelf_id for its notes. Today counts as upcoming.",
        combined(page,{{"scope",combined(string(),{{"enum",Array{"pending","shelves","books"}}})},
                       {"watch",watch},{"shelf_id",id}}));
    if (intake && !reliquary::mcp::compatibility()) {
        Object fields{{"source",string(2048)},{"collection",string()},{"edition_id",id},
                      {"title",string(1024)},{"author",string(1024)},{"series",string(512)},{"sequence",string(64)},
                      {"release_id",id},{"release_revision",number()},
                      {"allow_duplicate",boolean()}};
        if (!readOnly) {
            fields["preview_token"]=string(64,64);
            fields["generation"]=number();
        }
        add("import_book",readOnly ? "Preview a book relative to the configured intake folder." :
            "Preview an intake-relative file. Repeat all options with the returned preview_token and generation to copy it. Source stays untouched. Use edition_id only for a confirmed association.",
            fields,{"source"},!readOnly);
    }
    if (readOnly) {
        add("manage_collections","List ordered top-level collections including empty ones.",page);
        return list;
    }
    add("manage_collections","List ordered collections with no patch. Books is the fixed first collection for all formats. Patch a custom collection's name or position by section_id with library_id and expected_revision. Omit section_id to create using generation as expected_revision.",
        combined(page,combined(change,{{"section_id",id},{"patch",object({{"name",string()},{"position",number()}})}})),{},true);
    const Object tags{{"type","array"},{"items",string(120)},{"maxItems",64}};
    const auto bibliography = object({{"edition_id",id},{"isbn",string(32,0)},{"publisher",string(256,0)},
        {"published",string(64,0)},{"language",string(48,0)},{"openlibrary_work",string(18,0)},
        {"openlibrary_edition",string(18,0)}},{"edition_id"});
    add("update_metadata","Patch one work. Use bibliography with edition_id for verified publication details. "
        "Set cover to a staged preview_cover SHA-256. Check file_changes for EPUB replacement or shelf-only art. "
        "Use section_id for placement, position for order, sequence for labels like 10.5. Empty optional text or tags clears that field.",
        combined(change,{{"work_id",id},{"patch",object({
            {"title",string(1024)},{"author",string(1024,0)},{"series",string(512,0)},{"sequence",string(64,0)},
            {"notes",string(16384,0)},{"curation_note",string(16384,0)},{"tags",tags},{"position",number()},
            {"release_watch",watch},{"section_id",id},{"preferred_file",id},{"cover",string(64,64)},{"bibliography",bibliography}})}}),
        {"library_id","work_id","expected_revision","patch"},true);
    add("update_releases","Patch a pending release by release_id or create using generation as expected_revision. Supply title, kind, release_date (YYYY, YYYY-MM or YYYY-MM-DD), source_url and last_checked (YYYY-MM-DD) for new entries. For shelf_id patch only release_watch.",
        combined(change,{{"release_id",id},{"shelf_id",id},{"patch",object({
            {"title",string(1024)},{"author",string(512,0)},{"kind",string()},{"bookshelf",string()},
            {"shelf",string()},{"sequence",string(64,0)},{"release_date",string(10)},{"last_checked",string(10)},
            {"source_url",string(2048)},{"note",string(4096,0)},{"local_status",string(64)},
            {"language",string(64)},{"territory",string(64)},{"edition",string()},{"release_watch",watch}})}}),
        {"library_id","expected_revision","patch"},true);
    add("reconcile_holdings","Close one confirmed pending release against an existing file. Verify the preview's edition and kind. Never infer a match just from the title.",
        combined(change,{{"release_id",id},{"work_id",id},{"work_revision",number()},{"file_id",id},{"edition_id",id},{"kind",string()}}),
        {"library_id","expected_revision","release_id","work_id","work_revision","file_id","edition_id","kind"},true);
    return list;
}

}
