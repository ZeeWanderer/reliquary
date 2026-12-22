<p align="center">
  <a href="README.md"><img src="resources/tracker.svg" width="112" height="112" alt="Tracker"></a>
</p>
<h1 align="center">Tracker</h1>
<p align="center">A local card catalogue for the stories and shows you follow online.</p>

Track web novels, manga, anime, series and films. Keep alternate titles, links, notes and rereads together on one card.

![Tracker running on Wayland with sample cards](docs/catalogue.png)

## Install

Check the [build requirements](../../README.md#build-and-run), then run `make install tracker` from the repository root. To explore the sample catalogue, run `bin/tracker --demo`.

## Track progress

| Action | How |
| --- | --- |
| Add a card | **Ctrl+N** |
| Find a title, author, alias or link | **Ctrl+F**. Try `anilist:123` for an exact match. |
| Advance a chapter | Click **+**. Novels advance from `7.19` to `7.20` and manga from `42.5` to `43`. |
| Correct an episode | Click the progress on the card and enter `S2E4` or `2x4`. |
| Reread or rewatch | Choose **Repeat** on the card to track a second position. |

## Check releases

**New releases** shows updates from the last check. Use **Refresh** for one card or **Refresh results** for all linked cards matching the current filters.

- **AniList** uses the release IDs on each card. For anime with multiple releases, [Review parts](docs/format.md#grouping) lets you start a season, append a cour or track a special separately.
- **TV series** need a numeric TMDB series ID and an API key. Add the key under **☰ → Settings**.

<details>
<summary>Compare progress with AniList</summary>

Choose **Compare AniList** under **Anime**, **Manga** or **Novels**. Enter a public username or select a JSON export. For exports, Tracker sends only media IDs to AniList for metadata.

**Keep furthest** updates local progress. Select **Use status** to copy the AniList status too. Tracker never writes to AniList.

</details>

## Catalogue and Git

Use **☰ → Catalogue & Git** to open, create or clone a catalogue. With Git installed, Tracker initializes a repository for each new catalogue.

**Commit locally** saves changes on your machine. **Push** sends commits after confirmation. Keep the remote private if your cards contain personal notes or links. Tracker never pulls automatically or force-pushes.

## Local files

| Path | Contents |
| --- | --- |
| `~/.tracker/` | Default catalogue. Back up the whole folder. |
| `~/.config/tracker/tracker.conf` | Catalogue location and preferences |
| `~/.config/tracker/tmdb.key` | Optional API key in plain text, owner access only. Keep it private. |

Press **F5** after external edits. Run `bin/tracker --check` to validate the current catalogue or add `--root /path/to/.tracker` to check another.

[XDG overrides and caches](../../README.md#local-files) · [Catalogue format](docs/format.md) · [MCP setup](docs/mcp.md) · [Shared code license](../library/LICENSE)
