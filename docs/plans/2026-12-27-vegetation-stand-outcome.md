# Procedural plan 8, a vegetation stand: outcome

- **Status:** all ten stages are built, and the extra stages 6b and 9b (2026-12-28). Merged on 2026-12-28 ([UberTopo#43](https://github.com/joeedh/UberTopo/pull/43), [forgedcc#144](https://github.com/joeedh/forgedcc/pull/144)).
- The plan is [2026-12-27-vegetation-stand.md](2026-12-27-vegetation-stand.md). How to use what it built: [procedural-vegetation.md](../design/procedural-vegetation.md).

## What was built

- **A graph for a wood** (`stand`): 39,744 trees and shrubs on 2 km × 2 km, with a road, a clearing and a power line. A second graph (`hedge`) sets shrubs along a line.
- **14 ops, and `text_number.add` for one new list type:**
  - Points, noise and random numbers: `sample.lattice`, `field.noise`, `random.value`, `random.turn`.
  - Numbers and names for each species: `column.by_text`, `column.join_text`.
  - Room between plants: `prune.spacing`.
  - Distances: `query.inside`, `query.distance`, `corridor.clearance`.
  - The stand as numbers: `aggregate`, `stand.measure`, `stand.layers`, `profile.area`.
- **A size for each placed part,** in the column `scale`, in everything that is drawn, picked, joined and measured.
- **Faster runs for large tables:** lists of ids keep their order, and ids from groups need less bookkeeping.
- **Faster updates of a document's block:** triangles are kept while a body is shown, and roads are fitted on several threads.

**What it proves:** a mask that changes adds and removes plants, and no other plant moves, turns or gets another id. All checks S1 to S9 and S11 to S13 pass ([list](2026-12-27-vegetation-stand-outcome/stage-9-proof.md#the-checks)). S10 is CI's: after stage 9b the sanitizers and all compilers on Windows passed, and on Linux two tests failed because of their own inputs. [Stage 10](2026-12-27-vegetation-stand-outcome/stage-10-end.md#two-tests-that-failed-in-ci) fixed them.

## Times and memory

Release, clang-cl, 16 threads, the tile of 2 km. **Bold** numbers miss their goal. None is above its stop limit.

| | Measured | Goal | Stop above |
|---|---|---|---|
| First run of the graph | 1.54 s | 2.5 s | 5 s |
| Another limit for the noise | **231 ms** | 200 ms | 500 ms |
| The road moved, without the road's own ops | **289 ms** | 200 ms | 500 ms |
| Another shape of one species | 107 ms | 300 ms | 600 ms |
| Memory of all values | 255 MB | 300 MB | 512 MB |
| Update of the block, noise | 391 ms | 400 ms | 800 ms |
| Update of the block, another shape | 265 ms | 400 ms | 800 ms |
| Update of the block, road moved, without the road's own ops | **about 670 ms** | 400 ms | 800 ms |
| Update of the block, road moved, all | 1,241 ms | – | about 1.2 s, accepted by the owner |

- The tile of 600 m has 3,198 plants. It takes 235 ms for the first run, 22 ms for the noise, 18 ms for another shape and 149 ms for a moved road, and 23.7 MB.
- The numbers of the graph and the memory are from [stage 9](2026-12-27-vegetation-stand-outcome/stage-9-proof.md#times), those of the block from [stage 9b](2026-12-27-vegetation-stand-outcome/stage-9b-updates.md#times). The files of earlier stages have older times.

## What differs from the plan

| Plan | Built | Stage |
|---|---|---|
| The distance to a road is measured straight across it | The level distance to the nearest place of the road with its slopes | 7 |
| Places beyond `farthest` get `farthest` | They get the next number above it, so that "greater than `farthest`" is true for them | 7 |
| The noise is the first mask | It is the last one, so another limit for it runs one `logic` | 7 |
| Trunks begin at the ground | 0.3 m below it, and 0.1 m for the hazels | 7 |
| Draw keys of the record's rows come from the node and the value | From the value alone | 8 |
| `stand.measure` says nothing about curved faces | It refuses them | 8 |
| `random.direction` | `random.turn`, and `column.join_text` as well | 5 |
| `prune.spacing` has no limit | It refuses rows that take more than a billion steps | 6 |
| Oaks with trunks of 0.6 m | 0.4 m. The older number gave too much wood for so few trees | 9 |
| Ten stages | Twelve: 6b and 9b made runs and updates faster | 6b, 9b |

## Open

- **Two goals of 200 ms are missed** by less than 90 ms. If somebody works on the evaluator again: keep the level of ids as one number instead of a list ([stage 9](2026-12-27-vegetation-stand-outcome/stage-9-proof.md#something-simpler)). Estimated: 50 to 60 ms less. **Recommended:** not now.
- **A moved road makes the whole tile's body and triangles again.** Taking over faces that didn't change would save up to 245 ms ([remedy C](2026-12-27-vegetation-stand-outcome/stage-9-proof.md#remedies-for-the-block)). **Recommended:** together with the plan for large worlds.
- **The numbers of the example have no source:** shares, radii, trunks and leaves. Before a simulation uses them, somebody has to take them from forestry tables.
- **A limit above `farthest` leaves no plants and gives no message.** The guide says so.
- **`hedge` and `text_number.add` are in no kept text.** The next plan that adds one can include them.

## What wasn't checked

- **The full checks of CI on the final code.** The last commit starts them. They also have the tests labelled `long` and `san_slow`, which CI leaves out otherwise.
- **Debug builds on Windows.** On Linux, two of CI's sanitizer jobs are debug builds.
- **A cut through the stand itself.** forgedcc's own test cuts copies in sizes from 0.3 to 1.5.
- **Roads that leave the tile at less than 20° to its edge,** compared with how they would go on outside.
- **Real stands** and real elevation data.
- Each stage's file has its own list.

## For later plans

- **Every plan that adds an op (9 to 11):** the ops of plan 8 are in a kept text now and can't change.
- **9, small site:**
  - Planting that keeps clear of buildings, fences and roads: `query.distance` takes areas, lines and placed parts.
  - Two groups with plants don't know of each other. Plants that have to make room for each other must be in one table.
  - Prototypes made inside a group are made again at each depth. Make them at the root.
- **Large worlds (no plan yet):** coarser forms for distance, several tiles, and grass as numbers.

## The stages

| Stage | What | File |
|---|---|---|
| 1 | Lists of ids that keep their order, so tables of 100,000 rows are faster | [stage-1-ids.md](2026-12-27-vegetation-stand-outcome/stage-1-ids.md) |
| 2 | Both graphs as text, with the new ops declared but not built | [stage-2-graphs.md](2026-12-27-vegetation-stand-outcome/stage-2-graphs.md) |
| 3 | A size for each instance, in `proc/` | [stage-3-size.md](2026-12-27-vegetation-stand-outcome/stage-3-size.md) |
| 4 | That size in what is drawn, measured, picked and joined | [stage-4-size-shown.md](2026-12-27-vegetation-stand-outcome/stage-4-size-shown.md) |
| 5 | Points on a fixed grid, noise, random numbers and turns, numbers and names by text | [stage-5-points.md](2026-12-27-vegetation-stand-outcome/stage-5-points.md) |
| 6 | Room between plants, and the first numbers and times of the stand | [stage-6-spacing.md](2026-12-27-vegetation-stand-outcome/stage-6-spacing.md) |
| 6b | Less bookkeeping of ids: another limit for the noise takes 0.18 s instead of 0.64 | [stage-6b-books.md](2026-12-27-vegetation-stand-outcome/stage-6b-books.md) |
| 7 | Points in an area, distances from curves, areas, places and a road, all masks of the stand, trunks that begin below the ground | [stage-7-queries.md](2026-12-27-vegetation-stand-outcome/stage-7-queries.md) |
| 8 | The stand as numbers: sums by species, heights and crowns, leaf area in each layer of height | [stage-8-record.md](2026-12-27-vegetation-stand-outcome/stage-8-record.md) |
| 9 | The proof of the whole stand, also in documents, all times, and where the time goes that isn't in the ops | [stage-9-proof.md](2026-12-27-vegetation-stand-outcome/stage-9-proof.md) |
| 9b | Faster updates of a document's block: triangles are kept while a body is shown, and roads are fitted on several threads | [stage-9b-updates.md](2026-12-27-vegetation-stand-outcome/stage-9b-updates.md) |
| 10 | The guide, the kept text, a review of the whole branch, and two tests that failed on Linux | [stage-10-end.md](2026-12-27-vegetation-stand-outcome/stage-10-end.md) |

Each file says what was built, how it differs from the plan, what was tested and measured, and what wasn't checked.
