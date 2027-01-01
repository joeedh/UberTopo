# Stage 2: pitched roofs on any outline

- **Status:** built. The permanent tests are compiled, but were not run. See [what wasn't tested](#what-wasnt-tested).
- **Plan:** [buildings with other outlines](../2026-12-30-other-outlines.md), decision [PD-055](../../procedural-decisions/from-pd-050.md#pd-055-buildings-with-other-outlines-2026-12-30).
- **Guide:** [pitched roofs](../../design/procedural-buildings.md#pitched-roofs).

## What was built

- **`roof.pitched`** takes any outline with the kinds `gable` and `hip`. Its definition is the same as before. A rectangle along the axes still goes through the old code.
- **Files,** in `source/ubertopo/shape/`:
  - `faces/roof.cc`: the op, its messages, and the ids.
  - `faces/roof_slopes.h`: `make_roof_slopes` gives the slopes and gables of an outline as points on the grid. It knows nothing of shapes or ops.
  - `skeleton/regular_outline.h`: `regular_outline` makes sides exactly parallel, square to each other or on one line if only rounding kept them from it.
- **Tests,** all in the program `ut_tests_shape`:
  - `test_shape_roof_outlines.cc` is new. It has known outlines, gables, circles, ids, windows, errors, and 150 random outlines.
  - `test_shape_roof.cc` and `test_shape_roof_random.cc` expected errors for other outlines. Now they expect them only for shed roofs.

## What differs from the plan

- **The op finds steep slopes that lie on each other.** The plan had this as a known limit for pitches of 3 and more.
  - A slope isn't quite flat after rounding, and `body.finish` divides it into triangles. It divides a steep one as seen from the side, and then a triangle could fold over onto the next slope.
  - The op now makes the same triangles and looks at them from above. If one lies the wrong way round, it tries the next way of rounding.
- **A neighbour of a gable may be 1 cm shorter than half the end.** With a grid of 3 m, an end of 6 m often has a neighbour of exactly 3 m. Rounding then decided whether it became a gable: in 11 of 561 turned outlines the gables were others when the list of corners began elsewhere. With the margin it is none.
- **Two ridge points can lie between the same sides,** for example around a courtyard. They get a number in their id, counted along the side with the smallest id.

## What was measured

All with throwaway programs, which aren't in the repository. Every roof that the op made went through the full check of `body.finish`.

**How many outlines the op refused:**

| Outlines | Pitch 0.5 | Pitch 1 | Pitch 3 |
|---|---|---|---|
| Straight sides: wings, courtyards, stars, any angle | 0 of 1,511 | 0 of 1,501 | 0 of 1,490 |
| Rectangles with one to four rounded corners | 0 of 576 | 0 of 576 | 3 of 576 |
| Circles with 3 to 80 sides | 0 of 288 | 0 of 288 | 0 of 288 |
| Circles with 96 to 256 sides | 23 of 66 | 23 of 66 | 33 of 66 |

- **None of the roofs that it made failed the full check.** That is also true at pitches of 0.02, 0.1, 0.75, 2, 6 and 12, with about 2,400 outlines each.
- About 23,000 more outlines with sides from 25 cm, 4,451 of them with a courtyard, and 12,000 turned rectangles gave no such error either. 471 of the rectangles were refused because their roof was too low or too high.

**Other results:**

| What | Result |
|---|---|
| 4,000 random rectangles along the axes, all three kinds, against the op before the change | The same bits, and the same errors |
| Volumes of hip roofs, against the skeleton without a grid | As if the whole roof were at most 1.8 mm too high or low on straight sides, and 5 mm on round ones |
| How far slopes are from flat | At most 14.6 steps (1.8 mm) on straight sides, 40 steps (5 mm) on round ones |
| Ids | Always different within a roof. The same when the list of corners begins elsewhere, in 2,237 outlines. When the outline was stretched by about 1%, 98% of the ids stayed |
| Time with the building and the full check | At most 0.05 s up to 128 corners and 0.18 s for 256. Refused circles took at most 0.13 s |
| Other compiler settings: no optimisation, AVX2, uninitialised memory filled with a pattern | 7,532 roofs each, the same bits. All with clang-cl on Windows |

- **An L-shaped house** with two storeys took windows up to 2 cm below the eaves, before the roof and after it, also when it was turned.

## Drawing and overlaps

The plan left open how slopes that aren't quite flat behave later. I checked an L, a courtyard, circles with 48 and 80 sides and a rounded rectangle, at pitches of 0.5, 1 and 3.

- **Drawing:** every face was drawn. A slope has one normal, the average of the whole face, so no edge shows between its triangles. Among triangles over 1 dm², the largest angle to that normal was 6 degrees, in a very narrow slope of a circle with 80 sides.
- **Texture coordinates:** generated buildings have none yet, so there is nothing to check.
- **Overlaps** (`find_part_overlaps`): each house counts as a closed solid. Two houses side by side gave no report. Two rounded houses pushed 1 cm into each other did.

## Known limits

- The limits of [the plan](../2026-12-30-other-outlines.md#known-limits), of which the square is the most likely to surprise: if it isn't along the axes, it gets no gables.
- A round outline with 96 sides or more often fails, as PD-055 allows.

## What wasn't tested

- **No permanent test was run,** as the owner asked for now. `ut_tests_shape` and `ut_tests_dcc_proc` compile. The random test is meant to take about a second.
- **gcc and MSVC:** nothing was compiled with them. `test_shape_roof_outlines --hashes` prints a hash of 100 roofs that has to be the same with every compiler. No value for it is in the test yet, because that needs a run.
- **Saving and loading** a shape with such a roof. It has the same columns as before.
