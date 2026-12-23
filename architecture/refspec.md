# Refspec · source control workspace

Refspec is a proposed Git client for KDE Plasma on Wayland. The [LikeC4 proposal](refspec.c4) uses the identifier `refspec`. The window carries the REFSPEC wordmark. The launcher pairs Refspec with the description Git Client.

## One tab per working tree

A window has a permanent project strip, a page selector and a status edge. Project tabs answer **where** a command will run. Pages answer **what** the user is doing. The active tab, current branch or detached commit, and any interrupted operation stay visible during review.

- With no open project, show **Open**, **Clone**, **Create** and recent paths. Opening a file finds its containing worktree. Resolve aliases to the same tab. Distinguish linked worktrees by directory and branch. A missing directory offers Locate, Retry and Close. Never re-create it on open.
- A bare repository opens on Dashboard with history and ref operations. Explain why staging, stashing, file tools and other worktree actions are unavailable. A detached HEAD shows the short object ID and offers Create branch. For a shallow clone, mark the boundary of available history. Ask before fetching missing content.
- Opening a project selects Dashboard. Returning to a tab restores its last page and focus. Close a tab without closing the others. A close during a write offers to wait or keep the tab open. Keep drafts locally per worktree and branch across navigation and restart. If HEAD changed, ask to review a recovered draft.
- The title bar carries project tabs, All tabs, New, drag space and window controls. Shed the resize rim when maximized. Use the shared placement, activation, popup and scroll mechanisms.
- Scroll the strip and reveal the active tab. Pin, reorder, reopen closed or close a group. Reserve space for the active title and close control. All tabs shows a count and searches every tab by name, path or last known branch. Use full paths to distinguish collisions. Arrow keys preview the choice, Enter switches and Escape restores focus. Group close collects running writes once. Never retarget jobs when switching tabs.

## Controls and settings

**Source Code Librarian** is the default dark style. Keep the operator station’s ivory keys, inset revision display and amber selection in a presentation layer. Styles supply materials, metrics, icons and colors. Preserve command IDs, tab order, shortcuts, accessible names, splitter ratios and drafts across style changes. Fall back to the built-in style if a saved option disappears. Code colors have their own selector.

The second row keeps text for pages and a branch selector. Give frequent commands icon keys in groups. Show the name, target, shortcut and any disabled reason on hover and keyboard focus. Use the same command definition for shortcuts, menus, the toolbar and the searchable palette (Ctrl+Shift+P).

| Group | Wide toolbar in order | Narrow default |
| --- | --- | --- |
| Navigation | Go to HEAD, New branch | New branch |
| Network | Fetch, Pull, Push | Fetch, Pull, Push |
| Changes | Stash, Apply patch | Stash |
| Tools | Folder, Terminal, Editor | Editor |
| Actions | Custom actions, Operations, Statistics | Custom actions |
| Application | Find command, Settings, More | More |

Measure available space after translation and scaling. Keep stable hit areas and move lower-priority items into labeled **More** in group order. Pinning changes priority. Offer keyboard reordering, hide, reset and preview. At minimum width retain the active page, branch and More. Keep All tabs and Pages separate. Preserve keyboard focus by command ID through a resize. A busy command stays in place and blocks duplicate execution.

More also groups specialized tools such as Git Flow, LFS and bisect. Keep repository maintenance separate from file deletion. Explain the impact of pruning before it starts. Only compute statistics on demand. Keep a path to Operations and Settings even if all optional icons are hidden.

Settings (Ctrl+,) opens on **Application** or the named **Repository**. Show inherited values and where each value comes from. Keep machine-local preferences and overrides outside the checkout. Separately preview Git configuration changes by scope and key, recheck for external edits, then verify the effective value. Cancel reverts the preview. Reset applies to the current section and scope. Check shortcut collisions before applying.

## Tools and programmable actions

Discover supported desktop entries and executables when opening the tool picker. Cache positive and negative results until the environment changes or Rescan. Prefer an explicit repository choice, then the application choice. Show a missing choice with Browse and alternatives. Open the root, selected working file or supported line. A historical file opens as a labeled read-only snapshot with its own lifetime. A terminal starts in the selected worktree. After an external merge, verify the result before offering Stage.

Offer repository, commit, branch, tag, remote and file actions. Let definitions request text, paths, checkboxes, choices or local and remote branches. Store a program, working directory and ordered argument templates. Bind paths and revisions to the original selection. Preserve each expanded argument as one value. Require explicit configuration for shell scripts. Show the source of an action, resolve duplicate names and review imported definitions before enabling them.

For repository creation, preview account, repository, visibility, local path and remote. Keep **Create private repository** and **Create public repository** separate. Check prerequisites and an existing origin. Creating a repository and adding origin leaves pushing as a separate decision. If remote creation succeeds and local setup fails, inspect the existing repository and remotes before any retry. Generic actions report an exit and verified local effects. Only an integration with evidence of the remote result can claim success there.

