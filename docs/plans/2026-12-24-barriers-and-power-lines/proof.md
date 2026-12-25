# Plan 6: the proof and the tests

Part of [the plan](../2026-12-24-barriers-and-power-lines.md), draft 2.

## The graphs

1. **`power_line`:** a path with three corners, stations at the corners and evenly between them (`even`, at most 40 m apart), a group for the line with a pole, a cross-arm, insulators, three wires and an earth wire. It takes the heights of the ground as a column for the stations. It replaces `g2_recipe`.
2. **`barriers`:** a closed fence with posts spread evenly, a porosity, and a noise wall with a coping that is swept along a sloping path with a corner.
3. **`joined_pole`:** one pole with its arm and insulators, joined by `body.realize`, made into a prototype with connectors for the wires, and placed along the path of graph 1.

## What they have to show

| # | Proof |
|---|---|
| P1 | All three graphs give the same bytes from a coredcc document, from text, and without coredcc |
| P2 | Another corner at the end of the path leaves the ids of all earlier stations, poles and wires |
| P3 | Moving one corner of the fence changes only the two runs beside it: all posts keep their ids, and all but those of the two runs and at their ends keep their frames |
| P4 | Each wire ends on the connectors of its two poles, within one step in each axis |
| P5 | On flat ground all wires of equal span share one prototype |
| P6 | The joined pole is one valid body with at least one region for each part, and each face keeps its class and material |
| P7 | The fence keeps its porosity through `body.set_columns`, saving and loading |
| P8 | A group at two depths draws the same random choices for its stations |
| P9 | A fence joined with its posts and a wall in one `body.realize` is valid at the full check |

## Tests against mistakes

- **Random sweeps:** paths with 2 to 12 corners, slopes up to 30%, open and closed sections. Each accepted shape has to pass the full check. Paths that cross themselves have to be refused. Sections include thin, sloped and undercut copings, which failed most in the pressure test.
- **Stations** along paths in 360 directions whose length is a multiple of the spacing: always the same number, also for closed paths.
- **Random `revolve` and `shape.mirror`,** against the volume calculated from the section.
- **Random assemblies** of boxes that touch, overlap or stand apart, with quarter turns, mirrors and other turns, with closed gaps between them, and with one part inside another. The volume is compared with the exact one.
- **`build_regions` with and without the shortcut** on bodies of wires.
- **Every refusal** in [ops.md](ops.md) has a test.
- **Hashes** of all results are pinned, so CI compares the compilers.

## Measurements

First, unchanged and edited runs with 100 and 1,000 poles, on flat and on uneven ground; joining 1, 10 and 100 poles; memory of the cache.
