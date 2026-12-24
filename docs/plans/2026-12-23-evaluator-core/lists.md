# Evaluator core: lists of records

Part of [procedural plan 3](../2026-12-23-evaluator-core.md), draft 3. Follows PD-010. Paths are in `source/ubertopo/`.

## What coredcc can do

- `PropertyDef::listProp(name, structProp(…))` is accepted as a value parameter of a graph node [read, and run in an experiment].
- `core.list.insert`, `remove` and `move` work on such a parameter, by a path like `graphs["g"].nodes[#1].params.corners`. Each is
  one undo step, redo works, and the topology's serial doesn't move [run].
- An index is a place, not an identity: after an insert, entry 2 is another entry.
- `core.list.insert` with `from` copies the whole entry, its key included [run].
- **A stored list that no longer fits its definition reads as empty.** `GraphDef::paramValue` returns the default and doesn't say so. One
  field that was removed is enough [run].

## In the op table

`OpTable::add_list(ListDef)`, like `add_feedback`. A `ListDef` has:
- a type name, such as `corner`;
- its fields, each with a name, a type and a default: bool, int, float, string, vectors and enums. No `Ref` (DEC-025), no opaque type, and
  no list inside a list;
- optionally the name of a `key` field, an int or a string.

**Refused field names:** `length`, `active` and `before`. coredcc refuses the first two for sockets and parameters, and the third is an
input of `NAME.add`. `proc/` refuses them itself, so the mistake shows before a host registers the types.

**Names have to be free.** `add_type` refuses a second type of the same name, and `tests/dcc/proc_generators.h` has enums called `corner` and `segment`. Stage 2
renames those enums.

It adds:
- **The type,** of the new kind `List`. It is allowed as a value parameter and on links, group interfaces included. An input of the type
  without a link can only be `none`, because coredcc's payload sockets have no literals.
- **The op `NAME.add`:** optional input `before` of the list type, one input for each field, output `items`. An enum field is a value
  parameter until coredcc has enum sockets (PD-011).

**The value** is a counted object, as a body is. `Value` holds a pointer to it, and `add_list` supplies the five `TypeFns` (a list has no
ids, so `ids` gives none and `rename` returns the same object). So a link carries a list in the way it carries a body, and only
the parameter side is new.

## A list and a chain together

- An op that takes a list has a value parameter of the type and an optional input `before` of the same type.
- Its list is `before`, followed by its own parameter. `OpCall::records()` returns the two as one list.
- An entry with a linked number is a `NAME.add` node, linked into `before` (PD-010).
- The order is always that of the chain. Literal entries that stand before the last linked one need `NAME.add` nodes too.

**What that saves,** counted in `tests/dcc/proc_generators.h`:

| | Entry nodes now | Entries with literals only (PD-010) | Entry nodes that go | Left |
|---|---|---|---|---|
| G2 | 25 | 15 | **13**: insulator 8, rules 4, the cross-arm's last corner | 12 |
| G3 | 25 | 18 | **17**: segments 5, grades 4, rules 3, shoulder widths 4, the turning lane's last width | 8 |

PD-010 says that a list could replace 15 and 18. Those are the entries with literals only. Three of them stand before a linked entry and
stay nodes, so the correct numbers are 13 and 17. The decision doesn't depend on the difference.

**Lanes:** `road.lane` stays an op with a chain, and its widths become a list parameter. In G3 all three lanes have a linked number, so
lists inside lists would save nothing there.

## Keys and places

- `records()` gives every entry a **ready discriminator**: a hash with a tag for "key" or "place" and then the key or the place. An op
  that makes ids from entries uses it and never sees the choice. So key 1 and place 1 can't give the same id.
- Key 0 or an empty string means "no key". This is needed because `core.list.insert` adds an entry with default values. Such an entry
  goes by its place in the joined list, `before` included, and the bridge warns that its id isn't stable.
- Two entries with the same key are an error that names both, for example "entries 1 and 4 have the key 7". Within a parameter
  `check_values` finds it, across `before` and the parameter `records()` does. Duplicating an entry in the editor therefore gives this error
  until the user changes the key.

## In the values text

The graph text doesn't change, because value parameters have no line there. A list stands **among the `value` lines**, in the place
its parameter has:

