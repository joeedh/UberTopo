# Generated geometry in a document: guide for hosts

- **For whom:** the writer of a program with coredcc documents, such as forgedcc, that wants to show what procedural graphs make.
- The plan and its reasons are in [2026-12-24-generated-output.md](../plans/2026-12-24-generated-output.md). What is built so far is in its [outcome](../plans/2026-12-24-generated-output-outcome.md).

## In short

- An object's data can be a block of the type `ubertopo.Generated`. It names a graph, and shows what the graph makes.
- The document saves the graph and the name of the output, not the mesh.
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
- If a block shows something new, `update` tells the scene, and the block's `version` is a number that no block in the process has had.

```cpp
auto runs = generators.update(ctx);
if (!runs.ok()) {
  return runs.status();
}
for (const ubertopo::dcc::GeneratedRun &run : *runs) {
  // run.block, run.state, run.error.describe(), run.run_ms, run.wires
}
```

**It returns** the blocks that it ran, and those that have a new error or no graph any more. An error that was there before isn't listed again.

**It refuses:**

| Status | When |
|---|---|
| `Busy` | coredcc is evaluating a graph or a scene, or the document is being loaded, saved or swept |
| `FailedPrecondition` | The context is of another document, or the kit isn't loaded |

## The members of the block

| Member | What it is |
|---|---|
| `graph` | The graph, of the kind `ubertopo.procedural`. Can be null. Set with undo |
| `output` | The name of the output to show. Empty: all that can be drawn. Set with undo |
| `state` | See below |
| `error` | Why the block shows nothing: the graph, the node and the reason. Empty if there is no error |
| `outputs` | The names of the outputs that can be drawn |
| `materials` | The names that the triangles' material numbers stand for, sorted. The empty name means that the graph states none |
| `wires` | How many wires aren't drawn |
| `version` | The number that renderers compare |

## The states

