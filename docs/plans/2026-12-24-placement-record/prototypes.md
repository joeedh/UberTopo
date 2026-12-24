# Placement record: prototypes

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3.

## The value

The opaque type `proto` has one object, `Prototype`:

| Part | What it is |
|---|---|
| Content | A value of an opaque type, such as a body, with the levels and pairs of its ids (a `Datum`) |
| The content's type | Its name and its functions (`TypeFns`) |
| Connectors | Sorted by name. Each has a name, a kind and a frame |

- **`proc/` doesn't know what a body is.** It only holds the value and calls the type's functions. So prototypes live in `proc/nodes/`.
- **A host says what can be a prototype:** `add_prototypes(table, type)` adds the op `proto.make.TYPE`, as `add_switch` adds `switch.TYPE`. All such ops give the same type, `proto`, so one collection can
  hold prototypes with bodies and with something else. An op that needs a body says so if it gets something else.
- **What it refuses as content:** `coll`, `column` and `proto`, lists, every kind that isn't `Opaque` (so also a `Ref`), and a type without functions, such as `body` in the table of G2 today.
  - `coll` and `column` can have cells of prototypes, so they would allow prototypes inside prototypes, without an end when a file is read. Plan 9 allows them in a limited form ([below](#assemblies-as-parts-plan-9)).
  - A type of the host's own that holds a prototype can't be noticed. That is the host's fault.
- **Its hash** covers the content's type, the content with the levels of its ids, and the connectors.
- **For sharing a mesh** a host uses the content's own hash. Two prototypes that differ only in their connectors then share one. The hash covers the ids too, so equal shapes made at two depths have two
  ([below](#the-same-prototype-at-two-depths)).
- **Materials** are not part of it. A face's material is an attribute of the body (plan 5), and a material for a whole instance is a column.

**Rejected: a store of prototypes beside the values, and only a hash in the table.** A value in the cache or in a state would then depend on something it doesn't contain, and could outlive it.

## Connectors

A connector is an entry of the list type `connector`:

| Field | Type | Default | Meaning |
|---|---|---|---|
| `name` | `string`, the key | – | How it is found. Must not be empty |
| `kind` | `string` | "" | Free text for choosing several at once, such as `insulator` |
| `at` | `vec3` | 0 0 0 | The position in the prototype |
| `x` | `vec3` | 1 0 0 | The direction that lines up |
| `z` | `vec3` | 0 0 1 | The direction out of the part |

- **Constants are entries of a parameter,** so an arm with three connectors is one node. A connector whose numbers are calculated comes from `connector.add`, which every list type gets by itself (plan 3).
- **Directions, not a quaternion:** "down" is `0 0 -1`. People can read it, and it is exact.
- **None is guessed from a face.** The graph that makes the part declares them ([assemblies.md](../../design/procedural-generators/assemblies.md#recommendation)).
- **A connector follows the part:** its position is calculated from the same numbers as the body.

## Ids inside a prototype

- **They are sealed.** `proto` lists no ids. The evaluator checks and renames only listed ids, so a prototype goes through any number of groups as the same object. Making 1,000 instances in a group renames
  1,000 rows and no body. For comparison: renaming one body of 8,000 vertices costs 0.44 MB (plan 3).
- **They aren't unique outside.** The pole group used twice, for a pole of 8 m and one of 10 m, gives two prototypes whose faces have the same inner ids. That is no fault: an inner id is only ever used
  together with an instance.
- **An element of an instance is the pair (instance id, inner id).** The instance leads to the prototype, and the inner id to the element in it. This is the same kind of pair as at a group's border.
- **`body.realize`** makes a new id for each element from this pair, with `make_id(instance, inner)`.
- **A `Ref` alone never addresses the inside of a prototype.** Only the pair (instance id, inner id) does. An op that gets a bare `Ref` and a prototype refuses, and doesn't look the id up. No op of this plan takes both.
  - **It could find a wrong face.** Example: the group `pole` stands in a graph as node 1, with a height of 8 m, and as node 2, with 10 m. Node 1 has a further input, to which the prototype of node 2 is linked. Inside node 1 the
    top face of the box has the id X. The sealed prototype of node 2 has X too, for the top of the other pole. A lookup would find that one.
  - A body on a link doesn't have this problem, since its ids are renamed at each border.
  - Whoever needs a place on the part declares a connector.
- **The content never comes out again.** No op gives back the body in a prototype. It would come back at another depth with ids of the wrong level. So a generator that others build on gives what they need, such as
  a footprint, as a further output beside the prototype.

**What an override will need later** is all there: the instance's id with its levels and pairs is in the collection's book, and the content's book is in the prototype. The state text saves both.

## The same prototype at two depths

A node's depth in nested groups is part of every id it makes. So one group that makes an arm, used at depths 2 and 3, gives two arms with equal shapes and different inner ids. In the proof graph,
6 prototypes are made where 4 shapes exist [run].

**What can be done without changing the rule:**

| Way | Effect | Cost |
|---|---|---|
| Make the prototypes in one place and pass them into the groups | One body, one mesh | The groups get an input more. **Recommended**, and stated in the guide for authors |
| Instances of a group at the *same* depth | They share everything already | None |
| Later: `proto.make` names inner elements by draw keys that don't depend on the depth, once plan 5 gives faces such keys | Equal content at every depth: one body, one mesh. The ops that make the body still run once per depth | The keys have to be unique in the body, which nobody has checked |
| A host shares meshes by shape, without the ids | One mesh, several bodies | A second hash, over the shape alone. It doesn't exist and would have to be built |

**What it costs otherwise:** for k depths, k times the work, the body and the mesh. For a part of 1,000 vertices that is about 0.4 MB for each further depth.

**Rejected:** evaluating a group that has no inputs with ids as if it were at depth 0. It would share everything, but it changes the rule of levels, and the same group would get other ids once it gets an input
with ids.

## In a collection

The new cell type `Prototype` holds each different prototype once, in the order of first use, and a number for each row.
- **Its hash** is made from the hash of each row's prototype, so the order of the list inside doesn't matter.
- **`filter`** keeps only the prototypes that its rows use.
- **Different prototypes in one collection:** `random.pick` gives a name for each row, `column.lookup` finds the prototype of that name in a table from `proto.entry`, and `attr.set` puts it into the column.

## The cache counts parts

**The problem:** before stage 2 the cache counted each object once, but a collection counted all its columns as its own. Two collections that share columns counted them twice. That made the estimate 29% too high for a cache with
5 tables of 5,000 rows (plan 3), and 62 to 80% too high for the facade (measured in stage 2).
With prototypes it would be far worse: five collections with the same poles would count the poles' bodies five times.

**The change:**

```cpp
struct Part {
  const Object *object;
  /** Of this object alone, without its own parts. Called only if the object isn't counted yet. */
  int64_t (*bytes)(const Object &object);
};
struct TypeFns {
  ...
  /** The estimate, without what parts() lists. */
  int64_t (*bytes)(const Object &v);
  /** All counted objects in it, also those inside other parts. Optional: a type without it has none. */
  void (*parts)(const Object &v, Vector<Part> &out);
};
```

- **`coll`** lists its ids, its draw keys and the cells of each column; for a column of prototypes also each prototype and its content. **`proto`** lists its content, and the content's book if that has levels or pairs, because several prototypes and the value on the link can share it. **`column`** lists its rows and cells.
- **The cache** counts a part like an object it holds: with the first holder its bytes are added, with the last they go. When it throws out an entry it lists the parts again, while the entry still holds them. A `Datum` has
  only the number of its type, so `Cache::remove`, `Cache::trim` and the private `remove_at` get the op table, as `insert` does.
- **`max_bytes`** counts in the same way, with the set of objects it has already.
- **A body** that is both a value on a link and the content of a prototype is one object, and counts once.
- **The cost** is one lookup for each part: about 5 to 25 for a collection.
  - **In the cache** once when a value is stored, and once when it goes.
  - **For `max_bytes`** once for each different value of each run, also if the cache had it: `Runner::count` starts every run with an empty set.
  - A table with 10,000 different prototypes needs about 20,000 lookups, in an unchanged run too, and so does every other table that shares the column.
  - **Measured in stage 3** with `test_proc_prototypes --measure`, an unchanged run in ms, from two rounds. "With levels" means that the ids of each content come from outside the group, so its book is a third part:

    | Different prototypes | One table | One table and ten that share its column |
    |---|---|---|
    | 1,000 | 0.14 | 0.6 |
    | 10,000 | 1.9 to 2.1 | 8.5 to 15.8 |
    | 10,000 with levels | 4.2 to 4.6 | 16 to 21 |

    The first run with 10,000 takes 45 ms, and 170 ms with the ten tables.
- **If that is too slow:** parts list their own parts, and these are looked up only if the part itself is new in the run. The cells of a column of prototypes would be such a part. Tables that share the column then pay
  for it once. Counting a whole palette as one part isn't a way out: two palettes with one pole would count its body twice.
  It isn't built. It needs a function in `Part` that lists the parts of a part, and the recursion in `Cache::insert`, `Cache::remove_at` and `Runner::count`: small, but a change of the interface of `object.h`.
- **Refs** stay in the bytes of their cells. No op shares them with anything else [read].

## Saved states

A state is saved as text, and a collection in it as bytes. A prototype is saved as: the name of the content's type, the content's own bytes, the depth, levels and pairs of its ids, and the connectors. A column has its
prototypes once, and then the numbers.

- **`read` gets two things more,** in one struct: `ObjectPtr (*read)(const ReadContext &from, std::string_view bytes, string &why)`.
  - **The op table,** to find the content's type by its name.
  - **The greatest depth,** `Limits::max_depth`, to check the depth that the bytes give for the content. `read_state` has both, and passes them on through `read_object`, which gets the limits for it.
- **`write` needs no table,** because a prototype holds the functions of its content.
- **What `read` checks:** the type exists and has an op `proto.make.TYPE`; the content's own `read` accepts the bytes; the depth is from 0 to the greatest depth; the levels and pairs fit the ids, with the check that `read_state` uses
  (`check_book`); the names of the connectors are sorted, different and not empty; the frames are in their one form; the numbers of the column are in range.
  - A content without ids has the depth 0, whatever the depth of its group. Its hash doesn't have the depth, so two texts would have one hash otherwise.
- **One form for a column:** every prototype is used, they stand in the order of first use, and no two are equal. Otherwise two different texts would have one hash.
- **It can't nest without end:** none of the types of this plan that can hold a prototype is allowed as content, so reading goes one step down.
- **Size:** a state with prototypes contains their bodies. Growing plants over many runs with fed-back prototypes would write them each time. A graph should feed back the collection from before the prototypes were set, and set them again in each run.

**Rejected: refusing prototypes in feedback.** Feedback is allowed for a type (`add_feedback`), and a `coll` with prototypes has the same type as one without. `write` can't report an error either, so the run would fail late.

## Assemblies as parts (plan 9)

The owner decided that a finished assembly can become one part and be copied as a whole, and that plan 9 builds it (PD-018). Nothing of it is built here. The second check looked at it by reading:
nothing in this plan's storage stands in the way. Plan 9 has to check it again.

**What plan 9 has to settle:**

| Topic | The question |
|---|---|
| Content | A prototype whose content is the tables of an assembly. Today `add_prototypes` refuses that. An assembly is several tables, but a prototype has one content: either `merge` comes first, or a new type that holds several tables |
| Naming an element | A path: the instance of the assembly, the instance inside it, the element in its body. Now it is one pair |
| Joints | Each copy needs its own values, for example how far its gate is open. So the values belong to the copy and not to the shared assembly: as columns of the copy's row, or in a table beside it |
| Connectors | Which connectors of the inner parts the assembly offers to the outside, and under which names. No op makes a list of connectors from the rows of a table yet |
| Connectors on moving parts | A connector on an inner part that moves, such as a camera on a turning mast, stands elsewhere in each copy. `place.connectors`, `place.mate` and the reader for hosts take connectors from the prototype alone, so all three have to change |
| Reading a file | A greatest nesting, checked while reading |
| Counting and drawing | Shared parts are counted once at every level. The host needs a list inside a list, or gets the instances written out ([host.md](host.md)) |

**What this plan does so that it stays possible:**
- `coll` as content is refused with an error. Allowing it later changes no graph that runs today.
- An instance's row says nothing about what its prototype holds, so the agreed columns keep their meaning for an assembly. The joint values of each copy have to be added. All names that start with `mate_` are reserved, so there is room for them.
- An attached row has `mate_connector` and `mate_offset`, from which the frames of the inner parts can be calculated again.
- Prototypes keep the levels and pairs of their content's ids, so a longer path can be built from the same pairs.
