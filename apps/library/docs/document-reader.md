# Document reader

Library Reader uses a separate window for CBZ and PDF. The page is the reference for progress and notes. A comic can contain a single drawing across two scans. A PDF can have diagrams, equations or multiple columns. Preserve their geometry. Text extraction alone cannot establish a reliable reading order.

![Library Reader showing two facing coastal illustrations and a numbered thumbnail strip](images/document-reader.png)

## Reading features compared with Okular

This comparison covers reading existing files. Editing, signatures, forms and presentations are outside its scope.

| Reading task | Okular | Library Reader today |
| --- | --- | --- |
| [Browse visually](https://invent.kde.org/graphics/okular/-/blob/2f51c3a0ab021d3e90cf8d8ff8f359061a874cb1/part/thumbnaillist.cpp) | Thumbnail sidebar with viewport outlines, multi-column overview in the main view | Scroll the strip independently, click or drag outlines, or open the overview grid with Ctrl+Shift+O |
| [Arrange pages](https://docs.kde.org/stable_kf6/en/okular/okular/menuview.html) | Single or facing pages, optional centered first page, continuous or paged | Choose pairing, fit, zoom and direction independently. Auto pairs pages when the window is wide enough |
| [Read a long strip](https://invent.kde.org/graphics/okular/-/blob/2f51c3a0ab021d3e90cf8d8ff8f359061a874cb1/part/dlggeneral.cpp#L288) | Adjustable vertical gap, including zero | Adjust vertical spacing or choose Long strip for one continuous column at Fit width with no gaps |
| [Read a tall page](https://docs.kde.org/stable_kf6/en/okular/okular/configgeneral.html) | Page Up and Page Down move by a screen with adjustable overlap | Page Down and Space advance one screen with 10% overlap. Arrows turn a row |
| [Inspect detail](https://docs.kde.org/stable_kf6/en/okular/okular/menuview.html) | Fit page, width, automatic fit, actual size and custom zoom | Fit page or width, pan, magnifier and 100–400% zoom relative to the chosen fit |
| Correct a scan | Rotate the view, trim margins or crop the view to a selection | Rotate in quarter turns and trim white borders. No manual cropping |
| [Jump to a page](https://invent.kde.org/graphics/okular/-/blob/2f51c3a0ab021d3e90cf8d8ff8f359061a874cb1/part/minibar.cpp) | Page numbers, document labels and outline | Ctrl+G accepts physical page numbers and printed labels such as “iv”. Ctrl+T opens the outline |
| [Return from a reference](https://docs.kde.org/stable_kf6/en/okular/okular/navigating.html) | Follow links, then go back or forward through visited positions | Follow internal PDF links. Alt+Left and Alt+Right retrace jumps, including search results and bookmarks |
| [Find and copy text](https://docs.kde.org/stable_kf6/en/okular/okular/menuedit.html) | Find matches and select text when available | Ctrl+F searches a PDF text layer. F3 and Shift+F3 cycle through results. Shift-drag on one page and press Ctrl+C to copy where permitted |
| [Mark a passage](https://docs.kde.org/stable_kf6/en/okular/okular/bookmark-management.html) | Multiple named positions on a page, bookmark filtering and navigation | Filter page bookmarks and private notes by text or page number |
| Resume reading | Saved viewport | Restores the saved page and a matching local viewport for that edition |
| [Adapt the display](https://docs.kde.org/stable_kf6/en/okular/okular/configaccessibility.html) | Page color modes and contrast adjustments | Choose Original, Invert or Grayscale separately from the controls and surround |
| [Set defaults](https://docs.kde.org/stable_kf6/en/okular/okular/configgeneral.html) | Default zoom, reading direction and scrolling preferences | Separate PDF and comic defaults with per-document overrides |

From the shelf, use **Open in…** for printing, password-protected files or [specialist tools](https://docs.kde.org/stable_kf6/en/okular/okular/menutools.html) such as speech.

## View and settings

Both formats start with **Fit page**, continuous scrolling, left-to-right order and a visible thumbnail strip. PDFs start in one column. Comics keep the cover on its own and pair pages when there’s room. Facing pages touch, with 12 pixels between rows. For a comic drawn as one continuous scroll, choose **View → Layout → Long strip**.

In **View → Layout**, toggle **Continuous** to switch between scrolling and turning one row at a time. Hold **Ctrl** and scroll to zoom around the pointer. **Ctrl+0** restores Fit page. **Restore document defaults** clears view overrides and keeps your progress, bookmarks and notes.

**View → Tools** contains rotation, margin trimming, overview, magnification, page colors and PDF selection. Search shows up to 500 matches. Scanned pages need an existing text layer for search and selection.

Open **Settings** from the gear, the right-click menu or `Ctrl+,`. **Appearance** sets the thumbnail size and surround for both formats. **PDF** and **Comics** set the layout for each format. A choice you made for a particular document still takes precedence.

The toolbar adds page arrows, a pencil and zoom buttons as space permits. At any width, press **Ctrl+N** to add a note or **Ctrl+G** to go to a page.

## Thumbnail strip

- The strip follows the page as you scroll or drag the document scrollbar. Scroll the strip itself to look ahead without losing your place.
- Click a point on a thumbnail to center it where the page edges permit.
- Drag any outlined area, including a sliver of a neighboring page. Crossing a boundary moves to the next row, which can be a pair of facing pages.
- Release to save the new page or press **Escape** during the drag to return. **F7** hides the strip.

The [interaction model](../../../architecture/library/desktop.daedalus) covers opening, navigation, recovery and persistence.