| State | What it means | What the block shows |
|---|---|---|
| `NotRun` | `update` hasn't seen the block: it is new, loaded or a copy | Nothing |
| `NoGraph` | `graph` is null, or the graph is deleted | Nothing |
| `Failed` | The graph has an error, or its output can't be drawn. `error` says why | Nothing |
| `Stale` | `graph`, `output`, a graph that the block uses, or a block with [heights](procedural-terrain.md#heights-in-a-document) that the graph uses has changed since the last `update` | The old output |
| `Ready` | The block is up to date | The output |

- `state` is worked out when it is read, so it is never `Ready` for an old output.
- **Tell people when a block is empty.** A building disappears while one of its values is out of range. Read `state` and `error` of each block for such a warning, because `update` lists an error only once.
- The message in `error` can contain names of graphs. After a graph is renamed, they are right again with the next `update`.

## What a renderer gets

- **One mesh** through coredcc's `RenderGeometry`, in metres, with a normal for each corner of a triangle, and a face number and a material number for each triangle. All placed parts are in it.
- **Normals:** in a flat face all corners have the normal of the face. In a curved face, such as ground or a road, they differ, so a renderer has to read the normal of each corner to show it smooth. Two faces that meet don't share normals.
- There are no UVs yet.
- **Single faces that enclose nothing are drawn from their front only.** A click hits them from both sides.
- Several blocks can share one mesh. It never changes: `update` gives the block another one.
- **Threads:** the last reference to a `PlacedMesh` has to go on the document's thread.

## Picking

- **Faces can be picked,** with coredcc's `pickScene` and `pickRegion`. Edges, vertices and wires can't. A search for the closest element finds nothing.
- **There are two ways to number a face. Don't mix them up:**

  | Where | What it gives |
  |---|---|
  | The picture (the mesh's face numbers), and `pickRegion` | One number that counts through all faces of the block |
  | A hit of `pickScene` | `instance`, the place of the placed part, and `element`, the face's row in that part's body. Two poles have the same `element` for the same face |

- **To turn one into the other:**

  ```cpp
  #include "ubertopo/dcc/proc/generated_block.h"

  const ubertopo::dcc::Generated *g = ubertopo::dcc::generated_of(library, block);
  const ubertopo::shape::PlacedMesh &mesh = *g->shown->mesh; // null if the block shows nothing
  uint32_t number = ubertopo::dcc::picture_face(mesh, hit);  // PlacedMesh::kNoFace if the hit has no face
  ubertopo::dcc::PickedFace face = ubertopo::dcc::picked_face(mesh, number); // instance and element
  ```

- **All these numbers belong to one mesh.** After `update` shows something new, the same number can be another face. To keep a face, make a reference to it ([below](#faces)).
- **A click answers for the last `update`,** so call `update` before it.
- **The first pick on a new mesh takes longer:** 1.3 ms for a building with 3 storeys, 5 ms with 30. Later ones take about 0.005 ms.
- **Threads:** pick on the document's thread only.

## Faces

- **The block's collection `faces` has every face,** also those that aren't drawn. It is empty while the block shows nothing.
- **There are two ways to name a face in it:**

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
| `class` | What the face is, such as `wall` or `window`. Can be empty |
| `material` | The name of its material, or of its placement's if it has none. Can be empty |
| `area` | In square metres, without its holes. For a curved face, the area of its triangles |
| `thickness` | In metres, as the graph states it. The face itself is a sheet. 0 if the graph states none |
| `normal` | The direction of its front, in the space of the block. For a curved face, the mean direction |

- All members can only be read. The graph decides what they are.
- `area` and `normal` don't include the object's transform.

**To get a reference from a picture or a click:**

```cpp
#include "ubertopo/dcc/proc/generated_faces.h"

coredcc::StableRef a = ubertopo::dcc::generated_face_ref(library, block, version, number);
coredcc::StableRef b = ubertopo::dcc::generated_hit_ref(library, block, version, hit);
```

- `version` is the block's `version` when the picture was made or the hit was found.
- Both give a null reference if the block shows something else by now, if there is no such face, or if the block isn't of this type.

**Two faces can have the same key** if the block shows several outputs that contain the same placement at different places, or several bodies without a placement.
- Such a key gives `FailedPrecondition`, and the functions give a null reference. `faces[N]` still works.
- Set `output` to one of the outputs to avoid it.

## Spaces for a cut

- **`generated_spaces(generated)`** (`generated_faces.h`) says which space is behind and in front of each face, and whether a space is solid or empty. The result has the type `RenderSpaces`, like that of `render_spaces()` for a complex.
- The faces have their numbers in the picture. Each placement has spaces of its own, and only the outside, number 0, is shared.
- **`NotStated`** means that the graph doesn't say what is solid, for example for a fence of sheets.
- **A building of single faces** has one empty space for each storey. A cut shows open rooms and fills nothing, and the walls are lines without thickness.
- Each call goes through all faces: 5 ms for 268,000. Keep the result as long as the block's `version` stays.

## Old documents

- **Later versions load documents with these blocks and show the same** ([PD-017](../procedural-decisions.md#pd-013-to-pd-017-the-evaluator-cores-five-questions-2026-12-23)). What "the same" means, and what isn't promised, is in [procedural-ir-text.md](procedural-ir-text.md#old-texts).
- Two saved documents are kept in `source/ubertopo/tests/data/proc/kept/documents/`. `test_dcc_proc_generated_kept` loads them. They are never written again. `NOTE.txt` there says how to add another.

## Commands

| Command | What it does |
|---|---|
| `ubertopo.generated.new` | Adds an object with a block and an empty graph. Inputs `name`, `location`, `parent`, `select`; outputs `object`, `block`, `graph` |
| `ubertopo.generated.copy` | Copies an object with its block and its graph, so that each can be changed alone. Groups in the graph stay shared. Inputs `object`, `select`; the same outputs |

- Each is one undo step.
- coredcc's `core.object.duplicate` doesn't copy the graph. A change to it changes both objects.
