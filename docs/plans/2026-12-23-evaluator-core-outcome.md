# Evaluator core: outcome

- **Status:** stages 1 and 2 of 8 are built (2026-12-23), on the branch `procedural/evaluator-core`.
- The plan is [2026-12-23-evaluator-core.md](2026-12-23-evaluator-core.md). Each stage adds a section here.

## Stage 1: lists of records in `proc/`

**What was built**
- The kind `List`, `OpTable::add_list(ListDef)`, and the op `NAME.add` for each list type.
- `proc/list.h` and `list.cc`: `List`, a counted object that never changes, and `ListBuilder`, which makes one. An entry's values are
  stored in three arrays of the list (whole numbers, floats, strings), not as a `Value` each. The list is hashed once, when it is made.
- `OpCall::records(param, before)`: the joined list, and for each entry a name to make ids from. Key and place have different tags.
- The lines `list` and `row` in the values text ([procedural-ir-text.md](../design/procedural-ir-text.md)).
- `tests/test_proc_lists.cc`.

**The graph text, its reader, and the fence files with their hashes are unchanged.**

**Differences from the plan, or details that it left open**
- **Entries are counted from 0** in messages, as in coredcc's paths (`corners[2]`). The plan's example doesn't say.
- **An error across `before` and the parameter** also says how many entries came from `before`, and which node gave them.
- **`TypeKind` and `ValueFault` moved** from `op_table.h` to `value.h`, since `list.h` needs them. `ValueFault` has a new member, `TooLarge`.
- **A list belongs to one type object of an op table.** Copies of a table share it. A table that is made anew makes new types, and
  refuses lists of the old ones as a wrong type.
- **`append_literal()` returns whether the type has literals.** `read_state()` refuses all types without a form in the state, not only lists.
- **`OpCall::fail()` keeps the first error.** Before, a later call replaced it. `records()` reports its own error, which would be lost
  if the op's function then failed too.
- **`OpCall` has `table()` and `op()`,** which `NAME.add` needs to know its fields.
- **In `dcc/proc/kind.cc`** only a `case` and a message were added. Until stage 2 the bridge refuses an op with a list, with a reason.

**The places in `proc/`** from the table in [lists.md](2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object).
"Test" means that the code needed no change and a test shows it. All of these tests are in `test_proc_lists.cc`.

| Place | Lists |
|---|---|
| `op_table.cc`: `add_type`, `insert`, `valid_default`, `check_value` | Changed |
| `insert`, sockets | Test: `NAME.add` and the consumers have them (grids: stage 3) |
| `add_feedback` | Changed: refused |
| `check.cc`, sockets of an interface | Test: `test_groups` (grids: stage 3) |
| `hash_value` | Changed |
| `values.cc`: `is_snapshot` and the two passes | Changed |
| `run.cc`: `prepare` | Test: an op gives back the very object of its parameter |
| `run.cc`: `call_op`, outputs | Changed: type, limit and numbers of a list are checked |
| `read_literal`, `append_literal` | Changed |
| `read_state` | Changed: refused |
| `OpCall::grid()` | Stage 3 |
| `call_op`, ids from the document | Test: `test_document_rows` |
| An empty `Value` is the empty list | Changed in `hash_value` and `check_value` |

**Measured** (RelWithDebInfo, clang-cl, one run each, `test_proc_lists --times`; type with an int key and a float)

| What | Time |
|---|---|
| Make a list of 65,536 entries | 30 ms |
| Write its text | 74 ms |
| Read it (1.48 MB) | 210 ms |
| Run an op on it | 78 ms; from the cache 0.01 ms |
| 100, 1,000 and 4,000 `NAME.add` in a row | 8 ms, 131 ms, 2,410 ms |

- **A long chain of `NAME.add` costs the square of its length:** each node copies, hashes and checks the whole list. A chain is meant for the
  few entries with a linked number, so this was left as it is.
- **A long list is limited by the text's 8 MB** before its 65,536 entries if a row has more than about 120 bytes.

**Not tested**
- Lists as inputs of a script beyond the refusal: a script's sockets are numbers only.
- The tests under a sanitizer, or with gcc and cl. Only clang-cl was run here; CI has the others.
- Memory.
- Names of enum items that a stored document has and the type doesn't: that is stage 2 (PD-016).

## Stage 2: lists in the bridge

