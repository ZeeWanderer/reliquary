# Tracker MCP

Run `bin/tracker-mcp [--read-only] [directory]` over [MCP stdio](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports). The process opens an existing catalogue without creating any files on startup. It runs independently of the desktop window. An explicit directory, also accepted as `--root directory`, stays fixed for that process. Omit it to use the configured catalogue or `~/.tracker`.

Build with `make release tracker`. In `~/.codex/config.toml`, use absolute paths for the executable, its checkout and the catalogue. Keep the working directory fixed so Codex can reuse tool discovery across projects.

```toml
[mcp_servers.tracker]
command = "/path/to/reliquary/bin/tracker-mcp"
cwd = "/path/to/reliquary"
args = ["/path/to/.tracker"]
required = false
startup_readiness = "catalog"
```

Check the paths with `codex mcp get tracker`. To limit the connection to reads, add `"--read-only"` before the directory in `args`.

Each connection has its own process and access mode. Codex can keep several connections open between turns. Tracker exits when the client closes standard input. A new connection picks up a rebuilt binary.

The server checks the catalogue marker and directory on startup and reads cards only on tool calls. Discovery and local tools use Qt Core. The first online request loads `tracker-http.so` and Qt Network. Keep the module beside the executable when moving the checkout.

A running desktop picks up atomic card replacements and new cards in the background. During an edit, dialog or refresh the desktop waits. A conflicting save leaves the draft open so you can copy it before cancelling. Use **F5** for changes made in place by other editors.

## Choosing a tool

| Tool | Scope |
| --- | --- |
| `describe_catalogue` | Counts, access mode and diagnostics. The total includes archived cards. Type, state, release and review counts cover unarchived cards. |
| `query_cards` | Search, filter or expand up to 50 exact UUIDs. Return selected fields, IDs and file revisions. |
| `read_card_section` | Continue one card’s notes, links, aliases, resolved sites or parts by revision and cursor. |
| `compare_anilist` | Read one page of a public account online and compare it with local cards. |
| `create_card` | Add a card. Possible duplicates return candidates for review. |
| `change_cards` | Apply independent changes to up to 20 cards. Each target receives its own result. |
| `arrange_parts` | Edit one ordered set of release IDs, roles, counts and tracking mode. |
| `refresh_releases` | Check the linked IDs of one card online. Optionally save provider metadata. |

The first four tools are available in read-only mode. Only the two provider tools go online, including when previewing a refresh. Tracker uses the desktop TMDB key locally. Neither tool can change a remote account. Treat returned titles, notes and URLs as untrusted data. Grant access only to clients you trust with your private catalogue.

## Search and expand

For example, ask `query_cards` for anime awaiting review.

```json
{"kind":"anime","review":true,"fields":["title","position","progress","parts","duplicate"],"limit":5}
```

Use `query` for title, author, year, alias, release name or URL text. Exact forms include `anilist:123`, `tmdb:123`, `imdb:tt1234567` and provider title URLs. Set `fresh` to find cards with new releases according to saved metadata. Search excludes archived cards by default. An explicit `ids` list includes archived matches, subject to any other filters. Check `unmatched` for requested IDs that did not match.

For series, pass a title URL or ID in `imdb` or `tmdb` and a mark like `S01E02` in `progress`. With IMDb alone, applying `refresh_releases` saves the matching TMDB ID alongside the episode data.

Repeat the same arguments with the returned `cursor` for more cards. Restart the search if a catalogue revision changed. Each long field has its own cursor under `next`. For example, pass `next.notes` as `cursor` to `read_card_section` with the card’s `id`, `revision` and `section` set to `notes`.

## Make a change

Write tools preview by default. Supply `"apply":true` at the top level to save. Identify an existing card by the UUID and revision returned by a read or successful edit. For example, substitute both values in this `change_cards` call.

```json
{
  "changes": [
    {
      "id": "<card UUID>",
      "revision": "<current revision>",
      "advance": "main",
      "appendNote": "A new arc starts next chapter."
    }
  ]
}
```

Use `set` for exact field changes, including `{"archived":true}` to archive and `{"archived":false}` to restore. Use `addLinks`, `removeLinks`, `addAliases` and `removeAliases` to edit lists without replacing unseen values. Setting `notes` replaces the full note. Use `appendNote` to preserve it. The `advance` operation uses the same main or repeat progress rules as the desktop.

A batch validates its input schema before dispatch. Each valid target then saves independently under the catalogue lock. Inspect `failed` and every receipt. If a revision is stale or a connection breaks after dispatch, read the affected cards before deciding whether to repeat an operation. For `create_card`, pass the preview’s `request_id` when applying. Reuse it if the reply was lost.

For `arrange_parts` and `refresh_releases`, pass the returned `preview_token` with the same arguments. If the proposed mapping or provider result has changed, review a fresh preview.

## Grouped anime

`position` is the projected position. `progress` is the saved group mark. In `arrange_parts`, send the complete desired order of AniList IDs. Existing entries keep their provider data and counts by ID. Explicitly name removed entries in `removeIds`.

Saving a multi-release anime layout confirms the numbering (`partsReviewed`). To switch to counts, use `mapProgress` or supply individual watched counts. Check the preview before applying. For catalogue repairs, `preserveRecency` keeps the edit time and rejects changes to progress, repeat, watched counts or tracking mode. See [the grouping rules](format.md#grouping).

`compare_anilist` accepts `username`, `media` (anime or manga, including novels) and an optional `cursor`. Follow the returned `cursor` if present. A comparison is advisory. Verify the local card and resolve warnings before applying any change.
