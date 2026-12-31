# Water, stage 4: the example and the guide

- **Status:** built on the branch `procedural/water`. The permanent tests are written and compiled, but **not run yet**, as the owner asked. Everything called "measured" below comes from throwaway programs.
- **Plan:** [2026-12-30-water.md](../2026-12-30-water.md). Before this: [stage-3-rivers.md](stage-3-rivers.md)
- **Changed since:** the river's bed now comes from `terrain.channel`, and not from `terrain.level_along`. So the river is narrower and there is no ridge in the lake. [stage-4b-channel.md](stage-4b-channel.md) has the new numbers of the example.

## Changes of `ground.descend`

```text
op ground.descend 1 in terrain:terrain in curve:curve in width:float=10 in spacing:float=50 in below:float=0.5 in least_fall:float=0.0005 in lowest:float=-8192 out curve:curve
```

In stage 3, only 132 of 432 random rivers got into a lake. Most others ended with "the ground falls too steeply".

- **`lowest`** is a height that the line doesn't go below. With the lake's level there, the line stays level from the shore on, so the water has no step. The default changes nothing.
- **A line may be lower before a steep place.** The bank of a hollow is often steeper than the 25% that a river may have. This was the real cause of the errors, and `lowest` alone didn't help: with it, 118 of the 432 got into the lake.
  - The line now falls by at most 1 m in 6 m from one height to the next. Between two heights it can be half as steep again, which is the limit of 25%.
  - Where the ground falls faster, the line goes down earlier, so the river has cut into the ground before that place.
  - It goes down by at most 5 m for this. A place that needs more is refused with "the ground falls too steeply for a river", and the message says how deep the bed would have to be.
- **The op stays version 1**, as no graph uses it yet.

### How many rivers get into a lake now

Kinds of ground, sizes and hollows are those of stage 3: 36 rivers in each cell, 432 in all, with a bank slope of 0.3.

| Ground | Before: 1 m | 2 m | 5 m | Now: 1 m | 2 m | 5 m |
|---|---|---|---|---|---|---|
| Flat | 24 | 19 | 17 | 36 | 24 | 17 |
| Gentle | 20 | 11 | 6 | 36 | 15 | 7 |
| Hilly | 16 | 9 | 2 | 25 | 12 | 5 |
| Rough | 5 | 2 | 1 | 7 | 3 | 2 |

- **In all: 189 of 432** with the default, and 158 with `lowest` at the lake's level. These lines wind blindly, also inside the lake. With `lowest` the river goes on to the end of its line there, and tight bends are refused.
- **What ended the other 243:** 112 bends too tight, 57 ground too steep, 42 lakes that begin on dry ground, 9 rivers that leave their bed, 8 too high at the lake, 7 lakes that run out, 4 in `terrain.level_along`, 3 that begin too low, and 1 in `curve.alignment`.

A person would draw better lines. So a second set has rivers with two wide bends that go straight to the middle of the hollow, with heights every 20 m, 24 in each cell:

| Slope of the bank | Rivers in the lake, before | Now, without `lowest` | Now, with it |
|---|---|---|---|
| 0.2 | 77 of 288 | 198 | 197 |
| 0.3 | 16 of 288 | 212 | 213 |

- **On flat and gentle ground** 142 or 143 of 144 get there. On hills it is about two thirds to three quarters, and on rough ground about a fifth.
- **What ended the other 75** with a bank slope of 0.3 and `lowest`: 39 ground too steep, all on hills or rough ground, 18 lakes that begin on dry ground, 6 lakes that run out, 6 rivers that leave their bed, 5 too high at the lake, and 1 bend too tight.
- **The end of the line** may be in the middle of the lake or a little inside the shore. The numbers are the same.

### Inside the lake

`terrain.level_along` makes the bed as long as the line, also in the lake:

- **Without `lowest`** the line follows the floor of the hollow, and the bed is a channel in it, 1 m deeper than the floor.
- **With `lowest` at the lake's level** the bed is 1 m below the surface up to the end of the line. In a deeper lake that is a ridge under water, about 2 m high in these scenes.
- **The advice** is therefore to use `lowest` and to end the line a few metres inside the shore. The river ends without a step, and the ridge is short.

### Two small changes

- **`widest` of `water.river`** is now measured to the shores between the nodes. It was 0 for a river one node wide.
- **The name of a river in messages** is still its id. A river has no key, and some messages speak of two rivers.

