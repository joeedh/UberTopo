# Stage 1: cutting and moving a shape

- **Status:** built on 2026-12-29. The op [`shape.twist`](stage-2-twist.md) uses it since stage 2. The plan: [2026-12-29-graph-bending.md](../2026-12-29-graph-bending.md).
- **The plan held,** with one correction: whether a piece stays whole is now tested at four angles and not at one.

## What was built

| What | Where |
|---|---|
| `move_bands()`: checks, moves, divides and makes the new shape | `shape/deform/move_bands.h` |
| `BandCuts`: cuts all faces of a shape into bands, and moves nothing | `shape/deform/band_cuts.h` |
| A form of `set_diagonals()` for points and an axis. The one for the editor calls it | `ops/diagonals.h` |
| A twist, a bend and the op `test.bands`, for tests only | `tests/support/shape_bands.h` |
| The tests | `tests/test_shape_move_bands.cc` |

- `move_bands()` takes the shape, a `Bands` (frame, length, number of bands, angle) and a formula.
- A formula is a plain function. It gets a point in the frame of the axis, the length and the angle in radians.
- `PathFinder` is used as it was. The editor's cutting and this one share it and the rule for the diagonals.

## What differs from the plan

- **Four angles decide whether a piece stays whole: 45 and 22.5 degrees in a band, both ways.** The plan tested only 45.
  - **Why:** a piece can be flat at exactly 45 degrees by coincidence, and at no other angle. Slanted cuts through window reveals did that.
  - **What it did:** of 1,500 random shapes, 46 had a whole face that was bent by more than 4 steps, and by up to 18 steps, which is 2.2 mm. The full check passed them. Now it is 2, by less than 5 steps.
  - **Why four are enough in a twist:** the volume between four corners has four unknown factors, and four angles settle them. The comment at `Mover::is_flat` has the formula. For a bend it was only tried.
  - The ids still don't depend on the angle.
- **The rule for wide thin plates isn't a limit of 1.4 %.** A plate 1 m wide and 5 cm thick, with bumps on one side, was off by 3.7 % at exactly 0.15 of the thickness.
  - Twice as many bands halve the error, so it comes from the diagonals and not from a fault.
  - Calculated: two opposite diagonals differ by up to 0.1 of the thickness there. The guide should promise "a few percent".
- **Bands narrower than 2 mm are refused.** A corner would be near two cuts at once.
- **A face that lies on a cut** belongs to the band that begins there, and on the last cut to the last band. The plan left this open. The floors of a tower then have the number of their storey, and the roof has that of the top band.
- **A piece without area** is refused also if it wasn't split.

## What was run

With `clang-cl-rel` on one Windows machine.

| Check | Result |
|---|---|
| `test_shape_move_bands`, 5.5 s | Passes |
| The same with 4,000 random shapes | 3,913 changed, 87 refused by the full check ([why](#known-limits)), 0 wrong. The worst volume of a twist was off by 19.6 % |
| `test_ops_triangulate`, `test_ops_triangulate_holes`, `test_ops_bands`, `test_ops_bands_bend` | Pass without a change |

- **"Wrong" means** any of these: neighbours that don't share all points, a face outside its band, other ids at another angle, a bent face, a volume that changes at angle 0, a twist that is off by more than 30 %, or a refusal by anything but `body.finish`.
- **Left to CI:** `test_dcc_cut_bands` and `test_dcc_triangulate`, which need coredcc, and all other compilers and the sanitizers. The test has the label `san_slow`.

### Counterexamples of the pressure test

| Finding | Test |
|---|---|
| 1, points between two cuts | `test_bumpy_plate`: 18 bent plates, all within 4 % of their volume |
| 2, which pieces stay whole | `test_ids`: a bar of 12 mm, a wide bar and a house, each at 40 angles of both signs, twisted and bent |
| 4, angle 0 | `test_neighbours`: the same ids, and no point moves |
| 5, the end from which an edge is cut | `test_direction_of_edges`: 40 edges for which the direction matters, in two shapes with other numbers. `test_shared_wall`: two buildings with one wall |
| Wide thin plates | `test_wide_plate` |
| Sharp tips, and points too far away | `test_refusals` |

Finding 3, the automatic number of bands, belongs to stage 2.

### Deliberate mistakes

Twenty-two mistakes were put into the code, one at a time. Each was noticed, and the code was restored afterwards.

- **Noticed by checks of their own:** the true arc between cuts, the real angle or only 45 degrees for whole pieces, edges cut from the lower number, no tolerance at cuts, holes given to the wrong piece, the wrong band on the last cut, no rule for diagonals, a limit for whole pieces of 100 steps, a straight line over all bands, wrong columns, draw keys or ids, lost columns of spaces, and each of the three checks after the move left out.
- **Noticed only by the fixed hashes:** a much smaller limit for whole pieces, cut numbers that begin at each edge, and 45 degrees both ways without 22.5.
- The tolerance at cuts, the diagonals and the limit of 100 steps were first missed or noticed only by the hashes. They have tests of their own now.

### Times

| Shape | Faces before | After | Time |
|---|---|---|---|
| Tower of 40 storeys with windows, 40 bands, twisted by 90 degrees | 5,401 | 14,921 | 55 ms |
| The same with 1,000 bands | 5,401 | 105,801 | 0.6 s |
| Terrace of 80 m with windows, 9 bands, bent by 90 degrees | 1,776 | 2,024 | 7 ms |

`test_shape_move_bands --times` measures them. The first one was 60 ms in the prototype.

## What stage 2 has to know

- **Call `move_bands()` from the op.** It fails the call itself, with the op's name in front, and returns null.
- **The op still has to do:**
  - the automatic number of bands, with the millionth, and at least 1
  - `length` 0, a `length` below 0 with a message of its own, and "nothing of the shape lies beyond the beginning of the axis"
  - the output `end`
  - the volume check
- **`Bands::axis`** has to be a real frame. Without the input it is the origin with z up.
- **The message for too few bands** ends with "so use at least 2". The op can't add ", or 0 to let the op choose" from outside, so stage 2 changes the text in `check_bands()`.
- **The messages for thin parts** don't say "after the twist", because the function doesn't know the op.
- **The formula has to handle angle 0 itself,** and stay the same on every machine. `twist` in `tests/support/shape_bands.h` can move into the op. The tests should then use the op's one.
- **For the volume check:** the random shapes were off by up to 19.6 % and passed the full check, not only by 9 % as in the plan. A limit of 10 % would refuse some of them.
- **For stage 3:** the reach of a bend isn't checked here. New points on the cuts count too, and they exist only inside `move_bands()`. Either it takes one more function for that check, or the op uses the corners of the edges: a point on a straight edge never reaches further than both ends.
  Very small angles need a limit in the formula of the bend.

## Known limits

- A face can still be bent by 2 steps and the rounding of its corners, under 1 mm together. `body.finish` accepts that.
- **Buildings with windows and a slanted axis are refused more often than others.** Of 1,500 random shapes 31 were refused, all of them such buildings, twisted or bent, some of them by only 4 to 11 degrees in 1 band.
  - **Why:** with a slanted axis, floors and walls become large triangles also in a bend. Their diagonals lie centimetres off, so a wall or a floor crosses the back of a window or door that is only a little deeper. It is the effect of [wide thin plates](../2026-12-29-graph-bending.md#wide-thin-plates-in-a-twist).
  - **More bands help:** 14 of the 31 were accepted with twice as many, 22 with four times and all with eight times as many.
  - The plan says that solid buildings aren't affected. That holds for an upright axis with a band for each storey, but not here. The guide should say so.
