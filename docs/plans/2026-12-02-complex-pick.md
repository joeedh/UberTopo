# Plan: picking a complex (SP2, `pick`)

- **Status:** v2, after one fresh-context review (§6). **Implemented** (§6,
  "Implementation"): `spatial_detail::pick` in `dcc/complex_spatial.h`, tests in
  `tests/dcc/test_dcc_pick.cc`, timings in `bench_dcc_spatial`.
- **Follows:** `2026-12-01-complex-spatial.md` (SP1: bounds, `closestElements`,
  `invalidate`). OQ-S2 there was decided on 2026-12-02: `pick` first, `elementsInRegion`
  after it.
- **Goal:** coredcc's `pickScene` finds a complex's vertices, edges and faces under a cursor,
  and its faces hide what is behind them. Today it finds only the complex's bounds box
  (`pick_scene.cc:125-131`, `sink.box(e.localBounds)`).
- **Repos:** UberTopo only (`dcc/complex_spatial.h`, its tests). coredcc's `pick` slot,
  `PickQuery` and `PickSink` (`coredcc/scene/pick.h`, `capabilities.h:126-169`) are used
  as they are.

## 1. Scope

- **In:**
  - The optional `pick(query, sink)` slot on the complex's Spatial adaptor.
  - It gives the sink every live vertex, edge and face that may be near the cursor, as
    the shapes SP1's `closestElements` already measures: vertices as points, edges as their
    chains' segments, faces as T(f)'s triangles, or their loop segments when T(f) fails.
  - Culling by the query's half-spaces: per element by its cached box, then per segment
    and per triangle by its corners (§2.2).
- **Out:**
  - `elementsInRegion` (SP3, the next stage).
  - A BVH. SP1 scans its cached arrays; this scans them too, with culling (§4).
  - A pixel radius for vertices or edges (they are drawn by the host; the query's radius
    and `PickOptions::shapeRadius` cover nearness).
  - Instances. A complex has none; the sink's instance stays -1.

## 2. Design

### 2.1 What the sink is given

- **Space:** the complex's tile-local frame, the same as SP1's bounds and nearest queries.
  The object's transform carries the frame's origin (SP1 §2.2, OQ-S3). `PickQuery`'s
  planes and ray are in object space (`RegionQuery`, `pick.cc:45-58`).
- **Elements are rows**, as in SP1 §2.1. `sink.element(domain, row)` is called before each
  element's shapes, **every time, faces given only to occlude included**: the sink keeps a
  hit by the domain last set (`pick.cc:273`), so a face's triangles given under a stale
  Edge domain would come back as edge hits. Rows past `INT32_MAX` are not given (SP1's
  rule).
- **Point (vertices):** `sink.point(p)` for each live vertex, when `query.wants(Point)`.
- **Edge:** for each live edge, `sink.segment(a, b)` for each consecutive pair of its chain
  (`vs[0]`, its flattening points, `vs[1]`), when `query.wants(Edge)`.
- **Face:**
  - A face with T(f): `sink.triangle(a, b, c)` for each triangle, in T(f)'s winding, which
    winds with the face's front (`face_tess.h:20`). That gives the hit's normal and
    `backFacing`.
  - A face whose T(f) failed: `sink.segment` for each loop segment, only when Face is
    wanted. Segments are thin (`pick.cc:401`), so they never occlude (OQ-P1, closed).
  - Faces are given when `query.wants(Face)` **or** `query.occlusion()`. The sink uses a
    surface of an unwanted domain only to occlude (`pick.cc:266-273`), so a face hides the
    vertices and edges behind it even when faces aren't wanted.
  - Faces with no shapes (`tess_pts` empty, `tess_box` empty) are skipped, as
    `closest_elements` does. An empty box is inverted, and `boxOutside` would answer "not
    outside" for it.
  - Curved and surfaced faces give T(f) of their refined skeleton, a coarse stand-in for
    the true surface (the same as SP1). A hit's point and normal are T(f)'s.
