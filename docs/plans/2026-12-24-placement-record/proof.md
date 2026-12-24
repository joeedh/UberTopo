# Placement record: the proof graph

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 1. It is what the last stage builds: a line of poles with cross-arms and insulators on test bodies (boxes), and the ends of the wires between them.

**How it was checked:** a script outside the repository has the signatures of [ops.md](ops.md) as data and simple versions of the ops, with the rule of levels for ids. It checked the types of all 82 links and ran the graph
with the seeds 1, 2 and 3 [run]. It draws other random numbers than `random.pick`, so its choice of poles isn't the one that the test will see.

## The definitions

```
root ─ pole (twice)                         prototypes made once, at depth 1
     ─ line ─ arm, insulator                a line at depth 1
     ─ wires
     ─ site ─ line ─ arm, insulator         the same line at depth 2, mirrored
            ─ wires
```

**How to read the tables:** a number is the row whose output is linked; the output is named only if there are several. Other values are literals or parameters.

### `pole`, 4 nodes. Input: `height`: float. Output: `prototype` (4)

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `body.box` | 0.25, 0.25, height | body |
| 2 | `vec.make3` | 0, 0, height | vec3 |
| 3 | `connector.add` | name "seat", kind "arm", at = 2, x 1 0 0, z 0 0 1 | connector |
| 4 | `proto.make.body` | content = 1 body, before = 3; connectors: none | proto |

### `arm`, 2 nodes. Output: `prototype` (2)

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `body.box` | 0.25, 2.5, 0.25 | body |
| 2 | `proto.make.body` | content = 1 body; connectors: the list below | proto |

| name | kind | at | x | z |
|---|---|---|---|---|
| base | base | 0 0 0 | 1 0 0 | 0 0 −1 |
| left | insulator | 0 1 0.25 | 1 0 0 | 0 0 1 |
| right | insulator | 0 −0.5 0.25 | 1 0 0 | 0 0 1 |

The two sides differ, so that a missing or doubled mirror shows.

### `insulator`, 2 nodes. Output: `prototype` (2)

A box of 0.125 × 0.125 × 0.5 with the connectors `foot` (kind base, at 0 0 0, z 0 0 −1) and `wire` (kind wire, at 0 0 0.5, z 0 0 1), x 1 0 0 for both.

### `line`, 19 nodes. Inputs: `types`: coll, `seed`: int. Outputs: `poles` (8), `arms` (12), `insulators` (19)

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `test.stations` | count 4, gap 10, turn_at 2 | coll |
| 2 | `random.pick` | 1, seed; "type", choices timber 1, steel 1 | string column |
| 3 | `column.lookup` | keys = 2, from = types; "name", "prototype" | prototype column |
| 4 | `attr.set` | 1, 3; "prototype" | coll |
| 5 | `attr.get` | 4; "number" | int column |
| 6 | `column.compare` equal | a = 5, number = 1 | bool column |
| 7 | `attr.set` | 4, 6; "mirrored" | coll |
| 8 | `place.at` | frames = 7 | coll: the poles |
| 9 | `place.connectors` | 8; name "seat" | coll |
| 10 | group `arm` | – | proto |
| 11 | `place.at` | frames = 9, prototype = 10 | coll |
| 12 | `place.mate` fastened | items = 11, parents = 8, connector "base", parent_connector "", offset 0 | coll: the arms |
| 13 | `place.connectors` | 12; name "" | coll: all connectors |
| 14 | `attr.get` | 13; "connector_kind" | string column |
| 15 | `column.is` | a = 14, text "insulator" | bool column |
| 16 | `filter` | 13, 15 | match, rest: coll |
| 17 | group `insulator` | – | proto |
| 18 | `place.at` | frames = 16 match, prototype = 17 | coll |
| 19 | `place.mate` fastened | items = 18, parents = 12, connector "foot", parent_connector "", offset 0 | coll: the insulators |

### `wires`, 4 nodes. Input: `insulators`: coll. Output: `pairs` (4)

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `place.connectors` | insulators; name "wire" | coll |
| 2 | `attr.get` | 1; "is_last" | bool column |
| 3 | `filter` | 1, 2 | match, rest: coll |
| 4 | `attr.join` | 3 rest, from = 1; "next", "to_" | coll with `frame` and `to_frame`, a row for each wire |

### `site`, 6 nodes. Inputs: `types`, `seed`. Outputs: `poles` (3), `arms` (4), `insulators` (5), `pairs` (6)

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | group `line` | types, seed | poles, arms, insulators |
| 2 | `frame.make` | at 0 50 0, x 1 0 0, z 0 0 1 | frame |
| 3, 4, 5 | `place.move` | 1 poles, 1 arms, 1 insulators; by = 2, mirrored true | coll |
| 6 | group `wires` | 5 | coll |

### `root`, 12 nodes. Input: `seed`: int

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1, 2 | group `pole` | height 8; height 10 | proto |
| 3 | `proto.entry` | name "timber", prototype = 1 | coll |
| 4 | `proto.entry` | before = 3, name "steel", prototype = 2 | coll |
| 5 | group `line` | types = 4, seed | poles, arms, insulators |
| 6 | group `wires` | 5 insulators | coll |
| 7 | group `site` | types = 4, seed | poles, arms, insulators, pairs |
| 8, 9, 10 | `body.realize` | 5 poles, 5 arms, 5 insulators | body |
| 11, 12 | `body.merge` | 8 and 9; 11 and 10 | body |

Outputs: the three collections and the pairs of the line, the same four of the site, and the body (12).

## What it has to give

The stations are at (0, 0), (10, 0), (20, 0) and (20, 10). The path turns left at the third. The second pole is mirrored. With h the height of a pole, 8 or 10, the connectors `wire` are at z = h + 0.25 + 0.5:

| Pole | `left` | `right` |
|---|---|---|
| 0 | (0, 1) | (0, −0.5) |
| 1, mirrored | (10, −1) | (10, 0.5) |
| 2, turned | (19, 0) | (20.5, 0) |
| 3, turned | (19, 10) | (20.5, 10) |

- **Six wires:** from each connector of poles 0 to 2 to the one of the same name on the next pole.
- **The site's** are at (x, 50 − y) with the same z.
- All numbers are sums of powers of two, so they have to agree **bit for bit**. They do in the script, for the heights (8, 8, 10, 10), (10, 10, 10, 8) and (8, 8, 8, 10).
- **Mirrored arms:** in the line only that of pole 1; in the site all but that of pole 1.
- **38 ids,** all different: 4 + 4 + 8 instances and 6 wires in the line, 4 + 4 + 8 instances in the site.
- **Parents,** outside the group `line`: the two insulators of arm i name row i of the output `arms`, and arm i names row i of `poles`.
- **The body** has 16 boxes with 96 different faces.
- **Prototypes:** 6 are made. The poles are made once each, though both lines use them. The arm and the insulator are made at two depths.
- **The poles' types** are the same in the line and in the site, because the draw keys don't depend on the depth.

## What the stage checks

- The graph is made as a `GraphDef` in a coredcc document, node by node, translated, and written as `placement.graph.txt` and `placement.values.txt`. A program without coredcc runs the files. Both runs give the hashes in `placement.expected.txt`.
- The numbers above, in both runs.
- The run is strict (only `Exact` ops). The ops on test bodies are allowed in it only if they are exact too; if one isn't, it says so, and the body is checked in a run of its own.
- **Edits, each followed by the bridge and a run:** a pole gets taller: only its prototype and what stands on it change, and no id. A connector is renamed: the run stops with the error of [ops.md](ops.md#placements). The connector gets its
  name back, and the first result comes back.
