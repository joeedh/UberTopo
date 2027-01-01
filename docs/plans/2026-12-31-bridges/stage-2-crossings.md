# Bridges, stage 2: finding the gaps and raising the road

- **Status:** built on the branch `procedural/bridges-crossings` on 2026-12-31. The permanent tests are compiled, but **not run yet**, as the owner asked. The numbers here come from throwaway programs that run graphs with the real ops.
- **Plan:** [2026-12-31-bridges.md](../2026-12-31-bridges.md), "Where the gaps are" and "The height of the road". **Guide:** [Gaps at rivers](../../design/procedural-road-gaps.md#gaps-at-rivers).

## What was built

- **`water.crossings`** gives a table with `key`, `from`, `to`, `level`, `height` and `frame`, which goes to `gaps` of `corridor.fit`.
- **`curve.raise`** lifts a line with heights to at least the height of each row, with ramps on both sides.
- **Together** with `ground.follow`, `corridor.fit` and `corridor.place` they make a road that stops before each river and goes on behind it. Nothing is set by hand.

| Files in `source/ubertopo/` | What |
|---|---|
| `shape/path/raise.*`, `raise_op.cc` | `curve.raise` |
| `gen/water/crossings/near_water.*` | Which water is on a line across the road |
| `gen/water/crossings/road_over_water.*` | The stretches and their heights |
| `gen/water/crossings/crossing_keys.*`, `crossings_op.cc` | Keys, and the op |
| `gen/road/fit/road_samples.*`, `abutments.*` | Parts of `corridor.fit` that `water.crossings` also calls. They were taken out of `fit_corridor.cc` without a change of results |

## How `water.crossings` works

- **The problem:** a higher road has wider slopes, wider slopes reach more water, and a longer gap needs other heights. So it works in rounds.
- **Each round:**
  1. It lifts the line with the function of `curve.raise`, and finds the slopes with that of `corridor.fit`.
  2. It looks for water from foot to foot, every 25 cm along the road and at both ends of each stretch. Water makes a stretch longer.
  3. If there is no more water, it looks at the ground. Each abutment has to be 30 cm high, and so does the space under the lanes between them. If they aren't, the height grows.
  4. If the ground is right too, it looks for higher water inside the stretches, from foot to foot with the last slopes. If there is some, `level` and `height` grow ([why](#the-level-was-too-low)).
- **It ends** when a round changes nothing. Stretches only get longer, and levels and heights only grow.
- **At the edge of the tile** a stretch ends 1.25 m before the place where the edge cuts the road or its slopes. If there is water closer than that, the op refuses and names the water and the place.

## What differs from the plan

- **`lanes` in place of `width`.** The real widths and the crossfall count, also where a lane changes its width. So `height` is right for wide roads, which [stage 1](stage-1-gaps.md#what-later-stages-can-use) had asked for.
- **New inputs `ramp`, `cut` and `limit`.** Without them the op can't know how wide the slopes get. They have to be the numbers of `curve.raise` and `corridor.fit`, and their defaults are the same.
- **The margin is shorter beside the edge of the tile** if there isn't room for all of it.
- **Heights count between the abutments too,** and not only at them. No ground stands higher than the lanes in a gap.
- **Rivers have no key,** so they are called `river`, `river B` and so on.
- **`curve.raise` makes the grade steeper** by up to 1.8 times the missing height divided by `ramp`, because the ramps begin and end smoothly.

## What was measured

**Random roads,** 150 of each kind. Every body had the full check. A search of its own looked for water from foot to foot outside of the gaps, and at their ends. It also checked that the lanes have their room above the water, and that the road isn't higher than needed.

| Kind | Made | Gaps | Refused | Longest gap |
|---|---|---|---|---|
| Slanted river | 149 | 149 | 0 | 37 m |
| Winding river | 150 | 150 | 0 | 49 m |
| River crossed twice | 150 | 293 | 0 | 117 m |
| Two rivers close together | 150 | 300 | 0 | 29 m |
| Two rivers far apart | 149 | 298 | 0 | 26 m |
| Lake | 149 | 135 | 0 | 77 m |
| Lake that is only touched, or missed | 150 | 80 | 0 | 59 m |
| Wide road | 150 | 150 | 0 | 60 m |
| Hilly ground | 150 | 150 | 0 | 50 m |
| Rough ground | 150 | 150 | 0 | 44 m |
| River near the edge of the tile | 134 | 134 | 16 | 33 m |
| Very hilly ground | 128 | 128 | 20 | 71 m |
| Other numbers for slopes, room, margin and ramp | 147 | 147 | 0 | 59 m |
| **All 1,950** | **1,906** | **2,264** | **36** | |

- **Wrong: 0.** The road is at most 10 cm higher than ground and water need.
- **8 more** weren't made because the river itself was refused, before the new ops.
- **The refusals:**
  - 16 by `water.crossings`: the river is too close to the edge of the tile under the road.
  - 16 by `ground.follow`: the ground is steeper than 25%.
  - 4 by `corridor.fit`: a slope doesn't meet the ground within 40 m.
- **Without a margin:** 540 roads of nine kinds, 535 made, 5 refused at the edge, 0 wrong.
- **With a margin of 10 m:** 60 roads over two close rivers or one crossed twice, all made. 8 of them got one gap for both places.
- **`ground.follow` on the dug ground or on `water.cover`:** 30 slanted rivers and 30 lakes each, all made. The ground there was gentle.

**Keys:** the road or the water was moved by up to 30 cm in 401 cases. 396 had the same rows and keys, and 5 were refused at the edge. An end moved by up to 3.5 m, and a height by up to 1.5 m.

**`curve.raise`** on 3,000 random lines with up to five stretches, many of them overlapping:

- 2,849 were made, and 151 refused as steeper than 25%.
- No line was too low by more than 0.01 mm. None changed farther than `ramp` from a stretch that needed it, but for 0.0003 mm.
- 1,206 were high enough and stayed the same, with the same hash.

**`corridor.fit` after the move of its functions:** 600 random roads gave the same bytes and messages as before.

**Time:** 13 to 42 ms for `water.crossings` on roads of 240 m to 300 m, and 0.3 ms for `curve.raise`.

## Faults that the random roads found

Both were in `water.crossings`, and are repaired.

- **Heights ran away,** by up to 20 m. The op asked a slope to be above the ground right beside its foot, where it lies on the ground. About 10% of the roads got too steep.
- **A slope stood in the water at the end of a gap.** The op only looked at its samples, and an end is between two of them. It happened once in the first 1,050 roads, with a margin of 0.5 m. All numbers above are from after the repair, but for those of `corridor.fit`.

## The level was too low

The pressure test of the culvert (`pressure-test-culvert.md`, on the branch `procedural/bridges-culvert`) found this fault after stage 2 was done. It is repaired on the branch of stage 2.

- **The fault:** a place inside a stretch that was already found wasn't looked at again. When the road went up, its slopes got wider and reached water farther up the river, which is higher. `level` stayed that of the narrow slopes.
- **The repair:** when nothing else changes any more, the op looks at all places inside the stretches again, with the last slopes. If the water there is more than 1 mm higher, `level` and `height` grow, and the rounds go on.
- **The case that showed it:** a river with a bed 4 m wide, square under a road 8 m above the ground. The ground falls along the river. `level` was too low by:

  | The ground falls by | 1% | 2% | 4% | After the repair |
  |---|---|---|---|---|
  | Margin 0.5 m | 0.16 m | 0.31 m | 0.59 m | Not too low |
  | Margin 3 m | 0.14 m | 0.28 m | 0.52 m | Not too low |

**1,400 random roads,** 100 each of the 13 kinds above and of one on ground that falls by 1 to 6% along the river. A quarter had a margin of 0.5 m, a quarter that margin and a road up to 9 m higher, a quarter no margin, and the rest were as above. Every body had the full check. The changes below are from two runs of the same roads.

| | Before | After |
|---|---|---|
| Roads made | 1,358 | 1,357 |
| Gaps with a `level` more than 1 mm too low | 430 of 1,600 | 0 of 1,599 |
| Most that `level` was too low | 0.42 m | 0.9 mm |
| Time of the op, 60 roads: mean | 32 ms | 38 ms |
| Time of the op, 60 roads: longest | 42 ms | 54 ms |

- **The other properties hold:** no dam in the water, the room above the water is kept, every body that was made is valid, and the road is at most 7 cm higher than ground and water need.
- **381 roads changed.** `level` rose in 446 gaps: half of them by less than 5 mm, 166 by more than 1 cm, 21 by more than 10 cm, and at most by 0.43 m. `height` rose with it, but for 7 gaps where the ground asks for more.
- **Three gaps got longer,** by 0.75 m at most. None got shorter, and no key or number of rows changed.
- **One road isn't made any more.** Its ramp was just below the limit of 25%, and is now at 25.1%. `curve.raise` refuses it and suggests a longer ramp.
- **Not made, 43:** 8 because the road or the river itself was refused before the new ops, 16 because the water is too close to the edge of the tile, 13 because the ground is too steep to follow, 3 because a slope doesn't meet the ground, 2 because of the ramp, and 1 by `corridor.place`, as a slope overlaps itself. That last one was refused before the repair too.
- **Not run:** the permanent tests. The expected level of the river in `test_crossings()` was worked out again: 7.998 m in place of 7.994 m. The others are over lakes, which have one level everywhere, so they stay.

## Tests

They are in programs that existed. Their roads over water are in `tests/support/roads_over_water.h`.

| Program | What it has |
|---|---|
| `test_shape_lines` | `curve.raise`: heights, ramps, overlaps, lines that stay, refusals |
| `test_road_place` | The whole chain with `water.crossings`: heights, keys, two waters, slopes, a river that falls, no margin, no water, the edge of the tile, refusals |
| `test_dcc_proc_shapes` | The number of inputs of `curve.raise` |

The lines in `all_ops.txt` were written by hand. A throwaway program compared them with the table of ops.

## What was not checked

- The permanent tests, with their new cases.
- Anything drawn by forgedcc, and the script in the guide.
- Tiles of 2 km, and roads much longer than 300 m.
- Compilers other than clang-cl on Windows.
- Whether results stay the same between machines. No hashes of the new ops are kept.

## Limits

- **Nothing checks that the slope numbers of `water.crossings` and `corridor.fit` are the same.** If they differ, a slope can stand in the water.
- **Rivers are named in the order in which they were added.** Another river that is added before the others and crossed by the road changes the names of the later ones.
- **Water can be closer to the end of a gap than `margin`.** When slopes get wider, they can reach water in the dry part of a stretch, and the stretch doesn't get longer for that. The end itself stays dry. This was so before the repair of `level` too. In the 1,400 roads it was so by more than 30 cm in 187 of 1,590 gaps, and at most by 6.5 m. Gaps beside the edge of the tile aren't counted.

## What later stages can use

- **Deck:** `height` is that of the road's line, so `room` has to be the thickness of the deck plus the free space below it. The lowest lane has at least `room` above the water.
- **Piers:** `level` is the highest water in the gap.
- **Culverts:** `water.crossings` with a margin of 0.5 m gives the right gap. It is the narrowest one that keeps the dam dry. Only the default margin of 3 m is too long. An earlier version of this page said that the gap is too long for a culvert, which was wrong. The middle is in `frame`.
