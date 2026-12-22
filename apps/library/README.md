<p align="center">
  <a href="README.md"><img src="resources/icons/library/256.png" width="112" height="112" alt="Library"></a>
</p>
<h1 align="center">Library</h1>
<p align="center">A wooden bookshelf and ebook reader for KDE Plasma on Wayland.</p>

Group books into collections and drag them into reading order. New covers travel with supported EPUBs. Other formats use shelf artwork.

![The Golden Age collection on three wooden shelves](docs/images/golden-age.png)

Read EPUB, FB2, and MOBI books from the shelf or open files directly. Turn pages by dragging a corner, scrolling the mouse wheel or pressing the arrow keys.

![A page turning in Dune with the reader's white theme](docs/images/page-turn.png)

## Build on Linux

Follow the [Reliquary build instructions](../../README.md#build-and-run). From the repository root, run `make install library` to build Library and register both the shelf and Library Reader. Open a book with `bin/library-reader /path/to/book.epub` or omit the path to use the file picker.

Use `make release library` to build without installing, `make run library` to open the shelf and `make test library` to run its tests. Use `make icons library` only when regenerating the shelf icons.

The [MuPDF overlay](../../ports/libmupdf) pins 1.28.7 with hyphenation and ICC color management. The native `library-render` worker runs beside the app.

## Local files

- Back up the entire `.library` folder you chose. It contains `catalog.sqlite`, the managed books and their associated files. The catalogue holds reading progress for managed books.
- `~/.config/library/library.conf` remembers the last library, shelf and reader preferences and each window's size and mode. **F11** toggles full screen. Choose **Reset window size** in the windowed reader to fit the current display again.
- For books opened outside a library, `~/.config/library/reader/<digest>.ini` stores progress, bookmarks and notes. The digest follows the file's contents, so renaming the book preserves its place. If a loose EPUB already has embedded Calibre progress, the reader can also update that position in the EPUB.
- Library can read Calibre annotations under `~/.config/calibre/viewer/annots/` or `~/.var/app/com.calibre_ebook.calibre/config/calibre/viewer/annots/`.

See [Windows and local files](../../README.md#windows-and-local-files) for XDG overrides and cache locations.

## Local MCP server

Run `bin/library-mcp [--read-only] /path/to/library` over stdio. Keep the two sibling modules `library-cover.so` and `library-http.so` beside it for image processing and online lookups. Existing `bin/library --mcp` registrations still work.

## License

Library’s original code and artwork are available under the [MIT License](LICENSE). The [wood textures](resources/wood/credits.txt), third-party dependencies, and book covers and excerpts shown in screenshots retain their respective licenses or copyrights.

The `library-render` binary links [MuPDF](https://artifex.com/licensing/). Redistribution under the AGPL requires corresponding source and license notices. Artifex also offers commercial licensing.
