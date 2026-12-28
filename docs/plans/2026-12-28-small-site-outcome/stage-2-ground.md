# Stage 2: level ground, and lines on the ground

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28. How to use it: [procedural-level-ground.md](../../design/procedural-level-ground.md).

## What was built

- **Three ops:** `terrain.level`, `terrain.level_along` and `ground.drape`, with the names, inputs and defaults of [ops.md](../2026-12-28-small-site/ops.md). They also work as nodes of a document.
- **The rule itself** is in `gen/terrain/level.h` and knows nothing of graphs. The ops are in `level_ops.cc` and `drape.cc`.
- **Picture:** `C:/dev/artifacts/plan9-level-ground_ubertopo_procedural_2026-12-28.png` shows the 12 buildings of stage 1 on hills, with a drive, a fence and the road of plan 7.
  - The ground is cut by at most 1.71 m and filled by at most 1.93 m.
  - The drive is only a color on its bed. Its body belongs to stage 5.

No old hash, id, draw key, kept text or op line changed. `all_ops.txt` has 3 new lines.

## What it proves

| Check | Result | Test |
|---|---|---|
| F9: level under buildings | 200 × 200 points under each place: at most 0.00000000001 m off, and all samples equal to the last bit. Many angles, spacings of 1, 2 and 5 m | `test_ground_level` |
| F9: after a bed that passes 1 to 10 m from a wall | 240 beds: 101 fit, 18 of them with the larger slope that the error named. 139 need samples of the building and are refused by its name. No building's ground moved | `test_ground_level_along` |
| The same rule in a second way | All heights are equal to the last bit | `test_ground_level`, `test_ground_level_along` |
| Random places | 160 cases: 103 fit, 30 need a larger slope, 27 need the same samples at two heights | `test_ground_level` |
| The order of the rows | The same heights and the same message | `test_ground_level` |
| No slope is steeper than allowed, unless it was before | Slopes of 0.05 to 2, hills of 5 and 40 m | both |
| Gentle slopes on high hills | A place on a hill 600 m wide, with a slope of 0.1: the ground leads to it over the whole tile, without a cliff | `test_ground_level` |
| Hairpins | 150 lines: 28 fit, and 122 need the larger slope that the error names | `test_ground_level_along` |
| A bed in a bend of 25 m | At most 3 mm off | `test_ground_level_along` |
| A drive that starts at a level place | 180 cases: 174 fit, 6 need a larger slope | `test_ground_drape` |
| The road of plan 7 on this ground | It fits, the body passes its checks, and the drawn ground under two places is level | `test_ground_level_proof` |
| The wood of plan 8 on this ground | 5,084 plants stand on the new ground. The road's mask takes exactly those within 3 m | `test_ground_level_proof` |
| Documents | The same hashes as the text | `test_dcc_proc_ground` |
| The kept texts | Unchanged | `test_proc_kept_texts` |

- **Threads:** the three ops run in one thread, so the number of threads can't change them. No test compares numbers of threads.
- **Compilers:** `test_ground_level`, `test_ground_level_along` and `test_ground_drape` have hashes that every compiler has to give. In CI they pass with MSVC, GCC, clang and clang-cl (commit 301a316).

## What differs from the plan

| Plan | Built | Why |
|---|---|---|
| The place to look at ends at the greatest difference of heights, divided by `slope` | There is no limit of distance. Squares of 16 × 16 samples are left out when no place can change them | The result is the same as without a short cut, and nobody has to choose a distance |
| An error between two places says which slope would do | There are two errors. If both need the same sample, no slope would do, and the message says that | A larger slope can't help there |
| The heights of a kept place and the line have to be the same where they touch | They can differ by up to 0.1 m. The kept place wins | A line that was laid on the ground is straight between two points, so it differs by a few centimetres |
| Nothing about it | A kept place that isn't level is refused | Otherwise someone who forgets `terrain.level`, or gives other sizes to it, isn't told |
| Nothing about it | Where a drive leads to a kept place, the bed gives way to the level ground around that place | The level ground is two spacings wider than the place |

