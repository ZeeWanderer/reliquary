# Reliquary

## Project knowledge

- Start in Apollo with the chat handoff, the `agent-workflow` tag and `reliquary:architecture`.
- This repository is public. Review `.context/records/` before committing and remove personal attribution, private paths, account details, catalog contents and session history. Cite files available in a fresh checkout. Apollo's local state stays ignored.
- Keep durable decisions, evidence and unfinished goals in Apollo. Use a short Codex goal pointing to the owning Apollo record when requested.
- Crosspoint manages gaming peripherals and their integration with the system and games. For Logitech, trace the original G HUB workflow on the target model before designing or implementing a change. Follow the controls and effects from editor to device. Record evidence and unknowns in Apollo. Preserve the practical outcome when adapting for Linux, usability and reliability. A hardware acknowledgement alone cannot establish feature parity.
- For desktop interactions, consult Apollo’s `cross-app-ux` tag. Save reusable principles under `ux:*` with that tag, including where each principle applies.
- For pressable keys, read the body of `ux:physical-controls`. Check the raised, held, latched and released states. Test the top and bottom against the same opening at normal and fractional scale.
- Keep each app’s physical design and examples in a shared Apollo record tagged `desktop-materials`. Start with `ux:materials` and read the relevant app record’s body. Keep user instructions in the app README or task guide.
- Model visible surfaces, gestures, guards, results and recovery in Daedalus alongside the code that handles them. For Tracker start with `trackerSurfaces` and check `tracker:materials` against real Qt frames.
- Commit only when explicitly requested. Otherwise leave edits in the working tree without asking for a commit.
- Maintain the shared Daedalus model in `architecture/`. Start with `applications` and follow the links to `currentDesktop`, `trackerDesktop`, `multitapDesktop`, `refspecDesktop` or `crosspoint`. Use `nativeBuild`, `linuxProcesses`, `macProcesses`, `stdioServers` and `desktopChecks` for shared boundaries.
- Keep current behavior, comparison sources and proposals separate. Library’s `managed` proposal describes intended behavior. Preserve element, view and interaction IDs when moving declarations. Verify changed views, constraints, source bindings and evidence in Daedalus.
- Keep standalone guides useful without local tools. Avoid duplicate research journals and task lists.

## Working here

- Implement a decided design across its consumers before building. Keep app-specific code, private Qt headers and QML together in each app's `src/`. Use small named module interfaces, ordinary implementation units and private `:name_p` partitions where appropriate. Keep headless targets independent of Qt Quick.
- Share mechanisms in `shared/`. Keep catalog formats, access policies, provider behavior and visuals with the app. Keep shipping artwork in each app's `resources/`. For Library use lowercase, hyphenated names by component and Qt's `@2x` raster suffix. Record renames in `library:resource-names`.
- Run Make at the repository root. Route editor builds through the same Make commands and preset directory. Direct CMake and Ninja invocations bypass the build lock. Append app names to scope an action, for example `make test multitap` or `make build tracker`. Use `make test` for the full Release suite including shared tests and `make` for both configurations. Inspect rendered frames for UI changes. Stage desktop checks with a prefix under `build/`.
- Linux targets KDE Plasma on Wayland. The first macOS target is Refspec. Make and CMake share each platform’s `apps.list` (target and display name). Keep SDK selection, desktop dependencies and packaging in the platform profile. Use `reliquary_add_desktop` for GUI executables. Verify app bundles and native file events on a Mac.
- Keep generated files in `build/`, executables in `bin/`, local kits in `.deps/` and investigations in `research/`. Builds, tests and operation must be independent of research. Use disposable data for tests. Leave live catalogs, import sources and backups alone unless asked.
