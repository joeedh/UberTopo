# The modeling language

A model is a list of statements, one per line. Indented lines give properties of the statement above. `#` starts a comment.
All parts together form one solid. Their order doesn't matter, except that a name must be written above the lines that use it.

**Units and directions.** Lengths need a unit: `5 cm`, `40 mm`, `1.2 m`. Points can share one: `(10, 0, 25) mm`. Angles: `30 deg`.
z is up, x is east (right), y is north (back). A heading is counted clockwise from north: 90 deg is east. A rise is counted up from level.
Numbers can be calculated: `t/2 + 3 mm`.

```
let t = 8 mm                                  # a named number
part base = box 80 mm x 40 mm x t             # full sizes along x, y, z
  at (0, 0, 0) mm
  anchor bottom
part post = cylinder radius 10 mm height 50 mm
  at base.top(dx = 15 mm)                     # stands on the base, 15 mm east of its middle
cutter bore = cylinder radius 4 mm height 200 mm
  at (15, 0, 30) mm
cut bore from all
```

## Shapes

| Shape | Notes |
|---|---|
| `sphere radius R` | |
| `ellipsoid half A, B, C` | half sizes along x, y, z |
| `box X x Y x Z` | full sizes; can have a line `round R` or `chamfer C` below it |
| `cylinder radius R height H` | axis is z; can have a line `round R` or `chamfer C` below it |
| `extrude (x,y) (x,y) ... mm height H` | a closed outline in x and y, from z = 0 up to H |
| `sweep radius R1 -> R2 -> ...` | a round limb along a path, with round ends; the radii are spread evenly along its length |
| `copy of NAME` | the same shape with its cuts and the same turn in another place, needs `at`. It is only blended if it has its own `blend` line |
| `mirror of NAME across x = 0 m` | also across y or z. Keeps the cuts and blends that are written above it. If the part it is blended with is mirrored too, it is blended with that mirror image |

`part` adds material. `cutter` makes a shape that only removes material, where a `cut` line says so.

## Position

- `at PLACE` puts the shape's middle at a point. On a place of another part, the shape is attached: its bottom sits there and its z axis points
  away from that surface. On a flat face it just stands there. If the surface is curved, it is pushed in until its whole rim is inside, or by half its
  height if it is too wide for that. An attached `extrude` is put there with the middle of its outline.
- `anchor center`, `bottom`, `top`, `left`, `right`, `front` or `back` chooses the point of the shape that is put there. These are the shape's own sides, before
  it is turned. An `extrude` at a plain point is put there with
  its own origin.
- `turn x 90 deg` turns it about that axis, counterclockwise seen from the axis's positive end. Several turns are done in order, before it is placed.
- `facing (1, 0, 0)` points its z axis that way.
- `embed 5 mm` pushes an attached shape in by this much.

**Paths of a sweep.** `at PLACE` (or `from PLACE`) is the start of the axis. Then one line for each stretch:
`go heading 90 deg, rise 30 deg, length 2 m` or `to (0.4, 0, 1.2) m`. The round ends reach beyond the path by the radius there.

**Places of a part**

| Place | On |
|---|---|
| `P.center` | all |
| `P.top`, `.bottom`, `.left`, `.right`, `.front`, `.back`, with offsets such as `(dx = 5 mm, dy = -3 mm)` | box, extrude; top and bottom also on a cylinder. The directions are the part's own |
| `P.start`, `P.end` | sweep, cylinder |
| `P.side(at = 0.5, heading = 90 deg)` | sweep, cylinder; `at` is the share of its length. Or `height = 2 m` |
| `P.toward(heading = 90 deg, rise = 20 deg)` or `P.toward(1, 0, 0.5)` | all; the surface point in that direction from the middle |

## Joints and cuts

- **Without a blend, joints are sharp.**
- `blend 5 cm` under an attached part rounds its joint. It acts only near the joint, and nothing else is changed.
  5 cm is where the rounding begins, measured from the corner.
- `blend A with B 5 cm everywhere` rounds the joint of any two parts all along where they meet.
- `cut NAME from PART` removes a cutter from one part, `cut NAME from all` from the whole model, also from parts written below it. Add `blend 2 mm` for a rounded edge.
- To cut a shape off flat, use a large box as the cutter.

## An organic example

```
part trunk = sweep radius 0.3 m -> 0.15 m
  at (0, 0, 0) m
  go rise 90 deg, length 4 m
part limb = sweep radius 10 cm -> 4 cm
  from trunk.side(height = 2.5 m, heading = 60 deg)
  go heading 60 deg, rise 30 deg, length 1 m
  go heading 80 deg, rise 60 deg, length 0.8 m
  blend 12 cm
part knot = ellipsoid half 9 cm, 9 cm, 6 cm
  at trunk.toward(heading = 200 deg)
  blend 4 cm
cutter ground = box 10 m x 10 m x 5 m
  at (0, 0, 0) m
  anchor top
cut ground from all
```
