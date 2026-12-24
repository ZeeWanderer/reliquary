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

Run Make at the repository root. With no app names, each action covers the apps available on your system. `make update` only refreshes installations from this checkout.

| Action | All supported apps | Refspec only |
| --- | --- | --- |
| Build Release and Debug | `make` | `make build refspec` |
| Build Release | `make release` | `make release refspec` |
| Test | `make test` | `make test refspec` |
| Install | `make install` | `make install refspec` |
| Update installed apps | `make update` | `make update refspec` |

Use `make run refspec` to build and open Refspec. See `make help` for the available apps and actions.

### Linux

All four apps target KDE Plasma on Wayland. Start with a bootstrapped vcpkg checkout.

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

`make update` checks the paths in installed launchers. It refreshes the KWin script if installed and leaves a disabled script disabled.

On Plasma Wayland, bare `make install` includes **Reliquary Window Placement** in `$XDG_DATA_HOME/kwin/scripts/reliquary-placement/`. It restores the windowed position after a maximized restart. Disable it in **System Settings → KWin Scripts** or remove it with `make uninstall kwin`.

With an explicit list, only the named items are selected. Use `make install tracker multitap` for just those apps or `make install tracker multitap kwin` to include the script.

### macOS

The first macOS target is **Refspec**. Native testing is pending. With Xcode Command Line Tools and Homebrew installed, run

```sh
brew install cmake ninja llvm git qtbase qtdeclarative qtshadertools qtsvg qttools
make test
make install refspec
```

The build uses Homebrew LLVM for C++23 modules and Qt 6.10 or later. Set `LLVM_ROOT` and `QT_ROOT_DIR` to use your own kits. The first build downloads KDE Syntax Highlighting if needed.

Install links `~/Applications/Refspec.app` to the deployed Release bundle in `build/macos/stage/`. Keep the checkout in place. Use `make install refspec PREFIX="$PWD/build/preview"` to try it under `build/preview/Applications/`.

## Local files

Linux uses the following directories. See [Refspec’s local files](apps/refspec/README.md#local-files) for macOS.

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
