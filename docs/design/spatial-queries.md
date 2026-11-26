# Spatial queries: the face BVH

Status: the static tree, staleness, crossings, `locate`, ordered hits, spans,
`offset_to_side` and `merge_spans` (plan `2026-11-24-bvh.md` W5–W8). Batches and their
measurements (W9) aren't built yet, and are described in the plan.

DEC-020 records the decisions. Layer 3 of `07-topology-api.md` §7.3 is `T(f)`, the
triangulation the tree holds.

## 1. Two parts

| part | where | knows |
|---|---|---|
| box tree | `spatial/box.h`, `spatial/tree.h` | boxes, segments; no topology, no `CoordTraits` (D1) |
| leaf blocks | `spatial/block.h` | up to 4 exact points of one face, as a scalar `S` |
| `FaceBvh<C>` | `topo/face_bvh.h` | which complex, `T(f)` of each face, staleness |
| `FaceQuery<C>` | `topo/query/face_query.h` | crossings, `locate`, ordered hits, spans, `offset_to_side` |
| `merge_spans` | `topo/query/merge_spans.h`, `span.h` | span lists only: no complex, no `CoordTraits` |

- `ubertopo_spatial` is its own library, linked by `ubertopo_topo`.
- The tree returns leaves whose node box a segment or a box meets. `FaceQuery` tests what
  the leaves hold, exactly.

## 2. The box tree

- **Guarantees:**
  - every input box is in exactly one leaf; a leaf is a contiguous range of at most 4
    positions, and `order()` names the input box at each position;
  - a node's box of a child contains every input box below it. Boxes are `float`s rounded
    outward from the exact `double` boxes;
  - the tree depends only on the boxes and their order, not on the number of threads;
  - built once, never changed. Copies share the arrays (`RcBuffer`), and any number of
    threads may traverse one tree.
- **Nodes** are 128 bytes: the six bounds of four children as `float` lanes
  (`lo[axis][child]`), then four references and four counts. A child is a node (count 0),
  a leaf (count 1–4, reference = first position) or empty (reference `kNone`).
  - Node 0 is the root, and a node's child nodes are adjacent.
  - The top levels are in breadth-first order, each of the 64 subtrees below them in
    depth-first order.
  - The node array is on 64-byte boundaries. The types aren't over-aligned (see
    `debugging.md`, "A box tree crashes once it has more than a few hundred nodes"):
    `spatial::Aligned<T, A>` wraps them in the shared arrays.
- **Build:**
  - each node splits its range in two, and each half again, for up to four children;
  - binned SAH over the boxes' centres: 16 bins per axis, cost = half area × count on
    each side, the first lowest cost by axis then bin;
  - by count instead (longest axis of the centres, ties by input index) below depth 48 or
    where all centres agree;
  - the top is built breadth first until there are 64 subtrees, with ranges over 2¹⁴
    boxes binned by `parallel_reduce`; the subtrees are then built in parallel, each
    serially, and appended in order.
- **Traversal:** `for_each_leaf(SegmentTest, fn)`, `for_each_leaf(Box, fn)` and the
  general `traverse(meets, fn)`, which returns the nodes visited. A node's leaves are
  reported in child order, then its child nodes are visited, depth first.
- **Segment test** (`SegmentTest`): slabs in `double`, the interval widened by 8 units of
  the last place on each side (Ize 2013). A zero direction component is a containment
  test of `p`.

## 3. Blocks and `FaceBvh`

- A **block** is one or two triangles of `T(f)` sharing an edge, as up to four exact points:
  `(p0, p1, p2)` and `(p2, p1, p3)`, both wound as the face's front. `tri[]` are their
  indices in `T(f)`.

  | C | stored as | block |
  |---|---|---|
  | `Lattice` | `int32` raw values (\|raw\| ≤ 2²⁶) | 64 B |
  | `float` | `float` | 64 B |
  | `double` | `double` | 128 B, two lines |

- A **bad block** (count 0) is a face without `T(f)`, kept as the box of its points, so
  that a query meeting it can answer that it doesn't know.
- Triangles are paired greedily in `T(f)`'s order, each with the first unused one across
  one of its edges.
- `FaceBvh::build(k)` makes `T(f)` of every live face in parallel chunks of 256 faces
  (`Skeleton::warm()` first), concatenates the blocks in face order, builds the tree over
  their exact boxes, and stores the blocks at the tree's leaf positions.
- Nothing about regions is stored: region indices change with every rebuild, so queries
  read them from the complex when they report.

## 4. Staleness

- The tree keeps the version stamps of the 14 columns it reads (`bvh_stamps`): `pos`;
  `.e.vs`, `.e.curve`, `.e.range`; `.c.e`, `.c.v`, `.c.next`, `.c.flags`; `.l.c`,
  `.l.next`; faces' `.live`, `.f.l`, `.f.flags`; `.g.skeleton_tol`.