### Checks of the heights

For 1,338 lines on random ground, each with and without `lowest`: none rises, none goes below `lowest`, and none is steeper than 24.5%. Looked at every 10 cm, a line was at most 0.035 m too high for the ground right below it.

## The example

The graph is `source/ubertopo/tests/data/proc/lake_and_river.graph.txt`, with `.values.txt` and `.expected.txt` (the hashes of its outputs) beside it. The [guide](../../design/procedural-water.md#the-example) explains its nodes and numbers.

- **The tile** is 400 m x 400 m, with samples 2 m apart.
- **The ground** is a valley that falls from the west to a low place, with a few bumps. A formula makes its heights: `lake_heights()` in `tests/support/lake_and_river.h`. The text of the values has only their hash, since a grid of more than 4,096 samples isn't written there.
- **Outputs:**

  | Output | What | At the values of the file |
  |---|---|---|
  | `tile` | One placement: ground with road and dam | 482 faces, 83,684 triangles |
  | `water` | One placement: lake and river as one body | 1,309 faces, 187,408 triangles |
  | `trees` | Placements of two prototypes, oak and pine | 293 trees |
  | `lakes` | A table with `key`, `area`, `volume` and `deepest` | One row |

- **A smaller copy** is in `kept/lake-and-river-1.*`: the same graph on 150 m of the same land, with samples 3 m apart, so that its heights fit into the text. It has 49 trees.

### What it looks like

These are numbers from the run and a map made of letters. No picture was drawn.

- **The lake** is about 110 m long and 95 m wide, with an area of 6,747 m² without its island, and 10,920 m³ of water. It is 2.85 m deep. The banks fall by 1 m in 4 m.
- **The river** falls from 43.1 m at the edge of the tile to 39.5 m, the level of the lake. Its surface is about 0.5 to 0.7 m below the ground beside it, and up to 1.4 m where it gets close to the lake. The bed is cut at most 2.45 m deep, which is where it goes down to the lake. So it is no trench.
- **The river is about 18 m wide,** though the bed is 4 m. The banks add 4 m, and the ground beside the bed is level up to two samples further on each side. At the mouth it is up to 38 m wide.
- **The ridge in the lake:** the bed under the river goes on to the end of the line, 1 m below the surface. That is up to 1.77 m above the floor.
- **The road** crosses the river on a dam that is up to 2.17 m high. The road is at least 0.80 m above the water. Its steepest place has 8.9%.
- **The trees** all stand on grass. None is in the drawn water. One stands 0.16 m below the drawn ground and all others at most 0.03 m off, because the drawn ground has flat triangles. The trunks begin 0.3 m below their places, so none floats.
- **Both bodies** pass the full check, and their drawn meshes are closed.

### Choices that were tried

- **Heights of the road every 10 m,** 1 m above water and ground. With every 5 m and 0.8 m, and a slightly different river, the road was 15% steep at the dam. With every 20 m it was 5.7%.
- **Heights of the river every 20 m,** as advised in stage 3.
- **The river's line ends 25 m from the middle of the basin,** in open water.

### Changed inputs

About 190 runs, nearly all with one changed input.

| Input | Works | Refused |
|---|---|---|
| Level of the lake, 39.5 m | 36 to 42 m. From 42 m on the lake reaches far up the valley, and at 36 m only a pond of 382 m² is left | 43 m and more: `the lake "lake", with a level of 43 m, runs out over the edge of the tile. It stays inside up to a level of 42.12 m` |
| Place of the lake | Anywhere in the water. The result is the same | On dry ground or on the island: `the lake "lake" begins on dry ground` |
| Each point of the river, moved by 15 or 40 m in four directions | 31 of 32 | The last point, 40 m to the west, is on land: `the river ends at x 5 m and y -30 m, inside the tile and not in a lake` |
| Radius of the river's bends, 60 m | 15 to 100 m | Less than 10 m, or a bend that is longer than the line |
| A river that turns back beside itself | – | `the river has a bend that is too tight` |
| Each point of the road, moved in the same way, and its radius | All | – |
| A road straight through the lake or over the mouth | It works, on a dam of up to 3.6 m. Through the lake it is up to 19% steep | – |
| Number of trees, 500 places | 0 to 3,000, which gives 628 trees | – |
| Room, distances and seed of the trees | All. With 60 m from water or road there are no trees, see below | – |
| Width of the bed, 4 m | 1 to 12 m | 0 |
| Slope of the river's banks, 0.5 | 0.25 to 1 | – |
| Depth of the basin, 4 m | 2 to 6 m | 0 |
| Slope of the basin, 0.25 | 0.1 to 0.5 | – |
| The basin, moved by up to 30 m, and each of its corners by 10 m | All. 30 m to the east, the lake's place is in what is left of the lake: 618 m² | – |
| Width of the dam, height of the road above the water (0.3 to 3 m) | All | – |

- **A surprise:** `from_water` or `from_road` of more than 50 m removes all trees. `water.at` and `corridor.clearance` give each place beyond `farthest`, which is 50 m here, the next number above it. The guide says so.
- **With a second lake,** its key needs a level in `d1/105.numbers`. Without one, `column.by_text` says that the text has no number.

### Times

Single runs, on a machine that was also building other programs:

| What | Time |
|---|---|
| First run, with 1 thread | 0.82 s |
| First run, with 16 threads | 0.31 s |
| Another level, or another line of the river | 0.3 s |
| Another line of the road | 0.1 s |
| Another number of trees | 0.03 s |
| Full check of the ground, of the water | 1.4 s, 1.5 s |

The results are the same with 1, 2, 3, 5, 8, 16 and 32 threads.

### Tests

All are compiled, and **none was run**.

- **`test_proc_lake_and_river.cc`,** in the group `proof`: the texts and hashes with 1, 3 and 16 threads, sizes and numbers of faces, the full check of both bodies, trees on dry grass, a dry road, six other sets of values, and two that are refused. The numbers in it come from throwaway programs with the same values. It should take about 7 s, half of that for the full checks.
- **`test_proc_kept_texts.cc`** has a row for `lake-and-river-1`. A throwaway program worked out its hash, with a second version of the test's format. So if only this hash is wrong when the test runs for the first time, that program may be the cause. `test_proc_kept_texts --describe` prints the row.

### The kept document is missing

A document is made by the test program itself, which may not run at present. To add it:

1. Add the row `{"lake-and-river-1", "", "", true}` to `kKept` in `test_dcc_proc_generated_kept.cc`.
2. Build it and run `test_dcc_proc_generated_kept --write FOLDER`, with a folder outside the repository.
3. Copy only `lake-and-river-1.document` and `lake-and-river-1.expected.txt` to `tests/data/proc/kept/documents/`.
4. Run it with `--describe`, and put the two hashes that it prints into the row.

Until then, that test's comment that every pair of kept texts has a document isn't true. No test fails because of it.

## What differs from the plan

- **`ground.descend` lowers the line before steep places,** which the plan doesn't say.
- **No kept document yet,** as described above.

## What was not checked

- **The permanent tests,** as described above.
- **The graph in a saved document.** Since then forgedcc has made it in a document from its text and drawn it.
- **Other compilers and processors.** The code and the formula of the heights use only `+ - * /`, `sqrt` and `floor`.
- **Combinations of changed inputs,** except for a river and a road that were moved together.

## Known faults

- **A river has only an id in messages.**
- **Several rivers into one lake** can be refused as too close, if their lines get down to the lake's level only in its middle.
- **On rough ground** most rivers are still refused.

## What stage 5 has to know

- **Files:** `lake_and_river.graph.txt` and `.values.txt` need the heights from `lake_heights()`. `kept/lake-and-river-1.*` has everything in the text, so it is the simpler one for a test in forgedcc.
- **Outputs:** `tile`, `water` and `trees` are tables of placements. `lakes` has no placements, so it shows nothing.
- **Materials:** `grass`, `earth`, `asphalt`, `gravel`, `water`, `bark` and `leaves`.
- **Classes of the water:** `water` (the surface), `water_bed` and `water_side`. All three have the material `water`.
- **The material `water`** is opaque at first: dark and glossy, with a relief for waves (PD-056).
- **The water stands in the ground:** its outline is up to 1.5 m inside the bank with samples 2 m apart, and its body goes through the dam. So the list of overlaps has ground and water, and a cut shows a strip of water in the bank.
- **Good places to look at:** the river's mouth at about (20, -24), the dam at about (-97, 16), and the island at about (90, -28).
- **`ground.descend`, `terrain.basin` and the ops `water.*`** are new for forgedcc, and so is the type `water`.
