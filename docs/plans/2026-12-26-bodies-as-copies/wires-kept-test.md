# Pressure test: keeping wires between runs

Tests section 7 and stage 2 of [the plan](../2026-12-26-bodies-as-copies.md): keep each wire by what it is made of, and use it again in the next run.

- Done on 2026-12-26 by reading the code. Nothing was built or run.
- [read]: seen in the code or in a document. [inferred]: concluded from that, not tried.
- "The prototype" is the patch behind the plan's 161 ms. It has a static map in `wire_span` that never forgets.

## Verdict

- Reusing wires is right, and the prototype's key is complete.
- The plan's place for them and its rule for forgetting them are both wrong.
- **Build instead:** the wires as ordinary entries of `proc::Cache`, which an op reaches through two functions on `OpCall`. The cache's own limit and its "longest unused goes first" decide what is forgotten.

## What broke

| # | Severity | Finding | Change |
|---|---|---|---|
| 1 | High | **"Forgets what the last run didn't use" loses the gain in common cases** (list below) [inferred] | Forget by bytes, longest unused first. Never by run or by call |
| 2 | High | **An op can't reach a store beside `proc::Cache` in `Generators`.** It sees only its table, inputs and parameters [read]. `Generators` is also in `dcc/`, so simulations and games would gain nothing (DEC-027) | Put the wires in `proc::Cache` ("What to build") |
| 3 | High | **The 161 ms doesn't measure what would ship.** The static map has no limit and no byte counts, is shared by all tables, and isn't safe with two threads, because reference counts are plain integers [read] | Measure again with the real store before stating a gain |
| 4 | Medium | **A second store needs a second limit.** Its bodies are also held by the results in the cache, so they are counted twice, or stay after the cache let them go [inferred] | One store. The cache already counts a shared object once [read] |
| 5 | Medium | **The plan's key has one part too many and leaves some out.** A wire depends on its distance in plan, not on its direction, which is in the row's frame. With it in the key, 1,000 equal spans in 1,000 directions would be 1,000 bodies; today they are one [read]. The ids of the wire and its ends are missing | Use the key below |
| 6 | Medium | **The planned test can pass with a store that is wrong or useless** ("Tests") | Add the tests below |
| 7 | Low | **Byte counts can depend on what ran before.** `max_bytes` counts objects by address. If a wire was forgotten while an old result still holds it, an equal new one counts again [inferred]. A run close to the limit could then pass or fail depending on history. Results don't change | Accept it, and document it |
| 8 | Low | **`test_proc_cache` expects one entry for each op or rename,** and one miss for each entry removed [read]. This won't hold for graphs with `wire.span` | Count kept values apart from op results in `RunStats` |

### When forgetting by run loses the gain (finding 1)

- **The whole result of `wire.span` is in the cache:** after undo, after dragging a pole back (also in the middle of a drag), or after an edit that doesn't touch the wires. The op isn't called, so no wire counts as used and all are forgotten. The next moved pole costs 330 ms again.
- **Two graphs share one `Generators`:** they run one after the other, and each forgets the wires of the other. If both change in each update, nothing is ever reused.
- **A run fails before it reaches `wire.span`:** everything is forgotten.

## What to build

- **Two functions on `OpCall`,** for example `find_kept(key)` and `keep(key, value)`. The runner connects them to its `Cache`.
- **The kept value** is the finished prototype, as a `Datum` in an ordinary entry. The limit, `clear`, counting shared objects once, and one table and one thread for each cache then need no new code.
- **The key,** hashed under a tag of its own:
  - the op's name and version, and a word for the kind of value
  - distance in plan, height difference and sag, in steps, as `Hang` has them
  - radius and material, the material with its length and not as a C string
  - the ids of the wire and of both ends, and the depth.
- **Not in the key:** direction, frame, instance ids, connector names, region. They belong to the row, or follow from the rest. Tolerance and quantum are constants, so a change of them needs a new op version.
- **Rules for the comment in `op_call.h`,** which now forbids looking at anything that isn't an input:
  - a kept value depends only on its key
  - only finished values are kept, never a failure
  - the functions are called from the run's own thread, also by an op that uses threads inside
- **Nothing more general now.** No other op makes many bodies in one call; the rest make one, which the cache already keeps [read]. `place.connectors` makes rows, not bodies. A map only for wires would block a later op that makes a body for each row, such as joining each pole.

## Why the op runs twice

