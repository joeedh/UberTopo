# Procedural plan 4: the placement record

- **Status:** draft 2 (2026-12-24), pressure-tested, waiting for the owner. Nothing of it is built. What the test found and what changed: [pressure-test.md](2026-12-24-placement-record/pressure-test.md).
- **Row 4** of the [tasklist](procedural-tasklist.md). It builds on the [evaluator core](2026-12-23-evaluator-core-outcome.md) (plan 3, built).
- **Owner decisions it follows:** DEC-025, DEC-027 and DEC-029 in [decisions.md](../decisions.md); PD-001, PD-002, PD-008, PD-009 and PD-013 to PD-018 in
  [procedural-decisions.md](../procedural-decisions.md).
- **Marks:** [read] means read in the code or a document, [run] that a script outside the repository showed it. Section 9 numbers the claims and says which nobody checked.

**The design by topic,** in [2026-12-24-placement-record/](2026-12-24-placement-record/):

| File | What it has |
|---|---|
| [record.md](2026-12-24-placement-record/record.md) | The columns of a placement, parents, moving, copying, the reader for hosts, mirroring, draw keys, room for joints |
| [frames.md](2026-12-24-placement-record/frames.md) | Position and turn, exact composition, frames against a body's grid |
| [prototypes.md](2026-12-24-placement-record/prototypes.md) | Prototypes, ids inside them, depths, the cache, saved states |
| [ops.md](2026-12-24-placement-record/ops.md) | Every op with inputs, outputs, ids, draw keys and errors; what changes in G2 |
| [proof.md](2026-12-24-placement-record/proof.md) | The graph of the last stage, node by node, with the numbers it has to give |
| [tests.md](2026-12-24-placement-record/tests.md) | The tests by stage and the failure that each one catches; the measurements |
| [host.md](2026-12-24-placement-record/host.md) | For forge-planner: what a list of instances needs from coredcc, and the socket types |
| [pressure-test.md](2026-12-24-placement-record/pressure-test.md) | The 14 findings on draft 1, and what draft 2 changed for each |

## 1. Summary

A power line has a thousand poles, but only two kinds of pole. The generator should make each kind once, and then say where the copies stand. This plan adds the
values and nodes for that.

- **A prototype** is a finished part, such as a pole, together with its connectors. A **connector** is a named place on the part where another part can be
  attached: its position, the direction that points out of the part, and which way is forward.
- **An instance** is one copy of a prototype at one place. The bodies aren't copied. An instance costs about 180 to 300 bytes, a body of 1,000 vertices about 400,000.
- **A placement record** is the row of a table that describes an instance: its id, its prototype, where it stands, whether it is mirrored, and the instance it is
  attached to, if any. It is a row of the tables that plan 3 built (*collections*), so the nodes that filter, join and pick at random work on instances as they are.
- **Parts are put together by names.** "Attach the arm by its connector `base` to the connector `seat` of its pole." If the pole gets taller, the next run puts the arm higher. If there
  is no `seat`, the run stops, and the error says which pole and which names there are.
- **Moving comes before attaching.** A node that moves the poles afterwards leaves the arms behind. The reader that a host uses to show the instances reports such parts.
- **Joints come later** (plan 9), as more columns of the same table.

**Built here:** frames (a position and a turn), prototypes with connectors, the table's agreed columns, six ops that place parts, and a cache that counts a shared part once. All of
it is in `proc/nodes/`, which knows no geometry and doesn't need coredcc.

**Not built here:**

