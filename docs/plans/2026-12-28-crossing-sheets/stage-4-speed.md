# Stage 4: the speed

Outcome of stage 4 of [the plan for crossing sheets](../2026-12-28-crossing-sheets.md). **Built 2026-12-29.**

- **A pair of faces that may cross is no longer found at all,** in `validate` and in the check of a large edit. Before, it was found and then skipped.
- **100,000 triangles of dense leaves** (spacing 0.25): `validate` takes 0.5 s instead of 2.9 s, moving everything 2.4 s instead of 5.1 s. That is about as long as for a mesh in which nothing crosses.
- **The reports are the same,** issue by issue and in the same order.
- **Marks:** [run] was measured or tested, [read] is from the code.

## What was built

"May cross" means that a face has the mark and bounds no solid (`may_cross`), and that the caller allows crossings (`CrossingRule::Marked`).

- **Two trees.** Faces that may cross go in one, all others in the second. A face that may cross asks only the second. Any other face asks both, and so does a loose wire.
- **The unfiltered check** (`topo/validate_geom.cc`), which `validate` runs, has two trees of faces. If all faces may cross, the search is skipped.
- **The check of an edit** (`topo/validate_grid.cc`) has two trees of triangles (`TwoTrees`) in place of its one temporary tree. The tree of the faces that may cross is built only if something asks it: a listed face that may not cross, or a loose wire in the mesh.
- **Small edits keep the grid.** It finds permitted neighbours and drops them before any test, as before.
- **Without marks, or with `CrossingRule::Never`,** all faces are in one tree, as before.
- **The list of permitted pairs** (`AllowedCrossings`, the `crossings` of `ubertopo.complex.validate`) has a search of its own among the faces that may cross.
  - It runs only if the caller passes a list.
  - It goes from face to face, so it never collects the neighbours of all faces first. It ends when the list is full and one more pair is known.
- **Counters:** `validate_global` has a new last parameter, a `CrossingWork`. `AllowedCrossings` counts the faces searched and the pairs tested.

## When an edit gets the trees

The rule (`tree_pays`) has a second case, because the old one no longer picked well.

- **The old rule** builds a tree if at least half of the mesh's triangles are searched for. It weighs the cost of a tree over the whole mesh.
- **The new case:** only faces that may cross are searched for, and the mesh has no loose wires. Then only the *other* faces go into a tree. The trees are used if all of these hold:
  - At least 64 triangles are searched for, as in the old rule.
  - The other faces have at most twice as many triangles as are searched for.
  - The mesh has at most 64 faces for each triangle searched for. This keeps small edits from counting the faces.
- **In all other cases** the old rule holds unchanged.
- **Why:** the check alone, for a part of a mesh of 100,000 triangles, median of 7 runs in ms, master → this stage [run]:

| Mesh | 1/4 | 1/16 | 1/64 | 1/256 |
|---|---|---|---|---|
| Marked, spacing 2.0 | 44 → 20 | 9.5 → 6.2 | 3.2 → 2.9 | 0.7 → 0.5 |
| Marked, spacing 0.5 | 214 → 21 | 46 → 4.7 | 10.5 → 2.8 | 2.8 → 2.7 |
| Marked, spacing 0.25 | 1177 → 17 | 303 → 5.9 | 58 → 2.6 | 19 → 22 |
| Marked, spacing 0.5, with 1,000 boxes | 223 → 32 | 70 → 13 | 20 → 23 | 5.5 → 5.4 |

- At 1/256, and at 1/64 with the boxes, both use the grid. There the differences are noise.

## Why the reports stay the same

