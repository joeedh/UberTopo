# The ops in detail

Part of [bending and twisting shapes](../2026-12-29-graph-bending.md), a pressure-tested draft.

## Signatures

```
shape.twist 1 exact  in shape:shape  optional axis:frame  in angle:float  in extent:float=0  in bands:int=0
                     out shape:shape  out end:frame
shape.bend  1 exact  (the same)
```

- `bands` and `angle` are inputs and not parameters, so a graph can link them, for example the number of storeys to `bands`.
- **`extent` was `length` in the plan.** coredcc refuses an input of that name ([stage 2](stage-2-twist.md#what-differs-from-the-plan)). Below, `length` means `extent`.
- `axis` can't have a default value, because a frame has none in a graph text. An optional input can be left out, as in `place.turn`.
- `end` is there from the start, since an op can't get another output later (PD-028).

## The formulas

A point is (x, y, z) in the frame `axis`. L is the length, A the angle in radians, k = A / L, and t is z limited to 0 … L.

These formulas hold for points on the cuts and outside the changed part. [Points between two cuts](#points-between-two-cuts) follow them on a straight line.

- **Twist:** (x, y) turns by k · t about the axis, and z stays.
- **Bend,** with R = 1 / k and e = z − t, the part before or beyond the arc:
  - x becomes R · (1 − cos(k · t)) + x · cos(k · t) + e · sin(k · t)
  - y stays
  - z becomes (R − x) · sin(k · t) + e · cos(k · t)
- **`length` = 0** means the largest z of the shape. A shape that has nothing beyond the beginning is refused.
  An empty shape gives an empty shape. With `length` 0, its `end` is the frame `axis` itself.
- **`angle` = 0** moves nothing, but makes the same cuts, the same pieces and the column `band` as any other angle. With `bands` = 0 it gets 1 band.
- **Very small angles:** R · (1 − cos) loses digits there, so the op uses 2 · R · sin²(k · t / 2). Below a small limit it treats the angle as 0, because R grows without end.
- **Negative angles** turn or bend the other way.
- **`end`** is the frame at (0, 0, L), moved and turned like the shape there.
- **Refused:** a negative `length` or `bands`, and numbers that aren't finite.
- **The reach of a bend** is x · k for the points between 0 and L, new points on the cuts included. It has to stay below 1. Parts before and beyond may reach further, and so may faces that lie on a cut ([stage 3](stage-3-bend.md#what-differs-from-the-plan)).

### Points between two cuts

- A point between the cuts at heights a and b has s = (z − a) / (b − a).
- Calculate where (x, y, a) and (x, y, b) go. The point goes to the first place plus s times the way to the second.
- Points before 0 and beyond L use the plain formulas, since those parts are rigid.
- A bent wall that is upright, or square to the arc, stays flat between two cuts. A slanted one, such as some roofs, can still need triangles.

## The cuts

- **Where:** at 0, at L, and evenly between them. The cut at 0 isn't needed if nothing lies before it, and the one at L if nothing lies beyond.
- **How many:** `bands`, or the size of the angle divided by 10 degrees, less a millionth, rounded up, and at least 1. Without the millionth, 0.1 · 3 · 100 degrees would get
  4 bands and not 3.
- **Limits:** 1,000 bands, the limit of `cutBands`, and 45 degrees in a band. 90 degrees in one band is refused by the body anyway, with a message that doesn't
  mention bands. The op's own message says how many are needed.
- **Corners near a cut** (8 steps, 1 mm) count as being on it, so no slivers arise there. They keep their own place and move by their own height. Very sharp tips just beyond a cut can still be refused, because points fall together.
- **Edges** are cut from the end whose place comes first by x, then y, then z. Both neighbours calculate the same place, also if they are two different shapes.
  The number of a point wouldn't do: it differs between shapes, and the direction changes the rounding in a few of 100,000 edges.
- **A cut can go through a window.** Its pane and frame are then cut too. For a tower, use as many bands as storeys. For a long building, use as many
  bands as there are spaces between windows, or a part of them.

## After the move

- **Rounding:** each point is rounded once, by `to_steps`. Pieces take it from there, so neighbours agree.
- **Flat enough:** all points lie within 1 step of the plane through the middle, as in `sweep`. This is tested with 45 and 22.5 degrees in each band, both ways, and not with the real angle, so that
  the ids don't depend on the angle. ([Stage 1](stage-1-cutting.md#what-differs-from-the-plan) found that 45 degrees alone isn't enough.) In a bend, upright walls stay whole.
- **Far away:** a point beyond 8,192 m is refused before it is converted to steps, because the number of steps has only 32 bits.
- **Diagonals** come from the flat face before the move. The two sides of a thin plate then get the same diagonals where their outlines are the same.
  Where they differ, as in a coping that is thin and sticks out to one side, the plate gets thicker or thinner in places. Smaller bands help:
  see [the rule for wide thin plates](../2026-12-29-graph-bending.md#wide-thin-plates-in-a-twist).
- **Checks in the op:** points that fell together, and triangles without area. `ShapeMaker::point` merges such points without a word, so the op looks for them first.
- **The table of spaces** is kept as it is, with the columns that a graph added.
- **Checks in `check_shape`** run as for every shape.

## Ids, draw keys and columns

| New thing | Id | Draw key |
|---|---|---|
| Point on a cut edge | From the ids of the edge's two points and the number of the cut | – |
| Piece of a face | From the id of the face and the ids of the piece's corners, in an order that doesn't depend on the first corner | That of the face |
| Face that is neither cut nor split | Unchanged | Unchanged |

- **Cut numbers** depend on `bands`. Another number of bands gives points with an old id at a new place. That is allowed, as for a wall whose storey gets higher.
- **A corner of a piece changes its number of cuts** only with `bands`, so a new angle keeps all ids. The test for flat pieces doesn't
  depend on the angle either.
- **Columns** are copied with `gather_cells`, as `shape.mirror` does. The new column `band` is the number of the band from 0, −1 before the beginning, and the number of bands
  beyond the end.
- **A second twist** of the same shape writes `band` again. A column of that name that the graph made is replaced too.
- **`corner` and `number`** name several faces after the change, so a join by equal columns can find more than one partner. The guide says so.
- **Without `axis`** the change is about the origin and not about the middle of the shape. The guide says that too.
- **Refs to a face that was cut** in another table, for example the table of openings, find nothing afterwards. The guide says that such tables are for use before the twist.

## Messages

Each names the op, the value and what to do.

- "the bend reaches its centre: <face> reaches 0.15 m towards it, and the radius is 0.095 m; use an extent of more than 0.48 m, a smaller angle, or an axis that lies nearer to the inner side"
- "1 band for 90 degrees is too few: 45 degrees in a band is the most, so use at least 2, or 0 to let the op choose"
- "nothing of the shape lies beyond the beginning of the axis"
- "two corners fell together after the twist: the face "wall" at the corner "c" of storey 0; the part is too thin there"

## Tables of placed parts (stage 5, question 3)

Built: [stage 5](stage-5-places.md).

- `place.twist` and `place.bend` take `items` and the same `axis`, `angle` and `length`. `length` has no 0 here, because the table doesn't know the shape's end.
- The position of each frame moves by the same formula. The part itself keeps its form.
- **Its turn** is that of the cut it stands on, up to 1 mm. Between two cuts it is the angle at its height in a twist, and the middle angle of the band in a bend. The draft had the angle at its height for both, and then lamps wouldn't lie flat on a bent wall.
- **The ops need `bands` too,** the same number as the shape, and use the same formula for points between two cuts.
- **On a bent wall** the position then lies on the flat piece itself, if the wall runs along the axis. Square to it, parts were at most 4 cm off. A slanted wall can be off more, as on a twisted wall (measured).
- **On a twisted wall** it does so at the heights of the cuts only. Between them the wall is made of triangles, which lie off the formula by up to width · angle per band / 4.
  For a wall of 20 m and 9 degrees that is 0.8 m. The guide has to say: put balconies at the floors, with a band for each storey.
- Rows that are attached to others are refused, as in `place.turn`. Move the parents, and mate the children afterwards.
