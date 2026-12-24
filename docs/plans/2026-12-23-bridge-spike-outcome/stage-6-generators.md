# Bridge spike, stage 6: generators G2 and G3 as graphs

Part of the [bridge spike's outcome](../2026-12-23-bridge-spike-outcome.md). The plan is
[2026-12-23-bridge-spike.md](../2026-12-23-bridge-spike.md), section 2. The generators are those of
[procedural-generators/nodes.md](../../design/procedural-generators/nodes.md), section 4.

**Result:** a `GraphDef` and the text carry both graphs. They are translated, checked, written and read back with the
same bytes, in 12 random orders, after undo and redo of every edit, and after save and load. One thing is blocking:
terrain samples as text reach the size limit at about 350 × 350. The rest is usable or awkward.

## What was built

| | G2, barriers and power lines | G3, terrain with a road |
|---|---|---|
| Definitions | 10 | 3 |
| Nodes, of them groups | 115, 11 | 38, 3 |
| Links | 164 | 54 |
| Graph text, values text | 9.7 KB, 2.9 KB | 4.3 KB, 4.2 KB |

- **The op table** (`tests/support/proc/generator_table.h`) has signatures from the design's node tables and no
  functions: 16 opaque types, 7 enums, and a path and terrain samples as snapshots. It doesn't include coredcc.
- **The graphs** (`tests/dcc/proc_generators.h`) are made node by node in a document. The texts are in
  `tests/data/proc/` (`g2.*`, `g3.*`).
- **They use** literals of type bool, int, string, enum and vector, optional inputs, chains of records, chained merges
  and nested groups. G2's ground height is `none` from the root down through a group.
- **Running one** fails with `NoFunction`, and the error names the op.
- **Terrain samples** are a block type of the test, a grid of heights. One changed sample changes one line of the values
  text and the snapshot's hash.
- **The signatures are guesses** where the design leaves them open. No op has run, so the graphs show what can be
  written down, not that the generators would work.

## Where a generator had to be bent

| What | How it is done now | Cost | Verdict |
|---|---|---|---|
| Lists of records: profile corners, occupancy rules, alignment segments and grades, lanes and their widths | One node for each record, linked in a chain. Lists inside a list are chains that feed a chain | 25 nodes of G2's 115, 25 of G3's 38 | **Awkward** |
| A vector with a computed part | `vec.make2`, `vec.make3` and `vec.split3`, since a literal is all or nothing | 12 nodes in G2 | **Awkward** |
| A merge of more than two | A merge has two sockets and is chained | 6 `body.merge` in G2, 1 `lanes.merge` in G3 | Usable |
| An enum from outside a node | An enum can't be an input of a group or a socket. The road's side is an int (−1 or 1), the caps are two bools, the status of `resolve` is an int, and the user of the wall can't choose its corner rule | No nodes, but the names of the choices are lost | **Awkward** |
| One op for numbers and columns | Sockets have one fixed type, so `column.scale` stands beside `math.mul`. `switch`, merge and feedback need an op for each type too | More ops, not more nodes | Usable |
| `switch`, which evaluates only what was chosen | An ordinary op, `switch.body`, which gets both values | Both branches would run | Awkward; needs the evaluator |
| `group.map` | Not in the IR. Neither graph needs it | – | Not tried |
| A frame (position and turn) | No such type with a literal: a `vec3` and a `vec4` | Two inputs for one | Usable |
| Terrain samples | A row for each sample, with an id made up for it. A snapshot has no header, so the numbers of rows and columns are read from the rows | About 67 bytes a sample. The limit of 8 MB is reached at about 124,000 samples | **Blocking** for larger tiles |
| Opaque types | Each needs a C++ type in coredcc | 17 small types | Usable |
| Names | coredcc refuses sockets called `length` and `active`; the op table takes them. The segment's `length` is now `extent` | – | Usable |

**Lists as parameters:**
- coredcc allows lists and structs as parameters. The IR, the text, the op table and the bridge don't.
- A list parameter could only replace records whose numbers are all literals: 15 of G2's 25 and 18 of G3's 25. The
  others take a number from a link, such as a lane width that is an input of the group.

**A gap in the design, not in the graph:** wires run from one pole to the next, and no node of G2's path says which
station is the next one. The graph assumes that `curve.stations` gives the columns `next` and `is_last`.
