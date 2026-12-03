# Plan: box select in a complex (SP3, `elementsInRegion`)

- **Status:** v2, after one fresh-context review (§6). **Implemented** (§6, "Implementation"):
  `spatial_detail::elements_in_region` in `dcc/complex_spatial.h`, the shape tests in `dcc/region_clip.h`, tests in
  `tests/dcc/test_dcc_region.cc`, timings in `bench_dcc_spatial`.
- **Follows:**
  - `2026-12-01-complex-spatial.md` (SP1: bounds, `closestElements`, `invalidate`).
  - `2026-12-02-complex-pick.md` (SP2: `pick`). OQ-S2 in the SP1 plan put `elementsInRegion` after `pick`.
- **Goal:** coredcc's `pickRegion` finds the vertices, edges and faces of a complex that lie in a box (or any
  convex region) of the image. Today it finds nothing in an element domain, and in object mode it takes the
  complex by its bounds (`pick_scene.cc:149-209`).
- **Repos:** UberTopo only (`dcc/`, its tests). coredcc's `elementsInRegion(query, domain)` slot,
  `RegionQuery` and `ViewRegion` (`coredcc/scene/capabilities.h:133-171`, `scene/pick.h:26-54`,
  `draw/view.h:86-98`) are used as they are.

## 1. Scope

- **In:**
  - The optional `elementsInRegion(query, domain)` slot on the complex's Spatial adaptor. It returns the rows
    of the live elements of `domain` that touch the region.
  - Tests against an independent oracle, and a timing in `bench_dcc_spatial`.
- **Out:**
  - Occlusion ("only what is visible"). coredcc's contract says hidden things are found
    (`pick_scene.h:61`).
  - An "enclosed" mode (the whole element inside). The slot has no mode argument; see OQ-R1.
  - A BVH. SP2 showed that culling the cached arrays is fast enough (§2.4).
  - Render geometry (B3, coredcc A3). It adds slots to the same adaptor later.

## 2. Design

### 2.1 What the slot answers

- coredcc's words: "the elements of a domain that may be in a region". A superset is allowed. `pickRegion`
  returns exactly what the slot returns, so a loose answer selects too much.
- **Rule ("touch"):** an element is returned when some point of its shown geometry is inside every one of the
  query's half-spaces `n·p + w >= 0`, up to the tolerance of §2.3. The shown geometry is the geometry `pick`
  gives (SP2 §2.1), from the same cache:
  - **Point:** each live vertex, by its position (`sc.verts`, `sc.pts`).
  - **Edge:** each live edge's flattened chain (`sc.edges`, `sc.chain`): touches when a segment does.
  - **Face:** each live face's triangles T(f) (`face_entries[f].tess_pts`, `tris` true): touches when a
    triangle does. A face whose triangulation failed (`tris` false) is given by its loop segments, so it
    touches only when its boundary does: a box drawn wholly inside a failed face misses it. A face with no
    shown geometry (empty `tess_pts` or box) is never returned. This matches `pick`.
- **Order:** ascending row. coredcc says "in no particular order"; ascending makes the result deterministic.
- **Other domains** (`None`, out of range): an empty vector.
- **Rows above `INT32_MAX`:** stop, as `pick` and `closestElements` do.
- **Object mode:** `pickRegion` with domain None asks Point, then Edge, then Face, and takes the object on
  the first non-empty answer (`pick_scene.cc:186-197`). A face that covers the box with no vertex or edge in
  it is found on the third call. No extra work is needed for this.
- **Errors:** none. The slot sets no sticky error and changes nothing (`capabilities.h:131`).

### 2.2 Tests per shape

None needs normalised planes (coredcc's planes are clip-space rows mapped to object space, not unit normals;
`view.cc:395-413`). Every test uses one tolerance rule, coredcc's own (§2.3).

- **Non-finite corners:** a shape with a non-finite corner is out, checked before any clipping. (Clipping a
  triangle with one NaN corner would still keep its finite inside corners.)
- **Point:** in when no plane has it outside by §2.3's rule.
- **Segment [a, b]:** clip the parameter interval [0, 1] by each plane (Cyrus-Beck) against the widened
  half-space `n·p + w + t >= 0` (`t` from §2.3). Both ends below: out. Opposite sides: narrow the interval.
  In when the interval stays non-empty.
