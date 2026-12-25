# Plan 6, stage 2: swept, turned and mirrored shapes

Part of [the outcome](../2026-12-24-barriers-and-power-lines-outcome.md).

**Built in `shape/`:**

| Files | What they have |
|---|---|
| `section.*` | The type `section` with its saved form, and `section.make` |
| `sweep.cc`, `revolve.cc`, `mirror.cc`, `body_columns.cc` | `sweep`, `revolve`, `shape.mirror`, `body.set_columns` |
| `sweep_ops.*` | `add_sweep_ops` |
| `measured.h` | Lengths, directions and bisectors of a path, which were in `stations.cc` |
| `footprints.*` | Whether the runs of a path stay apart, seen from above |
| `face_cross.*` | Whether two faces of a shape cross |
| `corner_checks.*` | The checks of outlines that `profile.make` and `section.make` share |

- **`add_sweep_ops` adds** the types `section`, `section_corner` and `mirror_plane`, the five ops, `section_corner.add` and `switch.section`. The tables of existing hosts stay as they are.
- **`BodyParts` has a list of extra columns.** They are kept when a body is renamed, saved, loaded or made into a prototype. A body without extra columns has the same bytes and the same hash as before.
- **Nothing outside `shape/` changed,** apart from tests.

## What differs from the plan

- **A closed section keeps the order of its corners.** The plan turned it counter-clockwise. `number` in the table of faces is the place of a side in the section, so it has to follow the list that the author wrote. `sweep` turns the faces instead.
- **`body.set_columns` can be used twice.** If the body has the column already, faces without a row keep their value. In a new column they get 0. The plan said 0 for both. Another type than before is refused.
- **`shape.mirror` writes a column `half`,** see below. The plan didn't say how a graph can tell the halves apart.
- **`sweep` refuses more than the plan said:**
  - a run whose shorter edge, after the mitres, is under 1 cm
  - runs that aren't neighbours and come closer than 1 mm in plan, even at different heights
  - sides that cross at a corner between steep runs
- **`roof.pitched` has other messages for shapes that aren't buildings.** Its refusal "has a pitched roof already" now needs a sloped face of the class `roof`, or a face of the class `gable`. Before that, any sloped face was enough, such as the top of a wall on a slope.

## `sweep`

- **A side is split into two triangles** if its four points are more than a step from a plane. The diagonal starts at the beginning of the run, at the side's corner with the smaller x.
- **No rule with one diagonal for each side can work for every section.**
  - Two sides over the same interval of x bend alike with this rule, so they stay apart.
  - Sides over different intervals bend by different amounts. The lower one can then reach through the upper one, as in an undercut coping. With the other diagonal, other sides cross.
  - So `sweep` compares the faces of each run with a split side, and refuses the path if two cross. The message names both sides.
- **Steep runs,** which rise by more than the length of their shorter edge, are compared too, with the caps and with the next run.
- **Other runs aren't compared.** Their sides are at least 1 cm apart, and rounding moves a point by less than a step.
- **Runs that aren't neighbours** may not come closer than 8 steps (1 mm) to each other, seen from above.
  - Each run covers a quadrangle, which has the full width of the section and ends at the mitres. Two of them are apart if there is a gap at right angles to one of their sides.
  - The runs are sorted along x, and only those whose intervals of x overlap are compared.
- **A path that passes over itself at another height is refused.** To allow it, the heights of two sections would have to be compared where they meet. A graph can use two sweeps and join the bodies.
- **The front of a sheet** whose section goes upwards is on the left of the path. For a yard whose path runs counter-clockwise, that is the inside.

## `revolve`

- **The angle is reduced to one eighth of the circle in whole numbers,** before the sine and the cosine are taken. Lengths are rounded without their sign. So a shape with 8, 16, 24 … segments is symmetric to the step.
- **The direction of the section doesn't matter.** Upwards and downwards give the same solid with the outside outside.
- **A flat end** is one face with the number 0. It needs a side at one height that starts on the axis.

## `shape.mirror`

- **The column `half`** is empty for the original faces, and has the name of the plane for the mirrored ones. After a second mirror it is for example `yz zx`. `corner`, `number` and `side` keep their values, so both halves of a pair can be found together.
- **Draw keys** of mirrored faces come from the word `mirror`, the plane and the original's draw key. They don't depend on ids or on the depth of groups.
- **A space that borders on a face in the plane** is shared by both halves and keeps its id. Every other space gets a mirrored copy.
- **A shape that touches the plane only with an edge or a point** gives two spaces. The full check accepts that.
- **An open half isn't refused.** If a solid lacks the face in the plane, its two halves enclose one room that has two names. `body.finish` reports that.
- **It also refuses** a shape with all faces in the plane, and a bent face whose fold lies in the plane, because its mirror image would touch it there.