- `current(k)` is true when all 14 are equal. Not their maximum, and not `geom.version()`:
  undoing a barrier puts old columns back, and a maximum could return to an old value over
  other geometry.
- The geometry store needs no stamp. An entry a live edge refers to can't change, and
  changing which entry an edge refers to writes `.e.curve`.
- **What makes it stale:**
  - any write to those columns, including the writes an undo of an ordinary edit makes.
    The values are back but the stamps are new, so the tree is stale, falsely;
  - moving or adding any vertex, since `pos` and `.e.vs` are whole columns (false
    staleness for sensors and wires).
- **What doesn't:** region rebuilds, interning geometry, and undoing a barrier back to the
  columns the tree was built from (the snapshot keeps their stamps).
- `version()` computes stamps into `mutable` fields. Call `current()` on one thread, once
  per batch.
- A query on a stale tree is refused (`Stale`, §5).

## 5. Queries (`topo/query/face_query.h`)

- **`FaceQuery<C>(k, bvh)`** is made once per batch, on one thread: it compares the
  stamps and reads `regions_dirty`. Its queries are then `const`, and any number of threads
  may run them while nobody writes the complex. `locate(k, bvh, p)` makes one for a single
  query.
- **`crossings(p, q, fn)`** calls `fn(Crossing)` for every crossing of segment (p, q) with a
  triangle of `T(f)`, and for every triangle that p lies on (`Boundary`). A `Crossing` holds
  the face, the triangle's index in `T(f)` and its three points. If `fn` returns `bool`,
  `false` stops the query (`Stopped`). The crossings are:
  - exact and without degenerate cases (`geom/segment_tri.h`), so a segment through an edge
    or a vertex crosses the faces around it as one beside it would;
  - unordered. The leaves met are collected first, then their blocks are tested in address
    order, prefetching two leaves ahead (plan §4.5). Each block's exact box is tested
    before its triangles;
  - reads no column of the complex;
  - `Incomplete` at the first face without `T(f)` whose box the segment meets, after some
    crossings may have been reported. `Stale`, or `OutOfRange` if p or q leaves the range
    of `vol3_ext`.
- **`locate(p)`** returns the region holding p:
  - p outside the tree's box: region 0, without a traversal. Otherwise the segment runs
    from p to `exit_point` just outside the box, which is in region 0;
  - crossing face f from its near side to its far side adds +1 to the near side's region and
    −1 to the far side's. On a valid complex the sums telescope: +1 for p's region and −1
    for region 0, or all zero for region 0. Sheets add +1 and −1 to one region;
  - **statuses**, first match wins: `Stale`, `RegionsDirty`, `OutOfRange`, `Incomplete`,
    `OnBoundary` (every face p lies on, by persistent ID), `Inconsistent` (sums that don't
    telescope), `InRegion` (the region and its persistent ID, which survives renumbering);
  - sums can telescope by accident on a complex whose faces intersect. Validation finds
    those, not `locate`.
- **`ordered_hits(p, q, start, out)`** returns the crossings of the half-open segment
  [p, q) in order along it (W7):
  - **a hit:** the face and its persistent ID, the side the segment comes from, the
    triangle of `T(f)`, t, the position, the triangle's unit normal (toward side 0), and the
    regions before and after;
  - **t** = v_p / (v_p − v_q), from two values of `vol3_value_ext` of opposite sign, so the
    subtraction doesn't cancel. `vol3_value_ext` is litestl's `orient3d_value`, whose
    relative error is below 2⁻⁴⁵; t's is below `hit_t_rel` (about 2⁻⁴⁴), also at grazing
    angles. The triangle's vertex is the base point, so the floating filter decides most
    crossings;
  - **order:** by t, then (face ID, side). Neighbours closer than `hit_group_rel` · t (about
    2⁻⁴³ t) form a group, as two t's of one exact point can differ by that much. A group
    whose order breaks the chain of regions is reordered into an Eulerian trail of its
    regions from the current one (Hierholzer, edges by face ID and side). On a valid complex
    one exists, since the true order is one. If there is none, the result is
    `Inconsistent`, with the index of the hit that breaks the chain;
  - **end:** a crossing at q itself (`at_end`) is left out, whichever way the face is
    turned;
  - **start:** the region before the first group, from its degrees (the region with one
    more crossing out than in). If there is no crossing, or the group is a closed trail
    through several regions, `locate(p)` decides. With no crossing at all, not even at q,
    `locate(q)` decides if p is on a face. If both are on faces, the result is `NoStart`,
    unless the caller gives a start. A start given by the caller must equal the computed
    one (`WrongStart`);
  - **no rule looks at the faces at p:** the segment leaves p toward q, so p may lie on a
    face. At an edge of f, q can be on one side of f and behind its neighbour.
