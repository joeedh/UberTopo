# Stage 3: joints

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28. How to use it: [procedural-placements.md](../../design/procedural-placements.md#joints-parts-that-turn-or-slide).

## What was built

- **`place.joint`** with the names, inputs and defaults of [ops.md](../2026-12-28-small-site/ops.md#placejoint). It attaches parts as `place.mate` does, and turns or slides them. It also works as a node of a document.
- **Five columns:** `mate`, `mate_value`, `mate_min`, `mate_max` and `mate_name`. A table has all of them or none, and only together with `attached_to`.
- **One function for the frame of an attached part,** `attached_frame()` in `proc/nodes/place/joint.h`. `place.mate`, `place.joint` and stage 4 use it.
- **The reader for hosts,** `read_assembly`, includes the joint when it compares two connectors, and reports values outside the limits, and loops.
- **Taking a joint out:** `place.mate`, `place.at`, `place.connectors` and `wire.span` do it. The error of `place.turn` names all nine columns that have to go.
- **Picture:** `C:/dev/artifacts/plan9-gate-joints_ubertopo_procedural_2026-12-28.png` shows a gate with two leaves and a fence, closed and open by 45 and 90 degrees. One node opens both leaves.

No old hash, id, draw key, kept text or op line changed. `all_ops.txt` has 2 new lines.

## What it proves

| Check | Result | Test |
|---|---|---|
| F5: an opened gate makes no body | All bodies are the same objects as before. Exactly 20 parts move: two leaves, and the pales and top rails attached to them. The other 46 parts stay | `test_dcc_proc_joint` |
| F6: the connectors meet | From −100 to 100 in steps of 20, turning and sliding, in all four combinations of mirrored and unmirrored parts and parents: at most 1e-12 m off | `test_proc_joint` |
| F6: where the end of a leaf is | From −180 to 180 degrees in steps of 5, also mirrored: at most 1e-11 m from what sine and cosine say | `test_proc_joint` |
| F7: faults in an assembly | A leaf that was moved or turned, another value, another kind, a value outside the limits, limits the wrong way round. Each is reported with the right rows and text | `test_proc_joint_reports` |
| F7: loops | A part attached to itself, loops in one, two and three tables, two loops in one table, and parts that hang on a loop | `test_proc_joint_reports` |
| Long chains | 100,000 parts in one chain, from the first row and from the last, and in one loop. Nothing calls itself, so the stack doesn't grow | `test_proc_joint_reports` |
| Fastened or placed anew | Such a part has no joint any more | `test_proc_joint`, `test_shape_wire` |
| Quarter turns | From −720 to 720 degrees: exact, and equal to the last bit after whole turns | `test_proc_joint` |
| A joint at 0 | The frames of `place.mate`, to the last bit | `test_proc_joint` |
| Limits | 14 cases, each with single numbers and with columns. 100 × 1.1 is allowed for a limit of 110 and becomes 110 | `test_proc_joint` |
| A document | An angle is edited, undone, redone, saved and loaded, with the same mesh. An angle outside the limits gives an error that names the joint | `test_dcc_proc_joint` |
| The same bits everywhere | A hash of frames that come from sine and cosine, which every compiler has to give | `test_proc_joint` |

## What differs from the plan

| Plan | Built | Why |
|---|---|---|
| `values`, `offsets`, `leasts` and `mosts` take whole numbers if that needs no new rule | They do | The ops that calculate with columns do so already. `offsets` of `place.mate` still takes only floats, because its errors shouldn't change |
| A loop is reported with the names of its parts | The text names up to eight, and the report has all rows | A loop can have 100,000 parts |
| Nothing about it | A part can be in several reports, for example outside its limits and away from its connector | Each has a different cure |

## For stage 4

- **`attached_frame()` and `check_joint()`** are there for `assembly.place`. `remove_attachment()` takes out all nine columns.
- **The loop check follows `attached_to` and not `connector_of`.** Take a post that `place.at` put on a connector of a gate leaf, with the leaf then attached to the post. No loop is reported, but `assembly.place` moves parts along both columns. So it needs a check of its own.

## Doubts about the inputs

They can't change after the op is in the kept text at the end of the plan.

- **The default limits, −180 and 180, also count for a slider,** where they mean metres. So a slider has no useful limits until someone sets them. The guide says so.
- **The parameter was called `kind`,** but that of `place.mate` is called `type`. It was renamed to `type` at the start of stage 4.

I recommend leaving the limits as they are.

## Times

Release, clang-cl, on one machine that also did other work.

| | Before | Now |
|---|---|---|
| `place.mate`, 100,000 parts | 69 to 70 ms | 69 to 70 ms |
| `place.joint`, 100,000 parts, one value or a column | – | 96 or 98 ms |
| `read_assembly`, 50,000 poles and 50,000 parts that were only placed | 28 ms | 31 ms |
| The same with attached parts | 38 ms | 34 ms |

- **The loop check grows evenly.** With 50,000 to 400,000 parts, `read_assembly` takes 0.51 to 0.63 µs for each part in one long chain or loop, and 0.14 to 0.19 µs without parents.

## Faults put in on purpose

Each was put in, built, tested and taken out again. A test noticed all 13.

| Fault | Found by |
|---|---|
| The angle turns the other way | `test_proc_joint` |
| No quarter turns are taken out before sine and cosine | `test_proc_joint` |
| −0 stays in the columns | `test_proc_joint` |
| A value slightly outside a limit is allowed but doesn't become the limit | `test_proc_joint` |
| `least` may be above `most` | `test_proc_joint`, `test_proc_joint_reports` |
| The columns of numbers are matched by place and not by id | `test_proc_joint`, `test_proc_mate` |
| `place.mate` leaves the columns of an earlier joint | `test_proc_joint` |
| `place.at` keeps the joint's columns | `test_proc_joint` |
| `wire.span` keeps `mate_name` | `test_shape_wire` |
| `read_assembly` ignores the joint's value | `test_proc_joint`, `test_proc_joint_reports` |
| Loops are only found within one table | `test_proc_joint`, `test_proc_joint_reports`, `test_proc_mate` |
| A chain that ends in one seen before counts as a loop | `test_proc_joint_reports` and `test_proc_mate`, which crash |
| What hangs on a loop counts as part of it | `test_proc_joint_reports`, which never ends |

## What wasn't checked

- **Tests that ran:** `test_proc_joint`, `test_proc_joint_reports`, `test_proc_mate`, `test_proc_assembly`, `test_proc_placements`, `test_proc_turn`, `test_proc_row_ops`, `test_proc_placement_proof`, `test_proc_kept_texts`, `test_shape_all_ops`, `test_shape_wire`, `test_dcc_proc_shapes` and `test_dcc_proc_joint`. Before the last change of formatting also `test_proc_assembly_type` and `test_proc_scale`. All with clang-cl in RelWithDebInfo.
- **Not run here:** all other tests, among them `test_proc_buildings` and `test_ground_level_proof`, which use `place.points`. Its turn about the z axis moved to another file. Also Debug, the sanitizers and other compilers. CI has them, and its result wasn't looked at.
- **A camera on two joints in a chain** belongs to stage 5, which builds the mast. The tests have joints with fastened parts behind them.
- **Drawing in forgedcc** belongs to stage 6.
