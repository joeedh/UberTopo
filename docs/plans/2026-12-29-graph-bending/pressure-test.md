# Pressure test of bending and twisting shapes

Part of [bending and twisting shapes](../2026-12-29-graph-bending.md). Done on 2026-12-29 against draft 1, by an agent that saw the plan and the code but not the author's reasoning.

## Result

- **The plan holds in outline.** Two ops, cutting bands themselves, on plain points, with `PathFinder`: nothing speaks against that.
- **Five things broke** that could not have been repaired after the ops are in a kept text:
  1. The formula for points between two cuts. Thin plates came out with up to 8.5 times their volume, and the full check passed them.
  2. The rule for which pieces stay whole. It gives faces new ids at ordinary angles, not only near 0 degrees.
  3. The automatic number of bands. An angle of 30.000000000000004 degrees gets 4 bands instead of 3.
  4. Angle 0 as a special case. The column `band` and the ids of the pieces would disappear at exactly 0.
  5. The end from which an edge is cut. Two shapes that share a wall can get points one grid step apart.
- **One limit has no cure inside the ops.** A wide thin plate whose two sides have different details gets thicker or thinner when it is twisted.
  Only more bands help. Draft 1 said "in the worst case nearly 10 %". That is wrong: 8 times the volume was measured.
- **One reason for bend is weaker.** Today's ops already make a curved terrace with windows.

## How it was tested

- **Prototype:** a changed copy of the author's program. It has both formulas, both rules for whole pieces, ids made from corners, and chains of changes. It isn't in the repository.
- **Build:** `clang-cl-rel` on one Windows machine. The result went through the real `body.finish` with the full check unless stated.
- **The two formulas** are called here:
  - **exact:** draft 1. Every point moves by the sine and cosine of its own height.
  - **straight:** the points on the cuts move exactly. A point between two cuts goes to the matching place on the straight line between them.

## What broke

### 1. Points between two cuts (claims 8 and 10)

- **Why:** a corner between two cuts goes onto the true arc. The long edges on the other side of the plate have no corner there, so they stay on the straight line
  between the cuts. The gap is 0.38 % of the radius at 10 degrees per band. It doesn't depend on how thick the plate is.
- **Input:** a plate of 1 to 10 cm, with six small bumps between the cuts on one side, bent by 60 degrees either way in 6 bands, with a radius of 2, 10 or 40 m (run):

  | Formula | Runs | Refused | Volume after / before |
  |---|---|---|---|
  | exact | 24 | 6 | 0.60 to 8.49 |
  | straight | 24 | 0 | 0.97 to 1.02 |

- **Why draft 1 didn't see it:** its random sections have no corners between the cuts. Both formulas give the same volumes for the twisted ones there (run, 700 sections).
- **Facades** bent or twisted by 90 degrees, all accepted (run):

  | | exact | straight |
  |---|---|---|
  | Terrace of 80 m, 9 bands: wall pieces out of flat by | up to 21.6 cm | 0 |
  | the same: triangles | 2,000 or more | 0 |
  | the same: faces | 4,054 | 2,024 |
  | the same: volume | 0.9988 | 0.9949 |
  | Tower of 10 storeys, 9 bands: volume | 0.9995 | 0.9949 |

- **The price:** floors get smaller between two cuts, by 0.4 % at 10 degrees. They stay flat and level.
- **The gain besides:** upright walls stay flat rectangles in a bend, so `face.openings` also works **after** the bend (run with 4 and 9 bands).
- **Change:** the ops use the straight formula.

### 2. Which pieces stay whole (claim 12)

- Draft 1 leaves a piece whole if it is flat to within one step after the move. So the angle decides, and each switch gives new ids.
- 40 angles with a fixed number of bands. Faces that kept their id at all of them (run):

  | Shape | Rule of draft 1 | Decided as if each band turned by 45 degrees |
  |---|---|---|
  | Bar of 12 mm | 2 of 98 | 98 of 98 |
  | Bar of 5 cm | 90 of 98 | 98 of 98 |
  | Bar of 30 cm | 98 of 98 | 98 of 98 |
  | Tower of 10 storeys with windows | 2,691 of 3,731 | 3,731 of 3,731 |

