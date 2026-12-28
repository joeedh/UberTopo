# Procedural plan 8, a vegetation stand: outcome

- **Status:** stages 1 to 3 of 10 are built (2026-12-27).
- The plan is [2026-12-27-vegetation-stand.md](2026-12-27-vegetation-stand.md).

## Stage 1: faster ids

### Result

- `column.math` with a number takes 2.2 ms for 100,000 rows instead of 62. The limit in the plan is 10 ms.
- No committed hash, id, key or text changed, so the plan's stop rule doesn't apply. The random tests compare more of them.
- Memory: a table whose ids are hashes takes up to 16 bytes more for each id. The levels and pairs of ids take less than before.

### What is built

- **A list of ids keeps its order** (`IdArray` in `proc/nodes/columns/collection.h`).
  - It sorts its ids once, when it is made, and never changes afterwards. `bytes()` counts the sorted list from the start, so the size that the cache asks for can't become wrong later.
  - A list that is in order already has no second one.
  - Draw keys are never compared, so they aren't sorted. `make_draw_keys` makes them.
- **A type can give whole lists** (`IdList::Ready` in `proc/value/object.h`) beside single ids. Tables, columns and the points of shapes do. Bodies still give their ids one by one.
- **`SortedIds`** (`proc/run/sorted_ids.h`) holds the ids of a value in order. They are its own, or a list that the value keeps.
- **`OutputBook`** (`proc/run/ids.h`) goes through the sorted ids of an output and of all inputs side by side. There is no map any more. Leaving and entering a group, and the check of a saved state, use the same lists.
- **What an op made is sorted once.** If the output's list has the same ids in the same order as the op made them, its sorted list serves for both.
- **Sorting is faster** (`proc/value/sort_ids.h`). Ids are hashes, so their first bits divide them into groups of 8 to 16, and each group is sorted alone. For 100,000 random ids that takes 5 ms instead of 18.

### What differs from the plan and the experiment

| Experiment | Now | Why |
|---|---|---|
| Sorts when somebody first asks, into `mutable` members | Sorts when the list is made | Safe if an op reads a list from several threads, and the size is right at once |
| Didn't count the sorted lists, so five checks in `test_proc_coll_types` failed | Counts them | Those five checks pass without a change |
| Sorted what the op made and what it gave | Sorts once | As the plan asks |

- **Threads:** nothing reads a value from several threads today. A run uses one thread, and `dcc/` works on the document's thread. An op may use more inside, which is why the lists don't change.
- **Not in the plan:** sorting by groups, and books without spare room (below).

### Times

Whole run of one op in ms, 100,000 rows. clang-cl, RelWithDebInfo, medians of five runs, before and after on the same machine.

| Op | Before | After | The op itself, after | Experiment (plan, section 3) |
|---|---|---|---|---|
| `attr.join`, equal ids | 133 | 1.9 | 0.3 | 1.9 |
| `attr.join`, ids in another order | 137 | 9.1 | 7.0 | |
| `attr.join`, 100 parents, 11 columns | 96 | 26 | 22 | 27 |
| `filter`, half of the rows | 90 | 14 | 11 | 27 |
| `column.math` with a number | 62 | 2.2 | 1.4 | 2.7 |
| `column.math`, equal ids | 92 | 2.8 | 2.0 | |
| `random.pick` | 68 | 8.8 | 8.1 | 9.1 |
| `place.at` | 157 | 52 | 47 | 91 |
| `place.move` | 122 | 20 | 19 | 20 |
| `place.connectors`, one each | 255 | 125 | 114 | |
| `place.connectors`, three each | 618 | 326 | 308 | |
| `place.mate` | 319 | 100 | 82 | |
| `place.turn` | 127 | 22 | 20 | |
| `place.offset` | 144 | 14 | 12 | |

- An op that makes a table now sorts its ids itself. So the op's own time grew where it gives new rows: `place.at` from 39 to 47 ms, `filter` from 6 to 11. The whole run is shorter everywhere.
- `place.mate`, `place.turn` and `place.offset` were measured before the last change, which only affects books.

444,000 rows, medians of three runs:

| Op | Experiment | Now |
|---|---|---|
| `attr.join`, equal ids | 11 | 10 |
| `attr.join`, 100 parents, 11 columns | 128 | 126 |
| `filter`, half of the rows | 129 | 69 |
| `column.math` with a number | 8.9 | 9.7 |
| `random.pick` | 43 | 44 |
| `place.at` | 446 | 246 |
| `place.move` | 89 | 98 |

