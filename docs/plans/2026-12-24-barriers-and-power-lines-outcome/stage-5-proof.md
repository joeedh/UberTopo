# Plan 6, stage 5: the proof

Part of [the outcome](../2026-12-24-barriers-and-power-lines-outcome.md). The graphs and what they have to show are in [proof.md](../2026-12-24-barriers-and-power-lines/proof.md).

Three graphs now make a power line, a fence with a noise wall, and a line of joined poles. Each is made as a document, written as text, and gives the same result from that text without coredcc.

## What was built

| Files in `source/ubertopo/tests/` | What they have |
|---|---|
| `dcc/proc_barriers_proof.h` | The three graphs, made node by node in a document |
| `dcc/test_dcc_proc_barriers.cc` | The documents against the texts, 12 orders of building them, undo, saving and loading. `--write DIR` writes the texts |
| `data/proc/power_line.*`, `barriers.*`, `joined_pole.*` | The texts, their values, and the hashes that the results must have |
| `test_proc_barriers_proof.cc` | P1 to P9 without coredcc, wrong inputs, the estimate for the cache. `--times` measures, `--dump DIR` writes pictures as JSON |
| `support/proc_barriers_proof.h` | The numbers of the inputs and outputs |
| `dcc/proc_steps.h`, `dcc/proc_proof_doc.h`, `support/proc_run_times.h`, `support/proc_scene_dump.h` | What the proofs of plans 5 and 6 share, and the writer for the pictures |
| `data/proc/kept/` | Three more texts that every later version has to read (PD-017) |

**The graphs:**

| | `power_line` | `joined_pole` | `barriers` |
|---|---|---|---|
| Path | Five points, so three corners between the ends, at most 40 m from pole to pole | The same | A closed one with five corners, and an open one on a slope with one corner |
| Result | 9 poles, 9 arms, 27 insulators, 24 wires, 8 earth wires | 9 poles of one body each, 24 wires, 8 earth wires | A fence, 39 posts, a wall, 4 signs, and one body of posts, wall and fence |
| Inputs of the group | 18 | 16 | 7 for the fence, 8 for the wall |

- **`hills`,** a group in the first and third graph, stands for a terrain. It makes a height for each station.
- [procedural-barriers.md](../../design/procedural-barriers.md) explains the order of the nodes, for people who build such graphs.

## The proofs

All are in `test_proc_barriers_proof`, one function for each. All passed.

| # | Result |
|---|---|
| P1 | The texts give the values and hashes that the documents give, for all three graphs. The hashes are constants in `data/proc/*.expected.txt` |
| P2 | With one more corner at the end, all earlier stations, poles and wires keep their ids, draw keys and materials, in `power_line` and `joined_pole`. Only the rows at the old end turn, since it is a corner now |
| P3 | Two places for one corner of the fence: all 39 posts keep their ids. Only the 16 posts of the two runs and at their ends move or turn, and 2 of the 5 faces of the fence change |
| P4 | Each wire ends at most 0.059 mm from its connector in each axis. A step is 0.122 mm. On flat and uneven ground, with spacings of 40, 27.3 and 11 m, and for joined poles |
| P5 | Straight lines of 26 poles in 6 directions: one body for all conductors and one for all earth wires. On lines with corners wires of equal span share too, see below |
| P6 | The joined pole passes the full check, with and without a cap: 319 faces in 7 solids, or 294 in 6. Each face keeps its class and material. The pole cuts the arm in two |
| P7 | A porosity of 0.6 or 0.35 comes through `body.set_columns`, the saved form and `body.realize` |
| P8 | A group in the root and one inside another group give the same materials to the poles, and share no id, for 3 seeds |
| P9 | Fence, posts and wall in one body pass the full check, in five variants with 499 to 1,083 faces and 40 to 87 solids |

**P5 on a line with corners:** the arms are turned at a corner, so the outer wire is longer than the inner one. A line with 72 conductors has 8 different ones on flat ground and 36 on uneven ground.

## The other tests of proof.md

