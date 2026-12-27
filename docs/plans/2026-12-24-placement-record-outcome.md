# Procedural plan 4, the placement record: outcome

- **Status:** all six stages are built, measured and documented (2026-12-24), and merged on 2026-12-24: [UberTopo#13](https://github.com/joeedh/UberTopo/pull/13).
- The plan is [2026-12-24-placement-record.md](2026-12-24-placement-record.md). [procedural-placements.md](../design/procedural-placements.md) says how to use what was built.

## Summary

**What was built,** all in `source/ubertopo/proc/nodes/`, without geometry and without coredcc:
- **Frames:** a position and a turn, exact for quarter turns, as a value and as a column.
- **Prototypes:** a finished part with named connectors, which is made once and placed many times. The ids inside stay as they are in every group.
- **Placements:** rows of a collection with agreed columns, and seven ops that place, attach, move, shift and turn parts.
- **A reader for hosts,** which lists the instances with their matrices and reports parts that no longer stand on their connectors.
- **A cache that counts shared parts once,** and two small ops, `attr.remove` and `column.has_ref`.
- **For the tests only:** `body.realize`, which copies instances into a test body, and `test.stations`.

**The stop rule's two measurements hold** ([stage 6](#stage-6-the-proof)):

| What | Limit | Measured |
|---|---|---|
| An unchanged run of the proof graph with 1,000 poles in each line | 1 ms | 0.10 to 0.17 ms |
| The cache's estimate against the measured size | 25% off | Within 1% |

No stage needed a change of the rule of levels, of the graph text's grammar, of an owner decision, or in coredcc or litestl. The files `fence.*` and `facade.*` are unchanged.

**What differs from the plan:**
- **Slower with 100,000 rows:** a whole run takes 225 to 563 ms for `place.connectors` and 298 to 308 ms for `place.mate`, where the plan expected up to 250 ms. More than half of it is spent outside the op.
  These times are [with the faster sorting of ids](#times-with-the-faster-sorting-of-ids).
- **More memory for instances that leave groups:** up to 45 MB for 100,000 rows that left three groups, not 30 MB.
- **The ops are added by three functions of their own,** and `place.*` is in three files instead of one.
- **G2 makes its stations in the root,** and not in the group for the line, so that heights of the ground can fit them.

**What is open:**
- Copies in a turn that isn't along the axes have faces that aren't exactly flat. What the real `body.realize` does then belongs to plan 5.
- More than about 1,000 different prototypes in one table make every run slower. The way out isn't built.
- A saved state can lack a pair without an error ([Open](#open)).
- G2 isn't run in a test, because most of its other ops don't exist yet.
- What the plan's later owners have to know is in the [tasklist](procedural-tasklist.md#from-plan-4).

**What CI has tested** (2026-12-24, 20:44 UTC):

| Commit | What it has | Result |
|---|---|---|
| `e40e7f2` | Stages 1 to 4 | The full tier passed in all 11 jobs: gcc, clang, clang-cl and MSVC, the three sanitizers, and coredcc's bridge among them |
| `ff12102` | Stage 5 | The push tier passed in all 11 jobs. The full tier had passed in 10 of 11 jobs, and the last one was still running |
| `bd3db58` | Stage 6, the proof | The push tier passed. The full tier hadn't started |

- **These are the commits as they were before the branch was rebased** onto `master` at `cfd72e4`. There were no conflicts. The commits have other hashes now.
- **Tested again after the rebase, on one machine:** all 27 `test_proc_*` and 12 `test_dcc_proc_*` that aren't labelled `long`, and both checks. They passed.
- **The times in the sections below** were measured before the rebase, without the faster sorting of ids ([UberTopo#12](https://github.com/joeedh/UberTopo/pull/12)). The new ones are [at the end of stage 6](#times-with-the-faster-sorting-of-ids).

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
- **A host names three more types:** `frame`, `proto` and `connector`. The enum `mate` needs no payload, because only a parameter has it. **Closed** (2026-12-24): `register_proc_graphs` registers the types itself.
- **Turns that aren't along the axes:** `body.realize` rounds nothing. A box in such a turn has sides that are no longer exactly flat, and then the op failed with `NonPlanarFace`.
  So the test used a box for 8 turns along the axes and a body of triangles for other turns, and it checked the error. Since 2026-12-27 the box is accepted in the other turns too, because the test's bodies have `double` numbers (DEC-031). What the real op does is [open](2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid) and belongs to plan 5.
- **No rows** are an error of `body.realize`, because a test body can't be empty.

**What is different in G2**
- **`curve.stations` is in the root now, and `pole_line` gets the stations.** The heights in `ground` belong to the stations by their ids. If the stations were made inside the group, no column from outside could match them.
  The root lost its input `ground` for the same reason. A second recipe, `g2_recipe_on_ground`, makes the heights from the stations' numbers.
- **The material is a column of the instances.** No op makes a column with one text in every row, so the group `with_material` uses `random.pick` with a single choice.
- **The cross-arm has three connectors of the kind `insulator`,** and the group `array_linear` is gone.
- **It ran once,** with stand-ins for the ops that don't exist yet, with and without a ground. The placement ops gave the expected number of wires, 9 and 3 for 4 stations. This isn't a test in the repository.

## Stage 6: the proof

- **The stop rule holds.** An unchanged run of the proof graph with 1,000 poles takes 0.10 to 0.17 ms (the limit is 1 ms), and the cache's estimate is within 1% of the measured size (the limit is 25%).
- **Every number of [proof.md](2026-12-24-placement-record/proof.md) comes out bit for bit,** with and without coredcc, and both programs give the hashes of `placement.expected.txt`.
- **Built:** the graph is in `tests/dcc/proc_placement_proof.h`, and its checks are in `tests/support/proc_placement_proof.h`. `test_dcc_proc_placement` makes it in a document and writes the files with `--write DIR`.
  `test_proc_placement_proof` runs the files without coredcc.
- **Faults:** the first eight of the plan's table and one more (every part on the wrong parent) were tried in `place.mate`. `test_proc_placement_proof` alone failed for each, and the wrong positions were those of the plan.
  Four of them were counted: 24 wrong ends of wires without the mate and without the half turn, 8 without both mirrored flags and without the parent's.
  With the wrong parents the run stops in `body.realize`, because insulators touch each other. The plan's three faults in the graph itself weren't tried.

**What the plan left open**
- **The checks don't depend on which poles are picked.** They take each pole's height from its body and compare it with 8 and 10. So the same table is also checked for the seeds 0 to 9. The files have the seed 1, which picks both types.
- **The directions of the frames** aren't in the plan's tables. They were added by hand: the x direction of a pole and of its arm, with z up everywhere.
- **The root has nine outputs:** the four tables of each line, and the body.
- **The taller pole** has 8.5 m instead of 8.
- **The body is also checked** by its 128 corners and its volume, so a face that is turned inside out is noticed.

**Measurements** (medians, `--times` and `--bytes` of `test_proc_placement_proof`). "Poles" are those of each of the two lines. The body is a test op that makes and merges 4 boxes for each pole, so the times are also given without it.

| What | Expected | Measured |
|---|---|---|
| First run, 4 poles | – | 6.6 to 6.9 ms, without the body 2.6 to 2.7 ms |
| First run, 1,000 poles | Some hundred ms | 710 to 716 ms, without the body 211 to 215 ms |
| Nothing changed, 4 poles | – | 0.17 ms |
| Nothing changed, 1,000 poles | Under 1 ms (stop rule) | 0.10 to 0.17 ms, no op runs |
| One pole type taller, 1,000 poles | Only the ops from the prototype on | 657 to 702 ms, without the body 197 to 202 ms. 49 of 71 ops run, without the body 44 of 66 |
| `max_bytes`, estimate, litestl's count, 4 poles | Within 25% (stop rule) | 0.683, 0.681 and 0.682 MB |
| The same, 1,000 poles | Within 25% (stop rule) | 37.75, 37.75 and 37.78 MB; without the body 10.20, 10.20 and 10.20 MB |
| Bytes for each instance | About 180 in its group, and 60 more for each group it left | 119 to 207, and 28 to 120 more; the next table |
| The line at three depths, prototypes made inside | Three times the bodies | 8 bodies instead of 4: 3 arms, 3 insulators and the 2 poles, which are passed in. 191 ms with 1,000 poles |
| The line at three depths, prototypes passed in | Once the bodies | 4 bodies, 188 ms with 1,000 poles. At one depth it takes 52 to 54 ms in both ways |

**Bytes for each row of a table,** measured by freeing the table alone:

| Rows | Table | In its group | After 1 group | After 2 | After 3 |
|---|---|---|---|---|---|
| 1,000 | poles | 179 | 221 | 274 | 322 |
| 1,000 | arms | 201 | 296 | 416 | 523 |
| 1,000 | insulators | 207 | 271 | 350 | 422 |
| 10,000 | poles | 124 | 173 | 233 | 288 |
| 10,000 | arms | 169 | 278 | 332 | 414 |
| 10,000 | insulators | 176 | 248 | 339 | 421 |
| 100,000 | poles | 119 | 174 | 202 | 243 |
| 100,000 | arms | 165 | 248 | 352 | 445 |
| 100,000 | insulators | 172 | 255 | 297 | 359 |

- **Leaving a group** costs a pair of ids for each different id that the table names. That is about 50 bytes with the spare room of the lists. A pole names itself, an arm also its pole, and two insulators share an arm.
  So 100,000 arms that left three groups take 45 MB, and not the 30 MB of claim 20.
- **Taller poles take nearly as long as a first run.** The poles' prototypes are a column of their table, so every op that gets this table runs again, also those that read another column. The stations and the picks don't run again.
- **Passing the prototypes in** saves bodies, but no time with 1,000 poles, because a box is quick to make. With 4 poles it takes 2.1 instead of 3.0 ms.
- **Which part of a run sorts ids** wasn't measured directly, but the next table shows what faster sorting saves.

### Times with the faster sorting of ids

[UberTopo#12](https://github.com/joeedh/UberTopo/pull/12) sorts the ids of a value once, and faster. The branch was rebased onto it, and the times were measured again on the same machine, one series each.

| 100,000 rows, the whole run | Before | After |
|---|---|---|
| `place.at` | 242 ms | 145 ms |
| `place.connectors`, one name | 362 ms | 225 ms |
| `place.connectors`, all three | 867 ms | 563 ms |
| `place.move` | 225 ms | 108 to 113 ms |
| `place.mate` | 480 to 520 ms | 298 to 308 ms |
| `place.turn` | 220 to 260 ms | 111 to 135 ms |
| `place.offset` | 250 ms | 127 to 130 ms |

| The proof graph, 1,000 poles in each line | Before | After |
|---|---|---|
| First run | 688 to 716 ms | 592 ms |
| First run, without the body | 200 to 215 ms | 138 ms |
| One pole type taller | 657 to 710 ms | 571 ms |
| One pole type taller, without the body | 197 to 219 ms | 133 ms |
| Nothing changed | 0.10 to 0.17 ms | 0.17 ms |

The times inside the ops are nearly the same as before.

## Open

- **A saved state can lack a pair without an error.** `check_book` accepts an id that was made complete at a group's border and whose pair is missing. The pairs aren't in the hash either, so two texts can have one hash.
  Plan 3's states have the same gap, and only a file that was changed by hand can show it.
