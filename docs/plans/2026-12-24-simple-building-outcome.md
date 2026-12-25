# Procedural plan 5, the simple building: outcome

- **Status:** stages 1 to 4 are built (2026-12-24), on the branch `procedural/simple-building`. Stage 5 isn't.
- The plan is [2026-12-24-simple-building.md](2026-12-24-simple-building.md). [shape.md](2026-12-24-simple-building/shape.md) and [ops.md](2026-12-24-simple-building/ops.md) describe the types and ops as they are built.

## Stage 1: small ops and outlines

**Built in `proc/nodes/`,** each with a function of its own that adds it to a table, so that the tables of existing hosts stay as they are:

| Files | Ops | Function |
|---|---|---|
| `column_choice.*` | `logic`, `select`, `column.text` | `add_logic`, `add_select`, `add_column_text` |
| `layout.*` | `layout.grid` | `add_layout_grid` |

**Built in `shape/`,** a new folder with the target `ubertopo_shape`:

| Files | What they have |
|---|---|
| `units.h` | The step of 2⁻¹³ m, the tenth of a step, the 1 cm rule, and `to_steps`. The later stages share it |
| `outline.*` | The checks of an outline, with the exact predicates of `geom/` |
| `profile.*` | The type `profile` with its saved form |
| `profile_ops.*`, `frame_fit.cc` | `profile.make`, `profile.rect`, `frame.fit`, `corner.add`, and `add_profile_ops` |

### What differs from the plan

- **`select` has three inputs for each side.** A socket has one type, so `no` takes a column, `no_number` a number and `no_text` a text, and `yes` has the same three. Exactly one of the three has to be given.
- **`profile.make` has an input `before`,** like the other ops with a list, for corners whose fields are linked. The list's type is `corner`, which brings the op `corner.add`.

### What the plan left open

- **Small ops:**
  - `logic` needs `b` for "and" and "or", and refuses it for "not".
  - `select` makes numbers with fractions if one side has whole numbers and the other doesn't. Any other two types have to be equal.
- **`layout.grid`:**
  - It refuses openings that are wider than the spacing. It doesn't check the 2 cm that `face.openings` will ask for.
  - A wall is too low if sill and height of the opening together are more than its height.
  - The `wall` of an opening is a ref to the row of the wall.
  - An opening's draw key comes from the draw key of its wall and the number of its bay.
- **Outlines:**
  - Holes are ordered by their `ring` numbers and then numbered 1, 2, 3 and so on. A ring that is turned keeps its first corner.
  - A hole inside another hole and a corner with an empty key are refused.
  - An outline has at most 4,096 corners, and coordinates of at most 2²⁶ m (67,108 km).
  - A side or distance of 1 cm may be short by a tenth of a step, because 5.01 − 5 is less than 0.01 in `double`s.
  - A saved outline is read if its sides and distances are at least 5 mm, because `frame.fit` can make them a little shorter than 1 cm.
- **`frame.fit`:**
  - Only sides of the outer ring count for the longest side. Keys are compared by their bytes.
  - It doesn't round to the grid. `extrude` will do that, with `to_steps`. Half a step goes up, also below 0.
  - Coordinates are joined in groups, starting from the one nearest to 0, so no coordinate moves by a tenth of a step or more, even in a long chain of nearly equal ones.
  - Ids and draw keys of the corners are kept.

### What was tested

Clang, RelWithDebInfo, on one machine. All 47 programs passed: the 29 `test_proc_*`, `test_shape_profile`, the 14 `test_dcc_proc_*` that aren't labelled `long`, and the 3 checks.
Together they took 11 s.

| Test | What it shows |
|---|---|
| `test_proc_column_choice` | The three small ops with all types of columns, the errors, two group depths |
| `test_proc_layout` | `layout.grid` against the group of 26 nodes: 28,491 openings with the same middle and sill to the last bit. Each error, two depths, draw keys |
| `test_shape_profile` | The outlines, see below |
| `test_dcc_proc_shapes` | The ops as node types. A host without them can add them later in the same Runtime. A document runs with all of them except `profile.rect` and `column.text` |

**Outlines:**
- **10,000 rectangles at random angles** and places up to 1.4 km away: none flipped, and all came out along the axes on the expected steps.
  - The largest error was 1.3 · 10⁻¹³ m.
  - In half of them both dimensions were half steps. Of those 10,000 dimensions, 6,854 went down and the others up, but both ends of a wall always went to the same step.
