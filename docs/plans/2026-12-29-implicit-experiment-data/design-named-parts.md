> Copy of the design as it was before the rewrite of 2026-12-30 (draft v0.3): the language of named parts that the experiment tested. The current design is [implicit-surfaces.md](../../design/implicit-surfaces.md).

# Implicit surfaces that language models can write and check

Status: **draft v0.3** (2026-12-30). Nothing is built, and no fresh context has reviewed it. **The experiment didn't confirm the central claim,**
so the language and the order of the tools are [open again](#what-the-experiment-showed-2026-12-30). The owner asked which
implicit surface system and which analysis tools would help LLMs most, and approved writing the answer up as a design.
A plan made from this must be pressure-tested first (`CLAUDE.md`).

## In short

- A model is a set of **named parts**, attached to each other at **places on their surfaces**. It compiles to a distance
  field, and the field is meshed into an ordinary `body`.
- The writer gives names, sizes and relations. The system works out coordinates.
- Every build answers with a **short report**: sizes, pieces, failed requirements, and parts that are buried or loose.
- **Two uses, both important** ([owner](#owners-answers-2026-12-29)): organic shapes such as trunks, rocks and cliffs, and
  hard-surface shapes with flat faces and sharp edges. The second depends on a mesher that keeps sharp edges.
- **First step: a throwaway prototype and an [experiment](#the-experiment)**, because the central claim, that this helps
  LLMs, is untested.

## Owner's answers (2026-12-29)

> "1: it would be nice to do hard surface modeling if we can implement one of the hard surface meshing algorithms.
> organic modelling is also an important use case.  2: a dsm is a good idea, yes.  3: yes."

- The questions were: 1, the main use; 2, whether the writer gets a small text language of its own; 3, whether the throwaway
  prototype and the experiment may be run.
- "dsm" is read as DSL, a small language of its own.

## What the experiment showed (2026-12-30)

Details are in the [outcome](../2026-12-29-implicit-experiment-outcome.md).

- **Opus 5.6 met 259 of 260 targets,** with this language or with plain code, with analysis tools or with pictures only. So none of them made it measurably more
  correct.
- **Code gave better-looking shapes** in three of four tasks, in a small blind ranking. Formulas make bark, fluting and carving easy to write, and this language had nothing for them.
- **Writers want numbers.** Without tools, some built charts of their model's volume and balance out of geometry. Sections were the tool used most.
- **The mesher works** for organic and hard-surface shapes.

**Recommended change, not decided yet:**

1. A small language with formulas, functions and loops, in which parts can be named and given materials. Attachments become library functions.
2. Every build returns pictures and a few numbers: size, volume, center of mass, pieces, and holes with their size.
3. A `measure` line prints the value of any formula over the model.
4. Sections come first among the analysis tools. Explain, comparison, sensitivity and fitting wait until a need shows up.

The sections below still describe v0.2.

## Why this form

What the design assumed about LLMs. The experiment found no gain from it with Opus 5.6.

| LLMs are good at | LLMs are bad at | So the design has |
|---|---|---|
| Naming things and splitting them into parts | Adding up coordinates through several transforms | Attachments in place of positions |
| Writing short, structured text | Predicting where a smooth blend ends up | Blends that act only at their joint |
| Correcting an error that is stated precisely | Noticing a small fault in a picture | Reports in words and numbers, with pictures as a supplement |
| Changing one value | Noticing what else that changed | A comparison after each edit |

What is published covers this only in part:

- CADCodeVerify lets a model check rendered pictures of its CAD code and correct the code. The authors report a modest
  gain with GPT-4: 7.3 % less point cloud distance and 5.0 % more successes ([paper](https://arxiv.org/abs/2410.05340)).
- [MeshCoder](https://arxiv.org/abs/2508.14879) and [ShapeCraft](https://arxiv.org/abs/2510.17603) also build shapes from
  separate, meaningful parts.
- A short search found no evaluation of LLMs that write distance fields with named parts and attachments.

## Scope

- **In:** organic shapes, hard-surface shapes such as housings, brackets, rocks with cut faces and street furniture, and offset
  volumes such as "everything within 3 m of this".
- **Out:** generated buildings and roads, and parts that need exact dimensions or exact round faces. They stay with exact
  Booleans (DEC-022) and with the fillets of [blends.md](../../design/blends.md). A round face made here is always triangles.
- **Out:** wires, fences and masts. A mesh of a field needs cells smaller than the part, which is wasteful for them. `wire.span` and `sweep` exist.
- **Not a new kind of stored geometry.** The B-rep doesn't learn about fields. Only the recipe and the finished body exist.

## The language

The syntax below is a sketch. What matters is what can be said.

```
model oak
  use ground = body "terrain"

  trunk = sweep
    from ground.at(x = 0 m, y = 0 m)
    path up 6 m, lean 5 deg toward north
    radius 0.45 m -> 0.20 m
    material bark

  limb = sweep
    from trunk.side(height = 3.2 m, heading = 140 deg)
    path out 2.5 m, rise 30 deg
    radius 0.12 m -> 0.04 m
    blend 0.15 m
    material bark

  hollow = ellipsoid 0.3 m, 0.2 m, 0.5 m
    at trunk.side(height = 1.4 m, heading = 20 deg)
  cut hollow from trunk

  require pieces = 1
  require clearance(limb, ground) >= 2.0 m
  require thickness(trunk) >= 0.05 m
```

### Parts

- **First shapes:** sweep with a radius that changes along its path, ellipsoid, box with sharp or rounded edges, cylinder,
  extrusion and revolution of an outline, half-space, noise that roughens a part, and an existing body.
- **Later:** heightfields.
- **A sharp edge is the default** for boxes, cylinders and extrusions. `round 5 mm` and `chamfer 5 mm` change it.
- **Every part has a name and a material.** Both reach the faces of the body.
- **A whole model can be a part of another.** Its parts are then called `oak.trunk`, `oak.limb`.
- **Copies are real parts** with names such as `limb[3]`, so a report can name one. Repeating space instead would be
  cheaper, but gives wrong distances where copies cross the borders of their cells.
- **Every length and angle has a unit.** A number without one is an error.

### Places

- A place is a point on a part with a frame. The frame follows the rules of
  [connectors](../../design/procedural-placements.md): z points out of the part.
- **Each kind of shape has named places.** A sweep has `start`, `end` and `side(height or fraction, heading)`. A box has
  its six faces. Every part has `toward(direction)`.
- **A place is found on the parent's own shape,** before blends and cuts of the model. So its position doesn't depend on
  the order of the text or on other children.
- **How:** a ray starts inside the part and is followed to the surface. If it crosses the surface several times, the
  outermost crossing counts, and the report says so. If it finds none, that is an error with the valid range.
- **Both ends of a path can be places,** for a handle, a vine or a root that ends in the ground.
- **No cycles.** A part can depend only on places of parts that don't depend on it.
- **How deep a part sits in its parent** has a default: a sweep's rounded end has its center on the surface, and a flat end is
  pushed in until its whole rim is inside. The report gives the depth. `embed` overrides it.

### Joints, blends and cuts

- **Without `blend`, parts meet in a sharp crease.**
- **`blend 0.15 m` is a size that can be pictured:** where two surfaces meet at a right angle, the blend begins 15 cm from
  the corner on each side.
- **A blend belongs to one joint.** It has full strength near the joint and fades to nothing away from it.
- **`blend ... everywhere`** switches the fading off for one pair, for example for a log that lies in the sand along its
  whole length.
- **`cut A from B`** cuts only B. `cut A from all` cuts the finished model.

### Requirements

- They are checked at every build: `pieces`, `size`, `volume`, `clearance`, `thickness`, `overlap`, `symmetric`.
- Each gives **pass**, **fail** or **unknown**, with the measured value and its place. Unknown is never shown as a pass.
- A failed requirement doesn't stop the body from being made, so the writer can look at it.

### Reading and writing the text

- **The reader is tolerant** of spacing, of the order of parts, and of `1.50` for `1.5`. The
  [graph text](../../design/procedural-ir-text.md) is strict because its bytes are hashed, which makes it a poor form for an LLM to
  write. Hashes of a model are taken from its meaning.
- **It reports all errors at once,** not only the first.
- **An error gives the line, the reason and the valid choices:** ``line 12: trunk has no place `top`. A sweep has start,
  end, side(height or fraction, heading) and toward(direction).``
- **Names and units are never guessed.** `lim` for `limb` is an error with a suggestion.

## How the field is computed

A field f gives each point a number: negative inside, positive outside, zero on the surface.

### Combining parts

With the parts' own fields Pᵢ, and a joint j between the parts a and b:

- F = the smallest of all Pᵢ and all joints S(Pₐ, P_b, kⱼ)
- S(a, b, k) = min(a, b) − max(k − |a − b|, 0)² / 4k
- A cut C gives max(F, −C).

What follows from it:

- **The order of parts and joints doesn't matter,** since the smallest value is the same in any order. A chain of ordinary smooth unions
  gives another shape for another order.
- **An edit stays local.** A part changes the result only where it, its joints or its cuts decide the value.
- **Every point has an owner:** the part with the smaller value. In a blend the two shares are known as well.
- **A limit:** if two blends on one parent run into each other, they meet in a crease. A joint of three or more parts can be
  added later.

### The blend that fades

- kⱼ is the blend's size within a distance R of the joint, and falls to 0 over a further distance w.
  R is the child's radius at the joint plus the blend's size. w is the blend's size.
- **Checked numerically on 2026-12-29** with a torso, an arm whose hand hangs about 3.5 cm from the hip, and a blend of 10 cm at the
  shoulder. An ordinary smooth union joins the hand to the hip. The fading blend leaves the gap exactly as a union
  without a blend does.

### Knowing how far a value can be trusted

Smooth unions, noise and bends turn a distance into a number that is only related to it. Each node therefore states two
things.

**1. Its steepness L:** how fast the value can change per metre. The true distance to the surface is at least |f| / L.

| Node | L |
|---|---|
| Exact shapes, moved and turned; plain unions and cuts | 1, or the largest L of what they combine |
| A blend of constant size | The larger L of the two |
| A blend that fades over w | That plus k / 4w, so 1.25 with the default w |
| Noise | That plus the steepest slope of the noise |

- The third row follows from the formula of S, whose value changes by at most ¼ for each unit of k. In the numerical check
  the steepest value found was 1.22 with a bound of 1.25.
- **One rule serves everything:** in a box with center c and half diagonal h, the field stays within f(c) ± L·h, plus an
  allowance for rounding. So a box with |f(c)| > L·h has no surface in it. Meshing, rays and proofs all use this rule. Fields that need
  it have been used for pruning large models ([Barbier et al. 2025](https://diglib.eg.org/handle/10.1111/cgf70057)).

**2. Whether it is an exact distance,** separately for inside and outside.

- A plain union of exact parts is exact outside. Inside, it can state too little depth.
- Blends, cuts and noise make it inexact.
- **`grow`, `shrink` and `shell` need an exact distance on the side they move to.** Elsewhere they are refused, and the
  error names the node that is to blame: ``grow: the distance outside oak isn't exact, because of the blend limb/trunk. Add
  redistance 0.02 m.``
- **`redistance`** meshes the field with the given cell and measures the distance to the triangles. The result is exact
  for that mesh.

### Shapes

- **A sweep is a chain of cones with round ends** along its flattened path. Each has an exact distance.
- **An ellipsoid** gets its nearest point by iteration. The usual short formula isn't a distance, so blends on flat
  ellipsoids would have the wrong size.
- **An existing body** uses the distance to its triangles. It has to be closed, or it can be used only as a reference for
  requirements and places.

## From field to body

- **The result is an ordinary `body`:** closed, frozen, on the grid of 2⁻¹³ m (0.12 mm), made of triangles, since a face must
  be exactly flat there.
- **Each face carries the name of its part** in the column `sem.class` and its material in `mat.name`. Nothing new is needed for
  drawing, picking and choosing faces by class.
- **Along a blend the border between two names is jagged,** by up to a cell.
- **Method, for organic and hard surfaces alike:** contouring on an octree by Manson and Schaefer
  ([Isosurfaces Over Simplicial Partitions of Multiresolution Grids](https://people.engr.tamu.edu/schaefer/research/iso_simplicial.pdf), 2010).
  - Each cell, face and edge of the octree gets one free vertex, which is moved to where the smooth pieces of the field meet.
    These vertices split the cells into tetrahedra, and each tetrahedron is contoured.
  - **The result is manifold and doesn't cross itself** (their section 4). Two conditions: the free vertices stay inside their
    cells, and no sample is exactly 0.
  - **It keeps sharp edges,** and also sheets thinner than a cell. A curved edge becomes a chain of short straight ones.
  - **Price:** about twice the time of dual contouring. Without their cleanup step it makes about three times as many
    triangles as dual marching cubes, and with it about as many.
- **Why not dual contouring:** [the plain form](https://www.cs.wustl.edu/~taoju/research/dualContour.pdf) can give surfaces that
  aren't manifold or cross themselves. There are versions that cure one or the other, but according to Manson and Schaefer none
  that cures both. `body.finish` with a `full` check refuses crossing faces.
- **Two things that UberTopo can add,** because it knows the parts and not only a field:
  - **Which surfaces meet at an edge is known** (for example `box` face 3 and `hole`), so a vertex can be moved onto the exact
    edge or corner, and the edge gets a name.
  - **Triangles on one flat face can be joined into one face,** so a box becomes 6 faces and not hundreds. After rounding to the grid
    a slanted face isn't exactly flat any more, so there the triangles stay, unless the plan finds a better way.
- **Rounding to the grid can still make faces cross.** The mesher checks this exactly. If it can't repair a place with
  smaller cells, it fails with the place and the parts there.
- **Small parts mustn't vanish without a word.**
  - Each shape states its smallest width. Cells near a part are at most half of that, down to the smallest cell allowed.
  - A part that is too thin for the smallest cell is an error with its name and the cell it needs.
  - A thin wall between two cuts has no such number. Cells that can't be proven empty and touch no surface are listed. A sampled
    thickness check covers the rest, without a guarantee.
- **The grid of cells is fixed in the model's frame,** so an edit leaves distant triangles as they were.
- **No promise of lasting face IDs.** Selections and later operations use part names and places.

## Analysis tools

### Rules for all of them

- **Text first, and short.** The worst problem comes first. A list has a limit and states how many entries it left out.
- **Every number has a unit, a place and the names of the parts.** A place is given in the model's frame and also in words, such as
  `limb, 1.9 m from its start`.
- **Every answer says how sure it is:**

| Word | Meaning |
|---|---|
| `proven` | Follows from the bounds of the field |
| `mesh` | Measured on the finished body, and correct for it. The field can differ by about a cell |
| `sampled 0.02 m` | Checked at points this far apart. Something smaller can be missed |

- **No value is an answer,** with its reason. The existing `thickness` command already works this way.
- **They change nothing.** A tool that finds better values proposes them.

### 1. Build report

It comes with every build, without being asked for. An example with invented numbers:

```
oak: built, 1 of 3 requirements failed
FAIL  clearance(limb, ground) >= 2.0 m: is 1.62 m (mesh)
      at limb.end, (1.9, -1.6, 1.6) m. Heading there: 140 deg.
ok    pieces = 1 (mesh)
ok    thickness(trunk) >= 0.05 m: is 0.11 m (sampled 0.02 m), beside hollow
WARN  twig[2] is buried: no part of its surface is visible. It is inside trunk.
size 3.1 x 2.4 x 6.0 m, volume 1.9 m3, 1 piece, no holes, 8,412 triangles, cell 0.03 m
```

- **Always checked:** pieces, buried parts, loose parts, parts too thin for the cell, blends larger than the part they are on,
  and through-holes.

### 2. Comparison after an edit

- **Each part is put in one group:** changed shape, moved along with its parent, changed by a neighbor's blend, or unchanged.
- **For each changed part:** the largest distance moved, where it is, and the change of volume.
- **Also:** requirements that changed their result, and changes in pieces and holes.
- **Parts are matched by name.** A renamed part shows as removed and added.

### 3. Explain a point

- **Input:** a point, a pixel of a view, or a place.
- **Answer:** the value, the part that owns it, the shares in a blend, each cut that acts there, and the nearest
  other parts with their distance.
- **For questions such as** "why is there a bump here?".

### 4. Measurements between parts

- `clearance`, `thickness` and `overlap` as exist for complexes, called with part names.
- **A part means its faces on the finished body.** Clearance already takes a set of faces (`surface_of_faces` in
  `topo/query/shape.h`), so this needs only the selection by class.
- **For a buried part there is no value,** and the answer says that it is buried.
- Overlap compares the parts' own shapes, since the finished body has no overlaps.

### 5. Views

- **Fixed views** from the front, side and top without perspective, and one from an angle, on one sheet with a scale grid.
- **Colored by part,** with a legend in the text. Also available: depth, direction of the surface, and a view with problems marked.
- **Each pixel can be asked** which part and point it shows.
- **UberTopo makes them itself,** by following rays through the face BVH and writing PNG with litestl's `io/png.h`. So they work
  without a host or a GPU. Good-looking pictures are the host's job.

### 6. Sections and profiles

- **A section** gives the outline in a plane as a picture, and each part's width and area in it as text.
- **A profile** gives a table along an axis or a sweep: width, depth and area at each step. For an LLM this is
  often easier to use than a picture.

### 7. Sensitivity and fitting

- **Sensitivity:** how much a measurement changes per unit of each parameter, strongest first: `limb.rise: +0.043 m per
  degree`.
  - It comes from derivatives of the field at the two points that were measured, so it needs no new build for each parameter.
  - The derivatives have to go through the search for places as well, because a thicker trunk moves its limbs.
  - Where the nearest pair of points jumps, the answer says that it holds in one direction only.
- **Fitting:** the writer names the parameters that may change, with limits, and the targets. The tool proposes values and
  builds the result once to confirm them. If the targets can't be met, it gives the closest result and the limit that
  stopped it.

### 8. Comparison with a reference

- Against a scan, a body or an outline drawn in one view: the largest deviations with place, part and direction (too
  thick, too thin), and the shared volume in percent if both are closed.

## Where the code goes

| Folder | Contents | Depends on |
|---|---|---|
| `implicit/model/` | Parts, places, joints, and the reader of the text | litestl, `ident/` |
| `implicit/eval/` | Values, derivatives, steepness, boxes, explain, sensitivity | litestl |
| `implicit/mesh/` | Contouring into triangles with the number of their part | `implicit/eval/`, `geom/` |
| `implicit/report/` | Report, comparison, views, sections, fitting | the above, `topo/query/` |
| `shape/implicit/` | The graph op that makes a `body` of a model | `proc/`, `implicit/` |
| `dcc/` | Thin commands | coredcc |

- **Everything except `dcc/` works without coredcc** (DEC-027).
- **`implicit` and not `field`,** because UberTopo already says "field" for wind, noise and other volumes.
- **Determinism:** rotations and noise use `detmath`, and the build already forbids fast math. So the op can be declared `Exact`, and
  one version serves both tiers.
- **Speed:** parts that can't matter in a box are left out there, by the same rule of steepness. CPU only at first.
- **No third-party code.** libfive and Fidget stay references for ideas (DEC-002).

## The experiment

It came before any C++, with a throwaway prototype, and [ended on 2026-12-30](#what-the-experiment-showed-2026-12-30). The plan is
[2026-12-29-implicit-experiment.md](../2026-12-29-implicit-experiment.md): tasks, conditions, judge and the rule for
deciding, all fixed before the first run.

## Stages after a positive result

The result wasn't positive for the language and the tools, so these stages are on hold until the owner has decided.

| Stage | Contents | Done when |
|---|---|---|
| 1 | Sweeps, ellipsoids, boxes, cylinders, extrusions, half-spaces, places, joints, cuts; steepness and boxes | Random models never exceed their stated steepness, and shuffled text gives the same bits |
| 2 | Contouring to a `body` with names, materials and sharp edges | Random models give closed bodies that pass the `full` check, or an error that names the place. The edges of a turned box with holes are within a rounding step of the true ones |
| 3 | Build report, requirements, measurements, views | The experiment's tasks run on it |
| 4 | Comparison after an edit, explain, sections | Known edits are put in the right groups |
| 5 | Existing bodies as parts, noise, `grow` with `redistance` | A cliff with an overhang joins a terrain tile |
| 6 | Sensitivity, fitting, comparison with a reference | Derivatives agree with differences between builds |

## Not included

- Fields as faces of the B-rep, and exact conversion to other surfaces.
- Sculpting with brushes, voxel storage and animation.
- Free formulas as parts. They would need automatic bounds on their steepness, so they wait until a task needs them.
- Neural fields.

## Open questions

1. **Where is the border with exact Booleans?** Both can now make a bracket with holes. The recommendation: exact Booleans where
   dimensions or face IDs matter later, this where shapes blend or an LLM writes them. To be decided after the experiment.
2. **Loops, functions and formulas in the language.** The experiment speaks for them. The owner decides.
