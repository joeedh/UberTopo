# Stage 5: placed parts that follow a twist or a bend

- **Status:** built on 2026-12-30. The plan: [2026-12-29-graph-bending.md](../2026-12-29-graph-bending.md). The guide: [Parts that follow a twist or a bend](../../design/procedural-buildings.md#parts-that-follow-a-twist-or-a-bend).
- **The plan held, except for two claims,** see [below](#what-held-and-what-broke): how parts turn on a bend, and that they always stand on a bent wall.
- **Neither op can change once this is merged** (PD-017, PD-028), because both are in the kept text `curved-parts-1`.

```
place.twist 1 exact  in items:coll  optional axis:frame  in angle:float  in extent:float  in bands:int=0
                     out items:coll  out end:frame
place.bend  1 exact  (the same)
```

## What was built

| What | Where |
|---|---|
| Both ops | `shape/deform/place_ops.h` |
| The inputs, the formulas and `end`, moved out of `deform_ops` and used by all four ops | `shape/deform/band_inputs.h` |
| Where one point goes (`move_place()`), used for the points of a shape and for parts | `shape/deform/move_bands.h` |
| The refusal of attached parts, moved out of `place.turn` (`is_free_row()`) | `proc/nodes/place/placement.h` |
| The tests of the ops | `tests/test_shape_place_deform.cc`, `tests/test_shape_place_walls.cc`, `tests/support/shape_followers.h` |
| A graph with both ops, and the program that writes it | `tests/data/proc/curved_parts.*`, `tests/test_proc_curved_parts.cc` |
| The kept text | `tests/data/proc/kept/curved-parts-1.*` |

- **`shape.twist` and `shape.bend` give the same results as before.** Their tests with fixed hashes and all older kept texts pass unchanged.

## How parts turn

| Place | Twist | Bend |
|---|---|---|
| On a cut, up to 1 mm from it | The angle of the cut | The angle of the cut |
| Between two cuts | The angle at its height | The middle angle of the band |
| Before the beginning | None | None |
| Beyond the extent | The whole angle | The whole angle |

- **Why a bend takes the middle angle:** a wall along the axis is one flat piece between two cuts, and lies at that angle. Lamps, downpipes and signs then lie flat on it. With the angle at the height they were wrong by up to half a band.
- **Why a twist takes the angle at the height:** a twisted wall isn't flat there. Both rules were equally good, and this one changes steadily.
- **Why a part on a cut takes the angle of the cut:** floors and roofs lie there and have that angle. On a bent wall it is the middle between both sides of the corner, so no side is preferred.
- **The turn in a bend isn't steady.** It jumps by half a band next to a cut, as the wall itself does. The place is steady everywhere.

## What held and what broke

A throwaway experiment came first, with 150 random buildings of each kind and both rules for the turn.

| Claim | Result |
|---|---|
| Parts on a cut stand on the wall | Held: at most 0.1 mm away, which is the grid |
| Parts on a bent wall stand on it between cuts too | **Broke for slanted walls,** which become triangles. They were up to 1.2 m away. It held for walls along the axis (0.1 mm) |
| Twisted walls are at most about width × angle of a band / 4 away | Held: 0.98 of that was the most |
| Parts turn by the angle at their height | **Broke for bends:** up to 0.50 band wrong on walls along the axis. With the middle angle it was 0.03, and that came from rounding on thin pieces |
| The same function can move points and parts | Held |

**For slanted walls in a bend** the limit is about the length of the wall along x of the axis × angle of a band / 4. The guide says so.

## Distances to the walls

Measured with `test_shape_place_walls --measure 400`, random shapes with bands of up to 45 degrees. Each number is the greatest and the mean.

| Wall | Distance | Angle to the wall |
|---|---|---|
| Twisted tower, on a cut | 0.0001 m | 85.3 / 21.6 degrees |
| Twisted tower, between cuts | 1.2005 / 0.0880 m | 85.7 / 16.5 degrees |
| Bent tower along the axis, on a cut | 0.0001 m | 8.16 / 1.33 degrees |
| Bent tower along the axis, between cuts | 0.0001 m | 0.83 / 0.04 degrees |
| Bent terrace along the axis, on a cut | 0.0001 m | 16.71 / 4.46 degrees |
| Bent terrace along the axis, between cuts | 0.0001 m | 0.01 degrees |
| Bent terrace across the axis, between cuts | 0.0357 / 0.0006 m | 15.38 / 1.76 degrees |
| Bent terrace at a slant, on a cut | 0.0001 m | Not measured apart |
| Bent terrace at a slant, between cuts | 1.0546 / 0.0402 m | 20.84 / 1.64 degrees |

- **The large angles on twisted towers** come from the walls and not from the parts: a wide wall of a low storey with a large angle leans far over, and a part stays upright.
- **On the cuts of a bent wall** the angle is half a band, because the wall has a corner there.

## Choices to look at before merging

They are matters of taste, and can't be changed after the merge.

- **`extent` has to be given.** 0 is an error, because a table doesn't know where the shape ends. The shape's own op has 0 as its default.
- **The middle angle on a bend.** What stands on a floor between two cuts of a leaning tower turns up to half a band too much or too little. A band for each storey avoids that.
- **Parts on a cut are not checked for the reach of the bend,** as faces on a cut aren't. The check uses the place of a part's frame, and not the part's size.
- **`end` is there,** the same as that of the shape. A graph that has only the table can use it for a lamp at the end.
- **No column `band`** is written. No use for it was found.

## The last look at both ops

Names, order, defaults, units, directions, empty tables, angle 0, both signs, mirrored parts and connectors were read again before the kept text was written.

- **One way to get a wrong result without a message is left:** other values than the shape got. The table can't know them. The guide says to link both to the same nodes.
- **Rows before the beginning** stay as they are, bit for bit, also farther than 8,192 m from the origin.
- **A second column of frames** is refused, as in `place.turn`.

## The kept text

`curved-parts-1` has 134 rows in three groups:

- **A tower of 6 storeys that twists and leans,** with 10 balconies on the cuts and 12 lamps between them. Those of one side are mirrored.
- **A curved terrace of 6 houses,** with 6 lamps between the cuts, 7 downpipes on them, and 35 bollards that begin before the bend and end beyond it.
- **A garden wall that is straight, curved and straight again,** with 60 posts, the automatic number of bands, and a lamp on `end`.

- **The hashes are the same with three compilers:** clang-cl on Windows, and clang 19 and gcc 14 on Linux. CI has yet to confirm MSVC and the other settings.

## What was run

With clang-cl on Windows, and with clang 19 and gcc 14 on Linux. Only affected tests ran. The rest is left to CI.

| Test | Windows, clang-cl | Linux, clang 19 and gcc 14 |
|---|---|---|
| `test_shape_place_deform`, `test_shape_place_walls`, `test_proc_curved_parts` | Pass, 0.4 s at most for each | Pass, 0.1 s at most for each |
| `test_proc_kept_texts` | Passes, 1.1 s | Passes, 0.5 s |
| `test_shape_bend`, `test_shape_twist`, `test_shape_move_bands` | Pass, 2.4 s, 2.3 s and 4.7 s | Pass, 1 to 2 s each |
| `test_shape_all_ops`, `test_proc_turn`, `test_proc_curved_street` | Pass | Pass |
| `test_proc_placements`, `test_proc_placement_proof` | Pass | Not run |

**Not run:** `test_dcc_proc_shapes`, which needs coredcc and has a new row for each op, MSVC with its warnings, and all other tests.

**Mistakes made on purpose:** 13 in `place_ops.cc`, one at a time. Among them were the angle at the height for a bend, the turn on the wrong side, the wrong band, `end` without the axis, no check of the reach, and attached rows allowed.

- **12 were found at once.** The one that turned parts on a cut by their own height was not, because no part in the test of the turns stood near a cut. It has parts on and just beside all cuts now, and finds the mistake.
- **The kept text found 6 of them.** The others refuse less, or turn parts on a cut by a tiny angle.

## Known limits

- **Between the cuts of a twisted wall,** and of a slanted wall in a bend, parts stand beside the wall by the limits above.
- **Parts keep their form.** A wide balcony stays straight on a curved wall.
- **Attached parts** have to be attached again afterwards, with `place.mate`.
- **A table of connectors** from before the change moves apart from its instances, as with `place.move`. Take the connectors after the change.

## What forgedcc has to know

- **The node types** are `proc.place.twist` and `proc.place.bend`, with the inputs `items`, `axis`, `angle`, `extent` and `bands`, and the outputs `items` and `end`.
- **`curved_parts.graph.txt` can be the example.** `tests/support/proc_curved_parts.h` makes it node by node.
- **Nothing in saved documents changes.** The ops are new, and the older ones give the same results.
