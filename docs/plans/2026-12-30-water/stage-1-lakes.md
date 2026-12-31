# Water, stage 1: lakes, and questions about water

- **Status:** built on the branch `procedural/water`. The permanent tests are written and compiled, but **not run yet**, as the owner asked. Everything called "measured" below comes from throwaway programs.
- **Plan:** [2026-12-30-water.md](../2026-12-30-water.md)

## What was built

```text
type water
op water.lake 1 in terrain:terrain optional before:water in places:coll in levels:column in closed:bool=true out water:water out areas:column out volumes:column out deepest:column
op water.at 1 in water:water in terrain:terrain in at:coll in farthest:float=50 out depth:column out distance:column out surface:column
```

The names and inputs are those of the plan. The code is in `source/ubertopo/gen/water/`:

| File | What it has |
|---|---|
| `water.h` | The value: the water's heights, the lakes, and a mark for each node of the fine grid |
| `fine_grid.h` | The ground's heights at the fine grid, and inside single cells |
| `fill.h` | Filling a lake, the highest level at which it stays inside the tile, lakes that are too close, and the heights of dry samples |
| `shore.h` | The real shore: lines, sizes, and what is at a place |
| `water_ops.h`, `lake_op.cc`, `at_op.cc` | The two ops and their messages |

## How it works

- **The ground** is the smooth surface through the samples, everywhere. The samples alone decide nothing.
- **Filling:** the nodes of a grid 4 times as fine as the samples are wet if the ground there is below the level, and if a chain of such neighbours along rows and columns leads to the lake's place.
- **The shore** is looked for in the cells at the edge of the lake. Each is divided into 8 x 8 parts, and the shore is a straight piece in each part. Its ends come from the ground's heights at the corners of the part.
- **Dry samples** have the level of the nearest wet node. Without any water, all heights are 0.
- **The order of the rows** changes nothing in the water, as lakes are filled in the order of their ids.

## How exact it is

Distances to the shore don't depend on the fine grid, but on its parts, which are 1/32 of the distance between two samples.

| What | Measured |
|---|---|
| Distance to the shore, 2,003 places on random grounds | Half of them within 0.00013 of the distance between two samples, 99% within 0.0008, the worst 0.0025. With samples 5 m apart that is 0.7 mm, 4 mm and 13 mm |
| Distance beside round lakes with known shores | Within 0.53 mm |
| Depth at a place | Within 0.00000002 m |
| Areas, all random lakes together | Within 0.01% |
| Greatest depth | Usually better than 1 mm. In one lake with two deep places inside one fine cell, 0.2 mm was missing |

**The exception is water that meets in a narrow channel.** Where two hollows below the level are joined only by a channel narrower than a fine cell, the lake doesn't get through. The border between the two is then drawn in the channel. A small lake can look quite different then: in one case it had 0.71 m² instead of 0.94 m².

## What differs from the plan

- **Marks are at the corners of the fine cells,** not in the cells. A cell is wet if one of its corners is, and `Water::cell()` says so. The ground's height is known at a corner, but a cell has no single height.
- **The water knows its ground.** It keeps a hash of the terrain, and both ops refuse another terrain. Otherwise the shore would be wrong without a message.
- **A lake that is smaller than a fine cell is an error,** because no corner would be wet.
- **Lakes with different levels need 5 fine cells of land between them,** which is 1.25 times the distance between two samples. That is the ring of one cell around each, one more on each side for its corners, and one that stays free. Lakes with the same level may be as close as they like.
- **Areas, volumes and greatest depths** count only the tile, without its margin.
- **Limits:** 2,097,152 samples, 65,000 lakes, levels from -8192 to 8192 m, and 1,048,576 fine cells at the shore. The last one is reached only by ground that is about as high as the water over a large area.
- **Water that ends at the edge of the samples has no shore there,** so `water.at` gives no distance to that edge.
- **Only x and y** of the places count. The heights of their frames are ignored.

## What was measured

- **Times,** on 401 x 401 samples 5 m apart, for the whole graph with `terrain.grid`, `water.lake` and `water.at`:

  | Ground | Time |
  |---|---|
  | One lake of 1.26 km² with 16.7 km of shore, 20,000 places | 0.4 s |
  | 684 small lakes | 0.4 to 0.5 s |
  | One large lake that runs out, with the error that names the highest level | 0.3 to 0.4 s |
  | Noise as high as the water, the worst case found | 5 s, then an error |

  A lake on 1448 x 1448 samples, about the largest terrain allowed, took 1.9 s. The plan's limit of 2 s for the large lake holds.
- **Against a slow way:** 1,000 random grounds with 1 to 3 lakes. The slow way has its own formula for the ground and fills by looking at all nodes again until nothing changes. Every result and every kind of error was the same, and so were all marks and the heights of all dry samples.
- **Highest levels in messages:** 50 were checked. The lake stays inside at that level and runs out 1 cm higher.
- **Threads:** the same result with 1, 2, 3, 8 and 24. The code of this stage doesn't start any itself.
- **Saving:** a saved water reads back equal. Of 6,000 damaged ones, 2,932 were refused, and the others were read as another valid water.
- **Every error** was seen in a throwaway program, except those for too many samples, too many lakes, and a `farthest` out of range, whose check is an older one that is shared with other ops.

## What was not checked

- The permanent tests: `test_water.cc` in the group `road`, and the table of all ops in `all_ops.txt`, which was changed by hand. A throwaway program compared the two new lines and the order of the ops with the real table.
- Other compilers and other processors. The code uses only `+ - * /` and `sqrt`.
- Graphs in a coredcc document.

## What stage 2 has to call

- **`Water::cell(row, column)`** for the wet fine cells, and **`Water::node(row, column)`** for the corners. Both give 0, or the number of the lake in `sources()`, counted from 1.
- **`WaterSource::level`** for the height of a lake. `Water::surface()` bends near a lake with another level, by up to 7.4% of the step, so a lake shouldn't be drawn with it. Rivers in stage 3 need it.
- **`FineGround::heights()`** for the ground below the water.
- **`check_ground()`** first, so that water and ground belong together.
- **`kLeastGap`** keeps the rings of two lakes apart. The prototype filled holes between cells that touch only at a corner, and that can reach one node farther. If stage 2 does the same, it has to check whether 5 is enough or 7 is needed.
- **Rivers:** `WaterKind` has only `Lake` now. The saved form writes the kind, so a second one can be added.