- **The two rules are needed.** Without the rule for nearly equal lengths the tests fail, and also without joining nearly equal coordinates.
- **An L-shaped plan with a courtyard at 1,000 angles,** 8.6 km from the origin: every corner came out on the same step as without a turn.
- **3,000 random outlines** of 3 to 7 corners against a simple check in the test: 698 made and 2,302 refused, always as the simple check said.
- **Refusals:** every message, among them a corner 0.03 mm from another wall, a narrow neck, a spike, and a hole close to a wall.
- **The saved form:** read back with an equal hash. Every shortened form is refused. Every form with a changed byte is refused or gives another value.
- **The estimate for the cache** is within the limits that the other types have to keep.
- **One hash over 500 outlines** is fixed in the test, so that every compiler has to give it.

**Times** of `profile.make` and `frame.fit` together:

| Corners | Time |
|---|---|
| 4 | 0.03 ms |
| 100 | 0.3 ms |
| 1,000 | 10 ms |
| 4,096 | 63 ms |

The checks compare every side with every other, so the time grows with the square of the number of corners.

**Not tested:** other compilers and the sanitizers, which are left to CI.

### For the later stages

- **Stage 2** builds on `shape/units.h` and `Profile` (`shape/profile.h`). `Profile::corners()` is the table with ids and draw keys.
- **Stage 3:** `face.openings` has to check the 2 cm itself. `layout.grid` can place openings closer to an edge or to each other.
- **Stage 5:** a list type can't have a field `length`, because that name is reserved. A graph with its own list of walls needs `attr.set` for the column. Tables from `shape.faces` don't have this problem.
- **Stage 5:** `layout.grid` has no way to ask for exactly one opening, for example a door. A graph can filter its openings by `number`.
- **Plan 6:** the guessed table for all generators in `tests/support/proc/generator_table.h` has a `profile.make` that also makes open sections. The built op doesn't, so plan 6 needs another name for those.

## Stage 2: shapes and bodies

A graph can now make a building from an outline and a table of storeys, change its faces, finish it as a body, make a prototype of that and place it.

**Built in `shape/`:**

| Files | What they have |
|---|---|
| `shape.*` | The type `shape` with its saved form, the agreed columns, the checks that every shape has to pass, and the names of faces and spaces in messages |
| `shape_maker.*` | `ShapeMaker`, with which every op makes a shape, from nothing or from another shape |
| `extrude.cc`, `shape_faces.cc` | `extrude`; `shape.faces`, `shape.set_faces`, `shape.empty` |
| `body.*` | The type `body` with its saved form, its columns, and `build_body`, which builds the complex and says what is wrong |
| `body_finish.cc` | `body.finish`: from a shape to the parts of a body, the messages, the full check |
| `shape_ops.*` | `add_shape_ops`, which adds all of this to a table, with `proto.make.body`, `switch.shape` and `switch.body`. It needs the ops on collections, profiles and prototypes there first |

### What differs from the plan

- **Renaming a body** takes 8 ms for 811 faces, not 5 ms. It builds the complex again, and G1 doesn't need it.
- **`generator_table.h` keeps its guessed signatures** of `extrude`, `body.finish` and the others. The plan wants them removed, but the graphs of `test_dcc_proc_generators` use them, with bodies where the built ops have shapes.
  Stage 5 makes G1 again as a document and can remove them then.

### What the plan left open

- **Shapes:**
  - The agreed columns of `spaces` are `class` (text, `storey` from `extrude`), `storey` (ref) and `number` (int).
  - Points, faces and spaces must all have different ids.
  - A graph's own column can't be of prototypes unless every face has one, because there is no empty prototype. An op that adds faces then fails and says that `attr.remove` helps.
  - Texts, places and loops that an op doesn't change are the same objects in both shapes, so the cache has them once.
- **`extrude`:**
  - The rows are, for each storey, its floor and then its walls in the order of the corners. The roof and the parapet come last.
  - The front of a wall looks outside, and that of a floor or roof looks up. So a storey is behind its walls and in front of its floor.
  - The roof and the parapet have the `storey` and `number` of the highest storey. When a storey is added on top, only these two values of theirs change.
  - It doesn't look at the `number`s of the storeys. Two equal ones are allowed.