Run writes through the same operation coordinator as built-in commands. Recheck the target after prompts. Keep bounded, redacted logs and distinguish cancellation, failure, unknown results and success. Reserve detached launch for external viewers. A child starting successfully only confirms launch.

## What moves

| Page | Default order from left to right | Vertical divisions within a column |
| --- | --- | --- |
| Dashboard | References 18% · History 54% · Inspector 28% | Commit details above changed paths |
| Local Changes | Changes 24% · Comparison 76% | Unstaged above Staged above the commit draft |
| Stashes | Saved entries 25% · Preview 75% | Entry list above paths in the selected stash |
| Resolve | Conflicted files 22% · Resolution 78% | Two named inputs above the editable result |

A divider moves between adjacent regions. Drag to resize, double-click to reset that pair, or focus the divider and use arrows and Home. The split comparison has its own divider. Show a grip and the appropriate cursor. Keep the rest of the page in place. Panel headers never start a move.

The **Pages** menu beside Stashes lets someone duplicate a page, name the copy and save an arrangement such as a wide graph or a focused review. Copies use the same panel order and independent proportions. Save layout preferences across projects, with selections kept in the individual tab. Pin, reorder or hide shortcuts in the page strip. Rename or remove named copies from Pages. **Restore layout** resets one page. **Restore default pages** reinstates missing standard shortcuts and resets their arrangements. Keep named copies, drafts and repository state. Offer Undo for either reset.

Store each arrangement as rows and columns of named regions with minimum sizes and preferred proportions. The page owns selection and commands. Moving a split only changes geometry. A named copy refers to the same data and draft. This also leaves room for another arrangement without changing how an action finds its target.

**Focus** temporarily expands the selected comparison. At narrow widths use unified diff, put auxiliary panes behind their named buttons and keep the selected file and its actions visible. At short heights show one expanded file group at a time and a collapsible draft. Never save these automatic adjustments over preferred proportions. Esc leaves the most recent overlay or Focus first. Back returns from a drill-down.

## Dashboard

The graph runs vertically. Filter branches, remotes and tags on the left. Search commits by text, author, path or ID in the center. Selecting a ref filters history. Switching branches requires a separate command. Selecting a commit shows its message, parents and changed paths on the right. Open a path to replace the graph and inspector with a file list and comparison. Back restores filter, cursor and scroll anchor by commit ID. Two selected commits enable Compare with explicit left and right endpoints and Swap. Choose a parent for a merge. Compare an initial commit to an empty tree.

Branch actions identify source and target. Preview checkout blockers, merge direction, rebase range and cherry-pick order before starting. Show the upstream and last observed divergence beside the branch. Fetch updates remote tracking information on request. Pull shows the integration method and destination. Push shows outgoing commits and the destination ref. A rejected push keeps the branch intact and offers Fetch and Compare. Keep destructive operations separate, with a preview of affected paths or refs.

## Local Changes

Each file group owns its scroll position. A partially staged path appears in both with a **Partial** label. The count in the page selector counts distinct paths. Selecting a row previews it. Use the row’s plus or minus, a group action, a hunk action or a line selection to change the index. Selecting lines changes the hunk button to **Stage selected lines** or **Unstage selected lines**. Clearing the selection restores the hunk action.

Keep the selected side, path and nearest hunk on refresh. When the worktree is clean, offer History and Refresh in the empty file list. Keep any draft. On an unborn branch, show Create first commit instead of an empty graph. Disable comparisons that require a missing revision.

| Selection | Left | Right | Primary action |
| --- | --- | --- | --- |
| Unstaged | Index | Working file | Stage hunk or selected lines |
| Staged | HEAD or empty tree | Index | Unstage hunk or selected lines |
| Untracked | Empty | Working file | Stage file |
| Commit or stash | Named base | Selected object | Inspect only |

Line numbers and signs survive color blindness. Use a low-contrast line tint, stronger changed-word highlights and syntax color for surrounding text. Preserve tabs and spaces. Mark newline changes and show both names for renames. Keep presentation options separate from the exact patch. Give binary files, type changes, submodules and unsupported partial edits explicit whole-file actions. Require a deliberate preview for large content. Preserve exact path bytes through display escaping and Git invocation.

After staging, keep any remaining unstaged hunk in view. Otherwise advance to the adjacent file or focus the staged summary. Unstage affects only the index. Discard lives in a separate menu with a path-specific preview. The composer shows the staged scope, subject, optional body and destination branch. An empty staged set disables ordinary Commit. Amend requires an explicit mode and shows the commit being replaced. Never include unrelated working edits.