- **`hits(p, q, start, action, fn)`** calls `fn(hit)` in order, up to and including the
  first hit that `action(face, side)` blocks (`Blocked`). `Pass` still changes the region
  (apertures, virtual faces); which faces block is the caller's choice. Built on it:
  - `first_blocking`: that hit, and the regions the segment is in before it;
  - `spans`: (region, persistent ID, t0, t1, entry face side) up to the blocking hit. A
    sheet splits a span in two;
  - `any_blocking` stops at the first blocking crossing, unordered, and reads no regions,
    so dirty regions don't matter.
- **`offset_to_side(f, s, p, max_distance, out)`** moves a point at face f off it, for
  segments that start or end there (sensors on walls, reflections, targets):
  - along the dominant axis of the normal of f's triangle nearest to p, by doubling steps
    from the smallest, to the first point strictly on side s of that triangle, located in
    `.f.region[s]`, and within `max_distance` of p. p itself counts if it qualifies;
  - for `double` the smallest step is at least 2⁻¹⁴⁹, so that a coordinate of 0 doesn't
    become subnormal, outside the predicates' exact domain (`debugging.md`, "A ray from a
    point offset off a face misses that face");
  - `BadStart` if p is further from f than `max_distance`; at an edge or corner where the
    step runs along another face; or, for `Lattice`, in a wall too thin to hold a lattice
    point;
  - there are no tolerances along the ray. A point displaced by δ behind f meets f at
    δ / sin θ, so no tolerance is safe at grazing angles, and a large one drops thin walls.
    After the offset, transmission through f is an ordinary crossing.
- **`merge_spans(lists, rank, out)`** combines the span lists of several complexes on one
  segment, where their bodies overlap (W8):
  - each list is one complex's spans, with t on the same segment. For an instance, that
    is its spans mapped to the host segment by its transform (plan §4.9);
  - the client ranks each (list, region). In every stretch between two boundaries of any
    list, the covering span of the highest rank wins, equal ranks by the smaller list
    index. This is the owner's precedence rule; it needs no instances. A prototype's region
    0, the region around the instance, usually ranks lowest, so the host shows through it;
  - **a merged span:** the winning list and its span, the region and its persistent ID in
    that list's complex, t0 and t1, and an entry face side with its list. The entry is the
    winning span's own entry if that span begins there; otherwise the entry of the span
    that took over in the list that just lost, which is where that body was left. None at
    the start of a list;
  - neighbouring stretches won by the same span are one merged span. Stretches no list
    covers are left out;
  - **exact on t:** boundaries of different lists that are equal give no sliver, and nearly
    equal ones leave a short stretch between them. Snapping is the caller's choice;
  - `BadList` for a list whose spans aren't ordered (t0 ≤ t1 ≤ the next t0, finite).
- **Not yet:**
  - points scaled by 4 (`interior_point4`): nothing that uses the tree needs them;
  - `first_blocking` orders every crossing first. A near-first traversal that shortens the
    segment is for W9's batches.

## 6. Measurements (`bench_bvh`, `double`, default band count)

| model | faces | blocks | nodes | size | build | 1 band |
|---|---|---|---|---|---|---|
| city | 1.1·10⁵ | 1.1·10⁵ | 21 304 | 16.2 MB | 54 ms | 125 ms |
| large city | 10⁶ | 10⁶ | 173 826 | 143.5 MB | 547 ms | 1 603 ms |
| terrain | 1.0·10⁵ | 1.0·10⁵ | 17 944 | 14.7 MB | 38 ms | 103 ms |
| hall | 21 600 | 21 600 | 4 713 | 3.2 MB | 8 ms | 21 ms |

- Every face of these models is a quad, so each is one block of two triangles.
- Per segment to a far point in +x, the city visits 129 nodes and meets leaves holding 224
  blocks, where brute force meets 127 triangle boxes and crosses 64 triangles. In +z: 8
  nodes, 5.5 blocks.
- Time is about half `T(f)` (62 ms for the city on one thread) and half the tree.
- **`locate`** on one thread, 10⁴ random points in the model's box (W6):

  | model | per point | answers |
  |---|---|---|
  | city | 0.71 µs | all in rooms (the city's box is full of them) |
  | large city | 1.77 µs | all in rooms |
  | terrain | 0.92 µs | all in region 0 |
  | hall | 1.32 µs | all in the hall or its boxes |
- **`ordered_hits`** on one thread, 5000 segments between those points, across the model and
  a twentieth of that long (W7). Every one is `Ok`:

  | model | across | hits | 1/20 | hits |
  |---|---|---|---|---|
  | city | 32.5 µs | 84.9 | 1.97 µs | 4.2 |
  | large city | 147.8 µs | 253.7 | 7.67 µs | 12.7 |
  | terrain | 45.1 µs | 68.0 | 2.70 µs | 2.9 |
  | hall | 1.96 µs | 2.7 | 0.86 µs | 0.1 |

  The terrain costs more per hit: its segments are nearly horizontal, so many crossings
  are grazing and leave `orient3d_value`'s filter.