- The facade with 1,000 walls (Release): the first run takes 48 ms instead of 108, and another seed 26 instead of 45. With 4 walls nothing changes, 1 ms.
- **What is left is the ops' own work.** The largest is `place.connectors`: about 1 µs for each connector, for two hashes, a frame and five columns.
- **Tried without a gain:** leaving out ids that follow an equal one before sorting. It was taken out again.

### Memory

- 5,000 rows from `series` take 281 kB instead of 201, and a joined table of 5,000 rows 1,107 kB instead of 1,027.
- Every list has 48 bytes more, also a short one.
- The sorted list of a column of references has each id once, so it is short if many rows name the same parent.
- **A graph near `RunLimits::max_bytes` can now go over it,** as its tables count for more.
- **Found on the way:** the estimate for the facade with 1,000 walls was 11% too high at first. Sorting by groups leaves the pairs of ids without spare room, and the estimate assumed some. Levels and pairs are now contracted and counted exactly. That facade takes 7.0 MB instead of 7.5, although the sorted lists are in it.

### Tests

- **New: `test_proc_ids`.** Values give their ids one by one, as one list, as several, or mixed. Each case has to end the same in all four ways, and as a plain version of the rule with a map says.
  - By name: two elements with one id, an element without an id, an id that the op neither got nor made, two levels, the level -1 of the document, chains of pairs, inputs that share ids or whole objects, broken inputs, several outputs.
  - 4,000 random cases, and 300 values that leave a group and enter it again.
  - The lists themselves, their sizes against the allocator, and sorting against `std::multiset`.
- **Expectations about memory that changed.** No others did.

| Test | Now expects | Why that is right |
|---|---|---|
| `test_proc_parts`, two checks | 16 bytes more for each row | The rows' ids are hashes, so the list has a sorted one |
| `test_proc_prototypes` | At most 2,100 bytes for a table with one row, not 2,000 | It takes 2,035, as each of its lists has 48 bytes more |
| `test_proc_cache` | 24 bytes for each level that a book lists, without spare room | Books are contracted |

- `test_proc_facade` now also checks the size with 1,000 walls, and within 2% instead of 25%.
- **Results:** 103 test programs or checks that run graphs, of `test_proc_*`, `test_shape_*`, `test_terrain*`, `test_dcc_proc*` and `check_*`, pass in the Release build with clang-cl.

### Faults put in on purpose

Each made at least one test fail, and was taken out again.

| Fault | Found by |
|---|---|
| Two levels aren't an error | `test_proc_ids` |
| Of two levels the greater one counts | `test_proc_ids` |
| The document's level counts against the graph's | `test_proc_ids` |
| The sorted list isn't counted | `test_proc_ids`, `test_proc_coll_types`, `test_proc_parts` |
| A list in order gets a second one too | `test_proc_ids` |
| Lists of mentioned ids are forgotten | `test_proc_ids`, `test_proc_coll_types` |
| Only the first list of elements is read | `test_proc_ids` |
| Single ids beside a list are forgotten | `test_proc_ids` |
| References in a column are forgotten | `test_proc_coll_types` |
| The document's ids are forgotten | `test_proc_ids` |
| An input with the same list as the one before is left out, though its levels differ | `test_proc_ids` |
| Any list of the right length counts as what the op made | `test_proc_ids` |
| The output whose sorted list is borrowed can go | `test_proc_ids` |
| Pairs come only from the last input | `test_proc_ids` |
| The groups aren't sorted inside | `test_proc_ids`, `test_proc_coll_types`, `test_proc_parts` |
| A list with an id twice is given as if it were good | `test_proc_ids` |
| The null id counts as mentioned | `test_proc_ids`, `test_proc_coll_types` |
| Pairs are counted with spare room, or keep it | `test_proc_facade` |

### An old rule that looks odd

- An id that comes in with two levels of the graph, and then with the document's level -1, is accepted with the level -1. A further input with a level of the graph then sets that level.
- No correct graph has this, and it was so before. It is kept as it was, and `test_proc_ids` has the case. An error would be more consistent.

### What wasn't checked

- Debug builds, gcc and cl, Linux, and the sanitizers. Only CI runs those.
- The tests with the label `long`, and the rest of UberTopo's tests, which don't use `proc/`.
- Anything in forgedcc.
- Graphs near the limit of memory in real use.

## Stage 2: the graphs as text

### Result

- Both graphs of [proof.md](2026-12-27-vegetation-stand/proof.md) are complete as text. They pass the checks of names and types and are written back without a difference.
- Every op of the plan is used in at least one of them. No op is missing without which a graph couldn't be written.
- What needs no new op runs and is right: all 9 plants, the tile with its road, the placing on the ground, and the hedge with its nest boxes.
- `ops.md` has eight small changes. Seven larger points are described below with a recommendation.

