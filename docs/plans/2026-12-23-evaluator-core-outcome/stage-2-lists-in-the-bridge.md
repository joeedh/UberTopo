# Stage 2: lists in the bridge

Part of the [outcome of plan 3](../2026-12-23-evaluator-core-outcome.md).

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

**The places in `dcc/proc/`** from the table in [lists.md](../2026-12-23-evaluator-core/lists.md#places-that-assume-literal-or-object). The tests are in `test_dcc_proc_lists.cc`.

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
