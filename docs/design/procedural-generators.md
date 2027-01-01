# Procedural generators: proposed minimum set

> **Scope:** the procedural system is general. It isn't exclusive to the outdoor environment generators that are
> built first; they are only its first users. Nodes, the evaluator and the placement record shouldn't assume
> outdoor environments.

Status: **draft**, 2026-12-20. The owner accepted the recommendations of §8 (PD-003 to PD-008 in
[procedural-decisions.md](../procedural-decisions.md)). The nodes of stage 0 are built (2026-12-23, [plan
3](../plans/2026-12-23-evaluator-core-outcome.md)), and so are frames, prototypes and placements (2026-12-24, [plan
4](../plans/2026-12-24-placement-record-outcome.md), described in [procedural-placements.md](procedural-placements.md)). The nodes of stage 1 and with them the first generator, G1, are built too (2026-12-24, [plan
5](../plans/2026-12-24-simple-building-outcome.md), described in [procedural-buildings.md](procedural-buildings.md)). So are the nodes of stage 2 and G2 (2026-12-25, [plan
6](../plans/2026-12-24-barriers-and-power-lines-outcome.md), described in [procedural-barriers.md](procedural-barriers.md)), and the nodes of stage 3 and G3 (2026-12-26, [plan
7](../plans/2026-12-25-terrain-and-road-outcome.md), described in [procedural-terrain.md](procedural-terrain.md)), and the nodes of stage 4 and G4 (2026-12-28, [plan
8](../plans/2026-12-27-vegetation-stand-outcome.md), described in [procedural-vegetation.md](procedural-vegetation.md)), and the nodes of stage 5 and G5 (2026-12-28, [plan
9](../plans/2026-12-28-small-site-outcome.md), described in [procedural-sites.md](procedural-sites.md)). A few nodes were put off, and [nodes.md](procedural-generators/nodes.md) names them.
The rest is still a proposal. This is not an implementation plan.

| Sections | File |
|---|---|
| 1. Summary, 2. The generators, 6. Hard parts and risks, 8. Questions for the owner | This page |
| 3. Helper nodes by stage | [nodes.md](procedural-generators/nodes.md) |
| 4. Check of the order | [order.md](procedural-generators/order.md) |
| 5. Assemblies | [assemblies.md](procedural-generators/assemblies.md) |
| 7. Houdini | [houdini.md](procedural-generators/houdini.md) |

Background: [procedural-core.md](procedural-core.md), [procedural-decisions.md](../procedural-decisions.md),
[procedural-tasklist.md](../plans/procedural-tasklist.md), DEC-025 and DEC-027 in
[decisions.md](../decisions.md). R-numbers are the requirements in §8 of the
[requirements matrix](../research/simulation-requirements/requirements-matrix.md). Code paths are under
`source/ubertopo/`. "Exists" was checked in the source on 2026-12-20; nothing was built or run.

## 1. Summary

| Order | Generator | What it adds to the system |
|---|---|---|
| G1 | Simple building | Extrusion, openings, named parts, regions, levels of detail |
| G2 | Barriers and power lines | Curves, sweeps, mirror, instancing, connectors |
| G3 | Terrain tile with a road | Curved surfaces, editing one generator's output from another |
| G4 | Vegetation stand | Scatter, fields, spatial queries, large instance counts |
| G5 | Small site (fenced compound) | Groups inside groups, seeds, moving assemblies, all the others together |

