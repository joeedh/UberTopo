# Plan 5: the pressure test of draft 1

Part of [the plan](../2026-12-24-simple-building.md). 2026-12-24, by an agent that hadn't seen the discussion. It had the plan and the code, and wrote three programs against the libraries as they are. The author ran the programs again and got the same results.

**What held:** building shapes first and one complex at the end, the ids of storeys, openings without panes, Booleans with the finished buildings, and tables inside a value. The results for each claim are in
[the plan](../2026-12-24-simple-building.md#8-claims-this-plan-depends-on).

## Findings

| # | Finding | Shown by | What changed in draft 2 |
|---|---|---|---|
| 1 | Two parts that touch can't be put into one body. Boxes that share a whole face, a small box on a larger one, and boxes that overlap by a step are all invalid, and the quick check accepts most of them | [run] | `body.realize` moves to plan 6, which has parts that touch (question 3 for the owner). The sentence that the builder "only warns" is corrected |
| 2 | `body.realize` lost the occupancy: a solid pole and an empty building couldn't be finished together | [read] | Goes to plan 6 with the op: a column `occupancy` in `spaces` |
| 3 | The proof graph couldn't choose the door's wall: `side` was a ref, and no op compares refs | [read] | The columns `corner` (text) and `number` replace `side` |
| 4 | A missing thickness can't exist, since columns have no gaps. `shape.set_faces` would also have written back measures that the next op makes wrong | [read] | 0 and the empty text mean "not stated". The op ignores the measures |
| 5 | Listing and renaming ids costs half as much as building the complex, or more. Plan 3 recommends its second remedy before this plan, and draft 1 didn't mention that | [run] | [The cost of ids](../2026-12-24-simple-building.md#the-cost-of-ids): measured after stage 3, with a limit that decides |
| 6 | After rounding, a corner can lie on another wall. Only the full check noticed | [run] | `profile.make` keeps corners 1 cm away from other sides |
| 7 | A hip roof on a square has a ridge of length 0, which the builder refuses | [run] | It becomes a pyramid |
| 8 | `frame.fit` turned a rectangle by half a turn in 22 of 10,000 cases, because noise decided which of two equal sides is longer | [run] | Nearly equal lengths count as equal |
| 9 | No op made the empty shape; the plain block had no materials | [read] | `shape.empty`; materials are set after the switch |
| 10 | Left out without saying so: a split for columns of vectors, volume, normals and bounds, edges and regions as rows | [read] | Listed under "Not built here" |
| 11 | Stage 3 was the largest | Judgement | `layout.grid` moved to stage 1 |

## Not checked

- The ops themselves, and so the cache's sizes and the limits of 50 ms and 1 ms.
- The bridge, and other compilers than clang-cl.
- Overlapping windows, crossing reveals, and doors at the 2 cm limit. The tests of stage 3 cover them.
- **The changes of draft 2.** Only the author checked them, by reading.
