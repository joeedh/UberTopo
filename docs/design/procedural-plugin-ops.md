# Ops of plugins: how they come, change and go

For whoever works on `dcc/proc/` or runs procedural graphs in a host. It isn't the guide for writing a plugin. The plan is forgedcc's `docs/plans/2026-12-31-plugin-graph-nodes.md`, Part 2.

- A plugin is C++ code that is compiled and loaded while the host runs. Its ops stand in the same table as the product's, and coredcc has a node type `proc.<op>` for each.
- They can be added, replaced and removed while documents are open, but not while a graph runs.
- `proc/` knows nothing of plugins or coredcc. It only has `OpDef::build`.

## The functions

`dcc/proc/plugin_ops.h`, internal:

| Function | What it does |
|---|---|
| `check_plugin_ops(rt, owner, ops)` | Finds everything that could make the next one fail, and changes nothing |
| `set_plugin_ops(rt, owner, ops)` | Makes `ops` the ops of the plugin `owner`: adds, replaces and removes what differs. No ops remove all of them |
| `has_plugin_ops(rt, owner, ops)` | Whether the plugin has exactly these |

- **Call them in the scope of the plugin's kit** (`coredcc::KitScope`), which owns the node types. When coredcc checks a plugin for the first time, that scope has no kit yet. The check allows that.
- **Types are indices in the table of `kit_ops(rt)`.** A plugin uses the product's types. It can't add one.
- **A name belongs to one plugin.** One that the product, another plugin or another kit has is refused, and the message says who has it.

## What a change does

1. **A new table is made** from the product's ops and those of all plugins. Types and the product's ops keep their indices.
2. **coredcc gets the node types that differ.** If only the function was corrected, the node type stays.
3. **A socket type that no op had before is registered** for the kit `ubertopo.procedural`, not for the plugin, since other plugins may use it later. It stays.
4. **`ProcOps::revision` goes up.** It doesn't if the plugin had the same ops already.
5. **The table before is kept** until the Runtime ends, so a pointer into it stays readable.

- If coredcc refuses something in step 2 or 3 although the check found nothing, the plugin has no ops and no node types afterwards.
- **`OpDef::build` tells two functions of one op apart.** It is 0 for the product, and a plugin's op without one gets the address of its function. It is part of the cache's keys only if it isn't 0. So the keys of the product's ops are the same with and without plugins.
- **`build` is in no text and in no id.** The hash of a graph's text stays the same when a function is corrected, and the faces keep their ids.

## What hosts have to do

`Generators` does all of this by itself:

- **It makes its `ProcBridge`s anew when `revision` has changed.** They keep indices of ops and socket types. Whoever makes one has to do the same.
- **A `proc::Cache` and a `proc::State` can be kept.** Results of ops that didn't change are found again.
- **Every block is `Stale` after a change,** also one whose graph has no op of a plugin, because finding that out costs as much as an `update`. The `update` then finds all results in the cache. A block that shows the same as before keeps its version.
- **While graphs run, a change is `Busy`.** `Generators::update` tells watchers of each new shape before it goes on to the next block, and one of them could try to replace a plugin. A `ProcOpsInUse` stands for such a run. A host that runs graphs with `kit_ops()` itself needs one if anything else is called in between.
- **A node whose op was removed** is an error of its graph (`the node type proc.X isn't registered`), and the blocks show nothing. The node keeps all that it has, so the shape is back once the op is.
