# Bridges, stage 1: gaps in a road

- **Status:** built on the branch `procedural/bridges` on 2026-12-31. The permanent tests are compiled, but **not run yet**, as the owner asked. The numbers here come from throwaway programs that run graphs with the real ops.
- **Plan:** [2026-12-31-bridges.md](../2026-12-31-bridges.md), "The gap". **Guide:** [procedural-road-gaps.md](../../design/procedural-road-gaps.md).

## What was built

- **`corridor.fit` version 2** has the optional input `gaps` and the input `wall_material`. The files:

  | File in `gen/road/` | What |
  |---|---|
  | `gap_rows.*` | Reads the table |
  | `fit_corridor.*` | Places the gaps, and refuses short ones and those too close to each other or to the edge |
  | `fit/stations.*` | Makes both ends stations, and takes out the ones inside |
  | `fit/foot.*`, `fit/slope_fit.*` | Slopes through a gap without looking for the ground |
  | `fit/abutments.*` | Refuses ground that is too high at an end |

- **`corridor.place`** leaves the gaps out. `place/walls.cc` makes the abutments, and `place/ground_beside.cc` one face of ground with a hole for each part of the road between two gaps.
- **`corridor.apron`** refuses a mouth in a gap. It names the gap and both stretches.
- **For later ops:** `Corridor::gaps()`, `is_open()` and `cross_section()`.
- **Saved corridors** have a new form only if there are gaps. Reading checks that each gap has both ends, its own key and enough road beside it.
- **For the version** ([rules](../../design/procedural-migrations.md)): both inputs have defaults, so old nodes need no step. The old signature is in `old_ops.txt`. The graph texts name version 2, and those of the values have the new input.

## What differs from the plan

- **`key` is optional.** Without it gaps are numbered along the road.
- **The foot of a slope in a gap follows the road's edge.** Its distance below the edge changes smoothly from one end to the other. The plan only spoke of the width. So a roof over a tunnel gets an even slope, and not one down to the river bed.
- **In a tight bend a gap's slopes are made narrower** where they would fold. The plan only said that folding isn't refused there. But the surface of a slope is one piece along the whole road, and a fold in a gap made it wrong elsewhere too. This was found with random bends: 28 of 200 roads failed on it, and none after the change.
- **A wall below a lane is at least 5 cm high.** The plan refuses only ground that is higher than the road. A wall of a few steps would be a face that nobody can see or click.
- **A piece that ends at a gap can be up to 2 m longer than `step`.** A station closer than that to a gap's end is taken out, so that no piece gets very short.
- **Walls take the key of their lane.** So two walls at one place have the same key if a lane is called `left` or `right`. Their ids differ.

## What was measured

**Roads without gaps** against the library from before the change:

- 460 random roads, 379 of them with a body: the same bytes for corridor, body and table, and the same numbers and refusals.
- All 15 values texts give the same hashes for all outputs. They are read and written again as the same bytes.
- All 17 kept documents are read without a message. Each gives the kept graph text and values text.

**Random roads with gaps,** with bends, lanes that change their width, and hills. Every body had the full check, and the surface was compared with the tile: its area, open edges, and upright walls.

| Roads | Made | Gaps | Holes in the ground | Wrong |
|---|---|---|---|---|
| 1,100 on hills | 919 | 1,882 | 963 | 0 |
| 500 on steep ground | 415 | 853 | 438 | 0 |

- **Not made:** most were refused by `curve.alignment`, as the random bends didn't fit. A few had ground above the road at an end.
- **Tight bends:** 257 of 300 were made with a gap, and 173 of them without it. 8 came back to themselves, and 35 had a radius that is refused anyway.

**A road over two rivers,** each 2.5 to 3 m deep, with a gap in each of its two bends:

- **Outside the gaps** a foot is at most 4 mm off the ground, and at most 2.4 cm nearer to the road than its rule says.
- **Compared with the same road without gaps:** a border differs by up to 12 cm directly beside a gap, by 2 mm at 5 m, and not at all beyond 20 m.
- **In a gap** the width of a slope changes by at most 26 cm for each metre.
- **Ids:** of 61 faces, all keep theirs if a gap moves by 1 or 6 m, gets 6 m longer, if the rows change their order, or if the road gets 30 cm higher. With one gap more they all stay too.
- **With one gap less or another key** 43 of 61 keep theirs.

**A level road** with gaps of 24 m and 10 m has 1,660 m³ less earth, which is its cross section of 48.81 m² times 34 m.

**Other ops:**

- `corridor.keep_clear` gives the same messages with and without gaps on that level road.
- `corridor.clearance` is the same there, and within 0.5 mm of the road's own outline on the bent road.
- `corridor.apron` was tried with a gap at eight places along the road. The two in the drive's mouth are refused, and the other six give the same piece as without a gap.

**Limits:** gaps of exactly 0.5 m with exactly 1 m between them are made, and so are 40 gaps in one road.

**Damaged saves:** a saved corridor with gaps was cut off at every 41st byte, and always refused. With one byte changed it was refused, or read and written again as the same bytes (156 times).

## Tests

They are in programs that existed. Their roads are in `tests/support/gap_roads.h`.

| Program | What it has about gaps |
|---|---|
| `test_road_corridor` | Stations, borders, cross section, bends, tables, refusals, saved corridors, no gaps |
| `test_road_place` | Faces, table, one to twenty gaps, small blocks, short pieces, a saved body, ids |
| `test_road_clearance`, `test_road_keep_clear`, `test_road_apron` | Each op on a road with gaps |

- **`check_corridor`, `check_placed` and `check_change`** (`tests/support/`), which many tests of roads share, know gaps and walls now.
- **Written by hand:** the changed lines in `all_ops.txt` and `old_ops.txt`, the graph and values texts, and the kept hashes in `test_proc_kept_texts.cc` and `test_dcc_proc_generated_kept.cc`. The test tools that write them weren't run. The hashes were calculated by a throwaway program.

## What was not checked

- The permanent tests, with their new cases and with the lines that were written by hand.
- Anything drawn by forgedcc, and the script in the guide.
- Roads with gaps in tiles of 2 km, and how long they take.
- A graph where another op gives the gaps. That comes with stage 2.
- Compilers other than clang-cl on Windows.

## Known faults

- **A road can be refused with `an outer border folds`** and without a place, if wide lanes go around a bend with a small radius, such as 18.6 m. This was so before, and gaps don't change it.

## What later stages can use

- **Deck, piers and tunnel:** `Corridor::gaps()` for the stretches, and `cross_section()` for the road's shape at their ends and between them. It takes a `RoadFrame` of the corridor's line.
- **`water.crossings`** has to give columns `key`, `from` and `to`. It has to join rows with less than 1 m between them, as `corridor.fit` refuses those.
- **Its `height`** is for the road's line, and the outer edge of the lanes is lower. That edge has to be at least 5 cm above the ground at the ends. The plan has 30 cm, which is enough for a crossfall of 4% on 5 m, but not for much wider roads.
