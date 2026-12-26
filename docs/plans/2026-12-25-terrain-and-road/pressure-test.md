# Plan 7: the pressure test of draft 1

Part of [the plan](../2026-12-25-terrain-and-road.md). 2026-12-25, by an agent that had the plan, the code and the prototype, but not the discussion. It wrote programs against the libraries as they are, and with changed copies of source files and of the prototype. Nothing of that is in the repository.

- **Marks:** [run] in an experiment, [read] in the source, [sim] a simulation of the rule in the text, without the real code.
- **Times** are from a busy machine. The fit that the plan gives as 0.35 s took 0.44 to 0.48 s here.
- **Tiles:** 2 km as in the plan, or 600 m with the same spacing and blocks, where the checks are faster.

**What held:** smooth curved faces, the slope as a `road3` with two borders, the least width of 1 m, tight bends, equal bits with two compilers, and the speed, which gets better than the goals.

**What broke:** the closing faces near a corner of the tile, the foot of the slope on ground with steps, and the names of stations.

## 1. The claims

| # | Claim | Result | How it was tried |
|---|---|---|---|
| 1 | A body can hold these faces | Survived for the complex, **not decided for the type `body`** | [read] `BodyParts` needs more than the plan lists, see [section 3](#3-what-is-missing) |
| 2 | A slope can be a `road3` with two borders | Survived | [run] Full check on more than 100 tiles of 600 m, with slopes to 35%, a road 21 m wide, and noise. The faults found on roads that keep away from themselves come from the closing faces, not from the slopes |
| 3 | With a verge of 1 m no special places are needed | Survived on smooth ground, **broke on ground with steps** | [run] Finding 2 |
| 4 | Finding the spaces gets about 6 times faster | Survived: **about 19 times** | [run] Build of the test tile 6.4 s → 0.35 s, triangles 3.4 s → 0.34 s. Edges and points alone give only 1.4 s, see finding 7 |
| 5 | That keeps every bit | Survived | [run] Complex, all points and all triangles of 5 roads, 102 MB, equal byte for byte. The new way run twice is equal too |
| 6 | Renaming `road3` changes hashes | Survived | [read] |
| 7 | The fit gives equal bits with every compiler | Survived for two compilers | [run] Fit, tolerances, vertices and flattened curves of 60 random roads: clang-cl and MSVC equal. **Not tried:** finding spaces and triangles with MSVC, Linux, ARM |
| 8 | Paths without bends keep their bytes | Not decided | [read] Possible, if the extra columns are left out. `points()` has a fixed list of columns today |
| 9 | Only `sweep` and `curve.stations` read the runs | Survived | [read] All uses of `Measured` |
| 10 | The line ends where it should | Not tried again | The author's run looks sound. Finding 6 is about what comes after |
| 11 | Ground can be removed by faces and neighbours | Not decided, and **not enough near a corner** | The prototype still goes by rows and columns. Finding 1 |
| 12 | Two closing faces are enough | **Broke** near corners, survived elsewhere | [run] Finding 1 |
| 13 | Normals for corners need no change in forgedcc | Survived | [read] `render/extract/read_mesh.cc` reads the attribute `normal` for each vertex |
| 14 | A tile passes the check that each space has one name | Survived | [run] No side of a face lies in a space other than the outside. [read] `check_rooms` accepts that |
| 15 | A document can hold the samples | Not decided | [read] only |

**Claims that the plan makes without a number**

| Claim | Result | How it was tried |
|---|---|---|
| The goals of 2.8 s and 2.4 s | Survived: about 1.6 s and 1.3 s, added up from the steps | [run] Ground 0.32, fit 0.46, faces 0.14, build 0.35, triangles 0.34 s |
| Bends tighter than 370 m work | Survived | [run] 2 km, 60 roads for each case: radii 100 to 370 m on 5, 10 and 20%, and radii 25 to 100 m. All fit |
| All pieces of lanes and slopes keep their ids when the road changes (P4) | **Broke** | [sim] Finding 3 |
| "A longer first part renames nothing behind it" | **Broke** | [sim] Finding 3 |
| At the edge there is "a small step" | **Broke:** up to 7 m on ground of 10%, up to 29 m beside a bank | [run] Finding 4 |
| Every refusal is on the list | **Broke:** four others were found | [run] Section 2 |
| The random roads of P5 find faults of the design | **Broke** for finding 1 | [run] The full check accepts these tiles |
| Verge of at least 1 m is needed | Not quite: 0.02 m fits 60 of 60, and 0.1 m passes the full check on 11 of 11 | [run] Question 1 |

## 2. Findings: inputs that fail

### 1. A road near a corner of the tile loses the corner, and no check notices

- **Input:** any road that comes so close to a corner that the block in the corner is removed. For example a road that cuts off a corner at a distance.
- **What happens:** the closing face goes straight from the last block that is left to the foot of the slope. The corner of the tile, and all ground outside that line, is missing.

| Random roads, ground 10% | Fit | A corner or more than 1,000 m² missing | Worst |
|---|---|---|---|
| 2 km tile, 400 roads | 400 | 33 (8%) | 424,136 m², a tenth of the tile |
| 600 m tile, 200 roads | 185 | 40 | – |

- **The full check finds no issue** in such tiles, for example one with 18,859 of 360,000 m² missing (picture `plan7-pressure-lost-corner.png` in the artifact viewer). They are correct surfaces, only not the whole tile. So P1, P5 and the quick check would all pass.
- **In some cases the closing face crosses itself,** and the build fails with "builder: NotProjectable": 3 of 200 roads in the run above. This message isn't on the list.
- **Cause:** step 4 of `corridor.place` knows the slope's foot and the blocks, but not the outline of the tile.

### 2. Steps in the ground: "side N can't be fitted"

- **Cause:** where the ground is locally steeper than the slope, the formula for the foot has several solutions. The code takes the first one. It jumps along the road, and no smooth line can follow it. After 10 rounds the fit gives up. The message isn't on the list of refusals.

| Ground (10% plus this) | Tile | Fit |
|---|---|---|
| Noise ±0.3 m at each sample | 2 km | 40 of 40 |
| Noise ±1 m | 2 km | 38 of 40, up to 1,550 pieces a side and 4.5 s |
| Terraces of 1 m | 2 km | 40 of 40 |
| Terraces of 4 m | 2 km | **0 of 40** |
| Field banks 3 m high, one sample wide, every 97 m | 2 km | **4 of 40** |
| One bank, 3 m high over 5 m | 600 m | 35 of 40 |
| One ditch, 3 m deep over 5 m | 600 m | 33 to 34 of 40 |
| One bank, 8 m high over 10 m | 600 m | 25 of 40 |
| One bank 3 m over 10 m, or a ditch 2 m over 5 m | 600 m | 40 of 40 |

- **These are ordinary landscapes:** terraced fields, dykes, railway banks. Closer samples make it more likely, since a wall of 1 m between two samples 1 m apart is steep enough.
- **The stop rule doesn't trigger,** because it counts only random smooth roads "on ground up to 10%". Stage 5 "tries a noisy grid", but nothing says what has to come out.
- **A way out that worked:** don't follow the first solution, but the smallest line above all of them whose distance from the road changes by at most 1 m for each metre of road, smoothed over 2 m. The foot is still proven to lie on the ground. Only the steepness differs near a jump, where the foot stands up to 16 m further out than the formula says.
  - Every case that couldn't be fitted now fits: 38 or 39 of 40 on the 600 m tile, and the rest is refused because the road doesn't divide the tile. 29 tiles with banks and terraces passed the full check.
  - It also needs fewer pieces and less time.

### 3. Names of stations change when the road changes

2,970 random lines of four points, radii 100 to 500 m, a row of the profile about every 200 m [sim]. Share of roads where at least one station appears or disappears. Each such station is about 6 faces.

| Change | Names of the plan | Names by section (below) |
|---|---|---|
| A point moved 10 cm | 3.7% | 0.1% |
| A point moved 1 m | 32% | 2% |
| A point moved 20 m | 96% | 36% |
| Radius 5% larger | 79% | 33% |
| Start 1 m further out | 47% | 1.1% |
| First part 37 m longer | 99%, up to 14 stations | 34% |

- **Cause:** a regular station is left out within 2 m of a special place. When the road gets longer, special places move past the regular ones, so names go and come back.
- **The plan's own table** doesn't show this. Its prototype used other names, and the plan says that changes of the length weren't tried.
- **Names by section:** the key of the special place before, and a number. The stations between two special places have equal distances, as `curve.stations` does with `even`. A name then only changes when the number of pieces in its own section does.
- **Two special places close together:** 32 of 2,981 lines have two within 2 m of each other, the closest 8 cm apart. The plan has no rule for that. It would make a lane piece 8 cm long.

### 4. The step at the edge of the tile isn't small

- The road ends at a right angle to itself. For a road that crosses the edge at a slant, a corner of its end lies outside the tile or inside it by:

| Road and ground | Largest | Typical |
|---|---|---|
| 11 m wide, 10% | 6 to 7 m | 3.3 m |
| 21 m wide, 20%, all at the same slant | 10.5 m outside, 13.3 m inside | 10 m |
| 11 m wide, beside banks of 8 to 12 m | 20 to 29 m | – |

- The plan's third risk and the last line for the owner call this "a small step".
- The plan also doesn't say where the first and the last point have to lie, and how far from the edge they may be.

### 5. Other inputs with a wrong or an unlisted message

| Input | What happens |
|---|---|
| A bend of 14 m radius on a bank of 5.5 m: the slope is wider than the radius | `corridor.fit` accepts it. Making the faces then fails with "road3: an outer border folds". The list has folding for lanes only, not for slopes |
| A road that runs along an edge, 30 m inside | Refused with "doesn't divide the tile". It does divide it, but no whole block is left on one side |
| A hairpin with both ends on one edge, 28 m apart | The same |
| A road 21 m wide on 35%, slanting across the edge | "builder: NotProjectable" |

### 6. The recipe for a road that follows the ground is refused

- `curve.stations` every 200 m has no station at the end, unless the length is a multiple of 200 m [read]. `curve.profile` refuses "heights that don't begin and end with the curve". So the four nodes in [ops.md](ops.md) and the proof's graph fail for nearly every line.
- With the spread `even` it works. Then there is also a row at each corner of the path, some of them very close together.
- **Two bends without a straight between them** (an S-curve, usual in real roads) make a run of length 0. `make_path` refuses runs below 1 cm [read].

### 7. Stage 1 needs one more thing for its speed

- With edges and points in faces prepared once, the build still takes 1.4 s. The last second is `curves::surface_kind_of`: its check of a `road3` entry is as slow as preparing it, and runs for each face. `warm_face_points` has to do that once for each surface, too.
- With only the first part, the build stays below the limit of 2 s for stage 1, but the whole run would be about 3.5 s, over the goal of 2.8 s.

## 3. What is missing

**In the proof**
- **Nothing compares the tile with its square.** The outline has to contain the four corners, and the area seen from above has to be that of the tile. This is the only check that would find finding 1.
- **P5 is expensive:** the check of faces and edges takes 41 to 50 s for a 2 km tile with a road. 600 roads are about 7 hours. A 600 m tile takes 4 to 6 s for the full check and finds the same faults.
- **No roads near corners or along edges, and no ground with steps** are asked for in P5.
- **"Comes back close to itself"** has no distance. The prototype has no such check. Of about 60 roads with radii of 15 to 40 m that may come near themselves, 51 passed the full check, and 3 were accepted by the fit and then failed when the body was built, with messages that aren't on the list. A road that crosses itself does that too. No overlap got through the full check.

**In the stages and the list of changes**
- **The kept data of the guessed G3:** `g3.graph.txt`, `g3.values.txt` and `g3.large.values.txt` use the guessed ops that the plan removes. `test_proc_run`, `test_dcc_proc_generators` and `test_dcc_proc_grids` read them, among them the only test of samples in a file. `procedural-ir-text.md` names them as its example. No stage says what replaces them.
- **`all_ops.txt`** gets lines for the new ops and types.
- **`BodyParts`:** also the range of each curve, a line on the surface for each side of an edge, and two tolerances for the skeleton. Wires set the same tolerance today, so a body with wires and curved faces needs a rule.
- **Reading a saved body builds it again** and compares the bytes [read]. So loading a tile costs a whole build. It isn't in the table of times.
- **`body_bytes`,** the estimate for the cache, doesn't know the samples and roads in a body, 1.3 MB or more.
- **A failed build runs the full check** to name the fault (`say_region_fault`) [read]. A refusal can then take 40 s.

**For whoever uses the tile**
- **The ground isn't a solid.** The tile is an open sheet, so nothing says that below it is earth. forgedcc's cut view doesn't fill it, since `closed.h` peels open triangles off [read]. A simulation can't ask whether a point is below ground. DEC-028 wants whatever makes a body to state that.

## 4. What I would change, the most important first

1. **Make the tile's outline part of `corridor.place`.** The road is cut along the edge of the tile, and the closing faces follow the edge and go through its corners. This solves findings 1 and 4 together. If the cut along the edge is too much for this plan, at least the corners have to be in the closing faces.
2. **Add the proof for it:** four corners and the area, for every random road.
3. **The foot of the slope is a line of limited slope above the solutions** (finding 2), with a refusal text for what still fails. Put terraces and banks into P5, with a share that has to fit, and into the stop rule.
4. **Name stations by section** (finding 3), with a rule for two special places close together: the later one gives way, or the pieces are joined. P4 then has to say "only in a section whose number of pieces changes".
5. **Say where a road begins and ends:** on or beyond the edge, and what is cut off. Give "close to itself" a distance, and "along the edge" its own message.
6. **`corridor.fit` checks the slopes for folding,** not only the lanes.
7. **`curve.profile`:** the recipe uses `even`, or the op holds the last height to the end. Allow bends that touch.
8. **Stage 1 also checks each surface only once.** The goals can go down, to about 2 s for a first run.
9. **P5 on a 600 m tile,** and one large tile for the times.
10. **Name the g3 files and their tests** in stage 7, and the other points of section 3 in stage 2.

## 5. The questions for the owner

| Question | Is it the right one? |
|---|---|
| 1. A strip of at least 1 m | Yes, but "nearly every road is refused without it" is true only for the old shape with width 0. A strip of 10 cm works as well [run]. So 1 m is a choice of looks, and `verge` can stay a parameter with a small lower limit |
| 2. Curved faces that can't be cut | The recommendation is right. **One cost is left out:** the ground has no inside, so a cut view shows a line instead of earth. The level pad of plan 9 meets the same limit as the cellar |
| 3. `road3` keeps its name | Yes, no cost was found |

**One question is missing:** may the tile have a ragged edge where the road leaves it? With draft 1 that is up to 7 m on gentle ground, not a small step. If change 1 is made, the question goes away.

## 6. Not decided

- The type `body` with curved faces, and removing ground by neighbours: neither exists as code.
- The changes in section 4 were tried only for the foot of the slope (in the prototype), the names (simulated) and the speed (in copies of the files). **The closing faces along the edge weren't tried.**
- Real height data. All ground here comes from formulas.
- Other compilers and processors for the triangles.

## 7. What draft 2 did with it

By the author of draft 2, with [more experiments](../2026-12-25-terrain-and-road.md#3-what-was-tried-for-this-plan). The text above is unchanged.

| Finding | Change |
|---|---|
| 1. Lost corners | Accepted. Closing faces follow the tile's edge and go through its corners. `corridor.place` compares the area with the square, and P10 also the corners and the outline. This was the untried part, and works |
| 2. Steps in the ground | Accepted: the foot is a line of limited change. It also has to cross the tile's edge only once, so its change is limited more there. Terraces, banks and noise are in P5 and the stop rule |
| 3. Names of stations | Accepted, **with one difference:** only the middles of bends are special places, not the ends of arcs and the rows of the profile. A radius 5% larger then renames stations on 7% of the roads instead of 41%. So two special places are rarely close, and the later station gives way |
| 4. The step at the edge | Accepted: road and slopes are cut along the edge. The line begins and ends on the edge or beyond it |
| 5. Wrong or unlisted messages | Accepted. Slopes are checked for folding. Roads along an edge or with both ends on one edge are built, unless a foot runs beside the edge. All known refusals are on the list |
| 6. The recipe for a road that follows the ground | Accepted, as an op of its own, `ground.follow`. With `even`, rows would lie close together at bends. Bends may touch |
| 7. Speed of stage 1 | Accepted: each surface is checked once |
| Section 3: the outline, P5, corners and steps | Accepted: P10, tiles of 600 m, new kinds of roads and ground |
| Section 3: no distance for "close to itself" | Accepted: 1 m, on the flattened outline |
| Section 3: `g3.*`, `all_ops.txt` | Accepted: stage 7, and every stage that adds ops |
| Section 3: `BodyParts`, `body_bytes`, a failed build | Accepted: stage 2. Straight edges need a tolerance too, which wasn't known. Wires and curved faces in one body are refused |
| Section 3: loading builds again | Accepted: in the table of times. Not measured |
| Section 3: the ground isn't a solid | Accepted: sides, bottom, and a space stated as solid |
| Question 1: `verge` as a parameter | Accepted, no question any more. **0.02 m doesn't work with the new foot:** 5 of 100 roads fit. The least is 0.1 m |
| Question 2: the cost that was left out | Accepted: the cut view is solved by the solid, the level pad is named in the question |
| Question 3: `road3` | No question any more, a line under "needs no answer" |
| The missing question about a ragged edge | Not needed, since the edge is straight |

**Rejected:** the ends of arcs and rows of the profile as special places (finding 3), and the lower limit of 0.02 m. Everything else is accepted.

**What the experiments found in addition**
- The checker's proof for a straight edge on a road's surface fails where the edge crosses a joint of the road's line. It needs a small change in `curves/deviation.cc`.
- A long piece of a tight bend can't be built, if the straight line between its ends cuts through a block. Such borders get more corners.
