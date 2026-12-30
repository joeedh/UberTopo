# Stage 5b: a road that digs into level ground is an error

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28, after the owner's answer [PD-043](../../procedural-decisions.md). How to use it: [the guide](../../design/procedural-level-ground.md#a-road-beside-level-places).

## What was built

```
corridor.keep_clear  corridor, places, widths, depths, distance = 0  ->  corridor
```

- **The op** gives the fitted road back as the same object, or an error. Nothing that follows runs again because of it.
- **In the site** it stands between `corridor.fit` and everything that reads the corridor, for the three buildings' places and the entrance, with a `distance` of 4 m. **No hash of the site's outputs changed,** and no other hash.
- **`ground.height`** names the key of a place outside the terrain: `the place "store" is at x 300 and y 26 m, outside the samples of the terrain`. Rows without a text column `key` are named as before.

An error looks like this (road moved 60 m to the north):

```
corridor.keep_clear: the road with its slopes covers a part of the level place "store", or of the 4 m around it that
have to stay free. At the distance 222.69 m it is up to 0.56 m higher than the place. If its slopes stay as wide as
they are, it has to move 7.31 m to the right there, seen along the road. The same goes for "office"
```

## What counts as a fault, and why

| Case | Decision | Why |
|---|---|---|
| Which road | Its real outline after `corridor.fit`: both feet of the slopes, and the edge of the tile where the road leaves it | This is what `corridor.place` cuts out of the ground |
| The road touches the edge of a place, or covers less than 1 mm | No error | The outline that the op calculates is up to 0.5 mm from the road's |
| The road has the height of the place | An error | A road isn't level, because its lanes slope to the side. A small change of its height would dig into the place at once |
| The place lies outside the tile | No error | There is no ground that could change |
| Which place is the worst | The one from which the road has to move farthest. Places that are equally bad go by their ids | The order of the rows has no effect |
| How far the road has to move | For each time that the road comes by, the shorter way to the left or right | It is correct if the road moves sideways as a whole and its slopes stay as wide as they are. The message says so |

## What differs from the brief

**There is one more input, `distance`.** The brief proposed four inputs, and an error only where the road lies over a place. That isn't enough for "no wall on changed ground without an error":

- Beside a road the ground gets new triangles, because samples close to the road's edge are left out. These flat triangles can reach over the edge of level ground. The calculated ground stays exactly level, and only the drawn one differs.
- So the ground under a wall can change although the road doesn't cover the place:

  | From the road to the place, in spacings of the samples | Samples 5 m apart, 97 roads | Samples 2 m apart, the site with 170 roads |
  |---|---|---|
  | 0 to 0.5 | up to 0.063 m off | up to 0.026 m off |
  | 0.5 to 1 | up to 0.110 m | exact |
  | 1 to 1.5 | up to 0.009 m | exact |
  | above 1.5 | exact | exact |

  "Exact" means less than 0.0001 m, the step of a body's points.
- The op doesn't know the samples, so the user gives the distance. **Two spacings** are enough at every place that was tried.
- With `distance` = 0 the op reports exactly the roads that cover a place.

## How it was proved

The tests cut the drawn triangles of the finished body with each rectangle. They use neither the op's outline nor its lines across the road.

| Test | What it covers |
|---|---|
| `test_road_keep_clear` | Known places with exact numbers; 60 places at any angle, each at 6 distances from the edge of 5 roads, 2 cm to 1 m inside and outside (straight, curved, turned back, through a corner of the tile); 7 random roads on hills, terraces and banks with 42 level places; the distance to move, also calculated in a second way and by moving the place; the order of the rows; refused values |
| `test_small_site_roads` | The site with 36 roads: moved, turned through the entrance, and bent. Each place is compared, and the ground under each building without an error is exact. Also the message of `ground.height`. Since 2026-12-30 `--whole` has 53 roads, with and without the drive's mouth, and every run has 18 of these 106 |
| `test_small_site_checks` | The 18 sites of stage 5 give no error, and all checks pass as before |

| Longer runs by hand | Result |
|---|---|
| 97 random roads, 565 places | 89 covered. The op and the triangles agree at every place |
| The site with 170 roads (moved by 1.3 m each time, turned by 3.6 degrees, bent) | 510 places, no disagreement |
| Nearest cases | With an error the drawn road was at least 2.8 cm too far in, without one at least 0.8 cm outside. Closer ones are in the test of the edge, where a body's triangles in a bend are up to 1.2 cm off |

**The last place where the site allows the road** is 23.20 m to the north. With 23.21 m the error names the entrance and asks for 0.01 m.

## Times

RelWithDebInfo, clang-cl, with other builds on the machine. No limit of the plan is exceeded.

| | Now | Goal | Stop above |
|---|---|---|---|
| The op on the site | 2.4 ms | – | – |
| 400 m, road of 0.5 km, 100 places | 4.5 ms, with an error 6.3 ms | – | – |
| 2 km, road of 1.5 km, 100 places | 17 ms, with an error 23 ms | – | – |
| First run of the site | 178 ms | 300 ms | 600 ms |
| A building moved, graph | 117 ms | 200 ms | 400 ms |
| Gate or mast moved, graph | 2.6 to 2.9 ms | 10 ms | 30 ms |
| First update of the document | 228 to 233 ms | – | – |

- The op runs again if a building gets wider, although the road stays. That costs 2.4 ms.
- To repeat it: `test_road_keep_clear --times`, `test_small_site --times`, `test_dcc_proc_site --times`.

## Faults put in on purpose

Each was taken out again.

| Fault | Found by |
|---|---|
| 10 cm at the edge don't count | Both new tests |
| A place that lies wholly inside the road is missed | `test_road_keep_clear` |
| Left and right exchanged | `test_road_keep_clear` |
| `distance` is ignored | Both new tests |
| Equal places in the order of the rows | `test_road_keep_clear` |
| The least bad place first | `test_road_keep_clear` |
| Steps along the curve instead of metres | `test_road_keep_clear` |
| The outline leaves out the edge of the tile, at the road's beginning or its end | At first nothing. A place in the tile's corner was added for each end, and finds it |
| Two passes of the road at one place taken as one | At first nothing. A place that reaches over a road that turns back was added, and finds it |

## Doubts about the inputs

They go into a kept text in stage 7, and can't change after that.

- **`distance` = 0 as the default** isn't the safe value, but the op can't know a better one. The guide says to take two spacings.
- **The distance to move is only for one place.** If the road goes there, it can meet the next building. An example is the road between the entrance and the store: to the left of the entrance's strip is the strip of the store.
- **I recommend** to keep the names and the order as they are. They are those of `terrain.level`, with `distance` last.

## What wasn't checked

- **Tests that ran,** all with clang-cl in RelWithDebInfo: the three above, `test_small_site`, `test_shape_all_ops`, `test_terrain_ops`, `test_ground_level`, `test_ground_level_along`, `test_ground_level_proof`, `test_road_clearance`, `test_dcc_proc_shapes`, `test_dcc_proc_ground`, `test_dcc_proc_roads` and `test_dcc_proc_site`.
- **Not run here:** all other tests, Debug, the sanitizers and other compilers. CI has them.
- **Other spacings** than 2 and 5 m weren't measured.
- **The drive** (`terrain.level_along`) isn't a road for this op. It has its own input `keep`.

## Picture

`C:/dev/artifacts/plan9-road-last-place_ubertopo_procedural_2026-12-28.png`: the road 23.20 m to the north. Its slopes end 4 m in front of the level ground of the entrance.
