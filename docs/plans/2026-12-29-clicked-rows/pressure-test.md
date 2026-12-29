# Pressure test of "From a clicked part to its row in the table"

What a fresh agent found on 2026-12-29 when it tried to prove [draft 1](../2026-12-29-clicked-rows.md) wrong. Draft 2 has the changes. "The plan" means draft 1 here. The members are called `row` and `copyRow` here, and `rowKey` and `copyRowKey` since draft 2.

- UberTopo at `bfe62b0`, forgedcc at `3dc7330` with its built `forgedcc.node`.
- **Marks:** [run] a program of mine showed it, [read] in the source, [inferred] concluded from the source.
- **Prototype:** thrown away, not in the repository. It had three ways to find the key, and both members of the face:
  - *By id:* record the frames that each `assembly.place` got, complete their ids up to the root, and look up `copy_of`.
  - *Plan:* as section 4 says. From `copy_of` follow `IdBook` pairs inwards, and look in the tables that `assembly.place` got, then in all others.
  - *By part:* record the frames and the result of each `assembly.place`. Give the key to the ids of the copied parts themselves.
- **Verdict:** the two members work. The plan's way to find the key gives wrong keys, and `rowsOf` as described can't tell a building's width from its depth. Both can be fixed.

## 1. Findings that change the plan

### F1. "Follow the pairs inwards and look in the tables of the run" gives wrong keys [run]
- **Example:** a group makes the keys from its input text and places copies. The root uses it twice, with the texts `p` and `q`.
  - Right: `p/m0 p/m1` and `q/m0 q/m1`. The plan's way gives `p/m0 p/m1` for both.
- **Cause:** both runs of the group have the same ids inside. Only the completed ids differ. After going inwards, nobody knows which run of the group was meant.
- "The table that `assembly.place` got then counts" doesn't help, as there are two such tables.

### F2. A pair of an id and a text can't say everything [run]
- **Example:** one table of places, used by two `assembly.place`. Before the second, an op changes `key` to `x/m0`. Both assemblies are outputs.
  - `copy_of` has the same ids in both, but the keys differ. By id and with the plan's way, the second output gets `m0 m1` instead of `x/m0 x/m1`.
- **Change:** the result has to be pairs of a *placement's* id and a text, not of the id in `copy_of`. The parts of two `assembly.place` always have different ids.

### F3. What to build instead: by part [run]
- When `assembly.place` has its result, new or from the cache, keep its frames, its result and the instance of the group. At the end of the run, complete the ids of the copied parts outwards, level by level, and keep those that are in an output.
- No search through tables, no pairs, no question of which table counts.
- **Random graphs** (nested groups, groups used again, keys changed on the way, copies of copies; empty and full cache), against the table of places as another output:

| Way | Runs with a wrong key, of 794 | Missing |
|---|---|---|
| By id | 620 | 0 |
| Plan | 688 | 0 |
| By part | **0** | 0 |

  3 of the 400 graphs were too large for the limits of a run, and are left out. The graphs change keys much more often than real ones, so the first two counts say that the ways are wrong, not how often. On small_site itself I ran by part only.
- It is exact because only `assembly.place` makes rows with `copy_of`, and no op takes a table out of an assembly again [read]. **If such an op is ever added** (for example to hang a bulb on a copied arm), its new rows have `copy_of` but ids that weren't recorded. Write that down in the plan.
- The prototype compares the op's name in the evaluator. The evaluator knows no op by name today, so use a flag in `OpDef` or a small hook [read].
- `row` needs no option at all. The column `key` is in the output [read].

### F4. `rowsOf` can't tell width from depth [run, read]
- The plan gives the path and "the name of the list's type". For `store` the result has 6 rows. **Five of them have the same type** (`text_number`, node `column.by_text`): width, depth, storeys, level ground, window spacing.
- For the camera `north_east`, pan and tilt look the same too. So the plan's own example, "the script sets the tilt", doesn't work without more.
- What tells them apart is the `attr.set` that the numbers are linked to. In small_site it names `width`, `depth`, `storeys`, `spacing`, `pan` and `tilt`. Two lists have no such node: level ground (node 20 goes to `column.compare`) and the gate's angle (72 goes to `column.math`).
- **Change:** also return the node's type, its `label` and the names of the columns that its values are written to. Leave the names empty if there are none. The label can be set by an author, but the site doesn't set it.
- `site.test.ts` must not take the path from `VALUES.tilts`, or the test hides this.

