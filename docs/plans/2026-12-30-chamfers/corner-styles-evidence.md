# Chamfers, corner styles: measurements and review

The evidence for [the corner styles](corner-styles.md). The numbers were measured on 2026-12-30 **before** the changes that the review led to: a hard limit of 10 times the distance, and a factor of
three in rule 4. Lengths in the tables are in units of the largest distance at the corner, unless they say otherwise.

## Evidence

The prototype is throwaway code outside the repo. It uses the corner solver's own ring of planes and its checks. A second check, in exact
fractions, shares only its input with the first one.

### How often the styles fit

Random corners with distances up to 3 times apart. The percentages are for corners with at least two chamfers.

| Corners | Number | `flat` | `square` |
|---|---|---|---|
| 3 edges, mixed, all chamfered | 2,000 | 100% | 100% |
| 3 edges, mixed, some chamfered | 1,304 | 100% | 100% |
| 3 edges, all convex or all concave | 3,696 | 100% | 100% |
| Corners of cube blocks, 3 to 6 edges | 2,000 | 100% | 100% |
| 4 edges, mixed, all chamfered | 600 / 924 | 99.8 / 100% | 99.8 / 100% |
| 4 edges, mixed, some chamfered | 416 / 567 | 97.8 / 95.1% | 99.0 / 99.6% |
| 5 edges, mixed, all chamfered | 250 / 442 | 99.6 / 100% | 98.0 / 100% |
| 5 edges, mixed, some chamfered | 172 / 298 | 89.0 / 97.3% | 93.0 / 99.7% |
| 6 edges, mixed, all chamfered | 80 | 100% | 97.5% |
| 6 edges, mixed, some chamfered | 59 | 86.4% | 88.1% |
| 4 edges, mixed, some faces almost in one plane: all / some chamfered | 750 / 492 | 99.3 / 97.0% | 99.9 / 99.2% |
| 5 edges, mixed, not all visible from one direction: all / some chamfered | 250 / 143 | 94.8 / 85.3% | 98.0 / 91.6% |
| 4 edges, chamfered ones all convex or all concave, some chamfered | 184 / 683 | 92.4 / 96.5% | 95.7 / 99.6% |
| 5 edges, the same | 78 / 152 | 76.9 / 92.8% | 87.2 / 98.7% |

Where a row doesn't say what its two numbers are, they are from two generators. The first often makes faces of more than 180 degrees. The corners of the second are all
visible from one direction.

- **Two reasons were seen for not fitting:** faces or chamfers cross each other, and, with five or six edges, a face isn't simple. Both arise before there is any
  patch. The patch itself was never the reason.
- **The exact check agrees everywhere** in these runs: it found no fault in a corner that the prototype accepted, and no corner that it had rejected wrongly.
- **`point` had a way at all but one of about 17,000 corners.** At that one, `flat` didn't fit either.
- **Narrow patches:** at mixed corners, a patch face makes an angle of under 10 degrees with a neighbour in at most 1.2% of corners with three or four edges and
  all chamfered. With some chamfered it is at most 2.2%, and with five or six edges up to 5.1%.
  At the corners that aren't visible from one direction it is up to 11%.
- **How far a patch reaches:** 1.3 to 3 times the largest distance in the median, and at most 10 times in these runs.
  - Compared with `point` at mixed corners, `flat` reaches less far at 22 to 68% of the corners and farther at 2 to 8%. The worst case was 5.4 times farther.
- **The condition of the design,** that every point of the flat patch has to be a vertex of the `point` solution, would allow far less: 36% of mixed corners with
  three chamfered edges, and none with two of three. See the question at the end.

### Independence and symmetry

- **The points, and whether a style fits, never changed** in about 17,000 corners with other IDs, another start of the ring, or mirrored input.
- **The diagonals can change** if two divisions are exactly equal, as in corners with a symmetry. Then the IDs decide. Among 2,000 corners of cube blocks this
  concerned 70 with `flat` and 970 with `square`.
