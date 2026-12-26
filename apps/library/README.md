<p align="center">
  <a href="README.md"><img src="resources/icons/library/256.png" width="112" height="112" alt="Library"></a>
</p>
<h1 align="center">Library</h1>
<p align="center">A wooden bookshelf and ebook reader for KDE Plasma on Wayland.</p>

Arrange books into collections and drag them into reading order. New covers travel with supported EPUBs. Other formats use shelf artwork.

![The Golden Age collection on three wooden shelves](docs/images/golden-age.png)

Read EPUB, FB2 and MOBI books from the shelf or open a file directly in Library Reader.

![A page turning in Dune with the reader's white theme](docs/images/page-turn.png)

## Install

Check the [build requirements](../../README.md#build-and-run), then run `make install library` from the repository root. This registers both Library and Library Reader.

```sh
bin/library-reader /path/to/book.epub
```

## Local files

Back up the entire `.library` folder you chose. It contains your books, related files and `catalog.sqlite`, including reading progress.

| File | Contents |
| --- | --- |
| `~/.config/library/library.conf` | Catalogue location, shelf and reader preferences |
| `~/.config/library/reader/<digest>.ini` | Progress, bookmarks and notes for books outside a catalogue |

If a standalone EPUB already contains Calibre progress, the reader can update that position inside the book.

<details>
<summary>Calibre annotation folders</summary>

Library also reads annotations from these locations.

- `~/.config/calibre/viewer/annots/`
- `~/.var/app/com.calibre_ebook.calibre/config/calibre/viewer/annots/` (Flatpak)

</details>

[XDG overrides and cache locations](../../README.md#local-files) · [Shelf wood and reader paper](docs/materials.md)

## Local MCP server

Run `bin/library-mcp [--read-only] /path/to/.library` over stdio. Keep `library-cover.so` and `library-http.so` beside it for image processing and online lookups.

## License

Library’s original code and artwork are available under the [MIT License](LICENSE). The [wood textures](resources/wood/credits.txt), third-party dependencies, and book covers and excerpts shown in screenshots retain their respective licenses or copyrights.

The `library-render` binary links [MuPDF](https://artifex.com/licensing/). Redistribution under the AGPL requires corresponding source and license notices. Artifex also offers commercial licensing.
