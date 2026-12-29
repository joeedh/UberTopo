# Report parts that stand in each other

- **Status:** draft 1 (2026-12-29), with a prototype. Not pressure-tested, not approved, and nothing is built.
- **Asked for by** the [outcome of plan 9](2026-12-28-small-site-outcome.md#what-is-open): a building on the fence or a lamp in the drive is only seen in a picture.
- The owner said yes to drafting it on 2026-12-29.

## In short

- A new command, `ubertopo.generated.overlaps`, lists the parts of generated objects that stand in each other. A person, a script or a model calls it after a change, as they already do with `ubertopo.complex.overlaps` for ordinary objects.
- It changes nothing and reports no error, so no block becomes empty because of it.
- The answer has one entry for each pair of tables, such as "lamp poles in the drive: 1 of 6", with the keys, the place and the depth of the worst ones.
- **It doesn't decide what is a mistake.** Posts stand in the fence on purpose, and the list says so too: "95 of 95". The site without mistakes gives 9 entries. Each mistake that was tried adds one or two.

## For the owner

1. **May the list have the overlaps that are meant, too?** I recommend yes. The alternative is that each graph states which tables may touch. That needs new nodes and a change of every graph, and a forgotten statement looks like a mistake. A caller who knows the site can leave out pairs of tables by name.
2. **Only generated parts in the first version?** I recommend yes. A chair that somebody placed in a generated building isn't compared then. It can be added later without changing what the command answers now.

## What the prototype showed

[prototype.cc.txt](2026-12-29-parts-in-each-other/prototype.cc.txt) and [prototype-rooms.cc.txt](2026-12-29-parts-in-each-other/prototype-rooms.cc.txt) compare all 567 placed bodies of the fenced site with `topo::overlap`. Tolerance 1 mm, at most 200,000 units of work a pair. One run each, on a computer that wasn't otherwise measured for load.

**The site without a mistake,** 847 pairs whose boxes meet:

| Pair of tables | Overlap | Widest ball |
|---|---|---|
| fence / fence posts | 95 of 95 | 0.047 m |
| ground / fence posts, gate posts, masts, poles, shrubs, trees | all of 95, 2, 4, 6, 19, 419 | 0.07 to 0.41 m |
| drive / ground | 1 of 1 | 0.344 m |
| trees / trees | 3 of 146 | 0.326 m |

- That is 9 pairs of tables with an overlap: 7 with the ground, 2 without it.
- Parts that are attached to each other (arm and pole, camera, pan unit and mast) only touch, so they aren't listed.
- No pair was undecided.

**With a mistake:**

| Mistake | What is added |
|---|---|
| Lamp `l6` in the drive | drive / poles, 0.135 m |
| Lamp `l6` in the office | buildings / poles 0.135 m, buildings / arms 0.120 m |
| The office on the fence | buildings / fence posts, 5 posts, 0.074 m; buildings / fence 0.040 m |
| A mast in the drive | drive / masts, 0.232 m |
| Two lamps in one place | poles / poles 0.135 m, arms / arms 0.120 m |

**Times:**

- Splitting the ground into triangles again and making its solid: about 1.0 s. The other 22 bodies need 2 ms together.
- Comparing all pairs: 1.3 to 1.6 s. The ground's pairs are about 1.2 s of that, and the fence with its posts 0.1 s.
- So the whole site takes 2.5 s, and about 0.2 s if the ground is left out.
- One measurement ran three times slower, probably because other programs were running.

## The command

`ubertopo.generated.overlaps`, in `dcc/proc/`. Read-only and without undo, as `ubertopo.complex.overlaps` is.

**What is compared:**

- All parts of all objects in the scene that show a generated block, hidden objects too, each placed by its object's matrix. Parts of one block are compared with each other.
- A part that two outputs hold in the same place counts once, as in the picture.
- Wires have no volume and are left out.
- A block that is `Failed`, `Stale` or `NotRun` is named in `notes`. The command doesn't run the graph.

**Inputs:**

- `objects`: only pairs with a part of one of these. Empty: all.
- `leaveOut`: names of tables that aren't compared at all, such as `ground`.
- `allowed`: pairs of names of tables that may stand in each other, such as `fence` and `fence posts`. They are neither compared nor listed.
- `tolerance`: 1 mm unless given.

**Outputs:**

- `groups`, the widest first. Each has the object and the name of the table on both sides, how many pairs overlap, how many parts of each side do and how many it has, and the widest ball.
- In each group `worst`: at most 10 pairs, with `rowKey` and `copyRowKey` of both parts, the point and the width of the ball.
- `undecidedCount` with their groups, and `notes`.

**Name of a table:** the table's name in an assembly, and the name of the output for a single body or a table that is an output itself.

- `shape::add_bodies` knows the name while it reads the tables, but `PlacedBody` doesn't keep it. It gets a member `table` beside `row_key`.
- The names are kept beside the keys, in `GeneratedRowKeys`, by the id of the placement. They don't go into the mesh or its hash.

## Rooms

- `filled_solid` finds nothing solid in a building, because its rooms are stated to be empty and its walls are single faces. So the command takes everything that a body encloses as solid.
- **But something may stand in a room.** The rule: a part isn't reported if the region that it stands in is stated to be empty, and no corner of the part is outside the building.
- Tried: a pole through the office's roof and floor has 66 of 132 corners outside, and is reported. A camera hung in the room has none, and isn't.
- **Not found:** a part that stands in a wall between two rooms. The rule for that is to report a part that overlaps two regions of one body. This wasn't tried.

## Limits of time

- The same limits as `ubertopo.complex.overlaps`: work of 100,000,000 units a call, then 200,000 a pair, and pairs that were given up are counted.
- A pair gets at most 200,000 units from the start, and fewer for measuring, because a site has hundreds of pairs.
- A forest in which every crown touches others isn't measured yet. The limit has to hold for it.

## Stages

1. **Names of tables** in `PlacedBody` and `GeneratedRowKeys`. Has to prove: the mesh, its hash and all kept texts stay the same.
2. **The comparison** in `shape/` or `topo/`, without coredcc: parts in, groups out, with the rule for rooms. Has to prove: the tables above, and the same answer in any order of the parts.
3. **The command** and its text for the catalog. Has to prove: several blocks, moved objects, failed and stale blocks, and the limit of work with a dense forest.
4. **forgedcc:** the pin, a test on the fenced site, and a line in `docs/headless.md` and in the instructions for models. The table "What isn't reported" in [procedural-sites.md](../design/procedural-sites.md) changes.

**Stop rule:** if the fenced site takes over 5 s in a release build, or the clean site gives over 12 groups, stop and ask the owner.

## What isn't in it

- Nothing runs by itself after an edit. A host can call the command.
- Gaps, such as grass between the road and the drive, and a gate with one leaf.
- Which part has to move, and how far.