**What was built** (`source/ubertopo/dcc/proc/`)
- **A list parameter is a `listProp` of a `structProp`** (`kind.cc`), with the type's fields, their defaults, and at most 65,536 entries. An author edits it
  with `core.list.insert`, `remove` and `move`, and sets one field by its path. Each of these is a change of values: no definition is read again.
- **`read_param()`** (`read_definition.cc`) reads every parameter that isn't a snapshot, a script's text included. It checks the stored value
  itself. A value that doesn't fit gives `ProcError::Code::Param` with the node (PD-016), and the document keeps the value:
  - `parameter count: the stored value doesn't fit its definition (…)`
  - `parameter corners: the stored list doesn't fit the type corner; editing it here replaces the stored value (corners[0]: no field "bulge")`
  - `parameter count: it holds a block, and its definition is a value now`
- **A field that the stored entries don't have yet** gets its default, without an error.
- **Entries without a key** give a warning, one for each parameter and one for each `NAME.add` whose key is a literal 0 or an empty string.
- **`payload.h`:** `add_proc_payloads<"corner", "coll">(rt)` registers the socket types `proc.corner` and `proc.coll`. A type that is missing is refused by name.
- `tests/dcc/test_dcc_proc_lists.cc`.

**The graph text, its reader, and the fence files with their hashes are unchanged.**

**The places in `dcc/proc/`** from the same table. The tests are in `test_dcc_proc_lists.cc`.

| Place | Lists |
|---|---|
| `bridge.cc`: `collect` | Changed: only a snapshot parameter is a block pointer |
| `kind.cc`: `property_of`, `check_socket`, `node_type`, and `check_op` | Changed: the list property, and no snapshot kind is looked for |
| `kind.cc`: `proc_socket_name` | Changed: `proc.` and the type's name |
| `bridge.cc`: `zero()` and default `Value`s | Test: `test_texts`. A list that nobody set is the empty one |
| `read_definition.cc`: an open input is `none` | Test: `test_texts` and `test_groups` |
| `bridge.cc`: `KeptSnapshot`, `snapshot()`, `take_snapshots()` | Stage 4: they concern grids only |

**G2 and G3 with lists** (`tests/dcc/proc_generators.h`; the files `g2.*` and `g3.*` are made again)

| | Nodes before | Nodes now | Entries that moved into parameters | Entries that are still nodes |
|---|---|---|---|---|
| G2 | 115 | 102 | 9 corners, 4 rules | 12 corners |
| G3 | 38 | 21 | 5 segments, 4 grades, 3 rules, 5 lane widths | 5 lane widths |

- **An entry stays a node if one of its fields is linked,** and so does every entry before it, since `before` comes first in the joined list.
- **The three road lanes stay nodes,** as planned.
- **The enums `corner` and `segment`** are called `corner_style` and `segment_kind` now.
- **Two ops have other names than `before` for a chain.** `curve.alignment` takes two lists (`segments_before`, `grades_before`), and `road.lane` already has
  `before` for lanes (`widths_before`).

**Differences from the plan, or details that it left open**
- **A list type without a key field gives no warning,** as nobody could give its entries a key. `grade` and `width` are such types.
- **A key that comes from a link isn't checked for the warning:** its value isn't known before the run.
- **A stored value of a parameter that the op doesn't have any more is not an error.** There is no definition that it could fit.
- **Literals of inputs aren't checked.** PD-016 is about parameters. A stored literal that doesn't fit its socket still counts as not set.
- **The order of errors:** first the parameters in the graph's text, then the graph's own errors, then the other parameters.
- **The warnings about keys** come after those about links, and only if all values could be read.
- **Two entries with one key** are found by `proc/` (`Code::Ir`). So a copy made with `core.list.insert` and `from` is an error until it has a key of its own.

**For stage 4**
- `collect()` and `node_type()` ask for `TypeKind::Snapshot` where they mean a block pointer. A grid has to be added in both, and in `check_op()`.
- `read_param()` must not be called for a grid, which is a block pointer.

**Not tested**
- With gcc and cl, or under a sanitizer. Only clang-cl was run here. `payload.h` uses strings as template arguments, so CI has to show that all compilers take it.
- The commands on a path from a document's root (`graphs["main"]...`). The tests' paths start at the graph's block, since the tests' document has no root.
- Long lists in a document. No time was measured.
