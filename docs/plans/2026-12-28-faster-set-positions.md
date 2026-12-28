# Making setPositions faster

Status: **draft for the owner's approval (2026-12-28).** Nothing is built. The numbers come from a prototype that isn't in the repository.

- **Read and measured at:** master `220ddfe`, which has pull requests 46 (commands that change nothing) and 47.
- **Marks:** [run] was measured or tested, [read] is from the code, [inferred] is a conclusion that nobody has tested.

## What is slow, and why

- **`ubertopo.complex.setPositions` takes 5 to 78 s when it moves every corner of a mesh of 100,000 triangles** [run]. The shape makes the difference.
- **One check takes 76 to 98 % of that time:** the check for faces that cross each other (`validate_global_grid`) [run]. Reading, writing, the test for flat faces, the journal and the
  update of the grid take about 1.2 s together.
- **The check is slow for neighbours.** Nearly every pair it looks at is two triangles that share a corner or an edge, and it has no quick answer for them:
  - It computes on which side of a triangle's plane its own corners are. The answer is exactly 0, which is the slowest case for exact arithmetic [read].
  - It asks which corners are shared by walking through all edges at the corner [read].
  - It does this for every pair twice, once from each side [read].
- **Many triangles at one corner make it much worse,** because every pair of them is looked at. Two balls with about the same number of triangles took 15 s (318 triangles at each pole) and
  78 s (about 640) [run].
- **Long, narrow bands make it worse too:** they lie in the same cells of the grid, so each band gets all the others as candidates [run].
- **Listing a corner costs as much as moving it.** If all corners are listed and one moves, everything is written and checked again [run].
- **Short lists are fast already.** One corner takes 0.2 to 0.4 ms and 100 corners about 10 ms, whatever the size of the mesh [run]. The exceptions are the bands.

### Measurements

Milliseconds, median, built with clang-cl in RelWithDebInfo. "After" is stages 1 to 3 below. All rows are [run].

| Shape | Call | 1,000 | 7,000 | 25,000 | 100,000 | After, 25,000 | After, 100,000 |
|---|---|---|---|---|---|---|---|
| Ball | all corners move | 48 | 449 | 2,159 | 14,779 | 322 | **1,604** |
| Flat grid | all corners move | 39 | 295 | 1,125 | 5,388 | 311 | **1,521** |
| Bent plate | all corners move | 52 | 345 | 1,181 | 5,537 | 326 | **1,590** |
| Twisted post | all corners move | 36 | 337 | 1,183 | 5,512 | 310 | **1,586** |
| Box with narrow bands, triangles | all corners move | 46 | 525 | 4,651 | not measured | 335 | **1,960** |
| Box with narrow bands, four-cornered faces | all corners move | 34 | 504 | 4,464 | not measured | 251 | not measured |
| Ball with 101,120 triangles, about 640 at each pole | all corners move | | | | 77,828 | | **1,752** |
| Bent plate | all listed, one moves | 50 | 335 | 1,168 | 5,446 | 6.8 | **33** |
| Ball | all listed, one moves (a pole) | 46 | 445 | 2,161 | 14,830 | 14 | **62** |
| Bent plate | 100 neighbours | 11 | 12 | 10 | 12 | 4.1 | 3.9 |
| Bent plate | 1 corner | 0.27 | 0.35 | 0.26 | 0.30 | 0.17 | 0.14 |
| Triangle bands | 100 neighbours | 12 | 28 | 75 | not measured | 57 | 235 |
| Triangle bands | 1 corner | 0.31 | 0.85 | 2.7 | not measured | 2.5 | 12 |

- **With `split`** the times are the same within 10 %, because these triangles never have to be split [run].
- **Growth:** a little faster than linear for the plate (106 times the time for 88 times the triangles), the grid and the post. The ball and the bands grow faster [run].
- **The first call on a mesh** also builds the grid of cells: about 30 ms at 25,000 triangles [run].

Where the time goes for the ball with 100,000 triangles, in ms [run]:

| Part | Today | After stages 1 to 3 |
|---|---|---|
| Check for crossing faces | 13,828 | 365 |
| Links between elements (`validate_combinatorial_local`) | 304 | 304 |
| Order of the faces round each edge, sorted again | 186 | 188 |
| Triangulations and grid brought up to date | 293 | 294 |
| Flatness and order, checked at commit | 135 | 141 |
| List of what was touched | 123 | 120 |
| Flat faces, tested before the commit | 90 | 88 |
| Reading the input, writing, journal | about 70 | about 70 |