- **Only permitted pairs are missing.** Such a pair was dropped before its exact test, so it never got into a report.
- **The unfiltered check** goes through both kinds of faces together, in ascending order, and sorts what it finds for each face. So the 256 issues that a report holds are the same ones.
- **The check of an edit** goes through the listed faces in their order and sorts what it finds for each triangle, as before.
- **Compared with master** on random meshes [run]: 711 meshes with `double`, `float` and `Lattice` coordinates.
  - They have clusters, rooms with solids, dense cards, boxes and wires. All, none, half, 85 % or exactly one of the faces are marked.
  - Both rules; the unfiltered check with and without a list; the check of an edit by the grid, by the trees and by the rule, for 100, 60, 20 and 5 % of the faces.
  - 22,752 reports with 7,081,751 faults, 35,367 of them wires, and 1,668 reports over the cap; 22,123 permitted pairs in the lists. **No difference.**

## Odd cases

| Case | What happens |
|---|---|
| All faces may cross, no wires | Nothing is searched for |
| All faces may cross, with loose wires | The wires ask the tree of marked faces |
| A marked face bounds a solid | It counts as one that may not cross |
| No faces, or only wires | Valid, as before |
| A face without a box, as a corner is NaN | `validate` reports the face at an earlier step. The check of an edit leaves it out if it isn't listed, as before |
| Exactly 256 permitted pairs | All are listed, and `more` is false. The search has to look at every face to know that |
| A list with room for no pairs | It says whether there is one |

## Tests

- **`test_crossing_search.cc`** is new. It counts work and measures no times.
  - 600 marked cards, spread out and very dense: no pairs and no exact tests, in the unfiltered check and in the one of an edit, for all cards, a 16th and one.
  - Which searches get which trees, at the limits of the rule.
  - Random meshes of marked and unmarked cards, solids with marks that do nothing, and wires, against a plain loop over all pairs: the issues, their order, the cap, and lists of several lengths. The trees against the grid, for parts of the mesh.
  - All, none, one and all but one marked; no faces; a face without a box; wires through a marked sheet.
  - Exactly 256 pairs, 272 and 1,024. In a heap of 3,000 cards the list is full after one face.
  - Moving all marked cards, or all other faces, through the editor: accepted beside a sheet or a solid, refused into it, whichever of the two moves. Undo and redo with the same hashes.
- **`test_dcc_crossing`** also moves 40 marked sheets that cross in 256 places with `setPositions`, to a free place, and into a solid, which is refused.
- **Run locally:** these two, and `test_may_cross`, `_edit`, `_ops` and `_random`, `test_crossing_check`, `test_crossing_tree`, `test_topo_validate`, `test_validate_local`, `test_edit_set_positions`, `test_ops_split_move`, `test_edit_grid`, `test_face_tess`, `test_dcc_validate`, `test_dcc_may_cross`, `test_dcc_positions` and `test_dcc_triangulate`. All with clang-cl in RelWithDebInfo. Everything else is left to CI.

### Deliberate mistakes

Put in one at a time, and taken out again. `test_crossing_search`, `test_may_cross` and `test_crossing_tree` ran for each.

| Mistake | Caught by |
|---|---|
| **Unfiltered check:** a face that may cross asks both trees | both of the first two |
| Another face asks only the second tree | both |
| `CrossingRule::Never` is ignored | both |
| Marked faces come after all others | `test_crossing_search` |
| Wires don't ask the marked faces | both |
| The marked faces have no tree if only wires ask for it | both |
| A mark on a solid counts | both |
| **List:** it goes on within a face when it is full | `test_crossing_search` |
| It goes on with the next face | `test_crossing_search` |
| The pairs aren't sorted | `test_crossing_search` |
| **Check of an edit:** a face that may cross asks both trees | both |
| Another face asks only the second | both |
| Wires don't count when it is decided whether the marked faces get a tree | `test_crossing_search` |
| Wires don't ask the marked faces | `test_crossing_search` |
| A face that needn't be searched for isn't noted as done, so wires near it are missed | `test_crossing_search` |
| The marked faces never get a tree | both |
| `CrossingRule::Never` is ignored | `test_may_cross` |
| A mark on a solid counts | both |
| The grid doesn't drop permitted neighbours | both |
| **Rule:** the new case is missing | `test_crossing_search` |
| The other faces aren't counted | `test_crossing_search` |
| The limit of 64 faces for each triangle is missing | **Missed at first.** `test_crossing_search` now has meshes of 4,096 and 4,097 cards |