**What this means for a graph:** samples up to two spacings beside a wall have the building's height. With samples 5 m apart, a bed within about 20 m of a wall is refused if it lies at another height. The site has samples 2 m apart.

## Times

Release, clang-cl, 401 × 401 samples that are 5 m apart (2 km). Milliseconds.

| `terrain.level`, only the rule | 1 place | 12 places | 100 places |
|---|---|---|---|
| `slope` = 0.5 | 2.6 | 5.3 | 21.9 |
| `slope` = 0.1 | 5.3 | 20.1 | 49.0 |
| `slope` = 0.01 | 19.7 | 33.6 | 187 (ends in an error) |

| `terrain.level_along`, the whole op | 0 kept places | 12 | 100 |
|---|---|---|---|
| `slope` = 0.5 | 25.6 | 28.6 | 26.2 |
| `slope` = 0.1 | 52 | 34 | 29 |

- **The time doesn't grow with places × samples.** With 100 times as many places it is 8 to 9 times as long.
- A gentle slope costs more, because each place then changes more ground.
- For comparison, the body of such a tile takes about 190 ms and the road's fit about 360 ms.

## Faults put in on purpose

Each was put in, built, tested and taken out again. **Four weren't found at first,** and the tests have a case for each now.

| Fault | Found by |
|---|---|
| The ground is only moved within 60 m, as in the prototype | `test_ground_level`, `test_ground_level_along` |
| A square of samples looks at the first fixed sample of a group only | these two and `test_ground_drape` |
| Samples one spacing around a place are fixed, and not two | all four |
| A sample whose reach only ends at a place's edge is fixed too | `test_ground_level`, `test_ground_level_along` |
| `slope` counts for each sample and not for each metre | these two and `test_ground_drape` |
| One sample under a place is 1 cm too low | all four |
| The message names the first pair that is too steep, not the steepest | `test_ground_level`, `test_ground_level_along` |
| The slope that would do is rounded down | `test_ground_level`, `test_ground_level_along` |
| Of two equal places the message names the first in the table | **Not found at first.** `test_ground_level` |
| A fixed sample inside a block of others at another height is left out | **Not found at first.** `test_ground_level` |
| The bed takes the ground of kept places | `test_ground_level_along`, `test_ground_drape`, `test_ground_level_proof` |
| Kept places also move the ground around them | **Not found at first.** `test_ground_level_along` |
| A closed line that starts at a kept place isn't recognised from its other end | **Not found at first.** `test_ground_level_along` |
| A kept place that isn't level is accepted | `test_ground_level_along` |
| A line over a kept place at another height is accepted | `test_ground_level_along` |
| A sample that both need at different heights is accepted | `test_ground_level_along` |
| The bed doesn't give way where a drive reaches a place | `test_ground_drape` |
| The bed takes its height from the nearest piece of the line that touches the sample | `test_ground_level_along` |
| The points of `ground.drape` are counted over the whole line | `test_ground_drape` |
| `ground.drape` ignores `above` | `test_ground_drape` |

"All four" are `test_ground_level`, `test_ground_level_along`, `test_ground_drape` and `test_ground_level_proof`.

## What wasn't checked

- **Tests that ran:** `test_ground_level`, `test_ground_level_along`, `test_ground_drape`, `test_ground_level_proof`, `test_terrain`, `test_terrain_ops`, `test_terrain_follow`, `test_shape_all_ops`, `test_proc_buildings`, `test_proc_kept_texts`, three checks of the sources, and 9 of `test_dcc_proc*`, one of them new. All with clang-cl in RelWithDebInfo.
- **CI for commit 301a316:** the release jobs of MSVC, GCC, clang and clang-cl passed, and the job with coredcc. The sanitizer jobs were still running when this was written.
- **Not run here:** the other `test_dcc_proc_*` programs, the tests labelled `long`, and Debug.
- **The drawn ground against a fence or a post** (F11) belongs to stage 5.
- **The build folder:** the `test_dcc_*` programs exist only with coredcc, so `build/clang-cl-rel` was configured with `-DUBERTOPO_COREDCC=ON`. The sources of coredcc's pinned commit are in `build/coredcc-src`.
