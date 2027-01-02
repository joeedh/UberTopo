# Migrations: old graphs load after an op has changed

**State:** draft 2, **approved** on 2026-12-30 with all three recommendations ([PD-054](../procedural-decisions/from-pd-050.md#pd-054-the-migrations-plan-is-approved-2026-12-30)). A fresh agent has [pressure-tested](#pressure-test) draft 1, and this draft has the corrections. Stage 1 is built and merged (coredcc#33, `465ff13`); [what it gives stage 2](#what-stage-1-gives-stage-2). Stage 2 is built ([outcome](#outcome-of-stage-2)); how to change an op is in [procedural-migrations.md](../design/procedural-migrations.md). Stage 3 waits for the first op that changes.

The occasion: `sweep` couldn't get an input for its fineness, because a saved graph with a `sweep` would no longer load. [PD-052](../procedural-decisions/from-pd-050.md#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30) allows another result for old graphs, but they still have to load. This plan is about the loading.

Claims about the code are marked **read** (seen in the code) or **run** (seen in an experiment, [below](#what-was-run)).

## Recommendation

- **A saved node is brought up to date once, when its document is loaded.** After that, only the present form of an op exists in the program.
- **Most changes need no code.** For a new input with a default, the author raises the op's version by one.
- **Other changes need one short function,** a *step*, which turns a node of version N into one of version N + 1. All steps are in one file.
- **Renamed enum items and list fields** need only their former name, next to the new one.
- **Tests stop most changes without a migration.** They keep every line that `all_ops.txt` ever had, and migrate a node of each.
- **Only documents are migrated, not the graph texts.** No program reads texts, only tests do (**read**). This narrows the promise of PD-017, so the owner [decides](#questions-for-the-owner).

## What happens today

There are two ways in: a **document** (`GraphDef` blocks of coredcc, whose nodes have the type `proc.<op>` and a version) and a **text** (`read_graph`, `read_values`).

| Change of an op | A saved document | A saved text |
|---|---|---|
| New input or parameter, version unchanged | Loads, with the default (**run**) | Refused: a line is missing (**read**) |
| New input, version raised | Refused: "the node is from version 2 of proc.num.scale, and this is version 3" (**run**) | Refused (**read**) |
| Input renamed, version unchanged | **Loads with a wrong value.** A link is dropped with a warning, a typed value without any (**run**) | Refused (**read**) |
| Parameter renamed, version unchanged | **Loads with the default, without a warning** (**run**) | Refused (**read**) |
| Default changed | A value that was never set follows the new default (**run**) | Keeps the old value, as a text has every value (**read**) |
| Enum item added, or items in another order | Loads, since items are saved by name. But a value that was never set may be the first item, so **a new first item changes it without a warning** (**run**) | Loads (**read**) |
| Input gets another type | **Loads. A value that doesn't fit is lost without a warning** (**run**, float to int) | Refused (**read**) |
| Enum item renamed | Refused: "no item 'down'" (**run**) | Refused (**read**) |
| List type gets a field | Loads, with the field's default (**read**) | Refused (**read**) |
| Field of a list type renamed or removed | Refused: "no field" (**run**) | Refused (**read**) |
| Op renamed or removed | Refused: "the node type proc.sweep isn't registered" (**run**) | Refused (**read**) |

- **A refused graph loses nothing.** The document loads, its objects are empty, and saving keeps the nodes, values and links. The bytes can differ (**run**), because the file also lists each node's sockets, and those come from the present op (**read**).
- **No op has a version above 1 yet** (**read**, `all_ops.txt`).

### What coredcc has already

- **Every node saves its type's version** (`GraphNode::typeVersion`, **read**). That is all this plan needs in the file, so the file format doesn't change.
- **A migration hook was planned there and put off:** stage G6 of coredcc's plan for compiled graphs, until a node type has a second version (**read**). `sweep` would be that case. This plan needs G6 in another form:
  - G6 has one hook for each node type, and it can't add nodes. Splitting an op needs a new node.
  - Here a graph *kind* has one hook, which gets the whole graph. `ubertopo.procedural` is such a kind. coredcc then needs no table of steps.
- **`PayloadMigrators`** migrate the bytes of a block of one type, and `TypeAliases` rename a type (**read**). Neither fits: all graphs share the block type `GraphDef`, and an alias forgets which version the old name had.

## What the author of an op writes

The changes are invented, to show each case. None of them is planned here. All steps are in `source/ubertopo/dcc/proc/migrations.cc`.

### `sweep` gets an optional input with a default

Only the op's registration changes. No step is needed.

```cpp
OpDef op;
op.name = "sweep";
op.version = 2;                                          // was 1
op.inputs.append(InputDef{"fineness", kInt, false, twelve});  // new; twelve is a Value
```

Then `test_shape_all_ops --write` is run, which adds the new line to `all_ops.txt` and moves the old one to `old_ops.txt`.

- **Why raise the version at all:** an older program would load the new graph and ignore the input without a word. With another version it says that it can't.
- **If old graphs should get another value than new nodes,** a step sets it: `n.set_input_if_unset("fineness", 8)`. The same step keeps an old default when a default changes.

### An input is renamed

```cpp
{"sweep", 2, [](OldNode &n) { n.rename_input("curve", "path"); }},
```

- The entry reads: a `sweep` of version 2 becomes one of version 3.
- `rename_input` moves the link, the value that is used without a link, and a value that is switched off, all together.
- If something is left over under the new name, it is dropped with a warning. Otherwise the saved graph couldn't be read again (**run**).
- `swap_inputs` exchanges two names. Two renames can't, as the second would find both under one name.

What else a step can do:

| Function | For |
|---|---|
| `rename_param`, `rename_output` | The same for a parameter, also one that points to a block, and for an output with its links |
| `param_to_input` | A parameter that becomes an input, such as `spread` of `curve.stations` |
| `set_input`, `set_param`, and both with `_if_unset` | A value. One that is switched off counts as unset |
| `convert(name, function)` | A value of another type or unit |
| `drop(name)` | An input or parameter that is gone on purpose, without a warning |
| `become`, `add`, `move_links`, `link`, `fail` | The next two examples |

### An op is replaced by another

```cpp
// place.mate 2 has all inputs of place.joint, and its type "mate" got the items revolute and slider
{"place.joint", 1, [](OldNode &n) {
   n.become("place.mate", 2);
   n.set_param_if_unset("type", "revolute");
 }},
```

- All other names are the same in both ops, so nothing else has to be said.
- **The second line is easy to forget.** A `type` that was never set meant `revolute` in `place.joint`. In `place.mate` it would mean `fastened`.
- An op that only gets another name has a step with `become` alone.
- If the replaced op's work can't be done any more, the step says why: `n.fail("place.joint was removed; use place.mate")`.

### An op is split into two

```cpp
// sweep made the caps itself. Now shape.cap does.
{"sweep", 3, [](OldNode &n) {
   NewNode caps = n.add("shape.cap", 1, "caps");
   n.move_links("shape", caps, "shape");   // what read sweep.shape reads the caps' output now
   caps.link("shape", n, "shape");         // and shape.cap reads sweep.shape
 }},
```

### An enum item is renamed

```cpp
compare_op.items  = {"equal", "less_than", "greater"};
compare_op.former = {{"less", "less_than"}};
```

- **No step is written.** An item also stands where no op has a version, for example in the default of a group's input.
- **The first item stays the first,** under its old or a new name, because a value that was never set means it. A test checks this.
- A field of a list type (`pose`, `lane_width`) has a former name in the same way. It also applies to the inputs and parameters of the generated op, such as `pose.add`.
- An item that is removed gets the item that replaces it as its successor. If nothing replaces it, the ops that use it need steps.
- A former name can never be used again for something else. The table refuses it when it is registered.

## The rules

### The version of an op

- **It is the version of the op's line in `all_ops.txt`:** inputs, outputs, parameters, their types, defaults and which are structural. Any change to the line raises it by one, also a harmless one such as another order. That costs nothing, as no step is needed.
- **A renamed enum item doesn't count,** also where the line shows it as a default.
- **If two branches raise the same op to version 2,** the second one to be merged takes version 3. Git reports the conflict in `all_ops.txt`.
- **It is also raised if a value gets another meaning,** for example degrees instead of radians. No test finds this. The step converts the value.
- **It isn't raised if only the result changes.** The file has nothing to migrate then. What the evaluator keeps between runs is in memory only (**read**), so no old result survives an update.
- **A name that was given up isn't used again** at a version that it had. A new `sweep` after a renamed one begins above the old one's last version.
- **A list type has a version too,** which its generated op `NAME.add` takes over. Its inputs are the type's fields (**read**), so a new field changes the op. Today every generated op has version 1.

### How a node is migrated

First, former names of items and fields are replaced everywhere in the graph, whatever the versions are: in parameters, lists, values of inputs, defaults of the graph's own inputs, and values set on groups. Then, for each node:

1. If the program has the op at the node's version, the node is left alone.
2. If the program has the op at a lower version, the node is from a newer program. It is left alone, and the graph says so.
3. Otherwise the step for the node's op and version runs, and the version goes up by one, or `become` sets another op and version.
4. If there is no step but the op exists at a higher version, nothing in the node has to change. The version goes up by one.
5. This repeats until rule 1 applies. So a node from five versions ago takes five steps, and nobody writes one from 1 to 6.
6. A node that a step adds is migrated too, as its op may have changed since the step was written. The number of rounds is limited.

- **A node changes completely or not at all.** A step works on a copy. Names, links and ids are checked before the old node is replaced. If anything is wrong, the node stays as it was saved, and the graph names it.
- **A step sees one node with its values and links.** It can't look at other nodes, so the order of the nodes doesn't matter. Links that a step makes are ordinary links of both nodes, so later steps move them as well.
- **A step gets a default from its own text,** never from the table, since the table has only today's: `n.param("times", 2.0)`.
- **A name that is left over** (no such input any more) gets a warning. Today only a dropped link gets one. It isn't an error, as graphs with such leftovers work today.

### Where it runs

- **coredcc:** a graph kind can have a function `upgrade(GraphDef &)`. `readGraphDef` calls it when a graph has been read. Loading a file, appending from one and restoring a copy all go through it (**read**; loading and appending also **run**).
- **coredcc also needs a way to replace a node while a file is being read.** With today's `insertNode`, a parameter that points to a block, such as `heights` of `terrain.grid`, is lost without a message: the library refuses the reference while it loads, and the refusal is ignored (**run**, `def_edit.cc`). With a direct way, the terrain kept its heights through loading, appending twice, undo and redo (**run**).
- **Notes about failures:** the step runs at load, and the message is shown when the graph is translated. So the `GraphDef` keeps a note for each failed node, which isn't saved.
- **UberTopo:** `source/ubertopo/dcc/proc/migrations.cc` has the list of steps and the function. `proc/` gets the former names and the versions of list types.
- **Not migrated:** `proc.script`, which isn't an op of the table and has a version of its own (**read**). The code that reads its text makes nodes of `math.add`, `math.sub`, `math.mul` and `math.div` by name (**read**), so it changes if one of them is renamed.
- **A kit that is loaded after the document** migrates nothing. The graph then says that its node is from an old version. forgedcc loads its kits first (**read**).
- **Rejected: migrating only when the graph is translated for the evaluator.** Then the editor and scripts would still see the old sockets, and every later step would work on two forms.

## Ids, faces and materials

- **A migrated node keeps its id,** so its faces keep theirs. A face's id is made from the node's id, the depth and what the face is, not from the op's name or version (**read**). With `sweep` changed or renamed, all 967 faces of the barriers had the same ids (**run**).
- **A node that a step adds** gets an id made from the old node's id, the op, its version and the name in the step (`"caps"`). If the id is taken, the next free one is used. Links that a step makes get theirs in the same way. Nodes, links and the graph's own inputs share one range of ids (**read**). No id is random. So the same file gives the same graph on every load, and in every program.
- **In a split, the node that makes the faces keeps the old id.** Faces that the new node makes get new ids. The author decides which part is which.
- **Materials on clicked faces:** nothing is saved for a single face today. A clicked face leads to a row in a table or to a node, and the material is set there (**read**). Both survive, if a program that looks for an op by its name is changed with it: forgedcc's `rowsOf` looks for `proc.attr.set` and its `name` and `values` (**read**). If a later feature saves face ids, they survive as far as described above.

## The texts and their hash

- **`read_graph`, `read_values` and their rules don't change.** An accepted text still comes back unchanged, and the hash in the values text still belongs to exactly one graph text.
- **A text from an older version of an op is refused,** with today's message.
- **A migrated document gives a new text with a new hash.** Nothing saves this hash with a document (**read**).
- **What migrating texts would take:** a second reader that keeps names instead of looking them up, steps that work without coredcc, and a new hash. That is roughly as much again as the rest of UberTopo's part. It is worth it only if somebody keeps texts without documents.

## What the user sees

- **A migrated graph works as before.** Nothing in the scene marks it.
- **Opening says how many nodes were changed.** forgedcc's `document.open` returns `migrated: {graphs, nodes}`, and the text for language models has one sentence about it.
- **The document doesn't count as changed.** Saving writes the new form. Without saving, the file stays old and is migrated again next time.
- **Undo:** loading is no undo step today (**read**), and the migration belongs to it. Appending from an old file is one step, together with the migration. Undo and redo of it gave the same graphs and faces (**run**).
- **Objects** save only which graph and which output they show (**read**), so nothing in them has to be migrated.
- **Groups** are graphs of their own and are migrated by themselves. The node that uses a group has no version, and its sockets have ids.
- **Linked libraries that are read only** don't exist in coredcc yet; a file can only be appended (**read**). If they come, the migration happens in memory, and the library's file stays as it is.

| Case | Message on the object |
|---|---|
| A step failed | node 102 in `fence`: `place.joint` was removed; use `place.mate` |
| From a newer program | node 102 in `fence` is from version 3 of `sweep`, and this program only knows version 2 |
| An op the program doesn't know | the node type `proc.shape.cap` isn't registered (as today) |

- In all three cases the other objects are drawn, and saving keeps the node as it was.

**An old program with a new graph:** it says that the node is from another version (**run**), or that an item, a field or an op is unknown. It shows nothing for that object and loses nothing on saving (**run**). Programs from before this plan already behave like this. There is no way back from a new graph to an old one.

## How a developer is stopped

This is the design. [The outcome](#outcome-of-stage-2) says what differs in the code.

- **`test_shape_all_ops`** compares the table with `all_ops.txt`, as today. New:
  - `--write` refuses if a line changed and its version didn't go up by exactly one, or if an enum has a new first item.
  - `--write` moves the replaced line to `old_ops.txt`. Lines are only ever added there, also those of removed ops.
  - Each op has a line for every version from 1 to its present one.
- **`test_dcc_proc_old_ops`** (new) makes a node from each line in `old_ops.txt`, once with every input linked and once with every value set, and migrates it. It demands:
  - The node ends at an op that exists, at its present version, or at a step that says `fail`.
  - No link and no value is left over, unless the step dropped it by name.
  - Every value has the type that the present op wants.
  - Without a step, everything in the old line is still there with the same type. Only the order, defaults and what was added may differ, and everything added has a default or is optional.
  - Every enum item and list field of an old line still leads to one of today.
- **What they can't find:**
  - A value with another meaning.
  - A default that makes no sense for old graphs. The author has to raise the version, and that is the moment to think about it.
  - A step that does the wrong thing with the right names, like forgetting `type` in the example above. The author adds an old document for a step that does more than rename.
  - A line of `all_ops.txt` that somebody edits by hand without a new version. A reviewer sees it.
  - Code that names an op, such as forgedcc's `rowsOf`. Whoever renames an op searches for its name in UberTopo and forgedcc.

## Kept texts and documents

- **Two documents are kept today, and 15 pairs of texts** (**read**). If texts aren't migrated, documents have to take over their part.
- **Before the first op changes,** a document is kept for every kept text that has a recipe in the tests. `small-site-parts-1` was made only as a text, and gets a document if its graph can be rebuilt without much work. Otherwise it is dropped when one of its ops gets a new version, and the plan of that change says what is no longer tested.
- **The kept documents are never written again.** The test loads each, checks that nothing failed, and compares the faces, ids and tables with its expected values.
- **If a result changes on purpose,** the expected value is changed, and the commit says why (PD-052).
- **The kept texts stay as a test of results.** If an op in one of them gets a new version, the text is written again from the kept document. Its results must stay equal, unless the change was meant to change them.
- **The hash of the saved document** in the document test is expected to change with the first migrated op, as saving writes the new form.

## Costs

| | |
|---|---|
| Load time, nothing to migrate | 20,000 nodes: 84 ms, of which looking at the versions is 2.4 ms (**run**) |
| Load time, every node migrated | 1,000 nodes: 4 ms more. 20,000 nodes: 71 ms more, to 146 ms (**run**) |
| The barriers' document | 0.12 ms for 2 nodes (**run**) |
| Code | About 150 lines in coredcc, 500 in UberTopo, 30 in forgedcc, and tests (a rough estimate) |
| Each later change | One line, or a step of 1 to 10 lines |

- **Old steps are kept forever.** They are small, cost nothing until an old node comes, and a deleted one would break the promise. Removing them all below some date would be a decision of its own.

## Stages

Each is one pull request.

1. **coredcc** (session `forge-planner`): the function `upgrade` of a graph kind, called by `readGraphDef`; a way to replace a node during a read that keeps its pointers; and on the `GraphDef` a count of the migrated nodes and notes about failed ones, which aren't saved.
   - Tests: loading, appending, undo and redo, restoring, duplicating, each also with a node that points to a block; a function that fails; a kind without one.
2. **UberTopo:** the steps, `OldNode`, former names, versions of list types, the messages, `old_ops.txt` with both tests, the kept documents, and the guides ("Old texts", "Old documents", how to change an op). It pins the new coredcc. **No op of the product changes.**
   - Tests: every example of this plan on a table made for the test, several versions at once, ids after a split, a failing step, a node from a newer version, loading twice, and every case of the [pressure test](#pressure-test) that failed.
3. **forgedcc:** `migrated` in `document.open` and in the text for language models. It comes together with the first UberTopo version in which an op has changed, since there is nothing to show before.
   - coredcc's and UberTopo's pins move together, as forgedcc's build demands it (**read**).
   - Test: a kept document from before the change is opened, drawn, saved and opened again.

After stage 2, an op can change. Whether `sweep` gets a fineness is a question of another plan.

### What stage 1 gives stage 2

The header is coredcc's `graph/upgrade.h`, and the guide is "Upgrading old graphs" in its `docs/embedding.md`. The function gets a `GraphUpgrade` instead of the bare `GraphDef`, with only the edits that are safe while a file is read.

- **Collect the ids of the nodes first.** A replaced node is a new object.
- **Call `replace` only if something changes.** The function runs at every read, also for a duplicate and for the undo of a `BlockSnapshot`.
- **`GraphNodeChange::links` holds every link that is kept.** One that isn't in it is gone.
- **Put each id from `freeId` into the change** before asking for the next one.
- **Pass references to blocks on as ids.** Never look the block up; it may not be loaded yet. `changeOf` leaves out empty references.
- **Set `typeVersion`.** 0 means the version of the registered type.
- **`replace` checks only what a file must have to be read again.** Whether names exist, values fit or links form a cycle is UberTopo's to check.
- **The report** (`GraphDef::upgradeReport()`) is of the latest read, isn't saved, and has warnings as well as failures. A note's node may be gone since.
- **An old node that is pasted** is migrated at the next read, not at once.

## Left out

- **Scripts that build graphs.** They name ops and inputs in code. After a rename they fail with a message, and somebody has to change them.
- **Steps for a whole graph,** for example "replace these three nodes by one". No case needs it. The hook gets the whole graph, so it could come later.
- **Steps from plugins.** The list is part of UberTopo, and has only the product's ops. Whether plugins will have ops of their own that are saved is open.
- **Renamed or removed types,** other than their items and fields. No case yet.
- **Writing a graph for an older program.**
- **Keeping the old result** (PD-052).
- **Migrations for coredcc's other kinds of graphs.** They can use the same hook.

## Ops that could be joined again

Only a list. Each needs a decision of its own.

- `place.joint` with `place.mate`: the second name exists because `offsets` couldn't be extended.
- `body.set_columns` with `body.realize`, the first case of PD-028.
- `corridor.keep_clear` with `corridor.fit` (PD-043).
- `attr.join_equal` with `attr.join`.

Inputs that earlier plans missed: `spread` of `curve.stations` as an input, open outlines for `extrude`, and a radius and material for each row in `wire.span`.

## Questions for the owner

**All three were answered as recommended** on 2026-12-30 (PD-054).

1. **Do graph texts have to go on loading, or only documents?** PD-017 promises both. *Recommended: only documents.* No program reads texts, and a text can be written again from its document.
2. **May coredcc get this hook now?** You put its stage G6 off until a node type has a second version. *Recommended: yes, in the smaller form of stage 1.* Without it, forgedcc would have to call the migration itself after each way of loading.
3. **Should a migrated document count as changed, so that a program asks to save it?** *Recommended: no.* Opening an old file and closing it again shouldn't ask anything. The answer to `document.open` says that it was migrated.

## What was run

A throwaway program with the hook in coredcc and a small list of steps, in RelWithDebInfo with clang-cl. The code is removed.

- **Without a hook, on a graph with 4 nodes:** a new input with a default, a new optional one, a renamed input, a renamed parameter, a new default, a renamed enum item, a new item in the middle, a raised version, and an older program.
- **With it:** a new input without a step; three versions with two renames of an input, a renamed parameter and an old default that is kept; an op replaced by two. Each result was saved and loaded again: nothing more was migrated, and the bytes were the same.
- **With the barriers:** `sweep` with a new input, and `sweep` under another name. All 967 faces had the same ids. Also appended, undone and redone.
- **Times** with 1,000 and 20,000 nodes, three runs each.
- **Not run, by the pressure test neither:** former names, versions of list types, a failing step, the guard tests, restoring and duplicating, forgedcc with a migrated document, a kit that fills in a placeholder later, Debug builds, other compilers.

## Pressure test

On 2026-12-30 a fresh agent got draft 1 and the code, without the reasons behind it. It extended the experiment.

**What survived:**
- The approach: one migration at load, versions of nodes, steps from version to version (**run**).
- The same faces and ids, a second load that changes nothing, appending with undo and redo (**run**).
- Two linked nodes that are both split, and a newer node beside an older one (**run**).
- A kit that is loaded after the document migrates nothing (**run**).
- The times (**run**).
- That no program reads texts, that no op is above version 1, and the order of the stages (**read**).

**What broke in draft 1:**

| Case | What happened | Now |
|---|---|---|
| A node that points to a block, `terrain.grid` | Its heights were lost, also after saving (**run**) | coredcc gets a way to replace nodes while reading |
| Renaming to a name with something left over; swapping two inputs | The saved graph couldn't be read any more, or read the wrong source (**run**) | The rest is dropped with a warning; `swap_inputs`; checks before the node is replaced |
| The example with `place.joint` | It turned every slider into a hinge (**read**) | Another step, and a warning |
| A new first item of an enum | Values that were never set changed silently (**run**) | The first item stays |
| A renamed item as a default in an op's line | The test would have demanded a version (**read**) | Doesn't count as a change |
| A renamed item in a group's value, a renamed list field | Refused (**run**). Draft 1 didn't say where former names apply | Replaced everywhere, before the steps |
| A step adds a node whose op has changed since | Refused until saved and loaded again (**run**) | Added nodes are migrated too |
| Two steps that add a node with the same name | The ids collided, and one node was missing (**run**) | Op and version are part of the id, and a taken one is skipped |
| An output renamed after a split | Links were ignored (**run**) | Links from steps are ordinary links |
| An input from float to int | The value became 0 silently (**run**) | `convert`, and the test compares types |
| `set_if_unset` on a value that is switched off | Got the new default (**run**) | Counts as unset |
| A parameter that becomes an input | No function for it (**read**) | `param_to_input` |
| A step's message | Had no place between loading and translating (**read**) | Notes on the `GraphDef` |
| Values set on objects | There are none (**read**) | Removed |
| Code that names ops | Wasn't mentioned (**read**) | Named under ids and tests |

## Outcome of stage 2

Built on 2026-12-30. No op of the product has changed, and the product's list of steps is empty. The code is in `source/ubertopo/dcc/proc/`: `migrations.cc` (the steps), `migrations.h` (`OldNode`), and `migrate*.cc`.

**What differs from the plan:**
- **Leftover names are dropped** with the warning. If they stayed, an input that gets the same name years later would read a stale value.
- **A removed enum item always needs a successor,** also if every op that uses it has a step, since it can be the value of a graph's input. The plan let steps replace it.
- **Steps use today's names of items and fields,** because former names are replaced first. They are replaced once more after the steps, in case an old step sets an old name.
- **If a step fails, former names stay too** in that node. It is saved as it was.
- **`old_ops.txt` has a block for each `--write`,** with lines such as `new op NAME`. The test needs to know which layouts of a list existed together with which version of an op.
- **`--write` refuses more:** a type of another kind, and an op that comes back under a name that was given up and doesn't begin above its last version.
- **A list whose field is removed or gets another type** needs a new version and a step for every op with a parameter of that list, although the op's own line stays the same. `test_dcc_proc_old_ops` finds it.
- **Nodes from a newer program and unknown ops get no note at load.** The message comes when the graph is translated, as before.
- **Every kept text has a document now,** `small-site-parts-1` too. The 14 new ones are made from the texts. The test checks that each document still gives its kept text, byte for byte, and `--texts` writes the texts again after an op has changed.

**Do the guard tests stop a developer?** `test_op_history` and `test_dcc_proc_old_ops` make mistakes on tables of their own, and all those that the plan says are found, are found. Once, the product's `sweep` was changed too, and the change was taken back: its input `curve` became `path`.
- Without a new version, `test_shape_all_ops` failed, and `--write` wrote nothing.
- With version 2 but no step, `test_dcc_proc_old_ops` and the test of the kept documents failed.
- With the step, the barriers, the site and the road barrier showed the same faces with the same ids. The test then asked for new hashes of the saved files and for new texts, as it should.

Not found, as the plan said: another meaning, a default that old graphs shouldn't get, a wrong step with right names, `all_ops.txt` edited by hand, and code that names ops.

**Not tested:** a kit that is loaded after the document, a Debug build, and forgedcc.
