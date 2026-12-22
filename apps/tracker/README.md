<p align="center">
  <a href="README.md"><img src="resources/tracker.svg" width="112" height="112" alt="Tracker"></a>
</p>
<h1 align="center">Tracker</h1>
<p align="center">A local card catalogue for the stories and shows you follow online.</p>

Track anime, series, movies, manga and novels, including web serials and fanfiction. Each card can hold multiple sites, alternate titles, notes and independent repeat progress.

![Tracker running on Wayland with sample cards](docs/catalogue.png)

## Linux desktop

Follow the [Reliquary build instructions](../../README.md#build-and-run). From the repository root, run `make install tracker` to build Tracker and register its desktop launcher. Use `make run tracker` to open the catalogue.

To try the sample catalogue without installing, run the following from the same directory.

```sh
make release tracker
bin/tracker --demo
```

Keep `bin/tracker` and `bin/trackerd` beside their matching `-ui` desktop and `-http.so` MCP provider module. Only windowed launches load the desktop. The shared build and wheel motion code came from [Library](../library/LICENSE).

## Use the catalogue

Tracker opens `~/.tracker` by default. Use **☰ → Catalogue & Git** to see the current folder, open an existing catalogue, create a new one or clone one from Git. Tracker remembers the selected folder for future launches. MCP connections configured with an explicit path keep using that path.

Launching Tracker again brings the existing cabinet forward on that desktop. Use `--root /path/to/.tracker` to switch catalogues in that window. Finish an open draft, dialog or refresh before switching. The sample cabinet (`--demo`) runs separately. Validation (`--check`) and screenshots (`--capture`) run independently.

- Drag the painted header to move the window. Double-click it to maximize or restore. Drag an edge or corner to resize. **F11** toggles full screen. The cabinet rim disappears when maximized or full screen.
- Each tab shows its total number of unarchived cards when space allows. Choosing a tab clears the status, review, release and archive filters. Search text and sort order stay in place.
- Scroll with the wheel or touchpad. Drag the brass grip on the catalogue or the folded green tab on the edge of the paper. Click along either track to jump to a position. Wheel motion follows Library and uses the desktop’s wheel line count. Touchpad gestures follow pixel movement directly.
- Click **+** on a row to advance it. Click progress on the full card to correct it. Enter **S2E4** or **2x4** for episodes. Chapter marks can contain text, including labels like **2.E**. For novels, **7.19** advances to **7.20**. For manga, **42.5** advances to **43**.
- Click the title, author, progress or notes to write on the paper. The ruled lines grow as you type. **Edit card** or a double-click on a row exposes all fields. Use **Ctrl+S** to save and **Esc** to discard a draft. Choose a new card’s type at the top of its sheet.
- Click the status stamp to change status. **Repeat** starts a separate position. Catching up clears it.
- Right-click a row or press **Shift+F10** on the list to advance, edit, copy the title, open the first site, refresh or archive. Actions depend on the card.
- Links show site names and provider marks. Click to open, or right-click to copy the address. Use **Edit links** to change the web addresses, one per line. Tracker resolves labels locally. To change a generated link, edit the provider ID or the linked release.
- **Ctrl+F** searches titles, authors, aliases, links and IDs. Use `anilist:123` or a full AniList URL for an exact provider match. **Ctrl+N** adds a card. **F5** reloads after external edits.
- **Archive** hides a card. Open **Archived cards** from the menu to restore it.
- **New releases** filters by the last known release data. **Refresh** checks one card. **Refresh results** checks linked cards matching the filters at the time you start. Browse, search and scroll while updates run. **Stop** cancels remaining work and keeps completed updates.
- Open **Anime**, **Manga** or **Novels** to use **Compare AniList**. Enter a public username or choose an AniList JSON export. Tracker sends only the media IDs from an export to AniList for metadata. Compare progress and status side by side and click a title’s number to open it on AniList. **Keep furthest** updates progress on one card. Select **Use status** to adopt the AniList status as well. Shared IDs, unconfirmed groupings and volume-only progress need manual review. Tracker never writes to AniList.

## Local files

Back up your catalogue folder (normally `~/.tracker/`) to keep the cards, notes and progress. `~/.config/tracker/tracker.conf` remembers the catalogue location and cabinet window. Demo and capture runs leave window preferences alone. See [Windows and local files](../../README.md#windows-and-local-files) for XDG overrides and cache locations.

The optional TMDB key is plain text in an owner-only file (`0600`) at `~/.config/tracker/tmdb.key`. Keep it out of the catalogue and any shared settings repository.

## Release data and Settings

AniList checks use the release IDs on each card. TV episode checks use a numeric TMDB series ID and your TMDB API key. Open **☰ → Settings** or press **Ctrl+,** to save, replace or remove a key. If a refresh needs a missing key, choose **Save and refresh** or **Skip series** for a mixed batch. No shell setup is needed.

The settings window masks input and never displays a saved key.

Network requests start on demand. Tracker paces provider requests and processes one response at a time. A Qt Concurrent worker parses metadata and saves changed cards with a revision check. The window updates affected rows in place. Searches and the new release filter can change membership, so they are checked again at the end.

A missing TMDB series or a card with more than 50 AniList IDs appears in the refresh report. Tracker continues checking the other cards. Each AniList group must fit in a single reply to avoid saving partial release data.

## Codex and MCP

Run `bin/tracker --mcp /path/to/.tracker` to serve an existing catalogue over stdio. Use `--read-only` to hide editing tools. Search several cards, compare AniList progress, preview edits or arrange grouped releases. The desktop follows saved changes and keeps drafts open if they conflict. See [MCP setup and examples](docs/mcp.md).

## Desktop activation and tests

Tracker claims a session D-Bus service per display before opening the catalogue. The window accepts `org.tracker.Window.Activate(token, directory)` at `/org/tracker/Window`. With no session bus, a runtime lock prevents duplicate windows, but activation forwarding is unavailable.

`make test tracker` uses Python 3, Qt and Git to exercise the desktop, local repositories, simulated providers, concurrent catalogue access and the MCP protocol. To test second launches, catalogue switching and restart on a private bus, run `dbus-run-session -- python3 apps/tracker/tests/instance.py bin/tracker`. The tests use disposable catalogues.

To measure synchronous work with the desktop bindings active, run the following from the checkout. Replace `local` with the configured build preset if needed. The test copies the supplied cards into a temporary catalogue before exercising tab changes, searches, progress updates and reloads. It reports median call times and model resets. Frame presentation and the search typing delay are excluded.

```sh
QT_QPA_PLATFORM=offscreen:configfile="$PWD/apps/tracker/tests/display.json" QT_QUICK_BACKEND=software \
  build/local/bin/test-window "$PWD/apps/tracker/src/Main.qml" --profile /path/to/.tracker/cards
```

## Catalogue and Git

Run `bin/tracker --check` to validate the current catalogue and see its totals by media type. To check another catalogue use `bin/tracker --root /path/to/.tracker --check`.

The desktop initializes a Git repository in each new catalogue when Git is installed. For an existing catalogue choose **Initialize Git** in **☰ → Catalogue & Git**. Tracker uses the system Git client and your configured initial branch. The repository must be rooted in the catalogue folder.

- **Commit locally** saves the current changes to `cards/<id>.json`, `tracker.json`, `.gitignore` and `.gitattributes`. Review the card counts and edit the suggested single-line title if needed. Unrelated staged changes stay staged. Resolve conflicts or finish partially staged card edits in Git first. The supplied attributes keep JSON on LF.
- **Add remote** records an existing repository as `origin`. Use an SSH address such as `git@host:owner/tracker.git`, an HTTPS URL without credentials, or an absolute local path. Keep the repository private because cards can contain personal notes and links.
- **Push** asks you to confirm the address and branch before sending committed history. Uncommitted edits stay local. **Recheck** uses local state, so ahead and behind counts reflect the last known remote state. If the remote has advanced, reconcile the branches with Git, reload with **F5** and retry. Tracker never force-pushes or pulls automatically.
- **Clone** checks out a repository into a new folder and validates the catalogue before switching. Choose a parent folder with **Browse** or enter the full destination. Existing folders are left alone.

Only **Clone** and **Push** request a Git transfer. SSH uses your session agent and askpass helper, with `ksshaskpass` as a fallback. Tracker stores no SSH passphrases. Your SSH configuration determines how long a key stays unlocked.

## Anime releases

An AniList ID identifies one release. You can use a separate card for each release or put multiple releases on one card. **Review** appears on the relevant media tab for grouped releases awaiting a decision or IDs shared by multiple cards.

Open **Review parts** to inspect the proposed order. **Season** starts a new season, **Cour** appends episodes to the preceding season, and **Extra** tracks an OVA or special separately. Reordering carries the watched count with the release. Use **Refresh** on the card to fetch names, formats and lengths. Providers never choose the grouping.

For example, with a 12-episode season, a one-episode extra and a second 12-episode cour, **S1E14** maps to 12 and 2 watched episodes. The extra retains its own count. **Map into draft** previews this conversion. Check the counts and save to use them. If a required offset is unknown, enter the length first or fill watched counts manually. Turning off part tracking returns to the saved group position.

See [the catalogue format](docs/format.md) for the storage model.
