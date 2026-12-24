# Evaluator core: outcome

- **Status:** stage 1 of 8 is built (2026-12-23), on the branch `procedural/evaluator-core`.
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
