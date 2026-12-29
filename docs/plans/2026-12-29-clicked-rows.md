# From a clicked part to its row in the table

- **Status:** draft 1, not pressure-tested and not approved. Nothing is built.
- **Where it comes from:** the open points of [plan 9](2026-12-28-small-site-outcome.md#what-is-open), and the gap that [its stage 6](2026-12-28-small-site-outcome/stage-6-forgedcc.md#gaps) reported.
- **Marks:** [read] in the source, [run] tried, [inferred] from the source. UberTopo was read at `bfe62b0` and forgedcc at `3dc7330`.

## 1. Summary

- A graph such as the fenced site makes its parts from tables: a row for each lamp, mast and building. A click on a part gives two ids. Neither tells which row made the part.
- Today a script compares the point of the click with the places in the table. That fails when two parts stand close together, or when a part is far from its place, such as the arm of a mast.
- **Proposed:** a clicked face gets two more members, which say the key of its row, such as `store` or `l1`. In forgedcc a function turns that into the paths of the rows, so that a script can change them right away.
- No op, no kept text and no saved file changes. Existing graphs profit without an edit.

**Example, once it is built:** a click on the camera of the north-east mast gives `copyRow` = `north_east`. The function gives the paths of three rows: its place, its pan and its tilt. The script sets the tilt.

## 2. For the owner

1. **Should a face have two members, `row` for its own row and `copyRow` for the row of the copy that it belongs to?** I recommend it.
   - `row` is for parts with a row of their own: buildings, gate posts, gate leaves. `copyRow` is for the parts of a copied assembly: lamps and masts.
   - Both can be there at once. If a gate with the leaves `left` and `right` is copied to three places, a click on a leaf gives `row` = `left` and `copyRow` = `yard`. With only one member one of the two would be lost.
2. **Should forgedcc get a function that lists the rows with that key?** I recommend it.
   - One key usually has rows in several tables. A building has six: place, width, depth, storeys, level ground and windows.
   - The function searches the lists of the graph for the key, so it can also find a row that has the same key by chance, such as a point of the fence that is called `left`. It gives the path of every row, and the script chooses.

**Needs no answer unless you disagree:**
- **Trees, fence posts, the ground and the drive have no row,** because no row of a list made them alone. Both members are empty for them. `placement` still tells them apart.
- **A wire has no key,** as today, so a click on it doesn't give a row either.

## 3. What the tables hold today

The placed parts of `small_site`, printed from a run [run]:

| Parts | Column `key` | Column `copy_of` | With this plan |
|---|---|---|---|
| Buildings | `office`, `store`, `guard` | – | `row` |
| Gate posts, gate leaves | `left`, `right` | – | `row` |
| Lamps: poles, arms | – | The id of a row in the table of places | `copyRow` |
| Masts: poles, pan units, cameras | – | The same | `copyRow` |
| Fence, fence posts, drive, ground | – | – | Both empty |
| Trees, shrubs | – | – | Both empty |

- **`key` is there because ops carry the columns of the user along** [read: `place_at`]. It isn't a column with an agreed meaning yet, but errors already use it in this way: `for row 1 (key "store")` [read: `Runner::rows_text`].
- **`copy_of` is an id, and the row that it names isn't in any output that a block shows.** That row has the key. An id is a hash, so the key can't be read from it.

## 4. How it works

**The evaluator (`proc/run/`)**
- An op's inputs are worked out before the cache is asked for its result [read: `step_op`, `call_op`]. So at the end of a run the evaluator has the table that a copy came from, also if every op was a cache hit.
- **A new option in `RunOptions`,** off by default. With it, `RunResult` gets the keys of the rows that `copy_of` names in the outputs, as pairs of an id and a text.
- **An id gets another one when its value leaves a group.** The value keeps pairs that lead back to the id inside the group (`IdBook::pairs`) [read]. For `copy_of` too, as the ids of refs are completed like all others [run: the id in the output is that of the row outside of the group].
- So for each id: follow the pairs inwards, and look for it in the tables of the run that have a text column `key`.
- **Two tables can have the same id with different texts,** because an op can write another column `key`. The table that `assembly.place` got then counts.
- Nothing is searched for if no output has `copy_of`.

**`Generators` and the block**
- Both texts are kept for each placement with what the block shows, in memory only.
- **They must not be part of the shared mesh.** Blocks share a mesh if their outputs have the same content [read: `Generators::show`]. The key of a copy's row isn't in that content, so two graphs with equal lamps and different keys could get each other's texts.
- Only placements that have a text take memory. A wood with 40,000 trees takes none.
- **`ubertopo.GeneratedFace`** gets the members `row` and `copyRow`. Both are texts that can only be read, and empty if there is none.

**forgedcc**
- **`rowsOf(ctx, path)`** takes the path of a face, and gives the rows with its `row` or `copyRow`: for each the path, such as `graphs["compound"].nodes[#111].params.points[0]`, and the name of the list's type.
- It goes through the lists in the parameters of the block's graph and of the groups in it.
- `site.test.ts` finds lamps and masts by the nearest place today. It uses the new members instead.
- The guide `docs/scripting-geometry.md` says that this doesn't work yet. It gets an example instead.

## 5. Stages

| Stage | What | Has to prove |
|---|---|---|
| 1 | The evaluator's option | For random graphs with nested groups and copies of copies: each `copy_of` leads to the key that a reference implementation finds, which runs the graph with the table of places as another output. The same with an empty and a full cache. Results, hashes and statistics are the same with and without the option |
| 2 | The members of the face, and the guide for hosts | A click on each lamp, mast, building and leaf of the site gives its row. Two graphs with equal bodies and other keys keep their own. The times of an edit don't grow by more than can be measured |
| 3 | forgedcc: the pin, `rowsOf`, `site.test.ts` and the guide | Click on a camera, set the tilt of the row that was found, and only that camera moves. The same for a building's width. A new row in front of the others doesn't change what the others give |

## 6. Rejected

| Way | Why not |
|---|---|
| `assembly.place` writes the key into another column | It would change the content of its results, and with it kept texts (PD-017). A new op for it would leave out all graphs that exist |
| Work out the ids again from the keys of all lists, and compare | It finds only rows that come directly from a list. It would give the path of the row exactly, without a search by text. It can be added if the search by text finds too much |
| The author names the row in the graph | Each graph would need more nodes, and those that forget it have no rows |
| Compare the point of the click with the places | This is what scripts do today (section 1) |

## 7. Risks

- **An unchanged part of a graph may be skipped one day** without working out its inputs, as the task list suggests for large tables. Then the table of places wouldn't be there. That change would have to keep the keys with the result.
- **`key` could mean something else in a graph of a user.** Then `row` gives that text. The guide has to say which column is used.
- **Not looked at yet:** how a script lists the parameters of all nodes of a graph, what `copy_of` is in a value from a feedback state, and the cost for a graph with many tables.
