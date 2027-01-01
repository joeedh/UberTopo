# Plan: implicit surfaces in graphs, commands and documents

Status: **draft 4,** corrected after a [review](#reviews). The first two drafts planned a command-line program. The owner wanted graph nodes and commands instead, so most of it is new since then. **Built:** the node, the commands and the report ([outcome](#outcome-of-the-first-pull-request)), and partial results of implicit models ([outcome](#outcome-of-the-second-pull-request)).

After this plan, a language model in forgedcc can make an implicit model in a document, read what the build says, cut sections, measure, and see what went wrong. It is stage 5 of the
[design](../design/implicit-surfaces.md), and the node that stage 4 left open.

## What the owner said

- "you can't just integrate into ubertopo's procedural graph system?"
- "there could be both a command api and procedural graph nodes for it?"
- On analysis for ordinary meshes, a scene object, undo and the search tree: an agent [looked into it](../research/implicit-scene-objects.md). The owner answered "yes" to a new plan with these recommendations:
  - one way of measuring for every solid object
  - no new block type: `ubertopo.Generated` shows the model
  - an undo step holds the text, never the mesh
  - the scene's search tree holds the triangles
  - the document may stand still during a build
  - hand edits only in a copy
- On errors: "hrm apparently there are arguments to support returning a partial result on error, since sometimes agents have an easier time identifying causes of errors by visually inspecting a partial mesh.
  let's make an option for that, it should be exposed in the typescript layer but be off by default. it will control whether partial results are returned for both normal and implicit meshes, you will create
  the option, modify the original rule but you'll add support for non-implicit meshes last (unless it's easier to do both at once)."

## Overview

| | Graph node | Command | New here |
|---|---|---|---|
| Make a model | `body.implicit` | `ubertopo.implicit.new`, `ubertopo.implicit.set` | yes |
| Read its report | output `report` | member `texts` of the block | yes |
| Show a partial result after an error | no | member `partialResults` of the block | yes |
| Section, size, volume | no | `ubertopo.object.section`, `ubertopo.object.measure` | yes |
| Thickness, clearance | no | the existing ones also take generated objects | partly |
| Copy to edit by hand | no | `ubertopo.generated.toComplex` | yes |
| Pictures, filled cuts | no | forgedcc has them | no |

- **The work is in plain functions.** Nodes and commands only check inputs and call them (DEC-027).
- **Report and section aren't nodes,** because nothing in a graph needs their text.

## Step 1: the node

`body.implicit` in `shape/implicit/implicit_ops.cc`:

- **Inputs and parameters:** the program's text, the unit, the two corners of its space, and the smallest detail. The cell is a third of the detail.
- **Outputs:** `body`, and `report`, a string.
- **The ids come from the graph.** A run refuses ids that an op made itself, and `body_of_mesh()` does that today. So it gets a function that gives each id, `OpCall::make_id()` in a graph.
- **The report** has what only the build knows: size in the program's unit, parts with material and extent, small places that the mesh left out, dropped pieces, guessed names, and whether the model is cut
  off at its space.
- **Errors** are the reader's or the mesher's sentence, with line or place.
- **It promises the same bits everywhere** (`OpTier::Exact`). The mesher's tests already compare checksums between compilers.

**Time.** One run each on a computer that was fully busy with other work, so these are high. The body takes longer than the meshing:

| Triangles | Mesher, 4 threads | Body | Whole run |
|---|---|---|---|
| 43,000 | 0.3 s | 0.5 s | 0.8 to 0.9 s |
| 112,000 | 0.8 s | 1.7 s | 2.4 to 2.7 s |
| 158,000 | 1.0 s | 2.3 s | 3.6 to 4.0 s |
| 256,000 | 1.6 s | 3.7 s | 4.9 to 7.3 s |

- On a quieter computer the largest body took 1.1 s.
- The same run again takes under 1 ms, from the cache.
- So step 1 includes a look at what `build_body()` does with its time. Target, not a limit: the body takes no longer than the mesher.

## Step 2: in a document

- **The block keeps texts.** `Generators` today drops every output that can't be drawn. Now the block `ubertopo.Generated` also gets a list member `texts`, with the name and value of each output that is a
  string or a number. This serves every graph.
