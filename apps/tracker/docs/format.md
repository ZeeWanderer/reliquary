# Catalogue format 1

`tracker.json` declares version 1. `cards/<uuid>.json` is the unit of editing, atomic replacement and Git history. Every file carries its own version and ID. A new card gets a random UUID. Renaming a title inside Tracker leaves its ID and filename alone.

A temporary lock serializes app writes, and the app checks the last loaded file hash before replacement.

## Card fields

| Fields | Meaning |
| --- | --- |
| `version`, `id`, `kind`, `title`, `status` | Required identity, category and tracking state |
| `aliases`, `author`, `year`, `notes`, `links` | Editable personal metadata. Aliases and HTTP(S) links are ordered lists |
| `progress`, `unit`, `repeat` | Chapter notation or a season and episode such as `S01E02`. Season zero is valid. Movie completion uses status |
| `imdb`, `tmdb`, `parts` | Provider identifiers as strings. Each part refers to an individual AniList ID |
| `tmdbFromImdb` | IMDb ID used to resolve a TV series. Changing that source removes the automatic match and its release data. Manually linked TMDB IDs take precedence |
| `seasons`, `latest` | Group-level episode counts and release position when available |
| `trackParts` | Use the ordered part projection for main progress and release position |
| `archived`, `updated` | Visibility and UTC time of the last personal edit |

## Grouping

Each part has an `id`, a `role` of `season`, `cour` or `extra`, a `watched` count and a `total` length. Zero length means unknown. Provider responses can supply `name`, `format`, `released` and `providerTotal`. These observations are independent of the chosen order, roles and watched counts.

A card can use one season and episode position across multiple releases. Mapping it to parts is an explicit edit. Once part tracking is enabled, the card projects the furthest watched numbered part plus preceding cour lengths. An unknown offset displays the part number and local episode. Advancing skips extras and crosses known part boundaries without marking gaps watched.

[domain.cpp](../src/domain.cpp) owns the projection and advancement rules. [providers.cppm](../src/providers.cppm) and [comparison.cpp](../src/comparison.cpp) separate release metadata from account progress. [drawer.cpp](../src/drawer.cpp) exposes the filtered catalogue to QML.