- **Change:** the fixed 45 degrees, which is also the most that a band may turn. Very thin bars get a few triangles that they wouldn't need.
- Ids made from the face and the corners of the piece were unique in all these runs.

### 3. The automatic number of bands

- 0.1 · 3 · 100 is 30.000000000000004 in doubles, and 1.1 · 100 is 110.00000000000001. Rounding up gives 4 and 12 bands instead of 3 and 11 (run).
  An angle that a graph calculates would then change every id of the cut faces.
- **Change:** subtract a small tolerance before rounding up.

### 4. Angle 0, very small angles and odd inputs

- "`angle` = 0 gives the shape back unchanged" leaves out the column `band`. A graph that reads it would fail at exactly 0 (read: a missing column is an error).
- R = 1 / k grows without a limit for tiny angles, and 0 times infinity isn't a number (inferred).
- Negative `length`, negative `bands` and numbers that aren't finite had no rule.
- An empty shape is valid input: `body.finish` accepts it (run). Draft 1 would have refused it as "nothing beyond the beginning".
- **Change:** 0 isn't a special case, and each of the others has a rule in [ops.md](ops.md).

### 5. The end from which an edge is cut

- Draft 1 starts at the end with the smaller point number. Two shapes that share a wall number their points differently.
- Cutting the same edge from either end gave another grid point in 87 of 1.9 million random edges (run).
- 300 random pairs of buildings that share a wall showed no difference under either rule (run). So it is rare, but a gap of one step would be hard to find.
- **Change:** start at the end whose place comes first by x, then y, then z.

### 6. Twisted wide plates (no cure in the ops)

- **Why:** a twisted face between two cuts isn't flat, so it becomes triangles. The middle of the diagonal lies off the true surface by about
  width · angle per band / 4, with the angle in radians. If the two sides have different corners, their diagonals differ, and the plate gets thicker or thinner by that much.
- **The same plate as in 1,** twisted by 60 degrees in 6 bands about one long edge: 7 of 16 refused, the others with 0.83 to 8.0 times the volume. The straight formula doesn't help (run).
- **Plates of 5 and 30 cm,** 0.3 to 10 m wide, 6 to 192 bands. The ratio is the distance above, divided by the thickness (run):

  | Ratio | Volume of plates with bumps on one side |
  |---|---|
  | up to 0.15 | wrong by up to 1.4 % |
  | 0.18 to 0.9 | wrong by up to 6.1 % |
  | above 1 | one direction refused, the other 4 % to 162 % too large |

- **Plates that are the same on both sides** were never wrong by more than about 0.5 %, whatever the ratio (run).
- **Example:** a wall 10 m wide and 30 cm thick, with windows on the outside only, needs about 50 bands for 60 degrees to stay under 1 %.
- **Solid buildings aren't affected.** The towers above have no thin walls, and their volume was right to 0.5 %.
- **Change:** the plan and the guide name the limit and the rule. The ops can't see how thick a part is. An op that also cuts the wide faces lengthwise could come later
  as an op of its own, because it would run before the twist (inferred).

### 7. Smaller corrections

- **The reach of a bend** must be measured only between the beginning and the length. A wide foot that reaches 3 m beyond the arc is fine with a radius of 0.95 m (run).
- **Large coordinates:** a long rigid part can swing beyond 8,192 m. The op has to check that before it converts to whole steps, or the number overflows (read: `StepPoint` has 32 bits).
- **Points that fall together** are merged silently by `ShapeMaker::point` (read: `shape/faces/shape_maker.cc`). The op has to look for them itself.
- **The spaces table** has to be kept as it is. Building it anew loses columns that a graph added (read: `finish_spaces` in the same file).
- **Storeys of unequal height:** "as many bands as storeys" only works for equal ones. With a ground floor of 4.5 m, the cuts miss the floors and the tower has 4,167 faces instead of 3,731.
  Two twists in a row, one for the ground floor, give 3,731 again (run).
