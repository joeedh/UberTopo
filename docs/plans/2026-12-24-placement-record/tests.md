# Placement record: tests

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3. The number in brackets is the [stage](../2026-12-24-placement-record.md#5-stages) that adds the test.

## Those that would show that the design is wrong

| # | Test | What a failure means |
|---|---|---|
| P1 (3) | A prototype leaves two groups and enters another one. It is the same object all the way, no value is renamed, and its content reads the same | Sealing needs a change of the rule of levels |
| P2 (1) | All 24 quarter turns: matrices of 0, 1 and −1, products and mirror images among the 24, the same bits from clang-cl, cl, clang and gcc (the last ones in CI) | The frames aren't exact, or differ between compilers |
| P3 (4) | An assembly of three levels is mirrored by `place.move`. Each point of each instance is the mirror image of the point before, compared through the matrices | The rule for mirroring is wrong somewhere |
| P4 (4) | `next` through `place.at`, `place.connectors`, a filter and a group's border, then `attr.join`. Every wire joins neighbours. Written with the test ops that exist (`x.next`), since `test.stations` comes in stage 5 | Refs don't follow, and G2 can't make its wires |
| P5 (6) | The proof graph with and without coredcc: equal hashes, and the numbers of [proof.md](proof.md#what-it-has-to-give) | The parts don't fit together. The [faults it would notice](proof.md#what-the-graph-would-notice) were tried |
| P6 (all) | `fence.*` and `facade.*` are unchanged | The change isn't an addition |

## Frames (1)

| Test | The failure it catches |
|---|---|
| `frame.make` with directions of any length along the axes, from 5·10⁻³²⁴ to 1.7·10³⁰⁸, compared with a table written by hand | A sign in one of the four formulas for the quaternion; squares that overflow or become 0 |
| (3, 4, 0) times 3·10⁻¹⁶² gives (0.6, 0.8, 0) within 10⁻¹⁵ | A direction that comes out wrong without an error, because its squares lost their digits |
| Random directions: the matrix has x and z where they were asked for. Cases that need each of the four formulas | A formula that no quarter turn uses |
| x and z parallel, nearly parallel, 0, NaN and infinity: errors | A frame of NaN, or one that depends on rounding |
| The same turn reached in two ways through quarter turns has one hash. −0 in a position | A result that isn't found in the cache, or two files that differ |
| 100,000 products: the matrix keeps its right angles | A scaling that lets the length run away |
| A product whose position overflows: an error with the row | An infinite number in a result |
| Columns of frames through `filter`, `attr.join`, groups and a saved state | A cell type that was forgotten in a `switch` |
| `column.frame` with a column for x, for z, for both and for none, with rows in another order | Rows matched by place and not by id |

## `attr.remove` and `column.has_ref` (1)

| Test | The failure it catches |
|---|---|
| `attr.remove` of one, of several and of all columns: ids, draw keys, their order and the other columns stay. The input still has them | Rows that are made again; a shared table that is changed |
| A name that isn't there; a name twice, once as an entry and once through `before`; an empty name | A misspelt name that does nothing |
| Set a column and remove it: the hash is that of the table before | A result that isn't found in the cache |
| `series.each`, then `attr.join` with an empty prefix, with and without `attr.remove` of the names that both have | The way that [ops.md](ops.md#several-parts-on-each-connector) describes is closed |
| `column.has_ref` with null, with a ref to a row and with one to a row that was filtered out: false, true, true. Another cell type: an error | A null that counts as a ref; an op that looks for the row |
| Both behind a group's border and in a graph from a coredcc document. `column_name` missing in the host's list: the error names it | A list type that only works without coredcc |

## Parts and `read` (2)

| Test | The failure it catches |
|---|---|
| Ten collections that share columns: the cache's bytes are those of the shared parts once and of the rest | The 29% of plan 3 |
| Entries are thrown out one by one, in several orders. After the last one the count is 0 | A part that is added once and taken away twice |
| `max_bytes` with ten collections that share one large column: it passes with a limit a little above the shared size, and fails a little below | `Runner::count` counts parts once for each value |
| The estimate against litestl's own count, for the facade: within 25% | A part that nobody lists |
| Collections with 10,000 parts, made of columns: the time of one insert | A cost that nobody expected |
| `remove`, `trim` and `clear` after values with shared parts: the bytes are those of what is left | A part that one of the ways out of the cache forgets |

## Prototypes (3)

| Test | The failure it catches |
|---|---|
| A content that is a value of its own and also a part of a prototype; the one goes from the cache, then the other | A part that is taken away while it is still held |
| `max_bytes` with one large content in many collections: it passes with a limit a little above the content and the rows, and fails a little below | Contents counted once per collection |
| `add_prototypes` for `coll`, `column`, `proto`, a list, a `Ref` and a type without functions: each refused | Prototypes inside prototypes, and reading without end |
| A group used twice at one depth, and at depths 1 and 2: one object, then two | Sharing that is lost, or claimed where it isn't there |
| Two connectors with one name, an empty name, one as an entry and one through `before` | A connector that hides another |
| A collection with prototypes: `filter` to none, to one, to all. Its hash doesn't depend on the order in which prototypes were met | A list of prototypes that keeps what no row uses |
| State written and read: equal bytes, levels and pairs of the content | An element that an override can't find after loading |
| Hostile bytes: a type that isn't there, one without `proto.make`, `coll` as content, a depth of −1 and one above `max_depth`, numbers beyond the list, an unused prototype, two equal ones, a wrong order, a cut at every place | A crash or endless reading from a file; two texts with one hash |
| A column of frames in the same bytes tests | A buffer in `read_cells` that is too small for 7 numbers |
| `column.lookup` with a missing key and with two equal ones | A choice by accident |

## Placements (4)

| Test | The failure it catches |
|---|---|
| Each agreed column missing, and with each wrong cell type; each reserved name | A crash, or an error that doesn't say what to do |
| `place.at`: prototype from the input, from the column, from both, from neither | A silent choice between two |
| `place.at` then `place.connectors`, twice in a row (three levels) | `connector_of` that still names the grandparent, or an `attached_to` that is left over |
| `place.at` alone: `connector_of` and `connector` are there, `attached_to` isn't. After `place.mate` it is the other way round, with `mate_connector` and `mate_offset` | A part that counts as attached without a mate |
| Incomplete groups of columns: `connector_of` without `connector`, one to three of the four columns of an attachment, both groups | A parent that is read from the wrong column |
| `series.each` followed by `place.at` and `place.mate`: its column `parent` stays | Two meanings in one column |
| `place.at` with `mirror` = false on a mirrored row, then `place.mate`: not mirrored, and the connectors meet | A sign with mirror writing, or one that hangs beside its pole |
| A ref to a row that was filtered out before; a null ref; a ref to a row of another collection | A ref that is changed or lost though it shouldn't be |
| All connectors of mixed prototypes, where the linked instance lacks one: null | A ref to a row that doesn't exist |
| `place.mate` in all four combinations of mirrored part and parent, with an offset and with connectors in directions along no axis, beside the plane of symmetry | The flag applied twice or not at all; a mirror of positions without turns |
| `place.mate` again with moved parents | A parent that is lost after the first mate |
| `place.mate` with a parent among the items, with `connector_of` set to a row of its own table by `attr.set` | Results that depend on the order of rows |
| A filtered-out parent: `place.mate` and `attr.join` stop and name the row | A silent null |
| `place.move`, `place.offset`, `place.turn` and `place.mate` with a second column of frames: each refuses and names it. After `attr.remove` it runs | Wires that stay behind at one end |
| The reader for hosts on each case of [record.md](record.md#moving): moved poles, two of three tables moved, arms mated again without their insulators: it reports the rows. All three moved: it reports nothing | Parts that hang in the air without a message |
| The reader with one id in two tables: an error. Without the parents' table: the parts are listed and reported | An id that means two things; a filter that stops a host |
| The reader after 1,000 moves of all tables by up to 10 km, for attached and for placed parts: nothing reported | A tolerance that is too small |
| The reader with parts that are shifted by 2⁻¹³ m, and with parts that are turned by 2⁻¹⁹ about y, both attached and placed: reported. With 2⁻¹⁵ m and 2⁻²¹: not reported [run for these four] | A tolerance that is too large, or one that isn't used |
| Signs that were only placed, then the poles are raised: reported. Each row of the [table with the lamps](record.md#parts-that-were-moved-on-purpose) | Placed parts that hang in the air without a message; reports about parts that stand right |
| 1,000 parts with one fault: one report with 1,000 rows. Two reasons in one table: two reports | A host that is flooded |
| Placed parts with `mirror` = false on mirrored poles, and placed parts whose poles aren't shown: nothing reported. A pole whose prototype lost the connector: reported | False alarms; a crash on a missing connector |
| `place.turn` with quarter turns, mirrored and not: each corner is where the matrices put the part that was turned first, bit for bit. The origin stays | The turn on the wrong side of the frame, or not mirrored |
| `place.turn` before and after `place.move` with `mirrored`: the same | A mirrored assembly that isn't the mirror image |
| `place.turn` about a point of the part, by two nodes: the point stays, mirrored and not | A gate that turns beside its hinge |
| `each` in another order than the rows; `by` and `each` together; neither; a row without a value; another cell type | Rows matched by place; a silent choice between two |
| `place.turn` on an attached row: an error with its connector. After `attr.remove` of the four columns it runs, and the reader says nothing. A row whose `attached_to` is null: it runs | An attachment that no longer says where the part stands |
| The turn of poles before their arms are attached: the arms follow | Connectors calculated from the old frame |
| `place.mate` with `offsets`: a gap for each row, also in `mate_offset`. Several discs on each connector, as in [ops.md](ops.md#several-parts-on-each-connector) | Parts that all stand in one place |
| Wires between arms with different connectors, as in [ops.md](ops.md#wires-between-poles-with-different-connectors) | A connector without a partner that stops the run |
| `place.offset` with `by`, with `heights`, with both and with neither | An optional ground that a group can't pass on |
| A random turn from a table of headings, as in [ops.md](ops.md#a-random-turn-for-each-tree); a tree is added: the others keep theirs | A turn that depends on a place |
| A row is added in front: ids, draw keys and frames of the others stay | Ids made from places |
| The same assembly at depths 1, 2 and 3 with one seed: equal picks and frames | A draw key with a depth in it |
| More connectors than `max_ids` allows | Memory taken before the check |

## Test bodies and the bridge (5)

| Test | The failure it catches |
|---|---|
| Two prototypes with equal inner ids and different content in one collection, through `body.realize`: every face is there, with its own id | An op that finds an element by the inner id alone |
| `body.realize` of one body in 8 turns, mirrored and not: volume positive, each corner where the matrix puts it | Triangles inside out |
| `body.realize` of a prototype that holds something else | A cast to the wrong type |
| A document with links of `frame`, `proto` and `connector`, and one with a type that the host didn't register | A socket type that is missing without an error |
| G2's text is made from its document and read back, with and without a ground | Signatures that don't fit a real generator |

## The proof (6)

P5, and:

| Test | The failure it catches |
|---|---|
| The edits of [proof.md](proof.md#what-the-stage-checks) | Changes that go too far or not far enough |

## Measurements

By hand and not in CI, on the machine that plan 3 used. They go into the outcome.

| What | Expected | Why it is measured |
|---|---|---|
| The proof graph with 4 and with 1,000 poles: first run | Some hundred ms with 1,000. Plan 3's facade with 1,000 walls took 172 ms, and here are about as many rows. A guess, not measured | Most of it should be the sorting of ids, for which plan 3 has remedies |
| The same, nothing changed | Under 1 ms ([stop rule](../2026-12-24-placement-record.md#7-stop-rule)) | The editor runs it after each edit |
| One pole type gets taller, with 1,000 poles | Only the ops from the prototype on | Is work repeated that needn't be? |
| `max_bytes`, the cache's estimate, and litestl's count | Within 25% | Stop rule |
| Bytes for each instance, from 1,000 to 100,000 | About 180 inside its group, and about 60 more for each group it left | Claim 20 |
| An unchanged run with a table of 10,000 different prototypes from `test.prototypes`, and with ten tables that share its column (stage 3) | Not known; about 20,000 lookups for each table. Measured: 2 ms, and 8 to 16 ms | `max_bytes` looks up all parts in every run. The [way out](prototypes.md#the-cache-counts-parts) is written down |
| The reader for hosts with 100,000 rows (stage 4) | Not known. One table of all ids | A host calls it after each run |
| `place.at`, `place.connectors`, `place.mate` and `place.turn` with 100,000 rows: the op alone and the whole run | The whole run like `attr.join` in plan 3: up to 250 ms | Plan 8 needs it |
| The line at one depth and at three, with prototypes inside and passed in | Three times the bodies against once | Position 3 |
