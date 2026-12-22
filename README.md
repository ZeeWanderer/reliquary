<p align="center">
  <a href="apps/library/README.md"><img src="apps/library/resources/icons/library/256.png" width="112" height="112" alt="Library"></a>
  &emsp;
  <a href="apps/tracker/README.md"><img src="apps/tracker/resources/tracker.svg" width="112" height="112" alt="Tracker"></a>
  &emsp;
  <a href="apps/multitap/README.md"><img src="apps/multitap/resources/multitap.svg" width="112" height="112" alt="Multitap"></a>
</p>
<h1 align="center">Reliquary</h1>
<p align="center">A collection of native, skeuomorphic desktop applications for KDE Plasma on Wayland.</p>

[Library](apps/library/README.md) organizes your ebooks on wooden shelves and opens them in a built-in reader. [Tracker](apps/tracker/README.md) keeps your place in web novels, manga and shows and checks for new releases.

[Multitap](apps/multitap/README.md) puts Steam Remote Play Together invites and each guest’s controls on a desktop controller. Live hosting is experimental.

The apps share a Linux build and Qt components. Each keeps its own settings, data and desktop identity. Library and Tracker also provide independent MCP servers.

## Build and run

Use KDE on Wayland, GNU Make, CMake 3.28+, Ninja 1.11+, Clang with C++23 and matching `clang-scan-deps`, OpenGL and Vulkan development files, Python 3 and Git. Set `VCPKG_ROOT` to a bootstrapped vcpkg checkout. The first x86-64 build uses curl to provision the [pinned Qt desktop kit](linux/qt.lock) in `.deps/qt/`. Set `QT_ROOT_DIR` to use an existing matching kit with Shader Tools and private GUI headers.

From the repository root, build the Release apps and register their desktop launchers with one command.

```sh
export VCPKG_ROOT=/path/to/vcpkg
make install
```

| Command | Result |
| --- | --- |
| `make` or `make build` | Build Release and Debug and publish them to `bin/` |
| `make release` or `make debug` | Build and publish one configuration |
| `make test` | Build Release and run all app and shared tests |
| `make install` | Bring Release up to date and register all desktop launchers |
| `make help` | List actions and app names |

Append one or more app names to scope a build, test or install. For example, `make install tracker` registers Tracker alone, and `make test tracker multitap` runs just those apps’ suites. Use `make run tracker` to build and launch one app.

Installation writes only `.desktop` files to `$XDG_DATA_HOME/applications/` (normally `~/.local/share/applications/`). They point to the Release programs and icons in this checkout. Keep it in place or repeat the install after moving it. To stage launchers under `build/stage/share/applications`, use `make install PREFIX="$PWD/build/stage"`. Set `JOBS=4` to limit build parallelism.

## Windows and local files

The shelf, reader, cabinet and controller each remember their windowed size separately from the display mode. Reopening a fullscreen window restores fullscreen. Leaving it returns to the previous windowed size or to maximized if you maximized first. Closing a minimized window restores the view you minimized.

On Wayland, the compositor controls placement. When it supports session restoration, each app asks it to remember the window's position. KWin may center a window when you leave full screen after restarting the app.

| App | Settings and private state | Rebuildable Qt caches |
| --- | --- | --- |
| [Library and Reader](apps/library/README.md#local-files) | `~/.config/library/` | `~/.cache/library/library/` |
| [Tracker](apps/tracker/README.md#local-files) | `~/.config/tracker/` | `~/.cache/tracker/tracker/` |
| [Multitap](apps/multitap/README.md#local-files) | `~/.config/Reliquary/` | `~/.cache/Reliquary/multitap/` |

`XDG_CONFIG_HOME` and `XDG_CACHE_HOME` override the two base directories, `~/.config` and `~/.cache`. Temporary window locks live under `$XDG_RUNTIME_DIR`. The apps keep no screenshots for startup. Back up your catalogues separately and keep settings private.

## MCP

Launch each server from the same checkout with an explicit existing catalogue. Add `--read-only` before the path to limit the tool set.

```sh
bin/library-mcp /path/to/.library
bin/tracker --mcp /path/to/.tracker
```

Each process speaks newline-delimited JSON-RPC over stdio and exits on EOF. Discovery and local queries use Qt Core. Library also uses Qt SQL to check catalog identity. Image codecs and network clients load from the matching sibling modules on demand. Keep the contents of `bin/` together. [Tracker's guide](apps/tracker/docs/mcp.md) includes a configuration example.

Run `python3 tests/stdio.py --profile bin/library-mcp bin/tracker` to measure five sessions per app against disposable catalogs on Linux. The probe reports median RSS, proportional and private memory at discovery and after a burst of reads.

## Source map

- [Shared code](shared) owns stdio, schema validation, loading optional modules, session bus activation, window restoration and scrolling. Each app supplies its own artwork, commands and provider policies.
- [Library](apps/library/src) owns SQLite, EPUBs, the shelf and the isolated MuPDF worker. See its [licensing and artwork notes](apps/library/README.md#license).
- [Tracker](apps/tracker/src) owns the [card format](apps/tracker/docs/format.md), cabinet, release metadata and catalogue Git operations.
- [Multitap](apps/multitap/src) owns the player grid, friend directory and isolated Steam helper.
- [Architecture](architecture) contains one LikeC4 model. Start with `applications`, `desktopIntegration` or `stdioServers` for the shared components. `currentDesktop`, `trackerDesktop` and `multitapDesktop` show each app in detail.
- [Project decisions](.context/records) are shared Apollo records. The build and apps work without Apollo.
