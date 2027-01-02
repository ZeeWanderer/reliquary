<p align="center">
  <a href="README.md"><img src="resources/refspec.svg" width="112" height="112" alt="Refspec"></a>
</p>
<h1 align="center">Refspec</h1>
<p align="center">Review history, stage changes and resolve conflicts across Git worktrees.</p>

![Reviewing a commit in Refspec](docs/dashboard.png)

From the [repository root](../../README.md#build-and-run), run `make install refspec`. To open a project directly, run `bin/refspec /path/to/project`.

On macOS, drag a repository folder onto Refspec in Finder or run `open -a /Applications/Refspec.app /path/to/project`. If `/Applications` was read-only at install time, use `"$HOME/Applications/Refspec.app"` instead. The full path selects the installed app even when a Debug build is present. A running window accepts the folder as a tab. macOS may ask for access to protected folders such as Documents.

The workspace, Settings and detached inspectors use the standard macOS window buttons at the top left. Drag an empty part of the header to move the window. Double-click there to zoom or restore it. macOS uses more compact rows and controls. Adjust the interface font size in **Settings → Appearance**.

**Mac shortcuts** use Command for Ctrl and Option for Alt in the instructions below. Use ⇧⌘H for HEAD, Control-Tab to switch projects and Control plus the grave accent key to open the terminal. ⌘M minimizes the window and ⌃⌘F toggles full screen.

**Open repository** (Ctrl+O) or the **+** button opens a folder picker. **Repositories** (Ctrl+R) searches saved projects, including closed tabs. Use **Scan folder** to add several at once.

**Local Changes** follows edits and new files in the visible repository. If another Git client updates the index while you select a file, Refspec checks the list again and follows the selected path. Finish any active selection or conflict edit to release a held update. Press **F5** to refresh manually.

**Dashboard** opens at HEAD. **Current branch** keeps its upstream in view. **HEAD only** excludes incoming commits. The arrows mark incoming ↓ and outgoing ↑ commits. Ctrl+click a second commit to compare, or press Ctrl+H to return to HEAD.

Follow the dotted guide from a commit to its labels. Hover the dot, guide or label to trace the path. A **+** marks a merge. On a combined label, right-click the branch name for local actions or the cloud for remote actions.

Ctrl+click **Fetch**, **Pull** or **Push** to run directly. The shortcuts are Ctrl+↓, Ctrl+Shift+↓ and Ctrl+Shift+↑ respectively. Refspec opens the form if it needs a destination or a pull could affect local edits.

**More → Git LFS** reviews tracking rules, transfers, pruning and file locks. These commands require `git-lfs`. Right-click a changed file to start with its path.

**Settings → General** can show GitHub-style author avatars generated offline.

Press **F1** to search shortcuts for the current view. The **☰** menu (F10) opens Settings (Ctrl+,) and SSH identities. You can copy a public key or its fingerprint from `~/.ssh/*.pub`.

**Diff** shows arrows beside omitted lines. Click ↕ to open a short gap or ↓ and ↑ to reveal up to 20 lines at a time from either end. Click the inward chevrons to fold it back. Both columns move together. This leaves the original hunks intact for staging.

Use Ctrl+G for a line on either side, Ctrl+Alt+↑ or ↓ for a change and F7 for a hunk. Ctrl+Shift+D opens read-only copies in the two-file diff program from Settings.

For long records, **Expand line** opens the text around the change. **Copy line** and staging always use the full record. Very large comparisons open as a read-only unified diff or separate **Before** and **After** views. Ctrl+G still takes you to a line.

**Open externally** looks for editor commands on PATH. On macOS it also checks the user and system Applications folders for bundled launchers for Visual Studio Code, Code Insiders, VSCodium, Cursor and Sublime Text. Finder launches retain the system search order and include the standard Homebrew bin directories. **Settings → Tools** shows the active Git executable and lets you choose another for the next launch.

The **Automatic** terminal preset shows the command Refspec will run. On macOS it opens Terminal at the repository folder if no supported terminal command is on PATH. Choose **Custom** to edit the program or its arguments.

<details>
<summary>Adding diff languages and themes</summary>

Refspec uses KDE Syntax Highlighting. Under `org.kde.syntax-highlighting/` in `$XDG_DATA_HOME` (normally `~/.local/share/`) on Linux or `~/Library/Application Support/` on macOS, put [language definitions](https://docs.kde.org/stable_kf6/en/kate/katepart/highlight.html) in `syntax/` as XML and [color themes](https://docs.kde.org/stable_kf6/en/kate/katepart/color-themes.html) in `themes/` as JSON files ending in `.theme`.

Refspec includes [Daedalus](resources/syntax/daedalus.xml) for `.daedalus` and [LikeC4](resources/syntax/likec4.xml) for `.c4`, `.likec4` and `.like-c4`. To [replace a bundled definition](https://api.kde.org/ksyntaxhighlighting-repository.html), keep its language name and give your copy a higher `version`. For themes, raise the `revision`. Reopen Settings to refresh the list, then reselect the file in the diff.

</details>

## Local files

Settings include project paths, layouts, commit drafts and custom actions.

- Linux uses `~/.config/refspec/refspec.conf`. See [XDG overrides and caches](../../README.md#local-files).
- macOS uses the `org.reliquary.refspec` preferences domain and `~/Library/Caches/refspec/refspec/`.
