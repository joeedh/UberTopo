# Water, stage 4b: a river bed with smooth banks

- **Status:** built on the branch `procedural/water`. The permanent tests are compiled, but **not run yet**, as the owner asked. The numbers here come from throwaway programs.
- **Plan:** [2026-12-30-water.md](../2026-12-30-water.md). It had no op for this. The owner approved it on 2026-12-31 ([PD-057](../../procedural-decisions/from-pd-050.md#pd-057-an-op-for-river-beds-2026-12-31)).

## Why

The first pictures of the example showed banks with steps of 2 m, the distance between two samples.

- **The cause:** `terrain.level_along` gives whole samples the height of the bed. So the edge of the bed follows the grid. This is right below a house or a road, which needs level ground.
- **It also made rivers too wide.** A bed of 4 m gave water 18 m wide.
- **And a ridge in the lake,** because it raises ground that is lower than the bed.

## The op

```text
op terrain.channel 1 in terrain:terrain in curve:curve in width:float=8 in depth:float=1 in slope:float=0.5 out terrain:terrain out deepest_cut:float
```

- **`curve`** is the middle of the water's surface, with its heights, from `ground.descend`. `water.river` gets the same one.
- **For each sample** it takes the distance to the nearest place of the line, in the way that `water.river` does.
- **Under water** the bed is a parabola: `depth` in the middle, and 0 at half of `width`.
- **Above water** the rise changes evenly from that of the parabola at the shore, 4 x depth / width, to `slope`. It takes a quarter of the width for that. So nothing has a bend at the shore, where the smooth surface through the samples would turn it into waves.
- **The new height** is the lower one of this and the old ground. So the op never raises ground.
- **Errors:** a width, depth or slope of 0 or less, a width of less than the distance between two samples, and a line that isn't near the samples.

## What was measured

**How far the shore is from its place,** half of the width from the line: 12 winding rivers on gentle ground for each row, about 7,700 places. The unit is the distance between two samples.

| Width | Samples 1 m apart: standard deviation, worst | 2 m | 5 m |
|---|---|---|---|
| 1 | not tried | 0.17, 0.30 | 0.18, 0.32 |
| 1.5 | not tried | 0.08, 0.18 | 0.12, 0.22 |
| 2 | 0.05, 0.11 | 0.06, 0.11 | 0.09, 0.20 |
| 3 | 0.03, 0.05 | 0.03, 0.08 | 0.08, 0.18 |
| 6 | 0.01, 0.02 | 0.03, 0.07 | 0.07, 0.16 |

**Rivers into lakes:** the sensibly drawn rivers of [stage 4](stage-4-example.md#how-many-rivers-get-into-a-lake-now), 6 m wide, or 10 m with samples 5 m apart.

| Slope of the lake's bank | Without `lowest` | With it |
|---|---|---|
| 0.2 | 193 of 288 (198 before) | 192 (197) |
| 0.3 | 217 (212) | 217 (213) |

- **All bodies** of these 819 rivers passed the full check.
- **The river is 6.0 to 6.2 m wide** without `lowest` and with samples 1 or 2 m apart. With `lowest` the widest place is at the mouth.
- **Time:** 25 ms on 401 x 401 samples for a river across the tile, and 1.5 s with a slope of 0.01, whose banks reach across the whole tile.

## The example

`lake_and_river` and its smaller copy `kept/lake-and-river-1` now use the op. Neither had been merged, so the kept text could still change.

- **The river** is 10 m wide and 1.2 m deep.
- **The lake** has 6,575 m² and 11,249 m³, and is 2.82 m deep. There are 294 trees.
- **The road** is at least 0.89 m above the water.
- **Changed inputs:** 29 runs beside the unchanged one. All bodies that came out passed the full check.

  | Input | Works | Refused |
  |---|---|---|
  | Level of the lake | 38 to 42 m | 36 m, as the lake's place is then on dry ground; 43 m, which runs out |
  | Width | 2 to 30 m | Less than 2 m |
  | Slope of the banks | 0.05 to 3 | 0 |
  | Depth | 0.1 to 2 m | 0. With 4 m the bed is lower than the lake as far as the edge of the tile, so the lake runs out |
  | Another river, a tight bend, another road | All three | A river that ends on land |

[Stage 4](stage-4-example.md) describes the example as it was before this.

## Tests

- **`test_river_ground.cc`:** the shape across the line, the shore of a line at an angle to the samples, ground that is already lower, and the errors.
- **`test_proc_lake_and_river.cc`, the kept text and `all_ops.txt`** have the new numbers.
