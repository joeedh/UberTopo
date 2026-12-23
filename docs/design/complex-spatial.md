# Complex spatial queries: pick, box select and the face BVH

- **Status:** pick (SP2), box select (SP3) and the face-BVH choice (2026-12-20) are built.
  Bounds, the cache and the EditCommand notices (SP1) are not described here yet.
- **Where:** `dcc/complex_spatial.h` (slots), `dcc/region_clip.h` (shape tests),
  `dcc/face_rows.h` (candidate rows from the tree). Tests: `tests/dcc/test_dcc_pick.cc`,
  `test_dcc_region.cc`, `test_dcc_spatial.cc`, `test_dcc_random.cc`; timings in
  `bench_dcc_spatial` and `bench_dcc_faces`.
- **Coredcc side:** DEC-023 (one `AnyBvhSource` primitive per tree). The slots are coredcc's
  `pick` and `elementsInRegion`, both optional; `closestElements` is required.

## 1. What the slots answer

- **Elements are rows.** A hit names a vertex, edge or face row of the complex as it was at
  the last `evaluateScene`. Rows past `INT32_MAX` are not reported.
- **Shown geometry** (the same as `closestElements`):
  - Point: each live vertex.
  - Edge: each live edge's flattened chain, as segments.
  - Face: T(f)'s triangles. A face whose T(f) fails is given by its loop segments.
    Segments are thin, so they never occlude.
  - A face with no shown geometry (empty points or box) is skipped. An empty box is
    inverted, and `boxOutside` would call it "not outside".
- **Space:** the complex's tile-local frame. The object's transform carries the origin.
- **Order:** domains Point, Edge, Face; rows ascending within each.
- **Pick** feeds `PickSink`:
  - the sink keeps a hit by the domain last set, so `sink.element(domain, row)` must be
    called before every element's shapes, including faces given only to occlude;
  - faces are given when Face is wanted **or** occlusion is on (the default), so a face hides
    what is behind it even when faces are not wanted. Their loop segments are given only
    when Face is wanted.
- **Box select** (`elementsInRegion`) answers "touch": an element is returned when some point
  of its shown geometry lies inside every half-space of the query.
  - A box drawn wholly inside a face whose T(f) failed misses it.
  - Object mode (`pickRegion` with no domain) asks Point, then Edge, then Face, and takes
    the object on the first non-empty answer. A face covering the box with no vertex or edge
    in it is found on the third call.
  - Enclose (the whole element inside) is not offered: the slot has no mode argument.
    Whether the owner wants it is open (it would need a coredcc change).
- **Errors:** none. The slots set no sticky error and change nothing.

## 2. Culling is exact

- **Planes:** six, in object space, unnormalised: four sides, near and far. A finite
  `maxViewDistance` replaces the far plane when nearer.
- **Why a culled answer equals an unculled one:** every plane sum runs in `boxOutside`'s order.
  Floating-point rounding is monotone, so a box that `boxOutside` rejects has every shape in it
  rejected, and a box that `inside_all` accepts has every corner accepted. The tests compare
  culled and unculled answers and expect them equal.
- **Tolerance** is coredcc's `outsidePlane`: a shape is outside a plane when its largest
  `n·p + w` over its corners is below `-8ε·size`, where `size` is `|w| + Σ|nₐ|·max|pₐ|`.
  Box and shape use the same rule, so a culled element has every shape outside too.
  Pick's side planes already widen by `1e-12` of their translation terms, so the rounding
  excludes nothing shown.
- **Cull order:**
  - a face that is not live, has no points or has an empty box is skipped before any box test;
  - an element whose box is outside one plane is rejected;
  - an element whose box is inside every plane is accepted without testing its shapes
    (`inside_all`). A large selection box takes most faces this way;
  - otherwise each shape's own box is tested, then the exact test.
- **Per shape matters.** A heightfield face's box spans the whole terrain, so without a
  per-triangle and per-segment cull a pick sends every triangle through the sink's clipping.
- **Shape tests:**
  - point: no plane has it outside;
  - segment: Cyrus-Beck clipping of the parameter interval;
  - triangle: Sutherland-Hodgman clipping as a polygon (at most nine vertices, fixed buffer);
  - a shape with a non-finite corner is out before any clipping.
- **Degenerate planes:** an invalid view gives plane 0 a zero normal and `w = -1`, so every
  shape is out. A zero normal with `w >= 0` (no far plane, or a default region) excludes nothing.
- **Cost** (Release, daylit road, 1,897 faces): an unculled pick 29–41 ms, a warm culled pick
  0.07–0.08 ms. The first pick after a refill fills T(f), 250–330 ms; that is the cost to expect
  on a host that picks on hover after load.

## 3. Face queries use the face BVH only when it pays

- **Candidates, then the same code.** The tree chooses rows. Each row then goes through the
  existing box and shape tests, so a row too many costs time and changes nothing.
- **Coverage rule:** a node's box contains the blocks below it, and a face's blocks cover its
  shapes. A face without T(f) is one bad block holding the box of all its points, which contains
  the loop segments. So no face the box test would accept is missed.
- **Precondition:** finite positions. A box made from a NaN does not contain its points, and the
  editor does not refuse NaN positions.
- **Scan or tree** (`SpatialCache::face_search`, constants in `face_rows.h`):
  - fewer than 512 rows: always scan;
  - the first 2 Face queries after a refill scan, since an update costs about that much;
  - the first build waits until the block's scans have cost about as much as a build:
    `scans * rows >= 8 * triangles`;
  - a search visits at most one node per 8 rows of budget, then scans. Without the budget, a
    search over most of the tree costs far more than a scan where a few faces hold most blocks
    (the daylit road: 1,897 faces, 204k blocks; a region over everything took 5.6 ms against 0.07 ms);
  - `cull = false` never uses the tree (the oracle).
- **Infinite radius:** coredcc's `NearSink::radius()` stayed infinite when full, so unbounded
  nearest queries scanned until coredcc `d4f718a`. See `debugging.md`.
- **Measured** (Release, ms, scan / tree): a region of 20 px on 99,856 faces 3.0 / 0.06;
  nearest with a finite radius on the same 99,856 faces 3.0 / 0.002. Pick is the exception:
  its vertex and edge scans are not replaced, so the tree saves less (4.6 / 1.9 ms on that model).
- **Tree maintenance:** an update after one vertex moved costs 0.4 ms on 99,856 faces; the first
  build 56 ms on that model. Every compact, and its undo, rebuilds the tree at once even if no query
  follows (`EditBvh::rebuild_if_used`).

## 4. Not covered here, and open

- Persistent IDs are not reported; hits name rows.
- Instances and AnyBvh splitting are out of scope (DEC-023 lists them as open).
- Box select on a failed face misses boxes inside it (a rare case: `NoTess` faces).
- Vertices and edges have no tree: pick and box select scan their cached arrays, with the cull above.