- **Triangle:** clip the triangle as a polygon against each widened plane in turn (Sutherland-Hodgman, at
  most 3 + 6 = 9 vertices, a fixed-size buffer). In when a vertex survives all six planes.
- **Degenerate planes:** `regionAround` gives plane 0 a zero normal and `w = -1` for an invalid view
  (`view.cc:403-405`): every shape is outside it. A zero normal with `w >= 0` (no far plane, `view.cc:285`,
  or a default `ViewRegion`) excludes nothing.

### 2.3 Tolerance: one rule, coredcc's

- A shape is outside a plane when `coredcc::bvh::outsidePlane(best, size)` says so (`kernels.h:58-64`):
  `best` is the largest `n·p + w` over the shape's corners, and `size` is `|w| + Σₐ |nₐ|·max|pₐ|` over
  them, the same sizing `boxOutside` gives the shape's own box (`kernels.h:67-79`). So `t = 8ε·size`.
- The element cull uses `boxOutside` on the element's box, whose `size` is at least each shape's. So a culled
  element has every shape outside too, and the culled and unculled answers agree except for a shape within
  a few ulps of a plane. The extra `1e-12` slack of v1 is dropped (review L3): the view already widens its
  planes by `1e-12` of their translation terms (`view.cc:407-410`, `pick.cc:44-58`), so that rounding
  excludes nothing it shows.

### 2.4 Culling and cost

- **Guards first, in `pick`'s order** (`complex_spatial.h:567`): a face that isn't live, has no `tess_pts` or
  has an empty `tess_box` is skipped before any box test, so no test sees an inverted box.
- **Per element, by its box** (as `pick`): `outside_any(planes, box)` rejects an element whose box is
  outside one plane.
