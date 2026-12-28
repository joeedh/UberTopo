# Stage 4: copies of an assembly, each with its own pose

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28. How to use it: [procedural-assembly-copies.md](../../design/procedural-assembly-copies.md).

## What was built

- **`assembly.place`** with the inputs of [ops.md](../2026-12-28-small-site/ops.md#assemblyplace) and [poses.md](../2026-12-28-small-site/poses.md). It copies all tables of an assembly to each frame.
- **The list type `pose`** with `joint`, `column`, `times` = 1 and `plus` = 0, and the op `pose.add`. The value of a joint is number × `times` + `plus`, with two roundings.
- **The column `copy_of`,** which leads from each part to the row of its copy's frame.
- **A loop check of its own,** along `attached_to` and `connector_of`. It runs only if the list has entries.
- **The parameter `kind` of `place.joint` is now called `type`,** as in `place.mate`.
- **Code:** `proc/nodes/place/assembly_place.cc` and `assembly_pose.*`. A document needed no code: the socket `proc.pose` comes from the table of ops.
- **Picture:** `C:/dev/artifacts/plan9-masts_ubertopo_procedural_2026-12-28.png` shows 12 masts that were put together once, each with its camera in another direction.

No old hash, id, draw key, kept text or op line changed, except for the parameter's new name, which is in no kept text. `all_ops.txt` has 3 new lines.

## What it proves

| Check | Result | Test |
|---|---|---|
| F8: a copy equals an original made in its pose | 765 copies of 300 random assemblies: equal to the last bit. 2,208 parts moved, 1,015 of them mirrored | `test_proc_poses` |
| The same after parts were moved or turned away | 765 copies: at most 4.55e-13 m apart, and 1.25e-15 in a direction | `test_proc_poses` |
| The same bits everywhere | A hash for each half, which every compiler has to give | `test_proc_poses` |
| F8: refs, ids, draw keys | Refs between three tables lead to the same copy. Other refs stay. Ids and draw keys don't depend on the pose | `test_proc_assembly_place` |
| 12 masts, 5 gates, one name on several joints | Right directions, equal opening of both leaves | `test_proc_poses` |
| Rounding, `plus`, limits | A value at most 1e-9 outside becomes the limit. The others are errors that name the copy | `test_proc_poses`, `test_proc_assembly_place` |
| One changed angle | 4 ops run, no body is made, and 3 parts of one copy move | `test_proc_assembly_place` |
| Copies of copies, feedback, entries from `pose.add` | As planned | `test_proc_assembly_place` |
| Errors | All of them, and those about names, columns and parents also without frames | `test_proc_assembly_place` |
| Loops and long chains | Loops in and between tables, also through parts that were only placed. A chain of 20,000 parts | `test_proc_assembly_place` |
| Wires and joined bodies | Inside the assembly they keep the original's pose. A body joined after the copying equals one made directly | `test_shape_assembly_place` |
| A document | The list is edited, undone, redone, saved and loaded. Wrong entries give their errors | `test_dcc_proc_poses` |
| Clicks | A ray at a lens, a camera and a pole of each of 12 posed masts gives the part, and `copy_of` gives the mast. The lenses are drawn in the mesh, and also as copies. 1,500 random picks agree with rays | `test_dcc_proc_poses` |

## What differs from the plan

| Plan | Built | Why |
|---|---|---|
| Wires "have to come after `assembly.place`" | A joined body can. **A wire can't,** because no op gives a table back out of an assembly, and `wire.span` needs one. The test uses an op that only tests have | The plan overlooked it. The guide has the way round: place the parts themselves, span the wires, then make the assembly |
| The texts of some errors | Reworded, for example `in the copy "m4" the joint "pan" has the value 181` | Easier to read. [poses.md](../2026-12-28-small-site/poses.md#4-the-errors) has the new texts |
| Nothing about it | A column `copy_of` that the table has already is replaced | A copy of a copy needs it |
| Nothing about it | The other columns of the frames aren't copied to the parts | `copy_of` leads to them, and names could collide |

## Doubts

- **No op gives a table back out of an assembly.** I recommend an op such as `assembly.table(parts, name) → items`. It would allow wires between posed masts, and `filter` or `attr.join` after the copying. It can be added at any time without changing `assembly.place`. The site of plan 9 doesn't need it.
- **A ref in a user's own column** can name a row outside the assembly that has the same id as a part. Then it leads to the part of the copy. This only happens if one table is used inside and outside.
- **The inputs, fields and defaults** were read once more. I found nothing that should change.

## Times

Release, clang-cl, on one machine that also did other work. A mast has 4 parts and 2 joints.

| | In the op | Whole run |
|---|---|---|
| 300 masts, no poses | 1.2 ms | 1.5 ms |
| 300 masts, each with its own (goal 5 ms, stop above 20 ms) | 1.5 ms | 1.8 ms |
| 10,000 masts, no poses | 37 ms | 44 ms |
| 10,000 masts, each with its own | 50 ms | 56 ms |

To repeat it: `test_proc_assembly_place --measure`. The 300 lamps of the plan have half as many parts as 300 masts and weren't measured by themselves.

## Faults put in on purpose

Each was put in, built, tested and taken out again. A test noticed 12 of 13.

| Fault | Found by |
|---|---|
| Refs lead to the parts of the first copy | `test_proc_assembly_place`, `test_proc_poses` |
| `copy_of` leads to a part | `test_proc_assembly_place` |
| The draw key comes from the id of the frame's row | `test_proc_assembly_place` |
| The id of a part comes from the copy's number and not from its row | `test_proc_assembly_place` |
| A joint table without rows isn't considered | `test_proc_assembly_place` |
| Times and plus with one rounding | `test_proc_poses` |
| The shift after attaching is lost | `test_proc_poses` |
| A mirrored copy isn't mirrored | Both |
| Parts that were only placed don't follow | Both |
| What stands on a posed part stays | Both |
| `mate_value` of the original is written | Both |
| The joint stands on the original's parent | Both |
| The value of the copy before stays | None. The line that was taken out did nothing, so it is gone now |

## What wasn't checked

- **Tests that ran:** the four above, `test_proc_joint`, `test_proc_joint_reports`, `test_dcc_proc_joint`, `test_shape_all_ops`, `test_dcc_proc_shapes` and `test_proc_kept_texts`. All with clang-cl in RelWithDebInfo.
- **Not run here:** all other tests, Debug, the sanitizers and other compilers. CI has them, and its result wasn't looked at. So nobody has seen yet whether gcc and MSVC give the two hashes.
- **Drawing in forgedcc** belongs to stage 6.
