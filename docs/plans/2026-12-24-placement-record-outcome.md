# Procedural plan 4, the placement record: outcome

What was built of [plan 4](2026-12-24-placement-record.md), stage by stage: where it differs from the plan, what was measured, and what is open. **In progress:** stages 1 to 5 are done.

## Stage 1: frames

- **Built:** `nodes/frame.*`, the type `frame`, `frame.make`, `frame.split`, `column.frame`, `column.split_frame`, the cell type `Frame`, `attr.remove`, `column.has_ref`.
- **The ops on frames have a function of their own,** `add_frame_ops`. In `add_collection_ops` they would force every host with coredcc to name a payload type for frames now.
- **Turns that aren't quarter turns can have several forms.** One turn, reached in two ways, can then have two hashes. The plan says so too. Tests compare such turns through their matrices.

## Stage 2: parts

- **Built:** `TypeFns::parts`, `ReadContext`, and the counting in the cache and for `max_bytes`.
- **The estimate for the facade** is now 0.99 to 1.00 of the real size. Before it was 1.62 to 1.80. The plan had taken 1.29 for it, which belongs to a cache with 5 tables.
- **An unchanged run of the facade** with 1,000 walls takes 0.17 ms instead of 0.14 to 0.15.

## Stage 3: prototypes

- **Built:** `nodes/prototype.*`, the types `proto` and `connector`, `proto.make.TYPE`, `proto.entry`, `column.lookup`, `switch.proto`, the cell type `Prototype`, and the saved forms.
- **A third kind of part:** the levels and pairs of a content's ids, which several prototypes can share.
- **A content without ids** is stored with depth 0, so that one hash has one saved form.
- **Unchanged runs:** 2 ms for a table with 10,000 different prototypes, and 8 to 16 ms if ten more tables share its column. With 1,000 it is 0.14 and 0.6 ms.
  The [way out](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts) for more isn't built, because no generator up to plan 7 needs so many.

## Stage 4, first half

- **Built:** `nodes/placement.*` with the check of the agreed columns, and `place.set`, `place.at`, `place.connectors` and `place.move`. `add_placement_ops` adds them, apart from `add_collection_ops` like the ops on frames.
- **Left for the second half:** `place.mate`, `place.offset`, `place.turn` and the reader for hosts, with their tests. `read_placements` also works without an op's call, so the reader can use it.
- **Tests:** `test_proc_placements.cc`. It covers P4, and P3 for an assembly that was placed and not attached.

**What the plan left open**
- **`place.move` always writes `mirrored`,** also if nothing is mirrored. So the names of the columns don't depend on a flag's value.
- **`place.at` with `mirror` = false** sets an existing column `mirrored` to false. It adds none.
- **`place.set`:** the key is only in the draw key. The id comes from the node.
- **`connector_kind` may stand without the other two columns** of a connector. Only its type is checked.
- **Reserved names** are `scale`, `mate`, and all that start with `mate_` except `mate_connector` and `mate_offset`. Every op that reads placements refuses them.

**Times with 100,000 rows** (medians of 15; only the op named runs, and the cache has the rest)

| Op | In the op | The whole run |
|---|---|---|
| `place.at` | 38 ms | 242 ms |
| `place.connectors`, one by name | 103 ms | 362 ms |
| `place.connectors`, all three, so 300,000 new rows | 276 ms | 867 ms |
| `place.move` | 20 to 25 ms | 225 ms |
| `attr.join` of plan 3, on the same day | 0.4 ms | 262 ms |

