# The site as a graph

Part of [plan 9](../2026-12-28-small-site.md). **Built** in [stage 5](../2026-12-28-small-site-outcome/stage-5-site.md), with `corridor.keep_clear` from [stage 5b](../2026-12-28-small-site-outcome/stage-5b-roads.md).

- The whole graph is a test file: `source/ubertopo/tests/data/proc/small_site.graph.txt`, with its values in `small_site.values.txt`. `tests/support/site_bench.h` makes both, and `test_small_site --write` writes them.
- It has 13 definitions. Those that are new or show something new are below, word for word.
- **Since 2026-12-30 the drive joins the road,** and the graph has more nodes than shown here ([plan](../2026-12-30-drive-joins-road.md#the-example)). Later that day the gate got its width from the drive ([guide](../../design/procedural-sites.md#make-the-drive-and-the-gate-wider)).
- [What changed since draft 2](#what-changed-since-draft-2) is at the end.
- The ops `row.number`, `row.seed`, `place.points`, `place.joint`, `assembly.place`, `terrain.level`, `terrain.level_along`, `ground.drape` and `corridor.keep_clear` are the [new ones](ops.md). All others exist.
- The labels `d1` to `d13` come from the canonical order of the text. The numbers of the nodes are those of draft 2 where a node stayed.

## The definitions

| Definition | What it makes | Where it is from |
|---|---|---|
| `d1` | One building | The kept text `building-1`, with one more output, 33: the prototype |
| `d2` | A building for one row of a table. It runs once for each row | New |
| `d3`, `d4` | A part from an outline that follows a line, and a round part | New, three nodes each |
| `d5` | **The compound:** level places, buildings, fence, gate, four masts, lamps, drive | New |
| `d6` to `d9`, `d11`, `d12` | Plants: prototypes, points, masks, placing | The graph `stand` of plan 8. `d8` also writes the column `crown`, the radius that it already computes for the spacing |
| `d10` | Takes plants away whose crown comes too close to a line or to placed parts | New, ten nodes of existing ops |
| `d13` | The root: heights, road, compound, plants | New |

Groups are nested three deep: root, compound, building for a row, building.

## What feeds what

| Step | Nodes | Result |
|---|---|---|
| 1. Heights, and the road's line on them | root 16, 21, 22 | |
| 2. The ground beside the road's line is made level across | root 23 | So the drive meets the road at its height |
| 3. A table of places, with a width, a depth and a number of storeys for each name | compound 10 to 17, 20 | `office`, `store`, `guard`, `entrance` |
| 4. Level ground under those with a 1 in column 20 | 18 to 23 | The guard's hut stands on the level place of the entrance |
| 5. The drive's line on this ground, and its bed, which keeps the places that have a building | 120, 121, 125, 127, 128 | The final ground, output 301 |
| 5b. The drive's line once more, on the final ground and 10 cm above it | 126, 123, 124 | The drive's body |
| 6. Buildings: rows with storeys, then `d2` for each row | 24 to 39 | A column of three prototypes. Node 39 turns each place by the frame that the building's body was made in |
| 7. Fence: the sheet follows the draped line, posts stand on the plan's line | 40 to 51 | |
| 8. Gate: two posts, a leaf on each, one number opens both | 60 to 74 | `place.joint` |
| 9. One mast at the origin: pole, pan unit, camera | 83 to 96, 141 to 143 | Two joints in a chain |
| 9b. Four places near the corners, each with its pan and tilt, and a copy of the mast at each | 80 to 82, 144 to 149 | `assembly.place` with `poses`, output 309 |
| 10. Lamps: one lamp from two parts, copied to six places | 100 to 114 | `assembly.place` |
| 11. The road, fitted to the ground. It has to stay 4 m away from the places of step 4 | root 41, 46 | The compound gives these places with their sizes: outputs 310 to 312 |
| 12. Ground body, the road cut into it, plants | root 17, 42 to 116 | |

## The building for one row

```
def d2 group
  in 1 row "row"
  in 2 int "seed"
  in 3 string "wall_material"
  out 41 proto "prototype"
  out 42 frame "frame"
  node 101 row.number
    param name "width"
    row = in 1
  node 102 row.number
    param name "depth"
    row = in 1
  node 103 row.number
    param name "storeys"
    row = in 1
  node 104 row.number
    param name "spacing"
    row = in 1
  node 105 row.seed
    param name "building"
    row = in 1
    seed = in 2
  node 111 corner.add
    before = none
    key = value
    x = value
    y = value
    ring = value
  node 112 corner.add
    before = 111 items
    key = value
    x = 101 value
    y = value
    ring = value
  node 113 corner.add
    before = 112 items
    key = value
    x = 101 value
    y = 102 value
    ring = value
  node 114 corner.add
    before = 113 items
    key = value
    x = value
    y = 102 value
    ring = value
  node 121 group d1
    1 = 114 items
    2 = 103 value
    3 = value
    4 = value
    5 = value
    6 = value
    7 = value
    8 = value
    9 = value
    10 = 104 value
    11 = value
    12 = value
    13 = value
    14 = value
    15 = value
    16 = value
    17 = value
    18 = 105 seed
    19 = value
    20 = value
    21 = in 3
    22 = value
    23 = value
    24 = value
  result 41 = 121 33
  result 42 = 121 34
```

## The compound

```
def d5 group
  in 1 terrain "terrain"
  in 2 int "seed"
  in 3 float "gate_angle"
  out 301 terrain "terrain"
  out 302 assembly "parts"
  out 303 assembly "lamps"
  out 304 curve "fence"
  out 305 coll "buildings"
  out 306 curve "drive"
  out 307 coll "lamp_places"
  out 308 coll "mast_places"
  out 309 assembly "masts"
  out 310 coll "level_places"
  out 311 column "level_widths"
  out 312 column "level_depths"
  node 10 place.points
    before = none
  node 11 attr.get
    param name "key"
    items = 10 items
  node 12 column.by_text
    keys = 11 values
    before = none
  node 13 column.by_text
    keys = 11 values
    before = none
  node 14 column.by_text
    keys = 11 values
    before = none
  node 15 attr.set
    param name "width"
    items = 10 items
    values = 12 values
  node 16 attr.set
    param name "depth"
    items = 15 items
    values = 13 values
  node 17 attr.set
    param name "storeys"
    items = 16 items
    values = 14 values
  node 18 ground.height
    terrain = in 1
    at = 17 items
  node 19 place.offset
    items = 17 items
    by = none
    heights = 18 height
  node 20 column.by_text
    keys = 11 values
    before = none
  node 21 column.compare
    param op greater
    a = 20 values
    b = none
    number = value
  node 22 filter
    items = 19 items
    flags = 21 flags
  node 23 terrain.level
    terrain = in 1
    places = 22 match
    widths = 12 values
    depths = 13 values
    slope = value
  node 24 column.compare
    param op greater
    a = 14 values
    b = none
    number = value
  node 25 filter
    items = 38 items
    flags = 24 flags
  node 26 ground.height
    terrain = 125 terrain
    at = 25 match
  node 27 place.offset
    items = 25 match
    by = none
    heights = 26 height
  node 28 group d2
    1 = 27 items
    2 = in 2
    3 = value
  node 29 attr.set
    param name "prototype"
    items = 27 items
    values = 28 41
  node 30 column.math
    param op mul
    a = 12 values
    b = none
    number = value
  node 31 column.math
    param op mul
    a = 13 values
    b = none
    number = value
  node 32 column.math
    param op mul
    a = 12 values
    b = none
    number = value
  node 33 column.vec3
    x = 30 values
    y = 31 values
    z = 32 values
  node 34 column.frame
    at = 33 values
    x = none
    z = none
    x_axis = value
    z_axis = value
  node 35 place.turn
    items = 29 items
    by = none
    each = 34 values
  node 36 place.at
    frames = 39 items
    prototype = none
    mirror = value
  node 37 column.by_text
    keys = 11 values
    before = none
  node 38 attr.set
    param name "spacing"
    items = 17 items
    values = 37 values
  node 39 place.turn
    items = 35 items
    by = none
    each = 28 42
  node 40 curve.polyline
    before = none
    closed = value
  node 41 ground.drape
    terrain = 125 terrain
    curve = 40 curve
    step = value
    above = value
  node 42 section.make
    before = none
    closed = value
  node 43 group d3
    1 = 42 section
    2 = 41 curve
    3 = value
    4 = none
  node 44 frame.make
    at = value
    x = value
    z = value
  node 45 place.set
    prototype = 43 41
    frame = 44 frame
    mirrored = value
    key = value
  node 46 curve.stations
    curve = 40 curve
    spacing = value
    anchor = value
  node 47 ground.height
    terrain = 125 terrain
    at = 46 items
  node 48 place.offset
    items = 46 items
    by = none
    heights = 47 height
  node 49 section.make
    before = none
    closed = value
  node 50 group d4
    1 = 49 section
    2 = value
    3 = value
    4 = none
  node 51 place.at
    frames = 48 items
    prototype = 50 41
    mirror = value
  node 60 place.points
    before = none
  node 61 ground.height
    terrain = 125 terrain
    at = 60 items
  node 62 place.offset
    items = 60 items
    by = none
    heights = 61 height
  node 63 section.make
    before = none
    closed = value
  node 64 group d4
    1 = 63 section
    2 = value
    3 = value
    4 = 165 items
  node 65 place.at
    frames = 62 items
    prototype = 64 41
    mirror = value
  node 66 place.connectors
    items = 65 items
    name = value
  node 67 section.make
    before = none
    closed = value
  node 68 curve.polyline
    before = none
    closed = value
  node 69 group d3
    1 = 67 section
    2 = 68 curve
    3 = value
    4 = 166 items
  node 70 place.at
    frames = 66 items
    prototype = 69 41
    mirror = value
  node 71 attr.get
    param name "key"
    items = 70 items
  node 72 column.by_text
    keys = 71 values
    before = none
  node 73 column.math
    param op mul
    a = 72 values
    b = none
    number = in 3
  node 74 place.joint
    param type revolute
    items = 70 items
    parents = 65 items
    connector = value
    parent_connector = value
    offset = value
    offsets = none
    value = value
    values = 73 values
    least = value
    leasts = none
    most = value
    mosts = none
    name = value
    names = 71 values
  node 80 place.points
    before = none
  node 81 ground.height
    terrain = 125 terrain
    at = 80 items
  node 82 place.offset
    items = 80 items
    by = none
    heights = 81 height
  node 83 section.make
    before = none
    closed = value
  node 84 group d4
    1 = 83 section
    2 = value
    3 = value
    4 = 167 items
  node 85 place.set
    prototype = 84 41
    frame = 44 frame
    mirrored = value
    key = value
  node 86 place.connectors
    items = 85 items
    name = value
  node 87 section.make
    before = none
    closed = value
  node 88 group d4
    1 = 87 section
    2 = value
    3 = value
    4 = 169 items
  node 89 place.at
    frames = 86 items
    prototype = 88 41
    mirror = value
  node 90 place.joint
    param type revolute
    items = 89 items
    parents = 85 items
    connector = value
    parent_connector = value
    offset = value
    offsets = none
    value = value
    values = none
    least = value
    leasts = none
    most = value
    mosts = none
    name = value
    names = none
  node 91 place.connectors
    items = 90 items
    name = value
  node 92 section.make
    before = none
    closed = value
  node 93 curve.polyline
    before = none
    closed = value
  node 94 group d3
    1 = 92 section
    2 = 93 curve
    3 = value
    4 = 170 items
  node 95 place.at
    frames = 91 items
    prototype = 94 41
    mirror = value
  node 96 place.joint
    param type revolute
    items = 95 items
    parents = 90 items
    connector = value
    parent_connector = value
    offset = value
    offsets = none
    value = value
    values = none
    least = value
    leasts = none
    most = value
    mosts = none
    name = value
    names = none
  node 100 section.make
    before = none
    closed = value
  node 101 group d4
    1 = 100 section
    2 = value
    3 = value
    4 = 171 items
  node 102 place.set
    prototype = 101 41
    frame = 44 frame
    mirrored = value
    key = value
  node 103 place.connectors
    items = 102 items
    name = value
  node 104 section.make
    before = none
    closed = value
  node 105 curve.polyline
    before = none
    closed = value
  node 106 group d3
    1 = 104 section
    2 = 105 curve
    3 = value
    4 = 172 items
  node 107 place.at
    frames = 103 items
    prototype = 106 41
    mirror = value
  node 108 place.mate
    param type fastened
    items = 107 items
    parents = 102 items
    connector = value
    parent_connector = value
    offset = value
    offsets = none
  node 109 assembly.add
    before = none
    name = value
    items = 102 items
  node 110 assembly.add
    before = 109 parts
    name = value
    items = 108 items
  node 111 place.points
    before = none
  node 112 ground.height
    terrain = 125 terrain
    at = 111 items
  node 113 place.offset
    items = 111 items
    by = none
    heights = 112 height
  node 114 assembly.place
    parts = 110 parts
    frames = 113 items
    before = none
  node 120 curve.polyline
    before = none
    closed = value
  node 121 ground.drape
    terrain = 23 terrain
    curve = 120 curve
    step = value
    above = value
  node 122 section.make
    before = none
    closed = value
  node 123 group d3
    1 = 122 section
    2 = 126 curve
    3 = value
    4 = none
  node 124 place.set
    prototype = 123 41
    frame = 44 frame
    mirrored = value
    key = value
  node 125 terrain.level_along
    terrain = 23 terrain
    curve = 121 curve
    width = value
    slope = value
    above = value
    keep = 128 items
    keep_widths = 12 values
    keep_depths = 13 values
  node 126 ground.drape
    terrain = 125 terrain
    curve = 120 curve
    step = value
    above = value
  node 127 ground.height
    terrain = 23 terrain
    at = 25 match
  node 128 place.offset
    items = 25 match
    by = none
    heights = 127 height
  node 131 assembly.add
    before = none
    name = value
    items = 36 items
  node 132 assembly.add
    before = 131 parts
    name = value
    items = 45 items
  node 133 assembly.add
    before = 132 parts
    name = value
    items = 51 items
  node 134 assembly.add
    before = 133 parts
    name = value
    items = 65 items
  node 135 assembly.add
    before = 134 parts
    name = value
    items = 74 items
  node 136 assembly.add
    before = 135 parts
    name = value
    items = 124 items
  node 141 assembly.add
    before = none
    name = value
    items = 85 items
  node 142 assembly.add
    before = 141 parts
    name = value
    items = 90 items
  node 143 assembly.add
    before = 142 parts
    name = value
    items = 96 items
  node 144 attr.get
    param name "key"
    items = 82 items
  node 145 column.by_text
    keys = 144 values
    before = none
  node 146 attr.set
    param name "pan"
    items = 82 items
    values = 145 values
  node 147 column.by_text
    keys = 144 values
    before = none
  node 148 attr.set
    param name "tilt"
    items = 146 items
    values = 147 values
  node 149 assembly.place
    parts = 143 parts
    frames = 148 items
    before = none
  node 165 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 166 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 167 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 168 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 169 connector.add
    before = 168 items
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 170 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 171 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 172 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  result 301 = 125 terrain
  result 302 = 136 parts
  result 303 = 114 parts
  result 304 = 40 curve
  result 305 = 27 items
  result 306 = 120 curve
  result 307 = 113 items
  result 308 = 148 items
  result 309 = 149 parts
  result 310 = 22 match
  result 311 = 12 values
  result 312 = 13 values
```

## Part of the root

The other nodes are those of the stand and of the terrain with a road.

```
  node 16 terrain.grid
    spacing = value
    margin = value
  node 17 terrain.body
    terrain = 18 301
    block = value
    material = value
    depth = value
    earth = value
  node 18 group d5
    1 = 23 terrain
    2 = value
    3 = value
  node 21 curve.alignment
    before = none
  node 22 ground.follow
    terrain = 16 terrain
    curve = 21 curve
    spacing = value
    above = value
  node 23 terrain.level_along
    terrain = 16 terrain
    curve = 22 curve
    width = value
    slope = value
    above = value
    keep = none
    keep_widths = none
    keep_depths = none
  node 41 corridor.fit
    terrain = 18 301
    curve = 22 curve
    lanes = 34 lanes
    cut = value
    fill = value
    verge = value
    limit = value
    step = value
    material = value
  node 42 corridor.place
    ground = 17 body
    corridor = 46 corridor
  node 46 corridor.keep_clear
    corridor = 41 corridor
    places = 18 310
    widths = 18 311
    depths = 18 312
    distance = value
  node 103 group d10
    1 = 102 41
    2 = 18 306
    3 = value
    4 = 18 305
    5 = value
  node 105 group d10
    1 = 103 41
    2 = 18 306
    3 = value
    4 = 18 307
    5 = value
  node 106 group d10
    1 = 105 41
    2 = 18 306
    3 = value
    4 = 18 308
    5 = value
  node 113 group d10
    1 = 112 41
    2 = 18 306
    3 = value
    4 = 18 305
    5 = value
  node 114 group d10
    1 = 113 41
    2 = 18 306
    3 = value
    4 = 18 307
    5 = value
  node 116 group d10
    1 = 114 41
    2 = 18 306
    3 = value
    4 = 18 308
    5 = value
  result 2 = 18 302
  result 3 = 18 303
  result 6 = 18 309
```

- Values of the root for the compound: seed 7, gate opened by 60 degrees. The pan and tilt of each mast are in the lists of nodes 145 and 147.
- `corridor.keep_clear` gets a distance of 4 m, which is two samples of this ground. The masks of the plants in `d9` get their corridor from it too.
- The compound's outputs 304 to 308 (fence line, buildings, drive line, places of the lamps and of the masts) feed the masks of the plants.
- In `d10`, the input `beside` is the distance from the edge of the crown to the curve, and `around` that from the edge of the crown to the middle of a placed part:

| Kept clear | Trees | Shrubs | Distance from the middle or the line, to the crown |
|---|---|---|---|
| Drive, 5 m wide | 103 | 113 | 3 m |
| Buildings, half diagonal up to 11.7 m | 103 | 113 | 12.2 m |
| Lamps, arm 1.3 m long | 105 | 114 | 1.8 m |
| Masts | 106 | 116 | 1 m |
| Fence and gate posts | `d9` | `d9` | From the trunk, as in plan 8: 5 m for trees, 3.5 m for shrubs (draft 1 had 3) |

## Plants that keep their crowns clear

Nodes 108 and 109 of `d8` changed, and `d10`:

```
  node 108 prune.spacing
    items = 109 items
    radius = value
    radii = 107 values
    priority = 107 values
    seed = in 3
  node 109 attr.set
    param name "crown"
    items = 106 items
    values = 107 values

def d10 group
  in 1 coll "plants"
  in 2 curve "curve"
  in 3 float "beside"
  in 4 coll "places"
  in 5 float "around"
  out 41 coll "plants"
  node 101 query.distance
    points = in 1
    curve = in 2
    area = none
    places = none
    farthest = value
  node 102 column.compare
    param op greater
    a = 111 values
    b = none
    number = in 3
  node 103 filter
    items = in 1
    flags = 102 flags
  node 104 query.distance
    points = 103 match
    curve = none
    area = none
    places = in 4
    farthest = value
  node 105 column.compare
    param op greater
    a = 113 values
    b = none
    number = in 5
  node 106 filter
    items = 103 match
    flags = 105 flags
  node 110 attr.get
    param name "crown"
    items = in 1
  node 111 column.math
    param op sub
    a = 101 values
    b = 110 values
    number = value
  node 112 attr.get
    param name "crown"
    items = 103 match
  node 113 column.math
    param op sub
    a = 104 values
    b = 112 values
    number = value
  result 41 = 106 match
```

## Values of the building for a row and of the compound

The four corners in `d2` are left out.

```
value d2/121.3 3.5
value d2/121.4 3
value d2/121.5 0.9
value d2/121.6 "a"
value d2/121.7 0.5
value d2/121.8 1.1
value d2/121.9 2.2
value d2/121.11 0.5
value d2/121.12 1.2
value d2/121.13 1.4
value d2/121.14 0.9
value d2/121.15 0.5
value d2/121.16 2.1
value d2/121.17 0.2
value d2/121.19 0.15
value d2/121.20 -1
value d2/121.22 0.36
value d2/121.23 0.25
value d2/121.24 1
list d5/10.points place_point 4 key x y direction
  row "office" -10 25 0
  row "store" 30 26 90
  row "guard" 19 -3 0
  row "entrance" 12 -6 0
list d5/12.numbers text_number 4 text number
  row "office" 16
  row "store" 20
  row "guard" 4
  row "entrance" 22
list d5/13.numbers text_number 4 text number
  row "office" 10
  row "store" 12
  row "guard" 4
  row "entrance" 14
list d5/14.numbers text_number 4 text number
  row "office" 2
  row "store" 1
  row "guard" 1
  row "entrance" 0
list d5/20.numbers text_number 4 text number
  row "office" 1
  row "store" 1
  row "guard" 0
  row "entrance" 1
value d5/21.number 0.5
value d5/23.slope 0.5
value d5/24.number 0.5
value d5/28.3 "brick"
value d5/30.number -0.5
value d5/31.number -0.5
value d5/32.number 0
value d5/34.x_axis 1 0 0
value d5/34.z_axis 0 0 1
value d5/36.mirror true
list d5/37.numbers text_number 4 text number
  row "office" 2.5
  row "store" 4
  row "guard" 2
  row "entrance" 0
list d5/40.points waypoint 6 key x y z
  row "gate_right" 16.16 -10 0
  row "se" 45 -10 0
  row "ne" 45 40 0
  row "nw" -25 40 0
  row "sw" -25 -10 0
  row "gate_left" 7.84 -10 0
value d5/40.closed false
value d5/41.step 2
value d5/41.above 0
list d5/42.corners section_corner 4 key x y class
  row "a" -0.02 0.05 "side"
  row "b" 0.02 0.05 "side"
  row "c" 0.02 2 "side"
  row "d" -0.02 2 "side"
value d5/42.closed true
value d5/43.3 "fence"
value d5/44.at 0 0 0
value d5/44.x 1 0 0
value d5/44.z 0 0 1
value d5/45.mirrored false
value d5/45.key 0
value d5/46.spread even
value d5/46.spacing 2.5
value d5/46.anchor 0
list d5/49.corners section_corner 4 key x y class
  row "foot" 0 -0.4 ""
  row "edge" 0.04 -0.4 ""
  row "top" 0.04 2.1 ""
  row "end" 0 2.1 ""
value d5/49.closed false
value d5/50.2 8
value d5/50.3 "steel"
value d5/51.mirror true
list d5/60.points place_point 2 key x y direction
  row "left" 8 -10 0
  row "right" 16 -10 180
list d5/63.corners section_corner 4 key x y class
  row "foot" 0 -0.4 ""
  row "edge" 0.1 -0.4 ""
  row "top" 0.1 2.3 ""
  row "end" 0 2.3 ""
value d5/63.closed false
value d5/64.2 12
value d5/64.3 "steel"
value d5/65.mirror true
value d5/66.name "hinge"
list d5/67.corners section_corner 4 key x y class
  row "a" -0.03 0 "side"
  row "b" 0.03 0 "side"
  row "c" 0.03 1.8 "side"
  row "d" -0.03 1.8 "side"
value d5/67.closed true
list d5/68.points waypoint 2 key x y z
  row "a" 0 0 0
  row "b" 3.84 0 0
value d5/68.closed false
value d5/69.3 "gate"
value d5/70.mirror true
list d5/72.numbers text_number 2 text number
  row "left" 1
  row "right" -1
value d5/74.connector "hinge"
value d5/74.parent_connector ""
value d5/74.offset 0
value d5/74.value 0
value d5/74.least -100
value d5/74.most 100
value d5/74.name ""
list d5/80.points place_point 4 key x y direction
  row "south_west" -21 -6 0
  row "south_east" 41 -6 0
  row "north_east" 41 36 0
  row "north_west" -21 36 0
list d5/83.corners section_corner 4 key x y class
  row "foot" 0 -0.4 ""
  row "edge" 0.12 -0.4 ""
  row "top" 0.12 8 ""
  row "end" 0 8 ""
value d5/83.closed false
value d5/84.2 12
value d5/84.3 "steel"
value d5/85.mirrored false
value d5/85.key 2
value d5/86.name "head"
list d5/87.corners section_corner 4 key x y class
  row "foot" 0 0 ""
  row "edge" 0.15 0 ""
  row "top" 0.15 0.4 ""
  row "end" 0 0.4 ""
value d5/87.closed false
value d5/88.2 12
value d5/88.3 "steel"
value d5/89.mirror true
value d5/90.connector "base"
value d5/90.parent_connector "head"
value d5/90.offset 0
value d5/90.value 0
value d5/90.least -180
value d5/90.most 180
value d5/90.name "pan"
value d5/91.name "side"
list d5/92.corners section_corner 4 key x y class
  row "a" -0.08 -0.1 "side"
  row "b" 0.08 -0.1 "side"
  row "c" 0.08 0.1 "side"
  row "d" -0.08 0.1 "side"
value d5/92.closed true
list d5/93.points waypoint 2 key x y z
  row "a" -0.15 0 0
  row "b" 0.55 0 0
value d5/93.closed false
value d5/94.3 "camera"
value d5/95.mirror true
value d5/96.connector "axis"
value d5/96.parent_connector "side"
value d5/96.offset 0
value d5/96.value 0
value d5/96.least -30
value d5/96.most 80
value d5/96.name "tilt"
list d5/100.corners section_corner 4 key x y class
  row "foot" 0 -0.4 ""
  row "edge" 0.07 -0.4 ""
  row "top" 0.07 5 ""
  row "end" 0 5 ""
value d5/100.closed false
value d5/101.2 12
value d5/101.3 "steel"
value d5/102.mirrored false
value d5/102.key 1
value d5/103.name "top"
list d5/104.corners section_corner 4 key x y class
  row "a" -0.125 0 "side"
  row "b" 0.125 0 "side"
  row "c" 0.125 0.12 "side"
  row "d" -0.125 0.12 "side"
value d5/104.closed true
list d5/105.points waypoint 2 key x y z
  row "a" -0.1 0 0
  row "b" 1.3 0 0
value d5/105.closed false
value d5/106.3 "lamp"
value d5/107.mirror true
value d5/108.connector "end"
value d5/108.parent_connector "top"
value d5/108.offset 0
value d5/109.name "poles"
value d5/110.name "arms"
list d5/111.points place_point 6 key x y direction
  row "l1" 4 -8 90
  row "l2" 22 -8 90
  row "l3" -23 15 0
  row "l4" 5 38 270
  row "l5" 43 5 180
  row "l6" 14 12 90
list d5/114.poses pose 0 joint column times plus
list d5/120.points waypoint 2 key x y z
  row "gate" 12 -6 0
  row "road" 12 -41 0
value d5/120.closed false
value d5/121.step 2
value d5/121.above 0
list d5/122.corners section_corner 4 key x y class
  row "a" -2.5 -0.4 "side"
  row "b" 2.5 -0.4 "side"
  row "c" 2.5 0 "side"
  row "d" -2.5 0 "side"
value d5/122.closed true
value d5/123.3 "asphalt"
value d5/124.mirrored false
value d5/124.key 0
value d5/125.width 5
value d5/125.slope 0.5
value d5/125.above 0
value d5/126.step 1
value d5/126.above 0.1
value d5/131.name "buildings"
value d5/132.name "fence"
value d5/133.name "fence posts"
value d5/134.name "gate posts"
value d5/135.name "gate leaves"
value d5/136.name "drive"
value d5/141.name "masts"
value d5/142.name "pan units"
value d5/143.name "cameras"
list d5/145.numbers text_number 4 text number
  row "south_west" 35
  row "south_east" 145
  row "north_east" -140
  row "north_west" -30
list d5/147.numbers text_number 4 text number
  row "south_west" 20
  row "south_east" 15
  row "north_east" 25
  row "north_west" 10
list d5/149.poses pose 2 joint column times plus
  row "pan" "" 1 0
  row "tilt" "" 1 0
value d5/165.name "hinge"
value d5/165.kind ""
value d5/165.at 0.14 0 0.15
value d5/165.x 1 0 0
value d5/165.z 0 0 1
value d5/166.name "hinge"
value d5/166.kind ""
value d5/166.at 0 0 0
value d5/166.x 1 0 0
value d5/166.z 0 0 -1
value d5/167.name "head"
value d5/167.kind ""
value d5/167.at 0 0 8
value d5/167.x 1 0 0
value d5/167.z 0 0 1
value d5/168.name "base"
value d5/168.kind ""
value d5/168.at 0 0 0
value d5/168.x 1 0 0
value d5/168.z 0 0 -1
value d5/169.name "side"
value d5/169.kind ""
value d5/169.at 0 0.15 0.25
value d5/169.x 1 0 0
value d5/169.z 0 1 0
value d5/170.name "axis"
value d5/170.kind ""
value d5/170.at 0 -0.08 0
value d5/170.x 1 0 0
value d5/170.z 0 -1 0
value d5/171.name "top"
value d5/171.kind ""
value d5/171.at 0 0 5
value d5/171.x 1 0 0
value d5/171.z 0 0 1
value d5/172.name "end"
value d5/172.kind ""
value d5/172.at 0 0 0
value d5/172.x 1 0 0
value d5/172.z 0 0 -1
```

## What changed since draft 2

| Change | Why |
|---|---|
| Four camera masts near the corners. One is put together at the origin and copied with `assembly.place`. Each has its own pan and tilt in the table of places | The owner's answer (PD-042) |
| The inputs `pan` and `tilt` of the compound are gone. The masts have an output of their own, 309 | Each mast has its own angles |
| The buildings have a column with the spacing of their windows | Each building can have its own, as in the graph `buildings` of stage 1 |
| Each building is turned by the frame of its body (node 39) | A building that is deeper than wide has its long side along x |
| The hinge is 14 cm from the middle of the post, 2 cm more. A leaf is 3.84 m long, 2 cm less | An opened leaf stood in its post |
| The bed lies at the height of the ground. The body of the drive follows the final ground at 10 cm, with a point for each metre | The ground came through the drive |
| The road's line lies 0.12 m above the ground, instead of 0.3 m | The step from the drive to the road was too high |
| The bed keeps only places with a building, and not the entrance | The drive begins there |
| The joints of the leaves are named `left` and `right` | An error names the leaf |
| `corridor.keep_clear` stands between `corridor.fit` and everything that reads the corridor. The compound has three more outputs, 310 to 312 | A road that digs into level ground is an error (PD-043) |
