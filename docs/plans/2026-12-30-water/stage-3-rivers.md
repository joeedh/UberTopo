# Water, stage 3: rivers

- **Status:** built on the branch `procedural/water`. The permanent tests are written and compiled, but **not run yet**, as the owner asked. Everything called "measured" below comes from throwaway programs.
- **Plan:** [2026-12-30-water.md](../2026-12-30-water.md). Before this: [stage-1-lakes.md](stage-1-lakes.md), [stage-2-body.md](stage-2-body.md)

## What was built

```text
op ground.descend 1 in terrain:terrain in curve:curve in width:float=10 in spacing:float=50 in below:float=0.5 in least_fall:float=0.0005 in lowest:float=-8192 out curve:curve
op terrain.basin 1 in terrain:terrain in area:profile in frame:frame in depth:float=2 in slope:float=0.3 out terrain:terrain
op water.river 1 in terrain:terrain optional before:water in curve:curve in reach:float=30 out water:water out widest:float
op water.cover 1 in terrain:terrain in water:water out terrain:terrain
```

- The names, inputs and defaults are those of the plan. `water.body` and `water.at` take rivers without a change of their inputs.
- **Files in `source/ubertopo/gen/terrain/`:** `descend.cc` and `basin.cc`.
- **Files in `source/ubertopo/gen/water/`:**

| File | What it has |
|---|---|
| `river_line.h` | The nearest place on the line, for any place on the ground |
| `river_fill.h` | Which nodes a river fills, how high it is, and what can be wrong |
| `river_gaps.h` | Waters that are too close to a river |
| `river_op.cc` | `water.river` and its messages |
| `joined.h` | Which waters are one, because a river flows into a lake |
| `cover_op.cc` | `water.cover` |

## How it works

- **`ground.descend`** reads the ground up to half of `width` to each side of the line. The line stays `below` the lowest ground there. It has a height every `spacing` metres, and where the curve between them is too high, they are lowered.
  - Stage 4 added `lowest`, and lowers the line before a steep place instead of refusing it: [stage-4-example.md](stage-4-example.md).
- **`terrain.basin`** lowers the samples inside the outline. The floor is `depth` below the ground at `frame`, and `area` lies in the frame's x and y. The frame has to be upright. Samples outside don't change.
- **`water.river`** gives each place the height of the nearest place on the line. A node of the fine grid is wet if the ground is lower than that and the water can get there from the line.
- **Heights of the water:** `Water::surface()` has them for rivers. All samples up to four spacings from a river have its height.
- **A river and its lake** have one surface, `Water::surface()`, without a step. A lake without a river keeps its exact level. The river has its own height, but at least that of the lake, until its line gets down to the lake's level. From there on the water is the lake's.
- **The body:** the top of such water is a smooth surface through its heights at the nodes of the body's grid. The bed goes through the same nodes, so the proof of stage 2 works for the difference of the two. The comment in `body_cells.cc` has it.
- **`water.cover`** gives wet samples the height of the water. Beside a steep bank a smooth surface through these samples would dip below the water. There the four samples around the place go up until nothing is missing.

## What differs from the plan

- **A step into a lake** is up to 0.5 m, and becomes a slope over the last samples. The plan doesn't say what happens to it.
- **More land beside a river:** another river, or a lake that has a river, needs 6 spacings of land between the shores. A lake without a river needs 7 quarters of a spacing, as between two lakes. The surfaces of both waters are in one grid of samples, and each needs its own samples around it.
- **Two rivers can't meet.** That is an error. Both can flow into one lake.
- **A river can't flow out of a lake.** The lake would run out through the bed. That is an error too.
- **`water.lake` refuses a `before` with a river.** Lakes come first.
- **`water.cover` is a little higher than the water** beside steep banks, see below.
- **Sides of the body:** the classes, ids and the ring in the bank are those of stage 2.

## What was measured

The numbers for whole rivers are from before stage 4, which changed `ground.descend`. [stage-4-example.md](stage-4-example.md) has the new ones.

