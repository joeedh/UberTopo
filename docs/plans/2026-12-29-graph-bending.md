# Bending and twisting shapes in a procedural graph

**Status: draft of 2026-12-29. Not approved, and not pressure-tested.** Nothing is built.
Longer parts: [the ops in detail](2026-12-29-graph-bending/ops.md) and [what was measured](2026-12-29-graph-bending/measurements.md).

## Summary

- **What is missing.** Everything that a graph makes today has straight sides. Meshes in the editor can be bent and twisted since
  [bent faces](2026-12-27-bent-faces.md) and [mesh bands](2026-12-27-mesh-bands.md). Your answer to question 4 there was that bands in the
  graph come later, together with ops that bend or twist. This is that plan.
- **What users could make:**
  - a twisted tower with storeys, windows and level floors
  - twisted bars, balusters and corkscrew railings
  - a curved terrace of houses with windows, and a leaning or bowed tower
- **Two ops:**
  - `shape.twist` turns a shape about an axis, more and more along its length.
  - `shape.bend` bends a shape along an arc.
  - Both cut the bands that they need themselves. Bands don't become an op of their own.
- **Is it worth it?**
  - **Twist: yes.** No op or combination of ops can make those models.
  - **Bend: yes, but less.** `sweep` already makes curved walls, curbs and handrails without windows, if the user lists the points of the arc.
    Bend adds windows, storeys and curves that go up. It shares nearly all code with twist, so it costs little after it.
  - **If you want only one op,** take twist.
  - **For roads,** a small op that lets `sweep` follow arcs would do more than bend. Crash barriers in bends need it. It is question 4.
- **Does it work?** A throwaway prototype of both ops ran in the real evaluator:
  - It twisted and bent about 1,300 random shapes and buildings. Every result was either a closed, valid body or was refused.
  - A twisted 40-storey tower with 1,040 windows takes 0.06 s for the op, and its body 0.14 s with the quick check in place of 0.10 s.
- **What users have to know:**
  - Twisted walls become triangles. Windows and doors have to be cut before the twist, never after.
  - Thin shapes that are lopsided can gain or lose a few percent of volume, in the worst case nearly 10 %. More bands fix that.
- **Work:** four stages with one pull request each, about 1,900 lines with tests. Stages 1 and 2 give twist, stage 3 bend, stage 4 forgedcc's part.
  Tables of placed parts would be a fifth stage.
