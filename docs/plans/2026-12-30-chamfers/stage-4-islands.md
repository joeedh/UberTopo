# Chamfers, stage 4, step 4a: keeping UV islands apart, as built

Built on 2026-12-31 from the section "UV seams" of [stage-4.md](stage-4.md#uv-seams), option C with its exception. The chamfer command uses it since [step 4b](stage-4-as-built.md#step-4b-the-command-marks-uv-seams).

## What was built

- **`uv/keep_islands.h` and `.cc`** in `ubertopo_uv`. They know nothing about chamfers and don't depend on `ops/` or coredcc. The header has the exact rules.
  - `islands_of(complex, faces)` gives the islands of every layout, before the edit. There is also a form for one layout.
  - `faces_around(complex, verts)` gives the faces at some vertices, for `islands_of()`.
  - `keep_islands(editor, islands, new faces, verts, result)` changes the seams after the edit.
- **`test_uv_keep_islands.cc`** and its helpers in `tests/support/uv_keep_islands.h`. The helpers work out the expected result with a second, slower implementation of the rule.

## What differs from the plan

- **All layouts in one call.** The plan had one call for each layout. Now the complex is read once for all of them, and all seams change in one transaction.
- **The caller doesn't flag end faces and patches.** The exception holds for any new face that is cut off from its island. In the random runs, the faces along the edges were never cut off.
- **Fewer marks than the review's prototype.** When a cut-off face joins an island, its other edges to that island need no mark. The prototype left marks there.
- **Only one edge loses its mark for each cut-off group,** the one that joins it to the island. Seams on its other edges stay, even where both sides are now in one island.
- **Edges of the same length:** the one with the smaller id is used.
- **A new face may follow nothing.** It then joins the island beside it, by the same exception.
- **A layout without a seam column** never needed a mark after a chamfer. If another edit needs one, the result counts the edges in `missing`, and nothing is added.

## Results

- **The rule needed no change** for apertures and virtual faces, which the review hadn't checked.
- **Random chamfers:** 147,340 (113,319 in `double`, the others in `float` and on the lattice), in twelve throwaway runs of the test's random part. About half of the bodies had random apertures and virtual faces. Each had two
  layouts with seams, and 22,296 also had one without a seam column.

| Layouts | Number |
|---|---|
| Checked | 316,976 |
| With faces that an unwrap leaves out | 104,370 |
| Where two islands would be one without marks | 20,915 |
| With new faces that were cut off | 8,586 |
| Where the result was wrong | 0 |

- **The four bodies of [the evidence file](stage-4-evidence.md#islands-on-four-bodies)** keep their islands with few seams, a seam at every edge, and an automatic layout. Only the pyramid needs marks.
- **Another edit:** after `ops::extrude` on the top of a box, the new walls stay in the island of the top.

## Times

Release, on a mesh of 101,120 triangles with 1,146 islands, while another build was running.

| Step | Time |
|---|---|
| `islands_of()`, one layout | 7 to 18 ms, mostly 10 to 13 |
| `islands_of()`, two layouts | 11 to 17 ms |
| `islands_of()` with an entry for every face, two layouts | 16 to 29 ms |
| `build_chart_set()`, for comparison | 120 to 160 ms |
| `keep_islands()` after one chamfer, nothing to mark | below 0.1 ms |
| `keep_islands()` after 60 chamfers, in the transaction of the edit | 1 to 2 ms |
| `keep_islands()` with a mark, in a transaction of its own | about 33 ms |

- **The last row is the cost of any transaction** on a complex of this size: writing a single seam directly takes 24 to 34 ms with its commit. So call `keep_islands()` inside the transaction of the edit.
- The plan expected 5 to 10 ms for each layout. One layout takes a little more, a second one only 1 to 5 ms.

## Tests

- **`test_uv_keep_islands`** takes 2.5 to 4 s in Release, so it has the label `san_slow`. It checks:
  - the four bodies, and about 730 chamfers of random bodies in all three coordinate types, with open sheets, divided faces, edges with three faces, bodies that touch, apertures and virtual faces
  - `islands_of()` against `build_chart_set()`, also with a curved edge, and with a face that has a surface
  - single cases of the rule on a box: longest edge, edges of the same length, a group of two faces, several rounds, nobody to join, old faces without an island
  - no layout, no seam column, a vertex that doesn't exist, a frozen complex, undo, redo and rollback
- **More random bodies:** `ut_tests_uv test_uv_keep_islands d 21 18000` runs 18,000 of them in `double` with the seed 21. `f` is `float` and `l` the lattice.
- **34 deliberate mistakes** in `keep_islands.cc`, one at a time, were all found. The layout without a seam column was added to the random part after that. Five of them made the function run forever, so there the test would time out. The others failed a check.
- **gcc 14** compiles the new files without warnings from them, with `-Wall -Wextra`. Clang's `-Wundefined-func-template` finds no missing instantiation.

## What wasn't checked

- The test under sanitizers, and running it in a gcc or MSVC build.
- Faces that can't be triangulated. `islands_of()` gives them an island, while an unwrap leaves them out.
- Unwraps with `include_apertures`. `keep_islands()` always leaves apertures out, so the islands of such an unwrap can differ from those that it keeps.
- The rest of the full test tier. No existing function was changed.

## How to use it after a chamfer

- **Before the chamfer:** collect both ends of every selected edge, then `islands_of(k, faces_around(k, ends))`. Without layouts it returns an empty list at once.
- **After it:** make a `NewFace` from `face` and `follows` of each of `ChamferResult::chamfers` and of each `corners[].closing`, and pass all `corners[].verts`. `chamfer_and_check()` in
  `tests/support/uv_keep_islands.h` does this, except that it uses two transactions.
- **A refusal** other than `Ok` leaves the seams as they were. `DeadElement` means that a vertex in the list doesn't exist.
- **`KeptIslands`** has the number of edges marked and cleared in all layouts together, if the command wants to report it. `missing` was 0 after every random chamfer.
- **Linking:** the command's target needs `ubertopo_uv`.