- **`shape.set_faces`** needs the same type of cells as the shape has. It doesn't turn whole numbers into numbers with fractions.
- **`body.finish`:**
  - `check` is a parameter with the enum `body_check` (`quick`, `full`), and the occupancy is the enum `occupancy` (`empty`, `solid`, `unknown`).
  - It keeps the columns `class`, `material` and `thickness` and the draw keys, and drops the others.
  - A space that no face names is an error, which the plan doesn't list.
  - It gives an error for one fault at a time, the first that it finds. For faces that the builder refuses it also says how many others there are.
  - A shape without faces gives a body without faces.

### What was tested

Clang, RelWithDebInfo, on one machine. All 51 programs passed: the 29 `test_proc_*`, the 4 `test_shape_*`, the 15 of `test_dcc_proc*` that aren't labelled `long`, and the 3 checks.
Together they took 11 s.

| Test | What it shows |
|---|---|
| `test_shape_extrude` | Buildings against numbers worked out by hand; ids and draw keys; refusals |
| `test_shape_faces` | The measures, `shape.set_faces`, `ShapeMaker`, the saved form of shapes |
| `test_shape_body` | Columns and errors of `body.finish`, the saved form of bodies, a placed building |
| `test_dcc_proc_shapes` | All ops as node types, and a document that makes a finished solid body with a courtyard |

- **Buildings:** 11 cases with a rectangle, an L and a courtyard, some of them turned, with a base, a parapet, and up to 60 storeys. For each one:
  - the body is valid at the global level, no face is bent, and there is one empty region for each storey;
  - the numbers of faces and points, the areas of floors and walls, and the volume are those worked out by hand.
- **Ids and draw keys:** one more storey on top, a basement, a moved corner and an added corner change only what [shape.md](2026-12-24-simple-building/shape.md) says.
  The same group at two depths gives equal draw keys and positions, and no equal ids.
- **Errors:** every kind of fault of `body.finish` except two, each with a shape that was made wrong by hand, and with the text of the message.
  - The two are messages for faults that the tests couldn't make: a fault of the region builder that names no faces, and a fault of the complex that isn't about a face.
- **Saved forms:** both types read back with an equal hash. Every shortened form is refused, and a form with a changed byte is refused or gives another value.
  For shapes every byte was tried, for bodies every 61st.
- **Renaming** every id and back gives the same value, for both types.
- **A placed building:** an L-shaped outline, turned by 0.7 radians and 440 km from the origin, went through `frame.fit`, `extrude`, `body.finish`, `proto.make.body` and `place.set`.
  All 18 corners came out within a step of where they went in.
- **The estimate for the cache** is between 95% and 101% of what is allocated, for bodies of 6 to 1,801 faces.
- **The hashes** of one shape and one body are fixed in the test, so that every compiler has to give them.

**Times:**

| What | 3 storeys (22 faces) | 30 storeys (211 faces) |
|---|---|---|
| `extrude` | 0.08 ms | 0.5 ms |
| `body.finish`, quick | 0.4 ms | 2.1 ms |
| `body.finish`, full | 1.6 ms | 14 ms |

| Renaming | 811 faces | 8,101 faces |
|---|---|---|
| A shape | 0.13 ms | 1.6 ms |
| A body | 8.2 ms | 73 ms |

**Not tested:** other compilers and the sanitizers, which are left to CI.

### For the later stages

- **Stages 3 and 4** make their shapes with `ShapeMaker`:
  - `point()` gives the point that is already at a place, and makes one only if there is none. `set_loops()` changes a face, and `finish()` drops the points that no face uses any more.
  - Faces keep their numbers, and new ones come after them. There is no function that removes a face. An op that replaces the roof should give the old face another class, as the plan has it for the attic's floor.
  - `remove_space()` needs every face that names the space to get another one first. `face.openings` with `open` does this.
  - A hole runs the other way round than the outer loop, and a pane that fills it the same way round as the outer loop.
- **`quick` doesn't find faces that cross** without sharing an edge or a point. `face.openings` and `roof.pitched` have to make sure of it themselves, and their tests should use `full`.
  - It also accepts a closed box with a space of its own that stands on a floor without sharing an edge with it. Only `full` refuses that.
