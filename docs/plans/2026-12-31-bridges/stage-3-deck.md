# Bridges, stage 3: the deck, the piers and the railing

- **Status:** built on the branch `procedural/bridges-deck` on 2026-12-31. The permanent tests are compiled, but **not run yet**, as the owner asked. The numbers here come from throwaway programs that run graphs with the real ops.
- **Plan:** [2026-12-31-bridges.md](../2026-12-31-bridges.md), "Deck and piers". **Guide:** [procedural-bridges.md](../../design/procedural-bridges.md), with a complete example.

## What was built

- **`corridor.deck`** makes a slab with raised edges for each gap.
- **`corridor.supports`** gives a table with a row for each pier.
- **`corridor.edge`** gives a line along one side of a deck.
- **Piers and railings** are made from ops that existed, in groups that run once for each row.

| Files in `source/ubertopo/gen/road/bridge/` | What |
|---|---|
| `bridge_gaps.*` | Which gaps an op is for, where a deck is cut, and what folds in a bend |
| `deck_op.cc`, `supports_op.cc`, `edge_op.cc` | The ops |
| `bridge_ops.*` | Their inputs and outputs |

## What differs from the plan

| Plan | Built | Why |
|---|---|---|
| Cross sections every 1 m, and 0.5 m in bends below 40 m | Equal pieces of up to 20 m, made shorter until the lanes are within 5 mm of the road, but not below 0.25 m | A straight deck needs only a few faces, and a tight bend gets as many as it needs |
| The deck begins slightly below the road | Only the 5 cm inside each abutment are 2 cm lower. Between the abutments it is at the height of the road | Otherwise there would be a step at each end |
| Nothing said where the raised edges are | They stand outside of the lanes | The lanes keep their width |
| No input for one gap | `gap` in `corridor.deck` and `corridor.supports` | Two bridges of one road can have different decks |
| `inset` in `corridor.edge` | `beside`, which counts outwards from the lanes | The raised edges are outside, and the edge of the lanes doesn't depend on the deck's numbers |
| `height` 0 | `height` 0.3 | The line then lies on the raised edge |
| Only `most_span` and `thickness` in `corridor.supports` | `pier_length` and `below` too | The lowest ground under a pier depends on its size |
| A pier at each division | It is left out where the deck is almost on the ground, and narrower where the slab is steep across | Otherwise it would have no height, or its top would come out of the lanes |

## The prototype

A slab calculated from a corridor, before there were ops: 300 random roads, straight or with bends down to a radius of 10 m, with grades, crossfall of up to 12%, one to eight lanes that change their width, and gaps of 0.5 m to 110 m.

- **265 roads were made,** with 506 decks and 14.6 km. The full check accepted all of them.
- **At most 5.5 mm** from the road's surface, and a step of 0.35 mm at the abutments.
- **About 5 faces for each metre** on a straight road, and 16 in a tight bend.

## What was measured

**The whole chain,** with 13 kinds of random worlds: `water.crossings`, `curve.raise`, `ground.follow`, `corridor.fit`, `corridor.place` and the new ops. Every deck had the full check. In every fifth world the piers and two railings were made too. The second run had rivers three times as wide and unusual sizes: decks of 0.1 m to 3 m, edges of 5 cm to 2 m, piers of 5 cm to 3 m.

| | Usual sizes | Unusual sizes |
|---|---|---|
| Roads made, refused, without a crossing | 301, 8, 16 | 242, 13, 5 |
| Decks | 375, 7.7 km | 295, 9.2 km |
| Piers, and left out | 409, 2 | 606, 6 |
| **Wrong** | **0** | **0** |
| Deck from the road's surface | 5.1 mm at most | 5.1 mm at most |
| Step at an abutment | 0.08 mm at most | 0.09 mm at most |
| Free room above the water | At least what was asked for | The same |
| Foot above the depth that was asked for | 1 cm at most | 2 mm at most |
| Top of a pier | At least 10% of the thickness inside the slab, on both sides | The same |
| Narrowest pier | 65% of the lanes, on a wide road with crossfall | 29% |
| `corridor.edge` from the top of the raised edge | 0.3 mm at most | 0.9 mm at most |

- **The foot** is measured with other samples of the ground than those of the op, which are up to 25 cm apart. The run with usual sizes has the final code. The run with unusual sizes and the times are from before, when the samples were up to 50 cm apart.
- **The ground** was never above the lanes of a deck, and at least 30 cm below them. Near the abutments it was up to 1.08 m above the underside, so the slab is inside the bank there.
- **Refused by the ops of this stage:** one road of 564, which was too steep for the pier in a thin deck. The other 20 were refused by earlier ops: 8 by `water.crossings` at the edge of the tile, 5 by `ground.follow` on steep ground, 3 by `curve.alignment`, 3 by `water.river` and 1 by `corridor.fit`.

**Ids:** a gap was moved by 1 m at one end and 1.5 m at the other. Both piers and all 418 faces kept theirs. They also stayed with another gap in front, and with only this gap chosen.

**Times** for a gap of 100 m:

| Step | Time |
|---|---|
| `corridor.deck` | 0 to 7 ms |
| `corridor.deck` and `body.finish` with the full check | 6 ms straight, up to 50 ms with a radius of 40 m |
| `corridor.supports` and `corridor.edge` | 2 ms at most |
| The piers | 2 ms |
| One railing, joined | 100 to 150 ms |

## Fault in earlier code

- **`corridor.place` fails for some roads in very tight bends,** with `the faces don't enclose one space` or `DegenerateShell`. It happened with 4 of the 300 roads of the prototype. The same roads fail without gaps, so it isn't from stage 1. It isn't repaired.
- **No fault** was found in stages 1 and 2.

## Tests

- **`test_road_bridge`** is new, in the program `ut_tests_road`: a deck, piers and lines of a straight road that can be worked out by hand, a bend with a lane that gets wider, one gap of two, no gaps, ids, and the messages.
- **Its numbers** for the bend, with a hash of the points, come from a throwaway program that made the same graph.
- **The lines in `all_ops.txt`** were written by hand. A throwaway program compared them with the table of ops.

## What was not checked

- The permanent tests, with their new cases.
- Anything drawn by forgedcc. The pictures came from a simple program.
- The way with an ordinary group and shared posts, which the guide describes.
- Compilers other than clang-cl on Windows, and so whether the hash in the test is the same there.
- Tiles of 2 km, and bridges on them.

## Limits

- **Piers stand square to the road,** also in a slanted river.
- **Piers stand in the water** wherever the equal parts put them.
- **The piers' `thickness` has to be that of the deck,** and `room` of `water.crossings` has to be large enough for it. Nothing checks either.

## What stage 4 can use

- **`deck_cuts()`** gives the places for cross sections of a culvert's top, and `check_beside_lanes()` refuses what folds in a bend.
- **A culvert's gap** gets a deck and piers as well if `gap` is empty. So a road with a bridge and a culvert has to name the bridge.
