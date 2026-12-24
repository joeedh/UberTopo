# Evaluator core: tests

Part of [procedural plan 3](../2026-12-23-evaluator-core.md), draft 3. The number in brackets is the [stage](../2026-12-23-evaluator-core.md#5-stages) that adds
the test.

## Those that would show that the design is wrong

| # | Test | What a failure means |
|---|---|---|
| T1 (6) | Random graphs run with a cache limit of 0, a small one and none. Outputs and state are the same bytes | A key misses something, or throwing out isn't harmless |
| T2 (6) | In graphs without feedback, or with state that has settled: throw out one entry at a time and run again. Exactly one op or rename is done more. Graphs with a large grid keep their data source, here and in T1 | A lost entry costs more than its own op, and the simple rule may be too expensive |
| T3 (1) | The same records as a parameter, as a chain and mixed at each place. The consumer's output has the same hash | A list and a chain don't mean the same |
| T4 (1, 2) | Insert, move and remove entries with keys. The ids of other entries' elements stay | Keys don't do their work |
| T5 (7) | A collection leaves a group, is filtered and joined outside, and enters again. The result equals the same work done inside, with ids completed | Row order or mentions break the rule of levels |
| T6 (3) | A grid of 4,096 and one of 4,097 samples: write, read, run. The same samples from the text and from a file give the same hash and op key | The two forms aren't one value |
| T7 (all) | The `fence.*` files and hashes are unchanged | The change isn't an addition |
| T8 (7, 8) | The same group with the same seed at depths 1, 2 and 3 picks the same, and a finished graph wrapped in one more group keeps its picks | A draw key contains a depth, and PD-002 is broken |

## The failures that no test of draft 1 would have caught

| Failure | Now |
|---|---|
| One group at two depths picks differently | T8 |
| Many equal instances go over `max_bytes` | (6) 1,000 instances of a group that shares one body, with a limit above that body and the ids of all instances. The run succeeds. With a limit below the ids it fails. With different inputs it fails with `TooLarge` |
| A strict run after a fast one, same cache | (5) A fast run of a graph with a `FastOnly` op fills the cache. A strict run with that cache is refused, names the node and calls nothing |
| Keyed and keyless entries that collide | (1) Entries with key 1 and no key, in both orders, at places 0 and 1. All ids are different |
| `core.list.insert` on a stored list that doesn't fit | (2) A file whose struct lost a field: the bridge's error names node and parameter and says that an edit replaces the value. Then insert, then undo: the error comes back and so do the entries |
| A payload replaced at the same address with an equal stamp | (4) In the checked mode: a block's payload is replaced by one with other samples, also at the old address. The new samples are used |
| An edit while a run goes on | Left out: no running input is handed out of the bridge |
| Two threads read one body | Left out: runs share nothing |
| A cancelled op that gives half a result | Left out: there is no cancelling |

## The others

- **Lists (1):** wrong count, wrong field name, swapped fields, NaN, 65,537 entries. Equal keys within a parameter and across `before`; the error names both
  entries. A type with a field `length`, `active` or `before` is refused. `add_feedback` of a list or grid type is refused.
- **Lists in coredcc (2):** `core.list.insert`, `remove` and `move` and a path like `corners[2].at`, with undo and redo. Each translates as a value change with
  the same graph text. A group interface with a list socket. A missing payload type is named.
- **Grids (3):** a missing file, a short one, a long one, a changed byte, a size that would overflow, a NaN. A source that gives a grid with another hash. A text with the right hash and a wrong size, `1000 2000` for 1,000 × 1,000. 0 rows with 5 columns. Ten ops
  with one grid ask the source once. An unchanged run with an empty source succeeds from the cache. Two translations of an unchanged grid hash it once.
- **Grids in the bridge (4):** a stamp that doesn't move means no call of `content`. One that moves without a change gives the same text. The time of an unchanged
  translation with 1,000 × 1,000 samples is written down.
- **Switch (5):** the other side has an op that always fails, and one that counts. Neither is called. Change the choice and back: nothing runs
  again. A cycle through the side that isn't chosen is refused. Three choices as a chain. A switch of floats with a literal on the side that isn't chosen. A bad value that came through a switch names the op behind it.
- **Feedback behind a switch (5):** on for 5 runs, off for 5, on again. The state after each run is compared with the meaning that the owner chose.
- **The cache (6):** one body in 1,000 instances of a group. Its counted size is within 25% of litestl's count, and with 512 MB an unchanged run repeats nothing.
  The same comparison for 1,000 bodies of 8 vertices.
- **Hostile state (1, 3):** a state text that names a list type or a grid type is refused.
- **Threads (5):** four workers run at once, each with everything of its own, under the thread sanitizer in CI.
- **Columns (7):** each line of the table of types, results and errors: overflow, a divisor of 0, a result that isn't finite, a bool in arithmetic, a string with
  a number, an empty column, columns with other rows, a wall without bays, and `attr.get` with a name that doesn't exist.
- **Golden hashes (7):** of all ops in [collections.md](collections.md), the same on every compiler in CI.
- **Purity (7):** every op twice with an empty cache.
