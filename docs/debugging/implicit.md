# Implicit surfaces

Problems in `implicit/eval/` (values, intervals and shortened graphs of distance functions). Index: [debugging.md](../debugging.md).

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
