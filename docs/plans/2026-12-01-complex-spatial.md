# Spatial for the complex block

- **Status:** v3. Stage SP1 is implemented (§9); v3 changed the cache to keep each edge's
  flattening and each face's samples across refills (§2.3), after the bench showed a full
  refill costs ~1.5 s on the daylit road.
- **Why now:** forgedcc's session found that coredcc's scene can't see a complex
  (forgedcc `docs/plans/2026-12-01-c2-offscreen-pbr.md`, "For ubertopo-1", commit d5cf2d4).
  - coredcc's evaluator takes an object's bounds only from `Spatial`
    (`coredcc/scene/evaluator.cc:655-680`). A complex has none, so its bounds are empty.
  - Scene picking, `nearestInScene` and the scene BVH skip it.
  - forgedcc's renderer works out bounds from the meshes it extracts, so it doesn't need
    this. Milestone 1's agents query the scene, so they do.
- **Was deferred by** `2026-11-29-delegated-undo.md` OQ-3 ("no `Spatial` in the spike", its
  own stage after S4). Of the three reasons given there:
  - a ChangeBus notice after every exec, undo and redo: mostly done in datapath-undo D1, but
    live updates and failure exits still don't notify (§2.5);
  - BVH refit, and `face_bvh()` flushing the editor's caches while a `Spatial` call may
    change nothing: this plan avoids both by not using the editor's BVH (§2.3).

## 1. Scope

- **In (stage SP1):**
  - `Spatial` on `ubertopo.Complex`: `localBounds`, `domains`, `closestElements` for the
    Point, Edge and Face domains.
  - `Invalidation` on the same type, so the evaluator keeps the box between passes.
  - A cache of what those answer, in the block, that checks itself against the complex's
    column stamps (§2.3).
  - `EditCommand` notifies on every exit that may have changed the complex, live updates
    included (§2.5).
- **Out (stage SP2 or later):**
  - `pick` (optional). Without it, the bounds are what can be picked. **Done in SP2**
    (`2026-12-02-complex-pick.md`).
  - `elementsInRegion` (optional). Without it, a region selects the object by its bounds,
    and an element-domain region query finds nothing in a complex
    (`pick_scene.cc:180`). **Done in SP3**
    (`2026-12-03-complex-region.md`).
  - `ElementAccess` (`topoStamp`, positions by handle).
  - Nearest queries through a BVH. SP1 scans its cached arrays (§2.4).
  - The editor's `ValidateMode` for a host block (delegated-undo §10, "Found"). Not a
    `Spatial` question.

## 2. Design

### 2.1 Element identity

- An element is its row in its group: vertex rows for Point, edge rows for Edge, face rows
  for Face. `NearHit::element` is an `int32_t`, so rows past `INT32_MAX` aren't reported.
- Rows are reused after a delete, and compact renumbers them. A hit names an element of the
  complex as it was when the query ran. That is what coredcc asks for: `nearestInScene`
  answers for the last `evaluateScene`.
- Persistent IDs aren't reported. A caller that needs one reads it through the datapath
  (`ubertopo.Complex` collections, D1).

### 2.2 What the geometry is

- **Space:** the complex's tile-local frame, `geom::to_double3` of stored points. The
  frame's `origin` (`TileFrame`, `geom/coord.h:390`) is **not** added: nothing in UberTopo
  adds it to positions, so the object's transform carries it. forgedcc's mesh extraction
  must use the same convention (told to forgedcc-1).
