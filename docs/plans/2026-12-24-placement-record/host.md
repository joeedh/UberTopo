# Placement record: for forge-planner

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3. It says what a list of instances needs from coredcc's render-geometry capability, which has no plan for them yet, and which socket types a document needs.
coredcc was read at `bd20970`.

## What a generator has to show

- **Collections of instances,** such as 1,000 poles, 1,000 arms and 2,000 insulators, with 4 prototypes in all, and bodies of their own (walls, wires).
- **Each instance:** an id of 128 bits, a prototype, a position and turn in doubles, a mirrored flag, and named attributes.
- **They are derived.** The document holds the graph, not the instances. They would be shown through a Transient block, as the strategy says (07-ubertopo-kernel.md).
- **Decided already** (strategy, decision 15): the capability carries instances as a list of transforms over a prototype's mesh, for forgedcc's renderer and for Unreal.

## What the list should have

| Topic | What the record needs | Why |
|---|---|---|
| **The mesh of a prototype** | A block gives a list of prototypes, each with the same functions as a block's own geometry now (`version`, `fill`, `changes`). It doesn't have to be a block of the document | A prototype is a value of a run. As a block it would have a name, an undo history and a user count that nobody wants |
| **A key for each mesh** | 128 bits, equal for equal content, also in two blocks | Two tiles or two generators with the same pole should upload one mesh. UberTopo has a hash for this, with [a limit](#equal-shapes-with-different-keys) |
| **The transform** | 3 × 4 `float` for each instance, relative to one origin in `double` for the list | At 1,000 km from the origin a `float` is off by 3 cm. UberTopo's frame is made into this matrix |
| **Mirroring** | Only the determinant's sign, no flag beside it. The list's documentation says that a negative one turns the winding over | One fact in one place. forgedcc's renderer goes by the determinant already |
| **Keys and order** | For each instance a key of 128 bits. The order is the graph's and can shift by one when a row is added | A selection, an override and an upload of only what changed all need the key |
| **Changes** | Between two versions: which keys came, went, moved, or got other attributes. "Everything" is a valid answer | A gate that moves shouldn't upload 100,000 trees |
| **Attributes for each instance** | Named arrays of `float` with 1 to 4 numbers, and integers. A material reads them by name, like a mesh's attributes. Text stays with the block | Color variation, age, wetness. A material by name is the host's matter |
| **Materials** | A prototype can have several: a number for each face and names for the numbers. An instance can replace all of them by one | A pole of timber with a steel cap. Now one block has one material |
| **Bounds** | Of each prototype. The renderer calculates those of the instances | Otherwise 100,000 boxes are passed for nothing |
| **Large numbers** | Arrays, not a call for each instance. 100,000 in one block should work, and more in several blocks (tiles) | A stand of trees (G4). With 48 bytes for a matrix and 16 for a key, 100,000 take 6.4 MB |
| **Several lists in one block** | Allowed, or the block joins them. Keys differ between lists: UberTopo's reader refuses one id in two tables | Poles, arms and insulators are three collections |

**Not needed now, but certain to come: assemblies as parts.** The owner decided that a finished assembly, such as a gate with its posts, can be copied as a whole, and that UberTopo's plan 9 builds it (PD-018).
- The first version of the list doesn't have to support it. Its design should leave room, because a later change also touches the renderer.
- **Two ways to draw it:** a prototype holds a list of instances instead of a mesh; or UberTopo writes out all inner instances, each with its own matrix, and the list stays flat.
- **What has to fit either way:** a pick and a selection name an instance by a path of keys and not by exactly one, and each copy can have its own joint values.

**Not needed now, but certain to come: a size for each instance,** in UberTopo's plan 8 (PD-019). It isn't decided whether that is one factor for all directions or one for each. The 3 × 4 matrix can hold both. With different factors the normals need a matrix of
their own, and a mirrored flag that is read from the determinant still works.

### Equal shapes with different keys

- **The hash of a body covers its ids,** and an id contains the depth of the group and the node that made it.
- **So two prototypes with one shape have one key only if** the same definition made them, at the same depth, before they left a group as bodies. A pole made at depth 1 and the same pole made at depth 2 are two keys and two meshes.
- **The way round it** in a graph is to make prototypes in one place and pass them in ([prototypes.md](prototypes.md#the-same-prototype-at-two-depths)). Two generators can't do that with each other.
- **A key over the shape alone** would find all equal meshes. It doesn't exist and would have to be built, by UberTopo. The capability doesn't need to know which of the two hashes it gets.

## What the reader reports

UberTopo's reader for hosts takes all tables that are shown together ([record.md](record.md#the-reader-for-hosts)).
- **It gives no list** if one id is in two tables.
- **It reports,** together with the list, attached parts whose parent isn't there, attached parts whose connectors don't meet, and parts that were only placed and no longer stand on their connector.
- **One report for each table and reason,** with the rows. An editor should show those about attached parts as warnings of the graph, and the others as hints, since they can be [meant](record.md#parts-that-were-moved-on-purpose). No interface in coredcc is asked for yet.

## Picking

- `PickHit::instance` and `PickSink::instance` exist, as a number of 32 bits. The block says which number is which instance, as with faces.
- **What it has to mean:** `instance` is the place in the list of the version that was drawn, and `element` the face in the numbering of the *prototype's* mesh. The block turns both into the pair (instance id, id in the prototype).
- **Points and normals** are calculated in the object's space, says `pick.h`. For an instance they have to go through its matrix too, and a mirrored one turns the normal over. That is the place for a test.
- **Boxes:** picking by a rectangle has to give instances without going through all faces of all of them.
- **The question for the capability's plan:** can an instance be selected in the editor, and what does the selection store? This record offers the key. Something that stores the place would select another pole after an edit.

## Faces on the screen

A block's mesh can have face numbers up to 16,777,215 (coredcc `docs/render-geometry.md`). With instances a pixel has to give the object, the instance and the face. How the renderer stores that is its own matter
(Track C) and doesn't affect the record.

## Socket types

All are payloads without a literal, registered under names with the prefix `proc.`:

| Socket type | What | State |
|---|---|---|
| `proc.coll`, `proc.column` | Collections, instances among them, and columns | Used since plan 3 |
| `proc.frame` | A position and a turn | New |
| `proc.proto` | A prototype, whatever it holds | New |
| `proc.connector` | A list of connectors, on links between `connector.add` and `proto.make` | New, a list type |
| `proc.choice`, `proc.column_name` | The list types of `random.pick` and `attr.remove` | The first is used since plan 3, the second is new. A host has to name them although most graphs have them only as parameters: `register_proc_graphs` refuses an op whose types aren't there |
| `proc.body` | A body | Test type now, real in plan 5 |

- **No socket type for one connector and none for an instance:** a connector is found by its name, a string, and an instance is a row.
- **`mate` is an enum parameter,** not a socket.
- **Now each needs a C++ type** that `add_proc_payloads<"frame", "proto", "connector", "column_name">` makes, and the host has to list the names. The plan for payload sockets registered by name, which is being written, would end that. What it has to allow for this
  record: a name that comes from an op table at run time, a list type and an opaque type alike, and no literal. What it can't do, says forge-planner: notice that two kits mean different types by one name, since such a type has only its name. The first kit owns the name, and a second registration gets
  the same type. If two op tables are ever registered in one host, UberTopo has to compare them itself, because only the op table knows what a type is. Nothing does that today, and this plan has one table.
  **Done** (2026-12-24, after this plan): `register_proc_graphs` registers the types from the op table, and a host names none. For enums it compares the items. For the other types it compares nothing, as before.
- **`mat4` and `quat` aren't used,** though coredcc has them with a literal. `mat4` can hold shear, `quat` has no position and usually length 1, and `proc/` has neither type. A gizmo that writes a position and two directions into the
  inputs of `frame.make` would do.

## What this plan assumes, and would change if it were otherwise

1. An instance can be found again by a key of 128 bits, not only by its place in the list.
2. The mesh of a prototype can come from something that isn't a block of the document.

**Forge-planner's answer** (2026-12-24, from reading coredcc `8e43524`): both can be had, and neither exists yet. The instance list has no plan in coredcc, and that plan will need the owner's approval.
- **The key:** the list gives the key for a place. Whether a selection in the editor stores the key is still open there.
- **The mesh:** two conditions for UberTopo's block. It keeps the prototypes alive and gives them again when asked, because nobody may store the interface. All calls come on the thread that owns the `Library`.
- The renderer needs a second way in, since `GeometryBuffers::update` takes a block today.


If one of them can't be had, UberTopo can still draw instances: one block for each prototype, and a table in the block from places to ids. Selections would then have to be translated after each run.
