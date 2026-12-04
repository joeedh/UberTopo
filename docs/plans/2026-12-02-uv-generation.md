# UV generation (plan v2)

- **Date:** 2026-12-02
- **Inputs:**
  - Research: [uv-unwrapping](../research/uv-unwrapping.md) (methods, metrics, charting,
    packing, UDIM, lightmaps).
  - DEC-012: compile-time attribute schemas.
  - DEC-020: `topo` owns T(f), and `FaceTess` is its only producer.
  - [design 04 §8](../design/core-data-model/04-identity-versions-journal.md#8-determinism-contract)
    (the determinism contract).
  - [design 03](../design/core-data-model/03-attributes.md) (open attribute system).
  - The owner's decisions of 2026-12-02 (§2).
- **Status:**
  - v2, after a fresh-context review of v1 (§12).
  - Phases 1 and 2 (§1.2) are planned in detail. Phase 3 (the methods, charting and
    packing) is planned as architecture and an outline of work items, to be detailed in v3
    once phase 2 has set the expected behaviour of each case.
  - **The owner decided P1–P7 on 2026-12-02** (§3).
  - §4.3, W1b and OI-UV-5 take in the T(f) consumers' feedback of 2026-12-02 (§13).
  - §4.3, §4.4a and W1–W1c were reviewed again by a fresh-context agent (§14).
  - **The owner decided OI-UV-5 on 2026-12-02:** one shared `TessCache` in `dcc/`, and
    `FaceBvh` reads it too. `FrozenCaches` and `FaceGrid` keep their own copies.

## 1. Scope

### 1.1 In and out

- **In:**
  - polygon faces (n-gons, with holes) with straight edges, for every coordinate type
    the core is instantiated with (`double`, `float`, `Lattice`);
  - several UV layouts per complex;
  - charting, from marked seams and automatically;
  - parameterization: Tutte, LSCM, ABF++, ARAP and symmetric-Dirichlet refinement, on
    one shared solver framework;
  - packing for textures (UDIM, several atlases) and for lightmaps;
  - quality metrics, heat-map renders and a pathological test suite.
- **Out (owner, 2026-12-02):**
  - **Curved edges and surfaced faces** (heightfield, `road3`). They are excluded and
    reported (§4.8). Their T(f) has skeleton and sample points without coedges, and those
    point ids aren't persistent. See OI-UV-3.
  - **Preventing global overlaps during the solve.** Overlaps are detected and the chart
    is cut instead (D7).
  - **UVs for render meshes other than T(f).**
- **Out (this plan; P6):** separate charts for the two sides of a two-sided face. See
  OI-UV-7.
- **Test meshes:** the owner will supply `.blend` files, read by a helper reader the owner
  is writing (OI-UV-1). Phase 1 works from an in-memory form (§4.2) that the reader will
  fill.

### 1.2 Phases

1. **Phase 1, the harness and the cases:**
   - UV layouts;
   - the tessellation cache;
   - chart and UV-island extraction, which the metrics need;
   - the metrics;
   - the renders;
   - the pathological cases;
   - a runner.

   Baselines that need no solver (§9, W6) exercise the harness before any real method
   exists.
2. **Phase 2, expected behaviour:** a table that gives each case its expected outcome
   (§8). It draws on analysis and on Blender as an offline oracle, and the owner reviews
   it. Iteration and speed targets are set here.
3. **Phase 3, implementation:** solver core, methods, charting and packing, judged
   against the phase 2 table.

## 2. Owner decisions (2026-12-02)

- **D1 Tessellation.** N-gons are triangulated internally. A client may pass a
  tessellation cache. Without one, the API makes T(f) itself.
- **D2 Faces without a triangulation:** fixing them is the job of upstream code. The API
  reports each one and leaves the face out of the solve.
- **D3 Delaunay flips** of the input triangulation are allowed. A flipped face is cloned
  inside the cache, copy-on-write, and the original stays unchanged.
- **D4 Several UV layouts**, each with its own seam and pin attributes. A solve works on
  one layout at a time.
- **D5 Charting:** both from marked seams and automatic.
- **D6 Packing:** both texture atlases and lightmaps, with several atlases per layout,
  following industry practice (UDIM).
- **D7 Overlaps:** detect them and cut the chart. Don't prevent them in the solve.
- **D8 Failure:** a method that fails falls back to another.
- **D9 Where the code goes:** the generic solver framework goes in litestl. UV terms,
  charting and packing stay in UberTopo.
- **D10 Methods:** ABF++ and ARAP are the representative pair. LSCM and Tutte come with
  them as shared parts and as baselines.

## 3. Decisions (P1–P7, decided by the owner 2026-12-02)

### P1 Determinism (decided: strict by default, relaxable)

- **Strict mode is the default.** UV output is bit-identical for any thread count and on
  every supported platform.
- **This is stronger than the core's general promise.** Design 04 §8.1 promises identity
  across platforms only for `Lattice` and for `double` *decisions*. Bit-identical `float2`
  attribute pages go further. That is deliberate, because UVs are output that gets stored
  and hashed.
- **A `Determinism` option can relax this where performance needs it** (owner,
  2026-12-02):
  - **`Strict`:** everything below.
  - **`Relaxed`:**
    - Eigen's vectorized sparse factorizations may replace our LDLᵀ;
    - reductions may use any chunking;
    - wall-time budgets are allowed.

    The result is still finite and valid, but may differ between machines and thread
    counts. It is reported as relaxed.
  - Tests and goldens run `Strict`. Benchmarks measure both modes, so the cost of
    strictness is known.
- **What strict mode takes:**
  - **No time-based decisions.** Every budget that can change output counts iterations
    or evaluations (§4.5). Time is reported, and can only abort with a failure status. It
    never selects a different answer.
  - **Angles:** add `atan2` and `acos` to litestl `detmath`. `acos(x)` is computed as
    `atan2(√((1−x)(1+x)), x)`. ABF and the angle metrics need them.
  - **Elementary functions:** no `std::` `hypot`, `log2` or other transcendental
    functions on the output path. Use `detmath::log` and forms built on `sqrt`; IEEE
    `sqrt` is correctly rounded.
  - **Reductions:** every reduction on the output path uses `parallel_reduce` with fixed
    chunks (`util/task.h`). That covers energies, gradient norms, dot products in CG and
    L-BFGS, and line-search tests. The matrix is assembled by the gather rule of §4.5.
  - **Our own sparse factorization, and no Eigen on the strict path** (the owner
    accepted our own solver, 2026-12-02).
    - Defining `EIGEN_DONT_VECTORIZE` per translation unit would violate the
      one-definition rule, because `math/matrix.h` includes Eigen/Core and `math` links
      `eigen` publicly.
    - Defining it globally would slow down the rest of litestl's math.
    - So litestl `solve/` gets its own simplicial LDLᵀ with AMD ordering (W9a).
    - Eigen's sparse solvers become its test oracle and the `Relaxed` backend.
    - `-ffp-contract=off` is already global (`CMakeLists.txt`).

### P2 UV storage precision (decided)

- Layout UVs are `float2`, as every exporter expects. Solvers work in `double`.
- There is no `double` storage option. The owner sees no need, since charts are solved
  in a normalized frame.
- Metrics and validity checks run on the stored floats, so precision lost when a value is
  stored shows up in tests (N4).

### P3 Delaunay flips: where, and what is checked (decided)

- **Flips only in planar faces.** For a projected (non-planar) face, a flip changes the
  surface. The 3-D angle test can also cycle there, because the four angles of a
  non-planar quad don't sum to 2π.
- **Flips change only the solver's operator:** cotangent weights, energy rows and the
  LSCM/Tutte matrices. Consumers re-triangulate from corners, normally into T(f), so
  everything that judges a result runs on T(f):
  - the flip guard (`max_step`, §4.6) gets rows for both T(f) and the flipped triangles;
  - acceptance (§4.6) runs on T(f);
  - the metrics (§5) run on T(f).
- **The flip test** is cot α + cot β < 0, computed from 3-D edge vectors with no `atan2`.

### P4 Test meshes and reference solvers (decided)

- **Where the meshes come from.** The owner supplies real test meshes as `.blend` files,
  read by a helper `.blend` reader the owner is writing (OI-UV-1). They carry Blender's
  seams (edge flags) and pins (per-corner flags), which map onto `uv.L.seam` and
  `uv.L.pin`.
- **Blender's solvers are a point of comparison, not a target.** The owner doesn't rate
  their quality, so matching their output is not a goal anywhere in this plan:
  - expectations (§8) come from analysis and our own metrics;
  - Blender's numbers are shown next to ours in `uvlab` for context only.
- **Reading GPL code.** Copyright is not a patent, so reading GPL code to understand an
  algorithm is fine. Here it isn't useful: we work from the papers.
- **What GPL does rule out** (CLAUDE.md, DEC-002): linking GPL code, or copying it into the
  core.
- **Where Blender doesn't apply,** its column is marked n/a:
  - it stores positions as float32 (cases N1–N3, G3, G4);
  - it has no faces with holes (T3, T8, F6);
  - it triangulates n-gons its own way. Its numbers are compared per island, not per
    triangle.
- libigl (MPL-2.0) may serve as another reference, offline and never linked.

### P5 How UVs are written (decided)

- **Through an editor:**
  - `unwrap` writes through `Editor::set_attr_bulk`, a new journaled bulk write. One
    transaction is one undo step.
  - UV columns aren't among the columns that `tess_stamps` and the editor's geometry
    indices read. So the editor re-stamps after the write, instead of throwing away its
    grid, BVH and index through `check_index_stamp`.
- **Without an editor:** `unwrap` writes the complex directly. That moves `k.version()`,
  unfreezes the complex and drops `FrozenCaches`. This is documented, and it is the
  caller's choice.

### P6 Two-sided faces (decided: per-side charts later)

- Layouts live on the coedge domain, so both sides of a face share one chart.
- A lightmap for a two-sided wall between two rooms needs one chart per side. That is
  deferred to OI-UV-7.
- **Grouping by material** follows FaceSide, which is where materials live
  (design 03 §8): a face's group is read from its front side unless the options name the
  back.

### P7 Attribute families and their naming (decided)

- **The scheme is `<family>.<instance>.<role>`,** for example `uv.main.coord`. It follows
  design 03's dotted namespaces. A leading `.` stays reserved for builtin columns.
- **The instance sits in the middle** (owner, 2026-12-02), so all of a layout's columns
  share one prefix. Listing, renaming, copying or deleting a layout is a prefix operation
  on each domain's group.
- **`attr::AttrFamily`** in litestl `attr/schema.h` binds the family namespace and a
  fixed set of roles at compile time. Each role has a column type and a domain. Only the
  instance name is known at run time:

  ```cpp
  using UvFamily = attr::AttrFamily<"uv",
      attr::Role<"coord", attr::Column<float2>,   Coedge>,
      attr::Role<"seam",  attr::BoolColumn,       Edge>,
      attr::Role<"pin",   attr::BoolColumn,       Coedge>,
      attr::Role<"chart", attr::Column<uint32_t>, Face>,
      attr::Role<"page",  attr::Column<uint32_t>, Face>>;

  auto *uv = UvFamily::ensure<"coord">(k.coedges.group(), "main");
  ```

  - A misspelled role is a compile error, as with `TypedGroup::get<"name">()`.
  - The role fixes the column type, so a name is never spelled apart from its type
    (DEC-012, which gets a short addition).
- **`instances(group)`** lists the instances present. It scans for columns named
  `<family>.*.<primary role>` with the right type, in name order.
- **Instance names are escaped, not restricted.** Imported names such as Blender's
  `UVMap.001` must survive.
  - Stored as is: letters, digits and `_`.
  - Escaped: every other byte becomes `%XX`. So `UVMap.001` is stored as
    `uv.UVMap%2E001.coord`.
  - The encoding is reversible and gives each name exactly one form, so names can't
    collide and every column name splits into exactly three parts.
  - The family's `encode` and `decode` are the only functions that escape names.
- **No "active" or "default" instance in the core** (owner, 2026-12-02). Systems that
  need one keep their own string reference to an instance name. A renderer keeps its
  active layout per mesh, and a UV editor keeps the one being edited. The core API always
  takes the layout name explicitly.

## 4. Architecture

### 4.1 Where the code goes

- **litestl:**
  - `solve/` (new; D9), the generic solver framework of §4.5:
    - `sparse.h`: pattern and deterministic gather assembly;
    - `ldlt.h`: simplicial LDLᵀ with AMD ordering (P1);
    - `linear.h`: LDLᵀ, a dense LU for small blocks, and preconditioned CG behind one
      status-returning interface;
    - `nonlinear.h`: problem, term kinds, constraints, strategies;
    - `line_search.h`.
  - `io/png.h`: a PNG writer that needs no compression library (stored deflate blocks,
    CRC-32, Adler-32).
  - `math/detmath`: add `atan2` and `acos` (P1).
  - `attr/schema.h`: `AttrFamily` (P7).
- **UberTopo:**
  - `topo/tess_cache.h`: the tessellation cache (§4.3). It lives in `topo` because `topo`
    owns T(f).
  - `uv/`:
    - `layout.h`: UV layouts (§4.2);
    - `chart/`:
      - `chart_set.h`: the chart mesh of §4.4a (charts, orientation, UV vertices,
        triangles, boundary loops, the topology check), from seams or from islands
        (phase 1);
      - `cut.h`, `auto.h`: cuts and automatic charting (phase 3);
    - `param/`: frames, triangle classes, terms, recipes, fallback (§4.6);
    - `pack/`: packer, UDIM, lightmap (§4.7);
    - `metrics/`: §5;
    - `debug/`: rasterizer, colour maps, render composition (§6);
    - `api.h`: entry points and the report (§4.8).
  - Tests and tools:
    - `tests/gen/uv_cases/`: the pathological case generators (§7);
    - `tests/support/uv_*.h`;
    - `tests/uvlab.cc`: the runner (§6.4).
- **Coordinate types:**
  - Everything in `uv/` is a template on `C` (`geom::CoordType`).
  - Positions are converted once per chart to world `double`, through the complex's
    `TileFrame` for `Lattice`.
  - Solvers, metrics and packing run in `double`.

### 4.2 UV layouts (D4, P7)

- **A layout `L` is a set of dynamic attributes, built from families:**

  | Attribute | Domain | Type | Role |
  |---|---|---|---|
  | `uv.L.coord` | coedge | `float2` (`Vec<float, 2>`) | UV of the face corner at the coedge's start vertex |
  | `uv.L.seam` | edge | bool | input seam |
  | `uv.L.pin` | coedge | bool | input pin; the target is the coedge's current UV |
  | `uv.L.chart` | face | `u32` | output chart index (optional) |
  | `uv.L.page` | face | `u32` | output atlas page, in non-UDIM modes (§4.7) |

  `L` is the escaped layout name (P7).
- **`uv::layouts(k)`** is `UvFamily::instances` on the coedge group, with `coord` as the
  primary role.
- **Propagation through edits:**
  - Rules are per column name, in `PropagationRules`. The caller passes them to the
    editor and, separately, to CSG.
  - `uv::Layout::propagation_rules(L)` returns the layout's rules, to be merged into the
    caller's. The defaults:
    - `uv.L.coord` interpolates. That is already `float2`'s default policy, and edge splits
      already interpolate corners.
    - Seams copy when an edge splits. A joined edge is a seam if any of its parts
      was (an OR).
    - Pins are cleared on new corners. This needs an explicit rule.
    - Chart and page values copy.
- **What a pin means:**
  - A chart's UV vertex (§4.4) is pinned if any of its coedges is.
  - If its pinned coedges disagree on the target, the pin becomes a soft target at their
    mean, and the report lists the conflict.
  - A non-finite pin target is ignored and reported.
- **Unset UVs:** `uv.L.coord` defaults to "unset", the canonical quiet NaN
  (`0x7FC00000` in both components). Any other non-finite input UV is a fault. Readers
  treat a fault as unset, and metrics on the input report it.
- **`UvTestMesh`** (`tests/support/uv_mesh.h`) is the in-memory test form:
  - positions, polygons with holes;
  - per layout: corner UVs, seam edges, pinned corners;
  - per face: front and back material, for grouping.
  - `build_complex<C>(mesh)` turns it into a complex with the bulk builder. Non-planar
    polygons become projected faces, so the complex sets `allows_projectable`.
  - The builder is all-or-nothing: a face it rejects fails the whole build. So cases
    that need excluded faces build faces that the builder accepts but that have no
    T(f) (§7).
  - The owner's `.blend` reader fills `UvTestMesh` (OI-UV-1).

### 4.3 The tessellation cache (D1, D3, P3)

§13 records the consumer feedback behind this section, and §14 the review of it.

- **`topo::TessCache<C>`** holds a per-face entry for some or all faces.
- **Status, defined from data:**
  - `Unbuilt`: the cache has no entry for the face. This is not `NoTess`.
  - `NoTess`: `FaceTess::build` failed. A `TessStatus` reason comes with it, so a
    viewport can report it:
    - `BadLoops`: the loop walk failed. `gather_all` now also checks the return value
      of `for_each_coedge`.
    - `NoAxis`: degenerate; the face has no projection axis.
    - `NotProjectable`: loops cross, touch or repeat a point. This is the CDT's status.
    - `HoleOrientation`: the CDT's status.
  - `Surfaced`: `.f.surface` is set.
  - `Curved`: any edge of the face has `.e.curve` set (and `.f.surface` is not set).
  - `Ok`: none of the above.
  - Only `Ok` faces take part in UV and in flips. That is the gate, not
    `face_proj_axis < 0`: a surfaced face can be planar-flagged and still carry
    heightfield samples that leave its T(f) non-coplanar.
- **Entry contents:**
  - The gathered positions, in `FacePoints::gather_all` order: loop corners first, then
    interior sample points. They are stored for every status, `NoTess` included, even
    when gathering stopped part-way. FaceBvh's bad block is their box, and Spatial
    draws loop segments from them.
  - `loop_off` and `loop_end`: the per-loop offsets, and where the loop corners end and
    the interior points begin.
  - The triangles, as `uint32_t` indices local to the face (none for `NoTess`).
  - The corner-to-coedge map, one entry per loop corner, from `FacePoints::owner`.
    Interior points have no coedge, so they map to NONE. For `Ok` faces every loop corner
    maps to exactly one coedge (below).
  - W1b adds a per-face box and an area-weighted normal.
- **Why each loop corner of an `Ok` face maps to exactly one coedge:**
  - With no curved edge and no surface, every T(f) corner is a stored vertex
    (`face_skeleton.h`), and there are no interior points.
  - The builder rejects `RepeatedVertexInLoop` and `VertexSharedBetweenLoops`. A face
    the editor leaves with a repeated vertex has duplicate projected points, which the CDT
    rejects (`NotProjectable`).
- **Addressing, not packing:**
  - Each face's entry is addressed through a per-face table of (page, offset, corner
    count, triangle count, loop count). Rebuilding one face rewrites its entry and its
    table slot, never another face's. An entry that grows moves to free space.
  - The shared cache stores no global prefix offsets: one face's new corner count would
    shift every later face, and the update would cost O(total).
  - `numbering()` builds `tri_off` and `corner_off` (prefix sums in face-row order) on
    demand for consumers that want a packed layout, such as the render source's index
    buffer. A consumer that keeps a numbering learns from `changed_since` which faces'
    counts changed. A change of counts is reported like any other change.
  - Compaction rewrites the pages and is a full rebuild: `changed_since` answers "all".