```
value d1/29.closed true
list d1/30.corners corner 2 at key
  row 0 0 1
  row 0.5 0 2
```

- After the type and the number of entries come the names of the fields. The reader refuses names or an order that the op table
  doesn't have. Otherwise two float fields that changed places would be read wrongly without an error.
- One entry is one line, so a changed entry changes one line.
- `list`, `grid` and `row` become reserved words for the names of snapshot types.
- **Limit:** 65,536 entries in a list, also after joining.
- **Hash:** the type's name, the names of the fields, the number of entries, and each value as today (bits of floats, names of enum items).

## The bridge

- `property_of()` in `kind.cc` gives a `listProp` of a `structProp`, `value_of()` reads it, and `same_value()` compares entries.
- **A stored value that doesn't fit is an error.** `read_definition.cc` and `bridge.cc` call `paramValue` now, so they would run a graph with
  the default. The bridge will coerce `GraphNode::param()` itself and fail with the node and the parameter. This applies to all
  parameters (question 4 for the owner).
- **The error says what an edit would do:** "the stored list doesn't fit the type corner; editing it here replaces the stored value". In the
  experiment, two stored corners and one `core.list.insert` left a list with one new corner. Undo brought the two back.
- **A field that was added** gets its default in old entries, without an error. That is intended. It changes the hash, so the op runs again.
- **Payload types.** A coredcc socket without literals needs a C++ type of its own (`addPayloadType<T>`, with the name in
  `PayloadTraits<T>`), and a list type is made at run time. Until coredcc can register such sockets by name, a template in `dcc/proc/` makes a
  type for each name, and the host lists the names of its list types and of `coll` and `column`. `Nothing<I>` in `tests/dcc/proc_generators.h`
  already works this way for the test types. If one is missing, registering the node types fails and names it, as now.

## Places that assume "literal or object"

`has_literal` is `kind <= Enum`, and several places take everything else for an object or a block pointer. The stage ends when each has been
changed or has a test that shows it needs no change:

| Place | What to do |
|---|---|
| `op_table.cc`: `add_type`, `insert`, `valid_default`, `check_value` | Accept `List` and `Grid` as value parameters, and never as structural ones |
| `op_table.cc`: `insert`, which refuses snapshot sockets | Refuse `Grid` sockets too; allow `List` |
| `op_table.cc`: `add_feedback` | **Refuse `List` and `Grid`.** No generator feeds one back, and `state.cc` writes only literals and objects of ops |
| `check.cc:292` | Refuse `Grid` as the type of an interface socket. That a snapshot has to be a value parameter is checked in `op_table.cc`, not here |
| `datum.cc`: `hash_value` | Cases for both kinds: the object's own hash |
| `values.cc`: `is_snapshot` and the two passes | `list` lines in the first pass, `grid` lines in the second, with the snapshots |
| `run.cc`: `prepare`, `call_op` | A parameter takes the pointer and its hash, without a copy. An output of a list type goes the way of objects |
| `dcc/proc/bridge.cc`: `collect` | It takes every parameter without a literal for a block pointer. A list isn't one |
| `dcc/proc/kind.cc`: `property_of`, `check_socket`, `node_type` | The list property; no snapshot kind is looked for |
| `line_reader.cc`: `read_literal`; `write_graph.cc`: `append_literal` | Their default branch takes the new kinds, and the writer writes nothing and says nothing. Refuse them there |
| `state.cc`: `read_state` | Refuse a list or grid type, with a hostile state text as the test. A text can name one though `add_feedback` refuses it |
| `op_call.h`: `param()` | `grid(i)` for grids, see [grids.md](grids.md#the-type) |
| `run.cc`: `call_op`, the document's ids from `rows` | No change; a test shows it |
| Values made from a type alone: `zero()` in `dcc/proc/bridge.cc`, default `Value`s | A null list is the empty list, a null grid the empty grid. `hash_value` and `check_value` treat them so |
| `dcc/proc/bridge.cc`: `KeptSnapshot`, `snapshot()`, `take_snapshots()` | A grid pointer beside the rows |
| `dcc/proc/kind.cc`: `proc_socket_name` | A name for list types. Without it `check_socket` says that coredcc has no socket for the type |
| `dcc/proc/read_definition.cc` | An open input of a list type is `none` |
