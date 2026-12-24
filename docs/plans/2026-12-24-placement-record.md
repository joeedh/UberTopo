# Procedural plan 4: the placement record

**This is the plan as it was approved. What was built, where it differs and what was measured is in the [outcome](2026-12-24-placement-record-outcome.md). How to use it: [procedural-placements.md](../design/procedural-placements.md).**

- **Status:** **built** (2026-12-24), on the branch `procedural/placement-record`, not merged yet: [UberTopo#13](https://github.com/joeedh/UberTopo/pull/13). The owner approved draft 3 ([PD-022](../procedural-decisions.md#pd-022-plan-4-the-placement-record-is-approved-2026-12-24)).
  - Two fresh agents checked drafts 1 and 2. The changes of draft 3 had no further check. What each check found and what changed: [pressure-test.md](2026-12-24-placement-record/pressure-test.md).
  - The owner has answered all four questions of the drafts ([below](#for-the-owner)).
- **Row 4** of the [tasklist](procedural-tasklist.md). It builds on the [evaluator core](2026-12-23-evaluator-core-outcome.md) (plan 3, built).
- **Owner decisions it follows:** DEC-025, DEC-027 and DEC-029 in [decisions.md](../decisions.md); PD-001, PD-002, PD-008, PD-009 and PD-013 to PD-021 in
  [procedural-decisions.md](../procedural-decisions.md).
- **Marks:** [read] means read in the code or a document, [run] that a script outside the repository showed it. Section 9 numbers the claims and says which nobody checked.

**The design by topic,** in [2026-12-24-placement-record/](2026-12-24-placement-record/):

| File | What it has |
|---|---|
| [record.md](2026-12-24-placement-record/record.md) | The columns of a placement, parents, moving, turning, copying, the reader for hosts, mirroring, draw keys, room for joints |
| [frames.md](2026-12-24-placement-record/frames.md) | Position and turn, exact composition, frames against a body's grid |
| [prototypes.md](2026-12-24-placement-record/prototypes.md) | Prototypes, ids inside them, depths, the cache, saved states |
| [ops.md](2026-12-24-placement-record/ops.md) | Every op with inputs, outputs, ids, draw keys and errors; graphs for common tasks; what changes in G2 |
| [proof.md](2026-12-24-placement-record/proof.md) | The graph of the last stage, node by node, with the numbers it has to give |
| [tests.md](2026-12-24-placement-record/tests.md) | The tests by stage and the failure that each one catches; the measurements |
| [host.md](2026-12-24-placement-record/host.md) | For forge-planner: what a list of instances needs from coredcc, and the socket types |
| [pressure-test.md](2026-12-24-placement-record/pressure-test.md) | The findings of both checks, and what changed for each |

## 1. Summary

A power line has a thousand poles, but only two kinds of pole. The generator should make each kind once, and then say where the copies stand. This plan adds the
values and nodes for that.

- **A prototype** is a finished part, such as a pole, together with its connectors. A **connector** is a named place on the part where another part can be
  attached: its position, the direction that points out of the part, and which way is forward.
- **An instance** is one copy of a prototype at one place. The bodies aren't copied. An instance costs about 120 to 520 bytes, a body of 1,000 vertices about 400,000.
- **A placement record** is the row of a table that describes an instance: its id, its prototype, where it stands, whether it is mirrored, and the instance it is
  attached to, if any. It is a row of the tables that plan 3 built (*collections*), so the nodes that filter, join and pick at random work on instances as they are.
- **Parts are put together by names.** "Attach the arm by its connector `base` to the connector `seat` of its pole." If the pole gets taller, the next run puts the arm higher. If there
  is no `seat`, the run stops, and the error says which pole and which names there are.
- **Each instance can be turned freely,** also after it was placed. Until plan 9 a part that is attached can't be turned by itself, since that is a joint.
- **Moving comes before attaching.** A node that moves the poles afterwards leaves the arms behind. The reader that a host uses to show the instances reports such parts.
- **Joints come later** (plan 9), as more columns of the same table.

**Built here:** frames (a position and a turn), prototypes with connectors, the table's agreed columns, seven ops that place parts, two small ops on tables, and a cache that counts a shared part once. All of
it is in `proc/nodes/`, which knows no geometry and doesn't need coredcc.

**Not built here:**

| What | Who has it |
|---|---|
| Real bodies as prototypes: the grid they are on, copies turned into one body, materials | Plan 5. Here a test body stands in for them |
| Stations along a path, wires, sweeps, arrays | Plan 6. Here a test op makes the stations |
| A size for each instance | Plan 8 (PD-019) |
| Many instances (100,000 and more) at good speed, ground heights, and random numbers, which a random turn needs | Plan 8 |
| Joints that move, their limits, loops of parts, joining two collections (`merge`), assemblies that are copied as a whole | Plan 9 |
| Drawing and picking instances | coredcc's render-geometry capability and forgedcc's renderer ([host.md](2026-12-24-placement-record/host.md)) |
| Overrides that name one element of one instance | A later plan. This one keeps what they need ([prototypes.md](2026-12-24-placement-record/prototypes.md#ids-inside-a-prototype)) |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | A placement is a `coll` with agreed columns | A type `place`: filter, join, random choice, switch and feedback would all need a second version. Its one advantage, a check of the link before the run, is replaced by one shared check with clear errors |
| 2 | `frame` always says where the instance is in the collection's own space, never relative to its parent | Relative frames: every reader would have to find all ancestors, and a filtered table would lose them |
| 3 | A frame is a position and a quaternion that is **not** scaled to length 1 | A unit quaternion: a quarter turn needs √½, which isn't a `double`. A 3 × 4 matrix: it can also hold shear, and it drifts. The size that plan 8 adds gets a column of its own beside the frame |
| 4 | Mirroring is a flag beside the frame. It swaps left and right (y) before the frame applies | A negative scale in the frame, which a turn can't hold |
| 5 | The ids inside a prototype are not listed as ids of the value, so groups leave them alone | Renaming them at each border: a copy of the body for each group it passes |
| 6 | Connectors are a list parameter, and are found by name | `connector.add` as a node from prototype to prototype: a node per connector, though most are constants. `resolve` to a `Ref`: see position 5 below |
| 7 | `place.at` makes exactly one instance per row | A node that sometimes makes one per row and sometimes one per row and parent, as G2's sketch had it |
| 8 | When an op makes new rows from old ones, refs between the old rows become refs between the new ones | A parameter that names the columns to change: one more thing to forget |
| 9 | Mated connectors face each other | Connectors that coincide: each connector would have to know whether it is a plug or a socket |
| 10 | Only `place.mate` attaches a part (PD-009). `place.at` only places it | `place.at` attaches too, as in draft 1: a second way to fasten a part, one that no joint could replace |
| 11 | An op that moves instances keeps their ids. The reader for hosts checks the whole assembly | New ids for each move: overrides and refs would lose their instance. A check in each op: an op doesn't see the other tables |
| 12 | `place.turn` turns an instance in its own space: the part is turned first and then placed as before | The same turn for a mirrored instance as for one that isn't: a mirrored gate would then turn about a line beside its hinge ([record.md](2026-12-24-placement-record/record.md#turning)) |
| 13 | The reader also reports a part that was only placed and no longer stands on its connector. An author who wants it so removes two columns | Ops that drop the columns when they move a part: the reader could then no longer tell a part that was left behind from one that was moved on purpose |
| 14 | `attr.remove` takes columns out of any table | Ops that ignore other columns of frames: the wires would stay behind at one end without a message |

## 3. The starting positions, checked

The plan was asked to check nine positions.

| # | Position | Result |
|---|---|---|
| 1 | A placement is a `coll`, not a type | **Kept.** [record.md](2026-12-24-placement-record/record.md#a-collection-or-a-type) compares the two |
| 2 | A prototype holds any opaque value; its inner ids are sealed; an element is (instance id, inner id) | **Kept.** The evaluator checks and renames only the ids that a type lists [read], so nothing in the rule of levels changes. Two different prototypes can have the same inner ids, so an inner id alone names nothing |
| 3 | The same prototype at two depths is stored twice | **Kept, with a way round it:** make prototypes at one depth and pass them in. That costs nothing, because entering a group copies no body. Later, draw keys for faces (plan 5) could give equal ids at all depths. [Costs](2026-12-24-placement-record/prototypes.md#the-same-prototype-at-two-depths) |
| 4 | A frame is a position and a unit quaternion, from ops, without a literal | **Replaced in one word:** not a *unit* quaternion. With length 1, 12 of the 24 quarter turns have a rounded matrix [run]. Without it all 24 are exact, and `sqrt` is needed only when a frame is made from directions |
| 5 | Is `resolve` still useful for connectors? | **Replaced.** Connectors are found by name inside the ops. A `Ref` would name a connector of one prototype, and a table can have several prototypes. `resolve` stays reserved for ids from outside the graph |
| 6 | `place.connectors` can give a ref to the same connector of a linked instance | **Kept,** without an extra parameter: decision 8 covers it. The wires of the proof graph use it |
| 7 | Joints fit as further columns | **Kept.** [Shown](2026-12-24-placement-record/record.md#room-for-joints-plan-9), not built. Their names are reserved now |
| 8 | The cache has to learn the parts of an object | **Kept.** One optional function per type lists them. It also ends the double count of shared columns that plan 3 measured (29%) |
| 9 | `read` has no op table, but a prototype contains a value of another type | **`read` gets the table and the greatest depth.** The caller has the table already, and `read_state` has the limits [read]. Refusing prototypes in feedback isn't possible where it should be: feedback is allowed per type, and `write` can't fail |

**What the task also asked to decide:**

| Topic | Decision |
|---|---|
| Scaling instances | Comes in plan 8 (PD-019). Until then the column name `scale` is refused |
| Turning instances | Any turn, for each instance: by the frames that `place.at` gets, or afterwards by `place.turn` (PD-019) |
| Prototypes inside prototypes | Not in this plan, where an assembly is several collections. Plan 9 builds it (PD-018). [What it needs](2026-12-24-placement-record/prototypes.md#assemblies-as-parts-plan-9) |
| A mirrored parent | A part that is placed on its connectors becomes mirrored too, unless `place.at` has `mirror` = false (PD-021). A mate moves a part and never mirrors it |
| A parent is filtered out | Its children stay where they are, and still name it. No run stops for that; the reader for hosts reports them. To remove them as well, join the parent's flag to the children before filtering |
| Order of evaluation, loops | Parents are rows of an earlier collection, so the graph's order is enough. `place.mate` refuses a parent that is among its own items. A loop through two tables isn't noticed, and does no harm until plan 9 follows chains and checks for them |
| Moving and copying an assembly | Move first, then attach, or move all tables alike. Copy by using the group again ([record.md](2026-12-24-placement-record/record.md#moving)) |
| Frames in `double` and bodies on a grid | The frame works on metres. Only a copy into one body rounds again, by at most half a step of the grid; quarter turns with whole steps are exact, and with other shifts all points move alike, and parts that touch still do ([frames.md](2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid)) |
| The instance's draw key | That of the row it was made from. A connector's comes from its instance's key and its name |

## 4. What exists, and what changes

Everything is in `source/ubertopo/proc/` unless it says otherwise [read].

| File | Change |
|---|---|
| `object.h` | `TypeFns::read` gets a `ReadContext` (the op table and the greatest depth). A new optional `TypeFns::parts`, which `empty()` counts and `complete()` doesn't demand. The comment of `bytes`: without parts |
| `cache.*` | Counts parts. `remove(key)`, `trim()` and the private `remove_at` get the op table; `insert` has it. `object_bytes` returns the bytes without parts. `shrink` and `clear` stay |
| `run.cc` | `Runner::count` counts parts for `max_bytes`; the call of `cache.trim` |
| `state.cc` | `read_state` passes its limits to `read_object`, which fills the `ReadContext` |
| `list.cc` | The `read` of lists |
| `nodes/collection.*` | `Collection::remove(name)`, for `attr.remove`. Two cell types more, `Frame` = 8 and `Prototype` = 9, after `Ref`, because files have the numbers. `cell_type_name`, `cell_numbers`, the constructor of `CellsBuilder`, `add_rows`, `finish`, and the three functions that give bytes. `Prototype` needs a case of its own in `finish`, whose default branch divides by `cell_numbers` |
| `nodes/collection_form.cc` | `parts` for `coll` and `column`, their two `read` functions, `write_cells` and `read_cells`. `read_cells` refuses types above `Ref` and has a buffer of 4 numbers; a frame has 7, so the buffer has to grow. It also checks the frame's one form |
| `nodes/collection_ops.*` | `attr.remove`, its list type `column_name`, and the list of ops in the header's comment |
| `nodes/column_ops.cc` | `column.has_ref` |
| `nodes/frame.*` | New: the arithmetic, the type `frame`, its ops |
| `nodes/prototype.*` | New: prototypes, the list `connector`, `proto.*`, `column.lookup` |
| `nodes/placement.*` | New: the check of the agreed columns and `place.*` |
| `nodes/assembly.*` | New: `read_assembly`, the reader for hosts |
| `source/ubertopo/CMakeLists.txt` | The library `ubertopo_proc` lists each source file: `nodes/frame.cc`, `prototype.cc`, `placement.cc` and `assembly.cc` are added |
| `ids.*`, the text's grammar, `dcc/proc/`, `op_table.cc` | **Not changed** |
| `tests/support/` | The five `read` functions of the test types (three in `proc/types.cc`, two in `proc_elements.h`); a `switch` over cell types in `proc_collections.h`. The test op `test.prototypes` beside the element types of `proc_elements.h`. `body.realize` and `test.stations` for test bodies |
| `tests/support/proc/generator_table.h` | G2's table loses its guessed signatures for these ops, the types `place` and `ref.connector`, and `resolve`. Its type `body` gets functions, because `proto.make.body` refuses a type without them |
| `tests/dcc/proc_generators.h` | The recipe of G2 (`g2_recipe`), of which the groups `pole`, `cross_arm`, `insulator`, `conductors` and `pole_line` use guessed ops: `resolve`, `proto.make` with a material, `connector.add` on a prototype, `place.at` with parent and heights. The list of payload names |
| `tests/dcc/proc_facade.h`, `tests/dcc/test_dcc_proc_collections.cc` | Their lists of payload names get `column_name`, because a host has to name the types of all ops in its table. `proc_generators.h` needs it too |
| `tests/data/proc/` | `g2.graph.txt` and `g2.values.txt` are made again; `placement.*` is new |
| `tests/` | `test_proc_body.cc` and `test_proc_coll_types.cc` call `read` in five places, and use 8 as a cell type that isn't known. `test_proc_cache.cc` and `test_proc_coll_types.cc` call `remove`, `trim` and `object_bytes`. The new column ops get their tests in `test_proc_collections.cc` and `test_proc_columns.cc` |
| New test programs | `test_proc_frames.cc` (stage 1), `test_proc_prototypes.cc` (3), `test_proc_placements.cc` (4), `test_proc_placement_proof.cc` (6), `dcc/test_dcc_proc_placement.cc` (5 and 6) |
| `source/ubertopo/tests/CMakeLists.txt` | An `ut_test` line for each of them. The two of the proof need `UT_PROC_DATA_DIR`, the one with coredcc also `/bigobj`. `test_proc_placement_proof` gets the label `dcc` and goes into `ut_dcc_tests`, as `test_proc_facade` does, so that both sides are compared in one build |

**`read` functions:** there are eight today, three in `proc/` and five in the tests. Stage 1 adds that of `frame` with the old signature, so stage 2 changes nine.

## 5. Stages

One after the other, each for one fresh agent. Each ends with its tests passing, a commit and a push. Stages 1 to 4 can be built and tested without coredcc, except for one line of stage 1.

1. **Frames, and two ops on tables:** the arithmetic, the type, `frame.make`, `frame.split`, the cell type, `column.frame`, `column.split_frame`. Also `attr.remove` and `column.has_ref`, which don't need frames.
   The three test hosts with coredcc have to name `column_name` in this stage already, or they refuse the table of ops (claim 21).
2. **Parts and `read`:** `TypeFns::parts`, the cache and `max_bytes`, the `ReadContext`. No new type. It is a larger stage than it looks, since the cache's interface changes. The sizes that plan 3's tests expect are corrected, with the measured
   sizes beside them.
3. **Prototypes:** the object, `proto.make.TYPE`, the list `connector`, the cell type with its saved form, `proto.entry`, `column.lookup`, `switch.proto`. Tested with a small
   element type of the tests, without geometry. The test op `test.prototypes`. Measured with it: an unchanged run with 10,000 prototypes.
4. **Placements:** the check of the columns, the reader for hosts, `place.set`, `place.at`, `place.connectors`, `place.mate`, `place.move`, `place.offset`, `place.turn`.
5. **Test bodies and the bridge:** `body.realize` and `test.stations`, the payload types `frame`, `proto` and `connector`, G2 rewritten with the real signatures and its files
   made again.
6. **The proof:** the graph of [proof.md](2026-12-24-placement-record/proof.md) as a coredcc document, as text, and run without coredcc; the measurements. Then the documents:
   `procedural-core.md`, `procedural-ir-text.md`, the generators' `nodes.md` and `assemblies.md`, the tasklist, and an outcome beside this plan.

## 6. Risks

| Risk | Way out |
|---|---|
| Nobody checks before a run that a `coll` has the agreed columns | The first op that reads them stops with the missing column, those that exist, and the op that makes it. If that isn't enough, a check of columns before the run can be added for all collections, not only for this one |
| An author makes prototypes deep inside groups, and each depth stores its own | If the measurement of stage 6 shows that it matters, the run's report can count prototypes with equal shapes. That needs a hash over the shape, which has to be built |
| A user column has the name of an agreed one, for example `connector` | The type is checked, and columns that belong together have to come together, so most cases fail. None of the ops that exist uses one of the names by itself [read]. The names are in the documents |
| A graph moves parents after their parts were attached, and nobody looks at the reports | The reader for hosts finds it, but that helps only if the host shows the reports. An editor should show them as warnings of the graph ([host.md](2026-12-24-placement-record/host.md#what-the-reader-reports)) |
| A collection with thousands of different prototypes makes counting parts slow, in unchanged runs too | Measured in stage 3: 2 ms with 10,000 prototypes, and up to 16 ms if ten more tables share them. A way out that isn't built: parts list their own parts, looked up only if the part is new in the run ([prototypes.md](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts)) |
| An author turns or lifts placed parts on purpose, and the reader keeps reporting them | One report for each table and reason, however many rows it has. `attr.remove` of two columns ends it ([record.md](2026-12-24-placement-record/record.md#parts-that-were-moved-on-purpose)) |
| Later bodies can't be turned freely on their grid | Then only `body.realize` is limited, not the record: drawing and simulation use the frame |
| coredcc's instance list looks different from what [host.md](2026-12-24-placement-record/host.md) assumes | The reader for hosts is the only place that changes |

## 7. Stop rule

Stop, write down what was found, and ask, if:
- a stage needs a change of the rule of levels, of the graph text's grammar, or of an owner decision;
- one of the tests P1 to P5 in [tests.md](2026-12-24-placement-record/tests.md) fails because of the design, not because of a mistake in the code;
- a stage needs a change in coredcc or litestl;
- after stage 6, an unchanged run of the proof graph with 1,000 poles takes more than 1 ms, or the cache's estimate is more than 25% off the measured size;
- the files `fence.*` or `facade.*` change.

## 8. What was tried for this plan

Scripts outside the repository, in JavaScript and Python. JavaScript's numbers are the same `double`s as in C++ without contraction. No code of UberTopo was written, built or run. The first check ran the arithmetic in C++.

- **Frames:** all 24 quarter turns, long chains, mirroring, mates in all four combinations of mirrored part and mirrored parent, very long and very short directions, and how far parent and part drift apart when both are moved. The
  numbers are in [frames.md](2026-12-24-placement-record/frames.md#what-was-tried) and [record.md](2026-12-24-placement-record/record.md#the-reader-for-hosts).
- **The proof graph:** the signatures of [ops.md](2026-12-24-placement-record/ops.md) as data, simple versions of the ops, and the rule of levels for ids. The script checked the types of all
  83 links, ran the graph with three seeds, and compared the ends of the wires with positions worked out by hand. They agree bit for bit. A second script with fractions and matrices gives the same.
- **Faulty versions of `place.mate`** and wrong links: [each gives wrong numbers](2026-12-24-placement-record/proof.md#what-the-graph-would-notice).
- **The reader for hosts,** on the cases of [record.md](2026-12-24-placement-record/record.md#moving).
- **For draft 3:** the proof graph again, with the same numbers; several parts on each connector; wires between poles with different connectors; the reader on placed parts and on both sides of its tolerance; `place.turn` for mirrored and unmirrored
  instances; rounding a shift. The results stand beside each topic.
- **What this doesn't show:** that the C++ interfaces fit, how long anything takes, or what a real body needs. No fresh agent has checked the changes of draft 3.

## 9. Claims this plan depends on

Claims 1 to 20 are those of draft 1, so that the results fit. 17 survived, 1 broke, 2 can't be decided before something is built. The second check found nothing against them. Claims 21 to 24 are new in draft 3, and only the author checked them.

| # | Claim | Shown by | Pressure test |
|---|---|---|---|
| 1 | Only ids that a type's `ids` function lists are checked, completed at a group's border and renamed | [read] `proc/ids.cc`: `list_ids`, `cross`, `OutputBook::give` | Survived |
| 2 | A value without listed ids passes a border as the same object, without a copy | [read] `cross`: it renames only if its map isn't empty | Survived |
| 3 | `filter`, `attr.get`, `attr.set`, `attr.join` and `switch.coll` don't look at the type of a cell they only carry | [read] `nodes/collection_ops.cc`; the copying of cells in `CellsBuilder::add_rows` gets the two new types | Survived |
| 4 | Renaming a collection copies the ids and the columns of refs, and shares the others | [read] `nodes/collection_form.cc`: `rename_cells` | Survived |
| 5 | `state.cc` has the op table where it calls `read` | [read] `read_object` in `proc/state.cc` | Survived |
| 6 | An op's key in the cache has its depth and node, so one group at two depths shares nothing | [read] in plan 3's [outcome](2026-12-23-evaluator-core-outcome/stage-8-proof.md); measured there with three depths | Survived |
| 7 | Quarter turns are exact with a quaternion that isn't scaled to length 1, and their products and mirror images are again exact | [run] all 24 turns and all 576 products | Survived |
| 8 | C++ gives the same bits as the script: no fused multiply-add, no fast-math | [read] the top `CMakeLists.txt` sets `-ffp-contract=off` for clang and gcc, and `/fp:precise`. [run] in the pressure test: clang-cl and cl agree bit for bit. gcc and clang on Linux: **not checked** before stage 1 | Survived |
| 9 | `+ - * /` and `sqrt` may be called `Exact` | [read] `OpTier` in `proc/op_table.h` | Survived |
| 10 | `csg::GridPlacement` holds quarter turns, mirrors and shifts by whole steps, and nothing else | [read] `source/ubertopo/csg/input.h` | Survived |
| 11 | `TileFrame::to_local` is exact and `to_lattice` rounds to the nearest step, and halves away from zero. So it isn't what a shift is rounded with ([frames.md](2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid)) | [read] `source/ubertopo/geom/coord.h` | Survived; the second check showed what follows for parts that touch |
| 12 | A pick in coredcc can already carry the number of an instance | [read] coredcc `scene/pick.h`: `PickHit::instance`, `PickSink::instance` | Survived |
| 13 | A payload type needs a C++ type and a name that the host lists, and has no literal | [read] `dcc/proc/payload.h`; coredcc `graph/socket_type.h` | Survived |
| 14 | A list type's key refuses two entries with one name and names both | [read] `name_entries` in `proc/list.h`. An empty key counts as none, so `proto.make` has to refuse it itself | Survived |
| 15 | The links and positions of the proof graph are right | [run] for three seeds, and again for the graph of draft 2, with a second calculation. Stage 6: [run] the built ops give every number bit for bit, for ten seeds | Survived; the second check calculated it a third time |
| 16 | Listing the parts of a value is quick enough to do for each value of every run, unchanged runs included | Stage 2: [run] an unchanged run of the facade with 1,000 walls takes 0.17 ms instead of 0.14 to 0.15. Storing a collection with 10,000 parts in the cache takes about 1.5 ms. Stage 3: [run] an unchanged run with 10,000 different prototypes takes 2 ms, and 8 to 16 ms if ten more tables share the column. With 1,000 it is 0.14 and 0.6 ms. Stage 6: [run] an unchanged run of the proof graph with 1,000 poles in each line takes 0.10 to 0.17 ms | Survived up to about 1,000 different prototypes. [The way out](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts) for more isn't built |
| 17 | Plan 5 can give the faces of a body keys that don't depend on the depth, and that are unique in the body | **Not checked.** Only the later remedy for position 3 needs it | Not decidable yet |
| 18 | A body on a grid can be turned freely and rounded again without breaking its flat faces | **Not checked, and doubtful.** Plan 5 has to decide what `body.realize` does then | Not decidable yet |
| 19 | Generators need no prototype inside a prototype, and no size for single instances, up to plan 7. Plan 8 adds the size | [read] G1 to G3 in the generators document. For the trees of G4 it is an assumption | Survived for G1 to G3 |
| 20 | Draft 1: an instance takes about 150 bytes. Draft 3: about 180 inside its group and about 60 more for each group it left. Measured: 120 to 210 inside its group, and for each group it left about 50 more for each different id that its row names. So up to 45 MB for 100,000 rows that left three groups | Drafts: added up from the columns and from the pairs of 40 bytes in `ids.h`. Stage 6: [run] [the table](2026-12-24-placement-record-outcome.md#stage-6-the-proof) for 1,000 to 100,000 rows | **Broke** in the check of draft 1, and again when it was measured: the pairs for the ids of parents were left out |
| 21 | An op whose type the host didn't name is refused when the graphs are registered, so `column_name` has to be in each host's list | [read] `dcc/proc/kind.cc`: `register_proc_graphs` checks each op of the table | Not tested |
| 22 | With a turn in the instance's own space it doesn't matter whether an assembly is mirrored before or after the turn | [run] 2,000 random cases, within 3 × 10⁻¹⁴ m | Not tested |
| 23 | If a shift is rounded with floor(s + ½), parts whose faces touch still touch | [run] 1,680 pairs at half steps. It needs shifts that differ by exactly a whole number of steps | The second check found the rule; the condition is new |
| 24 | `attr.join` with an empty prefix gives the rows of `series.each` a frame and a connector, once the columns that both have are removed | [read] `attr_join` in `nodes/collection_ops.cc`; [run] in the script | Not tested |

## For the owner

All four questions of the drafts are answered, and the plan is approved (PD-022).

| # | Question | Answer | Decision |
|---|---|---|---|
| 1 | Should an instance be able to have its own size? | Yes, from plan 8 on. Each instance can have any rotation from this plan on | [PD-019](../procedural-decisions.md#pd-019-instances-can-be-turned-from-plan-4-on-and-get-a-size-of-their-own-in-plan-8) |
| 2 | Can an assembly be copied as a whole, as one part? | Yes, from plan 9 on. This plan [leaves room for it](2026-12-24-placement-record/prototypes.md#assemblies-as-parts-plan-9) | [PD-018](../procedural-decisions.md#pd-018-an-assembly-can-be-copied-as-a-whole-from-plan-9-on-2026-12-24) |
| 3 | Do two connectors meet face to face? | Yes | [PD-020](../procedural-decisions.md#pd-020-two-connectors-meet-face-to-face) |
| 4 | Is a part on a mirrored parent mirrored by itself? | Yes, unless the user switches it off: with the input `mirror` of `place.at` for a whole table, or with the column `mirrored` for [single rows](2026-12-24-placement-record/record.md#mirroring) | [PD-021](../procedural-decisions.md#pd-021-a-part-on-a-mirrored-parent-is-mirrored-unless-the-user-says-otherwise) |

**Needs no answer unless you disagree:**
- **Connectors are found by their names,** without a `resolve` node. DEC-025 allows ids from outside only through resolve nodes. I read it as being about ids of elements in a document. A connector's name is given by the graph itself, the
  prototype arrives on a link, and a wrong name stops the run.
- **Children of a removed parent stay where they are.** If a graph removes a pole, its arms hang in the air until the graph removes them too. The run doesn't stop. The host's reader reports those that are attached.
- **A finished prototype can't be opened again.** No node gives back its body or finds its faces. A generator that others build on, such as a building, gives what they need, for example its footprint, as a further output.
- **Moving keeps ids.** A moved table has the same ids as before, so overrides and refs still find their instance. The original and its moved version can't both be shown. For two copies, use the group twice.
- **New in draft 3: a part that was only placed on a connector, and then moved or turned on purpose, is reported** until the graph removes the two columns that name its connector. It is one report for a table, not one for each part.
- **New in draft 3: a turn is mirrored with the instance.** If a node turns parts to the left, a mirrored one turns to the right, as a mirror image does.

## For forge-planner

[host.md](2026-12-24-placement-record/host.md) has what the record needs from the render-geometry capability, and the socket types. Neither blocks a stage of this plan. The two points that would change this plan are
whether an instance can be found again by a key of 128 bits, and whether a mesh can come from something that isn't a block of the document.