## `body.set_columns`

- It takes columns with whole numbers, numbers and flags.
- The columns of a body are sorted by name. So the order of the names in the parameter doesn't change the hash.

## The other ops on these shapes

| Op | What happens |
|---|---|
| `shape.faces`, `shape.set_faces` | Work, also with triangles and bent faces |
| `face.openings` | Works on upright rectangles of swept solids and sheets, and on the sides of a turned square column. Other faces are refused, with the face's name in the message |
| `roof.pitched` | Refuses, because no face has the class `roof` |

## What was tested

Clang, RelWithDebInfo, on one machine. All 63 programs passed: the 31 `test_proc_*`, the 15 `test_shape_*`, the 16 `test_dcc_proc*` that aren't labelled `long`, and `check_coredcc_includes`. Together they took 83 s.

| Test | What it shows |
|---|---|
| `test_shape_sweep` | `section.make` and `sweep` by hand: faces, points, volume, areas, spaces, ids, draw keys, refusals with their texts, the saved form, openings |
| `test_shape_sweep_random` | Random paths and sections, see below |
| `test_shape_revolve` | `revolve` by hand, openings, and 200 random sections |
| `test_shape_mirror` | `shape.mirror` by hand, and 200 random shapes |
| `test_shape_body_columns` | `body.set_columns`: values, refusals, renaming, the saved form, a prototype |
| `test_dcc_proc_shapes` | The ops as node types. A document has a wall and a pole, changes the plane of the mirror and the choice between the two, with undo |

**Larger random runs, done once by hand.** Every accepted shape went through `body.finish` with `check` = `full`, and its volume was compared with one calculated from the section. No accepted shape was wrong.

| Op | Cases | Accepted | Refused by the op | Not a valid input |
|---|---|---|---|---|
| `sweep` | 30,000 | 24,118 | 5,882 | – |
| `revolve` | 10,000 | 5,596 | 89 | 4,315 |
| `shape.mirror` | 15,000 | 13,581 | 940 | 479 |

- **The paths** have 2 to 12 corners and are open or closed. 17,317 of the accepted ones have split sides, and 1,563 have steep runs.
- **766 of the 5,882 refusals of `sweep` are stricter than the full check,** which accepts the shape:

| Refused because | Cases | The full check accepts |
|---|---|---|
| A run is too short for its turns | 3,050 | 143 |
| Two runs meet, seen from above | 1,500 | 534 |
| The sides of a run cross | 1,209 | 0 |
| The path turns by more than 150° | 123 | 89 |

- **`shape.mirror` refused** 624 shapes that don't touch the plane and 316 that are on both sides of it.
- **Hashes of shapes and bodies** are fixed in the tests, so that every compiler has to give them.

**Times,** the median of several runs, in the op alone:

| Op | Size | Time |
|---|---|---|
| `sweep`, a sheet | 10 runs | 0.07 ms |
| `sweep`, a sheet | 1,000 runs | 3.8 to 4.2 ms |
| `sweep`, a wall with a coping of 8 corners | 10 runs | 0.21 ms |
| `sweep`, the same wall | 1,000 runs | 15 to 19 ms |
| `revolve`, 8 corners | 12 segments | 0.17 ms |
| `revolve`, 8 corners | 64 segments | 0.92 ms |
| `body.set_columns`, two columns | 91 faces | 0.97 ms |
| `body.set_columns`, two columns | 1,000 faces | 9.4 ms |

- **Comparing every run with every other one** takes less than 2 ms for 1,000 runs. The same sheet along y, where the sorting along x doesn't help, took 5.5 ms instead of 3.8 ms.
- `body.set_columns` builds the body again, so its time grows with all faces of the body, not only with those in the table.

**Not tested:**
- Other compilers and the sanitizers, which are left to CI.
- How the shapes look. The test programs write five of them as JSON with `--dump FOLDER`.

## For the later stages

- **Tests of the real ops use `sweep_table()`** (`tests/support/shape_sweeps.h`). The guesses for G2 in `proc_rig.h` and `generator_table.h` stay until stage 5 replaces them.
- **`body.realize`** has to copy `BodyParts::columns`, and give 0 to the faces of parts without such a column.
- **A mirrored cross-arm** needs its face in the plane `yz`, so extrude the half with an outline that has a side at x = 0.
- **A fence and its porosity:** `sweep` → `body.finish` → `body.set_columns` with the table of `shape.faces`.
- **Plan 7:** arcs in a path need their own points along the run before `sweep` can use them.