- **The transform:** UberTopo puts the origin there (OQ-S3, decided 2026-12-02).
  `ubertopo.complex.newObject` (`dcc/complex_object.h`) runs `core.object.new` with
  `location` = the origin. A host that makes the object with `core.object.new` itself must
  do the same. When coredcc builds its reserved `dataMatrix` (an offset of the data that
  children don't inherit), the origin moves there, so the object's children aren't
  shifted by it.
- **Points:** every live vertex's position. Dead rows are skipped
  (`Skeleton`'s vertex count is `verts.capacity()`, `face_skeleton.h:55`).
- **Edges:** each live edge's refined skeleton chain (`wire_chain`,
  `face_skeleton.h:265-276`): its end vertices with a curved carrier's flattening points
  between. T(f) uses the same points, so edges and faces agree.
  - The carrier lies within `.g.skeleton_tol` plus rounding of the chain.
  - A curved edge that fails to flatten (`edge_failed`) has no interior points. It is
    reported as the straight segment between its vertices, and its carrier may lie far off
    it. The bounds don't contain such a carrier.
- **Faces:** T(f) (face_tess.h), the only triangulation topo makes. A face without T(f)
  (`build()` false) is given as the segments of its gathered points' loops, so it can still
  be found near its boundary.
- **Bounds:** the box of every live vertex, every live curved edge's flattening points and
  every live surfaced face's interior points (`Skeleton::face_points`): the points a warm
  `Skeleton` holds. That set holds every T(f) corner (face_tess.h:18-27), every edge chain
  point and every lone vertex. Every point `closestElements` can report is on a segment or triangle
  of those points, so it lies inside `localBounds`, as `nearestInScene` requires ("an
  object's bounds must contain its elements").
- Only `C = double` is registered (`complex_type_name`).

### 2.3 The cache

- `ComplexBlock<C>` gets a `mutable SpatialCache`:
  - the stamps it was filled at;
  - `box`;
  - flat arrays for the scan: vertex rows and points; edge rows with their chains as points;
  - an entry per edge row and per face row, kept across refills (below);
  - face triangles, built lazily on the first Face query that needs them, so a scene that
    only needs bounds never builds T(f).
- **Kept entries (v3).** Flattening curved edges and sampling surfaced faces are what a
  refill costs: on the daylit road 1.5 s and 0.15 s of a 1.6 s full refill. A refill makes
  them again only for the elements whose inputs changed:
  - **Edge entry:** the flattening points, keyed on the edge's curve ref, `.e.range` and
    its two end vertices' positions. `Skeleton::flatten_edge` evaluates the carrier, then
    drops rounded points equal to the end vertices (`face_skeleton.h:233-239`), so the
    positions are inputs (review 2). A vertex drag flattens again only the curved edges at
    the moved vertices. Each new entry gets a fresh `gen`.
  - **Face entry:** the box of its interior points and its T(f), keyed on the surface ref,
    the projection axis, and its loops' coedges: start vertex position, edge row, sense and
    the edge entry's `gen`. The key is built from `FacePoints::gather(k, f)` without a
    skeleton, so making it flattens nothing.
  - **Dropped together** when `k.geom`'s version or `.g.skeleton_tol`'s stamp moves. Pool
    entries are interned and never change, but a collect can free a slot and a later intern
    reuse it for another value, so a ref alone can't key an entry across a collect. The
    pool's version moves on every collect that frees something, and also on every intern
    miss (the cost of that: §7).
  - A fresh `Skeleton` per refill flattens and samples only what changed, and the lazy face
    fill uses it.
- **Keyed on column stamps**, like FaceBvh's `current()` (face_bvh.h:15-21, 48-67):
  `tess_stamps(k)` (named `bvh_stamps` until the UV plan's W1) plus the `.live` columns of vertices and edges (lone vertices and wires,
  which no face reads). A refill happens when any differs.
  - Not `Complex::version()`: it is a maximum of stamps, and undo can bring it back to an
    old value over other geometry.
  - So the cache is right on every path, whether or not that path notifies. Notices still
    matter, for the evaluator's kept box (§2.5).
- **Filled from the complex alone.** It reads `k` through its const API and a local
  `Skeleton`, and never calls the editor, so no editor cache is flushed. The cache is
  adapter state, which `Spatial`'s "none of them may change anything" allows (FaceBvh's
  `current()` writes mutable stamp fields the same way).
- **`Invalidation::invalidate`** drops it (any kinds).
- **Threads:** coredcc calls `Spatial` from the thread that runs `evaluateScene`,
  `pickScene` and `nearestInScene`, one call at a time (claim 3). The cache isn't locked,
  and neither is `Skeleton`. A host that calls `Spatial` from other threads must serialize
  the calls.
- **Cost:** a refill is O(V + E + loop coedges) plus the flattening and sampling of what
  changed, and O(T(f)) of the changed faces for the next Face query. A drag refills once
  per tick that is evaluated. Measured in §9.

### 2.4 The calls

- **`localBounds()`:** the cached box; an empty `Box3d` for a complex with no live vertex.
- **`domains()`:** Point, Edge and Face bits. Constant.
- **`closestElements(query, sink)`:** for `query.domain()`, scans the cached arrays in
  ascending row order.
  - Each element's nearest point to `query.point()` goes to `sink.add(row, point)`.
  - An element is skipped only when its box is strictly farther than `sink.radius()`
    (object space, may be infinite, shrinks as the sink fills; `nearest.cc:121-133`).
  - Ties are ordered by the sink, by element.
  - Another domain: nothing is added.
  - It sets no sticky error.
- **`Invalidation::invalidate(kinds)`:** drops the cache.
- **Registration** (`register_complex_type`):
  - `registerImpl<Spatial, ComplexBlock<C>>(rt, complex_type_name<C>())`, then
    `registerImpl<Invalidation, ComplexBlock<C>>` under the same name. Lookup is by the
    block's type name, with `self` = the block's client data (`library.cc:528-531`,
    `evaluator.cc:82-93`).
  - coredcc keeps one descriptor per name (`registry.h:197-209`), so
    `ComplexBlock<C>::defineBindings` binds all four slots, and the second call reuses it.
  - No clash with the datapath's data struct, which is registered in the `ApiRegistry` as
    `StructId("ubertopo.Complex")`, not through `registerImpl`.
  - A layout wrapper like testapp's `BoxShape` would be unsound: `ComplexBlock` isn't
    standard-layout.

### 2.5 Notices from EditCommand

- coredcc's evaluator keeps a box only for a type with `Invalidation`, and drops it, and
  marks the member dirty, only on a ChangeBus notice of the block (`evaluator.cc:236-253`,
  `699-716`). Without a notice, an incremental pass never re-reads a moved complex.
- Paths that change the complex today without a notice (found by review 1):
  - `update()` (a live update), every time (`edit_command.h:354-401`);
  - exec's failure exit after a partial take-back (`247-257`);
  - undo's refusal in pass 2, after some transactions are undone (`301-305`);
  - redo's refusal after some are redone and undone again (`325-336`).
- **Fix:** notify on every exit of exec, undo, redo and `update()` once the block is
  resolved, whatever the outcome. An extra notice costs one re-read; a missing one leaves
  a stale scene.
- coredcc's `setValue` notifies mid-transaction (`api/resolve.cc:824`). With the
  stamp-keyed cache, a listener that reads `Spatial` then fills the cache at those stamps,
  and a rollback moves them again, so it refills. With exec's failure exit notifying, the
  evaluator re-reads too.

## 3. Failures

- A complex with no live vertex: an empty box, no hits. The evaluator passes an empty box
  through; the scene BVH skips objects without bounds (`scene_bvh.h:34-35`).
- A non-finite position can't be stored (`round_point`), so none reaches the box.
- A face whose T(f) fails: found by its loop segments (§2.2), not dropped.
- A curved edge that fails to flatten: found by its chord. Its carrier may lie outside the
  bounds (§2.2).

## 4. Claims this plan depends on

1. `Spatial` slots are called with the block's data pointer (`evaluator.cc:82-93`,
   `library.cc:528-531`; testapp's `BoxShape`, `boxes.cc:73-138`). Holds (review 1).
2. The evaluator keeps a box only for a type with `Invalidation`, in `CapMode::Table`
   (`evaluator.cc:236-253`), and drops it on a notice of the block with Topology or
   Positions aspects (`evaluator.cc:699-716`). `EditCommand::notify` passes the default,
   `kAllAspects` (`change_bus.h:85-87`). Holds (review 1).
3. coredcc calls no `Spatial` slot from more than one thread at once. Parallelism is only
   in BVH builds, over boxes (`bvh/build.cc`). Holds (review 1).
4. After §2.5, every change to a held complex is followed by a notice of its block. The
   cache doesn't depend on this (§2.3); the evaluator's kept box does.
5. A warm `Skeleton`'s points are every point a face or edge has: T(f)'s corners are
   skeleton points (face_tess.h:18-27, 51-68), and heightfield samples are extra points
   (face_skeleton.h:24-28). Holds (review 1), apart from failed edges (§2.2).

## 5. Stage SP1: tests

- New `source/ubertopo/tests/dcc/test_dcc_spatial.cc`:
  - `localBounds` equals a box from a fresh scan, for a box complex, a complex with a curved
    edge, a lone vertex, a wire, a heightfield face, a complex with dead vertex rows and an
    empty complex. A nonzero frame origin doesn't move the box.
  - A curved edge that fails to flatten is found by its chord; a heightfield face whose T(f)
    fails is found by its loops.
  - `closestElements` against a brute-force oracle, per domain, for random points and radii,
    `maxCount` 1 and 5. Every reported point lies inside `localBounds`.
  - Cache: after exec, undo, redo, a gesture's ticks, a drag's live updates and its cancel,
    `localBounds` equals a fresh scan. `invalidate` drops it.
  - Notices (§2.5): a listener on the ChangeBus hears the block after a live update, a
    failed exec that took back a commit, and refused undos and redos. Mutant: `update()`
    without its notice.
  - Scene: an object whose data is the complex gets the complex's bounds from
    `evaluateScene`; they follow an exec, its undo and redo, and a drag's live updates with
    incremental evaluation on. With incremental evaluation on, `localBounds` isn't called
    between notices. `nearestInScene` finds a vertex by row, also under a non-uniform object
    scale. `pickScene` picks the object by its bounds.
- `test_dcc_random.cc`: after every step, each complex's `localBounds` equals a fresh scan.
- Bench: a refill on the largest test complex (the daylit road), recorded in §9.
- UberTopo Debug and Release suites pass.

## 6. Open questions

- **OQ-S1:** report persistent IDs instead of rows? `NearHit::element` is an `int32_t`, so
  it would need a coredcc change. Recommendation: rows now (§2.1).
- **OQ-S2 (decided 2026-12-02: `pick` first):** SP2's order: `pick` (element picking in a
  viewport) or `elementsInRegion` (box select). The owner chose `pick`; `elementsInRegion`
  follows it.