- **A symmetric corner with an uneven four-sided patch can't stay symmetric** with one diagonal. An extra point in the middle would do it, but isn't worth another
  vertex.

### Jumps

One distance grows from a third to three times its value, in 100 steps. A jump is a change of more than 0.01 that stays however small the step is. Its size is
how far the surface moves. The table has the mean number of jumps in one such sweep, and their median and largest size.

| Mixed corners | Sweeps | `point` only | `automatic` | `square`, otherwise `point` |
|---|---|---|---|---|
| 3 edges, all chamfered | 160 | 0.62; 0.27, 0.84 | **none** | 0.04; 0.06, 0.30 |
| 3 edges, two chamfered | 160 | 0.61; 0.58, 1.11 | **none** | 0.01; 0.08, 0.08 |
| Cube blocks, some chamfered | 60 | 0.75; 0.69, 0.77 | 0.03; 0.26, 0.26 | none |
| 4 edges, all chamfered | 100 | 0.78; 0.32, 1.02 | 0.07; 0.15, 0.24 | 0.17; 0.16, 0.51 |
| 4 edges, some chamfered | 90 + 90 | 0.62; 0.38 to 0.46, 1.21 | 0.12; 0.21, 0.60 | 0.13; 0.22, 0.56 |
| 5 edges, all chamfered | 30 | 0.83; 0.32, 0.84 | 0.03; 0.52, 0.52 | 0.47; 0.41, 0.90 |
| 5 edges, some chamfered | 30 | 0.53; 0.48, 0.82 | 0.30; 0.34, 0.62 | 0.17; 0.22, 0.52 |

- **`automatic` switched between `flat` and `point`** only at corners with four or more edges of which some are kept: 14 times in 180 sweeps with four edges, 3 times in
  30 with five.
- **The other jumps** are changes of diagonals or ends within `flat`, and jumps of `point` itself.
- **The first draft of `flat`** had 0.35 to 0.90 jumps per sweep at corners with four or five edges. Rule 4 and the fixed diagonals removed most of them.
- **A patch that shrinks to nothing doesn't help with the rest.** Where `flat` stops fitting, faces or chamfers cross each other without any patch. Moving
  the contact lines' ends anywhere between their meetings and the square positions made no further corner fit.
- **Trying `square` between `flat` and `point`** makes the remaining jumps smaller, for example 0.15 instead of 0.21, but not rarer. It isn't worth a third style in `automatic`.
- **Two parts of the rules can cause jumps by themselves,** as reading them shows: the limit of 10 times the distance, and the sentence about two kept edges behind the
  vertex. The limit causes none of the jumps in this table, but most of the jumps at nearly straight edges, which the table leaves out (see "Pressure test").

### Whole bodies and the lattice

Bodies were built again with the styles at all their corners and judged by the kernel: `Builder`, `build_regions` and the global validation. There were 14
named ones (box, L, box on a slab, tower on an L, notch, pit, frame, steps, house, star, pyramid and others), random blocks of cubes, and two blunt ones: a pyramid and a
star-shaped tent. All edges or a random half were chamfered, with equal, different and nearly equal distances. A distance of 1 was 8 to 1,000
lattice steps long. The table counts valid bodies.

| Bodies | Type | `automatic` | `flat` | `square` | `point` |
|---|---|---|---|---|---|
| All but the blunt ones, 1,840 builds | `double`, upright and turned | all | all | all | all |
| | lattice, projectable faces allowed, upright | all | all | all | all |
| | the same, turned | 1,837 | 1,837 | all | all |
| Named blocks of cubes, 960 builds | lattice, faces must be exactly flat, upright | 156 | 954 | 758 | 152 |
| Blunt ones, 192 builds | `double`, upright and turned | all | all | 154 | 124 |
| | lattice, projectable faces allowed, upright | 187 | 188 | 150 | 121 |
| | the same, turned | 176 | 180 | 135 | 109 |

