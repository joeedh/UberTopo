# Procedural plan 8: a vegetation stand (G4)

- **Status:** draft 2, after a [pressure test](2026-12-27-vegetation-stand/pressure-test.md), **approved** on 2026-12-28 with both recommendations (PD-041). **Built** on 2026-12-28, all stages, and merged the same day. The [outcome](2026-12-27-vegetation-stand-outcome.md) has the times, what differs from this plan and what is open. How to use it: [procedural-vegetation.md](../design/procedural-vegetation.md). [What the test changed](#9-what-the-pressure-test-changed).
- **Covers** row 8 of the [tasklist](procedural-tasklist.md): stage 4 in [nodes.md](../design/procedural-generators/nodes.md#stage-4-scatter-completes-g4), the generator G4 in
  [procedural-generators.md](../design/procedural-generators.md#g4-vegetation-stand), a size for each instance (PD-019), and the open item OI-PC-7 (queries that report what they read).
- **Details:** [the ops](2026-12-27-vegetation-stand/ops.md), [the proof and the tests](2026-12-27-vegetation-stand/proof.md).
- **How claims are marked:** [read] in the source, [run] in an experiment, [sim] in a simulation of a rule, or **not checked**.
- **Questions for the owner** are [at the end](#for-the-owner).

## 1. Summary

A graph covers ground with trees and shrubs. The user states the area, the species with their shares of the seedlings, how large the plants are, how much room each needs, and where none may stand: in a clearing, on a road and its slopes, or under a power line.

- **The plants are instances** of a few prototypes for each species, each with its own turn and size. forgedcc draws them as copies.
- **The stand record** describes the same plants as numbers, for simulations that treat vegetation as a volume (requirement R9): stems per hectare, heights, trunk diameters, and the leaf area in each layer of height. It is calculated from the plants that stand there and from their shapes. Only the trunk diameters are numbers that the user gives.
- **What stays the same when something changes:** a clearing, a density or a road that changes adds or removes plants. No other plant moves, turns, changes its species or gets another id.
- **What does change more than one might expect:** knobs that act before the spacing. One percent more oak replaces about 5% of the plants, and the shares that stand differ from those of the seedlings ([section 3](#3-what-was-tried)).
- **New ops:** `sample.lattice`, `field.noise`, `random.value`, `random.turn`, `column.by_text`, `column.join_text`, `prune.spacing`, `query.inside`, `query.distance`, `corridor.clearance`, `aggregate`, `stand.measure`, `stand.layers`, `profile.area`.
- **Before the ops,** tables of 100,000 rows have to become faster. The way is tried: the ops measured get 1.2 to 68 times faster ([section 3](#3-what-was-tried)).

**Not built here:**

| What | Who has it |
|---|---|
| Branches, leaves, growth. A plant is a trunk and a closed crown, turned round an axis | Nobody yet |
| Grass and crops as geometry | Nobody yet. Research recommends a layer of numbers for them |
| Coarser forms for distance | The plan for large worlds, not on the list yet |
| A species that depends on height, slope or water | The graph can do some of it with the ops here (`ground.height` gives the slope). No op of its own |
| Plants that make room for each other across two stands | One stand can hold several areas and species. Two graph groups don't know of each other |
| Sizes that differ by direction | Nobody ([question 2](#for-the-owner)) |
| One table of species that the user edits as a whole | Nobody yet. The graph gives each species its numbers with `column.by_text`, one list for each kind of number |
| Swamps and deserts | Plan 11 has water. Shrubs with much room between them work now |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | **Spacing first, masks after.** Plants compete for room as if the whole ground were covered. Then clearings, roads and densities take plants away | Masks first, as [nodes.md](../design/procedural-generators/nodes.md#4-check-of-the-order) has it. A wider mask then lets new plants push out old ones: 3,195 of 43,820 old plants went when 11,835 came. In the order chosen here, none of 42,132 went and 8,681 came [sim]. Plants beside a road can then have slightly larger gaps |
| 2 | **A point's place, id and random choices come from its cell** in a grid that is fixed in the world | A list of random points, where one more point changes all later ones |
| 3 | **`prune.spacing` goes by priority:** the point with the highest one stays, all that are too close to it go, then the next. Equal priorities go by id | Dropping every point that has a stronger neighbour. It is simpler and looks only one neighbour far, but leaves a cover of 25% instead of 42% [sim] |
| 4 | **"Too close" means closer than the sum of two radii,** and each row has its own radius | One distance for all. Large trees and shrubs need different room |
| 5 | **No ranged keys in the cache.** What a moved road has to run again is limited by the order of the ops and by content keys ([below](#a-moved-road)) | Keys with a region for each result ([question 1](#for-the-owner)) |
| 6 | **The size is one number for each instance,** in the column `scale`. It applies first, in the part's own space | Three numbers: a size that differs by direction, together with a turned child, gives a shear, which a frame can't hold. Rebuilding the prototype for each size: 85,000 bodies |
| 6a | **All lengths that a user types stay in metres.** A gap of `place.mate` and a shift of `place.turn` don't grow with the size. Positions of connectors do | Scaling them too, which would happen by itself if `frame_on` took the size |
| 6b | **The prototype is looked up after the spacing,** and only the radius before it | One lookup at the start. Another shape of a plant would then run the spacing again: 1,685 ms against 324 ms in the test's graph [run] |
| 7 | **A plant is one closed body** made by `revolve` from one outline, trunk and crown together. Classes of its faces say what is trunk and what is crown | Trunk and crown as two parts: twice the instances. Two closed shells in one body: that is two spaces, and such bodies aren't drawn as copies [read]. A plant also needs 100 triangles to be drawn as copies. The plants of the proof have 16 segments and at least 126, and a test counts the copies |
| 8 | **The leaf area comes from the prototypes' bodies:** the crown's volume in each layer of height, times the leaf area in a cubic metre of crown | Formulas for ellipsoids and cones beside the real shape. They could differ from what is drawn |
| 9 | **`stand.record` is a group, not an op.** Only the measuring of bodies needs ops: `stand.measure` and `stand.layers` | One op with a fixed set of numbers |
| 10 | **`corridor.clearance` measures from the foot of the slope:** the level distance to the nearest place of the road with its slopes (draft 2 had it straight across the road, changed in [stage 7](2026-12-27-vegetation-stand-outcome/stage-7-queries.md)) | The distance from the road's line. Slopes are up to 40 m wide and differ from place to place, so trees would stand on them |
| 11 | **Faster ids come first,** as stage 1 | Later. Every measurement of the other stages would show the sorting instead of the ops |

### A moved road

The core's design ([section 3.8](../design/procedural-core.md#38-dependencies-are-dynamic-and-region-keyed)) says that a query records the region it read, that an edit makes only those results invalid whose region it touches, and that the cache needs keys with ranges for this. **This plan recommends not to build that,** for these reasons:

- **The cache isn't built the way that text assumes.** A result is found by the content of its inputs [read]. Nothing is ever marked as invalid, so there is nothing to attach a region to.
- **Most of the effect is there already:**
  - Points, species, sizes, spacing, heights and placements don't depend on the road (decision 1), so none of their ops runs again.
  - If the road moves where it touches no plant, the column of flags is equal to the old one. Everything after it is then found in the cache.
- **What is left is small.** A moved road runs five or six ops on 85,000 rows again. Stage 1 brings each to between 3 and 30 ms. The estimate was 1.9 s for the road itself and 0.3 s for the block's update in forgedcc.
  - **Measured at the end,** on 2 km: 0.57 s for the road, 0.29 s for the stand, and 1.24 s for the whole update of the block, of which 0.36 s are the mesh and the copies.
- **It can still be added later.** An op can keep results for parts of its input with `OpCall::keep`, which exists since 2026-12-26 and was not known when section 3.8 was written. The key is then the content of what was read in a region. That needs no change of the cache. Nobody has tried it for a query yet.
- **What this doesn't solve:** an op with one large result, such as the whole tile's body, is still made again as a whole. The way out for large worlds is several tiles, and not ranged keys.

## 3. What was tried

Programs outside the repository, or changes that were taken back. clang-cl with optimization, one machine, and other sessions building at times.

**Faster ids.** Remedy 2 of the [evaluator's outcome](2026-12-23-evaluator-core-outcome/stage-8-proof.md#where-a-run-with-100000-rows-spends-its-time): a list of ids keeps its sorted order, and sorted lists are compared side by side. Time of a run with one op, in ms:

| Op | 100,000 rows, now | 100,000 rows, with the change | 444,000 rows, with the change |
|---|---|---|---|
| `attr.join`, equal ids | 129 | 1.9 | 11 |
| `attr.join`, 100 parents, 11 columns | 90 | 27 | 128 |
| `filter`, half of the rows | 86 | 27 | 129 |
| `column.math` with a number | 58 | 2.7 | 8.9 |
| `random.pick` | 61 | 9.1 | 43 |
| `place.at` | 147 | 91 | 446 |
| `place.move` | 115 | 20 | 89 |

- The tests of placements, of the facade, of random graphs and of the kept texts passed with it, so the hashes they compare are unchanged.
- `test_proc_coll_types` failed in five checks of memory: the change didn't count the sorted lists. Stage 1 has to.

**Scatter rules,** 2 km × 2 km, radii from 1.5 to 4 m [sim]:

| Points every | Points | Left after spacing | Ground covered by the circles |
|---|---|---|---|
| 5 m | 160,000 | 64,965 | 36% |
| 3 m | 444,451 | 83,600 | 42% |
| 2 m | 1,000,000 | 97,835 | 47% |

- **The order of the rows doesn't matter:** reversed, not one point differs.
- **How far an effect reaches:** the same points, with half of the ground taken away, 10 seeds, 2 kinds of radii, 3 spacings. The farthest plant that differed was 17.6 m from the border. With points every 3 m, about 6 to 7 plants for each 100 m of border differed.
- **Noise** with 3 octaves takes 69 ms for 444,451 points. One octave goes from −0.69 to 0.66, and half of all values lie between about −0.12 and 0.12.
- **Spacing** took 0.6 s for 444,451 points and 2 s for a million, in a simple version that compares all neighbours. Comparing only with points that stay should need less; **not checked**.

**Shares and knobs** [sim, from the pressure test], radii of 4, 3 and 1.5 m, sizes from 0.7 to 1.3, large plants first, 58,307 plants:

| | Oak | Pine | Hazel |
|---|---|---|---|
| Share of the seedlings | 40% | 30% | 30% |
| Share of the plants that stand | 47% | 16% | 37% |

| Change | Old plants gone |
|---|---|
| Share of oak from 0.40 to 0.41 | 5 to 6% |
| Largest size from 1.30 to 1.31 | 5% |
| Radius of the oak from 4.0 to 4.1 m | 16% |
| Another seed for the size | 83% |
| Masks, turns, another shape with the same radius | none, except where a mask takes them |

The guide gets both tables, and the record gives the shares that stand.

**forgedcc today,** with rows of round posts of about 190 triangles from the existing ops, 1024 × 768, all as copies [run]:

| | 10,000 | 85,000 |
|---|---|---|
| Graph, first run, 31 ops | 151 ms | 1,876 ms |
| Update of the block after it | 31 ms | 291 ms |
| First picture, graphics card | 29 ms | 93 ms |
| Unchanged picture, graphics card | 24 to 30 ms | 26 to 28 ms |
| Unchanged picture, WARP | 0.63 s | 3.4 s |
| Another prototype: graph, block | 9 and 32 ms | 83 and 304 ms |

So drawing a large stand needs nothing new. A picture of one without a graphics card takes seconds.

## 4. What changes in the code

| Where | Change |
|---|---|
| `proc/run/ids.*`, `proc/value/object.h`, `proc/nodes/columns/collection*` | Sorted lists of ids are kept, compared side by side, and counted by `bytes` |
| `proc/nodes/place/placement.*`, `place_mate.cc`, `place_move.cc`, `assembly.*` | The column `scale`: read, checked, in the matrix and in connectors. The name is no longer refused. `placement_matrix` gets the size as an argument without a default, so that the compiler finds every caller. `AssemblyInstance` has it too |
| `shape/draw/placed_faces.cc` | The area and the normal that a face reports. Today they assume that a placement only turns, moves and mirrors |
| `shape/join/realize.cc`, the rest of `shape/draw/`, `shape/wire/wire_list.cc` | They take the matrix from the placement [read], so a size should need no change. Tests have to show it |
| `proc/nodes/scatter/` | New: `sample.lattice`'s points, noise, random numbers and directions, `column.by_text`, spacing, `aggregate`. No geometry |
| `shape/scatter/` | New: what needs a `profile`, a `curve` or a `body`: areas, distances, `stand.measure`, `stand.layers` |
| `gen/road/` | New: `corridor.clearance`. It uses `RoadFrame::locate`, which exists |
| forgedcc | A new pin, pictures and one test. No other change is expected |

## 5. Stages

Each stage is for one fresh agent, and ends with its tests passing, a commit and a push. New ops also go into `all_ops.txt`.

1. **Faster ids.** Remedy 2, with the memory counted. Ids that an op makes are sorted once and not twice. All committed hashes stay. **Then measure** against the table in section 3.
2. **The main graph as text,** with the new ops declared in a test but not built. It has to pass the checks of names and types. This finds missing ops now and not at the end.
3. **A size for each instance, in `proc/`:** the column, the matrix, connectors, `place.mate`, `place.turn`, assemblies.
4. **A size in what is shown:** faces' areas and normals, the drawn mesh and copies, wires, picking, `body.realize`. Tested against bodies that are made in that size.
5. **Points and randomness:** `sample.lattice`, `profile.area`, `field.noise`, `random.value`, `random.turn`, `column.by_text`, `column.join_text`.
6. **`prune.spacing`,** compared with a plain version, on random points and in other orders of rows. **Then a first picture** from a local build of forgedcc, to look for patterns.
   - **6b. Less bookkeeping of ids** (added after stage 6): another limit for the noise took 0.64 s, above the limit of 0.5 s in section 7, and only 0.08 s of it were the ops.
7. **Queries:** `query.inside`, `query.distance`, `corridor.clearance`. Compared with a dense search of the same definition.
8. **The record:** `aggregate`, `stand.measure`, `stand.layers`. Compared with exact volumes of cones and cylinders.
9. **The proof:** the graphs of [proof.md](2026-12-27-vegetation-stand/proof.md) as documents, as text and without coredcc, all checks, and the measurements.
   - **9b. Faster updates of the block** (added after stage 9, approved by the owner on 2026-12-28): a block keeps the triangles of a body as long as it shows that body, and the feet of a road's slopes are found in parallel.
10. **The end:** the guide, the outcome, the kept text, the pin in forgedcc, a test there, and pictures.

## 6. Risks

| Risk | Way out |
|---|---|
| The grid shows as a pattern, because each cell has one point | Each point can lie anywhere in its cell, and spacing thins them. The picture after stage 6 shows it. If it does: two points for each cell, with the number in the id |
| Another spacing of the grid renames all plants | It has to: they are other points. The guide says to set it once and to use a mask for density |
| Plants beside a clearing have gaps | Accepted (decision 1) |
| The whole output fails above 16,777,216 faces, counted with the copies. For 84,000 plants that is about 200 faces each | The proof's plants have 65 to 81. The guide names the limit |
| Plants with fewer than 100 triangles go into the mesh. 28,000 such pines among 84,000 plants make the update take 0.6 s and more | The guide says how many segments to use. The limit itself was approved with [repeated bodies](2026-12-26-bodies-as-copies.md) and stays |
| forgedcc cuts at most 20,480 copies in one plane, so a level cut leaves plants out | A vertical plane. The guide names the limit |
| Spacing has no greatest reach. If the priority follows height or position, a change can reach 75 m [sim] | The proof uses the plant's size. `ops.md` and the guide say so |
| Spacing takes plants of one species for those of another | They share one table on purpose. Two tables don't know of each other. The guide says so |
| A kept sorted list costs memory: up to 16 bytes for each id, 7 MB for 444,000 rows | Lists that are in order already need none |
| 444,000 candidates go through several ops before spacing | Estimated below. Points every 5 m give 160,000 |
| A stand on steep ground: trunks stand upright, and one side of the foot hangs in the air | The trunks of the proof begin 0.3 m below the ground, and those of the hazels 0.1 m (stage 7). The guide says so |
| Sizes in `body.realize` round corners to the grid, so faces can bend | As with turned parts today: the op counts them |

## 7. Times, memory, and the stop rule

**What was measured** is in the [outcome](2026-12-27-vegetation-stand-outcome.md#times-and-memory). Two goals of 0.2 s are missed, and no stop limit.

For a 2 km tile with points every 3 m: 444,000 points and about 84,000 plants before the masks. The estimate adds up section 3 and is rough.

| | Estimate | Goal | Stop above |
|---|---|---|---|
| First run of the stand | 1.6 to 1.9 s | 2.5 s | 5 s |
| The road moved: the stand's ops alone | 0.1 s | 0.2 s | 0.5 s |
| Another limit for the noise | 0.1 s | 0.2 s | 0.5 s |
| Another shape of one species, looked up after the spacing | 0.2 s | 0.3 s | 0.6 s |
| Update of the block in forgedcc | 0.3 s | 0.4 s | 0.8 s |
| Memory of all values of the stand | not estimated | 300 MB | 512 MB, the cache's limit |

**Decided by the owner on 2026-12-28, after stage 9:**
- The stop limit of 0.8 s for the update of the block doesn't count the rebuilding of the road and the ground.
- About 1.2 s for a moved road on the 2 km tile is accepted.

**Stop, write down what was found, and ask, if:**
- stage 1 changes a hash, an id, a key or a text, or doesn't bring `column.math` with 100,000 rows below 10 ms;
- a size needs a change of coredcc, litestl or the graph text's grammar;
- a plant that isn't touched by a change gets another id, place, turn, size or species, and the cause is the design;
- a time or a size of the table is exceeded in stage 9.

## 8. Claims this plan depends on

| # | Claim | State before building | After building |
|---|---|---|---|
| 1 | Kept sorted lists change no id, hash or key | [run]: four test programs passed. A fifth failed only in its checks of memory | Held |
| 2 | They bring simple ops on 100,000 rows from about 60 to about 3 ms | [run] | Held |
| 3 | Masks after spacing remove no other plant | Follows from the order. [sim] | Held. The tests of S1 to S4 check it |
| 4 | An effect of spacing ends within a few radii | [sim]: 18.7 m at most if the priority is the size. **False in general:** 75 m if it follows position | **False in general.** 33.5 m at most in 100 stands with the size as the priority, and 97 m if it follows position |
| 5 | forgedcc draws 85,000 copies of generated bodies in under 0.1 s on a graphics card | [run] with posts | Held for 85,000 posts. The stand has 39,744 plants |
| 6 | A plant from one `revolve` with 16 segments and two slopes or more in the crown is one space and has 100 triangles or more | [run]. With 12 segments a simple pine has 70 | Held: 158 triangles. With 10 segments they have 98 and aren't copies |
| 7 | A size has to enter in the places that section 4 lists, and nowhere else | Draft 1 missed two. [run] for `realize` and the drawn mesh, [read] for picking and forgedcc | Held in UberTopo (stage 4) |
| 8 | `RoadFrame::locate` finds the place on the road for points near it, given a good start | [run]: 77,000 places on 7 roads | Not needed. The clearance is the distance to the road's outline |
| 9 | The cache finds results by the content of their inputs, and nothing by region | [read] | Held |
| 10 | The volume of a body below a height is a cubic polynomial between two neighbouring heights of its corners | [run]. It holds for bent faces too, if each has fixed triangles | Held. `stand.measure` and `stand.layers` refuse curved faces |

## 9. What the pressure test changed

A fresh agent tested draft 1 against the code and with programs of its own. Nothing blocked the plan. All 15 findings are in [its report](2026-12-27-vegetation-stand/pressure-test.md).

| Finding | Change |
|---|---|
| 1, high: a face's area and normal, and `AssemblyInstance`, miss the size | Section 4, stages 3 and 4, check S11 |
| 2, high: plants with few triangles aren't copies | Decision 7, risks, claim 6, a check of the number of copies |
| 3, high: another shape would run the spacing again | Decision 6b, the order in the proof's graph |
| 4: gaps and shifts would grow with the size | Decision 6a |
| 5: shares and knobs | Section 1 and the tables in section 3 |
| 6: the reach of spacing has no limit | Risks, claim 4, `ops.md` |
| 7: a limit equal to the threshold empties the stand | The input is called `farthest` and is 50 m if not given. Since stage 7, points beyond it get a value that is greater than `farthest` |
| 8: the clearance wasn't defined where a road has several places near a point | It is the distance to the nearest place of the road with its slopes (stage 7) |
| 9: the record depended on the order of rows | Sums go in the order of the ids, rows are sorted |
| 10: stages too large | Ten stages, and the graph as text in stage 2 |
| 11, 12: limits of the output and of cuts | Risks |
| 13: two grids could agree by accident | The spacing is part of the draw key, `prune.spacing` has a seed |
| 14: the record claimed too much | `stand.measure` takes heights and crowns from the bodies. The guide says what the area is |
| 15: wording | S11 has a tolerance, claim 10, question 1 |
| The graph needed long chains for numbers of each species | `column.by_text` |

**Not checked by anyone when this was written:**

| What | Now |
|---|---|
| Sizes on wires | Tested in stage 4 |
| Sizes in a cut | Only forgedcc's own test of cut copies, not the stand |
| Stage 1's memory | Counted and tested in stage 1 |
| `query.distance` at bends | Tested in stage 7: right to 1 mm |
| Whether the grid shows as a pattern | Look at the pictures from above, which are made in forgedcc. No test measures it |

## For the owner

1. **May the plan close OI-PC-7 without ranged keys in the cache?** You accepted section 3.8 of the core's design, which asks for them, so this needs your decision. **Recommended: yes.** A moved road leaves all other plants alone either way, and costs about 0.1 s for the stand and 0.3 s for the block's update. The road itself takes 1.9 s. (These were estimates. [The measured times](#a-moved-road) are 0.29, 0.36 and 0.57 s.) The [reasons](#a-moved-road) are above, with what it doesn't solve.
2. **Is one size for each instance enough, the same in all directions?** And should a part that is attached to a resized one keep its own size? **Recommended: yes to both.** A lamp on a pole that is 20% larger stays a normal lamp, at the right place. The other way would be to pass the size on, as `mirrored` is passed on.
