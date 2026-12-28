# Plan 8, stage 9: the proof of the whole stand

## Result

- **All checks that can run here pass,** S1 to S9 and S11 to S13. S10 is CI's. No check found a fault in the code of plan 8.
- **No time or size is above the plan's stop limit for the stand itself.** Two goals are missed: another limit for the noise takes 231 ms and the moved road 289 ms without the road's own ops (goal 200, stop at 500).
- **Since [stage 9b](stage-9b-updates.md) the times in a block are shorter:** 391 ms for the noise and 1,241 ms for a moved road. The next lines have those from before.
- **In a document's block** another limit for the noise takes 612 ms and a moved road 1,339 ms (goal 400, stop at 800). For the noise, 371 ms of it are spent on drawing the tile's body again, although it is the same body. [What takes the time](#a-block-update-after-the-road-moved) and [what would help](#remedies-for-the-block) are below. Nothing of it was built in this stage.
- **The oaks' trunks are 0.4 m thick now** and not 0.6 m. The tables of [stage 8](stage-8-record.md#the-numbers-of-the-stand) have the new numbers. The hashes that this stage was allowed to change are pinned again. No other hash, id, draw key or kept text changed.

## What is built

| File, in `source/ubertopo/tests/` | What it has |
|---|---|
| `test_proc_stand_proof.cc` | S1, S2, S4, S5, S6 and S8 for the whole graph `stand` |
| `dcc/test_dcc_proc_stand.cc` | S9 and S12 for `stand` and `hedge` in documents. `--large` is the tile of 2 km (label `long`), `--times` measures a block |
| `support/proc_op_costs.h` | The time of each op in a run. It was in `test_proc_stand_graphs.cc` |
| `dcc/proc_graph_from_text.h` | Graphs from their text can have lists as values now, and heights from a block |

## The checks

| # | For | Test | Result |
|---|---|---|---|
| S1 | `stand` | `_graphs`, and `_proof` with the prototypes | All old plants stay as they are |
| S2 | `stand` | **new,** `_proof` | The clearing moved by 31 m: 28 plants went, 35 came, 3,170 stayed as they were. Only the clearing's mask is measured again |
| S3 | `stand` | `test_proc_stand_masks` | On 2 km, 298 plants went and 266 came |
| S4 | `stand` | **new,** `_proof` | A road that moves by 0.1 mm, and one that moves by 10 m beside a large clearing: nothing runs after the flags are joined |
| S5 | `stand` | **new,** `_proof` | See below |
| S6 | `stand` | `test_proc_spacing`, `_graphs`, and **new** in `_proof` the points that were dropped | Each of them is too close to a stronger plant that stayed |
| S7 | `stand` | `test_proc_stand_record` | |
| S8 | `stand` | `test_proc_stand_record`, and **new** in `_proof` with the seedlings in reverse order | Equal plants and an equal record |
| S9 | both | **new,** `test_dcc_proc_stand` | The document gives the committed text. The document, its text, the files without coredcc, and a document that was saved and loaded have equal hashes |
| S10 | | CI | Not checked here |
| S11 | shapes and placements | `test_shape_scale`, `test_dcc_proc_generated_sizes`, and in forgedcc `test_cut_copies.cc` | The cut was only read: that test cuts turned and mirrored copies in sizes from 0.3 to 1.5 and compares them with an object for each |
| S12 | both | `_graphs` for the graph, and **new** in `test_dcc_proc_stand` for a block | All 3,198 plants (39,744 on 2 km, 45 in the hedge) are copies at the right places, and the mesh has none |
| S13 | `stand` | `_graphs` | The spacing doesn't run |

- `_graphs` is `test_proc_stand_graphs`, and `_proof` is `test_proc_stand_proof`.
- **S5, how far a cut reaches.** Beyond 40 m, all plants are equal. The plants that differ are fewer and nearer than that:

| The tile ends at | Side | Plants that differ | Farthest from the cut |
|---|---|---|---|
| x = 0 | west | 56 | 17.0 m |
| x = 0 | east | 86 | 15.0 m |
| x = −71.3 | east | 58 | 14.4 m |

- **An open point of stage 2 is settled:** another shape no longer runs the four queries again, because the masks come before the placing now.

## Times

Release, clang-cl, 16 threads, the tile of 2 km with 39,744 plants.

### The graph alone

Medians of 7 runs, with the record, without the tile's body.

| | Time | Outside the ops | Goal | Stop |
|---|---|---|---|---|
| First run | 1,539 ms | 263 | 2,500 | 5,000 |
| Another limit for the noise | **231 ms** | 134 | 200 | 500 |
| Another shape of the oaks | 107 ms | 61 | 300 | 600 |
| The road moved, all | 616 ms | 145 | | |
| The road moved, without `corridor.fit` | **289 ms** | 145 | 200 | 500 |
| Layers of another thickness | 10 ms | | | |
| Values of the first run | 255 MB | | 300 MB | 512 MB |

- On the tile of 600 m: 235, 22, 18 and 149 ms for the first run, the noise, the oaks and the road, and 23.7 MB.
- After all these changes the cache has 510 MB, so it is at its limit of 512 MB and drops old values.

### In a document's block

Medians of 5 updates, with the tile's body and its road.

| | Time | Run | Of it outside the ops | Mesh and copies | Goal | Stop |
|---|---|---|---|---|---|---|
| First update | 2,424 ms | 2,053 | 271 | 371 | | |
| Another limit for the noise | **612 ms** | 238 | 138 | 371 | 400 | 800 |
| Another shape of the oaks | **495 ms** | 115 | 67 | 371 | 400 | 800 |
| The road moved | **1,339 ms** | 957 | 162 | 372 | | |

- **Is the moved road above the stop limit?** The plan's 0.8 s is for "the update of the block", and it counted the road's own time separately. The block's part is 0.37 s. If the limit is meant for the whole update, it is missed. It can't be reached without changes to plan 7's code.
- Translating the document takes 0.6 to 1.7 ms. The cache has 265 MB afterwards.

### The ops

In ms, in the block. Ops below 1 % of an update are left out.

| Op | First update | Noise | Oaks | Road |
|---|---|---|---|---|
| `prune.spacing` | 379 | | | |
| `corridor.fit` | 333 | | | 327 |
| `corridor.place` | 328 | | | 322 |
| `sample.lattice` | 318 | | | |
| `terrain.body` | 155 | | | |
| `corridor.clearance` | 48 | | | 50 |
| `random.pick` | 45 | 3 | | |
| `column.by_text` | 26 | 4 | | |
| `filter` | | 14 | | 13 |
| `aggregate` | | 11 | 12 | |
| `ground.height` | | 10 | | |
| `place.at` | | 10 | 9 | |
| `random.turn` | | 9 | | |
| `stand.layers` | | 9 | 10 | |
| `place.turn` | | 8 | | |
| `column.lookup` | | 8 | 8 | |

## The time outside the ops

Measured with timers inside the evaluator, which are gone again. In ms, in the block, medians of 5.

| Kind | Noise | Oaks | Road |
|---|---|---|---|
| **Books of new values:** which id is paired with which | 47 | 18 | 54 |
| **Books of new values:** levels, and the lists of the inputs | 22 | 10 | 24 |
| **Hash of the levels** | 29 | 11 | 32 |
| Hash of the contents | 2 | 2 | 7 |
| **Group boundaries:** new ids and their levels | 14 | 10 | 15 |
| Group boundaries: pairs | 8 | 1 | 7 |
| Group boundaries: lists of ids, sorting, new names | 8 | 7 | 9 |
| Sorting new lists of ids | 1 | 1 | 1 |
| Freeing old values of the cache | 2 | 4 | 9 |
| Looking up, inserting and counting in the cache | 1 | 1 | 1 |
| The rest of the evaluator | 1 | 1 | 1 |

A book says for each id how deep the group is that made it, and which id outside belongs to it.

### What sharing books would save

- **At most 52 ms for the noise, 60 ms for the road and 21 ms for the oaks.** That is the time for books of outputs that have the same rows as an input of the same depth: 35 of 41 outputs for the noise. The other books have new rows and have to be made.
- **The hash of the levels stays,** since the content of the value comes first in it.
- So the noise would come from 231 to about 180 ms and reach its goal. The road would come from 289 to about 230 ms and wouldn't.
- It would also save up to 58 MB of the 74 MB of books that a change of the noise makes.
- Stage 6b lists what has to hold before a book may be shared. Checking it costs a little of the gain.

### Something simpler

**One number for the level instead of a list.** The list has an entry for each id whose level isn't that of the value itself. For the noise, 1,005,885 of 1,045,478 rows are in values where *all* ids have the same other level. None is in a value with mixed levels.

- A value would keep "all ids have level 1", and a list only for exceptions.
- **It would save about 50 to 60 ms for the noise:** nearly all of the 22 ms for levels and the 29 ms for their hash, and a part of the 14 ms at the group boundaries. This is an estimate from the profile. Nobody has tried it.
- It needs no check whether inputs agree in their pairs. It saves as much as sharing books, and the two add up, because the pairs are the larger part of what sharing saves.
- With both, the noise would take about 140 ms and the road about 190 ms.
- **What stands in the way:** `Datum::hash()` of such values changes. It is the key in the cache. The hash of the content, which the proofs of the graphs pin, stays. Three tests pin values of `Datum::hash()`: `test_proc_spacing`, `test_proc_assembly_type` and `test_proc_coll_types`. Whether their values have such levels wasn't checked.

**Recommendation:** nothing now. Both goals are missed by less than 90 ms and the stop limit is far away. If the evaluator is worked on again, start with the level as one number.

## A block update after the road moved

In ms, medians of 5. The road is 2.9 times longer on the large tile, and the tile has 11 times the area.

| Step | 600 m | 2 km | Depends on |
|---|---|---|---|
| **Fit the road** | **115** | **328** | the road's length |
| – feet of the slopes at each sample, one after the other | 36 | 99 | the length |
| – surfaces, does it meet itself, cuts at the tile's edge | 42 | 112 | the length |
| – proof that the slopes are right between the samples | 28 | 91 | the length |
| – slopes, line, part in the tile | 9 | 26 | the length |
| **Put it into the ground** | **72** | **320** | |
| – volumes and boxes of all faces, to find the solid regions | 31 | 162 | about 119 the tile, the rest the road |
| – cut out the ground and make the new faces | 31 | 110 | the length |
| – curves, topology, columns, hash, reading | 10 | 48 | both |
| **The stand's own ops** | | **about 145** | the number of plants |
| **Outside the ops** | | **about 160** | the number of plants |
| **Mesh and copies** | **61** | **368** | |
| – triangles of all faces | 29 | 163 | about 126 the tile, the rest the road |
| – prepare the road's surfaces for normals | 18 | 68 | the length |
| – write vertices and normals | | 11 | the tile |
| – read rows, find the bodies, list 39,744 copies | | 126 | the number of plants |

- "About 119" and "about 126" are the times of the same steps for the ground without a road. That body has 1,605 faces, and with the road it has 1,788.
- **So about 280 ms depend on the tile's area** although only a strip changes: 119 + 126, and about 35 for the topology, the columns and the writing.
- **About 430 ms depend on the number of plants,** although only a few hundred of the 39,744 change.
- **About 600 ms depend on the road's length.** That is the largest part, and all of the road did change.
- **forgedcc's 1.37 s** agree with this: 0.94 s for the graph (957 ms here) and 0.42 s for the blocks (372 ms here). The other 50 ms are in forgedcc and weren't measured here.
- **For any other change the block draws the tile again too.** With another limit for the noise, the triangles and the normals of the ground cost the same 230 ms, though the body is the same object in memory.

### Remedies for the block

**A and B are built since [stage 9b](stage-9b-updates.md),** which has their real times. This section is as it was before.

"Tried" means a rough version that was measured and taken out again. Its results weren't compared with those of the real code.

| | Remedy | Noise | Oaks | Road | |
|---|---|---|---|---|---|
| | Now | 612 | 481 to 495 | 1,319 to 1,339 | |
| A | Keep the triangles and normals of a body while the block shows the same body | **377** | **255** | – | tried |
| B | Find the feet of the slopes in parallel, and prepare the three road surfaces side by side | – | – | **1,210** | tried with A. 99 → 12 ms and 65 → 33 ms |
| C | Keep the volume, the box and the triangles of each face, and take them over for faces that didn't change | – | – | about 970 with B | estimate |

- **Recommended first: A.** It is small, lies only in `shape/draw/placed_mesh.cc` and its caller, and helps every change that isn't one of the ground. Both numbers are then below the goal of 400 ms. It costs memory for one tile's triangles, which wasn't measured.
- **For the road, B first.** Each sample is found on its own, so the results can't depend on the threads. It saves about 110 ms.
- **C is the way out of what depends on the tile,** and the most work: up to 245 ms. `TessCache` can already update single faces, but `corridor.place` makes a new body, so somebody has to know which faces are the old ones. Their ids are the same, but an equal id doesn't prove an equal shape.
- Even with all three a moved road takes about 1 s on 2 km. The rest is the road's length, and [the plan's way out](../2026-12-27-vegetation-stand.md#a-moved-road) is several tiles.

## Tests

- **New:** `test_proc_stand_proof` takes 2.7 s and `test_dcc_proc_stand` 3.8 s (label `san_slow`), and `--large` 27 s (label `long`).
- **Run on the final code, all without a failure:** 151 programs in 7.6 minutes.
  - All of `test_proc_*`, `test_shape_*`, `test_dcc_proc_*` and `test_terrain*`, and `test_road_*` but for the two labelled `long`.
  - What the rebase changed outside plan 8: `test_edit_*` without `test_edit_random`, `test_ops_bands*`, `test_ops_hole`, `test_ops_triangulate*`, `test_dcc_cut_bands`, `test_dcc_triangulate`, `test_validate_*`.
  - On 2 km: `test_proc_stand_masks --large` (56 s), `test_proc_stand_record --large` (43 s), `test_dcc_proc_stand --large` (27 s).

### Faults on purpose

| Fault | Found by |
|---|---|
| Ids of the points count from the area's corner | `_proof` (S5) |
| The noise counts from the first point | `_proof` (S5, S8) |
| A dropped plant still takes room | `_proof` (S6 and others), `test_proc_spacing` |
| Species are picked by row and not by the draw key | `_proof` (S1, S2, S5) |
| Areas are 0.5 m beside their place | `_proof` (S2) |
| Equal priorities go by row and not by id | **Not by `_proof`:** equal priorities never decide anything in `stand`. `test_proc_spacing` finds it |
| Copies are drawn without their size | `test_dcc_proc_stand` (S12) |
| One plant is in the mesh and not a copy | `test_dcc_proc_stand` (S12) |
| One height of the ground differs by 0.25 m in the document | `test_dcc_proc_stand` (S9) |

## What wasn't checked

- **S10:** cl, gcc, Linux, debug builds and the sanitizers. Only CI runs those.
- **The cut of S11** was read in forgedcc's test and not run. No test cuts the stand itself.
- forgedcc with this version, and pictures with the thinner oaks (stage 10).
- Memory of remedy A, and whether remedies A and B give the same results to the last bit.
- `hedge` has no checks of S1 to S8 but for one record. It has no noise, road, area or spacing.
- **Tests that didn't run:** the others labelled `long` (among them `test_road_place_large`, `test_road_terrain`, `test_edit_random` and the long runs of random graphs and documents), and UberTopo's tests of other areas, such as `test_uv_*`.
- The numbers of the stand without a source, against real stands.
