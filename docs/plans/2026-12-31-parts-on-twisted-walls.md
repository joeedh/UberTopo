# Parts on twisted walls

- **Status:** approved by the owner on 2026-12-31. Built the same day (UberTopo#103, forgedcc#186): see [Outcome](#outcome).
- **Question:** after `shape.twist` and `place.twist` with the same values, why do placed windows, balconies and lamps stand beside the wall or inside it, and what should be done?
- **Before:** [the plan of the twist](2026-12-29-graph-bending.md), [place.twist](2026-12-29-graph-bending/stage-5-places.md), and [the guide](../design/procedural-buildings.md#parts-that-follow-a-twist-or-a-bend), which already names the limit.

## Recommendation

- **Improve the guide, and build nothing.** No op changes, and no saved graph changes. Four rules avoid nearly all of it, and all four work today:
  1. Cut windows and doors before the twist. Don't place them as parts.
  2. Give each storey a row of its own in `extrude` and a band of its own, and put balconies at the floors.
  3. Divide large blank walls into flush panels about every 3 m, with `layout.grid` and `face.openings` with `depth` 0 and the class `wall`.
  4. Make a tall part that has to follow the wall, such as a door in front of it, as a shape at its place, and twist it with the same values and at least 4 bands a storey.
- **Not recommended:** more bands by default, tilting parts, changing `place.twist`, or an op that moves parts to the wall. Draft 1 wanted that op as stage 2. [The pressure test](#pressure-test) broke it.

## Why parts are off

**The part doesn't follow the exact twist.** `place.twist` moves the point of a part with the same function as `shape.twist` moves the points of the shape (`move_place`): on a straight line between two cuts. Only the part's turn is taken at its own height. So the difference comes from what the wall looks like between its corners.

| Cause | Size | Do more bands help? |
|---|---|---|
| **1. Two flat triangles.** The four corners of a wall piece aren't in one plane, so it becomes two triangles with a fold. The part follows the curved surface between the corners | Up to width × angle of a band / 4, in the middle of the piece. 0 at its edges and at the cuts | Yes: twice as many halve it |
| **2. The side of the fold.** The diagonal is chosen on the flat wall | The same size, but outside the wall on one side of a tower and inside it on the other. In a 12 m square tower, two walls had all parts buried and two had all of them hovering | No |
| **3. A stiff, upright part at a leaning wall.** The lean is angle per metre of height × distance along the wall from the point nearest the axis. So it is greatest at the ends, and greater still if the axis isn't in the middle of the building | That lean × height above or below the part's frame. A door of 1.0 × 2.2 m near the end of a 12 m wall at 7.5 degrees a storey: 0.27 m with its frame in the middle of the door, 0.55 m with the frame at its foot, 1.12 m if the axis is level with the end of the wall | **No** |
| **4. Straight lines between cuts** instead of the true curve | No gap, because wall and part both follow the straight line. The wall itself is up to 0.04 m beside the true curve | – |
| **5. Other values than the shape's** | See [below](#other-values-than-the-shapes) | – |

**The 1.2 m is cause 1.** `test_shape_place_walls --measure 400` draws random towers with up to 40 degrees in one band. Its worst part was 1.200 m off at a wall of 13.4 m with 27.3 degrees in a band, where the limit is 1.60 m. No part was over the limit. Ordinary buildings have 1.5 to 10 degrees in a band.

## Measurements

Throwaway programs ran the real ops and measured along the part's own direction to the triangles of the wall. Storeys are 3 m high, with a band for each.

**A small part (its middle point), the greatest gap in metres:**

| Wall | 1.5° a storey | 3° | 5° | 7.5° | 10° |
|---|---|---|---|---|---|
| 4 m, plain | 0.03 | 0.05 | 0.09 | 0.13 | 0.17 |
| 8 m, plain | 0.05 | 0.10 | 0.17 | 0.26 | 0.35 |
| 12 m, plain | 0.08 | 0.16 | 0.26 | 0.39 | 0.52 |
| 20 m, plain | 0.13 | 0.26 | 0.44 | 0.65 | 0.87 |
| 12 m with windows every 2.5 m, lamp of 0.1 m | 0.01 | 0.03 | 0.04 | 0.07 | 0.09 |
| 20 m with windows every 2.5 m, lamp of 0.1 m | 0.02 | 0.04 | 0.07 | 0.11 | 0.14 |

- The mean over a plain wall is about 0.35 of the greatest gap.
- **Walls with a window every 2.5 m are about 6 times better,** because the windows divide them into small triangles. That needs windows all along the wall. At 7.5° on a 12 m wall, a window every 6 m left 0.12 m, and a single window at one end 0.24 m.

**Whole parts on a plain 12 m wall at 7.5° a storey, axis in the middle:** the greatest gap of any point of the part's back.

| Part | 1 band a storey | 2 | 4 | 16 |
|---|---|---|---|---|
| Lamp 0.2 × 0.3 m | 0.32 | 0.20 | 0.06 | 0.04 |
| Window 1.2 × 1.5 m | 0.41 | 0.23 | 0.19 | 0.18 |
| Door 1.0 × 2.2 m | 0.43 | 0.31 | 0.27 | 0.26 |
| The window with its frame at the sill | 0.50 | 0.38 | 0.38 | 0.38 |
| The door with its frame at the foot | 0.61 | 0.54 | 0.55 | 0.55 |
| Balcony slab at a floor, 0.15 m high | 0.04 | 0.04 | 0.04 | – |
| Its railing, 1 m high | 0.28 | 0.27 | 0.24 | – |

**Whole buildings, lamps 2.2 m above each floor:**

| Building | Plain walls | With windows |
|---|---|---|
| House 10 × 8 m, 2 storeys, 20° | 0.32 | 0.03 |
| Tower 14 × 12 m, 6 storeys, 48° (as in `curved_parts`) | 0.37 | 0.02 |
| Tower 12 × 9 m, 8 storeys, 60° | 0.29 | 0.02 |
| Tower 24 × 24 m, 30 storeys, 90° | 0.24 | 0.01 |

- **Points on a floor line are exact,** also with `bands` 0, if every storey is an extrusion of its own. The floor line is then an edge of the wall.
- **They aren't if one extrusion goes over all storeys** and the bands don't fit them: 24 m high, 60° and `bands` 0 gave 0.52 m at a wall of 12 m, and 1.05 m at 24 m.

### Windows and doors

- **Cut before the twist** (`face.openings`), they share the corners of the wall, so there is no gap. The body passed the full check up to 20° a storey.
- The pane of a 1.2 × 1.4 m window folds by 1° at 1.5° a storey, 5° at 7.5° and 7° at 10°. Its middle is 4, 18 and 24 mm out of flat.
- **Placed as parts,** they have causes 1 and 3 together. No number of bands gets a door at the end of a 12 m wall closer than 0.26 m at 7.5° a storey, or 0.55 m with its frame at the foot.
- **Made as shapes of their own and twisted** with the same values, they have cause 1 only: the door was off by 0.38, 0.19, 0.10 and 0.05 m with 1, 2, 4 and 8 bands a storey, wherever the axis was. Each place then needs a body of its own instead of a copy.

### Other values than the shape's

A 12 × 12 m tower, 8 storeys, 60°, 8 bands. The right values give 0 at the floors.

| Mistake in `place.twist` | Greatest gap at the floors |
|---|---|
| `bands` 0 (6 bands) instead of 8 | 0.02 |
| `bands` 16 | 0 |
| `extent` 24.6 instead of 24, a parapet counted in | 0.13 |
| `angle` 57 instead of 60 | 0.26 |
| `extent` 27, a storey too much | 0.52, some parts beside the wall |
| Axis 1 m beside | 0.79 |
| `angle` with the wrong sign | Metres |

### Where a person sees it

- **Clearly:** walls without windows or with large blank parts, 8 m and wider, from about 3° a storey: gable ends, stairwells, halls, garages. Also every window or door placed as a part, and railings that end at a wall.
- **Hardly:** lamps and signs on walls with a window every 2.5 m. They are 1 to 7 cm off on 12 m walls, and a lamp with a back plate hides that.
- **Not at all:** cut windows, and slabs at the floors that reach 5 cm into the wall. If the axis isn't in the middle, 8 cm.
- **The wall itself shows it first.** A plain 12 m wall at 7.5° a storey has a fold of 32°. With a corner every 3 m it is 12°.

## Possible fixes

| Fix | What it does | Cost | Saved graphs |
|---|---|---|---|
| **A. Guide** | Says which parts go where | A page of text | Nothing changes |
| **B. Flush panels** | Divides a blank wall as windows do, without changing how it looks when flat. 12 m at 7.5°: 0.05 m instead of 0.39. 20 m: 0.06 instead of 0.65 | 544 wall faces instead of 32 for 4 storeys. Gable triangles can't be divided this way | Nothing, unless the user adds them |
| **C. Extra corners in the outline** | 12 m at 7.5° in 2, 3, 4 pieces: 0.20, 0.13, 0.10 m | 128 wall faces, but it breaks other ops, see [below](#pressure-test) | Nothing, unless the user adds them |
| **D. More bands by default** | Halves cause 1 each time, and leaves cause 3 | Tower of 30 storeys with windows: 120 bands instead of 30 make 33,400 faces instead of 15,400, and 99 ms instead of 43. Cuts go through the windows | Every saved graph with `bands` 0 changes its faces and keys, so materials given to single faces are lost. The [rules](../design/procedural-migrations.md) allow that without a migration. One that keeps the old result can't be written where `angle` is linked, because the old number isn't known |
| **E. Bands by a tolerance** | As D, but only where needed | `place.twist` doesn't know how wide the walls are, so it can't work out the same number. The number has to go from one op to the other | As D |
| **F. An op that moves parts to the wall** | Moves a part along its own x direction to the triangle it stands at. Cause 1 goes, cause 3 stays: the lamp above gets from 0.32 to 0.05 m, the window from 0.41 to 0.25. It does nothing for a door or railing with its frame on a floor, and makes some parts worse | An op with tests, about 600 lines | Nothing changes. A new op needs no migration |
| **G. As F, and tilt the part into the triangle** | Good in the middle of a triangle, bad across a fold: the window gets worse, 0.52 m. With pieces of 3 m and 2 bands a storey, 0.09 m | As F, and lamps that stand crooked | Nothing changes |
| **H. A warning only** | `place.twist` can't give one, because it doesn't get the shape. An op that does is most of F | Almost F | Nothing changes |
| **I. Other diagonals** | Only swaps hovering and buried | Every twisted shape changes | Results change, as for D |

**Why A and B:** walls with many windows are already good, windows can be cut, and floors are exact. What is left are small parts on blank walls. Panels solve that without a new op.

## The one stage: the guide

- [procedural-buildings.md](../design/procedural-buildings.md), "Parts that follow a twist or a bend":
  - The four rules, with the table of small parts above.
  - The nodes for flush panels: `shape.faces`, a filter for the blank walls, `layout.grid` with a spacing of 3 m, a width of 1.5 m, a height of 2.9 m and a sill of 0.05 m, the class `wall` in its table, then `face.openings` with `depth` 0.
  - A stiff, upright part leans away from the wall, however many bands there are. By how much: height above its frame × angle per metre in radians × distance along the wall from the point nearest the axis. A part should reach that far into the wall.
  - Put the frame of a tall part in its middle, not at its foot. That halves the gap.
  - With one extrusion for all storeys, `bands` has to fit the floors.
  - Don't divide walls by corners in the outline, and why.
- The same in short in forgedcc's guide to procedural graphs, in a pull request there.
- **Tests:** one case in `test_shape_place_walls`, a gable house with windows on two walls and panels on the other two, twisted by 10° a storey:
  - The full check passes, and both gables and all windows are still there.
  - Points on the panelled 8 m walls are at most 0.12 m off (0.10 measured, 0.34 without panels).
- **Size:** about a page and 50 lines of test.

## Pressure test

A fresh reviewer got draft 1 and the code, without the reasoning, and measured with programs of its own.

**Survived:** that wall and part use the same function; the table of small parts and its limit; two walls hovering and two buried; exact floor lines, also with storeys of unequal height; 0.52 and 1.05 m with one extrusion; the costs of more bands; no migration for a new op.

**Broke, and what changed:**

| Draft 1 said | What was found | Now |
|---|---|---|
| Divide blank walls by extra corners in the outline | An outline applies to all storeys and `layout.grid` works wall by wall: on pieces of 3 m, windows every 2.5 m **all vanished without an error**. Gable roofs lost their gables, `shed` roofs failed, and `frame.fit` can turn the building by 90° | Flush panels, which the reviewer proposed. Checked again on a house with a gable roof and windows |
| `place.touch` as stage 2 | 148 of 432 windows with the frame at the sill got worse, by up to 0.21 m. Doors with the frame on a floor didn't move. With `reach` 0.5, 212 of 792 lamps found no wall at 20 m and 10°. With a thin wall 0.3 m in front, 69 of 200 lamps went to that one. Intended distances would be lost | Dropped |
| The lean counts from the middle of the wall | It counts from the point nearest the axis. A door was 1.11 m off with the axis level with the wall's end | Corrected, with both frame positions |
| Walls with windows are 6 times better | Only with windows all along the wall | Limited |
| More bands by default, and other diagonals, need a migration | The rules ask for none if only the result changes | Corrected |
| Tall parts can be made in the shape before the twist | No op joins two shapes. A shape of its own, twisted in the same way, works | Rule 4 |

**Not checked by the reviewer:** the tables of whole buildings and of wrong values, how much panes fold, and tilted parts.

## Outcome

- **Guide:** "Parts on twisted walls" in [procedural-buildings.md](../design/procedural-buildings.md), and in short in forgedcc's guide to procedural graphs.
- **Test:** points on the panelled 8 m walls at 10° a storey are at most 0.105 m off, and 0.349 m without panels. The limit is 0.12.
- **Rule 4 was wrong about the bands.** The part gets the same bands as the building, and more bands for the part alone don't help, because the fold of the wall decides. The door of 1.0 × 2.2 m at 7.5° a storey was 0.39 m off in the middle of a blank 12 m wall, 0.10 m at its end, and at most 0.04 m on a wall with panels or windows.
- **Panels need `margin` 0,** which the plan didn't say.

## What stays open

- **The guide is enough for now** (the owner, 2026-12-31). If lamps on blank walls have to be exact without panels, an op needs a plan of its own. The reviewer's idea is to give it the shape before and after the twist, find the part's wall on the straight one, and move the part with that wall's triangle. That would keep intended distances and never choose another wall. Nobody has tried it.
- **Gable triangles** stay whole, so parts on them can be off by cause 1.
- **Unequal storeys** can't get a band each from one twist. Two twists after each other gave exact floors.
- **Slanted walls after `shape.bend`** have cause 1 as well, up to 1.05 m in the same random test. They weren't measured apart here.
- **Not measured:** how much a wall with panels folds, round outlines, courtyards, slanted axes, and how far off a part has to be before people notice it. "Clearly" and "hardly" above are a judgement from pictures and numbers.
