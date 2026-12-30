# Stage 3: the op shape.bend, and the kept text of both ops

- **Status:** built on 2026-12-29. The plan: [2026-12-29-graph-bending.md](../2026-12-29-graph-bending.md). The guide: [Bending a shape](../../design/procedural-buildings.md#bending-a-shape).
- **The plan held.** Three details are different, see [below](#what-differs-from-the-plan).
- **`shape.bend` has no check of the volume.** [Why](#no-check-of-the-volume).
- **Neither op can change any more** (PD-017, PD-028), because both are in the kept text `curved-street-1`. What they lack needs a new op with another name.

```
shape.bend 1 exact  in shape:shape  optional axis:frame  in angle:float  in extent:float=0  in bands:int=0
                    out shape:shape  out end:frame
```

## What was built

| What | Where |
|---|---|
| The op, the formula of a bend, and the check that the shape doesn't reach the centre | `shape/deform/deform_ops.h` |
| A place for a check of the shape after it is cut and before it moves (`BandCheck`) | `shape/deform/move_bands.h` |
| The tests, and what they share with those of the twist | `tests/test_shape_bend.cc`, `tests/support/shape_deforms.h` |
| The calculated volume of a bent shape, for the tests | `tests/support/shape_bent_volume.h` |
| A graph with both ops, and the program that writes it | `tests/data/proc/curved_street.*`, `tests/test_proc_curved_street.cc` |
| The kept text | `tests/data/proc/kept/curved-street-1.*` |

- Reading the inputs, the automatic number of bands, `end` and the ids are the same code for both ops.

## What differs from the plan

- **Faces that lie on a cut may reach the centre and beyond.** The rule in [ops.md](ops.md) counted every point between the beginning and the end. It would have refused a tower on a wide foot, because the top of the foot lies on the first cut. Such a face only turns, so it can't be damaged. Everything else in the bands counts, the new points on the cuts included.
- **More than 360 degrees isn't refused as such.** The plan wanted that. A bar that lies slanted to the arc makes a sound coil over 720 degrees, and the full check finds the shapes that stand in themselves. The exact full circle is refused, see below.
- **The message says "use an extent of more than" a number,** and names the face that reaches farthest. The plan had "length of at least", but exactly that value is refused too.
- **Windows after the bend** work in all walls that stay flat, as the plan said. The tests cut some.

## Very small angles

- **The usual formula, radius · (1 − cos), loses its digits there.** At 1e-12 radians over 100 m it is wrong by about 1 cm.
- **The op uses 2 · radius · sin² of half the angle.** That is the same number, and loses nothing.
- **Below 1e-15 radians the op takes the angle as 0.** Only the radius would get too large there. Such an angle can't move a point by a grid step.
- The tests go through angles of both signs around these places, and 0.

## Full circles

| Angle of a straight bar | What happens |
|---|---|
| 359 degrees | Works, and passes the full check |
| 360 degrees, both signs | Refused: "two corners fell together ... the shape has turned so far that it meets itself there" |
| 380 degrees, automatic bands | Refused with the same message, because cuts fall on each other |
| 380 degrees, 37 bands | Accepted. Only `body.finish` with `check` = `full` refuses it |
| 720 degrees, bar slanted to the arc | A coil, and sound |

## No check of the volume

**Decision: build it without one.** The volume that a bend should give is simple to calculate for each space, and the tests use it for sound shapes. But as a check in the op it would refuse almost nothing.

- With straight lines between the cuts, a small part of the shape at x gets the factor sin(a) / a · (1 − x / radius), where a is the angle of one band.

Measured with a throwaway program. The error is that of the worst space, for shapes that passed the full check.

| Shapes | 10 degrees in a band: accepted | Worst error | 45 degrees in a band: worst error |
|---|---|---|---|
| Swept sections | 1,200 | 0.05 % | 0.05 % |
| Upright buildings with windows | 1,200 | 0.00 % | 0.00 % |
| Hollow buildings | 1,200 | 0.06 % | 0.07 % |
| Buildings with roofs | 1,023 | 1.10 % | 2.23 % |
| Plain plates | 1,041 | 3.66 % | 116 % |
| Buildings about a slanted axis | 1,079 | 7.94 % | 15.42 % |
| Plates with bumps on one side | 1,035 | 19.60 % | 62.25 % |

- **With the limit of the twist, one half, the check would have refused none** of the 7,778 shapes at 10 degrees, and 4 of about 7,700 at 45 degrees.
- A lower limit would refuse plates that a user might accept.
- The errors come from faces that become triangles. More bands help, as for the twist.
- An op in a kept text can't start to refuse shapes, so a check would have to be a new op.

## The last look at both ops

Names, order, defaults, directions, the number of bands, `extent` 0, empty shapes, the volume limit, ids and the column `band` were read again before the kept text was written. **Nothing had to be corrected.**

- **Directions:** a positive twist turns counter-clockwise, seen from the end of the axis. A positive bend goes from z towards x. Both are right-handed turns, about z and about y.

**Matters of taste, left as they are:**

- **An axis that begins exactly at the end of the shape** with `extent` 0 is an error. It could also mean "no change".
- **An empty shape with `extent` 0** gives `end` = `axis`, whatever the angle is, because it has no length.
- **An `extent` longer than the shape** bends only the shape's share, and `end` lies beyond the shape. That follows from the definition, but may surprise.
- **Angle 0 still cuts the shape** and writes `band`. That keeps the keys the same when the angle changes.
- **`bend_point.add` has a similar name** and belongs to roads.

## The kept text

`curved-street-1` is a road with a curved terrace of 6 houses, a tower that twists and leans, a twisted mast, 25 lamps with bent arms and 157 bicycle stands.

- **How the ops are used:** with and without `axis`, with `extent` and with 0, with given and automatic bands, both signs, a part that goes on beyond the bend, lamp heads on `end`, and an empty shape.
- **All older ops that no kept text had are in it:** `series.each`, `vec.make2`, `vec.split3`, `frame.split`, `column.split_frame`, `switch.proto`, `switch.body`, `place.move`, `shape.empty`, `bend_point.add` and `lane_width.add`. With `column_name.add` and `attr.remove`, which the mast lines have, [the list of 13](../2026-12-28-small-site-outcome/stage-7-end.md#older-ops-that-no-kept-text-has) is done.
- **The hashes are the same with three compilers:** clang-cl on Windows, and clang 19 and gcc 14 on Linux. So are the 6 fixed hashes in `test_shape_bend`. CI has yet to confirm MSVC and the other settings.
- An output of type `vec2` is written with its two numbers now when results are compared. No older kept text has one.

## What was run

With clang-cl on Windows, in RelWithDebInfo. Only affected tests ran. The rest is left to CI.

| Test | Result |
|---|---|
| `test_shape_bend` | Passes in 2.8 s. Of 80 random shapes 78 were bent, 1 was refused at the centre and 1 by the full check |
| `test_shape_twist`, `test_shape_move_bands` | Pass |
| `test_proc_curved_street`, `test_proc_kept_texts`, `test_shape_all_ops`, `test_shape_mast_wires` | Pass |
| `test_dcc_proc_shapes`, with coredcc | Passes. It registers `proc.shape.bend` and compares its inputs and outputs |
| `test_shape_bend --cases 1500 1000`, as an experiment | 1,481 bent, 2 refused at the centre, 17 by the full check, none wrong |

- **On Linux,** with clang 19 and gcc 14, all of these tests except `test_dcc_proc_shapes` pass too. Before that, some tests depended on the order in which a compiler evaluates the arguments of a call. `test_shape_twist` tried other random shapes there, and the text of `mast_line_merged` had its nodes in another order.

**Mistakes made on purpose:** 14 in the op and in `move_bands()`, and all were found by `test_shape_bend`. Among them were a wrong sign, a limit of the radius that was 0.5 % too high or 2 % too low, only old points counted, `end` not turned, and the usual formula for small angles.

- 5 mistakes were tried against the kept text, and all were found.
- **Not found by the kept text:** the volume check of the twist switched on for the bend. It changes no shape that is accepted there.

**Times** for a terrace of 200 m with 5,011 faces:

| Bands | Faces afterwards | Time |
|---|---|---|
| 12 | 5,472 | 30 ms |
| 50 | 6,842 | 46 ms |
| 1,000 | 45,768 | 421 ms |

## Known limits

- **Shapes that stand in themselves** are only found by the full check, for example over more than a full circle.
- **Buildings with windows about a slanted axis** can get walls that cross. The full check refused 119 of 1,200 at 10 degrees in a band.
- **Thin plates with bumps on one side** can be off by up to 20 % in volume, without a message.
- **The ends of a full circle don't join.** A closed ring needs an outline with a courtyard.
- The limits of [stage 1](stage-1-cutting.md#known-limits) still hold.

## What stage 4 has to know

- **The node type** is `proc.shape.bend`, with the inputs `shape`, `axis`, `angle`, `extent` and `bands`, and the outputs `shape` and `end`.
- **`curved_street.graph.txt` can be the example.** It has a twisted tower and a curved terrace with windows. `tests/support/proc_curved_street.h` makes it node by node.
- **Give `bands`** where a user picks faces and changes the angle.
- **The terrace needs an axis that lies along it,** from `frame.make`.
- **Upright walls of a bent terrace have no triangles,** only edges at the cuts. Smooth shading has to round those.
- **Nothing in saved documents changes.** The op is new.

## What stage 5 has to know

- **The formulas are the functions `twist()` and `bend()` in `deform_ops.h`.** `place.twist` and `place.bend` have to use them, and `end` shows how a frame turns.
- **The formula is exact only on the cuts.** Between two cuts `move_bands()` puts a point on the straight line between its places there. A part has to follow the same rule, with the same bands, to stand on a bent wall.
- **Use the same names, order and defaults of the inputs.** With automatic bands and `extent` 0 a table of places can't know the length of the shape, so `extent` has to be given there.
- **The check of the reach is needed there too,** for the places in the bands.
- **The ops for places need new names and a kept text of their own.** These two can't get inputs or outputs.
