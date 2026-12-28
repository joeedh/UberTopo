# Plan 8: the ops

Part of [plan 8](../2026-12-27-vegetation-stand.md), draft 2. All ops are exact: they use sums, products, quotients, roots, whole numbers and litestl's `detmath`, so they give the same bits on every machine.

"Kept" means that a row keeps its id and its draw key.

After the arrow are the outputs with their names. All ops are built, and `tests/data/proc/all_ops.txt` has their signatures.

## The size of an instance

- **The column `scale`,** a float, belongs to the agreed columns of placements. Without it every size is 1.
- **The order:** first the size, then the mirroring, then the frame. Size and mirroring can be swapped, as both act along the part's own axes.
- **Allowed:** from 0.01 to 100. Anything else is refused, with the row. A negative size would be a second way to mirror.
- **Connectors:** their positions grow with the part. Their directions stay.
- **`place.at`** carries the column from `frames` to the instances, like any other.
- **`place.connectors`** leaves the column out, so a part that is placed on a connector has its own size ([question 2](../2026-12-27-vegetation-stand.md#for-the-owner)).
- **`place.mate`** uses the sizes of both parts to find their connectors, and changes neither. `offset` stays in metres: the connector's position is scaled first, and the gap is added afterwards. The check of assemblies uses the same formula.
- **`place.move`, `place.offset`, `place.turn`** don't touch it, and their lengths stay in metres.
- **A face reports** the area and the normal of what is drawn.
- **A prototype with a wire:** its thickness and its sag grow too.

## Points and randomness

### `sample.lattice`: area (profile), spacing (float), seed (int) → `items`

- One point for each square cell of a grid that is fixed in the world, with cells of `spacing` metres. The point can lie anywhere in its cell. Only points inside `area` are given. A point on a side of the area, or on a side of a hole, counts as inside.
- **Order of the rows:** by the cell's number along y, then by the one along x.
- **Columns:** `frame`, with z = 0 and no turn.
- **Id:** from the node, the cell's two numbers, and the bits of `spacing`. **Draw key:** from the cell's two numbers and the bits of `spacing`. Two nodes with equal spacing and seed give the same places, so a second grid needs another seed.
- **The place in the cell** comes from the draw key and `seed`. So another seed moves the points and keeps their ids.
- **Refused:** a spacing below 0.1 m or above 67,108,864 m (the largest coordinate), and more than 4 million cells in the area's box.
- **For masks that change,** use an area that is larger than the mask, and `query.inside` after `prune.spacing`.

### `field.noise`: points, seed (int), size (float, metres), octaves (int = 1) → `values`, a column of floats

- Smooth noise at x and y of `frame`. `size` is about the distance between two hills. Each further octave has half the size and half the height.
- It needs only sums, products, a division by the size and rounding down.
- The value follows from the place and not from the row, so two rows at one place get the same.
- Values lie between −0.71 and 0.71 for one octave, and in practice between −0.95 and 0.95 for more. The sum of the octaves isn't scaled. [The outcome](../2026-12-27-vegetation-stand-outcome/stage-5-points.md#how-the-noise-is-spread) has a table of how much of the ground lies above a limit, for the guide.
- **Refused:** a size below 0.01 m, fewer than 1 or more than 16 octaves, and a point that is more than 2^51 cells of the smallest octave from the origin.

### `random.value`: items, seed (int), from (float = 0), to (float = 1) → `values`, a column of floats; parameter `name`

- Evenly spread numbers, from each row's draw key, as `random.pick` does it, but from a stream of its own, so that a size doesn't go with a species. `to` itself is never given, unless it equals `from`.
- **Refused:** `from` above `to`.

### `random.turn`: items, seed (int) → `values`, a column of frames; parameter `name`

- A frame at the origin with z up and x in a random level direction, evenly spread round the circle. `place.turn` takes it as `each`.
- It replaces the op `random.direction` that the plan had first. Turning a plant then takes 2 nodes instead of 5 (found in stage 2).

### `column.join_text`: a, b (columns of texts), between (text = "") → `values`, a column of texts

- The text of `a`, then `between`, then the text of `b`. With it, a species and the number of a shape give the name of a prototype (found in stage 2).
- The rows of `b` are found by their ids. Both columns need the same rows, in any order.

### `column.by_text`: keys (column of texts), before (optional) → `values`, a column of floats; parameter `numbers`

- The number that belongs to each row's text, such as the radius of each species. A text without a number is refused, with the row.
- `numbers` is a list of the new type `text_number`: `text`, which is the key, and `number`. With the type comes the op `text_number.add`, and `before` takes such a list, as with every op that has a list.
- It replaces a chain of `column.is` and `select` for each number.

### `prune.spacing`: items, radius (float = 1), radii (column, optional), priority (column, optional), seed (int) → `match`, `rest`

- The row with the highest priority stays. All rows closer to it than the sum of the two radii go to `rest`. Then the next one, until none is left. Distances are level.
- **`radii`** gives each row a radius of its own and replaces `radius`, as `offsets` does in `place.mate`.
- **Without `priority`** it is a random number from the draw key and `seed`.
- **Equal priorities** go by draw key, then by id. The order of the rows never matters.
- **Circles that only touch** both stay. Touching includes an overlap of up to a millionth of the sum of the radii, as places are rounded. Two rows with radius 0 never exclude each other.
- **How far a change reaches** has no limit. With the size as priority it was up to 34 m on 120 km of edge, and nearly always under 20 m. With a priority that follows height or position, chains form, and it was 97 m.
- **Rows** of both tables are kept and stay in their order.
- **Refused:** a negative radius, and rows that take too many steps to compare (more than a billion). Such rows have many small circles just outside large ones that come later ([outcome](../2026-12-27-vegetation-stand-outcome/stage-6-spacing.md#inputs-that-could-take-long)). A radius of 0 is allowed, and so are radii that differ by more than 1,000 times.

## Queries

### `query.inside`: points, area (profile) → `flags`

- Whether x and y lie in the outline and in none of its holes. A point on a side counts as inside.
- The decision is exact, and it is the one that `sample.lattice` makes.

### `query.distance`: points, curve, area, places (all optional), farthest (float = 50) → `values`, a column of floats

- The level distance to the nearest of everything that is given: the line of a curve, the sides of an area, or the frames of a table. Heights don't count. It needs at least one. The table of ops can't express that, so a run without any fails. An empty table counts as given, and nothing is near it.
- **Inside an area** the distance is 0.
- **Bends** are followed to 1 mm: arcs and transitions become straight pieces that are at most 0.49 mm (2⁻¹¹ m) away from them.
- **Beyond `farthest`** the value is the next number above `farthest`. See below.

### `corridor.clearance`: points, corridor, farthest (float = 50) → `values`, a column of floats

- **The level distance to the nearest place of the road,** where the road is its lanes and its slopes. On the road and on its slopes it is 0. So it is measured to the foot of a slope, wherever the nearest foot is: also across a bend, on another branch, or round an end of the road.
- **It never jumps.** From one point to another it changes by at most the distance between them. The feet are followed like bends, so they are at most 0.49 mm off.
- **At the edge of the tile** the road goes on for at least 8 m along its line. If it leaves the tile at a very flat angle, below about 20°, a point at the edge that lies farther on can get a distance of more than 3 m although the road would pass closer outside the tile. The road that is drawn is never missed.
- It doesn't fail for any point.
- *Changed in stage 7:* draft 2 measured straight across the road. That is up to 6.7 m too much on roads whose slopes change their width, and it jumps at bends and ends.

### Points that are too far away

- `farthest` saves time, and it keeps the values equal when something moves far away. It can be 0.000001 to 268,435,456 m.
- **`greater` works with every limit up to `farthest` itself.** With `farthest` = 3, a point 100 m away gets the next number above 3, so it is greater than 3.
- **A limit above `farthest` finds nothing.** With `farthest` = 2 no point is "greater than 3", and the stand is empty. Nothing warns about that.

## Numbers of a stand

### `profile.area`: profile → `area`, a float

- In square metres, without the holes.

### `aggregate`: items, before (optional) → `items`; parameters `by` (text, can be empty) and `columns` (names)

- `columns` is a list of the type `column_name`, as in `attr.remove`, and `before` takes another one. `by` is in the graph's text, as all names of single columns are.
- One row for each different text or whole number in the column `by`, or one row for all. The rows are sorted by the value of `by`.
- **Columns:** `by` itself, `count`, and `X_sum`, `X_min`, `X_max`, `X_mean` and `X_sd` (standard deviation) for each name X in `columns`.
- **Sums** are added in the order of the ids, so the order of the rows never matters.
- **The deviation** is that of all rows: divided by their number, not by one less.
- **Id:** from the node and the value of `by`. **Draw key:** from that value alone.
- **Refused:** a column `by` that has neither texts nor whole numbers, columns without numbers, sums that aren't finite, and two equal names in the result.
- **Without rows and without `by`** it gives one row with `count` 0, and 0 for all others. A graph has to look at `count` before it uses them.

### `stand.measure`: items, crown (text = "crown") → `items`

- **The height counts from the plant's frame** (z = 0), not from its lowest point. The trunks of `stand` begin 0.3 m below their frames, so that they don't hang in the air on a slope.
- `crown` is the class of the crown's faces.
- Adds the columns `height`, `crown_base` and `crown_radius`, in metres. They are measured on each prototype's body once and multiplied with the size. Rows are kept.
- Without a crown, `crown_base` is the height and `crown_radius` is 0. Curved faces are refused.
- **Attached parts** don't count. They are rows of their own, with their own size.
- Trunk diameters aren't measured: the user gives them with `column.by_text`, times the size.

### `stand.layers`: items, area (float, m²), layer (float = 1, metres), leaf_density (float), leaf_densities (column, optional), crown (text = "crown") → `items`

- One row for each layer of height above the plants' feet, up to the highest plant.
- **Columns:** `from` and `to` in metres, `crown` (m³ of crown in a m³ of air) and `leaf_area_density` (m² of leaves in a m³ of air).
- **How:**
  - The crown of a prototype is everything above the lowest point of the faces with the class `crown`.
  - The crown's volume below a height is added up once for each prototype. A plant of size s has s³ times the volume that its prototype has below the height divided by s.
  - `leaf_density` is the leaf area in a m³ of crown. `leaf_densities` gives each plant a number of its own and replaces it.
- **Id:** from the node and the number of the layer. **Draw key:** from that number alone.
- **Refused:** a prototype that has a crown and isn't closed, or that has curved faces, an area or a layer that isn't above 0, a leaf density below 0, and more than 1,000 layers. A prototype without a crown counts as 0.
- **Crowns that overlap** count twice, as leaves do.
- **Sums** are added in the order of the ids.
- **What "per hectare" refers to** is the `area` that is given. The outline of a stand has its clearings and its road in it, so the numbers are averages over all of it.
