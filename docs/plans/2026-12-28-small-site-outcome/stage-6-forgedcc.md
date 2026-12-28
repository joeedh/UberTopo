# Stage 6: the site in forgedcc

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28 in forgedcc, on its branch `procedural-small-site`, against UberTopo `5a1c3e7`.

**In short:** forgedcc shows, picks, cuts and edits the whole site, and its C++ needed no change. An edit of the gate is drawn after 24 to 28 ms of updating and 28 to 69 ms for a frame.

## What was built

- **A test,** `tests/node/site.test.ts`, with seven cases on one document. It makes the site from `small_site.graph.txt` and its values, as a script would. The document has six
  objects, which all show the same graph.
- **A test through the headless mode,** in `tests/node/headless/generated.ts`. It makes a small graph of lamps and edits its lists with single requests, as an agent would.
- **Pictures and times** by hand: `tests/node/pictures/site.ts`.
- **Guides:** how to edit a graph's lists, and that an error names the row. The MCP server's `guide` has a new topic `procedural`. Before, it said nothing about graphs.
- **A temporary pin:** forgedcc's gitlink points to `5a1c3e7`, which is on this plan's branch. It has to move to UberTopo's master after the merge.

## What it proves

| Case | Result |
|---|---|
| The parts are there | 104 in the compound, 12 of the lamps, 12 of the masts, which makes 128. Also 419 trees and 19 shrubs. Only the trees are drawn as copies |
| The gate goes from 60 to 15 degrees | 4 nodes run and one block changes. Each pixel of a leaf lies on that leaf, within 3.5 cm of its middle plane. No pixel without a leaf shows another face or depth |
| One of four cameras turns by 200 degrees | Only the picture of that mast changes. In each picture the camera is where its pan and tilt put it, within 6 cm |
| Clicks | Two leaves, six lamps and four cameras are 12 different parts. The click and the picture name the same face. A leaf keeps its key when the gate moves |
| A cut through the office and the ground | The ground's cut face is filled in the picture, and its area is that of its pixels within 0.5%. It ends level under the office, and the rooms above are open |
| A level cut through the poles | The areas of 4 masts and 6 lamps are those of polygons with 12 sides, within 10 cm² |
| Undo | After the gate, the camera and four mistakes the picture is the same in every pixel |
| Lists | A new lamp and another pose are one undo step. The other lamps keep their keys, also if the new row is the first |
| Mistakes | The message reaches scripts, renders, the summary and single requests, and names the row, for example `(for row 1 (key "store"))` or `in the copy "north_east"` |

The seven cases take 6 to 7 s on WARP, which draws on the CPU.

## Times

RelWithDebInfo, clang-cl, NVIDIA RTX 5050 Laptop, 1800 × 1200 pixels, one sample per pixel. Each number is the middle of five edits, and the range is that of four runs of the program.
Other programs ran on the machine too.

| | Graph | Meshes of the blocks | Whole update | Stage 5, without drawing | The frame after it |
|---|---|---|---|---|---|
| A new document | 196 to 209 ms | 33 to 36 ms | 235 to 254 ms | 232 ms | 65 to 76 ms |
| Gate opened by one degree | 18 to 20 ms | 4 to 5 ms | 24 to 28 ms | 19 to 22 ms | 28 to 69 ms |
| A camera turned | 16 to 21 ms | 2 ms | 22 to 27 ms | 19 to 22 ms | 28 to 65 ms |
| The store moved by 0.5 m | 134 to 146 ms | 31 to 34 ms | 169 to 179 ms | 163 ms | 57 to 73 ms |
| Nothing changed | – | – | 0.1 ms | – | 46 to 67 ms |

- **"Graph"** is the sum for all six blocks. Each block runs the graph, and almost everything comes from its cache the second to sixth time. That is most of the time after a small edit.
- **"The whole update"** also has 2 to 8 ms for reading the graph from the document.
- **An edit adds almost nothing to a frame:** preparing the scene takes 0.6 to 5 ms. The frame's own time varies as much without an edit.
- **The first picture of a process:** 0.26 to 0.44 s to make the document, 0.23 to 0.31 s to update it and 1.8 to 2.1 s to draw it. About 1.6 s of the drawing were for starting the
  graphics card where that was measured. The shaders came from the disk cache.
- **One run needed 31 s to start the graphics card.** The other three took under 2 s, also the one right after it. The cause isn't known.
- **A picture for people** with 64 samples and bounced light takes 3 to 5 s, and bounced light is about three quarters of that.

## Gaps

**Closed here,** because they were small:

- No guide said how to add or change a row of a graph's list. It works: a path such as `….params.points[1].x`, and `core.list.insert`, `remove` and `move`.
- A model that uses the MCP server had no guide to procedural graphs.

**Left open:**

- **A script can't get from a clicked lamp or camera to its row in the table.** The column `copy_of` knows it, but `GeneratedFace` has no member for it. Today a script compares the
  hit's point with the places in the list, which the test does too. **I recommend** a member in UberTopo's `GeneratedFace` that gives the key of the row, such as `l1`.
- **One mistake hides the whole site,** also the ground and the trees, because all blocks show one graph. The message is good, but the user sees an empty picture. **I recommend** to
  decide this in UberTopo: a failed block could keep showing its last good output, marked as out of date.

## What differs from the plan

- The masts have an object of their own, as in stage 5.
- The test compares faces and depths after the gate has moved, and not colors, because the leaves' shadows move too.

## Faults put in on purpose

Each was put into a copy of the test, which was then deleted.

| Fault | Found by |
|---|---|
| A place moves together with the gate | The gate's case |
| The cameras' offset to the other side | The camera's case and the clicks |
| The gate expected at 61 instead of 60 degrees | The gate's case |
| A mast's pole expected 1 mm thicker | The level cut |

## What wasn't checked

- **Tests that ran:** `procedural`, `bodies`, `stand` and `site` (28 cases), `headless` (96) and `mcp` (60). All passed, with clang-cl in RelWithDebInfo.
- **Not run:** forgedcc's C++ tests, the plugin tests, MSVC and Debug, and UberTopo's own tests on this commit. CI has them, and its result wasn't looked at.
- **The road inside the compound,** the question of stage 5, wasn't tried in forgedcc.
- **Saving and loading** the site as a file. Stage 7 has the kept text.

## Pictures

In `C:/dev/artifacts/`, drawn by forgedcc with sun shadows, ambient occlusion and bounced light. Each is called `plan9-forgedcc-NAME_forgedcc_procedural_2026-12-28.png`.

- `site`: all of it, at an angle from the south-east.
- `gate`: from the drive. The leaves stand free of the posts, the drive and the ground.
- `masts`: the four cameras in the order of the map, all seen from the south. Each looks in its own direction, towards the inside of the compound.