- **`ubertopo.implicit.new`:** name, text, unit, space, detail and place. It makes the graph with one node, the block and the object, in one undo step.
- **`ubertopo.implicit.set`:** an object, and whatever changes. One undo step.
  - It reads the text before it changes anything, which takes 1 to 5 ms. An error is refused with its line, and the old model stays.
  - It refuses a graph that has more than the one node, and says that the graph has to be edited itself.
- **Neither command meshes.** The host runs graphs before it draws, as today. So changing a setting of the last command, or replaying a record, doesn't build each time.
- **`ubertopo.generated.toComplex`** makes an ordinary complex with an object next to it, for edits by hand. It no longer follows the program, and the message says so.
- **A graph that failed isn't run again without a reason.**
  - Today it runs again whenever blocks are made, deleted, renamed or linked. The code assumes that this costs little, because the cache has all results up to the error. But failures aren't in the cache, so a failed
    model would be meshed again each time. That took 0.9 s in a test, and 11 s with a partial result.
  - So `Generators` keeps the results of a failed run as long as the graph's texts, the ops and the option stay the same. Only the place of the error is looked up again.
- **Undo** needs nothing new: the step holds the old and new text and settings. The mesh comes from the cache, whose 512 MB hold about 6 versions of the largest model above and 35 of the smallest. Otherwise it
  is built again.

## Step 3: partial results after an error

**The option** is a member `partialResults` of `ubertopo.Generated`, off by default.

- **In TypeScript:** `dcc/ts/generated.ts` gets `setPartialResults(ctx, block, on)`. `ubertopo.implicit.new` and `ubertopo.implicit.set` take it too.
- **Why in the block and not a setting of the host:** one object can have it alone, and the same document still always gives the same picture. That was the reason for the old rule (PD-033). The price: it is saved,
  and switching it is an undo step.
- **Switching it brings the block up to date.** So it belongs to what `generated_state()` compares, and to the key under which two blocks share a run.
- **A member `partialAvailable`** says whether the option would show something for the present error. The error's text stays as it is.

**What doesn't change, even with the option on:**

- The block's state stays `Failed`, with its error. forgedcc goes on warning.
- **No other node gets a partial result.** It isn't a `body`, and it isn't in the cache as a value.
- Commands that measure, and `toComplex`, refuse it. A volume of half a model would be believed.

**How it gets to the block,** built once for all kinds of meshes:

1. `OpCall::wants_partial()` tells an op whether anyone asked, so that it does no extra work otherwise.
2. `OpCall::fail()` takes an optional `PartialMesh`: triangles with the names of their parts and materials, the faulty triangles, and one sentence that says what is shown.
3. `RunResult` has it next to the error.
4. `Generators` makes a `PlacedMesh` of it that has triangles but no placements, because those need a body. It has a hash of its own, so that renderers see the change.
   - A click on it finds the object but no face. A cut view doesn't fill it, as it can be open.
   - The sentence goes to `warnings`.
5. Faulty triangles have a material of their own, so that they stand out. Its name is settled with forgedcc.

- **The place:** the mesh is shown as the failed node made it, without the moves and copies that later nodes would add. The sentence says so.
- **A block that shows all outputs** shows only the partial result of its first error.

**What implicit models show:**

| Error | Shown |
|---|---|
| The mesh can't be repaired, or solids and hollows don't alternate | The mesh as it was then. The mesher has it and deletes it today. Its faults are searched once more, to mark their triangles |
| The body refuses the finished mesh | That mesh, with the faces that the body names |
| Too many triangles | The model with the larger cell that the error proposes. This is a second run, which can take longer than the first, and can fail |
| The program gives no number somewhere | The model with those places counted as empty. Also a second run |
| Anything else: a text that can't be read, no surface, nothing left after small pieces were dropped, a space that is too large | Nothing, only the message |

**Ordinary meshes come last,** as step 6.

