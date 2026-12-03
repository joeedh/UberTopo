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
    - Seams copy.
    - Pins are cleared on new corners. This needs an explicit rule.
    - Chart and page values copy.
- **What a pin means:**
  - A chart's UV vertex (§4.4) is pinned if any of its coedges is.
  - If its pinned coedges disagree on the target, the pin becomes a soft target at their
    mean, and the report lists the conflict.
  - A non-finite pin target is ignored and reported.
- **Non-finite input UVs** are treated as unset. Metrics on the input report them.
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

- **`topo::TessCache<C>`** holds a per-face entry for some or all faces (§13 records the
  consumer feedback of 2026-12-02 behind its later additions):
  - a status:
    - `Unbuilt`: the cache has no entry for the face. This is not `NoTess`.
    - `Ok`.
    - `NoTess`: `FaceTess::build` was false. A reason comes with it: the loops didn't
      gather (a loop crosses or touches itself or another loop), the face has no
      projection axis, or the CDT's own `CdtStatus`. A viewport can report it.
    - `Curved` or `Surfaced`: out of scope for UV (§1.1). Their T(f) triangles are still
      stored, flagged as a coarse stand-in, because a renderer can draw them until it has
      a real tessellation.
  - the corner positions, in `FacePoints::gather_all` order, so a consumer can use the
    triangles without rebuilding `FacePoints`;
  - the triangles, as `uint32_t` corner indices local to the face;
  - per-face offsets in face-row order: `tri_off` (like `FrozenCaches`) and `corner_off`.
    A block-global index is the face's corner offset plus the local index, which is what
    the render-geometry capability (coredcc A3) hands out;
  - for faces with straight edges, the map from corners to coedges, taken from
    `FacePoints::owner`. For other faces it is null, so access stays uniform;
  - W1b adds a per-face box and an area-weighted normal. Spatial, the renderers and the
    metrics all compute them today.
- **Room for render tessellations (B3, not in this plan):** a later tessellation of
  `Curved` and `Surfaced` faces has corners that aren't stored vertices, and a tolerance.
  So the entry format and the offsets assume nothing about where corners come from: every
  entry carries its own positions, the corner-to-coedge map may be null, and a per-entry
  tolerance can join the staleness key. One cache can then hold both kinds of entry, and
  the renderer never merges two caches.
- **Why every corner of a straight-edged face maps to exactly one coedge:**
  - With no curved edges, every T(f) corner is a stored vertex (`face_skeleton.h`).
  - A face's loops visit no vertex twice. The builder rejects `RepeatedVertexInLoop` and
    `VertexSharedBetweenLoops`.
  - A face that somehow does would have duplicate projected points, which CDT rejects,
    so the face would be `NoTess`.
- **Storage:** entries live in pages of `util::RcBuffer`. Copying the cache shares the
  pages, and any number of threads may read one copy.
  - Copying writes only the pages' atomic reference counts (`rc_buffer.h`), with no
    checksums. Copying is still not safe while the owner updates the cache, because the
    owner rewrites the page handles. So copy on the owner's thread, as forgedcc does with
    `PagedStore::share`, and hand the copy to readers. The header says so.
  - An update never writes a shared page in place. It writes a page only when its handle
    is `unique()`, and otherwise writes a new page. A render thread reading an older copy
    is never disturbed.
- **Staleness:**
  - `tess_stamps(k)` is `bvh_stamps` moved to `face_tess.h` under its new name, since T(f)
    reads exactly those columns. `FaceBvh` then uses it.
  - No attribute column is in `tess_stamps`. An edit to `uv.L.coord` changes no
    triangles, so a renderer re-uploads one attribute layer and no indices. To fill a
    coedge-domain layer it reads the corner-to-coedge map, so rendering needs the map as
    much as UV does.
  - `current(k)` compares the stamps. This is the cheap "did anything change" check.
  - `update(k, faces)` rebuilds the faces it is given and retakes the stamps. It has the
    same contract as `FaceBvh::update`: a face left out stays as it was. It returns the
    face rows it rebuilt.
