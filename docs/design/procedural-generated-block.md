# Generated geometry in a document: guide for hosts

- **For whom:** the writer of a program with coredcc documents, such as forgedcc, that wants to show what procedural graphs make.
- The plan and its reasons are in [2026-12-24-generated-output.md](../plans/2026-12-24-generated-output.md). What is built so far is in its [outcome](../plans/2026-12-24-generated-output-outcome.md).

## In short

- An object's data can be a block of the type `ubertopo.Generated`. It names a graph, and shows what the graph makes.
- A saved document stores the graph and the name of the output, but doesn't store the mesh.
- **The host has to run the graphs,** with one call before it evaluates or draws the scene. Without that call the blocks are empty.

## Set up

1. **Link** `ubertopo_dcc_proc`.
2. **Load the kits,** in this order:

   ```cpp
   #include "ubertopo/dcc/complex_api.h"
   #include "ubertopo/dcc/proc/kit.h"

   rt.kits().add(ubertopo::dcc::ubertopo_kit());
   rt.kits().add(ubertopo::dcc::ubertopo_procedural_kit());
   ```

3. **Keep one `Generators` for each document.** Destroy it before the document and before the `Runtime`.

   ```cpp
   #include "ubertopo/dcc/proc/generators.h"

   ubertopo::dcc::Generators generators(library);
   ```

- A host that doesn't load the kit keeps the blocks of a file as they are, and saves them again unchanged.

## When to call `update`

- **Before each evaluation of the scene, and before anything reads a block's mesh or bounds:** a picture, a list of objects, a click.
- It can be called often. If nothing has changed, it takes 0.0003 ms for one block and 0.03 ms for 100. If something else in the document has changed, it takes about 0.03 to 0.1 ms for each block.
- **Never call it from a function that a render calls.** coredcc doesn't know when a host draws, so `update` can't refuse that.
- It makes no undo step, and changes nothing that is saved.
- **Blocks that show one graph share one run.** The graphs of two blocks can also be two with the same text and the same values, if the run has no error. The results are kept only until the `update` ends.
- **A graph with an error isn't run again** until something in it changes: its nodes, its values, its groups or their names. The results of its last run are kept as long as a block names it. Plugins that add or
  remove nodes make it run again too.
