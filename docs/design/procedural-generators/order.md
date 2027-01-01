# Procedural generators: check of the order

Part of [procedural-generators.md](../procedural-generators.md): its section 4. The nodes themselves are in [nodes.md](nodes.md).

## 4. Check of the order

Each generator was walked through its nodes.

| Generator | Path through the nodes | Latest stage |
|---|---|---|
| G1 | input → profile.make → frame.fit → series → extrude → roof.pitched → shape.faces, filter → layout.grid → random.pick → face.openings → attr.set, shape.set_faces → body.finish → proto.make.body → place.set → output | 1 |
| G2 | section.make → revolve, and extrude → shape.mirror → body.finish → proto.make.body with connector.add (pole, insulator, cross-arm); curve.polyline → curve.stations → place.offset (ground heights) → place.at (poles) → place.connectors → place.at → place.mate (cross-arms) → place.connectors → filter (by the connector's kind) → place.at → place.mate (insulators) → place.connectors → filter, attr.join → wire.span; for one body: assembly.add → body.realize; section.make → sweep (fence, wall) → body.finish → body.set_columns (porosity) → proto.make.body → place.set → output | 2 |
| G3 | input → terrain.grid → terrain.body; curve.alignment → curve.stations; road.section → corridor.fit → corridor.place → body.finish → output | 3 |
| G4 | sample.lattice → random.pick, random.value, column.by_text → prune.spacing → query.inside, query.distance, corridor.clearance, field.noise → logic, filter → ground.height, place.offset, random.turn, place.turn → random.pick, column.join_text, column.lookup → place.at (section.make → revolve → body.finish → proto.make.body for the plants) → stand.measure, aggregate, stand.layers → output | 4 |
| G5 | input → terrain.grid → ground.follow, terrain.level_along (beside the road) → place.points, column.by_text, attr.set → ground.height, place.offset → terrain.level → ground.drape, terrain.level_along (drive) → a group for each row (G1, with `row.number` and `row.seed`) → place.at → groups for fence, gate, mast and lamp (G2) → place.joint (gate, camera) → assembly.add → assembly.place (masts, lamps) → corridor.fit → corridor.keep_clear → corridor.place → G4 for the plants → output | 5 |

**G2's whole path is proven:** plan 6 ran it from texts without coredcc, as a line of placed parts, as a line of joined poles, and as a fence with a noise wall
([stage 5](../../plans/2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md)). The insulators sit on connectors of the cross-arm, so no array is needed.

**G3's whole path is proven:** plan 7 ran it from texts without coredcc, as a tile with a road, and with G2's power line and G1's building beside the road
([stage 7](../../plans/2026-12-25-terrain-and-road-outcome/stage-7-proof.md)).

Plan 8 proved the whole path of G4 by running it from texts without coredcc, as a wood of 2 km × 2 km with a road, a clearing and a power line
([stage 9](../../plans/2026-12-27-vegetation-stand-outcome/stage-9-proof.md)). Unlike the earlier order in this table, the spacing step runs before the masks, so that a mask
only removes plants and moves none of the others.

**G5's whole path is proven:** plan 9 ran it from texts without coredcc, as a compound with a road and a wood on 18 different sites
([stage 5](../../plans/2026-12-28-small-site-outcome/stage-5-site.md)). It needed neither `profile.inset`, which came later, nor `merge`.

**G1's whole path is proven:** plan 5 ran it from a text without coredcc, once with a flat roof and once with `roof.pitched`, with a `switch` for the level of
detail before the materials ([stage 5](../../plans/2026-12-24-simple-building-outcome/stage-5-proof.md)).

What the walk changed:
- **The placement record moved from stage 2 to stage 1.** G1 builds in its own frame, so it needs one to be
  put in the world.
- **Inset moved out of stage 1.** Parapets no longer need it.
- **Revolve moved from stage 4 to stage 2,** because poles need it before trees do.
- **G2 takes ground height as an optional column,** because `ground.height` arrives in stage 3. The column has to be made from the line's own
  stations, since a column fits rows only by their ids. So the group for the line takes the stations as an input.
- **Simple fastening is in stage 2** and typed mates in stage 5, since crossarms and wires need only the
  first.

Stages 0 and 1 can be built side by side. The stage 1 operators are plain functions with their own tests, and
need the evaluator only when they become nodes. G1 was to be finished when it runs from IR text without coredcc, which it does since plan 5.
