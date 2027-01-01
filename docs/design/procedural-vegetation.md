# Woods and hedges in a procedural graph

Status: **built** by [plan 8](../plans/2026-12-27-vegetation-stand.md) on 2026-12-28 ([outcome](../plans/2026-12-27-vegetation-stand-outcome.md)). For people who build graphs. You don't need to know the plan.

A graph scatters thousands of trees and shrubs over a piece of ground. It keeps them apart, keeps them away from roads and clearings, and writes down the numbers of the stand: heights, trunks, crowns and leaves.

- [The example](#the-example) is a wood of oaks, pines and hazels. All numbers on this page were measured with it.
- [Recipes](#recipes) says how to get a denser wood, crowns that overlap, young trees and other species.
- [Why is a plant missing?](#why-is-a-plant-missing) is the question that comes up most.
- What a graph is and how to write one: [procedural-ir-text.md](procedural-ir-text.md) for texts, and the script in [procedural-terrain.md](procedural-terrain.md#a-complete-example) for documents.
- Every op with its inputs and errors: [ops.md](../plans/2026-12-27-vegetation-stand/ops.md). The columns of placed parts: [procedural-placements.md](procedural-placements.md).

## The example

The files are in `source/ubertopo/tests/data/proc/`:

| File | What it is |
|---|---|
| `stand.graph.txt` | The graph of the wood |
| `stand.values.txt` | Its numbers for a tile of 600 m × 600 m |
| `stand.large.values.txt` | Its numbers for a tile of 2 km × 2 km |
| `hedge.graph.txt`, `hedge.values.txt` | A hedge along a line, with nest boxes |

The example tile contains hills, a road with two bends, a clearing and a power line. The wood stands inside an outline that is a little smaller than the tile. These are the results:

| | 600 m | 2 km |
|---|---|---|
| Seedlings at first | 40,000 | 444,430 |
| After the plants that stood too close are taken out | 5,278 | 58,346 |
| At the end | 3,198 | 39,744 |
| Plants on a hectare | 103 | 110 |
| Share of the ground that is under crowns | 39% | 42% |

- The example produces an open wood. A closed forest usually has more than twice as much leaf area ([more](#what-the-numbers-are-worth)).
- **The graph has five outputs:** `tile` (the ground with its road), `plants`, and three tables with numbers: `stand`, `species` and `layers`.

## The order of the nodes

| Step | Definition in the text | What it does |
|---|---|---|
| 1. Species | `d2`, used by `91` to `93` | Makes the bodies: three shapes for each species, in a table of prototypes |
| 2. Seedlings | `d3`, used by `101` | Puts one point into each cell of a grid. Each point gets a species and a size. Then the plants that stand too close to a stronger one are taken out |
| 3. Masks | `d4`, used by `102` | Takes out the plants outside the outline, in the clearing, near the power line, near the road, and where the noise is low |
| 4. Placing | `d6`, used by `103` | Lifts each plant to the ground, turns it, and gives it one of its three shapes |
| 5. Record | `d8`, used by `104` | Measures the plants and adds up |

Build the graph in the order shown, because of the following reasons:

- **The size and the species come before the spacing,** because the room that a plant needs depends on both.
- Run the spacing step before the masks. A mask can then only remove plants, and the other plants keep their positions.
  - The other way round, a moved road would also change plants up to about 30 m away from it, since plants that go make room for others.
  - It also would have to compare all plants again.
- Apply the noise mask after all other masks. People change the noise limit more often than other values, and such a change reruns only one `logic` node.
- **The shape is looked up at the end.** Changing the shape of a tree then runs neither the spacing nor the masks again.
- **The masks come before the placing,** so that heights and turns are only worked out for plants that stay.

**Nothing depends on the order of the rows,** and a plant's random choices don't depend on its neighbours. The same plant has the same id, place, size, species and turn as long as the seedlings stay the same.

## The knobs

The addresses are those of the values text. `d9/101.2` is the input 2 of the node 101 in the definition `d9`.

| Knob | Address | In the example | What it changes |
|---|---|---|---|
| Area with seedlings | `d9/51.corners` | the tile | Only the plants near the edge that moved |
| Outline of the wood | `d9/52.corners` | | Which plants stay, and the area that the record divides by |
| Clearing, power line | `d9/53.corners`, `d9/54.points` | | Which plants stay |
| Distance between seedlings | `d9/101.2` | 3 m | **Everything.** Each distance is a grid of its own, so all plants are new |
| Seed of the seedlings | `d9/101.3` | 1 | Everything: places, species and sizes |
| Smallest and largest size | `d9/101.4`, `d9/101.5` | 0.7 and 1.3 | All sizes a little. Some plants go and others come |
| Species with their shares | `d3/102.choices` | 0.4, 0.3, 0.3 | The species of some plants, and what stands around them |
| Radius for the spacing | `d3/104.numbers` | 4, 3 and 1.5 m | How much room a plant of size 1 takes |
| Size of the noise's hills | `d4/101.size` | 60 m | Where the glades are |
| Octaves of the noise | `d4/101.octaves` | 3 | How rough the edges of the glades are |
| Limit for the noise | `d9/102.6` | −0.2 | How much of the ground is glades |
| Seed of the noise | `d9/102.9` | 1 | Where the glades are |
| Distance from the road | `d9/102.7` | 3 m | Which plants stay |
| Distance from the power line | `d9/102.8` | 8 m | Which plants stay |
| Seed of the placing | `d9/103.4` | 1 | Only shapes and turns. All plants stay where they are |
| Thickness of the layers | `d9/104.3` | 1 m | Only the table `layers` |

**How many plants change with one knob,** on the tile of 600 m. The numbers are shares of the 5,278 plants after the spacing:

| Change | Plants that go | What the others do |
|---|---|---|
| Share of the oaks 0.40 → 0.41 | 3.3% | 0.2% get another species |
| Largest size 1.30 → 1.31 | 5.1% | Nearly all get a size that is a little different |
| Radius of the oaks 4.0 → 4.1 m | 15.1% | Stay as they are |
| Seed of the seedlings 1 → 2 | 86.1% | All have other places, sizes and species |
| Seedlings every 2, 4 or 5 m | 100% | – |
| Seed of the placing, any mask, any shape | none | Stay as they are |

- **Settle the seedlings first:** their distance, seed, species, sizes and radii. Then change the masks as often as you like.
- **The noise size 60 → 30 m** exchanges a fifth of the plants at the end: 688 of 3,198 go and 697 come.

## Species, sizes and spacing

- **`sample.lattice`** puts one random point into each cell of a fixed grid. The grid belongs to the world and not to the area, so another area leaves all points in place.
- **Each plant takes a circle** with the radius of its species times its size. In the example an oak takes 2.8 to 5.2 m and a hazel 1.05 to 1.95 m.
- **`prune.spacing`** begins with the largest circle and goes on to smaller ones. A plant stays if its circle overlaps none of those that stay already. Two circles may touch.
- **`priority`** decides who is stronger. The example uses the radius of the circle. Without `priority` the order is random and comes from `seed`.
- The removed plants are available in the output `rest`.

The species shares among the surviving plants differ from the shares that you type:

| | Oak | Pine | Hazel |
|---|---|---|---|
| Typed | 40% | 30% | 30% |
| After the spacing | 46.5% | 16.1% | 37.3% |

- Oaks have the largest circles, so they win. Hazels fit into the gaps. Pines lose against the oaks and are too large for the gaps.
- No formula predicts the surviving shares. Change the typed shares, check the table `species`, and correct the typed values.
- The numbers in `choices` are weights. They don't have to add up to 1.

Some ground always stays outside the spacing circles. In the example the circles cover 55% of it before the masks. Closer seedlings fill more of the gaps, but slowly. So the radius decides how dense the wood is, and not the noise or the seedlings.

## Recipes

All with the tile of 600 m. "Under crowns" counts ground below several crowns once. "Overlapping" is the share of plants whose crown runs into another one. The "Leaves" column gives the leaf area index, which counts the square metres of leaves above one square metre of ground.

### A denser wood, and crowns that overlap

Set the spacing radii smaller than the crown radii. The spacing radii have the largest effect on the density of the wood.

| Radii | Seedlings every | Noise | Plants | On a hectare | Under crowns | Overlapping | Closest trunks | Leaves | Time, memory |
|---|---|---|---|---|---|---|---|---|---|
| 4, 3, 1.5 (the example) | 3 m | yes | 3,198 | 103 | 39% | 17% | 2.3 m | 1.3 | 0.23 s, 24 MB |
| the same | 3 m | no | 4,102 | 132 | 50% | 18% | 2.3 m | 1.6 | 0.22 s, 26 MB |
| the same | 2 m | yes | 3,545 | 115 | 44% | 23% | 2.3 m | 1.4 | 0.32 s, 38 MB |
| the same | 1 m | yes | 4,152 | 134 | 49% | 33% | 2.3 m | 1.7 | 0.83 s, 106 MB |
| × 0.75: 3, 2.25, 1.125 | 3 m | yes | 5,326 | 172 | 58% | 93% | 1.8 m | 2.0 | 0.24 s, 32 MB |
| × 0.75 | 2 m | yes | 5,830 | 188 | 64% | 98% | 1.7 m | 2.4 | 0.32 s, 46 MB |
| × 0.75 | 2 m | no | 7,489 | 242 | 81% | 98% | 1.7 m | 3.1 | 0.34 s, 50 MB |
| × 0.5: 2, 1.5, 0.75 | 2 m | yes | 11,815 | 382 | 76% | 100% | 1.2 m | 4.6 | 0.40 s, 70 MB |
| × 0.5 | 2 m | no | 15,161 | 490 | 93% | 100% | 1.2 m | 5.8 | 0.43 s, 76 MB |

- **For a closed wood** begin with the radii × 0.75, seedlings every 2 m and no noise. Its basal area is 25 m² on a hectare. With × 0.5 it is 49 m², which is above the 25 to 40 m² of usual forests.
- **More seedlings help little.** Every 1 m instead of every 2 m gives 17% more plants, and the run takes 2.6 times as long.
- **Crowns run into each other then.** Each tree stays a body of its own, so bodies overlap in the picture and in a cut.
- **In the example 17% overlap** although the circles don't, because the crowns of some shapes are wider than the radius of their species: 4.4 m instead of 4 for the third oak.
- A closed wood on a tile of 2 km has 92,316 plants, and the run takes 3.0 s and 470 MB. With the radii × 0.5 it has 187,526 plants and takes 3.9 s and 508 MB. The run then reaches the limit of the cache, so every change becomes slower ([limits](#limits)).

### An open wood with glades

- To thin the wood, raise the noise limit. With 0.1 instead of −0.2 there are 1,410 plants, and 17% of the ground is under crowns.
- **To switch the noise off,** set the limit to −1. The [table below](#noise) says how much ground each limit leaves.
- The glades are empty and the wood between them stays as dense as before.

### Young trees

**Lower the smallest size.** With sizes from 0.2 instead of 0.7:

| Seedlings every | Plants | On a hectare | Under crowns | Mean height | Oak, pine, hazel |
|---|---|---|---|---|---|
| 3 m | 5,387 | 174 | 38% | 8.3 m | 40%, 24%, 37% |
| 2 m | 6,155 | 199 | 44% | | |

- Oaks are 2.4 to 20.8 m high now, and pines 3.0 to 26.0 m. Before, no oak was below 8.4 m.
- Small plants have small circles, so they fit into the gaps between the large ones. The crowns cover about as much ground as before.
- A small oak is an old one made smaller. For shapes of real young trees add a species of its own, such as `young oak`.

### Another species

It needs five changes. With birches as a fourth species (weight 0.2, radius 2 m, three shapes) the example has 3,389 plants, of 12 kinds.

1. Three outlines at the root, with `section.make`.
2. A further group node with `d2`, linked behind `93`. Its output goes into the placing in place of that of `93`.
3. A row in `d3/102.choices` with its share.
4. A row in `d3/104.numbers` with its radius.
5. A row in `d8/103.numbers` with the diameter of its trunk, and one in `d8/116.numbers` with the leaves in a cubic metre of its crown.

- **A list without the new name is refused:** `column.by_text: ... has the text "birch", which has no number`.
- Each name in the table of prototypes must consist of the species, a space and the shape number, for example `birch 1`.
- About 38% of the old plants went, because the birches take room and other plants win or lose against them.

### Another shape

- **To change one,** change its outline, for example `d9/61.corners`.
- **To have more or fewer than three for each species,** change `d2` and the list `d5/102.choices`. That list is the same for all species.
- **Check the numbers of the species too.** The radius for the spacing and the diameter of the trunk are typed and don't come from the outline.

## Noise

`field.noise` gives each plant a number from hills and hollows that don't repeat. A mask then keeps only the plants whose noise value is above a chosen limit.

- **`size`** is about the distance from one hill to the next.
- **`octaves`** adds smaller hills on top, each half as large and half as high as the ones before. They make the edges of the glades rougher. They hardly change the area.
- **The seed** gives other hills.

**Which share of the ground stays,** in percent:

| Octaves | −0.5 | −0.4 | −0.3 | −0.2 | −0.1 | 0 | 0.1 | 0.2 | 0.3 | 0.4 | 0.5 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 100 | 97 | 91 | 82 | 67 | 50 | 34 | 19 | 9 | 3 | 0 |
| 2 | 98 | 95 | 89 | 79 | 66 | 50 | 35 | 21 | 11 | 5 | 2 |
| 3 or more | 98 | 95 | 88 | 78 | 65 | 50 | 35 | 22 | 12 | 5 | 2 |

- All values lie between −1 and 1. With several octaves about half lie between −0.155 and 0.155.
- **On a small tile the share can differ,** because there are only a few hills. A tile of 600 m has about 100 hills of 60 m.
- **The noise belongs to the world.** A larger tile or another road doesn't move it.

## Why is a plant missing?

> A plant is missing because a stronger plant stood closer to it than their two radii together. "Stronger" means a higher priority. A later mask (a road or a clearing, for example) may have removed the stronger plant after the spacing step, so the gap can look as if it had no cause.

- **To see who took the room,** link the seedlings straight to the placing (`101 41` as the input 1 of `103`). Then all plants are shown that the masks take out.
- This rule causes the gaps beside a road or a clearing that look too large. The large trees that stood there are gone, and what they had pushed out doesn't come back. The graph accepts such gaps so that plants keep their positions when a road moves.
- **If all plants are missing,** look at the limits: a limit above `farthest` ([below](#roads-areas-and-lines)), a noise limit of 1, or an outline on the wrong side of the tile.

**How far does a change reach?**

| Change | Which plants can differ |
|---|---|
| A mask: a road, a clearing, a line, the noise | Only those that the mask itself takes or gives back |
| One point of the road moved by 30 to 40 m, on 2 km | 298 went and 266 came, all of them within 3 m of the old or the new road |
| The clearing moved by 31 m | 28 went and 35 came |
| The area with the seedlings, for example a smaller tile | Plants near the new edge: up to 17 m from it in the example |
| A plant's own size, species or radius | Its neighbours, their neighbours, and so on |

- **There is no upper limit for the last two.** In 100 stands of 1.2 km the farthest plant that changed was 33.5 m from the cut. With a random priority it was 21.7 m.
- **Don't let the priority follow the place,** such as "the farther west, the stronger". A change then ran 97 m through the wood.

## Roads, areas and lines

Each of these ops takes the table of plants and gives a column. `column.compare`, `logic` and `filter` make a mask of it.

| Op | Measures to | Gives |
|---|---|---|
| `query.inside` | An area, also with holes | True or false. A point on a side is inside |
| `query.distance` | A line, an area or other placed things, or the nearest of these | Metres. 0 inside an area |
| `corridor.clearance` | A road **with its slopes** | Metres to the nearest place of it. 0 on the road and its slopes |
| `water.at` | The shore of lakes and rivers ([guide](procedural-water.md#water-and-plants)) | Metres to the nearest shore. 0 in the water |

- **All distances are level,** as on a map. The height of a power line doesn't count.
- **They are measured from the middle of the trunk and not from the crown.** An oak of the example has a crown of up to 5.7 m, so 3 m from the slope of a road its crown can hang over it by 2.7 m.
  - **To keep the crowns out too,** give `column.compare` a column as its limit `b`: the radius of the widest crown of the species times the size. Tried with the road of the example, 15 plants went and 9 smaller ones came.
- **Bends** are right to 1 mm.

If you set a limit above `farthest`, no plants remain.
- The ops measure up to `farthest`, which is 50 m if you don't change it. Everything that is farther away gets the next number above `farthest`.
- So "more than 60 m from the line" with `farthest` = 50 is never true, and no plant stays. There is no message.
- Set `farthest` to the limit or more. Much more makes the op slow: for a line of 6,000 pieces, any distance took 25 times as long as 50 m.

**At the edge of the tile** the clearance also counts the road for at least 8 m beyond the tile. If a road leaves the tile at less than about 20° to the edge, a plant can still be closer to the road outside than you asked for.

**The heights come from the ground without the road.** Keep plants off the slopes (a limit of 0 or more with "greater"), or they stand at the old height of the ground.

## Plants

A plant is an outline that is turned about an upright axis (`section.make`, `revolve`). Its corners go from the foot of the trunk to the top. In the group `d1` it becomes a finished body with the materials `bark` and `leaves`.

- Model each plant as one closed body, with a single outline for the trunk and the crown. Begin and end it on the axis (x = 0), so that no hole is left. `stand.layers` refuses a crown that isn't closed.
- **Name the parts.** The `class` of a corner belongs to the faces from there to the next corner: `trunk` or `crown`. The record needs to know what the crown is.
- Start each trunk below the ground, by 0.3 m for the trees and by 0.1 m for the hazels. On a slope the lower side of the trunk would hang in the air otherwise. Heights count from the ground all the same.
- **At least 100 triangles.** A body that is drawn 8 times or more is drawn as a copy, which costs far less than a mesh of all plants. That needs at least 100 triangles and one closed solid space.
  - An outline of c corners that begins and ends on the axis has n × (2c − 4) − 2 triangles with n sides.
  - The outlines of the example have 7 corners. With 16 sides that is 158 triangles, with 12 sides 118, and with 10 sides 98. **With 10 sides no plant is a copy any more,** and the mesh has 313,404 triangles.
- **Take 16 sides or 12.** Fewer sides also have less volume. The leaf area of the example is 1.28 with 16 sides, 1.25 with 12, 1.18 with 8 and 1.30 with 24.
- **Make the prototypes at the root** and pass them into the groups. A group at another depth would make them again.

## Sizes

- **The column `scale`** has the size of each plant: 1 is as large as its prototype, the same in all directions. It can be from 0.01 to 100. Another size is refused, with the row.
- **Set it before the spacing** and multiply the radius by it, as the example does.
- **What grows with it:** height, crown, trunk, the part below the ground, and the places of connectors.
- **What doesn't:** a part that is attached to a plant, such as a nest box. It stands at the right place and keeps its own size.
- **Curved faces look coarser when they are enlarged.** A body is split into triangles once, for size 1. The edges of curved ground are up to 1.6 cm off then, and 31 cm at the size 20. The plants of the example have only flat faces.
- More: [Size](procedural-placements.md#size).

## A hedge

`hedge.graph.txt` puts shrubs along a line. It needs no spacing, no masks and no ground.

| Step | Ops |
|---|---|
| 1. A line | `curve.polyline` with three points |
| 2. Places every 0.8 m | `curve.stations` with `spread` = `even` |
| 3. A size and a turn for each | `random.value` into the column `scale`, `random.turn`, `place.turn` |
| 4. A shrub at each place | `place.at` |
| 5. A nest box on every tenth shrub | `filter` by `number`, `place.connectors`, `place.at`, `place.mate` |

- **The crowns are 1.2 m wide and 0.8 m apart,** so they grow into each other. That is what makes it a hedge.
- **For a denser hedge** make `spacing` smaller (`d2/12.spacing`). For a wilder one make the range of sizes wider (`d2/13.from`, `d2/13.to`).
- **The boxes keep their size** and touch the crown of their shrub, whatever its size.
- **It follows its line and not the ground.** On hills, take the heights with `ground.height` and shift the stations with `place.offset` before the shrubs are placed, as the wood does.

## The record

Three tables. `stand` has one row for the whole wood and `species` has one for each species, with the same columns:

| Column | Unit | What it is |
|---|---|---|
| `count` | | Number of plants |
| `stems_per_hectare` | 1/ha | Plants divided by the area of the outline |
| `crown_cover` | | Area of all crowns divided by the area of the outline |
| `height_…` | m | From the ground to the top |
| `trunk_diameter_…` | m | The typed diameter of the species times the size |
| `crown_base_…` | m | From the ground to the lowest point of the crown |
| `crown_area_…` | m² | A circle with the radius of the crown at its widest |

- **Each `…` stands for five columns:** `sum`, `min`, `max`, `mean` and `sd`. `sd` is the standard deviation of all plants (divided by n, not by n − 1).
- **`species`** also has the column `species`.
- **The table `plants`** has the row of each plant: `frame`, `scale`, `species` and its prototype.

`layers` has one row for each metre of height:

| Column | Unit | What it is |
|---|---|---|
| `from`, `to` | m | The layer, measured from the ground at each plant |
| `crown` | m³/m³ | Volume of the crowns in a cubic metre of air |
| `leaf_area_density` | m²/m³ | Area of the leaves in a cubic metre of air |

**What counts and what doesn't:**
- The values `crown_cover` and `layers` count overlapping crowns twice. A dense wood can therefore give a `crown_cover` above 1, for example 1.8 where crowns shade 93% of the ground.
- **The circle is a little too large.** A crown with 16 sides covers 2.6% less.
- The measured area covers the whole outline, including the clearing, the road, the strip under the power line and all glades.
- The tool counts as crown every part of the body above the lowest point of the crown's faces, so the piece of trunk inside the crown counts too.
- No value counts the part of the trunk that lies below the ground.
- **Nest boxes and other attached parts don't count.**
- To get the leaf area index, multiply `leaf_area_density` by the layer thickness and add the products of all layers.
- **Not in the record:** the basal area. It is the sum of π/4 × diameter², divided by the area.

### What the numbers are worth

No source supports the trunk diameters, the leaf area in a cubic metre of crown (0.55, 0.8 and 0.7 m²) or the species shares. All of these values are plausible guesses, and results computed from them are no more reliable.

| | The example, 600 m | What closed forests usually have |
|---|---|---|
| Leaf area index | 1.3 | 3 to 6 |
| Basal area | 10.5 m²/ha | 25 to 40 m²/ha |

- The right column is general knowledge. No table was looked up.
- **Before you use the numbers in a simulation,** take diameters, leaves and shares from a source. They are values in the graph.
- The example has no undergrowth, and it models a hazel as a single stem although a hazel has many thin stems.

## Limits

| What | Limit | What happens |
|---|---|---|
| Cells in the box round the area with seedlings | 4,000,000: 6 km × 6 km with a seedling every 3 m, 2 km × 2 km with one every metre | `sample.lattice` refuses |
| Distance between seedlings | At least 0.1 m | Refused |
| Rows in a table | 16,777,216 | The run fails |
| Memory of all values of a run | 2 GB | The run fails |
| Memory of the cache | 512 MB. After a first run the 2 km example has 255 MB, and after a few changes the cache is full | Old results are thrown out, and changes take longer |
| Steps of `prune.spacing` | A billion, or 1,000 for each row if that is more. The example needs about 10 for each row | Refused after about 5 s: too many small circles lie round large ones that come later. Let large radii go first |
| Octaves, size of the noise | 1 to 16, at least 0.01 m | Refused |
| Layers | 1,000 | Refused |
| Copies in a block, and in a scene of forgedcc | 1,048,576 | A kind of plant that would go beyond it is drawn in the mesh, as a whole |
| Faces of a block, with those of all copies | 16,777,216. A plant of the example has 81, so that is about 200,000 plants | The block shows nothing and says why |
| Copies that a cut view of forgedcc goes through | 20,480 | Some of the cut plants are left out, with a warning |

- **`stand.measure` and `stand.layers` refuse bodies with curved faces.** A turned outline has only flat ones.
- **A part can't have a size that differs by direction.**

## Times

A desktop computer with 16 threads, release build, the example with its record:

| | 600 m, graph | 2 km, graph | 2 km, in a document |
|---|---|---|---|
| First run | 0.24 s | 1.5 s | 2.4 s |
| Another limit for the noise | 22 ms | 0.23 s | 0.39 s |
| Another shape of the oaks | 18 ms | 0.11 s | 0.27 s |
| The road moved | 0.15 s | 0.62 s | 1.2 s |
| Layers of another thickness | | 10 ms | |
| Memory | 24 MB | 255 MB | 265 MB |

- "In a document" is an update of a block with the wood and its ground. It includes the triangles of the ground and the list of the copies.
- "Graph" has the road fitted, but not put into the ground.
- Moving a road takes longer than any other change. In a document the program spends 0.25 s on fitting the road to the ground, 0.32 s on putting the road into the ground, and 0.36 s on the mesh and the copies. The plants themselves take about 0.15 s.
- The times can double when the machine is busy.
- **To work faster,** try the road on a tile of 600 m first.
- **All outputs of a graph run,** also those that the block doesn't show.
- A change to the seedlings reruns the whole wood, while the road stays cached.
