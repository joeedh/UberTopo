# The ops in detail

Part of [bending and twisting shapes](../2026-12-29-graph-bending.md), a draft that isn't pressure-tested.

## Signatures

```
shape.twist 1 exact  in shape:shape  optional axis:frame  in angle:float  in length:float=0  in bands:int=0
                     out shape:shape  out end:frame
shape.bend  1 exact  (the same)
```

- `bands` and `angle` are inputs and not parameters, so a graph can link them, for example the number of storeys to `bands`.
- `axis` can't have a default value, because a frame has none in a graph text. An optional input can be left out, as in `place.turn`.
- `end` is there from the start, since an op can't get another output later (PD-028).

## The formulas

A point is (x, y, z) in the frame `axis`. L is the length, A the angle in radians, k = A / L, and t is z limited to 0 … L.

- **Twist:** (x, y) turns by k · t about the axis, and z stays.
- **Bend,** with R = 1 / k and e = z − t, the part before or beyond the arc:
  - x becomes R · (1 − cos(k · t)) + x · cos(k · t) + e · sin(k · t)
  - y stays
  - z becomes (R − x) · sin(k · t) + e · cos(k · t)
- **`length` = 0** means the largest z of the shape. A shape that has nothing beyond the beginning is refused.
- **`angle` = 0** gives the shape back unchanged, without cuts. A very small angle has to work too: R · (1 − cos) loses digits there, so the op uses
  2 · R · sin²(k · t / 2). The prototype used the plain form.
- **Negative angles** turn or bend the other way.
- **`end`** is the frame at (0, 0, L), moved and turned like the shape there.

## The cuts

- **Where:** at 0, at L, and evenly between them. The cut at 0 isn't needed if nothing lies before it, and the one at L if nothing lies beyond.
- **How many:** `bands`, or the angle divided by 10 degrees, rounded up, and at least 1.
- **Limits:** 1,000 bands, the limit of `cutBands`, and 45 degrees in a band. 90 degrees in one band is refused by the body anyway, with a message that doesn't
  mention bands. The op's own message says how many are needed.
- **Corners near a cut** (8 steps, 1 mm) count as being on it, so no slivers arise there. They keep their own place and move by their own height.
- **Edges** are cut from the end with the smaller point number, so both neighbours calculate the same place.
- **A cut can go through a window.** Its pane and frame are then cut too. For a tower, use as many bands as storeys. For a long building, use as many
  bands as there are spaces between windows, or a part of them.

## After the move

- **Rounding:** each point is rounded once, by `to_steps`. Pieces take it from there, so neighbours agree.
- **Flat enough:** all points lie within 1 step of the plane through the middle, as in `sweep`. In a bend square to a wall most pieces stay whole.
- **Diagonals** come from the flat face before the move. The two sides of a thin plate then get the same diagonals where their outlines are the same.
  Where they differ, as in a coping that is thin and sticks out to one side, the plate gets thicker or thinner in places. Smaller bands help.
- **Checks in the op:** points that fell together, and triangles without area.
- **Checks in `check_shape`** run as for every shape.

## Ids, draw keys and columns

| New thing | Id | Draw key |
|---|---|---|
| Point on a cut edge | From the ids of the edge's two points and the number of the cut | – |
| Piece of a face | From the id of the face and the ids of the piece's corners, in an order that doesn't depend on the first corner | That of the face |
| Face that is neither cut nor split | Unchanged | Unchanged |

- **Cut numbers** depend on `bands`. Another number of bands gives points with an old id at a new place. That is allowed, as for a wall whose storey gets higher.
- **A corner of a piece changes its number of cuts** only with `bands`, so a new angle keeps all ids, unless a piece changes between flat and split. That
  happens near 0 degrees only.
- **Columns** are copied with `gather_cells`, as `shape.mirror` does. The new column `band` is the number of the band from 0, −1 before the beginning, and the number of bands
  beyond the end.
- **A second twist** of the same shape writes `band` again.
- **Refs to a face that was cut** in another table, for example the table of openings, find nothing afterwards. The guide says that such tables are for use before the twist.

## Messages

Each names the op, the value and what to do.

- "the bend reaches its centre: the shape reaches 0.15 m towards it, and the radius is 0.095 m; use a length of at least 0.48 m or a smaller angle"
- "1 band for 90 degrees is too few: 45 degrees in a band is the most, so use at least 2, or 0 to let the op choose"
- "nothing of the shape lies beyond the beginning of the axis"
- "two corners fell together after the twist: the face "wall" at the corner "c" of storey 0; the part is too thin there"

## Tables of placed parts (stage 5, question 3)

- `place.twist` and `place.bend` take `items` and the same `axis`, `angle` and `length`. `length` has no 0 here, because the table doesn't know the shape's end.
- The position of each frame moves by the same formula. Its turn is turned by the angle at that height. The part itself keeps its form.
- No bands are needed. A part on a flat piece between two cuts stands beside it by up to the height of the arc above that piece: 0.4 % of the radius at
  10 degrees. That is 4 cm for a radius of 10 m, which is visible. So the ops need `bands` too, and put the position on the flat piece.
  How to do that on triangles is open and has to be settled before stage 5.
- Rows that are attached to others are refused, as in `place.turn`. Move the parents, and mate the children afterwards.