### What is built

| File, in `source/ubertopo/tests/` | What it has |
|---|---|
| `data/proc/stand.graph.txt` | The stand: 9 definitions |
| `data/proc/stand.values.txt`, `stand.large.values.txt` | Its values for the tiles of 600 m and 2 km |
| `data/proc/hedge.*` | The hedge |
| `support/proc_planned_ops.h` | The 13 ops and the list type `text_number` as `ops.md` has them. Every run of one fails with "isn't built yet" |
| `support/proc_stand_proof.h` | The numbers of nodes and outputs, and the heights of the smaller tile |
| `support/op_lines.h` | The line of text for an op, taken out of `test_shape_all_ops` |
| `test_proc_stand_graphs.cc` | The test, 4 s |

- **The declarations are only in tests.** `all_ops.txt` hasn't changed.
- **When a stage builds an op,** the graphs get the real one without a change in the test. If it differs from its declaration, the test fails and prints both lines. If they are equal, it says that the declaration can go.
- **After a change of a graph's text,** `test_proc_stand_graphs --hashes` prints the hashes that the values need.

### What ran

- **Plants:** each of the 9 bodies passes the full check, is one solid space, and has the height and the radius of its outline. Faces up to the base of the crown are `bark`, and all others `leaves`.
- **Copies:** placed 8 times, all 9 are listed as copies and nothing is left in the mesh. Placed 7 times, none is.
- **Tile and road** of 600 m: one solid space, full check.
- **Placing:** about 360 places on a line instead of the seedlings, without the turn. Each plant stands on the ground within 1 µm and has a shape of its species, and all 9 shapes occur.
- **Hedge** without sizes and turns: a box at every tenth shrub touches the crown at its connector and is outside it.
- **Faults put in on purpose:** other materials, a moved connector, a wrong name and 8 segments each made the test fail.

### What changed in `ops.md`

| Change | Why |
|---|---|
| Every output has a name: `items`, `values`, `flags`, `match` and `rest`, `area` | They were missing. These are the names that other ops use |
| `column.by_text`: the list type is called `text_number`, and there is an input `before` | A list type needs a name. Every op with a list has `before` |
| `aggregate` has `before` too, and `by` is part of the graph's text | As `attr.remove` and `attr.get` have it |
| `random.value`: `from` = 0 and `to` = 1 | Without defaults a new node would give only zeros |
| `prune.spacing`: `radius` is a number, and the optional column is `radii` | One radius for all plants needed a column with a constant, for which there is no op. `place.mate` has `offset` and `offsets` |
| `stand.layers`: `leaves` and `leaf_column` are now `leaf_density` and `leaf_densities` | The same pattern. The number is a density, and not leaves |
| `stand.measure` and `stand.layers`: `trees` is now `items`, and `crown` is an input | Shrubs aren't trees. All ops that change a table call it `items`. An input can be linked, a parameter can't |
| `query.distance` fails in the run if nothing is given | The table of ops can't say "at least one of these" |

**In `proof.md`,** the species is picked before the spacing and the shape after it, instead of one pick among 9 names:

- The record needs a column `species`, and no op can take "oak" out of "oak 1".
- Other shares among the shapes of one species don't run the spacing again.
- It costs 8 nodes, in the group `shapes`.

### Size and readability

| Graph | Definition | Nodes |
|---|---|---|
| `stand` | `plant` | 9 |
| | `species` | 6 |
| | `seedlings` | 8 |
| | `shapes` | 8 |
| | `placing` | 11 |
| | `masks` | 14 |
| | `per_ground` | 7 |
| | `record` | 17 |
| | root | 33 |
| | **together** | **113** |
| `hedge` | `plant` | 9 |
| | root | 32 |

- **A person can read them,** in my judgment: each group does one thing, and the root of `stand` has 13 nodes for the ground and the road, 9 outlines of plants, 4 areas and lines, and 7 groups. Nobody else has looked at them.
- **What takes many nodes:**

| Step | Nodes | Where |
|---|---|---|
| Taking a column out of a table and putting one in, `attr.get` and `attr.set` | 17 of 113, and 9 of 41 | Everywhere |
| A shape by the species | 8 | `shapes` |
| Every tenth row | 6 | `hedge` |
| A random turn | 5 | `placing`, `hedge` |
| Joining five flags | 5 | `masks` |
| A box of one storey: the table with its height | 4 | `hedge` |

### What is missing or awkward

