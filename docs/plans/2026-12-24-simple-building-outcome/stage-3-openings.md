# Plan 5, stage 3: openings

Part of [the outcome](../2026-12-24-simple-building-outcome.md).

A graph can now cut windows and doors into the walls of a shape, with panes and reveals, and can leave a storey open.

**Built in `shape/`:**

| Files | What they have |
|---|---|
| `openings.cc` | The op `face.openings`: reading the table, the checks of one opening, the messages, the cutting, `open` |
| `openings_check.cc` | The comparisons: openings with others in the same wall, and with all other faces and openings in space |
| `openings.h` | What the two files share, and the margins |

`add_shape_ops` adds the op.

## What differs from the plan

- **The check in plan compares an opening with every face of the shape,** not only with those of the same space. After `open`, the walls of that storey have the outside on both sides, so the spaces no longer say which faces are near each other.
- **`open` joins the spaces on both sides of the wall.** The plan says that the wall's space becomes the outside. That is the same for an outer wall. For a wall between two spaces the first one in `spaces` stays. No op makes such a wall yet.
- **An opening counts as a full box** between its hole and its pane. So the op refuses a pane that stands in the empty hole of an opening without a pane, although the full check would accept it.

## What the plan left open

- **Which faces can have openings:** every upright rectangle with four points. So a parapet can, and also a pane or an upright reveal of an earlier call.
- **Sizes:** width and height are at least 1 cm. The depth is 0 or at least 1 cm, and 0.15 m if the input isn't given.
- **The 2 cm may be short by two steps** (0.24 mm), because the edges of the wall are rounded too. Between two openings the shortest distance counts, also across a corner.
- **Panes and reveals keep two steps** from all other faces. The hole in a slanted wall can be up to a step beside the wall's plane.
- **The new faces:**
  - For each opening, in the order of the table, a row for the pane and then the reveals: bottom, right, top, left, as seen from the front.
  - Corner, storey, number, front and back are those of the wall. The thickness is 0.
  - The pane has the opening's `class`, or `pane` if that is empty or missing, and its `material`. Only the pane has `fills`.
  - The reveals have the class `reveal` and the wall's material.
- **`open`:** the opening keeps its reveals. Its `class` and `material` aren't used. With a depth of 0 only the hole is left.
- **An empty table** gives the shape as it was, after the depth and the columns were checked.
- **The op stops at the first fault.** Every message about an opening names its row and its wall, and those about a distance or a depth give the value in metres.
- **Bent faces:** only slanted walls with holes can be bent. Their panes and reveals are always flat, and so is everything along an axis.

## What was tested

Clang, RelWithDebInfo, on one machine. All 53 programs passed: the 29 `test_proc_*`, the 6 `test_shape_*`, the 15 of `test_dcc_proc*` that aren't labelled `long`, and the 3 checks. Together they took 35 s.

| Test | What it shows |
|---|---|
| `test_shape_openings` | Buildings against numbers worked out by hand, columns, ids and draw keys, every refusal with its text, the saved form, renaming |
| `test_shape_openings_random` | Random buildings against the full check |
| `test_dcc_proc_shapes` | The op as a node type, and a document with `shape.faces`, `layout.grid` and `face.openings` |

- **20 buildings by hand,** all through the full check, with the numbers of faces and rooms and the volume. Among them are a courtyard, both sides of a narrow part, a sharp and a blunt corner, a corner that points inwards, a parapet, two calls with different depths,
  a pane in a pane, and windows in a storey that is open already.
- **With `layout.grid`:** windows on all walls and a door 2 cm above the floor, chosen by `logic` and `select`, all in one table.
- **Ids:** other places of the windows, another depth, a wider building, a storey on top, a basement and one more window keep all ids and draw keys of what was there before. Removing a window removes only its own faces and points.

**Random buildings:** 12,000 with one to three storeys. Their plans are rectangles, L shapes, courtyards and irregular polygons, half of them turned. Some have open openings, some two calls, and some faults made on purpose.

| | Buildings | Of these, the full check accepts |
|---|---|---|
| Accepted, with 112,865 openings | 5,809 | all |
| Refused, too close to an edge | 2,762 | 240 |
| Refused, too close to another hole of the wall | 573 | 12 |
| Refused, meets another face or opening | 2,856 | 7 |

