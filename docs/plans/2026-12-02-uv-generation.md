# UV generation (plan v3)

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
  - **v3 (W8, 2026-12-03): revised after a fresh-context review (§16); the owner
    accepted every recommendation in §15 on 2026-12-03.** v3 adds the expectation table (`tests/gen/uv_cases/expect.h`),
    the budgets and thresholds (§8.3, `uv/param/defaults.h`), and phase 3's work items in
    detail, in their own file: [2026-12-03-uv-phase3.md](2026-12-03-uv-phase3.md). The
    work items' built notes moved verbatim to
    [2026-12-02-uv-generation-built.md](2026-12-02-uv-generation-built.md); phase 3's are in
    [2026-12-03-uv-phase3-built.md](2026-12-03-uv-phase3-built.md) (split in W20).
  - v2, after a fresh-context review of v1 (§12).
  - Phases 1 and 2 (§1.2) are built (W0–W7; W1b and W1c were built on 2026-12-04,
    before phase 3's W17) and drafted (W8). Phase 3 (the methods,
    charting and packing) is planned as architecture here (§4) and as work items in the
    phase 3 file. Phase 3's work items W8b–W19 are built and merged (2026-12-03 to
    2026-12-08); W20, the review of the documentation and the tests, is built (branch
    `uv-w20`).
    The design as built is [design/uv.md](../design/uv.md) (DEC-026).
  - **The owner decided P1–P7 on 2026-12-02** (§3).
  - §4.3, W1b and OI-UV-5 take in the T(f) consumers' feedback of 2026-12-02 (§13).
  - §4.3, §4.4a and W1–W1c were reviewed again by a fresh-context agent (§14).
  - **The owner decided OI-UV-5 on 2026-12-02:** one shared `TessCache` in `dcc/`, and
    `FaceBvh` reads it too.
  - **The owner revised OI-UV-5 on 2026-12-04:** the default is one cache, and a second
    copy needs a strong reason recorded here.
    - `FaceGrid` moves to the cache in W1c.
    - `FrozenCaches`' copy is deleted.
    - The cache type stays in `topo/`, and the editor owns the instance.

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
   against the phase 2 table. Its work items are in
   [2026-12-03-uv-phase3.md](2026-12-03-uv-phase3.md).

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
- **The overlay (D3, built in W10a):**
  - `TessOverlay` holds a const copy of a base cache, so the owner can update the base
    mid-solve without tearing the overlay's reads. Each face reads through to the base
    until it is written. Writing clones that one face's entry into overlay-owned storage.
  - Flipped faces live only in the overlay and never reach the base, so the render mesh
    of an `Ok` face is exactly T(f): the same triangles on every machine, and the
    triangles UV quality is judged on (P3). The report records which faces were cloned.
  - The solver assembles from the overlay. T(f) is what is judged (P3).
- **Flips (built in W10a):**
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
    W1c built it: `TreeletUpdate::moved` and `bounds_changed`, `BvhUpdate::bounds_changed`,
    and the editor's `face_bvh_bounds_version()`.
  - **One cache is the rule** (owner, 2026-12-04). A second copy needs a strong reason
    recorded here; none is recorded.
  - **`FaceGrid`** (faces spanning more than 64 cells) moves to the cache in W1c, as
    FaceBvh does.
    - It keeps its own structure (its cells and its per-triangle boxes) and reads the
      triangles by index from `EditTess`.
    - Its contact test recognises shared vertices by id, so W1c maps loop corners to
      vertices through the corner-to-coedge map.
    - Curved faces already re-read their triangles by index, so they need no change.
    - Filtered validation's per-pass triangulation (`validate_geom.cc`,
      `face_checks_and_tris`) reads the cache in the editor too.
  - **`FrozenCaches`' T(f) copy is deleted** (W1c).
    - `freeze()` rebuilt it on every call, for projected faces only, and no production
      code read it. Only `test_topo_freeze` and the journal's accounting touched it.
    - A frozen complex that needs T(f) later uses a `TessCache` through `refresh(k)`
      (W1b).
  - **Where the cache lives** (owner, 2026-12-04): the type is `topo/tess_cache.h`, and
    the editor owns the instance. Each editor's `EditTess` is its one cache and its only
    updater. dcc reaches it through the editor its block owns. A complex held without
    an editor uses `refresh(k)`.