Recheck worktree, branch, HEAD, index and selected inputs before writing. Refuse stale actions and offer Review changes. Let Git verify the patch and acquire its own locks. A failure, hook edit or external operation triggers a fresh read. Preserve the message and show the actual error. Clear the draft only after confirming a successful commit. Offer View commit. Push is independent.

## Code highlighting

Use [KDE syntax definitions and themes](https://api.kde.org/ksyntaxhighlighting-repository.html). Allow an explicit language override, user-installed XML definitions and theme files. Preview and reload them from Settings. Validate replacements before activation. Keep repository content out of automatic extension discovery.

Paint plain lines and change marks immediately. Feed [line state](https://api.kde.org/ksyntaxhighlighting-abstracthighlighter.html) through each revision independently, including skipped context. Cache lexer checkpoints by source identity, grammar version and line. Invalidate working-file checkpoints from the first edit. A theme switch only recolors spans. Bound worker time and memory, abandon obsolete selections and leave plain text where context is unavailable. Never guess state at a hunk boundary.

Map decoded ranges back to source offsets. Keep syntax, word changes, search, selection and conflict markings separate. A selection must remain legible over additions and removals. Preserve signs, tabs, combining marks, line endings and invalid bytes. Copy and stage from original content. Render repository text literally.

## Stashes and conflicts

Create a stash from Local Changes. Preview scope, message, untracked inclusion and whether staged changes stay. On Stashes select an entry, then a path. Show its base, saved branch and actual target. **Apply** retains the stash. Keep Pop and Drop distinct. Verify the selected object and current entry before a destructive operation. If the list changed, ask for a fresh selection. [Git stash behavior](https://git-scm.com/docs/git-stash).

Resolve appears only while needed. Identify the operation and actual revisions on both sides, especially during rebase. Inspect the base, choose each block or edit the result. Saving and marking resolved are separate. Recheck external edits before either action. Binary and delete conflicts use named whole-file choices. Returning to the project resumes the real Git state. Continue requires the operation to support it and all conflicts to be staged. Explain consequences before Skip or Abort. A failed stash application keeps its entry and offers no synthetic Continue or Abort. After finishing, refresh the originating page and focus the next actionable row.

## Responsiveness and verification

Ctrl+Tab cycles projects. Alt+1, Alt+2 and Alt+3 open Dashboard, Local Changes and Stashes. F6 cycles visible regions. In lists, arrows move the preview and Enter opens the selection. F7 and Shift+F7 step between changes. Give every icon a keyboard focus state, an accessible action name and a tooltip. Use text and signs alongside color. Keep destructive actions out of navigation shortcuts.

Restore tabs as labels first. Activate only the visible worktree and page. Page history by object ID. A historical comparison needs no working tree status. Retain last-known counts only with a stale indicator. Missing precision is preferable to a background scan for a badge.

Group file events and allow one status refresh per worktree. Use observed scan time and storage contention to adjust frequency. Read known paths first. Reconcile on page entry, watcher overflow and explicit refresh. Use [optional lock suppression](https://git-scm.com/docs/git-status) on background reads. Filter late results by worktree, request generation and comparison endpoints. Coordinate ref-changing jobs across linked worktrees. Never use a display cache as authorization for a write.

| Check | Expected result |
| --- | --- |
| Resize a split, focus, narrow the window, widen it and reopen | The preferred split returns. Reset affects only its intended scope. |
| Open two linked worktrees and change a branch externally | The correct draft stays with each tab. No stale comparison can write. |
| Edit files repeatedly while inspecting an old commit | No status scans for the graph or badges. Entering Local Changes reconciles once. |
| Stage one hunk in a file whose name contains quotes, then change the index elsewhere | The two group entries remain distinct. The old action requires a fresh review. |
| Apply a conflicting stash and restart | The stash survives. The resolver reopens with actual unresolved paths. |
| Fail a commit hook after it edits a file | Preserve the message. Show the error and refreshed staged contents before retry. |
| Narrow the window at high zoom with a toolbar key focused | More exposes the same command, target and reason. Widening restores its slot. |
| Switch among many linked worktrees during a write | Only the selected tab loads. Progress and results remain with the original worktree. |
| Change style while a draft and page copy are open | Cancel restores the preview. Apply preserves the draft, layout and command bindings. |
| Remove a preferred editor or select a revision of a deleted file | Offer alternatives or an explicit snapshot. Never open unrelated current contents. |
| Pass a file with spaces or a leading dash to a custom action | Inspect the exact arguments, protect option boundaries where supported and refuse ambiguous targets. |
| Cancel a publish after the remote side may have run | Inspect service state and origin before offering a retry. No automatic push. |
| Open a diff inside a long comment on only one side, then change language | Keep independent lexer state. Ignore stale ranges. The patch stays byte-identical. |
