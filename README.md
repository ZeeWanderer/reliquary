<p align="center">
  <a href="apps/library/README.md"><img src="apps/library/resources/icons/library/256.png" width="112" height="112" alt="Library"></a>
  &emsp;
  <a href="apps/tracker/README.md"><img src="apps/tracker/resources/tracker.svg" width="112" height="112" alt="Tracker"></a>
  &emsp;
  <a href="apps/multitap/README.md"><img src="apps/multitap/resources/multitap.svg" width="112" height="112" alt="Multitap"></a>
  &emsp;
  <a href="apps/refspec/README.md"><img src="apps/refspec/resources/refspec.svg" width="112" height="112" alt="Refspec"></a>
  &emsp;
  <a href="apps/crosspoint/README.md"><img src="apps/crosspoint/resources/crosspoint.svg" width="112" height="112" alt="Crosspoint"></a>
</p>
<h1 align="center">Reliquary</h1>
<p align="center">A collection of native, skeuomorphic desktop applications for KDE Plasma on Wayland.</p>

- [Library](apps/library/README.md) is a virtual bookshelf and reader for your personal ebook collection.
- [Tracker](apps/tracker/README.md) is a card catalogue for the web novels, manga and shows you follow.
- [Multitap](apps/multitap/README.md) is a control panel for hosting local multiplayer games online with Steam Remote Play Together.
- [Refspec](apps/refspec/README.md) is a tabbed Git client for working across repositories and linked worktrees.
- [Crosspoint](apps/crosspoint/README.md) manages gaming peripherals with shared defaults and profiles that switch between the desktop and individual games.

## Build and run

Run Make at the repository root. With no app names, each action covers the apps available on your system. `make update` only refreshes installations from this checkout.

| Action | All supported apps | Refspec only |
| --- | --- | --- |
| Build Release and Debug | `make` | `make build refspec` |
| Build Release | `make release` | `make release refspec` |
| Test | `make test` | `make test refspec` |
| Install | `make install` | `make install refspec` |
| Update installed apps | `make update` | `make update refspec` |

Use `make run refspec` to build and open Refspec. See `make help` for the available apps and actions.

### Editors

Open the repository root in VS Code or VSCodium. **Run Build Task** runs `make`. Under **Terminal → Run Task**, choose **Make: Build app**, **Make: Test app** or **Make: Run app** for one app. In Kate, the Project and Build plugins expose the same global targets and individual **Build**, **Test** and **Run** commands for Linux apps.

Run `make configure` to prepare `build/compile_commands.json` for indexing. Use Make for builds in every editor so the terminal and editor share outputs and queue writes to the same Ninja files. Direct CMake and Ninja commands bypass the lock.

<details>
<summary>Diagnose a slow launch or stalled window</summary>

Run one app with tracing enabled, then close it to flush the recording.

```sh
RELIQUARY_JOB_TRACE="$PWD/build/refspec.jsonl" bin/refspec
tools/jobs build/refspec.jsonl
```

[tools/jobs](tools/jobs) reports queue delays, worker time and gaps in the GUI timer. Add `--dot` for the task graph or `--timeline` for Perfetto. On Linux, `tools/ui-io bin/refspec` uses `strace` to time system calls on the main thread.

</details>

### Linux

All apps target KDE Plasma on Wayland with Vulkan. Start with a bootstrapped vcpkg checkout.

```sh
export VCPKG_ROOT=/path/to/vcpkg
make install
```

<details>
<summary>Build requirements and Qt setup</summary>

