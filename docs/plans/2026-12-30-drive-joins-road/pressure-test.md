# Pressure test: the drive joins the road

- **Of draft 1** of the [plan](../2026-12-30-drive-joins-road.md), by a fresh agent on 2026-12-30. [What the plan took from it](../2026-12-30-drive-joins-road.md#what-the-pressure-test-changed).

## Result

- **The idea holds, and the example works.** I wrote both ops as throwaway code and ran them in the whole `small_site` graph: 18 of the 18 plans in `site_plans.h` build, without a circle.
- **The closing piece fails as soon as the road climbs.** Ground comes through it by 7 cm at 5% grade, 16 cm at 10% and 37 cm at 25%. The example's road is nearly level at the mouth (1.6%), so the prototype didn't show this.
- **"Level at the drive's end" is wrong too.** If the drive climbs or falls there, the piece leaves the ground's line.
- **Cure that I ran:** a third step that shapes the ground 0.1 m below the piece, before `corridor.fit`, and heights that start with the drive's own grade. Then at most 4 mm come through on straight roads up to 25%, and at most 13 mm in a 10 m bend on a 10% climb.

## How this was tested

- My versions of the ops follow the plan's text. They are not the code that will be built, so the numbers test the design and not an implementation.
- "Comes through" is the greatest height of the drawn ground above the piece's top, sampled about every 8 cm. Up to about 2 mm at the edge is rounding.
- The small scene: a 200 m tile, samples every 2 m, road bed 8 m, drive 5 m wide, the plan's default sizes. Drive and bed are draped as in the example.
- The built library is from Dec 29 and may be slightly older than the branch.

## Claims

| Claim | Verdict | How known |
|---|---|---|
| `road.lane` widths can make the mouth; no op has to change | holds | run |
| Outer lanes may narrow to 0.1 m | holds | read, run |
| Rounded corners | partly: the edge is an S-curve (3u²-2u³), not an arc. With a small radius it is nearly a square step | read |
| `road.mouth` needs only the plan of the road's line, no circle | holds | run, whole site |
| `corridor.fit`, `corridor.place` and what follows stay as they are | holds | run |
| The bed may end at the widened edge (the prototype's went about 2 m further) | holds: 0 and 3 m further give the same on climbing roads, and nearly the same with drives that rise or fall | run |
| The ground is at most 1 mm above the piece | **broken** for climbing roads, sloping drives, greater depth | run |
| "Level at the drive's end" | **broken** when the drive isn't level there | run |
| The piece follows the lane's edge | holds on straight roads: gap up to 2 mm, step 0. **In bends of 10 to 20 m: slits of 10 to 14 mm outside, 12 mm of overlap inside** | run |
| Points every 0.5 m are enough | holds for the piece. The slits come from the straight pieces that the road is drawn with (inferred) | run, inferred |
| A closing piece with bent faces is a valid body | holds: `body.finish` with the full check took nets of quads, triangles and one large top face, up to 25% grade | run |
| `ground.drape`, `terrain.level_along`, `sweep` take the new lines | holds. `ground.drape` refuses curves with bends, but the plan refuses only a bent *last* piece | run, read |
| Faces keep their ids | holds: no face of the road changes its id | run, 18 plans |
| Plants and masks | hold: no tree or shrub appears, goes or moves | run, 18 plans |
| `corridor.keep_clear` | works with the mouth, and refuses earlier | run |
| Refused below 0.5 m from the edge | **not enough as written**: at a slant one corner passes the edge while the middle is still far away | run |
| 0.1 mm error at a radius of 300 m | holds (c²/8R) | calculated |

## Cases

### A climbing road, straight, 90 degrees

| Grade | Plan: comes through (share of the top) | Ground shaped 0.1 m below |
|---|---|---|
| 0% | 0 | 0 |
| 2% | 17 mm (3%) | not run |
| 3% | 36 mm (6%) | not run |
| 5% | 72 mm (10%) | 0 |
| 10% | 164 mm (23%) | 0 |
| 15% | 236 mm (26%) | 0 |
| 25% | 373 mm (30%) | 4 mm |

- **Cause:** the bed is level across the drive, but the lane's edge falls by grade × width along the mouth. On the lower side a bank rises from the lane to the bed, through the piece. On the upper side the piece stands up to 0.40 m above the ground, which is its whole thickness.
- In the site itself: "the road 36 m further" gives 42 mm (5% of the top). Shaped: 0. The other 17 plans give 0 both ways.
- **What didn't help enough, at 10%:** straight instead of smooth heights 137 mm, drive 0.2 m above the ground 141 mm, `length` 2 m 31 mm (but 26% steep), a level trench under the piece 325 to 392 mm (worse), a wider bed for the road with a shorter one for the drive 175 mm.
- A wider drive is worse. At 5%: 25 mm for 2.5 m, 127 mm for 8 m, 200 mm for 12 m.

### The drive's ground higher or lower

| Case | Plan | Start with the drive's grade | Also shaped |
|---|---|---|---|
| 4 m lower | 84 mm (65%) | 0 | 0 |
| 2 m lower | 12 mm (25%) | 0 | 0 |
| 2 m higher | 0 | 6 mm | 0 |
| 4 m higher | 0 | 15 mm | 0 |
| Hillside, falls 15% across the road | 4 mm | 4 mm | 4 mm |
| Hillside, rises 15% | 144 mm (46%) | 199 mm | 25 mm; 3 mm at 0.15 m below |

- The new start slope alone isn't enough. It needs the shaped ground.
- At 6 m, and at 30% hillsides, `terrain.level_along` refuses the drive's bed. That is not new: the bed's slope of 0.5 is exceeded.

### Slants

- 75, 60 and 46 degrees on flat ground: fine. The wide part is 5.2, 5.8 and 7.0 m long.
- 50 degrees on 10%: 200 mm come through (34%). Shaped: 7 mm.
- `length` 2 at 60 degrees: works, but the piece is 26% steep. At 46 degrees: no edge ahead at one corner. That corner is `width / 2 / tan(angle)` closer than the middle: 2.4 m.

### Tight bends

- Radius 10 to 100 m, inside and outside, flat ground: all build, nothing comes through. `curve.alignment` refuses less than 10 m, so the fold checks weren't reached.
- **The width along the line isn't the drive's width.** For a 5 m drive the wide part has to be 12.6 m long on the inside of a 10 m bend, 7.1 m at 20 m, and 3.2 m on the outside of a 10 m bend. "Over the width of the drive" would be wrong.
- On a 10% climb: 72 to 315 mm come through. Shaped: at most 13 mm (10 m, inside), else about 1 mm.

### Right side and several drives

- Right side: same results as left. Two on opposite sides: fine.
- Two on one side, 14 m or more apart: fine. At 13 m and less: refused, as the plan says. That is `width + 2 radius`.
- Two on a 5% climb: 72 to 75 mm each. Shaped: 0.

### Radius and depth

- `corridor.fit` never refused or folded, from 4 m down to 5 mm. **So `road.mouth` has to refuse a radius that is too small.** `road.lane` wants rows at least 1 cm apart, but my op got past that.
- Beside a 2 m bank, the steepest part of the slopes is 17% at radius 4, 21% at 1, 23% at 0.5, and 94% at 0.05 (`fill` 2 means 50%).
- Depth 6 on flat ground: 25 to 47 mm come through over 35% of the top, because the piece then sinks with the crossfall below the bed. Shaped: 0.

### Ends and stations

- Stations every 5, 10, 20 or 50 m through the mouth: the same result.
- The drive's end from 30 m before the road to 30 m beyond it: the same mouth. In the site also from y -30 to -70.
- **Last straight piece shorter than `length` plus the way to the edge: the plan doesn't say what happens.** I refused it. A bend 9 m from the road's line is enough for that.
- **A road that the line crosses twice:** the plan doesn't say which crossing counts. My version took the first one, which wasn't the one that the drive's end was on.
- A mouth whose radius just reaches the tile's edge works too.
- A lane that widens all the way across the mouth, with its rows outside of it, isn't in the table of refusals. It has no row "inside the mouth".

### The whole site

- **Faces:** all faces of the road and the others keep their ids. 4 grass faces go in most plans (1 or none in the others), because the wider slopes cover them.
- **Keep clear:** moving the road nearer is refused from 22 m on. Without the mouth it is from 24 m on.
- **Overlaps:** `find_part_overlaps` reports one new pair, the drive end with the tile, now also with asphalt, gravel and bank. It doesn't report drive against drive end.
- **The permanent check `overlaps()` in `site_checks.h` will fail** in all 18 plans: "drive and drive end stand in each other". They touch in one plane. The plan has to say how the test changes.
- **Time of a first run:** 172 ms today, 214 ms with the plan, 248 ms with the shaped ground.

## What the plan has to change, by importance

1. **Shape the ground below the closing piece.**
   - A terrain op between the drive's bed and `corridor.fit`: `terrain, road (with heights), lanes, drive (on the ground), width, lane, below = 0.1`, gives `terrain`.
   - No circle: the height of the lane's edge follows from the road's line, the widths and the crossfall. It doesn't need the corridor.
   - Cost: my version has about 25 dense lines and takes about 35 ms in the site.
   - Without it, limit the promise: refuse a road steeper than about 1% at the mouth, which isn't useful.
2. **Start the piece with the drive's grade, not level.** End it with the crossfall of the lane. Only together with 1.
3. **Say how the mouth's length is found:** where both sides of the drive, not its middle, meet the *widened* edge, measured along the road's line. Test it in a bend of 10 m.
4. **Check `length` over the whole width.** Refuse in `road.mouth`, where the author can still change it, and name the least length that works.
5. **Fill the gaps in the refusals:** last piece too short, several crossings (take the one nearest to the drive's end, I suggest), a radius under about 0.5 m, a change of width across the whole mouth, a drive with a bend anywhere (or let `ground.drape` refuse it).
6. **Close the slits in bends.** Let the piece reach 2 cm below or into the lane, or use the corners that the road is drawn with.
7. **Correct the example's text:** `d5` needs two new inputs (road, lanes) and two new outputs (lanes, *and the draped line of the drive's body* for the piece). The plan names only the first output.
8. **Name the changes in the tests:** `overlaps()`, `bad_drive_end` (it measures the old strip of grass) and the overlap groups.
9. **Add steep and slanted cases to stage 2,** and measure the ground against the piece there, not only its edge.

## Inputs that can't be added later

- `road.mouth`: consider two radii (before and after), as slanted mouths need different ones. The rest is enough if the choice of the crossing is a fixed rule.
- `corridor.apron`: `width` has to equal the one in `road.mouth`, the section and the bed. Four places can disagree. Nothing checks it. Link all four to one value in the example.
- `lane` has to be the same in both ops as well. If `road.mouth` gave the key of the lane as an output, it couldn't differ.
- An op with a new version number can still get other inputs. Only kept texts stay with the old one.

## Simpler or better designs

- **One op for the lines, one surface for the rest (recommended).** `road.mouth` stays. The ground op and `corridor.apron` use one function for the piece's surface. This is the plan plus one op.
- **The piece from road and lanes instead of the corridor.** It could then be made in `d5` next to the drive, and the extra output and the nodes in the root would go. Risk: its edge follows the wanted road, not the fitted one, which may differ by up to 16 mm. Not run.
- **Only a deeper mouth, no closing piece.** Doesn't work: the lane's edge follows the road's grade and the drive is level across, so the twist remains.
- **A real junction** (the plan's 1b): it would solve slits and ground, but costs a new way to put roads into the ground. I agree with the plan.

## Not checked

- Roads over 25%, transitions between bends, and crossfall other than -2%.
- Fold refusals of `corridor.fit` with wide slopes in a tight bend: my cases were refused earlier by the drive's bed.
- Whether the piece's own face ids stay when the road moves. By reading: only if they come from row and column numbers whose count doesn't change. The count changes with `width`.
- Picks and warnings in forgedcc itself, and pictures. I drew none.
- Terrain samples other than 2 m apart. The shaped ground depends on them: with 5 m it will probably need more than 0.1 m.
- The ground beside the piece after shaping, other than its height below the piece.
- No permanent test was run.