- **First generator: G1, the simple building.**
  - Buildings are the main reflectors and occluders for both acoustics and cameras.
  - It needs the fewest new nodes (10 beyond the evaluator's own) and no curves, instancing or terrain.
  - It tests what is most expensive to get wrong: ids that survive a change of storey count or window spacing.
  - Roads already exist as C++ for one fixed layout, so they would test the graph less. See question 1.
- **Keep the first version small:** flat roofs with parapets, plus pitched roofs on rectangular plans only.
  Roofs on arbitrary footprints need the straight skeleton, which is the first item after the minimum set.
- **Assemblies:** use Onshape's idea of one typed mate between two connectors, and require connectors to be
  declared and named. Place parts along a tree; report a closed loop as an error for now.
- **Houdini:** take copy-to-points with attributes, packed instances, named groups as attributes and stable
  scatter. Reject element numbers as identity, and references that bypass the wires.

## 2. The generators

### G1. Simple building
- **Input:** a collection of footprints (polygons, holes allowed) with storey count or height, roof type and
  seed.
- **Output per building:** storeys as regions, walls, floors, roof, parapet, windows and doors. Faces are
  tagged with a semantic class and a material name.
- **Levels of detail** come from switches on one graph: block, block with roof, block with openings. A wall
  keeps its id in all three (R7).
- **Why it is in the set:** "all building types" in [requirements.md](../requirements.md); R1, R2, R3 and R7.
- **Depends on:** stages 0 and 1.
- **Proves:** regions and their occupancy come out right, openings are real holes with a separate pane face,
  and adding a storey leaves the ids of the others alone. All three hold ([results](../plans/2026-12-24-simple-building-outcome.md#the-proofs)).
- **State:** built. The graphs are `building.graph.txt` and `house.graph.txt` in `source/ubertopo/tests/data/proc/`. They differ from the description above:
  - a graph makes one building. Since plan 9 a group can run it for each row of a table with places and sizes (PD-023), and since plan 10 also with [outlines](procedural-buildings.md#buildings-in-a-table);
  - all storeys have the same outline;
  - pitched roofs needed a rectangular plan at first. Since [plan 10](../plans/2026-12-30-other-outlines/stage-2-roofs.md), gable and hip roofs work on any outline.

### G2. Barriers and power lines
- **Output:** fences (sheets with a porosity attribute), noise and perimeter walls, rows of poles or simple
  towers, and catenary wires between them.
- The set includes this generator because of R13 (wires) and R1 (sheets and wires beside solids). Wires endanger drones, and
  noise walls add diffracting edges. Poles are also places to mount sensors.
- **Depends on:** stages 0 to 2. Ground height is an optional column, so it works on flat ground before G3
  exists. The column has a value for each station, so it is made from the line's own stations.
- **State:** built and merged on 2026-12-25 ([UberTopo#18](https://github.com/joeedh/UberTopo/pull/18)). The graphs are `power_line.graph.txt`, `joined_pole.graph.txt` and `barriers.graph.txt` in `source/ubertopo/tests/data/proc/`. All proofs hold
  ([results](../plans/2026-12-24-barriers-and-power-lines-outcome.md#the-proofs)). It differs from the description above:
  - the result is several tables of placed parts, and wires are never joined with solids (PD-027);
  - poles are round and turned. Lattice towers are left for later;
  - paths have straight runs only.
- **Proves:** instancing, the placement record, connectors, and sweep. It is the smallest generator that does.

### G3. Terrain tile with a road
- **Output:** a solid piece of ground from height samples, with one road corridor: lanes, shoulders, cut and fill
  slopes.
- **Why it is in the set:** road networks are a stated requirement; R10 (terrain and ground cover) and R13.
- **Depends on:** stages 0 to 3.
- **Proves:** certified curved surfaces work inside a graph, and one generator can change another's output. Both hold ([results](../plans/2026-12-25-terrain-and-road-outcome/stage-7-proof.md#the-proofs)).
- **State:** built. The graphs are `terrain_road.graph.txt` and `road_side.graph.txt` in `source/ubertopo/tests/data/proc/`. The ground was planned as an open sheet, and is a solid now (PD-036).
- **Limits:** one road that crosses the tile. No junctions, bridges or synthetic terrain shapes.

### G4. Vegetation stand
- **Output:** trees and shrubs as instances of a few prototypes per species, plus a stand record with height,
  stem density and leaf-area profile for the simulations that treat vegetation as a volume.
- The set includes this generator because forests, swamps and deserts are requirements. R9 is a "must" and asks for both
  forms.
- **Depends on:** stages 0 to 4.
- **Proves:** that scatter is stable: changing a density mask adds or removes trees and renames none. Also
  large instance counts. A moved road takes out or gives back only the trees near it, but the masks run for all trees (PD-041).
- **Limits:** simple tree shapes (tapered trunk, crown hull). No branching growth model.

### G5. Small site
- The generator outputs a fenced compound with these parts: perimeter, a gate that opens, two or three buildings, a camera mast that pans
  and tilts, lighting poles, a road to the gate and planting that keeps clear of all of it.
- The set includes this generator because vulnerability surveys are about sites (R17), and because R18 wants one generator's
  parameters exposed through another.
- The generator depends on stages 0 to 5 and on G1 to G4.
- **Proves:** nested groups, per-instance seeds (PD-002), moving mates, and reuse of cached results. All hold ([results](../plans/2026-12-28-small-site-outcome/stage-5-site.md)).
- **State:** built. The graph is `small_site.graph.txt` in `source/ubertopo/tests/data/proc/`, and the [guide](procedural-sites.md) explains it. It differs from the description above:
  - four camera masts instead of one, each with its own direction (PD-042);
  - the road passes the gate, and a drive joins it;
  - buildings from a table were rectangles at first. Since [plan 10](../plans/2026-12-30-other-outlines/stage-3-table.md), each can have its own outline and a gable roof.
- **Limits:** the drive joins the road as a part of its own ([guide](procedural-drive-joins-road.md)). The generator can't build a road that ends at the gate, or a real junction.

### Left out, and why

| Left out | Reason | When |
|---|---|---|
| Roofs on any footprint | Need a robust straight skeleton, which is a project of its own | First after the minimum |
| Lakes and rivers | Shorelines need surface intersection queries, planned for P4d | Second after the minimum |
| Junctions, street networks, parcels | Junction surfaces are the hardest part of roads; parcels also want the skeleton | After water |
| Terrain synthesis | Plain noise gives wrong valleys ([terrain.md](../research/environment-generation/terrain.md) §3.1); imported heights do for now | After junctions |
| Interiors, stairs | Not needed until indoor scenes are confirmed as a goal | Open |
| Vehicles | A use of assemblies, so G5 covers the mechanism | With skeletal work |
| Industrial plants, airports | Site templates over the same nodes | After G5 |

## 6. Hard parts and risks

### 6.1 Slanted faces must be exactly flat
- This is about shapes on a grid, which the graph makes. Meshes with `double` numbers accept faces that are flat except for rounding (DEC-031).
- The builder refuses a face whose points aren't exactly in one plane, unless the complex opts in to
  *projected* faces (`BuildPolicy::allow_projectable_faces`, `topo/builder.h`).
- A vertical wall is always exact. A window in a wall that isn't along an axis usually isn't: its corners get
  rounded off the plane. The same goes for pitched roofs on irregular plans, mitred sweeps and tapered poles.
  The slopes that `roof.pitched` makes on a rectangle along the axes are always exact. On other outlines they can be
  a few millimetres off, and are projected faces ([more](procedural-buildings.md#pitched-roofs)).
- **Proposed:** build each building in its own axis-aligned frame (`frame.fit`), and opt in to projected faces
  for the rest.
- The builder refuses wires lying in a projected face, so imprinting an opening there is unlikely to work.
  That is why `face.openings` rebuilds the wall with its holes. I read this in the code and didn't test it.

### 6.2 Curved shapes and Booleans don't mix
- Booleans take `Lattice` operands only, refuse surfaced faces and wires, and place operands only by quarter
  turns and whole-quantum shifts ([08-booleans.md](core-data-model/08-booleans.md) §1).
- So a swept pipe with a true curved surface couldn't be cut by a Boolean. Early sweeps are faceted partly for
  this reason. Roads keep their own surface and their own way of cutting terrain.

### 6.3 Two ways to build geometry
- `CLAUDE.md` says a modeling operator is a function over `Editor<C>`. The data model says generators use the
  bulk builder ([01-cell-complex.md](core-data-model/01-cell-complex.md) §7). The editor checks and journals
  every step, which is wasted on a new body.
- The builder takes no curves or surfaces, so curved bodies need an editor pass afterwards, as the road tests
  do.
- **Accepted (PD-005):** each operator first computes its points, loops and ids with a shared function. Operators that
  make a new body write them through the builder; operators that change a body use the editor.

### 6.4 Mirror
- Mirroring reverses face winding and swaps front and back, so region hints and per-side attributes have to
  swap too.
- Copying everything and welding would let the smaller of two ids win. Sharing what lies on the plane avoids
  that.
- A face lying in the mirror plane would end up inside the result, so it should be refused or removed on
  request.
- Mirroring gives exact results only if the mirror plane is axis-aligned and lies at a whole or half quantum.

### 6.5 Ids inside groups and instances
- Cached results can be shared between equal groups (PD-002) only if their ids don't contain the caller's
  path.
- **Proven by the spike, with a change:** ids are relative inside a group and completed at its border, but only
  those made in that group. Others keep theirs ([procedural-core §3.4](procedural-core.md)).
- Every value with ids carries the pairs (group node, inner id), not only a `Ref`.
- **Built for instances:** an element of an instance is named by the instance's id and the id inside the prototype. The ids inside a
  prototype stay as they are in every group ([procedural-placements.md](procedural-placements.md#ids-inside-a-prototype-are-sealed)).

### 6.6 Other risks
- **The evaluator can't know geometry types.** `proc/` may link only litestl and `ident/`, so geometry
  operators and value types register from their own target. The spike does this, and it works. Collections, columns
  and placements are in `proc/nodes/`, since they need no geometry.
- The largest single task is to generalise the road code. The test code assumes one road and a fixed grid of
  blocks.
- **Instances don't touch the ground topologically.** A pole and its wire meet by position, not by a shared
  vertex, and a building isn't joined to the terrain. An analysis that needs contact must realize them first.
- **Read regions.** Queries don't report what they read. G4 places its plants before it asks for the road, so
  a moved road leaves the others alone (PD-041).
- **Bevel** has no single meaning on an edge with three or more faces. When it comes, it should start with
  edges that have exactly two faces and refuse the rest.
- **Index-based corner keys.** A footprint without ids of its own gets numbered corners. Adding a corner then
  renames the walls after it, so the node reports such ids as unstable.

## 8. Questions for the owner

Answered on 2026-12-20: yes to every recommendation below (PD-003 to PD-008).

1. **Buildings or roads first?** Recommended: buildings. Roads would show curves and terrain sooner, but
   mostly repackage code that exists. G3 depends on G2 only for stations, so it can move up if you prefer.
2. **Is a building's inside empty or solid?** Recommended: empty, with one region per storey and walls as
   single faces carrying a thickness attribute. Opening a window then really joins the room to the outside.
   Solid blocks are simpler, but an open window would lead nowhere. It can't be left unstated (DEC-028).
3. **May operators that make a new body use the builder instead of the editor?** Recommended: yes. It changes
   the wording of the rule in `CLAUDE.md`. Operators that change a body stay on the editor.
4. Is the straight skeleton part of the minimum? Recommended: no, but add the straight skeleton first after the minimum. Without it, pitched
   roofs work only on rectangles, and other footprints get flat roofs.
5. **Is water part of the minimum?** Recommended: no, second after it. It is in the requirements, so this is a
   real gap until then.
6. **Do generators build in `Lattice` coordinates?** Recommended: yes, for every body. It gives exact results
   and keeps Booleans possible later. `double` would avoid choosing a quantum per prototype.
