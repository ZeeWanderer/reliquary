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

Run commands from the repository root.

```sh
export VCPKG_ROOT=/path/to/vcpkg
make release
bin/library
bin/tracker --demo
bin/multitap --demo
```

| Command | Result |
| --- | --- |
| `make` | Build and publish Release and Debug into `bin/` |
| `make library`, `make tracker`, `make multitap` | Build one Release app and its helpers |
| `make run-library`, `make run-tracker`, `make run-multitap` | Build and launch the selected app |
| `make debug` | Build all Debug apps |
| `make test` | Build the Release apps and tests together and run CTest |
| `make test-library`, `make test-tracker`, `make test-multitap` | Build and test one Release app with its dependencies |
| `make install PREFIX="$PWD/build/stage"` | Stage the four desktop entries under `build/stage/share/applications` |
| `make install` | Register Library, Library Reader, Tracker and Multitap in the user applications directory |

Use `JOBS=4` to limit compilation. `make install` writes only the four desktop files outside this checkout. They refer directly to the Release programs and icons here. Keep the checkout in place or repeat the install after moving it. Run `make icons` only when regenerating the Library shelf icons.

## MCP

Launch each server from the same checkout with an explicit existing catalogue. Add `--read-only` before the path to limit the tool set.

```sh
bin/library-mcp /path/to/.library
bin/tracker --mcp /path/to/.tracker
```

Each process speaks newline-delimited JSON-RPC over stdio and exits on EOF. Discovery and local queries use Qt Core. Library also uses Qt SQL to check catalog identity. Image codecs and network clients load from the matching sibling modules on demand. Keep the contents of `bin/` together. [Tracker's guide](apps/tracker/docs/mcp.md) includes a configuration example.

Run `python3 tests/stdio.py --profile bin/library-mcp bin/tracker` to measure five sessions per app against disposable catalogs on Linux. The probe reports median RSS, proportional and private memory at discovery and after a burst of reads.

## Source map

- [Shared code](shared) owns stdio, schema validation, loading optional modules, session bus activation, opening window sizes and scrolling. Each app supplies its own artwork, commands and provider policies.
- [Library](apps/library/src) owns SQLite, EPUBs, the shelf and the isolated MuPDF worker. See its [licensing and artwork notes](apps/library/README.md#license).
- [Tracker](apps/tracker/src) owns the [card format](apps/tracker/docs/format.md), cabinet, release metadata and catalogue Git operations.
- [Multitap](apps/multitap/src) owns the player grid, friend directory and isolated Steam helper.
- [Architecture](architecture) contains one LikeC4 model. Start with `applications`, `desktopIntegration` or `stdioServers` for the shared components. `currentDesktop`, `trackerDesktop` and `multitapDesktop` show each app in detail.
- [Project decisions](.context/records) are shared Apollo records. The build and apps work without Apollo.
