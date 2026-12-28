# Procedural plan 9, a small fenced site: outcome

- **Status:** stage 1 of 7 is built (2026-12-28), on the branch `procedural/small-site`. Nothing is merged.
- The plan is [2026-12-28-small-site.md](2026-12-28-small-site.md).

## What was built

- **Stage 1:** a group that runs once for each row of a table, the ops `row.number`, `row.seed` and `place.points`, and all of it in documents. One table makes 12 different buildings.

## Times

Release, clang-cl, 16 threads, without ground. The [file of stage 1](2026-12-28-small-site-outcome/stage-1-rows.md#times) has more. The other limits of the [plan](2026-12-28-small-site.md#6-times-and-when-to-stop) belong to later stages.

| | Measured | Goal | Stop above |
|---|---|---|---|
| 30 buildings, first run | 134 ms | 200 ms | 400 ms |
| One more building beside 30 others | 12 ms | 15 ms | 40 ms |
| 100 different buildings, nothing changed | 18 ms | 25 ms | 50 ms |

## What differs from the plan

| Plan | Built | Stage |
|---|---|---|
| An error names the row in its text | The row is also a field of the error, in `proc/` and in documents, so a user interface can show it | 1 |
| The building's group gives a prototype | It also gives the frame that the body was made in, because a building that is deeper than wide has its long side along x | 1 |

## The stages

| Stage | What | File |
|---|---|---|
| 1 | Buildings from a table | [stage-1-rows.md](2026-12-28-small-site-outcome/stage-1-rows.md) |