- For the last column, the same building was cut without the op's checks of distances.
- **252 of the 259 that were refused without need** come from the 2 cm rule, as the plan wants it. Of the other 7, 5 have an opening without a pane. The other two came within half a step of another face.
- **An earlier run of 15,000 buildings** also had no accepted shape with a fault. It showed one refusal that was a mistake in the op: the level reveals of a first call were compared only along the axes of the new opening. That is corrected, and has a test.

**Not tested:** other compilers and the sanitizers, which are left to CI. `test_shape_openings_random` takes 3.4 s and has the label `san_slow`, so only the full tier runs it under a sanitizer.

## Times

Windows from `layout.grid` on all walls, 2.5 m apart. Medians of 15 runs of the op alone.

| | Rectangle, 3 storeys | Rectangle, 30 | Courtyard, 3 | Courtyard, 30 |
|---|---|---|---|---|
| Openings | 30 | 300 | 78 | 780 |
| Faces | 166 | 1,651 | 418 | 4,171 |
| `face.openings` | 0.5 ms | 5.7 ms | 1.2 ms | 15 ms |
| `body.finish`, quick | 1.8 ms | 17 ms | 4.1 ms | 40 ms |
| `body.finish`, full | 12 ms | 121 ms | 33 ms | 337 ms |

All of them grow in step with the number of storeys.

## The share of ids

**Ids take more than half of a first run with 30 storeys only if the group gives a bare body,** and most of that is building the complex again.

| What the group gives, 30 storeys | First run, rectangle | Ids | First run, courtyard | Ids |
|---|---|---|---|---|
| A prototype of the body, as in G1 | 27 ms | 18% | 69 ms | 18% |
| The shape, finished outside of the group | 32 ms | 29% | 81 ms | 30% |
| The body | 49 ms | 51% | 118 ms | 53% |

- **How it was measured:**
  - Copies of `proc/ids.cc` and `proc/run.cc` with clocks in them, in a program outside the repository. Nothing in `proc/` was changed.
  - The graph has the outline, the storeys, `extrude`, `shape.faces`, a filter for the walls, `layout.grid`, `face.openings` and `body.finish` with the quick check, all in one group.
  - The cache was empty before each run. The numbers are medians of 30 runs.
  - "Ids" is all of `OutputBook` (listing, sorting, checking) without the hash of the value, and all of leaving the group with everything in it. The ids that an op itself makes with `make_id` count as the op's work.
- **For the body,** leaving the group takes 21 of the 49 ms, and 16 of these are the type's own function for renaming in `shape/body.cc`, which builds the complex again.
- **The remedy in the plan would help little here.** It keeps the sorted lists. All listing and sorting together is 9% to 14% of these runs.
- **So the proof graph doesn't need it.** Its group gives a prototype, and the ids inside one aren't renamed.

## For the later stages

- **Stage 4:**
  - Cut the openings before or after `roof.pitched`. A sloped roof doesn't get in the way of the walls below it, because an opening ends at least 2 cm below the wall's upper edge.
  - A gable isn't a rectangle, so it can't have openings.
  - The comparison with a sloped face, or with one that isn't convex, can refuse an opening that only passes near it. It never accepts one that meets it.
- **Stage 5:**
  - **Let the group give a prototype,** not a body.
  - **A bay that fits exactly can get lost on a turned wall.** Its length comes from rounded points, so a wall of 6 m can be a little shorter, and `layout.grid` then puts one window there instead of two. After `frame.fit` this can only happen to walls that aren't along an axis.
    Stage 5 [corrected this](stage-5-proof.md#the-correction-in-layoutgrid).
  - A door and windows can be in one table. `add_grid` in `tests/support/shape_openings.h` shows the nodes for it: `attr.join` brings the wall's corner and storey to the openings.
  - `layout.grid` puts openings at any distance, so a graph with free inputs has to expect that `face.openings` refuses some of them.
- **Tests:** `test_shape_openings_random --cases N SEED` runs more buildings, and `--case SEED` prints one of them. `test_shape_openings` has `--dump FOLDER`, `--times` and `--hashes`.
