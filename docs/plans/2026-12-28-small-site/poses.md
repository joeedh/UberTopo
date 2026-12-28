# A pose for each copy of an assembly (PD-042)

- **For:** stage 3 (`place.joint`) and stage 4 (`assembly.place`) of plan 9.
- **Part of** [plan 9](../2026-12-28-small-site.md). A second agent [tried to break this design](#9-what-the-check-found), and it held.
- **State:** built in [stage 3](../2026-12-28-small-site-outcome/stage-3-joints.md) and [stage 4](../2026-12-28-small-site-outcome/stage-4-copies.md). How to use it: [procedural-assembly-copies.md](../../design/procedural-assembly-copies.md). Before that a prototype of the whole design ran. Claims are marked [run] in it, [read] in the source, [assumed] neither.

## 1. The design

- **A joint gets a name,** from the input `name` of `place.joint`, or the column `names` with one for each row. It goes into a fifth column, `mate_name`.
- **The table of frames has a column for each value,** with a number for each copy.
- **`assembly.place` gets a list** that says which joint reads which column.

```
place.joint(…, least, leasts, most, mosts, name, names; type) → items
assembly.place(parts, frames, before; poses) → parts
```

An entry of `poses` has the list type `pose`. The joint's value is number × `times` + `plus`:

| Field | Type | Meaning |
|---|---|---|
| `joint` | string, the key | The name that `place.joint` gave |
| `column` | string | The column of `frames` with the values, ints or floats. Empty: the column with the joint's name |
| `times` | float, 1 if not given | The number is multiplied by it. −1 turns the other way, 110 makes degrees from 0 to 1 |
| `plus` | float, 0 if not given | Added after that. With `times` −90 and `plus` 90, a barrier has 90 degrees at 0 and 0 degrees at 1 |

`before` takes entries from `pose.add`, as in other ops with a list.

### Example: 12 masts with pan and tilt

The part that is new. Nodes 3 and 6 do for `tilt` what 4 and 5 do for `pan`. Nodes 7 to 35 make one mast with its arm, camera and lamp. Their two `place.joint` nodes have `name` = `"pan"` and `"tilt"`. [run]

```
  node 1 place.points
    before = none
  node 2 attr.get
    param name "key"
    items = 1 items
  node 4 column.by_text
    keys = 2 values
    before = none
  node 5 attr.set
    param name "pan"
    items = 1 items
    values = 4 values
  node 36 assembly.place
    parts = 35 parts
    frames = 6 items
    before = none
```

And its values, shortened:

```
list d1/4.numbers text_number 12 text number
  row "m0" -140
  row "m1" -115
list d1/36.poses pose 2 joint column times
  row "pan" "" 1
  row "tilt" "" 1
```

### The other two cases

- **Five gates with two leaves,** which open by the same amount in opposite directions: one column `open`, and the entries `"left" "open" 1` and `"right" "open" -1`. The right leaf's limits are −110 and 0. [run]

- **One copy keeps the original's value:** its row has the original's number. That copy is then equal to a copy without a pose, to the last bit [run]. In a large table, `select` can put the number in [read].

## 2. What else was considered

| Way | For | Against |
|---|---|---|
| **A. Columns of the frames and a list** (chosen) | One node. The values stand beside the copy's place. A wrong name is an error. The pose comes before the copy is moved, so its bits are those of an original made that way | Names have to be given |
| B. A second op that changes the joints of written-out copies | It could also change one assembly without copying it | One more node. It finds the copy of a row by `copy_of`, which leads only to the last copying. The frames were rounded once by then, so they are near and not equal. It can still be added later |
| C. A group that runs for each row and makes the pose | No new input | Only cells leave such a run, and no assembly (decision 2). It would need `merge` |
| D. No list: a column with a joint's name sets it | Shorter | A typing error does nothing and says nothing |
| E. Place 12 masts, then attach 12 cameras | Works today | Not with a finished assembly |

**Naming by table and row key** was rejected: not all rows have a key, and rows from `place.connectors` can share one.

**Without `times` and `plus`,** a gate or a barrier needs several more nodes. The list can't get the fields later (PD-017). The prototype ran without `plus`.

## 3. The rules

**Names**
- Several joints can have one name. All of them get the value, and each checks its own limits. [run]
- To set two of them apart, give them different names, with `names` if they are rows of one table.
- A name that no joint has is an error that lists the names, unless a table with joint columns has no rows: its names aren't known, and nobody made a typing error. So is a missing column. Both are also found if there are no frames. [run]
- An empty name is allowed. Such a joint keeps its value.

**What moves**
- The part, and everything below it in all tables: attached parts, and parts that were only placed on a connector (`connector_of`). The order of the tables doesn't matter. [run]
- Loops and missing connectors are looked for only if there is an entry. A loop is then an error also in parts that no entry names. [read]
- Joints further down keep their values, or get those of their own entries. [run]
- Parts that don't hang below a changed joint keep their bits. [run]

**The arithmetic**
- One function calculates the frame of an attached part, for `place.joint` and `assembly.place`. It gives the same bits as `place.mate` [run], which stage 3 should move to it too.
- The poses are calculated in the space of the original. The frame of the copy comes last. So mirrored copies need no rule of their own: the motion is mirrored with the copy. [run]
- **A copy equals the copy of an original that was made with those values, to the last bit** [run]. This holds if the parts stand where `place.mate` and `place.joint` put them.
- If something moved the parts afterwards (`place.move`, or `place.turn` for a placed part), the difference to the connector is kept and moves with the part. The result is then near: at most 5e-13 m at distances of about 1,000 m [run].
- After `place.offset` of an attached part, the shift turns with the parent. An original made with the other value would keep its direction in the world. [run]
- Whole quarter turns are exact, because `place.joint` takes them out before it asks for sine and cosine. 90 and 450 degrees give the same bits. [run]

**Ids and other columns**
- Ids, draw keys and refs don't depend on the pose. [run]
- `mate_value` of each copy has its own value, so `read_assembly` finds no fault. [run]
- Wires and joined bodies are calculated from frames. In the assembly they keep the original's pose.
  - A joined body can be made after `assembly.place`, with `body.realize`.
  - **Corrected in stage 4:** a wire can't, because no op gives a table back out of an assembly. The [guide](../../design/procedural-assembly-copies.md#wires-cables-and-joined-bodies) has the way round.

**Copies of copies**
- The names stay. An entry in the second copying sets all joints of that name in one copy, so 3 cameras on each of 2 compounds then look the same way. To give each its own direction, set it in the first copying. [run]
- They are near an original made with the values, and not equal: 1.4e-14 m [run].

## 4. The errors

These are the texts as built. The start of each message is `assembly.place:`, and the run adds the node. Two more are `entry 0 of the poses has no name of a joint`, which a document shows as soon as an entry is added, and `frames has the column "scale", but an assembly can't change its size; take the column out with attr.remove`.

**Rounding at a limit:** a value that is beyond a limit by at most 1e-9 (degrees or metres) becomes the limit. 100 × 1.1 is slightly more than 110, and a gate that is fully open would be refused.

| Case | Message |
|---|---|
| Beyond a limit | `row 4 (id …): in the copy "m4" the joint "pan" has the value 181, but -180 to 180 degrees are allowed; the joint is that of row 0 (id …) of "arms"`. The words `in the copy "m4"` are there only if the frames have a text column `key` |
| No such joint | `the assembly has no joint "pam"; it has "tilt", "pan"`, and `; joints without a name: 2 (the input name of place.joint gives one)` if there are such |
| No joint has a name | `the assembly has no joint "pan"; none of its joints has a name` |
| No such column | `frames has no column "tilt"; it has …` |
| Column of another type | `the column "part" has values of the type string, not int or float` |
| Parent not in the assembly, but its joint is named | `row 0 (id …) of "arms" has the joint "pan", but the part it is attached to isn't in the assembly; add that table with assembly.add` |
| Connector gone from a part that has to move | `row 0 (id …) of "cameras" has to move with a joint, but the prototype of the part it stands on has no connector "axle"`. Or `its prototype`, if the part's own connector is gone |
| Loop | `row 0 (id …) of "arms" stands on itself, by way of the parts that it stands on`, or `is attached to itself` |
| One joint in two entries | `entries 0 and 1 have the key "pan"` |
| Second column of frames in a table | `the table "masts" has a second column of frames, "to_frame", which would stay where it is; take it out with attr.remove` |

- A value can't be missing or NaN, because no column can hold that [read]. An overflow by `times` is beyond the limit [run].
- A part whose parent isn't in the assembly is no error if no entry names its joint. It stays, and the joints below it can move. [run]

## 5. What was run

The program is `test_proc_pose.cc` (preset clang-cl-rel). Each assembly had 2 to 7 tables in random order, 1 to 3 roots, random connectors, all kinds of joints, fastened and placed parts, sizes from 0.5 to 2.25, and 1 to 4 copies. About half of the roots and copies were mirrored.

| Test | Result |
|---|---|
| 3,000 assemblies as made, each copy compared with one made directly in its pose | All 34,189 tables equal to the last bit, with `mate_value` and draw keys. 25,012 parts moved, 12,227 of them mirrored, 6,122 below two or more posed joints |
| 3,000 more, turned away or moved after they were attached | Largest difference 4.55e-13 m, and 1.6e-15 in a direction. `read_assembly` reports as many parts for each copy as for the original |
| 3,845 copies whose values were all the original's | Equal to a copy without a pose, to the last bit |
| Five faults put into the code on purpose | The program failed with each |
| 12 masts, another angle for one | 4 ops ran. No body, prototype or joint was made again. Only 3 parts moved: arm, camera and lamp of that copy. All ids stayed |
| 8 existing tests: placements, mate, turn, sizes, assemblies, kept texts, list of ops | Kept texts unchanged. 8 checks fail in 4 files, all because they expect names such as `mate_value` to be reserved. Draft 2 changes that anyway. The new ops aren't in `all_ops.txt` yet |

**Times of the op alone,** a mast of 4 parts with 2 posed joints (3 of the 4 parts move):

| Copies | Parts | Without a pose | With |
|---|---|---|---|
| 300 | 1,200 | 1.4 ms | 1.8 ms |
| 10,000 | 40,000 | 44 ms | 55 ms |

## 6. What draft 2 needs besides

- **`place.joint` needs `name` and `names` in stage 3.** Once it is in the kept text, it can't get them (PD-017).
- **`assembly.place` needs `before` and `poses` before it is in a kept text.** The three fields of `pose` are written into each text too, so they are final then.
- **The joint's five columns belong together.** Names with `mate_` are reserved already, so no old graph can have `mate_name` [read].
- **`read_placements` refuses** joint columns without `attached_to`, and a text in `mate` that is no kind. The check tested this, and `offsets`, `leasts` and `mosts` too.
- **`assembly.place` refuses a second column of frames,** as `place.mate` does. In draft 2's prototype it stayed at the original's place.
- **Refs are found with a map.** Draft 2's prototype searched all parts for each ref.
- **`place.turn` tells the user which columns to take out** to detach a part. For a part on a joint it has to name all nine, or the next op refuses the table. Its message for other parts stays.
- **`wire.span` drops the joint's five columns,** as it drops the four of an attachment. In the prototype it kept them, and the next op refused its table.

No change is needed in coredcc, litestl or the grammar.

## 7. What it can't do, and what is assumed

- A part whose shape depends on the pose, such as a cable or a hydraulic rod, doesn't follow. Neither does a part without a parent in its columns.
- Limits can't differ between copies. Each copy's value is checked against the limits of the original's rows.
- One assembly gets another pose only by copying it, for example to one frame at the origin.
- [assumed] gcc and MSVC give the same bits. Only clang-cl ran. The sums use `+ − × ÷ √`, `floor` and detmath only.
- The document's blocks and the bridge need nothing new. The list was edited, undone, saved, loaded and drawn [run].
- A chain of 100,000 parts takes 0.5 s [run].

## 8. What the stages have to test

**Stage 3:** `name` and `names`; the five columns, all or none; `mate_name` survives `place.move` and is gone after `place.mate`, `place.at`, `place.connectors` and `wire.span`; a `least` above its `most`; the default limits; quarter turns to the last bit; a joint at 0 has the bits of `place.mate`.

**Stage 4,** besides F8:
- The random test of section 5, 300 assemblies for each run, both halves. Fix hashes for a few of them, for all compilers.
- 12 masts, 5 gates, one name on several joints, entries from `pose.add`.
- Every error of section 4. Those about names, columns and parents also without frames.
- One changed angle: ops that ran, no body, only that copy's parts moved, ids unchanged.
- A table without rows, a value that is rounded past its limit, and `plus`.
- A real wire and a joined body, in the assembly and after the copying.
- A copy of a copy with entries in both.
- `place.offset` of an attached part, as section 3 says.
- In a document: the list `pose` is edited, undone, saved and loaded.
- The times.

## 9. What the check found

A second agent wrote its own random test with plain matrices: 6,000 assemblies with 272,958 parts. No frame, value or id was wrong, and the largest difference was 2.9e-13 m. All 137,494 frames of assemblies that were left as made have the bits of an original made in that pose. It also ran the list `pose` in a document with coredcc.

| Found | Change |
|---|---|
| `wire.span` keeps the joint's columns, and the next op refuses its table | Stage 3 |
| `least` and `most` had no defaults, so a new joint with the value 30 was refused | Stage 3: −180 and 180 |
| A joint table without rows makes the graph fail | Stage 4: no error |
| `times` can round a value past its limit | Stages 3 and 4: 1e-9 counts as the limit |
| `plus` can't be added later | Stage 4 builds it |

**Not tested:** gcc and MSVC, forgedcc, picking a face of a posed copy, and `read_assembly` with limits and loops, which isn't in the prototype.
