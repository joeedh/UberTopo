# Pressure test: report parts that stand in each other

- **What was tested:** draft 1 of [the plan](../2026-12-29-parts-in-each-other.md), on 2026-12-29, by an agent that had only the plan and the code.
- **How:** reading the code, running the second prototype again, and three throwaway programs against the built test library. No test of the repository was run.
- **About the times:** other programs were running. The prototype took about three times as long as the plan says. So compare times within this file only. Units of work don't depend on the load.

## Verdict

The idea holds, and the comparison itself is reliable. Four things have to change before anything is built:

1. **The rule for rooms hides real mistakes,** one of them in the plan's own table.
2. **A lamp or mast on the road changes nothing in the answer.** The road is part of the ground, and every pole stands in the ground.
3. **The limits of work don't limit anything.** A forest of 3,600 trees would run for minutes.
4. **After an edit, the command as planned looks at the old site.** Nothing in the way a model calls it runs the graph first.

Most of the time also goes into two things that aren't needed, so the command can be much faster than planned.

## What broke

### 1. The rule for rooms hides real mistakes (serious)

The rule doesn't report a part that stands in a region stated to be empty, if none of its corners is outside the building.

| Input | Overlap | Corners outside | With the rule |
|---|---|---|---|
| The guard's hut moved into the office | ball of 3.5 m | 0 of 228 | Hidden |
| The guard's hut moved into the store | 3.5 m | 0 of 228 | Hidden |
| The arm of lamp `l6` in the office | 0.12 m | 0 of 36 | Hidden |
| A building inside a hall | 6 m | 0 | Hidden |
| A beam from one wing of an L-shaped building to the other, through both walls and the open air between | 0.2 m | 0 of 36 | Hidden |
| A column from floor to ceiling, which may be meant | 0.6 m | 0 (all on the boundary) | Hidden |
| A chair that reaches 0.5 mm into the floor, which is less than the tolerance | 0.5 m | 18 of 36 | Reported |
| A picture flat against the inside of a wall, in 260 turned buildings | the whole picture | rounding decides | Reported in 186, hidden in 74 |

- **The first two are real inputs.** The hut has `level = false`, so moving it into another building isn't an error. The graph runs, and nothing else says it.
- **The third contradicts the plan.** Its table lists "buildings / arms 0.120 m". The prototype that made the table didn't apply the rule. With the rule, that line is gone.
- **The planned addition doesn't help.** Reporting a part that overlaps two regions finds a part in the wall between two rooms, but none of the rows above.
- **The rule needs a tolerance,** as the last two rows show. Exact windings of corners that lie on a wall depend on rounding.
- **"Stated empty" is also the default.** `body.finish` makes an empty body if `inside` isn't given (`shape_ops.cc`; `procedural-barriers.md` says so too). A concrete block whose author forgot `inside = solid` would swallow every part inside it without a word.

**Recommendation: drop the rule, and mark instead of hiding.** The plan already says that the command doesn't decide what is a mistake. So it should list a part in a room too, and count it, for example `"insideRoom": 1` in the group. An error in the mark does no harm. An error in the rule loses a finding. It is also less code.

### 2. A lamp or a mast on the road is invisible (serious)

The road is cut into the ground and is part of the same body. All poles and masts already stand in the ground.

| Group | Clean site | Lamp `l6` on the road | Mast on the road |
|---|---|---|---|
| ground / poles | 6 of 6, 0.135 m | 6 of 6, 0.135 m | 6 of 6, 0.135 m |
| ground / masts | 4 of 4, 0.232 m | 4 of 4, 0.232 m | 4 of 4, 0.232 m |
| Number of groups | 9 | 9 | 9 |

- "Each mistake that was tried adds one or two" is right for the mistakes that were tried. This one adds none.
- A lamp in the drive is found only because the drive is a body of its own.
- `leaveOut: ground`, which is the plan's own example, removes even the chance to see it.

**Recommendation: split the groups with the ground by the material of the face that the part goes through.** The material tells right from wrong here. On a site with both mistakes, the material under each part was:

- 5 poles and 3 masts on `grass`, and the lamp and the mast that were moved on `asphalt`
- all 419 trees on `grass`

The group "poles in the ground, asphalt: 1 of 6" would be new and clear. If that is too much for the first version, the plan and the command's text have to say that the road isn't checked.

### 3. The limits of work don't limit (serious)

The plan takes 100,000,000 units a call, "then 200,000 a pair", and gives each pair at most 200,000 from the start. So nothing changes when the 100,000,000 are used up. No total is left.

Trees of the fenced site, placed closer together:

