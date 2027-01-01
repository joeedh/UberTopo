# Spatial queries: the face BVH

Status: Stage A of plan `2026-11-24-bvh.md` (W5–W9): the static tree, staleness,
crossings, `locate`, ordered hits, spans, near-first blocking, `offset_to_side`,
`merge_spans`, batches, and measurements of what queries read (§6). Stage B (plan
`2026-11-26-bvh-stage-b.md`): W10a (order-independent statuses), W10 (the tree cut into
treelets, §2.1), W11a (updates of the faces that changed, §2.2) and W11b (the tree kept
by the editor, §2.3).

DEC-020 records the decisions. Layer 3 of `07-topology-api.md` §7.3 is `T(f)`, the
triangulation the tree holds.

## 1. Two parts

| part | where | knows |
|---|---|---|
| box tree | `spatial/box.h`, `spatial/tree.h` | boxes, segments; no topology, no `CoordTraits` (D1) |
| treelets | `spatial/treelets.h` | a built tree cut into pieces, over any block type |
| leaf blocks | `spatial/block.h` | up to 4 exact points of one face, as a scalar `S` |
| `FaceBvh<C>` | `topo/face_bvh.h` | which complex, `T(f)` of each face, staleness |
| `FaceQuery<C>` | `topo/query/face_query.h` | crossings, `locate`, ordered hits, spans, `offset_to_side`, batches |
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
- **Build:** `build(boxes, leaf_size)`, leaves of 1 to 4 boxes (4 by default);
  `build_serial` is the same on the calling thread, for builds that run in parallel
  themselves. It numbers nodes depth first throughout, so its tree is the same but for
  node indices.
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
  reported in child order, then its child nodes are visited, depth first. The traversals
  are free functions over a node array with root 0 (`traverse_nodes`, `near_nodes`), so
  a treelet's nodes use the same code.
- **Depth:** at most 64 levels, which the traversal stacks are sized for (256 entries);
  the SAH stops at depth 48 and count splits quarter a range per level, so 16 more levels
  hold any 32-bit count. The builder asserts it.
- **Near-first traversal:** `for_each_leaf_near(SegmentTest, cutoff, fn)` visits each
  node's children by the parameter at which the segment enters them, nearest first, and
  skips what it enters after `cutoff`. `fn` may lower the cutoff as it goes. The order is
  depth first, not a global sort, so it is near-first, not nearest-first.
- **Segment test** (`SegmentTest`): slabs in `double`, the interval widened by 8 units of
  the last place on each side (Ize 2013). A zero direction component is a containment
  test of `p`. `meets_at` also gives the entry parameter, which is a lower bound.

### 2.1 Treelets (`spatial/treelets.h`, Stage B W10)

The tree is cut into treelets so that W11 can rebuild a few of them after an edit
instead of the whole tree.

- **A treelet** is a subtree of at most `max_blocks` blocks, stored contiguously in a
  shared buffer: its nodes, then its blocks, on a 128-byte boundary, with no padding.
  Inside it, references are local: a child node is an index into its nodes, a leaf a range
  of its blocks. Node 0 is its root.
- **The cut:** from the root, a node whose subtree holds at most `max_blocks` blocks
  becomes one treelet. Otherwise its children go in child order: one over `max_blocks` is
  cut in turn, and the others are grouped greedily, up to 4 and up to `max_blocks`
  between them, each group a treelet whose root has the group's lanes. Nodes are copied
  depth first. The cut reads only the tree, so it is as deterministic as the build.
- **The table:** per treelet ID, its buffer, offset, node and block counts, and the exact
  `double` box of its blocks. `bounds()` is their union.
- **The top tree:** a `BoxTree` over the treelets' boxes with one treelet per leaf
  (leaf size 1), and at each leaf position a `Ref`: the treelet's node and block
  addresses, 16 bytes. Traversals read top-tree nodes, then a `Ref`, then the treelet;
  never the table, which is for building and updating. Since a top-tree lane is one
  treelet's box, the top tree's own near order orders treelets.
- **Traversals:** `for_each_leaf` (segment or box), `traverse(meets, fn)`, and
  `for_each_leaf_near(st, cutoff, fn)`, each giving `fn(const B *first, count)`. Near-first
  is nested: the top tree by `near_nodes`, each treelet met by `near_nodes` on its own
  stack, all reading the one cutoff. `traverse_near(entry, cutoff, fn)` is the same order
  by any distance, such as a box's distance from a point (used by `dcc/face_rows.h`, see
  [complex-spatial.md](complex-spatial.md) §3).
