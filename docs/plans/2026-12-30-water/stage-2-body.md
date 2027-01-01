# Water, stage 2: the body of the water

- **Status:** built on the branch `procedural/water`. The permanent tests are written and compiled, but **not run yet**, as the owner asked. Everything called "measured" below comes from throwaway programs.
- **Plan:** [2026-12-30-water.md](../2026-12-30-water.md). Stage 1: [stage-1-lakes.md](stage-1-lakes.md)

## What was built

```text
op water.body 1 in terrain:terrain in water:water in steps:int=4 in material:string="water" out body:body
```

The name and the inputs are those of the plan. The code is in `source/ubertopo/gen/water/`:

| File | What it has |
|---|---|
| `body_cells.h` | Which cells the body has, its pieces, their parts in the blocks, and the heights of the bed |
| `water_body.h` | The outline, and the faces, edges and corners with their curves and surfaces |
| `body_op.cc` | The op, its ids and its messages |

## How the body is made

- **Cells:** `steps` cells in each gap between two samples. A cell is wet if a wet node of the fine grid is in it or on its edge. The body has the wet cells and one ring around them.
- **Corners:** where two cells touch only at a corner, the other two cells at that corner go in too, since a body can't pass through one corner twice. This is repeated until no such corner is left.
- **Top:** a level plane at the lake's level.
- **Bed:** a smooth surface through the nodes of these cells, 10 cm below the lower one of ground and water.
- **Sides:** upright, along the lines of the grid. A straight run of cells is one side, up to the edge of a block.
- **Blocks:** 10 x 10 samples, counted from the south-western corner of the tile. That is the default of `terrain.body`.
- **Classes:** `water`, `water_bed` and `water_side`. The sides in the bank have the last one too, not only those at the edge of the tile.
- **Spaces:** each piece of water that hangs together is one solid space.
- **The edge of the tile:** the body ends there, since 2026-12-31 [4 mm inside it](edge-of-the-tile.md). A lake can be cut into several pieces by it. A piece that has only cells of the ring is left out.

### The bed stays below the surface

- The smooth surface through the nodes can rise above them between a deep and a shallow place. With a steep shore, the bed would come through the water's surface.
- So the bed goes down in even steps from the shore: the depth at a node, without the 10 cm, is at least half of that at each of its eight neighbours. A comment in `body_cells.cc` proves that the bed then is at least 10 cm below the surface everywhere.
- Measured on 5.4 million cells of small grids with random heights, with differences from 0.1 m to 1 km: never less than 10 cm.

### Two lakes close together

- **Different levels:** their cells never touch, and there is always one free node of the grid between them, so that one bed serves both. For this, `water.lake` now asks for 7 fine cells of land instead of 5 (`kLeastGap`), 1.75 times the distance between two samples.
  - A wet node reaches 2 nodes far, and 3 at a corner that is filled. Two times 3 and the free node are 7.
  - Measured with 200,000 random arrangements of wet nodes for each distance: with 5, more than half had no free node, with 6 it was 294, and with 7 none.
- **With `steps` = 2** the cells reach twice as far. Lakes that are too close for that are an error of `water.body`, which names both lakes and the place and says that 4 works. A larger gap for everybody would have refused lakes that are fine with 4.
- **Equal levels:** lakes whose cells touch become one piece with one space. It has the name of the lake with the smallest id. This is the simplest correct result, as the water is one level plane there.

## Ids

| What | Made from |
|---|---|
| Surface and bed | The lake's id, the block's row and column, and the number of the lake's part in this block |
| Space | The lake's id, and the number of the lake's piece |
| Sides, edges of the surface, corners | Their place in the fine grid, counted from the corner of the tile |

- An edit at one lake leaves all ids at the others. Measured with three lakes: without the first one, or with a level 0.5 m higher there, every face of the other two had the same id and the same shape.
- The order of the rows changes nothing, and the two bodies are equal.
- A level that changes moves the shore, so sides get other ids there. If a lake falls into several parts in one block, their numbers can change with the level, as the plan says.

## What differs from the plan

- **Ids of sides** come from their places and not from the lake, because two lakes with one level can share a piece of water.
- **Different levels need more land between them,** as described above.
- **The reach into the bank** is sometimes a little more than the plan's 3.5 m, because of the filled corners: at most 3.57 m with samples 5 m apart, and 1.48 m with 2 m. With `steps` = 2 it was 7.55 m and 2.83 m.
- **Water without a lake in the tile** is an error, as a body can't be empty.

