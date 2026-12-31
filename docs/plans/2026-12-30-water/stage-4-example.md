# Water, stage 4: the example and the guide

- **Status:** being built on the branch `procedural/water`. The permanent tests are written and compiled, but **not run yet**, as the owner asked. Everything called "measured" below comes from throwaway programs.
- **Plan:** [2026-12-30-water.md](../2026-12-30-water.md). Before this: [stage-3-rivers.md](stage-3-rivers.md)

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
