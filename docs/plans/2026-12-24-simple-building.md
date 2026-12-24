# Procedural plan 5: the simple building (G1)

- **Status:** draft 1 (2026-12-24). Nothing is built. The pressure test is still to come, and then the owner's approval.
- **Covers** row 5 of the [tasklist](procedural-tasklist.md): the nodes of stage 1 in [nodes.md](../design/procedural-generators/nodes.md), and the generator G1 in
  [procedural-generators.md](../design/procedural-generators.md#g1-simple-building).
- **Details by topic:** [shapes and bodies](2026-12-24-simple-building/shape.md), [the ops](2026-12-24-simple-building/ops.md), [the proof graph and the tests](2026-12-24-simple-building/proof.md).
- **How claims are marked:** [read] in the source, [run] in an experiment, or **not checked**.

## 1. Summary

A graph turns the outline of a building, a list of storeys and a few numbers into a finished body, and places it. The parts of the building keep their ids when a storey is added or the windows move.

- **Shapes first, a body last.** Extruding, cutting openings and adding a roof work on a new, light value: a **shape**, which is
  points, faces and a table of the faces. Only the last op, `body.finish`, builds a real cell complex from it, with regions and occupancy.
- **The faces are rows of an ordinary table.** So the ops that exist (`filter`, `attr.set`, `random.pick` and the others) also choose faces, and give them a material or a thickness.
- **All coordinates lie on one grid** with steps of 2⁻¹³ m, about 0.12 mm, for every body (PD-008).
- **Real bodies as prototypes,** and the real `body.realize`, which plan 4 left to this plan.

**Not built here:**

| What | Who has it |
|---|---|
| Several buildings from one table of footprints in one run | Question 1 below. A graph makes one building; plan 9 repeats a graph for each row (`group.map`) |
| Buildings that share a wall | Later. Two walls in one place are two faces in one plane, which the builder only warns about (`RadialTie`) |
| Pitched roofs on other than rectangular plans | The straight skeleton (PD-006) |
| Different outlines for different storeys, eaves that stick out, balconies, rooms, stairs | Later |
| Curved walls, sweeps, mirrored shapes, wires | Plan 6 |
| Showing a building in a document of forgedcc | forgedcc and coredcc: it needs a block that holds a body on a grid. This plan makes pictures through a script |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | A type `shape` for work in progress, and a type `body` for the finished complex | One type `body` for both, as in nodes.md. Each op would then build a complex: 5 ms for 786 faces [run], for each step. An op that goes through the editor also pays for its checks. Renaming ids at a group's border would build it once more |
| 2 | The faces and the spaces of a shape are two collections inside it | Columns of the complex: all ops on columns would be needed a second time |
| 3 | A new folder `source/ubertopo/shape/` and a target `ubertopo_shape`, on top of `proc/` and `topo/` | In `proc/`, which knows no geometry. In `ops/`, whose functions change a complex of `double`s through the editor, for scripts |
| 4 | One fixed grid step for all bodies: 2⁻¹³ m, with the origin at 0 | A step for each body: a Boolean needs both operands on one grid. It can be added when a body needs more than ±8 km or finer steps |
| 5 | The outline is moved into a frame of its own, with its longest side along x, and only then rounded | Rounding in world coordinates: slanted walls with windows aren't exactly flat there, and far from the origin the grid isn't large enough |
| 6 | Faces that rounding bends by less than a step are allowed, and the finished body says how many it has | Refusing them: no building with a slanted wall could have windows. Splitting them into triangles: a wall would no longer be one face |
| 7 | `face.openings` checks its rectangles itself, in the plane of the wall and in plan | Relying on the builder, which accepts a window that sticks out of its wall [run]. Relying on the full check, which takes 65 ms where building takes 5 [run] |
| 8 | Every opening keeps a small distance from the edges of its wall. A door gets a threshold of 2 cm | A door down to the floor: its hole would cut the edge that the wall shares with the floor, and so change the floor and the storey below |
| 9 | Classes and materials are names in columns of text. In the finished complex each face has a number, and the body has the list of names | Numbers in the graph: nobody can read them. Text columns in the complex: litestl has none |
| 10 | `layout.grid` becomes an op. The group of 26 nodes stays as its reference in a test | The group: G1 would also need sizes and margins, and it is the part of the graph that people change most |
| 11 | `extrude` takes a table of storeys with heights and adds them up itself | A table of levels with heights above the ground: no op adds up a column, and a sum made elsewhere could differ from the next storey's start |
| 12 | `body.elements` and `measure` become one op, `shape.faces`, with length, height and area as columns | Two ops: every user of the first would need the second |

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
| `shape/profile.*`, `extrude.cc`, `layout.cc`, `openings.cc`, `roof.cc` | New: the ops |
| `shape/body.*`, `finish.cc`, `realize.cc` | New: the finished body, `body.finish`, `body.realize` |
| `proc/nodes/` | `logic`, `select`, `column.text`. `proc/` itself stays as it is |
| `source/ubertopo/CMakeLists.txt` | The target `ubertopo_shape`, on `ubertopo_proc` and `ubertopo_topo` |
| `dcc/proc/` | No change expected. The op table that a host gives gets the new ops |
| `ops/` | Not changed |
| `tests/support/proc/` | `generator_table.h` loses the guessed signatures of the ops that now exist. The bodies of the spike stay for its own tests |

## 5. Stages

Each stage is for one fresh agent, and ends with its tests passing, a commit and a push. From stage 2 on each stage also makes pictures.

1. **Small ops and the shape:** `logic`, `select`, `column.text`; the types `profile` and `shape`; `profile.make`, `profile.rect`, `frame.fit`. Measured: renaming a shape with 10,000 faces.
2. **Extrude and finish:** `extrude`, `shape.faces`, `shape.set_faces`, `body.finish`, `proto.make.body`. The first building that is placed.
3. **Openings:** `layout.grid` with the group as its reference, `face.openings` with its checks, tested against the full check on random buildings, wrong ones included.
4. **Roofs:** `roof.pitched`.
5. **`body.realize`:** with the test for parts that touch.
6. **The proof:** the graph of [proof.md](2026-12-24-simple-building/proof.md) as a coredcc document, as text, and run without coredcc; measurements; the documents; an outcome beside this plan. Then the texts that later versions must still read
   (PD-017).

## 6. Risks

| Risk | Way out |
|---|---|
| Curved edges and surfaces of plans 6 and 7 don't fit in a shape of points and flat faces | Those ops give a `body` directly, or a shape gets curves then. G1 to G4 need curves only for wires, roads and terrain |
| A bent face makes a later op fail that wants flat ones | `body.finish` gives their number. Booleans accept them [read]. In its own frame a rectangular building has none |
| A shape and its body are both in the cache | The body doesn't keep its shape. Measured in stage 6 |
| Checking openings in plan becomes slow with many windows | Only openings of one storey are compared, sorted along x |

## 7. Stop rule

Stop, write down what was found, and ask, if:
- a stage needs a change of the rule of levels, of the text's grammar, of `proc/` outside `nodes/`, of coredcc or of litestl, or of an owner decision;
- the full check finds a fault in a body that the ops accepted, and the cause is the design;
- after stage 6, a first run of the proof graph for 3 storeys takes more than 50 ms, or an unchanged run more than 1 ms.

## 8. Claims this plan depends on

| # | Claim | Shown by |
|---|---|---|
| 1 | `Builder<Lattice>` builds storeys with shared floors, walls with holes, panes, reveals, parapets and pitched roofs, all valid | [run] section 3 |
| 2 | Walls along the axes with openings, floors and roofs on rectangles are exactly flat after rounding | [run] for one size each: 0 bent faces |
| 3 | A slanted wall with openings, or a building turned freely, is valid if bent faces are allowed | [run] 5,000 random cases |
| 4 | Booleans accept bent faces and thin walls between several regions | [read]; **not run** on these bodies |
| 5 | `Collection` can be used inside another value, with its hash, renaming, bytes and saved form | [read] `coll_fns()` gives them as functions; **not tried** |
| 6 | The ids of the rows of a table may be the ids of faces in a shape, so that a ref from an opening finds its wall in both | [read] the ids of an output may come from the inputs; **not checked** that a value may list ids that another value lists too |
| 7 | A region's id depends only on the hint of its space, if one region has that hint | **Not checked** |
| 8 | If both sides of all faces agree, `build_regions` gives no warning, and any `HintConflict` or `DuplicateHint` is a mistake | [run] for the buildings of section 3: none had a warning |
| 9 | Two ops with equal draw keys for corners and storeys give equal draw keys for walls at any depth | By construction; **not checked** |
| 10 | Renaming a shape costs far less than building the complex | **Not checked** |
| 11 | A face column of a complex survives freezing, saving and loading | [read] for the region column of the occupancy; **not checked** for faces |
| 12 | All arithmetic is + − × ÷, `sqrt` and rounding, so the ops are `Exact` | By design; to hold in each op |
| 13 | No op needs a change in `proc/` outside `nodes/`, or in the bridge | **Not checked** |

## For the owner

1. **Is one building for each run enough for now?** G1's description takes a table of footprints. I recommend one building for each run: outlines with different numbers of storeys, frames and roofs would complicate every op, and plan 9 repeats a
   graph for each row anyway. Until then a scene with ten buildings uses the group ten times.
2. **Are two steps with two types all right,** a light `shape` while the building is made and a `body` at the end? I recommend it. The price is one more type for people who build graphs, and a `body.finish` at the end that they must not forget.
   Forgetting it is an error, since a prototype takes only a `body`.

**Needs no answer unless you disagree:**
- **Doors have a threshold of 2 cm,** so that a door never touches the floor's edge.
- **All bodies use the same grid step** of about 0.12 mm, and can reach ±8 km from their own origin.
- **An opening without a pane joins its storey to the outside** (PD-004). The storey then has no region of its own.
- **Storeys have the same outline from bottom to top.**
