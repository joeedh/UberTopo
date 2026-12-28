# Procedural plan 9: a small fenced site (G5)

- **Status:** draft 1, not pressure-tested and not approved.
- **Covers** row 9 of the [tasklist](procedural-tasklist.md) and the generator G5 in [procedural-generators.md](../design/procedural-generators.md#g5-small-site).
- **Details:** [the ops](2026-12-28-small-site/ops.md), [the graph](2026-12-28-small-site/graph.md), [the proof, the tests and what was tried](2026-12-28-small-site/proof.md).
- **How claims are marked:** [run] in a throwaway prototype, [read] in the source, [assumed] neither.
- **Questions for the owner** are [at the end](#for-the-owner).

## 1. Summary

One graph makes a fenced compound on hilly ground: a fence, a gate that opens, three buildings, a camera mast that pans and tilts, six lamps, a drive from the gate to the road, and a wood that keeps clear of all of it.

The whole graph ran in a prototype. It has 107 parts, six lamps, 438 plants and a road, on 200 × 200 m.

| What is new | What it is for |
|---|---|
| A group that runs once for each row of a table, and `row.*` ops that read the row | A table of places makes the buildings, each with its own size and seed |
| `place.points` | A list of places that the user types |
| `place.joint` | Gate leaves and camera: parts that turn or slide, with a value and limits |
| `assembly.place` | A lamp is put together once from pole and arm, and then copied |
| `terrain.level`, `terrain.level_along` | Level ground under buildings and the drive |
| `ground.drape` | A line with corners, laid on the ground: fence and drive |

**What the user sees:**
- Opening the gate takes about 15 ms in the prototype (3 for the graph, 11 for the drawn mesh) and makes no body again.
- A fourth building is one more row in a table. The other three stay as they are.
- Moving a building levels the ground at its new place, and takes about 0.16 s, most of it for the road and the ground.

**No change is needed** in coredcc, litestl, the graph text's grammar, or how forgedcc draws, picks and cuts [read]. forgedcc gets a new pin, a test and pictures.

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | **A group with an input of the type `row` runs once for each row,** and its outputs come back as columns | An op with a definition as a parameter: needs new grammar. Tables merged into one: needs rules for ids and draw keys that the site doesn't use. [Comparison](2026-12-28-small-site/ops.md#a-group-that-runs-once-for-each-row) |
| 2 | **Only cells leave such a run, and no ids.** A building comes back as a prototype, and `place.at` places it | Tables with ids. The question of plan 3 about ids then needs an answer. It can be added later without changing a graph |
| 3 | **A new op for moving mates,** `place.joint` | New types in `place.mate`. It is in the kept texts and can't change (PD-017, PD-028) |
| 4 | **A copied assembly is written out:** each copy has its own rows, and the bodies are shared | A prototype that holds an assembly. It would change drawing, picking, cutting, reading and coredcc, to save 600 rows. [Comparison](2026-12-28-small-site/ops.md#assemblyplace) |
| 5 | **The heights change before the ground becomes a body.** A level place is exactly level, and slopes lead up or down to it | Cutting the ground: curved ground can't be cut (PD-035). Longer walls that reach down: the ground then lies above the floor on one side |
| 6 | **The road passes the gate, and a drive joins it.** The drive is a slab on levelled ground | A road that ends at the gate. Roads can only cross the whole tile now [read]. [Question 1](#for-the-owner) |
| 7 | **The fence's posts come from its plan, and its sheet from the line on the ground** | One line for both. The line on the ground has a point every 2 m, and each would get a post |
| 8 | **Plants use the masks of plan 8.** A group of six existing nodes adds the distances to buildings, drive and lamps | A new op for all distances together |
| 9 | **A joint's value beyond its limit is an error** | Stopping at the limit without saying so. A graph would then show another angle than the one it was given |

## 3. What the earlier plans left for this one

| From | What | Now |
|---|---|---|
| 3 | `group.map` and its rule for ids | Decisions 1 and 2 |
| 3 | `seed.derive` | `row.seed` |
| 3 | `merge` and draw keys | Put off. The site has no use for it |
| 4 | An assembly as one part, seven points to settle | Decision 4. [All seven](2026-12-28-small-site/ops.md#assemblyplace) |
| 4 | Room for joints in the record | The four columns are used as planned |
| 4 | Prototypes made at one depth | The compound makes its own. Two compounds in one graph would make them twice |
| 5 | Several buildings from a table (PD-023) | Built with decision 1 |
| 6 | `array.linear`, `array.radial` | Put off. [Question 3](#for-the-owner) |
| 7 | A level place under a building | `terrain.level` |
| 8 | Plants keep clear; one table for plants that make room for each other | Trees and shrubs are two tables, so they don't make room for each other. The distances to the site are kept in both |
| 8 | `hedge` and `text_number.add` aren't in a kept text | Both go into the one of this plan |
| Row 9 | Profile inset | Put off to plan 10, which has the full inset |

## 4. What changes in the code

| Where | Change |
|---|---|
| `proc/run/run.cc`, `proc/graph/check.cc` | A group node with a table at a `row` input: checks, runs for each row, collecting the columns, row in the error's path. About 150 lines in the prototype |
| `proc/nodes/` (new folder `row/`) | The type `row`, `row.*` |
| `proc/nodes/place/` | `place.points`, `place.joint`, `assembly.place`. The four columns in `placement.*`, joints, limits and loops in `assembly.*`. `place.mate` and `place.at` take the joint's columns out |
| `gen/terrain/` | `terrain.level`, `terrain.level_along`, `ground.drape` |
| `dcc/proc/` | The socket for `row`, and the conversions |
| forgedcc | A new pin, one test, pictures |

## 5. Stages

Each stage is for one fresh agent and ends with its tests passing, all kept texts unchanged, a commit and a push. New ops also go into `all_ops.txt`. The checks F1 to F15 are in [proof.md](2026-12-28-small-site/proof.md#what-the-finished-work-has-to-show).

1. **Buildings from a table.** The group that runs for each row, `row.*`, `place.points`.
   - Has to prove: F2, F3, F4, the errors, no rows, the cases that are refused, and the times for 30 buildings.
   - Ends with a **first picture:** a row of different buildings on flat ground.
2. **The ground.** `terrain.level`, `terrain.level_along`, `ground.drape`.
   - Has to prove: F9, random rectangles, places that are too near each other, and the steepest slope between samples.
   - Ends with a picture: buildings on hills, with a fence round them.
3. **Joints.** `place.joint`, the reader with limits and loops.
   - Has to prove: F5, F6, F7, also with mirrored parents and a slider.
   - Ends with pictures of the gate at three angles.
4. **Copies of an assembly.** `assembly.place`.
   - Has to prove: F8, with refs between three tables, mirrored copies, joints in the copied parts, and 1,000 copies.
5. **Documents.** The socket for `row`, the conversions, saving and loading, the block with the parts of the site.
   - Has to prove: F14, a click on a gate leaf and on a copied lamp, and that a wrong link gives a clear message.
6. **The site.** The [graph](2026-12-28-small-site/graph.md) as text and as a document, all checks on several sites, the times, and a build of forgedcc with pictures.
7. **The end.** The guide `docs/design/procedural-sites.md`, the kept text, the outcome, the pin in forgedcc and a test there.

Stages 1, 2 and 3 don't depend on each other, except that the picture of stage 2 needs stage 1. If a stage gets too large, split off the slider or the mirrored copies.

## 6. Times, and when to stop

The site of 200 × 200 m, clang-cl, RelWithDebInfo. "Prototype" is measured, [with more numbers](2026-12-28-small-site/proof.md#what-was-tried-for-this-plan).

| | Prototype | Goal | Stop above |
|---|---|---|---|
| First run of the graph | 192 ms | 300 ms | 600 ms |
| Gate or mast moved, graph | 3 ms | 10 ms | 30 ms |
| Gate or mast moved, whole update of the block | not measured; the mesh takes 11 ms | 50 ms | 150 ms |
| A building moved, graph | 128 ms | 200 ms | 400 ms |
| One more building beside 30 others, without ground | 9 ms | 15 ms | 40 ms |
| 30 buildings, first run, without ground | 137 ms | 200 ms | 400 ms |
| 300 lamps copied, the op alone | 0.6 ms | 5 ms | 20 ms |

**Stop, write down what was found, and ask, if:**
- an old hash, id, draw key, kept text or a line of an existing op would have to change;
- coredcc, litestl or the graph text's grammar would have to change;
- an opened gate makes a body again, or a changed row changes another building;
- ground under a building isn't exactly level;
- a limit of the table is exceeded in stage 6.

## 7. Risks

| Risk | Way out |
|---|---|
| Two level places with different heights are too near each other | An error names both and the slope that would do. The user moves one, or puts both on one level place, as the guard's hut and the entrance are |
| On steep hills, high slopes next to buildings | The outputs `deepest_cut` and `highest_fill`. The guide shows how to read them. No retaining walls here |
| The bed of the drive changes a level place that it crosses, by a few millimetres | Buildings don't stand on the bed. The guide says so. F9 and F11 check it |
| The drive is a slab that ends at the road's shoulder. The two bodies aren't joined, and a small step or gap can be seen | Accepted for this plan ([question 1](#for-the-owner)) |
| More than about 100 different buildings make each run slower, also an unchanged one (18 ms for 100) | The guide names the number |
| The new conversions let a user link a number to a column in the editor | The checker's message. Stage 5 tests it |
| In a large wood the mesh is made again for each angle of the gate. A wood of 40,000 plants takes about 0.3 s for each update, by plan 8's measurements | Not solved here. The gate's parts can be a result of their own in another block |
| The compound stands at fixed places of the tile. It can't be moved as a whole by one input | Its lists of places have to be changed together. Copying a compound with its ground isn't possible |

## 8. Claims this plan depends on

| # | Claim | State |
|---|---|---|
| 1 | A group can run for each row without changing the text's grammar, the ids or the hashes of old graphs | [run]: the kept texts pass with the changed evaluator |
| 2 | One changed or added row makes only its own building again | [run], 1 to 300 buildings |
| 3 | A moved joint runs only a few ops and makes no body | [run]: 7 of 574 ops |
| 4 | A written-out copy of an assembly needs no change in drawing | [run] for the mesh. [read] for picking and cutting |
| 5 | Ground is exactly level if every sample that can touch the rectangle has its height | [run] at spacings of 1 and 2 m, turned by 0 and 90 degrees. Other angles [assumed] |
| 6 | Two level places 15 m apart fit on hills twice as high as those of the site | [run] |
| 7 | The road can be fitted to levelled ground | [run] for one road, moved to three other places |
| 8 | The existing masks keep plants clear of everything | [run] in pictures only. No check has looked for overlaps |
| 9 | A host can register conversions from `coll` to `row` and from single values to `column`, and the bridge never calls them | [read]. **Trust this least.** Nothing was built with coredcc |
| 10 | The loop check finds every loop | [assumed]. Not in the prototype |
| 11 | Mirrored parents and copies, sliders, and joints inside copied assemblies work | [assumed]. Not tried |
| 12 | The update of the block in forgedcc for an opened gate stays below 50 ms | [assumed] from 11 ms for the mesh |

## For the owner

1. **How should the road reach the gate?** In the prototype a road passes the compound, and a paved drive leads from the gate to its shoulder. The drive is a separate slab, so there is a visible seam and no rounded corners where it meets the road.
   - **a. The drive as described.** No extra stage. **Recommended.** It is how such a site often looks, and the seam can be improved later.
   - **b. A road that ends at the gate.** The road builder needs a new kind of end. My estimate is one to two more stages.
   - **c. A real junction** with rounded corners and one surface. That is a plan of its own. The generators' plan has it after water.
2. **May all copies of a finished assembly look the same?** Example: a camera mast is put together once, with the camera looking left, and copied to 12 places. All 12 cameras then look left, and turning one turns all.
   - **a. Yes.** If each camera needs a direction of its own, the graph places 12 masts first and then attaches 12 cameras with 12 angles. That already works, as the two gate leaves show. **Recommended.**
   - **b. No, each copy gets its own angles.** One more op and about one more stage.
3. **May three things from the tasklist wait?** Row 9 also names arrays (parts in a row or circle), `merge` (two tables become one) and moving an outline inwards. The site uses none of them.
   - **a. Yes.** Arrays and `merge` are built when a generator needs them, and outlines with plan 10. **Recommended.** Designed without a user, they would have to stay as they are once a kept text uses them.
   - **b. No.** About one more stage.
