# Plan 8, stage 10: the guide, the kept text and the end

## Result

- **The guide** is [procedural-vegetation.md](../../design/procedural-vegetation.md): how to make a wood or a hedge with a graph, what each number changes, and what goes wrong.
- **The kept text** `stand-1` is a finished plan's promise that old graphs go on giving the same result. It has all new ops of plan 8 but `text_number.add`.
- **The whole branch was read once more** against `master`. No fault was found in the code. What was tidied up and what was left is [below](#the-review).
- **Two tests failed in CI on Linux since stages 7 and 8,** and nobody had looked. Both faults were in the tests' own inputs, and are [fixed](#two-tests-that-failed-in-ci).
- No id, draw key, kept text or result of an op changed. One hash in `test_shape_queries` is new, because its input is.

## The kept text

- **`tests/data/proc/kept/stand-1.graph.txt`** is a copy of `stand.graph.txt`. Its values are for a tile of 60 m with a road, a clearing and a power line.
- **100 plants stand on it.** The seedlings are 1.5 m apart, with radii of 1.6, 1.2 and 0.6 m. The test of all kept texts takes 1 s.
- **A first version had 11 plants, and it wasn't enough.** A fault in the noise and one in the spacing changed nothing in it.

| Fault on purpose | 11 plants | 100 plants |
|---|---|---|
| Another curve between the noise's grid points | not found | found |
| Circles may overlap by 2% | not tried | found |
| The search tree looks 3% too near | not found | not found. `test_proc_spacing` is the test for it |
| `stand.layers` forgets the size in one place | found | not tried again |

## What was tried for the guide

All with the real graph, on the tiles of 600 m and 2 km. The results are in the tables of the guide.

- **A denser wood:** smaller radii are what helps. More seedlings alone give 11% more plants at 2 m and 30% at 1 m.
- **Crowns that overlap:** radii × 0.75 or × 0.5.
- **Young trees:** sizes from 0.2.
- **A fourth species:** five changes in the text, without a new op.
- **6 to 24 sides for a plant.** With 10 sides a plant has 98 triangles, and none is drawn as a copy.
- **How many plants one knob exchanges:** 3.3% for a share, 5.1% for a size, 15.1% for a radius, 86.1% for the seed.
- **Distance from the road for each crown** instead of each trunk: works with the ops that exist.

## The review

**Changed:**
- Tests shared code by copying it. `has_part.h` and `area_corners.h` in `tests/support/`, and `reverse_table()` in `stand_bench.h`, replace the copies.
- Three comments were longer than the rules allow.
- `prune.spacing` said that rows "would take minutes to compare". Its limit is reached after about 5 s, so it says now that they take too many steps.

**Left as it is:**
- Three tests have their own `is_close`, each with another tolerance.
- `same_bytes` in `test_shape_scale.cc` does nearly the same as `support/same_placed_mesh.h`.
- `sides_of` is declared in `level_line.h` and defined in `area_rows.cc`.
- `aggregate.cc` and `stand_ops.cc` each sort rows by id with a small struct of their own.
- About 90 lines are longer than 120 columns. `master` has 782 of them.

## Two tests that failed in CI

CI runs on every push to the branch. At the end of stage 9b, 7 of its 11 jobs passed, among them the address, undefined and thread sanitizers. Four jobs on Linux failed in the pinned hashes of two tests:

| Test | Failed with | Cause | Fix |
|---|---|---|---|
| `test_proc_aggregate` | Clang on Linux | Two random numbers in the arguments of one call. Compilers choose their order | One after the other. The hash stays |
| `test_shape_queries` | GCC and Clang on Linux | The corners of its area came from `std::cos` and `std::sin`, which round differently in the two C libraries | `detmath`, which gives the same bits everywhere. The hash is new |

- **The ops are right.** With the sines of Linux put into the test on Windows, `test_shape_queries` gives exactly the hash that CI had on Linux.
- Both are in the [debugging guide](../../debugging/testing.md).

## Tests

- **20 tests passed:** `test_proc_aggregate`, `_scatter`, `_spacing`, `_stand_proof`, `_stand_record`, `_stand_graphs`, `_stand_masks`, `_kept_texts`; `test_shape_stand`, `_lattice`, `_queries`, `_all_ops`; `test_road_clearance`, `_threads`; `test_dcc_proc_stand`, `_generated_ground`, `_shapes`; the checks of includes, of pcurve readers and of shared symbols.
- `test_proc_spacing`, `test_proc_kept_texts`, `test_proc_aggregate`, `test_shape_lattice`, `test_shape_queries` and `test_road_clearance` ran again after their last changes.

## What wasn't checked

- **CI's results for this stage.** The last commit has `[ci full]` in its message, so the push starts the full checks, also those labelled `long` and `san_slow`. Nobody waited for them.
- **Debug builds on Windows.** On Linux, CI's jobs with the address and undefined sanitizers are debug builds.
- UberTopo's tests of other areas, on this machine.
- forgedcc. Its pin, its test and its pictures are made there.
- `hedge` and `text_number.add` are in no kept text.
- The crowns, trunks and leaves of the example against real stands.