- **Finding changed faces without an editor (W1b):** the dcc Spatial and the renderers
  read a held complex const-only, outside the editor, so nothing tells them which faces
  changed. Refilling on any stamp change is not acceptable: on the daylit road a vertex
  drag goes from 1.6 ms back to about 1.5 s.
  - `refresh(k)` finds the changed faces by itself. It compares a per-face key: the
    surface `PoolRef`, `face_proj_axis`, the gathered loop points and offsets, and each
    coedge's (edge << 1 | sense) with its edge entry's generation. This is Spatial's
    scheme (`dcc/complex_spatial.h`, plan 2026-12-01-complex-spatial §2.3).
  - Edge flattening is cached per edge, keyed on the curve ref, `.e.range` and the end
    vertex positions. Flattening, not the CDT, dominates the cost (1.49 s of 1.5 s).
    - The end positions are needed: `Skeleton::flatten_edge` drops rounded points equal
      to the ends (`face_skeleton.h`), so moving a vertex onto or off a flattening point
      changes the interior points with no other key change.
  - Every entry is dropped when `k.geom.version()` or `.g.skeleton_tol` changes, because
    `PoolRef` keys go stale when a collect frees a slot that a later intern reuses.
    Complex-spatial §7 proposes a collect counter on `PoolStore`, so that only collects
    would drop entries.
  - Each face carries the cache generation of its last rebuild.
    `changed_since(generation)` lets a renderer re-upload only what changed:
    - It reads and never consumes, so any number of readers can each keep their own
      generation: the renderer (one per document), the dcc Spatial and UV.
    - It lists rebuilt faces, new faces and deleted faces.
    - "All" is an explicit answer, never an empty list. It is given after a drop, and
      after an undo, a CSG or a bulk build, which leave no row marks, only the column
      stamps. A reader can't mistake "no list was kept" for "nothing changed".
- **One updater per shared cache:** `update(k, faces)` retakes the stamps, so afterwards
  `current(k)` is true even for a face left out. With one client that is the client's own
  contract. A shared cache has one owner that updates it: `EditTess` in the editor, or
  the dcc block. Readers get const copies, so `update` is out of their reach. Otherwise
  one reader's partial update would give the others a stale face with no warning, and the
  renderer a wrong picture.
- **Clients:** a client cache may cover more faces than the solve needs. The API reads
  only the faces in scope, and only ever reads a client's cache. If the cache is stale,
  it uses a private cache instead.
- **The overlay (D3):**
  - `TessOverlay` is a view over a base cache. Each face reads through to the base until
    the face is written. Writing clones that one face's entry into overlay-owned storage.
    The base is never written.
  - Flipped faces live only in the overlay and never reach the base cache, so the render
    mesh of a straight-edged face is exactly T(f): the same triangles on every machine,
    and the triangles UV quality is judged on (P3). The report records which faces were
    cloned.
  - The overlay is what the solver assembles from. T(f) is what is judged (P3).
- **Flips:**
  - Lawson flips on interior diagonals of planar faces only: triangle edges inside a
    face, never loop edges.
  - The test is cot α + cot β < −ε (P3).
  - A flip needs a strictly convex quad in the face's plane.
  - On a planar face the flips terminate. The pass count is still bounded and reported.
  - Ties break by corner index.
  - Flips across faces are out of scope (OI-UV-4).
- **Copies of T(f)** (OI-UV-5, decided): four exist today.
  - **The dcc Spatial** (`FaceEntry::tess_pts`) goes. The dcc block owns one `TessCache`
    and is its only updater, through W1b's `refresh(k)`. `complex_spatial.h` and the
    render source read const copies of it (W1c).
  - **`FaceBvh`** stops running `FaceTess` itself and builds its blocks from a
    `TessCache` that its owner keeps current (W1c). Its blocks still hold their own
    points, because queries read nothing else; what goes is the second triangulation. It
    keeps what coredcc needs: per-tree bounds (an empty tree as min above max), the tree
    count, and a cheap per-tree "bounds changed" signal.
  - **`FrozenCaches`** (projected faces) and **`FaceGrid`** (faces spanning more than 64
    cells) keep their own copies.
- **Editor integration (W1c):** `EditTess` keeps a cache in step with the editor's row
  marks, as `EditBvh` does today, and is that cache's only updater. `EditBvh` reads it.

### 4.4 Charts (D5, D7)

