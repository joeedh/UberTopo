# Plan 8: pressure test

Tests draft 1 of [the plan](../2026-12-27-vegetation-stand.md), [ops.md](ops.md) and [proof.md](proof.md) at commit eff3a53.

- **[run]:** I ran an experiment. **[sim]:** I simulated the rule in a program of my own. **[read]:** I read it in the source. **[estimate]** and **[not checked]** say what they say.
- Paths in the evidence are below `source/ubertopo/`, unless they begin with `forgedcc`.
- Nothing in the library was changed. For the tests of `scale`, I built copies of the sources outside the checkout, with the size in `Placements::matrix` and `frame_on`, as section 4 of the plan describes.

## 1. The result

- **Nothing blocks the plan.** The order "spacing first, masks after", faster ids first, the queries on the road and the volume formula hold.
- **Three findings are high.** Each breaks something that the plan states, and each has a small fix:
  - A size does not reach everything through `Placements::matrix`. A generated face reports a wrong area and a normal that isn't of length 1 (finding 1).
  - Simple plants have fewer than 100 triangles and are not drawn as copies. The update of the block then takes at least 0.6 s, where the plan estimates 0.3 s (finding 2).
  - The proof graph looks up the prototype before the spacing. Changing one plant's shape then runs the spacing again, and the 0.3 s goal can't be met (finding 3).
- **The ten claims:** four hold (3, 8, 9, 10), two break (6, 7), one holds only for the priority that the proof uses (4), and three I couldn't check fully (1, 2, 5).
- **The main graph can be written** with the existing ops and the new ones. It needs some detours, but no other new op (part 4).

## 2. Findings

### 1. High: a size is missing in two more places

- **What is wrong:** claim 7 says that `Placements::matrix`, `frame_on` and `place.mate` are the only places. There are two more.
- **`face_facts`** (`shape/draw/placed_faces.cc`, near line 192, with the comment "a placement only turns, moves and mirrors"):
  - It takes the area of a flat face from the body without the matrix, and multiplies the normal by the matrix without making its length 1 again. [read]
  - These are the `area` and `normal` that a user or script sees for a generated face (`dcc/proc/generated_faces.cc`). [read]
  - Measured on the oak [run]:

    | Size | Area it reports | Area drawn | Length of the normal |
    |---|---|---|---|
    | 0.5 | 144.99 m² | 36.25 m² | 0.5 |
    | 1 | 144.99 m² | 144.99 m² | 1 |
    | 2 | 144.99 m² | 579.97 m² | 2 |

  - Curved faces of a body that is drawn as copies have the same fault in their area. [read]
- **`AssemblyInstance::matrix()`** (`proc/nodes/place/assembly.h`, line 44) makes its own matrix from the frame and the mirroring. For a tree of size 2, the top is at 10 m by this function and at 20 m by `Placements::matrix`. [run] Only tests call it today, but it is the reader that is meant for hosts. [read]
- **What I would change:**
  - Add both places to the table in section 4, and add the area and the normal of a picked face to S11.
  - Let `placement_matrix` take the size as an argument without a default. The compiler then finds every caller.

### 2. High: simple plants are not drawn as copies

- **What is wrong:** claim 6 says that a plant from one `revolve` has 100 triangles or more. That depends on the outline and on `segments`, whose default is 12.
- **Evidence** [run], triangles for each plant. The limit is 100 (`shape/draw/body_mesh.h`, line 22):

  | Plant | 8 segments | 10 | 12 (default) | 16 |
  |---|---|---|---|---|
  | Oak, crown with 4 slopes | 78 | 98 | 118 | 158 |
  | Pine, one cone | 46 | 58 | **70** | **94** |
  | Pine, two cones | 78 | 98 | 118 | 158 |
  | Hazel | 62 | 78 | **94** | 126 |