- **You decide** [four questions](#questions-for-the-owner). My recommendation is yes to all, with 3 as a last stage and 4 in a plan of its own.

## What users would make

| Model | Today | With this plan |
|---|---|---|
| Twisted tower with windows | Not possible | `extrude`, `face.openings`, `shape.twist` |
| Twisted square bar, baluster | Not possible | `extrude`, `shape.twist` |
| Corkscrew railing | Not possible: `sweep` keeps its section upright and can't climb straight up | A bar beside the axis, `shape.twist` |
| Leaning or bowed tower, gooseneck | Not possible with storeys | `shape.bend` with the axis upwards |
| Curved terrace with windows | One flat facet at a time, with openings inside a facet | `shape.bend` with the axis along the building |
| Curved wall, curb or handrail in plan, also with a slope | `sweep` along a list of points on the arc. 19 points for 90 degrees made a valid wall (run) | The same. Bend isn't needed |
| Crash barrier in a bend of the road | Not possible: `sweep` refuses a path with bends | Not with bend, which makes one arc only. See question 4 |
| Arched roof, lamp arm, bike rack | A section swept straight, or an arc swept in plan and then turned | The same |

## The ops in short

[ops.md](2026-12-29-graph-bending/ops.md) has all the rules.

| Input | Type and unit | Default | Meaning |
|---|---|---|---|
| `shape` | shape | – | What is changed. The result is a new shape |
| `axis` | frame, optional | The origin, with z up | Its z is the direction along the shape, and its position is where the change begins |
| `angle` | float, degrees | – | The whole turn from the beginning to the end |
| `length` | float, metres | 0: to the end of the shape | How long the changed part is |
| `bands` | int | 0: one for each 10 degrees or part of them | How many equal bands the changed part gets |

- **Outputs:** `shape`, and `end`, a frame that says where the end of the axis went. A connector or the next part can use it.
- **Before the beginning** nothing moves. **Beyond the length** the rest moves as one rigid piece.
- **Bend** goes towards the x of the frame. Lengths stay the same on the plane through the frame's position, square to x.

### Why bands aren't an op of their own

- Bends and twists without bands are wrong or refused. One band for 90 degrees leaves 64 % of a bent bar's volume, and a twisted one is refused (run).
- A separate op would let users forget them, and give no result of its own that is worth looking at.
- The number can still be given. A tower with as many bands as storeys gets no extra cuts in its walls, because the cuts fall on the floors.
- **A fixed number also keeps the keys.** With 0 the number depends on the angle, so a new angle can give new keys to the cut faces.

### Why 10 degrees

Mean and worst error of the volume for 264 random twisted sections (run):

| Degrees per band | 20 | 10 | 5 | 2.5 |
|---|---|---|---|---|
| Mean | 2.1 % | 0.8 % | 0.4 % | 0.2 % |
| Worst | 18 % | 9 % | 5 % | 2 % |
| Shapes over 2 % | 78 | 28 | 6 | 2 |

- The worst ones are thin plates far from the axis on one side. For bars and buildings the error at 10 degrees was 1 % or less.
- 5 degrees would double the faces of everything for the sake of those.

## How it works

1. Work out the cuts from the axis, the length and the number of bands.
2. Cut each edge once where it crosses a cut. Both neighbours use the same new points, so no gap can open.
3. Cut each face with `PathFinder` from `ops/bands_find.h`, which `cutBands` uses too. It needs no editor.
4. Choose the diagonals on the face while it is still flat, by the rule in `ops/diagonals.h`.
5. Move all points with exact formulas, and round each point once to whole grid steps (about 0.12 mm).
6. Leave a piece whole if it is still flat to within one step. Split the others into triangles.

- **PD-005 holds.** It keeps ops that change a finished mesh on the editor, and lets ops that make a new body do without it. These ops make a new shape.
  The function that finds the cuts and the rule for the diagonals are shared.
- **Splitting is needed.** Bodies accept bent faces, so the prototype was also run without step 6. Twisted plates then had up to 124 % too much volume (run).

### Faces, points, keys and columns

- **Faces that weren't cut or split** keep their id. New ones get an id from the old face and the corners of the piece. New points get theirs from the edge and the
  number of the cut. So the same graph always gives the same keys.
- **All columns are copied** from the old face to its pieces: class, material, corner, storey, number, spaces and those that a graph added.
- **Random choices stay the same over a wall,** because its pieces keep the wall's draw key. The evaluator accepted that (run).
- **A new column `band`** (int) says in which band a piece is.
- **Floors** square to the axis of a twist stay whole and level: 41 of 41 in the tower (run).
- **Spaces and bodies with holes** need no special rule. Rooms, windows with panes and holes in faces came out right in the runs.
- **Wires, curved edges and UVs** don't exist in a shape (read), so there is nothing to carry over.
- **Smooth shading** is forgedcc's setting on the object. Its guide says that it works on generated objects too (read, not run).

### What is refused

- A bend whose inside reaches its centre. The message gives the reach, the radius and the smallest length that works.
- More than 45 degrees in one band, more than 1,000 bands, and a bend over 360 degrees.
- Two points that rounding put in the same place, or a triangle without area. The message names the faces.
- A shape that no cut can get through. That never happened in the runs.
- **Crossings are found by `body.finish` with `check` = `full`,** as for the other ops. In the runs it refused 14 bends that closed on themselves and
  2 twists of thin plates with too few bands. The quick check, which is the default, doesn't search for crossings (read), and the guide has to say so.

### Placed copies and assemblies

- The ops take one shape. They don't touch placed parts.
- Balconies on a twisted tower or posts on a curved wall need their frames moved by the same formula. That is question 3.
- Copies of a twisted part work as before: twist the shape first, then make the prototype.

### Same bits everywhere, cache and cost

- **Both ops can be `Exact`.** Sine and cosine come from `detmath`, which `revolve`, `sweep` and `frame.turned_by` use already (read). The rest is plain arithmetic
  with doubles. The prototype ran with one compiler only, so CI has to confirm it.
- **The cache** needs nothing new. The key is made from the inputs, as for every op. A change of the angle runs the op and the body again.
- **Cost:** 4 to 5 microseconds for each resulting face. [All times](2026-12-29-graph-bending/measurements.md#times).

## Stages

One pull request each. Every stage updates the guides, `all_ops.txt` and the op's description.

1. **Cutting and moving a shape, without an op** (about 450 lines and 350 of tests)
   - A function in `shape/` that takes a shape, the cuts and a formula, and gives the new shape. The rule for the diagonals takes plain points too.
   - Tests: neighbours share all points, columns and draw keys are copied, faces with holes, corners on or near a cut, a slanted axis, nothing changes at angle 0,
     the editor's results stay the same.
2. **`shape.twist`** (about 200 lines and 350 of tests)
   - Tests: volumes against the table above, level floors, a tower with windows, a corkscrew, a bar of 1 cm, ids after a new angle, the frame `end`, every message,
     random shapes with the full check, a time limit for the tower.
3. **`shape.bend`** (about 150 lines and 250 of tests)
   - Tests: the same, a terrace with windows, the limit of the inner radius from both sides, a full circle.
   - A kept text with both ops and at least 100 rows. It takes in some of the
     [13 older ops](2026-12-28-small-site-outcome/stage-7-end.md#older-ops-that-no-kept-text-has) that no kept text has. After this the ops can't change (PD-017, PD-028).
4. **forgedcc** (about 150 lines, tests and guide)
   - A test by script: a twisted tower and a curved terrace, drawn, picked, changed, saved and loaded, with pictures.
   - A part in `docs/scripting-geometry.md`, and a check of smooth shading on a twisted bar.
5. **Tables of placed parts**, if question 3 is yes (about 150 lines and 200 of tests).

- **How long:** the closest example is [wires between copies](2026-12-29-wires-between-copies.md): its two ops took about an hour from the first draft to the guides,
  by the times of the commits, and forgedcc's part another hour and a half. Stages 1 to 4 are about three times that work, so about seven hours for an agent. This is a rough guess.
- **The largest risk** is in stage 1. If the ops share too little with the editor, the cutting exists twice.

## Questions for the owner

1. **Build twist, and then bend?**
   - **Recommended: yes, both, twist first.** Twist has no substitute. Bend is worth it for curved buildings with windows, and costs about a fifth of the work.
   - Only twist is a good smaller choice.
2. **Should the ops choose the number of bands themselves, one for each 10 degrees, unless the user gives it?**
   - **Recommended: yes.** The other choice is that the user always has to give a number.
   - What follows: with the automatic number, a new angle can give cut faces new keys. A material that was set on a single piece would then be lost.
3. **Should tables of placed parts be twisted and bent too** (`place.twist`, `place.bend`), so that balconies follow a twisted tower?
   - **Recommended: yes, as a last stage,** after the shapes have been used for a while. Each part would move and turn, but keep its own form.
4. **Should `sweep` be able to follow arcs?** A small op would turn the bends of a path into straight runs, for example one for each 5 degrees.
   - It gives simple curved walls without a list of points, and crash barriers in bends, an open point of [plan 7](procedural-tasklist.md#from-plan-7).
   - **Recommended: yes, in a small plan of its own.** It shares nothing with this one and can come first, if roads matter more to you than towers.

## Left out

- Tapering, bending along any curve, and other formulas. The function of stage 1 could take them later.
- Bends in two directions at once. Two `shape.bend` nodes in a row should do it: the second one gets triangles, which can be cut as well (inferred, a test for stage 3).
- Skeletal deformation, which has a place of its own (PD-001).
- Openings in twisted walls. `face.openings` needs flat upright walls.

## Claims that the plan depends on

For the pressure test. **Read**: found in the file. **Run**: the prototype showed it. **Inferred**: neither.

| # | Claim | Basis |
|---|---|---|
| 1 | A shape has flat or nearly flat faces with straight edges, and no wires, curves or UVs | Read: `shape/faces/shape.h` |
| 2 | `PathFinder` works on plain points without an editor, also on faces with several windows | Run: never stuck |
| 3 | The diagonal rule works on plain points. `set_diagonals` takes a `FaceTess` today, and only reads its points and its axis | Read: `ops/diagonals.h`. Run with a changed copy |
| 4 | Neighbours always share all points, because each edge is cut once | Run: every accepted body was closed |
| 5 | Pieces may share a draw key | Run: one run accepted it. Not checked: ops that use a draw key as a unique key |
| 6 | Rounding makes no two points meet in shapes down to 1 cm | Run: none in about 1,300 shapes. A far smaller piece beside a cut wasn't tried on purpose |
| 7 | Corners within 8 steps (1 mm) of a cut can count as being on it | Run in all cases. The value 8 is a guess |
| 8 | Angle 10 degrees per band is good enough | Run: the table above |
| 9 | The bits are the same on all machines | Inferred from `detmath` and the compiler flags in `CMakeLists.txt`. One compiler was run |
| 10 | A bend whose inner radius is larger than the shape's reach has no faces that cross, unless it closes on itself | Inferred. In the runs, all refused bends turned by more than 200 degrees |
| 11 | Point ids stay when the angle changes and the number of bands doesn't | Run: 8,484 of 8,484 |
| 12 | Face ids made from the corners of a piece are unique and stay with a new angle | Inferred. The prototype numbered the pieces |
| 13 | `sweep` refuses paths with bends and accepts a list of points on an arc | Read: `shape/sweep/sweep.cc`. The second part also run |
| 14 | No kept text or saved graph changes, because both ops are new | Inferred from PD-028 |
| 15 | Smooth shading in forgedcc works on generated objects | Read: forgedcc's `docs/rendering/smooth-shading.md` |
| 16 | A path op would be enough for crash barriers in bends | Inferred. No real barrier was tried |
