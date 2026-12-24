# Procedural plan 5, the simple building: outcome

- **Status:** stage 1 is built (2026-12-24), on the branch `procedural/simple-building`. The other stages aren't.
- The plan is [2026-12-24-simple-building.md](2026-12-24-simple-building.md), and [ops.md](2026-12-24-simple-building/ops.md) describes the ops as they are built.

## Stage 1: small ops and outlines

**Built in `proc/nodes/`,** each with a function of its own that adds it to a table, so that the tables of existing hosts stay as they are:

| Files | Ops | Function |
|---|---|---|
| `column_choice.*` | `logic`, `select`, `column.text` | `add_logic`, `add_select`, `add_column_text` |
| `layout.*` | `layout.grid` | `add_layout_grid` |

**Built in `shape/`,** a new folder with the target `ubertopo_shape`:

| Files | What they have |
|---|---|
| `units.h` | The step of 2⁻¹³ m, the tenth of a step, the 1 cm rule, and `to_steps`. The later stages share it |
| `outline.*` | The checks of an outline, with the exact predicates of `geom/` |
| `profile.*` | The type `profile` with its saved form |
| `profile_ops.*`, `frame_fit.cc` | `profile.make`, `profile.rect`, `frame.fit`, `corner.add`, and `add_profile_ops` |

### What differs from the plan

- **`select` has three inputs for each side.** A socket has one type, so `no` takes a column, `no_number` a number and `no_text` a text, and `yes` has the same three. Exactly one of the three has to be given.
- **`profile.make` has an input `before`,** like the other ops with a list, for corners whose fields are linked. The list's type is `corner`, which brings the op `corner.add`.

### What the plan left open

- **Small ops:**
  - `logic` needs `b` for "and" and "or", and refuses it for "not".
  - `select` makes numbers with fractions if one side has whole numbers and the other doesn't. Any other two types have to be equal.
- **`layout.grid`:**
  - It refuses openings that are wider than the spacing. It doesn't check the 2 cm that `face.openings` will ask for.
  - A wall is too low if sill and height of the opening together are more than its height.
  - The `wall` of an opening is a ref to the row of the wall.
  - An opening's draw key comes from the draw key of its wall and the number of its bay.
- **Outlines:**
  - Holes are ordered by their `ring` numbers and then numbered 1, 2, 3 and so on. A ring that is turned keeps its first corner.
  - A hole inside another hole and a corner with an empty key are refused.
  - An outline has at most 4,096 corners, and coordinates of at most 2²⁶ m (67,108 km).
  - A side or distance of 1 cm may be short by a tenth of a step, because 5.01 − 5 is less than 0.01 in `double`s.
  - A saved outline is read if its sides and distances are at least 5 mm, because `frame.fit` can make them a little shorter than 1 cm.
- **`frame.fit`:**
  - Only sides of the outer ring count for the longest side. Keys are compared by their bytes.
  - It doesn't round to the grid. `extrude` will do that, with `to_steps`. Half a step goes up, also below 0.
  - Coordinates are joined in groups, starting from the one nearest to 0, so no coordinate moves by a tenth of a step or more, even in a long chain of nearly equal ones.
  - Ids and draw keys of the corners are kept.

### What was tested

Clang, RelWithDebInfo, on one machine. All 47 programs passed: the 29 `test_proc_*`, `test_shape_profile`, the 14 `test_dcc_proc_*` that aren't labelled `long`, and the 3 checks.
Together they took 11 s.

| Test | What it shows |
|---|---|
| `test_proc_column_choice` | The three small ops with all types of columns, the errors, two group depths |
| `test_proc_layout` | `layout.grid` against the group of 26 nodes: 28,491 openings with the same middle and sill to the last bit. Each error, two depths, draw keys |
| `test_shape_profile` | The outlines, see below |
| `test_dcc_proc_shapes` | The ops as node types. A host without them can add them later in the same Runtime. A document runs with all of them except `profile.rect` and `column.text` |

**Outlines:**
- **10,000 rectangles at random angles** and places up to 1.4 km away: none flipped, and all came out along the axes on the expected steps.
  - The largest error was 1.3 · 10⁻¹³ m.
  - In half of them both dimensions were half steps. Of those 10,000 dimensions, 6,854 went down and the others up, but both ends of a wall always went to the same step.
- **The two rules are needed.** Without the rule for nearly equal lengths the tests fail, and also without joining nearly equal coordinates.
- **An L-shaped plan with a courtyard at 1,000 angles,** 8.6 km from the origin: every corner came out on the same step as without a turn.
- **3,000 random outlines** of 3 to 7 corners against a simple check in the test: 698 made and 2,302 refused, always as the simple check said.
- **Refusals:** every message, among them a corner 0.03 mm from another wall, a narrow neck, a spike, and a hole close to a wall.
- **The saved form:** read back with an equal hash. Every shortened form is refused. Every form with a changed byte is refused or gives another value.
- **The estimate for the cache** is within the limits that the other types have to keep.
- **One hash over 500 outlines** is fixed in the test, so that every compiler has to give it.

**Times** of `profile.make` and `frame.fit` together:

| Corners | Time |
|---|---|
| 4 | 0.03 ms |
| 100 | 0.3 ms |
| 1,000 | 10 ms |
| 4,096 | 63 ms |

The checks compare every side with every other, so the time grows with the square of the number of corners.

**Not tested:** other compilers and the sanitizers, which are left to CI.

### For the later stages

- **Stage 2** builds on `shape/units.h` and `Profile` (`shape/profile.h`). `Profile::corners()` is the table with ids and draw keys.
- **Stage 3:** `face.openings` has to check the 2 cm itself. `layout.grid` can place openings closer to an edge or to each other.
- **Stage 5:** a list type can't have a field `length`, because that name is reserved. A graph with its own list of walls needs `attr.set` for the column. Tables from `shape.faces` don't have this problem.
- **Stage 5:** `layout.grid` has no way to ask for exactly one opening, for example a door. A graph can filter its openings by `number`.
- **Plan 6:** the guessed table for all generators in `tests/support/proc/generator_table.h` has a `profile.make` that also makes open sections. The built op doesn't, so plan 6 needs another name for those.
