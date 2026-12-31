# Bridges and culverts: the pressure test of draft 1

Part of the [plan](../2026-12-31-bridges.md). A fresh agent did it on 2026-12-31. The numbers of claims are those of draft 1.

**Result: the riskiest part works.** Gaps and abutment walls were built as a prototype and gave 2272 bodies in random cases. All passed the full check. Four things in the plan are wrong or missing, and each has a small fix (see "Changes I recommend").

"Run" means that a throwaway program measured it. "Read" means that it is from the code only.

## The 12 claims

1. **Slopes unchecked in a gap: held, with one exception (run).** Both sides stay exact.
   - The test for folding slopes still runs inside the gap. It refuses tight bends there although the gap has no slope.
   - Example: a bend of radius 15 m over the water, with the road 5 m above the ground. It is refused at 136.5 m, inside the gap from 134.1 to 151.6 m.
2. **One ground face with a single outline: broke for two gaps (run).** One gap gives a single outline. Each part of the road between two gaps is a hole in the ground face, so N gaps give N-1 holes.
   - The body format allows holes, and the full check and the triangles accept them (1 to 4 gaps run).
   - `Placing::add_face` and `FaceNames` assume one outline for each face and have to change.
   - Opening the blocks as if the road were there works.
3. **Flat walls: held (run).** The lower corners have the same x and y as the upper ones, so each wall is exactly upright and flat. At the feet of the slopes the walls are triangles.
4. **Slopes meet the ground beside an abutment: held (run).** Banks up to 2:1 in random cases and 3:1 in named ones.
5. **Ground below the road at the gap's ends, refusal rare: broke (run).** With the plan's height (water level + clearance + deck) many roads are refused. Adding the highest ground across the lanes at both ends, plus 0.3 m, almost removes that. Refused, of the roads that got as far as this check:

   | Ground | As planned | With the ground at the ends |
   |---|---|---|
   | flat | 5 of 80 | 0 of 159 |
   | gentle | 13 of 69 | 1 of 137 |
   | hilly | 14 of 50 | 3 of 100 |
   | rough | 10 of 22 | 3 of 52 |

   The rest are bumps under a slope, as only the lanes were added.