- **`tests/support/shape_build.h`** has the table with all ops, the outlines, and the op `test.change`, with which a test changes a shape by hand. `shape_saved.h` checks saved forms.
- **Pictures:** `test_shape_extrude --dump FOLDER` writes three buildings as JSON. `dump_shape` in `tests/support/shape_dump.h` writes any shape.
- **Stage 5:** in a list, a key that is 0 or empty counts as no key, and the id then comes from the place in the list. A list of storeys that has the storey's number as its key would so give storey 0 another id when a basement is added in front.
  `series` doesn't have this problem.
- **After a change that is meant to change the values,** `test_shape_body --hashes` prints the new constants.

## Stage 3: openings

A graph can now cut windows and doors into the walls of a shape, with panes and reveals, and can leave a storey open.

**Built in `shape/`:**

| Files | What they have |
|---|---|
| `openings.cc` | The op `face.openings`: reading the table, the checks of one opening, the messages, the cutting, `open` |
| `openings_check.cc` | The comparisons: openings with others in the same wall, and with all other faces and openings in space |
| `openings.h` | What the two files share, and the margins |

`add_shape_ops` adds the op.

### What differs from the plan

- **The check in plan compares an opening with every face of the shape,** not only with those of the same space. After `open`, the walls of that storey have the outside on both sides, so the spaces no longer say which faces are near each other.
- **`open` joins the spaces on both sides of the wall.** The plan says that the wall's space becomes the outside. That is the same for an outer wall. For a wall between two spaces the first one in `spaces` stays. No op makes such a wall yet.
- **An opening counts as a full box** between its hole and its pane. So the op refuses a pane that stands in the empty hole of an opening without a pane, although the full check would accept it.

### What the plan left open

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

### What was tested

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

### Times

Windows from `layout.grid` on all walls, 2.5 m apart. Medians of 15 runs of the op alone.

| | Rectangle, 3 storeys | Rectangle, 30 | Courtyard, 3 | Courtyard, 30 |
|---|---|---|---|---|
| Openings | 30 | 300 | 78 | 780 |
| Faces | 166 | 1,651 | 418 | 4,171 |
| `face.openings` | 0.5 ms | 5.7 ms | 1.2 ms | 15 ms |
| `body.finish`, quick | 1.8 ms | 17 ms | 4.1 ms | 40 ms |
| `body.finish`, full | 12 ms | 121 ms | 33 ms | 337 ms |

All of them grow in step with the number of storeys.

### The share of ids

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

### For the later stages

- **Stage 4:**
  - Cut the openings before or after `roof.pitched`. A sloped roof doesn't get in the way of the walls below it, because an opening ends at least 2 cm below the wall's upper edge.
  - A gable isn't a rectangle, so it can't have openings.
  - The comparison with a sloped face, or with one that isn't convex, can refuse an opening that only passes near it. It never accepts one that meets it.
- **Stage 5:**
  - **Let the group give a prototype,** not a body.
  - **A bay that fits exactly can get lost on a turned wall.** Its length comes from rounded points, so a wall of 6 m can be a little shorter, and `layout.grid` then puts one window there instead of two. After `frame.fit` this can only happen to walls that aren't along an axis.
  - A door and windows can be in one table. `add_grid` in `tests/support/shape_openings.h` shows the nodes for it: `attr.join` brings the wall's corner and storey to the openings.
  - `layout.grid` puts openings at any distance, so a graph with free inputs has to expect that `face.openings` refuses some of them.
- **Tests:** `test_shape_openings_random --cases N SEED` runs more buildings, and `--case SEED` prints one of them. `test_shape_openings` has `--dump FOLDER`, `--times` and `--hashes`.

## Stage 4: pitched roofs

A graph can now put a gable, hip or shed roof on a building with a rectangular plan. Under it is a new room, the attic.

**Built in `shape/`:** `roof.cc` with the op `roof.pitched`, and the enum `roof_kind`. `add_shape_ops` adds both.

### What differs from the plan