- **Storage and threads:**
  - Pages are `util::RcBuffer`, and so are the per-face table and status arrays, so a
    copy is O(pages), not O(F).
  - Copying writes only the pages' atomic reference counts (`rc_buffer.h`). The owner
    rewrites page handles when it updates, so a copy must not race an update.
  - **One thread owns a shared cache.** It runs every update and takes every copy, and
    readers get the copies. In the editor that is the editor's thread. In dcc it is the
    thread coredcc calls the block's slots from (Spatial, render source), which also
    flushes the cache before it serves them.
  - An update writes a page in place only when its handle is `unique()`, and otherwise
    writes a new page. A reader holding an older copy is never disturbed. The review
    confirmed this is race-free: `unique()` is an acquire load paired with the acq_rel
    decrements.
- **Staleness:**
  - `tess_stamps(k)` is `bvh_stamps` moved to `face_tess.h` under its new name. It covers
    every column T(f) and the corner-to-coedge map read. `FaceBvh` and
    `dcc/complex_spatial.h`'s `spatial_stamps` use it.
  - No attribute column is in `tess_stamps`. An edit to `uv.L.coord` changes no triangles,
    so a renderer re-uploads one attribute layer and no indices. To fill a coedge-domain
    layer it reads the corner-to-coedge map, so rendering needs the map as much as UV.
  - `current(k)` compares the stamps: the cheap "did anything change" check.
  - `update(k, faces)` rebuilds the faces it is given and retakes the stamps. Its
    contract is `FaceBvh::update`'s: a face left out stays as it was.
  - **Only real changes are reported.** After rebuilding a face, `update` compares the
    new entry with the old one. If they are equal, the face keeps its generation and is
    not reported. Editor row marks are coarse: an attribute write, or an undo that
    restores rows, marks faces whose T(f) didn't change. `update` returns only the rows
    whose entry changed.
