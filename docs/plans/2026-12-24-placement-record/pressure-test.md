# Placement record: the pressure tests

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 3.

| | First check | Second check |
|---|---|---|
| **What was tested** | Draft 1 (2026-12-24) | Draft 2 (2026-12-24) |
| **By whom** | A fresh agent that had the plan and the code, but not the reasons behind the plan | Another one, in the same way |
| **How** | It read the code that the plan cites, and ran the arithmetic of [frames.md](frames.md) and the positions of draft 1's proof graph in C++, with clang-cl and cl | It read the plan and the code, and calculated the proof graph, its faults, the directions and the rounding again in Python |
| **Result** | 14 findings. Of the 20 claims, 16 survived, 1 broke and 3 can't be decided yet ([section 9](../2026-12-24-placement-record.md#9-claims-this-plan-depends-on)) | 8 findings. All numbers of [proof.md](proof.md) were right |

- Neither built or ran code of UberTopo.
- **The changes of draft 3 had no further check.** The author's scripts cover the new graphs of [ops.md](ops.md#what-a-graph-looks-like), the reader for hosts, `place.turn` and the rounding.

## The first check: findings on draft 1

| # | Finding on draft 1 | Change in draft 2 |
|---|---|---|
| 1 | `place.mate` changed no frame of the proof graph. An op that does nothing would have passed | The arm is attached by its end face to a seat on the side of the pole, and both mates have an offset. Eight faulty versions of `place.mate` were tried, and each gives wrong numbers ([proof.md](proof.md#what-the-graph-would-notice)) |
| 2 | Ops that move instances keep their ids. Parts that stay behind, and two versions of one table, weren't noticed | The false sentences are gone. New: the rule "move first, then attach, or move all tables alike", how to copy an assembly, and a reader for hosts that checks all tables together ([record.md](record.md#moving)) |
| 3 | `parent` had two meanings: `series.each` writes a column of that name, and `place.at` set it without a mate | Two pairs of columns: `connector_of` and `connector` say where a row came from, `attached_to` and `attached_connector` that it is attached. Only `place.mate` attaches. It also writes `mate_connector` and `mate_offset` |
| 4 | The list of code to change was incomplete: the cache's `remove` and `trim`, the buffer in `read_cells`, the greatest depth for `read` | [Section 4](../2026-12-24-placement-record.md#4-what-exists-and-what-changes) was extended (the second check found more). `read` gets a `ReadContext` with the table and the greatest depth |
| 5 | With a shift that isn't a whole number of steps, the points of an instance don't all move alike | The shift is rounded first, then added ([frames.md](frames.md#frames-and-a-bodys-grid)) |
| 6 | Very short directions gave a wrong frame without an error, and very long ones overflowed | Directions are scaled by a power of two first. Only 0, NaN and infinity are errors |
| 7 | Two tests couldn't be written in their stage, and three couldn't fail there | The tests moved, or went away: see below |
| 8 | A bare `Ref` can find a wrong face in a sealed prototype | A rule: only the pair (instance id, inner id) addresses the inside of a prototype ([prototypes.md](prototypes.md#ids-inside-a-prototype)) |
| 9 | `place.offset` and `place.mate` left a second column of frames behind | The same error in all three ops |
| 10 | "About 150 bytes" for an instance left out the pairs of ids, and text | About 180 inside its group, and about 60 more for each group it left |
| 11 | Parts are looked up in every run, also in unchanged ones | Stage 3 measures an unchanged run with 10,000 prototypes. The old way out, a palette as one part, would count bodies twice and is replaced |
| 12 | A `column` or a `proto` as content would allow prototypes inside prototypes | Refused, as are `coll`, lists, Refs and types without functions |
| 13 | Equal shapes made at two depths have two keys, which host.md didn't say | [host.md](host.md#equal-shapes-with-different-keys) says it, and that a hash over the shape would have to be built |
| 14 | Small points: two saved forms of one column; 38 ids; positions that overflow; `frame.split`; rows that name a filtered row; `place.set` | `read` checks the order and that no two prototypes are equal. 44 ids. An error for a position that isn't finite. The rest is said in [frames.md](frames.md#what-was-tried), [record.md](record.md#refs-follow) and [ops.md](ops.md#placements) |

### The tests of finding 7

| Test of draft 1 | Now |
|---|---|
| `max_bytes` with a body in many collections (stage 2) | Stage 3, where a collection can hold a content for the first time. Stage 2 keeps one with a shared column |
| An object that is a value and a part of another (stage 2) | Stage 3 |
| Two prototypes with equal inner ids (stage 3) | Stage 5, through `body.realize`, the first op that looks inside a prototype |
| A `Ref` to a face after it left the group (stage 3) | Gone. No op of this plan takes a `Ref` and a prototype. The first plan that has one tests the rule of finding 8 |
| P5 for `place.mate` (stage 6) | It can fail now, by finding 1 |
| "The child's frame has the same bits" after its parent was filtered out (stage 4) | Gone. Filtering the parents doesn't touch the children's table, so it couldn't fail |

## The second check: findings on draft 2

| # | Finding on draft 2 | Change in draft 3 |
|---|---|---|
| 1 | A table that was joined with another one has a second column of frames. No op could remove it, so `place.mate` and `place.move` refused ordinary graphs, such as several insulators on each connector | `attr.remove`. The errors name the column and this op. [ops.md](ops.md#several-parts-on-each-connector) has the graph from start to end. Writing it showed a further gap: `place.mate` had one `offset` for all rows, so all parts on one connector stood in one place. New: the input `offsets` |
| 2 | The reader for hosts said nothing about a part that was only placed and was left behind when its pole moved | It compares the origin and the z direction with the connector. A part that was moved on purpose is reported until the graph removes `connector_of` and `connector`. One report for each table and reason ([record.md](record.md#parts-that-were-moved-on-purpose)) |
| 3 | With halves rounded away from zero, parts that touch came apart or overlapped by a step | Halves always up: floor(s + ½) ([frames.md](frames.md#frames-and-a-bodys-grid)). It holds for shifts that differ by exactly a whole number of steps, which is said there |
| 4 | Wires between poles with different connectors couldn't be built, since nothing turns a null ref into a bool | `column.has_ref`, with [the graph](ops.md#wires-between-poles-with-different-connectors) |
| 5 | Assemblies as parts: one false sentence, and three points missing | The sentence is corrected. Several tables against one content, connectors on moving parts, and connectors from rows are in [the list for plan 9](prototypes.md#assemblies-as-parts-plan-9) |
| 6 | Section 4 lacked the recipe of G2, the optional ground, the two `CMakeLists.txt` and a ninth `read` function | All are in [section 4](../2026-12-24-placement-record.md#4-what-exists-and-what-changes), with the names of the new test programs. `place.offset` has optional inputs, `heights` among them, so the group keeps its interface. Also found: three test hosts have to name the new list type |
| 7 | No op makes 10,000 prototypes; the reader's tolerance had a test from one side only; no test for finding 2 | The test op `test.prototypes`. Shifts of 2⁻¹³ and 2⁻¹⁵ m and turns of 2⁻¹⁹ and 2⁻²¹, which lie on both sides of the limits. Tests for placed parts ([tests.md](tests.md#placements-4)) |
| 8 | Small points: parents mirrored afterwards; a host that shows a subset; `connector_kind` after a mate; denormal numbers; `ldexp`; a test without a tolerance; the status lines | Each is said where it belongs: [record.md](record.md#the-reader-for-hosts), [frames.md](frames.md#what-a-frame-is), [tests.md](tests.md#frames-1). `attr.remove` of the four columns detaches a part and keeps its id, which silences the report about a subset |

**Not from a finding:** the owner's answers PD-018 to PD-021, and `place.turn` with its rule for mirrored instances ([record.md](record.md#turning)).

## Not checked by anyone

- Whether the interfaces compile, and every time and size in the plan.
- Whether gcc and clang on Linux give the same bits. Stage 1 checks it in CI.
- What `random.pick` chooses for the proof graph.
- coredcc's side, except for what [host.md](host.md) cites.
- The changes of draft 3, by anyone but their author.
