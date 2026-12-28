# Plan 8, stage 2: the graphs as text

## Result

- Both graphs of [proof.md](../2026-12-27-vegetation-stand/proof.md) are complete as text. They pass the checks of names and types and are written back without a difference.
- Every op of the plan is used in at least one of them. No op is missing without which a graph couldn't be written.
- What needs no new op runs and is right: all 9 plants, the tile with its road, the placing on the ground, and the hedge with its nest boxes.
- `ops.md` has eight small changes. Seven larger points are described below with a recommendation.

## What is built

| File, in `source/ubertopo/tests/` | What it has |
|---|---|
| `data/proc/stand.graph.txt` | The stand: 9 definitions |
| `data/proc/stand.values.txt`, `stand.large.values.txt` | Its values for the tiles of 600 m and 2 km |
| `data/proc/hedge.*` | The hedge |
| `support/proc_planned_ops.h` | The 13 ops and the list type `text_number` as `ops.md` has them. Every run of one fails with "isn't built yet". Stage 8 has removed the file, as all are built |
| `support/proc_stand_proof.h` | The numbers of nodes and outputs, and the heights of the smaller tile |
| `support/op_lines.h` | The line of text for an op, taken out of `test_shape_all_ops` |
| `test_proc_stand_graphs.cc` | The test, 4 s |

- **The declarations are only in tests.** `all_ops.txt` hasn't changed.
- **When a stage builds an op,** the graphs get the real one without a change in the test. If it differs from its declaration, the test fails and prints both lines. If they are equal, it says that the declaration can go.
- **After a change of a graph's text,** `test_proc_stand_graphs --hashes` prints the hashes that the values need.

## What ran

- **Plants:** each of the 9 bodies passes the full check, is one solid space, and has the height and the radius of its outline. Faces up to the base of the crown are `bark`, and all others `leaves`.
- **Copies:** placed 8 times, all 9 are listed as copies and nothing is left in the mesh. Placed 7 times, none is.
- **Tile and road** of 600 m: one solid space, full check.
- **Placing:** about 360 places on a line instead of the seedlings, without the turn. Each plant stands on the ground within 1 µm and has a shape of its species, and all 9 shapes occur.
- **Hedge** without sizes and turns: a box at every tenth shrub touches the crown at its connector and is outside it.
- **Faults put in on purpose:** other materials, a moved connector, a wrong name and 8 segments each made the test fail.

## What changed in `ops.md`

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

## Size and readability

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

## What is missing or awkward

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

## What wasn't checked

- Everything after the first new op: how many plants the stand has, whether the noise's limit of −0.2 leaves a good density, and all numbers of the record. The shares, radii, trunk diameters and leaf densities are plausible numbers that I chose, without a source.
- The ground and the road with the values of the 2 km tile. Its text was only read and written.
- The graphs as documents (stage 9), and pictures.
- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those.
- **Tests that ran,** Release with clang-cl: `test_proc_stand_graphs` and `test_shape_all_ops`. Both pass. No library code changed.
