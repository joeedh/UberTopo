# Stage 2: `merge` in forgedcc

- **Status:** built on 2026-12-29, on forgedcc's branch `procedural-merge`. The plan: [2026-12-29-merge-tables.md](../2026-12-29-merge-tables.md).
- **The permanent test is changed and type-checked, but was never run,** as the owner asked. The results below come from a throwaway script that uses the same functions for measuring.

## What was built

| What | Where in forgedcc |
|---|---|
| The pin of `eb8c7ba`. No C++ changed | `docs/tasklist.md` |
| The mast line made from the graph `mast_line_merged` instead of `mast_line` | `tests/node/mast_line_maker.ts` |
| The test, `ctest -R forgedcc_procedural_wires`: it now expects all 18 wires in the object `Wires` | `tests/node/mast_line.test.ts` |

- **The document has three objects instead of two.** The wires are one table now, so they are in the object `Wires` and no longer in those of the two kinds of mast. A click on a wire therefore selects all wires of the line, without the masts.
- **The script sets a wire's radius and material once.** Before, it did so for four nodes.

## What was checked

| Check | Result |
|---|---|
| The picture of the whole line, before and after the change | The same to the byte |
| The picture of a tower before and after its arms turn | 156 of 1.6 million pixels differ, by at most 5 of 255. The same script gives the same picture each time. The cause wasn't looked for |
| Wires in the pictures of all eight masts | 18, as many between each two masts as wanted |
| The ends of each wire | Each touches an insulator, and both are equally far from their masts' axes, to 5.5 cm, on the same side of the line |
| A click on a mast, its row found with `rowsOf`, its arms turned by 25 degrees | At the tower `c` 8 wires move, at `d` 4, at the end `a` 2: those at that mast, and no others. Only faces of that mast change |
| After undo | All wires are where they were |

## What wasn't checked

- **The permanent test,** and forgedcc's other tests with the new pin. CI runs them first.
- **UberTopo's own tests of `merge`.** CI hadn't finished them when forgedcc moved its pin.