- **Order:** domains Point, Edge, Face; rows ascending within each. The sink takes shapes
  in any order (`pick.h`, PickSink).

### 2.2 Culling

- **The planes:** six, in object space: four sides, near and far (`view.cc:392-398`). A
  finite `maxViewDistance` replaces the far plane when it is nearer (`pick.cc:137-145`).
- **The test:** `coredcc::bvh::boxOutside(lo, hi, plane)` (`coredcc/bvh/kernels.h:70`). It
  is conservative: rounding only makes it answer "not outside". It takes `lo`/`hi`
  pointers, so a point is tested as `boxOutside(&p[0], &p[0], plane)`.
- **Why it is exact:** the side planes are a square at least as wide as the sink's round
  radius (`view.cc:373-383`); the sink itself clips to near and far (`outline.cc:380-386`)
  and rejects hits past `maxViewDistance` (`pick.cc:257`). So a shape outside a plane can't
  give a hit.
- **Per element:** an edge's `Run::box` and a face's `tess_box`. Both are built from the
  exact doubles given to the sink (`refill_edges`, `current_faces`), so they contain every
  shape.
- **Per shape:** within an element that passes, each segment and triangle is skipped when
  all its corners are outside one plane (the box of its corners through `boxOutside`). A
  heightfield face's `tess_box` can span the whole terrain, so without this a pick would
  send all of its triangles through the sink's clipping (review finding 4).

### 2.3 Freshness and cost

- `pick` reads `current_faces(b)`, as the Face nearest query does, whenever it gives faces.
  `PickOptions::occlusion` defaults to true (`pick.h:76`), so almost every pick does, even
  one for vertices only. Only a pick with occlusion off and Face not wanted reads
  `current(b)` alone.
