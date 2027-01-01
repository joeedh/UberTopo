# Ops of plugins: how they come, change and go

For whoever works on `dcc/proc/` or runs procedural graphs in a host. It isn't the guide for writing a plugin: the start of `source/ubertopo/dcc/plugin_nodes.h` has a whole example. The plan is forgedcc's `docs/plans/2026-12-31-plugin-graph-nodes.md`, Part 2.

- A plugin is C++ code that is compiled and loaded while the host runs. Its ops stand in the same table as the product's, and coredcc has a node type `proc.<op>` for each.
- They can be added, replaced and removed while documents are open, but not while a graph runs.
- `proc/` knows nothing of plugins or coredcc. It only has `OpDef::build`.

## From a plugin to its ops

Plugins include the header `dcc/plugin_nodes.h`. In its setup function a plugin describes each node with a `PluginNode` and gives it to `plugin_node()`.

- **Names:** the plugin writes `mytools.fin`. The op is `plugin.mytools.fin`, and the node type `proc.plugin.mytools.fin`. No op of the product may start with `plugin.`: `register_proc_graphs()` refuses it.
- **The nodes are a part of the plugin** for coredcc's `PluginRegistry`, with the name `ubertopo.nodes` and the node types as its items. They are loaded, replaced and removed together with the plugin's commands: all or nothing.
- **Mistakes are found before anything changes.** The error names the node and the socket.
  - `plugin_node()` finds those in names, and a node without a function or an output.
  - The part's `checkApply` finds those in types and defaults, as it has the kit's table. It then asks `check_plugin_ops`.
  - Without the kit `ubertopo.procedural`, the plugin is refused, and the error names the kit.
- Every plugin op has the version 1 and no migration steps. Values and links go by the names of inputs and parameters.

## The internal functions

`dcc/proc/plugin_ops.h`:

| Function | What it does |
|---|---|
| `check_plugin_ops(rt, owner, ops)` | Finds everything that could make the next one fail, and changes nothing |
| `set_plugin_ops(rt, owner, ops)` | Makes `ops` the ops of the plugin `owner`: adds, replaces and removes what differs. No ops remove all of them |
| `has_plugin_ops(rt, owner, ops)` | Whether the plugin has exactly these |

- **Call them in the scope of the plugin's kit** (`coredcc::KitScope`), which owns the node types. When coredcc checks a plugin for the first time, that scope has no kit yet. The check allows that.
- **Types are indices in the table of `kit_ops(rt)`.** A plugin uses the product's types. It can't add one.
- Each op name can have only one owner. Registration refuses a name that the product, another plugin or another kit already uses, and the message names the owner.

## What a change does

1. **A new table is made** from the product's ops and those of all plugins. Types and the product's ops keep their indices.
2. **coredcc gets the node types that differ.** If only the function was corrected, the node type stays.
3. **A socket type that no op had before is registered** for the kit `ubertopo.procedural`, not for the plugin, since other plugins may use it later. It stays.
4. **`ProcOps::revision` goes up.** It doesn't if the plugin had the same ops already.
5. **`Migrations` gets the ops of plugins of today,** so that former names of the product's enum items and fields are replaced in their nodes too when a file is read.
6. **The table before is kept** until the Runtime ends, so a pointer into it stays readable.

- If coredcc refuses something in step 2 or 3 although the check found nothing, the plugin has no ops and no node types afterwards.
- **`OpDef::build` tells two functions of one op apart.** It is 0 for the product, and a plugin's op without one gets the address of its function. It is part of the cache's keys only if it isn't 0. So the keys of the product's ops are the same with and without plugins.
- **`build` is in no text and in no id.** The hash of a graph's text stays the same when a function is corrected, and the faces keep their ids.

## Values that have no place any more

After a change, a node can have values that its op doesn't use. They stay in the document and count again when an op has a place for them, for example after undo or an older version of the plugin.

- **`ProcBridge::warnings()` names each of them** with the reason (`dcc/proc/unused_values.cc`), for ops of the product as well:
  - `the value of input span (5) is ignored: the node has no such input`, or `it is a parameter now`
  - `the value of input width (0.5) is ignored: the input has the type vec3 now`
  - `the value of parameter material ("brick") is ignored: it is an input now`
- The loader gives no warning for a value under a link or a value that is off. A value of another type also passes silently if the input has a fitting value.
- An input treats text and enum values as the same type. The input accepts a text value, and reports an error if the text is not an item of the enum.
- **A block shows the warnings** in its member `warnings` after an update, together with those about links that don't work.

## What hosts have to do

`Generators` does all of this by itself:

- **It makes its `ProcBridge`s anew when `revision` has changed.** They keep indices of ops and socket types. Whoever makes one has to do the same.
- **A `proc::Cache` and a `proc::State` can be kept.** Results of ops that didn't change are found again.
- **Every block is `Stale` after a change,** also one whose graph has no op of a plugin, because finding that out costs as much as an `update`. The `update` then finds all results in the cache. A block that shows the same as before keeps its version.
- **While graphs run, a change is `Busy`.** `Generators::update` tells watchers of each new shape before it goes on to the next block, and one of them could try to replace a plugin. A `ProcOpsInUse` stands for such a run. A host that runs graphs with `kit_ops()` itself needs one if anything else is called in between.
- **A node whose op was removed** is an error of its graph (`the node type proc.plugin.mytools.fin isn't registered. It comes from a C++ plugin: load the plugin that has this node`), and the blocks show nothing. The node keeps all that it has, so the shape is back once the op is.