| # | What | Recommendation |
|---|---|---|
| 1 | A random turn takes 5 nodes: frame out, position out, direction, new frame, frame in | `random.turn` in stage 5: items and seed → frames, for the input `each` of `place.turn`. That is 2 nodes. It can replace `random.direction`, which nothing else here uses |
| 2 | No op joins two texts, so "oak" and "2" don't give a name | `column.join` in stage 5: two columns of texts and a text between them. `shapes` then has 3 or 4 nodes, and another species adds none |
| 3 | Every tenth row takes 6 nodes | A remainder in `column.math`, which saves 2 or 3 of them. It changes the kept line of the type `math_op`, so it needs a decision (PD-017). Not needed for this plan |
| 4 | There is no column with a constant number, only `column.text` for texts | `column.number`, when a graph needs it. The changes above avoid it in both graphs, except in the box |
| 5 | A number can't be taken out of a table with one row, so stems per hectare can't go into an input that takes a number | Leave it. The record's own area comes from `profile.area`. A later plan that uses a record as an input needs an op |
| 6 | An area is one outline, so each further clearing takes a `query.inside` and a `logic` | Leave it for the proof. If users ask for many clearings, let `query.inside` take a list of areas |
| 7 | The masks read the placed table, which has the prototypes. So another shape runs all four queries again | Measure it in stage 9. One `attr.remove` of `prototype` before the queries should avoid it (**not tried**) |

- **Crown cover** in the record is the sum of the crowns' areas divided by the ground. Overlaps count twice, so it can be over 100%. The guide has to say so.

### What wasn't checked

- Everything after the first new op: how many plants the stand has, whether the noise's limit of −0.2 leaves a good density, and all numbers of the record. The shares, radii, trunk diameters and leaf densities are plausible numbers that I chose, without a source.
- The ground and the road with the values of the 2 km tile. Its text was only read and written.
- The graphs as documents (stage 9), and pictures.
- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those.
- **Tests that ran,** Release with clang-cl: `test_proc_stand_graphs` and `test_shape_all_ops`. Both pass. No library code changed.

## Stage 3: a size for each instance, in `proc/`

### Result

