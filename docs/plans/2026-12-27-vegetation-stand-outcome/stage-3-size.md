# Plan 8, stage 3: a size for each instance, in `proc/`

## Result

- The column `scale` is one of the agreed columns of placements. Sizes from 0.01 to 100 are allowed, and without the column every size is 1.
- No committed hash, id, draw key or kept text changed, so the plan's stop rules don't apply. Nothing in coredcc, litestl or the graph text's grammar changed.
- **Drawing and joining refuse sizes other than 1 for now,** with the row and its size in the error. Stage 4 takes that out.
- How to use it: [Size](../../design/procedural-placements.md#size) in the guide.

## What is built

| File, in `source/ubertopo/` | What changed |
|---|---|
| `proc/nodes/place/placement.*` | The column and its check. `placement_matrix` has the size as an argument without a default. New: `own_connector`, a connector in the part's own space with its size, and `with_gap` |
| `proc/nodes/place/place_mate.cc` | Places both connectors with the sizes of their parts. The gap comes after the size and stays in metres |
| `proc/nodes/place/assembly.*` | `AssemblyInstance::scale`, also in `matrix()`. The check for connectors that are apart uses the formula of `place.mate` |
| `shape/wire/wire.cc` | `wire.span` leaves the column out |
| `shape/draw/placed_mesh.cc`, `shape/join/realize.cc` | The refusal for now, through `has_no_sizes` |
| `tests/test_proc_scale.cc` | The new test, 0.5 s |

- **`frame_on` and `connector_frame` differ now.** `frame_on` is for lengths in metres, as in `place.turn`. `connector_frame` applies the size first.
- **`place.at`, `place.connectors`, `place.move`, `place.offset` and `place.turn`** needed no change: the first keeps all columns that it doesn't write, the second makes a new table, and the others only replace frames.

## What differs from the plan

| Difference | Why |
|---|---|
| Drawing and `body.realize` refuse other sizes until stage 4 | They would give wrong areas, normals and thicknesses without a word |
| `wire.span` drops the column | It copies the columns of the pairs. A pair with a size would have given it to the wire, whose ends are already in the right places |

- **`attr.join`** needed no change. Without a prefix it refuses a name that both tables have. With one, `pole_scale` is an ordinary column that says nothing about the size of the lamp.
- **The saved form** of a table keeps the column like any other. A size that isn't allowed can be in it, and the first op that reads placements refuses it.

## Tests

- **By hand:** points multiplied by the sizes 0.01, 0.5, 1, 2 and 100, mirrored or not. For `place.mate` all 25 pairs of sizes, with each side mirrored or not and the gaps 0, 0.75 and −0.3 m.
- Two levels of attached parts, a shift in `place.turn`, and a size that is changed after attaching.
- 60 random graphs in which the order of the ops differs.
- A column of ones gives the same frames, points and draw keys as no column. Ids aren't compared, because the graph with the column has more nodes, and ids come from the nodes.
- **Ran and passed,** Release with clang-cl, about 65 s together: `test_proc_` `scale`, `placements`, `mate`, `turn`, `assembly`, `assembly_type`, `stand_graphs`, `placement_proof`, `kept_texts`, `barriers_proof`, `building_proof`; `test_shape_` `wire`, `wire_kept`, `wire_list`, `realize`, `realize_random`, `placed_mesh`, `body_kinds`, `all_ops`; `test_dcc_proc_` `placement`, `generated_copies`, `generated_copy_picks`.

**Times** with 100,000 rows, without a column `scale`, measured once. The numbers of plan 4 are from an earlier day.

| What | Now, in the op | Plan 4 |
|---|---|---|
| `place.mate` | 69 to 71 ms | 79 to 82 ms |
| `place.turn` | 18 to 20 ms | 20 to 21 ms |
| `read_assembly`, 50,000 poles and as many placed parts | 30 ms | 32 to 38 ms |

## Faults put in on purpose

Each made at least one test fail, and was taken out again.

| Fault | Found by |
|---|---|
| A connector's position doesn't grow | `test_proc_scale` |
| The gap grows with the parent | `test_proc_scale` |
| The shift of `place.turn` grows | `test_proc_scale` |
| The check of assemblies ignores the parent's size | `test_proc_scale` |
| `AssemblyInstance` has no size | `test_proc_scale` |
| `place.connectors` keeps the size | `test_proc_scale` |
| 0.01 itself is refused | `test_proc_scale` |
| There is no upper limit | `test_proc_scale` |
| The matrix multiplies the position too | `test_proc_scale` |
| The matrix leaves z as it is | `test_proc_scale` |
| `place.mate` ignores the part's size | `test_proc_scale` |
| It ignores it only for mirrored parts | `test_proc_scale` |
| `place.mate` drops the column | `test_proc_scale` |
| Wires keep the size of the pairs | `test_shape_wire` |
| Other sizes are drawn and joined | `test_shape_placed_mesh`, `test_shape_realize` |

## For stage 4

**To repair,** in `source/ubertopo/shape/`. The line numbers are those of this stage's commit.

| Where | What is wrong with a size other than 1 |
|---|---|
| `draw/placed_faces.cc:191` | The area of a flat face ignores the size |
| `draw/placed_faces.cc:192` | The normal of a flat face gets the size as its length |
| `draw/placed_faces.cc:154` | The area of a face with triangles ignores the size if its body is drawn as a copy |
| `draw/placed_faces.cc:181` | The thickness ignores the size. `dcc/proc/generated_faces.cc` shows all these to users |
| `join/realize.cc:498` | `body.realize` copies the thickness without the size |
| `draw/body_copies.cc:62` | The comment says that a body reaches at most 2 km. With a size of 100 it can reach 200 km |
| `draw/body_kinds.cc:44` | The limit of 2 km for exact copies is checked in the prototype's own space, without the size |

**To take out:** `has_no_sizes` (`proc/nodes/place/placement.h:117`), its uses in `draw/placed_mesh.cc:36` and `join/realize.cc:155`, and the checks marked `CLAUDENOTE` in `test_shape_placed_mesh.cc` and `test_shape_realize.cc`.

**Looks right from reading, but needs a test:**

- `join/placed_part.cc:133`, `place_part`: it takes the matrix with the size and rounds each point of a resized part, as it does for a part with a free turn.
- `draw/tessellated_body.cc`: `turn_normal` makes normals one unit long.
- `wire/wire_list.cc:102` and `:128`: a wire's thickness and sag grow with a size that is set on the wire itself.
- `dcc/proc/generated_picking.cc:58` and `:97`, and `dcc/proc/generated_wires.cc:158`: picking uses the whole matrix. Whether coredcc's `RegionQuery::placed` and its distances are right with a size wasn't tried.

**Nothing to do:** `gen/terrain/terrain_ops.cc`, `shape/path/stations.cc` and `shape/faces/` read only the positions or frames of rows.

## What wasn't checked

- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those.
- `test_shape_wire_random` and `test_terrain_ops` were built but not run. The rest of UberTopo's tests wasn't built.
- Anything in forgedcc. Its sources, tests and kits don't call the functions that changed.
- Times with a column `scale`.
