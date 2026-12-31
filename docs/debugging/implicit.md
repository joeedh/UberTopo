# Implicit surfaces

Problems in `implicit/eval/` (values, intervals and shortened graphs of distance functions) and in turning such a function into a mesh. Index: [debugging.md](../debugging.md).

## The interval of an outline is wrong only in a small box

- **Symptom:** a box inside a larger one gets an interval that doesn't hold the values there. It happens only with a shortened graph, and only where the coordinates of an
  `extrude` or a `sweep` are calculated, for example after a turn or a `mod`.
- **Cause:** the graph had been shortened for the larger box, so the outline had lost the edges that couldn't matter there. The intervals of a smaller box aren't always inside those of
  the larger one: if the box is flat, the shape's coordinates may get a wider interval by another way of rounding or bounding. The inside test then ran at a point whose edges were gone.
- **Fix / technique:** each shortened list stores the coordinates for which it holds (`PartList::where`), and intervals are cut off there. That is right, because every real point of the
  smaller box is also in the larger one.
- **How to spot it:** divide random graphs several times and compare with the whole graph, with flat boxes too. One division isn't enough.

## The distance to a flat ellipsoid loses half its digits

- **Symptom:** near the middle plane of the shortest axis, the distance is wrong by about 1e-9 to 1e-6 of its size, and values fall outside their interval.
- **Cause:** the usual unknown of the search for the nearest point, t, is close to -r² there (r is the shortest half axis). The needed value t + r² is the difference of two nearly equal numbers.
- **Fix / technique:** take s = t + r² as the unknown (`ellipsoid_lanes` in `implicit/eval/shapes.cc`), and calculate the distance from a formula that has its maximum at the
  root, so that a small error of s hardly matters.
- **How to spot it:** compare interval and values with points exactly on and right next to the planes of symmetry.

## Rounding spoils a whole flat face of a contoured mesh

- **Symptom:** after rounding to the grid of 2⁻¹³ m, dual contouring gives many touching or crossing triangles on one grid position, and few on another. Moving the grid by part of a cell changes their number a lot.
- **Cause:** a flat face lies right at the border between two layers of cells. The surface switches between the layers, and vertices of both are kept only 2 % of a cell from the border. At 20 to 40 grid
  steps per cell that is about one step, so rounding puts them on the same points.
- **Fix / technique:** place the grid so that large flat faces lie in the middle of a cell (not tried yet). Smaller cells make it worse, since they have fewer steps.
- **How to spot it:** express the places of the bad pairs in cells. If one coordinate is nearly the same whole number for most of them, this is the cause.

## A model that is minus infinity inside gets vertices far from its surface

- **Symptom:** vertices of a ball lie up to 0.48 cells from it, if its values are minus infinity inside and finite outside. The mesh is closed, and with infinite values outside everything is right.
- **Cause:** the model was cut off at its space by `max(value, distance outside the space)`. That turns minus infinity into the distance, a finite number, so the rule "an infinite slope isn't used" didn't
  apply. The slope then went over a jump and pointed in a wrong direction.
- **Fix / technique:** minus infinity stays as it is inside the space (`ClosedModel::values` in `implicit/mesh/divide.cc`).
- **How to spot it:** print the slopes at crossing points together with the six values they come from. A finite jump in the model itself still has the same effect.

## Two meshers split a few quads along different diagonals

- **Symptom:** the vertices of two implementations are equal to 1e-11 cells, but a few quads at straight edges have the other diagonal.
- **Cause:** three corners of such a quad lie on a straight edge of the shape. One diagonal gives a triangle without area. Its normal is only rounding error, and so is the answer to whether it is folded.
- **Fix / technique:** none needed. One implementation gives the same answer every time, and later steps have to expect triangles without area anyway.
- **How to spot it:** calculate the areas of the triangles that differ.