- **OQ-S3 (decided 2026-12-02: UberTopo):** who puts the frame's `origin` into the object's
  transform: the host, or UberTopo when it makes the block? Before the decision, nobody did. The bounds and forgedcc's
  mesh extraction agree with each other (both tile-local), but both are off by the origin
  when it isn't zero. Asked by forgedcc-1. Done by `ubertopo.complex.newObject` (§2.2, §9).

## 7. Risks

- **Refill cost when new curves are made.** An edit that interns a curve or surface (a
  curve edit, a split of a curved edge) moves `k.geom`'s version and drops every kept entry,
  so its refill costs a full one (~1.6 s on the daylit road). A drag that makes a new curve
  each tick would pay that per tick. The fix is a collect counter on litestl's `PoolStore`,
  so that only a collect drops entries; not done in SP1.
- **Failed curved edges** can stick out of the bounds (§2.2). Validation reports them; a
  certified curve box (`curves::bounds`, approx.h:29) could cover them in SP2 if a host
  needs it.
- **The cache will move into a shared one (owner, 2026-12-02, OI-UV-5 of
  `2026-12-02-uv-generation.md`, relayed by forge-planner):** one `topo::TessCache` in
  `dcc/`, read as const copies by this Spatial and by the render source for coredcc's
  render-geometry capability. Not built yet. As the UV plan now stands (UberTopo `3b6b760`,
  §4.3 and §14):
  - The block's one cache is its editor's `EditTess`, flushed by the block on its owning
    thread (W1c). The block already owns an `Editor`, so a separate refresh cache would be a
    second copy.
  - `refresh(k)` (W1b) is only for complexes held without an editor. It reuses this plan's
    per-edge and per-face keys (§2.3, with the end positions in the edge key, review 2),
    adds the coedge rows to the face key (this plan's key omits them, which is harmless here
    because Spatial keeps no coedge map), and builds T(f) eagerly.
  - Dropping everything on `k.geom.version()` would rebuild the whole cache on every curve
    edit, so a `PoolStore` collect counter in litestl is now a W1b prerequisite (§7's first
    risk).
  - NoTess entries keep their gathered positions, `loop_off` and `loop_end`, so Spatial's
    loop-segment fallback reads them from the shared cache.
  - W1c moves this Spatial onto the cache, dropping `FaceEntry::tess_pts` and its keyed
    refill. Its tests: the daylit-road drag keeps this plan's refill time (§9), the first
    fill is measured too, and the Spatial suites pass unchanged.
  - W1 renames `bvh_stamps` to `tess_stamps`, in `spatial_stamps` too.
  - FaceBvh reads the shared cache; FrozenCaches and FaceGrid keep their own copies.
  - Until W1c lands, `SpatialCache` keeps its own copy.

