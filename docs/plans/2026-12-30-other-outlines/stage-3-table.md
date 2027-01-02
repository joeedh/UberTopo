# Stage 3: buildings in a table with their own outlines

- **Status:** built. The permanent tests are compiled, but were not run. See [what wasn't tested](#what-wasnt-tested).
- **Plan:** [buildings with other outlines](../2026-12-30-other-outlines.md), decision [PD-055](../../procedural-decisions/from-pd-050.md#pd-055-buildings-with-other-outlines-2026-12-30).
- **Guides:** [an outline and a roof for a building of the site](../../design/procedural-sites.md#give-a-building-its-own-outline-and-roof), [the ops](../../design/procedural-buildings.md#buildings-in-a-table).

## What was built

- **The list type `outline_corner`,** with `outline_corner.add`, and the op **`profile.pick`**, in `source/ubertopo/shape/profile/profile_ops.cc`. It shares the checks and messages of `profile.make`.
- **`row.text`** in `source/ubertopo/proc/nodes/row/row.cc`.
- **The example `small_site`:** the office is L-shaped, with two storeys and a gable roof.
  - `d1` (walls and roof) takes a `profile` and a pitch. `d2` (one building) finds the outline by the row's key, and a row without one gets a rectangle.
  - A new table, `d5/190`, gives each building its pitch. 0 is a flat roof with a parapet.
- **A kept text, `outline-house-1`,** with its document: a small L-shaped house made with `row.text`, `profile.pick`, `profile.inset` and `roof.pitched`.
- **Tests:** `test_shape_profile_pick` is new, in the program `ut_tests_shape`. Cases were added to `test_proc_row_ops`, `test_small_site` (a changed corner makes one building again), `test_shape_roof_outlines` (saving and loading, open since stage 2), `test_proc_kept_texts` and `test_dcc_proc_generated_kept`.

## What differs from the plan

- **The roof is chosen by a table with pitches,** and not by a switch for the office alone. So every building can get a gable roof, and the table is the seventh that a new building needs a row in.
- **An entry without the name of an outline is always an error,** also if another outline is asked for. It could belong to any of them.
- **Only the outline that is asked for is checked.** A mistake in the store's corners doesn't stop the office.
- **An empty name** counts as unknown: it gives `otherwise`, or an error.
- **Ids follow from the names of the corners,** as in `profile.rect`, and not from the keys of the entries. So an entry can get another key without a change in the building.
- **`row.text` reads only columns of texts.** Numbers, flags, vectors and references are an error that names the type.

## What was measured

All with throwaway programs, which aren't in the repository.

| What | Result |
|---|---|
| The example before and after, on 18 sites with 564 to 581 parts each | Every part except the office has the same form, classes, materials, place and draw keys. The ground, roads, plants, lamps and masts are the same to the bit |
| 33 sites with the full check of `body.finish`: parts in each other, plants, gaps, drive, level ground, gate | No fault |
| The office | 3 floors with 115 m² each, 4 slopes, 2 gables, 1 door in the wall from `a`, 26 windows on both storeys, 3 closed spaces. The slopes are exactly flat |
| One corner of the office changed | 43 op runs instead of 636. One building is made again, and the ground isn't |
| The recipes of the guide for the shed and for the store's outline and roof | No fault. Each makes one building again |
| `outline-house-1` | Passes the full check. Its area of 530.94 m² is the same as calculated by hand |
| Shapes and bodies with roofs on an L, a turned L and a courtyard, saved and loaded | The same bits. Every 53rd byte was tried: no file that was cut off there was read, and none with a change there gave an equal shape or body |

**The ids inside the store and the guard's hut are new,** although their form isn't, since another node makes their outline. A selected face of an old document isn't affected: documents have their own copy of the graph.

## Where the expected values come from

- **`small_site.expected.txt`:** a program evaluated the graph before and after the change and printed the hashes of the outputs. Only the hash of `site` changed.
- **`outline-house-1` in `test_proc_kept_texts`:** a program read both texts, ran them, and hashed the tables as the test does.
- **Its document:** a program made it from the texts, saved it, loaded it, and wrote what it shows. The texts of the loaded document are the kept ones, saving it again gives the same bytes, and the hash of its tables is that of the texts.

## Known limits

- **A misspelled name in the list silently gives the rectangle,** as the plan says. An outline without a corner `a` silently has no door.
- **The outline doesn't follow the width and depth in the tables,** and nothing checks that it fits.

## For stage 4

- Anything in forgedcc that adds a building to the site needs a row in `d5/190` too, or `column.by_text` reports the missing name.
- Node 101 of `d1` is gone, and its input 1 is a `profile`.

## What wasn't tested

- **No permanent test was run,** as the owner asked for now. The programs `ut_tests_shape`, `ut_tests_proc`, `ut_tests_proof`, `ut_tests_dcc_proc` and `ut_tests_dcc_generated` compile.
- **gcc and MSVC:** nothing was compiled with them.
- **Pictures** come with stage 4.
- **Times** weren't measured, only how many ops run.
