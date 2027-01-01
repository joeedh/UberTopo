# Changing an op: old graphs still load

How to change an op of the procedural graphs so that saved documents still load. It is for whoever changes the product's ops, enums or lists. Ops of plugins can change while a document is open ([procedural-plugin-ops.md](procedural-plugin-ops.md)), and have no steps: their version is always 1. The reasons are in the [plan](../plans/2026-12-30-graph-migrations.md) (PD-052, PD-054).

- Every saved node has the version of its op. When a document is read, each older node is changed into the present form. After that, only the present form exists in the program.
- A changed node keeps its id, so its faces keep theirs.
- Only documents are migrated. [Graph texts](procedural-ir-text.md#old-texts) of older versions are refused.

## What to do

1. **Change the op's registration, and raise `version` by one.** Any change to the op's line in `tests/data/proc/all_ops.txt` needs it: inputs, outputs, parameters, their types, defaults, their order, and which are structural. A renamed enum item is the only exception.
2. **Write a step** in `source/ubertopo/dcc/proc/migrations.cc` if the table below asks for one.
3. **Write the lines** with `test_shape_all_ops --write source/ubertopo/tests/data/proc`. The old line moves to `old_ops.txt`. It refuses if a version is missing.
4. **Run `test_dcc_proc_old_ops`.** It migrates a node of every line that there ever was.
5. **Search for the op's name** in UberTopo and forgedcc. Some code names ops, and so do recipes and scripts.
6. **If a [kept document](procedural-generated-block.md#old-documents) has the op,** its row in `test_dcc_proc_generated_kept` gets another hash for the saved file, as saving writes the new form. A kept text with the op is written again from its document (`--texts FOLDER` of that test, then copy the files), and its results must stay equal.

| Change | What it needs |
|---|---|
| A new input or parameter that is optional or has a default | Only the version |
| The same, but old graphs should get another value | A step with `set_input_if_unset` or `set_param_if_unset` |
| Another default | Only the version if old graphs may follow it. Otherwise a step that sets the old one |
| Something is renamed, removed or gets another type | A step |
| A value gets another meaning, such as degrees for radians | The version and a step with `convert`. **No test finds this** |
| The op is renamed, replaced or split | A step |
| Only the result changes | Nothing. The commit says why |
| An enum item or a list's field is renamed | A [former name](#enum-items-and-fields-of-lists) |

## Steps

A row in `migrations.cc` turns a node of one version into the next version:

```cpp
{"sweep", 2, [](OldNode &n) { n.rename_input("curve", "path"); }},
```

This reads: a `sweep` of version 2 becomes one of version 3. If a version has no row, nothing has to change, and the version goes up by one. So a node from five versions ago goes through five versions, and nobody writes a step from 1 to 6.

| Function | For |
|---|---|
| `rename_input`, `rename_param`, `rename_output` | Another name, with the link, the value and a reference to a block |
| `swap_inputs` | Two inputs that exchange their names. Two renames can't do it |
| `param_to_input` | A parameter that becomes an input |
| `set_input`, `set_param`, and both with `_if_unset` | A value |
| `input(name, otherwise)`, `param(name, otherwise)` | Reading a value |
| `convert(name, function)` | A value of another type or unit. A number that comes through a link can't be converted |
| `drop(name)` | An input or parameter that is gone |
| `become(op, version)` | Another op |
| `add(op, version, name)`, `move_links`, `link` | A second node |
| `fail(text)` | The node can't be migrated, and the user reads why |

An op that is split into two:

```cpp
// sweep made the caps itself. Now shape.cap does.
{"sweep", 3, [](OldNode &n) {
   NewNode caps = n.add("shape.cap", 1, "caps");
   n.move_links("shape", caps, "shape");   // what read sweep.shape reads the caps' output now
   caps.link("shape", n, "shape");         // and shape.cap reads sweep.shape
 }},
```

- The table records only the current defaults. A migration step that needs an old default must state that value directly, as in `n.param("times", 2.0)`.
- When a migration turns one op into another, check every default. For example, suppose that `place.joint` becomes `place.mate`. A `type` that was never set meant `revolute` in the first and would mean `fastened` in the second, so the step needs `set_param_if_unset("type", "revolute")`. No test finds that this is missing.
- When you split a node, let the old node keep making the faces, because faces from a new node get new ids.
- **A step sees one node.** It can't look at the nodes around it.
- **Steps use today's names of enum items,** also for old nodes. If an item is renamed, look for its old name in the steps.
- **Rows are kept forever.** A step isn't changed when the op changes again. That gets a row of its own.
- If a migration step does more than rename, add an old document to the set of documents that the tests keep. The tests don't notice a step that does the wrong thing with the right names.

## Enum items and fields of lists

They need no step, because they also stand where no op has a version, such as in the default of a graph's input:

```cpp
compare_op.items  = {"equal", "less_than", "greater"};
compare_op.former = {{"less", "less_than"}};
```

- **The first item stays the first,** under its old or a new name, because a value that was never set means it.
- When you remove an enum item, name the replacement item as its successor. The removed item needs a successor even if every op that used it has a step, because it may also be the value of a graph's input.
- **A former name always leads to a name of today.** If `less_than` is renamed again, the entry changes too. A former name can't be used for something else.
- **Fields of a list** have former names in `ListDef::former`. They also apply to the inputs and parameters of the op `NAME.add`.
- **`NAME.add` has the version `ListDef::version`.** It goes up with every change of a field.
- **If a field is removed or gets another type,** every op with a parameter of that list needs a new version and a step, though its line is the same. `test_dcc_proc_old_ops` says which.

## What happens when a document is read

1. Former names are replaced in the whole graph: in parameters, lists, values of inputs, defaults of the graph's inputs, and values set on groups.
2. Each older node goes through its steps, on a copy. Nodes that a step adds go through the later steps of their ops.
3. The copy is checked. What the present op has no name for is dropped with a warning.
4. The copy replaces the node. If a step failed or something doesn't fit, the node stays exactly as it was saved.

- A node that is from a newer program or of an unknown op is left alone.
- A migrated document doesn't count as changed. Without saving, the file stays old and is migrated again next time, with the same ids.
- Loading, appending, duplicating and undoing all go the same way. Pasting an old node doesn't: it is migrated when its graph is read next.
- `GraphDef::upgradeReport()` says how many nodes were changed, and has the warnings and failures of the latest read.

| Case | Message on the object |
|---|---|
| A step failed | `fence/102: place.joint was removed; use place.mate` |
| Something doesn't fit | `fence/102: the node couldn't be brought up to date:` and why |
| From a newer program | `fence/102: the node is from version 3 of proc.sweep, and this program only knows version 2` |
| An unknown op | `fence/102: the node type proc.shape.cap isn't registered` |

## What the tests find

| Test | What it stops |
|---|---|
| `test_shape_all_ops` | A changed line without a new version, a version that skips one or was there before, a new first item, an item that leads nowhere |
| `test_dcc_proc_old_ops` | A missing step, a step that leaves or loses something, wrong types, a new input without a default |
| `test_dcc_proc_generated_kept` | Old documents that fail or show something else |

- `test_op_history` and `test_dcc_proc_old_ops` make such mistakes on purpose, to check that they are found.
- **They can't find** a value with another meaning, a default that makes no sense for old graphs, a step that does the wrong thing with the right names, code that names an op, and a line of `all_ops.txt` that somebody edits by hand together with the op.
- Only edit **`old_ops.txt`** by hand when you join two branches, and then keep the blocks of both. If two branches raise the same op to version 2, the second one to be merged takes version 3.