- **With `double`, every body with `flat` or `automatic` is valid.**
- **`point` refuses the top of the tent with all eight edges chamfered,** as it takes at most 12 faces and chamfers at a corner with convex and concave edges. `flat` works there. So
  `automatic` allows chamfers that are refused today.
- **`square` failed with `double` only where it fell back to `point`,** which then refused. The prototype divides patches of at most 12 points, and the tent's has 16.
- **Upright blocks stay exactly flat with `flat`.** With `point` the chamfers usually meet in points that aren't on the lattice. Slanted bodies are almost never
  exactly flat in any style, because of the chamfers themselves.
- **The operator's repetition with joined points** was needed in 1 to 15 of about 2,000 builds in each run, and almost always the first one, 2 steps, was enough. It is
  counted in the table.
- **What stays invalid on the lattice** has two faces that cross after rounding. In the cases that were looked at, points were only a few steps apart, or a point was
  very close to a diagonal of the patch. One run with 8 steps per distance had 58 such builds, mostly the blunt bodies when turned. `point` has such cases on blunt bodies too.
- **Other diagonals after rounding** would help at 0.1 to 0.3% of blunt corners with `flat` and at 1 to 3% with `square` [measured on single corners].
- **An exact check of single corners after rounding** accepted 98.5% of `flat` corners with 8 steps per distance, and 99.3 to 99.6% with 32 or more. At blunt corners it was 95% and 98.5 to 99.4%.
  These numbers are probably too low: the faults that were looked at were in the endless parts of the faces, far from the corner, which
  this check doesn't round.

### Time

For one corner, in microseconds, on one machine:

| Mixed corner | `point` | `flat` | `square` |
|---|---|---|---|
| 3 edges | 120 | 29 | 102 |
| 4 edges | 469 | 63 | 569 |
| 5 edges | 1,620 | 149 | 3,627 |
| 6 edges | 5,050 | 315 | 34,124 |

`square` is slow because the prototype builds all divisions into triangles. The real code mustn't do that (see "Dividing the patch").

## Pressure test

2026-12-30, by an agent that hadn't seen the discussion. It wrote the rules a second time from the text above, and used new random corners and bodies.
It took into account that the owner has dropped the condition in the question above.

**Result: the plan can be built** after findings 1 to 4 are settled. None of them changes the idea.

### Findings

1. **High: the limit of 10 times the distance makes the surface jump at nearly straight edges.**
   - The table of jumps doesn't show it: random corners from its two main generators never reached the limit (0 of 28,000).
   - Four edges, one of them nearly straight (bent by 1/10 to 1/100), mean number of jumps in a sweep and the largest:

     | Chamfered | Sweeps | `point` | `automatic` | `automatic`, limit faded out |
     |---|---|---|---|---|
     | All | 110 | 1.24; 1.00 | 0.97; 1.42 | 0.41; 0.72 |
     | Some | 140 | 0.76; 1.07 | 0.66; 1.34 | 0.23; 0.73 |

   - **Change:** fade the limit out. Unless both positions are in front of the vertex, multiply them by a weight that falls evenly from 1 at 5 times the distance to 0 at 10 times.
     `square` gains as much. Other corners jump as before. At mixed corners the styles fit as often (within 0.8 points), and patches reach half as far. The exact check still has the old limit, so it hasn't confirmed this rule.
   - Add such corners to the tests for jumps.
2. **High: `solve_corner_style` as planned loses the refusal `FacesCross`.** Corrected in "In the solver".
3. **High: the fallback to `point` after rounding can't work as written, and isn't worth it.**
   - A refusal of the edit usually names one or two faces, not a corner.
   - On the turned lattice, `automatic` failed for 23 of 1,288 bodies, and `point` at all corners helped 3 of them. `point` itself failed for 62.
   - **Change:** leave this fallback and the reason `Rounding` out, and keep the refusal.
