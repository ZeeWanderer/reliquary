# Catalogue format 1

`tracker.json` declares version 1. `cards/<uuid>.json` is the unit of editing, atomic replacement and Git history. Every file carries its own version and ID. A new card gets a random UUID. Renaming a title inside Tracker leaves its ID and filename alone.

A temporary lock serializes app writes, and the app checks the last loaded file hash before replacement.

## Watch folders

An optional `folders.json` stores version 1 and a `folders` array. Each folder has a UUID `id`, a `title`, a `stock` name (Manila, Primrose, Sage or Sky), an `orders` array and a zero-based active `order`. Each order has a distinct `name` and an ordered `ids` array of card UUIDs. The first order is Release. Every sequence lists the same two or more cards exactly once. A card belongs to at most one folder.

Tracker retains references to missing and archived members. These appear as unavailable and are skipped by **Open next**. Restoring a card restores its place. Membership edits append new cards to each additional order and preserve the relative order of the rest. Ungrouping removes only the folder. The catalogue lock and revision check also protect this file.

## Card fields

| Fields | Meaning |
| --- | --- |
| `version`, `id`, `kind`, `title`, `status` | Required identity, category and tracking state |
| `aliases`, `author`, `year`, `notes`, `links` | Editable personal metadata. Aliases and HTTP(S) links are ordered lists |
| `progress`, `unit`, `repeat` | Chapter notation or a season and episode such as `S01E02`. Season zero is valid. Movie completion uses status |
| `imdb`, `tmdb`, `parts` | Provider identifiers as strings. Each part refers to an individual AniList ID |
| `tmdbFromImdb` | IMDb ID used to resolve a TV series. Changing that source removes the automatic match and its release data. Manually linked TMDB IDs take precedence |
| `seasons`, `latest` | Group-level episode counts and release position when available |
| `partsReviewed` | The saved release order and roles have been confirmed. Shared IDs still need review |
| `trackParts` | Derive personal progress from watched counts on individual anime releases |
| `archived`, `updated` | Visibility and UTC time of the last personal edit |

## Grouping

Each part has an `id`, a `role` of `season`, `cour` or `extra`, a `watched` count and a `total` length. Zero length means unknown. Provider responses can supply `name`, `format`, `released` and `providerTotal`. These observations are independent of the chosen order, roles and watched counts.

**Latest** uses the linked releases in order. A season starts at episode 1. A cour continues the same season, so three aired episodes after an 11-episode cour give E14. An extra stays outside the numbering. Refresh checks the IDs already on the card. Add a new release in Parts when AniList gives it a separate ID.

An absent `released` means the schedule is unknown. Zero means no episodes have aired. Tracker preserves the last known value across a missing schedule and keeps imported numbering when the saved lengths indicate a split season. Check the ranges in **Review parts** and save the order to confirm it.

**Progress** can stay a single season and episode mark. To record each part separately, map the mark to watched counts. The furthest watched numbered part sets progress. Advancing skips extras and leaves gaps intact. An unknown offset displays the part number and local episode. Fill in earlier lengths before switching back to one mark.

See [release projection](../src/releases.cpp), [progress and layout](../src/domain.cpp), [provider observations](../src/providers.cpp) and [account comparison](../src/comparison.cpp).
