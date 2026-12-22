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

Follow the [Reliquary build instructions](../../README.md#build-and-run) from the repository root. Use `make library` to build Library alone, `make test-library` to run its tests or `make run-library` to launch it. The [MuPDF overlay](../../ports/libmupdf) pins 1.28.7 with hyphenation and ICC color management. The native `library-render` worker runs beside the app.

`make install` registers Library, Library Reader, Tracker and Multitap. Library Reader opens a file with `bin/library-reader /path/to/book.epub` or shows the file picker when started without a path.

## Local MCP server

Run `bin/library-mcp [--read-only] /path/to/library` over stdio. Keep the two sibling modules `library-cover.so` and `library-http.so` beside it for image processing and online lookups. Existing `bin/library --mcp` registrations still work.

## License

Library’s original code and artwork are available under the [MIT License](LICENSE). The [wood textures](resources/wood/credits.txt), third-party dependencies, and book covers and excerpts shown in screenshots retain their respective licenses or copyrights.

The `library-render` binary links [MuPDF](https://artifex.com/licensing/). Redistribution under the AGPL requires corresponding source and license notices. Artifex also offers commercial licensing.