- **`kind` isn't the first enum input of an op.** `inside` of `body.finish` came before it.
- **Ids come from the roof's point at each corner,** and so from the corner's key. The plan names only the eaves. The gables, the ends of the ridge and the attic needed a rule too ([shape.md](2026-12-24-simple-building/shape.md#ids-and-draw-keys)).

### What the plan left open

- **How the op finds the roof:** by the class `roof`, which exactly one face must have. It has to be level, with nothing above it. The walls may have any class.
- **"Already pitched"** means that the shape has any sloped face. So a second roof is found even if the graph has renamed the first one.
- **The new faces:**
  - One for each side of the roof, in the order of the corners. A gable roof has two slopes and two gables, a hip roof and a pyramid have four slopes, and a shed roof has one slope and three gables.
  - All have the storey and number of the highest storey, and the corner of the wall below. The front looks outside, the back into the attic.
  - Slopes have the material and thickness of the former roof, and gables those of the wall below.
- **The high side of a shed roof has the class `gable`,** although it is a rectangle. A filter for `wall` so finds the same walls before and after the op, and the order of the two ops doesn't matter. A graph that wants openings there asks for `gable` and the corner.
- **The former roof** keeps its id, draw key, material, thickness, storey and number. Only its class and its front change.
- **The draw keys** use the text in the column `corner` of the wall. If a graph changes that text, they change too.
- **Equal sides:** up to two steps of difference (0.24 mm) count as equal, and the ridge then runs along x. Both ends of a side can be rounded, so equal sides can differ by that much.
- **Which way a shed roof rises:** from the long side with the smaller y towards the larger y, or along x if the ridge runs along y.
- **An open highest storey** is allowed. The attic's floor then has the outside below it, and the attic stays a room.

### What was tested

Clang, RelWithDebInfo, on one machine. All 55 programs passed: the 29 `test_proc_*`, the 8 `test_shape_*`, the 15 of `test_dcc_proc*` that aren't labelled `long`, and the 3 checks. Together they took 19 s.

| Test | What it shows |
|---|---|
| `test_shape_roof` | Roofs against numbers worked out by hand, columns, ids and draw keys, every refusal with its text, the saved form, renaming, a placed building |
| `test_shape_roof_random` | Random buildings against the full check |
| `test_dcc_proc_shapes` | The op as a node type, and a document whose input sets the kind |

- **By hand,** all through the full check: the numbers of faces, points and rooms, the areas of slopes and gables, the volume of the attic, and the corners of the faces. Among them are both directions of the ridge, a pyramid, roofs at both limits of the height, and widths with an odd number of steps.
- **100 squares** whose sides end between two steps, turned and brought back by `frame.fit`: the ridge always runs along x, also where the sides were rounded differently.
- **Openings** up to 2 cm below the eaves, before and after the roof; an open highest storey; and openings in the high side of a shed roof, among them one without a pane and one that is too deep.
- **Ids:** another pitch, a storey on top, a basement, another size and another first corner in the list keep all ids.

**Random buildings:** 12,000 rectangles with one to four storeys. Some are nearly square and some very narrow, half are turned, the pitches go from 0.0001 to 1,000, and half have openings before the roof, half after it.

| | Buildings |
|---|---|
| Accepted, with 109,175 openings | 8,922 |
| Refused, an opening | 2,369 |
| Refused, too flat | 434 |
| Refused, not along the axes, as `frame.fit` was left out | 265 |
| Refused, too high | 10 |

- **Every accepted building passed the full check,** and none had a bent face. They are 2,957 gable, 2,973 hip and 2,992 shed roofs.
- The attic's volume agreed with a formula in all of them, except for the 246 with openings in the attic's own faces, where it isn't compared.

**Not tested:**
- Other compilers and the sanitizers, which are left to CI. `test_shape_roof_random` takes 2.4 s and has the label `san_slow`.
- How many of the refused openings the full check would have accepted. Stage 3 measured that without roofs.

### Times

The rectangle of stage 3 with its windows. Medians of the op alone.

| | 3 storeys | 30 storeys |
|---|---|---|
| `roof.pitched`, any kind | 0.3 ms | 3.0 ms |

The op copies the whole shape and looks through all its faces, so the time grows with the windows. Before `face.openings` it has less to copy.

### For stage 5

- **Two floors have the number of the highest storey:** its own and the attic's. Only the attic's floor has the attic in `front`.
- **`extrude` needs the parapet 0** in a graph with `roof.pitched`. For a flat roof with a parapet as another choice, use two `extrude` nodes and `switch.shape`.
- **For the block with a roof** as a level of detail, put `roof.pitched` before `face.openings`. The switch then takes the shape between the two.
- **Other plans than rectangles** make the op fail. A graph whose users choose the outline needs a switch around it.
- **Tests:** `test_shape_roof_random --cases N SEED` runs more buildings, and `--case SEED` prints one of them. `test_shape_roof` has `--dump FOLDER`, `--times` and `--hashes`.