4. **High: the plan's data have one end face per corner and name points by planes.** These places need a change that the plan doesn't list:
   - `CornerWay::end`, `end_plane` and `join_points` handle one end face. `followed()` recognises it by its plane. Patch faces need a `CornerPlane` kind of their own, with a number.
   - `make_verts` takes a point's exact coordinates and its ID from `CornerWay::Point::planes`, whose comment says that no two points have the same planes. A list of rays has to be added to `Point`.
     Joining points must join both lists.
   - The style in an ID must be the one that was used, never `Automatic`.
   - `chamfer_plan.cc` has only about 3.6 KB left before it must be split.
5. **Medium: `flat` and `square` can add material at a corner whose chamfers are all convex,** or remove some where all are concave. `point` never did.
   - It happened only with some edges kept: `flat` at 33 of 621 corners with four edges, `square` at 46 of 640. With three edges `flat` never did it (687 corners), `square` at 11.
     The volume was at most 0.5 cubed distances.
   - `automatic` isn't affected, because it uses `point` there. Checking that each new point lies on the old body isn't a remedy: it missed 10 of 26 bad corners and refused 109 good ones.
   - **Change:** say so in the description of the two styles, and test that `flat` doesn't do it at corners with three edges.
6. **Medium: the fallback from `flat` to `point` was never part of a whole body.** All bodies had corners where `flat` fits. Step 2 needs a body with a corner where it doesn't.
7. **Low: the search after the dynamic programming isn't needed.** The best division crossed itself in 2 of 16,484 patches, both with `square`. Otherwise it was the same as with all divisions listed.
   **Change:** without the search, such a corner simply uses `point`. The limit of 12 points then goes away too.
8. **Low: rule 4 is worth little.** With three edges, every variant fits always and never jumps. With four or more edges and some kept:
   - Always going to the square position fits as often, but jumps up to twice as often (0.33 instead of 0.15 with four edges).
   - Staying at the own meeting fits less often (93.7 instead of 97.3% with four edges, 75.7 instead of 87.9% at five hidden ones).
   - The diagonals chosen at equal distances matter more: without them there are 3 to 5 times as many jumps. Rule 4 can stay. Factor 1 is easier to explain and as good.
9. **Low: gaps in the description of the result.** It should say what `style` and `fell_back` are at a corner with one chamfer.
10. **Low: `flat` chosen at a corner with one kind of edge fits less often than the table suggests** where not all edges are visible from one direction:
    25 to 30% with five edges and some chamfered, `square` 45%.

### Confirmed with other seeds

- **The rules give the same ends** in both implementations at 37,000 corners.
- **How often the styles fit:** 100% with three edges, also with distances up to 20 times apart. With four and five edges within a few points of the table. The exact check found no fault.
- **No jumps** at mixed corners with three edges, in 390 sweeps.
- **Whole bodies:** all valid with `double`, upright and turned, with `automatic` and `flat`.

### Tried for the first time

- **`float`:** 2 of 1,288 turned bodies were invalid with `automatic`, 1 of 1,244 with `point`.
- **Long chamfers with patches at both ends of short edges:** at 90% of the longest possible chamfer, 4 of 1,288 bodies were invalid with `automatic` and 199 of 1,244 with `point`.

### Corrected in the text above

Rules 2 and 4 of `flat`, the factor three, contact lines without a meeting, the cause of jumps, the check of the original faces, the division into triangles, `TooLong`, the vote, UVs, and the list of what isn't tested.
Findings 1, 3, 7 and 8 were proposals.

### Still not tested

Neighbouring faces in one plane, holes near a corner, open sheets, IDs and values in real code, and more than six edges.

### What came of the findings

All were accepted, and the plan has them (2026-12-30):

- **1:** the limit fades out. The solver's tests have to confirm it.
- **3, 7:** the fallback after rounding, the search, `Rounding` and `PatchTooLarge` are gone.
- **4, 5, 9:** written into the plan.
- **6, 10:** part of the tests.
- **8:** rule 4 stays, with factor 1.