- The graph uses one group twice: for 3 × 1,048 conductors and for 1,048 earth wires, 4,192 pairs in all [read].
- The two have different radius and sag, so neither call is wasted. **But both have the same node id and depth, so their wires have equal ids** [read]. Without the radius in the key, an earth wire could get a conductor's body.

Could making a wire be faster instead?

- Stage 3 of the barriers plan estimates 0.08 ms for copying a finished wire and changing its numbers, against 0.16 ms now. That is about 165 ms in place of 330 [inferred].
- It would help a first run and a dragged sag, where keeping gains nothing. For a moved pole keeping is better: only 2 to 4 wires are new.
- So keep first. Copy later, if at all.

## Memory

A wire takes about 33 KB by stage 3 of the barriers plan. The rest is computed [inferred].

| Different wires | Bytes | What happens |
|---|---|---|
| 2,084 | 69 MB | Fits. Today each edit adds another 69 MB of equal wires, so the 512 MB are full after about 7 edits. With reuse an edit adds 2 to 4 wires |
| about 15,000 | 500 MB | The cache is full with one run. Above this, little or nothing is found again |
| about 60,000 | 2 GB | The run fails at `max_bytes`, as it does today |
| 100,000 | 3.3 GB | Fails, as today. On flat ground they share a few bodies and pass |

- **Bodies on screen are safe,** because `PlacedMesh` holds references to them [read].
- **A dragged sag or radius** makes all wires new at each step. Nothing is gained, and each step adds 69 MB, as today.
- **Wires get old while whole results are found.** They then go first, which frees little, because the results hold the same bodies. Accept it unless experiment 3 shows a cost.

## What held

- **The prototype's key is complete.** `make_wire` reads nothing that isn't in the key or constant [read].
- **Results stay the same to the last bit, and in order.** Rows are made in the order of the pairs. Prototype columns, drawn tubes and meshes compare by content, or number bodies by first use [read].
- **Errors stay the same.** Rows are checked in the same order. A failed run leaves only finished wires [read].
- **No run is cancelled:** the evaluator can't [read].
- **Undo** gives the old inputs, so the old keys.
- **Two documents** have a cache each, so they share nothing [read], unless the map is static.
- **Hash collisions** are the same 128-bit risk that the cache already takes. Nothing is saved to a file.

## Tests

Wrong builds that would pass "the same with and without it, also after random edits":

| Wrong build | Why it passes | Test that catches it |
|---|---|---|
| Never finds a wire | Right but slow | Move one pole and count: 2 to 4 wires made, all others found |
| Forgets by run | Right but slow | Count after: undo, then a move; a failed run, then a move; two graphs changed in turn |
| Radius, sag or material left out | The edits never change it, or the graph has one `wire.span` | Edit each alone. Two calls in one graph that differ only in that |
| Ids left out | One `wire.span` node, or only shapes are compared | Two `wire.span` nodes with equal wires, and one node at two depths. Compare ids |
| Static map | One table and one thread | `wire.span` in `test_proc_threads`, under the thread sanitizer. Two tables whose types are in another order |
| Ignores the limit | Results are right | Limit 0 and `clear` leave no entry and no bytes |
| Keeps a failed wire | No edit repeats a failure | The same bad sag twice gives the same error twice |

- **Leaving out only the depth** changes nothing while the ids contain it, so no test can fail.
- **After each edit, compare the output's hash, saved text and drawn wires** with a run on an empty cache.
- **Remove the whole result of `wire.span` but keep its wires,** then run again. `test_lost_entries` removes one entry at a time; a power line in it covers this and lost wires.
- **`test_dcc_proc_generated_random` already compares with a fresh document** after edits, undo and loading [read]. Its random edits are of a building, so it needs a power line whose poles, sag, radius and material change.

## Experiments for the builder

1. One moved pole with the real store: `wire.span`, the graph and the whole edit. Compare with 161 and 501 ms.
2. A first run with and without the store: what 2,084 more entries cost.
3. A drag of 50 steps, with and without: the time of each step and the cache's bytes, also past 512 MB.
4. Undo, then a move. A material downstream, then a move. Both should cost what experiment 1 does.
5. Two lines on one terrain, with a pole of each moved in turn.
6. 10,000, 15,000 and 20,000 different wires: where the gain ends, and whether it is slower than today.
7. A dragged sag: no slower than today.
8. Each wrong build above: a test has to fail.

## Unsure

- **Where all of the saved 344 ms comes from.** Making the wires explains 330. The rest may be counting and freeing old bodies.
- **The bytes for each wire** are the cache's estimate on uneven ground, not a measurement of this line.
