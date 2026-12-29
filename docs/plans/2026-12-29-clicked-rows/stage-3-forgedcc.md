# Stage 3 outcome: from a click to the row, in forgedcc

Built on 2026-12-28 for [the plan](../2026-12-29-clicked-rows.md), section 4 ("forgedcc") and stage 3. The code is on forgedcc's branch `procedural-clicked-rows`, with UberTopo pinned at `37c08a5`.

**The permanent tests were compiled or type-checked and not run,** as the owner asked for no test runs. A throwaway script did the same steps as the new cases, with forgedcc built by clang-cl in RelWithDebInfo. All results below are from it.

## What was built

- **`rowsOf(ctx, path)`** in forgedcc's script library (`source/forgedcc/ts/rows.ts`). It takes the path of a face, such as `pickKey` gives, and returns the rows with its `rowKey` or `copyRowKey`.
- Each row has `path`, `field`, `type`, `label` and `columns`, as planned, and also `matches`: which of the two members has the row's key.
- **An example,** which tilts a clicked camera:

```ts
const row = rowsOf(ctx, hit.path).find((r) => r.columns.includes('tilt'))
if (row) cdcc.set(ctx, row.path + '.number', 15)
```

- The guide `docs/scripting-geometry.md` has this example in place of the note that it doesn't work yet.

## What it finds in the fenced site

| Part | Rows | Columns |
|---|---|---|
| Each of the 3 buildings | 6 | `width`, `depth`, `storeys`, `spacing`; none for the place and the level ground |
| The left and the right leaf | 2 each | None for the place and the direction |
| Each of the 6 lamps | 1 | None, it is the place |
| Each of the 4 masts | 3 | `pan`, `tilt`; none for the place |
| A tree, the ground | 0 | |

- None of these rows is a wrong one.
- A tilt of 40 degrees changed that camera alone. A pan of 60 changed only the picture of that camera.
- The store became 24 m wide instead of 20, and its roof has 288 m² instead of 240.
- New rows in front of the others changed only the index in the paths.

## What differs from the plan

- **It is slower than the pressure test said:** mostly 45 to 80 ms for a call on the site, and not 17 to 53, because it also follows the links to find the columns. The catalog takes 9 ms once for each document. That is fine for a click, and too slow for every pixel of a picture.
- **A wider building changes more than itself.** The ground around it is levelled again, and with it the shrubs and the foot of the fence. So the test checks that no other part *with a row* changes.
- **Which member of a row has the key isn't marked anywhere.** The function takes the first text of the row, which is right for all lists of today. A new node type with another text in front of the key would need a mark.
- **`columns` is empty if another node changes the values first,** such as `column.math`. That is why the direction of a leaf has none.
- **Four types of nodes are named in the code:** `attr.set`, and the three for groups.

## Mistakes put in on purpose

- 16 in a copy of `rowsOf`, such as groups that aren't followed, only the first list, and the columns of another node. In the end all were noticed.
- **The fenced site alone misses 8 of them,** for example values that cross the border of a group. So `site.test.ts` got a small graph with a group that is used twice, and that graph was made stricter until it noticed the last ones.

## Not checked

- `site.test.ts` itself. CI runs it for the first time.
- MSVC, Debug, and the other test suites of forgedcc.
