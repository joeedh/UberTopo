# Procedural plan 5, the simple building: outcome

- **Status:** all 5 stages are built, and merged on 2026-12-24: [UberTopo#15](https://github.com/joeedh/UberTopo/pull/15).
- The plan is [2026-12-24-simple-building.md](2026-12-24-simple-building.md). [shape.md](2026-12-24-simple-building/shape.md) and [ops.md](2026-12-24-simple-building/ops.md) describe the types and ops as they are built.
- [procedural-buildings.md](../design/procedural-buildings.md) says how to make a building with them.

## What is built

A graph turns the outline of a building, a number of storeys and a few sizes into a finished body, and places it in the world. It runs from its text without coredcc.

| Stage | What | File |
|---|---|---|
| 1 | Small ops on tables, `layout.grid`, outlines, `frame.fit` | [stage-1-outlines.md](2026-12-24-simple-building-outcome/stage-1-outlines.md) |
| 2 | The types `shape` and `body`, `extrude`, `shape.faces`, `shape.set_faces`, `body.finish` | [stage-2-bodies.md](2026-12-24-simple-building-outcome/stage-2-bodies.md) |
| 3 | `face.openings` with its checks; what ids cost | [stage-3-openings.md](2026-12-24-simple-building-outcome/stage-3-openings.md) |
| 4 | `roof.pitched`: gable, hip and shed roofs | [stage-4-roofs.md](2026-12-24-simple-building-outcome/stage-4-roofs.md) |
| 5 | The proof graphs, the measurements, and the texts that later versions must read | [stage-5-proof.md](2026-12-24-simple-building-outcome/stage-5-proof.md) |

Each file says what was built, how it differs from the plan, what was tested and measured, and what later stages have to know.

## What differs from the plan

Only the larger points. The files of the stages have all of them.

- **`select` has three inputs for each side,** for a column, a number and a text, because a socket has one type ([stage 1](2026-12-24-simple-building-outcome/stage-1-outlines.md#what-differs-from-the-plan)).
- **`layout.grid` lets 0.5 mm be missing** for the last bay of a wall. Without that, some walls of a turned building lost a window that fits exactly ([stage 5](2026-12-24-simple-building-outcome/stage-5-proof.md#the-correction-in-layoutgrid)).
- **`face.openings` compares an opening with all faces of the shape,** not only with those of the same storey ([stage 3](2026-12-24-simple-building-outcome/stage-3-openings.md#what-differs-from-the-plan)).
- **Renaming a finished body** takes 8 ms for 811 faces, not 5 ms. A group that gives a prototype doesn't need it ([stage 2](2026-12-24-simple-building-outcome/stage-2-bodies.md#what-differs-from-the-plan)).
- **The guessed signatures in `generator_table.h` stay,** because the graphs of G2 and G3 use them ([stage 5](2026-12-24-simple-building-outcome/stage-5-proof.md#what-differs-from-the-plan)).
- **The second remedy for sorting ids wasn't built.** Ids take 18% of a first run with 30 storeys in the kind of graph that G1 is, and the limit in the plan was half ([stage 3](2026-12-24-simple-building-outcome/stage-3-openings.md#the-share-of-ids)).

## The proofs

| # | Proof | Result |
|---|---|---|
| P1 | The text without coredcc and the document give the same | Held, equal hashes |
| P2 | One more storey changes nothing below, except for the roof and the parapet | Held for 1, 3 and 7 storeys |
| P3 | Another window spacing changes no id of a wall, floor or space | Held for two spacings, also for the ids of the regions |
| P4 | A wall has the same id at every level of detail | Held, with a flat roof and three kinds of pitched ones |
| P5 | Each storey is one empty region; with an open window it is the outside | Held |
| P6 | Each opening is a real hole with a pane of its own | Held for all 39 |
| P7 | The group at two depths gives the same windows | Held for 3 seeds |
| P8 | The body passes the full check, and a Boolean with it runs | Held, and the faces keep their class, material and thickness |

**Random buildings:** 24,000 with openings and roofs, some of them wrong on purpose. The ops accepted 14,731, and all of them passed the full check.

## Times

| | 3 storeys, 223 faces | Limit | 30 storeys, 2,302 faces |
|---|---|---|---|
| First run | 8.8 ms | 50 ms | 78 ms |
| Unchanged run | 0.20 ms | 1 ms | 0.21 ms |
| Another window spacing | 9.6 ms | – | 99 ms |
| One storey more | 10.3 ms | – | 77 ms |
| Another material | 4.0 ms | – | 37 ms |
| Memory in the cache | 0.57 MB | – | 3.4 MB |

[Stage 5](2026-12-24-simple-building-outcome/stage-5-proof.md#times) says how this was measured, and what `body.finish` takes.

## What isn't tested

- **Other compilers and the sanitizers** ran only in CI, not here. The hashes in the tests would show a difference.
- **The proof graphs have two outlines,** an L and a rectangle. Many other outlines were tested, but with the ops alone.
- **A Boolean of two bodies that both have names in their columns.** The numbers of the names would have to be made equal first.
- **How a building looks in forgedcc.** The pictures were made by a script from the points of the bodies.

## For later plans

**All plans that change an op or add one**
- **An op that is in the [kept texts](../design/procedural-ir-text.md#old-texts) can't get another version, input or parameter,** unless the reader learns to read the old text too. It can't do that yet.
  - This affects, for example, an `extrude` for open outlines and a `profile.make` for sections (plan 6). They need names of their own.
- **About half of a first run is spent outside the ops,** at 3 storeys and at 30. Plan 8, which has far larger tables, should look at that first.
- **A type that holds a built complex is slow to rename.** Give prototypes out of groups, not bodies.

**Plan 6, barriers and power lines**
- `body.realize`, which copies placed parts into one body, and with it a column for the occupancy of a space (PD-025).
- Parts that touch have to be joined by a Boolean. The numbers of classes and materials have to be made equal before.
- A shape has only points and flat faces. Ops for curved bodies give a `body` directly, or shapes get curves.
- The guessed signatures of G2 can go once its ops exist.

**Plan 9, small site**
- A graph makes one building for each run. `group.map` runs it for each row of a table of footprints (PD-023).

**No plan has these yet**
- Several outlines in one building, balconies, eaves that stick out, rooms and stairs.
- Pitched roofs on other outlines than rectangles come with the straight skeleton (PD-006).
- Volume, normals and bounds from `measure`, edges and regions as rows, a split for columns of vectors.
- Showing a building in a document of forgedcc, which needs a block that holds a body on a grid.