### The commands that share the code

Mesh of 25,000 triangles, ms, median [run]:

| Command | Ball, today | Ball, after | Plate, today | Plate, after |
|---|---|---|---|---|
| `setValue` on `co` | 0.24 | 0.09 | 0.33 | 0.12 |
| One step of a drag on `co` | 0.23 | 0.08 | 0.26 | 0.10 |
| `cutBands`, 10 bands | 853 | 471 | 1,043 | 471 |
| `triangulate` after `cutBands` | 809 | 360 | 230 | 245 |

- After the change, most of the time in `cutBands` and `triangulate` is the cutting itself, which this plan leaves alone.
- **Undo and redo are fast already:** 3 and 71 ms for a ball of 25,000 triangles [run]. That is too short for the check to be part of it.

## What to change

### Stage 1: answer the easy pairs first

- **Change:** before the full test of two triangles, try a cheap one that is just as exact. It only ever says "these two can't meet anywhere except in what they share", or "I don't know".
  - First look for an edge of one triangle, seen along one axis, that has the other triangle wholly on its far side. Shared corners may lie on the edge.
  - Then see whether one triangle lies wholly on one side of the other's plane, apart from shared corners.
  - "I don't know" goes to today's test, unchanged.
- **Test each pair once** when both faces are listed. The test is the same from both sides [read].
- **Ask whether an edge is a border only when the answer matters.**
- **Gives** [run], for 100,000 triangles: ball 14.8 → 2.0 s, grid 5.4 → 1.7 s, plate 5.5 → 1.8 s, post 5.5 → 1.8 s.
- **Where:** `validate_grid.cc` only. Every command that checks at commit gains.

### Stage 2: leave out corners that stay where they are

- **Change:** `Editor::set_positions` skips a listed corner whose position is the same to the last bit. Only faces at corners that move are checked and written. The option `split` gets it too, because it calls the same function.
- **Gives** [run]: all listed and one moved, 100,000 triangles: plate 5,446 → 32 ms, ball 14,830 → 61 ms (with stage 1). With `split`, the plate takes 88 ms (with stages 1 to 3).
- **Fits pull request 46:** `same_positions` still finds calls that move nothing. This is the next step, for calls that move something.
- **Two small things change** (question 1):
  - If several faces cross, the message can name another one of them. It is then the one that a call listing only the moved corners names today.
  - A fault that was in the mesh before the call, away from the moved corners, no longer makes the call fail. Such a call passes today if it lists only the moved corners.

### Stage 3: a box tree for large edits

- **Change:** if at least one face in eight is listed, build a tree over the boxes of all triangles for this one check, use it instead of the grid, and throw it away. Smaller edits keep the grid.
- **Gives** [run]: ball 1,986 → 1,604 ms and plate 1,758 → 1,590 ms at 100,000. With bands of triangles, 25,000: 3,064 → 335 ms; with four-cornered faces 2,733 → 251 ms.
- **Not when nothing is left to check.** `triangulate` on the plate got 15 ms slower in the prototype, because it built the tree although the check could skip every face. The real one has to look first.
- **It costs** 36 ms to build at 100,000 triangles [run], and about 7 MB while the check runs [inferred].
- **It doesn't decide DEC-020** (a tree in place of the grid). The grid stays, and so does what pull request 34 decided about it.
- **Loose wires:** the prototype uses the grid as before if the mesh has any. The real one should ask the grid for the wires only [inferred].

### Stage 4, small: sort each edge once

- **Change:** `set_positions` sorts the faces round every edge once for each face at it, so usually twice. Once is enough, because nothing moves in between.
- **Gives** [run]: the sorting takes 104 instead of 187 ms at 100,000.

### Not proposed

- **Threads.** The check with the tree, on this machine's 16 logical processors, took 89 instead of 365 ms, and the whole call about 1.4 instead of 1.6 s [run]. The results were the same. That is little for the extra risk, and the
  other parts of the call would each need the same work.
- **Any change to what is checked.** No check is dropped and no tolerance is added.

## What stays the same, and how tests show it

