# Pressure test of the plan for `merge`

A fresh agent got [draft 1](../2026-12-29-merge-tables.md) and the code. It built the op as a throwaway prototype and ran graphs with it. No permanent test was run.

## Claims

| Claim | Result | Evidence |
|---|---|---|
| One join and one `wire.span` give the wires of four | Held | 18 wires, equal to the last bit in ends, middle, radius and slot, with the same draw keys |
| The ends of both kinds have the same columns | Held | 16 columns with the same types |
| Nothing that exists changes | Held for `mast_line` | Its 7 output hashes are the same. Other kept graphs weren't run |
| Ids, draw keys and values are kept | Held | Run for bool, int, float, text, ref and vectors |
| Splitting and merging gives the same rows | **Broke** for the order | 1 2 3 1 12 became 1 3 12 2 1 |
| Refs still work | Held | Across both halves and through groups |
| Tables from groups of different depth | Held | One group used twice, a merge in a group, and a merged table given back to a group |
| An id in both tables is an error | Held | The same table twice, and a table with its own filtered half |
| Empty tables follow the same rules | Held | Run |
| `column.math` makes floats | **Broke** in one case | Not with a column of whole numbers as the second operand |
| Placement ops accept filled columns | Held, but for one case | `place.mate` and `place.joint` refuse such rows as `items`, because they have no parent |
| `wire.span` and `body.realize` accept them | Held | A filled `scale` gave the same body |
| Merged tables work as `frames` of `assembly.place` | Held without `scale` | With it, the op refuses them, as it does any table with sizes |
| The key of a copy's row is found | Held | For merged copies, and for copies on merged frames |
| Taking out `connector_of` is good advice | **Broke** | The posed arm turned, and the insulators placed on it stayed |
| Cache and saved state | Held | A second run ran no op, and the state read back the same |
| Too many rows or too much text is refused | Not checked | |

## Other findings

- **`copy_of`** wasn't filled in, so copies couldn't be merged with parts placed by hand.
- **`common_only`** dropped `class` from a table of doors, and `face.openings` then built them without marking them as doors. It also dropped `key`, and the copies had no row key.
- **A whole-number `scale`** was dropped, and all sizes became 1.
- **Joined bodies:** two tables with two boxes each gave 24 faces with 24 draw keys. Merged, they gave 24 faces with 12.
- **Feedback:** merging rows of the same node in each step fails in the second step, because the ids are the same.

## Times

Whole runs, the best of 5, on a machine that others used too:

| Tables | Without `merge` | With it |
|---|---|---|
| Two of 1,000 rows | 0.7 ms | 1.1 ms |
| Two of 100,000 rows, 1 column | 79 ms | 105 ms |
| The same, 17 columns | 128 ms | 199 ms |
| Two of 500,000 rows | 381 ms | 547 ms |
| 8 of 12,500 rows, merged one after another | 41 ms | 96 ms |

## Not checked

Anything in forgedcc, a graph text with `merge`, `curve.profile` and `terrain.level` with merged tables, a line with three kinds of mast, MSVC and Debug builds.
