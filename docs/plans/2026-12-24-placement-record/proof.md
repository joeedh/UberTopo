# Placement record: the proof graph

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3. It is what the last stage builds: a line of poles with cross-arms and insulators on test bodies (boxes), and the ends of the wires between them.

**How it was checked:** a script outside the repository has the signatures of [ops.md](ops.md) as data and simple versions of the ops, with the rule of levels for ids. It checked the types of all 83 links and ran the graph
with the seeds 1, 2 and 3 [run]. A second script worked out the same places from fractions and 3 × 3 matrices, without quaternions and without the formula of `place.mate`; the numbers are equal. The script was run again for draft 3, with the new versions of `place.mate`, `place.offset` and the reader, and gives the same numbers. It draws other random numbers than `random.pick`, so its choice of poles isn't the one that the test will see.

## The definitions

```
root ─ pole (twice)                         prototypes made once, at depth 1
     ─ line ─ arm, insulator                a line at depth 1
     ─ wires
     ─ site ─ line ─ arm, insulator         the same line at depth 2, mirrored
            ─ wires
```

**How to read the tables:** a number is the row whose output is linked; the output is named only if there are several. Other values are literals or parameters.

### `pole`, 5 nodes. Input: `height`: float. Output: `prototype` (5)

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `body.box` | 0.25, 0.25, height | body |
| 2 | `math.sub` | height, 0.25 | float |
| 3 | `vec.make3` | 0, 0.125, 2 | vec3 |
| 4 | `connector.add` | name "seat", kind "arm", at = 3, x 0 0 1, z 0 1 0 | connector |
| 5 | `proto.make.body` | content = 1 body, before = 4; connectors: none | proto |

In node 3 the third input is linked to node 2; the other two are literals. The seat is on the side of the pole, 0.25 below its top.

### `arm`, 2 nodes. Output: `prototype` (2)

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `body.box` | 2.5, 0.25, 0.25 | body |
| 2 | `proto.make.body` | content = 1 body; connectors: the list below | proto |

| name | kind | at | x | z |
|---|---|---|---|---|
| base | base | −1.25 0.0625 0.125 | 0 0 1 | −1 0 0 |
| inner | insulator | −0.5 0 0.25 | 1 0 0 | 0 0 1 |
| outer | insulator | 1 0 0.25 | 1 0 0 | 0 0 1 |

- **`base` is on the end face of the arm,** 0.0625 beside its middle. So `place.mate` has to turn the arm and to move it, and an error in the mirroring shows.
- A box stands on z = 0 and has its middle on the z axis.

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
| 8 | `place.at` | frames = 7; mirror true, also in 11 and 18 | coll: the poles |
| 9 | `place.connectors` | 8; name "seat" | coll |
| 10 | group `arm` | – | proto |
| 11 | `place.at` | frames = 9, prototype = 10 | coll |
| 12 | `place.mate` fastened | items = 11, parents = 8, connector "base", parent_connector "", offset 0.125 | coll: the arms |
| 13 | `place.connectors` | 12; name "" | coll: all connectors |
| 14 | `attr.get` | 13; "connector_kind" | string column |
| 15 | `column.is` | a = 14, text "insulator" | bool column |
| 16 | `filter` | 13, 15 | match, rest: coll |
| 17 | group `insulator` | – | proto |
| 18 | `place.at` | frames = 16 match, prototype = 17 | coll |
| 19 | `place.mate` fastened | items = 18, parents = 12, connector "foot", parent_connector "", offset 0.0625 | coll: the insulators |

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

The stations are at (0, 0), (10, 0), (20, 0) and (20, 10). The path turns left at the third. The second pole is mirrored. h is the height of a pole, 8 or 10.
- **The origins of the arms** are at z = h − 0.375.
- **The connectors `wire`** are at z = h + 0.4375. That is the seat at h − 0.25, plus 0.125 from the middle of the arm to its top, 0.0625 for the offset of the insulator and 0.5 for its height.