All through the real ops, on tiles of 61 to 111 samples in each direction, some with a margin. The kinds of ground were flat, gentle, hilly and rough, with cross slopes of up to 0.5%, 3%, 10% and 20%, and hills on top of that. Three of ten rivers began at a spring.

- **Lakes are as before:** 363 bodies of lakes have the same hashes as before this stage, and so do their waters.
- **The whole chain** (`ground.descend`, `terrain.level_along`, `water.river`, `water.body`) for 864 random winding rivers, with `width` = 5 m + 5 spacings. 479 came to the end. All their 958 bodies, with `steps` 4 and 2, passed the full check, and their drawn meshes are closed and face outwards. `water.body` itself refused none.
- **How many of 36 came to the end:**

  | Ground | 1 m, no lake | 2 m | 5 m | 1 m, into a lake | 2 m | 5 m |
  |---|---|---|---|---|---|---|
  | Flat | 36 | 36 | 36 | 24 | 19 | 17 |
  | Gentle | 36 | 36 | 36 | 20 | 11 | 6 |
  | Hilly | 36 | 33 | 27 | 16 | 9 | 2 |
  | Rough | 17 | 12 | 6 | 5 | 2 | 1 |

- **Where the other 385 ended:**

  | Error | Count |
  |---|---|
  | `ground.descend`: falls too steeply (more than 25%) | 206 |
  | `water.river`: a bend is too tight | 97 |
  | `water.river`: leaves its bed | 39 |
  | `water.lake`: begins on dry ground, or runs out. The scenes chose these levels blindly | 32 |
  | `water.river`: begins too low, or comes too high to the lake | 6 |
  | `terrain.level_along` and `curve.alignment` | 5 |

  - "Falls too steeply" is mostly the way down into a hollow that `terrain.basin` dug with a slope of 0.3.
  - Bends are too tight mostly with samples 5 m apart, where the water is 25 to 32 m wide.
- **The defaults** work for an ordinary river in a gentle valley: 40 of 40 on flat ground with each spacing, and on gentle ground 40, 40 and 30 of 40 with 1, 2 and 5 m. With 5 m, `width` = 30 made it 39. On hills `width` matters more: with 2 m 26 became 35, and with 5 m 3 became 23.
- **A second look at the water:** 2.9 million wet nodes of 199 rivers all lie below the surface, no water could go on at a shore, and none is farther from the line than `reach`. The surface was at most 0.17 m away from the height of the line there. That was in bends. 79,600 answers of `water.at` agree with the ground.
- **The heights of `ground.descend`:** 284 lines on random ground never rise. Between the places that the op checks, a line was up to 0.2 m above its limit, and in all but two cases less than 0.1 m.
- **`terrain.basin`:** 200 of 200 hollows. Two samples in it are up to 0.07 steeper than `slope`.
- **Gaps:** where the drawn ground is lower than the water at a side, one sees that side. The table has the worst of the groups above.

  | Ground | `steps` = 4 | `steps` = 2 |
  |---|---|---|
  | Flat, gentle | up to 0.03 m on 0.004% of the sides | none |
  | Hilly | up to 0.34 m on 0.09% | up to 0.59 m on 0.25% |
  | Rough | up to 0.24 m on 0.45% | up to 0.47 m on 0.58% |

