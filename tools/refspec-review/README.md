# Reviewing Refspec interactions

From the repository root, pass a local SourceGit clone containing the revision in [the reference model](../../architecture/refspec/reference/sourcegit.daedalus). Only the review uses that clone. The scanner reads committed files through Git and never launches the reference app.

```sh
python3 tools/refspec-review/audit.py /path/to/sourcegit
```

Open `build/refspec-review/index.html` or inspect `inventory.json` alongside it. The output stays local and can include source snippets. Python 3 and Git are sufficient. The review tab comes from the [paired declarations](../../architecture/refspec/routes/). The other tabs show independent candidates. Several controls can invoke one handler. A loop can create many actions from one source location.

## Adding Daedalus evidence

For event wiring and editable bindings, call `trace_code` in `interactions` mode on the same checkout with `path` set to `src`, `state.ref` set to the full revision, and a new output path such as `out="build/refspec-review/trace.ndjson"`. For the architecture comparison, call `analyze_architecture` in `interactions` mode with `target` set to `likec4://default/element/sourcegitRoutes`, `other` set to `likec4://default/element/refspecRoutes`, and another new `out` path.

For each export use a stable snapshot. The export receipt includes the digest and row count. If exporting is unavailable, request JSON instead and append each object in `rows` as one JSON line. Use `nextOffset` until it is null. Supply the files using `--trace` and `--comparison`. The scanner checks the supplied trace locations against the pinned source. It cannot infer a missing trace page. Comparison checks include the complete key set, declared facets and test pins.

Use **Without a route reference** on each candidate list to see lines no route cites. Expand a site to see the keys that mention those lines. The comparison checks the exact file and line range, including several actions declared on one line. A reference points to a place to investigate. A route can be implemented elsewhere, and another command on the same line may have different behavior.

## Editing the comparison

Each subject file extends the SourceGit and Refspec route groups it covers. Keep the two sides together. Use one component per entry. Keep the same ID for the same invocation across both sides. Give another gesture or target its own key. Keep single-quoted scalar metadata and place optional evidence lists last. A source location identifies where to begin reading. Check enclosing guards, the actual handler and defaults. A file match or command label alone cannot verify an effect.

Every **Verified** row needs two content pins. Cite the entry point under `apps/refspec/src/` and an executable check under `apps/refspec/tests/`. Exercise the named gesture and check a separate result such as the new Git tree, focus target or settings value. Run `make test refspec` after changing either side and review the result before refreshing the pins. The scanner validates the cited bytes. It cannot tell whether a test passed or whether a handler outside the excerpt changed.

When edits only move excerpts, run `python3 tools/refspec-review/relocate.py` after the tests pass. It updates line numbers only for an exact, unique match in the same file. A changed or ambiguous excerpt stops the entire edit for manual review. Inspect the diff and rerun the audit.

Classify newly discovered routes as **Unreviewed** until checked. Record a narrower claim when a test proves one case. Keep missing variants separate. Group the source candidate under its declaring view, even if its operation belongs elsewhere. For instance, inspect the repository toolbar for Git Flow and the navigation tree for submodule menus. Review app-only entries in the reverse direction as well.

## Workflow checks

Compare the [design](../../architecture/refspec/proposals/workspace.daedalus) with the [desktop implementation](../../architecture/refspec/desktop.daedalus). Use disposable repositories and local remotes for these checks.

| Exercise | Check |
| --- | --- |
| Open a branch far behind its upstream with a second, divergent remote. Toggle Current branch, search, locate HEAD and reopen. | Compare visible IDs with Git. Check the checkout, selected row and incoming commits separately. Watch for eager detail reads or index writes. |
| Review a merge, switch parents, choose a path and open another row’s context menu. Refresh a multiple selection. | Verify the diff endpoints, copy target and selection by object ID. Check which revision a new branch will start from. |
| Filter collapsed remote groups, open a linked worktree and switch tabs during a Settings edit. | Verify group state, tab owner and draft scope. Change the underlying setting and check stale-save recovery. |
| Inspect external tools with SSH and HTTPS remotes, then copy a stash message by key and by menu. | Check each destination, editor icon and fallback. Verify clipboard contents for each gesture. |
| Fetch with one remote offline, pull over local edits, reject a push after committing and interrupt a pre-push hook. | Verify results per remote, preservation of staged, unstaged and untracked files, the local commit and available recovery actions. |
| Shrink the window with a toolbar action focused. Open a long picker at fractional scale. | Check overflow, keyboard reachability and focus after Escape. Dismissing a layer must leave Git state unchanged. |
