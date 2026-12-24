# Evaluator core: the proof graph

Part of [procedural plan 3](../2026-12-23-evaluator-core.md), draft 3. It is what the last stage builds: the openings of a facade as records, without
geometry. The walls are a literal list, the openings a collection.

**How it was checked:** a small script outside the repository had the signatures of [collections.md](collections.md) as data and simple versions of the
functions. It checked the type of every link and column of the two tables below, and ran them. No C++ exists yet for the new ops.

## The definitions

```
root ─ facade                     facade at depth 1
     ─ floor ─ facade             facade at depth 2
     ─ tower ─ floor ─ facade     facade at depth 3
facade ─ layout.grid
```

- The root has the inputs `seed` and `level`, both int, and passes them to all three. Its three outputs are the three collections of records.
- `floor` and `tower` only pass their inputs on. They are there for the depth.

## `layout.grid` as a group, 26 nodes

**How to read the tables:** `a`, `b`, `parents` and `counts` name the row whose output is linked. `number`, `first` and the numbers of `math.*` are literals.
The one exception is row 3, where `(1)` is the output of row 1.

Inputs: `walls`: coll with `width` (float) and `storeys` (int); `module`, `margin`, `storey`, `sill`: float. Output: `openings`: coll.

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `math.mul` | margin, -2 | float |
| 2 | `attr.get` | walls; "width" | float column |
| 3 | `column.math` add | a = 2, number = (1) | float column: the usable width |
| 4 | `column.math` div | a = 3, number = module | float column. A module of 0 is an error |
| 5 | `column.math` add | a = 4, number = 0.000001 | float column. The tolerance, since 1.2 / 0.4 is a little under 3 |
| 6 | `column.math` max | a = 5, number = 0 | float column. A wall narrower than its margins gets 0 |
| 7 | `column.floor` | a = 6 | **int column**: the bays of each wall |
| 8 | `attr.set` | walls, 7; "bays" | coll |
| 9 | `attr.set` | 8, 3; "usable" | coll |
| 10 | `series.each` | parents = 9, first = 0, counts = 7 | coll of bays: `parent` (ref to a wall), `number` (int) |
| 11 | `attr.join` | 10, from 9; "parent", "wall_" | bays with `wall_width`, `wall_storeys`, `wall_bays`, `wall_usable`, … |
| 12 | `attr.get` | 11; "wall_usable" | float column |
| 13 | `attr.get` | 11; "wall_bays" | int column |
| 14 | `column.math` div | a = 12, b = 13 | float column: the width of a bay |
| 15 | `attr.get` | 11; "number" | int column |
| 16 | `column.math` add | a = 15, number = 0.5 | float column |
| 17 | `column.math` mul | a = 16, b = 14 | float column |
| 18 | `column.math` add | a = 17, number = margin | float column: the middle of the bay |
| 19 | `attr.set` | 11, 18; "x" | coll |
| 20 | `attr.get` | 19; "wall_storeys" | **int column** with the bays' ids |
| 21 | `series.each` | parents = 19, first = 0, counts = 20 | coll of openings: `parent` (ref to a bay), `number` (int) |
| 22 | `attr.join` | 21, from 19; "parent", "bay_" | openings with `bay_x`, `bay_parent` (ref to the wall), `bay_wall_key`, … |
| 23 | `attr.get` | 22; "number" | int column |
| 24 | `column.math` mul | a = 23, number = storey | float column |
| 25 | `column.math` add | a = 24, number = sill | float column |
| 26 | `attr.set` | 22, 25; "z" | coll, the output |

- **`counts` has to be an int column.** 7 is one because `max` comes before `floor`; the other way round would give floats. 20 is one because
  `storeys` is an int field.
- **No division by zero:** 14 divides by the bays of a wall, but only in rows of bays. A wall without bays has no such row.
- **The way to the wall** takes one `attr.join` from a bay and two from an opening. After the second, the wall's columns are there with the prefix
  `bay_wall_`.
- **An opening's id** is made from (bay, storey), and the bay's from (wall, bay number). So a new storey leaves the ids of the others alone.

## `facade`, 9 nodes

Inputs: `seed`, `level`: int. Output: `records`: coll.

| # | Op | Inputs and parameters | Gives |
|---|---|---|---|
| 1 | `wall.rows` | items = the list below | coll with `key` (int), `use` (string), `width` (float), `storeys` (int) |
| 2 | `attr.get` | 1; "use" | string column |
| 3 | `column.is` | a = 2, text = "street" | bool column |
| 4 | `filter` | 1, 3 | match, rest: coll |
| 5 | group `layout.grid` | walls = 4 match, module 3, margin 0.5, storey 3, sill 0.9 | coll |
| 6 | `random.pick` | 5, seed; "window", choices: plain 5, tall 3, bay 1 | string column |
| 7 | `attr.set` | 5, 6; "window" | coll |
| 8 | `math.compare` greater | a = level, b = 0 | bool. The int is converted on the link |
| 9 | `switch.coll` | choice = 8, no = 4 match, yes = 7 | coll, the output |

The list type `wall` has the fields `key` (int, the key), `use` (an enum: street, party), `width` (float) and `storeys` (int). It can't have a field
`length`, because coredcc refuses that name for the input of `wall.add`.

| key | use | width | storeys | Bays | Openings |
|---|---|---|---|---|---|
| 1 | street | 10 | 2 | 3 | 6 |
| 2 | party | 8 | 2 | – | filtered out |
| 3 | street | 1.2 | 3 | 0 | 0 |
| 4 | street | 6.8 | 1 | 1 | 1 |

With `level` 1 there are 7 openings, at x = 2, 2, 5, 5, 8, 8, 3.4 and z = 0.9, 3.9, 0.9, 3.9, 0.9, 3.9, 0.9. With `level` 0 the records are the three street
walls.

## What the stage checks

- The graph is made as a `GraphDef`, translated, written as `facade.*` files, and run by a program without coredcc. Both runs give the same hash.
- The three outputs have the same `window`, `bay_x` and `z` in the same order, and different ids.
- With `level` 0, neither `layout.grid` nor `random.pick` runs.
- An entry is inserted before the first wall by `core.list.insert` and gets a key. The ids and the windows of the other walls' openings stay.
- A strict run gives the same hashes.
