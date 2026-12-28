# Procedural plan 8, a vegetation stand: outcome

- **Status:** stages 1 to 9 of 10 are built, and the extra stages 6b and 9b (2026-12-28). Stage 10, the end, is left.
- The plan is [2026-12-27-vegetation-stand.md](2026-12-27-vegetation-stand.md).

| Stage | What | File |
|---|---|---|
| 1 | Lists of ids that keep their order, so tables of 100,000 rows are faster | [stage-1-ids.md](2026-12-27-vegetation-stand-outcome/stage-1-ids.md) |
| 2 | Both graphs as text, with the new ops declared but not built | [stage-2-graphs.md](2026-12-27-vegetation-stand-outcome/stage-2-graphs.md) |
| 3 | A size for each instance, in `proc/` | [stage-3-size.md](2026-12-27-vegetation-stand-outcome/stage-3-size.md) |
| 4 | That size in what is drawn, measured, picked and joined | [stage-4-size-shown.md](2026-12-27-vegetation-stand-outcome/stage-4-size-shown.md) |
| 5 | Points on a fixed grid, noise, random numbers and turns, numbers and names by text | [stage-5-points.md](2026-12-27-vegetation-stand-outcome/stage-5-points.md) |
| 6 | Room between plants, and the first numbers and times of the stand | [stage-6-spacing.md](2026-12-27-vegetation-stand-outcome/stage-6-spacing.md) |
| 6b | Less bookkeeping of ids: another limit for the noise takes 0.18 s instead of 0.64 | [stage-6b-books.md](2026-12-27-vegetation-stand-outcome/stage-6b-books.md) |
| 7 | Points in an area, distances from curves, areas, places and a road, all masks of the stand, trunks that begin below the ground | [stage-7-queries.md](2026-12-27-vegetation-stand-outcome/stage-7-queries.md) |
| 8 | The stand as numbers: sums by species, heights and crowns, leaf area in each layer of height | [stage-8-record.md](2026-12-27-vegetation-stand-outcome/stage-8-record.md) |
| 9 | The proof of the whole stand, also in documents, all times, and where the time goes that isn't in the ops | [stage-9-proof.md](2026-12-27-vegetation-stand-outcome/stage-9-proof.md) |
| 9b | Faster updates of a document's block: triangles are kept while a body is shown, and roads are fitted on several threads | [stage-9b-updates.md](2026-12-27-vegetation-stand-outcome/stage-9b-updates.md) |

Each file says what was built, how it differs from the plan, what was tested and measured, and what wasn't checked.
