# Procedural plan 4, the placement record: outcome

What was built of [plan 4](2026-12-24-placement-record.md), stage by stage: where it differs from the plan, what was measured, and what is open. **In progress:** stages 1 to 3 and the first half of stage 4 are done.

## Stage 1: frames

- **Built:** `nodes/frame.*`, the type `frame`, `frame.make`, `frame.split`, `column.frame`, `column.split_frame`, the cell type `Frame`, `attr.remove`, `column.has_ref`.
- **The ops on frames have a function of their own,** `add_frame_ops`. In `add_collection_ops` they would force every host with coredcc to name a payload type for frames now.
- **Turns that aren't quarter turns can have several forms.** One turn, reached in two ways, can then have two hashes. The plan says so too. Tests compare such turns through their matrices.

## Stage 2: parts

- **Built:** `TypeFns::parts`, `ReadContext`, and the counting in the cache and for `max_bytes`.
- **The estimate for the facade** is now 0.99 to 1.00 of the real size. Before it was 1.62 to 1.80. The plan had taken 1.29 for it, which belongs to a cache with 5 tables.
- **An unchanged run of the facade** with 1,000 walls takes 0.17 ms instead of 0.14 to 0.15.

## Stage 3: prototypes

- **Built:** `nodes/prototype.*`, the types `proto` and `connector`, `proto.make.TYPE`, `proto.entry`, `column.lookup`, `switch.proto`, the cell type `Prototype`, and the saved forms.
- **A third kind of part:** the levels and pairs of a content's ids, which several prototypes can share.
- **A content without ids** is stored with depth 0, so that one hash has one saved form.
- **Unchanged runs:** 2 ms for a table with 10,000 different prototypes, and 8 to 16 ms if ten more tables share its column. With 1,000 it is 0.14 and 0.6 ms.
  The [way out](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts) for more isn't built, because no generator up to plan 7 needs so many.

## Stage 4, first half

- **Built:** `nodes/placement.*` with the check of the agreed columns, and `place.set`, `place.at`, `place.connectors` and `place.move`. `add_placement_ops` adds them, apart from `add_collection_ops` like the ops on frames.
- **Not built yet:** `place.mate`, `place.offset`, `place.turn` and the reader for hosts, with their tests. `read_placements` also works without an op's call, so the reader can use it.
- **Tests:** `test_proc_placements.cc`. It covers P4, and P3 for an assembly that was placed and not attached.

**What the plan left open**
- **`place.move` always writes `mirrored`,** also if nothing is mirrored. So the names of the columns don't depend on a flag's value.
- **`place.at` with `mirror` = false** sets an existing column `mirrored` to false. It adds none.
- **`place.set`:** the key is only in the draw key. The id comes from the node.
- **`connector_kind` may stand without the other two columns** of a connector. Only its type is checked.
- **Reserved names** are `scale`, `mate`, and all that start with `mate_` except `mate_connector` and `mate_offset`. Every op that reads placements refuses them.

**Times with 100,000 rows** (medians of 15; only the op named runs, and the cache has the rest)

| Op | In the op | The whole run |
|---|---|---|
| `place.at` | 38 ms | 242 ms |
| `place.connectors`, one by name | 103 ms | 362 ms |
| `place.connectors`, all three, so 300,000 new rows | 276 ms | 867 ms |
| `place.move` | 20 to 25 ms | 225 ms |
| `attr.join` of plan 3, on the same day | 0.4 ms | 262 ms |

- The plan expected up to 250 ms. `place.connectors` takes longer. The runner takes most of the time in every row, and plan 3 found that it [sorts ids](2026-12-23-evaluator-core-outcome/stage-8-proof.md#where-a-run-with-100000-rows-spends-its-time).

## Open

- **A saved state can lack a pair without an error.** `check_book` accepts an id that was made complete at a group's border and whose pair is missing. The pairs aren't in the hash either, so two texts can have one hash.
  Plan 3's states have the same gap, and only a file that was changed by hand can show it.
