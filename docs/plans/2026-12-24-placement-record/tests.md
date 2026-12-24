# Placement record: tests

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 1. The number in brackets is the [stage](../2026-12-24-placement-record.md#5-stages) that adds the test.

## Those that would show that the design is wrong

| # | Test | What a failure means |
|---|---|---|
| P1 (3) | A prototype leaves two groups and enters another one. It is the same object all the way, no value is renamed, and its content reads the same | Sealing needs a change of the rule of levels |
| P2 (1) | All 24 quarter turns: matrices of 0, 1 and −1, products and mirror images among the 24, the same bits from clang-cl, cl, clang and gcc (the last ones in CI) | The frames aren't exact, or differ between compilers |
| P3 (4) | An assembly of three levels is mirrored by `place.move`. Each point of each instance is the mirror image of the point before, compared through the matrices | The rule for mirroring is wrong somewhere |
| P4 (4) | `next` through `place.at`, `place.connectors`, a filter and a group's border, then `attr.join`. Every wire joins neighbours | Refs don't follow, and G2 can't make its wires |
| P5 (6) | The proof graph with and without coredcc: equal hashes, and the numbers of [proof.md](proof.md#what-it-has-to-give) | The parts don't fit together |
| P6 (all) | `fence.*` and `facade.*` are unchanged | The change isn't an addition |

## Frames (1)

| Test | The failure it catches |
|---|---|
| `frame.make` with directions of any length along the axes, compared with a table written by hand | A sign in one of the four formulas for the quaternion |
| Random directions: the matrix has x and z where they were asked for. Cases that need each of the four formulas | A formula that no quarter turn uses |
| x and z parallel, length 0, 10²⁰⁰ and 10⁻²⁰⁰, nearly parallel | A frame of NaN, or one that depends on rounding |
| The same turn reached in two ways through quarter turns has one hash. −0 in a position | A result that isn't found in the cache, or two files that differ |
| 100,000 products: the matrix keeps its right angles | A scaling that lets the length run away |
| Columns of frames through `filter`, `attr.join`, groups and a saved state | A cell type that was forgotten in a `switch` |
| `column.frame` with a column for x, for z, for both and for none, with rows in another order | Rows matched by place and not by id |

## Parts and `read` (2)

| Test | The failure it catches |
|---|---|
| Ten collections that share columns: the cache's bytes are those of the shared parts once and of the rest | The 29% of plan 3 |
| Entries are thrown out one by one, in several orders. After the last one the count is 0 | A part that is added once and taken away twice |
| An object that is a value of its own and a part of another; the one goes, then the other | A part that is taken away while it is still held |
| `max_bytes` with a body in many collections: it passes with a limit a little above the body and the rows, and fails a little below | Bodies counted once per collection |
| The estimate against litestl's own count, for the facade: within 25% | A part that nobody lists |
| Values with 10,000 parts: the time of one insert | A cost that nobody expected |

## Prototypes (3)

| Test | The failure it catches |
|---|---|
| Two prototypes with equal inner ids and different content in one collection | An op that finds an element by the inner id alone |
| A group used twice at one depth, and at depths 1 and 2: one object, then two | Sharing that is lost, or claimed where it isn't there |
| A `Ref` to a face after it left the group: not found | A wrong face that is found by accident |
| Two connectors with one name, an empty name, one as an entry and one through `before` | A connector that hides another |
| A collection with prototypes: `filter` to none, to one, to all. Its hash doesn't depend on the order in which prototypes were met | A list of prototypes that keeps what no row uses |
| State written and read: equal bytes, levels and pairs of the content | An element that an override can't find after loading |
| Hostile bytes: a type that isn't there, one without `proto.make`, `coll` as content, numbers beyond the list, an unused prototype, a cut at every place | A crash or endless reading from a file |
| `column.lookup` with a missing key and with two equal ones | A choice by accident |

## Placements (4)

| Test | The failure it catches |
|---|---|
| Each agreed column missing, and with each wrong cell type; each reserved name | A crash, or an error that doesn't say what to do |
| `place.at`: prototype from the input, from the column, from both, from neither | A silent choice between two |
| `place.at` then `place.connectors`, twice in a row (three levels) | `parent` that still names the grandparent |
| A ref to a row that was filtered out before; a null ref; a ref to a row of another collection | A ref that is changed or lost though it shouldn't be |
| All connectors of mixed prototypes, where the linked instance lacks one: null | A ref to a row that doesn't exist |
| `place.mate` in all four combinations of mirrored part and parent, with an offset | The flag applied twice or not at all |
| `place.mate` with a parent among the items, with `parent` set to a loop by `attr.set` | Results that depend on the order of rows |
| A filtered-out parent: the child's frame has the same bits; `place.mate` and `attr.join` name the row | A child that jumps, or a silent null |
| `place.move` with a second column of frames | Wires that stay behind |
| A row is added in front: ids, draw keys and frames of the others stay | Ids made from places |
| The same assembly at depths 1, 2 and 3 with one seed: equal picks and frames | A draw key with a depth in it |
| More connectors than `max_ids` allows | Memory taken before the check |

## Test bodies, the bridge, the proof (5, 6)

| Test | The failure it catches |
|---|---|
| `body.realize` of one body in 8 turns, mirrored and not: volume positive, each corner where the matrix puts it | Triangles inside out |
| `body.realize` of a prototype that holds something else | A cast to the wrong type |
| A document with links of `frame`, `proto` and `connector`, and one with a type that the host didn't register | A socket type that is missing without an error |
| G2's text is made from its document and read back | Signatures that don't fit a real generator |
| The edits of [proof.md](proof.md#what-the-stage-checks) | Changes that go too far or not far enough |

## Measurements

By hand and not in CI, on the machine that plan 3 used. They go into the outcome.

| What | Expected | Why it is measured |
|---|---|---|
| The proof graph with 4 and with 1,000 poles: first run | Some hundred ms with 1,000. Plan 3's facade with 1,000 walls took 172 ms, and here are about as many rows. A guess, not measured | Most of it should be the sorting of ids, for which plan 3 has remedies |
| The same, nothing changed | Under 1 ms ([stop rule](../2026-12-24-placement-record.md#7-stop-rule)) | The editor runs it after each edit |
| One pole type gets taller, with 1,000 poles | Only the ops from the prototype on | Is work repeated that needn't be? |
| `max_bytes`, the cache's estimate, and litestl's count | Within 25% | Stop rule |
| Bytes for each instance, from 1,000 to 100,000 | About 150 | Claim 20 |
| `place.at`, `place.connectors` and `place.mate` with 100,000 rows: the op alone and the whole run | The whole run like `attr.join` in plan 3: up to 250 ms | Plan 8 needs it |
| The line at one depth and at three, with prototypes inside and passed in | Three times the bodies against once | Position 3 |