- **Checks:** `check_invariants(max_blocks)` counts broken invariants: every block reached
  once, treelets within the bound, local references in range, lanes containing what is
  below them, table entries inside their buffers and apart, `bounds()` the union, one
  treelet per top-tree leaf, each `Ref` its treelet's. `same_as` compares byte for byte.
- **Sizes:** `max_blocks` = 1 (in effect 4, a leaf) up to everything in one treelet, which
  is the flat tree of Stage A under a top tree of one node. The default, 96, and what each
  size costs are in §6.2 and §6.3.
- **Not padded to pages:** treelets are contiguous without padding to 4 KB pages. Padding
  would cost 25–50 % of the memory, and contiguity doesn't need it.

### 2.2 Updates (`Treelets::update`, `FaceBvh::update`, Stage B W11a)

- **`FaceBvh::update(k, faces, map, opt)`** takes the face rows that may have changed (any
  order, repeats allowed) and an `OwnerMap`, face row → the treelets holding its blocks,
  which the caller keeps next to the tree. `build(k, size, map)` fills it.
  - It flattens the changed faces' edges on the calling thread, then builds their T(f) in
    parallel. A row has no blocks if it is dead (or if its index is at or beyond the faces' capacity).
  - It retakes the stamps, so the tree is current afterwards. **The caller must name every
    face whose T(f) may have changed;** one left out stays as it was in a tree that says it
    is current.
  - A full build instead, refilling the map:
    - for `opt.global` (a `.g.skeleton_tol` write), or for more faces given than
      `opt.given_above` (1/2) of the live ones, at once, before their T(f) is made;
    - for more changed faces than `opt.full_above` (1/8) of the live ones. Changed means
      their blocks differ, so this is counted after T(f), by `Treelets::update`'s step 0,
      which then returns with nothing done (`over`). Attribute writes to many faces
      therefore cost T(f) of those faces, not a build.
  - Refused if the tree was never built or the map is of another generation.
- **`Treelets::update(changes, map, max_blocks)`**, one owner's new blocks per change:
  0. an owner whose new blocks equal its stored ones, sorted by `tri[0]` and byte for byte,
     is dropped (attribute writes, undo of a no-op);
  1. every treelet holding a changed owner becomes a working set without that owner's
     blocks;
  2. each live changed owner, in ascending order, goes into the old treelet whose box grows
     least, if by at most `kGrow` (2×) in half area, else into the treelet that the top
     tree's least growth leads to (a new one in an empty tree);
  3. a working set under `max_blocks / 4` merges into a partner if they fit: the first
     treelet that does in a depth-first walk of the top tree, children by least growth,
     over at most 64 leaves. Sets go in ID order, merge at most once each, into the lower
     ID;
  4. every non-empty set is rebuilt with `build_serial` and cut (so one over `max_blocks`
     splits), sets in parallel;
  5. empty sets free their IDs; a set keeps its ID for its first piece, and other pieces
     take free IDs lowest first. All pieces go into one new buffer, written in parallel;
  6. compaction, when the buffers' dead bytes exceed the live ones or there are more than
     256 buffers: every live treelet is copied into one new buffer;
  7. the top tree is refit (`BoxTree::refit`) when no treelet was added, dropped, merged or
     split, else rebuilt; then Refs, bounds, counts and quality. A refit copies the top
     tree's nodes and walks up from each changed leaf; its leaf and parent links are
     computed at the first refit and kept, as the shape doesn't change;
  8. the map moves to the new generation: the map rebuilds the treelets of every changed owner and
     of every owner of a rebuilt piece.
- **Never on the band count:** every choice is serial and in a fixed order, and parallel
  work writes by index, so an update gives the same bytes at any number of bands.
- **Copies** share buffers, and an update writes only new ones (and a new table, top tree,
  Refs). A copy taken before keeps answering for its complex, also while the original is
  updated on another thread.
- **Quality:** R = (Σ over top-tree nodes of half area × blocks below + Σ over treelets of
  half area × blocks) / Σ of the blocks' half areas. It is recorded at a full build and
  retaken by every update. `degraded()` is R > 1.5 × that; it only flags, and the caller
  decides.
- **Generations:** a process-wide counter, taken by every build and update, tags the
  treelets and the map that describes them, so a map can't pass for another tree's.

### 2.3 In the editor (`EditBvh`, `Editor::face_bvh()`, Stage B W11b)

- **`Editor::face_bvh()`** returns the tree of the complex as it is now. The first call
  builds it; later calls update it for the faces that the edits since the last call
  touched. It returns a copy, which shares buffers with the editor's tree, so holding one
  costs little and later edits never change it. A `FaceQuery` over it needs the complex to
  stay as it was, or a copy of the complex.
- **Which faces:** `EditBvh` (`topo/edit/editor_bvh.h`) is marked wherever `EditGrid` is:
  rows written, allocated, put back by an undo or a rollback, and rows that an undo or a
  rollback drops. `rows_to_faces` (`topo/edit/rows_to_faces.h`, shared with the grid)
  turns marked rows into faces:
  - a vertex: the faces around its edges; an edge: its faces; a coedge or a loop: its
    face;
  - a face or a face side: that face, whether or not it is still live, so the blocks of a
    face that was killed, or appended and then undone, go;
  - a vertex with no edges (a sensor, for example) maps to no face. Its edit only restamps the
    tree, so sensors and wires don't make the editor's tree stale (§4);
  - a `Global` row would mean every face. No editor call writes the global group today.
- **Outside writes:** `face_bvh()` first compares the complex's version with the stamp
  that the editor's last operation left. A write from outside the editor invalidates the
  tree (and the index and grid), and it is built again from the current state.
- **Full builds**, counted by `face_bvh_builds()`:
  - the first use, and after an outside write;
  - `compact` and its undo, which renumber rows, and a barrier's failed rollback: where the
    grid rebuilds, and nowhere else. `rebuild_regions` and its undo cost nothing here;
  - an update that gives more than 1/2 of the live faces, or changes more than 1/8 (§2.2);
  - quality: with `EditorOptions::bvh_rebuild_degraded` (on by default) a flush that leaves
    the tree `degraded()` builds it again, counted by `face_bvh_quality_rebuilds()`. Off,
    the caller calls `rebuild_face_bvh()` when it chooses;
  - a tree found stale with nothing marked, counted by `face_bvh_stale_rebuilds()`. The
    marks and the stamp check leave no path to this; the tests require none.
- **The map** (face row → treelets) belongs to `EditBvh` and isn't copied with the tree.
- **Why row marks, not a diff of the regions:** the incremental-regions diff isn't built,
  and `update` takes a face list, so its source can be swapped later.
- **Marks** wait for the next `face_bvh()`. Past a threshold, which doubles, they are
  sorted and made unique, so many writes between calls hold at most about twice the rows
  they touched.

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
- `FaceBvh::build(k, treelet_blocks)` makes `T(f)` of every live face in parallel chunks
  of 256 faces (`Skeleton::warm()` and then `freeze()` first, so threads only read the
  skeleton, and an edge missed by the warm-up aborts instead of racing), concatenates the blocks in face order, builds
  the tree over their exact boxes, and cuts it into treelets (§2.1) that hold the blocks.
  `lo()`/`hi()` are the exact box of the blocks. `for_each_block`, `block_count()` and
  `treelets()` read them.
- Nothing about regions is stored: region indices change with every rebuild, so queries
  read them from the complex when they report.

## 4. Staleness

- The tree keeps the version stamps of the 15 columns T(f) reads (`tess_stamps`, in
  `face_tess.h`, shared with `TessCache` and dcc's Spatial): `pos`; `.e.vs`, `.e.curve`,
  `.e.range`; `.c.e`, `.c.v`, `.c.next`, `.c.flags`; `.l.c`, `.l.next`; faces' `.live`,
  `.f.l`, `.f.flags`, `.f.surface`; `.g.skeleton_tol`.
- `current(k)` is true when all 15 are equal. Not their maximum, and not `geom.version()`:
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
- **Through the editor** (§2.3) neither kind of false staleness costs a rebuild: an edit
  updates the faces it touched, which may be none, and retakes the stamps.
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
  - `Incomplete` if the segment meets the box of a face without `T(f)`. Every other
    crossing is still reported, so the status doesn't depend on the order of the blocks
    (Stage B W10a; before, it stopped at the first such face). `Stopped` if `fn` returned
    false, at once. `Stale`, or `OutOfRange` if p or q leaves the range of `vol3_ext`.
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
  - The code computes **t** = v_p / (v_p − v_q) from two `vol3_value_ext` values of opposite sign,
    so the subtraction doesn't cancel. `vol3_value_ext` calls litestl's `orient3d_value`, which has
    a relative error below 2⁻⁴⁵. As a result, `hit_t_rel` (about 2⁻⁴⁴) bounds the relative error of
    t, even at grazing angles. The triangle's vertex is the base point, so the floating filter
    decides most
    crossings;
  - **order:** by t, then (face ID, side, triangle). Neighbours closer than `hit_group_rel` · t (about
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
  - **the query applies no rule to the faces at p.** The segment starts at p and runs toward q, so p
    may lie on a face. At an edge of f, q can be on one side of f and behind its neighbour.
- **`hits(p, q, start, action, fn)`** calls `fn(hit)` in order, up to and including the
  first hit that `action(face, side)` blocks (`Blocked`). `Pass` still changes the region
  (apertures, virtual faces); which faces block is the caller's choice.
  - **Near-first (W9):** once a crossing blocks at t_b, the tree is cut off at
    t_b (1 + 8 g), where g is `hit_group_rel`. A leaf or block box is entered no later
    than any crossing in it, so every crossing with t up to t_b (1 + 4 g) is found. The
    blocking hit's tie group is complete if its largest t, taken before any reordering, is
    below t_b (1 + 4 g)(1 − g). Otherwise the whole segment is done again;
  - leaves are tested 8 at a time, in near order, with their blocks prefetched, so the
    cutoff lags by at most 8 leaves;
  - a face without T(f) entered at t_bad gives `Incomplete` only if it could come before
    the block or join its group: t_b (1 + 8 g) ≥ t_bad. It also cuts off the tree at t_bad;
  - so the chain, `Incomplete` and `Inconsistent` are checked only up to the block;
  - `action` may be called more than once per face side, and from several threads in a
    batch.

  Built on it:
  - `first_blocking`: that hit, and the regions the segment is in before it;
  - `spans`: (region, persistent ID, t0, t1, entry face side) up to the blocking hit. A
    sheet splits a span in two;
  - `any_blocking` stops at the first blocking crossing, unordered, and reads no regions,
    so dirty regions don't matter. `Blocked` if any crossing blocks, else `Incomplete` if a
    face without T(f) was met, whatever the order of the blocks.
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
- **`any_within(p, eps)`** (`topo/query/near.cc`): whether any T(f) triangle meets the cube of
  half-width eps about p. It walks the face box tree, then runs a separating-axis test per triangle.
  Margins come from the coordinate magnitudes, so the test errs toward Near. A face without T(f)
  whose box meets the cube also answers Near. Used to refuse points too close to a face.
- **Batches** (W9, §4.11 of the plan): `locate`, `any_blocking`, `first_blocking` and
  `spans` also take arrays (`std::span`), one per argument, and an empty `start` for none:
  - they run in chunks of `kBatchChunk` (32) over the band pool, in the order of
    `batch_order`: the Morton code of the first point, 21 bits per axis over the tree's
    box, points outside it clamped, ties by index;
  - each query writes its own output slot, so the results are those of single queries,
    whatever the band count;
  - call from the thread that made the `FaceQuery`, or from a band. A batch inside a band
    runs serially.
- **Not yet:** points scaled by 4 (`interior_point4`): nothing that uses the tree needs
  them.

## 6. Measurements (`bench_bvh`, `double`, default band count)

The table and §6.1 were measured on Stage A's flat tree; §6.2 gives what treelets change.
At the default size the large city has 190 174 nodes (16 348 treelets, 5461 top-tree
nodes) and 146.9 MB.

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

### 6.1 What queries read (`bench_bvh_mem`, W9)

- **How:** the bench replays each query's reads of nodes and blocks (not of the complex's
  columns) through a model of one performance core of the Core Ultra 9 386H it ran on
  (`tests/support/cache_sim.h`: 48 KB L1, 3 MB L2, 18 MB L3, 96-entry DTLB, 2048-entry
  STLB; LRU, inclusive, no prefetchers). Hardware counters need administrator rights on
  Windows, so these are modelled, not measured. Misses are those of a second, warm pass,
  with the queries in a batch's Morton order.
- Each reported time comes from the fastest of 5 runs on one thread, unless a batch says otherwise. Other
  sessions kept the machine at about 66 % load, so differences under about 30 % are
  noise.
- **Per query, 10⁶-face city:**

  | query | nodes | blocks tested | lines | L2 misses | L3 misses | STLB misses | time |
  |---|---|---|---|---|---|---|---|
  | `locate` | 9.5 | 3.4 | 25.7 | 12.5 | 0.04 | 1.9 | 1.06 µs |
  | `ordered_hits`, across | 464 | 891 | 2709 | 2417 | 1745 | 193 | 150 µs |
  | `ordered_hits`, 1/20 | 32 | 48 | 160 | 127 | 116 | 10.4 | 8.6 µs |
  | `first_blocking`, every face blocking, across | 11.2 | 6.9 | 36 | 23 | 0.03 | 3.1 | 3.8 µs |

- **Per query, 1.1·10⁵-face city:** the 16 MB tree fits in L3, so there are no L3 misses.
  Across: 938 lines, 478 L2 misses, 16 STLB misses, 36 µs. 1/20: 68 lines, 35 L2 misses,
  2.2 µs.
- **Memory is about a quarter of the time at 10⁶ faces:** per hit, `ordered_hits` costs
  0.43 µs on the small city and 0.59 µs on the large one, across; 0.52 and 0.68 µs at a
  twentieth. Blocks are two thirds of the lines read (128 B each for `double`).
- **Near-first:** `first_blocking` with every face blocking takes 3.8 µs across the large
  city where the whole segment's ordered hits take 150 µs, and 2.2 µs against 36 µs on the
  small one. A `spans` with nothing blocking pays about 8 % over `ordered_hits` for the
  near order.
- **Morton order:** fewer L1 and TLB misses (large city, `locate`: L1 18.6 → 14.9, DTLB
  4.9 → 2.9 per point), and up to 20 % less time for `locate`; the long segments barely
  change.
- **Batches on every band** (16 logical processors, under the load above): `locate` 0.20 µs
  per point; `spans` across the large city 21 µs, against 181 µs one by one; `first_blocking`
  0.5 µs.
- **Node layouts** (bench code, from one binary SAH tree over the same blocks, collapsed
  to 4 or 6 children; traversal only). Large city, per segment across:

  | layout | node size | nodes | blocks in leaves met | lines | L3 misses | STLB misses |
  |---|---|---|---|---|---|---|
  | as built, 4 children | 128 B | 464 | 891 | 2709 | 1745 | 193 |
  | float, 4 | 128 B | 455 | 892 | 2693 | 1720 | 197 |
  | float, 6 | 192 B | 362 | 892 | 2870 | 1834 | 215 |
  | quantised, 4 | 64 B | 455 | 892 | 2238 | 1449 | 171 |
  | quantised, 6 | 64 B | 363 | 892 | 2146 | 1399 | 172 |

  - quantised boxes (8 bits per bound over a power-of-two step) add no leaves; they read
    17–21 % fewer lines, and have as many fewer L3 misses. At a twentieth: 160 lines
    against 127 and 121;
  - the time of the traversal alone didn't differ beyond the noise, either way: the
    decode, in scalar code at the SSE2 baseline, costs what the smaller nodes save, while
    the tree is in the caches;
  - the bench's builder and the tree as built give the same counts, so the comparison is
    of layouts, not of builders.
- **A float copy of each block as a first filter** for `double` (a 64 B copy read first,
  the 128 B block only if the filter passes). Modelled, large city across: 2709 → 2322
  lines and 1745 → 1440 L3 misses, but STLB misses 193 → 282, as two arrays are read. A
  filter as good as the block's box gains that much; one that rejected every miss would
  gain no more on the cities, whose walls are axis-aligned (a box met is a triangle
  crossed), and 24 % of lines on the terrain.

### 6.2 Treelet sizes (`bench_bvh_mem` §5, Stage B W10)

- **How:** the same complexes cut at 32, 96 and 224 blocks, and into one treelet, which is
  the flat tree under a top tree of one node; modelled reads per query as in §6.1, warm,
  in Morton order. One treelet reproduces §6.1 (2712 lines across the large city, against
  2709).
- **Large city (10⁶ faces), against one treelet:**

  | size | treelets | memory | across: lines, L3 misses | 1/20: lines, L3 misses | `locate` lines | near-first lines |
  |---|---|---|---|---|---|---|
  | 32 | 43 397 | +6.2 % | +16 %, +13 % | +14 %, +15 % | +0.7 % | +5 % |
  | 96 | 16 348 | +2.4 % | +9.4 %, +6.0 % | +7.8 %, +7.1 % | 0 | +2 % |
  | 224 | 7 604 | +1.1 % | +6.8 %, +3.0 % | +6.0 %, +3.9 % | +2 % | +9 % |

- **City (1.1·10⁵ faces, in L3):** at 96, +9.7 % lines across, +7 % at a twentieth, +2 %
  for `locate`; at 32, +14 %; at 224, +5.5 %.
- **Times** didn't differ beyond the noise at any size (large city across: 169 µs for one
  treelet, 179–190 µs for the others; `locate` 1.1–1.5 µs), nor did build times
  (497–571 ms).
- **Where the extra reads come from:** more nodes (550 against 465 across the large city
  at 96). The top tree, rebuilt over treelet boxes, is a worse tree than the levels it
  replaces, and a group of a node's children becomes a treelet with its own root. The
  first layout also read each treelet's 72-byte table entry and order slot, which cost
  +41 % lines for `locate` on the city; the `Ref`s (§2.1) and one treelet per top-tree
  leaf removed that.
- We set the default to 96. The plan's rule asked for the smallest size that loses no time beyond
  the noise, and that rule would pick 32. But the noise is about 30 %, and the model shows that
  32's cost is real: 13–15 % more L3 misses on segments, against 6–7 % at 96. 224 reads
  least on long segments but more for near-first, and makes each rebuild in an update
  larger. W11a measures update times and may revisit it.

### 6.3 Updates (`bench_bvh_update`, Stage B W11a)

- **How:** `Treelets::update` of n faces' blocks, each moved by a quarter unit, the faces
  clustered (a run in Morton order) or scattered; the fastest of 21 runs (5 from 10³
  faces), each on a fresh copy of the tree and map. One thread except for the parallel
  rebuilds; the machine was loaded as in §6.1.
- **Large city (10⁶ faces), ms:**

  | size | full build | 1 face | 100 clustered | 100 scattered | 10⁴ clustered | 10⁴ scattered |
  |---|---|---|---|---|---|---|
  | 32 | 643 | 1.70 | 2.15 | 2.78 | 15.0 | 64.7 |
  | 96 | 579 | 0.43 | 0.72 | 1.89 | 14.8 | 116 |
  | 224 | 554 | 0.16 | 0.53 | 3.15 | 15.2 | 159 |

- **City (1.1·10⁵ faces):** one face 0.03–0.04 ms at every size, against a 56 ms build;
  10⁴ scattered faces 23–29 ms.
- **What costs what:**
  - a fixed part, O(treelets): the table copied once, the top tree's nodes copied for the
    refit, the Refs copied, the bounds and quality retaken. At 96 blocks it is about
    0.4 ms for the large city. The first version copied the table twice and recomputed
    the refit's links every time: 1.6 ms;
  - a part per treelet rebuilt, O(size): scattered faces touch one treelet each, so
    smaller treelets rebuild less (10⁴ scattered faces: 65 ms at 32, 159 ms at 224).
- **Unchanged faces** given to `FaceBvh::update` cost T(f) and the comparison: 1.4 ms for
  10³ faces at 96, 0.03 ms for 10.
- **Drift:** 2000 updates of 10 clustered faces moved by up to 1 % of the model, one
  after another: 0.76 ms each at 96 on the large city (0.38 at 224, 5.6 at 32); quality
  ended 4–6 % above the build's at every size, so `degraded()` stayed false; 7
  compactions, each when the buffers reached 257. Memory stays within twice the live
  bytes by the compaction rule (153 MB against 147 MB at a build, large city; 23 against
  16.5 MB on the city).
- **The size stays 96.** 224 halves the fixed part but triples the cost of scattered
  edits against 32 and reads more for near-first (§6.2); 32 has 2.7 times as many
  treelets, so its fixed part is four times 96's. 96 keeps a one-face update under half
  a millisecond on 10⁶ faces, about 1/1300 of a build.
