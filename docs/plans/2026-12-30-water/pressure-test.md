# Pressure test of the plan for lakes and rivers

Of draft 1 of [the plan](../2026-12-30-water.md), on 2026-12-30, by a fresh agent. The programs weren't kept. The body that draft 2 uses, with cells finer than the samples, was tried afterwards and isn't in here.

**Verdict: the idea of a second height grid holds. The body as described (claim 2), the 10 cm overlap (claim 3) and the river bed (claim 6) don't.** Two other ways to make the body work in a prototype.

- Everything marked [run] is one prototype with its own tracing of the shore, on tiles of 41 x 41 samples unless stated. The bodies went through shape::build_body (quick check) and shape::check_body (full check).
- Nothing in either repository was changed, and no permanent test was run.

## Claims

| Claim | Result |
|---|---|
| 1. The difference is a surface of the same kind, and its zero line can be followed | **Holds for the surface** [read]: it is linear in the samples. The zero line could be followed at 4 to 16 steps per cell. **Broken for "a mark for each cell"**, see below |
| 2. The body passes the checks | **Broken** [run]. 0 of 72 random tiles passed the quick check. Of 8 hand-made scenes, only one passed at 4 steps per cell |
| 3. No gap with 10 cm | **Broken** [run]; beside a road only [read] |
| 4. No dents or bumps | **Broken, but small** [run]: 7.4% of the difference in level, on both sides of a step (1 m: 7.4 cm, 3 m: 22 cm). One lake alone is exactly level |
| 5. Smooth in bends | **Holds for wide bends, broken in tight ones** [run] |
| 6. The dug bed holds the river | **Broken on a cross slope** [run]. It holds on ground that falls with the line, and across a hollow 3 m deep |
| 7. Same bits everywhere | **Open** [not run]. Filling and tracing need only + - * /, and the op table allows those [read]. Nothing was compared between machines or thread counts |
| 8. 2 km well below 1 s | **Finding the water holds, the body doesn't** [run], see "Times" |

### Claim 2: why it fails
- Surface and bed share all their corners at the shore. Where a triangle has three shore corners, both faces get the same triangle, and the check reports faces that lie on each other. This happens in bays, narrow channels and block corners.
- Finer steps make it worse: with one step per cell 4 of the 8 hand-made scenes passed, with four steps 1 did.
- **A vertical edge of 5 cm at the shore cures it.** All 8 hand-made scenes then passed the full check with 4 steps per cell, and 48 of 48 random tiles with 8 steps.
- With 4 steps, steep ground still fails the full check: 1 of 12 and 0 of 12 tiles passed at mean slopes of 155% and 124%. A straight piece of shore is then up to 16 cm off the ground, and 6.25 cm is allowed. The quick check doesn't see this.
- **One solid space for all water is refused** as soon as there are two separate waters ("two rooms") [run].
- An edge is known by its two corners, so the surface and the bed can't both have an edge between the same two shore corners [read]. The prototype put an extra corner into the bed.

### Claim 3: how large the gaps are
How far the drawn edge of the water hangs above the drawn ground, 12 tiles each, samples 5 m apart unless stated:

| Ground, mean slope | Overlap 10 cm | Overlap 20 cm |
|---|---|---|
| Nearly flat, 4% | none | none |
| Smooth, 33%, shortest wave 60 m | 4 cm, on 0.7% of the shore | none |
| 33%, shortest wave 20 m | 28 cm, on 10% | 16 cm, on 1.7% |
| Hilly, 155% | 1.5 m, on 37% | 1.4 m, on 27% |
| Hilly, 154%, samples 2 m apart | 30 cm, on 10% | 19 cm, on 1.3% |

- The guide already states 11 cm beside a road and 22 cm where level ground bends into a slope ([its guide](../../design/procedural-level-ground.md), lines 79 and 90) [read]. Dug hollows and river beds have such bends.

### Claims 1 and 6: details
- **Filling by samples is wrong for small forms.** On 200 random tiles with samples 5 m apart, the number of separate waters was wrong on 28, and the number of dry pieces on 35. At 2 m it was 1 and 3.
- **Lowering the ground by 10 cm joined separate waters** on 15 of the 200 tiles (5 at 2 m). So the body can have water that the lake doesn't.
- **Bends** (water 12 m wide, 1% fall, 5 m samples): the surface is off by 0.4 cm at a radius of 20 m, and by 1.5 cm in a right-angle bend of 12 m. In a hairpin it is off by 12 cm at 12 m and by 76 cm at 8 m. At 3% fall these are three times as large.
- **Cross slope up to which the bed holds** (half width 3 m, water 1 m above the bed, bank slope 0.5):

| Samples | Line 0.5 m below the ground | 1 m | 2 m |
|---|---|---|---|
| 5 m apart | 3% | 6% | 13% |
| 2 m apart | 6% | 12% | 24% |
| 1 m apart | 8% | 16% | 31% |

### Times on 401 x 401 samples, [run] once each

