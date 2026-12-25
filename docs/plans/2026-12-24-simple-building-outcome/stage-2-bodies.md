# Plan 5, stage 2: shapes and bodies

Part of [the outcome](../2026-12-24-simple-building-outcome.md).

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

## What differs from the plan

- **Renaming a body** takes 8 ms for 811 faces, not 5 ms. It builds the complex again, and G1 doesn't need it.
- **`generator_table.h` keeps its guessed signatures** of `extrude`, `body.finish` and the others. The plan wants them removed, but the graphs of `test_dcc_proc_generators` use them, with bodies where the built ops have shapes.
  Stage 5 looked at this again, and [they stay](stage-5-proof.md#what-differs-from-the-plan).

## What the plan left open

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

## What was tested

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
- **Ids and draw keys:** one more storey on top, a basement, a moved corner and an added corner change only what [shape.md](../2026-12-24-simple-building/shape.md) says.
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

## For the later stages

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