| Trees | Distance | Pairs of boxes | Units in all | Time for all pairs |
|---|---|---|---|---|
| 400 | 3 m | 2,766 | 35 million | 7 s |
| 3,600 | 3 m | 26,642 | 338 million | 72 s |
| 400 | 1.5 m | 10,263 | 147 million | 31 s |
| 3,600 | 1.5 m | 107,431 | 1,644 million | 331 s |
| 3,600 | 0.8 m | 353,459 | 6,041 million | 1,333 s |

- Only the first row was compared in full. The others ran for 25 s, and the rest is calculated from that.
- **No pair used more than 50,000 units,** and none was undecided. So a limit of 200,000 a pair never applies.
- **A long fence is similar but milder.** It is one body with one post for each 2.5 m: 1.3 s for 400 panels, 5.5 s for 1,600, and 24.5 s for 6,400. The last two are calculated from 200 posts.
- **Memory isn't a problem.** 3,600 placed trees take an estimated 54 MB, even if all are kept.

**Recommendation:**

- Stop at a total and count the pairs that weren't compared, for each group. Don't only make the limit for a pair smaller.
- Share the total among the groups, or compare some pairs of each group first. Otherwise a forest uses it up before the lamps are looked at.
- State the limit in units, and choose it so that a call takes a few seconds.

### 4. After an edit, the answer is about the old site (serious)

- The plan says "the command doesn't run the graph". A stale block still shows its old output, and the plan only names it in `notes`.
- In forgedcc, the tool `command_run` doesn't update generated blocks (`methods/commands.ts`). Only the summary, rendering and some script functions call `updateGenerated`.
- So the normal steps, "change the table, then call the command", compare the site from before the change. After opening a file every block is `NotRun`, and nothing is compared.
- A short, clean answer with a note at its end is easily read as "no problem".

This follows from reading the code. It wasn't run.

**Recommendation:** forgedcc updates the blocks before it runs this command, as part of stage 4. The command itself doesn't compare a block that is `Stale`, and has a member of its own for blocks that weren't compared, before the groups. The plan has to say which of the two it does for stale blocks. Now it doesn't.

### 5. Names of tables can't simply go into GeneratedRowKeys by id (medium)

- **Single bodies all have the null id.** `add_bodies` gives a body that is an output itself no id. In a block that shows two such outputs, both would get the name of the first one.
- **An existing test would fail.** `test_dcc_proc_generated_row_keys.cc` checks that rows without keys give no `row_keys` at all, and at its end that `size()` is the number of parts with a key. With names, every part has an entry.
- **Rows of wires are skipped there** on purpose, which is right for this use too.

**Recommendation:** keep the names in a small list of their own beside the mesh. One entry for each placement in the order of `PlacedMesh::placements` would be simplest, but blocks can share a mesh and the bodies are thinned out while it is built. So use the same key that `build_placed_mesh` uses to find duplicates (id, body and matrix), or have it report which bodies it kept.

### 6. The reason for the slow ground is another one, and it can be avoided (good news)

The plan says that splitting the ground into triangles again and making its solid takes 1.0 s.

| Step, for the ground | Time |
|---|---|
| Splitting into triangles | 24 ms |
| `solid_of_regions` | under 1 ms |
| `surface_of_solid` | 1,500 ms |

- `surface_of_solid` measures how far each triangle is from the curved surface (`face_gap`). Overlap never uses that number.
- Listing the sides without it took 0.01 ms, and gave the same sides.

The comparison also spends nearly everything on measuring how wide the overlap is, not on finding it:

| Units for measuring, a pair | Time for all 847 pairs | Widest ball, compared with the first row |
|---|---|---|
| 20,000, as in the prototype | 4,289 ms | |
| 5,000 | 1,824 ms | the same on average, at worst 12% smaller |
| 1,000 | 1,213 ms | the same on average, at worst 12% smaller |
| None, only yes or no | 137 ms | not usable |

**Recommendation:** skip `face_gap`, and use 1,000 units for measuring. That would take the site from about 5.9 s to about 1.3 s on the same loaded computer. A forest gets faster by the same change, but it still needs a real limit.

### 7. "The same answer in any order of the parts" is false for the numbers (small)

- With the two parts of each pair swapped, 623 of 847 answers differed. The width changed by up to 0.3 mm. No answer changed between yes and no.
- With a limit on the total, the order would also decide which pairs are compared.

**Recommendation:** put the parts and pairs into a fixed order first, for example by the name of the object, table, key and id. Then stage 2 can prove it.

### 8. The answer hides the news (medium)

- **Size:** about 8.5 KB for the clean site, an estimate with short names of members. It has 56 pairs, and all of them are meant.
- **Order:** the widest come first. On the clean site these are ground / trees (0.41 m), drive / ground (0.34 m) and trees / trees (0.33 m). The mistakes in the plan have 0.04 to 0.23 m, so they come after them.
- **Width says little about how bad it is.** It is limited by the thinner part, so a building on the fence gives 0.04 m.