- GNU Make, CMake 3.28+, Ninja 1.11+, Git, curl and Python 3
- Clang with C++23 support and matching `clang-scan-deps`. Matching LLD is recommended for cached Release ThinLTO.
- Vulkan development files and the OpenGL development files required by Qt GUI
- vcpkg installs [Taskflow](https://github.com/taskflow/taskflow) headers and the other [manifest dependencies](vcpkg.json) under the build directory.
- Refspec uses KF6 Syntax Highlighting 6.20 or newer. Without the development package, its build uses Perl and downloads pinned KDE sources.
- Crosspoint’s keyboard inactivity timers use the Wayland client development files, `wayland-scanner` and `wayland-protocols` with idle-notify v2. Battery updates use UPower.
- For KDE file and folder dialogs with Places and Devices, use `xdg-desktop-portal-kde` and Qt's `xdgdesktopportal` plugin. The pinned Qt kit includes the plugin.

On x86-64, the first build downloads the [pinned Qt kit](linux/qt.lock) to `.deps/qt/`. To use a matching kit of your own, set `QT_ROOT_DIR`. It must include Shader Tools, WebSockets and private Qt GUI headers.

</details>

`make install` updates the Release binaries and registers launchers in `$XDG_DATA_HOME/applications/` (normally `~/.local/share/applications/`). They point into this checkout. Run the command again if you move it.

`make update` checks the paths in installed launchers. It refreshes the KWin script if installed and leaves a disabled script disabled.

On Plasma Wayland, bare `make install` includes **Reliquary Window Placement** in `$XDG_DATA_HOME/kwin/scripts/reliquary-placement/`. It restores the windowed position after a maximized restart. Disable it in **System Settings → KWin Scripts** or remove it with `make uninstall kwin`.

With an explicit list, only the named items are selected. Use `make install tracker multitap` for just those apps or `make install tracker multitap kwin` to include the script.

### macOS

macOS builds **Refspec**. With Xcode Command Line Tools and Homebrew installed, run

```sh
brew install cmake ninja llvm git git-lfs qtbase qtdeclarative qtshadertools qtsvg qttools
make
make test
make install refspec
```

The build uses upstream LLVM Clang 18+ with its matching `clang-scan-deps`, the active macOS SDK and Qt 6.10 or later. Set `LLVM_ROOT` and `QT_ROOT_DIR` to use your own kits. The first build fetches pinned Taskflow headers and, if needed, KDE Syntax Highlighting sources. Git LFS is optional for ordinary use and required for the LFS test.

`make` builds Release and Debug. Run them as `bin/refspec` and `bin/refspecd`.

`make install` creates a symlink at `/Applications/Refspec.app` if the folder is writable. Otherwise it uses `~/Applications/Refspec.app`. The link points to the ad-hoc signed Release bundle in `build/macos/stage/`, which includes Qt frameworks, plugins and QML imports. Keep the checkout in place.

`make update` checks both folders for links to this checkout and refreshes the bundle in place. To use a different folder, pass the same `PREFIX` (for `PREFIX/Applications`) or `APPLICATIONS` (the exact folder) to both commands.

To try the installed app without changing your Applications folder, run

```sh
make install refspec PREFIX="$PWD/build/preview"
open "$PWD/build/preview/Applications/Refspec.app"
make update refspec PREFIX="$PWD/build/preview"
codesign --verify --deep --strict build/macos/stage/Refspec.app
build/preview/Applications/Refspec.app/Contents/MacOS/Refspec --capture build/preview/refspec.png
```

Quit the app and reopen it to use the new build. The preview link and the default installation share the same staged bundle and [Refspec preferences](apps/refspec/README.md#local-files). The capture command tests direct launch through the link and uses temporary preferences.

## Local files

Linux uses the following directories. See [Refspec’s local files](apps/refspec/README.md#local-files) for macOS.

| App | Settings and private state | Rebuildable caches |
| --- | --- | --- |
| [Library and Reader](apps/library/README.md#local-files) | `~/.config/library/` | `~/.cache/library/library/` |
| [Tracker](apps/tracker/README.md#local-files) | `~/.config/tracker/`, `~/.local/state/tracker/` | `~/.cache/tracker/tracker/` |
| [Multitap](apps/multitap/README.md#local-files) | `~/.config/multitap/` | `~/.cache/multitap/multitap/` |
| [Refspec](apps/refspec/README.md#local-files) | `~/.config/refspec/` | `~/.cache/refspec/refspec/` |
| [Crosspoint](apps/crosspoint/README.md#local-files) | `~/.config/crosspoint/`, optional `~/.config/autostart/crosspoint.desktop` and `crosspoint.desktop.sh` | `~/.cache/crosspoint/crosspoint/` |

`XDG_CONFIG_HOME`, `XDG_STATE_HOME` and `XDG_CACHE_HOME` override `~/.config`, `~/.local/state` and `~/.cache`. Back up your catalogues separately.

On Plasma, windows reuse Vulkan pipelines in `$XDG_RUNTIME_DIR/reliquary-*.qpc` when that directory is memory-backed. These temporary files last for the login session.

## MCP

Library and Tracker take a catalogue path. Add `--read-only` before the path to disable editing. Crosspoint uses your saved profiles and starts read-only. Add `--allow-edits` to enable reviewed profile changes.

```sh
bin/library-mcp /path/to/.library
bin/tracker-mcp /path/to/.tracker
bin/crosspoint-mcp
```

The servers run independently of the windows. They support direct MCP 2026-07-28 requests and clients that start with `initialize`. Tools return text by default. Pass `output: "json"` for typed results. Repeat the same arguments with `cursor` for the next page or `result_cursor` to finish a long text result.

Library and Tracker reuse recent search pages in memory for up to 30 seconds on supported local filesystems. Set `RELIQUARY_MCP_CACHE=0` to bypass this cache. No search files are added to the catalogue.

For older scripts, start the server with `RELIQUARY_MCP_COMPAT=1` to use the previous JSON and pagination contract.

[Library MCP](apps/library/README.md#local-mcp-server) · [Tracker MCP setup](apps/tracker/docs/mcp.md) · [Crosspoint CLI and MCP](apps/crosspoint/README.md#cli-and-mcp) · [Architecture](architecture)