- **Faces in scope:**
  - the faces given to the solve, or all live faces by default;
  - minus `Virtual` faces (tile seams, world box), always;
  - minus `Aperture` faces unless `include_apertures` is set;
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
   - Chart ids are numbered in order of first appearance, walking faces in index order.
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
   - A triangle edge used once in the chart is a boundary half-edge. Chaining them gives
     the boundary loops. They are simple cycles, because non-manifold vertices were split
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
- UV vertices are numbered in order of first appearance, walking faces in index order and
  corners in loop order.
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
- **A checkerboard in UV space,** to judge scale and orientation at a glance.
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
  - Move `bvh_stamps` to `tess_stamps`, and rename its use in `dcc/complex_spatial.h`'s
    `spatial_stamps`.
  - `TessCache` with its statuses (`Unbuilt` apart from `NoTess`, with the reason), the
    corner positions, `tri_off` and `corner_off`, and the map from corners to coedges
    (null for curved faces), on RcBuffer pages.
  - `update`, which returns the rows it rebuilt, and `TessOverlay` with copy-on-write
    faces.
  - In-face Lawson flips on planar faces (P3).
  - Tests:
    - the overlay never writes the base;
    - copies are shared across threads;
    - an update after a copy leaves the copy's pages untouched;
    - flips keep each face tiled (`tess_check.h`);
    - staleness;
    - results identical to `FaceTess`.
- **W1b, shared-cache extras (not on UV's path, but scheduled: OI-UV-5 is decided):**
  - `refresh(k)` with per-face keys and per-edge flattening, as in §4.3;
  - `changed_since(generation)`;
  - per-face box and area-weighted normal.
  - Tests:
    - two readers with different generations get correct, independent answers;
    - new and deleted faces are listed;
    - an undo, a CSG and a bulk build each answer an explicit "all";
    - a vertex drag on the daylit road rebuilds only the faces Spatial rebuilds today,
      within Spatial's time;
    - a collect followed by an intern that reuses a slot drops every entry.
- **W1c, one cache for its readers (OI-UV-5):**
  - `EditTess` in the editor. `FaceBvh::build` and `update` take a current `TessCache`;
    `EditBvh` reads `EditTess`'s.
  - The dcc block owns a `TessCache` and refreshes it. `complex_spatial.h` drops
    `FaceEntry::tess_pts` and its keyed refill, and reads the block's cache.
  - Tests:
    - `FaceBvh` built from the cache is byte-identical (`same_as`) to one built as today;
    - the editor and Spatial random suites pass unchanged;
    - the daylit-road drag keeps Spatial's time;
    - coredcc's per-tree bounds-changed signal still reports only the trees that moved.
- **W2 `uv/layout.h` and `UvTestMesh`:**
  - Layout families, the name rules, enumeration and `propagation_rules`.
  - `build_complex<C>`.
  - Tests:
    - two layouts on one complex;
    - propagation through split edge and split face in the editor;
    - pin semantics and non-finite inputs.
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
- **W3 `uv/metrics/`:**
  - Everything in §5.
  - Tests against analytic maps (affine maps with known σ, a cylinder unrolled, a known
    conformal map such as exp on an annulus sector).
  - Tests on near-degenerate triangles: σ₂ must not cancel.
  - Overlap tests on built crossing and touching boundaries.
- **W4 `uv/debug/`:** the rasterizer, colour maps, views and overlays. Tested against
  golden image hashes on small cases.
- **W5 Case generators:** §7, with the registry and parameter sweeps. Each case is checked
  to build: the builder accepts it, and the faces the case expects to have no T(f) have
  none.
- **W6 `uvlab` and the baselines:**
  - The runner.
  - Baseline "methods" that need no solver:
    - `reference`, the input UVs, measured per island;
    - `planar`, a projection along each seam chart's area-weighted normal.
  - **Phase 1 ends** with a report of every case under both baselines.

Phase 2:

- **W7 Blender comparison runs:** the Blender MCP script (`tools/uv/blender_compare.py`),
  the stored data, and the `blender-*` import into `uvlab`.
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
- **W10:** chart frames, triangle classes and policy, LSCM, Tutte.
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

- **OI-UV-1** The owner's `.blend` reader (in progress). It will fill `UvTestMesh` with
  positions, polygons, per-layout corner UVs, seams and pins.
  - Blender faces have no holes, so faces with holes come only from the generated cases.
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
