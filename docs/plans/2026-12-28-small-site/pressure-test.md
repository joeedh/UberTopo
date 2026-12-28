# Plan 9: pressure test

Tests draft 1 of [the plan](../2026-12-28-small-site.md), [ops.md](ops.md), [graph.md](graph.md) and [proof.md](proof.md) at commit 9f106f2. Draft 2 has the changes.

- **[run]:** I ran an experiment. **[read]:** I read it in the source. **[not tested]** says what it says.
- The experiments used the author's prototype, built again from its sources, with test programs of my own. Nothing in the library was changed, and none of this code is committed.
- "The site" is the plan's graph with its values. "Hills 2x" are hills twice as high as the plan's.

## The result

- **Nothing blocks the plan.** The central idea, a group that runs once for each row, held in every test, and so did the part that the plan trusted least, the document side in coredcc.
- **Two claims broke** in the form in which they were stated: level ground under buildings (5), after the drive's bed, and plants that keep clear (8). Both have a fix that was run.
- **One claim isn't decided:** the loop check (10) doesn't exist yet.
- **One op was too narrow** for a kept text: `place.joint`.
- **Two faults of the prototype** must not get into the real code: a crash, and equal buildings for rows without a key.

## 1. The claims

| # | Claim | Result | How it was tested |
|---|---|---|---|
| 1 | A group for each row, without changes of grammar, ids or old hashes | **Survived** | [run] Groups at depth 1, 2 and 3, in another group for each row, with `switch`, random ops, `attr.set`, `place.at` and bodies inside. Draw keys and seeds are equal at every depth. Ids differ, as they should. That old hashes stay is the author's test of the kept texts, which I didn't repeat |
| 2 | One changed row makes only its own building | **Survived** | [run] Row changed, added, removed, reordered, with 5 to 1,000 rows. Reordering runs 37 ops and makes no body |
| 3 | A moved joint makes no body | **Survived** | [run] 7 ops of 574, also in a document |
| 4 | Written-out copies need no change in drawing | **Survived** for the mesh | [run] Mesh in the prototype and in a document's block. Picking and cutting: [read] by the author, [not tested] |
| 5 | Ground is exactly level | **Survived** for `terrain.level`, **broke** after `terrain.level_along` | [run] 81 rectangles at 81 angles with spacings of 1, 2 and 5 m, tiny ones, at the tile's edge and corner, two overlapping: 0 m. After a bed beside the building: up to 1.7 m ([finding 1](#1-high-the-drives-bed-takes-the-ground-from-under-a-building-without-a-message)) |
| 6 | Places 15 m apart fit on hills 2x | **Survived** | [run] On hills 3x and 4x: an error that names both rows |
| 7 | The road fits levelled ground | **Survived**, but the plan's evidence was thin | [run] The plan's "three other places" moved the road by 25, 50 and 75 cm. I ran ten other lines, from 10 m nearer to 36 m further away and turned by up to 7 degrees, each on hills 1x and 2x: no error, buildings level |
| 8 | The masks keep plants clear | **Broke** | [run] 7 of 16 other seeds have contacts ([finding 3](#3-high-crowns-reach-into-the-mast-the-lamps-and-the-drive)) |
| 9 | Conversions for `coll` to `row` and values to `column` work, and are never called | **Survived** | [run] The site as a document with coredcc ([part 3](#3-the-document-side)) |
| 10 | The loop check finds every loop | **Not decided** | It isn't written. [run] A loop of two tables can be made, and `read_assembly` reports nothing. Three tables: [not tested] |
| 11 | Mirrored parents and copies, sliders, joints in copies | **Survived** | [run] A slider or a second hinge on a tilted hinge, in plain and mirrored copies: no reports. A mirrored copy equals an original made mirrored within 1e-9 m |
| 12 | The update for an opened gate stays below 50 ms | **Survived** | [run] 16 to 25 ms, without the time that forgedcc needs to draw |

**Claims that the plan makes without listing them**

| Claim | Result |
|---|---|
| A slope is never steeper than stated | **Broke** at 60 m and at hairpins ([finding 2](#2-high-gentle-slopes-end-in-a-cliff)). Between samples it is up to 1.34 times as steep [run] |
| `place.points`: an entry without a key takes its place in the list | **Broke** for the draw key ([finding 6](#6-medium-rows-without-a-key-look-the-same)) |
| An error names the row | **Survived** [run], also nested: `for row 0, for row 0 (key "a")`. Two exceptions are in findings 5 and 9 |
| Results don't depend on threads or the cache | **Survived** [run]: 1, 4 and 8 threads that each run the graph, no cache, 8 MB and the default |
| Two rows with the same key are refused | **Survived** [run] |
| Values at the limit are allowed, and beyond it an error | **Survived** [run]. 0.3 is accepted with a limit of 0.3, and 0.30000001 isn't |
| A parent that is moved or turned afterwards is reported | **Survived** [run] |

## 2. Findings

### 1. High: the drive's bed takes the ground from under a building, without a message

- **What is wrong:** `terrain.level_along` runs after `terrain.level` and doesn't know the buildings. The plan only expects "a few millimetres" where the bed crosses a place.
- **Example** [run]: a bed 5 m wide on hills 2x, and a building beside it. The table has the largest error of the ground inside the building:

  | From the bed's middle line to the wall | Ground inside is off by |
  |---|---|
  | 5 m | 1.08 m |
  | 7 to 8 m | 1.72 m |
  | 10 m | 0.13 m |
  | 12 m | 1.3 mm |
  | 15 m | 0 |

- **Change:** the op also gets the level places (`keep`, `keep_widths`, `keep_depths`). Their samples and those of the bed are fixed. All others move as little as the slope allows. Two fixed samples that contradict each other are an error that names the place.
- **Tried** [run]: places stay level to the last bit, or the error comes. In the site it costs 8.7 ms instead of 5.5, and works on hills 1x and 2x.

### 2. High: gentle slopes end in a cliff

- **What is wrong:** both ops stop looking at 60 m. The plan says "a sample may lie at most `slope` × distance above or below", without an end.
- **Example** [run]: a slope of 0.1 on high hills. At 60 m from the building the ground jumps with a slope of 20, and the cut there is 40 m deep. The bed of a drive does the same with a slope of 8.9.
- **Also** [run]: a bed with a hairpin on a hillside has slopes of 1.4 to 5.9 between its two arms, with a limit of 1 and without an error. A slope of 0 gives a cliff, and a negative width is accepted.
- **Change:** the distance follows from the greatest difference of heights divided by the slope. A bed that contradicts itself is an error. Slopes, widths and depths have to be above 0.

### 3. High: crowns reach into the mast, the lamps and the drive

- **What is wrong:** the masks compare the distance of the **trunk** with a fixed number. A crown has a radius of up to about 3 m. The mast is in no mask, and trees aren't kept away from lamps.
- **Measured** [run] from the drawn leaves, for the plan's seed and 16 others:

  | | Draft 1 | Draft 2 |
  |---|---|---|
  | Forests with contacts | 7 of 16 | 0 of 16 |
  | Crown over the mast, seen from above | 5, at worst by 1.85 m | 0 |
  | Crown over the drive | 2, by 0.46 m | 0 |
  | Crown over a lamp's arm | 2, by 0.45 m | 0 |
  | Plants, on average | 425 | 422 |

  The plan's own seed has no contacts, so its pictures couldn't show this.
- **Change:** `d8` keeps the radius that it calculates for the spacing in a column `crown`, and `d10` subtracts it from each distance. There are two more masks for the mast and one for trees and lamps. All with ops that exist.

### 4. High: `place.joint` has one limit and one gap for a whole table

- **What is wrong:** `least`, `most` and `offset` are single numbers. `place.mate` already has a column `offsets` beside its `offset`. After this plan the op is in a kept text and can't get inputs (PD-017).
- **Example:** a table of 20 doors, of which some open to 90 degrees and some to 180, needs two nodes and two tables. `merge` is put off, so the two can't become one again.
- **Change:** three optional columns, `offsets`, `leasts` and `mosts`. `least` above `most` is an error of its own. Today it says "only 0.3 to 0 are possible".

### 5. Medium: a crash when a table is empty

- **Example** [run]: a group that runs for each row gets a table without rows. Its output goes into an `attr.set` whose table has rows. The op fails, and the search for the origin of its input looks into the first run of the group, which doesn't exist: a segmentation fault.
- **With rows,** the message names a node inside row 0 (`input values is from d1/4 (instance 20/4)`), although all rows are concerned.
- **Change:** the origin is the group node.

### 6. Medium: rows without a key look the same

- **Example** [run]: two entries of `place.points` without a key get different ids, but the same draw key. `row.seed` gives both the same seed, so two buildings have the same windows.
- **Change:** the place in the list goes into the draw key as well, as the plan already says. F2 checks it.

### 7. Medium: the fence stands in the gate posts

- **Example:** the fence's line ends at (8, -10) and (16, -10), where the gate posts stand. Its first and last post are inside them [run]. F10 forbids this, and forbids the fence's posts in the fence's sheet, so the site would have failed its own check.
- **Change:** the line ends 16 cm from the middle of the gate post, which leaves 2 cm between the two posts [run]. F10 lists what is allowed.

### 8. Medium: the limit of 65,536 rows means nothing

- **Measured** [run], simple buildings, each different:

  | Rows | First run | Nothing or one row changed | Memory |
  |---|---|---|---|
  | 100 | 0.43 s | 18 to 20 ms | |
  | 300 | 1.3 s | 65 to 70 ms | 110 MB |
  | 1,000 | 4.1 s | 189 to 233 ms | 356 MB |

- Each row takes 222 steps of 2,000,000, so about 9,000 rows are possible. The limit of 2 GB is reached at about 5,600 rows.
- **The cache is the first limit.** If the results don't fit into it, a second run finds nothing (tried with 8 MB for 110 MB). With 512 MB that begins at about 1,400 different buildings.
- **Change:** no limit of its own. The guide names 1,000 rows, and there is a time limit for an unchanged table.

### 9. Low: smaller things

- **The drawn ground isn't the calculated one** [run]. At the lamp at (-23, 15) they differ by 0.22 m, on hills 2x by 0.26 m, because the body has flat triangles where level ground bends. The gap under the fence is between -0.07 and 0.19 m, with 0.05 planned. Nothing floats, because everything reaches 0.4 m down. F11 now measures to the drawn ground.
- **Messages of `terrain.level`** name rows by number and id (`row 1 (id edfe33b0…) is too close to row 2`). They should have the key, "store".
- **`place.mate` and `place.at`** don't take the joint's columns out in the prototype. The plan says that they do. Stage 3 tests it.
- **Feedback** has to be refused in groups inside the group as well. The prototype has no check at all.

## 3. The document side

A test program with coredcc, UberTopo's kit, the prototype's ops and the conversions. It made the whole site as a document [run].

| Tried | Result |
|---|---|
| `coll` linked to `row`, and the group's `proto` to `values` of `attr.set` | Works. The text from the document is the text that went in, and only the hash of the heights differs, because the test made its own hills |
| Link removed | `d5/28: input 1 needs a value` |
| Another table linked | Works |
| Undo, redo, undo | The same text again |
| Saved and loaded | The same text, and the file is the same when it is saved again |
| Conversions called | Never |
| A bool linked to a column where there is no such group | The editor allows it, as the plan expects. The check says `d1/118: input flags is a column and is linked to a bool` |
| A bool linked to a table | The editor refuses it |

**Updates of the blocks,** with all five outputs shown, are in [proof.md](proof.md#updates-of-a-documents-block): 16 to 25 ms for the gate or the camera, 174 to 191 ms for a moved building, 48 ms for its undo.

Not compared: the hashes of the results from the document and from the text. F14 does that.

## 4. The design as a whole

- **Is there something simpler?** I found nothing for the main decisions.
  - Three group nodes instead of a group for each row work today, but then a list of buildings can't be an input.
  - `terrain.level` and `terrain.level_along` can't be one op, because the drive's line is laid on the ground that the first one makes.
  - `row.whole` and `row.text` had no user. They are dropped, and can come later without changing anything.
- **What was promised and is put off:**
  - Joint values for each copy of an assembly. Plan 4 says "each copy can have its own joint values". This is question 2, which now says so.
  - Buildings with any outline from a table (PD-023 speaks of a collection of footprints). A row has no list of corners. Draft 1 didn't mention it, and it is now part of question 3.
- **Ops that may be too narrow later:** only `place.joint`, which is changed. What `assembly.place` refuses, such as a size, can be allowed later without breaking an old graph.
- **Stages:** the document side was stage 5 because it was the least certain. It is a few lines, so it moves to stage 1, and the risk ends there. Stage 2 has grown, and the plan says how to split it.
- **Limits for times:** the update of the blocks was a guess and is measured now, so its limits are tighter (100 ms instead of 150). An unchanged table of buildings had no limit, and has one now.

## 5. What nobody has tested

- The loop check, the refusal of feedback, and joints that are taken out by `place.mate` and `place.at`: none of this is written.
- `offsets`, `leasts` and `mosts` of `place.joint`.
- Picking and cutting a gate leaf or a copied lamp in a document, and everything in forgedcc itself, with the time to draw.
- Other compilers. Everything ran with clang-cl.
- The whole compound turned by 30 degrees, and the site with 0, 1 or 12 buildings.
- The distances of crowns are measured from above. A crown that is high over a lamp counts as a contact, so the numbers are on the safe side.
