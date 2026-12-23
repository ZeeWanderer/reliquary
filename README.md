<p align="center">
  <a href="apps/library/README.md"><img src="apps/library/resources/icons/library/256.png" width="112" height="112" alt="Library"></a>
  &emsp;
  <a href="apps/tracker/README.md"><img src="apps/tracker/resources/tracker.svg" width="112" height="112" alt="Tracker"></a>
  &emsp;
  <a href="apps/multitap/README.md"><img src="apps/multitap/resources/multitap.svg" width="112" height="112" alt="Multitap"></a>
</p>
<h1 align="center">Reliquary</h1>
<p align="center">A collection of native, skeuomorphic desktop applications for KDE Plasma on Wayland.</p>

- [Library](apps/library/README.md) arranges your ebooks on wooden shelves and opens them in a built-in reader.
- [Tracker](apps/tracker/README.md) keeps your place in web novels, manga and shows and checks for new releases.
- [Multitap](apps/multitap/README.md) lets you invite friends to Steam Remote Play Together and manage each guest’s controls.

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

On x86-64, the first build downloads the [pinned Qt kit](linux/qt.lock) to `.deps/qt/`. To use a matching kit of your own, set `QT_ROOT_DIR`. It must include Shader Tools and private Qt GUI headers.

</details>

`make install` builds or updates the Release binaries and installs only `.desktop` launchers in `$XDG_DATA_HOME/applications/` (normally `~/.local/share/applications/`). They point into this checkout. Run the command again if you move it.

| Action | All apps | One or more apps |
| --- | --- | --- |
| Build Release and Debug | `make` | `make build library` |
| Build Release | `make release` | `make release multitap` |
| Test | `make test` | `make test tracker multitap` |
| Install | `make install` | `make install tracker` |

Use `make run tracker` to build and open one app. See `make help` for all targets.

## Local files

| App | Settings and private state | Rebuildable caches |
| --- | --- | --- |
| [Library and Reader](apps/library/README.md#local-files) | `~/.config/library/` | `~/.cache/library/library/` |
| [Tracker](apps/tracker/README.md#local-files) | `~/.config/tracker/` | `~/.cache/tracker/tracker/` |
| [Multitap](apps/multitap/README.md#local-files) | `~/.config/Reliquary/` | `~/.cache/Reliquary/multitap/` |

`XDG_CONFIG_HOME` and `XDG_CACHE_HOME` override `~/.config` and `~/.cache`. Back up your catalogues separately.

## MCP

Start either server with an existing catalogue. Add `--read-only` before the path to disable editing.

```sh
bin/library-mcp /path/to/.library
bin/tracker-mcp /path/to/.tracker
```

[Library MCP](apps/library/README.md#local-mcp-server) · [Tracker MCP setup](apps/tracker/docs/mcp.md) · [Architecture](architecture)
