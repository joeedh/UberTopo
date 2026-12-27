# Procedural plan 8: a vegetation stand (G4)

- **Status:** draft 1, not pressure-tested and not approved. Nothing is built.
- **Covers** row 8 of the [tasklist](procedural-tasklist.md): stage 4 in [nodes.md](../design/procedural-generators/nodes.md#stage-4-scatter-completes-g4), the generator G4 in
  [procedural-generators.md](../design/procedural-generators.md#g4-vegetation-stand), a size for each instance (PD-019), and the open item OI-PC-7 (queries that report what they read).
- **Details:** [the ops](2026-12-27-vegetation-stand/ops.md), [the proof and the tests](2026-12-27-vegetation-stand/proof.md).
- **How claims are marked:** [read] in the source, [run] in an experiment, [sim] in a simulation of a rule, or **not checked**.
- **Questions for the owner** are [at the end](#for-the-owner).

## 1. Summary

A graph covers ground with trees and shrubs. The user states the area, the species with their shares, how large the plants are, how much room each needs, and where none may stand: in a clearing, on a road and its slopes, or under a power line.

- **The plants are instances** of a few prototypes for each species, each with its own turn and size. forgedcc draws them as copies.
- **The stand record** describes the same plants as numbers, for simulations that treat vegetation as a volume (requirement R9): stems per hectare, heights, trunk diameters, and the leaf area in each layer of height. It is calculated from the plants that stand there, so the two forms can't contradict each other.
- **What stays the same when something changes:** a clearing, a density or a road that changes adds or removes plants. No other plant moves, turns, changes its species or gets another id.
- **New ops:** `sample.lattice`, `field.noise`, `random.value`, `random.direction`, `prune.spacing`, `query.inside`, `query.distance`, `corridor.clearance`, `aggregate`, `stand.layers`, `profile.area`.
- **Before the ops,** tables of 100,000 rows have to become faster. The way is tried: the ops measured get 1.6 to 68 times faster ([section 3](#3-what-was-tried)).

**Not built here:**

| What | Who has it |
|---|---|
| Branches, leaves, growth. A plant is a trunk and a closed crown, turned round an axis | Nobody yet |
| Grass and crops as geometry | Nobody yet. Research recommends a layer of numbers for them |
| Coarser forms for distance | The plan for large worlds, not on the list yet |
| A species that depends on height, slope or water | The graph can do some of it with the ops here (`ground.height` gives the slope). No op of its own |
| Plants that make room for each other across two stands | One stand can hold several areas and species. Two graph groups don't know of each other |
| Sizes that differ by direction | Nobody ([question 2](#for-the-owner)) |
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
| 7 | **A plant is one closed body** made by `revolve` from one outline, trunk and crown together. Classes of its faces say what is trunk and what is crown | Trunk and crown as two parts: twice the instances. Two closed shells in one body: that is two spaces, and such bodies aren't drawn as copies [read] |
| 8 | **The leaf area comes from the prototypes' bodies:** the crown's volume in each layer of height, times the leaf area in a cubic metre of crown | Formulas for ellipsoids and cones beside the real shape. They could differ from what is drawn |
| 9 | **`stand.record` is a group, not an op.** Only the layers need an op | One op with a fixed set of numbers |
| 10 | **`corridor.clearance` measures from the foot of the slope** | The distance from the road's line. Slopes are up to 40 m wide and differ from place to place, so trees would stand on them |
| 11 | **Faster ids come first,** as stage 1 | Later. Every measurement of the other stages would show the sorting instead of the ops |

### A moved road

The core's design ([section 3.8](../design/procedural-core.md#38-dependencies-are-dynamic-and-region-keyed)) says that a query records the region it read, that an edit makes only those results invalid whose region it touches, and that the cache needs keys with ranges for this. **This plan recommends not to build that,** for these reasons:

- **The cache isn't built the way that text assumes.** A result is found by the content of its inputs [read]. Nothing is ever marked as invalid, so there is nothing to attach a region to.
- **Most of the effect is there already:**
  - Points, species, sizes, spacing, heights and placements don't depend on the road (decision 1), so none of their ops runs again.
  - If the road moves where it touches no plant, the column of flags is equal to the old one. Everything after it is then found in the cache.
- **What is left is small.** A moved road runs five or six ops on 85,000 rows again. Stage 1 brings each to between 3 and 30 ms. The road itself takes 1.9 s.
- **It can still be added later.** An op can keep results for parts of its input with `OpCall::keep`, which exists since 2026-12-26 and was not known when section 3.8 was written. The key is then the content of what was read in a region. That needs no change of the cache.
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
| `proc/nodes/place/placement.*`, `place_mate.cc` | The column `scale`: read, checked, in the matrix and in connectors. The name is no longer refused |
| `shape/join/realize.cc`, `shape/draw/`, `shape/wire/wire_list.cc` | They take the matrix from the placement [read], so a size should need no change. Tests have to show it |
| `proc/nodes/scatter/` | New: `sample.lattice`'s points, noise, random numbers and directions, spacing, `aggregate`. No geometry |
| `shape/scatter/` | New: what needs a `profile`, a `curve` or a `body`: areas, distances, `stand.layers` |
| `gen/road/` | New: `corridor.clearance`. It uses `RoadFrame::locate`, which exists |
| forgedcc | A new pin, pictures and one test. No other change is expected |

## 5. Stages

Each stage is for one fresh agent, and ends with its tests passing, a commit and a push. New ops also go into `all_ops.txt`.

1. **Faster ids.** Remedy 2, with the memory counted. Ids that an op makes are sorted once and not twice. All committed hashes stay. **Then measure** against the table in section 3.
2. **A size for each instance.** The column, connectors, `place.mate`, `body.realize`, the drawn mesh and copies, wires, picking. Tested against bodies that are made in that size.
3. **Scatter:** `sample.lattice`, `profile.area`, `field.noise`, `random.value`, `random.direction`, `prune.spacing`. Spacing is compared with a plain version, on random points and in other orders of rows.
4. **Queries:** `query.inside`, `query.distance`, `corridor.clearance`. Compared with a dense search.
5. **The record:** `aggregate` and `stand.layers`. Compared with exact volumes of cones and cylinders.
6. **The proof:** the graphs of [proof.md](2026-12-27-vegetation-stand/proof.md) as documents, as text and without coredcc, measurements, a guide, the outcome, and the kept text. Then the pin in forgedcc with pictures, first ones after stage 3.

## 6. Risks

| Risk | Way out |
|---|---|
| The grid shows as a pattern, because each cell has one point | Each point can lie anywhere in its cell, and spacing thins them. Pictures after stage 3 show it. If it does: two points for each cell, with the number in the id |
| Another spacing of the grid renames all plants | It has to: they are other points. The guide says to set it once and to use a mask for density |
| Plants beside a clearing have gaps | Accepted (decision 1) |
| Spacing takes plants of one species for those of another | They share one table on purpose. Two tables don't know of each other. The guide says so |
| A kept sorted list costs memory: up to 16 bytes for each id, 7 MB for 444,000 rows | Lists that are in order already need none |
| 444,000 candidates go through several ops before spacing | Estimated below. Points every 5 m give 160,000 |
| A stand on steep ground: trunks stand upright, and one side of the foot hangs in the air | The graph can lower each plant a little by the slope. The guide shows it |
| Sizes in `body.realize` round corners to the grid, so faces can bend | As with turned parts today: the op counts them |

## 7. Times, memory, and the stop rule

For a 2 km tile with points every 3 m: 444,000 points and about 84,000 plants before the masks. The estimate adds up section 3 and is rough.

| | Estimate | Goal | Stop above |
|---|---|---|---|
| First run of the stand | 1.6 to 1.9 s | 2.5 s | 5 s |
| The road moved: the stand's ops alone | 0.1 s | 0.2 s | 0.5 s |
| Another limit for the noise | 0.1 s | 0.2 s | 0.5 s |
| Another shape of one species | 0.2 s | 0.3 s | 0.6 s |
| Update of the block in forgedcc | 0.3 s | 0.4 s | 0.8 s |
| Memory of all values of the stand | not estimated | 300 MB | 512 MB, the cache's limit |

**Stop, write down what was found, and ask, if:**
- stage 1 changes a hash, an id, a key or a text, or doesn't bring `column.math` with 100,000 rows below 10 ms;
- a size needs a change of coredcc, litestl or the graph text's grammar;
- a plant that isn't touched by a change gets another id, place, turn, size or species, and the cause is the design;
- a time or a size of the table is exceeded after stage 6.

## 8. Claims this plan depends on

| # | Claim | State |
|---|---|---|
| 1 | Kept sorted lists change no id, hash or key | [run] for five test programs |
| 2 | They bring simple ops on 100,000 rows from about 60 to about 3 ms | [run] |
| 3 | Masks after spacing remove no other plant | Follows from the order. [sim] |
| 4 | An effect of spacing ends within a few radii | [sim]: 17.6 m at most, with radii up to 4 m. There is no proven limit |
| 5 | forgedcc draws 85,000 copies of generated bodies in under 0.1 s on a graphics card | [run] with posts |
| 6 | A plant from one `revolve` is one space and has 100 triangles or more | [read]. **Not run** |
| 7 | `Placements::matrix` is the only place where a size has to enter, beside `frame_on` and `place.mate` | [read] for `realize`, the drawn mesh, copies and picking |
| 8 | `RoadFrame::locate` finds the place on the road for points near it, given a good start | [read] |
| 9 | The cache finds results by the content of their inputs, and nothing by region | [read] |
| 10 | The volume of a body below a height is a cubic polynomial between two neighbouring heights of its corners | Follows from flat faces |

## For the owner

1. **May the plan close OI-PC-7 without ranged keys in the cache?** You accepted section 3.8 of the core's design, which asks for them, so this needs your decision. **Recommended: yes.** A moved road leaves all other plants alone either way, and costs about 0.1 s for the stand. The [reasons](#a-moved-road) are above, with what it doesn't solve.
2. **Is one size for each instance enough, the same in all directions?** And should a part that is attached to a resized one keep its own size? **Recommended: yes to both.** A lamp on a pole that is 20% larger stays a normal lamp, at the right place. The other way would be to pass the size on, as `mirrored` is passed on.
