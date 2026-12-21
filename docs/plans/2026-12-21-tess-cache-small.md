# A small triangle cache for a small complex

Status: **built** (2026-12-21), approved by the owner. v2, revised after its fresh-context review. See "As built".

- **Asked for by:** forgedcc. It will read complexes through `RenderGeometry`, so each complex it draws keeps a
  `TessCache`.
- **Goal:** much less memory for a small complex. Large complexes stay as they are in memory and speed.

| One box (measured, 1.3 KiB of entries) | Today | Target |
|---|---|---|
| Built, never edited | 84.2 KiB | under 4 KiB |
| After its first edit | 118.8 KiB | under 16 KiB |

- **Built:** one 64 KiB entry page and one 20 KiB page of 512 slots.
- **Edited:** the first `update` adds 34.6 KiB of keys (`TessKeys`), which tell it which faces really changed. `refresh`
  adds 36.5 KiB. Most of it is a hash map that keeps 64 large slots inline, even when empty.
- 1,000 boxes take about 84 MB today, or 119 MB if each was edited.

## As built

- **One box:** 2.8 KiB built, 12.3 KiB after one edit, 11.5 KiB after a `refresh`.
- **99,856 faces:** the same bytes built, and 23% less once every face has a key (109 MiB, from 142).
- **Speed, old to new, alternating runs:** building 99,856 faces 34.2 to 34.6 ms; moving all of them 256 to 218 ms; an update
  of 16 rows the same. Building 1,000 boxes 31 to 7.5 ms, and building and updating them 72 to 25 ms.
- **`edges` is sized exactly only the first time.** The edges' capacity is their row count, which grows by one, so sizing
  it exactly each time would copy every edge's key for each edge added.
- **The list of keys gets its space before a batch is added.** Without that, moving all 99,856 faces was 4 to 7% slower.
- **`test_tess_cache_small`** (1.4 s) holds the new tests. The polygons in it are made through the editor, because the bulk
  builder doesn't keep the order faces are given in.
- **Mutants:** the five planned and three more (a shared slot page written in place, and the compaction limit without its
  lower or its upper bound) are all caught.

## Entry pages

- **`alloc` makes pages of growing size:** the first holds 2 KiB. Each later one is as large as all the shared pages before
  it together, up to today's 64 KiB.
- **An entry that doesn't fit the next page's size** gets a page of its own size, up to 64 KiB, which becomes the tail.
- **An entry over 64 KiB** gets a page of its own, as today. It isn't the tail, and doesn't count in the sizes above.
- A cache has at most six more pages than today, and never more than today's bytes plus 128 KiB.
- **No entry moves when the cache grows.** Slots keep (page, offset), and copies share pages as before.

## Slot pages

- **The first slot page holds 16 slots,** and doubles until it holds every row. Beyond 512 rows it is exactly 512.
- **It must reach 512 before a second page is added,** or `slot_ref`'s arithmetic reads past its end. `ensure_rows` can't
  test the page count alone, as it does today.
- New slots are set to `TessSlot()`. Zeroed memory would read as an entry on page 0.
- Growing makes a new buffer, so copies keep the old one. `slot_mut` copies the page's own capacity, not 512.

## Keys

- `row_keys` becomes a map from row to an index in a list of keys, so an empty map is small. A freed place is used again.
- `edges` is sized exactly to the edges' capacity, not grown by doubling.
- What the keys say, and when they are dropped, stays.

## Compaction

- Today it waits for 256 KiB of holes, which would let an edited box grow to that size.
- The new limit is `dead > live && dead >= clamp(4 × live, 16 KiB, 256 KiB)`. From 64 KiB of entries up that is today's
  rule.
- **Accepted change:** compacting tells readers "all changed", and the editor's BVH is then built anew. Small complexes will
  see this more often, but only after moving 16 KiB or 4 times their entries. A drag that keeps each entry's size leaves no holes.

## What must not change

- Entries, statuses, and everything `RenderGeometry` gives. `changed_since` stays exact between compactions.
- Results for any number of threads, byte for byte.
- Nothing stores a cache, so the new layout affects no file.

## Tests

- **Bytes,** by litestl's allocation count: a box's cache built, after one vertex move, and after `refresh`, against the
  targets; 100,000 faces against today plus 128 KiB.
- **Slot page growth:** one face at a time from 1 to 600; and jumps of 6 → 17, 10 → 513 and 10 → 600 rows in one update.
  Each with and without a copy held, which must not change.
- **Entry pages:** an entry that just fits and one that just doesn't; one over 64 KiB first, between and last.
- **Compaction:** a box under a long growing and shrinking edit stays under the limit; a drag of constant size never
  compacts; readers get "all", then exact lists again.
- **`test_grow` in `test_tess_cache.cc` must change:** it requires one page, and its terrain sheet (3,584 bytes) now takes
  two. It will check that the entry moves to the tail page and that the hole has the entry's old size.
- **Unchanged:** the other cache tests, `test_edit_bvh`, `test_dcc_tess_refresh`, `test_dcc_render`, `test_dcc_random`, and
  TSan for the parallel build.
- **Speed:** building and updating 100,000 faces within 3% of today; 1,000 boxes no slower.
- **Mutants:** a copy's page grown in place; the first slot page not grown to 512; new slots zeroed; the page size not
  limited; a freed key place not used again.

## Docs

`topo/tess_cache.h`: the storage comment, `kPageBytes`, `kCompactMin`, and the slot page's size (it says 16 KiB; it is 20).

## Review of v1 (fresh context, 2026-12-21)

Taken:

- v1's compaction limit followed the largest page, which grows with the holes, so it never compacted a small cache early.
  Replaced by a limit from the live bytes.
- "Under 4 KiB" held only until the first edit. Measured: 34.6 KiB of keys. The keys are now part of the plan.
- `test_grow` would have failed and wasn't named.
- The growth tests missed a jump past 512 rows in one update, where today's loop would leave the first page short.
- "At most half unused" was false (up to two thirds). The bound is now on total bytes.
- The rules for large entries were ambiguous, and the earlier "all changed" wasn't named as a change.