- The column `scale` is one of the agreed columns of placements. Sizes from 0.01 to 100 are allowed, and without the column every size is 1.
- No committed hash, id, draw key or kept text changed, so the plan's stop rules don't apply. Nothing in coredcc, litestl or the graph text's grammar changed.
- **Drawing and joining refuse sizes other than 1 for now,** with the row and its size in the error. Stage 4 takes that out.
- How to use it: [Size](../design/procedural-placements.md#size) in the guide.

### What is built

| File, in `source/ubertopo/` | What changed |
|---|---|
| `proc/nodes/place/placement.*` | The column and its check. `placement_matrix` has the size as an argument without a default. New: `own_connector`, a connector in the part's own space with its size, and `with_gap` |
| `proc/nodes/place/place_mate.cc` | Places both connectors with the sizes of their parts. The gap comes after the size and stays in metres |
| `proc/nodes/place/assembly.*` | `AssemblyInstance::scale`, also in `matrix()`. The check for connectors that are apart uses the formula of `place.mate` |
| `shape/wire/wire.cc` | `wire.span` leaves the column out |
| `shape/draw/placed_mesh.cc`, `shape/join/realize.cc` | The refusal for now, through `has_no_sizes` |
| `tests/test_proc_scale.cc` | The new test, 0.5 s |

- **`frame_on` and `connector_frame` differ now.** `frame_on` is for lengths in metres, as in `place.turn`. `connector_frame` applies the size first.
- **`place.at`, `place.connectors`, `place.move`, `place.offset` and `place.turn`** needed no change: the first keeps all columns that it doesn't write, the second makes a new table, and the others only replace frames.

### What differs from the plan

| Difference | Why |
|---|---|
| Drawing and `body.realize` refuse other sizes until stage 4 | They would give wrong areas, normals and thicknesses without a word |
| `wire.span` drops the column | It copies the columns of the pairs. A pair with a size would have given it to the wire, whose ends are already in the right places |

- **`attr.join`** needed no change. Without a prefix it refuses a name that both tables have. With one, `pole_scale` is an ordinary column that says nothing about the size of the lamp.
- **The saved form** of a table keeps the column like any other. A size that isn't allowed can be in it, and the first op that reads placements refuses it.

### Tests

- **By hand:** points multiplied by the sizes 0.01, 0.5, 1, 2 and 100, mirrored or not. For `place.mate` all 25 pairs of sizes, with each side mirrored or not and the gaps 0, 0.75 and −0.3 m.
- Two levels of attached parts, a shift in `place.turn`, and a size that is changed after attaching.
- 60 random graphs in which the order of the ops differs.
- A column of ones gives the same frames, points and draw keys as no column. Ids aren't compared, because the graph with the column has more nodes, and ids come from the nodes.
- **Ran and passed,** Release with clang-cl, about 65 s together: `test_proc_` `scale`, `placements`, `mate`, `turn`, `assembly`, `assembly_type`, `stand_graphs`, `placement_proof`, `kept_texts`, `barriers_proof`, `building_proof`; `test_shape_` `wire`, `wire_kept`, `wire_list`, `realize`, `realize_random`, `placed_mesh`, `body_kinds`, `all_ops`; `test_dcc_proc_` `placement`, `generated_copies`, `generated_copy_picks`.

**Times** with 100,000 rows, without a column `scale`, measured once. The numbers of plan 4 are from an earlier day.

| What | Now, in the op | Plan 4 |
|---|---|---|
| `place.mate` | 69 to 71 ms | 79 to 82 ms |
| `place.turn` | 18 to 20 ms | 20 to 21 ms |
| `read_assembly`, 50,000 poles and as many placed parts | 30 ms | 32 to 38 ms |

### Faults put in on purpose

Each made at least one test fail, and was taken out again.

| Fault | Found by |
|---|---|
| A connector's position doesn't grow | `test_proc_scale` |
| The gap grows with the parent | `test_proc_scale` |
| The shift of `place.turn` grows | `test_proc_scale` |
| The check of assemblies ignores the parent's size | `test_proc_scale` |
| `AssemblyInstance` has no size | `test_proc_scale` |
| `place.connectors` keeps the size | `test_proc_scale` |
| 0.01 itself is refused | `test_proc_scale` |
| There is no upper limit | `test_proc_scale` |
| The matrix multiplies the position too | `test_proc_scale` |
| The matrix leaves z as it is | `test_proc_scale` |
| `place.mate` ignores the part's size | `test_proc_scale` |
| It ignores it only for mirrored parts | `test_proc_scale` |
| `place.mate` drops the column | `test_proc_scale` |
| Wires keep the size of the pairs | `test_shape_wire` |
| Other sizes are drawn and joined | `test_shape_placed_mesh`, `test_shape_realize` |

### For stage 4

**To repair,** in `source/ubertopo/shape/`. The line numbers are those of this stage's commit.

| Where | What is wrong with a size other than 1 |
|---|---|
| `draw/placed_faces.cc:191` | The area of a flat face ignores the size |
| `draw/placed_faces.cc:192` | The normal of a flat face gets the size as its length |
| `draw/placed_faces.cc:154` | The area of a face with triangles ignores the size if its body is drawn as a copy |
| `draw/placed_faces.cc:181` | The thickness ignores the size. `dcc/proc/generated_faces.cc` shows all these to users |
| `join/realize.cc:498` | `body.realize` copies the thickness without the size |
| `draw/body_copies.cc:62` | The comment says that a body reaches at most 2 km. With a size of 100 it can reach 200 km |
| `draw/body_kinds.cc:44` | The limit of 2 km for exact copies is checked in the prototype's own space, without the size |

**To take out:** `has_no_sizes` (`proc/nodes/place/placement.h:117`), its uses in `draw/placed_mesh.cc:36` and `join/realize.cc:155`, and the checks marked `CLAUDENOTE` in `test_shape_placed_mesh.cc` and `test_shape_realize.cc`.

**Looks right from reading, but needs a test:**

- `join/placed_part.cc:133`, `place_part`: it takes the matrix with the size and rounds each point of a resized part, as it does for a part with a free turn.
- `draw/tessellated_body.cc`: `turn_normal` makes normals one unit long.
- `wire/wire_list.cc:102` and `:128`: a wire's thickness and sag grow with a size that is set on the wire itself.
- `dcc/proc/generated_picking.cc:58` and `:97`, and `dcc/proc/generated_wires.cc:158`: picking uses the whole matrix. Whether coredcc's `RegionQuery::placed` and its distances are right with a size wasn't tried.

**Nothing to do:** `gen/terrain/terrain_ops.cc`, `shape/path/stations.cc` and `shape/faces/` read only the positions or frames of rows.

### What wasn't checked

- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those.
- `test_shape_wire_random` and `test_terrain_ops` were built but not run. The rest of UberTopo's tests wasn't built.
- Anything in forgedcc. Its sources, tests and kits don't call the functions that changed.
- Times with a column `scale`.