## Times

About 100,000 triangles, in ms. Leaves of two triangles, 1 wide, at random angles; "spacing" is the distance between their middles.

- **How:** master and this stage in turns, six turns, two runs in each. The lower of the two counts, and the table has the median of the six [run].
- **What else ran:** other programs kept one to two of the processor's cores busy.

| Scene | `validate` | With the list | The command | `setPositions`, all corners |
|---|---|---|---|---|
| Spacing 2.0, unmarked | 561 → 556 | 571 → 574 | 828 → 816 | 2338 → 2350 |
| Spacing 0.5, marked | 893 → 542 | 927 → 564 | 1150 → 794 | 2857 → 2168 |
| Spacing 0.25, marked | 2882 → 520 | 2498 → 546 | 2826 → 828 | 5117 → 2378 |
| Spacing 0.5, marked, with 1,000 boxes | 1125 → 761 | 1112 → 768 | 1072 → 961 | 3182 → 2531 |

- **Without marks** nothing changed beyond the noise.
- **Some turns ran up to 2.5 times faster than the others,** for both programs, and the cause isn't known. So single numbers mean little. In the last row this stage was slower in two of the six turns of the command (by 32 % and 15 %) and in one of `setPositions` (76 %). In the other turns it was 11 to 33 % faster.
- **One leaf by `setPositions`,** spacing 0.5: the first call takes about 430 ms and the second 28 ms, all later ones below 1 ms. It is the same before and after.
- **Memory:** the same within the noise. `validate` takes about 70 MB more while it runs, `setPositions` of everything about 200 MB.

### What a warning of `make` would cost

`make` doesn't say anything about crossings unless it is called with `crossing`. A later change added [a warning](make-warning.md), with a faster search of its own. These are times of this stage, medians in ms [run]:

| Triangles | Only the search (`validate_global`) | All of `validate` |
|---|---|---|
| 1,000, nothing crosses | 2 | 5 |
| 10,000, nothing crosses | 19 | 54 |
| 100,000, nothing crosses | 177 | 556 |
| 1,000, unmarked, 2,872 crossings | 16 | 22 |
| 10,000, unmarked, 33,205 crossings | 225 | 265 |
| 100,000, unmarked, 352,021 crossings | 2,301 | 2,891 |

- **The dear case is the one that the warning is for:** many crossings without marks. The check counts them all. A search that ends early, like that of the list, would avoid this.

## Limits

- **A small edit in a very dense marked mesh** still finds all neighbours in the grid and drops them. For 1/256 of the mesh at spacing 0.25 that is about 20 ms.
- **One loose wire in the mesh** brings back the old rule for edits, as wires have to ask the marked faces. A part of less than half of the mesh then goes by the grid.
- **Few permitted pairs:** if there are 256 or fewer, the list needs a look at every marked face, and an exact test for each two that are close. With marked leaves at spacing 2.0, of which none cross, the time of that is within the noise [run].
- **The trees can report a wire that the grid doesn't,** as before this stage [read]. An unlisted wire is checked if it is near a listed face. The grid goes by the cells that the wire passes through, the tree by the box around it. So the tree can find an old fault elsewhere on that wire.
  - This needs a wire that crossed something before the edit. The new case of the rule doesn't add to it, as it needs a mesh without wires.

## What differs from the plan

- **The rule for edits has a new case** (above). The plan only says that small edits keep the grid.
- **Loose wires ask the trees,** not the grid as the plan says. This has been so since the tree was built.
- **"0 faces searched"** holds for a mesh in which all faces may cross. If there are others, each marked face still asks for those. The counters of pairs and exact tests are 0 in both cases, if the others are far away.