- **What is refused:** a move that makes the surface cross or touch itself, and a move that bends a face without `split`.
- **The result to the last bit:** positions, order round edges, keys, undo and redo.
- **The report:** stages 1, 3 and 4 give the same faults in the same order.
- **On every compiler and number of threads:** the new tests use the exact predicates that the check uses today. Ordinary rounding only picks which axis is tried first, so it can change the time but not the answer [read]. The
  tree rounds its boxes outwards, and its candidates are sorted and tested with the exact boxes again. No threads are used.

Tests to add:

- **Old against new:** today's pair test and candidate search move to the test support code. A test makes random moves on several shapes, with whole-number coordinates too, so that triangles often touch or lie in one plane. Both must give the same
  report, issue by issue. It also runs with `float` and `Lattice` coordinates.
- **A wrong answer on purpose** (the cheap test says "apart" too often) must make that test fail.
- **Stage 2:** all listed and one moved gives the same hash as only that one listed; undo and redo are exact; `-0` in place of `0` counts as a move.
- **Speed without a clock:** count the pairs that reach the full test, and the faces that are checked when one of all listed corners moves.

## The claims this rests on

| Claim | How it was checked |
|---|---|
| The crossing check is the main cost | Timers in the code, 6 shapes, 4 sizes [run] |
| The cheap test never hides a crossing | The old and the new check ran on the same state and had to give equal reports. **3,704 random moves that reached the check,** 1,149 of them with faults, and **7,024 checks inside 20 existing test programs,** 1,538 with faults: no difference [run]. Also by reasoning: a line or plane with the two triangles on opposite sides, apart from shared corners |
| That comparison would notice a mistake | With a wrong answer built in, `test_topo_validate`, `test_edit_random` and the random moves all failed [run] |
| Testing a pair once is enough | The same comparisons. The full test tries the edges of both triangles against the other, so the order of the two doesn't matter [read] |
| The model ends up the same | Equal content hashes with and without the changes after the same calls: all shapes at 1,000 and 25,000, and all but the bands at 100,000 [run] |
| Skipping corners that stay is safe | The random moves above, compared by hash and by accepted or refused; a quarter of them list all corners and move few [run]. The faces named in messages differ, as stage 2 says [run] |
| The existing tests pass | The 20 programs that are closest to this code, with all changes on [run]. The others weren't run |
| Threads give little | One prototype [run] |

## What could go wrong

- **An odd triangle fools the cheap test.** Triangles without area, or with three shared corners, must get "I don't know". The comparison test has to contain both.
- **Curved edges and terrain faces** have extra points that aren't corners. The tests for them passed [run], but the random moves had none. The comparison test should.
- **Four-cornered faces** were hardly covered by the random moves, because nearly every one was refused as bent before the check ran [run]. `test_dcc_cut_bands` and `test_flat_edits` cover them.
- **The limit of one face in eight** is a guess. Stage 3 should measure where the tree starts to pay.
- **The same time in another program isn't promised.** forgedcc may do more after each edit.

## Not measured

- **The 29.4 s that were reported** for 101,120 triangles. The shape isn't known. Here, 101,120 triangles took 5.5 s as a plate and 78 s as a ball with 640 triangles at each pole.
- Calls through forgedcc, `float` and `Lattice` meshes (their tests ran, but no times), other compilers, and memory.
- **How much of the check** is exact arithmetic and how much is walking round corners. Only both together were measured.
- Large meshes were timed 3 to 5 times each, some rows of the table once after a first call. No build ran meanwhile, but the machine wasn't cut off from other programs (2 to 16 % busy before the runs).

## Still slow afterwards

- **1.5 to 2 s for all corners of 100,000 triangles.** What is left is spread over many parts, none above a quarter.
- **A few corners among thousands of narrow bands:** 235 ms for 100 corners at 100,000 triangles. The grid is the cause, and only a lasting tree would help (DEC-020).

## Questions for the owner

1. **May a message name another of the crossing faces, and may an old fault elsewhere in the mesh no longer block a move that lists it?** Recommended: yes. Both are so today for calls that list only what moves, and the full validation still finds old faults.
2. **Build all four stages?** Recommended: yes, in one pull request with a commit for each. If only one, stage 1. If two, stages 1 and 2, which cover most calls.
3. **Use threads?** Recommended: no, not for this.
4. **Take up DEC-020 (a lasting tree) because of the bands?** Recommended: not now. It matters only for small edits among thousands of narrow bands.
