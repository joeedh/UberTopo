# Procedural code: what is in which folder

The code of procedural graphs is in three folders of `source/ubertopo/`:

- **`proc/`** has the graphs themselves: their text, checks and evaluation, and the nodes that need no geometry. It uses only
  litestl (with its `detmath`) and `ident/`.
- **`shape/`** has the nodes that make geometry, and what a host needs to draw the results. It uses `proc/` and the B-rep code.
- **`dcc/proc/`** puts graphs into coredcc's documents. Only code under `dcc/` includes coredcc
  ([DEC-027](../decisions.md)). `node_types` makes coredcc's node types from the table of ops, for the kit (`kind`) and for
  ops that plugins add, replace and remove ([`plugin_ops`](procedural-plugin-ops.md)). `dcc/plugin_nodes.h` is what plugins include for that.

`gen/` has the generators that need nodes of their own, such as roads and terrain. The distance from a road (`corridor.clearance`) and the error for a road that digs into level places (`corridor.keep_clear`) are in `gen/road/`. The ops for a drive that joins a road (`road.mouth`, `terrain.level_mouth` and `corridor.apron`) are in `gen/road/mouth/`, and those for bridges and culverts (`corridor.deck`, `corridor.supports`, `corridor.edge` and `corridor.culvert`) in `gen/road/bridge/`. Level ground and lines on the ground are in `gen/terrain/`. So are hollows (`terrain.basin`) and the heights for a river's line (`ground.descend`). Lakes, rivers (`water.lake`, `water.river`, `water.at` and `water.cover`) and the body of the water (`water.body`) are in `gen/water/`. The search for the places where a road is over water (`water.crossings`) is in `gen/water/crossings/`, and uses the code of `corridor.fit` for the slopes.

## `proc/`

| Folder | What it has |
|---|---|
| `text/` | The graph text and the values text: reading and writing them |
| `graph/` | A graph in memory with its values, the table of ops, the check of a graph, scripts, and the errors |
| `value/` | What flows between nodes: literals, lists, grids, objects, and estimates of their size |
| `run/` | The evaluator: a run, its cache, the ids of elements, what an op is called with, and the state of feedback nodes |
| `nodes/columns/` | Numbers, vectors, texts, and collections with their columns |
| `nodes/place/` | Frames, prototypes, placements, assemblies and layouts |
| `nodes/row/` | The type `row`, and the ops that read one row of a table |
| `nodes/scatter/` | Smooth noise at points, random numbers and turns for rows, room between rows, and sums over groups of rows |

## `shape/`

| Folder | What it has |
|---|---|
| `profile/` | Outlines in a plane: `profile` for walls, `section` for sweeps |
| `faces/` | The type `shape` (faces that aren't a body yet), and the ops that make and change one: extrusion, openings, roofs |
| `path/` | Paths, stations along them, the line of a road with its bends and heights, and such a line as short straight pieces (`chords.cc`) |
| `sweep/` | Shapes made by moving a section along a path, turning it about an axis, or mirroring a shape |
| `deform/` | Cuts a shape into bands and moves it by a formula, for twists and bends: `shape.twist` with the check of its volume, and `shape.bend`. `place_ops` has `place.twist` and `place.bend`, which move placed parts by the same function |
| `body/` | The type `body`, `body.finish`, curved faces, and columns on faces |
| `join/` | `body.realize`, which makes one body of placed ones |
| `wire/` | Wires between two frames, and the tubes that a host draws for them |
| `scatter/` | Points of a grid that are inside an outline, the area of an outline, distances from areas, lines and placed parts, and the heights, crowns and layers of a stand |
| `draw/` | What a host draws and picks: triangles, normals, the mesh of all placed bodies, and repeated bodies as copies |
| `overlap/` | Which placed parts stand in each other, in groups by table and by the materials that are crossed |

`all_ops` and `units.h` are for the whole folder, so they are directly in `shape/`.

## What a body is

- **A body is any finished part that a graph makes:** a building, a pole, a fence post, or a piece of ground with a road in
  it. The word has nothing to do with buildings.
- A body is finished: the body's points are on the grid, the faces have been checked, and no op changes the body afterwards. A `shape` is
  the unfinished form that ops still change.
- **It can have rooms** (spaces that are marked empty) and wires, which are edges without faces.
- **The name stays,** because `body` is the name of a value type, and saved graphs use it.
