<p align="center">
  <a href="README.md"><img src="resources/tracker.svg" width="112" height="112" alt="Tracker"></a>
</p>
<h1 align="center">Tracker</h1>
<p align="center">A local card catalogue for the stories and shows you follow online.</p>

Track web novels, manga, anime, series and films. Keep alternate titles, links, notes and rereads together on one card.

![Tracker’s card catalogue and selected card](docs/catalogue.png)

## Install

Check the [build requirements](../../README.md#build-and-run), then run `make install tracker` from the repository root. To explore the sample catalogue, run `bin/tracker --demo`.

## Track progress

| Action | How |
| --- | --- |
| Add a card | **Ctrl+N** starts with the selected media type. Paste a link, then **Ctrl+S** to save. |
| Find a title, author, alias or link | **Ctrl+F**. Try `anilist:123` for an exact match. |
| Open or copy a link | Right-click a card or one of its stamps. Solid stamps identify IMDb, TMDB and AniList. Other sites use outlines. |
| Adjust progress | Click **+** to advance or right-click it to step back. With the list focused, use **+** or **−**. |
| Correct an episode | Click progress and enter `S02E04`, `S2E4` or `2x4`. Use `S00E01` for a special. |
| Reread or rewatch | **Repeat** starts a second counter. It disappears when you catch up or choose **Stop**. |
| Restore a card | Open **☰ → Archived cards**, select the card and choose **Restore**. |

Click progress to correct it. **Enter** or leaving the field saves a valid position. **Esc** cancels it.

A pencil marks an unfinished card. Switch cards freely and use **Drafts** to return, even after restarting Tracker. **Ctrl+S** saves the current draft. **Ctrl+Shift+S** saves all valid drafts and leaves any that need attention.

**Recent** keeps the list steady while you update several cards. Choose **Recent** again to see the latest edits first. Checking releases leaves your personal edit times alone.

## Anime folders

Right-click an anime and choose **New folder…** or Ctrl-click the first card. Click more cards or Shift-click a range. Search keeps your picks. Arrange them in release order, name the folder and choose **Create folder**.

Folders sort alongside cards. **Recent** uses your last edit to any matching card inside the folder. Changing the folder’s name, color or watch order leaves that date alone.

Use **+ Order** for a second sequence such as story chronology. Each card keeps its progress in every order. **Edit folder → Ungroup** returns all its cards to the tray. Use **Parts** for seasons and cours that share one progress counter.

## Settings

**Ctrl+,** opens Settings. In **Appearance**, preview Classic, Lamplight or Carbon and choose the default folder color and card spacing. **Startup** sets the opening tab and sort order.

<details>
<summary>Import a custom finish</summary>

Choose **Appearance → Import…** and open a UTF-8 JSON file up to 64 KiB. This example changes the handwriting and grain on Carbon.

```json
{
  "version": 1,
  "app": "tracker",
  "base": "carbon",
  "name": "Ledger",
  "overrides": {
    "sheet.handwriting": "#96D1F4",
    "paper.grain": 0.3
  }
}
```

Use `classic`, `lamplight` or `carbon` as the base and a name of 1–80 characters. Inside `overrides`, set any of `cabinet.enamel`, `sheet.paper`, `sheet.ink`, `sheet.handwriting` and `sheet.action` to `#RRGGBB`. Set `paper.grain` from 0 to 1.

**Save** keeps a local copy, so you can move or delete the file. **Cancel** restores the saved finish. If an import fails, the previous preview stays visible. Choose a sample or fix the file and import it again. **Defaults** resets the entire Appearance page.

</details>

## Check releases

**New releases** shows updates from the last check. Use **Refresh** for one card or **Refresh results** for all linked cards matching the current filters.

- **AniList** checks the releases linked to the card. Add new seasons in [Parts](docs/format.md#grouping). Choose **cour** to continue a season or **extra** to keep a special outside the numbering. Preview **Latest** before saving.
- **TV series** accept an IMDb title link or ID. On the first refresh, Tracker asks for a TMDB API key if needed and remembers the matching series. You can also paste a TMDB TV link directly.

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
| `~/.local/state/tracker/drafts/` | Private working copies per catalogue, outside Git. |
| `~/.config/tracker/tracker.conf` | Catalogue location and preferences |
| `~/.config/tracker/tmdb.key` | Optional API key in plain text, owner access only. Keep it private. |

Press **F5** after external edits. Run `bin/tracker --check` to validate the current catalogue or add `--root /path/to/.tracker` to check another.

[XDG overrides and caches](../../README.md#local-files) · [Catalogue format](docs/format.md) · [MCP setup](docs/mcp.md) · [Shared code license](../library/LICENSE)
