# Procedural plan 9: a small fenced site (G5)

- **Status:** draft 2, after a [pressure test](2026-12-28-small-site/pressure-test.md). **Approved** on 2026-12-28 (PD-042), with one addition: each copy of an assembly can have a pose of its own. [Its design](2026-12-28-small-site/poses.md) ran in a prototype, and [a second agent's check](2026-12-28-small-site/poses.md#9-what-the-check-found) found only cases at the edges. **All stages are built** ([outcome](2026-12-28-small-site-outcome.md)), and there is a [guide](../design/procedural-sites.md). [What the test changed](#9-what-the-pressure-test-changed).
- **Covers** row 9 of the [tasklist](procedural-tasklist.md) and the generator G5 in [procedural-generators.md](../design/procedural-generators.md#g5-small-site).
- **Details:** [the ops](2026-12-28-small-site/ops.md), [the graph](2026-12-28-small-site/graph.md), [the proof, the tests and what was tried](2026-12-28-small-site/proof.md).
- **How claims are marked:** [run] in a throwaway prototype or in the pressure test, [read] in the source, [assumed] neither.
- **The owner's answers** are [at the end](#for-the-owner).

## 1. Summary

One graph makes a fenced compound on hilly ground: a fence, a gate that opens, three buildings, a camera mast that pans and tilts, six lamps, a drive from the gate to the road, and a wood that keeps clear of all of it.

The whole graph ran in a prototype. It has 107 parts, six lamps, 438 plants and a road, on 200 × 200 m. The same graph also ran as a document: built, edited, undone, saved and loaded.

| What is new | What it is for |
|---|---|
| A group that runs once for each row of a table, and `row.*` ops that read the row | A table of places makes the buildings, each with its own size and seed |
| `place.points` | A list of places that the user types |
| `place.joint` | Gate leaves and camera: parts that turn or slide, with a value and limits |
| `assembly.place` | A lamp is put together once from pole and arm, and then copied |
| `terrain.level`, `terrain.level_along` | Level ground under buildings and the drive |
| `ground.drape` | A line with corners, laid on the ground: fence and drive |

**What the user sees:**
- Opening the gate takes 16 to 25 ms for the whole update of the document's blocks, and makes no body again.
- A fourth building is one more row in a table. The other three stay as they are.
- Moving a building levels the ground at its new place, and takes about 0.19 s, most of it for the road and the ground.

**No change is needed** in coredcc, litestl, the graph text's grammar, or how forgedcc draws, picks and cuts. For coredcc, the graph text and the drawn mesh this was run, for picking and cutting it was read. forgedcc gets a new pin, a test and pictures.

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | **A group with an input of the type `row` runs once for each row,** and its outputs come back as columns | An op with a definition as a parameter: needs new grammar. Tables merged into one: needs rules for ids and draw keys that the site doesn't use. [Comparison](2026-12-28-small-site/ops.md#a-group-that-runs-once-for-each-row) |
| 2 | **Only cells leave such a run, and no ids.** A building comes back as a prototype, and `place.at` places it | Tables with ids. The question of plan 3 about ids then needs an answer. It can be added later without changing a graph |
| 3 | **A new op for moving mates,** `place.joint`, with value, limits and a name for all rows or for each | New types in `place.mate`. It is in the kept texts and can't change (PD-017, PD-028) |
| 4 | **A copied assembly is written out:** each copy has its own rows, and the bodies are shared | A prototype that holds an assembly. It would change drawing, picking, cutting, reading and coredcc, to save 600 rows. [Comparison](2026-12-28-small-site/ops.md#assemblyplace) |
| 5 | **The heights change before the ground becomes a body.** A level place is exactly level, and slopes lead up or down to it. The bed of a drive spares level places, or it is an error | Cutting the ground: curved ground can't be cut (PD-035). Longer walls that reach down: the ground then lies above the floor on one side |
| 6 | **The road passes the gate, and a drive joins it.** The drive is a slab on levelled ground | A road that ends at the gate. Roads can only cross the whole tile now [read]. [Question 1](#for-the-owner) |
| 7 | **The fence's posts come from its plan, and its sheet from the line on the ground** | One line for both. The line on the ground has a point every 2 m, and each would get a post |
| 8 | **Plants use the masks of plan 8.** A group of ten existing nodes adds the distances to buildings, drive, lamps and mast, measured from the edge of each plant's crown | A new op for all distances together |
| 9 | **A joint's value beyond its limit is an error** | Stopping at the limit without saying so. A graph would then show another angle than the one it was given |

## 3. What the earlier plans left for this one

| From | What | Now |
|---|---|---|
| 3 | `group.map` and its rule for ids | Decisions 1 and 2 |
| 3 | `seed.derive` | `row.seed` |
| 3 | `merge` and draw keys | Put off. The site has no use for it |
| 4 | An assembly as one part, seven points to settle | Decision 4. [All seven](2026-12-28-small-site/ops.md#assemblyplace) |
| 4 | Each copy can have its own joint values | Built in stage 4: columns of the frames, and a list that says which joint reads which. [Design](2026-12-28-small-site/poses.md) |
| 4 | Room for joints in the record | The four columns are used as planned, with a fifth, `mate_name` |
| 4 | Prototypes made at one depth | The compound makes its own. Two compounds in one graph would make them twice |
| 5 | Several buildings from a table (PD-023) | Built with decision 1, for rectangles. Other outlines are put off. [Question 3](#for-the-owner) |
| 6 | `array.linear`, `array.radial` | Put off. [Question 3](#for-the-owner) |
| 7 | A level place under a building | `terrain.level` |
| 8 | Plants keep clear; one table for plants that make room for each other | Trees and shrubs are two tables, so they don't make room for each other. The distances to the site are kept in both |
| 8 | `hedge` and `text_number.add` aren't in a kept text | Both go into the one of this plan |
| Row 9 | Profile inset | Put off to plan 10, which has the full inset |

## 4. What changes in the code

| Where | Change |
|---|---|
| `proc/run/run.cc`, `proc/graph/check.cc` | A group node with a table at a `row` input: checks, runs for each row, collecting the columns, row in the error's path. About 150 lines in the prototype |
| `proc/run/` | An error of an op that gets its input from such a group names the group, also when it had no rows |
| `proc/nodes/` (new folder `row/`) | The type `row`, `row.number`, `row.seed` |
| `proc/nodes/place/` | `place.points`, `place.joint`, `assembly.place`. The five columns in `placement.*`, joints, limits and loops in `assembly.*`, the list `pose`. One function for the frame of an attached part. `place.mate`, `place.at` and `wire.span` (in `shape/wire/`) take the joint's columns out, and the message of `place.turn` names them |
| `gen/terrain/` | `terrain.level`, `terrain.level_along`, `ground.drape` |
| `gen/road/` | `corridor.keep_clear` (stage 5b) |
| `dcc/proc/` | The socket for `row`, and the conversions |
| forgedcc | A new pin, one test, pictures |

## 5. Stages

Each stage is for one fresh agent and ends with its tests passing, all kept texts unchanged, a commit and a push. New ops also go into `all_ops.txt`. The checks F1 to F15 are in [proof.md](2026-12-28-small-site/proof.md#what-the-finished-work-has-to-show).

1. **Buildings from a table.** The group that runs for each row, `row.number`, `row.seed`, `place.points`, and the socket for `row` with its conversions in a document.
   - Has to prove: F2, F3, F4, the errors, no rows, rows without a key, the cases that are refused (also feedback in a group inside the group), F14 for a small graph, that a wrong link gives a clear message, and the times for 30 buildings.
   - Ends with a **first picture:** a row of different buildings on flat ground.
2. **The ground.** `terrain.level`, `terrain.level_along`, `ground.drape`.
   - Has to prove: F9, the [random tests](2026-12-28-small-site/proof.md#what-the-finished-work-has-to-show), gentle slopes on high hills, beds beside buildings and through hairpins.
   - Ends with a picture: buildings on hills, with a fence round them.
3. **Joints.** `place.joint` with its columns, the reader with limits and loops, and `place.mate`, `place.at` and `wire.span` that take a joint out.
   - Has to prove: F5, F6, F7, also with mirrored parents and a slider.
   - Ends with pictures of the gate at three angles.
4. **Copies of an assembly, each with its own pose.** `assembly.place`, and the joint values of each copy. The design is in [poses.md](2026-12-28-small-site/poses.md).
   - Has to prove: F8, with refs between three tables, mirrored copies, joints in the copied parts, and 1,000 copies. Also: 12 masts with 12 directions, each copy's value checked against the limits of the original's rows, and that one changed pose makes no body and moves no other copy.
5. **The site.** The [graph](2026-12-28-small-site/graph.md) as text and as a document, F1 and F10 to F14 on several sites, a click on a gate leaf and on a copied lamp, and the times.
   - **5b, an extra stage (PD-043):** an op that reports a road, with its banks, that digs into a level place. Has to prove: no wall stands on changed ground without an error, for roads at many places, and no error for a road that keeps clear. Also: `ground.height` names the row's key.
6. **forgedcc.** A build with the new library, a test there, pictures, and the times with drawing.
7. **The end.** The guide `docs/design/procedural-sites.md`, the kept text, the outcome and the pin in forgedcc.

Stages 1, 2 and 3 don't depend on each other, except that the picture of stage 2 needs stage 1. Stage 2 is the largest now: if it gets too large, `terrain.level_along` becomes a stage of its own.

## 6. Times, and when to stop

The site of 200 × 200 m, clang-cl, RelWithDebInfo. Measured with the prototype, [with more numbers](2026-12-28-small-site/proof.md#what-was-tried-for-draft-1).

| | Measured | Goal | Stop above |
|---|---|---|---|
| First run of the graph | 192 ms | 300 ms | 600 ms |
| Gate or mast moved, graph | 3 ms | 10 ms | 30 ms |
| Gate or mast moved, whole update of the document's blocks | 16 to 25 ms | 40 ms | 100 ms |
| A building moved, graph | 128 ms | 200 ms | 400 ms |
| A building moved, whole update of the document's blocks | 174 to 191 ms | 250 ms | 500 ms |
| One more building beside 30 others, without ground | 9 ms | 15 ms | 40 ms |
| 30 buildings, first run, without ground | 137 ms | 200 ms | 400 ms |
| 100 different buildings, nothing changed | 18 ms | 25 ms | 50 ms |
| 300 lamps copied, the op alone | 0.6 ms | 5 ms | 20 ms |
| 300 masts of 4 parts, each with its own pose, the op alone | 1.8 ms | 5 ms | 20 ms |

**Stop, write down what was found, and ask, if:**
- an old hash, id, draw key, kept text or a line of an existing op would have to change;
- coredcc, litestl or the graph text's grammar would have to change;
- an opened gate makes a body again, or a changed row changes another building;
- ground under a building isn't exactly level, and no error says so;
- a limit of the table is exceeded in stage 5.

## 7. Risks

| Risk | Way out |
|---|---|
| Two level places with different heights are too near each other | An error names both and the slope that would do. The user moves one, or puts both on one level place, as the guard's hut and the entrance are |
| On steep hills, high slopes next to buildings | The outputs `deepest_cut` and `highest_fill`. The guide shows how to read them. No retaining walls here |
| The bed of a drive passes so near a building that no slope fits between them | An error names the building and the slope that would do. Before, the building lost its level ground silently |
| The drawn ground differs from the calculated one by up to 0.3 m where level ground bends into a slope | Posts and walls reach 0.4 m down. F11 measures to the drawn ground |
| Between two samples, slopes are up to 1.34 times as steep as stated | The guide says so |
| The drive is a slab that ends at the road's shoulder. The two bodies aren't joined, and a small step or gap can be seen | Accepted for this plan ([question 1](#for-the-owner)) |
| More than about 100 different buildings make each run slower, also an unchanged one (18 ms for 100, about 0.2 s for 1,000). Above about 1,400 the cache is too small, and each change makes all of them again | The guide names the numbers |
| The new conversions let a user link a number to a column in the editor | The checker's message, which was seen in the pressure test. Stage 1 has a test for it |
| In a large wood the mesh is made again for each angle of the gate. A wood of 40,000 plants takes about 0.3 s for each update, by plan 8's measurements | Not solved here. The gate's parts can be a result of their own in another block |
| The compound stands at fixed places of the tile. It can't be moved as a whole by one input | Its lists of places have to be changed together. Copying a compound with its ground isn't possible |

## 8. Claims this plan depends on

How each was tested is in the [pressure test](2026-12-28-small-site/pressure-test.md#1-the-claims).

| # | Claim | State |
|---|---|---|
| 1 | A group can run for each row without changing the text's grammar, the ids or the hashes of old graphs | **Holds** [run] |
| 2 | One changed or added row makes only its own building again | **Holds** [run], up to 1,000 buildings |
| 3 | A moved joint runs only a few ops and makes no body | **Holds** [run]: 7 of 574 ops |
| 4 | A written-out copy of an assembly needs no change in drawing | **Holds** for the mesh [run]. Picking and cutting only [read] |
| 5 | Ground is exactly level if every sample that can touch the rectangle has its height | **Holds** at all angles [run]. It broke after the drive's bed, and draft 2 changes the bed |
| 6 | Two level places 15 m apart fit on hills twice as high as those of the site | **Holds** [run]. On hills three times as high it is an error |
| 7 | The road can be fitted to levelled ground | **Holds** [run]: ten other lines, from 10 m nearer to 36 m further away, on two heights of hills |
| 8 | The existing masks keep plants clear of everything | **Broke** in 7 of 16 forests. With the masks of draft 2, none of 16 has a contact [run] |
| 9 | A host can register conversions from `coll` to `row` and from single values to `column`, and the bridge never calls them | **Holds** [run] with coredcc: edit, undo, saving, loading, bridge |
| 10 | The loop check finds every loop | **Not decided.** Such loops can be made, and nothing reports them today. The check isn't written |
| 11 | Mirrored parents and copies, sliders, and joints inside copied assemblies work | **Holds** [run] |
| 12 | The update of the blocks for an opened gate stays below 50 ms | **Holds** [run]: 16 to 25 ms, without the time to draw |

## 9. What the pressure test changed

- **The bed of the drive spares level places.** `terrain.level_along` gets three more inputs, and reports when it can't. In draft 1 it took up to 1.7 m of ground from under a building without a message.
- **Slopes hold at any distance.** Draft 1 stopped at 60 m, which left cliffs with gentle slopes.
- **Plants keep their crowns clear,** and not only their trunks. The mast is kept clear too.
- **`place.joint` gets columns** for the gap and both limits, because it can't get them after it is in a kept text.
- **Rows without a key** get different draw keys.
- **No rows and a failing op after the group:** an error instead of a crash.
- **The fence ends beside the gate posts.** Its last posts stood inside them.
- **`row.whole` and `row.text` are dropped,** and so is the limit of 65,536 rows. The site doesn't use the ops, and other limits stop a run long before that one.
- **The conversions are part of stage 1,** because they turned out to be simple. forgedcc is a stage of its own.
- **New times to keep** for the update of a document's blocks, and one for an unchanged table of buildings.
- **Checks:** F10b for plants by numbers, real moves of the road, the drawn ground in F11, and more cases in F2, F3, F7 and F9.

## For the owner

**Answered on 2026-12-28 (PD-042):** 1a, the drive. 2b, a pose for each copy, built now. 3a, the four extras wait. The questions as they were asked:

1. **How should the road reach the gate?** In the prototype a road passes the compound, and a paved drive leads from the gate to its shoulder. The drive is a separate slab, so there is a visible seam and no rounded corners where it meets the road.
   - **a. The drive as described.** No extra stage. **Recommended.** It is how such a site often looks, and the seam can be improved later.
   - **b. A road that ends at the gate.** The road builder needs a new kind of end. My estimate is one to two more stages.
   - **c. A real junction** with rounded corners and one surface. That is a plan of its own. The generators' plan has it after water.
2. **May all copies of a finished assembly look the same?** Example: a camera mast is put together once, with the camera looking left, and copied to 12 places. All 12 cameras then look left, and turning one turns all.
   - **a. Yes.** If each camera needs a direction of its own, the graph places 12 masts first and then attaches 12 cameras with 12 angles. That already works, as the two gate leaves show. **Recommended.**
   - **b. No, each copy gets its own angles.** One more op and about one more stage. Plan 4 foresaw this (each copy can have its own joint values), and the columns for it exist.
3. **May four things wait?** The tasklist also names arrays (parts in a row or circle), `merge` (two tables become one) and moving an outline inwards. And buildings from a table are rectangles here, while the first description of the buildings had any outline. The site uses none of the four.
   - **a. Yes.** Arrays, `merge` and other outlines are built when a generator needs them, and moving an outline inwards with plan 10. **Recommended.** Designed without a user, they would have to stay as they are once a kept text uses them.
   - **b. No.** About one more stage, or two with other outlines.