## What was measured

All through the real ops, on random tiles of 21 to 47 samples in each direction, a third of them with a margin.

- **Full check:** 317 tiles with 1 to 4 lakes, from nearly flat to mountains, with samples 2 m and 5 m apart, each with `steps` 4 and 2: all 634 bodies passed. So did 4,509 bodies of small random arrangements of wet nodes.
- **Drawn triangles:** all of these meshes are closed, and face outwards.
- **Gaps:** where the drawn ground is lower than the water at a side, one sees that side.

  | Ground | `steps` = 4 | `steps` = 2 |
  |---|---|---|
  | Flat to gentle, 5 m | none | up to 0.01 m on 0.05% of the sides |
  | Hills, 5 m | up to 0.01 m on 0.02% | up to 0.16 m on 0.07% |
  | Mountains, 5 m | none | up to 0.83 m on 0.14% |
  | Very rough, 5 m | up to 0.73 m on 0.19% | up to 1.82 m on 0.81% |
  | All with 2 m | up to 0.01 m on 0.03% | up to 0.03 m on 0.07% |

- **The bed against the ground:** the exact bed lies at least 7 cm below the exact ground on hills of up to 20 m with `steps` = 4, and at least 3 cm with 2. On steep mountains it is up to 2 cm above it with `steps` = 4, and 19 cm with 2. The drawn triangles are coarser: on hills the drawn bed was up to 0.27 m above the drawn ground, and in mountains up to 1.2 m. The plan has 0.2 m and 0.7 m. An opaque surface hides this, and a cut view shows it.
- **Volume:** always more than that of the lakes, in mountains by as little as 0.5%. Shallow water on nearly flat ground had at least 1.5 times the volume of the lakes, because of the 10 cm and the ring.
- **Threads:** the same body with 1, 2, 3, 5, 8, 16 and 32.
- **Messages:** every error was seen but three: a corner beyond 8192 m, too many ids, and a body that can't be built, for which no case is known.
- **Times** on 401 x 401 samples 5 m apart, the best of three runs:

  | Water | `steps` | Ground and lakes | Body | Faces | Triangles | Drawing | Full check |
  |---|---|---|---|---|---|---|---|
  | One lake of 1.36 km² | 4 | 0.15 s | 0.93 to 0.97 s | 5,582 | 1,800,480 | 0.9 s | 15.1 s |
  | | 2 | 0.15 s | 0.19 s | 3,398 | 469,334 | 0.15 s | 2.9 s |
  | 104 lakes, 0.16 km² | 4 | 0.13 s | 0.5 s | 8,625 | 336,432 | 0.13 s | 3.9 s |
  | | 2 | 0.13 s | 0.16 s | 4,643 | 133,312 | 0.05 s | 1.7 s |

  The plan's limit of 2 s for the large lake holds.

## What was not checked

- The permanent tests: `test_water.cc` in the group `road`, and the table in `all_ops.txt`, which was changed by hand. A throwaway program compared it with the real table, and they are equal.
- Other compilers and other processors. The code uses only `+ - * /` and `sqrt`.
- Graphs in a coredcc document, `corridor.place` beside water, and pictures.

## What stage 3 has to know

- **Rivers in the body:** `Maker::top()` in `water_body.cc` is the only place that gives the height of the water. It returns a lake's level. A river needs `Water::surface()` there, and then its top face needs a surface and its edges need curves, like the bed.
- **The bed of a river:** `make_bed()` compares the ground with the level of the lake at each node, and lets the depth grow in even steps from the shore. The proof in `body_cells.cc` is for a level surface. With a surface that falls, it has to be made for the difference of the two heights.
- **Where a river flows into a lake:** `BodyCells::join()` decides which cells may touch, by comparing levels. A river and its lake have to be allowed to touch, and get one space.
- **Conflicts:** `find_close()` and `kLeastGap` also compare levels. For rivers it has to be the height of the surface at the place.
- **Narrow rivers** are at least two cells wider on each side than the water.
- **`terrain.basin`, `ground.descend` and `water.cover`** need nothing from this stage.
- **`test_water.cc`** has 27 of the allowed 35 KB. The tests of rivers need a file of their own.