- **The full refill (~1.5 s on the daylit road) is not the pick's.** `localBounds`, which
  `evaluateScene` calls, already refills the vertices, edges and bounds. What the first
  pick adds is filling T(f): about 250 ms on the daylit road (SP1 §9, "first Face query
  after a full refill"; 0.15 s of it is face sampling).
- After an edit, a pick refills only what changed, by SP1's keys.
- **Threads, Busy, exceptions:** `pick` fills the cache from a const call, as
  `closestElements` already does. Spatial is called from one thread (SP1 §2.3), and
  `pickScene` holds Busy over commands and evaluation (`pick_scene.h:30`), so the complex
  can't change during a pick. Nothing in the slot throws; if it did, `scope.thrown()` would
  drop this object's hits (`pick_scene.cc:127-129`).
- **W1c** of the UV plan moves Spatial's T(f) onto the block's shared cache. `pick` reads
  face triangles through the same accessor as `closestElements`, so W1c changes one place.

### 2.4 Registration

- `BIND_ADAPTOR_METHOD(st, pick, S::pick, MARGS("query", "sink"))` in
  `register_complex_spatial`, beside the SP1 slots. The slot is optional in coredcc
  (`BIND_OPTIONAL_METHOD`, `capabilities.h:169`); with it bound, `pickScene` asks it
  instead of the bounds box.
- `complex_spatial.h` is 17.5 KB; with `pick` it stays under the 40 KB limit.

## 3. Tests (`test_dcc_spatial.cc`)

- **Views:** an UberTopo test helper copies coredcc's `viewOf`
  (`coredcc/tests/scene/pick_fixture.h:37-70`; coredcc's test headers aren't on UberTopo's
  include path): `View` plus `litestl::math::lookAt` / `perspective` / `orthographic`, then
  `ViewMath::set` (`view.h:31-60, 105-115`). `evaluateScene` runs before every `pickScene`
  (`pick_scene.h:21-22`).
- **Two levels:** T1, T2 and T6 go through `pickScene`. T3 and T5 call the slot directly,
  with a hand-built `PickCursor`, `PickQuery` and `PickSink`, because `pickScene` keeps one
  hit per object (`pick.cc:211`) and passes a finite `maxViewDistance` only with
  `maxHits == 1` and an earlier object found (`pick_scene.cc:48-51, 113-123`).
- **T1, each domain:** a small complex (two triangles sharing an edge, flat, in z = 0),
  viewed through `pickScene`:
  - the cursor on a vertex finds that vertex row (Point);
  - on an edge's middle, that edge row (Edge);
  - inside a face, that face row (Face), with the hit's point on the face;
  - **winding:** the hit's normal has the sign of the face's known front, and `backFacing`
    is false from the front and true from behind. Repeated on one projected
    (heightfield) face, whose front comes from its projection axis, not its plane.
- **T2, domains mask:**
  - Face only: no vertex or edge hit.
  - Point only, and Edge only, with occlusion on: no hit has domain Face, and no edge hit
    carries a face's row (catches a missing `sink.element(Face, f)`, §2.1).
- **T3, occlusion (direct):** a vertex under a face, a second sheet below the first, the
  gap larger than `slope * reachAt` (`pick.cc:269-270`), or the vertex doesn't count as
  behind the face.
  - With occlusion on, `sink.occluder().behind` is less than the vertex hit's
    `viewDistance`; with occlusion off, the occluder is empty.
  - The same with domains = Point only: the face still makes the occluder (faces are given
    to occlude).
- **T4, failed T(f):** SP1's planar bowtie fixture (SP1 §9; the editor refuses a
  non-planar face, so a failing heightfield face can't be built). The face is found by its
  loop segments, as thin.
- **T5, culling is exact (direct, an oracle):** for random cursors, views and options, a
  sink given every shape without culling and the culled sink keep the same hits (`kept()`,
  compared as sets of domain, element, distance and view distance).
  - Randomised as coredcc's `testLoop` does (`test_scene_pick.cc:97-126`): `radius`,
    `shapeRadius`, orthographic or perspective, a near plane behind the eye, a finite
    `maxViewDistance` and `nearSurfaces` true or false.
  - On a random complex and `terrain_sheet`, in every build. The daylit-road run is with
    the long tests, Release only (SP1 left `test_daylit_road` out of Debug).
- **T6, freshness:** move a vertex through `complex.set`, pick again, and the hit follows
  it; delete a face, and it is no longer found.
- **Timing (Release, recorded in §6, not asserted):** on the daylit road, a pick over the
  road with the cache warm; the first pick, which fills T(f); and a pick over the largest
  face (the terrain's), which is what per-shape culling is for.

## 4. Risks

- **Scanning every element per pick.** The daylit road has 2,073 vertices and 1,897 faces,
  but its terrain face carries most of the 128k sample points and its edges 66k flattening
  points (SP1 §9). Per-shape culling keeps the sink's work to what is near the cursor; the
  scan itself still visits every shape of an element that passes. If the timing over the
  terrain is more than a few milliseconds, a later stage adds a BVH over the cached shapes
  (coredcc's `GeometryBvh`, the BVH-interop rule).
- **The first pick fills T(f)**, about 250 ms on the daylit road. A host that picks on
  hover pays it once after load, and after edits only for the faces that changed.
- **Coarse faces.** A curved face's hit is on T(f), up to the skeleton tolerance off the
  true surface. That is what SP1 reports too; B3's render tessellation is later.

## 5. Open questions

- **OQ-P1 (closed by the review):** whether a face whose T(f) failed should also be given
  as loop segments when only occlusion asks for faces. Segments are thin and never
  occlude, and the sink drops a hit of an unwanted domain, so giving them would change
  nothing. They are given only when Face is wanted.

## 6. Record

### Review 1 (fresh context, 2026-12-02)

- **Confirmed:** occluders from unwanted domains (`pick.cc:266-273`); `pick` replaces the
  bounds box (`pick_scene.cc:125-131`); planes in object space, six of them, with
  `maxViewDistance` replacing far; `boxOutside` on a point; boxes built from the exact
  doubles given to the sink; T(f) winds with the face's front.
- **High:**
  1. T3's Point-only case could never fail through `pickScene` (one hit per object, and
     the occluded vertex was the only candidate). → T3 calls the slot directly and checks
     the occluder; the gap must exceed `slope * reachAt`.
  2. T5 through `pickScene` never used a finite `maxViewDistance`. → T5 builds the query
     directly and randomises it like coredcc's `testLoop`.
  3. T5 on the daylit road in Debug was infeasible. → a random complex and
     `terrain_sheet` by default; the daylit road with the long tests, Release only.
- **Medium:**
  4. A heightfield face's box spans the terrain. → per-shape culling (§2.2), and a timing
     over the largest face.
  5. "Normal along ±z" couldn't catch a winding flip. → sign against the known front,
     `backFacing` from both sides, plus a projected face.
  6. The cost figures were wrong: the first pick adds ~250 ms (not 0.15 s), the full
     refill is `localBounds`'s, and occlusion defaults to on. → §2.3 rewritten.
  7. Building views wasn't addressed. → the `viewOf` helper, `evaluateScene` first.
  8. A self-touching heightfield face can't be built. → T4 reuses SP1's bowtie.
- **Low:**
  9. `sink.element(Face, f)` must be set for occlude-only faces. → §2.1, and a T2 case.
  10. Skip faces with no shapes (inverted boxes). → §2.1.
  11. OQ-P1 is moot. → closed.
  12. Threads, Busy and exceptions should be stated. → §2.3.
  13. `BvhPlane::side` has no tolerance. → §2.2 uses `boxOutside` on the point only.

### Implementation (2026-12-02)

- **Code:** `spatial_detail::pick(b, query, sink, cull = true)` and its `pick` slot, in
  `dcc/complex_spatial.h` (now 21.6 KB). `cull = false` gives every shape, for the
  oracles.
- **Tests:** `tests/dcc/test_dcc_pick.cc`, a new file (`test_dcc_spatial.cc` is 29 KB).
  T1 (each domain, winding from both sides, a projected terrain face), T2, T3, T4, T5 and
  T6 as planned.
  - The fronts are checked against the Newell normal of each face's outer loop, gathered
    without T(f), so the winding check doesn't trust T(f).
  - T5 runs 300 rounds on each small complex and 60 on the terrain sheet. Its first
    version drew `domains` as raw bits 0-7 and aimed up to 30 px off with a radius of at
    most 8, so only ~10% of rounds had hits; it now draws a non-empty subset of the
    Point, Edge and Face bits and aims within `0.7 * radius + 1` px. Release: 105, 110,
    92 and 22 rounds with hits. Each run asserts at least a fifth have hits.
- **Departure:** the daylit-road culling check is in `bench_dcc_spatial` (48 cursors on a
  grid, culled against unculled), not in a long ctest. The bench is where SP1 measures
  the road, and the road costs ~2 s to place.
- **Mutants (7 of 7 caught):** faces only when wanted (T3), no `element()` for faces
  (T2), triangle culled on two corners and segment on one end (T5), failed faces dropped
  (T4), winding reversed (T1), vertices dropped by an inverted plane test (T5).
- **Timings (Release, daylit road, bench_dcc_spatial):**
  - first pick after a refill, which fills T(f): 276-326 ms (the nearest Face query that
    fills it: 379 ms in the same run; the machine was loaded);
  - a warm pick over the road: 0.07-0.08 ms, 5.4 hits kept;
  - a warm pick over the terrain alone: 0.05 ms, 6 hits kept;
  - an unculled pick: 29-41 ms. So culling, per element and per shape, is what keeps a
    pick under a tenth of a millisecond; no BVH is needed at this size (§4). (Added later by
    `2026-12-20-spatial-face-bvh.md`, for complexes with more faces.)
  - culled == unculled at 48 of 48 cursors, 36 with hits.
- **Suites:** Release 86 of 86 (`test_dcc_pick` new). Debug: `test_dcc_pick` (9 s) and `test_dcc_spatial` (29 s) pass.
