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

- The long sweep and the other `--long` tests. They [passed at the end](#the-long-tests).
- Running with other compilers or sanitizers. With gcc, `ops/chamfer/` was compiled and its symbols were checked, and the two tests were only checked for errors.
- A chamfer where no edge gets shorter, which gives the infinite scale. No random body had one.
- The query on large meshes. [Step 3](#times-on-large-meshes) did that.

### What steps 2 and 3 have to know

- **Refusals:** use `issue.kind` and `issue.id`, and `other_kind` and `other`. Either ID can be empty. The elements exist after the refused command.
- **The query's segments** are `way.new_edges`, with the points measured from the vertex: add its position. `way.end` isn't empty if there is an end face.
- **`refused` has the kind, the code and the sentence,** as from `chamfer()`. If distances are too long, the function returns `Ok`, `scale` is below 1 and `too_long` is the edge.
- **At a corner whose style is `POINT`, no way is still a refusal,** also if `FLAT` would fit there. The query fails then, as the plan says. With `FLAT` or `SQUARE` wanted, such a corner lists only these two.
- **An option can need longer edges than the chamfer now.** Then choosing it is refused with `TooLong`.
- **`editor.h` has 40,141 bytes.** There is hardly room for anything else in it.

## Step 2: the command without the seams

Built on 2026-12-31: `ubertopo.complex.chamfer`, with all inputs and outputs of the plan. The output `seams` came with [step 4b](#step-4b-the-command-marks-uv-seams).

### What was built

- **`dcc/chamfer_inputs.h`** has what the query will share: the inputs and their descriptions, `ChamferInputs` that reads them, the bytes of a way, the enums, and the texts of refusals.
- **`dcc/complex_chamfer.h`** has the command. It calls the operator, takes over its transaction, rebuilds the regions and writes the outputs.
- **`add_element_inputs()`** can describe `keys` and `ids`. Without a description it does what it did before.
- **`described()`** in the tests also checks the fields of inputs that are lists of structs.

### What differs from the plan

- **The shared reader refuses some things by itself,** before the operator sees them: no edges, wrong distances, a material for an edge that isn't chamfered, and a second entry for the same edge or vertex. The names
  are those of the operator, and the text says which input is wrong, for example `distances[3]`. So `canRun` finds them too.
- **The column and the size of a custom value** are only checked by the operator, so `canRun` doesn't find them.
- **`CUSTOM` without a `materialValue` is refused,** and so is a `materialValue` without `CUSTOM`.
- **A wrong vertex with a material** is a `BadOverride`, not a `BadChoice`, because the operator checks the materials first.
- **The command adds nothing to `NoColumn`, `ColumnGroup`, `BadColumn` and `IdTaken`.** The operator's sentences already have the column's name and the advice about the seed.
- **"Use a smaller distance."** is added if any problem that the validation found is a crossing, not only the first one. That is also how the operator chooses what it names.
- **All new transactions are adopted,** instead of asserting that there is exactly one. If there is none, the command fails.

### Far from the origin

- **The rebuild of the regions fails earlier than the plan says.** For boxes of 8 by 10 by 12 that are turned and moved, 40 at each distance:

| Distance | Could be built | Of these, the chamfer was refused |
|---|---|---|
| 10^2 to 10^5 | 40 of 40 | 0 |
| 10^6 | 13 | 4 |
| 10^7 | 2 | 0 |
| 10^8 | 1 | 1 |

- **The cause isn't the chamfer.** Regions need the sign of each shell's volume, and that is measured from the origin. For the same reason most of these boxes can't even be built at 10^6.
- **The repair is a task of its own,** which [the plan for mesh bands](../2026-12-27-mesh-bands.md) already names: measure the volume from a point near the solid.
- After such a refusal the mesh is as before, but what could be redone is lost.

### Tests

Times are for one run in Release with clang-cl.

- **`test_dcc_chamfer`** (0.3 s) and **`test_dcc_chamfer_refuse`** (0.1 s) have what the plan lists. The seams have a test of their own (step 4b). Neither needs a label.
- **A transaction that fails after the chamfer** is tested with regions that can't be rebuilt.
- **Each refusal is tested with its status, text and element,** apart from four. `DeadEdge` and `EdgeTwice` can't be reached, since the reader refuses such edges with its own text. For `NoWay` and `SurfacedFace`
  there is still no body.
- **22 dcc tests** and the checks for includes, test groups and the dcc library's symbols passed, in 3 s together. They include the tests of the other commands.
- **Both new tests also passed with `LITESTL_WRITE_GUARD=ON`.** That matters because this command edits outside `s.txn()`.
- **40 deliberate mistakes,** one at a time in the two new headers. Each made at least one of the two tests fail.

### What wasn't checked

- Linking and running with gcc, and sanitizers. gcc 14 compiled both tests without errors, and without warnings in the new files.
- `check_shared_symbols` needs all targets, and only the dcc tests were built. So it failed here for missing object files.
- The dcc tests that the change doesn't concern, such as the random and the spatial ones.
- Times on large meshes. The evidence file has those of a prototype.

### What the query has to know

- Use `add_chamfer_inputs(def)`, which adds everything but `block`, then `ChamferInputs<C>::read(who, bag, block)` and `input()`. The `ChamferInputs` object owns what `input()` points to, so it has to outlive the call.
- `read()` also checks `expectVersion` and refuses a frozen complex.
- For the outputs there are `way_bytes()`, `style_items()` and `misfit_items()`, and for a refusal `refusal(who, corners.refused)`.
- `rounded_down()` is only for the text. The query gives the scale as a number.
- `tests/dcc/chamfer_command.h` has a rig with a body and the command, and short ways to write inputs.

## Step 4a: islands stay apart

This is the function `uv::keep_islands()`, in [a file of its own](stage-4-islands.md).

## Step 4b: the command marks UV seams

Built on 2026-12-31, in `dcc/complex_chamfer.h`.

### What was built

- **Before the chamfer** the command notes the islands of the faces at the ends of the edges, in every layout. After it has rebuilt the regions, it calls `uv::keep_islands()` in a transaction of its own.
- **The output `seams`** is the number of new edges that became seams, in all layouts together. Marks that were cleared aren't counted.
- **Nothing extra without layouts,** and no extra transaction if no edge needs a change. The command never adds a column.
- **All of it is one undo step,** also when the distance is dragged by running the command again.

### A layout without a seam column

- **The output `seamsMissing`** is new, the plan doesn't have it. It is the number of edges that would need a mark in such layouts. The command works as usual and doesn't fail. `unwrap` reports
  what it couldn't do in the same way, with the counts `failed` and `unplaced`.
- **It should always be 0.** Without marks, islands are divided only by apertures and virtual faces, edges with more than two faces, and curved edges. The operator refuses to chamfer at a vertex with any of these.
  None of the 22,296 random layouts of step 4a had such a case. The output is there in case that changes.

### Good to know

- **Marks aren't rare once a layout has seams.** A single chamfered edge can need one: its chamfer now touches faces at its ends that the old edge only met at a vertex.
- **After an undo or a redo** coredcc has no last command to run again, and `rerunHead()` refuses. A tool then has to run the command anew.
- **A seam column with the flag `Topo`** can't be written by commands. Then the chamfer is refused with `BadArgument` and all of it is taken back. No code in UberTopo makes such a column, but it gives the test of a failure
  after the chamfer that the plan asks for.

### Tests

- **`test_dcc_chamfer_seams`** (0.7 s in Release with clang-cl):
  - a pyramid with three islands that meet at its apex, with two layouts and a third one without a seam column. Islands, undo, redo, and running again with another distance
  - the number of transactions without layouts, and where no mark is needed
  - a seam column that can't be written
  - 80 random chamfers in two layouts, compared by hash with the same calls in `chamfer_and_check()`, which `test_uv_keep_islands` uses. 36 of them needed new seams, and 22 cleared a mark
- **11 deliberate mistakes,** one at a time, 9 of them found at once. Counting the cleared marks as `seams` was found only after the random corners could follow either side.
- **One mistake isn't found:** leaving out the new vertices of only the first corner. The other corners' vertices usually reach the same edges. Leaving out all vertices is found.

## Step 3: the query

Built on 2026-12-31: `ubertopo.complex.chamferCorners` in `dcc/complex_chamfer_corners.h`, with the inputs and outputs of the plan.

### What differs from the plan

- **`vertexKeys`** refuses a vertex where no chamfered edge ends, as the command's `corners` does. An empty list means all corners.
- **`scale` is a limit that can't be reached.** With exactly that the shortest edge would have no length left. The plan says that the edges are long enough for it. The descriptions now say "a little less".
- **A refusal has exactly the command's status and text** under the query's name, also if `canRun` finds it.

### Good to know

- **The query can't be asked after the chamfer,** because the edges are gone.
- **`rerunLast` in TypeScript returns no outputs,** so a tool doesn't see `fellBack` while it drags.
- **The style** arrives in a script as a number, and the command takes that number back. In C++ the value can be passed on as it is.
- [A short guide with an example](../../design/chamfer-commands.md) has these and the other rules for tools.

### Times on large meshes

A throwaway program ran the commands on a closed mesh of triangles in the shape of a ball, in Release with clang-cl. One edge was chamfered.

| Faces | First use of a key | Query, 1 edge | Query, 12 edges | Chamfer, first | Dragging | Dragging with a UV layout |
|---|---|---|---|---|---|---|
| 972 | 1 ms | 0.3 ms | | 4 to 5 ms | 2 to 4 ms | 2 to 6 ms |
| 10,092 | 5 ms | 0.3 ms | | 15 to 17 ms | 7 to 8 ms | 8 to 9 ms |
| 101,568 | 70 to 100 ms | 0.2 to 0.5 ms | 2 to 7 ms | 180 to 220 ms | 47 to 65 ms | 66 to 87 ms |
| 406,272 | 600 to 730 ms | 0.2 to 0.3 ms | 1 to 3 ms | 740 to 900 ms | 210 to 260 ms | 300 to 310 ms |

- **The query doesn't grow with the mesh.**
- **The first command that looks up a key does,** whichever it is. The editor then builds its index of all ids, once, and keeps it up to date afterwards. `find_id()` alone took the same time.
- **After a chamfer and after an undo** the query is as fast as before.
- **A layout costs about 20 ms** for each run with 100,000 faces. Step 4a had measured 7 to 18 ms for the function alone.
- **Two runs of each,** while other programs used the computer, so the numbers are rough. With 972 and 10,092 faces some of the 12 edges were flat and refused, so these two have no value.

### Tests

- **`test_dcc_chamfer_corners`** (0.3 to 0.7 s in Release with clang-cl):
  - 7 bodies: convex and concave edges at one vertex, a corner with several ways, an open box, two boxes that touch, a pyramid, a straight edge with two distances, and a vertex where `FLAT` doesn't fit
  - each option that fits is given back to the command. That makes the same shape, and its segments are exactly the edges between the new vertices
  - the option `choice` is what the command makes by itself
  - each of these calls leaves the mesh, its version, the journal and the history as they were
  - the scale, the edge that limits it, eight refusals compared with those of the command, `vertexKeys`, and all descriptions, also those of fields inside `options`
  - the steps of the example: ask, choose the second way, chamfer, drag
- **19 deliberate mistakes,** one at a time, were all found.

### What wasn't checked

- **`scale` left out** because no edge gets shorter. No body is known where that happens.
- **The example in TypeScript.** Its steps are tested in C++.

## Step 5: documents

- New: [a guide for tools](../../design/chamfer-commands.md), with an example.
- Changed: §15.4 of the [topology API](../../design/core-data-model/07-topology-api.md), [uv.md](../../design/uv.md), the table of tests in [building.md](../../building.md), the status lines of both plans, and the index.
- **`07-topology-api.md` was over the limit of 35 KB long before this,** with 68 KB. It should be split, which is a task of its own.

## What wasn't checked in steps 3 to 5

- Running the new tests under sanitizers, with gcc or with MSVC. gcc 14 compiled both without errors, and without warnings in the new files.
- The `dcc` tests of the procedural graphs, which this stage doesn't change.

## The long tests

- **All passed** on the finished code, in Release with clang-cl (2026-12-31): the 16 parts of the long sweep, and the `--long` versions of `test_ops_chamfer_corner`, `fans`, `style_random`, `style_jumps`, `rim`, `in_line_random`, `lattice` and `csg`.
- **Time:** 53 to 326 s for most of them, with 11 at a time.
- **CI doesn't run them,** because `ci-full.yml` doesn't set `-DUT_WHOLE_SWEEPS=ON`.
