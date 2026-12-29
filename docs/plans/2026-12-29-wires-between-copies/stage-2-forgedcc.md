# Stage 2: wires between copies in forgedcc

- **Status:** built on 2026-12-29, on forgedcc's branch `procedural-mast-wires`. The plan: [2026-12-29-wires-between-copies.md](../2026-12-29-wires-between-copies.md).
- **The permanent test is written and type-checked, but was never run,** as the owner asked. The results below come from a throwaway script that uses the same functions for measuring.

## What was built

| What | Where in forgedcc |
|---|---|
| The pin of `2fa341d`. No C++ changed | `docs/tasklist.md` |
| The graph `mast_line` made in a document, with a list of angles for the arms | `tests/node/mast_line_maker.ts` |
| What pictures show of the wires: where they end, and which of them moved | `tests/node/mast_line_views.ts` |
| The test, `ctest -R forgedcc_procedural_wires` | `tests/node/mast_line.test.ts` |
| Two pictures: the line, and a tower before and after its arms turn | `tests/node/pictures/mast_line.ts` |
| The guide for scripts | `docs/scripting-geometry.md`, "Generated objects" |

- **The reader of graph texts** (`tests/node/graph_text.ts`) didn't know rows with vectors. `mast_line` is the first graph there whose text has connectors.
- **The graph differs from the kept one in its angles.** The kept one turns each arm by the number of its mast. Here a list has an angle for each corner, 90 degrees at first, so that a click finds the row.

## What was checked

| Check | Result |
|---|---|
| Wires in the pictures of all eight masts | 18, as many between each two masts as wanted |
| The ends of each wire | Each touches an insulator, and both are equally far from their masts' axes, to 5 cm, on the same side of the line |
| A click on a mast, its row found with `rowsOf`, its arms turned by 25 degrees | At the tower `c` 8 wires move, at `d` 4, at the end `a` 2: those at that mast, and no others |
| The same, for parts with keys | Only faces of that mast change. All keys stay, also those of the wires |
| After undo | All wires are where they were |

- One such edit runs 13 to 15 nodes in 2 to 3 ms.

## What wasn't checked

- **The permanent test,** and forgedcc's other tests with the new pin. CI runs them first.
- **WARP times of the test.** With the throwaway script a picture of a mast took about 0.4 s, and the test draws 40.
