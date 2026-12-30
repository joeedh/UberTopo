# Bending and twisting shapes in a procedural graph

**Status: approved** with all four recommendations and [a check of the volume](#a-check-of-the-volume-in-a-twist) on 2026-12-29 ([PD-049](../procedural-decisions.md#pd-049-shapes-twist-and-bend-in-graphs-2026-12-29)). This is draft 2, after a pressure test.
**Stage 1 is built:** [cutting and moving a shape](2026-12-29-graph-bending/stage-1-cutting.md).
**Stage 2 is built:** [the op `shape.twist`](2026-12-29-graph-bending/stage-2-twist.md), with the check of the volume. Its input `length` is called `extent`.
**Stage 3 is built:** [the op `shape.bend`](2026-12-29-graph-bending/stage-3-bend.md), without a check of the volume, and the kept text of both ops. They can't change any more.
**Stage 5 is built:** [the ops `place.twist` and `place.bend`](2026-12-29-graph-bending/stage-5-places.md), with which placed parts follow a shape, and their kept text.
Longer parts: [the ops in detail](2026-12-29-graph-bending/ops.md), [what was measured](2026-12-29-graph-bending/measurements.md) and
[the pressure test](2026-12-29-graph-bending/pressure-test.md). [What changed since draft 1](#what-the-pressure-test-changed) is below.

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
  - **Twist: yes.** No op or combination of ops can make those models, except a tower that turns in steps.
  - **Bend: yes, but less.** `sweep` already makes curved walls, curbs and handrails without windows, if the user lists the points of the arc.
    A curved terrace with windows is possible too, with `extrude` on such an outline. Bend saves listing the points, and adds curves that go up.
    It shares nearly all code with twist, so it costs little after it.
  - **If you want only one op,** take twist.
  - **For roads,** a small op that lets `sweep` follow arcs would do more than bend. Crash barriers in bends need it. It is question 4.
- **Does it work?** A throwaway prototype of both ops ran in the real evaluator:
  - It twisted and bent about 1,300 random shapes and buildings. Every result was either a closed, valid body or was refused.
    Valid doesn't mean right: see the thin plates below.
  - A twisted 40-storey tower with 1,040 windows takes 0.06 s for the op, and its body 0.14 s with the quick check in place of 0.10 s.
- **What users have to know:**
  - Twisted walls become triangles. Windows and doors have to be cut before a twist, never after. After a bend it works for upright walls.
  - **Wide thin plates whose two sides differ can come out badly wrong when they are twisted,** and no check reports it. A plate of 1 cm with small bumps on one side
    got 8 times its volume. More bands fix that. [The rule](#wide-thin-plates-in-a-twist) says how many.
  - Solid buildings and bars are right to about 1 % at 10 degrees per band.
- **Work:** four stages with one pull request each, about 2,000 lines with tests. Stages 1 and 2 give twist, stage 3 bend, stage 4 forgedcc's part.
  Tables of placed parts would be a fifth stage.
- **Decided:** [four questions](#questions-for-the-owner), all as recommended, with 3 as a last stage and 4 in a plan of its own.

## What users would make

| Model | Today | With this plan |
|---|---|---|
| Twisted tower with windows | Only a stepped one, with each storey as a part that is turned (inferred) | `extrude`, `face.openings`, `shape.twist` |
| Twisted square bar, baluster | Not possible | `extrude`, `shape.twist` |
| Corkscrew railing | Not possible: `sweep` keeps its section upright and can't climb straight up | A bar beside the axis, `shape.twist` |
| Leaning or bowed tower, gooseneck | Not possible with storeys | `shape.bend` with the axis upwards |
| Curved terrace with windows | `extrude` and `face.openings` on an outline that lists the points of both arcs. 38 points made a valid one (run) | `shape.bend` with the axis along a straight building. No list of points, and the angle is one number |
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
| `extent` (first called `length`) | float, metres | 0: to the end of the shape | How long the changed part is |
| `bands` | int | 0: one for each 10 degrees or part of them, at least 1 | How many equal bands the changed part gets |

- **Outputs:** `shape`, and `end`, a frame that says where the end of the axis went. A connector or the next part can use it.
- **Before the beginning** nothing moves. **Beyond the length** the rest moves as one rigid piece.
- **Bend** goes towards the x of the frame. Lengths stay the same on the plane through the frame's position, square to x.

### Why bands aren't an op of their own

- Bends and twists without bands are wrong or refused. One band for 90 degrees leaves 64 % of a bent bar's volume, and a twisted one is refused (run).
- A separate op would let users forget them, and give no result of its own that is worth looking at.
- The number can still be given. A tower with as many bands as storeys gets no extra cuts in its walls, because the cuts fall on the floors.
  This needs storeys of equal height. For a higher ground floor, use two twists in a row.
- **A fixed number also keeps the keys.** With 0 the number depends on the angle, so a new angle can give new keys to the cut faces.

### Why 10 degrees

Mean and worst error of the volume for 264 random twisted sections (run):

| Degrees per band | 20 | 10 | 5 | 2.5 |
|---|---|---|---|---|
| Mean | 2.1 % | 0.8 % | 0.4 % | 0.2 % |
| Worst | 18 % | 9 % | 5 % | 2 % |
| Shapes over 2 % | 78 | 28 | 6 | 2 |

- These sections have no corners between the cuts. Plates that do can be far worse, see below.
- The worst ones are thin plates far from the axis on one side. For bars and buildings the error at 10 degrees was 1 % or less.
- 5 degrees would double the faces of everything for the sake of those.

### Wide thin plates in a twist

- A twisted face becomes triangles. The middle of a diagonal lies off the true surface by about width · angle per band / 4, with the angle in radians.
- If both sides of a plate have the same corners, both are off by the same amount, and nothing is wrong. If only one side has windows or bumps, the plate gets thicker or thinner.
- **Rule:** that distance should be at most 0.15 of the thickness. The error was then at most 1.4 % (run), and 3.7 % for a plate in stage 1. Above the thickness itself, one direction was refused and the other
  gave 4 % to 162 % too much volume.
- A wall 10 m wide and 30 cm thick, with windows on the outside only, needs 59 bands for 60 degrees. A solid tower doesn't need this.
- The ops can't see the thickness, so they can't warn before the move. The guide and the description of `shape.twist` have to say it.

### A check of the volume in a twist

Added with the approval. It wasn't part of the pressure test, so stage 2 tried it first.
**It works, and is built** with a limit of one half for each space: [the numbers](2026-12-29-graph-bending/stage-2-twist.md#the-check-of-the-volume).

- **Why it can work:** an exact twist doesn't change the volume of a closed shape. So `shape.twist` can compare the volume before and after, and refuse a result that is clearly wrong.
  The message names both volumes and the number of bands, and says to use more.
- **What stage 2 has to settle:**
  - The limit. No sound shape may be refused at 10 degrees per band: the 264 sections above were off by up to 9 %, and bumpy plates by 4 % to 700 %.
  - What happens to shapes that aren't closed or are empty. They have no volume to compare.
  - Whether the answer is the same on every machine, since a refusal is part of the result.
  - Whether the refusal makes a model unusable that a user would have accepted. Then the limit is too low.
- **What it can't find:** one bad wall in a large building, which hardly changes the whole volume. The rule above stays in the guide.
- **Bend** changes the volume on purpose when the shape lies to one side. Stage 3 compared it with the calculated volume, and built the op [without a check](2026-12-29-graph-bending/stage-3-bend.md#no-check-of-the-volume).
- If it turns out not to work, the outcome of stage 2 says why, and the op is built without it.

## How it works

1. Work out the cuts from the axis, the length and the number of bands.
2. Cut each edge once where it crosses a cut. Both neighbours use the same new points, so no gap can open.
3. Cut each face with `PathFinder` from `ops/bands_find.h`, which `cutBands` uses too. It needs no editor.
4. Choose the diagonals on the face while it is still flat, by the rule in `ops/diagonals.h`.
5. Move the points on the cuts with exact formulas. A point between two cuts goes to the matching place on the straight line between them.
   Round each point once to whole grid steps (about 0.12 mm).
6. Leave a piece whole if it would still be flat to within one step with 45 degrees in its band. Split the others into triangles.

- **Why straight between the cuts:** the long edges of a shape have no corners there, so they are straight. Corners that followed the true arc came out of thin plates on
  the other side: a bent plate got up to 8.5 times its volume. With the straight formula the same plates stayed within 4 % (run).
- **What that costs:** floors between two cuts get smaller by up to 0.4 % at 10 degrees. They stay flat and level.
- **Why 45 degrees and not the real angle:** then a new angle never changes which pieces are split, and the ids stay.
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

- A bend whose inside reaches its centre, measured between the beginning and the length only. The message gives the reach, the radius and the smallest length that works.
- More than 45 degrees in one band, more than 1,000 bands. A bend over 360 degrees was on this list too, but [stage 3](2026-12-29-graph-bending/stage-3-bend.md#what-differs-from-the-plan) allows it for coils.
- Two points that rounding put in the same place, or a triangle without area. The message names the faces.
- A negative length or number of bands, numbers that aren't finite, and points that would lie more than 8,192 m from the origin.
- A shape that no cut can get through. That never happened in the runs.
- **Crossings are found by `body.finish` with `check` = `full`,** as for the other ops. In the runs it refused 14 bends that closed on themselves and
  2 twists of thin plates with too few bands. The quick check, which is the default, doesn't search for crossings (read), and the guide has to say so.

### Placed copies and assemblies

- The ops take one shape. They don't touch placed parts.
- Balconies on a twisted tower or posts on a curved wall need their frames moved by the same formula. That is question 3.
- `body.realize` accepted turned and mirrored copies of changed bars, 60 of 60 (run).
- Copies of a twisted part work as before: twist the shape first, then make the prototype.

### Same bits everywhere, cache and cost

- **Both ops can be `Exact`.** Sine and cosine come from `detmath`, which `revolve`, `sweep` and `frame.turned_by` use already (read). The rest is plain arithmetic
  with doubles. The exact formulas and the rounding gave the same bits with four compilers on x86-64 (run). ARM wasn't tried, and CI has to confirm the ops themselves.
- **The cache** needs nothing new. The key is made from the inputs, as for every op. A change of the angle runs the op and the body again.
- **Cost:** 4 to 5 microseconds for each resulting face. [All times](2026-12-29-graph-bending/measurements.md#times).

## Stages

One pull request each. Every stage updates the guides, `all_ops.txt` and the op's description.

1. **Cutting and moving a shape, without an op** (about 450 lines and 350 of tests). **Built,** [outcome](2026-12-29-graph-bending/stage-1-cutting.md)
   - A function in `shape/` that takes a shape, the cuts and a formula, and gives the new shape. The rule for the diagonals takes plain points too.
   - Tests: neighbours share all points, columns and draw keys are copied, faces with holes, corners on or near a cut, a slanted axis, no point moves at angle 0,
     the editor's results stay the same, a bent plate with bumps between the cuts on one side, two shapes that share a wall.
2. **`shape.twist`** (about 200 lines and 350 of tests). **Built,** [outcome](2026-12-29-graph-bending/stage-2-twist.md)
   - First try [the check of the volume](#a-check-of-the-volume-in-a-twist).
   - Tests: volumes against the table above, level floors, a tower with windows, a corkscrew, a bar of 1 cm, the same ids at 40 angles,
     a wide plate by the rule above, angles from arithmetic, the frame `end`, every message, random shapes with the full check, a time limit for the tower.
3. **`shape.bend`** (about 150 lines and 250 of tests). **Built,** [outcome](2026-12-29-graph-bending/stage-3-bend.md)
   - Tests: the same, a terrace with windows, the limit of the inner radius from both sides, a full circle.
   - A kept text with both ops and at least 100 rows. It takes in some of the
     [13 older ops](2026-12-28-small-site-outcome/stage-7-end.md#older-ops-that-no-kept-text-has) that no kept text has. After this the ops can't change (PD-017, PD-028).
4. **forgedcc** (about 150 lines, tests and guide)
   - A test by script: a twisted tower and a curved terrace, drawn, picked, changed, saved and loaded, with pictures.
   - A part in `docs/scripting-geometry.md`, and a check of smooth shading on a twisted bar.
5. **Tables of placed parts** (about 150 lines and 200 of tests). **Built,** [outcome](2026-12-29-graph-bending/stage-5-places.md)

- **How long:** the closest example is [wires between copies](2026-12-29-wires-between-copies.md): its two ops took about an hour from the first draft to the guides,
  by the times of the commits, and forgedcc's part another hour and a half. Stages 1 to 3 are about three times those ops,
  and stage 4 is about as much as forgedcc's part was. So four to seven hours for an agent. This is a rough guess.
- **The largest risk** is in stage 1. If the ops share too little with the editor, the cutting exists twice.

## Questions for the owner

Answered on 2026-12-29: yes to all four recommendations ([PD-049](../procedural-decisions.md#pd-049-shapes-twist-and-bend-in-graphs-2026-12-29)).

1. **Build twist, and then bend?**
   - **Recommended: yes, both, twist first.** Twist has no substitute. Bend is worth it for leaning and bowed buildings, and saves work for curved ones. It costs about a fifth of the work.
   - Only twist is a good smaller choice, and a better one than draft 1 said: a curved terrace with windows is possible today.
2. **Should the ops choose the number of bands themselves, one for each 10 degrees, unless the user gives it?**
   - **Recommended: yes.** The other choice is that the user always has to give a number.
   - What follows: with the automatic number, a new angle can give cut faces new keys. A material that was set on a single piece would then be lost. With a given number, all keys stayed at 40 angles (run).
   - The 10 degrees can't change later.
3. **Should tables of placed parts be twisted and bent too** (`place.twist`, `place.bend`), so that balconies follow a twisted tower?
   - **Recommended: yes, as a last stage,** after the shapes have been used for a while. Each part would move and turn, but keep its own form.
   - On a bent wall the parts stand exactly on it ([stage 5](2026-12-29-graph-bending/stage-5-places.md#what-held-and-what-broke): not if it is slanted to the axis). On a twisted wall they do so only at the heights of the cuts, such as the floors of a tower. Between them, the middle of a wall
     20 m wide can be up to 0.8 m away at 9 degrees per band (calculated).
4. **Should `sweep` be able to follow arcs?** A small op would turn the bends of a path into straight runs, for example one for each 5 degrees.
   - It gives simple curved walls without a list of points, and crash barriers in bends, an open point of [plan 7](procedural-tasklist.md#from-plan-7).
   - **Recommended: yes, in a small plan of its own.** It shares nothing with this one and can come first, if roads matter more to you than towers.

## Left out

- Tapering, bending along any curve, and other formulas. The function of stage 1 could take them later.
- Bends in two directions at once. Two `shape.bend` nodes in a row should do it: the second one gets triangles, which can be cut as well. Of 158 random shapes changed twice, 1 was refused (run).
- Skeletal deformation, which has a place of its own (PD-001).
- Openings in twisted walls. `face.openings` needs flat upright walls.
- Cutting wide faces lengthwise too, for thin plates in a twist. It would run before the twist, so it can become an op of its own later.

## Claims that the plan depends on

After the [pressure test](2026-12-29-graph-bending/pressure-test.md). **Read**: found in the file. **Run**: a prototype showed it. **Inferred**: neither.

| # | Claim | Basis |
|---|---|---|
| 1 | A shape has flat or nearly flat faces with straight edges, and no wires, curves or UVs | Read: `shape/faces/shape.h` |
| 2 | `PathFinder` works on plain points without an editor, also on faces with several windows | Run: never stuck |
| 3 | The diagonal rule works on plain points. `set_diagonals` takes a `FaceTess` today, and only reads its points and its axis | Read: `ops/diagonals.h`. Run with a changed copy |
| 4 | Neighbours always share all points, because each edge is cut once | Run: every accepted body was closed |
| 5 | Pieces may share a draw key | Run, and read: `proc/nodes/columns/collection.h` says that nothing compares them |
| 6 | Rounding makes no two points meet in shapes down to 1 cm | **Broke for very sharp tips:** a wedge of 20 mm over 1 m was refused at 5 of 572 places. Never wrong silently |
| 7 | Corners within 8 steps (1 mm) of a cut can count as being on it | Run. Fewer shapes are refused with it than without. The value 8 is a guess |
| 8 | 10 degrees per band is good enough | **Broke for thin plates.** Repaired for bends by the straight formula. For twists there is a rule for the user |
| 9 | The bits are the same on all machines | Run for the formulas with four compilers on x86-64. ARM is inferred |
| 10 | A bend whose inner radius is larger than the shape's reach has no faces that cross, unless it closes on itself | **Broke** with the formula of draft 1. Run without a fault with the new one |
| 11 | Point ids stay when the angle changes and the number of bands doesn't | Run: 8,484 of 8,484 |
| 12 | Face ids made from the corners of a piece are unique and stay with a new angle | **Broke** with the rule of draft 1. Run with the new one: all ids stay at 40 angles |
| 13 | `sweep` refuses paths with bends and accepts a list of points on an arc | Read: `shape/sweep/sweep.cc`. The second part also run |
| 14 | No kept text or saved graph changes, because both ops are new | Inferred from PD-028 |
| 15 | Smooth shading in forgedcc works on generated objects | Read: forgedcc's `docs/rendering/smooth-shading.md` |
| 16 | A path op would be enough for crash barriers in bends | Inferred. No real barrier was tried |

## What the pressure test changed

- **Points between two cuts** move on straight lines and not on the true arc.
- **Which pieces are split** no longer depends on the angle.
- **The automatic number of bands** ignores tiny errors of arithmetic.
- **Angle 0** is no special case any more: the cuts and the column `band` are there too.
- **Edges are cut** from the end that comes first by its place, not by its number. Neighbouring shapes then always agree.
- **New:** the rule for wide thin plates in a twist, and rules for odd inputs and for points far away.
- **Corrected:** a curved terrace with windows is possible today, windows can also be cut after a bend, and the worst error is far larger than 10 %.
- **Question 3** has an answer for bent walls now. For twisted walls it holds only at the cuts.