## 8. Pressure test record

### Review 1 (2026-12-01, of v1; fresh-context agent; read the code, no experiments)

- **Critical: notices missing.** `update()` never notifies, and exec, undo and redo have
  failure exits that change the complex without notifying. Registering `Invalidation`
  makes this worse: without it, the evaluator re-asks bounds every pass. → §2.5, a fix
  in SP1, with tests and a mutant.
- **Critical: v1's cache was dropped by notices**, so it depended on the same missing
  notices, and on `setValue`'s mid-transaction notice not being read. → keyed on column
  stamps like FaceBvh (§2.3).
- **High: lazy T(f) and bounds contradicted each other** (v1 boxed T(f) corners but built
  T(f) lazily). → the box is a warm `Skeleton`'s points; T(f) stays lazy (§2.2).
- **High: the frame wasn't stated.** → tile-local, origin not added (§2.2).
- **Medium:** claim 2's line numbers and `CapMode::Table`; registration made concrete
  (one descriptor per name, `ComplexBlock<C>::defineBindings`); v1's §1 was wrong about
  element-domain regions. → §2.4, §1, §4.
- **Low:** failed curved edges; dead vertex rows; empty-box wording; test path; tests for
  notices, live updates, non-uniform scale, incremental evaluation. → §2.2, §3, §5.