- **New: inside all.** An element whose (non-empty) box is inside every plane (each plane's minimum over the
  box, computed like `boxOutside`'s maximum, is `>= 0`) is returned without testing its shapes. With a large
  selection box most elements take this path.
- **Per shape:** the shape's own box against each plane, then the exact test of §2.2, stopping at the first
  shape that is in.
- **Cost estimate** (from SP2's record, `2026-12-02-complex-pick.md` §6): over the road, the first call after
  an edit fills T(f), 276-326 ms, as `pick`'s does; an unculled pick of every shape takes 29-41 ms. A region
  tests each shape at most once, with less work than a pick, and inside-all and the cull skip most of them,
  so a warm region over half the road should take a few ms. The bench records the real figure and the
  triangle count.
- **Which cache:** Point and Edge use `current(b)`; Face uses `current_faces(b)`, which fills T(f). An object-
  mode query fills T(f) only when no vertex or edge was found.
- **Object mode builds whole vectors.** `pickRegion` with domain None only needs to know whether the Point
  answer is empty, but the slot builds it in full. Fine at this scale. The only live caller today is object
  mode (`select_tool.cc:70`); the element domains have no consumer yet.

### 2.5 Registration

- `Slots<C>::regionElements(const ComplexBlock<C> &, const RegionQuery &, ElementDomain)` returning
  `litestl::util::Vector<int32_t>`, bound with
  `BIND_ADAPTOR_METHOD(st, elementsInRegion, S::regionElements, MARGS("query", "domain"))` in
  `register_complex_spatial`. `localBounds` shows that an adaptor slot can return by value.
- **File size:** `complex_spatial.h` is 21.6 KB. The shape tests (§2.2) go in a new header,
  `dcc/region_clip.h` (pure geometry, no complex), so they can be tested on their own; the slot goes next to
  `pick`.

## 3. Tests (`tests/dcc/test_dcc_region.cc`)

- **Fixtures:** reuse `test_dcc_pick.cc`'s complexes (two triangles, sheet over vertex, bowtie, terrain) and
  its `view_of(Cam)`. Move them to a shared `tests/dcc/pick_fixtures.h` if the new test would copy them.
- **Order of writing:** `test_each_domain` first, since it is the first use of an adaptor slot that takes an
  `ElementDomain` and returns a `Vector` (review L7).
- **Shape tests (`region_clip.h`), against an independent oracle:**
  - Regions: mostly `regionAround` over random views; the rest six planes through random points of the shape
    with random normals, scaled by 1e-6 to 1e6, some with zero normals. The test asserts that "in" comes up
    in 30-70% of cases, so the comparison isn't trivially "out".
  - Oracle for a triangle: a 2-D feasibility test in barycentric (u, v). The triangle's three constraints and
    the six planes make nine half-planes. A plane whose (u, v) coefficients are both zero (zero normal, or
    parallel to the triangle) is a constant check, not a line. The set is non-empty if and only if some point
    where two boundary lines cross satisfies all nine (it is bounded, so a non-empty set has a corner). Pairs
    with `|det|` below a relative threshold are skipped: a feasible polygon has at least three corners, so
    losing one doesn't change the answer, and a single feasible point is a boundary case (below). It shares
    no code with the clipper.
  - Oracle for a segment: the same in one dimension (the interval's ends and each plane's crossing).
  - **Boundary cases:** the oracle runs twice, with every constraint loosened by `ε` and tightened by `ε`,
    `ε = 1e-9·(Σₐ|nₐpₐ| + |w|)` at the shape's corners. A shape is compared only when the two runs agree. Per
    element, an element is compared only when every one of its shapes was. The test logs how many were
    skipped, and fails if more than 1% were.
- **Slot tests, through coredcc:**
  - `test_each_domain`: a box around one known vertex, edge and face of the fixture returns exactly those,
    per domain; a box in empty space returns nothing.
  - `test_against_oracle`: random view boxes over each fixture. The slot's answer equals, per element, "some
    shown shape is in" as the oracle decides it (boundary cases excepted).
  - `test_fast_paths_agree`: the same boxes with the inside-all and box culls turned off (a `cull` flag, as
    `pick` has) give the same answer.
  - `test_failed_tess`: a box inside a face whose triangulation failed misses it; a box over its boundary
    finds it. A face with empty `tess_pts` under a box over everything is not returned.
  - `test_invalid_view`: calls the slot directly with `RegionQuery(invalid, identity)` and gets nothing in
    every domain. (Through `pickRegion` the scene's object BVH rejects every object first, so the slot would
    never run; review H1.)
  - `test_pick_region`, through `coredcc::pickRegion` on a scene holding a complex made by
    `ubertopo.complex.newObject` with a translated origin (review L6):
    - finds its elements in each domain;
    - in object mode takes the object for a box that covers only a face's interior;
    - in object mode does **not** take it for a box inside its bounds that touches no element (the bowtie's
      gap). This is the behaviour the slot changes (`pick_scene.cc:178`).
  - `test_freshness`: moving a vertex out of the box and back changes the answer with no `invalidate`, as
    SP2's freshness test does.
- **Mutation check:** before landing, hand-mutate each test (§2.2) and each cull (§2.4) and confirm a test
  fails, as SP2's record did.
- **Bench:** `bench_dcc_spatial` times a region over the road and over the terrain, warm and after a refill,
  and checks that culled and unculled answers agree for 48 boxes.

## 4. Risks

- **A loose answer selects too much.** The slot's answer is the selection. The tolerance is the only
  looseness, and the oracle test bounds it.
- **Failed triangulations.** A box inside such a face misses it (§2.1). The alternative, testing the face's
  outline as a polygon, needs a projection and is out of scope; the case is rare (`NoTess` faces).
- **Clip-space planes are unnormalised.** Every test here is sign-only or scaled by `|n|`, so scale does not
  matter; the tests include planes scaled by 1e-6 and 1e6.

## 5. Open questions

- **OQ-R1:** "touch" (any part inside) or "enclose" (wholly inside)? coredcc's slot takes no mode and says
  "may be in", so "touch" is the only answer that fits today. Enclose would need a coredcc change (a mode on
  `RegionQuery` or a second slot). Recommendation: touch now; raise enclose with coredcc if the owner wants it.

## 6. Record

### Review 1 (fresh context, 2026-12-03, of v1)

Read the plan against `complex_spatial.h`, the SP2 tests and bench, and coredcc's `capabilities.h`, `pick.h/.cc`,
`pick_scene.h/.cc`, `view.h/.cc`, `iface.h`, `registry.h`. Confirmed: object mode asks Point, Edge, Face in
order and stops at the first non-empty answer; planes are always six and unnormalised; the invalid view's
plane; a slot can return `Vector<int32_t>` by value (`iface.h:237-250`); the cache per domain, ascending rows,
lone vertices and wires, freshness, the failed-face fallback, the 9-vertex clip buffer. Findings, all taken
into v2:

- **High:**
  - H1: `test_invalid_view` through `pickRegion` never reaches the slot (the object BVH rejects first).
    Now calls the slot directly (§3).
  - H2: the box cull (`boxOutside`, 8ε·size) and the shape test (1e-12 slack) used different tolerances,
    so culled and unculled could disagree. Now one rule, coredcc's `outsidePlane` (§2.3).
- **Medium:**
  - M1: "within 1e-9 of a boundary" was undefined, per shape and per element. Now a ±ε double run (§3).
  - M2: the triangle oracle is fragile for nearly parallel lines, and zero-coefficient planes weren't
    covered. Now a `|det|` threshold and constant checks (§3).
  - M3: random six-plane regions are nearly always "out". Now views and planes through the shape, with
    an asserted in/out ratio (§3).
  - M4: no test of the behaviour object mode changes (bounds overlap, no element touches). Added (§3).
  - M5: guard order and the empty `tess_box`. Spelled out (§2.4), and a fixture added (§3).
- **Low:** L1 citations fixed. L2 cost now cites SP2's record. L3 the 1e-12 slack is dropped. L4 non-finite
  corners rejected before clipping. L5 noted (§2.4). L6 a translated origin in `test_pick_region`. L7
  `test_each_domain` written first.

### Implementation (2026-12-03)

- **Code:**
  - `dcc/region_clip.h` (new): `side`, `slack`, `inside_all`, `point_in`, `segment_in`, `triangle_in`.
    - Every plane sum runs in `boxOutside`'s order (w, then x, y, z). Floating-point rounding is monotone, so
      a box `boxOutside` rejects has every shape in it rejected, and a box `inside_all` accepts has every
      corner in it accepted. That is why the culled and unculled answers agree exactly, not just almost always.
  - `elements_in_region` and `Slots::regionElements` in `complex_spatial.h`, bound as `elementsInRegion`.
    The file is now 24.9 KB.
  - `tests/dcc/pick_fixtures.h` (new): SP2's views, `PickScene`, complexes and `edit`, moved out of
    `test_dcc_pick.cc` so the two tests share them.
- **Tests:** `test_dcc_region`, 8 tests. All 12 dcc tests pass (Release, clang-cl).
  - Shapes against the oracle: about 30 000 shapes; 28-55% in; 0.1% on a boundary; 0 wrong.
  - Elements against the oracle over four fixtures: 9 240 compared; 0 on a boundary; 0 wrong.
  - The culled and unculled paths agree on every one of those.
- **Departures from §3:**
  - The in/out balance floors were lowered from 30% and 10% to 20% and 5%. Points came out 28% in, and the
    terrain 9.6% in, with thousands of cases on each side.
  - The fixture with an empty `tess_pts` face is made by clearing one face's cache entry (a white-box edit),
    because no small complex fails to gather.
  - The oracle's regions are centred near a projected vertex, so that the comparison is not almost always
    "out".
- **Mutation check:** 9 mutants; 8 caught.
  - Caught: `inside_all`'s bound, `point_in`'s finite check, the segment's empty interval, its `t0` bound, the
    triangle's crossings, the box cull, the edge's last segment, and the slack. The slack survived at first
    and is now caught by a new case: a point on a plane by construction, rounded below it.
  - Survived, equivalent: removing the face guard (§2.4). `inside_all` rejects an empty box itself, and an
    empty face has no shape to test, so the answer cannot change. The guard stays, for clarity and as `pick`
    has it.
- **Bench** (`bench_dcc_spatial`, daylit road; the machine was loaded, so SP2's pick timings came out about
  twice those in its record):
  - First Face region after a refill (fills T(f)): 714 ms; the first pick in the same run took 668 ms.
  - Warm, half the image (road): Point 0.04 ms (944 found), Edge 0.17 ms (1 878), Face 0.28 ms (935).
  - Warm, everything: Point 0.05 ms, Edge 0.26 ms, Face 0.10 ms (1 897 found; faster than half the image, since a box over everything takes most faces whole through `inside_all`).
  - An unculled region: 6.5 ms. Culled equals unculled for 144 of 144 (48 boxes, 3 domains).
