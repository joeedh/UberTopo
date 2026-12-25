# Plan 5, stage 5: the proof

Part of [the outcome](../2026-12-24-simple-building-outcome.md). The graphs and what they have to show are in [proof.md](../2026-12-24-simple-building/proof.md).

A graph now makes a whole building, from its outline to a placed body. It is made as a document, written as text, and gives the same building from that text without coredcc.

## What was built

| Files in `source/ubertopo/tests/` | What they have |
|---|---|
| `dcc/proc_building_proof.h` | Both graphs, made node by node in a document |
| `dcc/test_dcc_proc_building.cc` | The documents against the texts, and edits of the documents with undo. `--write DIR` writes the texts |
| `data/proc/building.*`, `data/proc/house.*` | The texts, their values, and the hashes that the results must have |
| `support/proc_building_proof.h` | The table with only the ops of the product, the numbers of the inputs, and functions that read a finished building |
| `test_proc_building_proof.cc` | P1 to P8 without coredcc, wrong inputs, the estimate for the cache |
| `data/proc/kept/`, `test_proc_kept_texts.cc` | The texts that every later version has to read (PD-017) |

**The two graphs:**

| | `building` | `house` |
|---|---|---|
| Plan | An L of 12 × 11 m, turned by about 19° in the world | A rectangle of 11 × 7.5 m, placed by a frame |
| Storeys | 3, the lowest one higher than the others | 2 of equal height |
| Roof | Flat, with a parapet | `roof.pitched`. The kind is an input |
| Openings | Windows of two kinds, chosen at random, and a door at a corner that an input names | Windows of one kind |
| Levels of detail | Block, or block with openings | Block, block with a roof, or both with openings |
| Inputs of the group | 24 | 12 |
| Faces | 223, of them 28 windows, 10 tall windows and 1 door | 115, of them 20 windows |

[procedural-buildings.md](../../design/procedural-buildings.md) explains the order of the nodes, for people who build such graphs.

## The proofs

All are in `test_proc_building_proof`, one function for each. All passed.

| # | Result |
|---|---|
| P1 | The texts give the bodies and hashes that the documents give. `test_dcc_proc_building` compares the texts of its documents with the files. The hash of each body is a constant in the test |
| P2 | From 1 to 2, 3 to 4 and 7 to 8 storeys: every face stays as it is, with its id, windows and room, except for the roof and the 6 faces of the parapet. Nothing else appears in the lower storeys |
| P3 | With spacings of 1.9 m and 4 m instead of 2.5 m: all 28 walls, floors, roof and parapets keep their id and outline, and the rooms on both sides keep theirs. The door doesn't change |
| P4 | All faces of the block are there with the same ids once it has openings. The same goes for the walls and floors of the house in its three levels, with each of the three kinds of roof |
| P5 | One empty region for each storey, with 1 and 3 storeys. If the windows of a storey have no panes, its region is the outside, and the others stay rooms |
| P6 | 39 holes. Each has 4 reveals, and one pane of the same size 0.15 m behind it. With an open storey its 14 holes have no pane |
| P7 | The group stands in the root and once more inside another group. For three seeds both give the same windows, and share no id |
| P8 | Both bodies pass the full check. A box taken away from the building, and a box added to it, both give a valid body |

**After the Boolean,** each face that comes from the building still has its class, material and thickness. This answers the open part of claim 11.

- The building was passed as `thin`, with rules for its occupancy.
- **The box had no such columns.** The numbers in the columns refer to the list of names of each body. So before a Boolean of two bodies that both have names, one of them needs new numbers.

## The other tests of proof.md

