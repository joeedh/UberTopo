# Plan 6: the pressure test of draft 1

Part of [the plan](../2026-12-24-barriers-and-power-lines.md). 2026-12-24, by an agent that hadn't seen the discussion. It had the plan and the code, and wrote programs against the libraries as they are.
The author ran the programs for findings 1, 2 and 7 again and got the same results.

**What held:** the approach. Joining parts, fences whose sheet lies in the plane of a post's side, and turned parts all worked. No contradiction with an owner decision was found, and no op of the kept texts has to change. The results for each claim are in
[the plan](../2026-12-24-barriers-and-power-lines.md#8-claims-this-plan-depends-on).

## Findings

| # | Finding | Shown by | What changed in draft 2 |
|---|---|---|---|
| 1 | A swept coping can cross itself on a sloping path with corners: 44 of 400 random paths. The quick check accepts it | [run] | The diagonal of a split face starts at the smaller x. The author tried five sections: one still failed, on 1 of 400 paths, so `sweep` also compares the split faces |
| 2 | The column of `body.set_columns` is lost when the body is renamed, and a saved body with it can't be read | [run] | `BodyParts` carries extra columns. `body.realize` says what it does with them |
| 3 | Rounding decides how many stations there are: a pole is missing at 14 of 360 directions of a 320 m path. A closed path can get two stations in one place | [run], the second reasoned | A tolerance of 0.5 mm, and no second station at the start |
| 4 | "One region for each part" is wrong: an arm that goes through a pole becomes two regions | [run] | At least one for each part, in decision 7, in the ops and in P6 |
| 5 | A closed gap between parts makes `body.realize` fail | [run] | The gap becomes an empty space |
| 6 | An op may not give the ids that the Boolean makes. Names that no face has any more also make a saved body unreadable | [read] | `make_id()` for all of them, and unused names are left out |
| 7 | Grouping by the boxes of whole parts puts everything beside a diagonal wall or inside a fence into one Boolean: 100 poles take 1.3 s | [run] | Grouping by the boxes of faces. The author added a test for a part that lies inside another, whose faces don't come close |
| 8 | `wire.span` keeps columns that describe the connector. A host would report every earth wire as out of place | [read] | These columns are dropped, and `next` leads to the next wire |
| 9 | The type `curve` can't be in `proc/` if plan 7 adds arcs to it | [read] | It goes into `shape/` |
| 10 | Smaller faults: P3 promised too much, a very short span stopped the run, `revolve` refused the flat top of G2's insulator, and the columns of caps, the use of an instance's material and a path from a document weren't described | [read], reasoned | All corrected or listed under "Not built here" |

## Not checked

- `shape.mirror`, `revolve` and closed swept paths as code, and paths that come close to themselves.
- Mirrored or quarter-turned operands in a Boolean, for this plan's parts.
- A body with wires when it is built, renamed or saved, and the shortcut for regions with its time.
- The type `assembly`, the text form, coredcc documents, and other compilers than clang-cl.
- **The changes of draft 2,** except for the choice of the diagonal. Only the author checked them, by reading.