**Recommendation:**

- Give each group in one line with its counts, and at most 3 pairs. More on request, with an input for the number.
- Put the groups first in which only a few parts of a table overlap (1 of 6), and those where all do (95 of 95) last.

### 9. leaveOut and allowed can hide a mistake (medium)

- They go by the name of a table alone. `fence` and `fence posts` are then allowed between two different compounds too, for example where one compound's fence runs through the other's posts.
- `allowed: ground, poles` hides the lamp on the road. `allowed: buildings, buildings` hides the hut in the office.
- The plan neither compares nor lists such pairs, so the answer doesn't show that something was left out. A misspelled name has no effect, and nobody is told.

**Recommendation:**

- Compare allowed pairs all the same, and give their number in one line. Only `leaveOut` saves time.
- Let `allowed` apply only within one object, unless the caller names the objects.
- Refuse a name that no table has, and list the names that there are.

## Inputs that the plan says nothing about

- **Bodies that enclose nothing,** such as a fence that is a single sheet (`procedural-barriers.md`). They have no solid and would be left out silently. `notes` has to count them by table. All 23 bodies of the fenced site are closed, so the prototype couldn't show this.
- **Buildings with open windows.** Walls are single faces, and "an open window leads into a room" (PD-004). Such a building may enclose nothing, and then it isn't compared at all. This follows from the text and wasn't tried.
- **Wires.** A wire through a building isn't found. `notes` should say how many weren't compared.
- **Two objects that show the same block, or two blocks that show the same output.** "Counts once, as in the picture" is only defined inside one block. If it goes by id, body and place in the world, an object that was copied and left in the same place is hidden. If it doesn't, two blocks that show the same output list all their parts. I recommend one line in `notes`: these two objects show the same parts in the same place.

## What survived

- **The groups of the clean site and of the mistakes in the plan.** I got the same groups, counts and widths. The one exception is the arm in the office, once the rule for rooms is applied.
- **9 groups on the clean site.** 17 other sites from `site_plans.h` gave 9 or 10, so the stop rule of 12 is fine. The tenth is fence / ground on steeper or turned ground (0.03 to 0.04 m). That is a true overlap that the plan doesn't mention.
- **No pair was undecided** on any site.
- **`filled_solid` finds nothing solid in the buildings,** so taking everything that is enclosed is right. A mast in the office is found (0.232 m).
- **A mirrored placement** gives the same width as the unmirrored one (0.2382 m for a tree in the ground). `place_solid` handles mirroring and sizes.
- **Keeping the name of a table doesn't change meshes, hashes or kept texts,** as far as the code shows. `build_placed_mesh` takes only id, body and matrix into its search for duplicates, and the key of a mesh comes from the results. The names of outputs are part of the graph's text, so renaming one gives a new run.
- **Only generated parts in the first version** is a fair limit, if `notes` says so. `ubertopo.complex.overlaps` covers the ordinary objects among each other.

## Would something simpler do?

- **Extending `ubertopo.complex.overlaps` wouldn't.** It answers with objects, and a generated object has hundreds of parts.
- **A simpler first version is possible and better:** no rule for rooms, short groups, no measuring beyond 1,000 units, and only `objects`, `leaveOut` and `tolerance` as inputs. `allowed` can wait until somebody misses it.
- **What is out of scope doesn't make it useless.** Of the mistakes in `procedural-sites.md`, "What isn't reported", it finds the building on the fence and the lamp in the drive or a building. It can't find a missing gate post, a gap, or grass between the road and the drive, and the table there has to go on saying so.

## Recommended changes, in order

1. Replace the rule for rooms by a mark on the group.
2. Split groups with the ground by material, or state that the road isn't checked.
3. A real total limit, shared among the groups, with the number of pairs that weren't compared.
4. Update the blocks before the command in forgedcc. Don't compare stale blocks, and say so first.
5. Skip `face_gap`, and measure with 1,000 units.
6. Keep names of tables apart from `GeneratedRowKeys`, and not by id alone.
7. Shorter groups, the unusual ones first.
8. Count allowed pairs, and refuse unknown names.
9. A fixed order of parts and pairs.
10. State the stop rule in units of work. Its 5 s already failed here, at 7.5 s in total, only because of other programs.

## Not tested

- The command itself, blocks and objects with matrices in a document. Nothing of it is built, so those points come from reading.
- A building that is moved so that it cuts through another one's wall: the graph refused the site that I tried, because the level places clash.
- A scene with tables of thousands of different bodies. The forests used 9 different trees.