**The changed rule.** This text went into [the decisions](../procedural-decisions/from-pd-050.md#pd-059-a-block-can-show-the-partial-result-of-an-output-that-failed-2026-12-31) as PD-059 with the code, under the next free number, with the owner's words above. PD-033 and PD-044 get a line that points to it. The file is
close to 35 KB, so it has to be split in the same change.

> - **Decided:** a block can ask for the partial result of an output that failed. Off by default. Without it, an output that fails shows nothing, as before (PD-044).
> - **Still holds:** the last good output isn't kept, the block stays `Failed`, and the same document always gives the same picture, because the option is saved in the block.
> - **Order:** implicit surfaces first, ordinary meshes last.

## Step 4: sections and measurements for every solid object

`topo/query/section.h` and `topo/query/measure.h`, over `SurfaceSet` and `Placement`, like `clearance()`. The commands take an object that shows a complex or a generated body.

**Section:** an axis of the world and a place.

- **Each vertex is above or below the plane, never in it.** One that lies exactly in it counts as above. So each triangle that is cut gives one piece of outline, and the outlines of a closed surface always
  close, whatever the rounding does.
  - The side is calculated once for each position, and the triangles of neighboring faces are matched by edge, because points are stored for each face.
  - Where two solids touch along an edge, the outline could go on in two ways. There the pieces are paired in the order of the faces around the edge.
  - Checked on the 12 models of the trial with 24 planes each, all through vertices and many along flat faces, and again with the models turned and 1 km away. Every outline closed. These are all simple closed surfaces. Touching solids and curved faces haven't been tried.
- **At a flat face** the two ways to count differ: in 51 of the 288 planes by more than a cell's area. Then the one with the larger area is taken, and the answer says on which side it is.
- **For each region:** extent, area, middle, holes with their extent and area, and the names of its faces.
- **Two distances:** the least gap between regions, and the least wall between a hole and the outline around it or another hole, each with its place. These show the one target that the
  [trial](2026-12-31-implicit-language-trial.md) really missed: antlers 0.019 m apart instead of 0.055.
- **At most 20 regions are listed,** the largest first, and then how many were left out.
- **An open surface** is refused, as it has no inside.
- An object with several bodies gives a section for each.

**Measure:** size, volume, area, center of mass, pieces, hollows, through-holes, and thin places.

- **Through-holes:** their number for each piece, which is exact, and the narrowest way around one, which exposes burrs. The second is tried in Python first and left out if it misses its limit.
- **Thin places:** rays straight inwards. The least thickness that holds over a connected patch, between faces opposed to within 30°. So a wall that tapers by more than that is never reported. With 60°, sharp
  ridges looked thin in 5 of the 12 models, and with 30° in none.

**Generated objects in `ubertopo.complex.thickness` and `ubertopo.complex.clearance`:** at first only those with one body. Others are refused with their number of bodies.

**How sure a number is:**

- Every answer says that it is measured on the triangles. For an implicit model, they differ from the program by up to about a cell.
- The node's report gives the cell in metres, and says that gaps, walls and regions below 1.5 cells are uncertain.
- A body can't state such an error itself for now. The gap that `clearance()` uses is a proven bound, and an estimate there would make its answers wrong.

## Changes in forgedcc

Three small pull requests, each after one here. Without them it works only from scripts that know the members and call `updateGenerated`.

1. After step 2: the summary of a document shows `texts`, so that a language model finds the report.
2. After step 3: a failed block that shows a partial result is no longer reported as "isn't drawn". The warning has the sentence, and the summary has `partialResults` and `partialAvailable`.
3. After step 4: it runs changed graphs before the new commands, as it does before `ubertopo.generated.overlaps`.

## Step 5: `measure` in programs

```
measure('gap under the arch', bottom - ground)      # a number that the program calculates
measure('water', volume(water))                     # any distance, also one that isn't part of the model
measure('crown from above', cover(crown))           # the area that it hides from above
measure('gap', clearance('left', 'right'))          # two parts by name
measure('wall', thickness('bowl'), i)               # with a number, as `part` has it
```

- **It adds a line to the report** and doesn't change the shape.
- **`volume`, `cover`, `clearance` and `thickness` may only stand directly as the second argument of `measure`.** The reader checks this in the text. So `volume(w) / 1000` is refused with a message that says so.
- **In loops and helpers** each call prints its own line. At most 50 calls are allowed, and at most 8 with `volume` or `cover`.
- **`volume` and `cover` mesh the distance that they get.** Each should cost about half a run of the mesher, which isn't measured. Each can fail for its own reasons, and then its line has the reason in place of the
  number. If the shape is cut off at the border of the space, the line says so.
- **`clearance` and `thickness` mean all parts with that name.**
- **It gets a file of its own,** because the reader's three files have 35 to 39 KB and the limit is 40.

## Step 6: partial results of ordinary meshes

- **A node that fails with faces in hand** gives them, with the faulty ones marked: `body.finish` and the other makers of bodies, where `BodyFault` already names the faces. Curved faces are shown by flat ones.
- **Any other node that fails** shows its inputs that can be drawn, which are the last stage that worked. The sentence says so: "shown is what went into `body.realize`".
- **Commands on complexes** don't need it: one that refuses leaves the old mesh in place.

## Limits

| | Limit |
|---|---|
| L1. The node | 24 programs of the experiment and 12 of the trial, run by a graph, give the same bodies as `make_implicit_body()` but for ids, and pass `check_body()`. Equal in all compilers in CI |
| L2. Edits | A change in one place keeps the ids elsewhere. Undo after `set` gives the old block, with no build if the cache has it |
| L3. Option off | No picture, error text or hash differs from today, in all existing tests of generated blocks |
| L4. Option on | Each error in the table of step 3 gives a picture, made by a program that causes it. State, error and refusals as described. No partial result in the cache or in another node. The picture has at least 1,000 pixels of the model, and the marked fault is in view |
| L5. Sections | 15 planes through each of 22 models on five grids, and turned ones: all closed. Area within 0.1 cells times the outline of the program's own. Every difference in the regions is explained. Sampled ones under 5 pixels are counted, and those that recur at the same place are looked at |
| L6. Sections of ordinary meshes | Boxes, solids that touch in a face, an edge or a point, bodies with curved faces, and houses from existing graphs: all closed, and volume from 200 sections within 1 % of `face_volume.h` |
| L7. Measure | Ball, torus, tube and hollow ball within 2 % of the formula. Same numbers as a separate calculation in Python from the same triangles, to 1e-9 |
| L8. Thin places | Within 10 % or a fifth of a cell for plates, tubes and bowls of 2 to 10 cells. No ridge of wedges from 35° to 75° and none in the 12 programs is called thin |
| L9. Narrowest way around a hole | Within 20 % for round holes 2 to 20 cells wide, alone and five to a plate. A burr under two cells is always found |
| L10. Time | A section at most 0.1 s and `measure` at most 1.5 s for 256,000 triangles, without the preparation that the block keeps. The first call is reported separately |
| L11. `volume` and `cover` | Within 2 % of the formula. Each at most half the time of the mesher |
| L12. After an error | An edit that doesn't concern the graph calls no op, with the option on or off |

- If L8 or L9 fails, that line is left out, and the rest goes on.
- If another one fails, the owner decides with the numbers.

## Tests

- **Without coredcc:** the node, partial results in a run, sections and measurements.
- **`tests/dcc/`:** the commands, undo and redo, saving and loading, and the option.
- **TypeScript:** forgedcc's tests run UberTopo's modules, so the test of `setPartialResults` goes there.
- **Labels:** tests that run the mesher are slow under sanitizers and then get `san_slow`. The sweep for L5 takes 4 to 16 minutes, is `long`, and runs a sample by default.

## Order of the work

| Pull request | Contents |
|---|---|
| 1 | Steps 1 and 2 without `toComplex` |
| 2 | Step 3, with the new rule |
| 3 | Step 4, and `toComplex` |
| 4 | Step 5 |
| 5 | Step 6 |
| in forgedcc | One each after 1, 2 and 3 |

## Outcome of the first pull request

Steps 1 and 2 without `toComplex`.

- **L1:** holds. The 22 programs of the experiment that are saved with their settings, and the 12 of the trial, give the same triangles, names, materials and spaces as `make_implicit_body()`, and pass
  `check_body()`. Equal bits in all compilers are up to CI.
- **L2:** holds. After a change of one of two balls, all faces of the other one keep their ids. The same text again, and an undo after `set`, call no op.
- **L12, without the option:** holds. Two existing tests counted the runs that are now saved, and were adapted. An error still names the right graph and group after a rename, or if a node uses another group with
  the same text.
- **Time:** the target is missed. The body takes 1.2 to 1.5 times as long as the mesher (Release, 4 threads, one run each):

  | Triangles | Mesher | Body |
  |---|---|---|
  | 8,000 | 0.06 s | 0.06 s |
  | 113,000 | 0.64 s | 0.9 s |
  | 224,000 | 1.8 s | 2.1 s |

  - No single step is slow. Of 2.0 s for 224,000 triangles, 0.9 s go into `Builder::build()`, 0.75 s into `freeze()`, 0.17 s into `build_regions()` and 0.2 s into ids and lists.
  - All of this is shared by every body. Its rows are sorted by ids, which are random, so most of the time is probably spent waiting for memory. I haven't measured that.
  - In `freeze()`, sorting the vertices, edges and faces (0.25 s) and moving the columns (0.38 s) could each run on several threads, since the parts don't depend on each other. That would help every
    large body, and needs a pull request of its own.
- **Changed while building:**
  - The report gives the unit after every extent.
  - Texts are listed in the order of the graph's outputs. Numbers are in the same list.
  - The error in a block starts with the graph and the node, as for every other op, and doesn't name the op.

## Outcome of the second pull request

Step 3 for implicit models. [How it works in a block](../design/procedural-generated-block.md#partial-results), and [what each error shows](../design/implicit-surfaces.md#after-an-error).

- **L3:** holds. All checks in the existing tests of generated blocks pass unchanged, and a file doesn't mention the option while it is off.
- **L4:** holds for the errors that a program can cause: a mesh that can't be repaired, too many triangles, and no number somewhere. I drew the three meshes with a small program of my own, on 600 by 600 pixels. Each has at least
  189,000 pixels of the model. The first and the third have marked triangles, with at least 57,000 pixels. Nothing was drawn in forgedcc yet.
  - **The program that can't be repaired** has waves that are finer than the cells.
  - **No program is known** that puts a solid into a solid or a hollow into a hollow, or whose finished mesh is refused by the body. Tests make these faults by hand.
- **L12:** holds with the option on and off. Two blocks that show the same graph with different settings don't make each other run again. Switching the option on runs the failed graph once.
- **Changed while building:**
  - The faults aren't searched again after the mesher has given up. It marks them at that moment.
  - The triangles around a fault are marked too, because a triangle without an area can't be seen.
  - The option is written to a file only if it is on.
  - A rectangle selection asks an object for its elements, and selects it only if there is one. A partial result gives one face with the number -1.
- **For forgedcc:** marked triangles have the material `fault`. The name can still change. Without a colour for it, they look like any other unknown material.
- **Time:** the unrepairable waves, with 24,000 triangles, took 14 s for one run without the option while the machine was busy with a build. So the mesher can be slow to give up. That was so before this change.

## What this plan doesn't do

- Building in the background, or stopping a build.
- A search tree of the program itself. It takes 0.01 to 0.09 s to make, so it would suit a quick preview. It can be added without a change to coredcc.
- Numbers from the graph in the program's text, so that one program makes many trees. This is the next useful step.
- Sections at an angle to the world's axes. The function can do them, but the command doesn't offer them yet.
- A program for agents without forgedcc, and pictures of its own.
- A test with language models, which costs money.

## Reviews

**Draft 1** planned sections, a report, pictures and `measure` with a command-line program. Of its review, this still holds: one search for loops doesn't find the size of holes, an angle of 60° calls ridges thin, `measure`
needed rules for loops and arithmetic, flat faces need a rule, and tests with the mesher are slow under sanitizers.

**Draft 3** was reviewed by another agent that hadn't seen the discussion. I checked 1, 2 and 4 in the code.

1. **A failed model is meshed again after unrelated edits.** → Results of failed runs are kept, in step 2. Limit L12.
2. **forgedcc needs changes for the report and the partial results too.** → Three small pull requests.
3. **Triangles without a body had no way into the block.** → A mesh without placements, with its own hash.
4. **Switching the option went unnoticed.** → It counts for the block's state and for shared runs.
5. **Three rows of the table had no mesh at that moment.** → Second runs, or only the message.
6. **The op couldn't know whether anyone wants a partial result.** → `OpCall::wants_partial()`.
7. **The partial mesh isn't where the finished one would be.** → The sentence says so.
8. **Outlines aren't unique where solids touch.** → A rule, and a test.
9. **An estimated error in a body would falsify `clearance`.** → Only the report has it.
10. **The hint in the error's text contradicted L3.** → A member of its own.

It didn't check anything in a running document, the steps 5 and 6 in detail, or a program that really causes a mesh that can't be repaired. Such a program has to be found for L4. Otherwise a test makes the fault itself.

**Measurements:** the [scripts](2026-12-31-implicit-report-data/README.md) are saved.
