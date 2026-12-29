# From a clicked part to its row in the table

- **Status:** draft 2, after a [pressure test](2026-12-29-clicked-rows/pressure-test.md) with a prototype. **Approved** by the owner with both recommendations ([PD-045](../procedural-decisions.md)). All three stages are built: [1](2026-12-29-clicked-rows/stage-1-evaluator.md), [2](2026-12-29-clicked-rows/stage-2-generators.md) and [3](2026-12-29-clicked-rows/stage-3-forgedcc.md). [What changed](#8-what-the-pressure-test-changed) after the test.
- **Where it comes from:** the open points of [plan 9](2026-12-28-small-site-outcome.md#what-is-open), and the gap that [its stage 6](2026-12-28-small-site-outcome/stage-6-forgedcc.md#gaps) reported.
- **Marks:** [read] in the source, [run] tried, [inferred] from the source, [prototype] in the pressure test. UberTopo was read at `bfe62b0` and forgedcc at `3dc7330`.

## 1. Summary

- A graph such as the fenced site makes its parts from tables, with a row for each lamp, mast and building. A click on a part gives two ids, and neither tells which row made the part.
- Today a script compares the point of the click with the places in the table. That fails when two parts stand close together, or when a part reaches far from its place, such as the arm of a mast.
- **Proposed:** a clicked face gets two more members with the key of its row, such as `store` or `l1`. In forgedcc a function turns the key into the paths of the rows, so that a script can change them right away.
- Existing graphs work without an edit. No op gives another result, and no kept text and no saved file changes.

**Example, once it is built:** a click on the camera of the north-east mast gives `copyRowKey` = `north_east`. The function gives three rows: the place, the number for `pan` and the number for `tilt`. The script changes the last one, and the camera tilts.

## 2. For the owner

1. **Should a face have two members, `rowKey` for its own row and `copyRowKey` for the row of the copy that it belongs to?** I recommend it.
   - `rowKey` is for parts with a row of their own: buildings, gate posts, gate leaves. `copyRowKey` is for the parts of a copied assembly: lamps and masts.
   - Both can be there at once. If a gate with the leaves `left` and `right` is copied to three places, a click on a leaf gives `left` and `yard`. One member alone would lose one of them.
2. **Should forgedcc get a function that lists the rows with that key?** I recommend it.
   - One key usually has rows in several tables. A building has six: place, width, depth, storeys, level ground and distance between windows.
   - The function searches the lists of the graph for the text. In the fenced site it found no wrong row. A very general key, such as `top` or `a`, also occurs in lists that have nothing to do with the part: `top` has 14 rows there [prototype]. So the function says for each row what it is for, and the script chooses.

**Needs no answer unless you disagree:**
- **Trees, fence posts, the ground and the drive have no row,** because no single row made them. Both members are empty for them. `placement` still tells them apart.
- **A copy inside a copy gives the outermost row.** If a group of two lamps is copied to `yard` and `lot`, a click gives `yard` and not which of the two lamps. No graph of ours does this yet. Another member can give the inner rows once one does.
- **A wire has no key,** as today, so a click on it gives no row either.

## 3. What the tables hold today

The placed parts of `small_site`, printed from a run [run]:

| Parts | Column `key` | Column `copy_of` | With this plan |
|---|---|---|---|
| Buildings | `office`, `store`, `guard` | – | `rowKey` |
| Gate posts, gate leaves | `left`, `right` | – | `rowKey` |
| Lamps: poles, arms | – | The id of a row in the table of places | `copyRowKey` |
| Masts: poles, pan units, cameras | – | The same | `copyRowKey` |
| Fence, fence posts, drive, ground | – | – | Both empty |
| Trees, shrubs | – | – | Both empty |

- **`key` is there because ops carry the user's columns along** [read: `place_at`]. Errors already use it in this way: `for row 1 (key "store")` [read: `Runner::rows_text`]. So `rowKey` only has to be read from the output.
- **`copy_of` is an id, and the row that it names isn't in any output that a block shows.** That row has the key. An id is a hash, so the key can't be read from it.

## 4. How it works

**The evaluator (`proc/run/`)** finds the keys for `copyRowKey`:
- Only `assembly.place` makes copies. When a run has its result, new or from the cache, the evaluator remembers the result, the table of places that the op got, and the instance of the group in which this happened. The inputs are always there, because they are worked out before the cache is asked [read: `step_op`].
- At the end of the run, it knows for each copied part on which row of the places it stands. **Each part's id is completed outwards,** through the groups that it leaves, as the evaluator does it for the value. Those that are in an output are kept, as pairs of the placement's id and a text.
- **The pairs have the id of the placement and not that in `copy_of`.** One table of places can be used twice with other keys, and then `copy_of` has the same ids in both [prototype].
- It is an option in `RunOptions`, off by default. Hashes, results and statistics are the same with and without it [prototype].
- **A flag on the op says that it makes copies,** because the evaluator knows no op by its name.
- **This relies on no op taking a table out of an assembly again.** That is so today [read]. The task list has such an op as an open point, for wires between masts. Its plan has to keep the keys, and the guide for ops has to say so.

**`Generators` and the block**
- Both texts are kept with what the block shows, by the id of the placement and in memory only.
  - Not by its number: a placement that is there twice is drawn once, so the numbers move.
  - If one placement is in two outputs with different keys, the first output counts.
- **They aren't part of the shared mesh.** Blocks share a mesh if their outputs have the same content [read: `Generators::show`]. The key of a copy's row isn't in that content, so two graphs with equal lamps and other keys could get each other's texts.
- **If only the key of a copy's row changes, the block doesn't count as changed.** Its picture is the same. The members give the new text after the next `update`. The guide says so, for a program that keeps the texts. A change of a part's own key does count, because that key is in the output's content (found in stage 2).
- `byteSize` counts the texts. Many parts have the same text, so each is stored once.
- **`ubertopo.GeneratedFace`** gets `rowKey` and `copyRowKey`. Both can only be read, and are empty if there is none.

**forgedcc**
- **`rowsOf(ctx, path)`** takes the path of a face. For each row with one of its two keys it gives:

  | Member | Example |
  |---|---|
  | `path` | `graphs["compound"].nodes[#2209828282849636].params.numbers[2]` |
  | `field` | `text`, the field that has the key. It is `key` in a list of points |
  | `type` | `column.by_text`, the type of the node |
  | `label` | The name that the author gave the node. Often empty |
  | `columns` | `["tilt"]`, the columns to which the node's values are written. Empty if there are none |

- **`columns` is what tells the tables apart.** Of a building's six rows, five have the same type of list. In the fenced site two lists have no column: which places are level, and the direction of the gate's leaves. A label would name them.
- It looks at the lists in the parameters of the block's graph and of the groups in it, each graph once. The registry of types says which parameters are lists [prototype].
- **An empty result is normal.** An op can change a key on its way, and nodes such as `place_point.add` have it in an input and not in a list. The function doesn't look there.
- A group that is used twice has its lists once. A change of a row then changes both uses, and the guide says so.
- `site.test.ts` finds lamps and masts by the nearest place today. It uses the new members instead.
- The guide `docs/scripting-geometry.md` says that this doesn't work yet. It gets the example of section 1 instead.

## 5. Stages

| Stage | What | Has to prove |
|---|---|---|
| 1 | The evaluator's option | For random graphs, each copied part gets the key that the table of places has as another output of the same graph, with an empty and a full cache. The graphs have nested groups, a group that is used twice with other keys, one table of places with two sets of keys, and copies of copies. A test without changed keys would pass with draft 1's wrong way. Results, hashes and statistics stay the same |
| 2 | The members of the face, the guide for hosts and the one for ops | A click on each lamp, mast, building and leaf of the site gives its row. Two graphs with equal bodies and other keys keep their own. A face with both members. The first update, undo, loading, and an error in another output |
| 3 | forgedcc: the pin, `rowsOf`, `site.test.ts` and the guide | Click on a camera, find the row whose `columns` has `tilt`, set it, and only that camera moves. The same with the width of a building. The test takes no path from its own list of nodes. A new row in front of the others doesn't change what the others give |

Then a pull request in each repository.

## 6. Rejected

| Way | Why not |
|---|---|
| Follow the id in `copy_of` back into the groups, and look for it in all tables of the run (draft 1) | Wrong keys if a group is used twice: the ids inside are the same for both uses. Also up to about 20 times slower [prototype] |
| `assembly.place` writes the key into another column | It would change the content of its results, and with it kept texts (PD-017). A new op for it would leave out all graphs that exist |
| Work out the ids again from the keys of all lists, and compare | It finds only rows that come directly from a list. It could give the path of the row exactly, and can be added if the search by text finds too much |
| The author names the row in the graph | Each graph would need more nodes, and those that forget it have no rows |
| Compare the point of the click with the places | This is what scripts do today (section 1) |

## 7. Costs and risks

| Graph, everything in the cache [prototype] | Without | With |
|---|---|---|
| Fenced site | 7 to 8 ms for an update of the gate | 7 to 9 ms |
| 10,000 copies in one table | 0.02 ms for the run | 4.9 ms |
| 5,000 copies, 380 tables on the way | 0.9 ms | 3.0 ms |

- **About 5 ms for 10,000 copies, in every update that runs the graph.** I accept that for now. If it matters, the pairs can be kept as long as the copies and the places are the same.
- **A search with `rowsOf`** took 17 to 53 ms for the site's 341 nodes in the prototype, and 25 ms more the first time. As built, it mostly takes 45 to 80 ms, because it also finds the columns.
- **An unchanged part of a graph may be skipped one day** without working out its inputs, as the task list suggests for large tables. That change would have to keep the keys with the result.
- **`key` could mean something else in a user's graph.** `rowKey` then gives that text. The guide says which column is used.
- **Not checked:** clicks in forgedcc with the new members, and a face with both members. Stages 2 and 3 have them.

## 8. What the pressure test changed

A fresh agent built section 4 of draft 1 as a prototype, and tried it on the fenced site and on 397 random graphs.

| Finding | Change |
|---|---|
| Draft 1's way gave a wrong key in 688 of 794 runs. The graphs change keys much more often than real ones | Remember what `assembly.place` got and gave, and complete the ids outwards. No wrong key in the same runs |
| An id in `copy_of` can stand for two keys | The pairs have the placement's id |
| `rowsOf` couldn't tell a width from a depth | `columns`, `type`, `label` and `field` |
| A copy of a copy loses the inner row | Section 2 says so |
| A key can be in no list | An empty result is normal, and the guide says so |
| A change of only the key of a copy's row isn't announced | The guide says so |
| "row" means a number elsewhere | `rowKey` and `copyRowKey` |
| The fence's points are called `gate_left` and `gate_right`, and not `left` | Another example in section 2 |

**What survived:** the table of section 3, an update with everything in the cache, a mesh that two graphs share, bodies drawn as copies, a block without an output name, an error in another output, undo and loading. The [report](2026-12-29-clicked-rows/pressure-test.md) has the rest.