| Ground | Shore edge of 5 cm, 4 steps per cell | Whole cells (below), level top |
|---|---|---|
| Smooth, 13 waters | 0.9 s, 38,368 faces | 0.26 s, 5,300 faces |
| Hills | 2.3 s, 83,575 faces | 1.1 s, 9,047 faces |
| Rough | 4.1 s, 163,412 faces | 2.3 s, 13,334 faces |

- Finding the wet places took about 20 ms, tracing the shore 0.1 to 0.4 s. Nearly all the rest is build_body.
- The full check of the whole-cell body took 3.5 to 15 s with a level top, and 22 to 47 s with a curved one.
- These grounds have many lakes and long shores. One large lake alone wasn't timed.

## What has to change, most important first

1. **Another shape for the body.** Two ways:
   - **a. Whole cells. I recommend this one for normal slopes.** The water covers every cell that is partly wet, plus one more. Its outline follows grid lines inside the bank, with vertical sides. No shore has to be cut.
     - Drawn gaps: none with the extra cell on all 72 tiles, up to mean slopes of 434%. Without the extra cell, up to 1 mm.
     - The full check passed on all 36 tiles with mean slopes up to 33% and on all 12 hilly tiles with 2 m samples. With 5 m samples, 1 to 6 of 12 tiles failed at mean slopes above 100%, because the bed there swings up through the surface. The two steep large tiles failed too. The op has to test each cell and lower the bed.
     - Its price: a cut view shows water up to about two cells into the bank, and the bed isn't exactly the ground: up to 23 cm above it at 33% slope, and 1.5 to 4.4 m on steep ground. **The owner has to see this before choosing.**
   - **b. A cut shore with a vertical edge of 5 cm.** Closer to the plan and exact in a cut view. It needs shorter pieces on steep ground, 7 to 12 times as many faces on the large tiles, and an overlap that follows the drawn ground.
2. **Drop the fixed 10 cm, or measure it.** With b, compare the shore with the drawn triangles and enlarge the overlap, or report the largest gap as an output. The question to the owner has to say that 10 cm shows gaps.
3. **River beds.** ground.descend needs the width and the bank slope, and has to look at the lowest ground on both sides, not only below the line. Otherwise 0.5 m fails on almost any hillside. water.river should name the lower side in its error.
4. **One space for each separate water,** found on the finished body, with an id that doesn't depend on the order.
5. **The type water needs more than a mark for each cell.** Decide wet or dry on a finer grid (8 steps per cell were used for comparison), and keep which lake or river each piece belongs to.
   - Say what height dry samples get. For one lake it must be the lake's level everywhere, or the surface bends at the shore.
   - Use the ground without the overlap to decide what is connected, then restrict the body to that.
6. **Refuse or warn about tight bends:** where two parts of the line with different heights are both within reach of the water plus two samples.
7. **River into a lake:** limit the step, or spread it over several samples. State the 7.4% as a known limit.
8. **Lower the stop rule or the scope for time.** The body alone can pass 1 s. State the limit for one large lake, and time that first.

## Ops

- The signatures fit the op table [read]: optional inputs, columns, several outputs, and the types terrain, coll, column, frame, curve, profile and body exist. No op has one of these names.
- water needs its own type functions (hash, ids, rename, read, write, bytes).
- **water.cover with ground.follow has gaps** [read]: ground.follow reads heights only at its stations, so a road can dip under water between them. It also needs a curve that starts and ends outside the tile.
- **corridor.place refuses ground with other face classes** [read], so water has to stay a separate body, as planned.
- terrain.level_along, corridor.clearance and ground.height are the patterns to reuse. No existing op makes water or digs a free outline.
- "Solid is anything but air" is in docs/decisions.md, line 1136 [read].

## Scenes that fail

| Scene | Input | Result |
|---|---|---|
| Round lake | height (x² + y²)/400, level 3, 5 m samples | Planned body refused |
| Flat shore | height x/100 + 0.02 sin(y/6), level 0 | Planned body refused |
| Channel 3 m wide | min(3, 0.5 abs(y - 1.3) - 0.8 + 0.001 x), level 0 | Planned body refused |
| Several lakes | random hills, level 0, one space | Refused: two rooms |
| River on a hillside | 20% across, 1% along, line 0.5 m below the ground | Water runs 108 m away; an error with reach 30 |
| Hairpin | radius 8 m, 3% fall | Surface off by 2.3 m, **without an error** |
| Low sill | two hollows, ridge less than 10 cm above the water | The body joins them, **without an error** |
| Low island | top less than 10 cm above the water | The planned body covers it, **without an error** [not run, follows from the lowering] |

## What wasn't checked

- A real road from corridor.place beside water, and a road on a dam through water
- Pictures. Gaps were only calculated from the triangles
- Lakes with different levels in one body, and a river that really flows into a lake. Only the step in the surface was measured
- terrain.basin, ground.descend, water.at and water.cover as ops, and ids after an edit
- Threads, other machines, and saving and reading
- Rivers were checked as bodies on 8 grounds only; both new shapes passed the full check on all 8

