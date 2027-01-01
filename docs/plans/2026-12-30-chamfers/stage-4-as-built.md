# Chamfers, stage 4, as built

This file says what was built for each step of [stage-4.md](stage-4.md), and where that differs from the plan.

## Step 1: plan without editing

Built on 2026-12-31.

### What was built

- **`ops::chamfer_corners()`** in `ops/chamfer/chamfer_corners.h` and `.cc`, as the plan describes. It lists what each corner can be and changes nothing.
- **`Editor::complex() const`.** `make_plan()` and `Planner` take a `const Editor<C> &`.
- **`chamfer_solve.cc`** has `solve()` and what belongs to it. `chamfer_plan.cc` went from 36 KB to 18 KB.
- **Refusals name only elements that the body has.** A chamfer is named by its edge. An end face, a patch and a new vertex are named by the old vertex.
- **`ChamferResult::other_kind`** is the kind of `ChamferResult::other`.
- **Sentences instead of code names.** A name such as "LoopIntersection" is now only added in brackets, for codes that no chamfer is known to cause.

### What differs from the plan

- **There are three sentences instead of one.** "A chamfer doesn't fit on this face" is only true if the refusal names a face. For an edge it is "the chamfer of this edge would cross or touch itself, or have no area",
  and for a vertex the same about a small face at the corner. The sentence about faces that wouldn't be flat has three forms too.
- **`other` is empty if both faces have the same name,** for example two triangles of one patch. It is also set if a wire would cross a face, which the plan didn't mention.
- **Faces that cross come first.** If the validation finds several problems, the refusal is about the crossing. Before, it was about the first problem whose element had an ID.
- **The points of an option are rounded** as the new vertices would be, and patches are divided into triangles where rounding would bend them. So the segments are exactly the edges that the chamfer makes. If the
  distances are too long, the points aren't rounded.
- **An option that can't be made after rounding** is left out if it is a way of `POINT`. `FLAT` and `SQUARE` are then listed with the reason `PatchCrosses`.
- **`scale` needs more than `shortest()` if the distances fit.** In a straight edge, corners become square if the distances grow, and then there is room for more. `Planner::largest_scale()` goes through the same steps
  as `check_lengths()`.
- **`scale` is infinite if no edge gets shorter.** The query has to leave it out then.
- **`chosen` has two exceptions,** both where the edit fails and the chamfer tries again:
  - `flat_for_rounding`: the chamfer uses `FLAT` at all corners that are `AUTOMATIC`. This needs a complex that takes only exactly flat faces. It never happened with `double`, which is the command's type.
  - On a lattice, the chamfer can join more points of a corner. That happened once in 7,832 chamfers.

### Results on random bodies

Throwaway programs compared 100,000 rounds before and after the changes, and the query with the chamfer in 40,000 rounds. Both used all three types, all styles, and open, divided and touching bodies.

- **The chamfers are the same as before:** about 174,900 that worked and 32,500 that were refused have the same content hash, and the same result apart from names and sentences.
- **Names:** before, 29 refusals named an element that didn't exist, and 31 named such an `other`. Now there are none.
- **`chosen`** was what the chamfer made in all 19,663 cases, apart from 640 with `flat_for_rounding`. The segments were edges at all corners but one, the lattice case above.
- **Scale:** exact in all 30,631 cases. The distances times 0.999 times the scale were long enough, and times 1.01 they weren't.
- **Making one option of a corner** worked in 18,658 cases, and another 497 ended in `flat_for_rounding`. 345 were refused: 290 because rounding would have bent a face (none with `double`),
  54 because an edge wasn't long enough, and one because its result wasn't valid.

### Times

With `double` in Release, the median of 41 runs for each of 16 bodies:

| Chamfered edges | Query | Chamfer |
|---|---|---|
| 1 | 0.04 to 0.2 ms | 0.4 to 1.4 ms |
| 8 to 24, 15 bodies | 0.5 to 2.4 ms | 1.9 to 5.8 ms |
| 27, with six edges at one vertex | 7.8 ms | 6.0 ms |

Usually the query takes a tenth to a half of the time of a chamfer. It takes longer only where many edges meet, because finding the ways of `POINT` is slow there.

### Tests

- **`test_ops_chamfer_options`** (new, 7 s in Release, label `san_slow`): what the plan lists, for all three types. It also has chosen ways, a corner without a way for `POINT`, two fans, exactly flat faces, and a straight
  edge with a short part.
- **`test_ops_chamfer_refuse`** (0.3 s): new cases for a chamfer and a patch that reach a wall, two chamfers that cross, a wire in the way, and the sentences. All chamfer tests that use `Body::run()` now check that a
  refusal names elements that exist.
- **All 20 short chamfer tests passed** in Release with clang-cl, in 11 s when run at the same time. So did `check_coredcc_includes`.
- **19 deliberate mistakes,** one at a time in the new code. Each made one of these two tests fail. Three weren't found at first: that corners become square for the scale, that choices at two fans are settled, and
  that bent patches are divided. Each has a test now.

### What wasn't checked

- The long sweep (`-DUT_WHOLE_SWEEPS=ON`) and the other `--long` tests.
- Running with other compilers or sanitizers. With gcc, `ops/chamfer/` was compiled and its symbols were checked, and the two tests were only checked for errors.
- A chamfer where no edge gets shorter, which gives the infinite scale. No random body had one.
- The query on large meshes.

### What steps 2 and 3 have to know

- **Refusals:** use `issue.kind` and `issue.id`, and `other_kind` and `other`. Either ID can be empty. The elements exist after the refused command.
- **The query's segments** are `way.new_edges`, with the points measured from the vertex: add its position. `way.end` isn't empty if there is an end face.
- **`refused` has the kind, the code and the sentence,** as from `chamfer()`. If distances are too long, the function returns `Ok`, `scale` is below 1 and `too_long` is the edge.
- **At a corner whose style is `POINT`, no way is still a refusal,** also if `FLAT` would fit there. The query fails then, as the plan says. With `FLAT` or `SQUARE` wanted, such a corner lists only these two.
- **An option can need longer edges than the chamfer now.** Then choosing it is refused with `TooLong`.
- **`editor.h` has 40,141 bytes.** There is hardly room for anything else in it.