- **Editor integration (W1c):** `EditTess` keeps a cache in step with the editor and is
  its only updater.
  - It copies every `EditBvh` hook: the `restore` marks, the three `rebuild_if_used`
    sites, `invalidate`/`check_index_stamp`, and Global marks.
  - It flushes before `EditBvh` and hands FaceBvh the rows whose entries changed.
  - `BvhUpdateOptions::given_above` existed so that FaceBvh didn't triangulate the given
    faces before it decided on a full build. With the cache doing the triangulation, that
    reason went: W1c removed the option. `full_above`, on the faces whose blocks
    changed, stays.
  - The marks name more faces than change: `set_position` also writes other columns
    of nearby edges and coedges. So `TessCache::update` keeps refresh's per-edge
    flattenings and a per-face key for each row it writes, and skips a row whose key
    is unchanged (W1c; see the built notes).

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
  - A round splits every piece that still fails, so r rounds make at most 2^r pieces.
    The rounds per chart are bounded by min(⌈log₂ faces⌉, 12) (W8). A piece that still
    fails takes the chain's step 4 (§4.6).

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
  - Translate the chart to a centre that moves with the chart under a translation (v3:
    its box midpoint rounded to a power-of-two grid; the mean, which W3a uses, rounds
    differently once the chart is translated, so N1 wouldn't be bit-identical). Scale it
    to mean edge length 1, by a power of two so the scaling is exact. The result is
    mapped back at the end.
  - Build each triangle's isometric 2-D frame from its 3-D edge lengths. Areas use
    Kahan's stable form of Heron's formula.
- **Triangle classes** (thresholds set in W8, `uv/param/defaults.h`; L1 ≥ L2 ≥ L3 are the
  3-D edge lengths, 2A twice the area, in the chart's scaled frame). They are tested in
  this order:
  - Near-degenerate: 2A ≤ 2⁻²⁰·L1², a height of at most 2⁻²⁰ of the longest edge. A
    triangle whose 2A rounds to 0 is always near-degenerate.
  - Thin: the smallest angle's sine, 2A/(L1·L2), is at most 2⁻⁶ (about 0.9°).
    - Cap: thin, and the middle angle's sine, 2A/(L1·L3), is at most 2⁻⁶ too. Two
      angles are small and one is near π.
    - Needle: any other thin triangle. One angle is small, opposite a short edge.
  - Good: every other triangle.

  v2 described a needle as "a short edge, two small angles". That is a cap's shape, not a
  needle's: a needle has one small angle. v3 corrects it.

  T(f) has no exactly degenerate triangles (its contract), but its triangles can be as
  thin as the face's corners make them. Rounding to world `double` can also collapse a
  `Lattice` triangle.
- **Per-triangle tailoring:** a policy table maps each class to term substitutions. It is
  part of the recipe, so tests can vary it. Examples:
  - **Near-degenerate triangles** lose their full-weight distortion terms, and a weak
    stand-in (weight 2⁻¹⁰ of the chart's mean term weight) keeps their vertices attached
    and finite. The stand-in depends on the recipe (v3, owner review in §15):
    - linear recipes (LSCM, Tutte, ABF++'s reconstruction): the triangle's own LSCM or
      Tutte term at that weight. A rest-length spring would make the stage nonlinear,
      and a zero-rest-length spring would pull an exact map off the isometry;
    - ABF++'s angle stage: the triangle's angle-error terms at that weight, with the true
      angles as targets, so the diagonal that ABF++'s elimination inverts stays
      positive;
    - nonlinear recipes (ARAP, Tutte+SD): a spring on each edge, rest length the 3-D
      length.

    They keep a flip guard row.
  - **Needles and caps** get a lower weight (2⁻⁴). In ABF, the weight of a corner's
    angle error, 1/α², uses max(α, ε) with ε = 2⁻⁶ rad, so near-zero angles don't
    dominate; the targets stay the true angles. (v3: v2 clamped the targets to
    [ε, π − 2ε], which would push error into good neighbours and make ABF++ inexact on
    planar charts with thin triangles; owner review in §15.) Mean-value weights at caps
    are clamped the same way.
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
  | **Tutte+SD** | LSCM's layout as the start when it is valid (no flipped triangle, no self-overlap), else Tutte onto a circle parameterized by boundary arc length; then symmetric-Dirichlet Newton under the flip guard (SLIM-like). A chart whose solve from LSCM's start doesn't converge is solved again from Tutte's. | Both starts ignore pins and are moved onto them by a similarity fit. The SD stage adds them as soft pin terms, kept back by the guard, so pins that would need a flip stay unmet and are reported. |

  - **Anchors** (no pins): the boundary pair with the largest 3-D distance, ties broken
    by persistent ID. Distances are compared exactly (squared, in exact arithmetic), so
    an axis permutation, which reorders the sums, can't change the pair. Afterwards the
    chart is rescaled so its UV area equals its 3-D area, and optionally rotated to its
    principal axes.
  - **Pin rules added in v3** (W10b–W12):
    - **Hard and soft pins.** A hard pin is a fixed variable. Soft pins (a UV vertex
      whose pins disagree, §4.2) count toward the rules below only if the chart has no
      two hard pins; then they are weighted least-squares terms, and with fewer than two
      distinct pins of either kind the chart is solved as unpinned (anchors) and
      translated onto its one pin.
    - **Reflection.** With three or more non-collinear hard pins, the best
      orientation-keeping and the best reflecting similarity are both fitted to them
      (Procrustes). If the reflecting fit's residual is smaller, the chart is solved
      with one UV axis negated and reported as mirrored (P4; owner review in §15).
    - **ARAP without hard pins** fixes one anchor vertex in the global step, so its
      Laplacian is nonsingular, and places the result as LSCM does.
    - **Unmet pins.** Hard pins are always met. A soft pin farther than 2⁻¹⁰ of the
      chart's UV diameter from its target is reported unmet (`PinsUnmet`).
  - **Tutte+SD's start (owner, 2026-12-05: "yes do the LSCM start for Tutte+SD").** W12
    built the stage from Tutte's circle, which a square chart needs many Newton steps to
    undo (21 on Z1's grid at 10⁵ faces; built log, "Tutte+SD performance"). The start is
    now LSCM's layout when it is valid, and Tutte's otherwise:
    - valid means no guard row flipped or of zero area (near-degenerate rows included)
      and a boundary that neither crosses nor touches itself, by acceptance's overlap
      test; a truncated test counts as overlapping. Tutte's start is globally bijective
      in exact arithmetic, and LSCM's without flips only locally, hence the overlap test;
    - Tutte's is used when LSCM fails, mirrors the chart, flips or overlaps;
    - LSCM's start ignores the pins, and both starts are moved onto the counted pins by
      the same similarity fit, so Tutte+SD still never mirrors;
    - a chart whose solve from LSCM's start doesn't converge is solved again from
      Tutte's (built log, "Tutte+SD LSCM start");
    - `ChartReport::start` says which start each chart's result came from.
- **Acceptance:**
  - every value is finite;
  - the strategy converged, or ended its iteration budget while still decreasing;
  - no non-degenerate T(f) triangle is flipped, checked on the stored `float2` values with
    exact `orient2d`;
  - no chart of zero UV area (W8: Blender collapses P1 kind=2's chart silently);
  - an overlap test that hit its cap counts as not injective;
  - a distortion bound, on by default in `unwrap`: area-weighted p95 of the angle
    distortion log₂(σ₁/σ₂) ≤ 2.0 and of |log₂(σ₁σ₂)| ≤ 2.5 (W8 after its review; owner
    review in §15).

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
    - its usual start, LSCM's layout, is only used when it has no flips and no
      self-overlap, but the stage can still create overlaps from either start;
    - the symmetric-Dirichlet stage can overlap free hole boundaries.
  - Every rejection is recorded in the report.
  - **The order against feedback (v3).** A chart rejected for a non-finite value, a
    flip, a failed or stalled solve, or zero area tries steps 2 and 3 first. A chart
    rejected only for the distortion bound or for overlapping itself goes straight to
    feedback (§4.4): LSCM and Tutte+SD rarely reduce distortion that ABF++ couldn't, and
    they can't remove a self-overlap that comes from the chart's shape. Feedback's pieces
    each run the chain again. A piece still failing after the last round takes step 4.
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
  - pack mode and its parameters, including `None` (v3), which leaves each chart where
    the solver put it, for tests that measure before packing;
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
  - **Inline sizes are chosen from measurements,** not guessed. W3a and W10a record the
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
    applied similarity, within the tolerance of §8.3 (2⁻³⁰ of the diameter, or bit for bit
    under power-of-two scales and representable translations). The probes keep each
    element's persistent ID when they renumber it: the test meshes derive IDs from
    indices, so a renumbering would otherwise change every tie-break (v3).
  - Faces in the probed cases are triangles, or the comparison is per face: an axis
    permutation can change a non-planar quad's T(f) diagonal (`docs/debugging.md`), and
    in-face flips don't change that (they apply to planar faces and to the solver's
    operator only).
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
| `Exact(tol)` | Distortion metrics within tol: max \|log₂ σ\| ≤ tol after normalization, over good triangles, before packing (§8.3) |
| `Bounded(metric ≤ v)` | Per method, e.g. "ABF++ angle p99 ≤ 0.05 on D1" |
| `Refuse(code)` | A specific status, with the faces or charts named |
| `Cut(n)` | The chart must be cut, into at most n pieces |
| `Fallback(step)` | The result must come from at most this fallback step (§4.6) |
| `Survive` | Finite output, no crash, within the iteration budget, and a sensible report. This is the floor for every case. |

### 8.3 Outputs (W8)

W8 drafted these on 2026-12-03 and revised them after a fresh-context review (§16). Every
number is provisional until the owner's review (§15).

#### The expectation table

- **Files:** `tests/gen/uv_cases/expect.h`, `expect.cc` (lookup, checks, names) and one
  table per group of cases (`expect_gn.cc`, `expect_t.cc`, `expect_f.cc`,
  `expect_sd.cc`, `expect_pc.cc`, `expect_kz.cc`), in `ut_uv_cases`.
- **An entry** names a case, the points of its sweep it covers, the method families it
  applies to (Tutte, LSCM, ABF++, ARAP, Tutte+SD, the `unwrap` pipeline, automatic
  charting, packing), one claim of §8.2, its evidence and a one-line reason. A case
  point can have several entries.
- **Evidence tags:**
  - Theory: analysis, cited in the reason;
  - Blender: W7's measurements, as context only. No entry says "match Blender"; "no
    worse than Blender" appears only where Blender's result is clearly acceptable
    (injective and low distortion), and its bound is Blender's value plus 25 %, rounded
    up to two digits (`kBlenderMargin`; §15). Every point such an entry covers has
    Blender data, solved by every method;
  - Baseline: the phase-1 baselines measured it;
  - Judgement: a choice for the owner's review (§15).
- **Exact, precisely:** max |log₂ σ| ≤ tol over the chart's **good** triangles (§4.6's
  classes), measured normalized (pinned charts too, so the claim is about shape), on the
  stored `float2` UVs before packing.
  - Thin triangles are left out of the bound, because they dominate a maximum: G1's
    sliver reaches 31.6 under Blender's Angle Based on an exact map. They must still not
    flip, unless they are near-degenerate.
  - The bound is max(tol, 2⁻²¹·U/h), where U is the chart's largest |u| and h the
    smallest altitude 2A/L1 of its good triangles. Rounding to `float2` moves a corner by
    up to 2⁻²⁴·U, and σ changes by that over the altitude, not over the shortest edge.
  - "Before packing" means where the solver leaves the chart: an unpinned chart centred
    on its own origin at 3-D scale, a pinned one where its pins put it. The pipeline's
    entries are measured through pack mode `None` (§4.8).
  - tol is 2⁻¹⁴ by default and 2⁻¹⁰ where the theory gives a looser bound (Tutte on N3,
    D5's strips at 100 and 1000 turns). Probes of exact transforms use 2⁻³⁰, or 0 where
    the result must be bit-identical.
- **`Cut(n)`** means that the case's chart ends in at most n pieces after cuts and
  feedback, with at least one cut or split. Most such charts are disks that feedback
  splits, not charts that topology forces to be cut.
- **Counts** (after the review): 216 entries over the 62 cases, covering every point of
  every sweep (the heavy points included).

  | Class | Entries | | Evidence | Entries |
  |---|---|---|---|---|
  | Exact | 58 | | Theory | 144 |
  | Bounded | 108 (3 of them probes) | | Blender | 18 |
  | Refuse | 22 | | Baseline | 3 |
  | Cut | 19 | | Judgement | 51 (C6's TBD among them) |
  | Fallback | 5 | | | |
  | Survive | 3 | | | |
  | TBD (owner) | 1 (C6) | | | |

  By family: Tutte 40, LSCM 118, ABF++ 124, ARAP 109, Tutte+SD 46, `unwrap` 89,
  automatic charting 8, packing 18. `test_uv_expect --list` prints every entry.
- **`test_uv_expect`** checks that every point of every case has an entry, that every
  entry is well formed (a known case, points in its sweep, a family, a sane number, a
  reason, Blender evidence only where Blender applies, a valid reference run for
  probes), that every `Refuse` entry's faces exist at every point it covers, that every
  point a Blender entry covers is one Blender can represent and is solved by all three
  methods in the stored manifest, that no reason asks to match Blender, and that the
  defaults below are ordered.
- **uvlab** shows the entries in its expected column and on each run's page, as
  evidence for the baselines and the `blender-*` imports (nothing is graded until phase
  3's methods exist).

#### Budgets (`uv/param/defaults.h`)

Budgets count iterations and evaluations, never time (P1). An evaluation is one energy
and gradient evaluation; each backtracking step is one.

| Strategy | Iterations | Evaluations | Used by |
|---|---|---|---|
| Direct | 1 | 1 | LSCM, Tutte, reconstructions |
| Local/global | 50 | 51 | ARAP |
| Newton (ABF++) | 30 | 120 | ABF++'s angle stage |
| Newton (symmetric Dirichlet) | 100 | 400 | Tutte+SD, ARAP's guarded stage |
| L-BFGS | 500 | 1000 | escalation |
| Gradient descent | 1000 | 2000 | escalation |

- **Escalation** after 3 iterations without an energy decrease. L-BFGS keeps 8 pairs.
- **Convergence,** checked in this order: a non-finite value escalates; converged if
  the energy is at most 2⁻⁸⁰ of the first iterate's (exact charts reach 0, where a
  relative decrease is 0/0), or the gradient's max norm is at most 2⁻³⁰ of the first's,
  or the energy decreased by at most 2⁻⁴⁰ of itself with a gradient at most 2⁻¹⁵ of the
  first's. An iteration without a decrease is a stall, never convergence. ARAP converges
  at a relative decrease of 2⁻²⁰.
- **Line search:** Armijo constant 2⁻¹³, step halved up to 30 times, the first step
  0.8 × min `max_step`.
- **Linear solvers:** a pivot with |d| ≤ 2⁻⁴⁰ × max |diagonal| is near zero. ABF++
  regularizes by 2⁻³⁰ × max |diagonal|, ×2¹⁰ per retry, at most 3 retries. PCG, if it is
  ever used, stops at a relative residual of 2⁻⁴⁰ or after max(200, 20·√n) iterations;
  the review measured it unfit for the large charts (below).
- **Flips:** at most 64 × a face's interior edges. Lawson's worst case is quadratic, so
  the cap can bind on a sheared n-gon; the face then keeps its valid partial result, and
  W10a measures how often that happens.
- **Pins:** a soft pin is unmet beyond 2⁻¹⁰ of the chart's UV diameter.

#### Triangle classes, policy, acceptance and feedback

| Setting | Value | Why |
|---|---|---|
| Near-degenerate | 2A ≤ 2⁻²⁰·L1² | A `float2` can't hold the shape below it: planar's stored G1 sliver is off by 0.024 at h = 10⁻⁶ and has zero area at 10⁻⁸; cotangent weights reach 2²⁰ |
| Thin (needle or cap) | sin of the smallest angle ≤ 2⁻⁶ (0.9°) | Thin enough to dominate a maximum, as G1–G4 show; wide enough to keep ordinary meshes' triangles good |
| Thin triangles' weight | 2⁻⁴ | Their shape still counts, but can't dominate |
| Near-degenerate stand-ins | 2⁻¹⁰ of the mean term weight, per recipe (§4.6) | Keep the vertices attached and finite, nothing more, and keep linear recipes linear |
| ABF weight clamp ε | 2⁻⁶ rad, on the weight 1/α², not the target | Matches the thin threshold; true targets keep ABF++ exact on planar charts (§15) |
| Distortion bound | angle p95 ≤ 2.0, area p95 ≤ 2.5 | On the .blend meshes' main layouts, charts holding 89 % of the artists' triangles and 84 % of Blender's Angle Based pass (at 1.0 / 2.0, only 6 % and 8 %; §15). Still fails what the table cuts: T11's open boxes (9.49), C2's annulus (2.61), D4's spikes (≥ 2.8), Z1's cut sphere (area 2.58–2.85) |
| Feedback rounds | min(⌈log₂ faces⌉, 12); a round splits every failing piece | Up to 4096 pieces, enough for D5's helix at 1000 turns |

#### Wall-time targets

Single-threaded, on the reference machine (the owner's development machine, clang-cl
release build), checked by benchmarks (W19), not tests. Size classes count triangles: XS
≤ 10², S ≤ 10³, M ≤ 10⁴, L ≤ 10⁵, XL ≤ 10⁶.

The table shows the current targets. W8 set them; the owner set the XL column after W9b's
first step (phase-3 plan, W9b, decision 5) and changed several after W19's measurements
(phase-3 plan, W19, decision 1, 2026-12-08). Where a target changed, the Basis column
gives W8's value.

| Stage | M (10⁴) | L (10⁵) | XL (10⁶) | v2 target | Basis |
|---|---|---|---|---|---|
| LSCM (assembly, factor, solve) | 0.05 s | **1.0 s** (goal 0.5 s) | 10 s | 0.3 s at L | Measured, Eigen simplicial LDLᵀ: 0.020–0.025 s at M, 0.50–0.65 s at L (factor 0.42–0.54 s), 68–75 s at XL. W8's L target was 0.8 s (W9a 1.5× Eigen's factor); 1.0 s from W19. XL from W9b |
| ABF++ (to convergence) | 0.5 s | **5 s** | 60 s | 2 s at L | Derived: each Newton step factors a matrix of LSCM's size (about 0.55 s at L), and ABF++ takes 5–8 steps, plus the reconstruction. XL from W9b |
| ARAP, 20 iterations, without the initializer | 0.1 s | 1 s | 15 s | 1 s at L | Measured, Laplacian: factor 0.07–0.085 s and 20 iterations 0.12–0.15 s at L; factor 7.6–9.4 s and iterations 4.8–5.5 s at XL (12.4–14.9 s in all). XL from W9b (the scalar 5 s was dropped, W9b step 6 decision 1) |
| Tutte+SD (to convergence) | 0.5 s | 8 s | 180 s | none | Judgement: Newton steps like ABF++'s. W8's L target was 5 s; 8 s from W19. XL from W9b |
| Charting from seams | 0.02 s | 0.2 s | 3 s | none | Judgement: linear passes. W8's XL target was 2 s; 3 s from W19 |
| Automatic charting | 0.2 s | 2 s | 20 s | none | Judgement. The merge pass: at most 10 whole-mesh solves of the requested method (W19) |
| Packing, per 10⁴ small charts | 5 s | | | none | Judgement. W8's target was 1 s; 5 s from W19. Large or long charts: W17 decision 6's follow-up |
| Every case, whole `unwrap` | 10 s | | | 10 s | `pack()` is judged separately (W19); Z1's sphere at 10⁵ 15 s; Z1 and Z2 at XL 180 s |

- **The M and L rows are re-measured** on a day whose calibration matches W9b before
  their misses are treated as real (phase-3 plan, W19, decision 3).

- **The LSCM target moves from 0.3 s to 0.8 s at L,** because a simplicial LDLᵀ
  measures 0.50–0.65 s with Eigen, and W9a's done criterion allows 1.5× Eigen's
  factorization. 0.5 s stays the goal of a supernodal or vertex-blocked factorization
  (OI-UV-10).
- **XL needs more than a simplicial factor:** 70 s for LSCM at 10⁶. The XL column was
  set after W9b's first step measured the factorization the owner picked (OI-UV-10).
- **CG is not the way to XL** (measured in the review, 2026-12-03): on the same LSCM
  system at 10⁵, Eigen's CG took 7 156–11 893 iterations and 43–78 s with IC(0), and
  7 450–10 183 iterations and 19–26 s with Jacobi, for relative residuals of 2⁻²⁰ to
  2⁻⁴⁰. At 2⁻²⁰ its solution was still up to 4.6 % off the direct one, so a loose
  tolerance doesn't rescue it. The direct solve took 0.50 s.
- **How it was measured (2026-12-03):** Eigen's `SimplicialLDLT` with AMD ordering,
  single-threaded, clang-cl `/O2`, on LSCM matrices of square grids (the 10⁵ case has
  101 000 unknowns and 1.41 M nonzeros) and on their Laplacians. Turning off Eigen's
  vectorization changed little.

## 9. Work items

Phase 1:

- **W0 litestl prerequisites** (**done 2026-12-02** on litestl branch `ubertopo/uv-w0`:
  `dc772bf` png, `a847d00` detmath, `fb5fef5` AttrFamily; litestl PR #27. The submodule
  pointer moves to litestl `master` once the PR is merged and UberTopo first uses them,
  in W1/W2.)
  - What changed from the plan is in the [built notes](2026-12-02-uv-generation-built.md#w0).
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
  - The overlay and flips move to W10 (W10a in v3), where the solver first needs them.
  - **Built 2026-12-02 on branch `uv-w1`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w1).
- **W1b, shared-cache extras (a prerequisite of phase 3's W17):**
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
  - **Built 2026-12-04 on branch `uv-w1b`.** What the code settled, the measurements
    against Spatial and the questions left for W1c are in the
    [built notes](2026-12-03-uv-phase3-built.md#w1b).
- **W1c, one cache for its readers (OI-UV-5; a prerequisite of phase 3's W17):**
  - `EditTess` in the editor, with every `EditBvh` hook (§4.3). It flushes before
    `EditBvh`.
  - `FaceBvh::build` and `update` take a current `TessCache`. `EditBvh` reads
    `EditTess`'s cache and passes FaceBvh only the changed rows. `FaceBvh::build(k)`
    without a cache stays, for tests and `same_as_fresh`. Revisit `given_above`.
  - FaceBvh's per-tree "bounds changed" signal for coredcc: `Treelets::update` and the
    top refit report the treelets whose bounds changed. A "tree" for coredcc is one
    FaceBvh.
  - `FaceGrid` reads `EditTess`'s triangles by index and keeps only its cells and
    per-triangle boxes. Loop corners map to vertices through the corner-to-coedge map,
    for the contact test's shared-vertex check. Filtered validation's
    `face_checks_and_tris` reads the cache in the editor.
  - `FrozenCaches`' T(f) copy (`tri_off`, `tris`) is deleted, with its pass in
    `freeze()`, the journal's accounting and `test_topo_freeze`'s count.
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
  - **Built 2026-12-04 on branch `uv-w1c`.** What the code settled, the measurements and
    the open questions are in the [built notes](2026-12-03-uv-phase3-built.md#w1c).
- **W2 `uv/layout.h` and `UvTestMesh`:**
  - Layout families, the name rules, enumeration and `propagation_rules`.
  - `build_complex<C>`.
  - Tests:
    - two layouts on one complex;
    - propagation through split edge and split face in the editor;
    - pin semantics and non-finite inputs.
  - **Built 2026-12-02 on branch `uv-w2`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w2).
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
  - **Built 2026-12-03 on branch `uv-w3a`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w3a).
- **W3 `uv/metrics/`:**
  - Everything in §5.
  - Tests against analytic maps (affine maps with known σ, a cylinder unrolled, a known
    conformal map such as exp on an annulus sector).
  - Tests on near-degenerate triangles: σ₂ must not cancel.
  - Overlap tests on built crossing and touching boundaries.
  - **Built 2026-12-03 on branch `uv-w3`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w3).
- **W4 `uv/debug/`:** the rasterizer, colour maps, views and overlays. Tested against
  golden image hashes on small cases.
  - **Built 2026-12-03 on branch `uv-w4`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w4).
- **W5 Case generators:** §7, with the registry and parameter sweeps. Each case is checked
  to build: the builder accepts it, and the faces the case expects to have no T(f) have
  none.
  - **Built 2026-12-03 on branch `uv-w5`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w5).
- **W6 `uvlab` and the baselines:**
  - The runner.
  - Baseline "methods" that need no solver:
    - `reference`, the input UVs, measured per island;
    - `planar`, a projection along each seam chart's area-weighted normal.
  - **Phase 1 ends** with a report of every case under both baselines.
  - **Built 2026-12-03 on branch `uv-w6`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w6).

Phase 2:

- **W7 Blender comparison runs:** the Blender script (`tools/uv/blender_compare.py`),
  the stored data, and the `blender-*` import into `uvlab`.
  - The script runs in headless Blender (`blender --background --python`), not through
    the interactive MCP connection. That way one command regenerates the stored data,
    and Blender needn't be open.
  - **Built 2026-12-03 on branch `uv-w7`.** What the code settled, the owner's decisions
    and the open questions are in the [built notes](2026-12-02-uv-generation-built.md#w7).
- **W8 Expectations** (**done 2026-12-03:** built on branch `uv-w8`, the fresh-context
  review of v3 applied (§16), and every recommendation in §15 accepted by the owner):
  - The table (§8.3), the budgets and the thresholds.
  - Owner review.
  - Plan v3, with phase 3 detailed and a fresh-context review of it.
  - What the draft holds is in the
    [built notes](2026-12-02-uv-generation-built.md#w8).

Phase 3 is detailed in [2026-12-03-uv-phase3.md](2026-12-03-uv-phase3.md), with its
order, dependencies and the lessons of phases 1 and 2. In one line each:

- **W8b** the follow-ups the owner accepts from §15 (new in v3).
- **W9a** litestl `solve/ldlt.h`: simplicial LDLᵀ with AMD, Eigen as its oracle, the
  determinism hash.
- **W9** litestl `solve/`: term kinds, gather assembly, strategies, line search.
- **W9b** the factorization for very large charts, chosen through OI-UV-10 (new in v3).
- **W10a** the overlay and in-face flips, chart frames, triangle classes, and the
  evaluator that reads the table (no solver needed).
- **W10b** LSCM, Tutte, the pin rules and acceptance.
- **W11** ABF++.
- **W12** ARAP, Tutte+SD, the flip guard, the T(f) guard rows.
- **W13** the fallback chain and the report.
- **W14** cuts, feedback (moved from W15 in v3) and the seam pipeline.
- **W15** automatic charting.
- **W16** packing: texture (UDIM, groups), lightmap, multi-page, fast mode, pinned charts.
- **W17** `Editor::set_attr_bulk` (P5) and the `unwrap` API over `EditTess`; needs W1b
  and W1c.
- **W17b** CSG keeps UV layouts (OI-UV-9; new in v3). Built 2026-12-04
  ([built log](2026-12-03-uv-phase3-built.md#w17b)).
- **W18** invariance probes and determinism.
- **W19** benchmarks, the .blend meshes, a mutation run, the design doc and a DEC entry.
- **W20** a review of the documentation and the tests (added by the owner, 2026-12-08).

Every item from W8b to W19 is built and merged, together with the follow-ups W11b, W15b
and W18b (2026-12-08); each item's status is in the phase-3 file.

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
- **Automatic charting quality** is open-ended. W8 set the acceptance bar on C4 (chart
  counts per mesh, the default bound, no flips), not by matching xatlas. The counts are
  Judgement and await the owner (§15).
- **Size of the work.** This is about as large as P4a. v3 moves phase 3's work items to
  their own file; packing (W16) and automatic charting (W15) are the natural cut points if
  phase 3 must become separate plans.
- **Factorization speed (W8).** A simplicial LDLᵀ meets the revised L targets but not XL:
  Eigen's takes 68–75 s for LSCM on 10⁶ triangles, and CG is slower still (§8.3). The
  factorization for XL is OI-UV-10, decided before W9b; until then XL has no targets.
- **The table is partly judgement (W8).** 51 of its 216 entries (C6's TBD among them)
  are proposals rather than theory. Phase 3 records each failure against one with its
  evidence; an entry changes only with the owner's agreement.
- **Blender's evidence is thin where it matters most (W8).** It fails or collapses on the
  closed charts and on coincident pins, Minimum Stretch is exact nowhere at its default
  10 iterations, its n-gon triangulation differs from T(f), and it has no data above
  16 384 corners. Blender supports 18 entries, all bounds on smooth, injective results.
- **Exact is limited by `float2` on large charts.** The bound is max(tol, 2⁻²¹·U/h). On
  Z1's 10⁶ grid U/h is about 500, so the floor is about 2⁻¹², looser than the default
  2⁻¹⁴. The table states the floor; W10a's evaluator applies it.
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
  - **Revised by the owner on 2026-12-04.** The message came through ubertopo-2; the
    owner then decided each consumer here.
    - **One cache is the default.** A second copy needs a strong reason, recorded in
      §4.3.
    - **`FaceGrid` moves to the cache in W1c.** It keeps its own cells and
      per-triangle boxes, alongside the shared triangles.
    - **`FrozenCaches`' copy is deleted.** It had no production reader.
    - **The type stays in `topo/`, and the editor owns the instance.** dcc reaches it
      through its block's editor.
    - W1b and W1c are already in phase 3's dependency graph, before W17. They no longer
      wait on anything.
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
- **OI-UV-9 (resolved, W17b, 2026-12-04)** CSG copied no coedge columns
  (`csg/attributes.cc`), so UV layouts didn't survive a Boolean. CSG now carries coedge
  columns with the editor's propagation events and the layouts' rules, and merges edges
  that lie on edges of several operands (the seam OR). See the built log's W17b note.
- **OI-UV-10 (W8)** A faster factorization for XL charts: a nested-dissection ordering
  with a supernodal or 2×2-blocked LDLᵀ, or Eigen's solver in `Relaxed` mode (P1).
  Preconditioned CG was measured in the review and ruled out (§8.3). The owner chooses
  before W9b, whose first step measures the choice and sets the XL targets (§15).
  **Decided 2026-12-05 and built:** nested dissection and a supernodal LDLᵀ in litestl,
  used by every UV stage since W9b step 6 (phase-3 plan, W9b).
- **OI-UV-11 (W8)** uvlab's default report (400 runs, the two baselines) took 55 s on
  2026-12-03, with nothing else running, where W6 measured 29 s. One view alone took
  41 s. Not diagnosed: W6's fixes, W7's import and the larger reports are suspects. It
  doesn't block phase 3, but W19 should profile it. **Profiled in W19:** the 55 s was
  not reproduced (20 s, 83 % of it rendering views); the owner kept the views serial
  (phase-3 plan, W19 decision 6).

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

**Update, 2026-12-04:** the owner revised OI-UV-5. One cache is now the default. FaceGrid
also moves to it, FrozenCaches' copy is deleted, and the cache stays in `topo/` with the
editor as owner (§4.3, OI-UV-5).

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

## 15. For owner review (W8)

**Decided by the owner (2026-12-03): every recommendation below is accepted as written.**
Each item is now a decision.

W8 was drafted before this review. Each item below is a decision for the owner, with W8's
recommendation and its evidence. The numbers are in §8.3, `uv/param/defaults.h` and
`tests/gen/uv_cases/expect.h`. Items 1–5 were raised during W6 and W7, items 6–20 come
from drafting the table, and items 21–27 from the fresh-context review (§16). The
accepted follow-ups of items 1, 5 and 18 are phase 3's W8b.

### Raised before W8

1. **Blender's "failed to solve" islands: mark the run Failed, with Blender's warning as
   the reason.** (Recommended. Not implemented in W8; built in W8b.)
   - Today uvlab measures the island's leftover UVs, which are Blender's reset layout. They
     measure as degenerate and pollute the group aggregates (§9, W7's comparison table).
   - The warning ("Unwrap failed to solve 1 of 1 island(s)") is stored per method in the
     manifest, so the import can read it. `test_uv_expect` already reads it, so that no
     Blender entry rests on a failed run.
   - It covers T1, T2 seams=0, T7 base=1, C3 kind=2 and C4 at five points, for every
     method; and P1 kind=2 and P6 targets=4 for Minimum Stretch.
   - **It doesn't cover a silent collapse.** On P1 kind=2, Blender's Angle Based and
     Conformal keep both pins, warn nothing, and collapse the island to a point (32
     zero-area triangles, 104 overlapping pairs). W7's note said only Minimum Stretch
     failed there. A second rule, "an island of zero UV area is Failed", would catch it;
     W8 recommends adding it with the first.
2. **Minimum Stretch keeps Blender's default of 10 iterations.** (Recommended.)
   - It is context, not a target: no entry of the table rests on Minimum Stretch being
     exact, and only D6's Tutte+SD bound cites it (0.693 plus the margin of item 23,
     injective).
   - More iterations would make the stored data depend on a non-default setting, which
     the comparison was meant to avoid.
3. **The 16 384-corner limit on stored Blender data stays.** (Recommended.)
   - The stored data is 2.8 MB. Six points are skipped (K1-p1, Z2-p1 twice, G5-p3, Z1-p1,
     Z1-p5).
   - No entry needs them: the table's Blender entries on Z1 use the 10³ point, and the
     larger points' claims rest on theory or judgement. `test_uv_expect` now checks that
     every point a Blender entry covers has stored, solved data.
4. **ARAP uses chart-relative σ₂ in mirrored charts.** (Recommended: yes.)
   - Since W6's fixes, flips are counted against the chart's orientation, and a chart
     reversed as a whole is counted as mirrored, not as flipped.
   - ARAP's local step fits a rotation per triangle. In a mirrored chart, fitted in the
     unmirrored frame, every triangle would have σ₂ < 0, so the energy would try to unfold
     the whole chart. Fitted in the chart's frame, a mirrored chart (P4's) is as easy as
     any other.
5. **The zero-length-edge check also moves into the editor's `classify_face`.**
   (Recommended: yes, as a small follow-up. Not implemented in W8; built in W8b.)
   - W6's fixes made the bulk builder report a face with two corners at one position as
     `DegenerateLoop`, before `classify_face`. The editor's `classify_face` is unchanged.
   - So an edit that brings two corners of a face together (a move, a weld) can make a
     face the builder would refuse. Checking in `classify_face` makes both paths agree.

### From the table

6. **The definition of Exact** (§8.3): max |log₂ σ| over good triangles only, measured
   normalized, on the stored `float2` before packing, with the `float2` floor
   max(tol, 2⁻²¹·U/h) (U the chart's largest |u|, h its smallest good altitude).
   tol = 2⁻¹⁴, or 2⁻¹⁰ where the theory is looser. (Recommended.)
   - Thin triangles dominate a maximum even on exact maps: G1's sliver reaches 31.6 under
     Blender's Angle Based.
   - Measured on planar charts, the planar baseline's stored `float2` UVs are within
     2·10⁻⁵ (the largest are D5's planar spiral at 1.9·10⁻⁵ and F5's 64-gon at
     1.5·10⁻⁵; N3 is at 7.2·10⁻⁷), all inside 2⁻¹⁴ (6.1·10⁻⁵).
   - After packing into [0, 1], `float2` costs up to 4.4·10⁻⁴ (K2's second point), so
     Exact can't be measured after packing. The pipeline's entries use pack mode `None`.
7. **The triangle-class thresholds** (§4.6, §8.3): near-degenerate at 2A ≤ 2⁻²⁰·L1²;
   thin at sin θ_min ≤ 2⁻⁶; caps have a second small angle. (Recommended.)
   - At these values G3's needle face is entirely near-degenerate at its three thinnest
     points, so it is excluded as `AllNearDegenerate` (a Judgement entry). G1's and G4's
     faces follow from theory.
   - v2's description of a needle ("two small angles") was a cap's; v3 corrects it.
8. **A default distortion bound in `unwrap`:** angle p95 ≤ 2.0 and area p95 ≤ 2.5, on by
   default, sending failing charts to feedback. (Recommended. The draft proposed 1.0 and
   2.0; the review asked for evidence on real meshes, and the measurement moved it.)
   - **Measured** on the local .blend meshes' layouts, per chart, normalized (aggregates
     only; the meshes stay private):

     | Layouts | Charts (triangles) | Fail at 1.0 / 2.0 | Fail at 2.0 / 2.5 |
     |---|---|---|---|
     | Artists', main | 57 (46 463) | 38 charts, 94 % of triangles | 12 charts, 11 % |
     | Blender's Angle Based, main | 57 (46 463) | 35 charts, 92 % | 13 charts, 16 % |
     | Artists', other UV maps | 3 042 (31 315) | 1 280 charts, 79 % | 259 charts, 5 % |
     | Blender's Angle Based, other | 708 (57 872) | 420 charts, 82 % | 126 charts, 45 % |

   - At 1.0 / 2.0 the pipeline would split nearly every chart an artist made; at 2.0 /
     2.5 it passes most of them. In the last row, 20 large charts over the area bound
     hold 43 % of the triangles: Blender's Angle Based, run on the secondary maps'
     seams, stretches a few large charts heavily.
   - Every pipeline `Cut` entry that asks for more pieces than topology needs still
     follows from it: T11's open boxes (angle 9.49 under Angle Based), C2's annulus
     (2.61, with flips), D4's spikes (≥ 2.8), Z1's cut sphere (area 2.58–2.85), and T1,
     T2 seams=1, T7, D2, D5 by their shape. D1's hemisphere (0.38) and D3's saddles
     (≤ 0.30) pass.
   - Without a default bound, those entries become `Survive`.
9. **Pins that demand a reflection** (P4): solve the chart mirrored (one UV axis negated)
   and report it as one mirrored chart. (Recommended.)
   - The rule (§4.6): with three or more non-collinear hard pins, compare the best
     orientation-keeping and the best reflecting similarity fit; mirror if the reflecting
     one fits better. Fewer pins never demand a reflection.
   - The alternative is to report the pins unmet. Blender's Angle Based and Conformal flip
     a triangle and overlap there; its Minimum Stretch mirrors the chart.
   - Tutte+SD keeps Tutte's orientation, so it reports `PinsUnmet` either way.
10. **ARAP with two or more pins first fits the similarity the pins define,** then solves
    at that scale. (Recommended.)
    - S5 pins its chart at 1/8 scale. ARAP's energy wants scale 1, so without the prefit
      it can't be exact, and its pins pull against the energy.
    - Blender's Minimum Stretch leaves S5 k=2 at 4.1.
11. **The default method of `unwrap` is ABF++,** then the §4.6 chain. (Recommended.)
    - Blender's measurements are mixed, not one-sided. On D3's saddles Angle Based is
      better than Conformal in angle at all four points (0.299 against 0.364 at the
      steepest). On D1's hemisphere it is slightly worse (0.383 against 0.353, and 0.096
      against 0.095).
    - The artists' main layouts are within 0.02–2.8 % of Blender's Angle Based in angle
      distortion (all but one within 0.8 %).
    - LSCM stays the chain's step 2, so a chart ABF++ can't solve still gets LSCM.
12. **The wall-time targets** (§8.3): LSCM at 10⁵ from 0.3 s to 0.8 s (goal 0.5 s),
    ABF++ at 10⁵ from 2 s to 5 s, ARAP unchanged at 1 s; no XL targets until W9b's first
    step measures the factorization of item 25. (Recommended.)
    - Measured: Eigen's simplicial LDLᵀ takes 0.50–0.65 s for LSCM at 10⁵ and 68–75 s at
      10⁶; ARAP's 20 iterations take 12.4–14.9 s at 10⁶. 0.8 s allows W9a 1.5× Eigen's
      factorization, which is W9a's done criterion.
    - Measured in the review: preconditioned CG is no way to XL (§8.3). At 10⁵, Eigen's
      CG with IC(0) took 7 156–11 893 iterations and 43–78 s; with Jacobi, 7 450–10 183
      iterations and 19–26 s; the direct solve took 0.50 s. At a residual of 2⁻²⁰, CG's
      solution was still up to 4.6 % off the direct one.
13. **The budgets and the other provisional defaults** (`defaults.h`), including the
    convergence order of §8.3 and the soft-pin tolerance 2⁻¹⁰. (Recommended as starting
    values; W10a–W13 report any that bind.)
14. **K4's density changes from 1024 to 1000 texels a metre** (W16). (Recommended.)
    - K4's charts are 2 m × 2 m. At 1024 they are 2048 texels wide, so four fill a 4096
      page exactly and no padding fits. At 1000, two charts take 4000 texels of a row, which
      leaves 96 for padding.
15. **C4's chart counts** for automatic charting: at most 6 (cube), 4 (capped cylinder),
    8 (sphere, torus), 2 (terrain), 11 (massing model), every chart within the default
    bound. (Judgement; the owner may prefer to set them after seeing W15's renders.)
16. **What a second unwrap after an edit must keep** (C6, the table's one TBD).
    (Recommended: an `unwrap` given only the edited faces leaves every chart it doesn't
    touch bit for bit; a full re-unwrap is deterministic but may differ.)
17. **Phase 3's changes from the outline** (phase 3 file §5): feedback moves from W15 to
    W14; W8b, W9b (the XL factorization) and W17b (CSG keeps layouts) are new; W10 splits
    into W10a and W10b, and W18 into W18 and W19; W1b and W1c become prerequisites of
    W17. (Recommended.)

### Still open from W4 and W5

18. **The heat maps' fixed metric ranges** (W4 left them for W8). (Recommended: keep
    the ranges, and light a clamp marker only for values beyond a range end by more than
    2⁻²⁰ relative. Not implemented in W8; built in W8b.)
    - The ranges fit the table: the angle map's 0–2 ends at the default bound (2.0), and
      the area map's ±2 sits just inside the area bound (2.5).
    - MIPS (≥ 2) and stretch (≥ 1) sit at their lower ends on exact maps, so rounding
      just below the end can light the marker on good triangles.
19. Is a voxel massing model good enough for C4? (Recommended: yes for W15. C4's entries
    are a chart count and the bound, which a voxel model tests well.)
20. Should Lattice cases use a finer quantum, so that G1–G4 reach 10⁻¹²? (Recommended: not
    yet. The table's G entries hold in every coordinate type; W10a's class tests, which
    run in Lattice, show whether Lattice needs it.)

### From the review (§16)

21. **ABF++ clamps weights, not target angles** (finding 1). (Recommended; provisional in
    §4.6 and `defaults.h`.)
    - Clamping a thin triangle's target angles to [2⁻⁶, π − 2·2⁻⁶] makes the targets
      inconsistent with the sum constraints, which push the error into good neighbours.
      ABF++ couldn't then be exact at G1's points 2–3, G3's 1–3, G4's 1–2 or F5's point 7.
    - Blender's Angle Based, which clamps its targets, shows the effect: on G1's points
      2–6 its angle p95, an area-weighted measure dominated by good triangles, is
      0.0094–0.0097, about 150 times 2⁻¹⁴.
    - With the true angles as targets, an exact chart satisfies every constraint with zero
      error whatever the weights. Clamping the weight 1/α² at α = 2⁻⁶ still keeps
      near-zero angles from dominating the system.
    - Alternatives: clamp targets only below the near-degenerate threshold; or keep the
      clamp and turn those Exact entries into bounds.
22. **Near-degenerate stand-ins depend on the recipe** (finding 2). (Recommended.)
    - A rest-length spring is nonlinear, so it can't sit in LSCM's, Tutte's or ABF++'s
      reconstruction's single linear stage. ABF++'s elimination inverts a diagonal, so an
      angle with weight 0 makes it singular.
    - The draft: linear recipes keep the triangle's own LSCM or Tutte term at weight
      2⁻¹⁰; ABF++'s angle stage keeps its angle terms at 2⁻¹⁰; ARAP and Tutte+SD use
      rest-length springs (§4.6).
    - Alternative: a zero-rest-length spring in linear recipes. It is linear, but pulls
      the triangle toward a point, so an exact map would no longer be a minimum.
23. **"No worse than Blender" means Blender's value plus 25 %** (finding 10).
    (Recommended.)
    - The draft's bounds sat 0.4–5 % above Blender's values, which is "match Blender" in
      practice. Our solvers differ legitimately (anchors, the thin-triangle policy).
    - A relative margin scales with the value. 25 % still fails a real regression; the
      bounds are rounded up to two digits (`kBlenderMargin`).
    - Alternatives: an absolute margin (+0.05), which is loose on the small values of D3
      and tight on D6; or Judgement entries with no Blender tie.
24. **`Relaxed` mode is not built in phase 3** (finding 16). (Recommended.)
    - No consumer needs it yet, `Strict` is the default, and the XL factorization (item
      25) may remove its main motive, Eigen's vectorized solver.
    - W9's interfaces keep room for it. If the owner wants it, it joins W9b (the Eigen
      backend, timed budgets) and W19 (Strict against Relaxed).
25. **OI-UV-10, the factorization for XL charts, is decided before W9b** (finding 14).
    (Recommended: a nested-dissection ordering with a supernodal LDLᵀ, or a 2×2-blocked
    one for UV vertices, measured by W9b's first step.)
    - The simplicial factorization takes 68–75 s for LSCM at 10⁶, and CG is slower than
      it at every tolerance tried (item 12). Fill-reducing orderings and supernodes are
      the standard route for 2-D meshes of this size.
26. **OI-UV-2, TypeScript bindings for UV generation, waits until after W17.**
    (Recommended.)
    - The API settles in W17; bindings before it would be rewritten. uvlab already
      drives the methods from C++.
27. **OI-UV-6, per-chart texel-density weights, is not in phase 3.** (Recommended.)
    - Nothing in the cases or the table drives it, and packing takes a uniform density.
      It is a packing option to add when a consumer asks for one.

## 16. Review (fresh context, 2026-12-03, of v3)

A fresh-context agent reviewed W8's draft (§4, §8.3, §15, the phase 3 file, the table and
`defaults.h`) against the code. It made 31 findings: 3 blocking, 20 should-fix, 8 minor.
All were accepted, none rejected. Where a finding offered a choice, the choice made is
recorded here and put to the owner in §15.

| # | Severity | Finding | Resolution |
|---|---|---|---|
| 1 | Blocking | ABF++'s clamp of thin triangles' target angles contradicts its Exact entries (G1, G3, G4, F5) | Fixed provisionally: weights clamped, targets kept (§4.6, `defaults.h`); in §15 item 21 |
| 2 | Blocking | Rest-length springs on near-degenerate triangles are nonlinear, and a zero angle weight makes ABF++'s elimination singular | Fixed: stand-ins per recipe (§4.6, `defaults.h`); in §15 item 22 |
| 3 | Blocking | W17 reads `EditTess` and `changed_since`, which W1b and W1c build, but they are neither built nor scheduled | Fixed: the header and §9 say so; phase 3 schedules W1b and W1c before W17 |
| 4 | Should-fix | Probes renumber elements, so their persistent IDs and every tie-break change; anchors compare rounded distances | Fixed: probes keep IDs; anchors compare exactly (§4.6, §5.3, W10b, W18) |
| 5 | Should-fix | N1's bit-identical claim fails in `double`: the chart's centre is a mean | Fixed: a centre that moves with the chart (§4.6, W10a); N1's reason points at it |
| 6 | Should-fix | The Exact floor used the shortest edge and an undefined radius, and pre-pack placement was unstated | Fixed: max(tol, 2⁻²¹·U/h), placement stated (`expect.h`, §8.3, phase 3 §1) |
| 7 | Should-fix | T2 point 0 had an ABF++ Blender bound on a chart ABF++ refuses; Blender applicability was checked per case | Fixed: the bound covers point 2; point 0's unwrap entry is Judgement; `test_uv_expect` checks every covered point against the manifest |
| 8 | Should-fix | T11's chart count (≤ 3) contradicts its distortion bound in the pipeline | Fixed: the count covers single stages only |
| 9 | Should-fix | Z1's Blender entry covered points without Blender data | Fixed: Blender at point 4; points 5–7 are Judgement (the free-boundary methods, Tutte+SD) or Theory (unwrap) |
| 10 | Should-fix | "No worse than Blender" bounds sat 0.4–5 % above Blender, effectively "match Blender" | Fixed: Blender's value × 1.25, rounded up (`kBlenderMargin`); in §15 item 23 |
| 11 | Should-fix | One split per feedback round contradicts the `Cut` counts | Fixed: a round splits every failing piece (`defaults.h`, §4.4, W14) |
| 12 | Should-fix | Theory labels on claims about undesigned algorithms; `Cut(n)` defined for non-disks | Fixed: G2, T4, T9's cuts and C4's Exact are Judgement; `Cut(n)` counts pieces after cuts and feedback; the no-overlap claims stay Theory, citing acceptance and the chain |
| 13 | Should-fix | A stalled solver reports converged, and an exact chart's relative decrease is 0/0 | Fixed: an energy floor, a stall rule and a check order (`defaults.h`, §8.3, W9) |
| 14 | Should-fix | The targets contradict the measurements, and PCG for XL was unmeasured | Fixed: L targets match W9a's criterion; CG measured and ruled out; no XL targets until W9b; in §15 items 12 and 25 |
| 15 | Should-fix | W9a's 2⁻⁴⁰ agreement with Eigen can't hold on ill-conditioned matrices | Fixed: a backward-error test and a κ-scaled solution check |
| 16 | Should-fix | No work item builds `Relaxed` mode | In §15 item 24 (recommended: defer); W9 and W19 state it |
| 17 | Should-fix | Phase 3's tests dropped Lattice | Fixed: W10a and W10b test double, float and Lattice |
| 18 | Should-fix | The lesson "flips make quads axis-independent" is false | Fixed: the claim is dropped; probes use triangle faces or compare per face (§5.3, W18) |
| 19 | Should-fix | Reflection detection, soft pins, ARAP without pins and an unmet-pin tolerance are missing | Fixed: §4.6's pin rules, `kPinUnmetRel`, W10b–W12 |
| 20 | Should-fix | The pipeline's Exact entries can't be measured on packed UVs; the pin residual includes soft pins | Fixed: pack mode `None` (§4.8, W17); the evaluator counts hard pins only |
| 21 | Should-fix | §15 item 11's evidence is wrong: Angle Based is worse than Conformal on D1 | Fixed: evidence restated; the recommendation stands |
| 22 | Should-fix | The default bound has no evidence from real meshes | Measured on the .blend meshes; the bound moves to 2.0 / 2.5; in §15 item 8 |
| 23 | Should-fix | The order of the fallback chain against feedback is undefined | Fixed: stated in §4.6 |
| 24 | Minor | Unclear who builds the zero-area and truncated-overlap checks | Fixed: W10b |
| 25 | Minor | W10's done criterion included entries other items deliver | Fixed: W10b excludes `ProbeDiff` entries and report-only codes |
| 26 | Minor | W10 is too large, and half of it needs no solver | Fixed: split into W10a and W10b |
| 27 | Minor | The flip cap's justification is wrong: Lawson's worst case is quadratic | Fixed: stated in `defaults.h` and §8.3; W10a measures how often it binds |
| 28 | Minor | The cross-compiler hash check runs only locally | Fixed: committed goldens that every CI job checks (W9a, W18) |
| 29 | Minor | Several numbers were wrong (planar floor, K2's packing cost, N2's bound, D5's tolerance, the Judgement count) | Fixed in `expect*.cc`, `expect.h`, §8.3 and §15 item 6 |
| 30 | Minor | Scope no item owns: some term kinds, the principal-axis rotation, §15's follow-ups, OI-UV-2 and OI-UV-6 | Fixed: log area and seam length leave phase 3; axis alignment in W16, the rotation in W10b; W8b; §15 items 26 and 27 |
| 31 | Minor | `docs/uvlab.md` says W8 adds solvers, with a doubled backtick | Fixed |