| What | Who has it |
|---|---|
| Real bodies as prototypes: the grid they are on, copies turned into one body, materials | Plan 5. Here a test body stands in for them |
| Stations along a path, wires, sweeps, arrays | Plan 6. Here a test op makes the stations |
| Many instances (100,000 and more) at good speed, and ground heights | Plan 8 |
| Joints that move, their limits, loops of parts, joining two collections (`merge`), assemblies that are copied as a whole | Plan 9 |
| Drawing and picking instances | coredcc's render-geometry capability and forgedcc's renderer ([host.md](2026-12-24-placement-record/host.md)) |
| Overrides that name one element of one instance | A later plan. This one keeps what they need ([prototypes.md](2026-12-24-placement-record/prototypes.md#ids-inside-a-prototype)) |

## 2. The main decisions

| # | Decision | Rejected, and why |
|---|---|---|
| 1 | A placement is a `coll` with agreed columns | A type `place`: filter, join, random choice, switch and feedback would all need a second version. Its one advantage, a check of the link before the run, is replaced by one shared check with clear errors |
| 2 | `frame` always says where the instance is in the collection's own space, never relative to its parent | Relative frames: every reader would have to find all ancestors, and a filtered table would lose them |
| 3 | A frame is a position and a quaternion that is **not** scaled to length 1 | A unit quaternion: a quarter turn needs √½, which isn't a `double`. A 3 × 4 matrix: it can also hold shear, and it drifts |
| 4 | Mirroring is a flag beside the frame. It swaps left and right (y) before the frame applies | A negative scale in the frame, which a turn can't hold |
| 5 | The ids inside a prototype are not listed as ids of the value, so groups leave them alone | Renaming them at each border: a copy of the body for each group it passes |
| 6 | Connectors are a list parameter, and are found by name | `connector.add` as a node from prototype to prototype: a node per connector, though most are constants. `resolve` to a `Ref`: see position 5 below |
| 7 | `place.at` makes exactly one instance per row | A node that sometimes makes one per row and sometimes one per row and parent, as G2's sketch had it |
| 8 | When an op makes new rows from old ones, refs between the old rows become refs between the new ones | A parameter that names the columns to change: one more thing to forget |
| 9 | Mated connectors face each other | Connectors that coincide: each connector would have to know whether it is a plug or a socket |
| 10 | Only `place.mate` attaches a part (PD-009). `place.at` only places it | `place.at` attaches too, as in draft 1: a second way to fasten a part, one that no joint could replace |
| 11 | An op that moves instances keeps their ids. The reader for hosts checks the whole assembly | New ids for each move: overrides and refs would lose their instance. A check in each op: an op doesn't see the other tables |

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
| Scaling instances | Left out; the column name `scale` is refused until it means something. [Question 1](#for-the-owner) |
| Prototypes inside prototypes | Not in this plan, where an assembly is several collections. Plan 9 builds it (PD-018). [What it needs](2026-12-24-placement-record/prototypes.md#assemblies-as-parts-plan-9) |
| A mirrored parent | A part that is placed on its connectors becomes mirrored too, unless `place.at` has `mirror` = false. A mate moves a part and never mirrors it. [Question 4](#for-the-owner) |
| A parent is filtered out | Its children stay where they are, and still name it. No run stops for that; the reader for hosts reports them. To remove them as well, join the parent's flag to the children before filtering |
| Order of evaluation, loops | Parents are rows of an earlier collection, so the graph's order is enough. `place.mate` refuses a parent that is among its own items. A loop through two tables isn't noticed, and does no harm until plan 9 follows chains and checks for them |
| Moving and copying an assembly | Move first, then attach, or move all tables alike. Copy by using the group again ([record.md](2026-12-24-placement-record/record.md#moving)) |
| Frames in `double` and bodies on a grid | The frame works on metres. Only a copy into one body rounds again, by at most half a step of the grid; quarter turns with whole steps are exact, and with other shifts all points move alike ([frames.md](2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid)) |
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
| `nodes/collection.*` | Two cell types more, `Frame` = 8 and `Prototype` = 9, after `Ref`, because files have the numbers. `cell_type_name`, `cell_numbers`, the constructor of `CellsBuilder`, `add_rows`, `finish`, and the three functions that give bytes. `Prototype` needs a case of its own in `finish`, whose default branch divides by `cell_numbers` |
| `nodes/collection_form.cc` | `parts` for `coll` and `column`, their two `read` functions, `write_cells` and `read_cells`. `read_cells` refuses types above `Ref` and has a buffer of 4 numbers; a frame has 7, so the buffer has to grow. It also checks the frame's one form |
| `nodes/frame.*` | New: the arithmetic, the type `frame`, its ops |
| `nodes/prototype.*` | New: prototypes, the list `connector`, `proto.*`, `column.lookup` |
| `nodes/placement.*` | New: the check of the agreed columns, the reader for hosts, `place.*` |
| `ids.*`, the text's grammar, `dcc/proc/`, `op_table.cc` | **Not changed** |
| `tests/support/` | The five `read` functions of the test types (three in `proc/types.cc`, two in `proc_elements.h`); a `switch` over cell types in `proc_collections.h`. `body.realize` and `test.stations` for test bodies; G2's table (`proc/generator_table.h`) loses its guessed signatures for these ops, and its type `body` gets functions, because `proto.make.body` refuses a type without them |
| `tests/dcc/proc_generators.h` | The list of payload names |
| `tests/` | `test_proc_body.cc` and `test_proc_coll_types.cc` call `read` in five places, and use 8 as a cell type that isn't known. `test_proc_cache.cc` and `test_proc_coll_types.cc` call `remove`, `trim` and `object_bytes` |

There are eight `read` functions in all: three in `proc/` and five in the tests.

## 5. Stages

One after the other, each for one fresh agent. Each ends with its tests passing, a commit and a push. Stages 1 to 4 don't need coredcc.

1. **Frames:** the arithmetic, the type, `frame.make`, `frame.split`, the cell type, `column.frame`, `column.split_frame`.
2. **Parts and `read`:** `TypeFns::parts`, the cache and `max_bytes`, the `ReadContext`. No new type. It is a larger stage than it looks, since the cache's interface changes. The sizes that plan 3's tests expect are corrected, with the measured
   sizes beside them.
3. **Prototypes:** the object, `proto.make.TYPE`, the list `connector`, the cell type with its saved form, `proto.entry`, `column.lookup`, `switch.proto`. Tested with a small
   element type of the tests, without geometry. Measured: an unchanged run with 10,000 prototypes.
4. **Placements:** the check of the columns, the reader for hosts, `place.set`, `place.at`, `place.connectors`, `place.mate`, `place.move`, `place.offset`.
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
| A collection with thousands of different prototypes makes counting parts slow, in unchanged runs too | Measured in stage 3 with 10,000 prototypes. A way out: parts list their own parts, looked up only if the part is new in the run ([prototypes.md](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts)) |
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

Scripts outside the repository, in JavaScript and Python. JavaScript's numbers are the same `double`s as in C++ without contraction. No code of UberTopo was written, built or run. The pressure test ran the arithmetic in C++.

- **Frames:** all 24 quarter turns, long chains, mirroring, mates in all four combinations of mirrored part and mirrored parent, very long and very short directions, and how far parent and part drift apart when both are moved. The
  numbers are in [frames.md](2026-12-24-placement-record/frames.md#what-was-tried) and [record.md](2026-12-24-placement-record/record.md#the-reader-for-hosts).
- **The proof graph:** the signatures of [ops.md](2026-12-24-placement-record/ops.md) as data, simple versions of the ops, and the rule of levels for ids. The script checked the types of all
  83 links, ran the graph with three seeds, and compared the ends of the wires with positions worked out by hand. They agree bit for bit. A second script with fractions and matrices gives the same.
- **Faulty versions of `place.mate`** and wrong links: [each gives wrong numbers](2026-12-24-placement-record/proof.md#what-the-graph-would-notice).
- **The reader for hosts,** on the cases of [record.md](2026-12-24-placement-record/record.md#moving).
- **What this doesn't show:** that the C++ interfaces fit, how long anything takes, or what a real body needs. Draft 2's own changes haven't been tested by a fresh agent.

## 9. Claims this plan depends on

The claims are those of draft 1, so that the results fit. 16 survived, 1 broke, 3 can't be decided before something is built.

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
| 11 | `TileFrame::to_local` is exact and `to_lattice` rounds to the nearest step, and halves away from zero. So a shift is rounded before it is added | [read] `source/ubertopo/geom/coord.h` | Survived |
| 12 | A pick in coredcc can already carry the number of an instance | [read] coredcc `scene/pick.h`: `PickHit::instance`, `PickSink::instance` | Survived |
| 13 | A payload type needs a C++ type and a name that the host lists, and has no literal | [read] `dcc/proc/payload.h`; coredcc `graph/socket_type.h` | Survived |
| 14 | A list type's key refuses two entries with one name and names both | [read] `name_entries` in `proc/list.h`. An empty key counts as none, so `proto.make` has to refuse it itself | Survived |
| 15 | The links and positions of the proof graph are right | [run] for three seeds, and again for draft 2's new graph, with a second calculation | Survived |
| 16 | Listing the parts of a value is quick enough to do for each value of every run, unchanged runs included | **Not checked.** Stages 2 and 3 measure it | Not decidable yet |
| 17 | Plan 5 can give the faces of a body keys that don't depend on the depth, and that are unique in the body | **Not checked.** Only the later remedy for position 3 needs it | Not decidable yet |
| 18 | A body on a grid can be turned freely and rounded again without breaking its flat faces | **Not checked, and doubtful.** Plan 5 has to decide what `body.realize` does then | Not decidable yet |
| 19 | Generators need no prototype inside a prototype, and no scaling, up to plan 7 | [read] G1 to G3 in the generators document. For the trees of G4 it is an assumption | Survived for G1 to G3 |
| 20 | Draft 1: an instance takes about 150 bytes. Now: about 180 inside its group and about 60 more for each group it left, so up to about 30 MB for 100,000 rows | Added up from the columns and from the pairs of 40 bytes in `ids.h`, not measured | **Broke**, and is corrected here |

## For the owner

1. **Should an instance be able to have its own size?** Trees are the case: a forest looks better if each tree is a little larger or smaller.
   - *Not now:* a graph makes a few prototypes of different sizes and picks one for each tree. Each size is a full copy of the body: ten sizes of a tree take ten times its memory. Walls keep their thickness, and a part always fits its connectors.
   - *One factor for all directions:* a forest needs fewer prototypes. But a branch of 5 cm would become 7 cm, which matters to a simulation, and a scaled pole's connectors no
     longer fit an unscaled arm.
   - **Recommendation: not now.** The name of the column is reserved, so it can be added in plan 8 without changing the meaning of an old graph.
2. **Can a part be built from other parts, as an assembly that is copied as a whole?** **Answered: yes, in plan 9** (PD-018 in [procedural-decisions.md](../procedural-decisions.md)).
   - Until then a pole, its arm and its insulators are rows of three tables that refer to each other. A thousand poles with one arm and two insulators are 4,000 rows. The bodies are shared either way.
   - Plan 9 needs it for a gate with its posts, or a mast with its camera, and builds the joints. Each copy needs its own joint values, so the two are designed together.
   - This plan builds nothing for it, but must not block it ([prototypes.md](2026-12-24-placement-record/prototypes.md#assemblies-as-parts-plan-9)).
3. **Do two connectors meet face to face?** Each connector has a direction that points out of its part, like the pins of a plug and the front of a socket.
   - *Face to face:* the two directions point at each other. An author describes a part without knowing what it will be attached to.
   - *The same way:* the two frames simply coincide. The calculation is shorter, but one of the two connectors has to point into its own part.
   - **Recommendation: face to face.** Changing it later would turn every part that is already mated upside down, so it should be settled now.

4. **Should a part on a mirrored parent be mirrored by itself?** A mirrored pole is one whose left and right are swapped, for example on the other side of a street.
   - *Yes:* a mirrored pole gets mirrored arms, and a whole line can be mirrored without thinking of each part. It is wrong for a sign with text, which would get mirror writing, and for a gate, which would open the other way. For such a
     part, `place.at` has the input `mirror`: with *false* the part isn't mirrored, and it still meets its connector.
   - *No:* signs and gates are right, but every arm on a mirrored pole has to be mirrored by an extra node, and a forgotten one puts the long side of the arm on the wrong side.
   - **Recommendation: yes,** with `mirror` = false for the parts that must not be mirrored. A node that mirrors a finished assembly still mirrors its signs; such signs have to be added after it.

**Needs no answer unless you disagree:**
- **Connectors are found by their names,** without a `resolve` node. DEC-025 allows ids from outside only through resolve nodes. I read it as being about ids of elements in a document. A connector's name is given by the graph itself, the
  prototype arrives on a link, and a wrong name stops the run.
- **Children of a removed parent stay where they are.** If a graph removes a pole, its arms hang in the air until the graph removes them too. The run doesn't stop. The host's reader reports them.
- **A finished prototype can't be opened again.** No node gives back its body or finds its faces. A generator that others build on, such as a building, gives what they need, for example its footprint, as a further output.
- **Moving keeps ids.** A moved table has the same ids as before, so overrides and refs still find their instance. The original and its moved version can't both be shown. For two copies, use the group twice.

## For forge-planner

[host.md](2026-12-24-placement-record/host.md) has what the record needs from the render-geometry capability, and the socket types. Neither blocks a stage of this plan. The two points that would change this plan are
whether an instance can be found again by a key of 128 bits, and whether a mesh can come from something that isn't a block of the document.
