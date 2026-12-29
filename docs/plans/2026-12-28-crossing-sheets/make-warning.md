# make warns about faces that cross

Status: **built** (2026-12-29). This is question 3 of the [plan](../2026-12-28-crossing-sheets.md).

## What it does

- **`ubertopo.complex.make` looks for faces that cross, touch or lie on each other** where they share nothing, and names the first ones in its output `warnings`.
- **The mesh is made all the same,** with the same hash, keys and undo step as before.
- **With the option `crossing` nothing changed:** crossings are allowed or refused, and there is no such warning.
- **Only `make` looks.** It sets the input `findCrossing` of the private command `ubertopo.complex.create`, which is off by default. `box` and `prism` use `create` too, but their arrays can't cross. `newObject` and the procedural graph don't go through this code.

## The warnings

One warning names up to four pairs, by keys that `setCrossing` and other commands take. The text in brackets is the one of the refusals (`crossing_text`).

| Case | Warning |
|---|---|
| Sheets | `FaceIntersection at faces <key> and <key>, <key> and <key> (Two faces cross or touch where they share no edge or vertex. If these sheets are meant to cross, …)` |
| With a solid | The same, with the text for solids. If both kinds come up: `… (<text for sheets>), and at faces <key> and <key> (<text for solids>)` |
| More than four pairs | At the end: `. There are more: ubertopo.complex.validate counts them.` |
| Too large | `The mesh wasn't checked for faces that cross: it has 120000 triangles, and make checks up to 100000. ubertopo.complex.validate checks it.` |
| Outlines with too many corners | `The mesh wasn't checked for faces that cross: its outlines are too long, the longest with 5000 corners at face <key>. ubertopo.complex.validate checks it.` |
| The search gave up | `Only a part of the mesh was checked for faces that cross, as very many triangles lie close together. ubertopo.complex.validate checks all of it.` |
| A faulty outline | `Face <key> and 2 more can't be checked for crossing other faces, as the outline is faulty. ubertopo.complex.validate says how.` |

## Meshes with other faults

- **A face whose outline crosses itself, or with a hole outside,** has no triangles to compare. It is left out and named, and the other faces are compared.
- **Two faces that share an edge and lie on each other there** already have the warning `RadialTie at edge <key>`. Such a pair isn't named again. The advice to allow crossing would be wrong for it, since edits refuse it with the mark too.

## How the search works

- **It is a search of its own** (`topo/first_crossings.h`). `validate` and the editor are unchanged. It shares their parts: the triangles of `TessCache`, `TriangleTree`, and the exact test of two triangles, which alone decides that a pair crosses.
  - `validate_global` couldn't be ended early in a clean way. It also compares loops and builds the regions again, which takes longer than `make`.
- **A quick test in plain doubles comes first** (`topo/triangle_apart.h`). It says "apart" only if that is certain with rounding, and settles nearly every pair of neighbours.
- **It ends at the fifth pair.** Triangles are searched 16,384 at a time, on several threads.
- **It has a budget,** counted in work and not in time: 1,000,000 and 80 for each triangle. The result is the same on every machine and with any number of threads.

## The limits, and why

- **100,000 triangles.** The search takes about the same share of `make` at every size, so the limit is there for the absolute time: 0.1 to 0.2 s at the limit, and at most 0.3 s was allowed.
- **1,000 corners in one face,** and 4,000,000 as the sum of the squares of the corners, over the faces with more than 64. Faces have to be triangulated before they can be compared, and that time can grow with the square of the corners.
  - The worst found is a slanted sawtooth: 0.07 s at 1,000 corners, 0.3 s at 2,000 and 1 s at 4,000. `make` alone took 0.01 s for the last one.
  - A flat sawtooth or a circle of 4,000 corners takes 0.02 s or less. So some meshes are left out that would have been fast, such as a cylinder of more than 1,000 sides.
- **The budget** is for dense meshes in which very many boxes meet and nothing crosses, and for few faces with very many triangles.

## Times

`make` before and after in ms, on a computer with 16 threads that did other work too. Six runs of the program each, in turns (three at 300,000). The best time, and the median in brackets.

| Mesh | Triangles | Before | After |
|---|---|---|---|
| Ground | 1,000 | 3.7 (5.2) | 6.1 (7.6) |
| | 10,000 | 39 (45) | 51 (62) |
| | 98,000 | 508 (594) | 625 (790) |
| | 300,000 | 1607 (1671) | 1674 (1708), not searched |
| Separate boxes | 1,000 | 3.5 (4.5) | 5.6 (7.9) |
| | 10,000 | 31 (48) | 39 (53) |
| | 100,000 | 450 (650) | 606 (745) |
| | 300,000 | 1769 (1830) | 1741 (1799), not searched |
| Separate leaves | 100,000 | 762 (942) | 882 (1087) |
| Leaves that cross a lot | 10,000 | 59 (66) | 71 (75) |
| | 100,000 | 724 (748) | 797 (823) |
| Boxes that meet, nothing crosses | 1,000 | 2.5 (5.4) | 7.5 (14), in part |
| | 10,000 | 45 (52) | 57 (60), in part |
| A prism, two large faces | 4,000 | 8.0 (9.6) | 22 (24) |
| Ten slanted sawtooth faces of 400 corners | 4,000 | 65 (92) | 91 (168), in part |

- **The aim of a fifth isn't always met.** At about 100,000 triangles it is 10 to 35 %, and in small meshes with few large faces the search can take longer than the rest. There it is about 5 to 15 ms, and at worst about 0.1 s for faces with long outlines.
- **Before the trees were built in parts on several threads,** the search added 155 to 173 ms at 100,000 triangles.

## Known limits

- **A mesh can cross without a full answer:** above the limits, and when the budget is used up. The warning says so.
- **Only four pairs are named,** those with the lowest rows, not the worst ones.
- **A solid inside another one** that doesn't touch it is no crossing, and nothing is said.
- **Loose edges** can't come from arrays, and curved faces can't either. The search doesn't handle them.

## Tests

- **`test_first_crossings`:** the pairs against `validate` on 160 random meshes for each of the three coordinate types; the early end, the quick test and the budget by counters; rounding; one pair found by several threads.
- **`test_dcc_make_crossing`:** the texts, hash, undo and redo, the option, faults, the limits.
- **Deliberate mistakes,** put in one at a time and taken out again. All 22 are caught now:
  - In the search: two shared corners taken for a shared edge; no bound for rounding; a plane test that forgets the other side; no budget; one pair too many; ties not left out; no early end; a pair listed twice; one of several trees never asked; faces left out and not named.
  - In `make`: not asking for the search; searching with the option too; `create` always searching; ties not passed on; each of the three limits off by one; short outlines counted towards the third; the advice for sheets and solids swapped; no word of further pairs; no word of an incomplete search; holes not counted as triangles.
  - Four of them were missed at first (shared corners, rounding, a pair twice, holes), and got tests of their own.