| Test | Where |
|---|---|
| Random buildings against the full check | `test_shape_openings_random` and `test_shape_roof_random`, 12,000 buildings each |
| Too strict | `test_shape_openings_random`. The 2 cm rule explains 252 of 259 cases, and [stage 3](stage-3-openings.md#what-was-tested) explains the other 7 |
| Corners at exactly half a step, rectangles at random angles | `test_shape_profile`, 10,000 rectangles. `test_shape_roof_random` had no bent face |
| A corner 0.03 mm from another wall, a narrow neck | `test_shape_profile` |
| A hip roof on a square | `test_shape_roof` |
| A face without a thickness beside faces that have one | `test_shape_faces`, and the reveals in both proof graphs |
| Saved and read again | `test_shape_profile`, `test_shape_faces`, `test_shape_body` |
| The same bits with all compilers | The hashes in `test_proc_building_proof`, checked by CI |

## What differs from the plan

- **The door is one bay of a `layout.grid` of its own,** moved to the place that an input gives. `layout.grid` can't be asked for exactly one opening.
- **`generator_table.h` keeps its guessed signatures.** There was never a guessed graph for G1. The guesses for `extrude`, `profile.make`, `body.finish`, `body.empty` and the others belong to
  the graphs of G2 and G3, which use them with bodies and open sections. `test_dcc_proc_generators` and `test_proc_run` read those. Plans 6 and 7 can replace them.

## The correction in `layout.grid`

- **The fault:** a bay that fits exactly was lost on some walls that aren't along an axis. The length of such a wall comes from two rounded points, and can be up to 0.17 mm less than in the outline.
- **The correction:** 0.5 mm may be missing for the last bay, but at most a hundredth of a bay.
- **The reference** in `test_proc_layout`, a group of 26 nodes, follows the same rule: the test gives one of its numbers another value. The files of the facade stay as they were. Changing the graph of the group would have changed them all.
- **The test:** a wall layout at 200 angles. 351 of the 800 walls were shorter than their bays need, and all kept every bay (`test_shape_openings`).

## Old texts (PD-017)

- **The promise** is in [procedural-ir-text.md](../../design/procedural-ir-text.md#old-texts).
- **Its files** are copies of the two proof graphs in a folder of their own, `data/proc/kept/`. No program writes there.
- **The test** has the hash of each file, so that a changed file is noticed, and the hash of a description of each building.
- **The older files** of `data/proc/` aren't among them, because their graphs use ops of the tests or guessed ones.

## Times

RelWithDebInfo, clang, on one machine. Medians of 51 runs with 3 storeys and of 15 with 30, and of 501 for unchanged runs. The runs use the fast tier. For a changed number the cache had only the results of the run before.

| | 3 storeys, 223 faces | `body.finish` in it | 30 storeys, 2,302 faces | `body.finish` in it |
|---|---|---|---|---|
| First run | 8.8 ms (limit: 50) | 2.6 ms | 78 ms | 20 ms |
| Unchanged | 0.20 ms (limit: 1) | – | 0.21 ms | – |
| Another window spacing | 9.6 ms | 3.6 ms | 99 ms | 27 ms |
| One storey more | 10.3 ms | 3.5 ms | 77 ms | 21 ms |
| Another material for the walls | 4.0 ms | 2.3 ms | 37 ms | 20 ms |

- **`body.finish`** takes 30% of a first run with 3 storeys, and 25% with 30. `face.openings` is next, with 1.4 and 12.5 ms.
- **About half of a first run is spent outside the ops:** 3.7 of 8.8 ms and 42 of 78 ms. That is the evaluator's own work, such as listing and sorting ids, hashing values and looking them up in the cache. It wasn't measured in parts here.
- **A change of the spacing or of the storeys costs as much as a first run,** because nearly every op after it gets another shape. The ops don't work on single storeys.
- **A spacing that gives as many windows as before** gives equal openings, because `layout.grid` spreads them evenly. Then only that op runs, and the run takes 0.26 ms.
- **A change of a material** skips the outline, the storeys and the openings.
- **The cache's estimate** is right within 2%:

| After a first run | Estimate | Allocated |
|---|---|---|
| 3 storeys | 0.565 MB | 0.567 MB |
| 30 storeys | 3.29 MB | 3.35 MB |

`test_proc_building_proof --times` prints these numbers.

## What was tested

Clang, RelWithDebInfo, on one machine. All 58 programs passed: the 31 `test_proc_*`, the 8 `test_shape_*`, the 16 of `test_dcc_proc*` that aren't labelled `long`, and the 3 checks. Together they took 21 s.

**Not tested:**
- Other compilers and the sanitizers, which are left to CI.
- The proof graphs with other outlines than the L and the rectangle. The random tests of stages 3 and 4 have many outlines, but they call the ops without these graphs.
- A Boolean of two bodies that both have names in their columns.

## Pictures

`test_proc_building_proof --dump FOLDER` writes six buildings as JSON, with points in metres in the world: the first graph as a block, with openings and with 4 storeys, and the second in its three levels of detail.