### F5. The key of a face isn't always the key in a list [run for the faces, inferred for `rowsOf`]
- Ops can change `key`. On the site with lamps renamed on the way, `copyRow` is `pl1`, and no list has that text. `rowsOf` then gives nothing.
- Rows made by `*.add` nodes (`corner.add`, `place_point` and others) have their key in an input of the node, not in a list. The plan's search misses them.
- A group used twice has its lists once, so a change of the row changes both. The guide has to say so.
- **Change:** say in the guide that an empty result is normal, and give `{path, field, …}`. The field that holds the key differs: `key` in points, `text` in `text_number`, `joint` in poses. Decide whether `*.add` nodes are searched.

### F6. A copy of a copy loses the inner row [run]
- Lamps `m0 m1` in an assembly that is copied to `yard` and `lot`: a click gives `copyRow` = `yard`, and nothing says `m0`. `copy_of` is overwritten by the outer copy.
- Section 2 promises "one of the two would be lost" only for a single member, but this case loses one with two members as well.
- By part could give both, as the inner `assembly.place` is recorded too. **Decide:** outermost only and say so in the guide, or a list of keys from the outside to the inside. A list can't be added to a text member later without a new member.

### F7. A change of only the keys isn't announced [run]
- The new texts are there after the update, in both blocks of a shared mesh. But the block counts as unchanged: same version, `changed` false (4 ops ran, 0 blocks changed).
- A script or a panel that keeps the text until the block changes shows the old key. **Change:** say it in the guide, or compare the texts too and notify without a new mesh.

### F8. Keep the texts by placement id, not by row number [read]
- `build_placed_mesh` drops placements that are there twice and gives no map back, so the numbers of the bodies and of the placements differ.
- A block that shows all outputs can have the same placement in two outputs. If their `key` differs, one has to win. The prototype takes the first output. Say it in the plan.

## 2. Claims of the plan

| Claim | Verdict | Evidence |
|---|---|---|
| A cache hit still has its inputs, so the tables are there | Survived | [read] `step_op`; [run] same keys with 0 ops run |
| `key` and `copy_of` are as in the table of section 3 | Survived | [run] 3 buildings, 2 gate posts, 2 leaves, 6 lamps and 4 masts have their keys; trees, shrubs, fence, drive and ground have none |
| The id in the output is that of the row outside of the group | Survived | [run] |
| Follow the pairs inwards, look in the run's tables | **Broke** | F1 |
| The table that `assembly.place` got counts | **Broke** | F1, F2 |
| Pairs of (id in `copy_of`, text) are enough | **Broke** | F2 |
| Results, hashes and statistics don't change | Survived | [run] hashes, ops, hits, steps and bytes in the random graphs |
| Texts must not be in the shared mesh | Survived | [run] two graphs share one mesh, and each block has its own keys |
| Only placements with a text take memory; trees take none | Survived | [run] 31 entries for 567 placements. An entry has 128 bytes, see section 4 |
| Existing graphs profit without an edit | Survived | [run] small_site unchanged |
| Works for bodies drawn as copies, and without an output name | Survived | [run] same texts both ways |
| An error in another output, undo, save and load | Survived | [run] masts fail, lamps keep their keys; undo gives the old keys; after loading, the first update gives them again |
| `copyRow` and `row` can both be there | Survived for by part | [inferred] own columns of parts are carried by `assembly.place` |
| A script can list the parameters of all nodes | Survived, with a detour | [run] section 3 |
| `rowsOf` gives rows a script can choose from | **Broke** | F4 |
| The search may find a fence point called `left` | Wrong example | [run] they are called `gate_left` and `gate_right` |
| `copy_of` from a feedback state | Not a problem for blocks | [read] `Generators` always runs with an empty state. Other hosts: no key if the `assembly.place` didn't run in this run |

