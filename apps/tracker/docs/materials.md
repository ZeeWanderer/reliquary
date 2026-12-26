# Cabinet and paper

Tracker is a card index on an oak worktop. Start with what holds a control in place. A key needs a housing. A mark on a record travels with the record. The clip can cast a shadow on the stack, while the words printed below it stay flush with the paper.

![Tracker’s cabinet and clipboard](catalogue.png)

## What moves

| Surface | Construction | Response |
| --- | --- | --- |
| Cabinet | Enameled steel, a recessed search field and brass window keys | A key cap and its legend travel together. An unavailable key keeps its seat. An amber mark indicates the selected mode. |
| Tray | A dark slot, a separate brass grip and a label holder fixed to the lower rail | A raised divider meets the filter strip. Records move behind the lip. Selection warms the stock and widens the colored edge. |
| Record | Printed title, media stamp, ink progress and a circled action | A plus advances progress, a tick marks a film watched and a pencil identifies unfinished work. The target stays in the same place. |
| Clipboard | Clipped sheets with a red margin and ruled heading and footer | Fields and notes scroll together. The heading, errors and bottom actions stay accessible. Editing preserves the text baseline. |
| Menu or dialog | A separate slip or stack laid over the worktop | The whole sheet casts a shadow. Choices use ink, ticks and highlighting. Escape dismisses the innermost popup first. |

## Folders and settings

Folder covers sit in the tray. A shaped tab rises above the card edges. The front has a title label, pressed folds and a count of completed cards. Manila is the default. Primrose, Sage and Sky change the stock while keeping the same construction. Use checkboxes in the space normally occupied by the progress controls when filing cards.

The clipboard can be empty. A media tab remembers the last deliberate choice during the session. Search can hide a choice without picking another card. Escape leaves a member for its folder and clears a cover or card after menus and editors close.

Settings has its own enamel cabinet and brass window keys. Paper dividers select Appearance, Startup and Providers. Miniature folder covers show the color choices directly. Keep Save and Cancel on the fixed lower rule of the sheet.

## Custom finishes

**Settings → Appearance** previews the whole cabinet, including the card being edited. Classic pairs green enamel with pale paper. Lamplight warms the stock. Carbon uses light ink on dark paper. Folder colors still identify the same folders.

Choose **Import…** to try a local UTF-8 JSON file up to 64 KiB. This example keeps Carbon’s cabinet and changes the pen and paper grain.

```json
{
  "version": 1,
  "app": "tracker",
  "base": "carbon",
  "name": "Ledger",
  "overrides": {
    "sheet.handwriting": "#96D1F4",
    "paper.grain": 0.3
  }
}
```

Use `classic`, `lamplight` or `carbon` as the base and a plain name of 1–80 characters. The optional overrides are `cabinet.enamel`, `sheet.paper`, `sheet.ink`, `sheet.handwriting` and `sheet.action` in `#RRGGBB`, plus `paper.grain` from 0 to 1. Omit unwanted entries inside `overrides`.

**Save** keeps a local copy in Tracker preferences. You can then move or delete the file. **Cancel** restores the saved finish. If an import fails, the previous preview stays visible. Choose a sample or correct the file and import it again. **Defaults** resets the entire Appearance page.

For a new built-in, extend the named groups in [Materials.js](../src/Materials.js), the accepted bases in [Drawer](../src/drawer.cpp) and the [preview tests](../tests/folders.cpp). Check ink against the actual paper, including a selected row, pressed mark and keyboard focus. Only the affected group needs new values for an override.

## Cabinet keys

[Enamel keys](../src/CabinetKey.qml) and [brass window keys](../src/WindowKeys.qml) rise two logical pixels above their seats. A press lowers the face, lettering and highlights together until both edges sit flush. The lower wall disappears without a strip appearing above the key. The bezel, focus outline and hit area stay fixed. Printed cabinet legends stay flat.

## Printing an action

Use [PaperAction](../src/PaperAction.qml) on records, dividers, the clipboard, empty-result slips and dialogs.

| Mark | Use | Example |
| --- | --- | --- |
| Plain label or pen symbol | Secondary or in-line operation | Cancel, Edit links, move a release |
| Single outline | Discrete operation on this field or row | Mark watched, add a release |
| Heavy single outline | Make the compact **+1** easy to spot beside a progress value | Advance progress or repeat progress |
| Double outline | Principal action for the current sheet or group | Save card, Restore, Save all |

Keep the target larger than the drawn mark. Hover and press strengthen the impression. Keyboard focus adds a contrasting outline. Neither the caption nor the surrounding rows move on a press.

## The progress lines

Each blue position and its outlined **+1** belong together. Give Progress and Repeat the same type and the same space. Put **Stop** beside the Repeat heading, clear of the step. Reserve room for another digit so the button stays under the pointer.

Set Latest in quieter ink and use red when a release is ahead. Keep **Refresh** with Latest. On narrow sheets move that pair below both counters before splitting the counters onto separate lines. Omit the release area when the card has neither a source to check nor a known release.

## Stamps

For links, reserve solid seals for IMDb, TMDB and AniList. Ordinary destinations get outlined domain stamps. Number mapped seasons inside the AniList seal. The status stamp opens a choice, the blue handwriting is editable, and the red rules separate the fixed areas of the form. Keep each meaning distinct.

## Writing and reviewing

On a saved sheet, only the printed span of each alternate title opens the editor. Leave the paper beside it inert. While writing, the full line accepts the caret.

In Parts, keep Progress and Latest above the moving ledger. Show proposed changes with an arrow. Print the episode range and aired count directly below each release name. Reserve the Watched column for individual counts and keep its switch outside the scrolling rows.

## Where scrolling stops

The first and last clipped pixels should meet an edge the eye can follow. [ScrollPane](../src/ScrollPane.qml) uses the same motion and grip behavior for three frames.

| Frame | Fixed edge | Position indicator |
| --- | --- | --- |
| Tray | Dark metal lip at each end of the slot | Brass slider. The empty rail stays in place. |
| Clipboard | Double red rules across the full sheet | Folded green tab in the writing margin |
| Parts, comparison and reports | Fine ledger lines around just the moving rows | The same folded tab beside those rows |

Show a narrow shadow only where material continues under an edge. At the top only the bottom edge casts a shadow. Halfway through, both do. When all content fits, neither does. Keep the grip outside the text column so hiding it cannot rewrap a note. The exposed end of the paper tab must still accept a drag.

## Checking a change

Run `make test tracker` and inspect `bin/tracker --demo`. Check short and overflowing records, the first and last rows, a partially visible row, a validation error and a keyboard-focused action. Repeat at the minimum window size and a fractional display scale.

The [surface map](../../../architecture/tracker-ux.c4) connects the visible controls to their owners. The [interaction flows](../../../architecture/tracker-interactions.c4) describe the outcomes. [Clipboard checks](../tests/clipboard.cpp) exercise the marks and edit baselines. [Scroll checks](../tests/scroll.cpp) cover the moving regions, grip travel and clipping edges.