| Pole | Arm's origin | `wire` on `inner` | `wire` on `outer` |
|---|---|---|---|
| 0 | (0.0625, 1.5) | (0.0625, 1) | (0.0625, 2.5) |
| 1, mirrored | (10.0625, −1.5) | (10.0625, −1) | (10.0625, −2.5) |
| 2, turned | (18.5, 0.0625) | (19, 0.0625) | (17.5, 0.0625) |
| 3, turned | (18.5, 10.0625) | (19, 10.0625) | (17.5, 10.0625) |

- **Six wires:** from each connector of poles 0 to 2 to the one on the same side of the next pole.
- **The site's** are at (x, 50 − y) with the same z.
- All numbers are sums of powers of two, so they have to agree **bit for bit**. They do in the script, for the heights (8, 8, 10, 10), (10, 10, 10, 8) and (8, 8, 8, 10).
- **Mirrored arms:** in the line only that of pole 1; in the site all but that of pole 1.
- **44 ids,** all different: 4 + 4 + 8 instances and 6 wires in the line, and as many in the site.
- **Parents,** outside the group `line`: the two insulators of arm i name row i of the output `arms` in `attached_to`, and arm i names row i of `poles`.
- **The reader for hosts** reports nothing for the three tables of the line, nor for those of the site.
- **The body** has 16 boxes with 96 different faces. No two boxes touch or overlap [run], so merging them needs nothing but copying.
- **Prototypes:** 6 are made. The poles are made once each, though both lines use them. The arm and the insulator are made at two depths.
- **The poles' types** are the same in the line and in the site, because the draw keys don't depend on the depth.

## What the graph would notice

In draft 1 `place.mate` changed no frame of this graph, so an op that did nothing would have passed. The script now ran the graph with faulty versions of `place.mate` and with wrong links [run]. There are 24 ends of wires, in the line and
the site together.

| Fault | Wrong ends | First end, instead of (0.0625, 1, 8.4375) |
|---|---|---|
| `place.mate` does nothing | 24 | (0, 0.875, 7.25) |
| It ignores the offset | 24 | (0.0625, 0.875, 8.375) |
| It has the wrong sign for the offset | 24 | (0.0625, 0.75, 8.3125) |
| It leaves out the half turn | 24 | (−0.0625, −0.5, 7.4375) |
| It ignores the mirrored flags of parent and part | 8, all at the mirrored pole | Right here. At pole 1 (10.0625, 1, 8.4375), not (10.0625, −1, 8.4375) |
| It ignores only the parent's flag | 8, the same | Pole 1: (9.9375, 1, 8.4375) |
| It ignores only the part's flag | 8, the same | Pole 1: (9.9375, −1, 8.4375) |
| It mirrors positions, but not turns | 8, the same | Pole 1: (9.9375, 0.5, 8.4375) |
| The insulators are mated to node 11, the arms before their mate | 24 | (0, 0.9375, 7.25) |
| Node 12 or node 19 has the offset 0 | 24 | (0.0625, 0.875, 8.4375) or (0.0625, 1, 8.375) |
| The insulators are used without node 19 | 24 | (0.0625, 1, 8.375) |

- **What it still can't show:** all connectors here point along axes, and parents and parts always have equal flags. Directions in general position, and a part and a parent with different flags, are left to the test of stage 4.
- **The ops that draft 3 added** (`attr.remove`, `column.has_ref`, `place.turn`, the input `offsets`) aren't in this graph. The graphs of [ops.md](ops.md#what-a-graph-looks-like) are tests of stage 4.

## What the stage checks

- The graph is made as a `GraphDef` in a coredcc document, node by node, translated, and written as `placement.graph.txt` and `placement.values.txt`. A program without coredcc runs the files. Both runs give the hashes in `placement.expected.txt`.
- The numbers above, in both runs.
- The run is strict (only `Exact` ops). The ops on test bodies are allowed in it only if they are exact too; if one isn't, it says so, and the body is checked in a run of its own.
- **Edits, each followed by the bridge and a run:** a pole gets taller: only its prototype and what stands on it change, and no id. A connector is renamed: the run stops with the error of [ops.md](ops.md#placements). The connector gets its
  name back, and the first result comes back.
