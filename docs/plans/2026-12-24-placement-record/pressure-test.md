# Placement record: the pressure test

Part of [procedural plan 4](../2026-12-24-placement-record.md), draft 2.

- **What was tested:** draft 1 (2026-12-24), by a fresh agent that had the plan and the code, but not the reasons behind the plan.
- **How:** it read the code that the plan cites, and ran the arithmetic of [frames.md](frames.md) and the positions of draft 1's proof graph in C++, with clang-cl and cl. It built and ran no code of UberTopo.
- **Result:** 14 findings. Of the 20 claims, 16 survived, 1 broke and 3 can't be decided yet ([section 9](../2026-12-24-placement-record.md#9-claims-this-plan-depends-on)). None of the owner's decisions is violated. PD-009 was in tension with
  `place.at`, and draft 2 settles that.
- **Draft 2's own changes haven't been tested by a fresh agent.** The author's scripts cover the new proof graph, the reader for hosts, long and short directions, and rounded shifts.

## The findings and what changed

| # | Finding on draft 1 | Change in draft 2 |
|---|---|---|
| 1 | `place.mate` changed no frame of the proof graph. An op that does nothing would have passed | The arm is attached by its end face to a seat on the side of the pole, and both mates have an offset. Eight faulty versions of `place.mate` were tried, and each gives wrong numbers ([proof.md](proof.md#what-the-graph-would-notice)) |
| 2 | Ops that move instances keep their ids. Parts that stay behind, and two versions of one table, weren't noticed | The false sentences are gone. New: the rule "move first, then attach, or move all tables alike", how to copy an assembly, and a reader for hosts that checks all tables together ([record.md](record.md#moving)) |
| 3 | `parent` had two meanings: `series.each` writes a column of that name, and `place.at` set it without a mate | Two pairs of columns: `connector_of` and `connector` say where a row came from, `attached_to` and `attached_connector` that it is attached. Only `place.mate` attaches. It also writes `mate_connector` and `mate_offset` |
| 4 | The list of code to change was incomplete: the cache's `remove` and `trim`, the buffer in `read_cells`, the greatest depth for `read` | [Section 4](../2026-12-24-placement-record.md#4-what-exists-and-what-changes) is complete, checked against the code. `read` gets a `ReadContext` with the table and the greatest depth |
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

## The tests of finding 7

| Test of draft 1 | Now |
|---|---|
| `max_bytes` with a body in many collections (stage 2) | Stage 3, where a collection can hold a content for the first time. Stage 2 keeps one with a shared column |
| An object that is a value and a part of another (stage 2) | Stage 3 |
| Two prototypes with equal inner ids (stage 3) | Stage 5, through `body.realize`, the first op that looks inside a prototype |
| A `Ref` to a face after it left the group (stage 3) | Gone. No op of this plan takes a `Ref` and a prototype. The first plan that has one tests the rule of finding 8 |
| P5 for `place.mate` (stage 6) | It can fail now, by finding 1 |
| "The child's frame has the same bits" after its parent was filtered out (stage 4) | Gone. Filtering the parents doesn't touch the children's table, so it couldn't fail |

## Not checked by either

- Whether the interfaces compile, and every time and size in the plan.
- Whether gcc and clang on Linux give the same bits. Stage 1 checks it in CI.
- What `random.pick` chooses for the proof graph.
