# Procedural plan 7: a terrain tile with a road (G3)

- **Status:** **approved** by the owner on 2026-12-26 with both recommendations ([PD-035 to PD-037](../procedural-decisions.md#pd-035-to-pd-037-plan-7-a-terrain-tile-with-a-road-2026-12-26)), and **built**, all seven stages ([outcome](2026-12-25-terrain-and-road-outcome.md)). It is merged (UberTopo#28, forgedcc#126). This is draft 2, after a [pressure test](2026-12-25-terrain-and-road/pressure-test.md) of draft 1. No fresh agent has checked the changes of draft 2. Those that decide the design were tried by its author ([section 3](#3-what-was-tried-for-this-plan)).
- **Covers** rows 7 and 1 of the [tasklist](procedural-tasklist.md): stage 3 in [nodes.md](../design/procedural-generators/nodes.md#stage-3-terrain-and-roads-completes-g3), the generator G3 in
  [procedural-generators.md](../design/procedural-generators.md#g3-terrain-tile-with-a-road), and the road builder extraction, which gets no plan of its own.
- **Details:** [the ops](2026-12-25-terrain-and-road/ops.md), [the proof and the tests](2026-12-25-terrain-and-road/proof.md), [the pressure test](2026-12-25-terrain-and-road/pressure-test.md) with [what draft 2 did with it](2026-12-25-terrain-and-road/pressure-test.md#7-what-draft-2-did-with-it).
- **How claims are marked:** [read] in the source, [run] in an experiment, [sim] in a simulation of a rule, or **not checked**.
- **Questions for the owner** are [at the end](#for-the-owner).

## 1. Summary

A graph makes a square piece of ground from a grid of heights, and one road that crosses it: lanes, shoulders, and slopes that connect the road with the ground. The slope is a **cut** where the road lies below the ground, and a **fill** where it lies above.

- **The result is one `body`,** a solid piece of earth with smooth faces on top: blocks of ground (50 m × 50 m), a face for each piece of lane and slope, and two faces that close the gap between slopes and blocks. Its four sides and its bottom are flat.
- **From above the tile is always exactly its square.** Road and slopes are cut along the edge, wherever and at whatever angle they cross it.
- **The road** can go from any edge of the tile to any edge, also back to the same one or through a corner. Its line is given by corner points and radii, and its heights by a table, or by the ground itself.
- **A user can change** the line, the heights, lane widths, the steepness of the slopes, materials, and the ground.
- **What stays the same:** blocks away from the road, and nearly all ids of pieces of lanes and slopes, also when the road moves ([which may change](2026-12-25-terrain-and-road/proof.md#which-ids-may-change-p4)).
- **New ops:** `terrain.grid`, `terrain.body`, `ground.height`, `ground.follow`, `curve.alignment`, `curve.profile`, `road.lane`, `corridor.fit`, `corridor.place`.

**Not built here:**

| What | Who has it |
|---|---|
| Junctions, several roads in one tile, roads that end inside | A road network plan, not on the list yet |
| Bridges, tunnels, retaining walls. Where a slope finds no ground, the op refuses | The same |
| Tiles whose roads and heights fit together at their edges | The plan for large worlds, not on the list yet |
| Water, erosion, made-up landscapes | Plan 11 for water. Nobody has the others |
| Trees, and queries such as "how far from the road" | Plan 8 |
| A level pad under a building | Plan 9. It can't be cut into the ground with a Boolean (question 1) |
| Crossfall that changes in bends, crash barriers that follow a bend | The first plan that needs them |
| Cutting the ground with a Boolean, such as for a cellar | Nobody (question 1) |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | **The slope is never narrower than `verge`,** 1 m unless changed | The existing shape, where the slope shrinks to nothing between cut and fill. There the code refuses most roads [run], and stations come and go when the road moves |
| 2 | **The slope's foot is a line of limited change above the wanted foot** | The first solution at each place. It jumps at terraces and banks, and no smooth line follows it: 0 of 40 roads on terraces of 4 m [run] |
| 3 | **Road and slopes are cut along the tile's edge** by short straight edges that lie exactly on it | A road that ends at a right angle to itself. It leaves steps of up to 29 m in the outline [run], and the ground couldn't get flat sides |
| 4 | **The ground is a solid** with sides and a bottom (question 2) | An open sheet. A cut view would show a line instead of earth, and nothing would say that earth is below. The solid costs 5 faces, 6 KB and no measurable time [run] |
| 5 | **Stations are named by the last bend before them and a number.** Only the middle of a bend is a special place | A number along the whole road. Then a radius 5% larger renames stations on 79% of roads, now on 7% [sim]. With special places at the ends of arcs it is 41% |
| 6 | **A slope is a surface of the existing kind `road3`** with two borders | `slope3`, which allows only a constant steepness between two places [read]. A new kind would change what saved files can hold |
| 7 | **The type `body` holds curved faces** ([below](#curved-faces-or-flat-triangles)) | Flat triangles: about 180 times as many faces and 32 times the file size [run]. A new type for ground: every op that takes a `body` would need a twin |
| 8 | **`road3` keeps its name** | `corridor3`. The name goes into the hash of every body and into each saved file, and a file with another name isn't read [read] |
| 9 | **Row 1 becomes part of stage 5.** `curves/road_build.h` and `daylight_build.h`, which includes it, move to `gen/road/`, beside the new code. The surface kinds, also `slope3`, stay in `curves/`, because saved files can hold them | A plan of its own. Only tests use these files today [read] |
| 10 | **The road's line is given by corner points with radii,** and `curve` gets one new kind of run, the bend | A list of lengths and curvatures, where a change moves everything behind it. A type of its own for road lines, which would need a second set of ops for stations |
| 11 | **A road that follows the ground is one op,** `ground.follow` | A recipe of four nodes. It failed for nearly every line, since `curve.stations` has no row at the end |
| 12 | **`corridor.fit` and `corridor.place` are two ops,** and the fit finds every bad road | One op. The fit alone answers "how high is the bank" before any face is made |
| 13 | **Ground is removed by faces and their neighbours** | By rows and columns of blocks, as in the test code |
| 14 | **The run makes the quick check,** as `body.finish` does by default. The full check is a parameter | Always the full check: 40 to 60 s for a 2 km tile [run] |
| 15 | **The height samples are a parameter that points to a block** in a document | An input. A document can't connect a grid to an input [read] |

### Curved faces or flat triangles

2 km × 2 km, a sample every 5 m. The curved tile has the road, the flat one only ground.

| | Curved | Flat triangles |
|---|---|---|
| Faces | 1,800 | 320,000 |
| Saved | 2.6 MB | 72.7 MB |
| Full check | 40 to 60 s | 8.3 s |
| One piece of lane, 50 m | One face with one id | Many triangles |
| How exact | 16 mm at the slope's foot, proven | Depends on the triangles |
| `body.realize`, Booleans | Not possible | Possible, not tried at this size |

- **Who loses with curved faces:** someone who wants to cut a hole into the ground, or join it with solids. Later an op could make flat triangles from a small part of a tile.
- **Who loses with flat triangles:** everyone who selects, saves or changes a road. A lane would have to be found again among thousands of triangles.

## 3. What was tried for this plan

C++ programs outside the repository, clang-cl with optimization, on one machine that was also building other things, so times can be off by a third or more. All of them make a `Complex` directly. **None uses the type `body` or an op.** 2 km tiles have 401 × 401 samples, 600 m tiles the same spacing and blocks. "Fits" means that the slopes were found and proven.

**Draft 1 and its pressure test**

| Tried | Result |
|---|---|
| Curved faces in a complex, built without the editor | Renamed, saved and loaded with an equal hash; full check without an issue |
| Old shape of the slopes, random roads on 5 to 20% | 0 of 120 fit |
| Each curve and surface prepared once, instead of for each edge and face | Build of the 2 km tile 6.4 s → 0.35 s, triangles 3.4 s → 0.34 s, every bit equal |
| Fit with clang-cl and MSVC, 60 roads | Equal bits |
| 2,000 random lines from corner points | Those with room for their bends end within 6 · 10⁻¹² m of the last point. 0.4 ms each |
| One normal for each face, against one for each corner | With one, every border of blocks and road pieces shows. Normals for corners take 21 ms |

**Draft 2: the road cut along the edge.** 11 m wide, ground 10% unless stated, heights from the ground every 200 m plus 0.3 m, radii 100 to 1,000 m. In **every** open tile that was made, more than 3,000, the area is exactly the square's and all four corners are there.

| Roads | Fit and placed | Checked without an issue |
|---|---|---|
| Any edge to any edge, 2 km | 395 of 400 | Faces and edges: 15. Full: 1 |
| The same, 600 m | 199 of 200 | Full: all 199 |
| Near a corner, 5 to 125 m from it | 187 of 200 | Full: 40 |
| Aimed at a corner, less than 14 m from it | 203 of 250 | Full: 120. A corner lies inside the road in about half of them |
| Along an edge, 15 to 75 m inside | 183 of 200 | Full: 40 |
| Both ends on one edge | 188 of 200 | Full: 40 |
| Bends that touch, or with 0.01 to 10 cm between them | 195 of 200, 98 of 100 | Full: 65 |
| Radii 15 to 60 m, half of the roads across a bank 5 m high | 583 of 600 | Full: 411 |
| Hairpins, radii 15 to 80 m, that may come back to themselves | 203 of 450. 187 come within 1 m of themselves | Full: all 203, after a change (below) |
| Ground 5%, 20% | 200 of 200, 196 of 200 | Full: 30 |
| Ground 35%, road 21 m wide | 75 of 100. For the others the slope finds no ground | Full: 10 |

- **What is refused:** roads that only touch a corner, roads whose slope runs along the edge, and slopes that find no ground.
- **It needs a small change of the checker** ([section 4](#4-what-changes-in-the-code)). Without it 6 of 8 roads can't be cut, since the proof fails where a transition or an arc begins inside the cut.
- **A cut** has 12 to 20 edges for both ends together, and 60 in the worst case.
- **One hairpin was accepted by the fit and then failed when it was built.** The straight line between two corners of a slope's foot, 150 m apart, cut through a block that stays. Now a border that bends more than 1 m away from this line gets more corners. After that all 450 roads were tried again.

**Draft 2: ground with steps,** 600 m, 100 roads each

| Ground, 10% plus this | Draft 1 | Now | Full check |
|---|---|---|---|
| Terraces of 1 m, 4 m | 40 of 40, **0 of 40** (2 km) | 99, 98 | 30 without an issue |
| Banks 3 m high, one sample wide, every 97 m | **4 of 40** (2 km) | 99 | 20 |
| One bank 3 m over 5 m, 8 m over 10 m | 35, 25 of 40 | 99, 99 | 20 |
| One ditch 3 m over 5 m | 33 of 40 | 99 | 10 |
| Noise ±0.3 m, ±1 m | 40, 38 of 40 (2 km) | 100, 99 | 20 |

**Draft 2: `verge`.** 0.1 m and 0.25 m: 99 of 100 roads, 30 full checks each without an issue. 0.02 m: 5 of 100, and 2 of these 5 fail the check. So 0.1 m is the least that is allowed.

**Draft 2: solid ground.** 107 tiles, one of them 2 km and 40 with a road at a corner: full check without an issue, and exactly one space beside the outside.

| 2 km tile, the same three roads | Open sheet | Solid |
|---|---|---|
| Faces | 1,791 to 1,824 | 5 more |
| Build with finding the spaces | 0.42 to 0.46 s | 0.43 to 0.47 s |
| Saved | 2.55 to 2.63 MB | 6 KB more |
| Triangles | 383,000 to 384,000 | 3,200 more |

- **forgedcc's cut view** [read]: it drops triangles that enclose nothing, so an open sheet gives a line. A closed mesh whose space is marked as solid gives a filled face. `BodyParts` can state that already.
- **Not checked:** how long the cut view takes with 387,000 triangles.

**Station names:** 3,000 random lines [sim], [the table](2026-12-25-terrain-and-road/ops.md#the-road).

## 4. What changes in the code

| Where | Change |
|---|---|
| `topo/face_skeleton.h`, `topo/regions/`, `topo/tess_cache` | Curves and surfaces are prepared once and used for all their edges and faces, in parallel. Each surface is also checked only once (`surface_kind_of`), which gives 1 s of the 6. The results have to keep every bit |
| `curves/deviation.cc` | The proof for a straight edge on a road's surface stops at a joint of the road's line. It has to look at each side of the joint by itself, as it does for curved edges. About 15 lines, tried in a copy |
| `shape/body.*` | `BodyParts` gets surfaces of faces, curves of edges with their range, a line on the surface for each side of an edge, a tolerance for each edge, **also straight ones,** and the two tolerances of the skeleton. A body without them keeps its bytes and its hash |
| The same | **Wires and curved faces can't be in one body:** wires set the skeleton's tolerance to another value [read]. No op makes such a body, and `build_body` refuses it |
| The same | `body_bytes`, the estimate for the cache, counts samples and roads, 1.3 MB or more for a tile |
| The same | A build that fails names the reason without the full check, if the body has curved faces |
| `shape/placed_mesh.*`, `dcc/proc/generated_block.cc` | A normal for each corner, version 2 |
| `shape/realize.cc`, `shape/placed_part.cc` | Refuse bodies with curved faces |
| `shape/path.*`, `shape/stations.cc`, `shape/sweep.cc` | The bend. `sweep` refuses it |
| `gen/road/` | New: lanes, fit, placement, and `road_build.h` and `daylight_build.h` from `curves/`. In a target of its own, without coredcc (DEC-027). The directory `gen/` is new |
| `gen/terrain/` | New: `terrain`, its body, heights at points, `ground.follow` |
| `dcc/proc/` | A block with height samples, so that a document can hold a grid. None exists yet [read] |
| `tests/support/proc/`, `tests/data/proc/` | The guessed ops of G3 go, and the files `g3.*` are [replaced](2026-12-25-terrain-and-road/proof.md#the-tests) |

## 5. Stages

Each stage is for one fresh agent, and ends with its tests passing, a commit and a push. Stages that add ops also add them to `all_ops.txt`.

1. **Speed in `topo/`:** preparing and checking each curve and surface once, in parallel. Tests compare every bit with the old way. The stage also adds a benchmark that builds the tile of [section 3](#3-what-was-tried-for-this-plan) directly, since the prototype isn't in the repository. **Then measure:** this tile has to build in 1 s, or the [stop rule](#7-times-memory-and-the-stop-rule) applies.
2. **Curved faces in `body`:** building, renaming, saving, hashing, checking; the change in `deviation.cc`; `body_bytes`; the message of a failed build; the rule for wires; `PlacedMesh` with normals for corners; the refusals. Tested with small bodies made by hand, one of them with a road cut at a slant across a joint.
3. **Ground:** the type `terrain`, `terrain.grid`, `terrain.body` as a solid, `ground.height`, the block for samples. First pictures, with forgedcc's cut view.
4. **The line:** bends in `curve`, `curve.alignment`, `curve.profile`, `ground.follow`, stations along bends.
5. **The road without ground faces:** the move to `gen/road/`, `road.lane`, `corridor.fit` with the crossings and the station names, all its refusals, tested against random roads, ground with steps, and a plain search.
6. **`corridor.place`:** the cut, the closing faces, the sides, ids, random roads with their area and corners.
7. **The proof:** the graphs of [proof.md](2026-12-25-terrain-and-road/proof.md) as documents, as text, and without coredcc; the picture through `ubertopo.Generated`; the files that replace `g3.*` and the tests that read them; measurements; a guide; the outcome; the kept text.

## 6. Risks

| Risk | Way out |
|---|---|
| A curved body is tessellated twice: to find its spaces, and to draw it | Accepted. If stage 1 misses its goal, keep the triangles of the first |
| Loading a saved tile builds it again and compares the bytes [read] | Accepted: about 0.7 s, estimated. The time is in the table of [section 7](#7-times-memory-and-the-stop-rule) |
| A body gets new ids when it leaves a group, and is then built again | The proof keeps the tile outside of groups or makes a prototype in them. The guide says so |
| Any change of the road builds the whole tile again | Accepted for 2 km. Larger ground should be several tiles |
| Two terrain blocks meet with slightly different normals | It showed clearly. Since stage 3 the normals of ground come from the surface, and since stage 6 those of lanes and slopes too |
| Slopes beside steps, and where a road crosses the edge at a slant, are flatter than asked for | The guide shows it. The limit on the foot's change can become a parameter later |
| Real height data differs from the formulas that were tried | `corridor.fit` refuses with a place. Many short pieces cost time: noise of ±1 m makes the fit 2.7 times slower |
| The quick check misses a fault | The random roads of P5 run the full check on a fifth of the tiles |
| Blocks far from the road are small faces of 10 × 10 samples, all drawn | 387,000 triangles for a tile. A coarser version for distance is a later plan |

## 7. Times, memory, and the stop rule

For the 2 km tile. "Prototype" is added up from the steps that were measured, on a busy machine. **As built,** smooth ground meets all goals, and ground with bumps of 0.6 m is at the limits of the last column ([table](2026-12-25-terrain-and-road-outcome.md#times-and-sizes)).

| | Prototype | Goal | Stop above |
|---|---|---|---|
| First run | 2.2 s | 2.5 s | 4 s |
| One number of the road changed | 1.9 s | 2.1 s | 3.5 s |
| Heights of the ground changed | 2.2 s | 2.5 s | 4 s |
| A saved tile loaded | not measured | 0.7 s | 1.5 s |
| Body, saved | 2.6 MB | 2.7 MB | 5 MB |
| Triangles and normals in memory | about 11 MB, calculated | 11 MB | 25 MB |

**Stop, write down what was found, and ask, if:**
- stage 1 can't build the tile with road in 1 s, or needs a change of any result;
- a body without curved faces would get another hash or other bytes;
- the full check finds a fault in a tile that `corridor.place` accepted, or a tile isn't its square, and the cause is the design;
- fewer random roads are built than [P5](2026-12-25-terrain-and-road/proof.md#random-roads-p5) asks for, on smooth ground or on ground with steps;
- a time or size of the table is exceeded after stage 7;
- a stage needs a change of the text's grammar, of `proc/` outside `nodes/`, of coredcc or litestl, or of an owner decision.

## 8. Claims this plan depends on

"PT" is the pressure test of draft 1, "D2" the experiments for draft 2.

| # | Claim | State |
|---|---|---|
| 1 | A body with `road3` and `heightfield` faces can be built directly, renamed, saved, loaded and checked | Survived for a complex (PT, D2), and for the type `body` (stage 2, tests). In stage 7 also from a graph, with the full check of the 2 km tile |
| 2 | A slope can be a `road3` with two borders | Survived (PT, D2): about 1,380 full checks without an issue |
| 3 | A least width is enough, no special places are needed | **Broke** on ground with steps (PT). Holds with the limited foot (D2, and stage 5 as built: 540 random roads), on ground from formulas |
| 4 | Finding the spaces gets much faster if curves and surfaces are prepared once | Survived: 19 times (PT), if each surface is also checked once |
| 5 | That keeps every bit | Survived (PT), and as built in stage 1 (test) |
| 6 | Renaming `road3` changes all hashes | Survived [read] |
| 7 | The fit gives equal bits with every compiler | Survived for clang-cl and MSVC (PT), with draft 1's fit. The fit as built (stage 5) uses only sums, products, square roots, minima and maxima, and its tests have hashes that CI compares on other compilers. The proof's graphs have hashes too (stage 7). Triangles with MSVC **not checked** |
| 8 | Paths without bends keep their saved form and hash | Survived (stage 4, tests): hashes from before the change, of paths from every way of making them |
| 9 | Only `sweep` and `curve.stations` read the runs of a path | Survived (stage 4): all ops were read. `curve.stations` follows bends, and `sweep` refuses them |
| 10 | Corner points with radii give a line that ends where it should | Survived (stage 4, tests): random lines agree with a numerical integration to 0.1 µm, and to 0.5 mm where bends touch |
| 11 | Ground can be removed by faces and neighbours | Survived (stage 6, tests), by neighbours: 512 random roads in any direction, along edges and through corners |
| 12 | Two closing faces are enough | **Broke** near corners (PT). Holds if they follow the tile's edge (D2, and stage 6 as built: 512 random roads) |
| 13 | `PlacedMesh` can get normals for corners without a change in forgedcc | Survived (stage 3, pictures). The normals had to come from the surface, or lines show between blocks |
| 14 | Curved bodies pass `body`'s own check that every space has one name | Survived (stage 2, tests): a solid tile of 2 km and smaller ones pass it, with one space stated as solid |
| 15 | A document can hold 177,000 samples in a block and pass them as a grid | Survived (stage 3, tests): the block `ubertopo.Heights` and `terrain.grid`. A changed sample takes 2 ms and 368 bytes of undo. The large tile of the proof does this too, and its text names the samples by hash (stage 7) |
| 16 | New: road and slopes can be cut along the tile's edge at any angle above 6°, also through a corner | Survived (D2), with the change in `deviation.cc`. As built too (stage 6): 512 random roads have exactly the area of their tile, and 127 full checks found no fault. Changes of a road along an edge keep all other ids (stage 7) |
| 17 | New: that change of the proof is right | Survived (stage 2): `test_curves_deviation` has edges that must be refused, also some that the old proof accepted |
| 18 | New: the names of stations stay unless a section's number of pieces changes | Survived (stage 5, tests): 300 random lines, each change once. Small moves of a point change stations on more roads than simulated (3.7% instead of 1.2% for 1 m), but at most as many at once. [Table](2026-12-25-terrain-and-road-outcome/stage-5-fit.md#names-of-stations-claim-18) |
| 19 | New: the ground can be a solid | Survived (stage 3): `terrain.body` states one solid space, and the cut view shows earth |

## For the owner

**Both are answered with yes** (2026-12-26): PD-035 and PD-036.

1. **May the ground and the road be smooth curved faces, which can't be cut or joined with other solids?** I recommend yes. A piece of ground of 2 km × 2 km then has 1,800 faces instead of 320,000, takes 2.6 MB instead of 73 MB, and a piece of lane is one face that can be selected. The price: nobody can dig a cellar or a level building site into the ground until someone builds an op for that.
2. **Should the ground be a solid block of earth, with sides and a bottom, instead of a thin sheet?** I recommend yes, 20 m deep unless changed. A cut through the scene then shows earth below the road, and a simulation can ask whether a point is below ground. The price is small: five more faces, and no measurable time. What it doesn't bring: also a solid block can't be cut (question 1).

**Needs no answer unless you disagree:**
- **A strip of at least 1 m beside the road** (`verge`), also where road and ground have the same height. It can be set down to 0.1 m.
- **The internal name `road3` stays,** though it now also describes slopes. Another name would change the hash of every body and make saved files unreadable.
- **Slopes can be flatter than asked for** beside a terrace or a bank, and where the road leaves the tile at a slant.
- **One road for each tile, from edge to edge.** Junctions, bridges and roads that end in the tile are refused with a message.
- **Row 1 of the tasklist is done inside this plan,** in stage 5.
- **The proof uses ground from a formula,** not real elevation data. Real data can be used through the same grid.
- **The full check isn't part of a normal run,** as with buildings. It takes 40 to 60 s for a tile.