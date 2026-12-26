# Shelf and reader

The shelf and the open book have separate material choices. Changing the wood leaves the reader’s paper and ink alone.

## Wood

The [shelf](../src/Main.qml) uses apple, Japanese cedar or cherry. Each piece samples the same grain in cabinet coordinates. Keep the shelf face, rails and surround aligned while a page moves.

[WoodMaterial](../src/WoodMaterial.qml) shares the plank and detail maps across all three woods. It keeps the current panel and its shading together while a replacement decodes. A swipe holds that pair until the departing page clears. A failed or superseded scan never replaces a good panel. After a successful swap, release the old image and texture.

## Paper

Each [reader scheme](../src/ReaderThemes.qml) pairs paper and ink with a board, lining, cloth and controls. The page being turned uses the same endpoints as the spread beneath it. Preserve the stored scheme keys when rearranging samples.

The [page shader](../resources/reader/page-turn.frag) reads flat text at device-pixel centers and filters the print only where the sheet bends. The [reader](../src/ReaderWindow.qml) keeps one spread texture at rest. It attaches the destination for a turn and releases it on completion or cancellation.

The [shelf and reader checks](../tests/shelf/main.cpp) exercise the wood swap, texture lifetime and six ink pairs. Changing a reader scheme preserves the current passage, pagination and source page image.