- **What it costs** for 84,000 plants [run], `build_placed_mesh` alone, without coredcc and forgedcc:

  | Plants | Copies | Triangles in the mesh | Memory | Time |
  |---|---|---|---|---|
  | All with 12 segments; the pine has one cone | 28,000 | 4.6 million | 348 MB | 590 to 640 ms |
  | All with 16 segments; the pine has two cones | 84,000 | 0 | 17 MB | 133 to 143 ms |

- The plan's 0.3 s for the block was measured with posts of about 190 triangles. The goal is 0.4 s and the stop is at 0.8 s. The first row above needs 0.6 s before coredcc and forgedcc do anything.
- **A related trap:** `body.finish` has `empty` as the default for `inside`. Such plants were never drawn as copies in my runs. [run] The proof does set `solid`, but a user can forget it.
- **What I would change:**
  - State the rule in the guide, and give the proof's plants at least 100 triangles, checked by a test that counts the copies.
  - Or let the limit depend on how often a body is placed. A body of 70 triangles that is placed 28,000 times is worth a copy. That is a change of `shape/draw`, and forgedcc's side would need a check.

### 3. High: the prototype is looked up before the spacing

- **What is wrong:** step 2 of the main graph (proof.md, line 10) looks up the prototype for all 444,000 points. A changed prototype runs every op again that gets a table with it (procedural-placements.md, tasklist "From plan 4"). That includes `prune.spacing`.
- **Evidence** [run], a graph of the main one's shape with today's ids. A `filter` stands in for the spacing:

  | Prototype looked up | Ops run again | Whole run | In the ops |
  |---|---|---|---|
  | Before the spacing | 27 | 1,685 ms | 245 ms |
  | After the spacing | 22 | 324 ms | 51 ms |

- Spacing itself takes 240 ms in my simple version and 600 ms in the plan's. So the first row needs about 0.5 to 0.85 s even if ids cost nothing. [estimate] The goal is 0.3 s and the stop is at 0.6 s.
- **What I would change:** look up only the radius before the spacing, and the prototype after it. The guide should say this too, because the slow order looks natural.

### 4. Medium: the gap of `place.mate` and the shift of `place.turn` grow with the size

- **What is wrong:** ops.md, line 15, says that `offset` stays in metres. The gap is applied inside the parent's frame (`proc/nodes/place/place_mate.cc`, lines 137 and 138). If `frame_on` scales positions, it scales the gap too.
- **Evidence** [run], with an offset of 0.1 m and a shift of 3 m:

  | Size of the parent | Gap | Shift by `place.turn` |
  |---|---|---|
  | 0.5 | 0.05 m | 1.5 m |
  | 1 | 0.10 m | 3.0 m |
  | 2 | 0.20 m | 6.0 m |

- The check in `assembly.cc` (line 75) uses the same formula, so it reported nothing. [run] Both have to change together.
- ops.md says that `place.turn` doesn't touch the size. It doesn't say in which unit its shift is. [read]
- **What I would change:** scale the connector's position first and add the gap afterwards. State the rule for `place.turn`, and test both with a size other than 1.

### 5. Medium: the user doesn't get the shares they ask for, and most knobs move many plants

- **Shares** [sim]: radii of 4, 3 and 1.5 m, sizes from 0.7 to 1.3, large plants first:

  | | Oak | Pine | Hazel |
  |---|---|---|---|
  | Asked for | 40% | 30% | 30% |
  | Standing after the spacing | 47% | 16% | 37% |

- Section 6 of the plan names the effect, but not its size. Section 1 says that "the user states the species with their shares".
- **Knobs** [sim], 58,307 plants standing:

  | Change | Plants gone | New plants |
  |---|---|---|
  | Share of oak from 0.40 to 0.41 | 5 to 6% | 5% |
  | Largest size from 1.30 to 1.31 | 5% | 4% |
  | Radius of the oak from 4.0 to 4.1 m | 16% | 14% |
  | Points every 3.1 m, not 3 m | 24% or more | 23% or more |
  | Another seed for the size | 83% | 83% |

