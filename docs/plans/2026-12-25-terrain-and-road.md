# Procedural plan 7: a terrain tile with a road (G3)

- **Status:** draft 1, not pressure-tested, not approved.
- **Covers** rows 7 and 1 of the [tasklist](procedural-tasklist.md): stage 3 in [nodes.md](../design/procedural-generators/nodes.md#stage-3-terrain-and-roads-completes-g3), the generator G3 in
  [procedural-generators.md](../design/procedural-generators.md#g3-terrain-tile-with-a-road), and the road builder extraction, which gets no plan of its own.
- **Details:** [the ops](2026-12-25-terrain-and-road/ops.md), [the proof and the tests](2026-12-25-terrain-and-road/proof.md).
- **How claims are marked:** [read] in the source, [run] in an experiment, or **not checked**.
- **Questions for the owner** are [at the end](#for-the-owner).

## 1. Summary

A graph makes a square piece of ground from a grid of heights, and one road that crosses it: lanes, shoulders, and slopes that connect the road with the ground. The slope is a **cut** where the road lies below the ground, and a **fill** where it lies above.

- **The result is one `body`** with smooth faces: blocks of ground (50 m × 50 m), a face for each piece of lane and slope, and two faces that close the gap between slopes and blocks.
- **The road** can go from any edge of the tile to any edge. Its line is given by corner points and radii, and its heights by a table, or by the ground itself.
- **A user can change** the line, the heights, lane widths, the steepness of the slopes, materials, and the ground.
- **What stays the same:** blocks away from the road, and the ids of all pieces of lanes and slopes, also when the road moves.
- **New ops:** `terrain.grid`, `terrain.body`, `ground.height`, `curve.alignment`, `curve.profile`, `road.lane`, `corridor.fit`, `corridor.place`.
- **The largest finding:** the existing test code can't be used as it is. It refused all 120 random roads that were tried on ground with slopes up to 20%. A small change of the slope's shape fixes this ([decision 1](#2-the-main-decisions)).

**Not built here:**

| What | Who has it |
|---|---|
| Junctions, several roads in one tile, roads that end inside | A road network plan, not on the list yet |
| Bridges, tunnels, retaining walls. Where a slope finds no ground, the op refuses | The same |
| Tiles that fit together at their edges | The plan for large worlds, not on the list yet |
| Water, erosion, made-up landscapes | Plan 11 for water. Nobody has the others |
| Trees, and queries such as "how far from the road" | Plan 8 |
| A level pad under a building | Plan 9 |
| Crossfall that changes in bends, crash barriers that follow a bend | The first plan that needs them |
| Cutting the ground with a Boolean, such as for a cellar | Nobody. See question 2 |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | **The slope is never narrower than 1 m** (`verge`). Its foot stands √(verge² + (run · height)²) from the road's edge | The existing shape, where the slope shrinks to nothing between cut and fill. There the faces become thin triangles, and the code refuses most roads [run]. It also needs a station at each such place, so stations come and go when the road moves |
| 2 | **A slope is a surface of the existing kind `road3`** with two borders | `slope3`, which allows only a constant steepness between two places [read]. A new kind would change what saved files can hold |
| 3 | **The type `body` holds curved faces** ([below](#curved-faces-or-flat-triangles)) | Flat triangles: about 180 times as many faces and 32 times the file size [run]. A new type for ground: every op that takes a `body` would need a twin |
| 4 | **`road3` keeps its name** | `corridor3`. The name goes into the hash of every body and into each saved file, and a file with another name isn't read [read]. The rename would change all hashes, need a converter, and give nothing |
| 5 | **Row 1 becomes part of stage 5.** `curves/road_build.h` and `daylight_build.h`, which includes it, move to `gen/road/`, beside the new code. The surface kinds, also `slope3`, stay in `curves/`, because saved files can hold them | A plan of its own. Only tests use these files today [read], and what the ops need is known only now |
| 6 | **The road's line is given by corner points with radii** | A list of lengths and curvatures, as in the test code. There a change moves everything behind it |
| 7 | **`curve` gets one new kind of run, the bend** (transition, arc, transition) | A type of its own for road lines. Stations, and posts beside the road, would then need a second set of ops |
| 8 | **`corridor.fit` and `corridor.place` are two ops** | One op. The fit alone answers "how high is the bank" in 0.35 s, and it refuses a bad road before any face is made |
| 9 | **Ground is removed by faces and their neighbours** | By rows and columns of blocks, as in the test code, which allows only roads from west to east |
| 10 | **The run makes the quick check,** as `body.finish` does by default. The full check is a parameter | Always the full check: 38 to 46 s for a 2 km tile [run] |
| 11 | **The height samples are a parameter that points to a block** in a document | An input. A document can't connect a grid to an input [read] |

### Curved faces or flat triangles

2 km × 2 km, a sample every 5 m. The curved tile has the road, the flat one only ground.

| | Curved | Flat triangles |
|---|---|---|
| Faces | 1,801 | 320,000 |
| Saved | 2.3 MB | 72.7 MB |
| Making it, today | 6 to 7 s, goal 1 s | 5.8 s |
| Full check | 38 to 46 s | 8.3 s |
| One piece of lane, 50 m | One face with one id | Many triangles |
| How exact | 16 mm at the slope's foot, proven | Depends on the triangles |
| `body.realize`, Booleans | Not possible | Possible, not tried at this size |

- **Who loses with curved faces:** someone who wants to cut a hole into the ground, or join it with solids. Later an op could make flat triangles from a small part of a tile.
- **Who loses with flat triangles:** everyone who selects, saves or changes a road. A lane would have to be found again among thousands of triangles.
- **At 10 m** the flat tile has 80,000 faces, 18.2 MB, and takes 0.7 s. It loses ditches and banks that are smaller than that.

## 3. What was tried for this plan

C++ programs outside the repository, clang-cl with optimization, on one machine that was also building other things. One run each, so times can be off by a third or more. Unless stated: 2 km × 2 km, 401 × 401 samples at 5 m, blocks of 50 m, the grid of 2⁻¹³ m, and the road of the existing tests (11 m wide, cut to 9.4 m, fill to 6.6 m).

**Can a body hold such faces?** A prototype that writes surfaces and curves directly, without the editor:

| Tried | Ground only | With road, old slopes | With road, new slopes |
|---|---|---|---|
| Faces | 1,600 | 1,897 | 1,801 |
| Build, of that finding the spaces | 1.93 s, 1.91 s | 4.4 s, 4.39 s | 6 to 7 s, nearly all |
| Taken apart, renamed, renamed back: equal hash | Yes | Yes | Yes |
| Saved, size, loaded with equal hash | 1.99 MB, yes | 2.30 MB, yes | 2.35 MB, yes |
| Check of faces and edges | 8.9 s, no issue | 26.5 s, no issue | No issue |
| Full check | 14.3 s, no issue | 38.3 s, no issue | 46.1 s, no issue |
| Triangles, time | 386,503, 0.34 s | 383,431, 1.17 s | 383,329, 3.7 s |

- **Through the editor,** as the test code does it, ground alone takes 27 s.
- **When a body is renamed,** an edge can change its direction. Its range and the straight lines on the surfaces have to turn with it.
- **Doesn't show:** anything about the type `body` itself, its checks of spaces, or other compilers.

**Where the time goes:** a curve or surface is prepared again for every edge and face that uses it. For a long slope that takes 35 to 46 ms, 48 times on each side.

| Tried | Result |
|---|---|
| Edges: prepared once for each group of edges, in parallel | 0.62 to 0.72 s instead of 3.3 s |
| Points inside faces, as it is today | 2.3 to 3.8 s, of that nearly all for preparing. The ground's 1,513 faces take 0.08 s |

- **Doesn't show:** the whole step after the change. That it gets to about 1 s is an estimate.

**Does it work for other roads?** Random smooth ground, 40 roads for each steepness, 11 m wide, heights taken from the ground every 200 m plus 0.3 m. "Fits" means that the slopes were found and proven.

| Steepest typical ground | Old slopes | New slopes | New slopes, any edge to any edge |
|---|---|---|---|
| 5% | 0 of 40 | 40 of 40 | – |
| 10% | 0 of 40 | 40 of 40 | 40 of 40 |
| 20% | 0 of 40 | 31 of 40 | 40 of 40 |
| 35% | 0 of 40 | 2 of 40 | – |

- **Settings:** cut 1:2 and fill 1:3 in the first two columns, 1:1.5 and 1:2 in the last. Bends in the last column have radii from 370 m to 4 km.
- **Why the old ones failed:** up to 10%, always because of the places between cut and fill: too close together, too flat an angle, or a station less than 1 m from another. On steeper ground also because no ground was found.
- **Why new ones failed:** in all cases the slope found no ground within 40 m. That is a right refusal.
- **Built and checked** (faces and edges, not the full check): 11 of the new ones from west to east, and 16 of those from any edge to any edge. None had an issue.
- **Doesn't show:** real ground with steps or noise, bends tighter than 370 m, or how a road looks. All roads are the S-curve of the test road, with other radii and directions.

**Do ids stay?** Faces of the road tile with new slopes, after one change:

| Change | Unchanged | Same id, other shape | Gone | New |
|---|---|---|---|---|
| Road 1 m to the side | 1,511 | 290 | 0 | 0 |
| Road 20 m to the side | 1,489 | 290 | 22 | 15 |
| Road 2 m higher over 300 m | 1,749 | 52 | 0 | 0 |
| Whole road 4 m lower | 1,508 | 290 | 3 | 2 |
| Curvature 5% larger | 1,547 | 254 | 0 | 2 |
| Cut 1:1.5 instead of 1:2 | 1,739 | 62 | 0 | 2 |

- Everything that is gone or new is a block of ground. No piece of road or slope appeared or disappeared.
- **Doesn't show:** a change of the road's length by more than one step, where the names of stations matter.

**Other experiments**

| Tried | Result |
|---|---|
| 2,000 random lines from corner points, radii 60 to 560 m | 1,477 have room for their bends. Their end misses the last point by at most 6 · 10⁻¹² m. 0.4 ms each |
| One normal for each face, as `PlacedMesh` has it, against one for each corner | With one, every border of blocks and road pieces shows (picture `plan7-normals.png` in the artifact viewer). Normals for corners take 21 ms |
| Samples every 10 m | 1.33 MB, a third of the triangles |
| Heights rounded to 6 cm, samples every 2 m | The old code refuses the road. So heights must not be rounded coarsely |

## 4. What changes in the code

| Where | Change |
|---|---|
| `topo/face_skeleton.h`, `topo/regions/`, `topo/tess_cache` | Curves and surfaces are prepared once and used for all their edges and faces, in parallel. The results have to keep every bit |
| `shape/body.*` | `BodyParts` gets surfaces of faces, curves of their edges, lines on surfaces, and tolerances. They are written directly, as wires are since plan 6. A body without them keeps its bytes and its hash |
| `shape/placed_mesh.*`, `dcc/proc/generated_block.cc` | A normal for each corner, version 2 |
| `shape/realize.cc`, `shape/placed_part.cc` | Refuse bodies with curved faces |
| `shape/path.*`, `shape/stations.cc`, `shape/sweep.cc` | The bend. `sweep` refuses it |
| `gen/road/` | New: lanes, fit, placement, and `road_build.h` and `daylight_build.h` from `curves/`. In a target of its own, without coredcc (DEC-027). The directory `gen/` is new |
| `gen/terrain/` | New: `terrain`, its body, heights at points |
| `dcc/proc/` | A block with height samples, so that a document can hold a grid. None exists yet [read] |
| `tests/support/proc/` | The guessed ops of G3 go |

## 5. Stages

Each stage is for one fresh agent, and ends with its tests passing, a commit and a push.

1. **Speed in `topo/`:** preparing each curve and surface once, in parallel. Tests compare every bit with the old way. The stage also adds a benchmark that builds the tile of [section 3](#3-what-was-tried-for-this-plan) with road and new slopes directly, since the prototype isn't in the repository. **Then measure:** this tile has to build in 2 s, or the [stop rule](#7-times-memory-and-the-stop-rule) applies.
2. **Curved faces in `body`:** building, renaming, saving, hashing, checking; `PlacedMesh` with normals for corners; the refusals. Tested with small bodies that are made by hand.
3. **Ground:** the type `terrain`, its three ops, the block for samples. First pictures.
4. **The line:** bends in `curve`, `curve.alignment`, `curve.profile`, stations along bends.
5. **The road without ground faces:** the move to `gen/road/`, `road.lane`, `corridor.fit`, tested against random roads and a plain search.
6. **`corridor.place`:** every direction, all refusals, ids, random roads.
7. **The proof:** the graphs of [proof.md](2026-12-25-terrain-and-road/proof.md) as documents, as text, and without coredcc; the picture through `ubertopo.Generated`; measurements; a guide; the outcome; the kept text.

## 6. Risks

| Risk | Way out |
|---|---|
| A curved body is tessellated twice: to find its spaces, and to draw it | Accepted. If stage 1 misses its goal, keep the triangles of the first |
| A body gets new ids when it leaves a group, and is then built again, about 1 s for a tile | The proof keeps the tile outside of groups or makes a prototype in them. The guide says so |
| Any change of the road builds the whole tile again | Accepted for 2 km. Larger ground should be several tiles |
| Two terrain blocks meet with slightly different normals | Shows as a faint line, if at all. Then take the normals from the surface instead of the triangles |
| At the tile's edge the road ends at a right angle to itself, not along the edge. A road that crosses at a slant leaves a small step in the outline | Accepted: this plan has one tile. It has to be solved before tiles are put side by side |
| Real height data has steps and noise, and the slope's foot then needs many short pieces | Stage 5 tries a noisy grid. The number of pieces has a limit, with an error |
| The quick check misses a fault | The random roads of P5 run the check of faces and edges in the full tier |
| Blocks far from the road are small faces of 10 × 10 samples, all drawn | 383,000 triangles for a tile. A coarser version for distance is a later plan |

## 7. Times, memory, and the stop rule

For the 2 km tile. Goals are estimates.

| | Prototype now | Goal | Stop above |
|---|---|---|---|
| First run | about 12 s | 2.8 s | 5 s |
| One number of the road changed | about 10 s | 2.4 s | 4 s |
| Heights of the ground changed | about 12 s | 2.8 s | 5 s |
| Body, saved | 2.3 MB | 2.5 MB | 5 MB |
| Triangles and normals in memory | about 11 MB, calculated | 11 MB | 25 MB |

**Stop, write down what was found, and ask, if:**
- stage 1 can't build the tile with road in 2 s, or needs a change of any result;
- a body without curved faces would get another hash or other bytes;
- the full check finds a fault in a tile that `corridor.place` accepted, and the cause is the design;
- more than 1 in 20 random roads on ground up to 10% is refused, other than for one of the listed reasons;
- a time or size of the table is exceeded after stage 7;
- a stage needs a change of the text's grammar, of `proc/` outside `nodes/`, of coredcc or litestl, or of an owner decision.

## 8. Claims this plan depends on

| # | Claim | State |
|---|---|---|
| 1 | A body with `road3` and `heightfield` faces can be built directly, frozen, renamed, saved, loaded and checked | [run] with a complex. For the type `body` **not checked** |
| 2 | A slope can be a `road3` with two borders | [run]: full check on one tile, faces and edges on the random ones |
| 3 | With a least width of 1 m a road needs no special places between cut and fill | [run] on random smooth ground. Noisy ground **not checked** |
| 4 | Finding the spaces gets about 6 times faster if curves and surfaces are prepared once | Edges [run]. Faces and the whole **not checked** |
| 5 | That change keeps every bit of the result | Reasoned from the source, **not checked** |
| 6 | Renaming `road3` changes all hashes and makes saved files unreadable | [read] |
| 7 | The fit gives equal bits with every compiler, so the ops can be `Exact` | **Not checked.** Sines and cosines are `detmath`'s [read] |
| 8 | Paths without bends keep their saved form and hash | Reasoned, **not checked** |
| 9 | Only `sweep` and `curve.stations` read the runs of a path | [read] |
| 10 | Corner points with radii give a line that ends where it should | [run] |
| 11 | Ground can be removed by faces and neighbours, for a road in any direction | Any direction [run], but with rows and columns of blocks. By neighbours **not checked** |
| 12 | Two closing faces are enough, also for a long road at a slant | [run] on 16 roads |
| 13 | `PlacedMesh` can get normals for corners without a change in forgedcc | UberTopo copies the normals into its block today [read]. **Not checked** in forgedcc |
| 14 | Curved bodies pass `body`'s own check that every space has one name | **Not checked.** A tile is an open sheet with the outside on both sides |
| 15 | A document can hold 177,000 samples in a block and pass them as a grid | The bridge has the code for it [read]. No real op has used it |

## For the owner

1. **May the strip beside the road always be at least 1 m wide, also where road and ground have the same height?** I recommend yes. It costs a narrow strip of grass where the asphalt could touch the field directly. Without it nearly every road that follows the
   ground is refused: 120 of 120 in the test, on ground up to 20%.
2. **May the ground and the road be smooth curved faces, which can't be cut or joined with other solids?** I recommend yes. A tile then has 1,800 faces instead of 320,000, and a piece of lane is one face that can be selected. The price: nobody can dig a cellar into the
   ground until someone builds an op for that.
3. **May the surface kind `road3` keep its name, instead of becoming `corridor3`?** I recommend yes. A new name would change the hash of every body and make all saved files unreadable without a converter. The old name costs nothing but a word that is a little too narrow.

**Needs no answer unless you disagree:**
- **One road for each tile, from edge to edge.** Junctions, bridges and roads that end in the tile are refused with a message.
- **Row 1 of the tasklist is done inside this plan,** in stage 5.
- **The proof uses ground from a formula,** not real elevation data. Real data can be used through the same grid.
- **The full check isn't part of a normal run,** as with buildings. It takes about 40 s for a tile.
- **At the edge of the tile** a road that crosses at a slant leaves a small step.
