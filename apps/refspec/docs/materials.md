# Source Code Librarian

Refspec takes its cues from a desk console for finding, inspecting and filing revisions. The metal case holds instruments in fixed positions. The working surfaces inside it can scroll, split and change contents.

## When the layout can change

Keep the controls in place for as long as the task stays the same. Choosing a different file, moving from tracked to untracked edits and waiting for Git all belong to the same review. The file key switches between red **Discard file edits…** and white **Ignore file…**. An unavailable key keeps its window dark. Keep the status and selected revision windows mounted across pages.

Changing pages, opening a conflict editor or dragging a splitter can rearrange the affected area. A different file format can replace the document with an image or byte viewer. Leave the surrounding navigation within reach at the same coordinates.

## Printing and light

Decide what can change while the same panel stays open.

| Surface | Treatment | Example |
| --- | --- | --- |
| Identifies a permanent function | Print or engrave the legend | History, previous file, Details |
| Reports a value or state that changes in place | Fit a smoked display | Commit count, branch, Change, Hunk, transfer progress |
| Changes the action offered by the same key | Recess a small display in its cap | Stage hunk, Stage 3 lines |
| Shows the material being inspected | Keep text on the document surface | Source, commit message, file list |

The distinction matters most in a single control. The words **Local Changes** stay printed on the key. The total changes in a separate window. An observed zero is a valid reading and emits just as much light as any other digit. An unavailable count leaves the window blank. A disabled control may dim its legend independently of the data it reports.

Keep the Dashboard counters readable with the sections closed. Worktrees includes the primary entry. Submodules counts declared paths, including those awaiting initialization. Opening a section reveals the state of each entry. A plus after 512 marks a longer list.

Size an aperture for its job. Reserve digit space across changes of position and use short legends on narrow panels. An extra digit must never push the next key sideways. Keep the full value available to assistive technology and on hover.

## The optical stack

The reference is the [Noritake GU-D module](https://www.noritake-elec.com/includes/documents/brochure/e-m-168-01_light.pdf). Its construction drawing separates the display, optical filter and front panel. In a [vacuum fluorescent display](https://www.noritake-itron.jp/eng/cs/appnote_vfd/1/), electrons excite phosphor on the addressed anodes. The glowing strokes sit behind the face. A [front filter](https://www.noritake-itron.jp/eng/sp_contents/detail/5) improves contrast and affects the apparent color.

Refspec uses the following drawing order in [Readout.qml](../src/Readout.qml).

1. Recess the dark face into a narrow rim. Keep a shadow under the upper edge.
2. Add a little colored light close to the lit shapes. [LightSpill](../../../shared/desktop/LightSpill.qml) feeds a reduced mask to the [shader](../../../shared/desktop/phosphor.frag). Keep the sharp text at display resolution. The software renderer skips the scattered light.
3. Let the cover catch a faint neutral reflection across both the dark field and the glyphs. The cover remains visible with power off.

Use one emission color per instrument. Mint is the normal reading. Amber calls attention to a warning, filter or selected reference. Red marks a destructive command. A change of state shifts the emission and its reflection together. This models selectable emitters behind a fixed tint. The passive filter itself stays the same. Avoid a bright rectangular wash, simulated scan lines and idle animation.

## Imported colors

Preview SourceGit colors in Settings for the chosen application or worktree scope. The original text and toolbar contrast checks still guard Save. Warnings about graph lanes or muted code are advisory. The code check samples one subdued foreground against changed-line backgrounds. An external syntax theme can use different ink.

## Keys and rails

Ivory keys operate on repositories and pages. Graphite keys navigate and open utilities. A lit strip marks an active selector. A held key moves its cap and legend together inside its seat. Incoming and outgoing indicators use the same direction and hue on the keys and in History.

A plain list uses a grooved metal thumb. In a diff, recess the change map into the track. A slide-rule cursor rides above it on two raised metal runners. Put the grip grooves and end marks on the runners, outside the change lanes. Keep the glass between them clear enough to read a one-line change at either end. Dragging anywhere on the cursor moves the viewport. Keep the grip length fixed as wrapped lines scroll into view. The point you grabbed stays under the pointer until release.