- With another spacing of the points all plants are new. My simulation compares cell numbers, so its row shows too few.
- This doesn't contradict section 1, which promises stability only for a clearing, a density and a road. A user will still expect it from a share.
- **What I would change:** put both tables in the guide, and give the record the shares that really stand (`aggregate` by species does that). Say which knobs are safe: masks, turns, and the shape if its radius stays.

### 6. Medium: the 40 m of S5 hold only for the proof's priority

- **What is wrong:** claim 4 and S5 rely on short reach. A priority that rises steadily across the ground gives long chains.
- **Evidence** [sim], the tile cut in half, the farthest plant that differs:

  | Priority | Distance from the cut |
  |---|---|
  | Radius × size (the proof's) | 18.7 m |
  | None (draw key) | 16.1 m |
  | Height of smooth hills | 39.7 m |
  | A steady slope, high side cut off, 8 seeds | 43 to 75 m |

- In general there is no limit at all: a row of points, each a little weaker than the last and just too close to it, changes from end to end. [read, from the rule]
- **What I would change:** keep S5 for the proof. Say in ops.md that the reach has no limit and is long if the priority follows height or position. This matters for tiles that are made separately.

### 7. Medium: a `limit` equal to the threshold empties the stand

- **What is wrong:** `query.distance` and `corridor.clearance` give `limit` for everything beyond it. `column.compare` has only less, equal and greater. With `limit` 3 and "clearance above 3 m", every far point has exactly 3, so none is above 3. [read]
- 3 m is the natural value to type for both, and the result is an empty stand without a message.
- **What I would change:** say in both ops that `limit` must be larger than the threshold. Better: add an output `beyond` with flags, or call the input `farthest` and give it a default of 50 m.

### 8. Medium: the clearance isn't the distance to the foot

- **What is wrong:** ops.md measures "straight across the road" from the nearest place on the line. Stage 4 wants to compare it "with a dense search". A search for the nearest foot gives other numbers.
- **Evidence** [run], places up to 10 m from a foot:

  | Road | Says 3 m or more, but the foot is nearer | Nearest real distance | Largest error |
  |---|---|---|---|
  | Plan 7's road on the 2 km tile, my hills | 2 of 9,725 | 2.96 m | says 10.4 m, is 9.7 m |
  | Two branches 54 m apart, fill of 8 m | 14 of 15,777 | 2.67 m | says 19.8 m, is 9.0 m |
  | The same with a fill of 12 m | 28 of 17,149 | 2.27 m | says 19.8 m, is 6.8 m |

- The error comes from slopes of changing width and from the other branch of the same road. No plant was put on a road or a slope.
- ops.md also doesn't say what the op gives if `locate` finds nothing, or which place on the line it uses if several fit. [read]
- **What I would change:** define the value as the smallest over all pieces near the point, and compare it with a dense search of the same definition. Let the op fail with the row if no place is found.

### 9. Medium: the record depends on the order of the rows

- `aggregate` gives its rows "in the order of first use" (ops.md, line 77). Other orders of rows then give another table, so S8 can hold for the plants but not for the record. [read]
- `X_sum` and `X_mean` add floats, and so does `stand.layers`. Another order gives other last bits, so other hashes. The three compilers still agree, as the order is the same there. [read]
- Without rows, `X_min` and `X_max` are 0. A stand without trees then has a highest tree of 0 m, which looks like a measurement. [read]
- **What I would change:** add in the order of the ids, sort the result's rows by the value of `by`, and say in S8 that it covers the record. Refuse min and max without rows, or leave them out.

### 10. Medium: stages 2, 3 and 6 are too large

- See [the stages](#the-stages) below. Stage 6 has the proof graphs, 11 checks, measurements, a guide, an outcome, a kept text, a pin and pictures. That isn't one agent's work.
- The detours that the main graph needs would first show up in stage 6.

### 11. Medium: the output fails as a whole above 16.7 million faces

- `build_placed_mesh` counts the faces of all placed bodies, copies too. The limit is 16,777,216 (`dcc/proc/generators.cc`, line 89). [read]
- With 84,000 plants, that is about 200 faces for each. My plants with 16 segments have 65 to 81 faces, 6.4 million together. [run] A user who takes 48 segments, or points every 2 m with a finer outline, gets "the mesh is too large" and sees nothing.
- **What I would change:** name the limit in the plan and in the guide.

### 12. Low: a level cut through the stand leaves plants out

- forgedcc cuts at most 20,480 copies in the plane (forgedcc `docs/renderer/copies.md`). [read] A level plane at 1 m on flat ground meets all 84,000. S11 and the planned pictures use the cut view.
- **What I would change:** take a vertical plane for the pictures, and state the limit in the guide.

### 13. Low: two lattices can agree by accident

- Draw keys come from the cell's numbers alone (ops.md, line 25). Two `sample.lattice` nodes with equal spacing and seed put their points in the same places. [read]
- With different spacings, cell (5, 7) has the same draw key in both. Equal seeds and names then give the same species and turn, in another place. `prune.spacing` without a priority has no seed to change that. [read]
- For the same reason, `random.value` must not use the word `"pick"` in its stream (`proc/nodes/columns/random_pick.cc`), or a size goes with the species. ops.md says "as `random.pick` does it". [read]
- **What I would change:** put the bits of `spacing` in the draw key, and give `prune.spacing` a seed.

### 14. Low: the record claims a little too much

- Section 1 says that the two forms "can't contradict each other". That holds for the layers. Heights and trunk diameters come from numbers that the user gives beside the prototypes, as no op measures a body. [read]
- The area is that of the outline. Clearings, the road and gaps from the noise count as ground with trees, so stems per hectare are too low. No op subtracts one profile from another. [read]
- **What I would change:** let `stand.layers` or a small op give height and crown radius for each prototype. Say what "per hectare" refers to.

### 15. Low: wording that can't be met exactly

- **S11,** "like one that was made twice as large": corners are rounded to 2⁻¹³ m, and rounding before doubling differs from rounding after it. It needs a tolerance.
- **Claim 10** "follows from flat faces". The faces aren't all flat: 32 of the oak's 61 are bent by the rounding. [run] The formula still holds if each face has fixed triangles.
- **Question 1** tells the owner that a moved road costs "about 0.1 s for the stand". The update of the block, 0.3 s, comes on top each time.

## 3. The claims

### Those of section 8

| # | Claim | Result |
|---|---|---|
| 1 | Sorted lists change no id, hash or key | **Not checked.** Stage 1 isn't in the checkout, and I didn't rebuild it |
| 2 | Simple ops get 20 times faster | **Not checked,** as I didn't rebuild the change. The need for it is real: today, 13 s of a first run of 14 s are outside the ops [run] |
| 3 | Masks after spacing remove no other plant | **Holds.** It follows from the order: no mask is an input of the spacing [read] |
| 4 | The effect of spacing ends within a few radii | **Holds for the proof** (18.7 m). **Breaks** for a priority that follows position (75 m) [sim], finding 6 |
| 5 | 85,000 copies in under 0.1 s | **Not checked** in forgedcc. The list of 84,000 copies with sizes is made in 0.14 s [run] |
| 6 | One `revolve` is one space and at least 100 triangles | One space **holds**. 100 triangles **breaks** [run], finding 2 |
| 7 | The size enters only in three places | **Breaks** [run], findings 1 and 4 |
| 8 | `locate` finds the place on the road | **Holds.** No failure at about 77,000 places on 7 roads, with bends of 12 m radius, a crossing at 20° and the tile's edges [run]. The start was the nearest of samples 1 m apart |
| 9 | The cache finds by content | **Holds** [read] |
| 10 | The volume is a cubic polynomial between corner heights | **Holds.** Largest error 6 × 10⁻¹⁴ of 200 m³, on a plant with bent faces [run] |

### Claims that the plan makes without listing them

| Claim | Result |
|---|---|
| `body.realize` needs no change for a size | **Holds.** Bodies of sizes 0.5 to 2 with parts attached were realized into one body, 440 faces [run]. A size other than 1 is always checked after rounding [read] |
| Picking needs no change | **Holds** in coredcc's index, which takes any affine matrix [read]. **Not run** |
| forgedcc's shading takes sizes | **Holds.** Normals of copies go through the cofactors of the matrix [read]. **Not run** |
| Materials by class work with existing ops | **Holds** [run] |
| Parts on a connector keep their own size | **Holds.** They have no `scale` column [run] |
| Mirrored plants are copies too | **Holds** [run] |
| Two shells in one body aren't copies (decision 7) | **Holds** [read] |
| The row order doesn't matter | **Holds** for plants, **breaks** for the record (finding 9) |
| Ids and draw keys in groups | **Holds:** ids contain the depth, draw keys don't [read]. The same prototypes made at two depths are made twice [read] |
| All ops can be exact | **Holds** for what I looked at: `detmath` has sine and cosine [read] |
| The stand's memory stays below 300 MB | **Likely, but close.** My graph held 194 MB, without noise, masks, sizes from a draw and the record [run]. The tile's own values share the cache's 512 MB [not checked] |

### The reasons against ranged cache keys

- **They hold.** Results are found by content, and nothing is ever marked as invalid. `OpCall::keep` exists and can hold parts of a result. [read]
- A changed mask runs 2 ops again and takes 128 ms with today's ids, 19 ms of it in the ops. [run] So the 0.1 s for a moved road is credible after stage 1.
- The weak point is what the plan itself names: one large result is made again as a whole. The road's 1.9 s and the block's 0.3 s are that, and not the stand.
- The owner accepted a text that says such keys "can't be added later without redoing the cache". The plan's answer, keeping parts by content, is sound, but **nobody has tried it**. A test of that with one query would settle it.

## 4. The main graph, node by node

"New" ops come from this plan. The rest exists.

| Step | Nodes | Missing or awkward |
|---|---|---|
| Plants, 9 times | `section.make`, `revolve`, `shape.faces`, `attr.get` class, `column.is`, `select`, `attr.set` material, `shape.set_faces`, `body.finish`, `proto.make.body` | Works [run]. It needs a group, or about 90 nodes. Enough triangles: finding 2 |
| Table of prototypes | 9 × `proto.entry`, then `attr.set` for the radius, height and trunk diameter | `proto.entry` gives only a name and a prototype, and takes no table with other columns. The numbers have to be added after the last entry, as a chain of `column.is` and `select` for each column [read] |
| Points | `profile.make`, **new** `sample.lattice` | – |
| Species and shape | `random.pick` for the species, then again for the shape | **No op joins two texts,** so "oak" and "2" don't make a key. Detours: one pick among 9 names with weights, or a pick for each species and two `select` |
| Radius | `column.lookup` of the radius | Works if the table has the column, see above. I ran it as a chain of 9 `column.is` and 9 `select` on all rows, which works too [run] |
| Size | **New** `random.value`, `attr.set` `scale`, `column.math` for radius × size | – |
| Spacing | **New** `prune.spacing`, with the radius as priority | – |
| Prototype | `column.lookup`, `attr.set` | Has to come here, not earlier: finding 3 |
| Height | `ground.height` on the frames that are left | – |
| Place and turn | `place.offset` with the heights; `column.split_frame`, **new** `random.direction` and `column.frame` for the turn; `attr.set` | Step 4 of the proof doesn't name `place.offset`. Without it one would need x and y as columns, and no op splits a column of vectors |
| Plants | `place.at` | – |
| Masks | **New** `field.noise`, 2 × `query.inside`, `corridor.clearance`, `query.distance`; 3 × `column.compare`; 5 × `logic` with one `not`; `filter` | Works. Limits: finding 7 |
| Record | **New** `aggregate`, `stand.layers`, `profile.area`; `attr.get`, `column.math` | Area without clearings and road: finding 14 |
| `hedge` | `curve.stations`, `place.at`, `column.floor` for each tenth, `place.connectors`, `place.mate` | Works. Finding 4 shows here |

**Worth adding to the plan:** a table with literal rows (name, radius, height, diameter, weight) that `column.lookup` can read. It replaces about 20 nodes, and it is the table that a user wants to edit. It isn't needed to build the proof.

I ran the part from the plants to one mask as a graph (part 5), with `series`, `filter` and fixed numbers in place of the new ops. The rest of this table is [read].

### The stages

- **The order works.** Faster ids first is right: a first run of my graph takes 14 s today, of which 0.8 s are in the ops. [run]
- **Changes I would make:**
  - **Stage 0 or 1:** write `stand` down as a real graph text, with the new ops declared but not built. That finds the detours of part 4 now and not in stage 6.
  - **Stage 2:** split it. First the column, matrix, connectors, `place.mate` and assemblies; then faces, drawing, wires, picking and `realize`. Add the two places of finding 1.
  - **Stage 3:** split off `prune.spacing`. It is the hardest op and needs its own tests. The pictures after stage 3 also need a forgedcc pin, which no stage has before stage 6.
  - **Stage 6:** split into the proof with its measurements, and forgedcc with the guide and the outcome.

### The estimates of section 7

| | Estimate | What I found |
|---|---|---|
| First run | 1.6 to 1.9 s | Credible. 0.8 s in the ops [run], plus 0.24 to 0.6 s for the spacing, 0.07 s for noise, and the ids after stage 1 [estimate] |
| Road moved | 0.1 s | Credible. 128 ms for another mask today, 19 ms in the ops [run]. The clearance itself: **not checked** |
| Another limit for the noise | 0.1 s | Credible, for the same reason |
| Another shape | 0.2 s | **Only if the prototype is looked up after the spacing.** Otherwise 0.5 to 0.85 s, finding 3 |
| Update of the block | 0.3 s | **Only if every plant has 100 triangles.** Otherwise more than 0.6 s, finding 2 |
| Memory | 300 MB as the goal | 194 MB without several columns [run] |

## 5. My measurements

clang-cl 64 bit, `/O2 /fp:precise`, the library of build/clang-cl-rel, one machine on which other sessions work too.

- **Times of a graph** with 444,889 rows, 84,000 left after a `filter`, 9 prototypes with 16 segments, 151 ops, today's ids:

  | | Prototype before | Prototype after |
  |---|---|---|
  | First run (3 rounds) | 14.5 s, 821 ms in the ops | 14.0 s, 769 ms in the ops |
  | Another mask (5 rounds) | 128 ms | 131 ms |
  | Another shape (5 rounds) | 1,685 ms | 324 ms |
  | Values in the cache | 194 MB | 191 MB |

  Slowest ops in the first run: `column.frame` 160 ms, `series` 142 ms, `filter` 117 ms, `column.lookup` 77 ms.
- **Drawing without copies:** the 16-segment plants give 25 million vertices, 900 MB and 1.5 s.
- **Spacing** [sim]: 444,426 points, 58,307 left, 242 ms with the sort. My radii are larger on average than the plan's, so fewer plants are left than its 83,600.
- **A hole of 30 m made before the spacing,** 6 seeds: 141 plants outside it change, the farthest 17.8 m away.
- **Roads:** plan 7's road at 2 km, and six on tiles of 200 m. One more, a bend of 40 m radius, was refused by `corridor.fit` where it enters the tile, so I have no numbers for it.

## 6. What I didn't check

- Stage 1's change itself: claims 1 and 2, and its memory.
- Anything in forgedcc by running it: pictures, copies with sizes, the cut view, picking, times on the graphics card and WARP.
- Wires in a prototype with a size: thickness and sag. The code takes the placement's matrix [read].
- `query.distance`'s "exact to 1 mm" at bends. I found no reason against it, but no existing function gives it for arcs and transitions.
- Results of cl and gcc. No new op exists that could differ.
- The hostile inputs of proof.md, as the ops aren't built.
- Whether the lattice shows as a pattern in pictures.
- Whether plants stand exactly on the drawn ground between its corners. `ground.height` gives the smooth surface.
