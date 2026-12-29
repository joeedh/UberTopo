# Copies of an assembly, each in its own pose

Status: built in stage 4 of [plan 9](../plans/2026-12-28-small-site.md) ([outcome](../plans/2026-12-28-small-site-outcome/stage-4-copies.md)).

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

- **The part on the joint moves, and everything that hangs below it,** in all tables. That includes attached parts and parts that were only placed on a connector.
- **Joints further down keep their values,** or get those of their own entries.
- **Several joints can have one name.** All of them get the value. To set them apart, give them different names. `place.joint` takes one for each row in `names`.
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
| Wires between posed parts, made after `assembly.place` | Not possible: no op gives a table back out of an assembly, and `wire.span` needs one | Place the parts themselves, without `assembly.place`: `place.at` and `place.joint` with all masts in one table, and a column of values. Then span the wires, and call `assembly.add` last |

## Ids, refs and the way back to a copy

- **Id of a part in a copy:** from the id of the row in `frames` and the id of the part. It doesn't depend on the pose, on the order of the rows or on the other copies.
- **Draw key:** from the draw keys of the row in `frames` and of the part.
- **Columns of the parts** are copied with them. A choice that `random.pick` made before the copying is the same in every copy.
- **Refs** to a part of the assembly lead to that part of the same copy. All others stay.
- **The column `copy_of`** is new in every table. It leads to the copy's row in `frames`, where its other columns are, such as the name of a mast. They aren't copied to the parts.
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
- **`placement`** is the id of the part in an output of the graph, and not the one in `copy_of`. Two `assembly.place` can get the same rows with other keys, and then `copy_of` is the same in both.
- **The key is the one that `assembly.place` got.** Later changes to the table don't matter.
- **There is no key** for a part that isn't a copy, for a row without a text in `key`, for an output that failed, and for all parts if the run ended with an error. A copy from the state of an earlier run has one only if this run makes it again.
- **The option changes nothing else:** results, hashes, statistics and the cache are the same.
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

- **Errors about names, columns and parents** also come if `frames` has no rows. A table of joints without rows is no error, because its names aren't known.
- **Some names can't be a column of the frames,** because they mean something else there: `frame`, `scale`, `mirrored`, `key` and all that start with `mate_`. A joint can have such a name if its entry names another `column`.

## Times

Release, clang-cl, a mast of 4 parts with 2 joints. The times are those of the op alone.

| Masts | Without a pose | Each with its own |
|---|---|---|
| 300 | 1.2 ms | 1.5 ms |
| 10,000 | 37 ms | 50 ms |
