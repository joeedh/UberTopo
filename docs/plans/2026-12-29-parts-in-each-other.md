# Report parts that stand in each other

- **Status:** draft 2 (2026-12-29), after a [pressure test](2026-12-29-parts-in-each-other/pressure-test.md) with prototypes. **Approved** with both recommendations on 2026-12-29 ([PD-046](../procedural-decisions.md)). **All four stages are built:** the names of tables and the comparison ([outcome](2026-12-29-parts-in-each-other/stages-1-2.md)), and the command ([outcome](2026-12-29-parts-in-each-other/stage-3-command.md)). Stage 4 is in forgedcc ([outcome](2026-12-29-parts-in-each-other/stage-4-forgedcc.md)).
- **Asked for by** the [outcome of plan 9](2026-12-28-small-site-outcome.md#what-is-open): a building on the fence or a lamp in the drive is only seen in a picture.
- The owner said yes to drafting it on 2026-12-29.

## In short

- A new command, `ubertopo.generated.overlaps`, lists the parts of generated objects that stand in each other. A person, a script or a model calls it after a change, as they already do with `ubertopo.complex.overlaps` for ordinary objects.
- It changes nothing and reports no error, so no block becomes empty because of it.
- The answer has one entry for each pair of tables and the material that the parts go through, such as "poles in the ground, asphalt: 1 of 6", with the keys and the place.
- **It doesn't decide what is a mistake.** Posts stand in the fence on purpose, and the list says so too: "95 of 95". The site without mistakes gives 9 entries. Each mistake that was tried adds one to three.

## For the owner

1. **May the list have the overlaps that are meant, too?** I recommend yes. The alternative is that each graph states which tables may touch. That needs new nodes and a change of every graph, and a forgotten statement looks like a mistake. Entries in which only a few parts of a table overlap come first, so that mistakes are near the top.
2. **Only generated parts in the first version?** I recommend yes. A chair that somebody placed in a generated building isn't compared then. It can be added later without changing what the command answers now.

## What the prototypes showed

They compare all 567 placed bodies of the fenced site with `topo::overlap`, at a tolerance of 1 mm. Draft 2 rests on the third one, [prototype-materials.cc.txt](2026-12-29-parts-in-each-other/prototype-materials.cc.txt).

**The site without a mistake,** 847 pairs whose boxes meet, none undecided:

| Pair of tables | Overlap | Goes through | Widest ball |
|---|---|---|---|
| fence / fence posts | 95 of 95 | fence | 0.047 m |
| fence posts, gate posts, masts, poles, shrubs, trees / ground | all of 95, 2, 4, 6, 19, 419 | grass | 0.07 to 0.41 m |
| drive / ground | 1 of 1 | bank and grass | 0.30 m |
| trees / trees | 3 pairs | leaves | 0.326 m |

- 17 other correct sites gave 9 or 10 pairs of tables. The tenth is the fence in steeper ground.
- Parts that are attached to each other, such as an arm and its pole, only touch, so they aren't listed.

**With a mistake:**

| Mistake | What is added |
|---|---|
| Lamp `l6` in the drive | drive / poles |
| Lamp `l6` in the office | buildings / poles, through concrete; buildings / arms, wholly inside |
| The office on the fence | buildings / fence posts, 5 posts in two entries (concrete; brick and concrete); buildings / fence |
| A mast in the drive | drive / masts |
| Two lamps in one place | poles / poles, arms / arms |
| Lamp `l6` and a mast on the road | ground / poles through asphalt, 1; ground / masts through asphalt, 1 |

- The road is a part of the ground's body. So the last row is only seen because of the material: without it, "6 of 6 poles in the ground" stays the same.

**Times** (one run each, while other programs were running):

- Making the solids of all 23 bodies: 14 ms. It was 1.0 s in draft 1, nearly all for a number that this command doesn't need (`face_gap` in `surface_of_solid`).
- Placing: 0.05 s. Comparing: about 0.6 s and 4.7 million units of work, with 1,000 units to measure a pair.
- Finding the materials took 2 s, because the prototype looks at every triangle of the ground for each pair. The search tree of the solid is there for that, and stage 2 has to prove that it helps.

## The command

`ubertopo.generated.overlaps`, in `dcc/proc/`. Read-only and without undo, as `ubertopo.complex.overlaps` is.

**What is compared:**

- All parts of all objects in the scene that show a generated block, hidden objects too, each placed by its object's matrix. Parts of one block are compared with each other.
- Everything that a body encloses counts as solid. `filled_solid` finds nothing solid in a building, because its rooms are stated to be empty and its walls are single faces.
- A part that two outputs of one block hold in the same place counts once, as in the picture. If two objects show the same parts in the same place, `notes` says so in one line, and those parts aren't compared with themselves.
- **Only blocks that are up to date.** The command doesn't run the graph. A block that is `Stale`, `Failed` or `NotRun` isn't compared.

**Inputs:**

- `objects`: only pairs with a part of one of these. Empty: all.
- `leaveOut`: names of tables that aren't compared at all. A name that no table has is refused, and the message lists the names that there are.
- `tolerance`: 1 mm unless given.
- `pairsPerGroup`: how many pairs an entry names, 3 unless given.

**Outputs, in this order:**

- `notCompared`: the blocks that weren't compared, and why. It comes first, so that nobody reads an empty list as "no problem".
- `groups`. Each has:
  - the object and the name of the table on both sides, and the materials of the faces that are crossed on each side
  - how many pairs overlap, how many parts of each side do and how many it has, and the widest ball
  - `inside`: how many parts overlap the other body without crossing any of its faces. They stand wholly inside, such as a camera in a room
  - a few pairs, with `rowKey` and `copyRowKey` of both parts and a point in both
- **Order of the groups:** those in which the smallest share of a table's parts overlaps come first (1 of 6), and those with all parts last (95 of 95). If both tables have only one part, the group comes last.
- `undecided` and `skipped`: how many pairs of which tables were given up, or not compared because the limit of work was reached.
- `notes`: by table, how many parts enclose nothing and so weren't compared, such as a fence that is a single sheet or a building with an open window, and how many wires. Also what was left out by `leaveOut`.

**Name of a table:** the table's name in an assembly, and the name of the output for a single body or a table that is an output itself.

- `shape::add_bodies` knows the name while it reads the tables, but `PlacedBody` doesn't keep it. It gets a member `table` beside `row_key`.
- The names are kept in a list of their own beside the mesh, found by id, body and matrix, as `build_placed_mesh` finds duplicates. The id alone isn't enough, because all single bodies have the null id.

## Limits of work

- **One total for a call: 15 million units,** which should be about 4 s at most. The site needs 4.7 million. When it is used up, the rest is counted in `skipped`.
  - Draft 2 had 30 million here, but that took about 7 s when stage 2 measured it.
- **The pairs of tables take turns,** so a dense forest can't use up everything before the lamps are looked at.
- Without this, 3,600 trees at a distance of 1.5 m would take over 5 minutes (calculated from the first 25 s).
- Parts and pairs are sorted first by object, table, key and id. So the same document gives the same answer, also when the limit is reached.

## Stages

1. **Names of tables** in `PlacedBody` and in a list beside the mesh. Has to prove: the mesh, its hash and all kept texts stay the same, and two single bodies keep their own names.
2. **The comparison,** without coredcc: parts in, groups out. Has to prove: the tables above, a part wholly inside, the same answer after the parts are mixed, and the limit with 3,600 trees while lamps are still found.
3. **The command** and its text for the catalog. Has to prove: several blocks, moved objects, two objects with one block, and stale and failed blocks.
4. **forgedcc:** the pin; `command_run` and scripts bring the blocks up to date before this command; a test on the fenced site; a line in `docs/headless.md` and in the instructions for models. The table "What isn't reported" in [procedural-sites.md](../design/procedural-sites.md) changes.

**Stop rule:** if the fenced site needs over 10 million units, or finding the materials takes longer than the comparison, or a correct site gives over 12 groups, stop and ask the owner.

## What isn't in it

- Nothing runs by itself after an edit. A host can call the command.
- **Mistakes that it can't find:** a missing gate post, a gap, grass between the road and the drive.
- A list of overlaps that are allowed. The pressure test showed that names of tables alone hide real mistakes, such as the lamp on the road.
- Which part has to move, and how far.

## What the pressure test changed

| What broke in draft 1 | Now |
|---|---|
| A rule left out parts that stand in a room. It also hid the guard's hut moved into the office, and the arm of the lamp in the office | Nothing is left out. `inside` marks such parts |
| A lamp or mast on the road changed nothing in the answer | Groups are split by the material that is crossed. Tried in the third prototype |
| The limits of work never applied | One total, and the pairs of tables take turns |
| After an edit the command would compare the old site | Old blocks aren't compared, and forgedcc updates them first |
| Names of tables by the placement's id collide for single bodies | A list of their own, by id, body and matrix |
| `allowed` could hide mistakes | Removed |
| The widest overlaps came first, and those are meant | The smallest share comes first |
| The slow second for the ground was explained wrongly | It is an unneeded measurement, which is skipped |

**What survived:** the comparison itself, on 18 correct sites and with the mistakes that were run again; no undecided pairs; mirrored parts; and comparing only generated parts in the first version.

**Not tested when draft 2 was written:** the command in a document, objects with their own matrices, and shared blocks, because none of that is built. Nor taking turns, or a building with an open window.