- **Curved terrace today:** `extrude` and `face.openings` on an outline of 38 points, which an author can list, made a valid terrace with 5 storeys, windows and doors (run). Draft 1 counted this as a reason for bend.
- **`corner` and `number`** name several faces after the change, so a join by equal columns can find more than one partner (inferred).

## What survived

| # | Claim | Evidence |
|---|---|---|
| 1 | Shapes have straight edges and no wires, curves or UVs | Read |
| 2 | `PathFinder` works on plain points | Run: never stuck, also with diamond holes whose corners touch the cuts. The result didn't depend on node numbers in 6 to 8 numberings |
| 3 | The diagonal rule works on plain points | Run |
| 4 | Neighbours share all points | Run: every accepted body was closed |
| 5 | Pieces may share a draw key | Read: `proc/nodes/columns/collection.h` line 51, "Draw keys have no order, as nothing compares them". But `sweep` gives the two halves of a side different keys |
| 6, 7 | Rounding, and 8 steps around a cut | Run, for tips that aren't very sharp. A wedge from 20 mm to nothing over 1 m was refused at 5 of 572 places, 1.8 to 5.2 mm beyond a cut. It was never wrong silently. Without the 8 steps, blunter tips are refused too |
| 9 | The same bits everywhere | Run for the formulas: see below |
| 11 | Point ids stay with a new angle | Not run again. The author's run stands |
| 13 | `sweep` refuses bends | Read: `shape/sweep/sweep.cc` |
| 14 | No kept text changes | Inferred: both ops are new |
| 15 | Smooth shading | Read only: forgedcc's `docs/rendering/smooth-shading.md` |
| 16 | A path op is enough for crash barriers | Not tested |

### The same bits

- A small program with `detmath`, a slanted axis, twist and bend, the straight line between two points and the rounding, for 3 million random points (run).
- MSVC, clang-cl, g++ and clang++ gave the same bits, with and without AVX2 and FMA instructions, as long as contraction is off. All on one x86-64 machine, with Linux in WSL.
- With contraction left on, clang and g++ gave other bits. So the flags in `CMakeLists.txt` lines 15 to 30 are needed. They cover every library.
- The program used the exact formula of draft 1, and a straight line between two moved points. ARM wasn't run. The op itself wasn't compiled by other compilers.

### Shapes that were tried on purpose

- **Twice and three times** (run). Later changes had a slanted axis:
  - 158 random sections changed twice: 1 refused, as a crossing.
  - About 120 changed three times: 4 refused. In 2 of them points had fallen together.
  - 400 simple bars changed three times: 2 refused, and one more band helped both.
- **`body.realize`:** 60 of 60 made, with three turned or mirrored copies of a changed bar, joined with a cube (run). The first try showed that every id has to be one that the op got or made.
- **8,180 m from the origin:** 159 of 159 accepted, with the usual errors (run).
- **Full circle:** 359 degrees is accepted. At 360 degrees the ends lie on each other, and `body.finish` refuses that (run).
- **Roofs:** gable and hip roofs of 60 m, bent by 80 degrees: volume 0.995 (run).
- **Another storey on top:** with a band for each storey, 3,667 of 3,731 faces keep their id. With 9 bands for any height, 2,347 of 4,627 do (run).
- **Times:** a wall of 500 m with 380 windows takes 33 ms with 10 bands and 97 ms with 1,000. A slab with 800 holes and 36 bands takes 40 ms (run).

## Stages and estimate

- The stages work as separate pull requests. Stage 1 has no op, so nothing in it is final.
- The estimate of lines is believable. The bands for the editor took 840 lines and 720 of tests, and `shape.mirror` 387 and 445.
- The estimate of time is on the high side. It multiplies forgedcc's part by three as well, although that part is about as large as last time.

## What wasn't tested

- The ops themselves. Everything ran with prototypes.
- An assembly as a whole, and ops further down that select faces by id. Only the ids were compared.
- Hollow buildings with real wall thickness, and shapes that aren't closed.
- How twisted walls look when drawn.
