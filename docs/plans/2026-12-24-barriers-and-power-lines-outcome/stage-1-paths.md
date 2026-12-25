# Plan 6, stage 1: paths and stations

Part of [the outcome](../2026-12-24-barriers-and-power-lines-outcome.md).

**Built in `shape/`:**

| Files | What they have |
|---|---|
| `path.*` | The type `curve` (class `Path`) with its checks and its saved form |
| `path_ops.*` | `curve.polyline`, and `add_path_ops` |
| `stations.cc` | `curve.stations` |

- **`add_path_ops` adds** the types `curve`, `waypoint` and `station_spread`, and the ops `curve.polyline`, `curve.stations`, `waypoint.add` and `switch.curve`. The tables of existing hosts stay as they are.
- **Nothing outside `shape/` changed,** apart from tests.

## What differs from the plan

- **A path can't be an input of a run.** Only types with literals can be, and opaque types and lists have none. An earlier text of the plan promised it. That sentence was corrected before anything was built.
  - The list of points is a value of its node. A host changes it without translating the graph again.
  - A path can be an input and an output of a group, the value of a `switch`, and saved state.
- **A single station on a closed path has no `next`.** The plan says "the first station", which would be the station itself, and a wire from a pole to itself has no length.
- **`anchor` can be at most 2²⁶ m from the start,** on either side. Beyond that, the numbers near the path become too coarse for the tolerance.
- **A turn of 180° is refused only if a station stands on that corner.** With `even` that is always so. With `exact` a path may turn back between two stations.

## What the plan left open

- **The saved form** is a table with a row for each point: `key`, `run`, `x`, `y`, `z`.
  - `run` is the kind of the run that starts at the point: 1 for a straight one, and 0 at the end of an open path. So a path is closed if its last point has a run.
  - Another kind is refused with its number and the key of its point. Other columns are refused too, so an arc's numbers can be new columns.
- **`curve.polyline`:**
  - A run may be short of 1 cm by a tenth of a step, as in an outline, because 5.01 − 5 is less than 0.01 in `double`s.
  - A path may cross itself and come back to a place where it was.
  - The height of a point has the same limit as its place, 2²⁶ m.
- **Both ends of an open path are corners.** So a station there has the key of the end point in `corner`, and its frame lies along the run.
- **`exact`:**
  - A station that stands on a corner by the tolerance is moved onto it. `distance` is then the corner's.
  - On a closed path whose length isn't a multiple of the spacing, the last gap is shorter.
  - A closed path can have a station at its end, if none is at its start. It stands on the first point, and its `distance` is the length of the path.
- **`is_last`** is true for the last row, on a closed path too.
- **Directions close to an axis lie along it,** if the smaller part is below 10⁻¹² of the larger one. The points 0.1 + 0.2 and 0.3 would otherwise give a turn that is almost a quarter turn. The same goes for bisectors.
- **Ids and draw keys:** a station of `exact` has them from its number. One of `even` has them from the key of the corner and its number in the run, counted from 0. The end of an open path has its own key and 0.
- **Draw keys start with the word `station`,** those of points with `waypoint`.

## What was tested

Clang, RelWithDebInfo, on one machine. All 58 programs passed: the 31 `test_proc_*`, the 10 `test_shape_*`, the 16 `test_dcc_proc*` that aren't labelled `long`, and `check_coredcc_includes`. Together they took 43 s.

| Test | What it shows |
|---|---|
| `test_shape_path` | Both ops by hand: every refusal with its text, slopes, closed paths, anchors on both sides, the tolerance from both sides, ids, draw keys, two group depths, groups, `switch.curve`, saved state, the saved form, a pole on each station with wires between them |
| `test_shape_path_random` | Paths in 360 directions, random paths, random changes, see below |
| `test_dcc_proc_shapes` | The ops as node types. A document has a list of points, with one more from `waypoint.add`, and changes the points, the spread and an input of `switch.curve`, with undo |

- **13,248 paths in 360 directions,** 8 shapes, up to 23 km from the origin, with anchors from −100,000 to 100,000 spacings: always the right number of stations.
  - Without the tolerance this fails. The last of 5 stations on 320 m was missing in 139 of the 360 directions, and `even` made one too many in 112.
- **6,000 random paths,** half of them on a grid where corners and stations meet. Of these, 4,420 gave 57,581 stations and 1,580 were refused, for a turn of 180°, two points at one place, or no station. The test works out by itself:
  - which stations there are, and how far each is from the start
  - the place, the height and the direction of each frame, at corners from the angle between the runs
  - `next`, `is_last` and `corner`
- **1,000 random changes of one point:** the stations of other runs kept their id, draw key and frame, 37,080 in all. Only the bisectors at the ends of the changed runs differ.
- **Every frame along an axis is exact.** Without the rule for directions close to an axis, 111 checks of `test_shape_path` fail.
- **The saved form:** every shortened form is refused. A form with a changed byte is refused or gives another value.
- **One hash over 500 paths** is fixed in the test, so that every compiler has to give it.

**Times** of `curve.stations`, the median of 15 runs, in the op alone. The number of points on the path is 2 or 1,000.

| Stations | `exact` | `even` |
|---|---|---|
| 1,000 | 0.7 to 0.9 ms | 0.8 to 2.0 ms |
| 100,000 | 76 to 80 ms | 84 to 89 ms |

- These are from two measurements. A third one took half as long, on the same machine.
- The run around the op took about 1.7 times as long as the op, because the run checks and hashes the ids.
- The upper number for 1,000 stations with `even` is from a path of 1,000 points.

**Not tested:**
- Other compilers and the sanitizers, which are left to CI.
- Paths so long, with so many points, that rounding in the sum of their runs exceeds the tolerance.

## For the later stages

- **Tests of the real ops use `path_table()`** (`tests/support/shape_paths.h`). The tables in `proc_rig.h` and `generator_table.h` have a guessed type `curve`, so the real ops can't be added to them. The guesses for G2 stay until stage 5 replaces them.
- **Stage 2, `sweep.along`:** the class `Measured` in `stations.cc` has the lengths, directions and bisectors of a path. Move it to a header rather than write it again. Its bisectors are level.
- **Stage 2:** a path may turn back by 180° and may cross itself. `curve.polyline` doesn't refuse that, so a sweep has to.
- **Fences:** on a closed path every station has a `next`, so `filter` by `column.has_ref` gives all spans. On an open path it leaves out the last one.
- **Frames stand upright.** The slope of a run isn't in the table. The height of the next station comes from `attr.join` by `next`.
- **Plan 7:** a new kind of run needs a number in `RunKind`, its columns, and its length and direction in `Measured`.
