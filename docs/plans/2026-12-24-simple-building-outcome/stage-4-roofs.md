# Plan 5, stage 4: pitched roofs

Part of [the outcome](../2026-12-24-simple-building-outcome.md).

A graph can now put a gable, hip or shed roof on a building with a rectangular plan. Under it is a new room, the attic.

**Built in `shape/`:** `roof.cc` with the op `roof.pitched`, and the enum `roof_kind`. `add_shape_ops` adds both.

## What differs from the plan

- **`kind` isn't the first enum input of an op.** `inside` of `body.finish` came before it.
- **Ids come from the roof's point at each corner,** and so from the corner's key. The plan names only the eaves. The gables, the ends of the ridge and the attic needed a rule too ([shape.md](../2026-12-24-simple-building/shape.md#ids-and-draw-keys)).

## What the plan left open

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

## What was tested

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

## Times

The rectangle of stage 3 with its windows. Medians of the op alone.

| | 3 storeys | 30 storeys |
|---|---|---|
| `roof.pitched`, any kind | 0.3 ms | 3.0 ms |

The op copies the whole shape and looks through all its faces, so the time grows with the windows. Before `face.openings` it has less to copy.

## For stage 5

- **Two floors have the number of the highest storey:** its own and the attic's. Only the attic's floor has the attic in `front`.
- **`extrude` needs the parapet 0** in a graph with `roof.pitched`. For a flat roof with a parapet as another choice, use two `extrude` nodes and `switch.shape`.
- **For the block with a roof** as a level of detail, put `roof.pitched` before `face.openings`. The switch then takes the shape between the two.
- **Other plans than rectangles** make the op fail. A graph whose users choose the outline needs a switch around it.
- **Tests:** `test_shape_roof_random --cases N SEED` runs more buildings, and `--case SEED` prints one of them. `test_shape_roof` has `--dump FOLDER`, `--times` and `--hashes`.
