# Stage 2: forgedcc shows the mast line as one object

- **Status:** built on 2026-12-30, on forgedcc's branch `procedural-one-line-object`. The plan: [2026-12-29-one-line-object.md](../2026-12-29-one-line-object.md).
- **The changed test never ran,** as the owner asked. It was type-checked. The results below come from a script that isn't kept.

## What changed

- **`tests/node/mast_line_maker.ts`** uses the graph `mast_line_one` and makes one object, `Line`, instead of `Masts`, `Towers` and `Wires`.
- **`tests/node/mast_line.test.ts`** has a new test: a click on each mast, and on wires in each span, gives this object.
- **The materials** are those that the graph names. The picture script no longer assigns any to the masts.
- **forgedcc's C++** needed no change.

## What was checked

| Check | Result |
|---|---|
| Clicks on the 8 masts and towers | Each gives `Line` |
| Clicks on wires in the 7 spans, 48 in all | Each gives `Line` |
| The 18 wires | They end at the same insulators as before |
| Turning the arms of a tower and of a plain mast, found by a click | Only the wires, arms and insulators of that mast move. Undo puts them back |
| Materials | Masts, towers and wires each have their own in the picture. The wires don't take that of the insulators |
| The two pictures against those with three objects | `line.png`: 2,517 of 1,980,000 pixels differ, by at most 2 of 255. `turned.png`: 26,371 of 1,627,200, by at most 3 |

- **Why pixels differ:** the pressure test found that it is the sun's shadows. It wasn't looked at again here.

## What wasn't checked

- WARP, the viewer, the headless mode, and saving and loading the line.