- If a block shows something new, `update` tells the scene, and the block's `version` is a number that no block in the process has had. The [key of a copy's row](#the-row-of-a-part) can change without it.

```cpp
auto runs = generators.update(ctx);
if (!runs.ok()) {
  return runs.status();
}
for (const ubertopo::dcc::GeneratedRun &run : *runs) {
  // run.block, run.state, run.error.describe(), run.run_ms, run.wires, run.body_copies
}
```

**It returns** the blocks whose graph, values or `output` changed, and those that have a new error or no graph any more. An error that was there before isn't listed again. `op_runs` and `cache_hits` are 0 for a block that got its result from the run of another block.

**It refuses:**

| Status | Condition that gives the status |
|---|---|
| `Busy` | coredcc is evaluating a graph or a scene, or the document is being loaded, saved or swept |
| `FailedPrecondition` | The context is of another document, or the kit isn't loaded |

## The members of the block

| Member | What it is |
|---|---|
| `graph` | The graph, of the kind `ubertopo.procedural`. Can be null. Set with undo |
| `output` | The name of the output to show. Empty: all that can be drawn. Set with undo |
| `partialResults` | Show the [partial result](#partial-results) of what fails. Off by default. Set with undo |
| `partialAvailable` | Whether `partialResults` has something to show for the present error |
| `state` | See below |
| `error` | Why the block doesn't show its output: the graph, the node and the reason. Empty if there is no error in what the block shows |
| `warnings` | What the graph has and doesn't use, as texts with the graph and the node: links that don't work, [values that have no place](procedural-plugin-ops.md#values-that-have-no-place-any-more) in their node, entries of lists without a key. Also there with an error |
| `outputs` | The names of the outputs that can be drawn. One that has an error now is listed too, if its type can be drawn |
| `texts` | The outputs that are text or numbers, as structs with `name` and `text`, whatever `output` names. An [implicit model](implicit-surfaces.md#in-a-document) has its report here. An output that failed isn't listed |
| `materials` | The names of the materials that faces, wires and copies have, sorted. The empty name means that the graph states none |
| `wires` | How many wires are shown |
| `version` | The number that renderers compare |

## The states

| State | What it means | What the block shows |
|---|---|---|
| `NotRun` | `update` hasn't seen the block: it is new, loaded or a copy | Nothing |
| `NoGraph` | `graph` is null, or the graph is deleted | Nothing |
| `Failed` | What the block should show has an error or can't be drawn ([below](#errors)). `error` says why | Nothing, or a [partial result](#partial-results) |
| `Stale` | `graph`, `output`, `partialResults`, a graph that the block uses, or a block with [heights](procedural-terrain.md#heights-in-a-document) that the graph uses has changed since the last `update`. Or [nodes of a plugin](procedural-plugin-ops.md) were added, replaced or removed, whether the graph has one or not | The old output |
| `Ready` | The block is up to date | The output |

- `state` is worked out when it is read, so it is never `Ready` for an old output.
- **Tell people when a block is empty.** A building disappears while one of its values is out of range. Read `state` and `error` of each block for such a warning, because `update` lists an error only once.
- The message in `error` can contain names of graphs. After a graph is renamed, they are right again with the next `update`.

## Errors

**An error in a node fails only the blocks that show an output which needs that node.** All other blocks of the graph stay as they are, also with their `version`.

| Error | Which blocks are `Failed` |
|---|---|
| `output` is a name that the graph doesn't have | That block. It reports this before any error of the run |
| An op refuses its values, or a limit of the run is exceeded | Those that show an output which needs the op |
| An output is a table that can't be drawn, such as one with a size of 0 | Those that show this output |
| The graph can't be run at all: an input without a value, a node with an unknown type, a list in which two rows have the same key | All blocks of the graph |

- **A block with an empty `output` shows all outputs that can be drawn,** so an error in one of them empties it. The block reports the first error, and errors from the run take priority over errors about tables that can't be drawn. The block ignores errors in outputs of other types, such as a number.
- **Give each part of a site a block and an output of its own.** Then an error leaves the other parts visible.
- **Feedback that fails** doesn't make a block `Failed`. A block always shows the first step, which doesn't need what the feedback writes.

### Partial results

A picture of what a node had made when it failed can help to find the cause of the error. A block shows it if its member `partialResults` is on ([PD-059](../procedural-decisions/from-pd-050.md#pd-059-a-block-can-show-the-partial-result-of-an-output-that-failed-2026-12-31)).

- **Which nodes have one:** so far only `body.implicit` ([what it shows](implicit-surfaces.md#after-an-error)). `partialAvailable` says whether there is one, also while the option is off. An op gives one with `OpCall::show_partial()` (`proc/run/op_call.h`).
- **The block stays `Failed`,** with the same `error`. Of its lists, the option changes only `materials` and `warnings`.
- **The last text in `warnings`** tells what the picture shows.
- **Triangles that belong to the fault have the material `fault`.** A host should give it a colour that stands out.
- **It stands where the failed node makes it,** without the moves and copies of later nodes.
- **No other node gets it.** No command measures it. The command `ubertopo.generated.overlaps` lists the object as not compared.
- **It has no faces.** A click finds the object, with no domain and the element -1. A rectangle finds it too, and gives -1 as its only face. A cut isn't filled.
- **A block that shows all outputs** shows only the partial result of the error that it reports.
- **Switching the option on runs the failed nodes again,** once. Switching it off, or on again, runs nothing, and neither does an edit elsewhere in the document.

To switch it, set the member with undo. In a script, `setPartialResults(ctx, block, on)` of `dcc/ts/` does that. The commands for implicit models have it as an input.

### Errors that no block shows

An output can have an error although no block shows it. Then no block is `Failed`, and nobody would hear of it.

```cpp
#include "ubertopo/dcc/proc/generated_block.h"

for (const ubertopo::dcc::UnshownError &e : ubertopo::dcc::generated_unshown_errors(library)) {
  // e.graph: the graph that the blocks name. e.outputs: the names of its outputs with this error
  // e.error.describe(): the graph, the node and the reason
}
```

- **It gives each error of the document once,** also if it ends several outputs or several graphs use the same group. `graph` and `outputs` are then those of the first graph.
- **An error that a block reports isn't in the list.** Neither is one in an output that a block without a name shows.
- **It needs a block:** a graph that no `ubertopo.Generated` names is never run, so its errors aren't known.
- **It answers for the last `update`,** so call `update` before it. After a file is loaded, the list is empty until then.
- A deleted block doesn't count. A block that no visible object uses does count.
- Nothing of it is saved.

## What a renderer gets

- **One mesh** through coredcc's `RenderGeometry`, in metres, with a normal for each corner of a triangle, and a face number and a material number for each triangle. All placed parts are in it, but no wires. If the host asked for [bodies as copies](#bodies-as-copies), those are missing too.
- **The wires** through coredcc's `RenderInstances`, as copies of a few thin tubes ([below](#wires)). Bodies as copies follow them in the same list.
- **A host has to read both.** A block can show only copies. Its mesh has no vertices then.
- All corners of a flat face have the normal of the face. In a curved face, such as ground or a road, they differ, so a renderer has to read the normal of each corner to show it smooth. Two faces that meet don't share normals.
- There are no UVs yet.
- **Single faces that enclose nothing are drawn from their front only.** A click hits them from both sides.
- **A solid is seen from every side,** if the graph states that it is solid (`inside` of `proc.body.finish`). The front of an extruded block's lowest floor is up, and so inside the solid. The mesh has the triangles and the normals of such a face the other way round ([more](../plans/2026-12-30-solid-bottoms.md)). The face keeps its key, its number and its member `normal`.
- In a building with rooms, the lowest floor is visible only from inside the room above, not from below.
- Several blocks can share one mesh. It never changes: `update` gives the block another one.
- `localBounds` is around the mesh and all copies. With turned bodies as copies it can be a little larger than without, but never smaller.
- **Large bodies aren't split into triangles again** while a block of the document shows them. `Generators` keeps the triangles of bodies with 2,000 or more, but not of copies. A tile of 2 km takes 9.5 MB ([more](../plans/2026-12-27-vegetation-stand-outcome/stage-9b-updates.md)).
- Release the last reference to a `PlacedMesh` on the document's thread.

## Wires

- **Each wire is a copy of a tube with six sides,** as thick as the graph states. Its ends are closed. It bends in as many pieces as it needs to stay within half its radius of the curve, up to 256.
- **Wires of one shape share a tube.** On level ground a whole line needs one or a few. On uneven ground nearly every pair of poles needs its own.
- **How to know that a copy is a wire:** `generated_copy(block, place).kind` is `Wire` ([below](#bodies-as-copies)). All copies are wires as long as the host doesn't ask for bodies as copies.
- A tube has positions, normals, and the face number 0, but no UVs.
- **The material** is a name that belongs to the copy. A wire without a name of its own has that of the placed part that it is in.
- **`instancesVersion` has nothing to do with `version`.** It stays if an update changes the mesh and no wire, so what was made for the wires can be kept. Without copies the list is empty.
- **Keys:** `instanceKey` names a wire as long as the graph makes it, also if a pole moves or the document is loaded again. A tube's key is made from its shape, so two blocks can share it.
- **A wire that doesn't fit into floats,** because it is too far away or too thick, or more than 4,194,304 wires make the block `Failed`.
- For 4,200 wires with 2,100 tubes, an update takes about 20 ms longer, the triangles of all tubes take 11 to 15 ms, and the block keeps 0.5 MB more.

## Bodies as copies

- **A host can ask for repeated bodies as copies,** instead of having all of them in the mesh:

  ```cpp
  generators.set_list_bodies(true); // off at first
  ```

  The next `update` brings every block over. All `Generators` of a document need the same setting. Nothing of it is saved.
- **Which bodies:** those that are drawn the same at least 8 times in the block, have at least 100 triangles, and enclose exactly one space that isn't stated empty. Bodies that fail these conditions stay in the mesh. Examples are fence posts with 12 triangles, rooms and sheets.
- Two bodies count as the same if the bodies have the same shape, normals and materials. Classes and ids can differ, so ask for a face through the functions below, and never through the prototype.
- **Where they are in the list:** after the wires, in the order of the placements. The material `-1` of a copy means that the prototype has the materials.
- In a prototype, the attribute `Face` holds the row of the face in the prototype's body. These functions (`generated_faces.h`) lead to the number that the face has without copies, and back:

  | Function | What it gives |
  |---|---|
  | `generated_copy(block, place)` | `Wire`, `Body` with its placement, or `None` |
  | `generated_copy_face(block, version, place, element)` | The number in the picture of a face of a copy. `kNoFace` for a wire |
  | `generated_hit_face(block, hit)` | The number in the picture for any hit |
  | `generated_picked_face(block, number)` | How a hit names the face |

- **Ask again after each new `version`, also if `instancesVersion` is the same.** An edit can change the bodies in the mesh and no copy. The numbers of the copies' faces move then, but the list and what was made of it can be kept.
- **`faces`, `generated_spaces` and all numbers and references are the same** with and without copies. A click hits the same point, too.
- **Keys:** `instanceKey` names a body as long as the graph makes its placement and the same output shows it. A placement that several outputs show counts for the first of them.
- **`GeneratedRun::kinds_with_rooms`** counts kinds of bodies that would be copies if nobody stated their inside to be empty. If it isn't 0, tell the author of the graph: `body.finish` needs `inside` = `solid`.
- **What it saves:** for 2,000 posts with 1,020 triangles, an update takes 11 ms instead of 180, and the block keeps 0.8 MB instead of 110. For a line with 1,050 poles, only the insulators are copies: 480 ms instead of 530, and 72 MB instead of 112. A building stays the same.

## Picking

- **Faces and copies can be picked,** with coredcc's `pickScene` and `pickRegion`. Edges and vertices can't. A search for the closest element finds nothing.
- **What names them:**

  | | A face of the mesh | A wire | A body as a copy |
  |---|---|---|---|
  | A hit of `pickScene` | `instance` -1, and `element` is the face's number in the picture | `instance` is its place in the list, `instanceKey` its key, `element` 0 | The same, but `element` is the row of the face in the body |
  | `pickRegion` | With the domain `Face`: the numbers in the picture | With the domain `Instance`: the places, with their keys | As a wire |

- The domain of a hit is `Face` for all, so **look at `instance` first.**
- A selection rectangle selects any face or copy that the rectangle touches. The air beside a hanging wire selects nothing. A selection of objects takes the object if it touches a face or a copy.
- **A click on a wall beside a wire gives the wall,** also with a pick radius. With nothing behind the wire, the radius helps to hit it.
- **To turn a hit into the number of a face and back:**

  ```cpp
  #include "ubertopo/dcc/proc/generated_faces.h"

  const ubertopo::dcc::Generated *g = ubertopo::dcc::generated_of(library, block);
  uint32_t number = ubertopo::dcc::generated_hit_face(*g, hit); // PlacedMesh::kNoFace for a wire, or on the bounds
  ubertopo::dcc::PickedFace face = ubertopo::dcc::generated_picked_face(*g, number); // the instance and the element
  ```

- **All these numbers belong to one mesh.** After `update` shows something new, the same number can be another face. To keep a face, make a reference to it ([below](#faces)). The places of copies belong to one list in the same way; keep a copy by its key.
- The `normal` of a hit is the normal of the drawn face. At the bottom of a solid block it looks down, out of the solid. The member `normal` of that face looks up ([below](#faces)).
- **A click answers for the last `update`,** so call `update` before it.
- **The first pick on a new mesh takes longer:** 1.3 ms for a building with 3 storeys, 5 ms with 30, 13 ms for a line with 1,050 poles and 4,200 wires. Later ones take about 0.005 to 0.02 ms, or 10 ms if you look along that whole line.
- With bodies as copies the first pick took 11 to 25 ms for that line, and 5 to 9 instead of 3 to 4 for 2,000 posts.
- **A rectangle around that whole line** takes 10 ms for its 283,000 faces and 2 ms for its wires.
- Call the pick functions only on the document's thread.

## Faces

- **The block's collection `faces` has every face,** also those that aren't drawn. It is empty while the block shows nothing.
- You can name a face in the assembly in two ways:

  | Path | What it means |
  |---|---|
  | `faces["PLACEMENT/FACE"]` | The face with these two persistent ids, each with 32 lowercase hex digits. It can be stored |
  | `faces[N]` | The face with the number N in the picture. Only right until the block shows something new |

- **A reference by the key stays right** as long as the graph makes the face, for example after another material or another number of storeys. If a run doesn't make it, it isn't found (`NotFound`). After an undo and an `update` it is found again.
- After a file is loaded, no face is found before the first `update`.
- A body that isn't placed has 32 zeros as its `PLACEMENT`.

| Member | What it is |
|---|---|
| `key` | `PLACEMENT/FACE` |
| `placement` | The id of the placement |
| `rowKey` | The key of the table row that made the part, such as `store` for a building. Often empty ([below](#the-row-of-a-part)) |
| `copyRowKey` | The key of the row on which the copy with this part stands, such as `l1` for a lamp. Often empty |
| `class` | What the face is, such as `wall` or `window`. Can be empty |
| `material` | The name of its material, or of its placement's if it has none. Can be empty |
| `area` | In square metres, without its holes. For a curved face, the area of its triangles |
| `thickness` | In metres, as the graph states it. The face itself is a sheet. 0 if the graph states none |
| `normal` | The direction of its front, in the space of the block. For a curved face, the mean direction. The front of an extruded block's bottom is up, also if the block is solid and the bottom is drawn from below |

- All members can only be read. The graph decides what they are.
- `area` and `thickness` have the [size of the instance](procedural-placements.md#size) in them. A copy of twice the size reports four times the area.
- `area` and `normal` don't include the object's transform.

**To get a reference from a picture or a click:**

```cpp
#include "ubertopo/dcc/proc/generated_faces.h"

coredcc::StableRef a = ubertopo::dcc::generated_face_ref(library, block, version, number);
coredcc::StableRef b = ubertopo::dcc::generated_hit_ref(library, block, version, hit);
```

- `version` is the block's `version` when the picture was made or the hit was found.
- Both give a null reference if the block shows something else by now, if there is no such face, if the hit is on a wire, or if the block isn't of this type.

**Two faces can have the same key** if the block shows several outputs that contain the same placement at different places, or several bodies without a placement.
- Such a key gives `FailedPrecondition`, and the functions give a null reference. `faces[N]` still works.
- Set `output` to one of the outputs to avoid it.

### The row of a part

Graphs often make parts from a table with a row for each building or lamp. `rowKey` and `copyRowKey` tell which row made the part that somebody clicked.

| Part | `rowKey` | `copyRowKey` |
|---|---|---|
| A building or a gate post, placed on its own row | `store`, `left` | Empty |
| The arm of a lamp, whose assembly `assembly.place` copies | Empty, or the key inside the assembly | `l1` |
| The left leaf of a gate that is copied to three places | `left` | `yard` |
| A tree, a fence post or the ground, which no single row made | Empty | Empty |

- The key column is always named `key`. The function `rowKey` reads the column in the table that the output has. `copyRowKey` reads it in the table that `assembly.place` got as `frames`.
- **A member is empty** if there is no such row, if the table has no column `key`, if the column isn't text, or if the text is empty.
- A graph can write any text into `key`. The members return the written text, which can differ from the one in the author's list.
- For a copy of a copy, the members give the row of the outermost copy. If a group of two lamps is copied to `yard` and `lot`, a lamp gives `yard`, and the members don't tell the two lamps apart.
- **A change of only the key of a copy's row isn't announced,** because the picture stays the same: `GeneratedRun::changed` is false, and `version` stays. The members give the new text after the `update`. So read them when you need them, or again after each `update`.
- A change of a part's own key is announced like any other change, because the key is in the output.
- **If a placement is in several outputs that the block shows,** the first output with a key for it counts.
- **Wires have no row,** because a wire isn't a face.
- The keys aren't saved. After a file is loaded, they are there from the first `update` on.
- For 10,000 copied parts they add about 7 ms to an update that changes something, and 0.5 MB.

### The table of a part

- **`GeneratedOutput::tables`** has the name of the table that each placement of `mesh` comes from, such as `fence posts`. `table(i)` takes the place in `PlacedMesh::placements`, and wires have a name too.
- The name is the one in the assembly. For a single body, and for a table that is an output itself, the name is the name of the output.
- **If a part is drawn once although several tables have it,** the first table counts.
- **The names belong to the block and not to the mesh.** Two blocks can share a mesh and have other names, if they show different outputs with equal parts. A change of only a name isn't announced, like that of the key of a copy's row.
- Only C++ code can ask for them, and no member of a face gives them. The command [`ubertopo.generated.overlaps`](#parts-that-stand-in-each-other) names them in its answer.

## Spaces for a cut

- **`generated_spaces(generated)`** (`generated_faces.h`) says which space is behind and in front of each face, and whether a space is solid or empty. The result has the type `RenderSpaces`, like that of `render_spaces()` for a complex.
- Behind and in front are meant as the face is drawn. So a solid block is behind its bottom.
- The faces have their numbers in the picture. Each placement has spaces of its own, and only the outside, number 0, is shared.
- The value `NotStated` means that the graph doesn't say which parts are solid, for example for a fence of sheets.
- **A building of single faces** has one empty space for each storey. A cut shows open rooms and fills nothing, and the walls are lines without thickness.
- Each call goes through all faces: 5 ms for 268,000. Keep the result as long as the block's `version` stays.

## Old documents

- **Later versions load documents with these blocks** ([PD-017](../procedural-decisions.md#pd-013-to-pd-017-the-evaluator-cores-five-questions-2026-12-23)), but may show something else ([PD-052](../procedural-decisions/from-pd-050.md#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30)). What isn't promised is in [procedural-ir-text.md](procedural-ir-text.md#old-texts).
- **If an op has changed since,** its nodes are migrated while the file is read ([procedural-migrations.md](procedural-migrations.md)). The document doesn't count as changed. If a node can't be migrated, the block's error says which and why, and the file keeps it.
- Saved documents are kept in `source/ubertopo/tests/data/proc/kept/documents/`, one for each pair of kept texts. `test_dcc_proc_generated_kept` loads them. They are never written again. `NOTE.txt` there says how to add another.

## Commands

| Command | What it does |
|---|---|
| `ubertopo.generated.new` | Adds an object with a block and an empty graph. Inputs `name`, `location`, `parent`, `select`; outputs `object`, `block`, `graph` |
| `ubertopo.generated.copy` | Copies an object with its block and its graph, so that each can be changed alone. Groups in the graph stay shared. Inputs `object`, `select`; the same outputs |
| `ubertopo.generated.overlaps` | Lists the parts that stand in each other ([below](#parts-that-stand-in-each-other)). Changes nothing |

- The first two are one undo step each. The third makes none.
- coredcc's `core.object.duplicate` doesn't copy the graph. A change to it changes both objects.

### Parts that stand in each other

`ubertopo.generated.overlaps` compares all parts of all objects that show a generated block, hidden objects too. It finds a lamp in the drive or a building on the fence.

- **Call `update` first.** The command doesn't run the graph. An object whose block isn't `Ready` isn't compared, and `notCompared` says why. So does an object with a scale of 0.
- **It also lists overlaps that are meant,** such as posts in the ground. The fenced site has 9 groups without any mistake. Groups in which few of a table's parts overlap come first, and most mistakes are there.
- **It can't find** wires, parts that enclose nothing, objects that aren't generated, parts that only touch, gaps, and parts that are missing or stand in the air.
- A body counts as solid with its rooms, so a chair in a room is listed too. `insideA` or `insideB` counts such parts.

| Input | What it does |
|---|---|
| `objects` | Only overlaps with a part of one of these objects. Empty: all |
| `leaveOut` | Names of tables to leave out. A name that no table has is refused, and the message lists the names. If some blocks weren't compared, a note says it instead, because their tables aren't known |
| `tolerance` | Overlaps in which no wider ball fits are ignored. 0.001 m unless given |
| `pairsPerGroup` | How many pairs each group names. 3 unless given |

| Output | What it has |
|---|---|
| `notCompared` | `object`, `name` and `reason`. If it isn't empty, the groups aren't complete |
| `groups` | One entry for two tables and the materials that are crossed |
| `undecided`, `skipped` | Two tables and a `pairCount`: pairs that were given up, and pairs that weren't compared because of the limit of work |
| `notes` | Texts: what `leaveOut` hides, wires, parts that enclose nothing, two objects that show the same parts in one place |

Each group has the following fields for side A of the group, and the same fields for side B:

| Field | What it is |
|---|---|
| `objectA`, `nameA`, `tableA` | The object, its name, and the [table](#the-table-of-a-part) of the parts |
| `materialsA` | The materials of A's faces that parts of B go through. Empty if none is crossed |
| `partsA`, `allPartsA` | How many parts of the table overlap here, and how many it has |
| `insideA` | How many of them stand wholly inside the other part. Absent if none does |

- For the whole group it has `pairCount`, `ballDiameter` (the widest ball found inside both parts of a pair) and `pairs`.
- **A pair** has `rowKeyA`, `copyRowKeyA`, `rowKeyB` and `copyRowKeyB` ([the row of a part](#the-row-of-a-part), absent if there is none), `ballDiameter`, and `point`, a place in both parts.
- **Time:** 1.0 to 1.3 s for the fenced site with its 567 parts. The command stops at 15 million units of work, which took about 3 s for 6,700 trees. The rest is counted in `skipped`.
- Each list has at most 50 entries, and a note says how many more there are.