### Review 2 (2026-12-02, of v3's kept entries; fresh-context agent; read the code, no experiments)

- **High: the edge key left out the end vertices' positions.** `flatten_edge` drops
  points that round onto them, so a vertex moved off (or onto) a flattening point changes
  the edge's interior points with no key change. The kept chain is then stale, and the
  face's fresh T(f) can hold a point outside `localBounds`. → the positions are in the
  edge key (§2.3), with a test.
- `s[15] = 0` in `spatial_stamps`: the mutation run's temporary mutant, read mid-run; the
  source has the `.live` version.
- Checked and sound: the face key against `gather`, `face_points`, `planar_tess_axis`,
  `select_face_samples` and `FaceTess::build`; the refill trigger; pool versions (they move
  on intern miss, a collect that frees, canonicalize, read and import miss, and are unique
  process-wide); row reuse and compact; `row << 1` overflow (the gens disambiguate); the
  lazy T(f) fill.

## 9. Implementation record

### SP1 (2026-12-01 to 2026-12-02)

- **Code:**
  - `dcc/complex_spatial.h` (new): the slots, the refill (`current`, `refill_edges`,
    `refill_faces`, `check_kept`), the lazy face fill (`current_faces`) and
    `register_complex_spatial`. `register_complex` calls it.
  - `dcc/complex_block.h`: `SpatialCache<C>` and `ComplexBlock::spatial_cache()`. The cache
    is a member declared after the complex's users, so it is destroyed before the complex.
  - `dcc/edit_command.h`: the four notices of §2.5.
  - `ubertopo_dcc` links `coredcc_scene`.
- **Registration:** `registerAdaptor<Spatial, ComplexBlock<C>>` and then
  `registerAdaptor<Invalidation, ...>` under `complex_type_name<C>()`, with one bind
  function that binds all four slots (one descriptor per name). `ComplexBlock` gets no
  `defineBindings`.
- **Tests:**
  - `tests/dcc/test_dcc_spatial.cc`: bounds over five complexes (box, curved edge, loose
    with a lone vertex, a wire and dead rows, terrain, empty), including a curved bulge, the
    heightfield's highest point and a nonzero frame origin; nearest against
    `brute_nearest` (its own skeleton and T(f)), 60 points by 3 domains by `maxCount` 1
    and 5, every hit inside the bounds; the cache through exec, undo, redo, a failed exec,
    drag ticks and a cancel; kept entries (a terrain vertex moved and undone: only its
    faces sampled again, no edge flattened; an arc's range halved with no new pool entry,
    the edge made straight, both undone); the notices; the scene (bounds follow exec, undo,
    redo and drag ticks; no refill on an idle pass; `nearestInScene` by row, also under
    scale (3, 1, 0.5)).
  - `tests/dcc/spatial_check.h`: `fresh_bounds`, `same_box`, and `entries_fresh`, which
    checks every kept edge and face entry against a fresh skeleton.
  - `test_dcc_random.cc`: after every step, each live block's bounds equal a fresh scan and
    its kept entries are fresh.