- **The drawn water** is at most 0.1 mm away from the heights in the value with `steps` = 4, and 19 mm with 2, for 100 rivers on flat, gentle and hilly ground.
- **Thickness of the body:** at least 0.105 m, in places picked at random. The drawn bed was up to 0.38 m above the drawn ground, with samples 5 m apart.
- **Exactness of `water.cover`:** in all cells with water, the smooth surface is at most 1 mm below the water at the nodes of the fine grid. Between them it was at most 5 mm with banks of up to 1 m for each metre, and 15 mm with 3 m. It was up to 0.13 m above water and ground with samples 1 m apart, 0.32 m with 2 m and 0.78 m with 5 m, beside dug beds with banks of 0.5. That is about a third of what a bank rises from one sample to the next.
- **A road across a river:** in valleys with samples 1, 2 and 5 m apart, straight and winding. The road's line stayed at least 0.91 m above the water, with `above` = 1 and `spacing` = 5 in `ground.follow`. The bodies of the water and of the ground with the dam both passed the full check.
- **Ids:** with another level in a lake 55 m away, all 64 faces of the river had the same ids.
- **Threads:** the same water, body and cover with 1, 2, 3, 5, 8, 16 and 32.
- **Saving:** 199 waters gave the same bytes again. In one of them each byte was changed in four ways: it was refused, or gave another value.
- **Times** for a winding river across 401 x 401 samples, the best of three runs. The times are those of each step alone:

  | Samples | `water.river` | `water.body`, 4 | `water.body`, 2 | `water.cover` |
  |---|---|---|---|---|
  | 1 m apart | 0.13 s | 0.24 s | 0.07 s | 0.05 s |
  | 2 m | 0.12 s | 0.18 s | 0.07 s | 0.05 s |
  | 5 m | 0.12 s | 0.15 s | 0.06 s | 0.07 s |

  The full check took 0.07 to 1.1 s on average for a river of the groups above, with three of these runs at the same time.

## What was not checked

- **The permanent tests:** `test_water_rivers.cc` and `test_river_ground.cc` in the group `road`. The list `all_ops.txt` was changed by hand, and a throwaway program found it equal to the real table.
- **Two errors of `water.river` were never seen:** that the river doesn't get to its lake, and that it covers all of it. No case for them was found.
- Other compilers and other processors. The code uses only `+ - * /` and `sqrt`.
- Graphs in a coredcc document, `corridor.fit` on the cover, and pictures.

## Known faults

- **Several rivers into one lake** can be refused as too close, if their lines get down to the lake's level only in its middle. Each line has to be there near its shore.
- **A river's name in messages** is its id, as it has no key.

## What stage 4 has to know

### The order of the steps

1. `terrain.grid`, and `terrain.basin` for a hollow that isn't there yet.
2. `curve.alignment` for the river's line. It begins outside the samples, or at a spring. It ends outside, or in the open water of the lake.
3. `ground.descend` with this line, on the ground of step 1.
4. `terrain.level_along` with the new line, and `above` = 1. It digs the bed.
5. `water.lake` on the ground of step 4. Set `closed` = false only for a lake that should reach the tile's edge.
6. `water.river` on the same ground, with the lakes as `before`.
7. `water.body` and `water.at` with the ground of step 4 and the water of step 6.
8. `water.cover` with the same two, and `ground.follow` on it for a road, with a small `spacing` such as 5 m.
9. `terrain.level_along` with the road's line, on the ground of **step 4** and not on the cover. This is the dam.
10. `terrain.body`, the road, and plants with the ground of step 9.

- **The water never sees the dam.** Its body goes on inside it, and the ground hides it there. An op on the water that gets the ground with the dam is refused, as the water was made for another ground.
- **Water stands on both sides of the dam.** There is no pipe through it.

### Inputs that work well

- **Spacing:** 1 or 2 m. The bed is level up to two samples beyond its `width`, so a bed of 5 m had water about 13 m wide with samples 1 m apart, 17 m with 2 m, and 31 m with 5 m.
- **`width` of `ground.descend`:** the width of the bed and five spacings more. The default of 10 m is enough for 1 and 2 m on gentle ground.
- **`below` = 0.5 and `above` = 1** make a river that is 1 m deep.
- **Bends:** a radius that is clearly larger than half the width of the water. The steeper the river, the wider the bend has to be.
- **A lake backs water up into the river's bed.** Where the river begins, the bed has to be higher than the lake's level. Otherwise `water.river` refuses the lake, or `water.lake` runs out over the edge.
- **The way into a lake:** a gentle bank where the river comes in, as the line may fall by at most 25%. A small `spacing` of `ground.descend` keeps the bed from becoming a deep trench before the hollow.
