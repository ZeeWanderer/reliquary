<p align="center">
  <a href="apps/library/README.md"><img src="apps/library/resources/icons/library/256.png" width="112" height="112" alt="Library"></a>
  &emsp;
  <a href="apps/tracker/README.md"><img src="apps/tracker/resources/tracker.svg" width="112" height="112" alt="Tracker"></a>
  &emsp;
  <a href="apps/multitap/README.md"><img src="apps/multitap/resources/multitap.svg" width="112" height="112" alt="Multitap"></a>
  &emsp;
  <a href="apps/refspec/README.md"><img src="apps/refspec/resources/refspec.svg" width="112" height="112" alt="Refspec"></a>
</p>
<h1 align="center">Reliquary</h1>
<p align="center">A collection of native, skeuomorphic desktop applications for KDE Plasma on Wayland.</p>

- [Library](apps/library/README.md) is a virtual bookshelf and reader for your personal ebook collection.
- [Tracker](apps/tracker/README.md) is a card catalogue for the web novels, manga and shows you follow.
- [Multitap](apps/multitap/README.md) is a control panel for hosting local multiplayer games online with Steam Remote Play Together.
- [Refspec](apps/refspec/README.md) is a tabbed Git client for working across repositories and linked worktrees.

## Build and run

Run these commands from the repository root using a bootstrapped vcpkg checkout.

```sh
export VCPKG_ROOT=/path/to/vcpkg
make install
```

<details>
<summary>Build requirements and Qt setup</summary>

- GNU Make, CMake 3.28+, Ninja 1.11+, Git, curl and Python 3
- Clang with C++23 support and matching `clang-scan-deps`. Matching LLD is recommended for cached Release ThinLTO.
- OpenGL and Vulkan development files
- Refspec uses KF6 Syntax Highlighting 6.20 or newer. Without the development package, its build uses Perl and downloads pinned KDE sources.
- For KDE file and folder dialogs with Places and Devices, use `xdg-desktop-portal-kde` and Qt's `xdgdesktopportal` plugin. The pinned Qt kit includes the plugin.

On x86-64, the first build downloads the [pinned Qt kit](linux/qt.lock) to `.deps/qt/`. To use a matching kit of your own, set `QT_ROOT_DIR`. It must include Shader Tools and private Qt GUI headers.

</details>

`make install` updates the Release binaries and registers launchers in `$XDG_DATA_HOME/applications/` (normally `~/.local/share/applications/`). They point into this checkout. Run the command again if you move it.

After pulling changes, run `make update`. It rebuilds the apps whose launchers point into this checkout and refreshes the KWin script if installed. A disabled script stays disabled.

On Plasma Wayland, bare `make install` includes **Reliquary Window Placement** in `$XDG_DATA_HOME/kwin/scripts/reliquary-placement/`. It restores the windowed position after a maximized restart. Disable it in **System Settings → KWin Scripts** or remove it with `make uninstall kwin`.

With an explicit list, only the named items are selected. Use `make install tracker multitap` for just those apps or `make install tracker multitap kwin` to include the script.

| Action | Default | Selected items |
| --- | --- | --- |
| Build Release and Debug | `make` | `make build library` |
| Build Release | `make release` | `make release multitap` |
| Test | `make test` | `make test tracker multitap` |
| Install | `make install` | `make install tracker` |
| Update installed apps | `make update` | `make update tracker multitap` |

Use `make run tracker` to build and open one app. See `make help` for all targets.

## Local files

| App | Settings and private state | Rebuildable caches |
| --- | --- | --- |
| [Library and Reader](apps/library/README.md#local-files) | `~/.config/library/` | `~/.cache/library/library/` |
| [Tracker](apps/tracker/README.md#local-files) | `~/.config/tracker/` | `~/.cache/tracker/tracker/` |
| [Multitap](apps/multitap/README.md#local-files) | `~/.config/multitap/` | `~/.cache/multitap/multitap/` |
| [Refspec](apps/refspec/README.md#local-files) | `~/.config/refspec/` | `~/.cache/refspec/refspec/` |

`XDG_CONFIG_HOME` and `XDG_CACHE_HOME` override `~/.config` and `~/.cache`. Back up your catalogues separately.

## MCP

Start either server with an existing catalogue. Add `--read-only` before the path to disable editing.

```sh
bin/library-mcp /path/to/.library
bin/tracker-mcp /path/to/.tracker
```

[Library MCP](apps/library/README.md#local-mcp-server) · [Tracker MCP setup](apps/tracker/docs/mcp.md) · [Architecture](architecture)
