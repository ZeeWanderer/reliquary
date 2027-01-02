<p align="center">
  <a href="README.md"><img src="resources/icons/library/256.png" width="112" height="112" alt="Library"></a>
</p>
<h1 align="center">Library</h1>
<p align="center">A wooden bookshelf and ebook reader for KDE Plasma on Wayland.</p>

Arrange books into collections and drag them into reading order. New covers travel with supported EPUBs. Other formats use shelf artwork.

![The Golden Age collection on three wooden shelves](docs/images/golden-age.png)

Library Reader opens EPUB, FB2, MOBI, CBZ and PDF from the shelf or directly from a file. Use **Open in…** on a shelf book to choose another reader.

Comics and PDFs open in a [document viewer](docs/document-reader.md). Click a thumbnail to jump or drag its outline to move through the document. **View** changes page layout. The gear opens color and thumbnail settings.

![A page turning in Dune with the reader's white theme](docs/images/page-turn.png)

## Install

Check the [build requirements](../../README.md#build-and-run), then run `make install library` from the repository root. This adds Library Reader to KDE’s **Open With** menu for the five supported formats.

```sh
bin/library-reader /path/to/book.epub
```

## Local files

Back up the entire `.library` folder you chose. It contains your books, related files and `catalog.sqlite`, including reading progress.

| File | Contents |
| --- | --- |
| `~/.config/library/library.conf` | Catalogue location, shelf and reader preferences |
| `~/.config/library/reader/<digest>.ini` | CBZ and PDF view settings, plus progress, bookmarks and notes for books outside a catalogue |

If a standalone EPUB already contains Calibre progress, the reader can update that position inside the book.

<details>
<summary>Calibre annotation folders</summary>

Library also reads annotations from these locations.

- `~/.config/calibre/viewer/annots/`
- `~/.var/app/com.calibre_ebook.calibre/config/calibre/viewer/annots/` (Flatpak)

</details>

[XDG overrides and cache locations](../../README.md#local-files)

## Local MCP server

Run `bin/library-mcp [--read-only] /path/to/.library` over stdio. Keep `library-cover.so` and `library-http.so` beside it for image processing and online lookups. Writable sessions can reuse reviewed covers for up to an hour in `~/.cache/library/library/cover-previews/`. The cache can be deleted.

- Find a book with `search_library`. Use `inspect_book` with `include_progress` to check where Reader would reopen it. Supply `file_id` to check a particular copy. For fixed pages, `page_fraction` is the current page number divided by the page count. Reflowable books use sections and headings where available. Verification needs the sibling `library-position` and `library-render` executables.
- To enable `import_book`, set `LIBRARY_INTAKE` to an absolute source directory outside the library. Pass a relative `source` and review the suggested metadata and duplicates. For new works, supply `series` and `sequence` to set the series and volume label. Repeat with the returned `generation` and `preview_token` to copy the book. Read-only sessions can only preview.

## License

Library’s original code and artwork are available under the [MIT License](LICENSE). The [wood textures](resources/wood/credits.txt), third-party dependencies, and book covers and excerpts shown in screenshots retain their respective licenses or copyrights.

The `library-render` binary links [MuPDF](https://artifex.com/licensing/). Redistribution under the AGPL requires corresponding source and license notices. Artifex also offers commercial licensing.
