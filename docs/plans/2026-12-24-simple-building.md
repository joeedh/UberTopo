# Procedural plan 5: the simple building (G1)

- **Status:** **done**: built and merged on 2026-12-24, [UberTopo#15](https://github.com/joeedh/UberTopo/pull/15). This is draft 2, after a [pressure test](2026-12-24-simple-building/pressure-test.md) of draft 1. All five stages are built, and all proofs hold ([outcome](2026-12-24-simple-building-outcome.md)). Approved by the owner on 2026-12-24 with its three recommendations ([PD-023 to PD-026](../procedural-decisions.md#pd-023-to-pd-026-plan-5-the-simple-building-2026-12-24)).
- **Covers** row 5 of the [tasklist](procedural-tasklist.md): the nodes of stage 1 in [nodes.md](../design/procedural-generators/nodes.md), and the generator G1 in
  [procedural-generators.md](../design/procedural-generators.md#g1-simple-building).
- **Details by topic:** [shapes and bodies](2026-12-24-simple-building/shape.md), [the ops](2026-12-24-simple-building/ops.md), [the proof graph and the tests](2026-12-24-simple-building/proof.md),
  [the pressure test](2026-12-24-simple-building/pressure-test.md).
- **How claims are marked:** [read] in the source, [run] in an experiment, or **not checked**.

## 1. Summary

A graph turns the outline of a building, a list of storeys and a few numbers into a finished body, and places it. The parts of the building keep their ids when a storey is added or the windows move.

- **Shapes first, a body last.** Extruding, cutting openings and adding a roof work on a new, light value: a **shape**, which is
  points, faces and a table of the faces. Only the last op, `body.finish`, builds a real cell complex from it, with regions and occupancy.
- **The faces are rows of an ordinary table.** So the ops that exist (`filter`, `attr.set`, `random.pick` and the others) also choose faces, and give them a material or a thickness.
- **All coordinates lie on one grid** with steps of 2⁻¹³ m, about 0.12 mm, for every body (PD-008).
- **Real bodies as prototypes,** so that a finished building can be placed like any other part.

**Not built here:**

| What | Who has it |
|---|---|
| Several buildings from one table of footprints in one run | PD-023: a graph makes one building; plan 9 repeats a graph for each row (`group.map`) |
| Buildings that share a wall | Later. Two faces in one place make the body invalid [run] |
| `body.realize`, which copies placed parts into one body. Plan 4 left it to this plan | Plan 6, whose poles and cross-arms touch (PD-025) |
| Volume, normals and bounds from `measure`, edges and regions from `body.elements`, a split for columns of vectors | The first plan that needs them. G1 doesn't |
| Pitched roofs on other than rectangular plans | The straight skeleton (PD-006) |
| Different outlines for different storeys, eaves that stick out, balconies, rooms, stairs | Later |
| Curved walls, sweeps, mirrored shapes, wires | Plan 6 |
| Showing a building in a document of forgedcc | forgedcc and coredcc: it needs a block that holds a body on a grid. This plan makes pictures through a script |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | A type `shape` for work in progress, and a type `body` for the finished complex | One type `body` for both, as in nodes.md. Each op would then build a complex: 5 ms for 786 faces [run], for each step. An op that goes through the editor also pays for its checks |
| 2 | The faces and the spaces of a shape are two collections inside it | Columns of the complex: all ops on columns would be needed a second time |
| 3 | A new folder `source/ubertopo/shape/` and a target `ubertopo_shape`, on top of `proc/` and `topo/` | In `proc/`, which knows no geometry. In `ops/`, whose functions change a complex of `double`s through the editor, for scripts |
| 4 | One fixed grid step for all bodies: 2⁻¹³ m, with the origin at 0 | A step for each body: a Boolean needs both operands on one grid. It can be added when a body needs more than ±8 km or finer steps |
| 5 | The outline is moved into a frame of its own, with its longest side along x, and only then rounded | Rounding in world coordinates: slanted walls with windows aren't exactly flat there, and far from the origin the grid isn't large enough |
| 6 | Faces that rounding bends by less than a step are allowed, and the finished body says how many it has | Refusing them: no building with a slanted wall could have windows. Splitting them into triangles: a wall would no longer be one face |
| 7 | `face.openings` checks its rectangles itself, in the plane of the wall and in plan | Relying on the builder, which accepts a window that sticks out of its wall [run]. Relying on the full check, which takes 65 ms where building takes 5 [run] |
| 8 | Every opening keeps a small distance from the edges of its wall. A door gets a threshold of 2 cm | A door down to the floor: its hole would cut the edge that the wall shares with the floor, and so change the floor and the storey below |
| 9 | Classes and materials are names in columns of text. In the finished complex each face has a number, and the body has the list of names. An empty name and a thickness of 0 mean "not stated", since a column can't have gaps | Numbers in the graph: nobody can read them. Text columns in the complex: litestl has none |
| 10 | `layout.grid` becomes an op, in `proc/nodes/` because it needs no geometry. The group of 26 nodes stays as its reference in a test | The group: G1 would also need sizes and margins, and it is the part of the graph that people change most |
| 11 | `extrude` takes a table of storeys with heights and adds them up itself | A table of levels with heights above the ground: no op adds up a column, and a sum made elsewhere could differ from the next storey's start |
| 12 | For faces, `body.elements` and `measure` become one op, `shape.faces`, with length, height and area as columns | Two ops: every user of the first would need the second |
| 13 | An outline keeps every corner at least 1 cm away from every side that it isn't an end of | A check after rounding only: a corner 0.03 mm from a wall lands on it, and only the full check notices [run] |

**Decision 1 changes the design documents.** nodes.md has `Body` for the in- and outputs of `extrude`, `face.openings` and `roof.pitched`. PD-005 isn't affected: an op that changes an existing *body* still goes through `Editor<C>`.
No op of this plan does.

## 3. What was tried for this plan

Two C++ programs outside the repository, on one machine, clang-cl with optimization. They build storeys, walls with holes, panes and reveals, parapets and roofs directly with `Builder<Lattice>`, then regions, then
`validate` at the global level.

| Building | Faces | Build | Regions | Full check | Result |
|---|---|---|---|---|---|
| Rectangle, 3 storeys | 200 | 1.2 ms | 0.2 ms | 13 ms | Valid, 4 regions with the outside |
| With a courtyard, 3 storeys | 786 | 5 ms | 0.8 ms | 65 ms | Valid |
| The same with 30 storeys | 7,779 | 36 to 43 ms | 5 ms | 643 to 683 ms | Valid |
| Gable and hip roof on the rectangle | 200 | 1.3 ms | 0.3 ms | 13 ms | Valid, the attic is a region |
| Windows without panes | 164 | 1.2 ms | 0.2 ms | 12 ms | Valid, one region: everything is outside |
| Rectangle turned by 30°, no bent faces allowed | – | – | – | – | Refused: `NonPlanarFace`, a wall |
| The same, bent faces allowed | 200 | 1.6 ms | 0.6 ms | 12 ms | Valid; 12 faces are bent |

- **Turned outlines:** 1,000 of 1,000 random ones were valid.
- **Finished buildings, turned freely and rounded again:** 1,000 of 1,000 each for any turn, turns about the vertical, tilts of about a degree, and any turn at a hundredth of the size. This answers plan 4's claim 18, for these shapes.
- **Mistakes that the builder accepts:** a window that sticks out above its wall, a hole that touches the wall's edge, and reveals of 0.3 m or more that cross in a corner of about 18°. The quick checks accept them too. Only the full check finds them.
- **What this doesn't show:** anything about the ops, ids, renaming or memory. No overlapping windows were tried.

## 4. What exists, and what changes

| Where | Change |
|---|---|
| `shape/shape.*` | New: the value, its functions for the evaluator, joining, renaming |
| `shape/profile.*`, `extrude.cc`, `openings.cc`, `roof.cc` | New: the ops |
| `shape/body.*`, `finish.cc` | New: the finished body, `body.finish` |
| `proc/nodes/` | `logic`, `select`, `column.text`, `layout.grid` |
| `proc/ids.cc` | Only if stage 3's measurement asks for it: the second remedy for sorting ids ([below](#the-cost-of-ids)) |
| `source/ubertopo/CMakeLists.txt` | The target `ubertopo_shape`, on `ubertopo_proc` and `ubertopo_topo` |
| `dcc/proc/` | No change expected. The op table that a host gives gets the new ops |
| `ops/` | Not changed |
| `tests/support/proc/` | `generator_table.h` loses the guessed signatures of the ops that now exist (in stage 5, because its graphs still use them). Not done: only the graphs of G2 and G3 use them, and still need them. The bodies of the spike stay for its own tests |

## 5. Stages

Each stage is for one fresh agent, and ends with its tests passing, a commit and a push. From stage 2 on each stage also makes pictures.

1. **Small ops and outlines:** `logic`, `select`, `column.text`, `layout.grid` with the group as its reference; the type `profile`; `profile.make`, `profile.rect`, `frame.fit`.
2. **Shape and body:** both types, `extrude`, `shape.faces`, `shape.set_faces`, `shape.empty`, `body.finish`, `proto.make.body`. The first building that is placed.
3. **Openings:** `face.openings` with its checks, tested against the full check on random buildings, wrong ones included. Then the cost of ids is measured.
4. **Roofs:** `roof.pitched`.
5. **The proof:** the graph of [proof.md](2026-12-24-simple-building/proof.md) as a coredcc document, as text, and run without coredcc; measurements; the documents; an outcome beside this plan. Then the texts that later versions must still read
   (PD-017).

## 6. Risks

| Risk | Way out |
|---|---|
| Curved edges and surfaces of plans 6 and 7 don't fit in a shape of points and flat faces | Those ops give a `body` directly, or a shape gets curves then. G1 to G4 need curves only for wires, roads and terrain |
| A bent face makes a later op fail that wants flat ones | `body.finish` gives their number. Booleans accept them [run]. In its own frame a rectangular building has none |
| A shape and its body are both in the cache | The body doesn't keep its shape. Measured in stage 5: 0.57 MB for all values of the proof graph with 3 storeys, 3.4 MB with 30 |
| Checking openings in plan becomes slow with many windows | Only openings and faces at the same height are compared, sorted along x |

### The cost of ids

The evaluator lists and sorts the ids of every value that an op gives. A shape has many: its points and its faces.

| Faces | Listing the ids of one op's output | Leaving a group | Building the complex |
|---|---|---|---|
| 786 | 0.5 to 1.5 ms | 2.5 ms | 5 ms |
| 7,779 | 8 to 21 ms | 29 ms | 36 to 43 ms |

- **For a building of 3 storeys** this fits in the limit of 50 ms. That is reasoned from the numbers, not measured.
- **For 30 storeys** it can cost more than the geometry. [Plan 3](2026-12-23-evaluator-core-outcome/stage-8-proof.md#where-a-run-with-100000-rows-spends-its-time) has a second remedy, which wasn't tried: keep the sorted list with the ids. It
  changes no id, hash or text.
- **When it is built:** after stage 3, if ids take more than half of a first run with 30 storeys. Otherwise plan 8 builds it, which needs it in any case.
- **Measured after stage 3:** 18% if the group gives a prototype, as in G1, and 51% to 53% if it gives a bare body. Most of the latter is building the complex again, which this remedy doesn't change ([outcome](2026-12-24-simple-building-outcome/stage-3-openings.md#the-share-of-ids)).

## 7. Stop rule

Stop, write down what was found, and ask, if:
- a stage needs a change of the rule of levels, of the text's grammar, of `proc/` outside `nodes/` (except for the remedy above), of coredcc or of litestl, or of an owner decision;
- the full check finds a fault in a body that the ops accepted, and the cause is the design;
- after stage 5, a first run of the proof graph for 3 storeys takes more than 50 ms, or an unchanged run more than 1 ms.

## 8. Claims this plan depends on

**All 15 were looked at again after stage 5.** Claims 1 to 7, 9 and 11 to 15 held, 8 held for buildings, and 10 stays broken without harm to this plan. "Stage" and "P" are in the [outcome](2026-12-24-simple-building-outcome.md).

| # | Claim | Pressure test of draft 1 | After stage 5 |
|---|---|---|---|
| 1 | `Builder<Lattice>` builds storeys with shared floors, walls with holes, panes, reveals, parapets and pitched roofs, all valid | Survived [run], also with panes missing in one storey, a gable over an open storey, and a corner in the middle of a straight wall | Held: 14,731 accepted random buildings passed the full check |
| 2 | Walls along the axes with openings, floors and roofs on rectangles are exactly flat after rounding | Survived [run] | Held: no bent face in 8,922 random buildings with pitched roofs, or in the proof graphs |
| 3 | A slanted wall with openings, or a building turned freely, is valid if bent faces are allowed | Survived [run]; 5,000 random cases before | Held for slanted walls: half of the random buildings of stage 3 were turned. No op of this plan turns a finished body |
| 4 | Booleans accept bent faces and thin walls between several regions | Survived: 68 Booleans, all without a repair [run]. The building has to be passed as `thin` with rules for occupancy | Held, also for the proof graph (P8). It needs `thin` and the rules, as said here |
| 5 | `Collection` can be used inside another value, with its hash, renaming, bytes and saved form | Survived [run], except for the saved form, which wasn't tried | Held, with the saved form (stage 2) |
| 6 | The rows of a table may have the ids of faces in a shape, and both still fit after a group | Survived [run] | Held: `shape.faces` and `shape.set_faces` work this way, also in groups at two depths (P7) |
| 7 | A region's id depends only on the hint of its space, if one region has that hint | Survived [run] | Held: another spacing, another storey and another level of detail keep the ids of the regions (P2 to P4) |
| 8 | If both sides of all faces agree, `build_regions` gives no warning, and any `HintConflict` or `DuplicateHint` is a mistake | Survived for buildings. **Broke** for parts that touch, so `body.realize` left this plan | Held for buildings: `body.finish` makes an error of both, and no accepted shape had one |
| 9 | Equal draw keys for corners and storeys give equal draw keys for walls at any depth | Survived [read] | Held (P7) |
| 10 | Renaming a shape costs far less than building the complex | **Broke:** it costs half as much or more [run]. See [the cost of ids](#the-cost-of-ids) | Still broken for a whole body: leaving a group builds it again. A group that gives a prototype doesn't rename it, so G1 isn't affected (stage 3) |
| 11 | Face columns of a complex survive freezing, saving and loading | Survived [run]. Whether their values survive a Boolean is **not checked** | Held: they also survive a Boolean (P8). Two bodies with names of their own need equal numbers first |
| 12 | All arithmetic is + − × ÷, `sqrt` and rounding, so the ops are `Exact` | Can't be decided before the ops exist | Held: all ops are `Exact`, and strict runs accept the graphs. Hashes in the tests check it on all compilers |
| 13 | No op needs a change in `proc/` outside `nodes/`, or in the bridge | Survived for a new type [run], except for the cost of ids. The bridge is **not checked** | Held: nothing in `proc/` outside `nodes/` changed, and nothing in `dcc/proc/` |
| 14 | New in draft 2: if every corner is 1 cm away from the sides that it isn't an end of, rounding can't make an outline touch itself | Reasoned: a corner moves by less than 0.1 mm. **Not tested** | Held in all random tests. No accepted outline touched itself after rounding |
| 15 | New in draft 2: the columns `corner` and `number` are enough for the graph to find the wall with the door | [read] `column.is` compares texts and `column.compare` numbers. **Not tested** | Held: the proof graph finds the wall this way |

## For the owner

**All three are answered with yes** (2026-12-24): PD-023, PD-024 and PD-025.

1. **Is one building for each run enough for now?** G1's description takes a table of footprints. I recommend one building for each run: outlines with different numbers of storeys, frames and roofs would complicate every op, and plan 9 repeats a
   graph for each row anyway. Until then a scene with ten buildings uses the group ten times.
2. **Are two steps with two types all right,** a light `shape` while the building is made and a `body` at the end? I recommend it. The price is one more type for people who build graphs, and a `body.finish` at the end that they must not forget.
   Forgetting it is an error, since a prototype takes only a `body`.
3. **May `body.realize` move to plan 6?** It copies placed parts into one body. Plan 4 left it to this plan, but G1 doesn't use it. The test showed that parts which touch can't simply be put into one body: they have to be joined by a
   Boolean, or refused. Plan 6 has the first parts that touch, the poles and their cross-arms. I recommend moving it there.

**Needs no answer unless you disagree:**
- **Doors have a threshold of 2 cm,** so that a door never touches the floor's edge.
- **All bodies use the same grid step** of about 0.12 mm, and can reach ±8 km from their own origin.
- **An opening without a pane joins its storey to the outside** (PD-004). The storey then has no region of its own.
- **Storeys have the same outline from bottom to top.**