| Test | Where |
|---|---|
| Random sweeps against the full check, paths that cross themselves | `test_shape_sweep_random`, 30,000 once by hand ([stage 2](stage-2-shapes.md#what-was-tested)) |
| Stations in 360 directions, also on closed paths | `test_shape_path_random`, 13,248 paths |
| Random `revolve` and `shape.mirror` against the volume | `test_shape_revolve` and `test_shape_mirror`, 200 each by default |
| Random assemblies against the exact volume | `test_shape_realize_random` |
| `build_regions` with and without the shortcut | `test_topo_regions` |
| Every refusal | `test_shape_path`, `test_shape_sweep`, `test_shape_revolve`, `test_shape_mirror`, `test_shape_body_columns`, `test_shape_wire`, `test_proc_assembly_type` and `test_shape_realize`. All messages in the ops' sources were compared with the texts in the tests |
| Pinned hashes | In each of these tests, and in `data/proc/*.expected.txt` |

- **One refusal had no test:** `body.realize` with more points and faces than there are ids. `test_shape_realize` has it now.
- **Two refusals are still not reached:**
  - a union that fails in `body.realize`
  - a side that crosses the end of a sweep. By reasoning it can't happen, because all other points are at least 1 cm away from the plane of that end.

## The guessed G2 is gone

`g2_recipe`, `g2.graph.txt`, `g2.values.txt` and the guessed types and ops that only G2 used are deleted. What their tests checked is checked here now:

| What was checked | Where it is now |
|---|---|
| The document gives the text in the file, and the text is written again without a change, also by a bridge that keeps its definitions | `test_dcc_proc_barriers`, `test_p1`, for all three graphs |
| The text is read and written without coredcc | `test_proc_barriers_proof`, `test_p1`. The graph now runs there too |
| 12 random orders of building the document give the same text | `test_dcc_proc_barriers`, `test_orders` |
| Every change is a command. Undo and redo of all, saving and loading | `test_dcc_proc_barriers`, `test_undo_and_files` |
| Text values with quote marks | `test_dcc_proc_barriers`, `test_p1` |
| The graph with and without heights of the ground | `test_dcc_proc_barriers`, `test_without_ground` |
| A run stops at the first op without a function. Inputs with default values | `test_proc_run`, with G3 |
| Times of the bridge | `test_dcc_proc_generators`, with G3 |

**The guesses that G3 still needs** stay in `tests/support/proc/generator_table.h`:
- the types `curve`, `body`, `terrain`, `section`, `corridor`, `lanes` and the grid `samples`
- the enums `occupancy` and `segment_kind`, and the lists `rule`, `segment`, `grade` and `width`
- the ops `body.finish` with rules, `curve.stations` with corners and marks, `terrain.grid`, `terrain.body`, `curve.alignment`, `road.lane`, `lanes.merge`, `road.section`, `corridor.fit` and `corridor.place`

Three of these names are also those of real types, and two those of real ops, with other inputs. So a table can't have both. Plan 7 replaces them.
`tests/support/proc_rig.h` has a small sample graph with types of its own. It only tests the text format, so it stays.

## What differs from the plan

- **The fence and the wall leave their groups as instances** at the origin, not as bodies. A body would be built again on its way out ([the guide](../../design/procedural-barriers.md#what-a-group-should-give)).
- **A path isn't an input,** so `barriers` has two paths for the wall in the root, and `switch.curve` between them.
- **The connectors of the joined pole are calculated in the graph.** No op takes a single vector out of a table, so they can't be read from the parts.
- **The sheet comes last in the assembly** of `barriers`. It gives way to solids in any order.

## Old texts (PD-017)

- **`power-line-1`, `barriers-1` and `joined-pole-1`** are copies of the three texts in `data/proc/kept/`. Together they have every op of this plan, sections that are open and closed, and stations of both kinds.
- **`test_proc_kept_texts` now describes tables, wires and extra columns too.** The rows of `building-1` and `house-1` didn't change.
- **None of these ops can change any more.** [What a graph's author might miss](#what-we-might-regret) was written down before.

## What we might regret

The new ops were looked at once more before the texts were kept. Nothing was a plain mistake, so no op was changed.

- **`assembly.add` calls its output `parts`.** All other ops called `X.add` give `items`.
- **`spread` of `curve.stations` is a parameter,** so it can't be an input of a group. `anchor` is there for `even` too, but may only be 0.
- **`section.make` is closed by default.** Fences, poles and insulators all need it open.
- **`wire.span` has one sag, radius and material for all its rows.** Two kinds of wire need two nodes. With `of_span` it limits the sag without saying so.
- **`is_last` is true on a closed path,** although that station has a `next`.
- **The caps of a sweep** always have the class `cap`. The section can't name another.
- **`body.set_columns`** needs the names of the columns as a list, also if there is only one.
- **The message about two points with one key** doesn't name the op.

**Ops that are missing:** one vector from a table, joining two tables, a column with the same number in every row, and heights from a terrain (plan 7).

## Times

RelWithDebInfo, clang, on one machine. Medians of 21 runs with 100 poles, of 9 with 1,000, and of 101 for unchanged runs, in the fast tier. The path is straight with a pole every 40 m. Before a first run the cache was empty, and before a changed one it had only the results of the run before. For "One pole moved" the path has a point at each pole. Uneven ground is a curve on which no two spans rise by the same amount.

| `power_line` | First run | Unchanged | Another sag | Another spacing | One pole moved | Cache |
|---|---|---|---|---|---|---|
| 100 poles, flat | 18.7 ms | 0.27 ms | 2.1 ms | 14.7 ms | 16.6 ms | 1.6 MB |
| 100, uneven | 32.9 ms | 0.30 ms | 8.8 ms | 27.1 ms | 29.6 ms | 4.5 MB |
| 1,000, flat | **156 ms** (limit: 300) | 0.27 ms | 17.0 ms | 162 ms | 160 ms | 11.4 MB |
| 1,000, uneven | 509 ms | 0.92 ms | 181 ms | 496 ms | 484 ms | 73.6 MB |

| `joined_pole` | First run | Unchanged | Another sag | Another spacing | One pole moved | Cache |
|---|---|---|---|---|---|---|
| 100 poles, flat | 88 ms | 0.36 ms | 2.0 ms | 7.7 ms | 9.6 ms | 1.4 MB |
| 100, uneven | 103 ms | 0.38 ms | 8.4 ms | 20.8 ms | 22.7 ms | 4.2 MB |
| 1,000, flat | 156 ms | 0.34 ms | 15.6 ms | 77 ms | 79 ms | 6.2 MB |
| 1,000, uneven | 474 ms | 0.86 ms | 172 ms | 396 ms | 390 ms | 68.4 MB |

- **Joining one pole** takes 76 ms in `body.realize`. The limit is 150 ms.
- **On flat ground** the ops take 32 of the 156 ms with 1,000 poles: `place.connectors` 12, `wire.span` 5.4, `filter` 5 and `place.mate` 3. The rest is the evaluator's work around them, such as ids, hashes and checks. It wasn't measured in parts.
- **On uneven ground** `wire.span` takes 300 of the 509 ms, because nearly every span needs a wire of its own.
- **One moved pole costs as much as a first run.** The ops work on whole tables, so `wire.span` makes all wires again if one row changes.
- **The cache's estimate** was between 0.1% and 1.5% below what is allocated.

## What was tested

Clang, RelWithDebInfo, on one machine. All 70 programs passed: the 33 `test_proc_*`, the 19 `test_shape_*`, the 17 of `test_dcc_proc*` that aren't labelled `long`, and `check_coredcc_includes`. Together they took about a minute.

**Not tested:**
- Other compilers and the sanitizers with these graphs, which are left to CI. CI passed on the last commit of stage 4.
- How the line looks in forgedcc.
- Long lines with many corners, and more than 1,000 poles.
- Wires that touch the ground or each other. No op looks for that.

## Pictures

`test_proc_barriers_proof --dump FOLDER` writes four scenes as JSON, with points in metres in the world: `power_line`, `power_line_joined`, `barriers` and `barriers_moved`. Wires have no faces, so each is written as a thin tube with 6 sides.