- The plan expected up to 250 ms. `place.connectors` takes longer. The runner takes most of the time in every row, and plan 3 found that it [sorts ids](2026-12-23-evaluator-core-outcome/stage-8-proof.md#where-a-run-with-100000-rows-spends-its-time).

## Stage 4, second half

- **Built:** `place.mate` in `nodes/place_mate.cc`; `place.offset` and `place.turn` in `nodes/place_move.cc`, to which `place.move` went too; the reader for hosts, `read_assembly`, in `nodes/assembly.*`.
- **Tests:** `test_proc_mate.cc` (also P3 for an attached assembly), `test_proc_turn.cc` and `test_proc_assembly.cc`. 24 deliberate faults were tried by hand: a mirror flag ignored or applied twice, no inverse, an offset to the wrong side, rows matched by place, tolerances of zero or far too large, and others. At least one test failed for each.
- **The 1,000 moves of the reader's test** use the same formulas as `place.move` directly, and not 1,000 nodes.

**What the plan left open**
- **`place.mate`:** the enum is an unlinkable parameter called `type`. A parent that is among the items is refused also if `parents` doesn't have it. The error for a missing connector of the parent names both rows.
- **`offsets`, `by`, `heights` and `each`** may have values for rows that `items` doesn't have, like the column of `attr.set`. An int isn't taken for a float.
- **`place.offset` with neither input** gives back the same object. A second column of frames is an error even then.
- **The reader has five reasons:** a parent that is in no table, a missing connector and connectors that are apart for attached parts, and the last two again for placed parts. A row gets one reason only.
- **The reader's list** has a parent only for attached parts. It points into the tables, so the tables have to live as long as it does.
- **One id in two rows** is an error of the whole call, and the list is then empty. The same goes for a table that no op would take.

**Times with 100,000 rows** (medians, measured as in the first half)

| What | In the op | The whole run |
|---|---|---|
| `place.mate`, one offset | 82 ms | 480 ms |
| `place.mate`, `offsets` | 79 to 82 ms | 520 ms |
| `place.turn` with `by` | 20 ms | 220 ms |
| `place.turn` with `each` | 21 ms | 260 ms |
| `place.offset` | 11 to 12 ms | 250 ms |
| `read_assembly`, 50,000 poles and 50,000 placed parts | 32 to 38 ms | – |
| The same with attached parts, with none or all of them reported | 44 to 46 ms | – |

- `place.mate` takes about twice the 250 ms that the plan expected. Most of it is spent outside the op.

## Stage 5: test bodies and the bridge

- **Built:** `body.realize` and `test.stations` in `tests/support/proc/placement_ops.*`. `add_body_placements` there adds them to a table together with `proto.make.body` and the ops of stages 1 to 4 that a host adds itself.
- **G2 has the real signatures,** and `g2.graph.txt` and `g2.values.txt` are made again. No other file in `tests/data/proc` changed.
- **Tests:** `test_dcc_proc_placement.cc`. Three deliberate faults were tried by hand: loops of mirrored instances not turned round, the first prototype used for every row, and faces named by the inner id alone. The test failed for each.
- **CMake:** the lines of these tests are now in `tests/proc_tests.cmake` and `tests/dcc/proc_tests.cmake`. They are two files because the tests with coredcc have to come after the shared test library. The list of tests is the same as before, in the same order, plus the new one.

**What the plan left open**
- **A host names three more types:** `frame`, `proto` and `connector`. The enum `mate` needs no payload, because only a parameter has it.
- **Turns that aren't along the axes:** `body.realize` rounds nothing. A box in such a turn has sides that are no longer exactly flat, and then the op fails with `NonPlanarFace`.
  So the test uses a box for 8 turns along the axes and a body of triangles for other turns, and it checks the error. What the real op does is [open](2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid) and belongs to plan 5.
- **No rows** are an error of `body.realize`, because a test body can't be empty.

**What is different in G2**
- **`curve.stations` is in the root now, and `pole_line` gets the stations.** The heights in `ground` belong to the stations by their ids. If the stations were made inside the group, no column from outside could match them.
  The root lost its input `ground` for the same reason. A second recipe, `g2_recipe_on_ground`, makes the heights from the stations' numbers.
- **The material is a column of the instances.** No op makes a column with one text in every row, so the group `with_material` uses `random.pick` with a single choice.
- **The cross-arm has three connectors of the kind `insulator`,** and the group `array_linear` is gone.
- **It ran once,** with stand-ins for the ops that don't exist yet, with and without a ground. The placement ops gave the expected number of wires, 9 and 3 for 4 stations. This isn't a test in the repository.

## Open

- **A saved state can lack a pair without an error.** `check_book` accepts an id that was made complete at a group's border and whose pair is missing. The pairs aren't in the hash either, so two texts can have one hash.
  Plan 3's states have the same gap, and only a file that was changed by hand can show it.
