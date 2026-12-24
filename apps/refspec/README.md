<p align="center">
  <a href="README.md"><img src="resources/refspec.svg" width="112" height="112" alt="Refspec"></a>
</p>
<h1 align="center">Refspec</h1>
<p align="center">Review history, stage changes and resolve conflicts across Git worktrees.</p>

![Reviewing a commit in Refspec](docs/dashboard.png)

From the [repository root](../../README.md#build-and-run), run `make install refspec`. To open a project directly, run `bin/refspec /path/to/project`.

**Repositories** (Ctrl+R) searches saved projects, including closed tabs. Use **Scan folder** to add several at once.

**Dashboard** opens at HEAD. **Current branch** keeps its upstream in view. **HEAD only** excludes incoming commits. Blue ↓ marks incoming commits and violet ↑ marks outgoing commits. Ctrl+click a second commit to compare, or press Ctrl+H to return to HEAD.

Ctrl+click **Fetch**, **Pull** or **Push** to run directly. The shortcuts are Ctrl+↓, Ctrl+Shift+↓ and Ctrl+Shift+↑ respectively. Refspec opens the form if it needs a destination or a pull could affect local edits.

**More → Git LFS** reviews tracking rules, transfers, pruning and file locks. These commands require `git-lfs`. Right-click a changed file to start with its path.

**Settings → General** can show GitHub-style author avatars generated offline.

Press **F1** to search shortcuts for the current view. The **☰** menu (F10) opens Settings (Ctrl+,) and SSH identities. You can copy a public key or its fingerprint from `~/.ssh/*.pub`.

**Diff** uses Ctrl+G for a line on either side, Ctrl+Alt+↑ or ↓ for a change and F7 for a hunk. Ctrl+Shift+D opens read-only copies in the two-file diff program from Settings.

<details>
<summary>Adding diff languages and themes</summary>

Refspec uses KDE Syntax Highlighting. Under `org.kde.syntax-highlighting/` in `$XDG_DATA_HOME` (normally `~/.local/share/`) on Linux or `~/Library/Application Support/` on macOS, put [language definitions](https://docs.kde.org/stable_kf6/en/kate/katepart/highlight.html) in `syntax/` as XML and [color themes](https://docs.kde.org/stable_kf6/en/kate/katepart/color-themes.html) in `themes/` as JSON files ending in `.theme`.

To override a bundled definition or theme, increase its `version` or `revision` respectively. Reopen Settings to refresh the list, then reselect the file in the diff.

</details>

## Local files

Settings include project paths, layouts, commit drafts and custom actions.

- Linux uses `~/.config/refspec/refspec.conf`. See [XDG overrides and caches](../../README.md#local-files).
- macOS uses the `org.reliquary.refspec` preferences domain and `~/Library/Caches/refspec/refspec/`.