6. **Deck from flat faces within 1 cm: held if the cross sections are close enough (calculated from the road's own surface; no deck was built).** Largest distance in height, and sideways at the edges, on a line with waves in its grade, roads 9 and 18 m wide:

   | Radius | Sections every 2 m | 1 m | 0.5 m |
   |---|---|---|---|
   | 15 m | 17 / 53 mm | 15 / 13 mm | 9.6 / 3.3 mm |
   | 20 m | 19 / 36 mm | 15 / 9 mm | 3.3 / 2.3 mm |
   | 40 m | 13 / 15 mm | 3.5 / 3.8 mm | 2.9 / 1.0 mm |
   | 200 m | 3.0 / 2.6 mm | 1.1 / 0.7 mm | 0.4 / 0.2 mm |

   No road is drawn in the gap, so this matters only at the two ends. There the road's edge is straight across, so the only step is the one that the plan chooses.
7. **Hashes without gaps: held, but only if the saved form does not grow (run).** 40 roads gave the same hash of the corridor and the same drawn triangles in the changed and the unchanged library. The hash is made from the saved form, so gaps and `wall_material` may be written only if there are gaps. The new op version changes the keys of the run's cache (read).
8. **No dam from `terrain.level_along`: held (run).** The slopes reached the ground on their own. Of the 1760 random river cases, 3 were refused because a foot was beyond the terrain's samples and 8 because a slope folded in a tight bend.
9. **`water.crossings`: broke as specified (run for the slant, reasoned for the rest).** See counterexamples 1, 4 and 5.
10. **Ids stay when a gap moves: mostly held (run).**
    - With pieces of 50 m, all 43 faces kept their ids when the gap moved by 0.5 to 8 m.
    - With pieces of 8 m, 127 of 133 did once it moved by 2 m or more. A regular station near the gap's end comes or goes, and one row of pieces with it.
    - The first gap always replaces the ids of the left and the right ground, as they become one face.
11. **Other readers: held by reading only, with one gap.** `corridor.clearance` and `corridor.keep_clear` treat a gap as road, so nothing is planted under a bridge. `corridor.fit` and `corridor.place` know no mouths, so only `corridor.apron` can refuse a drive's mouth in a gap.
12. **A recess looks like a culvert: not checked.**

## Counterexamples

1. **Slanted river: the dam stands in the water.** River 8 m wide, road 9 m wide, fill 2, straight line. The plan looks for water across the lanes only, but the slopes are wider. Means are over the roads that touch the water:
   - 27 degrees off square: 3 of 30 roads touch the water, about 1 m²
   - 45 degrees: 30 of 30, 26 m² on average, 55 m² at most
   - 60 degrees: 30 of 30, 107 m² on average, 237 m² at most
   - Looking 4.6 m further on both sides (fill x (clearance + deck) + verge) leaves none at 45 degrees and 5 of 28 at 60 degrees. With 7.6 m none is left. The gap at 60 degrees grows from 38 to 65 m.
2. **A bank of 1:1 with the ground 3 m above the water**, river 8 m wide, clearance 1 m, deck 0.8 m: refused by 0.49 m at a slope. With a bank of 3:1, by 1.22 m at a lane. With a grade of 8%, by 0.61 m. All three work with the fix for claim 5.
3. **`ground.follow` refuses the line at the river,** before `curve.raise` sees it: it follows the banks and gets steeper than 25%. Hilly ground after the river was cut: 29 of 40 refused with `spacing` 20, 12 of 40 with 40, none with 80 or 200 (the default). On the ground from before the river: 1, 0, 0 and 0.
4. **One river crossed twice gives two rows with the same key,** but gaps need unique keys, as their stations and walls are named by them.
5. **Two waters close together:** the margins overlap or leave less than 1 m, which `corridor.fit` refuses. `water.crossings` has to merge such rows. Water at the edge of the tile gives a gap that is refused too.
6. **A lake that is only touched:** 1 m of overlap with a lake of radius 40 m gives a bridge of about 24 m (calculated).

These worked: gaps from 0.51 m, gaps in the middle of a bend, 1 to 4 gaps with 1 m between them, roads with 1 to 4 lanes and shoulders on each side, grades up to the limit of 25%, rough ground.

## The prototype

- It was a throwaway branch, which wasn't pushed. 15 files, 371 lines added. The ops have no new inputs; the programs call `fit_corridor` and `place_corridor`.
- **Rivers, random roads and grounds:** 1760 cases, 1098 bodies, 0 invalid, 0 badly drawn. Most refusals came from `ground.follow` on steep ground and from test bends without room for their transition; the next most from ground above the road (claim 5).
- **Gaps anywhere, 1 to 4:** 630 cases, 478 bodies, 0 invalid, 0 badly drawn. Refused: 142 for a gap by the tile's edge, 10 for a grade over 25%.
- **Slant series:** 720 cases, 696 bodies, 0 invalid. 24 were refused because the ground was above the road.
- The sets use the same road shapes on several grounds, so the cases are not all independent.
- **Time:** the one ground face costs little. For one road, the full check took 206 to 212 ms without a gap, 221 to 228 with one and 242 to 258 with two.

## Changes I recommend

1. **Height:** `water.crossings` also gives the highest ground across the road at both ends of each stretch, and the graph raises the road to the larger of the two heights. The check in `corridor.fit` has to look along the whole wall, slopes included, not only at its corners.
2. **Width:** `water.crossings` looks across the slopes too. Say in the guide that `width` is the lanes plus 2 x (fill x height of the dam + verge), or give the op `fill` and `verge`.
3. **Rows of `water.crossings`:** unique keys (river, then a number), rows merged when less than 1 m would be left, and a clear message at the tile's edge.
4. **Claim 2:** "one ground face, with a hole for each part of the road between two gaps". Say which `key` it has in the table of faces, which had `left` and `right`.
5. **Saved form:** write gaps and `wall_material` only if there are gaps.
6. **Folding:** skip that test inside a gap.
7. **Deck:** cross sections every 0.5 m in bends under 40 m radius, 1 m elsewhere.
8. **Mouth in a gap:** put the refusal in `corridor.apron`.
9. **Example and guide:** follow the ground from before the river, or keep `spacing` at 80 m or more.
10. **Shortest gap:** the plan names none. I used 0.5 m.

**Simpler or missing (read)**

- `curve.raise` is worth its place: with `curve.profile` and column ops, several overlapping ramps have no simple form.
- The railing from `curve.chords` and `sweep` has a constant distance from the line, so it leaves the deck's edge where a lane changes its width. `corridor.deck` could give its edges as curves.

## Not checked

- The ops `corridor.deck`, `corridor.supports`, `corridor.crossings`, `water.crossings` and `curve.raise` as ops. The programs had their own search for water and their own raise.
- Whether a deck passes the full check, and how the joint at the abutment looks.
- Culverts (claim 12), and piers in the water.
- Lakes, and a river that is really crossed twice (only gaps given by hand).
- The saved form with gaps was written but never read back.
- `corridor.clearance`, `keep_clear` and `apron` on a corridor with gaps were not run.
- None of the repository's tests were run.