Other cases:
- Switches (both sides), nested groups, frames from one group used in another, connectors of filtered posts: all three ways right [run].
- A `copy_of` that a user writes by hand: by part gives no key, the plan's way gives one by chance [run]. None is better.
- A group that runs for each row can't give an assembly out, and a body without a placement has no row [read].

## 3. forgedcc [run]
I ran a prototype of `rowsOf` in the built `forgedcc.node` on the fenced site.

- **Listing parameters works, but not through `meta` of the path.** `nodes[i].params` is a pointer, and its meta has no member names. `cdcc.apiCatalog(ctx)` has them: the struct `coredcc.GraphParams:<node type>`, members of kind `List`. 13 procedural node types have lists.
- Nodes by `nodes[i]`, groups by the member `group` of a `graph.group` node. Visit each graph once.
- **Paths:** `graphs["compound"].nodes[#2209828282849636].params.points[1]`. Ids in a document aren't the `#111` of the plan's example. Setting `.x` on such a path and undoing it works.
- Two graphs can have the same name. Compare the Ref and fall back to `graphs[i]`, as `elementPath` does for blocks.
- **Rows found by text:**

| Key | Rows | Of them wrong |
|---|---|---|
| `office`, `store`, `guard` | 6 each | 0 |
| `north_east`, `south_west` (the other two masts [read]) | 3 each | 0 |
| `left`, `right` | 2 each | 0. One is the direction of the leaf, which also comes for a click on the post |
| `l1`, `l6` (`l2` to `l5` [read]) | 1 each | 0 |
| `top`, for comparison | 14 | Generic keys such as `top`, `a`, `0` occur in many lists |

- **Time:** 17 to 53 ms for a search through 341 nodes with 58 lists, and 25 ms for the catalog, needed once.
- **Names:** the other members of a face are single words (`class`, `area`, `placement`), and members of several words elsewhere are in camelCase. `row` and `copyRow` fit. Risk: elsewhere "row" means a number, while here it is a text. `rowKey` and `copyRowKey` would be clearer.

## 4. Times and memory [run]
Medians of the evaluator's run with a full cache. Other sessions were building, so small differences mean nothing.

| Graph | Off | Plan | By part |
|---|---|---|---|
| 1 table, 10,000 copies | 0.02 ms | 6.5 | 4.9 |
| 300 copies, 380 tables on the way | 1.2 | 3.3 | 1.3 |
| 50 tables with 200 copies each | 0.3 | 5.8 | 4.5 |
| 5,000 copies, 380 tables on the way | 0.9 | 64 | 3.0 |

- **Fenced site:** no difference that can be measured. The gate opened: 7 to 9 ms with, 7 to 8 without. The first update: 177 to 190 with, 177 to 204 without. The part in `Generators::show` takes 0.01 to 0.02 ms.
- "Don't grow by more than can be measured" is false for 10,000 copies when nothing else runs: about 5 ms, on every update. It can be skipped if the content and the frames are the same as before. State a limit in the plan.
- **Memory:** 128 bytes for each placement with a text, so 1.3 MB for 10,000. Many parts share a text, so a number into a small list of texts would be smaller.

## 5. What the plan forgot
- `byteSize` of the block (`dcc/proc/generated_block.cc`) has to count the texts [read].
- Texts that become wrong: `docs/scripting-geometry.md` lines 274 (members) and 313 to 315, `docs/tasklist.md` line 68 in forgedcc, and the table of members in `docs/design/procedural-generated-block.md` in UberTopo [read].
- `GeneratedOutput` is made only in `generators.cc`. The other uses of `PlacedMesh` in forgedcc read geometry and need no change [read, by a search].
- Stage 1's proof needs the cases of F1 and F2 by name. A random test that never changes `key` between the table and the copy passes with the wrong way.

## 6. Not checked
- Pictures and `pickKey` in forgedcc with the new members: the prototype is only in UberTopo, and forgedcc builds its own copy. Faces were read through the datapath of the block, one face for each placement, not by rays.
- `row` and `copyRow` both filled for one face, in a run.
- Keys made inside a script node, other hosts than `Generators`, and the web build.
- Permanent test suites weren't run, as asked.
