# Copies of an assembly, each in its own pose

Status: built in stage 4 of [plan 9](../plans/2026-12-28-small-site.md) ([outcome](../plans/2026-12-28-small-site-outcome/stage-4-copies.md)). [Wires between copies](#wires-between-copies) came later ([plan](../plans/2026-12-29-wires-between-copies.md), [outcome](../plans/2026-12-29-wires-between-copies/stage-1-ops.md)), and so did [`merge`](#putting-two-tables-together) ([plan](../plans/2026-12-29-merge-tables.md), [outcome](../plans/2026-12-29-merge-tables/stage-1-op.md)). [`assembly.merge`](#the-whole-line-as-one-object) is the newest ([plan](../plans/2026-12-29-one-line-object.md), [outcome](../plans/2026-12-29-one-line-object/stage-1-op.md)).

This page is for people who make a graph with `assembly.place`. It needs [procedural-placements.md](procedural-placements.md), which explains frames, connectors and [joints](procedural-placements.md#joints-parts-that-turn-or-slide).

## What it is for

An assembly is several tables of parts that belong together, such as the pole, arm, camera and lamp of a mast. A graph puts it together once. `assembly.place` then makes a copy at each frame of a table, and can turn or slide the joints of each copy differently.

| Input | What it takes |
|---|---|
| `parts` | The assembly, from `assembly.add` |
| `frames` | A table with a column `frame`, one row for each copy. It can also have `mirrored`, and columns with the values of joints |
| `poses` (parameter) | A list that says which joint reads which column. Without entries every copy has the pose of the original |
| `before` (optional) | Entries from `pose.add`, which come before those of the parameter. Use it inside a group, or if a name or factor is calculated |

The output `parts` is an ordinary assembly again. It has the same tables, each with its rows once for each copy.

An entry of `poses` has these fields:

| Field | Default | Meaning |
|---|---|---|
| `joint` | – | The name that `place.joint` gave the joint |
| `column` | empty | The column of `frames` with one number for each copy. Empty: the column with the joint's name |
| `times` | 1 | The number is multiplied by this |
| `plus` | 0 | This is added afterwards |

The joint gets the value number × `times` + `plus`, in degrees for `revolute` and in metres for `slider`.

## Example: 12 masts that look in 12 directions

1. **Put one mast together at the origin.** The arm is attached to the pole with `place.joint` and `name` = `pan`, and the camera to the arm with `name` = `tilt`.
2. **Add its tables** with `assembly.add`: poles, arms, cameras, lamps.
3. **Make the table of places,** for example with `place.points`, and give it the columns `pan` and `tilt` (`column.by_text` and `attr.set`).
4. **Copy the mast** with `assembly.place`. `poses` has two entries, which need only the joint's name:

```
list d1/36.poses pose 2 joint column times plus
  row "pan" "" 1 0
  row "tilt" "" 1 0
```

If one angle changes, only that mast's arm and the parts on it move. No body is made again.

## Example: gates whose leaves open by the same amount

Both leaves of a gate read one column, `open`, and the right one turns the other way:

| `joint` | `column` | `times` | `plus` | Limits of the joint in the original |
|---|---|---|---|---|
| `left` | `open` | 1 | 0 | 0 to 110 |
| `right` | `open` | −1 | 0 | −110 to 0 |

- **For an `open` from 0 to 1,** use 110 and −110 for `times`.
- **A barrier that stands upright when it is open,** with a column that is 1 for closed: `times` = −90 and `plus` = 90.

## What moves, and what stays

- Setting a joint moves the part on the joint and all parts that hang below that part, in all tables. The moved parts include attached parts and parts that were only placed on a connector.
- **Joints further down keep their values,** or get those of their own entries.
- Several joints can have one name, and all joints with that name get the value. To set the joints separately, give the joints different names. `place.joint` takes one for each row in `names`.
- **A joint without an entry** keeps the value of the original. So does a joint without a name.
- **To leave one copy as the original,** give its row the original's number.
- **Limits** are those of the original's rows, for all copies. A value outside is an error that names the copy. One that is outside by at most 1e-9 becomes the limit.
- **Mirrored copies** need nothing special. The motion is mirrored with them.
- **Parts that were moved after they were attached** keep their distance from the connector, and it turns with the parent.

A copy has the same bits as a copy of an original that was made with those values, as long as nothing moved the parts after they were attached.

## Wires, cables and joined bodies

Their shape was calculated from the frames of the original. A pose doesn't calculate it again.

| What | What happens to it | What to do |
|---|---|---|
| A wire in the assembly | It keeps the shape and place that it has in the original's pose, so its ends no longer meet the parts that moved | Only put wires into the assembly that run between parts that no pose moves |
| A joined body (`body.realize`) in the assembly | It is one rigid part. The parts in it no longer have joints | Join only what doesn't move, for example a pole with its foot, and attach the moving parts to it |
| A joined body made after `assembly.place` | It has the pose of each copy | This is the way to get one body of all copies |
| Wires between posed parts, made after `assembly.place` | They meet the parts in the pose of each copy | This is the way for all wires that end at a posed part: [the next section](#wires-between-copies) |

## Wires between copies

Two ops make them possible:

- **`assembly.table`** gives one table of an assembly by its name, with the same rows and ids. An unknown name is an error that lists the names that there are.
- **`attr.join_equal`** finds for each row of `items` the row of `from` that is equal in the columns that you name, and adds that row's columns. `match` has the rows with a partner, and `rest` those without.

The idea: each insulator knows its mast and the name of its place on the mast. Its wire ends at the insulator with the same place name on the next mast.

### The steps

| Step | Ops |
|---|---|
| 1. Put one mast together | As in the first example. Give each insulator a text column `slot`, such as `left`. It can be a copy of the name of the arm's connector ([where to find it](#where-slot-comes-from)) |
| 2. Places | `curve.stations`. They have `next`, a ref to the following station |
| 3. Copy | `assembly.place` with `poses` |
| 4. Insulators | `assembly.table` with `name` = `insulators` |
| 5. Wire ends | `place.connectors` with the name of the connector for the wire |
| 6. The next mast | `attr.remove` of `frame` from the places. Then `attr.join` of the ends with them: `by` = `copy_of`, `prefix` = `mast_`. The ends now have `mast_next` |
| 7. Pairs | `attr.join_equal` with the ends as `items` and also as `from`, `prefix` = `to_`, `one_to_one` on, and the two entries below |
| 8. Wires | `wire.span` on `match` |
| 9. Put them back | `assembly.add` with the copied assembly as `before` |

The entries of step 7:

| `column` (of `items`) | `other` (of `from`) | Meaning |
|---|---|---|
| `mast_next` | `copy_of` | The partner is on the next mast |
| `slot` | empty, which means the same name | It has the same place there |

- **`prefix` has to be `to_`,** because `wire.span` looks for `to_frame`.
- **`rest`** has the ends on the last mast of an open line, and those whose next mast was filtered out.
- A complete graph with two kinds of mast is `source/ubertopo/tests/data/proc/mast_line_merged.graph.txt`.

### Where `slot` comes from

- **After `place.at`:** the column `connector`.
- **After `place.mate` or `place.joint`:** `attached_connector`, because these ops drop `connector`.
- **A mast with several equal arms** also needs the arm's name. Join both texts with `column.join_text`, for example `high/left`, or compare a third column `arm`.

### Two kinds of mast in one line

For example tension towers among plain masts:

1. Do steps 3 to 6 once for each kind, each with its own part of the places. Filter the places after `curve.stations`, so that `next` still leads to the following mast.
2. Put the ends of both kinds together with [`merge`](#putting-two-tables-together). For three kinds, use it twice.
3. Do steps 7 to 9 once, with the merged ends as `items` and as `from`. This makes the wires between all kinds.

- Merge the tables of wire ends, not the tables of insulators. The wire ends always get the same columns from `place.connectors`. The insulator tables can have different columns if one kind of mast attaches the insulators and the other kind only places them.
- **Look at `rest`.** If one kind has a misspelled `slot`, its wires are missing, and nothing reports it. Only ends without a next mast should be there.
- **Without `merge`,** each pair of kinds needs its own join and its own `wire.span`, so four of each for two kinds. An older graph, `mast_line.graph.txt` in the same folder, does it that way. Its wires are the same.

### Other uses

- **From a connector `out` to `in` of the next mast:** make two tables of ends in step 5. The one with `out` is `items`, and the one with `in` is `from`.
- **A stay within one mast, from arm to pole:** make the ends on both tables, and compare `copy_of` with `copy_of`. Add `slot` if the mast has several. Leave `one_to_one` off if several stays end at one point. The table whose rows each get one wire has to be `items`.
- **Masts from `place.points`** have no `next`. Put `curve.polyline` through the same places and use `curve.stations` with `even` and a very large spacing. The masts then face along the line. To keep directions of your own, get the `frame` with `column.lookup` from `place.points` by `corner`. The positions are then typed twice.
- **A link of your own:** the parameter `ref` of `attr.join_equal` names a column with a ref to the partner's row. Its name shouldn't start with `to_`, because `wire.span` leaves out such columns.

### Traps

| What you do | What happens |
|---|---|
| Forget `slot` | A mast with one insulator still works. With more, a row has two partners, which is an error. If the next mast has only one insulator, several wires end there, and only `one_to_one` reports it |
| Leave `one_to_one` off | See above: a wrong wire without an error |
| Leave `frame` in the places (step 6) | No error at first. The ends get a second column of frames, `mast_frame`, which most `place.*` ops refuse later |
| Mirror a mast in the line | Its `left` is on the other side, so the wires cross |
| Close a line that has two masts | Every wire is there twice, there and back |
| Copy the assembly a second time before the wires are made | `copy_of` names the last copying, so step 6 stops with an error. Make the wires before the second copying. They are then copied too |
| Compare one column with two others | The list refuses it, because `column` is its key. Copy the column under another name first |
| Compare floats | An error. `column.floor` makes whole numbers of them |
| Compare empty texts or empty refs | They have no partner, also if the other side is empty. So the stations between two corners, whose `corner` is empty, aren't all equal |

- **A wire can still hang into the ground or through another mast.** Nothing reports it.

### A key for parts that are made afterwards

Parts that a graph makes from copied parts, such as a lamp on the connector of a copied arm, have new ids. So they have no [`copyRowKey`](procedural-generated-block.md#the-row-of-a-part). The graph can give them a `rowKey`:

1. Step 6 also brings the key of the place, `mast_key`.
2. `attr.get` reads it, and `attr.set` writes it into `key`. It replaces a key that the part had itself.

- **Stations have `corner` and no `key`,** so use `mast_corner`. It is empty for stations between two corners.

## Putting two tables together

`merge` gives a table with the rows of `first` and after them those of `second`. It is the opposite of `filter`: a graph can split a table, change one part, and put the parts together again.

- **Rows keep their ids, values and random numbers.** Refs to them still work, and so does [the key of a copy's row](#for-programs-the-key-of-a-copys-row).
- **Both tables need the same columns with the same types.** Otherwise the error names the columns. This also holds for a table without rows.
- **`common_only`** leaves out every column that only one of the tables has. First try to take out the columns that you don't need with `attr.remove`, because the switch drops all of them without a message.
- **For more than two tables,** use one `merge` after another.

### Columns that are filled in

If both tables have a column `frame`, some columns may be missing in one of them, because it is known what that means:

| Missing column | What its rows get |
|---|---|
| `scale` | 1 |
| `mirrored` | false |
| `copy_of` | No ref: the part isn't a copy |
| `connector_of`, `connector`, `connector_kind` | No ref, and empty texts |
| `attached_to`, `attached_connector`, `mate_connector`, `mate_offset` | No ref, empty texts, and 0 |
| `mate` | `fastened` |
| `mate_value`, `mate_min`, `mate_max`, `mate_name` | 0, and an empty text |

- **So copied poles can be merged with poles placed by hand.** To join by `copy_of` afterwards, first keep only the copies, with `column.has_ref` and `filter`.
- **A missing `prototype` can't be filled in.** It is an error like any other missing column.

### Traps of `merge`

| What you do | What happens |
|---|---|
| Merge two tables that each count from 0, and draw random numbers afterwards | Row 5 of one gets the same number as row 5 of the other. Draw before merging, with another seed for each table |
| Join bodies with `body.realize` after merging such tables | Their faces can have equal random numbers too, and drawing earlier doesn't help. Keep such parts in separate tables of the assembly |
| Merge tables that have the same text in `key` | No error, but a clicked part then leads to two rows |
| Use `common_only` without looking at the columns | `key`, `class`, `frame` or `prototype` can be gone. Only a missing `frame` or `prototype` is reported, by a later op |
| Split a table and merge the parts | The rows that matched come first, and no op sorts rows. For storeys the order is their height in the building, so give the lower ones as `first` |
| Merge places of which only some have `scale` | All have it then, and `assembly.place` refuses such a table as `frames` |
| Change one part of a split table with `place.at` | Its rows get new ids, so refs from the other part lead nowhere |
| Merge the state of a simulation with new rows from the same node in every step | The node makes the same ids each time, which is an error |

## The whole line as one object

A click selects an object. So if one click should select the whole line, the whole line has to be in one assembly that a single object shows. `assembly.merge` puts two assemblies together:

| Input | What it takes |
|---|---|
| `first` | An assembly. Its tables come first and keep their names |
| `second` | Another assembly. Its tables come after them |
| `prefix` | A text that is put before every table name of `second`. Default: empty |

For the [line with two kinds of mast](#two-kinds-of-mast-in-one-line):

1. **`assembly.merge`** with the copied masts as `first`, the copied towers as `second`, and `prefix` = `tower `. The result has `poles`, `arms`, `insulators`, `tower poles`, `tower arms` and `tower insulators`.
2. **`assembly.add`** with this result as `before` adds the wires.
3. **One object** shows this output.

- **The parts don't change:** rows, ids, refs, columns and the keys of the copies stay. A part of one assembly can be attached to a part of the other.
- **The prefix is used as it is.** End it with a space, or `tower` makes `towerpoles`.
- **For more than two assemblies,** use the result as `first` of the next `assembly.merge`. As `second` it would get two prefixes, as in `a b poles`.
- **Later nodes need the new names,** for example `assembly.table` with `tower poles`.
- Putting assemblies together never joins two tables into one table. To join tables, use [`merge`](#putting-two-tables-together).
- **A complete graph** is `source/ubertopo/tests/data/proc/mast_line_one.graph.txt`.

### Materials

With an object for each kind, each kind can have the material of its object. In one object the parts need the column `material`:

- **Set it on the poles** in the group that makes the mast, with `column.text` and `attr.set`, before `place.connectors`. Arms and insulators inherit it.
- Set the column in every kind of mast. If only one kind of mast has the column, the wire ends of the two kinds have different columns, and `merge` stops.
- **Give `wire.span` a `material` too.** Otherwise the wires look like the insulators, whose column they inherit.
- The graph finds materials by name. If you rename a material in the document, rename the material in the graph too.

### When separate objects are better

- **To find wires that go through a mast:** a cut marks them only if masts and wires are different objects.
- **To keep the masts visible while the wires have an error:** in one object, an error hides everything.
- **To hide one kind,** or to give it other shadows or smooth normals.

### Traps of `assembly.merge`

| What you do | What happens |
|---|---|
| Join bodies with `body.realize` afterwards and change `prefix` | The faces get other random numbers, because these also depend on the table's name |
| Join bodies with `body.realize` after the wires were added | An error: wires can't be part of a joined body. Join before adding them |
| Give out both assemblies and the merged one from a group | The tables are stored twice. Give out only the merged one |
| Merge assemblies with many tables again and again | The result can have at most 4,096 tables, also if they have no rows, and a new name at most 4,096 bytes |

## Ids, refs and the way back to a copy

- **Id of a part in a copy:** from the id of the row in `frames` and the id of the part. It doesn't depend on the pose, on the order of the rows or on the other copies.
- **Draw key:** from the draw keys of the row in `frames` and of the part.
- **Columns of the parts** are copied with them. A choice that `random.pick` made before the copying is the same in every copy.
- **Refs** to a part of the assembly lead to that part of the same copy. All others stay.
- Every table gets a new column, `copy_of`. The column leads to the copy's row in `frames`, where its other columns are, such as the name of a mast. They aren't copied to the parts.
  - A click on a camera gives the id of that camera, and its `copy_of` says on which mast it is.
  - An own column with this name is replaced.
  - The id alone doesn't give the key of that row. A clicked face gives it as [`copyRowKey`](procedural-generated-block.md#the-row-of-a-part), and a program without a document can [ask the run](#for-programs-the-key-of-a-copys-row).
- **`mate_value`** has the value of each copy, so the reader for hosts finds no fault.

## Copies of copies

The output can be copied again, for example a compound with its masts.

- **`copy_of`** then leads to the frame of the last copying. The key that a program gets is also that of the last one.
- **Joints keep their names,** so an entry in the second copying sets all joints with that name in one copy. All masts of that compound then look the same way. To give each mast its own direction, set it in the first copying.

## For programs: the key of a copy's row

With `RunOptions::copy_row_keys` (`proc/run/run.h`) a run also says on which row each copied part stands, by the text in the row's column `key`:

```cpp
options.copy_row_keys = true;
run(program, table, layout, values, state, cache, options, result);
const string *key = result.copy_row_keys.find(placement); /* "north_east", or null */
```

- **For a block in a document it is on,** and the faces have the key as [`copyRowKey`](procedural-generated-block.md#the-row-of-a-part).
- The `placement` value is the id of the part in an output of the graph. The value differs from the id in `copy_of`. Two `assembly.place` can get the same rows with other keys, and then `copy_of` is the same in both.
- A copy keeps the key that `assembly.place` received. Later changes to the table don't affect the key.
- **There is no key** for a part that isn't a copy, for a row without a text in `key`, for an output that failed, and for all parts if the run ended with an error. A copy from the state of an earlier run has one only if this run makes it again.
- The option changes nothing else. Results, hashes, statistics and the cache stay the same.
- **It takes about 3 ms for 10,000 copied parts** with different keys, also if the cache has every result. 300 copies take less than 0.1 ms.

## What it refuses

| Message | What to do |
|---|---|
| `the assembly has no joint "pam"; it has "tilt", "pan"` | Correct the name. If it says that joints have no name, give them one with the input `name` of `place.joint` |
| `frames has no column "tilt"`, or it has values of another type | Give the frames the column, with whole numbers or floats, or name another in `column` |
| `row 4 (id …): in the copy "m4" the joint "pan" has the value 181, but -180 to 180 degrees are allowed` | Change the number, or the limits of the joint. The copy's name is there if the frames have a text column `key` |
| `… the part it is attached to isn't in the assembly` | Add the parent's table with `assembly.add` |
| `… has to move with a joint, but … has no connector` | Attach the part to a connector that is still there |
| `… is attached to itself`, `… stands on itself` | Take the loop out |
| `the table … has a second column of frames` | Take it out with `attr.remove` |
| `frames has the column "scale"` | An assembly can't change its size, because lengths such as gaps are in metres. The parts can have sizes of their own |

- The op reports errors about names, columns and parents even if `frames` has no rows. A table of joints without rows is no error, because its names aren't known.
- **Some names can't be a column of the frames,** because they mean something else there: `frame`, `scale`, `mirrored`, `key` and all that start with `mate_`. A joint can have such a name if its entry names another `column`.

**Errors of the two ops for wires:**

| Message | What to do |
|---|---|
| `assembly.table: the assembly has no table "Insulators"; it has "poles", …` | Correct the name |
| `attr.join_equal: row 0 (id …) of items has two partners, row 2 … and row 3 … of from, by "mast_next" = "copy_of"` | Compare another column that sets them apart, such as `slot` |
| `… have the same partner, …; one_to_one allows each partner once` | The same, or give the other mast a place for each wire |
| `… but only refs, texts, whole numbers and flags can be compared` | Use another column, or `column.floor` for floats |
| `… of items has values of the type int, but … of from has values of the type string` | Name two columns of one type |
| `items has a column "to_corner" already` | Use another `prefix`, or take the column out with `attr.remove` |

**Errors of `merge`:**

| Message | What to do |
|---|---|
| `row 0 (id …) of first is also row 2 of second; a table can't have a row twice` | Take the row out of one of the tables with `filter` |
| `only first has "crown", and only second has "height"; …` | Take the columns out, or give them to the other table, or set `common_only` |
| `the column "size" has values of the type int in first, but of the type float in second; …` | `column.math` with a number as the second operand makes floats, for example × 1 |
| `the column "scale" of first has values of the type int, but in a table with frames it has to have the type float` | The same. This is an error with `common_only` too, because all sizes would become 1 |
| `first has the column "connector_of", and second has "attached_to", which would both name a parent; …` | The parts of one table are only placed on a connector, and those of the other are attached. Use `place.mate` for the first ones too. If you take out `connector_of` and `connector` instead, these parts stay in the air when a joint below them moves |

**Errors of `assembly.merge`:**

| Message | What to do |
|---|---|
| `first and second both have a table "poles"; set prefix, …` | Set `prefix`, for example to `tower ` |
| `the table "poles" of second gets the name "b poles", but first has a table with this name; …` | Use another prefix |
| `the id … is in both, in row 0 of the table "poles" of first and in row 0 of the table "poles" of second; …` | Both have the same part, for example because both come from the same `assembly.place`. Another prefix doesn't help. Take the part out of one of them |
| `first has 4096 tables and second has 4096, but the result can have at most 4096` | Put tables with the same columns together with `merge` first |
| `with prefix, the name of the table "poles" of second has more than 4096 bytes` | Use a shorter prefix |

## Times

Release, clang-cl, a mast of 4 parts with 2 joints. The times are those of the op alone.

| Masts | Without a pose | Each with its own |
|---|---|---|
| 300 | 1.2 ms | 1.5 ms |
| 10,000 | 37 ms | 50 ms |

**Pairs for wires:** `attr.join_equal` with two columns takes 1.6 ms for 1,200 ends and 52 to 57 ms for 40,000. `assembly.table` takes no measurable time. Wires that all have different spans cost much more, about 0.17 ms for each.

**`merge`** with 100,000 rows in each table takes 22 ms with one column and 59 ms with 17.

**`assembly.merge`** with 100,000 rows in each assembly takes about 26 ms with one table in each and 50 ms with ten. The same ten tables moved with `assembly.table` and `assembly.add` take 442 ms. The prototype was measured, before the limits were added.
