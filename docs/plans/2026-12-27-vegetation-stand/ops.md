# Plan 8: the ops

Part of [plan 8](../2026-12-27-vegetation-stand.md), draft 1. All ops are exact: they use sums, products, quotients, roots, whole numbers and litestl's `detmath`, so they give the same bits on every machine.

"Kept" means that a row keeps its id and its draw key.

## The size of an instance

- **The column `scale`,** a float, belongs to the agreed columns of placements. Without it every size is 1.
- **The order:** first the size, then the mirroring, then the frame. Size and mirroring can be swapped, as both act along the part's own axes.
- **Allowed:** from 0.01 to 100. Anything else is refused, with the row. A negative size would be a second way to mirror.
- **Connectors:** their positions grow with the part. Their directions stay.
- **`place.at`** carries the column from `frames` to the instances, like any other.
- **`place.connectors`** leaves the column out, so a part that is placed on a connector has its own size ([question 2](../2026-12-27-vegetation-stand.md#for-the-owner)).
- **`place.mate`** uses the sizes of both parts to find their connectors, and changes neither. `offset` stays in metres.
- **`place.move`, `place.offset`, `place.turn`** don't touch it.
- **A prototype with a wire:** its thickness and its sag grow too.

## Points and randomness

### `sample.lattice`: area (profile), spacing (float), seed (int) → items

- One point for each square cell of a grid that is fixed in the world, with cells of `spacing` metres. The point can lie anywhere in its cell. Only points inside `area` are given.
- **Columns:** `frame`, with z = 0 and no turn.
- **Id:** from the node, the cell's two numbers, and the bits of `spacing`. **Draw key:** from the cell's two numbers alone.
- **The place in the cell** comes from the draw key and `seed`. So another seed moves the points and keeps their ids.
- **Refused:** a spacing below 0.1 m, and more than 4 million cells in the area's box.
- **For masks that change,** use an area that is larger than the mask, and `query.inside` after `prune.spacing`.

### `field.noise`: points, seed (int), size (float, metres), octaves (int = 1) → column of floats

- Smooth noise at x and y of `frame`. `size` is about the distance between two hills. Each further octave has half the size and half the height.
- It needs only sums, products and `floor`.
- Values lie between −1 and 1 for one octave, and in practice between −0.7 and 0.7. The guide has a table of how much of the ground lies above a limit.

### `random.value`: items, seed (int), from, to (floats) → column of floats; parameter `name`

- Evenly spread numbers, from each row's draw key, as `random.pick` does it. `to` itself is never given.

### `random.direction`: items, seed (int) → column of vectors; parameter `name`

- A level direction of length 1, evenly spread round the circle. `column.frame` takes it as x and gives a turned frame.

### `prune.spacing`: items, radius (column), priority (column, optional) → match, rest

- The row with the highest priority stays. All rows closer to it than the sum of the two radii go to `rest`. Then the next one, until none is left. Distances are level.
- **Without `priority`** it is a random number from the draw key.
- **Equal priorities** go by draw key, then by id. The order of the rows never matters.
- **Rows** of both tables are kept and stay in their order.
- **Refused:** a negative radius. A radius of 0 is allowed. Radii that differ by more than 1,000 times are allowed, but slow.

## Queries

### `query.inside`: points, area (profile) → flags

- Whether x and y lie in the outline and in none of its holes. A point on a side counts as inside.

### `query.distance`: points, curve, area, places (all optional), limit (float) → column of floats

- The level distance to the nearest thing that is given: the line of a curve, the sides of an area, or the frames of a table. It needs at least one. Inside an area the distance is 0.
- **Beyond `limit`** the value is `limit`. So the values, and everything after them, stay equal when something moves farther away.
- **Bends** are followed exactly to 1 mm.

### `corridor.clearance`: points, corridor, limit (float) → column of floats

- How far a point is outside the foot of the road's slopes, measured straight across the road. On the road and on its slopes it is 0. Beyond `limit` it is `limit`.
- Only points in boxes round pieces of the road are looked at. For a road of 2 km and a limit of 10 m that is about one point in 20.

## Numbers of a stand

### `profile.area`: profile → float

- In square metres, without the holes.

### `aggregate`: items → items; parameters `by` (text, can be empty) and `columns` (names)

- One row for each different text or whole number in the column `by`, or one row for all. In the order of first use.
- **Columns:** `by` itself, `count`, and `X_sum`, `X_min`, `X_max`, `X_mean` for each name X in `columns`.
- **Id and draw key:** from the node and the value of `by`.
- **Without rows and without `by`** it gives one row with `count` 0, and 0 for all others.

### `stand.layers`: trees, area (float, m²), layer (float = 1, metres), leaves (float), leaf_column (column, optional); parameter `crown` (text = "crown") → items

- One row for each layer of height above the plants' feet, up to the highest plant.
- **Columns:** `from` and `to` in metres, `crown` (m³ of crown in a m³ of air) and `leaf_area_density` (m² of leaves in a m³ of air).
- **How:**
  - The crown of a prototype is everything above the lowest point of the faces with the class `crown`.
  - The crown's volume below a height is added up once for each prototype. A plant of size s has s³ times the volume that its prototype has below the height divided by s.
  - `leaves` is the leaf area in a m³ of crown. `leaf_column` gives each plant a number of its own.
- **Id and draw key:** from the node and the number of the layer.
- **Refused:** a prototype that isn't closed or has curved faces, an area that isn't above 0, and more than 1,000 layers. A prototype without a crown counts as 0.
- **Crowns that overlap** count twice, as leaves do.
