# Plan 6, stage 4: joining placed parts into one body

Part of [the outcome](../2026-12-24-barriers-and-power-lines-outcome.md).

**Built:**

| Files | What they have |
|---|---|
| `proc/nodes/assembly.*` | The type `assembly`, a list of named tables of placed parts, with `assembly.add` and `switch.assembly`. `add_assembly_ops` adds them to a table |
| `shape/realize.*` | `body.realize`, and `add_realize_ops` |
| `shape/placed_part.*` | A part at its place on the grid, and which parts form a group |
| `shape/join_parts.*` | One group joined by a union |

- **The tables of existing hosts stay as they are,** because each host calls the two functions itself.
- **`shape/` now links `csg/`.**
- **Nothing changed in `dcc/proc/`, in `csg/` or in the evaluator.** The bridge has the new ops as node types with nothing of its own.

## What differs from the plan

- **Being inside is tested with one point for each connected piece of a part,** not with one point for the whole part. A part can have pieces that are far from each other.
- **A part inside an empty room of another part is in its group too.** Any bounded space counts, not only solid ones.
- **Ids of a joined group:** only the names of the union go through `make_id()`. Regions get one more rule, see [below](#ids).
- **The check is made by group,** not on the whole result, see [Validity](#validity).

## How parts are joined

- **The first part keeps all it has.** A steel arm on a wooden pole keeps its steel, and the pole its wood. The pole cuts the arm in two, so the result has 6 solid regions. If the arm comes first, it stays whole and goes through the pole, and there are 5.
- **The face between two parts** has the class and the material of the first one.
- **Solid wins over empty.** Among solid parts, and among empty ones, the first wins.
- **A later part that lies wholly inside an earlier solid one is gone.** In an empty room of a hollow part it stays.
- **A sheet gives way to a solid,** in both orders. This holds where it goes through the solid and where it lies on a face. A fence sheet of 10 m loses 0.4 m to five posts.
- **A closed gap** between the parts of one group is an empty region of its own. A part in it that touches nothing is another group, and its outside is that gap. If gaps lie inside each other, the innermost one counts.
- **Unknown occupancy stays unknown.**

## Ids

| Case | What happens |
|---|---|
| A copied pole is added or moved | The ids of all others stay |
| The arm of a joined pole moves by 1 cm | All 48 faces, 60 points and 3 spaces keep their ids |
| A cap joins the group | All elements that were there keep their ids and draw keys |
| A part that stood alone gets a neighbour that touches it | All of its ids change, because they then come from the union |
| Another op node, or a group that is renamed | Other ids, as for every op |

- **Two pieces of one space can have the same name in the union's result.** That happens if one face lies between them and is the smallest around both, for example a sheet that divides a room. `body.realize` then gives the second piece an id from the face and its side. Ids of closed gaps are made in the same way
  ([debugging entry](../../debugging/topology.md#two-regions-of-a-booleans-result-have-the-same-hint)).
- **Draw keys** come from the table's name, the instance's draw key and the face's draw key, never from ids. Two rows of one table with equal draw keys give faces with equal ones, which the graph's author has to avoid.

## Validity

- **Joined groups:** the union checks its operands and its result with the full check. If rounding has made the result invalid, the union repairs it. Rounding should keep points within the boxes of the faces, so that a repaired group can't reach another one. That is reasoned. The random test agrees.
- **Copied parts:** a part that is only shifted, mirrored or turned by quarters is as valid as its body, so each body is checked once. A part with another turn is checked at its place.
- **Checking the whole result instead took too long:** 1,000 copied poles took 18 s, and 14 s of that was the check. Faces of different groups don't touch, so nothing is lost. The random test checks every whole result all the same.

## What it refuses

| Reason | How it was reached |
|---|---|
| A prototype that isn't a body | By hand |
| A body with wires, also if it has faces | By hand |
| A point beyond ±8,192 m | By hand |
| The column `material` isn't of the type string | By hand |
| Two parts have a user column with different types | By hand |
| A part is no valid body at its place after rounding, such as a plate one step thick that is turned freely | By hand |
| A union that fails | Not reached |
| More points and faces than there are ids for one node | Not reached |

The message names the table and the row of each part that is to blame.

## What was tested

Clang, RelWithDebInfo, on one machine.

| Test | What it shows |
|---|---|
| `test_proc_assembly_type` | The type and `assembly.add`: refusals, saved form, renaming, sizes |
| `test_shape_realize` | By hand: all cases above, mirrored and turned parts, user columns, tables without rows, one part alone, results used as prototypes again, saved form, fixed hashes |
| `test_shape_realize_random` | Random placements, see below. 80 scenes of each kind by default |
| `test_dcc_proc_shapes` | The ops as node types. A document has two poles, and a switch adds caps that are joined to them, with undo |

- **The random scenes** have one to three tables of 14 kinds of parts: boxes, swept and turned parts, sheets, a hollow box, thin boards and discs. Parts are near and far, turned by quarters or freely, and some are mirrored. One scene in ten is up to 8,000 m from the origin. Other scenes have only boxes, some with six
  boards around a cube.
- **What is compared:** the groups with a search through all pairs, which finds points inside with solid angles; the volumes of parts that stand apart; random points; and for boxes the volume of each piece and each gap with cells.

**Larger runs, done once by hand:**

| Scenes | Bodies | Parts | With joined parts | With empty spaces | Refused |
|---|---|---|---|---|---|
| All kinds | 2,500 of 2,500 | 12,269 | 889 | 1,196 | 0 |
| Boxes | 3,000 of 3,000 | 26,278 | 2,314 | 616 | 0 |

- **An earlier run of 3,000 scenes of all kinds found two mistakes in the op.** It refused 19 scenes. In at least 8 of them two regions had one id. In one, a pole and a board, rounding made the union's result invalid, because the op had turned off the union's check, and the repair with it. Both are corrected, and all 9 scenes give valid bodies now. The run in the table has 2,500 of the 3,000 scenes again.
- **The run with boxes in the table was made before these corrections.** On the final code, 1,500 other scenes of each kind (`test_shape_realize_random 1500 700001`) gave 3,000 valid bodies of 20,339 parts, and none was refused.
- **After the larger run** two kinds of parts were changed from empty to solid in the test.

**Not tested:**
- Other compilers and the sanitizers, which are left to CI.
- Threads. The op uses one, so their number can't matter.
- Whether a union that fails is reported well, as no scene reached it.

## Times

One thread. A pole has five parts and 294 faces after joining.

| What | Time | Memory of the results |
|---|---|---|
| One pole joined. The plan's limit is 150 ms | 55 to 68 ms | – |
| The same, and 10 copies of it | 0.13 s | 2.2 MB |
| 100 copies | 0.49 s | 15 MB |
| 1,000 copies, 294,000 faces | 5.7 s | 146 MB |
| 100 poles, each joined from its parts in one call | 6.7 s | 15 MB |
| Finding the groups of 5,000 poles that stand 5 m apart | 0.9 ms | – |
| The same, 0.2 m apart, all in one group | 94 ms | – |

- **What grows:** the time for copies grows a little faster than their number, 4.2 ms for each of 100 poles and 5.6 ms for each of 1,000. About 4.5 s of the 1,000 copies' time is `build_body`, which makes the whole result in one go.
- **100 poles joined in one call** take 67 ms each, as much as one pole alone. So it is much faster to join one pole and to place that.

## For stage 5

- **Join a pole in its own space, make it a prototype, and place it.** In its own space most turns are quarter turns, so parts that touch stay together exactly.
- **`body.finish` gives empty bodies unless `inside` says solid.** Poles, arms and posts need `solid`, or they are rooms in the result.
- **Wires can't go into `body.realize`.** They stay instances.
- **Order the tables by priority:** what is whole comes first.
- **1,000 poles in one body** take 5.7 s. G2 gives instances, so it doesn't need that.
- **Pictures:** `test_shape_realize --dump DIR` writes a joined pole, one with a steel arm, a fence and a mirrored pair as JSON.
