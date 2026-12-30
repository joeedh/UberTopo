# Stage 2: the op shape.twist

- **Status:** built on 2026-12-29. The plan: [2026-12-29-graph-bending.md](../2026-12-29-graph-bending.md). The guide: [Twisting a shape](../../design/procedural-buildings.md#twisting-a-shape).
- **The plan held,** with one correction: the input `length` is called `extent`, because coredcc refuses the name `length`.
- **The check of the volume is built,** with a limit of one half for each space.

```
shape.twist 1 exact  in shape:shape  optional axis:frame  in angle:float  in extent:float=0  in bands:int=0
                     out shape:shape  out end:frame
```

## What was built

| What | Where |
|---|---|
| The op and the formula of a twist | `shape/deform/deform_ops.h` |
| The check of the volume | `shape/deform/volume_check.h` |
| The automatic number of bands | `automatic_bands()` in `shape/deform/move_bands.h` |
| The tests | `tests/test_shape_twist.cc` |

- The op is part of `shape::add_all_ops()`, so every host has it. Hosts with coredcc get a node type `proc.shape.twist`.
- The tests of stage 1 use the formula of the op now.

## What differs from the plan

- **`extent` and not `length`.** coredcc doesn't register a node type with a socket called `length` or `active`, so no host could have loaded the ops. Only a test with coredcc showed it.
  - An earlier plan renamed an input for the same reason, also to `extent`.
  - `test_shape_all_ops` now refuses these two names for every op, without coredcc.
- **The axis may begin at most 1,000 km from the origin, and `extent` may be at most 1,000 km.** Farther away a double has too few digits for places on the grid, and the shape would come out wrong without a message.
- **"The op's own description"** is the comment in `deform_ops.h` and the guide. An op has no field for a text.
- **An `angle` over 10,000 degrees with `bands` 0** has a message of its own, because it would need more than 1,000 bands.
- **The message for too few bands** offers "or 0 to let the op choose" only if 0 would work.
- **A wall of 10 m and 30 cm needs 59 bands for 60 degrees** by the rule, and not about 50 as in the plan.

## The check of the volume

**Decision: keep it.** The op refuses a result if the volume of a space is off by more than half of what it was.

Measured with a throwaway program, with 10 degrees in a band (`bands` 0) and the full check of `body.finish`. "Accepted" shapes are those that passed the full check. The error is the largest one of all their spaces.

| Kind | Tried | Accepted | Half of them below | 99 % below | Worst | Above 50 % |
|---|---|---|---|---|---|---|
| Swept random sections near the axis | 3,999 | 3,992 | 0.3 % | 4.8 % | 11 % | 0 |
| The same, 1 to 150 m from the axis | 3,000 | 2,997 | 0.6 % | 7.9 % | 30 % | 0 |
| Plain plates, 1 to 5 cm thick | 1,226 | 1,226 | 0.5 % | 0.6 % | 0.9 % | 0 |
| Buildings with windows, upright axis | 1,200 | 1,200 | 0.4 % | 1.2 % | 1.6 % | 0 |
| Buildings with windows, slanted axis | 1,200 | 1,135 | 0.1 % | 0.8 % | 5.8 % | 0 |
| Hollow buildings with thin walls, windows on one side | 1,496 | 1,020 | 1.2 % | 37 % | 62 % | 5 |
| Plates with bumps on one side | 2,131 | 1,673 | 12 % | 260 % | 610 % | 254 |

"Half of them" and, for buildings with a slanted axis, "99 %" are for the whole shape and not for single spaces.

- **Why one half:** all 259 accepted shapes above it had a face that was out of place by at least 1.9 times the thickness of the part. So all of them were clearly wrong.
- **Why not less:** at 25 % some shapes were refused whose faces were off by less than the thickness. No shape whose faces were off by less than the thickness had an error above 30 %.
- **With as few bands as allowed,** 45 degrees in each, it is the same: 393 of 8,961 accepted shapes were above one half, all of them off by at least 2.3 times the thickness.
- **More bands help:** of 528 plates above the limit, accepted or not, 269 were below it with twice as many bands, and 437 with four times as many.
- **For each space and not for the whole shape,** so one bad storey counts in a tall building. A space that isn't closed, or is inside out, isn't checked, and neither is an empty shape.
- **The same answer everywhere:** the volume uses only +, −, × and / with doubles in a fixed order, like the formulas, whose results are the same with every compiler. Whether a space is closed is decided with whole numbers.
- **What it doesn't find:** a plate that is a third too thick, one bad wall in a room with many good ones, and walls that cross. The guide has the rule for the number of bands.

## What was run

With `clang-cl-rel` on one Windows machine.

| Check | Result |
|---|---|
| `test_shape_twist`, 2.7 s | Passes |
| `test_shape_move_bands`, 5.3 s | Passes |
| `test_shape_all_ops`, `test_proc_kept_texts` | Pass |
| `test_dcc_proc_shapes`, with coredcc | Passes. It failed with the name `length` |

- **Left to CI:** all other tests, compilers and sanitizers.

**What `test_shape_twist` covers:**

- The volumes of the [table](measurements.md#volumes), both ways. The L-shaped house is off by 0.4 % one way with 6 bands, and by 0.1 % the other way.
- Level floors, two twists for a higher ground floor, a corkscrew, a bar of 12 mm.
- The same ids at 40 angles, numbers of bands for angles from arithmetic, the axis, `extent` and `end`, empty shapes, and every message.
- The volume check: at 30 combinations of bands and direction it refuses exactly those plates that are off by more than half. Also open spaces, spaces inside out, one bad storey of two, and a hollow building.
- A twisted tower with materials by the new column `band`, as a prototype placed three times and joined to one body, and all of that in a group.
- 60 random shapes with the full check, fixed hashes, and a time limit.

**Deliberate mistakes:** 29 were put into the code, one at a time, and the code was restored afterwards.

- 27 were noticed at once.
- A volume that left out the holes of faces wasn't. The hollow building was added for it.
- Counting places from the origin instead of the first point of the shape isn't noticed. The difference is far too small to change an answer. It was left as it is.

**Times:** a tower of 40 storeys with windows (5,401 faces) twisted in 40 bands takes 60 ms, in 80 bands 112 ms, and in 1,000 bands 0.57 s. The volume check is included.

## What stage 3 has to know

- **`shape.bend` gets the same inputs with the same names,** so `extent` and not `length`. The messages should say `extent` too.
- **`read_bands()` in `deform_ops.cc` can serve both ops.** It reads and checks the axis, the angle, the extent and the number of bands, and knows nothing of a twist.
- **An empty shape with `extent` 0** goes to `move_bands()` with a made-up length, so that the new shape still has the column `band`. Its `end` is `axis`.
- **`check_volumes()` compares with the volume before.** A bend changes the volume on purpose if the shape lies to one side, so it needs the calculated volume of each space, or no check. Its message is about a twist.
- **What still applies from [stage 1](stage-1-cutting.md#what-stage-2-has-to-know):** the reach of a bend, and a limit for very small angles.
- **The kept text** with both ops comes in stage 3. Until then `shape.twist` can still be changed.

## What forgedcc has to know

- **The node type** is `proc.shape.twist` with the inputs `shape`, `axis`, `angle`, `extent` and `bands`, and the outputs `shape` and `end`.
- **Give `bands` in the example,** or a changed angle can change the keys of faces that a user has picked.
- **Smooth shading:** the triangles of a twisted wall meet at small angles. Whether they look right wasn't tried. That is part of stage 4.
- **A band for each storey** keeps the floors whole. No window is cut then, but walls and panes still become triangles.
- **Nothing in saved documents changes.** The op is new.

## Known limits

- **Buildings with windows about a slanted axis** can get walls that cross the recesses of windows. The full check refused 65 of 1,200 at 10 degrees in a band. The quick check doesn't find them.
- **Hollow buildings with thin walls and windows on one side** need many bands. The full check refused about a third of them.
- The limits of [stage 1](stage-1-cutting.md#known-limits) still hold.