- **Changes without an editor (W1b):** a complex held outside an editor (a loaded
  file, or a datapath reader) has no row marks.
  - `refresh(k)` finds the changed faces by itself. It compares a per-face key: the
    surface `PoolRef`, `face_proj_axis`, the gathered loop points and offsets, each
    coedge's (edge << 1 | sense) with its edge entry's generation, **and the coedge rows**.
    Spatial's key omits the rows. Without them, a face rebuilt over the same edges with
    new coedge rows (deleted and re-made, a reused row, an undo that re-allocates) would
    keep a stale corner-to-coedge map.
  - Edge flattening is cached per edge, keyed on the curve ref, `.e.range` and the end
    vertex positions. Flattening, not the CDT, dominates the cost (1.49 s of 1.5 s on the
    daylit road). The end positions are needed: `Skeleton::flatten_edge` drops rounded
    points equal to the ends, so moving a vertex onto or off a flattening point changes
    the interior points with no other key change.
  - `PoolRef` keys go stale when a collect frees a slot that a later intern reuses.
    Today `k.geom.version()` moves on every intern miss, so dropping on it would make
    every curve edit a full rebuild. **Prerequisite (W1b, litestl PR #28):**
    `PoolStore::ref_version()`. It moves only when an earlier `PoolRef` may name another
    entry: a collect that freed one, a canonicalize that renumbered, a read, or any copy,
    move or assignment of the store. Interns never move it. Entries are dropped only when
    it or `.g.skeleton_tol` changes.
  - `refresh` builds T(f) eagerly for every face it visits. Spatial today builds T(f)
    lazily, on the first face query, so W1b measures the first fill as well as the
    drag.
- **`changed_since(generation)`:**
  - Each face carries the cache generation of its last real change.
  - It reads and never consumes, so each reader keeps its own generation: the renderer
    (one per document), Spatial and UV.
  - It lists changed faces, new faces and deleted faces.
  - "All" is an explicit answer, never an empty list. It is given after any full
    rebuild or drop:
    - a collect or tolerance drop;
    - a Global mark;
    - the editor's `rebuild_if_used` (snapshot and barrier undo: CSG, compact);
    - `invalidate` or `check_index_stamp`;
    - an `update` that turns into a full build (`given_above`);
    - compaction.
  - An ordinary undo restores rows and marks them, so it gives an exact list, filtered
    to the faces whose entries actually changed.
- **One updater per shared cache:** a partial `update` leaves `current(k)` true even for
  a face left out. A shared cache therefore has one owner, and that owner is its only
  updater. Readers get const copies, so `update` is out of their reach.
- **Clients:** a client cache may cover more faces than the solve needs. The API reads
  only the faces in scope and never writes a client's cache. If the cache is stale, the
  API uses a private one.
- **Render layer (B3, not in this plan):**
  - A later render tessellation of `Curved` and `Surfaced` faces is a separate layer in
    the same cache, alongside T(f), never in its place. It has its own corners and a
    tolerance in its key.
  - Readers pick a layer. FaceBvh, Spatial and UV always read T(f). The renderer reads
    the render layer where there is one, and T(f) elsewhere.
  - The choice between the two is made inside UberTopo's implementation of coredcc's
    render-geometry capability, so forgedcc sees one mesh. `changed_since` reports a face
    that switches layers (forge-planner, 2026-12-02).
- **The overlay (D3, built in W10):**
  - `TessOverlay` holds a const copy of a base cache, so the owner can update the base
    mid-solve without tearing the overlay's reads. Each face reads through to the base
    until it is written. Writing clones that one face's entry into overlay-owned storage.
  - Flipped faces live only in the overlay and never reach the base, so the render mesh
    of an `Ok` face is exactly T(f): the same triangles on every machine, and the
    triangles UV quality is judged on (P3). The report records which faces were cloned.
  - The solver assembles from the overlay. T(f) is what is judged (P3).
- **Flips (built in W10):**
  - Lawson flips on interior diagonals of `Ok` faces only: triangle edges inside a face,
    never loop edges.
  - The test is cot α + cot β < −ε·(|cot α| + |cot β|), with ε = 2⁻⁴⁰. A relative ε is
    needed because near-degenerate triangles have huge cotangents. P3's "< 0" is the
    limit as ε goes to 0.
  - A flip needs a strictly convex quad. That is tested exactly, with `orient2d` on the C
    coordinates in the face's tessellation axis.
  - Order: edges are seeded in triangle order and processed from a queue keyed by the
    edge's (min, max) vertex persistent IDs. Ties break by persistent ID, never by corner
    index, because corner order depends on loop heads, which §5.3's loop-head permutation
    probe changes.
  - On a planar face the flips terminate. The pass count is still bounded and reported.
  - Flips across faces are out of scope (OI-UV-4).
- **Copies of T(f)** (OI-UV-5, decided; the review's finding 8 settled how in dcc):
  - **dcc:** the block owns an `Editor`, and all its writes go through it. So the block's
    one cache is the editor's `EditTess`, flushed by the block on its owning thread.
    Spatial (`complex_spatial.h`) and the render source read const copies of it.
    `FaceEntry::tess_pts` goes. `refresh(k)` is for complexes held without an editor.
  - **`FaceBvh`** stops running `FaceTess` and builds its blocks from a current
    `TessCache` (W1c). Its blocks still hold their own points, because queries read
    nothing else. What goes is the second triangulation.
    - `EditBvh` reads `EditTess`'s cache.
    - `FaceBvh::build(k)` without a cache stays, building a private one, for tests and
      `same_as_fresh`.
  - **For coredcc,** FaceBvh keeps per-tree bounds (an empty tree as min above max) and
    the tree count. It also gains the per-tree "bounds changed" signal coredcc needs.
    That signal doesn't exist yet: `TreeletUpdate` holds only counts (W1c adds it).
  - **`FrozenCaches`** (projected faces) and **`FaceGrid`** (faces spanning more than
    64 cells) keep their own copies.
- **Editor integration (W1c):** `EditTess` keeps a cache in step with the editor and is
  its only updater.
  - It copies every `EditBvh` hook: the `restore` marks, the three `rebuild_if_used`
    sites, `invalidate`/`check_index_stamp`, and Global marks.
  - It flushes before `EditBvh` and hands FaceBvh the rows whose entries changed.
  - `BvhUpdateOptions::given_above` exists so that FaceBvh doesn't triangulate the given
    faces before it decides on a full build. With the cache doing the triangulation, that
    reason goes, and W1c revisits the option.

### 4.4 Charts (D5, D7)

- **Faces in scope:**
  - the faces given to the solve, or all live faces by default;
  - minus `Virtual` faces (tile seams, world box), always;
  - minus `Aperture` faces unless `include_apertures` is set;
  - minus faces whose `TessCache` status isn't `Ok` (§4.3), which are excluded and
    reported (§4.8);
  - minus excluded faces (§4.8).
- **Chart edges:** an edge is internal to a chart if it has exactly two coedges, both on
  faces in scope, and isn't a seam. Edges with more coedges become seams for this solve
  and are reported.
- **Orientation:**
  - Each chart is oriented by a breadth-first search over its faces, in face-index
    order. Each face gets a sign: +1 if it keeps its front, −1 if its front is opposite to
    the chart's.
  - J and the flip tests use the sign.
  - A conflict (an odd cycle of sign changes) means the chart isn't orientable. Only then
    is the chart cut.
  - Fronts that are arbitrary, as `flip_face` can leave them, therefore cost nothing.
- **UV vertices:**
  - At a vertex v in a chart, two coedges share a UV vertex if they are connected around
    v across chart edges.
  - A seam that ends inside a chart (a slit) is valid: the vertices along the slit get two
    UV vertices each, the slit's endpoint one.
  - A vertex where the chart is not a manifold (two fans touching at v) gets one UV
    vertex per fan.
- **Seam charts:** the connected components of the faces in scope, across chart edges.
- **UV islands** are for input or oracle UVs, which have no seam marks. Two coedges at a
  vertex share an island vertex if the faces across a shared edge give that vertex equal
  stored UVs. Islands are the components that result.
- **Topology check per chart:**
  - Each chart is classified by its Euler characteristic, boundary-loop count and
    orientability: disk, disk with holes, has handles, closed, or non-orientable.
  - Disks pass. Disks with holes pass for the free-boundary methods. For Tutte, each
    hole is filled with a temporary fan to a virtual vertex, used only inside the solver.
  - The other classes are cut (phase 3):
    - a closed chart gets one cut, a shortest path between two far-apart vertices;
    - a chart with handles gets a tree–cotree cut graph, shortened by greedy path pruning;
    - a non-orientable chart is cut along a path that makes it orientable.
  - Cuts are reported. With `write_added_seams` they are also written to `uv.L.seam`.
  - The check runs again on every chart produced by a cut or a split.
- **Ties** in seeds, anchors and cut paths break by persistent ID (`ident/`), not by
  index, so permuting the order changes nothing (§5.3).
- **Automatic charting (phase 3):**
  - Seeds are placed deterministically (farthest-point).
  - Charts grow by priority. The cost combines the normal's deviation from the chart's
    proxy normal, a compactness term and the length of the new boundary, as in
    D-charts / xatlas.
  - A few Lloyd-style passes move the seeds.
  - Clusters that are exactly coplanar take a fast path, a planar projection.
  - The result then goes through the same topology check.
  - Modes: `Seams`, `Auto`, and `SeamsThenAuto`. The last keeps the marked seams and
    lets automatic charting split further.
- **Feedback (D7):**
  - A chart that fails its acceptance criteria after flattening (§4.6) goes back to
    charting:
    - a chart that overlaps its own boundary;
    - a chart over the distortion bound.
  - It is split in two by region growing from two far-apart seeds placed in its worst
    area. Both halves are checked again and solved again.
  - The number of rounds per chart is bounded. A chart that still fails takes the last
    fallback (§4.6).

### 4.4a Building the chart mesh (`uv/chart/chart_set.h`)

The steps that turn §4.3's triangles and §4.4's rules into the mesh the metrics and
solvers read.

1. **Charts.**
   - Union-find over the faces in scope, joining the two faces across every chart edge.
   - Chart ids are numbered in order of each chart's smallest face index.
2. **Orientation.**
   - A breadth-first search over each chart gives each face a sign (§4.4).
   - A conflict marks the chart non-orientable.
3. **UV vertices, by union-find over corners.**
   - A face visits a vertex at most once (§4.3), so (face, vertex) identifies a corner,
     and each corner is one coedge.
   - For each chart edge e = (v₀, v₁), with coedges c₁ on face A and c₂ on face B:
     - join A's corner at v₀ with B's corner at v₀;
     - join A's corner at v₁ with B's corner at v₁.
   - A face's corner at a vertex is whichever of `c` and `next(c)` starts there. This
     works whichever way the coedges run, so arbitrary fronts need no special case.
   - Each class is one UV vertex. The same rule handles:
     - **seams:** the two sides are never joined;
     - **slits:** split only along the seam;
     - **non-manifold vertices:** one class per fan.
   - **Islands from input UVs** (phase 1) use the same pass with a different join test:
     join two corners only where the faces on either side agree on the stored UV.
     Agreement is bitwise on the stored float2, except that −0 equals +0. A NaN UV
     never agrees, and is reported.
4. **Triangles.**
   - Each T(f) triangle's corners map to UV vertices through corner → coedge → class.
   - The winding is reversed where the face's sign is −1.
   - There are two triangle sets over the same UV vertices (P3):
     - **operator triangles,** from the overlay, assembled by the solver;
     - **judge triangles,** from T(f), read by the guard rows, acceptance and metrics.
5. **Geometry.**
   - Each UV vertex takes its source vertex's position, converted to world `double`
     (through `TileFrame` for `Lattice`), then centred and scaled by a power of two (§4.6).
   - UV vertices along seams and slits share a source position.
   - Each triangle gets its isometric 2-D frame from its 3-D edge lengths.
6. **Boundary and topology.**
   - A boundary edge is an undirected pair of UV vertices used by exactly one triangle in
     the chart. It is undirected so that a one-edge seam with both ends inside the chart,
     whose two sides map to the same pair, and non-orientable charts both count
     correctly. Chaining boundary edges gives the boundary loops. They are simple cycles, because non-manifold vertices were split
     in step 3.
   - χ = V − E + F, counted over UV vertices, unique edges and triangles.
   - b is the number of boundary loops, and g = (2 − χ − b)/2 the number of handles.
   - Orientability comes from step 2.
   - These give the class of §4.4.
7. **Pins.** Each UV vertex gathers its corners' pins, with the conflict rule of §4.2.
8. **Writing back.** Each coedge in a chart takes its UV vertex's result as
   `uv.L.coord[coedge]`, through the write path of P5. Excluded faces are never touched.

**Storage: `ChartSet`, one structure for all charts.**
- Charts are not separate objects. Case K1 has 10⁴ charts of two triangles each, and
  that would mean tens of thousands of small allocations.
- Per-chart arrays sit end to end with offset arrays (CSR), struct-of-arrays:
  - UV vertices: position, source vertex, pin flag and target;
  - corners: coedge → UV vertex;
  - faces: chart and sign;
  - operator and judge triangles: UV-vertex triples and the owning face;
  - boundary loops;
  - per chart: class, χ, b, g, and conflicts.
- A chart is a view onto its ranges.
- The metrics (phase 1), the solvers, and the cuts and splits (phase 3) all read it.
- A cut or split rebuilds only the charts it touches: step 3 again with the new seams,
  then the topology check.

**Determinism.**
- Union-find keeps the smallest index as a class's representative.
- UV vertices are numbered within each chart, in order of first appearance, walking the
  chart's faces in index order and corners in loop order. Charts take their CSR ranges in
  chart-id order.
- Charts share no corners, so they can be built in parallel with the same result for any
  thread count.

### 4.5 The solver core (litestl `solve/`, D9)

The core knows nothing about UVs.

- **Variables:** a vector x of n blocks of dimension d (d = 2 for UV vertices, 1 for
  angles). Variables can be fixed, which eliminates them (pins).
- **Term kinds:**
  - A kind is a class with a virtual interface over its own rows, stored as
    struct-of-arrays. Dispatch is once per kind, and the per-row loop stays inside the kind
    on typed arrays. This is the same rule as the attribute system: no central switch.
  - Each row reads a fixed number of variable blocks and has a weight. Rows can be
    disabled.
  - A kind can evaluate, over a range of rows:
    - its energy;
    - its gradient;
    - one of two second-order forms: a local Gauss–Newton Jacobian (for residual kinds)
      or a local Hessian. The Hessian can be returned as is, or projected to be positive
      semi-definite. Projection uses the analytic 2×2 eigensystem where the kind supplies
      it, and otherwise a dense clamp of small eigenvalues;
    - `max_step(x, dx)`, the largest step that keeps the row valid (the flip guard,
      §4.6);
    - `finite`: the first row with a non-finite value, if any.
  - Guard-only kinds contribute no energy, only `max_step`. The T(f) validity rows of P3
    are one.
- **Constraints:**
  - **Fixed variables.**
  - **Linear equalities, eliminated rather than solved through KKT.** That keeps the
    reduced systems symmetric positive definite for LDLᵀ without pivoting.
  - **Nonlinear equalities (ABF),** linearized at each Newton step. They are solved
    through ABF++'s elimination, a constraint set that supplies its own linear solver.
    Its reduced matrix is regularized by a small multiple of the identity when its LDLᵀ
    reports a near-zero pivot.
- **Assembly is deterministic:**
  - The sparsity pattern is built once from the rows.
  - Each nonzero of the CSR matrix gets a fixed list of the (kind, row, local entry)
    contributions to it.
  - Assembly is parallel over nonzeros, gathering contributions in that fixed order, so
    the sums don't depend on the thread count. There are no atomics and no scatter.
  - Vector reductions use fixed-chunk `parallel_reduce` (P1).
- **Linear solvers:**
  - LDLᵀ (W9a), with the symbolic analysis done once and a numeric factorization per
    iteration. A matrix that never changes (ARAP's global step) is factored only once.
  - Preconditioned CG, for systems too large to factor.
  - Each returns a status. Singular or indefinite matrices are reported, not returned as
    NaN.
  - In `Relaxed` mode (P1), Eigen's vectorized sparse LDLᵀ may be selected instead, behind
    the same interface.
- **Strategies** are tried in order. Each has an iteration and evaluation budget. In
  `Strict` mode there is never a time budget; `Relaxed` mode allows one (P1):
  1. a direct solve, for problems that are linear in x;
  2. local/global, where every kind supplies a local step and the global matrix is
     constant;
  3. Newton or Gauss–Newton, with Levenberg–Marquardt damping;
  4. L-BFGS;
  5. gradient descent.

  A strategy escalates to the next one if:
  - a value isn't finite;
  - factorization fails;
  - the energy doesn't decrease over k iterations;
  - or its iteration budget runs out.

  Each strategy reports its iterations, energy trace, residual, status and time. The
  time is informational only.
- **Line search:** Armijo backtracking. The starting step is capped at
  0.8 × min over rows of `max_step`.

### 4.6 Parameterization (`uv/param/`)

- **Preparing a chart:**
  - Translate the chart to its centroid and scale it to mean edge length 1, by a power of
    two so the scaling is exact. The result is mapped back at the end.
  - Build each triangle's isometric 2-D frame from its 3-D edge lengths. Areas use
    Kahan's stable form of Heron's formula.
- **Triangle classes:**
  - Good.
  - Needle: a short edge, two small angles.
  - Cap: an angle near π.
  - Near-degenerate: area ≤ ε·L².

  T(f) has no exactly degenerate triangles (its contract), but its triangles can be as
  thin as the face's corners make them. Rounding to world `double` can also collapse a
  `Lattice` triangle. The thresholds are set in phase 2.
- **Per-triangle tailoring:** a policy table maps each class to term substitutions. It is
  part of the recipe, so tests can vary it. Examples:
  - **Near-degenerate triangles** lose their distortion terms. They get a weak spring
    on each edge instead, so their vertices stay attached and finite. They keep a flip
    guard row.
  - **Needles and caps** get a lower weight. In ABF, their target angles are clamped to
    [ε, π − 2ε]. Mean-value weights at caps are clamped the same way.
- **UV-space term kinds:**
  - LSCM, a linear conformal residual;
  - Tutte, with uniform or mean-value weights;
  - ARAP, as a local rotation fit plus a global Laplacian;
  - symmetric Dirichlet, with an analytic projected Hessian and a flip guard;
  - log area;
  - seam length: a seam edge's UV length matches on both sides;
  - soft pins;
  - alignment to an axis, for packing;
  - T(f) validity guard rows (P3).
- **Angle-space term kinds (ABF):** angle error, with triangle-sum, vertex-sum and wheel
  constraints.
- **Flip guard:**
  - For each row, det J(x + t·dx) is a quadratic in t. `max_step` returns its smallest
    positive root.
  - If det J ≤ 0 already, the row returns no limit and is counted instead. Guards keep a
    map valid; they can't repair one.
- **Recipes** are sequences of stages, each with its terms, constraints and strategy
  list. **Pins:**

  | Recipe | Stages | Pins |
  |---|---|---|
  | **LSCM** | One linear stage, solved directly | Two or more pins that don't coincide are hard and eliminated. One pin translates the result. No pins: two anchors are chosen (below). |
  | **ABF++** | An angle-space stage (Newton, ABF++ elimination), then an LSCM-like linear reconstruction | Pins enter only in the reconstruction, the same way as in LSCM |
  | **ARAP** | LSCM as the starting layout, or Tutte if LSCM flips, then local/global iterations. Optionally the flip guard, through a Newton strategy. | Fixed variables in the global step |
  | **Tutte+SD** | Tutte onto a circle parameterized by boundary arc length, then symmetric-Dirichlet Newton under the flip guard (SLIM-like) | Tutte ignores pins. The SD stage adds them as soft pin terms, kept back by the guard, so pins that would need a flip stay unmet and are reported. |

  - **Anchors** (no pins): the boundary pair with the largest 3-D distance, ties broken
    by persistent ID. Afterwards the chart is rescaled so its UV area equals its 3-D
    area, and optionally rotated to its principal axes.
- **Acceptance:**
  - every value is finite;
  - the strategy converged, or ended its iteration budget while still decreasing;
  - no non-degenerate T(f) triangle is flipped, checked on the stored `float2` values with
    exact `orient2d`;
  - optionally, a distortion bound.

  Near-degenerate triangles that are flipped are counted separately and don't by
  themselves reject a result.
- **Fallback (D8):**
  1. the requested method;
  2. LSCM;
  3. Tutte+SD;
  4. **charts of one face each,** each face laid out by its own isometric frame
     (planar faces) or by Tutte+SD (non-planar faces);
  5. **charts of one triangle each.**

  - Step 5 is always valid for non-degenerate triangles, so the chain ends in a valid map.
  - Tutte+SD is not guaranteed valid:
    - Tutte clusters vertices exponentially toward the boundary, so triangles can collapse
      in `double`, and more often in the stored `float2`;
    - the symmetric-Dirichlet stage can overlap free hole boundaries.
  - Every rejection is recorded in the report.
  - A distortion-bound failure goes back to charting (§4.4) before step 4.
- **Charts that can't be made disks or disks with holes** take step 4 directly. No path
  leaves UVs non-finite.

### 4.7 Packing (`uv/pack/`, D6)

- **Input:** charts at their solved scale, where UV area equals 3-D area.
- **Pinned charts** keep their scale by default: they are placed by translation only, or
  not moved at all with `keep_pinned_in_place`.
- **Texel density:**
  - either fixed, in texels per 3-D unit at a given page resolution,
  - or "fit": the largest uniform scale that fits all charts into a given number of pages.
  - Optional per-chart weights (OI-UV-6).
- **Algorithm:**
  - Rasterize each chart's coverage **conservatively** (every pixel the chart touches)
    at the working resolution, and dilate it by the padding.
  - Sort the charts by area, then perimeter, then persistent ID.
  - Place each chart by a scan for free positions against an occupancy bitmap, trying
    0°, 90°, 180° and 270° plus its minimum-area-rectangle orientation.
  - Fast mode: skyline packing of bounding boxes.
- **Texture mode:**
  - Pages are UDIM tiles: page p is tile (p mod 10, ⌊p/10⌋), stored as an integer offset
    in the UVs (research §5).
  - Charts can be grouped by a face-side attribute (P6), with one UDIM sequence or page
    set per group.
  - Or plain pages: UVs in [0, 1] plus `uv.L.page`.
- **Lightmap mode:**
  - Plain pages with a resolution.
  - Padding is given in texels, at least two by default.
  - Chart boundaries are inset by half a texel.
  - Each page records its own resolution.
- **Overflow:** when charts don't fit at the requested density, they spill onto the next
  page. If there is a page limit, the density is lowered to fit instead.
- **Report:**
  - occupancy per page;
  - texel density per chart, with its coefficient of variation;
  - padding violations, which must be zero.

### 4.8 API and report (`uv/api.h`)

- **Entry points:**
  - `unwrap(k_or_editor, opts, faces = all, cache = nullptr) -> UnwrapReport`. The two
    write paths are those of P5.
  - `charts(...)`, `parameterize(...)` and `pack(...)` run single stages, for tests and
    for callers that need one stage.
- **Options:**
  - layout name;
  - charting mode;
  - method chain;
  - triangle policy;
  - budgets;
  - `determinism`: `Strict` (the default) or `Relaxed` (P1);
  - `include_apertures`;
  - pack mode and its parameters;
  - `write_added_seams`, `write_chart_ids`.
- **Excluded faces:** each is reported with a code:
  - `NoTess` (D2);
  - `CurvedEdge`;
  - `Surfaced`;
  - `Virtual`;
  - `Aperture` (unless included);
  - `AllNearDegenerate`: every triangle of the face is below the near-degenerate
    threshold.

  Excluded faces are left out of the charts, and their UVs are left as they were.
- **Per chart, the report gives:**
  - its class, orientation conflicts and cuts;
  - the faces cloned in the overlay;
  - each attempt: recipe, strategy trail, iterations, energies, status, time;
  - the accepted attempt and the fallback step it came from;
  - a metric summary (§5);
  - feedback rounds;
  - unmet pins;
  - status.
- **Guarantees:**
  - The API never throws.
  - It never writes a non-finite UV (checked in debug builds and in every test).
  - It never writes the client's cache.
  - Its output is deterministic (P1).

### 4.9 Code conventions

- **litestl containers everywhere,** in UberTopo as well as in litestl `solve/`. That means
  `util::Vector`, `Map`, `Set`, `OrderedSet`, `BoolVector`, `BinaryHeap` and `Array`;
  no standard containers. They allocate through `litestl::alloc`, so the leak tracker
  sees them.
- **Inline storage** is set by the containers' second template argument:
  - `Vector<T, static_size = 4>`, `Map<K, V, 16>`, `Set<K, 4>`, `OrderedSet<K, 4>`,
    `BoolVector<32>`, `BinaryHeap<T, 64>`.
  - **Containers on the stack in hot loops get an inline size chosen to fit the usual
    case without touching the heap.** Examples:
    - the coedges around a vertex when building UV vertices: `Vector<uint32_t, 16>`;
    - one face's corners or triangles in the tessellation cache and the flip pass:
      `Vector<geom::Triangle, 16>`;
    - a row's variable indices and its local gradient or Hessian (6 or 36 doubles for a
      triangle in UV space): `util::Array` when the size is fixed;
    - the boundary loops of one chart: `Vector<uint32_t, 4>`;
    - the frontier queue in automatic charting: a `BinaryHeap` sized for a typical chart.
  - **Large arrays that live in long-lived objects** (per-chart variables, CSR arrays,
    the occupancy bitmap) keep the default or a small inline size, so they don't make the
    object that holds them bigger.
  - **Inline sizes are chosen from measurements,** not guessed. W3a and W10 record the
    distribution of fan sizes and face corner counts on the case suite.

## 5. Quality metrics (phase 1, `uv/metrics/`)

Metrics run on T(f) and the stored `float2` UVs (P2, P3). Each chart's per-face
orientation sign (§4.4) is applied.

### 5.1 Per triangle

- **The Jacobian J:**
  - (p₁, p₂, p₃) are the triangle's isometric 2-D frame points and (u₁, u₂, u₃) its UVs.
  - J = [u₂−u₁, u₃−u₁] · [p₂−p₁, p₃−p₁]⁻¹.
- **Singular values.** For J = [[a, b], [c, d]]:
  - E = (a+d)/2, F = (a−d)/2, G = (c+b)/2, H = (c−b)/2;
  - Q = √(E² + H²), R = √(F² + G²), computed with scaling against overflow (no
    `std::hypot`, P1);
  - **σ₁ = Q + R.**
  - **σ₂ = det J / σ₁**, with det J = A_uv / A_3d. This avoids the cancellation in Q − R
    when σ₂ ≪ σ₁. A_uv is the UV area from exact `orient2d` on the stored values plus a
    rounded magnitude, so its sign is exact.
  - σ₂ < 0 means the triangle is flipped.
- **The metrics:**
  - **angle:** log₂(σ₁/|σ₂|), via `detmath::log`, plus the per-corner error
    |θ_uv − θ_3d| (via `detmath::atan2`);
  - **area:** log₂(σ₁·|σ₂|);
  - **stretch (Sander), on the texture-to-surface map:** L² = √((σ₁⁻² + σ₂⁻²)/2) and
    L∞ = 1/|σ₂|;
  - **isometric:** ARAP (σ₁−1)² + (σ₂−1)², and symmetric Dirichlet;
  - **validity flags:** flipped (σ₂ < 0), zero in UV (A_uv = 0 exactly), near-degenerate
    in UV (|A_uv| ≤ 2⁻⁴⁰ of the chart's mean), non-finite.
- **Values that can't be computed** are reported as flags, not as numbers:
  - metrics that divide by σ₂ (angle, stretch, symmetric Dirichlet) on triangles that are
    zero in UV;
  - every metric of a non-finite triangle.

  They are left out of the aggregates and counted.
- **Two normalizations:**
  - **raw:** as solved;
  - **normalized:** each chart scaled by √(A_3d / Σ|A_uv|). Absolute areas, so flips
    don't cancel. This is the default, except for charts whose scale is fixed by two or
    more pins.
  - A chart whose Σ|A_uv| is zero (K7) has no normalized metrics, only flags.

### 5.2 Per chart and per layout

- **Aggregates:** area-weighted mean, area-weighted percentiles (p50, p95, p99), max, and
  the area fraction above set thresholds. Weights are 3-D areas.
- **Global stretch:** Sander's L² over the layout, √(Σ A_3d·L²² / Σ A_3d), after the area
  normalization.
- **Overlaps:**
  - Chart boundaries are tested for crossing, against themselves and, after packing,
    against each other.
  - The test runs on the stored `float2` values converted to double, with litestl's
    exact `orient2d`.
  - A chart with no flips and no crossing boundary loops is injective. That holds for
    disks with holes as long as no loop crosses another.
- **Pin residual:** max |u − target| over pinned UV vertices.
- **Seams:** for each seam edge with exactly two sides in the chart set, log₂ of the
  ratio of its UV lengths. If either length is zero, it is a flag instead.
- **Packing:**
  - occupancy;
  - texel density per chart, with its coefficient of variation;
  - the smallest gap between charts, in texels, measured on the conservative coverage.
- **Comparison with a reference** (input UVs or an oracle):
  - Per island or chart, align the UV vertices to the reference by a least-squares
    similarity (Procrustes). Report the RMS residual relative to the chart's diameter.
  - Only when the chart's vertices match the reference island's. Informational only.

### 5.3 Probes of robustness and speed

- **Invariance:**
  - The transforms are exact, so they don't change which faces are planar:
    - power-of-two scales from 2⁻²⁰ to 2²⁰;
    - axis permutations and sign changes;
    - translations by representable values (multiples of a power of two, coarse enough
      for every coordinate).
  - Order changes: permute vertex, face and loop-head order.
  - Ties break by persistent ID (§4.4), so every probe must give the same UVs up to the
    applied similarity, within a tolerance set in phase 2.
  - Rotations that aren't exact are a separate sensitivity probe, with no invariance
    claim.
- **Sensitivity:** jitter the positions by ε·L and report the change in UVs relative to ε.
- **Determinism:** bit-identical attribute pages at 1, 2 and N threads, and across
  compilers in CI (P1).
- **Speed and work:**
  - iterations and evaluations per stage, which are the budgeted quantities;
  - wall time per stage;
  - energy trace;
  - factorization nonzeros.
  - Memory: allocator bytes in use (`alloc::getMemorySize`), sampled at stage
    boundaries. This is not available in `NO_DEBUG_ALLOC` builds. A true peak counter in
    the allocator is OI-UV-8.

## 6. Renders (phase 1, `uv/debug/`)

### 6.1 Rasterizer

- Fills triangles with exact edge functions on pixel centres, with optional 4× supersampling.
- Draws lines (Wu's algorithm) and points.
- Writes PNG through litestl `io/png.h`.
- No text. Labels go in the HTML report.

### 6.2 Colour maps

- **Sequential:** viridis, from its CC0 table, for metrics that grow from zero.
- **Diverging:** Moreland's cool–warm, for log area.
- **Fixed ranges per metric,** written down and shared by every run, so that images
  compare across methods and versions. Values outside the range are clamped, and a range
  marker appears in the legend strip.
- **Reserved colours:**
  - flipped: magenta;
  - non-finite: listed in the report, not drawn, since it has no position;
  - zero or near-degenerate in UV: black;
  - overlap: a red outline.

### 6.3 Views, per case, method and layout

- **One UV-space heat map per metric** (§5.1).
- **Overlays:**
  - chart boundaries;
  - seams, coloured by length mismatch;
  - pins;
  - added cuts, dashed.
- **A checkerboard,** to judge scale and orientation at a glance: a 3-D world-grid
  checker pulled back through the map (W4, owner 2026-12-03).
- **The page atlas after packing,** with UDIM tile borders.
- **3-D views** are tooling, not part of the core: the runner can export per-face metrics
  and UVs as a Blender script, to view through the Blender MCP.

### 6.4 The runner (`tests/uvlab.cc`, target `ut_uvlab`)

- **Input:** a case selection, a method list and an output directory.
- **Output per run:** metrics as JSON, PNGs per view, and an `index.html` with a contact
  sheet:
  - one row per case;
  - one column per method and metric;
  - links to the reports;
  - the expected outcome next to the measured one, from phase 2 onward.
- **Not a ctest.** Tests assert on metrics. The runner is for people. Its HTML can be
  published as a private artifact for review.

## 7. Pathological cases (phase 1)

### 7.1 How the cases work

- Each case is a generator in `tests/gen/uv_cases/`, registered with:
  - an id, a group and a description;
  - its parameters, with a default sweep;
  - an `expect` entry, empty until phase 2.
- **Generators are deterministic.** Random variants take a `splitmix64` seed.
- **Each case produces a `UvTestMesh`,** with seams and pins where the case needs them.
  The builder must accept the whole mesh (§4.2).
- **Coordinate types:** every case builds in `double`. A marked subset also builds in
  `Lattice`.

### 7.2 Catalogue (v2)

**G: thin and nearly degenerate geometry**

| Id | Case |
|---|---|
| G1 | Near-collinear triangle in a planar strip: apex height from 10⁻¹ to 10⁻¹² of L |
| G2 | Two vertices at distances from 10⁻³ to 10⁻¹² (topologically distinct) |
| G3 | Needle sweep: a short edge, in steps from 10⁻¹ to 10⁻¹² of L |
| G4 | Cap sweep: an angle from π − 10⁻¹ to π − 10⁻¹² |
| G5 | Fan of 10, 100, 1,000 and 10,000 thin triangles around one vertex |
| G6 | Mesh with random near-degenerate triangles mixed in (5%, seeded) |

**N: numeric range**

| Id | Case |
|---|---|
| N1 | A well-shaped chart translated by 2¹⁰, 2²⁰, 2²⁴ (exactly representable) |
| N2 | Uniform scale of 2⁻⁴⁰ to 2⁴⁰ |
| N3 | Edge lengths from 10⁻⁶ to 10³ in one chart (graded mesh) |
| N4 | Precision at high UDIM tiles: tile 99 (v ≈ 9.x) at 8 k, where one texel is about 128 float ulps |

**T: topology and orientation**

| Id | Case |
|---|---|
| T1 | Closed sphere, no seams |
| T2 | Torus with a seam that doesn't separate it (one loop) |
| T3 | Disk with 1, 3 and 20 holes |
| T4 | Chart of two pieces touching at one vertex (bow-tie) |
| T5 | Edge with three faces |
| T6 | Möbius strip |
| T7 | Manifold mesh with face fronts flipped at random (seeded); must chart as if consistent |
| T8 | A single triangle; a single n-gon; a single face with a hole |
| T9 | Slit: a seam ending inside a chart |
| T10 | A closed seam loop inside a chart (splits it into an annulus and a disk) |
| T11 | Two-sided interior wall between two rooms (P6, OI-UV-7) |
| T12 | `Virtual` and `Aperture` faces in the scope |

**F: faces and tessellation**

| Id | Case |
|---|---|
| F1 | Concave n-gon, star polygon, comb polygon |
| F2 | Planar face whose loops cross or touch (accepted by the builder, no T(f): D2) |
| F3 | Sheared and tilted planar quads where projected and 3-D Delaunay disagree (flips, P3) |
| F4 | Non-planar quad strip (no flips allowed, P3) |
| F5 | N-gons with 3, 4, 8 and 64 corners, and a 1,000-corner disk polygon |
| F6 | A face with holes inside a chart |

**S: shapes that flatten without distortion**

| Id | Case |
|---|---|
| S1 | Planar grid, regular and randomly triangulated |
| S2 | Cylinder strip cut along a ruling |
| S3 | Cone with a seam to its apex, and without the apex |
| S4 | Folded paper: a developable piecewise-planar sheet |
| S5 | Planar chart with 2, 3 and 5 pins matching the isometric layout |

These are exact for the free-boundary methods. Tutte on a circle is not exact on them.

**D: shapes with unavoidable distortion**

| Id | Case |
|---|---|
| D1 | Hemisphere |
| D2 | Sphere with a small hole (radius 10⁻¹ to 10⁻⁴) |
| D3 | Saddle; monkey saddle |
| D4 | Spike: a tall thin cone apex inside a flat chart |
| D5 | Long spiral strip and helix strip, 10 to 1,000 turns (accumulated error, boundary overlap) |
| D6 | Highly curved "pinched" region: a cusp |

**P: pins and input UVs**

| Id | Case |
|---|---|
| P1 | No pins, one pin, two pins at the same point |
| P2 | Three or more collinear pins |
| P3 | Pins incompatible with an isometry (stretching) |
| P4 | Pins that can only be met by flipping (mirrored order) |
| P5 | Interior pins |
| P6 | Pinned coedges of one UV vertex with different targets |
| P7 | Non-finite input UVs and pin targets |
| P8 | A pinned chart going through packing |

**C: charting, seams and editing**

| Id | Case |
|---|---|
| C1 | All seams marked (every edge): one chart per face |
| C2 | No seams on an open mesh |
| C3 | Seams that leave a chart with a handle |
| C4 | Automatic charting on a cube, cylinder, sphere, torus, terrain-like sheet, and a building massing model (from `tests/gen/buildings.h`) |
| C5 | Excluded faces (F2) that punch holes in a chart |
| C6 | Unwrap → split edges and faces in the editor (propagation) → unwrap again |

**K: packing**

| Id | Case |
|---|---|
| K1 | 10⁴ charts of two triangles each |
| K2 | One huge chart with many tiny ones |
| K3 | Chart aspect ratios up to 10⁴:1 |
| K4 | Charts that overflow a page at a fixed density (spill to UDIM 1002+) |
| K5 | Lightmap at 64², 1 k² and 4 k²; padding of 2 and 4 texels |
| K6 | Grouped texture sets (two materials on face sides) |
| K7 | A chart whose UV area is zero (input UVs collapsed to a point) |

**Z: size and speed**

| Id | Case |
|---|---|
| Z1 | Grid and sphere-with-cut charts of 10³ to 10⁶ triangles |
| Z2 | 10⁵ faces of mixed n-gons |

## 8. Phase 2: expected behaviour

### 8.1 Gathering evidence for each case

- **Analysis.** Some outcomes are known from the theory:
  - developable surfaces are exact for LSCM, ABF++ and ARAP, up to the solver's
    tolerance;
  - LSCM is exact on any planar chart;
  - Tutte is exact only on planar charts whose boundary already has the shape it maps
    to.
- **Blender for comparison** (P4; context, not a target):
  - Build the mesh through the Blender MCP, with its seams and pins.
  - Run `uv.unwrap` with the Angle Based, Conformal and Minimum Stretch methods.
  - Read the UVs back.
  - Measure them with our metrics, through the `uvlab` import path, per island.
  - Store the results as data under `tests/data/uv/blender/`. A script regenerates them.
  - Cases outside Blender's reach are marked n/a (P4).
  - No expectation is ever "match Blender". An expectation may be "no worse than
    Blender" where Blender's result is clearly acceptable.
- **Baselines.** The phase 1 baselines on every case.

### 8.2 The expectation classes

| Class | Meaning |
|---|---|
| `Exact(tol)` | Distortion metrics within tol: max \|log₂ σ\| ≤ tol after normalization |
| `Bounded(metric ≤ v)` | Per method, e.g. "ABF++ angle p99 ≤ 0.05 on D1" |
| `Refuse(code)` | A specific status, with the faces or charts named |
| `Cut(n)` | The chart must be cut, into at most n pieces |
| `Fallback(step)` | The result must come from at most this fallback step (§4.6) |
| `Survive` | Finite output, no crash, within the iteration budget, and a sensible report. This is the floor for every case. |

### 8.3 Outputs

- **The expectation table,** in `tests/gen/uv_cases/expect.h`, reviewed by the owner. The
  phase 3 tests read it.
- **Budgets:**
  - iteration and evaluation budgets per strategy (P1);
  - wall-time targets per size class and stage, measured single-threaded on the
    reference machine. Targets are checked by benchmarks, not by tests.
  - Provisional targets until phase 2 sets them:
    - LSCM on 10⁵ triangles under 0.3 s;
    - ABF++ on 10⁵ under 2 s;
    - 20 ARAP iterations on 10⁵ under 1 s;
    - every case under 10 s, except the Z1 sizes of 10⁶, which get their own targets.
- **Triangle-class thresholds and policy defaults** (§4.6).
- **This plan's v3,** with phase 3 detailed.

## 9. Work items

Phase 1:

- **W0 litestl prerequisites** (**done 2026-12-02** on litestl branch `ubertopo/uv-w0`:
  `dc772bf` png, `a847d00` detmath, `fb5fef5` AttrFamily; litestl PR #27. The submodule
  pointer moves to litestl `master` once the PR is merged and UberTopo first uses them,
  in W1/W2.) What changed from the plan:
  - `detmath` also gained `atan` and `asin`. The bounds are 3 ulp for `atan`/`atan2` and
    4 ulp for `asin`/`acos`.
  - A `Role`'s domain is an opaque tag that litestl doesn't interpret. UberTopo checks it
    with `static_assert`.
  - There is no rename of an instance, because `AttrGroup` has no column rename yet.
  - What W0 asked for:
    - `io/png.h` writer: stored deflate, CRC-32 and Adler-32. Tested by decoding with an
      in-test inflater for stored blocks, and with goldens.
    - `detmath::atan2` and `acos`, with ulp bounds, goldens and a quad-precision oracle,
      following P4a's pattern.
    - `attr::AttrFamily` with roles, `instances`, and name escaping (P7). Tests include
      compile-fail cases, an encode/decode round trip over every byte, and names with dots
      and spaces.
- **W1 `topo/tess_cache.h`:**
  - Move `bvh_stamps` to `tess_stamps` in `face_tess.h`, and use it in `FaceBvh` and in
    `dcc/complex_spatial.h`'s `spatial_stamps`.
  - `FaceTess` reports a `TessStatus` (`BadLoops`, `NoAxis`, `NotProjectable`,
    `HoleOrientation`). `gather_all` checks `for_each_coedge`'s return value.
  - `TessCache` with the statuses defined from data, the gathered positions (for
    `NoTess` too), `loop_off`/`loop_end`, local triangles, and the corner-to-coedge map
    (NONE for interior points).
    - Entries are addressed through a per-face table on RcBuffer pages, with
      `numbering()` on demand.
    - `current`, and `update`, which returns only the rows whose entries changed.
  - Tests:
    - results identical to `FaceTess` for every face of the existing fixtures, the
      daylit road included (interior points, surfaced and curved faces);
    - each `TessStatus` from a fixture that produces it;
    - the coedge map for `Ok` faces against `FacePoints::owner`;
    - copies are shared across threads, and an update after a copy leaves the copy's
      pages untouched;
    - an entry that grows moves and leaves its neighbours' entries byte-identical;
    - `update` with unchanged faces reports nothing and keeps their generations;
    - staleness.
  - The overlay and flips move to W10, where the solver first needs them.
  - **Built 2026-12-02 on branch `uv-w1`** (`topo/tess_cache.h`, `.cc`; tests
    `test_tess_cache`, and `test_tess_cache_road`, labelled long). What the code settled
    or changed:
    - `FaceTess::build` returns `TessStatus` instead of a bool, and every caller compares
      it with `Ok`. `FaceTess::status()` repeats it.
    - A failed loop walk stops gathering, and `off` closes the loop it was in, so the
      loop offsets cover every gathered point. `FacePoints::gather(k, f)`, without a
      skeleton, now also returns false on a broken walk.
    - Storage is one pool of 64 KiB byte pages; an entry over 64 KiB gets a page of its
      own. An entry is laid out as positions, triangles, coedges, then `loop_off`. The
      per-face table is `TessSlot` (32 bytes: page, offset, the three counts, status,
      reason and generation) in pages of 512, so the "status arrays" of §4.3 are the
      table itself.
    - An entry that is no bigger than before is rewritten where it is. A bigger one is
      appended to the last page, and its old place becomes a hole.
    - Compaction repacks the entries in row order without re-triangulating. `update`
      runs it once the holes exceed the live bytes and 256 KiB. It moves the cache
      generation and sets `rebuilt_at()`, which W1b's `changed_since` reads to answer
      "all". `TessUpdate::compacted` flags it, while `changed` stays the exact list of
      changed contents.
    - `update` on a cache that was never built builds it (`full`), where FaceBvh
      refuses.
    - The cache generation moves only when an entry changes.
    - The corner-to-coedge map is stored for every status. On a `Curved` face a
      flattening point maps to its edge's coedge, so several corners share one.
      Consumers that asked for no map on curved faces (§13, coredcc-2) gate on the
      status instead.
    - The builder refuses `HoleOrientation`, `NoAxis` and `BadLoops` faces, so their
      tests write the columns by hand. `NotProjectable` comes from a pentagram, which the
      builder accepts.
    - Every face of the daylit road is `Surfaced`, because the road's faces carry its
      surface. All of them have curved edges, so `Curved` is tested on the strip fixture
      and on a terrain-sheet face whose surface was cleared.
    - Measured on the daylit road (clang-cl Release, 4 bands; 1897 faces, 259 488
      corners, 383 431 triangles, 11.9 MB in 193 pages): `build` 1.74 s, the same as
      `FaceBvh::build`. An `update` given every row with nothing changed takes as long,
      because it re-triangulates every row before comparing; that is W1b's `refresh`
      problem. An update of the 4 faces at a moved vertex takes 3 ms.
- **W1b, shared-cache extras (scheduled: OI-UV-5 is decided):**
  - Prerequisite: `PoolStore::ref_version()` (litestl PR #28, by ubertopo-1, which also
    bumps the gitlink).
  - `refresh(k)` with per-face keys (coedge rows included) and per-edge flattening, as
    in §4.3.
  - `changed_since(generation)`, with "all" defined as in §4.3.
  - A per-face box and an area-weighted normal.
  - Tests:
    - two readers with different generations get correct, independent answers;
    - new and deleted faces are listed;
    - a face deleted and re-made over the same edges with new coedge rows is reported,
      and its coedge map is new;
    - every "all" trigger of §4.3 answers "all", and an ordinary undo answers an exact
      list;
    - a curve edit that interns a new curve doesn't drop the cache, while a collect that
      reuses a slot does;
    - a vertex drag on the daylit road rebuilds only the faces Spatial rebuilds today,
      within Spatial's time; the first fill is measured too.
- **W1c, one cache for its readers (OI-UV-5):**
  - `EditTess` in the editor, with every `EditBvh` hook (§4.3). It flushes before
    `EditBvh`.
  - `FaceBvh::build` and `update` take a current `TessCache`. `EditBvh` reads
    `EditTess`'s cache and passes FaceBvh only the changed rows. `FaceBvh::build(k)`
    without a cache stays, for tests and `same_as_fresh`. Revisit `given_above`.
  - FaceBvh's per-tree "bounds changed" signal for coredcc: `Treelets::update` and the
    top refit report the treelets whose bounds changed. A "tree" for coredcc is one
    FaceBvh.
  - dcc: the block flushes `EditTess` on its owning thread. `complex_spatial.h` drops
    `FaceEntry::tess_pts` and its keyed refill, and reads const copies of the editor's
    cache. Its loop-segment fallback for `NoTess` faces reads the stored positions and
    `loop_off`.
  - Tests:
    - `FaceBvh` built from the cache is byte-identical (`same_as`) to one built as today;
    - the editor and Spatial random suites pass unchanged;
    - the daylit-road drag keeps Spatial's time;
    - the bounds-changed signal reports exactly the trees whose bounds moved;
    - an attribute-only edit and an undo of it rebuild no FaceBvh treelets.
- **W2 `uv/layout.h` and `UvTestMesh`:**
  - Layout families, the name rules, enumeration and `propagation_rules`.
  - `build_complex<C>`.
  - Tests:
    - two layouts on one complex;
    - propagation through split edge and split face in the editor;
    - pin semantics and non-finite inputs.
  - **Built 2026-12-02 on branch `uv-w2`** (`uv/layout.h`, `.cc`, library `ubertopo_uv`;
    `tests/support/uv_mesh.h`; test `test_uv_layout`, and the compile checks
    `compile_uv_role_domain` and `compile_uv_role_control`). What the code settled or
    changed:
    - **The editor changed:** `split_edge` used to send the corner that moves from a
      coedge to its new twin as an `Interp` event of weight 1, together with the corner
      at the new vertex. Then no per-column rule could clear pins on new corners only:
      clearing on `Interp` also cleared the moved corner's pin. The moved corner is now a
      `Split` event of weight 1, as in `join_edge` and `split_face`, and runs before the
      `Interp` batch. For other columns nothing changes: a single source of weight 1
      gives the same value under `CopyFirst` and `Interpolate`, except that NaN payloads
      are now kept. `propagate.h` says so.
    - A role's tag is the schema of its domain (`CoedgeSchema`, `EdgeSchema`,
      `FaceSchema`). `uv::ensure<R>(k, L)` and `uv::find<R>(k, L)` pick the group from the
      tag. The overloads that take a domain `static_assert` that the role lives there.
      That check is a build test (`ut_build_check`), because the `-fsyntax-only` tests
      are skipped under clang-cl and MSVC.
    - Defaults: `chart` is `NONE` until a solve sets it; `page` is 0. `create_layout`
      makes `coord`, `seam` and `pin`; `chart` and `page` are made when they are first
      written. A conflict adds nothing. Any non-empty name is valid.
      `create_layout(Editor&, L)` adds the columns through `Editor::ensure_column`, one
      barrier transaction per column. There is no editor path for `remove_layout`,
      because the editor can't remove a column yet.
    - `uv::Layout::propagation_rules(L)` became the free functions
      `propagation_rules(L)` and `add_propagation_rules(rules, L)`. The layout's rules are
      appended, so the caller's own rule for a column wins. Every role gets an explicit
      rule, so CSG (which reads only `split`) sees them too:
      - `coord`: `Split` and `Reverse` copy, `Interp` interpolates;
      - `seam`: `Split` copies; `Merge` is an OR (see the owner's decision below,
        built on `uv-w2b`);
      - `pin`: `Split`, `Merge` and `Reverse` copy, and `Interp` clears;
      - `chart` and `page`: `Split` and `Merge` copy.
    - Reading: `LayoutView` treats a non-finite UV as not set and a missing seam or pin
      column as all false. `resolve_pin(view, coedges)` is the per-UV-vertex rule of §4.2
      that W3a calls: `Hard` when the set targets agree (as floats, so -0 = +0),
      `Soft` at their mean (summed in double in the order given) when they don't, and a
      count of pins ignored because their target is unset or a fault.
    - `UvTestMesh`:
      - positions are world `double`, converted to tile-local `C` through a
        `TileFrame`;
      - corners are loops back to back (`loop_start`), and each polygon is a run of
        consecutive loops, outer loop first;
      - per layout: UVs and pins per corner (each may be empty), and seams as pairs of
        position indices;
      - per polygon: front and back material and `face_flags`.
    - `build_complex<C>(mesh, out, report, frame)` follows `Builder::build`'s pattern
      rather than returning a complex:
      - position i is vertex key i and polygon p is face key p, so the builder's report
        names them;
      - it checks the mesh first (`UvMeshCode`): loops, polygons, corner indices,
        non-finite or unrepresentable positions, layout names, sizes, and seams that
        name no edge;
      - all or nothing: a failure leaves `out` empty;
      - the report maps every position, polygon and corner to its row. Corner i maps to
        the coedge of its face that starts at the corner's vertex;
      - layouts are written directly, because `Editor::set_attr_bulk` is W17. Non-finite
        UVs are stored bit for bit;
      - materials go to a face-side `uint32` column `test.material`, until design 03's
        `MaterialRef` exists.
    - **Decided by the owner (2026-12-02):**
      - **`coord` defaults to "unset", the canonical quiet NaN (`0x7FC00000` in both
        components).** Corners the editor makes with no source (`make_face`, `imprint`,
        `connect_loops`, `add_hole`, the inner vertices of a `split_face` path) used to
        get (0, 0), which reads as set.
        - Why NaN and not inf: NaN never compares equal, so unset corners never join
          islands. It stays unset under interpolation, whereas `0·inf` gives NaN anyway.
          And inf is also what an overflow produces.
        - `is_unset_uv()` compares bits. Any other non-finite UV is a fault, which
          readers treat as unset and the metrics report.
      - **A joined edge is a seam if either half was** (a `Custom` OR mix on the seam
        column), so a join never erases a chart boundary.
      - **CSG copies no coedge columns, so layouts don't survive a Boolean yet:**
        OI-UV-9, for phase 3.
    - **The first two decisions, built 2026-12-03 on branch `uv-w2b`.** What the code
      settled:
      - **Unset:**
        - `uv::CoordRole` shadows `default_value()` to return `unset_uv()`.
          `kUnsetUvBits` is `0x7FC00000`. `is_unset_uv()` compares both components to
          it bit for bit.
        - `uv_state()` (and `LayoutView::uv_state(c)`) returns `UvState::Set`,
          `Unset` or `Fault`. `has_uv()` and `finite_uv()` stay: they mean `Set`.
        - `PinState` follows `UvState`: `Unpinned`, `Pinned`, `Unset` and `Fault`.
          `NonFinite` is gone.
      - **Corners the editor makes, checked per path in `test_uv_layout_edit`:**
        - Unset: `make_face` (all its corners), `add_hole` (the hole loop), a closed
          `imprint` (the hole loop and the island face), and an open `imprint` at its
          inner vertices.
        - Copied from the parent's corner at the same vertex: the ends of an open
          `imprint`, and every new corner of `split_face` and `connect_loops`. Their
          chords end at existing vertices. So the list above was wrong to name
          `connect_loops`: it makes no corner without a source.
        - No editor path wrote a zeroed value, so no fix was needed.
      - **Interpolation needs no custom coord mix.** litestl's `Interpolate` turns
        every arithmetic NaN result into `0x7FC00000`, one component at a time
        (`attr/value_ops.h`). Interpolating from an unset corner, or from a pair of
        NaNs with any payloads, therefore gives exactly `unset_uv()`, even at weight 0.
        The results that are not unset:
        - an infinity stays a fault, `(inf, y)`;
        - a pair that is NaN in only one component gives a fault;
        - `Split` and `Reverse` copy, so a moved corner keeps its payload.
      - **The seam OR runs in the editor** (`topo/edit/propagate.h`). litestl's
        `BoolColumn` has no `Custom` mix, and litestl needed no change:
        - `ColumnRule` gained `custom`, a `CustomMixFn`.
        - When an event's policy is `Custom` and `custom` is set, the editor leaves
          the column out of the group mix and then runs the function on it. Its
          sources still hold their old values at that point.
        - The seam rule is `Merge = Custom` with an OR over the sources, so it covers
          `join_edge` and the edge fusing of `weld`.
        - CSG reads only `split`, which still copies, and doesn't run `custom`.
      - **`UvTestMesh`:** an empty UV list means all unset. `layout()` fills
        `unset_uv()` instead of (0, 0).
      - **Compatibility:** `AttrGroup::ensure` compares defaults by bytes. A coord
        column made before this change (default (0, 0)) now conflicts, and
        `create_layout` refuses it. No stored data holds one yet.
      - **Tests:** `test_uv_layout` is split in two, because the new tests took it past
        40 KB:
        - `test_uv_layout_edit` holds the editor tests;
        - `tests/support/uv_layout_check.h` holds the helpers both files share.
- **W3a `uv/chart/` for phase 1:**
  - `ChartSet` (§4.4a), from seams and from islands. No cuts yet.
  - Tests on hand-built charts, one per step of §4.4a:
    - seams;
    - slits (T9);
    - bow-tie vertices (T4);
    - random fronts (T7);
    - operator and judge triangle sets sharing UV vertices;
    - χ, b and g for each class;
    - the numbering doesn't change with the thread count.
  - **Built 2026-12-03 on branch `uv-w3a`** (`uv/chart/chart_set.h`, `.cc`, in
    `ubertopo_uv`; tests `test_uv_chart_set` and `test_uv_chart_islands`, with
    `tests/support/uv_chart_check.h`). What the code settled where §4.4a was silent:
    - **API:** `build_chart_set<C>(k, layout, opts, out, faces = {}, cache = nullptr)`
      returns `ChartBuildCode::Ok` or `NoLayout`.
      - An empty `faces` means every live face.
      - The layout must exist in both modes.
      - The caller's cache is read only if `current(k)`. Otherwise a private one is
        built. The caller's cache is never written.
    - **Exclusion codes:** `NotLive` (a dead row in the given faces), `Virtual`,
      `Aperture`, `Unbuilt` (no cache entry), `NoTess` with its `TessStatus`,
      `CurvedEdge`, `Surfaced`, and `BadTess`.
      - `BadTess` is an `Ok` entry whose loop corners aren't the face's coedges, one
        each. That would be an internal error; it is checked rather than asserted.
      - `AllNearDegenerate` waits for phase 2's thresholds.
    - **Forced seams:** an edge with more than two coedges is listed when two or more
      of them are on faces in scope.
    - **Islands:**
      - An edge joins its faces only if they agree at both ends. Corners join only
        across such edges, so every UV vertex of an island holds one UV (±0 aside).
      - The seam column isn't read.
      - Unset and faulty corners are listed in `uv_issues`. Their faces stay in scope:
        they just don't join across those corners.
    - **Orientation:** the BFS runs from the chart's smallest face row, as planned.
      Then an orientable chart is flipped, if needed, so that the face with the
      smallest persistent ID keeps its front. A chart's orientation then doesn't
      depend on row order (§5.3's permutation probes). `conflicts` counts the chart
      edges whose faces' signs disagree with their coedges.
      **The owner confirmed this rule (2026-12-03).**
    - **Numbering:** corners are numbered chart by chart, faces in row order, corners
      in `TessCache` order. A class's smallest corner is then its first appearance,
      and that corner names the UV vertex.
    - **Geometry:**
      - Positions are tile-local `double`, which is exact for every `C`.
      - The chart is centred on the mean of its UV vertices, so a seam vertex counts
        once per UV vertex.
      - `ChartInfo::centre` is the world point (frame origin plus local centre).
        Centring in local coordinates avoids cancelling against a large origin. This
        differs from "convert to world, then centre" only by rounding.
      - The scale is 2^k, from `frexp` (no `log2`). It brings the mean length of the
        unique UV edges into [0.75, 1.5).
      - Each triangle's frame comes from dot and cross products of its edge vectors,
        not from the law of cosines. It is the same isometric frame, more accurate on
        needles. Frames are in the scaled chart frame.
    - **Boundary:**
      - Edges are counted on the judge set by sorting each chart's triangle edges.
      - A loop starts at the smallest unused boundary edge, run the way its triangle
        winds it, so on an orientable chart every loop runs with its triangles.
      - `ChartInfo::irregular` counts UV edges with more than two triangles, boundary
        vertices without exactly two boundary edges, and chains that don't close. It
        is 0 on every chart that manifold input gives. A face diagonal that coincides
        with another face's edge could raise it; nothing separates that case yet.
    - **Classes:** `NonOrientable` comes first. Then `Handles` if g > 0, whatever b
      is; then `Closed` (b = 0), `Disk` (b = 1) and `DiskWithHoles` (b > 1). For a
      non-orientable chart, `g` holds the crosscap count 2 − χ − b.
    - **Pins:** `resolve_pin` runs over each UV vertex's coedges in corner order. The
      chart counts hard pins, soft pins (conflicts) and ignored pins.
    - **Storage:** struct-of-arrays with per-chart CSR ranges, as in §4.4a.
      - The per-chart summary (`ChartInfo`: class, χ, b, g, conflicts, centre, scale,
        pin counts) is one record per chart, because it is cold data.
      - Row-indexed `chart_of_face` and `slot_of_face` map faces to charts and slots.
      - `uv_coedges` (CSR) lists each UV vertex's coedges.
      - The operator set is a copy of the judge set, in its own arrays.
    - **Threads:** edge classification, the face union-find and corner numbering run
      on the calling thread, and are linear. Two parallel passes over fixed chunks of
      16 charts follow:
      - orientation, the corner union-find and the class count;
      - then, after prefix sums, UV vertices, pins, triangles, geometry and boundary.

      Boundary loops are staged per chunk and placed in chart order. `same_as`
      compares every array, and the tests run 1, 2, 3, 8 and 16 bands.
    - **Not built:**
      - Step 8 (writing back), because nothing produces UVs yet.
        `corner_coedge` and `corner_uv` are the map it will use.
      - Inline sizes from measured fan and corner distributions: there is no case
        suite until W5.
- **W3 `uv/metrics/`:**
  - Everything in §5.
  - Tests against analytic maps (affine maps with known σ, a cylinder unrolled, a known
    conformal map such as exp on an annulus sector).
  - Tests on near-degenerate triangles: σ₂ must not cancel.
  - Overlap tests on built crossing and touching boundaries.
  - **Built 2026-12-03 on branch `uv-w3`** (`uv/metrics/tri_metrics.h`, `overlap.h`,
    `metrics.h`, `probe.h`, in `ubertopo_uv`; tests `test_uv_metrics_tri`,
    `test_uv_metrics`, `test_uv_metrics_probe` and `test_uv_overlap`, with
    `tests/support/uv_metrics_check.h` and `uv_probe.h`). What the code settled where §5
    was silent, and where it changed §5:
    - **Input: one stored `float2` per UV vertex,** not one per corner. That is what a
      solve writes (step 8 of §4.4a), and the boundary loops and seams are in UV
      vertices too. `gather_uvs(k, L, cs, out)` reads a layout: each UV vertex takes its
      first coedge's UV, bit for bit, and a UV vertex whose coedges disagree is counted
      as a mismatch. That only happens for input UVs that don't follow the chart's
      seams; islands never disagree.
    - **API:** `measure(k, cs, uv, opts, report)` returns `Ok` or `BadUvCount`. The
      report holds:
      - `TriMetrics`, struct-of-arrays indexed like the judge set: raw σ₁ and signed
        σ₂, A_3d, signed A_uv, the three corner errors, flags, and one value column per
        `Metric` with a `valid` bit mask. A missing value is 0 with its bit clear. W4
        colours by `value[m]` and draws the rest from the flags.
      - `ChartMetrics` per chart, `LayoutMetrics` for the layout, `SeamEdge` per seam,
        and the `OverlapReport`. `same_as` compares everything byte for byte.
    - **Formulas** (`tri_metrics.cc`):
      - The frame is TriFrame's, in the chart's scaled frame. J = [[a, b], [c, d]] with
        a = du₁/x₁, c = dv₁/x₁, b = (du₂x₁ − du₁x₂)/(x₁y₂), d = (dv₂x₁ − dv₁x₂)/(x₁y₂).
        Then σ₁ = Q + R and σ₂ = det J/σ₁, as planned, with Q and R scaled by a power of
        two against overflow. Both are scaled to world units by 2^scale_log2, exactly.
      - **2 A_uv:** the sign is `orient2d` on the floats. The magnitude is the exact
        expansion of the six float products (each exact in double), summed once. So
        det J = 2A_uv/(x₁y₂) is accurate on UV triangles of any thinness.
      - **The metrics** (`Metric`): `Angle` log₂(σ₁/|σ₂|); `Mips` σ₁/|σ₂| + |σ₂|/σ₁;
        `AngleError`; `Area` log₂(σ₁|σ₂|); `LogSigma` max(|log₂σ₁|, |log₂|σ₂||);
        `StretchL2` √((σ₁⁻² + σ₂⁻²)/2), computed as √((1 + (|σ₂|/σ₁)²)/2)/|σ₂|;
        `StretchLinf` 1/|σ₂|; `Arap`; and `SymDirichlet`. Logs are `detmath::log` times
        1/ln 2. A quotient or product that would overflow is taken as a difference or
        sum of logs instead.
      - `Mips` and `LogSigma` are additions. `LogSigma` is what §8.2's `Exact(tol)`
        bounds.
      - **ARAP uses the signed σ₂:** (σ₁ − 1)² + (σ₂ − 1)². A rotation can't undo a
        reflection, so a flip costs.
      - **Angle error:** θ = atan2(|2A|, dot) at each corner (`detmath::atan2`), using
        the accurate |2A_uv| in UV and the frame in 3-D. The triangle's value is the
        worst corner. A UV edge of zero length makes it missing (`BadCorner`).
      - **`Area` is aggregated as its magnitude.** The per-triangle value stays signed
        for the diverging colour map.
    - **Flags and missing values:**
      - `Unset` and `Fault` (a corner): no values.
      - `Degenerate3d`: the frame has zero area, so J is undefined. There are no values,
        but A_uv and the flip flag are still measured.
      - `NonFinite`: J overflows (no values), or one value overflows (that value only).
      - `ZeroUv`: the metrics that divide by σ₂ have no value. §5.1 listed angle,
        stretch and symmetric Dirichlet; `Area` and `LogSigma` take log σ₂, so they are
        missing too. `Arap` and `AngleError` stay.
      - `NearZeroUv` uses the mean |A_uv| over the chart's triangles with set UVs.
      - `NoNorm` marks a normalized chart whose Σ|A_uv| (or A_3d) is 0, as in K7.
      - Nothing is ever NaN or infinite: every output is checked in the tests.
    - **Normalization:**
      - λ = √(A_3d/Σ|A_uv|) uses the 3-D area of the triangles with set UVs only.
      - `Default` is raw for a chart with two or more pinned UV vertices
        (`pins_hard + pins_soft`), and normalized otherwise. §4.6's "pins that don't
        coincide" is the solver's rule; the metrics just count.
      - Values carry λ; σ₁ and σ₂ stay raw.
    - **Aggregates:**
      - Weights are A_3d. Each metric's values are sorted by (value, triangle). p50,
        p95 and p99 are the first values whose cumulative weight reaches the fraction.
        The mean, the "above" fractions and Sander's global L² are sums over fixed
        chunks of 4096 in that order.
      - Thresholds are per metric, three each. `default_thresholds()` is provisional
        until phase 2.
    - **Overlaps** (`overlap.h`), which §5 left open:
      - **Cross:** proper crossings only.
      - **Touch:** an endpoint on the other segment, two UV vertices at one point, or a
        collinear overlap. Two neighbours in a loop, which share a UV vertex, touch only
        if they fold back over each other.
      - **Touches count against injectivity,** but separately from crossings. A chart
        is `injective` if it has no flipped, zero-UV, unset, faulty or non-finite
        triangle and no crossing or touching segment pair. **The owner confirmed (2026-12-03)
        that touches between charts also count against injectivity:** packed UVs that
        touch bleed when textured.
      - **Contain:** between charts, a chart wholly inside another is found by an exact
        even-odd test of one of its vertices. Boundary tests alone miss it.
      - Candidate pairs come from a uniform grid, each pair tested once in the first
        cell the two boxes share. Cells run in fixed chunks, and the hits are sorted.
      - `between_charts` is on by default, because stored UVs are the packed result. A
        caller holding charts still in their solved frames turns it off.
    - **Seams:** an edge with exactly two coedges in scope whose sides map to different
      UV vertices at either end. That is mode-independent, so it covers island borders
      and slits too. The value is |log₂(L₀/L₁)|. `ZeroLength` and `NotSet` are flags.
    - **Packing (§5.2):** each chart has a texel density, √(Σ|A_uv|/A_3d) in UV units
      per world unit. The layout has its area-weighted mean and coefficient of
      variation. Occupancy and the smallest gap in texels need pages and conservative
      coverage, so they wait for W4's rasterizer and W16's pages.
    - **Reference (§5.2):** `compare_to_reference(cs, uv, ref, out)` takes the reference
      one per UV vertex of the same chart set (`gather_uvs` from its layout; the
      mismatch count tells whether it has one island per chart). It reports the closed
      complex-number Procrustes fit (no reflection), the RMS relative to the
      reference's box diagonal, and the fit's scale.
    - **Determinism:** P1's Strict rules hold. There is no `Relaxed` path in the
      metrics, because fixed chunks cost nothing measurable here.
      - Per-triangle passes run over fixed chunks of 4096 triangles, and per-chart
        passes over chunks of 16 charts.
      - A sum takes `parallel_reduce` above 8 chunks. Below that it runs on the calling
        thread with the same chunks and fold, so per-chart passes spawn no nested work.
      - Tested: `same_as` at 1, 2, 3, 8 and 16 bands, on 7200 triangles in many charts
        and on one chart of 33 800 triangles.
    - **§5.3 probes, what exists now:**
      - **Invariance:** `tests/support/uv_probe.h` holds the transforms. They are the
        power-of-two scale, axis permutations with sign changes, translations, and
        permuted positions, polygons and loop heads. Layouts move with their corners.
      - The metrics pass them. Under a power-of-two scale every normalized value is
        bit-identical and the raw σ scales exactly. Under the others the aggregates
        agree to rounding. These probes use triangle faces: a quad's diagonal can change
        with the axes (`docs/debugging.md`).
      - **Speed and work:** `StageProbe` (`probe.h`) samples wall time and allocator
        bytes at stage boundaries, with −1 under `NO_DEBUG_ALLOC`.
      - **Not yet possible:**
        - comparing UVs up to the applied similarity, and the sensitivity probe, which
          need a solver (W10 onward);
        - bit-identical attribute pages, which need the write path (W17);
        - iterations, energies and factorization nonzeros, which come from the solver's
          report (W9 onward).
- **W4 `uv/debug/`:** the rasterizer, colour maps, views and overlays. Tested against
  golden image hashes on small cases.
  - **Built 2026-12-03 on branch `uv-w4`** (`uv/debug/image.h`, `raster.h`,
    `colormap.h`, `views.h`, in a library of their own, `ubertopo_uv_debug`, so the core
    doesn't carry them; tests `test_uv_debug_raster` and `test_uv_debug_views`). What the
    code settled where §6 was silent:
    - **API (for uvlab, W6):** `render(in, opt, image)` returns `Ok` or an error code
      (`NoChartSet`, `BadUvCount`, `NoMetrics`, `BadSize`, `BadRect`).
      - `RenderInput` holds the `ChartSet`, one `float2` per UV vertex, and optionally
        the `MetricsReport`, the complex (for the seam overlay) and added cuts.
      - `ViewOptions` holds the view, the metric, the size, the supersampling (1, 2 or 4
        samples per axis), the UV rectangle (`fit_rect` by default, or `udim_rect`),
        the legend height, an optional custom range and the overlays.
      - The output is an RGBA8 `Image`. `Image::hash()` gives the golden value, and
        `write_png` writes it through `io/png.h`.
    - **Fixed point:** a UV maps to a grid cell coordinate with 8 fractional bits,
      `floor((u - u0) * w * 256 / (u1 - u0) + 0.5)`, in IEEE double. That is the only
      floating point on the fill path. Coordinates are clamped to ±2^28 (2^20 cells), so
      every edge-function product fits in int64. A vertex beyond the clamp moves, and
      its triangle is drawn clamped.
    - **Fill rule:**
      - A triangle covers a cell if its centre is inside, by exact int64 edge
        functions.
      - A centre on an edge belongs to the triangle only for a top or left edge (D3D's
        top-left rule, after winding the triangle positive).
      - A triangle with zero area in fixed point covers nothing.
      - Triangles draw in order. A cell keeps the last triangle and a count of all of
        them, so a count above one is a real overlap, because shared edges are covered
        once.
      - Bands of 16 rows are binned up front and run in parallel, each in triangle
        order.
      - "4× supersampling" is 2×2 samples per pixel on an ordered grid, averaged in
        integers. 4×4 is also accepted.
    - **Lines:** §6.1's Wu algorithm, in integers.
      - The line steps through the pixel centres along its major axis. The minor
        coordinate is computed exactly at each step, and the two straddling pixels
        get 256 − f and f.
      - There is no endpoint weighting, so a segment shorter than a pixel draws the
        pixel at its midpoint.
      - Dashes count whole pixels along the major axis. Lines are one pixel wide.
    - **Points** (pins) are 5×5 squares with a black border.
    - **Colour maps:**
      - Viridis is matplotlib's 256-entry table (CC0).
      - Cool–warm is matplotlib's `coolwarm`, which is Moreland's 33 control points,
        interpolated to 256 entries.
      - Both are rounded to 8 bits and embedded as tables. A value takes entry
        `floor(255 t + 0.5)`.
      - The fixed ranges are in `metric_range` and are provisional until phase 2:
        - Angle [0, 2];
        - Mips [2, 6];
        - AngleError [0, 0.5] rad;
        - Area [−2, 2], diverging;
        - LogSigma [0, 2];
        - StretchL2 [1, 4];
        - StretchLinf [1, 8];
        - Arap [0, 1];
        - SymDirichlet [4, 12].
    - **The legend strip** sits below a metric view. It is the colour bar between two
      marker squares, and a marker is filled with its end colour when some value was
      clamped at that end. There is no text, as §6.1 says.
      - Rounding noise counts: an isometric chart's StretchL2 values of 1 − 1 ulp fill
        the low marker.
    - **Reserved colours, beyond §6.2:**
      - A missing value (its `valid` bit clear) is grey diagonal hatching, which no
        colour map contains.
      - In the metric and flags views, flipped and zero-UV triangles are drawn after the
        rest, so nothing hides them.
      - A zero-UV triangle has no area, so it is also outlined in black.
      - A triangle with an unset or faulty corner has no position and isn't drawn.
    - **Views:**
      - **Metric:** one per `Metric`.
      - **Charts:** a palette of 12 colours by chart id.
      - **Flags:** the most severe flag of each triangle.
      - **Overlap:** the coverage count, which needs no metrics.
      - **Checker.** §6.3 says "a checkerboard in UV space". Drawn in UV space, a UV
        checker would look the same for every map, so the view instead pulls a 3-D
        checker (cubes of the world grid) back through the map. The checks are square
        where the map is isometric on an axis-aligned plane, and stretch or shear where
        it distorts. A case has the same surface pattern under every method, so the
        images differ only by the map. Flipped triangles get magenta checks.
      - **The page atlas** is the charts view on a `udim_rect` with the tile overlay.
        No page attribute is read yet (W16).
    - **Overlays,** drawn in this order:
      - tile borders;
      - boundaries;
      - seams, coloured from green through yellow to orange-red as |log₂ ratio| goes
        from 0 to 1, and black if flagged;
      - dashed cuts, which the caller passes until W14 makes them;
      - zero-UV outlines;
      - overlap hits, and the boundaries of `Contain` pairs, in red;
      - pins: hard pins yellow, soft pins orange.
    - **Determinism:** tested by identical hashes at 1, 2, 3, 8 and 16 bands for every
      view. The goldens use cases built from exact inputs, an octagonal prism and a
      warped two-chart grid, so they don't depend on libm.
    - **Not built:**
      - 3-D views: §6.3 makes them tooling, through W6's Blender export.
      - Occupancy and the smallest gap in texels (§5.2). They need W16's pages and a
        conservative coverage rule; the fill here covers centres only.
    - **Decided by the owner (2026-12-03):**
      - The 3-D world-grid checker seen through the map is the checker view.
      - The metric ranges, and how sensitive the clamp markers are to rounding at the
        range ends, are revisited in phase 2 (W8).
- **W5 Case generators:** §7, with the registry and parameter sweeps. Each case is checked
  to build: the builder accepts it, and the faces the case expects to have no T(f) have
  none.
  - **Built 2026-12-03 on branch `uv-w5`** (`tests/gen/uv_cases/`: `registry.h`, `.cc`,
    `shapes.h`, `.cc`, and six files of generators, `cases_gn.cc`, `cases_t.cc`,
    `cases_f.cc`, `cases_sd.cc`, `cases_pc.cc` and `cases_kz.cc`, built as the static
    library `ut_uv_cases`; test `test_uv_cases`, and `test_uv_cases_long`, labelled long,
    for the heavy points). What the code settled where §7 was silent, and where it changed
    §7:
    - **Registry API:**
      - A `CaseDef` holds the id, the group, a title, up to three named parameters and a
        sweep of `Point`s, the coordinate types it is meant for, Blender's applicability
        with a reason (P4), a status with a note, a `seeded` flag and the generator.
      - A point marked `heavy` runs only in the long sweep.
      - The generator fills a `CaseOut`: the `UvTestMesh`, the coordinate types this point
        applies to (it may narrow the case's, never widen them), the frame for Lattice
        builds, and the expectations.
      - `all_cases()`, `find_case(id)`, `enumerate(Sweep)` (each case × point × seed),
        `generate(run, out)`, `label(run)` and `mesh_hash(mesh)`.
      - Seeded cases run with seeds 1 and 2.
    - **Statuses:** every case of §7.2 is generated, so none is `Deferred`. Two are
      `Partial`:
      - **C4:** the meshes for automatic charting (W15). The massing model is a voxel union
        (a block with a tower), not `tests/gen/buildings.h`, whose rooms emit to
        `topo::Builder` and not to a `UvTestMesh`.
      - **C6:** the starting mesh only. The unwrap needs a solver (W10) and the write path
        (W17), and the edits are a test procedure rather than a mesh.
    - **No `expect` entry in the registry,** although §7.1 asked for one. §8.3 puts phase
      2's table in `tests/gen/uv_cases/expect.h`, so W8 keys that table by case id and the
      registry stays as it is.
    - **What a case expects, and the W5 test checks in every type the point applies to:**
      - the builder accepts the mesh (`CaseOut::builds`; true for every case, as §7.1
        says);
      - the faces with no T(f) are exactly the case's NoTess faces, each with its
        `TessStatus`, and every other face is `Ok`;
      - per `ChartExpect` (a layout, a mode and the options): the chart count, the excluded
        faces (exactly, with their codes), forced seams, UV issues, and the class, χ, b, g
        and pin counts of the charts named by a polygon in them, or of every chart.
        `check_chart_set`'s invariants run on chart sets of up to 20 000 triangles, because
        that check is quadratic in a chart's size;
      - `nondelaunay`, the interior T(f) edges that fail the 3-D Delaunay test, for F3;
      - generating again gives the same bytes, and each case's hash over its default sweep
        equals a golden. Generators are single-threaded, so there is no thread count to
        vary.
    - **Coordinate types:** §7.1 asked for every case in double and a marked subset in
      Lattice. Almost every case builds in double, float and Lattice. The generators put
      thin features at the origin, so a float holds 10⁻¹² there as well as a double does.
      A point narrows its types where:
      - a feature is below the lattice quantum: G1, G3 and G4 under 10⁻², G2 under 10⁻³,
        D2 under 10⁻²;
      - a float can't hold the positions: N1 at 2²⁰ and 2²⁴, D2 under 10⁻²;
      - only a double holds them exactly: G6;
      - no lattice range is wide enough: N3 spans 2⁻²⁰ to 2¹⁰.

      N1 builds in Lattice with the frame's origin at the translation, and N2 with the
      quantum scaled with the chart (2⁻¹³⁺ᵏ).
    - **Blender:** n/a as P4 lists it (N1–N3, G3, G4; the face-with-holes variants of T3
      and T8; F6), and also for T12 (no `Virtual` or `Aperture` faces), F2 and C5 (Blender
      triangulates crossing loops its own way, while the case is D2's exclusion) and C6
      (the edits run in our editor).
    - **How the catalogue was read:**
      - **G1 and G4** are one family. G1 is the asymmetric near-collinear triangle,
        parameterised by its apex height; G4 is the symmetric cap, parameterised by its
        angle, with h = (L/2) tan(ε/2) through detmath.
      - **G2** is a ring of eight cells broken by a gap d, so two pairs of vertices are d
        apart and share no edge.
      - **N4's tile t** is UDIM 1001 + t, so tile 99 is (9, 9), UDIM 1100.
      - **T2** sweeps 0, 1 and 2 seam loops: a handle, an annulus, a disk.
      - **T3** has both forms: cells left out of a grid, and one face with h hole loops.
        P4 lists T3 as n/a only because of the second.
      - **T11's wall** has three faces on each of its four edges, so they are forced seams
        and the wall is a chart of its own. Charts per side remain OI-UV-7.
      - **F2** has six forms: a pentagram; a loop touching itself (a vertex on one of its
        own edges); a hole touching the outer loop; a hole crossing it; two holes crossing;
        two vertices of one loop at the same point.
        - All six end as `NotProjectable`. No other reason can occur in a built case: the
          builder refuses `HoleOrientation`, `NoAxis` and `BadLoops` faces (W1's note), and
          a projected face always has its CDT.
      - **F3** uses rhombi with sides (1, ±q) on the plane z = a x. Projecting along z
        shortens x by √(1 + a²), and q lies between 1 and that factor. So T(f) takes the
        projection's Delaunay diagonal, which fails the 3-D test on every quad. A
        parameter moves the plane's normal to each axis. Every value is dyadic, so the
        plane is exact in every type.
      - **S3 "without the apex"** is a frustum cut along a ruling.
      - **D6's cusp** is z = h√ρ about a pole, with rings down to ρ = 2⁻⁸.
      - **The K cases' packing settings** (density, page size, resolution, padding) are
        parameters for W16 to read. The meshes don't depend on them.
      - **C3** is a torus with a patch cut out (genus 1, one boundary), and a genus-2 voxel
        slab with and without a seam around one hole's rim.
      - **Z1's sphere** has radius 64 m, so the cells by its poles stay above the lattice
        quantum at 10⁶ triangles.
    - **Measured (clang-cl Release):**
      - The default sweep is 200 runs and 569 builds, in 1.4 s.
      - The long sweep is 8 runs and 24 builds (D5 at 1000 turns, Z1 at 10⁵ and 10⁶,
        Z2 at 10⁵), in 20 s.
      - For §4.9's inline sizes (W3a's open item), the test prints two distributions over
        the default sweep. They count the `UvTestMesh`, not T(f).
        - Corners per polygon: p50 3, p90 4, p99 8, max 1000 (F5).
        - Corners per position, the fan at a vertex: p50 4, p90 6, p99 8, max 10 000 (G5's
          centre).
    - **Not built:** the optional dumps through `UBERTOPO_UV_DEBUG_DIR`. Most cases carry
      no UVs, so there is nothing to draw before W6's planar baseline.
    - **Open questions for the owner:**
      - Is a voxel massing model good enough for C4, or should `buildings.h` learn to emit
        to a `UvTestMesh`?
      - Should Lattice cases use a finer quantum, so that G1–G4 reach 10⁻¹²? With the
        default frame they stop at 10⁻² (10⁻³ for G2).
- **W6 `uvlab` and the baselines:**
  - The runner.
  - Baseline "methods" that need no solver:
    - `reference`, the input UVs, measured per island;
    - `planar`, a projection along each seam chart's area-weighted normal.
  - **Phase 1 ends** with a report of every case under both baselines.
  - **Built 2026-12-03 on branch `uv-w6`.** How to run it is in `docs/uvlab.md`.
    - **Code:**
      - `uv/param/method.h`, `.cc`: the method interface (`Method`, `MethodTraits`,
        `MethodInput`, `MethodOutput`, `run_method`).
      - `uv/param/baseline.h`, `.cc`: `reference` and `planar`.
      - `uv/debug/deflate.h`, `.cc`: compressed PNGs (fixed Huffman), since litestl's
        writer stores deflate blocks uncompressed.
      - `tests/uvlab/`: the runner, as the library `ut_uvlab_lib` and the executable
        `ut_uvlab`. It is a directory rather than §6.4's single `tests/uvlab.cc`.
      - `tests/support/json.h`: a small JSON reader and writer.
      - `tests/support/blend_mesh.h`: the OI-UV-1 reader.
      - `tools/uv/blend_convert.mjs`: converts the corpus with blendex.
    - **Tests:** `test_uvlab_methods`, `test_uvlab_output` (byte-identical reruns, PNGs
      decoded), `test_uv_json`, `test_blend_mesh` (skipped without
      `UBERTOPO_BLEND_DIR`), and a stacked-charts case in `test_uv_overlap`.
    - **Changed in W3's overlap test.** `OverlapOptions::max_hits_per_chunk` (8192)
      bounds the hits. A layout that stacks thousands of quads on one tile (Ace's
      `ArmSymbolMap`) made the hits grow quadratically and ran out of memory. When the cap
      is reached:
      - `OverlapReport::truncated_chunks` and `LayoutMetrics::overlap_truncated` are
        set;
      - the counts are lower bounds;
      - containment isn't tested.

      `LayoutMetrics` also gained `segment_hits`.
    - **The phase-1 report.** Every generated case, default sweep, double, both
      baselines: 200 rows and 400 runs in 29 s, with no errors.
      - `reference`: 176 of the 200 runs are "no input", because most generated cases
        carry no UVs.
        - P: 4 runs flip and 5 overlap, as the cases intend. P4 is mirrored (32 of 32
          triangles flipped), P1/P3/P6 carry folded or conflicting UVs, and P7 has unset
          corners (4 of 5 charts refused). Since the mirrored-chart decision below, P4
          has 0 flips and 1 mirrored chart, and is no longer marked red.
        - K7 stacks its input on a line (overlaps).
      - `planar`:
        - **Exact** on every S1, F1 and P2 run: angle and area p95 are 0 to 10⁻⁷, L2
          stretch is 1.
        - **Refuses** 19 runs whose seam chart is closed or balanced ("area-weighted
          normal vanishes"): T1 (2), T2 (3), T7 (2), S2 (2), C2, C3 (2), C4 (5), Z1 (2).
        - **Folds** where a chart turns away from its normal: D2 flips 50–70 %, C2 and C3
          about half, T6.
        - **Self-overlaps** without flips on S3 (a cut frustum) and D5 (the coil: 168 790
          touching pairs at 100 turns).
        - **G2** (slivers of 10⁻⁸ to 10⁻¹²) touches itself: the sliver collapses in
          float.
    - **The .blend report:** 7 meshes, 12 layouts, all three coordinate types, 72 runs in
      12 s, with no errors.
      - `reference` is injective on Nami's `UVTex` and HHHead.
      - Toon's `UVMap` has two islands mirrored as a whole (2095 of 5422 triangles
        flipped). Since the mirrored-chart decision below: 4 mirrored charts and 44 flipped
        triangles (46 in Lattice).
      - Toon's `ContourUVS`/`TintUVS` and Ace's `ArmSymbolMap` stack thousands of
        islands on a few tiles (truncated overlap counts).
      - `planar` flips on every mesh, as expected for curved charts.
    - **Not built:**
      - 3-D views and the Blender export (W7);
      - the expected column (W8);
      - packing, so planar's charts all sit at the origin (W16).
    - **Decided by the owner (2026-12-03):**
      - **Mirrored islands are counted on their own, not as flips.**
        - A chart is *mirrored* when its UV orientation is reversed as a whole, which is
          usually a deliberate choice.
        - A triangle counts as flipped only when its orientation disagrees with its
          chart's.
        - Mirrored charts are reported per layout as a separate count.
      - **The builder reports a face with two corners at one position as
        `DegenerateLoop`,** not as `InternalError` on the edge. The reader then stops
        dropping such faces itself.
      - **The overlap cap stays at 8192 hits per chunk** for now.
    - **Built 2026-12-03 on branch `uv-w6-fixes`** (the two decisions above):
      - **Mirrored charts** (`uv/metrics/metrics.h`):
        - **The rule** (`mirrored_rule`): S is the sum of the signed A_uv of the chart's
          judge triangles with set UVs, and A the sum of their |A_uv|. The chart is
          mirrored when S < −2⁻²⁰ A (`kMirrorMargin`).
        - S is the area the chart's boundary winds, because interior edges cancel. A few
          folds don't change its sign, so a chart is mirrored only when more of its UV
          area runs reversed than forward.
        - The margin only absorbs rounding. A chart with |S| ≤ 2⁻²⁰ A (folded about half
          over itself), or with A = 0, isn't mirrored, and its reversed triangles count as
          flipped.
        - Both sums are fixed-chunk sums in triangle order, so the answer doesn't depend
          on the thread count.
        - `Flipped` now means "against the chart": A_uv < 0 in a chart that isn't
          mirrored, A_uv > 0 in one that is. `measure_triangle` still flags A_uv < 0, as
          the triangle on its own. `ZeroUv` is unchanged.
        - In a mirrored chart the metric values take σ₂ with the chart's sign, so `Arap`
          doesn't charge the reflection. `TriMetrics::sigma2` and `area_uv` stay raw.
        - Injectivity is unchanged in form (no flips, nothing zero or unset, no crossing
          or touching boundary), so a mirrored chart without folds is injective.
        - Reported as `ChartMetrics::mirrored` and `area_uv_signed`, and
          `LayoutMetrics::charts_mirrored`. `mirrored_charts(cs, uv, out)` applies the same
          rule to the same sums without a `MetricsReport`. `find_overlaps` never looked at
          orientation, so it is unchanged.
        - **Rendering:** a mirrored chart's triangles are magenta only where they are
          flipped against it. The Charts and Flags views outline its boundary loops in
          solid teal (0, 160, 160), drawn right after the boundaries (overlay
          `Overlays::mirrored`, on by default). No other overlay uses teal. The outline
          is solid because dashes read as a cut. The Checker view's magenta follows the
          same rule, from the metrics if given, else from `mirrored_charts`.
        - **Goldens:** no existing golden changed, because neither fixture has a mirrored
          chart. A third fixture, "mirrored" ("warped" with u negated), adds 15 goldens
          for every view.
        - **uvlab:** the console line, `index.html` (the flipped cell and a summary
          column), `report.html` (status line, a chart column, the legend) and both JSON
          files report mirrored charts.
        - **Tests:**
          - `test_uv_metrics`: the reflection is mirrored, with 0 flips, and injective;
            a few flips inside a positive chart count; the same chart mirrored is
            mirrored, and the same triangles count as flipped; two triangles whose signed
            areas cancel exactly make a chart that isn't mirrored.
          - `test_uv_metrics_probe`: the noisy grid mirrored, the same at 1, 2, 3, 8 and
            16 bands. Mirror symmetry: u → −u flips every chart's `mirrored` flag and
            leaves every flag and value the same, bit for bit.
          - `test_uv_debug_views`: the outline, magenta only for flips, and the same
            Charts and Checker images with and without metrics.
        - **W5:** `test_uv_cases` builds and charts but measures nothing, so no case
          expectation encoded the old meaning. In uvlab's default sweep, P4 is now
          "mirrored 1" with no flips. P7 is unchanged. No other generated run has a
          mirrored chart: `planar` can't make one, because its projected signed area is
          the length of the chart's area vector.
      - **`DegenerateLoop` for coincident corners** (`topo/builder.*`):
        - **The trigger:** two consecutive corners of a loop at one position: distinct
          vertices whose coordinates are exactly equal (`lex_compare` = 0), so the edge
          between them has zero length. It is checked after the combinatorial checks
          and before `classify_face`, and reported as `DegenerateLoop`, keyed by the face
          (each face that uses such an edge).
        - Equal positions that aren't consecutive (W5's F2 kind 5) are still accepted,
          and FaceTess refuses them (`NotProjectable`). The builder has no tolerance, so
          close positions (W5's G2) build as before. Under `weld_equal_positions` such
          vertices weld, and the loop is a `RepeatedVertexInLoop`, as before.
        - `build_code_keys_face(c)` says which codes key a face.
        - The editor's `classify_face` is unchanged.
        - The .blend reader no longer drops faces with coincident corners
          (`ReadReport::coincident_faces` is gone). `build_blend_complex` drops only on
          face-keyed codes, and any other error ends the build, so an edge row is never
          read as a polygon index.
        - **Nami:** before, the reader dropped 8 faces and the builder 4 (`NotProjectable`).
          Now the reader drops none and the builder 12 (8 `DegenerateLoop`, 4
          `NotProjectable`). The same 34 faces are built, in double and float. MakeHuman
          (2) and Toon (4) move from the reader to `DegenerateLoop` the same way.

Phase 2:

- **W7 Blender comparison runs:** the Blender script (`tools/uv/blender_compare.py`),
  the stored data, and the `blender-*` import into `uvlab`.
  - The script runs in headless Blender (`blender --background --python`), not through
    the interactive MCP connection. That way one command regenerates the stored data,
    and Blender needn't be open.
  - **Built 2026-12-03 on branch `uv-w7`.** How to regenerate is in `docs/uvlab.md`.
    - **Code:**
      - `tests/uvlab/blender.h`, `.cc`: the export (`ut_uvlab --export-blender=DIR`),
        the results reader, and the methods `blender-abf`, `blender-conformal` and
        `blender-minstretch`. The formats are in the header.
      - `tools/uv/blender_compare.py`: the script, run in headless Blender.
      - `tools/uv/blender_compare.mjs`: one command for export, Blender and results.
      - uvlab: `RunInput::layout`, so a Blender run reads its imported layout; the case
        loader is shared with the export.
    - **How the import works.** Each layout L gains a layout `L@blender-abf` (and so on)
      with Blender's per-corner UVs and L's pins and seams, before the mesh is built. The
      method then reads it like `reference`: per island, bit for bit, packed. Corners
      need no map: polygon p is Blender's polygon p, and Blender's loop i is our corner
      i.
    - **Settings,** fixed for every case and stored with the results: Blender 5.3's
      defaults (`fill_holes=False`, `margin=0.001` scaled, `no_flip=False`,
      `iterations=10`, no weights, re-packed), except `correct_aspect=False`. Pins are
      set per corner through `MeshUVLoopLayer.pin_ensure()`; each method starts from the
      input UVs.
    - **Stored data:** `source/ubertopo/tests/data/uv/blender/`, 2.8 MB, Blender 5.3.0
      (02f0899d78e3). Of the 200 default-sweep points, 153 are ok, 41 n/a (P4) and 6
      skipped for size (over 16 384 corners: K1-p1, Z2-p1 ×2, G5-p3, Z1-p1, Z1-p5).
      Two runs give the same bytes. The .blend meshes' results are in
      `C:/dev/uv-blend-meshes/blender/`, local only (OI-UV-1).
    - **Checks.** Every exported mesh's input UVs read back from Blender bit for bit.
      Blender changed no topology, and `Mesh.validate()` would change none of the meshes.
    - **Tests:** `test_uvlab_blender` (the import round trip, bit for bit; the stored
      data against the sweep, including the pins' corner order; no data). It doesn't
      need Blender.
    - **The comparison** (generated cases, double; "flips" and "overlaps" count runs;
      the angle and area columns are the median and max over measured runs of the
      area-weighted p95):

      | Group | Method | Measured / not | Flips | Overlaps | Angle p95 | Area p95 |
      |---|---|---|---|---|---|---|
      | S | planar | 17 / 2 refused | 0 | 2 | 0 / 1.18 | 0 / 2.5e-7 |
      | S | blender-abf | 19 / 0 | 0 | 0 | 8.8e-7 / 2.7e-6 | 1.4e-6 / 6 |
      | S | blender-conformal | 19 / 0 | 0 | 0 | 9.7e-7 / 2.7e-6 | 1.6e-6 / 6 |
      | S | blender-minstretch | 19 / 0 | 0 | 0 | 0.0019 / 4.15 | 0.0016 / 8.35 |
      | D | planar | 20 / 0 | 4 | 2 | 1.9 / 9 | 0.86 / 3.96 |
      | D | blender-abf | 20 / 0 | 6 | 2 | 0.34 / 9.4 | 0.85 / 6.43 |
      | D | blender-conformal | 20 / 0 | 8 | 2 | 0.36 / 9.73 | 1.04 / 6.43 |
      | D | blender-minstretch | 20 / 0 | 3 | 0 | 2.06 / 12.8 | 0.63 / 4.4 |
      | G | blender-abf / conformal / minstretch | 18 / 15 | 0 / 2 / 0 | 3 / 3 / 0 | 1.6e-6, 1.6e-6, 0.038 (median) | |
      | T | blender-abf / conformal / minstretch | 25 / 5 | 4 / 6 / 4 | 5 / 5 / 2 | 6.7e-7, 5.8e-7, 0.0015 (median) | |
      | F | blender-abf / conformal / minstretch | 21 / 8 | 3 / 3 / 4 | 1 / 1 / 1 | 9.8e-7, 1.1e-6, 0.0013 (median) | |
      | P | blender-abf / conformal / minstretch | 14 / 0 | 1 / 1 / 4 | 4 / 5 / 5 | 4.4e-7, 6.9e-7, 0.048 (median) | |
      | C | blender-abf / conformal / minstretch | 15 / 3 | 4 / 4 / 3 | 2 / 2 / 0 | 8.6e-7, 1.0e-6, 1.5e-6 (median) | |
      | K | blender-abf / conformal / minstretch | 14 / 1 | 0 | 0 | 1.2e-6, 1.1e-6, 0.013 (median) | |
      | Z | blender-abf / conformal / minstretch | 4 / 4 | 0 | 0 | 2.8e-6, 2.8e-6, 0.0024 (median) | |

      - **Developable (S):** Angle Based and Conformal are exact to float precision (angle
        p95 ≤ 2.7·10⁻⁶). The area p95 of 6 is S5's pinned chart, which keeps its pinned
        scale (metrics leave charts with two or more pins unnormalized), as `reference`
        does.
      - **Planar charts (S1, F1, P2):** Conformal is exact to float precision, except F1
        kind=2 n=32 (1.9·10⁻⁴).
      - **Minimum Stretch** at 10 iterations is not exact anywhere: about 10⁻³ on S1, and
        up to 4.5 on F1 kind=2 n=32. With pins it mirrors P2's chart (32 of 32 flipped)
        and leaves S5 k=2 at 4.1.
      - **Blender fails to solve** the closed charts without seams ("Unwrap failed to
        solve 1 of 1 island(s)"): T1, T2 seams=0, T7 base=1, C3 kind=2, C4 (5 points), for
        every method; and, with Minimum Stretch only, P1 kind=2 and P6 targets=4, whose
        pins it then moves. The islands keep their reset UVs, so they measure as
        degenerate.
      - **Pins:** Angle Based and Conformal keep every pin within an ulp; an island with
        one pin is translated onto it, which can round by an ulp (P7, S5).
      - The flips on mirrored P charts (P2, P4 with Minimum Stretch) will move to the
        mirrored-chart count once that lands.
    - **The .blend meshes** (7 meshes, 12 layouts; private report): Blender's Angle
      Based unwrap is within 0.02 % to 0.8 % (RMS over the island's diameter, after the
      best similarity) of the stored UVs on the main map of every mesh but Nami's
      46-face smoke test (2.8 %): HHHead 0.0002, Dragon 0.001, Suzuku and MakeHuman
      0.003, Ace 0.004, Toon 0.008. So the artists used
      Blender's unwrap (most likely Angle Based, which is closer than Conformal on
      HHHead and Dragon). Minimum Stretch is 0.02 to 0.06. The stacked layouts (Toon's
      `ContourUVS`/`TintUVS`, Ace's `ArmSymbolMap`) don't follow the mesh's seams, so
      Blender's islands there have nothing to do with the artist's.
    - **Not built:** a "no worse than Blender" expectation column (W8).
- **W8 Expectations:**
  - The table (§8.3), the budgets and the thresholds.
  - Owner review.
  - Plan v3, with phase 3 detailed and a fresh-context review of it.

Phase 3 (outline; v3 details it):

- **W9 litestl `solve/`:** patterns, gather assembly, fixed-chunk reductions, strategies,
  line search. Tests on synthetic problems with known minima.
- **W9a litestl `solve/ldlt.h`:**
  - simplicial LDLᵀ with AMD ordering;
  - Eigen as its oracle;
  - the cross-compiler determinism hash test (P1).
- **W10:** `TessOverlay` and in-face Lawson flips (§4.3), chart frames, triangle
  classes and policy, LSCM, Tutte. Flip tests: the overlay never writes the base, flips
  keep each face tiled (`tess_check.h`), and the loop-head permutation probe leaves the
  flipped triangles unchanged.
- **W11:** ABF++.
- **W12:** ARAP, Tutte+SD, the flip guard, the T(f) guard rows.
- **W13:** fallback chains, including charts of one face and of one triangle, and the
  report.
- **W14:** cuts (closed, handles, non-orientable) and the re-check.
- **W15:** automatic charting and feedback.
- **W16:** packing: texture (UDIM, groups), lightmap, multi-page, fast mode, pinned
  charts.
- **W17:** `Editor::set_attr_bulk` (P5), and the `unwrap` API end to end over
  `EditTess` (W1c).
- **W18:**
  - the owner's `.blend` test meshes, through the OI-UV-1 reader;
  - benchmarks;
  - a mutation run;
  - a design doc (`docs/design/uv.md`) and a DEC entry.

## 10. Risks

- **One shared tessellation cache (OI-UV-5)** puts the editor, FaceBvh, Spatial, the
  renderer and UV on one structure. A bug in it would show up in all of them at once.
  Mitigations:
  - W1c's byte-identical `same_as` against today's FaceBvh;
  - the editor and Spatial random suites;
  - entries compared before being reported changed.

  Without W1b's `PoolStore::ref_version()`, every curve edit would rebuild the whole
  cache and make every renderer re-upload everything.

- **Our own LDLᵀ (W9a)** is new numeric code on the output path. Mitigations:
  - Eigen as its oracle;
  - SPD reduced systems (§4.5);
  - regularization for ABF++'s reduced matrix.
- **ABF++ on thin input.** The wheel constraint needs sines of near-zero angles. The
  policy clamps them (§4.6). G3 and G4 sweep exactly this.
- **Automatic charting quality** is open-ended. The acceptance bar is set in phase 2 on C4,
  not by matching xatlas.
- **Size of the work.** This is about as large as P4a. Phase 3 may need to be split into
  separate plans: solver and methods, charting, packing.
- **Storing UVs as `float2`** limits precision at high UDIM tiles (N4). Storage stays
  `float2` (P2). N4 measures the limit, and the packer's documentation states it, for
  example as the largest tile index and resolution at which a texel still spans enough
  float ulps.
- **Bit-identical floats across platforms (P1)** is a stronger promise than the core
  makes elsewhere, and it may cost speed.
  - `Relaxed` mode is the escape hatch for performance.
  - If CI finds a difference in `Strict` that can't be removed, `Strict` is narrowed to
    thread-count independence plus identical decisions (charts, cuts, fallback steps).

## 11. Open issues

- **OI-UV-1** The owner's `.blend` reader is **blendex** (C:/dev/blender-extractor; the
  `blendex` session answered on 2026-12-03).
  - **Import route:** convert once with `blendex export mesh FILE [MESH...] --buffer
    PATH` (JSON plus a binary buffer; schema in that repo's docs/data-model.md). A small
    JSON reader in `tests/support` fills `UvTestMesh`. Linking `bx_core` would mean one
    litestl for both repos, so the plan doesn't link it.
  - **How the fields map:**
    - `position` is mesh-local float3. World space needs the object's `matrix_world`,
      from `export object`.
    - `corner_verts` and `face_offsets` map to `corner_vert` and `loop_start`.
    - Each polygon is one loop.
    - `material_index` gives the material.
    - Each UV map becomes a layout, with its name kept as-is. Pins come from
      `.pn.<map>`, the pre-3.5 per-UV flag.
    - Seams come from `uv_seam`. Blender stores them once per mesh, so every layout
      gets the same seams. Seams on loose edges are dropped.
    - The converter checks for repeated vertices and non-finite UVs, since Blender
      doesn't validate meshes on load.
  - **Corpus:** C:/blender/characters (102 files, 33 with pins).
    - It includes a 46-face smoke test (two layouts, pins) and meshes of 600–18 000
      faces with seams, pins, several layouts, n-gons up to 40 sides, thin triangles,
      closed genus-0 parts, several components and non-manifold edges.
    - Most are half-bodies under a Mirror modifier, so they have an open boundary on
      the mirror plane.
    - No closed part of genus ≥ 1 exists in the corpus, so high-genus cases come from
      the generators.
  - **The files are private, and UberTopo is a public repo.** The owner decided
    (2026-12-03) to keep converted meshes local only for now:
    - Tests read them from a local directory named by an environment variable.
    - They skip, and say so, when the variable isn't set, so CI runs only the generated
      cases.
    - Nothing converted from the corpus is committed.
- **OI-UV-2** Whether to expose UV generation through litestl bindings (TypeScript) in
  this plan or later.
- **OI-UV-3** Curved edges and surfaced faces (deferred by the owner). Notes:
  - UVs for flattening points would need storage by edge parameter, as a UV curve, because
    their ids aren't persistent;
  - the surface's own parameter is the natural map for heightfield and `road3` faces.
- **OI-UV-4** Intrinsic flips across face boundaries. They improve the cotangent weights
  more than flips within a face, but each triangle would no longer belong to one face.
- **OI-UV-5 (decided by the owner, 2026-12-02)** Should `TessCache` replace the T(f)
  copies in `FrozenCaches`, `FaceGrid`, `FaceBvh` and the dcc Spatial, so there is one
  copy?
  - **Decision:** yes in `dcc/`: the block owns one cache and is its only updater, and
    `complex_spatial.h` and the render source read const copies. This is forge-planner's
    recommendation, which the owner accepted in that session and confirmed here; coredcc's
    strategy §8 "Render geometry" records it too. `FaceBvh` also reads the shared cache.
    `FrozenCaches` and `FaceGrid` keep their own copies. Work: W1b, W1c (§4.3).
  - Consumer feedback that led to it (§13):
    - forge-planner (owner of coredcc's A3 render geometry): yes, at least in `dcc/`. The
      block implements the capability, so the block owns the one instance, and
      `complex_spatial.h` and the render source read it. Otherwise each re-triangulates.
    - Spatial would share it only with W1b's `refresh(k)` and per-edge flattening;
      otherwise it keeps its own keyed copy.
    - forgedcc's C2 renderer prefers one copy. It is temporary, until A3/B3 render
      geometry, so it shouldn't shape the cache.
    - coredcc reads only `FaceBvh` trees' bounds. Whatever happens to the triangle copy,
      `FaceBvh` must keep per-tree bounds (empty = min above max), the tree count, and a
      cheap way to tell which trees' bounds changed.
- **OI-UV-6** Are per-chart texel-density weights (importance) wanted, and what drives
  them?
- **OI-UV-7** Charts per face side, for lightmaps of two-sided walls: a side-domain
  layout, or corners keyed by (coedge, side).
- **OI-UV-8** A true peak-memory counter in litestl's allocator.
- **OI-UV-9** CSG copies no coedge columns (`csg/attributes.cc`), so UV layouts don't
  survive a Boolean. Fix in phase 3: carry coedge columns through CSG with the layouts'
  propagation rules.

## 12. Review (fresh context, 2026-12-02, of v1)

A fresh-context agent reviewed v1 against the code. It made 18 findings, of which 4 were
blocking. All were accepted. The changes in v2:

| # | Finding | Change in v2 |
|---|---|---|
| 1 | Time budgets made output depend on machine speed, against P1 | Budgets count iterations and evaluations. Time is reported only (P1, §4.5). |
| 2 | Flips: consumers re-triangulate, so a map valid on flipped diagonals can flip on T(f). Flips change projected faces' surfaces and can cycle there. | Flips only in planar faces and only for the solver's operator. Guard rows, acceptance and metrics on T(f). The flip test is cot α + cot β < 0 (P3, §4.3). |
| 3 | Phase 1 metrics needed charts and islands, which were phase 3 work. The `blender-*` baselines depended on phase 2. | New W3a (seam charts, orientation, UV vertices, islands). Blender import moved to W7. |
| 4 | G1, G7 and F2 can't be built: the builder is all-or-nothing and rejects degenerate and non-projectable faces. T(f) has no degenerate triangles. | G1 and G2 restated as near-degenerate sweeps. G7 removed. F2 rebuilt as a planar face with crossing loops. The triangle class is "near-degenerate". |
| 5 | Forcing seams at inconsistently wound edges made the non-orientable class unreachable and broke charts with arbitrary fronts | Orientation by breadth-first search with a per-face sign. Cut only when the chart isn't orientable. New case T7. |
| 6 | A per-translation-unit `EIGEN_DONT_VECTORIZE` violates the one-definition rule. `-ffp-contract=off` is already global. LDLᵀ without pivoting fails on indefinite KKT systems. | Our own LDLᵀ (W9a), with Eigen as oracle. Linear equalities eliminated. ABF++ reduced matrix regularized. |
| 7 | Reductions, `hypot` and `log2` were unaddressed. Bit-identical floats are stronger than design 04 promises. | Fixed-chunk reductions, `detmath` and `sqrt` forms. The stronger promise is stated in P1 and in §10. |
| 8 | σ₂ = Q − R cancels when σ₂ ≪ σ₁ | σ₂ = det J / σ₁, with the sign of the area exact |
| 9 | Sander's stretch was inverted | Formulas fixed here and in the research note |
| 10 | No registry holds per-column mix rules. Pins need an explicit rule. Layout names could collide. DEC-012 needed an answer. | `propagation_rules(L)`, the name rules, and `AttrFamily` (P7) |
| 11 | Writing UVs outside the editor invalidates its indices and isn't undoable | P5: a journaled bulk write that re-stamps, or a documented direct write |
| 12 | Materials live on FaceSide. Two-sided walls need a chart per side for lightmaps. | P6, OI-UV-7, case T11 |
| 13 | "The chain always ends in a valid map" was false (Tutte collapse, cap weights, pins, holes, degenerate flips) | Fallback steps 4 and 5 (one face, one triangle). Acceptance counts near-degenerate flips separately. Pin handling stated per recipe. |
| 14 | Scope: `Virtual` and `Aperture` faces, coordinate types, the corner-to-coedge argument, `FrozenCaches` | §4.4 scope, §4.1 coordinate types, §4.3 argument, OI-UV-5 |
| 15 | Rotations and translations change planarity. Ties by index break permutation invariance. | Exact transforms only. Ties by persistent ID. |
| 16 | The Blender oracle doesn't fit float32-sensitive cases, faces with holes, or its own n-gon triangulation | P4: n/a marks, comparison per island |
| 17 | Missing cases | T7, T11, T12, P7, P8, C6, the `Lattice` subset, F2 rebuilt |
| 18 | Minor: Z1 against the 10 s budget; N4 mislabelled; undefined seam ratio and normalization; no peak-memory probe; undefined `NotInLayout`; conservative packing coverage; Tutte "exact"; `acos` form; re-check after splits | All fixed in the sections concerned. OI-UV-8 added. |

## 13. Consumer feedback on `TessCache` (2026-12-02)

The session ubertopo-ee asked the ubertopo, coredcc and forgedcc sessions what they need
from T(f) and its caches. Replies so far are from coredcc-f4, coredcc-2, coredcc-76,
ubertopo-1, forgedcc-1 and forgedcc-2b. Still awaited: ubertopo-37, ubertopo-94,
ubertopo-2, coredcc-3 and coredcc-a3.

| From | What it reads today | What it asked for | Plan change |
|---|---|---|---|
| ubertopo-1 (dcc Spatial) | Its own T(f) copy per face (`tess_pts`, `tess_box`), with per-face and per-edge keys | Finding changed faces without an editor; flattening shared or keyed per edge; dropping everything on `k.geom.version()` and `.g.skeleton_tol`; `NoTess` apart from "never built"; a per-face box | §4.3 `Unbuilt`, W1b `refresh(k)` and per-edge flattening, box, OI-UV-5 |
| forgedcc-1, forgedcc-2b (C2 renderer) | `FaceTess::build` for every face on the JS thread, at each `Complex::version()` change | The faces changed since a stamp; `tri_off` in face order; corner positions from the cache; a face normal; `NoTess` and `Curved` visible, with a reason if possible; a note that copies must be made on the owning thread | §4.3 positions, `tri_off`, `NoTess` reasons, coarse stand-in flag, copy rule; `update` returns rows; W1b `changed_since` and normal |
| coredcc-2 | Nothing; plans for the C2 renderer | Status that says whether triangles are usable as a stand-in; a null corner-to-coedge map for curved faces | §4.3 |
| forge-planner (coredcc A3) | Nothing yet; A3 has no plan | Per-face corner offsets; `changed_since` for many readers, with new and deleted faces and an explicit "all"; one updater for a shared cache; attributes kept out of `tess_stamps`; room for B3 entries; confirmation that the render mesh is T(f) and that copies are safe | §4.3 `corner_off`, `changed_since`, one updater, stamps, B3 room, storage; OI-UV-5 |
| coredcc-f4, coredcc-76 | Nothing; plans to read `FaceBvh` tree bounds through `AnyBvh` | Per-tree bounds, the tree count, and a cheap per-tree "bounds changed" signal kept whatever happens to `bvh_stamps` | OI-UV-5 |

## 14. Review (fresh context, 2026-12-02, of §4.3, §4.4a and W1–W1c)

A fresh-context agent reviewed the parts changed after §12, against the code. It made 18
findings: 1 blocking, 11 important, 6 minor. All were accepted.

| # | Finding | Change |
|---|---|---|
| 1 | Blocking: prefix offsets in face-row order shift every later face when one face changes, defeating per-face updates and page sharing | Entries addressed through a per-face table; no stored global offsets; `numbering()` on demand (§4.3) |
| 2 | Surfaced faces with straight edges have interior points with no coedge, and can be planar-flagged yet non-coplanar | Statuses defined from data; NONE for interior points; `Ok` gates UV and flips |
| 3 | `FaceTess` returns only a bool, and the stated `NoTess` reasons didn't match the code | `TessStatus` in `FaceTess` (W1); reasons corrected |
| 4 | Spatial's key omits coedge rows, so a re-made face could keep a stale coedge map | Coedge rows in `refresh`'s key; W1b test |
| 5 | Editor row marks are coarse, so attribute writes and undo would report unchanged faces | Entries compared before reporting; `update` returns only changed rows |
| 6 | "All after undo, CSG, bulk build" was wrong for both `refresh` and the editor | "All" defined as after any full rebuild or drop; test rewritten |
| 7 | Dropping on `geom.version()` makes every curve edit a full rebuild | `PoolStore::ref_version()` (litestl PR #28) is a W1b prerequisite; risk added |
| 8 | The dcc block would hold two caches (`EditTess` and a `refresh` cache) | dcc's cache is the editor's `EditTess`; `refresh` only without an editor |
| 9 | FaceBvh's bad box and Spatial's fallback need positions and loop offsets the entry lacked | Positions stored for `NoTess`; `loop_off`/`loop_end` added |
| 10 | The per-tree "bounds changed" signal doesn't exist | W1c builds it |
| 11 | Render entries in place of T(f) would break FaceBvh, Spatial and UV | A separate render layer; T(f) readers always read T(f) |
| 12 | The thread rules for a shared dcc cache were unspecified | One owning thread runs updates and takes copies; named for the editor and dcc |
| 13 | Flips: ε undefined and absolute, convexity inexact, order unstated, ties by corner index | Relative ε, exact `orient2d`, a keyed queue, ties by persistent ID |
| 14 | §4.4a numbering contradicted parallel CSR; directed boundary counting broke on seams and non-orientable charts; island equality undefined | Numbering per chart; undirected boundary edges; bitwise equality with ±0 and NaN rules |
| 15 | Scope didn't exclude non-`Ok` faces | Added to §4.4's scope list |
| 16 | W1c lacked `EditTess`'s hooks, the flush order, the no-cache overload and `given_above` | Listed in §4.3 and W1c; the overlay and flips moved to W10 |
| 17 | The overlay could tear on base updates, and per-face arrays made copies O(F) | The overlay holds a const copy; the per-face arrays are paged too |
| 18 | An eager cache loses Spatial's lazy T(f) | Stated; W1b measures the first fill |

The review found these sound: the RcBuffer copy-on-write rule, `tess_stamps`' coverage,
the builder's and CDT's rejection of repeated vertices, and §4.4a's union-find over
corners for seams, slits, bow-ties and mixed fronts.