- **Bench** (`bench_dcc_spatial`, clang-cl Release, daylit road: 2,073 vertices, 3,969
  edges, 1,897 faces):

  | | ms |
  |---|---|
  | `Skeleton::warm()` alone | 1,590 |
  | of which 3,595 curved edges (66k points) | 1,490 |
  | of which face samples (128k points) | 140 |
  | full refill (v2's every refill; v3's after a drop) | 1,500 |
  | first Face query after a full refill | 250 |
  | cached `localBounds` | 0.003 |
  | refill after one vertex moved (3 curved edges flattened, 2 faces sampled) | 1.6 |
  | refill after its undo | 1.5 |
  | nearest Point / Edge / Face, unbounded | 0.011 / 0.28 / 4.5 |

  The numbers vary by up to 2x between runs on this machine (it was under memory pressure).
- **Deviations from §5:**
  - `pickScene` isn't tested: it needs a `ViewMath`. Bounds-based picking is coredcc's; the
    bounds it reads are tested through `evaluateScene`.
  - No heightfield face whose T(f) fails. A planar square made a bowtie in its own plane
    covers the loop fallback instead (the editor refuses a non-planar face even with
    validation off).
  - v3's kept entries (§2.3) weren't in v2; they came from the bench.
- **Found on the way:**
  - The first `test_dcc_random` run failed 92 checks: the check queried blocks the run had
    deleted, which rightly answer no interface. It now skips them.
  - The first face key left out the edges' flattening: an edge whose range changed with no
    vertex moving would have left its faces' samples and T(f) stale. Caught while writing
    the range test; fixed with the edge entries' `gen`.
  - The edge key left out the end vertices' positions (review 2, §8).
- **Results:** clang-cl Release, 83/83 (long tests included). clang-cl Debug (write guard
  on), 82/82, `test_daylit_road` left out (`docs/debugging.md`).
- **Mutants** (`test_dcc_spatial`, one at a time; the first run was killed for low memory and
  rerun):
  - Caught: `update()` without its notice; a failed exec without its notice; the cache never
    refilled once filled; the bounds without the faces' interior points; edges pruned at
    half the radius; the face key without the edges' gens, without the loop points, without
    the surface; the edge key without the range, without the end positions; faces without
    the loop fallback.
  - The last four survived the first run and are caught by tests added for them: the
    surface cleared on a terrain face, an arc's end moved onto its first flattening point
    (review 2), and the bowtie.
  - **Survived, equivalent on every editor path:** the refill stamps without the vertices'
    `.live`. The editor's `free` touches and clears the row, so `pos`'s version moves with
    `.live`; killing a lone vertex refills anyway (tested). Kept as a cheap guard.
  - **Survived, untested:** no drop when `k.geom`'s version moves. Showing it needs a
    collect that frees an edge's or face's old pool entry and an intern that reuses the slot
    for another value, between two refills; no test builds that.

### OQ-S3 (2026-12-02)

- **Code:** `dcc/complex_object.h`: `ubertopo.complex.newObject`. Inputs are
  core.object.new's (`data`, `type`, `name`, `parent`, `select`) without `location`,
  `rotation` and `scale`, which it sets to the origin, no rotation and unit scale. It runs
  core.object.new as a sub-command, so undo and redo are that command's. It refuses a
  `data` that isn't a Live complex block.
- **`ubertopo.Complex` now has `coredcc.ObjectData` as its parent struct.** Without it,
  core.object.new refused a complex as an object's data; `test_scene` had linked the data
  by hand.
- **Test:** `test_new_object` (`test_dcc_spatial`): a box with origin (1000, -2000, 30).
  The object's world bounds are its local bounds moved by the origin, through undo and
  redo; a block that isn't a complex is refused. A mutant that drops the origin fails 7
  checks.
