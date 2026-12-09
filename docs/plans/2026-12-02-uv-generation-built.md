# UV generation: what each work item built

- **Companion to** [the UV generation plan](2026-12-02-uv-generation.md) (§9, its work items)
  and [its phase 3 work items](2026-12-03-uv-phase3.md).
- **What this is:** the "Built" notes of each finished work item: what the code settled
  where the plan was silent, what changed from it, the owner's decisions taken during the
  build, and what was left for later.
- **History:** plan v3 (W8, 2026-12-03) moved the notes of W0–W7 here verbatim, to keep
  the plan readable. Section references (§n) are to the plan. New notes are added here
  as work items finish, and the plan's work item links to them.

## W0

litestl prerequisites. **Done 2026-12-02** on litestl branch `ubertopo/uv-w0`. What changed
from the plan:

- `detmath` also gained `atan` and `asin`. The bounds are 3 ulp for `atan`/`atan2` and
  4 ulp for `asin`/`acos`.
- A `Role`'s domain is an opaque tag that litestl doesn't interpret. UberTopo checks it
  with `static_assert`.
- There is no rename of an instance, because `AttrGroup` has no column rename yet.

## W1

`topo/tess_cache.h`.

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

## W2

`uv/layout.h` and `UvTestMesh`.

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
    rule, so CSG (which read only `split` until W17b) sees them too:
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
      - CSG reads only `split`, which still copies, and doesn't run `custom` (until W17b,
        which runs every event and the custom functions).
    - **`UvTestMesh`:** an empty UV list means all unset. `layout()` fills
      `unset_uv()` instead of (0, 0).
    - **Compatibility:** `AttrGroup::ensure` compares defaults by bytes. A coord
      column made before this change (default (0, 0)) now conflicts, and
      `create_layout` refuses it. No stored data holds one yet.
    - **Tests:** `test_uv_layout` is split in two, because the new tests took it past
      40 KB:
      - `test_uv_layout_edit` holds the editor tests;
      - `tests/support/uv_layout_check.h` holds the helpers both files share.

## W3a

`uv/chart/` for phase 1.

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

## W3

`uv/metrics/`.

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

## W4

`uv/debug/`.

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
      the low marker. (No longer since W8b: values within 2⁻²⁰ of the range's width
      of an end don't count.)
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

## W5

Case generators.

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

## W6

`uvlab` and the baselines.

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

## W7

Blender comparison runs.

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

## W8

Expectations. **Drafted 2026-12-03 on branch `uv-w8`, and revised after the
fresh-context review of v3 (plan §16: 31 findings, all accepted). The owner accepted
every recommendation in plan §15 on 2026-12-03, so W8 is done.**

- **Code:**
  - `tests/gen/uv_cases/expect.h`, `expect.cc` and six group tables (`expect_gn.cc`,
    `expect_t.cc`, `expect_f.cc`, `expect_sd.cc`, `expect_pc.cc`, `expect_kz.cc`), in
    `ut_uv_cases`: 216 entries over the 62 cases after the review (plan §8.3 has the
    counts).
  - `uv/param/defaults.h`: the triangle classes, policy, acceptance bound, feedback
    rounds, budgets, convergence order, solver tolerances and the soft-pin tolerance.
    Nothing reads it yet.
  - `test_uv_expect`: coverage of every case point, well-formed entries, `Refuse`
    entries' faces, no "match Blender", ordered defaults; and, after the review, every
    point a Blender entry covers is one Blender represents and is solved by all three
    methods in the stored manifest. `--list` prints the table.
  - uvlab: the expected column on the contact sheet, the entries with their reasons on
    each run's page (bold where they rest on the run's kind of evidence), and
    `expected` in `metrics.json`. Nothing is graded.
- **Docs:** plan v3 (the header, §4.4, §4.6, §4.8, §5.3, §8.3, §9–§11, §15, §16); this
  log; the phase 3 file; `docs/uvlab.md`.
- **The review's main changes:** ABF++ clamps weights, not targets; near-degenerate
  stand-ins per recipe; the Exact floor 2⁻²¹·U/h; a feedback round splits every failing
  piece; the convergence order with a stall rule; pin rules; the "no worse than
  Blender" margin of 25 %; the default bound 2.0 / 2.5; W10 split into W10a and W10b;
  W8b; W1b and W1c before W17.
- **Measurements (2026-12-03):**
  - uvlab, default sweep: both baselines (400 runs, 32 MB) in 55 s, against W6's 29 s
    (OI-UV-11); with Blender's three methods (1000 runs, 75 MB) in 98 to 134 s over two runs; the .blend
    meshes in 12.4 s.
  - Eigen's simplicial LDLᵀ, single-threaded, for the wall-time targets (plan §8.3).
  - For the review, Eigen's CG against LDLᵀ on LSCM at 10⁵ triangles (101 246 unknowns):
    7 156–11 893 iterations and 43–78 s with IC(0), 7 450–10 183 iterations and 19–26 s
    with Jacobi, against 0.50 s direct; up to 4.6 % off at a residual of 2⁻²⁰. CG is
    ruled out for XL (plan §8.3, §15 item 25).
  - For the review, the proposed bound against the .blend meshes' layouts, per chart:
    at 1.0 / 2.0, charts holding 94 % of the artists' main-layout triangles fail; at
    2.0 / 2.5, 11 % (plan §15 item 8 has the table).
- **Found while drafting:**
  - Blender's Angle Based and Conformal collapse P1 kind=2's island silently (32
    zero-area triangles, no warning); W7 had noted only Minimum Stretch there.
  - Blender's numbers on F5's non-planar n-gons aren't comparable: it triangulates them
    its own way (`docs/debugging.md`).
  - The local .blend meshes' Blender data was stale after W6's `DegenerateLoop` change
    (Nami, MakeHuman and Toon); regenerated with `blender_compare.mjs --blend`.
  - Packing into [0, 1] costs up to 4.4·10⁻⁴ in `float2` (K2), so Exact is measured
    before packing.
  - K4's parameters can't fit four charts on a page with any padding (plan §15).
  - The artists' own layouts flip triangles (Ace 4, MakeHuman 18), and Blender's Angle
    Based flips 56 to 112 on Ace and MakeHuman.
- **Not built:** the Failed rule for Blender's unsolved islands (plan §15, item 1); the
  zero-length-edge check in `classify_face` (item 5); the heat maps' clamp markers (item
  18); these three are W8b (built, below). K4's density change (item 14, in W16); grading in uvlab
  (phase 3).

## W8b

Follow-ups from W8's review: plan §15 items 1, 5 and 18, all accepted by the owner.

- **Built 2026-12-03 on branch `uv-w8b`.**
- **Blender's failures (item 1):** `tests/uvlab/blender.h`, `.cc`; `lab.cc`.
  - A `blender-*` run with Blender's UVs is Failed in two cases:
    - **Blender warned** that it failed to solve islands (`blender_failed_to_solve`: the
      stored warnings contain "failed to solve"). The warning doesn't say which islands,
      so every chart that isn't already Refused fails, with the stored warning as the
      reason.
    - **An island has zero UV area.** A, the sum of |A_uv| over its judge triangles, is
      0. `uv_area2` is 0 only when the triangle is collinear in float, so this means
      every triangle is. That chart fails as `kZeroAreaIsland` ("zero-area island"). A
      chart without judge triangles has nothing to judge and doesn't fail.
    - When both apply, the warning is the reason.
  - `ChartOutcome::reason` is a `const char *` that outlives the method. So
    `failed_warning(store, key, layout, kind)` returns a pointer into the
    `BlenderStore`, which lives as long as the `Lab`, and uvlab passes it to the
    `BlenderMethod` it binds per run. `BlenderStore::find_run` looks the run up.
  - The UVs are still measured and drawn, so the run's page shows what Blender left.
    Reference and planar are unchanged: neither rule applies to them.
  - **Tests (`test_uvlab_blender`):**
    - T1 p0 is Failed under all three methods, every chart, with the warning as the
      reason.
    - P1 kind=2 (p2) is Failed as a "zero-area island" under Angle Based and
      Conformal, and with the warning under Minimum Stretch.
    - P1 p0 and S1 p0 stay Ok under all three methods.
    - `failed_warning` per case, layout and method, and with no store.
- **Zero-length edges in `classify_face` (item 5):** `topo/face_geom.h`, `builder.cc`,
  `edit/editor_impl_vertex_edge.h`.
  - `loop_has_zero_length_edge(view)` is true when two consecutive points of a loop are
    equal (`lex_compare` = 0). A loop of one point (a closed edge) has no pair. It is
    `classify_face`'s first rule, on the stored vertices (not the curved-edge
    skeleton), and gives `DegenerateLoop`.
  - The builder's own loop is gone: `classify_face` now reports the same
    `DegenerateLoop`, keyed by the face, at the same point in the build. The builder
    has already refused repeated vertices, so equal consecutive points there are
    distinct vertices.
  - `make_face` maps `DegenerateLoop` to `EditCode::DegenerateLoop` on the face, as it
    already did for the other degenerate cases.
  - `set_position` doesn't call `classify_face`, so it runs `loop_has_zero_length_edge`
    over every face at the vertex first, and fails with `DegenerateLoop` on the face.
    - Before, a planar face got `DegenerateLoop` by accident, from the radial re-sort's
      failed half-plane.
    - A move in `test_projected`'s roof got `NonPlanarFace` from a wall checked first,
      and a projected face alone would get `NotProjectable` (`docs/debugging.md`).
  - CSG's three calls (`csg/output.cc`, `csg/repair.cc`) see the new rule too. The
    builder already refused those faces, and every CSG test passes unchanged.
  - **Tests (`test_edit_primitives`):**
    - `test_zero_length_edge` (double and Lattice): a panel corner moved onto its
      neighbour is `DegenerateLoop` on the face, as a bit-identical no-op; a move that
      doesn't reach the corner is Ok.
    - `make_face` over a loop with two coincident distinct vertices is
      `DegenerateLoop`.
    - `classify_face` and `loop_has_zero_length_edge` directly: consecutive equal
      points fail; equal points that aren't consecutive, and a one-point loop, pass.
    - `test_projected`: the roof corner moved onto its neighbour is `DegenerateLoop`,
      no longer `NonPlanarFace`.
- **Clamp markers (item 18):** `uv/debug/colormap.h`, `.cc`.
  - `map_index` sets `clamped` only beyond an end by more than `kClampMarkerTol` (2⁻²⁰)
    times the range's width. The value still takes the end's entry. The ranges are
    unchanged.
  - **Goldens:** one changed, `prism-metric-stretch_l2`. The isometric prism's StretchL2
    values of 1 − 1 ulp no longer light the low marker, so its image is now the same as
    the prism's other metric views, which were already flat. No other golden changed.
  - **Tests:** `test_uv_debug_raster` checks `map_index` at ±2⁻¹⁹ (inside the tolerance on
    [0, 2]) and one ulp beyond it, and StretchL2 at 1 − 1 ulp.
    `test_uv_debug_views::test_legend_rounding` checks that the prism still has values
    below 1, and that both of its markers are empty.
- **The uvlab report** regenerated: generated cases, default sweep, double, all five
  methods. That is 200 rows and 1000 runs, 75 MB, in 92 s.
  - 37 runs moved from Ok to Failed, all `blender-*`:
    - 35 on Blender's warning: T1 p0 and p1, T2 p0, T7 p1 (seeds 1 and 2), C3 p2,
      and C4 p0–p3 and p5, under all three methods; P1 p2 and P6 p1 under Minimum
      Stretch only.
    - 2 as zero-area islands: P1 p2 under Angle Based and Conformal.
  - No other run changed status. Each failed run had a single chart.
  - The statuses are now: `blender-abf` 141 ok, 47 refused, 12 failed;
    `blender-conformal` the same; `blender-minstretch` 140 ok, 47 refused, 13 failed.
    Neither rule applies to `reference` or `planar`.
  - Every island Blender warned about also has zero UV area (all its triangles are
    zero in UV), so the zero-area rule alone would fail the same 37 runs; the warning
    supplies the reason.
  - No other `blender-*` island has zero UV area, so the silent collapse is P1
    kind=2's alone. Some solved Blender runs have a few zero-UV triangles (F5 p4, D6
    p0 and p1: 1 to 8), which the rule leaves alone.

## W10a

The tessellation overlay with in-face Lawson flips, chart frames, triangle classes, and
the expectation evaluator. **Built 2026-12-03 on branch `uv-w10a`.**

- **Code:**
  - `topo/tess_overlay.h`, `.cc` (in `ubertopo_topo`): `TessOverlay<C>` and `flip()`.
  - `uv/param/frame.h`, `.cc` and `uv/param/classes.h`, `.cc` (in `ubertopo_uv`).
  - `uv/chart/chart_set`: the new centre, `ChartBuildCode::TooLarge` with
    `ChartOptions::max_corners`, and `apply_overlay()`.
  - `tests/support/uv_expect_eval.h`, `.cc` (library `ut_uv_eval`);
    `tests/support/tess_check.h` gains `check_tess_tris`.
  - Tests: `test_tess_overlay` (plus `test_tess_overlay_long`, labelled `long`),
    `test_uv_classes` and `test_uv_expect_eval`.
- **The overlay:**
  - It holds a copy of the base `TessCache` (pages are shared, so the copy is
    O(pages)) and never writes it.
  - A face's triangles are cloned into the overlay's arena on its first write. Points,
    coedges and loops stay the base's, because flips change only triangles.
  - Reads go through the overlay: `face(f)`, `triangles(f)`, `cloned(f)`,
    `cloned_count()`.
- **The flip pass (`flip(k, faces, opt)`):**
  - It returns `Stale` if the base isn't current for `k`.
  - Only planar `Ok` faces are flipped (`face_proj_axis(f) < 0`), and only interior
    edges.
  - The test is cot α + cot β < −2⁻⁴⁰·(|cot α| + |cot β|), on 3-D double vectors. It is
    symmetric bit for bit in the two triangles, and an angle of 0 or π is decided by
    its dot product's sign.
  - A flip also needs the quad to be strictly convex: two exact `orient2d_proj` signs in
    the face's tessellation axis, nonzero and opposite.
  - The queue is a min-heap of edges keyed by their corners' ranks, where a corner's
    rank comes from sorting the face's vertices by persistent ID (ties by corner
    index). The order therefore doesn't depend on loop heads or rows.
  - The cap is `flips_per_edge` (64) × the face's interior edges, which is
    (3T − corners) / 2.
  - Faces run in parallel over fixed chunks of 32, and results are written in row
    order. The result is the same at 1, 2 and 8 threads.
  - `FlipReport` gives counts per run and per face (flips, interior edges, edges still
    failing, capped).
- **Chart frames (`frame.h`):**
  - The centre is the box midpoint rounded to a power-of-two grid, replacing W3a's
    mean:
    - E is the box's largest extent, and the step G = 2^(e − 4), where E ∈
      [2^(e−1), 2^e), so G lies between E/16 and E/8.
    - Per axis, the midpoint is rounded to a multiple of G, ties up, computed exactly
      from lo/G and hi/G.
    - A translation by a multiple of G moves the centre by exactly that much, so the
      centred positions, the scale and the frames are bit-identical.
    - A zero extent centres on lo.
  - The scale is still the power of two that brings the mean edge length into
    [0.75, 1.5).
  - The triangle frame (dot/cross form, as in W3a) moved here from `chart_set.cc`. Also
    here: `kahan_twice_area` (Kahan's Heron) and `tri_shape`.
- **Triangle classes (`classes.h`):**
  - Classes are tested in order: NearDegenerate if 2A ≤ 2⁻²⁰·L1², then thin if
    2A ≤ 2⁻⁶·L1·L2. A thin triangle is a Cap if also 2A ≤ 2⁻⁶·L1·L3, else a Needle.
    Everything else is Good.
  - 2A comes from Kahan's Heron on the 3-D lengths of the chart's scaled positions.
  - `classify_tris` runs in parallel.
  - `default_policy(RecipeKind)` gives the table from `defaults.h`:
    - Good: weight 1.
    - Needle and Cap: weight `kThinWeight`.
    - NearDegenerate: weight 0, with a stand-in at `kSpringWeight`. The stand-in is
      `OwnTerm` for linear recipes, `AngleTerms` for ABF and `EdgeSprings` for
      nonlinear ones.
    - Every class keeps a guard row.
- **The evaluator (`uv_expect_eval.h`):**
  - `evaluate(EvalInput, entries, EvalResult&)` gives one verdict per entry: pass, fail
    or not measured, with a message.
  - `EvalResult::failures()` and `text()` print the results.
  - `run_case(run, coord, method, family, out, report)` generates, builds, charts, runs
    and evaluates in one call.
  - `RunReport` carries what the metrics can't see: refusals, pieces and cuts, the
    fallback step, chart count, `nondelaunay`, `cloned` and budget.
  - A claim whose measure isn't supplied is not measured, never passed. Packing and
    probe quantities are not measured until W16 and W18.
  - Exact follows plan §8.3:
    - max log₂σ over Good triangles, normalized, on the stored `float2`;
    - the bound is max(tol, 2⁻²¹·U/h);
    - it also fails on any flipped triangle that isn't near-degenerate.
- **Measurements (2026-12-03, `test_tess_overlay`):**
  - Default sweep, every case point × coordinate type, 569 runs:
    - 263 382 `Ok` faces, of which 34 143 are projected;
    - 70 623 faces tested and 384 flipped, with 384 flips over 110 396 interior edges;
    - the cap bound on no face, and no edge still fails.
  - Heavy points (`--long`, 24 runs, 29 s): 3 994 611 `Ok` faces and 2 712 flips. Again
    no cap bound and nothing still failing.
  - On the cases, the worst face needs 1 flip per interior edge. **The cap of 64 never
    binds there.**
  - A dedicated 64-gon (cocircular in projection, on the plane z = x) needs about 3
    flips per edge: 184, 153 and 168 flips over 61 interior edges in double, float and
    Lattice. A cap of 1 binds on it (61 flips, the face reported capped), and the
    result is still a valid tiling.
  - The loop-head permutation probe gives identical flipped triangles on all 199
    default-sweep runs it applies to, and on the 64-gon.
- **Classes found on G1–G4** (identical in double and float; Lattice holds only the
  first one or two points of each):

  | Case | Points (parameter → class) |
  | --- | --- |
  | G1 (h) | 0.1 Good, 0.01 Needle, 10⁻⁴ and 10⁻⁶ Cap, ≤ 10⁻⁸ NearDegenerate |
  | G2 | all Good |
  | G3 (s) | 0.1 Good, 0.01 to 10⁻⁶ Needle, ≤ 10⁻⁸ NearDegenerate |
  | G4 (ε) | 0.1 Good, 0.01 and 10⁻⁴ Cap, ≤ 10⁻⁶ NearDegenerate |

- **Goldens:** none changed.
  - The new centre leaves every existing test passing, including `test_uv_chart_set`'s
    centre (1.5, 1.5, 0) and scale −6, the debug-view goldens and uvlab's.
  - No W3a or W3 expectation changed.
- **Deviations from the phase-3 file:**
  - Frames stay in W3a's dot/cross form. Kahan's Heron is used for the classes' areas,
    not for the frames.
  - The overlay clones only a face's triangles, not its points or coedges.
  - Excluding faces whose triangles are all near-degenerate (`AllNearDegenerate`) is
    left to W10b's solver scope. The evaluator reads that code from a run report.
  - Added `apply_overlay()`: it rebuilds the chart set's operator triangles from an
    overlay, keeping the judge set.
- **Open:**
  - The flip cap could be lowered (the cases never exceed 1 flip per edge). It is kept
    at 64 until W10b's pipeline runs on the .blend meshes.

## W9a

litestl `solve/`: simplicial LDLᵀ with AMD. **Built 2026-12-04 on litestl branch
`ubertopo/solve-ldlt`, open as litestl PR #31.** The gitlink is bumped once it merges.

- **Files:** `solve/csr.h`, `amd.h`, `ldlt.h` (each with a `.cc`);
  `documentation/solve.md`; `util::Vector::reserve_exact` (its own commit).
- **API:**
  - `CsrView` in `Full` or `Upper` storage.
  - `amd_order` gives the elimination order, ties broken by index.
  - `Ldlt` has `analyze`, then `factorize(a, shift_rel)`, then `solve(b, x, nrhs)`, plus
    `inverse_norm1_estimate`.
  - The statuses are `Ok`, `Singular`, `Indefinite`, `NotFinite` and `InvalidInput`. A
    failed solve zeroes x.
- **Serial throughout.** The golden
  `{0x94567b9cad065f8a, 0xb338ae91bfd1d33d}` is the same on clang-cl, gcc 14, clang and
  clang `-march=x86-64-v3`.
- **Measured** (single thread, best of 5, against Eigen's `SimplicialLDLT`):
  - LSCM at 10⁵ takes 0.57 s against Eigen's 0.52 s; the factorization is 1.10× Eigen's.
    The target is 0.8 s.
  - The Laplacian at 10⁵ (factor plus 20 solves) takes 0.30 s against Eigen's 0.44 s.
    The target is 1 s.
  - At 10⁶, LSCM takes 95 s against 67 s, and the Laplacian 13.5 s against 12.4 s.
- **AMD's fill against Eigen's** is 0.96–1.03 on small matrices, 1.003 at 10⁵ and 1.07
  at 10⁶. Given Eigen's permutation, the symbolic analysis matches Eigen's nnz(L)
  exactly, so the difference is in AMD's tie order alone. W9b replaces AMD at XL sizes.
- **Not built:** skipping zeros in sparse right-hand sides during forward substitution.
  Eigen is faster on LSCM's solve for that reason (0.009 s against 0.013 s at 10⁵).
  Keeping several right-hand sides bit-identical to one then needs care with signed
  zeros.

## W17b

CSG keeps UV layouts (OI-UV-9). **Built 2026-12-04 on branch `uv-w17b`.** CSG now
carries coedge columns, so every layout survives a Boolean. Nothing in CSG knows about
UVs: it applies the editor's propagation events to any coedge column, and the layout's
rules from `add_propagation_rules` do the rest.

- **How a result corner maps to its source** (`csg/provenance.h`, `input.h`):
  - **Reading:** each polygon corner gets a `CornerSource`, in the coedges of its
    operand: `(from, next, t)` means `(1 - t)` times `from`'s corner plus `t` times
    `next`'s, where `next` is `from`'s next coedge on its loop.
    - A vertex is `t = 0`.
    - A point of a curved edge's skeleton is `t` along the run, by length.
    - A T(f) interior point has `from = kNone`.
    - These live in `Input::corner_src`. `Polygon::corners` indexes a polygon's first
      corner there.
  - **Finding:** `find_provenance` gives every corner of every result face a
    `CornerSource` (`Provenance::corners`, by `corner_off`):
    - a point that the face's polygons have is that polygon corner's source. Polygons of
      one face are consecutive, so a whole face, T(f)'s triangles and a joined face's
      pieces are searched together;
    - otherwise, a point on a source edge of the face, between two adjacent corners,
      is interpolated by length. The source edge is found from the result edge on
      either side: its `edge_src`, or any `edge_also`. "Adjacent" means the two
      records are on one coedge's run (same `from`, or one ends where the other
      starts). That is checked on the records, so a chord between non-adjacent
      corners gives nothing;
    - otherwise nothing: the point is inside the face.
  - **Repair:** `read_rounded` hands each rounded polygon the corners of the result face
    it was (`Rounded::provenance`). `compose_provenance` then finds corners as the
    first pass does. Records are always in operand coedges, so nothing needs composing.
  - **Coedges in the complex:** `build_output` maps each corner to the coedge of its
    face that runs from its vertex to the next one (`ElementMap::coedge_of`). That
    coedge is unique even when the Builder rebuilds the loop, and when a vertex appears
    twice in a face.
- **Events** (`csg/attributes.h`, as in `topo/edit/propagate.h`):
  - a corner at a source corner is a `Split` of weight 1, under the split rule. A
    reversed face (a difference's walls) keeps each vertex's corner, which is what the
    editor's `Reverse` does;
  - a corner on a source edge is an `Interp` of the two corners, with weights
    `(1 - t, t)` and the interp rule. With no rule, a column uses its own default
    policy (floats interpolate, other types copy the first);
  - a corner from nothing has the column's default;
  - **edges:** a result edge on edges of several operands (coplanar neighbours, shared
    edges) is a `Merge`. Each part is first split from its edge, then the parts are
    merged with weight 1 each. The default is the editor's: `CopyFirst` when all
    parts are equal, else `WeightedMean` for floats, else `CopyFirst` of the first
    (the old behaviour). `Names` gained `edge_also` and `Provenance` gained `also`,
    which record the other edges. Before this, the first edge alone counted;
  - **custom mixes** (`ColumnRule::custom`) run in CSG now. The sources are gathered
    into a scratch column (`new_like`), the function mixes there, and the results are
    copied back. This works for a merge across operands and for a custom split or
    interp. A merge whose policy is `Custom` without a function copies, because a
    column's own `Custom` mix needs the target group's snapshot. Merges leave columns
    of refs as their first part has them.
- **What each layout role gets:**

  | Role | Kept face (all corners copied) | Face split by the cut | New face on the cut |
  |---|---|---|---|
  | `coord` | bit for bit, NaN payloads included | source corners copied; corners on source edges interpolated (unset if either end is); corners inside unset | it is a piece of the other operand's face: its UVs as in the middle column, or all unset if that operand has no such layout |
  | `pin` | copied | copied at source corners, cleared elsewhere | as for `coord` |
  | `seam` | edges kept: copied | pieces of a seam stay seams; cut edges aren't seams | an edge on edges of several operands is a seam if any is (OR) |
  | `chart`, `page` | copied (face Split) | copied to every piece | the other operand's |

- **Interpolation weight:** `t` is the length from the edge's first corner to the exact
  cut point, over the edge's length. Lengths are computed with `floor_at` 2⁻²⁰, as
  provenance measures are. So a corner's UV is the UV at the exact cut, which can be up
  to half a quantum per axis from the rounded vertex (`test_csg_attributes` measures
  0.71 quanta at most). On a curved edge, `t` is the length along the skeleton polyline,
  not the curve parameter that `split_edge` is given.
- **Evaluation key:** it now hashes each rule's `interp` and `merge` policy and whether
  it has a custom function. `kEngineVersion` goes to 3, because results now carry
  coedge columns and merged edges.
- **Tests:**
  - `test_uv_csg` (new) checks every corner and edge of the result against the
    operands by position. It covers a union and a difference of two unwrapped boxes,
    a tunnel (walls on the cutter's edges; a cutter without the layout, and one with
    another layout), the OR merge of two boxes side by side (without the rules, the
    first operand's value wins), and a result that rounding repairs. CSG runs on
    `Lattice` only, so there is no double or float variant.
  - `test_csg_attributes` adds:
    - `test_corners`: 300 random trees with an int and a double-per-axis coedge column
      (not UVs). Half of them don't refine the quantum, so 14 results are repaired;
    - `test_merged`: an edge merge with the default, a conserved `Sum` rule, a custom
      max mix, and a custom split mix on coedges.
- **Open:**
  - a joined face (repair) finds corners only among the polygons of the face its
    source polygon was. Pieces that came from another face with the same root get
    unset corners;
  - a corner where the cut only touches a source edge at a point (the face's neighbours
    there are both cut edges) is taken as inside: unset;
  - in a repair round, read_rounded keeps one source edge per point pair. The other
    edges of points that merged are lost to `also`.

## W1b

The shared cache's extras (plan §4.3 "Changes without an editor", `changed_since`).
**Built 2026-12-04 on branch `uv-w1b`.**

- **Files:** `topo/tess_cache.h`, `.cc`; `topo/tess_refresh.cc` (new: `refresh`, its
  keys, the parallel flattening); `topo/face_skeleton.h` (`flatten_edge_points`,
  `Skeleton::set_interior`). Tests: `test_tess_refresh` (new), refresh in
  `test_tess_cache_road`, and `dcc/test_dcc_tess_refresh` (new, labelled long) against
  dcc's Spatial. The fixtures shared with `test_tess_cache` moved to
  `tests/support/tess_cache_fixtures.h`.
- **API added to `TessCache`:**
  - `refresh(k)` → `TessRefresh` (`full`, `dropped`, `compacted`, `rebuilt`, `changed`,
    `flattened`);
  - `changed_since(g)` → `TessChanges` (`all`, `changed`, `added`, `deleted`,
    `generation`);
  - `drop()`; `born(f)`;
  - `TessFace::box_min`, `box_max` and `normal`.
- **The per-face key** is the surface ref, `face_proj_axis`, the gathered stored loop
  points (one per coedge, bit for bit) and offsets, whether the loop walk closed, and per
  coedge its row, `edge << 1 | sense`, and its edge's flattening generation. It is taken
  with `FacePoints::gather(k, f)`, which flattens nothing.
  - The keys of every row are rebuilt on each refresh into flat arrays and compared with
    the last ones; that costs well under 1 ms on the daylit road.
  - A face whose key changed is triangulated again and then compared with its entry as
    `update` does, so `changed` lists only real changes.
- **The per-edge flattening cache** keeps each edge's points from `flatten_edge_points`,
  keyed on the curve ref, `.e.range` (bit for bit) and, for a curved edge, its end
  positions. A changed key gets a new generation at once; the edge is flattened again
  only when a face that is rebuilt reads it, so wires aren't flattened.
  - The flattenings are handed to a fresh `Skeleton` with `set_interior`, so T(f) comes
    out bit for bit as `build()` makes it. Ids differ, but no entry stores ids.
- **Drop rules:** the keys are dropped, and the cache built from nothing (`full`,
  `dropped`, "all"), when `k.geom.ref_version()` or the version of `.g.skeleton_tol`
  moves. An intern moves neither. A refresh returns at once when neither moved and the
  refresh's own `tess_stamps` snapshot is unchanged. It keeps its own snapshot rather
  than reading `current()`, which an `update` may have made true.
- **Generation bookkeeping:** `TessSlot` gained `born`, the generation at which the row
  gained its entry, so it is now 40 bytes (it was 32).
  - `changed_since(g)` reads every slot whose generation is above g. A row with no entry
    is `deleted`; a row born after g is `added`; any other row is `changed`.
  - It answers "all" if the cache isn't built, if g is below `rebuilt_at()` (after a
    build, a refresh or update that built, `drop()`, or a compaction), or if g is above
    `generation()` (not this cache's).
  - `drop()` moves the generation and sets `rebuilt_at()`, so "all" holds at once, not
    only after the next build.
- **Box and normal:** each entry starts with a 72-byte head (for double: the normal as
  three doubles, then the box as two points). The normal is half the sum of the
  triangles' cross products, taken about the first position. A face without triangles
  (`NoTess`) uses its loops' Newell sum instead. The test checks the two agree to
  rounding on every face with triangles, holes and heightfield faces included.
- **Parallel flattening, also in `build()` and `update()`:** the curved edges of the
  faces being built are flattened in parallel, then handed to the skeleton in a fixed
  order. Each thread pulls the next edge from an atomic counter, because fixed bands left
  threads idle (`docs/debugging.md`). The bytes are the same at 1, 2, 4 and 12 bands.
  - Interior-point sampling (`Skeleton::face_points`) is still serial: about 0.17 s of
    the first fill on the daylit road.
- **Measured** on the daylit road (clang-cl Release, 4 bands, two other builds running;
  three runs, low–high):
  - `build` 720–770 ms, down from 1.66 s before W1b on the same machine (W1
    measured 1.74 s). `FaceBvh::build`, which still flattens serially,
    took 1.76–2.08 s. An `update` of every row with nothing changed took 0.70–1.07 s
    (2.56 s before).
  - **First fill:** `refresh` 670–720 ms, against 1.91–2.23 s for Spatial's refill plus
    its T(f) at the first Face query. In the road test, `refresh` took 695–793 ms.
  - **Drag** (best of 6 ticks, moves and undos, through the block's editor):
    - the bench's middle vertex: 0.89–1.01 ms for `refresh`, against 1.82–1.90 ms for
      Spatial (a 1.39–1.47 ms refill, then T(f));
    - a terrain grid vertex: 1.14–1.26 ms, against 3.17–3.35 ms (a 2.61–2.73 ms refill).
    - In both cases `rebuilt` is exactly the set of faces Spatial made again: 2 faces for
      the middle vertex, 4 for the grid vertex. 3 and 4 curved edges were flattened.
  - A refresh with nothing changed takes 3–6 µs (the stamp check).
- **What changed from the plan:**
  - `rebuilt` is empty when `full`.
  - A cache that has no keys refreshes by triangulating every row and comparing. Such a
    cache is either built by `build()` or a copy, since copies drop the keys to stay
    O(pages). It reports exactly what changed, not "all".
  - `update` forgets the keys of the rows it is given, so mixing it with `refresh` stays
    correct.
  - `added` also lists a row deleted and made again since g, so that a reader drops
    what it held for that row. `deleted` also lists a face made and deleted since g,
    which that reader never saw. Exact lists would need each row's history; these
    lists are supersets that need no history.
  - A collect or tolerance drop rebuilds everything, as §4.3 says. Comparing entries
    after a drop would cost the same and give an exact list. That alternative is open
    if renderers find "all" after a collect too costly.
- **Tests:**
  - The first refresh is bit for bit a `build()` (`same_as`), at 1, 2, 4 and 12 bands,
    on curved and heightfield fixtures. The same holds after an edit.
  - A vertex move triangulates and reports exactly the faces at the vertex. The face's
    box then holds the vertex's new position.
  - A face deleted and made again with new coedge rows is reported with its new map,
    while its positions and loops match. The case is a box edge split that takes the
    freed coedge rows.
  - Two readers at different generations get exact answers against snapshots, across
    a split edge, a deleted face, a split face whose new face takes the deleted row,
    and an undo.
  - Every "all" trigger at this layer answers "all": the first build, `build()`, an
    update or refresh that builds, `drop()`, `compact()`, an update that compacts, a
    collect or tolerance drop, and a generation from the future. An ordinary refresh,
    an update and an undo give exact lists.
  - A new curve interned and set doesn't drop the keys and flattens one edge. A collect
    plus an intern that reuses the freed slot for the mirror arc (the same ref and
    range) drops them.
  - Moving the arc's end vertex onto its last flattening point drops that point.
  - Three mutations were each caught: no coedge rows in the key, no end positions in
    the edge key, and no drop on `ref_version()`.
- **For W1c:**
  - The editor's "all" triggers (Global marks, `rebuild_if_used`,
    `invalidate`/`check_index_stamp`) are `EditTess`'s to wire. It calls `build()` or
    `drop()`, which this work item tests.
  - `update` has no `given_above` threshold for switching to a full build. W1c decides
    whether `EditTess` needs one now that `update` flattens in parallel.
  - `changed_since` is O(rows()). A per-slot-page maximum generation would let it skip
    unchanged pages, if a reader needs that.
  - A generation means something only for the cache that gave it, and for that
    cache's copies. A reader that switches to another cache instance must start from
    0. Only generations above the current one are caught.
  - `TessOverlay::face` returns the base entry's box and normal for a flipped face. The
    vector area is unchanged by flips, but the sum's rounding may differ.
  - Spatial still keeps its own T(f) and keys. Moving it onto the editor's cache is
    W1c.

## W1c

One triangulation cache for its readers (plan §4.3 "Copies of T(f)" and "Editor
integration", OI-UV-5). **Built 2026-12-04 on branch `uv-w1c`.**

- **What the code settled:**
  - **`EditTess`** (`topo/edit/editor_tess.h`, new) is the editor's one `TessCache` and
    its only updater. It takes every hook `EditBvh` had:
    - the marks from `touch`, `alloc` and `restore`;
    - the three `rebuild_if_used` sites;
    - `invalidate` from `check_index_stamp`, which drops the cache;
    - Global marks, which build in full.
  - **The flush order** is `EditTess`, then `EditGrid` or `EditBvh`, each reading the
    flushed cache. `EditBvh` keeps the cache generation it last read and passes
    `FaceBvh::update` the rows of `changed_since` (changed, added, deleted). `EditBvh`
    has no marks of its own any more.
  - **`FaceBvh`** builds and updates from a current `TessCache`; a cache that isn't
    current is refused by `update`, and `build` makes a private one. `build(k)` without
    a cache stays, for tests and `same_as_fresh`. `append_blocks` and
    `build_from_blocks` are public, so a test can build the tree from T(f) made another
    way.
  - **`given_above` is removed.** It existed so that FaceBvh didn't triangulate the
    given faces before deciding on a full build; the cache does that work now.
    `full_above` (on the faces whose blocks changed) stays.
  - **The bounds signal:** `TreeletUpdate::moved` lists the treelets whose box or
    liveness changed (ascending IDs), and `bounds_changed` says whether the whole box
    changed. `BvhUpdate::bounds_changed` carries it, and `FaceBvh::bounds()` gives the
    box (empty: lo above hi). The editor's `face_bvh_bounds_version()` moves whenever a
    build or update changes the bounds. For coredcc one FaceBvh is one tree.
  - **`FaceGrid`** keeps its cells, per-triangle boxes and a `curved` flag (an entry
    corner that isn't a vertex). It reads triangles by index from the cache.
    - `Rec::tris` is gone.
    - The large-face contact test maps a corner to its vertex through the entry's
      coedge map (`k.start_vert`). Curved faces still go through the skeleton ids, as
      before.
    - `TessFace::is_vertex(i)` is new.
  - **Validation:** `ValidateFilter::tess` passes the editor's cache to filtered
    validation. `face_checks_and_tris` and `Region0Winding` read it, and fall back to
    `FaceTess` or a private cache when none is given. `SideWinding::add` takes a
    `TessFace`.
  - **`FrozenCaches`' T(f) copy** (`tri_off`, `tris`) is deleted, with its pass in
    `freeze()`, the journal's accounting and `test_topo_freeze`'s count.
  - **dcc:**
    - `ComplexBlock::tess()` flushes the editor's cache on the owning thread.
    - Spatial keeps a const copy of it (`SpatialCache::tess`, O(pages)) taken at each
      refill. `FaceEntry` and its keyed refill are gone.
    - `FaceShapes` gives a face's triangles, or its loop segments from the stored
      positions and `loop_off` for `NoTess`.
    - The counters are now `fills` and `edge_flattens`.
  - **`TessCache::update` keeps keys (not in the plan; needed for the drag time):**
    - It reuses refresh's per-edge keys and flattenings for the edges of the rows it
      is given.
    - It keeps a per-face key for each row it writes, and skips a row given again
      whose key is unchanged. The editor's marks name 6 and 12 faces for drags that
      change 2 and 4, because `set_position` writes other columns of nearby edges and
      coedges.
    - `TessUpdate::triangulated` counts the rows triangulated again.
    - The keys go with `build`, `drop`, a collect and a tolerance change. `refresh`
      erases `update`'s keys for the rows it writes. At most 65536 row keys are kept;
      past that they are dropped, which only costs work.
  - **Spatial's edge chains** still flatten their own edges, because wires aren't in
    any face's entry. They now do it in parallel, with `topo/for_each_pulled.h` (new,
    moved out of `tess_refresh.cc`).
- **Measured** on the daylit road (clang-cl Release, 4 bands). The machine was quiet,
  and before and after ran back to back, three runs each, low–high:
  - **Drag:** Spatial's refill now includes the editor's flush. Best of 6 ticks, moves
    and undos:

    | Vertex | Before W1c | After W1c | Flush part | `refresh` alone |
    |---|---|---|---|---|
    | Middle (2 faces) | 1.80–1.87 ms | 1.26–1.51 ms | 0.67–0.81 ms | 0.90–1.01 ms |
    | Terrain (4 faces) | 3.20–3.30 ms | 1.64–1.83 ms | 0.97–1.10 ms | 1.20–1.27 ms |

    - The editor's update makes again exactly the faces `refresh` finds changed.
  - **First fill:** 1.06–1.13 s, against 1.79–1.92 s before. The editor's cache build
    is 0.65–0.68 s of that.
  - **FaceBvh build:** 88 ms from a built cache, against 1.93 s as before W1c (FaceTess
    face by face). The tree is the same, byte for byte.
  - **Under load, before the fixes,** the drag took 3.1–7.0 ms and the first fill
    2.4–3.0 s (`docs/debugging.md`).
- **Tests:**
  - `test_bvh`, `test_tess_cache_road`: every tree built from the cache is `same_as`
    one built as before W1c (`tests/support/bvh_legacy.h`): models at five treelet
    sizes, a pentagram, curved edges, the daylit road. A stale cache isn't used.
  - `test_bvh_update`: after every random update, `moved` names exactly the treelets
    whose box or liveness changed, and `bounds_changed` exactly a change of the whole
    box. Over three runs, 52 treelets moved and 5 updates moved the bounds; none was
    wrong.
  - `test_edit_bvh`:
    - the random runs check `tess_consistent()` as well;
    - an attribute-only edit and its undo make no entry again, rebuild no treelet and
      leave the bounds version alone (double and Lattice);
    - a lone triangle's vertex move makes exactly that face again.
  - `test_tess_refresh`:
    - `update`'s keys skip unchanged rows;
    - a row `refresh` wrote isn't skipped on `update`'s old key;
    - a collect that reuses the curve's slot and a tolerance change are both caught
      through `update`.
    - Two mutations were each caught: no drop on `ref_version`, and no erase in
      `refresh`.
  - `test_dcc_tess_refresh` (long): the editor's update equals `refresh`'s changed
    list on every tick, and Spatial's copy equals the editor's cache. The test reports
    the times above.
  - `test_dcc_spatial`, `test_dcc_region`: these suites are unchanged except where they
    read the removed `FaceEntry`. `entries_fresh` now compares the copy with a fresh
    build.
  - **Runs:** the whole `-LE long` suite passes (106 tests), and so do the long tests
    `test_tess_cache_road`, `test_dcc_tess_refresh`, `test_edit_random`,
    `test_dcc_random`, `test_topo_determinism`, `test_road_terrain` and
    `test_daylit_road`.
  - Once, in a `ctest -j4` run, `test_edit_bvh` failed without its output being kept.
    It passed alone three times, and six times under load
    (`--repeat until-fail:6`), and in the next full run.
- **Deviations from the plan:**
  - `TessCache::update` keeps keys, and Spatial's edge flattening runs in parallel; both
    were needed to keep the drag and the first fill within Spatial's old times.
  - The render source lives in forgedcc and wasn't changed here. It still runs
    `FaceTess` itself; its `FaceTess`/`Skeleton` signatures are unchanged.
    `ComplexBlock::tess()` is there for it.
  - A `Global` mark rebuilds the whole cache for any global column write, not only
    `.g.skeleton_tol`. This is conservative; today no editor path writes the global
    group.
- **Open questions:**
  - Should forgedcc's render source move onto `ComplexBlock::tess()`? That would remove
    the last second triangulation in dcc.
  - `ComplexBlock::tess()` is const and flushes through a `const_cast` on the block's
    editor, as Spatial's cache is mutable state behind a const block.
  - `point_on_face` and `add_region_sides` in validation still make their own T(f). They
    were out of W1c's scope.
  - `changed_since` is still O(rows). In the drag it is part of the 0.7–1.1 ms flush, so
    no per-page maximum was added.
  - `for_each_pulled` is general-purpose and could move to litestl.
  - The one `test_edit_bvh` failure under `ctest -j4` wasn't reproduced. Its copies test
    queries from another thread, so it may be timing-dependent.
  - Spatial's edge chains could take their flattenings from the cache's edge keys and
    flatten only wires, which would halve the first fill's flattening.

## W10b

LSCM, Tutte, pins and anchors, acceptance, and the first phase-3 stages in uvlab and in
the table's family tests. **Built 2026-12-04 on branch `uv-w10b`.**

- **Code (all in `ubertopo_uv`, which now links litestl's `solve`, `detmath` and
  `predicates`):**
  - `uv/param/pins.h`, `.cc`: `compare_sq_dist`, `find_anchors`, `fit_similarity`,
    `PinMode`, `PinPlan` and `plan_pins`.
  - `uv/param/lscm.h`, `.cc`:
    - `LscmOptions` (policy, `principal_axes`, budget, `pivot_rel`, `soft_pin_weight`);
    - `chart_areas`, `place_unpinned`, `mean_term_weight` and `lscm_chart`;
    - `LscmMethod`, the uvlab method "lscm".
  - `uv/param/tutte.h`, `.cc`:
    - `TutteWeights` (Uniform, MeanValue) and `TutteOptions`;
    - `tutte_outer_loop` and `tutte_chart`;
    - `TutteMethod`, the methods "tutte" (mean-value) and "tutte-uniform".
  - `uv/param/accept.h`, `.cc`: `AcceptOptions`, `count_flips`, `accept_charts` and
    `run_single_stage`, the driver both stages share. It runs charts in parallel in
    fixed chunks of 16, refuses charts that aren't disks as NotDisk, writes `float2`
    world UVs, then runs acceptance.
  - `uv/param/methods.h`, `.cc`: `param_methods()` and `find_method(name)`, which
    covers the baselines and the phase-3 stages.
  - `uv/param/method.h`, `.cc`:
    - `MethodTraits::param`;
    - `ParamCode` (NotDisk, PinsCoincide, PinsUnmet) and `AcceptCode` (Ok, NotSolved,
      NotFinite, NotConverged, Flipped, ZeroArea, Overlaps, OverBound);
    - a per-chart `ChartReport` in `MethodOutput::report`, and `MethodFlips`;
    - `build_method_chart_set<C>`: the chart set in the method's mode. For a `param`
      method it also applies the AllNearDegenerate exclusion and runs the flip pass
      (`TessOverlay`, `apply_overlay`).
  - `uv/chart/chart_set`:
    - `ExcludeCode::AllNearDegenerate`, with
      `ChartOptions::exclude_near_degenerate` (off by default) and `near_degenerate`;
    - `ChartSet::exclude_near_degenerate`, which records whether the set was built
      with the exclusion;
    - `ChartSet::uv_id`: the persistent ID of each UV vertex's source vertex, for
      tie-breaks.
  - `uv/param/defaults.h`: `kSoftPinWeight`, `kTutteResidualRel`, `kTutteKrylov` and
    `kTutteRestart`.
  - `uv/metrics/overlap.cc`: a performance fix only (see Measurements).
  - Tests and tooling:
    - `tests/support/uv_family_test.h`: the family sweep with known failures;
    - `tests/support/uv_expect_eval`: `run_case` builds through
      `build_method_chart_set`, derives a `RunReport` from a stage's output
      (`report_from_output`) and keeps its output (`CaseKeep`);
    - `test_uv_expect_lscm` and `test_uv_expect_tutte`, plus `_long` variants
      labelled `long`;
    - `test_uv_pins`;
    - uvlab grades `lscm` and `tutte`.
- **What the code settled:**
  - Anchors are the farthest pair of boundary UV vertices, compared exactly:
    - the squared distances are exact expansions on the centred, scaled positions;
    - exact ties go to the smaller (min ID, max ID) persistent-ID pair, then to the
      smaller UV vertices;
    - the anchor with the smaller ID comes first;
    - a box-centre bound in double, with a 2^-30 margin, prunes the pairs.
  - Pin plan:
    - hard pins at one point keep the one with the smallest persistent ID, and the
      rest are dropped and reported as PinsCoincide;
    - two or more distinct hard pins make the chart Pinned, and soft pins don't count
      (see Open);
    - otherwise hard and soft pins merge: two or more distinct points make the chart
      Pinned (soft pins become least-squares terms), one makes it Translate, and none
      leaves it on Anchors.
  - Reflection: three or more hard pins that aren't collinear (exact `orient2d`)
    trigger the test. The chart is solved once on anchors, and the best
    orientation-keeping and best reflecting similarity are fitted to the targets. If
    the reflecting fit is strictly better, v is negated in the targets and in the
    result, and the chart is reported mirrored. Acceptance then checks flips against
    orientation -1.
  - Unpinned placement: anchors at (0, 0) and (d, 0) in the scaled frame. Then the
    layout is scaled so its UV area equals the 3-D area of the judge set, optionally
    rotated to principal axes (off by default), and centred on its box midpoint. Tutte
    uses the same placement.
  - Translate solves the chart as unpinned, then moves it so the pin lands on its
    target bit for bit.
  - Units: the solve runs in the chart's scaled frame, and the result is scaled back by
    a power of two. A hard pin's stored `float2` is therefore its target, bit for bit
    (`test_uv_pins` checks this in double, float and Lattice).
  - Near-degenerate stand-in (Linear recipe): the triangle keeps its own conformal
    term, with `s = 1/L1` in place of `1/sqrt(2A)`, at `kSpringWeight` times the
    chart's mean term weight.
  - Tutte:
    - the outer loop is the longest by 3-D length (ties to the loop holding the
      smaller persistent ID);
    - the circle starts at the vertex with the smallest ID, with angle `2 pi s / L`
      through `detmath::sincos` and radius `L / 2 pi`;
    - each other loop is filled with a fan to a virtual vertex at its mean;
    - mean-value angles are clamped to `[abf_min_angle, pi - abf_min_angle]` at caps
      and near-degenerate triangles only.
  - Acceptance order: NotFinite, NotConverged, Flipped, ZeroArea, Overlaps
    (self-crossings or touches, or a truncated test), then OverBound (normalized
    angle p95 ≤ 2.0, area p95 ≤ 2.5). A rejected chart is Failed and keeps its UVs.
  - The runner prepares the chart set (exclusion and flip pass), not the stage,
    because `ComplexBase` has no coordinate type. uvlab therefore keeps a third
    chart-set slot for the stages.
- **Measurements (2026-12-04, Release, clang-cl):**
  - LSCM, default sweep:
    - 569 runs in 26 s; 816 entries pass, 0 fail;
    - 34 entries not measured, all ProbeDiff (N2 p3, F3 p1);
    - floor clean;
    - charts: 34,015 accepted and 48 refused as NotDisk. 55 rejected: 8 Flipped (D6
      h=4, C2 kind 1, T2 in float), 26 Overlaps (G2 d ≤ 1e-8, D4, D5 kind 1, F4, T9,
      G6) and 21 OverBound (D2, D4 H=64, T2, T11);
    - at most 2 direct solves per chart.
  - Tutte (mean-value), default sweep:
    - 569 runs in 35 s, uniform weights included; 274 entries pass, 0 fail;
    - 3 known failures (F5, Lattice; see below) and 34 ProbeDiff not measured;
    - floor clean;
    - charts: 33,788 accepted. 279 OverBound: every square-ish chart, because a square
      mapped onto a circle has angle p95 near 2.3 (P1–P8, S1–S5, K3, K5). 3 Flipped:
      D5 kind 0 turns=100, a long spiral whose boundary on a big circle rounds in
      `float2`;
    - at most 96 Krylov iterations per chart (both coordinates), against a budget of
      400.
  - Tutte, uniform weights: no table entries; floor clean. The preconditioner is the
    system, so it takes 0 iterations.
  - Long sweep (`--long`): LSCM 27 of 27 entries pass, Tutte 12 of 12, floor clean.
  - Pins (`test_uv_pins`):
    - `find_anchors` agrees with brute force on 24 charts with many exact ties (G1,
      F5, D1, N3, C1, T4, G5, F6);
    - the anchors keep their persistent IDs under axis permutations, a translation and
      power-of-two scales;
    - 54 pin-plan runs over S5 and P1–P8;
    - principal axes put a turned 1 × 8 strip's long side on u (sxy / trace 3.6e-18,
      against 0.11 without).
  - uvlab: two runs of `--cases=P,F5,G6,D1,K1 --methods=lscm,tutte,tutte-uniform` in
    all three coordinate types give identical bytes.
  - Overlap test: single stages leave every chart at the origin. On K1 at n = 100
    (10,000 charts) that made the self-overlap pass O(n²) and the run hung. The inner
    loop now stops at the first segment of another chart (a cell's entries are in chart
    order), and the run takes 2.6 s. The evaluator's cross-chart overlap test on the
    stacked charts takes another 5 s (`docs/debugging.md`).
- **Failing table entries:**
  - F5 points 2, 3 and 4 (the planar 8-, 64- and 1000-gons), Tutte, Exact, in Lattice
    only:
    - measured max log2 sigma 2.8e-4, 3.0e-2 and 2.74, against bounds of 6.1e-5,
      9.8e-5 and 3.9e-3;
    - cause: the Lattice build snaps the unit polygon to the 2^-13 m quantum, so its
      sides differ by about a quantum, more than Exact's 2^-14. The snapped polygon
      isn't regular, and arc-length placement on a circle can't reproduce it. LSCM is
      exact on the same input;
    - `test_uv_expect_tutte` lists them as known failures (a known failure that passes
      is an error, so the list can't go stale).
- **Deviations from the phase-3 file and the plan:**
  - Tutte's mean-value system isn't symmetric, so it isn't solved by a direct solve
    (the plan's `kDirect`). It uses restarted GMRES(16), right-preconditioned by the
    LDLT of the symmetrized system.
    - It stops when the residual relative to |b|, or the componentwise backward error,
      is at most 2^-32.
    - Iterations are capped at 200 per coordinate.
    - Uniform weights need no iteration.
    - The new defaults are `kTutteResidualRel`, `kTutteKrylov` and `kTutteRestart`.
  - AllNearDegenerate is decided at chart-set build, on world double positions,
    behind an opt-in flag. A face at the threshold could classify differently than its
    in-chart triangles.
  - The flip pass runs in `build_method_chart_set`, which the runner calls, not inside
    the stage.
  - `uv/metrics/overlap.cc` (W3) changed for speed. Results are unchanged.
- **Open (for the owner):**
  - F5 points 2–4 in Lattice: should the Tutte Exact entry be limited to double and
    float, or its tolerance widened by the lattice quantum? The table is unchanged.
  - Is GMRES for mean-value Tutte acceptable, or should Tutte use only symmetric
    weights (uniform, or symmetrized mean-value) so the plan's direct solve holds?
    Symmetrizing loses linear precision, and the N3 entry depends on it.
  - Should single stages apply the distortion bound? With it on, plain Tutte rejects
    every square-ish chart (279 charts on the default sweep). Tutte+SD (W12) is the
    stage that should repair them.
  - Soft pins are ignored when there are two or more hard pins (the literal reading of
    §4.6). They are reported as PinsUnmet when left unmet.
  - The near-degenerate stand-in's normalization `s = 1/L1`, and the soft-pin weight
    1.0, are W10b's choices. The plan gives no numbers.
  - Mean-value angles are clamped at caps and near-degenerate triangles only.
  - litestl's `solve/` has no nonsymmetric solver (only LDLT). The GMRES in `tutte.cc`
    is general-purpose and is a candidate for litestl, as a Krylov strategy or a
    standalone solver. Done: litestl #34 (`solve::gmres`, a standalone function with
    `Ldlt` as preconditioner), merged as 36a86c2; `tutte.cc` calls it, and Tutte's
    UVs and iteration counts are bit-identical on the default sweep.

## W11

ABF++: the angle stage, its constraint set and the LSCM-like reconstruction, graded
against the table and in uvlab. **Built 2026-12-04 on branch `uv-w11`.**

- **Code (in `ubertopo_uv`):**
  - `uv/param/abf.h`, `.cc`:
    - `AbfOptions` (the AbfAngles policy, budget, `pivot_rel`, `regularize`,
      `regularize_retries`, `residual_abs`, and the reconstruction's `LscmOptions`);
    - `AbfAngles`, the angle stage's outcome (targets, solved angles, interior
      vertices, iterations, factorizations, regularizations, convergence, violation);
    - `abf_true_angles`, `abf_angles`, `abf_frame` and `abf_chart`;
    - `AbfMethod`, the uvlab method "abf";
    - internally `AbfAngleKind` (one residual row per angle, with a step limit that
      keeps it in (0, pi)) and `AbfConstraints` (a `solve::ConstraintSet`).
  - `uv/param/lscm.h`, `.cc`: `lscm_chart` takes optional replacement frames, one per
    operator triangle of the chart. LSCM itself is unchanged.
  - `uv/param/method.h`: `ChartReport::regularizations`.
  - `uv/param/defaults.h`: `kAbfResidualAbs`.
  - `uv/param/methods.cc`: "abf" is the fourth phase-3 stage.
  - Tests and tooling: `test_uv_expect_abf` (and `_long`, labelled `long`),
    `test_uv_abf`; uvlab grades `abf` on the ABF++ family; the family sweep prints
    each unsolved chart's reason with `-v`.
- **What the code settled:**
  - Variables: three angles per operator triangle (the flip pass's triangles, P3), in
    corner order. Targets are the true 3-D angles, atan2(|e1 × e2|, e1 · e2) through
    `detmath`. The start is the targets, moved at least 2^-40 inside (0, pi), because a
    collinear or collapsed triangle has angles of exactly 0 or pi.
  - Energy: ½ w (α − β)² per angle, w = class weight / max(β, kAbfMinAngle)². Class
    weights come from the AbfAngles policy: 1 for good triangles, kThinWeight for
    needles and caps, and kSpringWeight × the chart's mean class weight for
    near-degenerate ones (their own angle terms, the stand-in).
  - Constraints: a sum of π per triangle; per interior vertex, a sum of 2π and the
    wheel condition. An interior vertex is one on no boundary loop whose triangles
    form one closed fan; any other vertex gets no constraints.
  - The wheel condition is in log form, Σ log sin(next) − log sin(prev) = 0, as in
    linear ABF, not ABF++'s product form. Its Jacobian is cot α, so with the weight
    1/α² the reduced matrix's entries stay of order 1 at small angles.
  - Step: the solver core's Newton strategy with a constraint set (SQP), ABF++'s
    elimination inside `AbfConstraints::step`. The Hessian is the energy's diagonal
    (the constraints' curvature is dropped, as in ABF++). The triangle multipliers are
    eliminated in closed form; the reduced matrix, of size 2 × interior vertices, is a
    sum of per-triangle 6 × 6 blocks, assembled serially in triangle order into an
    Upper CSR pattern built once.
  - The reduced matrix is scaled to a unit diagonal before LDLT. Unscaled, the wheel
    rows of small angles (cot² up to 2^40) set the largest diagonal, so LDLT's
    relative pivot test could call ordinary rows singular, and a shift of 2^-30 × that
    diagonal would swamp them. On the sweep it changes no entry's verdict (below).
    On a Singular or Indefinite factorization (S is positive semi-definite, so a
    negative pivot is rounding) it is regularized by kRegularize × its largest
    diagonal, ×2^10 per retry, at most kRegularizeRetries times, then refined twice
    against the unshifted matrix.
  - Convergence: the solver core's tests, plus the absolute floor kAbfResidualAbs =
    2^-32 on max(stationarity, |C|∞). An exact chart starts at rounding noise
    (stationarity about 2^-38 after the weights), which the relative tests can't
    reduce by 2^-30.
  - An exact start (every angle its target and |C|∞ within the floor: planar and
    developable charts) is converged without calling the solver. The SQP would factor
    the reduced matrix once only to confirm it: on Z1's planar 10^6 grid that took
    46 s of 113.
  - Reconstruction: `lscm_chart` with each operator triangle's frame from its solved
    angles by the law of sines, scaled to the 3-D area. LSCM's coefficients s·(x1, x2,
    y2) don't depend on the frame's scale, so the scale only keeps the frames in the
    chart's units. Pins, anchors, soft pins, reflection detection and placement are
    LSCM's. A near-degenerate triangle keeps its 3-D frame (the Linear recipe's
    stand-in). So does a triangle whose solved angles would make a near-degenerate
    frame, which only happens when the angle stage failed (see the debugging guide).
  - Budgets: the angle stage reports against kAbfNewton (30, 120), and each
    reconstruction solve against kDirect, as LSCM's do. `rep.converged` is the angle
    stage's and the reconstruction's together.
- **Measurements (2026-12-04, Release, clang-cl):**
  - Default sweep:
    - 569 runs in 28.7 s (LSCM: 26 s); 849 entries pass, 0 fail, 0 known failures;
    - 34 entries not measured, all ProbeDiff (N2 p3, F3 p1);
    - floor clean.

    | Charts | Count | Cases |
    |---|---|---|
    | accepted | 34,006 | |
    | refused NotDisk | 48 | as LSCM |
    | NotConverged | 12 | T11 (both rooms, all three types), D2 r=0.01 double, D6 h=1 (all), D6 h=4 double and float |
    | Flipped | 6 | T2 seams=1 float (1), D2 r=0.0001 double (154), D6 h=4 Lattice (16), C2 kind=1 (4, 2, 4) |
    | Overlaps | 25 | G2 d ≤ 1e-8, G6, T2 seams=1, T4, T9, F4, D5 kind=1 |
    | OverBound | 21 | D2 r ≥ 0.001 (and r = 0.01 in float and Lattice), D4 at every H, Z1 kind=1 |

  - The angle stage took no iteration on 33,970 of the 34,070 solved charts (exact
    starts). The others converged in 1–8 iterations, except the 15 charts of T11, D2
    r=0.01 and D6, which used up to 30. At most 31 iterations a chart, angle stage
    and reconstruction together.
  - Regularization: only on those 15 charts (11–22 retries in a solve, as an angle
    goes to 0). No converging chart of the sweep regularizes: as far as the cases
    show, the constraints are independent wherever the angles are valid.
  - Long sweep (`--long`): 24 runs in 18 min, 27 of 27 entries pass, floor clean. Charts: 15
    accepted, 3 Overlaps (D5 kind=1 turns=1000), 6 OverBound (Z1 kind=1). Times per
    run, including the build and the evaluator:

    | Case | Triangles | Iterations | Seconds (double / float / Lattice) |
    |---|---|---|---|
    | Z1 kind=0 (planar grid) | 10^5 | 0 | 1.9 / 1.8 / 1.8 |
    | Z1 kind=0 | 10^6 | 0 | 67 / 67 / 71 |
    | Z1 kind=1 | 10^5 | 5–7 | 6.4 / 5.7 / 7.3 |
    | Z1 kind=1 | 10^6 | 4 | 276 / 268 / 275 |
    | Z2 (seeds 1, 2; planar) | 2 × 10^5 | 0 | 4.4–4.7 each |

    The L target (ABF++ to convergence in 5 s at 10^5) is a benchmark's (W19); these
    runs include the chart build, acceptance and the evaluator. XL has no target until
    W9b.
  - `test_uv_expect_lscm --long` and `test_uv_expect_tutte --long` still pass
    (LSCM: 27 entries pass, 7 min 41 s; Tutte: 12 pass, 4 min 20 s).
  - `test_uv_abf`: a planar regular hexagon fan is exact (edge ratio spread 1.4e-8 in
    the stored float2); a hexagonal pyramid's angle stage converges in one iteration
    to π/3 everywhere (6.7e-16) and the layout is equilateral (6.8e-9); T11's rooms
    regularize 19 and 15 times, and are NotConverged with finite UVs.
  - uvlab: `--cases=P,F5,G6,D1,K1,T11 --methods=lscm,abf --coords=all`, 83 abf runs,
    175 entries pass, 0 fail; two runs give identical bytes.
  - Equilibration, measured by turning it off: the same 15 charts fail either way.
    Without it they stall after 10–14 iterations instead of using the budget, and D2
    r=0.01 in float and Lattice is NotConverged instead of OverBound.
- **Failing table entries:** none. No entry is listed as a known failure.
- **Deviations from the phase-3 file and the plan:**
  - The wheel constraint is in log form, not ABF++'s product form (above).
  - The reduced matrix is equilibrated before LDLT, and regularized on an Indefinite
    factorization as well as a Singular one. The shift is relative to the
    equilibrated matrix's largest diagonal (1).
  - An exact start skips the solver (above).
  - `kAbfResidualAbs` is new.
  - Charts on which ABF's minimum puts an angle at 0 (T11, D2 r=0.01, D6) are
    rejected NotConverged. The plan expects ABF++ to fail on some charts and W13's
    chain to take LSCM; the table has no ABF++ entry on them that fails.
- **Open (for the owner):**
  - `kAbfResidualAbs` = 2^-32 is W11's choice; the plan gives no number.
  - "Still decreasing when the budget ran out" accepts D2 r=0.01 (float, Lattice) and
    D6 h=4 (Lattice) as converged, though their smallest angle is decaying toward 0;
    acceptance then rejects them as OverBound and Flipped. Should a guard-bound
    iteration (every step cut by `max_step`) count as converging?
  - Should ABF++ stop early when an angle falls below a threshold (say the
    near-degenerate one), instead of spending its budget? It would save up to 30
    reduced factorizations on charts that will be rejected anyway.
  - The log-form wheel and the equilibration are W11's choices (above).
- **Missing litestl features:** none blocking. The constraint set does its own
  equilibration and iterative refinement on top of `Ldlt`; a scaled factorization
  (`Ldlt` with a diagonal scaling option) and a refinement helper would let the next
  constraint set reuse them. litestl was not modified.

## W11b

ABF++'s angle stage ends a run that is chasing a minimum at an angle of 0, following the
owner's two decisions on W11's questions (2026-12-04; phase-3 plan, W11). **Built
2026-12-04 on branch `uv-w11b`.**

- **What changed (in `uv/param/abf.h`, `.cc`):**
  - Guard-bound runs. A step is an accepted Newton step: an iteration whose line
    search accepted a trial. A step is guarded when the angle guard capped its first
    trial: 0.8 (the line search's `first_step_of_max_step`) × the guard's step limit
    is below the full SQP step of 1. A run is guard-bound when it took at least one
    step and every step was guarded.
    - A guard-bound run that ends its budget still decreasing is NotConverged, with
      the reason "every ABF++ step was cut short by the angle guard"
      (`AbfStop::GuardBound`). W11 accepted such a run as converged.
    - A run that converged by the solver core's own tests stays converged, whatever
      its guarded steps.
    - A guard-bound run that failed for another reason (stalled, or a failed
      factorization) gives the same reason.
  - Collapse. Before each Newton iteration's step and reduced factorization, the
    constraint set checks the angles. A triangle has collapsed when its angles
    would make a near-degenerate frame: s0 s1 s2 ≤ `kNearDegenerate` · max(s)².
    - This is the class test of `classes.h`, applied to the shape the angles make,
      and the same test `abf_frame` refuses. No new constant.
    - For a needle, the test fires when the smallest angle's sine is about 2^-20.
    - Only triangles that aren't NearDegenerate, and whose start angles pass the
      test, are watched, so a run never stops at its start.
    - A collapse ends the stage early, NotConverged, with the reason "an ABF++ angle
      collapsed below the near-degenerate threshold" (`AbfStop::Collapsed`). It
      wins over the other outcomes.
  - litestl's solver has no per-iteration hook, so both rules live in
    `AbfConstraints::step`, which the SQP calls once per iteration.
    - The angles differ from the previous call's exactly when that iteration
      accepted a step, which is how accepted steps are counted.
    - The guard's limit along the new step is computed there, with the same
      function as `AbfAngleKind::row_max_step` (`angle_step_limit`).
    - On a collapse, `step()` returns `Singular`, which ends the solve
      (FactorizationFailed) at the current angles. The guard keeps those angles in
      (0, π), so they are finite, and the reconstruction and acceptance run as
      before.
    - litestl was not modified. Its `StrategyReport::steps_capped` counts rejected
      iterations too, so it can't answer "every accepted step".
  - `AbfAngles` reports `steps`, `guarded_steps` and `stop`.
  - `abf_stop_reason` gives the reason.
  - `ChartReport::not_converged_reason` (new) carries the reason to acceptance, which
    uses it, in place of the code's name, as a NotConverged chart's reason.
  - `AbfOptions::stop_on_collapse` (default on) lets tests turn the collapse stop off,
    to reach the regularization and the guard-bound rule.
  - The family tests' `-v` REJECT line prints the chart's reason.
  - Unchanged: `kAbfResidualAbs`, the log-form wheel and the equilibration.
- **Chart outcomes, default sweep (`test_uv_expect_abf`):** 569 runs, 849 entries pass,
  0 fail, 34 not measured (ProbeDiff), floor clean. Every entry gives the same verdict
  as in W11.

  | Charts | W11 | W11b |
  |---|---|---|
  | accepted | 34,006 | 34,006 |
  | refused NotDisk | 48 | 48 |
  | NotConverged | 12 | 15: T11 (both rooms, all three types), D2 r=0.01 (all), D6 h=1 and h=4 (all) |
  | Flipped | 6 | 5: D6 h=4 Lattice moved to NotConverged |
  | Overlaps | 25 | 25 |
  | OverBound | 21 | 19: D2 r=0.01 float and Lattice moved to NotConverged |

  - All 15 charts now stop with the reason Collapsed, every step of each run guarded.
    GuardBound never fires on the sweep, because each guard-bound run collapses
    first.
  - The most iterations of one chart (the angle stage and the reconstruction
    together) fall from 31 to 20 (D6 h=4 Lattice).
- **Saved on the 15 charts (the angle stage alone, three coordinate types each):**

  | Case | Iterations (W11 → W11b) | Factorizations | Regularizations |
  |---|---|---|---|
  | T11 (6 charts) | 171 → 66 | 276 → 66 | 102 → 0 |
  | D2 r=0.01 | 87 → 27 | 150 → 27 | 61 → 0 |
  | D6 h=1 | 82 → 22 | 138 → 22 | 55 → 0 |
  | D6 h=4 | 88 → 31 | 144 → 31 | 55 → 0 |
  | Total | 428 → 146 | 708 → 146 | 273 → 0 |

  - That is 562 reduced factorizations saved (79 %). A run now factors once per
    iteration, because it stops before the reduced matrix becomes singular.
  - The time saved is small. The angle stage on these charts took about 0.13 s in
    all, and now takes about 0.04 s, out of a 28 s sweep.
  - No chart of the default sweep regularizes any more. The regularization stays
    tested in `test_uv_abf` by turning `stop_on_collapse` off on T11.
- **Long sweep (`--long`):** 22 of its 24 runs were run, and all pass with W11's
  codes (D5 kind=1 Overlaps, Z1 kind=1 OverBound, the rest accepted), floor clean.
  - The first full run was stopped after 16 runs, partway through Z1 kind=1 at 10^6;
    Z2 (6 runs) was then run alone.
  - Not rerun: Z1 kind=1 at 10^6 in float and Lattice, about 4.5 minutes each.
    They converge in 4 iterations by the solver's tests, which neither rule
    changes. Their double run passes.
  - Times match W11 (Z1 kind=0 10^6: 67 s; kind=1 10^6 double: 251 s).
- **Tests (`test_uv_abf`):**
  - T11's two rooms reject NotConverged with the Collapsed reason, after 11
    iterations and 11 factorizations (W11: 30 and 27 iterations, 50 and 42
    factorizations). Every step was guarded, a triangle's solved angles are ones
    `abf_frame` refuses, and the UVs are finite.
  - With `stop_on_collapse` off, T11 regularizes 19 and 15 times, as in W11, and
    rejects with the GuardBound reason.
  - With `stop_on_collapse` off, D2 r=0.01 in float uses its whole budget still
    decreasing, which W11 accepted. It is now NotConverged, with the GuardBound
    reason (30 of 30 steps guarded).
- **Open (for the owner):** none. `stop_on_collapse` is the only new option, and only
  tests turn it off.

    standalone solver.

## W12

ARAP, Tutte+SD and the flip guard, as phase-3 stages in uvlab and in the table's family
tests. **Built 2026-12-04 on branch `uv-w12`.**

- **Code (all in `ubertopo_uv`):**
  - `uv/param/nonlinear.h`, `.cc` (an extra file, not in the plan; it holds what both
    stages share):
    - `signed_svd2`: the signed 2×2 SVD in complex form (σ₂ < 0 for a flipped
      triangle);
    - `IsoEnergy` (Arap, SymmetricDirichlet), `jacobian_coef` and `iso_derivs`;
    - `IsoKind`: an isotropic energy as a `HessianKind<3, 2>`, with the analytic
      projected Hessian of Smith, de Goes and Kim (eigenvalues clamped at 0). ARAP
      takes a target scale `s`;
    - `ArapLocalKind`: ARAP's local/global residual kind, whose local step fits each
      triangle's rotation;
    - `EdgeSpringKind` and `EdgeSpringLocalKind`: the near-degenerate edge springs, for
      Newton and for local/global;
    - `NlSoftPinKind`: soft pins;
    - `add_chart_terms`: a chart's operator triangles as energy rows, with springs for
      near-degenerate triangles (and for any triangle a caller masks out);
    - helpers: `nl_solve_options`, `add_solve_totals`, `fit_keep_similarity`,
      `add_gauge` and `check_pins_unmet`.
  - `uv/param/guard.h`, `.cc`:
    - `UvFlipGuard`, a guard kind with a margin per row (see the design choices);
    - `add_guard_rows` (the operator triangles, then the T(f) rows), `cap_margins`,
      `guard_det`, `count_invalid` and `count_new_flips`.
  - `uv/param/arap.h`, `.cc`: `ArapNewton` (Off, IfNeeded, Always), `ArapOptions`,
    `ArapTrail`, `arap_chart`, and `ArapMethod`, the uvlab method "arap".
  - `uv/param/tutte_sd.h`, `.cc`: `TutteSdOptions`, `TutteSdTrail`, `tutte_sd_chart`,
    and `TutteSdMethod`, the uvlab method "tutte-sd".
  - `uv/param/lscm.h`: `LscmOptions::ignore_pins`, for ARAP's unpinned prefit.
  - `uv/param/defaults.h`: `kNlEnergyFloor` (2^-72) and `kGuardMargin` (2^-20).
  - `uv/param/methods.cc`: registers both stages.
  - Tests and tooling:
    - `test_uv_expect_arap` and `test_uv_expect_tutte_sd`, plus `_long` variants
      labelled `long`. `test_uv_expect_arap` also takes `--newton off|ifneeded|always`
      and `--trail`, which prints what each chart's stages did;
    - `test_uv_flip_guard`;
    - uvlab runs `arap` and `tutte-sd`.
- **What the code settled:**
  - ARAP:
    - the start is LSCM's layout, with pins. If it flips a triangle that isn't
      near-degenerate, Tutte's layout is tried, and used if it flips fewer. A pinned
      Tutte start is moved onto the pins by the least-squares similarity, then its hard
      pins are set to their targets;
    - local/global runs under `kArapLocalGlobal`. The rotations are fitted before the
      solve, because the solver core evaluates the starting energy before its first
      local step;
    - the guarded Newton stage (`kSdNewton`) runs by default only when local/global
      flipped a triangle that was valid at the start, or didn't converge. It starts
      from local/global's result if that flipped nothing, else from the start;
    - with two or more counted pins, ARAP solves at the scale of the pins' similarity:
      the least-squares orientation-keeping fit from LSCM's unpinned layout to the pin
      targets. Soft pins count when there are fewer than two hard pins, as in LSCM;
    - mirrored charts are solved with v negated, so the rotations use the chart's own
      σ₂ sign. The prefit's similarity is fitted before the negation
      (`docs/debugging.md`);
    - unpinned charts fix the first anchor in the global step. The Newton stage also
      keeps the second anchor on its line (`add_gauge`), because its Hessian has a
      rotation null mode. The result is turned so the anchors lie along +u, then placed
      as LSCM's.
  - Tutte+SD:
    - the start is Tutte's layout (mean-value), in the chart's scaled frame;
    - Newton under `kSdNewton`, escalating to L-BFGS (`kLbfgs`) and gradient descent
      (`kGradientDescent`);
    - every counted pin (hard and soft) is a soft term, and the start is first moved
      onto the pins by the similarity. Pins left farther than `kPinUnmetRel` are
      reported as PinsUnmet. Tutte+SD never mirrors, so pins that demand a reflection
      stay unmet;
    - an operator triangle that Tutte's layout already flipped gets springs in place of
      its SD term, because its SD energy would hold it mirrored. Acceptance rejects the
      chart if it stays flipped.
  - The flip guard:
    - `UvFlipGuard`, not litestl's `FlipGuard2d`. Each row has a margin of
      `kGuardMargin` times its rest 2A (at ARAP's target scale), and its limit is the
      root of det − margin. A row at its margin blocks steps that shrink det. Only a row
      with det ≤ 0 counts as invalid and sets no limit;
    - without the margin, guarded ARAP flipped 6 good triangles in the test's 15 solves
      (`docs/debugging.md`);
    - a row whose start det is already at or below its margin gets half its start det;
    - guard rows cover the operator triangles, plus the T(f) triangles that aren't
      operator triangles (P3). Near-degenerate rows are kept, but their flips are
      counted apart.
  - Convergence: the solver core's tests, plus an absolute energy floor of
    `kNlEnergyFloor` times the chart's weighted area. That lets an exact start (LSCM on
    a developable chart) converge with no iterations.
  - Both stages apply the distortion bound in acceptance, as W10b's single stages do.
- **Measurements (2026-12-04, Release, clang-cl):**
  - ARAP, default sweep:
    - 569 runs in 31 s; 792 entries pass, 0 fail;
    - 3 known failures (D3 point 2, all coordinate types; see below) and 34 ProbeDiff
      not measured;
    - floor clean;
    - charts: 34,018 accepted and 48 refused as NotDisk. 52 rejected: 17 NotConverged
      (D2, T2, D6 h=4, C2 kind 1), 20 Overlaps (G2, G6, D5, T9, F4) and 15 OverBound
      (D4, T11);
    - at most 151 iterations per chart;
    - `--trail` (double): 11,368 solved charts. 2 used Tutte's start (D6 h=4, C2
      kind 1). 12 ran the Newton stage, 8 of them from the start because local/global
      flipped triangles. The 7 unconverged charts are all of those 8 except one: D2
      (local/global flips 292 to 954 triangles), T2 seams=1, D6 h=4 and C2 kind 1.
      Their Newton stage stops at the guard, short of a stationary point.
  - Tutte+SD, default sweep:
    - 569 runs in 28 s; 326 entries pass, 0 fail;
    - 34 ProbeDiff not measured;
    - floor clean;
    - charts: 34,023 accepted and 48 refused. 47 rejected: 1 NotConverged (T2,
      Lattice), 15 Overlaps (G2, G6, T4, T9, F4) and 31 OverBound (D2, D4, T11, T2, D5,
      D6);
    - plain Tutte rejects 279 charts OverBound on the same sweep, all square-ish.
      Tutte+SD accepts every one of them;
    - at most 1,632 iterations per chart, all strategies.
  - Long sweep (`--long`, 24 runs each):
    - ARAP: 27 of 27 entries pass, floor clean, 16 min. 21 charts accepted, 3 Overlaps
      (D5 kind 1, turns=1000, as LSCM);
    - Tutte+SD: 6 of 6 entries pass, floor clean, 111 to 128 min. 18 accepted, 3 NotConverged
      (D5 kind 0, turns=1000, 425 flipped triangles left from Tutte's start) and 3
      Overlaps (D5 kind 1);
    - Z1 at 1e5 faces takes 6 to 22 s a run. At 1e6 faces it takes 461 to 2,344 s a
      run, about 124 min for its six runs. Z2 at 1e5 takes 37 to 46 s. Newton refactors
      the system every iteration, which LSCM (one solve) and ARAP's local/global (one
      factorization) don't. `test_uv_expect_tutte_sd_long` therefore has a ctest
      `TIMEOUT` of 14,400 s; the default of 1,500 s would fail it;
    - the existing long tests still pass: LSCM 27 of 27 (6 min), Tutte 12 of 12 (4 min).
  - uvlab: two runs of `--cases=P,F5,G6,D1,K1 --methods=arap,tutte-sd --coords=all`
    give identical bytes, 78 s each.
  - Flip guard (`test_uv_flip_guard`):
    - signed SVD error 4.4e-16;
    - the energies' gradients and Hessians against finite differences: SD 1.2e-8 and
      2.9e-8; ARAP at scales 1 and 1/8, at most 2.9e-9; springs 3.5e-10. The projected
      Hessians have no negative eigenvalue;
    - ARAP's local/global energy at fitted rotations equals `IsoKind`'s to 7.4e-16;
    - F3 points 0–2 add 96 T(f) guard rows beside the operator's;
    - `max_step` against the exact smallest root of det J(x + t·dx) − margin, computed
      in BigInt, on G1, G3, G4, F3, F5, N3 and D1: 4,932 rows, 3,067 limited. None is
      unsafe and none is wrongly unlimited; worst relative error 7.6e-15;
    - line searches on S1, D1, D4, G6 and F5 with random starts, 15 solves per energy
      across Newton, L-BFGS and gradient descent. A witness guard records any row with
      det ≤ 0 at any point the solver evaluates. Guarded: 0 witness hits and 0 flips,
      for both energies. Unguarded: ARAP 1,208 hits and 924 flips; SD 743 and 46.
      Under litestl's `FlipGuard2d`: ARAP 9 hits and 6 flips; SD 0.
  - The full suite (`ctest -LE long`): 100 of 100 pass (`test_blend_mesh` skipped).
- **Failing table entries:**
  - D3 point 2 (the monkey saddle, n = 8), ARAP, area p95 ≤ 0.3 (Judgement), in all
    three coordinate types:
    - measured 0.3305 (local/global), and 0.3297 with the Newton stage forced on;
    - cause: this is ARAP's minimizer, not a solver shortfall. The bound was set from
      Minimum Stretch's context (SLIM's symmetric Dirichlet, 0.15 to 0.29), and ARAP
      trades area for angle more than symmetric Dirichlet does;
    - `test_uv_expect_arap` lists it as a known failure. The table is unchanged.
- **Deviations from the phase-3 file and the plan:**
  - An extra file, `uv/param/nonlinear.h`/`.cc`, for the energies and helpers both
    stages share.
  - The flip guard is UberTopo's `UvFlipGuard`, with a margin. litestl's
    `FlipGuard2d` lets ARAP flip triangles, and litestl wasn't to be modified.
  - The guarded Newton stage of ARAP runs only when needed (IfNeeded) by default. The
    plan calls it optional.
  - ARAP's prefit applies to any chart with two or more counted pins, hard or soft, not
    only hard ones.
  - `LscmOptions::ignore_pins` was added for the prefit's unpinned layout.
  - Unpinned Newton solves fix the second anchor to a line (`add_gauge`) as well as
    fixing the first anchor.
  - `test_uv_expect_tutte_sd_long` has a ctest `TIMEOUT` of 14,400 s (see the long
    sweep).
- **Open (for the owner):**
  - D3 point 2: should ARAP's area bound be widened to cover ARAP's minimizer (0.33),
    or should the entry stay and ARAP be expected to fail it?
  - ARAP leaves 17 charts NotConverged on the default sweep. The guarded Newton stage
    stops at the guard because ARAP's unconstrained minimizer flips triangles there.
    Should a stall at the guard count as converged and go to acceptance? Or should
    those charts fall through to Tutte+SD in the chain (W13)?
  - `kGuardMargin` (2^-20 of rest 2A) and `kNlEnergyFloor` (2^-72 per unit weighted
    area) are W12's choices. The plan gives no numbers.
  - Should ARAP's Newton stage default to IfNeeded (as built) or Always? Always
    changes D3's area p95 only from 0.3305 to 0.3297.
  - Tutte+SD's long sweep takes about two hours, almost all of it Z1 at 1e6 faces. Is that
    acceptable for a `long` test? If not, the options are to drop Z1's 1e6 points from
    Tutte+SD's family test, or to start Newton from a cheaper layout than Tutte's
    circle (a square terrain mapped onto a circle needs many Newton steps to undo).
  - Tutte+SD replaces a flipped start triangle's SD term with springs. The alternative
    is to refuse the chart before solving.
- **litestl features that would have helped (litestl was not modified):**
  - a margin on `FlipGuard2d`, and a rule that a row at its limit blocks steps that
    shrink it, instead of being counted as invalid and unlimited;
  - a way to run the local step before the solver core evaluates E₀, so callers need
    not fit local variables themselves;
  - a "stalled at the guard" outcome, distinct from Stalled, so a constrained optimum
    can be told apart from a solver failure;
  - a nonsymmetric solver, as W10b noted (Tutte's start still uses W10b's GMRES).

## Tutte+SD performance

Why `test_uv_expect_tutte_sd --long` takes about two hours. Profiled 2026-12-05 on
branch `uv-sd-perf` (master b581ca3, litestl 36a86c2), Release clang-cl with `/Z7`
(the same code as Release), on Z1 in double.

- **How it was measured:**
  - temporary timers in `tutte_sd_chart`, not committed. They covered the start, the
    setup, `Solver::prepare`, and each strategy's report (iterations, factorizations,
    backtracks, guard caps, seconds, energy trace);
  - the per-iteration kernels, timed again at the final iterate through
    `Solver::assembler()`: `hessian`, `energy_gradient`, `max_step` and `dot`;
  - a separate `Ldlt` analyze, factorize and solve of the last assembled Hessian, with
    nnz(L), Σ (column count)² (the factorization's multiply-subtracts) and the
    fundamental supernodes;
  - VS's sampling profiler on Z1 at 10⁵, decoded with xperf (`docs/debugging.md`);
  - runs: Z1 point 2 (grid, 10⁵ triangles), point 6 (sphere, 10⁵) and point 3 (grid,
    10⁶), the last with Newton capped at 1 and 3 iterations and once in full.
- **Where a run's time goes:**

  | Phase | Grid 10⁵ | Sphere 10⁵ | Grid 10⁶ |
  |---|---|---|---|
  | Tutte start | 0.21 s | 0.34 s | 10.5–11.1 s |
  | Setup (pins, guard rows, terms) | 0.04 s | 0.05 s | 0.5–0.6 s |
  | `Solver::prepare` (variable map, pattern) | 0.12 s | 0.13 s | 1.7–2.3 s |
  | Newton | 21 iterations, 19.8–26.7 s | 12 iterations, 8.2–9.3 s | 24 iterations, 1,540 s (64 s each) |
  | L-BFGS, gradient descent | not run (Newton converged) | not run | not run |
  | Acceptance | about 0.2 s | about 0.2 s | about 3.3 s |
  | The harness (case, chart set, evaluation) | 0.4 s | 0.4 s | 6–8 s |
  | Whole run | 20.8–27.8 s | 10.2–10.6 s | 1,563 s (W12: 2,344 s) |

- **Inside one Newton iteration:**

  | Step | 10⁵ (n = 101,247) | 10⁶ (n = 1,002,525) |
  |---|---|---|
  | Assembly (`Assembler::hessian`, projected) | 3 ms | 33 ms |
  | Symbolic analysis (AMD, elimination tree), first iteration only | 0.06–0.10 s | 1.2–1.5 s |
  | Numeric factorization | 0.95–1.6 s | 52–69 s |
  | Solve | 16–29 ms | 0.22–0.26 s |
  | Line search: energy and gradient, per trial | 0.6 ms | 10 ms |
  | Guard (`max_step`) | 0.3 ms | 4 ms |
  | Trials per iteration | 1 (no backtracks) | 1 |
  | Heap allocations | 7 | 7 |

  - The factorization is 97 % of an iteration at 10⁵ and 99 % at 10⁶. In the
    profile at 10⁵, `Ldlt::factorize` has 90 % of the process's CPU samples (21.9 M of
    24.5 M). Next come `Ldlt::solve_kernel` (1.5 %), metrics sorting in acceptance and
    evaluation (1.6 %), and the assembly (under 1 %).
  - The 7 allocations, counted from the code: one `parallel_reduce` results vector
    each in `hessian`, `dot` and `max_step` per kind (2 kinds on Z1), the
    `Ldlt::solve` work vector (n doubles), and per line-search trial two in
    `energy_gradient` and `max_abs`. None is in the factorization. Heap functions
    (ntdll, ucrtbase, vcruntime) have under 0.3 % of the samples.
  - The factor at 10⁶: nnz(A) 7.5 M, nnz(L) 140 M (1.7 GB with its values), Σ (column
    count)² 1.4·10¹¹. At 10⁵: nnz(L) 9.1 M, Σ 3.0·10⁹. That is 2.0–2.7·10⁹
    multiply-subtracts a second, the speed of the simplicial scatter loop. litestl's
    own benchmark agrees (LSCM at 10⁶: 94 s; Eigen's simplicial LDLᵀ 67 s).
- **Findings, by cost:**
  1. **The numeric factorization, once per Newton iteration** (W12's claim, confirmed):
     97–99 % of the solve. The symbolic analysis is *not* redone: `Solver` keeps
     `ldlt_analyzed_`, so AMD and the elimination tree run once per solve (1.2–1.5 s at
     10⁶), and each later factorization only checks the pattern with a `memcmp`
     (30 MB at 10⁶, a few ms). Newton never refactored for damping on Z1 (one
     factorization per iteration, μ stayed 0).
  2. **The iteration count, which the start sets.** Tutte puts the square grid on a
     circle, which compresses triangles near the boundary. Newton then takes full
     steps (no backtracks, no guard caps) and roughly halves the energy each time, for
     17 of its 21 iterations at 10⁵ (ratios 0.49–0.54), before 4 quadratic ones.
     That is Newton on SD's σ⁻² term: on f(σ) = σ⁻² a Newton step moves σ to 4σ/3, so
     f falls to 9/16 per step. At 10⁶ the start's energy is 10 times larger, and
     Newton took 24 iterations, 20 of them in the halving phase: log₂ 10 ≈ 3 more than
     at 10⁵.
  3. **Polishing iterations on curved charts.** On the sphere at 10⁵ the energy is
     constant to 7 digits after iteration 7 of 12, and to 10 digits after iteration 8.
     The last 4–5 iterations only drive ‖g‖∞ down to 2^-30 of its start (`kGradRel`).
  4. **Everything else is small:** the Tutte start (itself one Laplacian
     factorization, 0.5 % of a 10⁶ run), `Solver::prepare` (0.1 %), acceptance (0.1 %),
     the allocations above and the pattern `memcmp` (each under 0.01 %).
- **Fixed:** nothing. No obvious inefficiency in UberTopo's code costs more than
  0.5 % of a run, and the factorization can't be made faster without changing its
  summation order, so without changing the UVs. The branch's commits are docs only.
- **Not fixed: they change results (estimates):**
  - **Start from LSCM when its layout has no flips,** falling back to Tutte (as ARAP
    does). Measured with a temporary switch:
    - grid 10⁵: 1 Newton iteration in place of 21, 3.1 s in place of 27.8 s a run;
    - grid 10⁶: 2 iterations, 231 s a run (LSCM's own factorization took 76 s), in
      place of 1,563 s (2,344 s in W12's sweep). That run shared the machine with the
      Tutte-start run, so both runs' times are somewhat high;
    - sphere 10⁵: 10 iterations in place of 12, 9.1 s in place of 10.6 s, and the same
      final energy to 10 digits;
    - the long test's Z1 grid runs would go from about 87 min to about 12 min. The
      sphere gains little, and LSCM costs about one Newton iteration;
    - Tutte's start is what guarantees a bijective first iterate, so this is the
      owner's call. W12's open questions already list a cheaper start.
  - **A looser stopping test for SD,** such as a gradient tolerance of 2^-20 in place
    of 2^-30: about 3–4 fewer factorizations a chart on curved charts (30–40 % on the
    sphere), and little on the grid, whose tail is quadratic. The UVs would change at
    about 10⁻⁷ relative.
  - **An extrapolating line search** (also try t = 2, 4, … after a full step passes
    Armijo) would shorten the halving phase of finding 2, by up to half its
    iterations. Not measured. It needs a litestl option.
  - **Run a heavy point's three coordinate types concurrently** in
    `uv_family_test.h`. This changes no result (the solver core is bit-identical at
    any thread count), and the factorization is serial. Z1's six 10⁶ runs would take
    about 61 min of wall time in place of 124. It costs about 3 × 4 GB of memory at
    10⁶, and it changes the shared harness for every family, so it is left as a
    proposal.
  - **Drop Z1's 10⁶ points from Tutte+SD's family test,** W12's other option: about
    6 min in place of about two hours.
- **What litestl should offer (not changed here):**
  - **A supernodal (or vertex-blocked) numeric factorization** behind
    `LinearSolver`. The pattern suits it: fundamental supernodes hold 97.8 % of the
    factor's work in blocks 32 or more columns wide at 10⁶ (90 % at 10⁵), and u and v
    of a vertex share their pattern (AMD merged 586 k supervariables). Dense block
    kernels should be 3–5 times faster on one thread. Independent subtrees of the
    elimination tree, and the blocks of large supernodes in a fixed order, could run
    in parallel and stay deterministic. The bits would change, and with them the
    LDLᵀ goldens. This is OI-UV-10 / W9b.
  - **A nested-dissection ordering** for large 2-D meshes (also OI-UV-10). litestl's
    AMD fills 7 % more than Eigen's at 10⁶.
  - **Reuse of a factorization across Newton iterations:** refactor every k
    iterations, or solve the new Hessian by CG preconditioned with the last factor and
    refactor when CG slows down. That would cut factorizations 2–4 times, and it
    changes the iterates.
  - **An extrapolating option in the Armijo line search** (above).
  - **Per-step timings in `StrategyReport`** (assembly, factorization, solve, line
    search, guard), so callers can see this breakdown without a profiler.
  - **Workspace reuse** in `task::parallel_reduce` and `Ldlt::solve`. It would remove
    the 7 allocations per Newton iteration (and about 20 per L-BFGS iteration). They
    cost nothing measurable today, so this is hygiene only.

## W9b step 1

Measurement for OI-UV-10, 2026-12-05, on branch `w9b-measure` (master e5e3735, litestl
36a86c2). The full note, with every table, the design and the proposed XL targets, is
[research/uv-xl-factorization.md](../research/uv-xl-factorization.md). Nothing was built
in litestl; only docs were committed.

- **What was done:**
  - exported Z1's LSCM, ARAP (local/global), first SD Newton Hessian and Tutte's
    symmetrized Laplacian at 10⁵ and 10⁶ triangles, grid and sphere, through a
    temporary hook in `Run::factor` and `tutte.cc` (removed);
  - timed litestl `Ldlt` + AMD, Eigen `SimplicialLDLT`, and CHOLMOD simplicial and
    supernodal (AMD, METIS, NESDIS) with OpenBLAS, from sculptcore's deps, in a
    benchmark outside the repo;
  - wrote two throwaway prototypes outside the repo: a nested-dissection ordering
    (level structures, no refinement) and a deterministic multifrontal LDLᵀ (8 × 4
    kernel, panels of 64, subtree tasks and column-chunked fronts).
- **Results at 10⁶ (grid LSCM, one thread):** `Ldlt` + AMD 65 s; `Ldlt` + ND 24 s (the
  ordering alone, 2.8×); multifrontal + AMD 12 s (the supernodal factorization alone,
  5.4×); both 5.1 s, or 4.3 s with AVX2 and the same bits; CHOLMOD + METIS + OpenBLAS
  2.1 s. 16 threads: 1.2 s, with the same hash at every thread count.
- **The prototype ND** is within 5 % of METIS's work on the grid, but 27–47 % worse on
  the sphere. litestl's needs separator refinement.
- **Found on the way:**
  - ARAP's global matrix is L ⊗ I₂ with 3.5 M explicit zeros at 10⁶, so it costs as
    much as LSCM to factor, about 8× the scalar Laplacian §8.3 assumed.
  - `Ldlt`'s `Singular` test, relative to the largest diagonal, rejects a healthy pivot
    (1.57 on a row with a_kk = 8.95) on the SD Hessian at 10⁶ under the ND ordering. The
    diagonal spans 7 to 1.8·10¹². AMD passes with 17 % to spare.
  - CHOLMOD's OpenMP build slows down past 8 threads on the hybrid CPU.
- **Proposed (for the owner):** the litestl design and six steps in the note's §8; XL
  targets LSCM 10 s, ARAP 20 iterations 15 s (5 s with a scalar Laplacian), ABF++ 60 s,
  Tutte+SD 180 s (note §9); and the open questions in its §10.
- **Not done:** CHOLMOD on the sphere's LSCM at 10⁶ ran out of memory for most
  orderings (other sessions held the machine's commit charge); the sphere's ARAP, with
  the same pattern, has the full row.

## Tutte+SD LSCM start

Tutte+SD now starts from LSCM's layout when that layout is valid, and from Tutte's
otherwise. The owner approved it on 2026-12-05: "yes do the LSCM start for Tutte+SD".
**Built 2026-12-05 on branch `uv-sd-lscm-start`** (master 5a59681, litestl f359f04,
unchanged).

- **The rule, as built** (`uv/param/tutte_sd.h`):
  - LSCM's layout is the start when no guard row is flipped or of zero area in double
    (near-degenerate rows included), and its boundary neither crosses nor touches
    itself. The overlap test is acceptance's (`uv/metrics/overlap.h`), run on the
    start's `float2` values, and a truncated test counts as overlapping;
  - otherwise the start is Tutte's, as before. That covers LSCM failing, LSCM
    mirroring the chart, flips and overlaps;
  - **a chart whose solve from LSCM's start doesn't converge is solved again from
    Tutte's**, and keeps that result. This was not in the approved rule; it was added
    because two kinds of chart became NotConverged without it (below). The owner
    approved it afterwards (2026-12-05);
  - `ChartReport::start` (`StartKind`: None, Lscm, Tutte) is the start of the kept
    result. ARAP sets it too. `TutteSdTrail` says why LSCM's start wasn't used
    (`SdLscmStart`);
  - `TutteSdOptions::lscm_start = false` restores W12's stage.
- **Pins:** LSCM's start ignores the pins (`LscmOptions::ignore_pins`, as ARAP's
  prefit). Both starts are then moved onto the counted pins by the same similarity fit,
  every counted pin stays a soft term, and Tutte+SD still never mirrors.
  - Why: both starts then reach the pins the same way, and differ only in shape.
    Honouring the pins makes LSCM mirror P4 (whose pins demand a reflection), which
    then falls back to Tutte; on every other pinned case LSCM's pinned layout is a
    similarity of its unpinned one, so honouring changes nothing.
  - Measured on P1–P8 and S5, all three coordinate types (48 pinned chart runs), with
    `--trail`: every chart accepted in all three modes (Tutte start; LSCM start, pins
    ignored; LSCM start, pins honoured). PinsUnmet on 30 of the 48 in every mode. The
    farthest pin from its target, relative to the chart's UV diameter, is better by
    at most 2·10⁻⁴ in 12 runs and equal in 36, never worse. Iterations: 1,392 from
    Tutte's start, 993 from LSCM's.
- **Code:**
  - `uv/param/tutte_sd.h`, `.cc`: the rule; `TutteSdOptions::lscm_start` and `lscm`
    (`sd_lscm_options()`), `SdLscmStart`, and new `TutteSdTrail` fields;
  - `uv/param/method.h`, `.cc`: `StartKind`, `start_kind_name`,
    `ChartReport::start`; `arap.cc` sets it;
  - `uv/metrics/overlap.h`, `.cc`: `find_chart_overlaps`, one chart's boundary
    against itself, on that chart's UVs alone. It shares its segment building and pair
    test with `find_overlaps`, whose results are unchanged;
  - tests and tooling: `test_uv_expect_tutte_sd` takes `--start auto|tutte`,
    `--lscm-pins ignore|honour` and `--trail`. The family tests print the starts by
    kind. uvlab's `metrics.json` gives each chart's `start` and the run's
    `starts_lscm` and `starts_tutte`;
  - `test_uv_expect_tutte_sd_long`'s ctest timeout: 4,500 s, from 14,400 s.
- **Default sweep (`test_uv_expect_tutte_sd`, 2026-12-05, Release clang-cl):**

  | | Before (Tutte's start) | After |
  |---|---|---|
  | Entries | 326 pass, 0 fail, 34 not measured | the same |
  | Floor | clean | clean |
  | Accepted | 34,023 | 34,029 |
  | Refused (NotDisk) | 48 | 48 |
  | NotConverged | 1 (T2 seams=1, Lattice) | 1 (the same) |
  | Overlaps | 15 | 12 |
  | OverBound | 31 | 28 |
  | Most iterations of one chart | 1,632 | 1,601 |
  | Wall time | 27–34 s | 22 s |

  - Changed outcomes, all improvements: D5 kind=0 turns=100 (OverBound to accepted) and
    T4 kind=0 (Overlaps to accepted), each in all three coordinate types. No chart
    went from accepted to rejected, or changed its rejection code.
  - Starts: 34,032 charts from LSCM's layout, 38 from Tutte's:
    - 8 because LSCM's layout flips (C2 kind=1 and D6 h=4 in all three types; T2
      seams=1 and seams=2 in float);
    - 26 because it overlaps (D4 H=8 and H=512; D5 kind=1 turns=10 and 100; F4 h=1;
      G2 d=10⁻⁸, 10⁻¹⁰ and 10⁻¹² in double and float; G6 seeds 1 and 2 in double;
      T9 kind=0);
    - 4 solved again from Tutte's after the solve from LSCM's didn't converge: S3
      kinds 0 and 1 in float, T2 seams=1 in double and Lattice.
  - **Why the retry.** Without it, three charts went from accepted or OverBound to
    NotConverged:
    - S3 (the developable cone) in float: LSCM's layout is already at SD's minimum up
      to the input's rounding (energy 4.9·10⁻¹⁵, minimum 3.1–3.4·10⁻¹⁵), so the
      relative gradient test (2⁻³⁰ of a tiny first gradient) lies below rounding noise
      and every strategy stalls (`docs/debugging.md`). The retry reaches the same
      final energy from Tutte's start and is accepted, as before;
    - T2 seams=1 in double: Newton from LSCM's start stalls at energy 4.9·10¹¹; from
      Tutte's it converges to 2.3·10⁵ (rejected OverBound, as before).
- **Long sweep (`--long`, 24 runs):**

  | | Before (W12) | After |
  |---|---|---|
  | Entries | 6 of 6 pass, floor clean | the same |
  | Charts | 18 accepted, 3 NotConverged (D5 kind=0 turns=1000), 3 Overlaps (D5 kind=1 turns=1000) | 21 accepted, 3 Overlaps (the same) |
  | Z1 grid, 10⁵ | 6–22 s a run | 2.8–3.3 s |
  | Z1 grid, 10⁶ | 461–2,344 s | 187–191 s |
  | Z1 sphere, 10⁵ | about 10.5 s | 6.8–7.4 s |
  | Z1 sphere, 10⁶ | (within 461–2,344 s) | 448–574 s |
  | Z2, 10⁵ | 37–46 s | 5.8–11.5 s |
  | Whole test | 111–128 min | 2,157 s (36 min) |

  - D5 kind=0 turns=1000 is now accepted: Tutte's start left 425 flipped triangles
    there, and LSCM's has none.
  - Z1's sphere at 10⁶ is now 70 % of the test (1,511 s of 2,157). LSCM's layout of a
    sphere cut pole to pole is far from SD's minimum, so Newton still takes about 10
    factorizations (the profile measured 10 iterations at 10⁵).
  - The first attempt stopped at Z1's grid at 10⁶ in float with an allocation error
    (1.1 GB) while the machine had 2–3 GB of commit free (`docs/debugging.md`, "A UV
    test or uvlab exits with code 127"). The rerun passed.
- **Other tests:**
  - `test_uv_expect_arap`: 795 entries pass, 0 fail; charts as before (34,018
    accepted, 17 NotConverged, 20 Overlaps, 15 OverBound). Starts: 34,062 LSCM, 8 Tutte;
  - `test_uv_pins` and `test_uv_flip_guard` pass;
  - `ctest -LE long` at `-j2`: 100 of 102 passed and `test_blend_mesh` was skipped.
    `test_uv_expect_abf` stopped on an allocation error (2.4 GB) under the same memory
    pressure, and passed when rerun alone (849 entries pass).
- **uvlab:** two runs of `--cases=P,F5,G6,D1,K1 --methods=tutte-sd --coords=all` give
  identical bytes (722 files, 34–53 s a run).
- **Owner decisions (2026-12-05; "sounds good for the retry and sphere issues.
  keeping them is a good idea"):**
  - The retry from Tutte's start stays. (The alternative for S3 was an absolute
    gradient floor in `nl_solve_options`, which needs a scale for SD's gradient and
    wouldn't help T2 seams=1.)
  - Z1's sphere at 10⁶ faces stays in Tutte+SD's long test, though it now dominates it
    (448–574 s a run). W9b's supernodal factorization is the lever; tighten the
    4,500 s timeout once it lands.

## W9b step 6

The supernodal LDLᵀ in the UV stages, 2026-12-06, on branch `uv-w9b6` (from a2695bb,
litestl 38e1b9c). Plan: [2026-12-06-uv-w9b-step6.md](2026-12-06-uv-w9b-step6.md). No
litestl change.

- **What was built:**
  - `uv/param/linear.h`, `.cc`: `LinearOptions` (one per stage), `UvLinearSolver` (a
    `solve::LinearSolver` over `SupernodalLdlt`, the default, or `Ldlt`, the test
    oracle, with timing stats and a scalar mode) and `UvPreconditioner` (Tutte's GMRES).
  - Every factorization site uses it: LSCM, Tutte (start and preconditioner), ABF++'s
    reduced matrix, ARAP's local/global and Newton stages, and Tutte+SD.
    `nl_solve_options` takes the linear solver in place of `pivot_rel`.
  - ARAP's local/global stage factors the scalar Laplacian L in place of L ⊗ I₂, and
    solves u and v as two right-hand sides (owner decision 3). The scalar mode checks
    the values at every factorization and factors the whole matrix if they aren't
    L ⊗ I₂. It never fell back: 144 scalar factorizations on the default sweep and 24 on
    the long one.
  - `test_uv_linear` (the scalar mode, the oracle on seven cases with per-stage
    tolerances, and the same bits at 1 and 12 threads); `bench_uv_xl` (not a ctest).
- **Results that change** (measured against master with a temporary dump of each run's
  float-UV hash, iterations and acceptance; the commit messages list them in full):
  - UV bits change at rounding level in most runs. Against `Ldlt` on the oracle cases,
    the UVs move by at most 2.6·10⁻⁹ of the layout (LSCM), 1.9·10⁻⁸ (Tutte), 2.0·10⁻⁸
    (ABF++), 1·10⁻¹¹ (ARAP) and 2.1·10⁻⁵ (Tutte+SD).
  - T4 kind=0 (the bow-tie pinched at a vertex) is now rejected as overlapping by LSCM,
    ARAP and Tutte+SD in all three coordinate types. The pinch's two UV vertices are
    meant to coincide, and acceptance's exact touch test is decided by their last bits
    (`docs/debugging.md`).
  - Tutte+SD also rejects D5 kind=1 turns=100 in Lattice as overlapping. Its iterations
    change on 18 runs (net −106), and its most for one chart falls from 412 to 365.
  - ARAP's iterations change on 33 runs (net −10), ABF++'s on 3 (net −1). ARAP's scalar
    mode alone changes no iteration count and no verdict.
- **Tests:** `ctest -LE long` 103 of 103 pass (`test_blend_mesh` skipped). `ctest -L
  long` 12 of 12 pass in 1,120 s, with the same chart tallies as before. Tutte+SD's long
  test takes 146 s, from 2,157 s.
- **XL benchmarks** (owner decision 5; `bench_uv_xl`, Release clang-cl, one binary,
  candidates interleaved, best of 3; one thread is the whole stage inside a pool task
  with one band; 12 threads is the pool's default on 16 cores). The targets are judged
  on the `Sse2` kernel (research §9's "portable (SSE2)").

  | Stage, Z1 at 10⁶ | Target | 1 thread, Sse2 | Portable | Avx2 | 12 threads |
  |---|---|---|---|---|---|
  | LSCM, grid | 10 s | **8.3 s** | 9.4 s | 6.9 s | 3.2 s |
  | LSCM, sphere | 10 s | **7.7 s** | 8.4 s | 6.5 s | 3.5 s |
  | ARAP, sphere, 20 local/global iterations without the initializer | 15 s; 5 s scalar | **6.1 s** | 6.8 s | 5.4 s | 3.5 s |
  | ABF++, sphere (5 Newton factorizations) | 60 s | **29.1 s** | | 21.8 s | 11.6 s |
  | Tutte+SD, sphere, from LSCM (10 factorizations) | 180 s | **44.2 s** | | | 14.1 s |
  | Tutte+SD, sphere, from Tutte (11) | 180 s | **45.9 s** | | | 16.9 s |
  | Tutte+SD, grid, from Tutte (24) | 180 s | **96.2 s** | | | 22.8 s |

  - Every target is met except ARAP's scalar figure: 6.1 s against 5 s at one thread
    with `Sse2` (met with 12 threads).
    - ARAP's figure: `Solver::prepare` 1.41 s, analysis 0.68 s, the scalar factorization
      0.94 s, then 0.155 s an iteration (measured over 13; the sphere converges in 13).
      Of each iteration, the two-column solve is 0.066 s; the rest is the local step and
      the 2 × 2 energy and gradient.
    - The whole ARAP stage with its LSCM start takes 14.0 s.
    - What remains is the 2 × 2 assembly, which the scalar mode doesn't reduce (plan
      §3.2). The fallback is an UberTopo-side scalar local/global loop, not built.
  - Before: LSCM on the grid with `Ldlt` + AMD took 57.1 s at one thread (53.8 s of it
    factorizing).
  - At one thread the ordering is a large share: nested dissection's analysis is 3.1–3.3 s
    of LSCM's 7.7–8.3 s.
  - Tutte+SD and ABF++ factor several times per analysis, so the factorization dominates
    them: 2.6–3.3 s per Newton factorization at one thread with `Sse2`.
  - Single-threaded timings vary between repeats, by up to 1.5× (one ABF++ run took 35.9 s
    against a best of 29.1 s; see `docs/debugging.md`). Best of 3 absorbs it.
- **`drop_zeros` for LSCM: not adopted.** At one thread it takes the grid from 8.3 s to
  5.7 s, but the sphere from 7.7 s to 13.2 s (its factor grows 7 % and its analysis
  takes 2.5× as long; `docs/debugging.md`). The plan's rule was to adopt it only if the
  sphere lost nothing. (One repeat each; the factor sizes are deterministic.)
- **`Auto`'s threshold** (`auto_nd_min_nnz`, litestl's default 4·10⁶ upper entries).
  - The chart set already numbers UV vertices effectively at random (the builder sorts
    by hashed persistent IDs), so these are litestl's "shuffled" case.
  - ND / AMD is the ratio of analysis plus one factorization, best of 3:

  | Upper entries (triangles) | LSCM grid, 1 t | LSCM sphere, 1 t | LSCM grid, 12 t | LSCM sphere, 12 t |
  |---|---|---|---|---|
  | 1.5·10⁶ (2·10⁵) | 1.44 | 1.59 | 1.31 | 1.31 |
  | 3.0·10⁶ (4·10⁵) | 1.17 | 1.38 | 1.07 | 1.16 |
  | 4.1·10⁶ (5.5·10⁵) | 1.12 | 1.29 | 0.98 | 1.11 |
  | 5.3·10⁶ (7·10⁵) | 0.99 | 1.26 | 0.96 | 1.11 |
  | 7.5·10⁶ (10⁶) | 0.92 | 1.09 | 0.89 | 0.99 |

  - SD's first Newton Hessians give the same picture (1 thread: grid 1.16, 1.08, 1.03 and
    sphere 1.34, 1.26, 1.02 at 3.0, 5.3 and 7.5·10⁶; 12 threads: grid 1.12, 0.95, 0.97
    and sphere 1.17, 1.08, 1.07).
  - ND's factor is 13–25 % smaller at every size (LSCM at 10⁶: 1.10·10⁸ against
    1.45·10⁸ entries on the grid), and its factorization 1.4–2.4× faster. Its ordering
    is 1.3–3.3× slower than AMD's (the most at one thread).
  - **For a stage that factors once** (LSCM, Tutte, ARAP's local/global), ND breaks even
    at about 5·10⁶ entries on the grid and above 7.5·10⁶ on the sphere at one thread. At 12
    threads it breaks even at 4·10⁶ on the grid and at about 7.5·10⁶ on the sphere.
    litestl's 4·10⁶ costs at most 12 % at 12 threads and 29 % at one thread (sphere,
    4.1·10⁶), and saves a fifth of the factor's memory. Keep it.
  - **For a stage that factors k times per analysis** (Tutte+SD and ABF++'s Newton,
    ARAP's Newton), the comparison is analysis + k factorizations. ND wins once k is
    about 4 or more, at every size measured, down to 1.5·10⁶ entries. For example, at
    10⁶ on the sphere with 10 factorizations at one thread: AMD 1.24 + 10 × 3.10 = 32.2 s,
    ND 2.97 + 10 × 1.46 = 17.6 s.
  - Proposed to the owner: a lower threshold for those stages, about 1.5·10⁶ (charts
    of about 2·10⁵ triangles). Not measured below that.
  - ARAP's scalar Laplacian and Tutte's matrix hold 2.0·10⁶ entries at 10⁶ triangles, so
    `Auto` picks AMD for them, as intended.
- **Owner decisions (2026-12-07; "ok recommendations sound good"):**
  1. ARAP's 6.1 s is accepted; 15 s is the binding target, and the scalar 5 s is
     dropped. No scalar local/global loop is built.
  2. The Newton stages (Tutte+SD's, ABF++'s, ARAP's Newton stage) use `Auto` with a
     threshold of 1.5·10⁶ entries (`defaults::kAutoNdMinNnzNewton`). The stages that
     factor once keep 4·10⁶. Built 2026-12-07.
  3. The XL targets are judged on the `Sse2` kernel, not `Portable`.
  4. A very large chart factored inside a pool worker (more than 16 charts) gets one
     thread. Solving charts above a size limit on the calling thread is a later small
     follow-up, not built now.
  5. T4's bow-tie verdict, which now flips on rounding, is left to W14's cuts. The touch
     test is not relaxed.
  6. Tutte+SD's long-test timeout drops from 4,500 s to 1,500 s (it takes 146–166 s in
     Release). Built 2026-12-07.

## W13

The fallback chain and the report, at the owner's narrowed scope (2026-12-06). **Built
2026-12-07 on branch `uv-w13`.** Plan: [2026-12-07-uv-w13-fallback.md](2026-12-07-uv-w13-fallback.md)
(v2, after its fresh-context review).

- **Code (all in `ubertopo_uv`):**
  - `uv/param/chain.h`, `.cc`: `ChainOptions`, `ChainDebug`, `ParamResult`,
    `run_chain`, `parameterize` (the stage entry point of §4.8), `FaceMethod` (step 4),
    `ProjectionMethod` (step 5), `layout_plane`, `layout_axis`, `zero_if_not_finite`.
  - `uv/report.h`, `.cc`: `ChainStep`, `ChainAttempt`, `ChainChartReport`,
    `ParamReport`, `format_report`.
  - `uv/chart/chart_set.h`, `.cc`: `ChartMode::Faces` (no edge joins two faces).
  - `uv/param/method.h`: `MethodInput::solve`, an optional per-chart mask;
    `run_single_stage` (`accept.cc`) refuses a masked-out chart without solving it.
  - Tests: `test_uv_fallback` (stubs on small meshes, under a second) and
    `test_uv_fallback_sweep` (the same binary with `--sweep`, label `long`, about 7 s).
- **What the code settled:**
  - Per chart, as the owner asked: later steps run only on pending charts (the mask),
    and the chain copies only pending charts' results. Tested: a chart accepted at step
    1 keeps its UVs bit for bit while the other chart is forced to steps 2, 3, 4 and 5,
    or a method writes garbage over every chart, and they equal a run on its faces
    alone.
  - Non-disk charts skip steps 1–3 and take step 4 directly (§4.6).
  - A step whose method is the same object as an earlier step's is skipped. A method
    that doesn't read the seam chart set (or, at step 4, the Faces set) is refused for
    every pending chart.
  - Stub acceptance: a method that returns no `ChartReport` is judged by `accept_charts`
    with `ChainOptions::stub_accept`. The real stages keep their own acceptance, bound
    on.
  - Overlap truncation leak: acceptance's overlap test is one per run, so a truncated
    test rejects every chart (`docs/debugging.md`). The chain re-checks each Overlaps
    rejection with `find_chart_overlaps` and re-runs a leaked chart alone.
  - Steps 4 and 5 use acceptance with the bound off (validity only). Each face is laid
    out front up. A seam chart's final step is the highest any of its faces needed.
  - The last resort: a face whose UVs aren't finite after step 5 gets (0, 0); the final
    per-corner layout is checked again. No path leaves a non-finite UV.
- **Deviations from the plan:**
  - Step 5 is not "one triangle per chart": UVs are stored per corner, so a face of
    several triangles can't be split. Step 5 projects each face along T(f)'s own axis
    (`face_proj_axis`, else `planar_tess_axis`), where T(f) is valid by its contract in
    exact coordinates.
  - §4.6's feedback order (OverBound or Overlaps at step 1 goes to feedback) waits for
    W14: such charts are marked `wants_feedback` and go on to steps 2–3.
  - The projections at steps 4 and 5 ignore pins (Tutte+SD at step 4 keeps them); the
    report counts the pinned faces projected.
  - The report holds status, attempts (step, method, status, acceptance code, stage
    codes, reason) and final step per chart, as narrowed. Strategy trails and energies
    stay in `ChainDebug` (each step's `MethodOutput`).
  - Not in W13: the table's `Fallback` entries and the refusal codes that need the
    report are `kUnwrap` entries, so they move to W14 with the pipeline.
- **Results (recorded, not optimized):**
  - `test_uv_fallback`: every step forced once (step 1 real LSCM; step 2 after a failing
    stub; step 3 after a NaN stub, NotSolved, and after a mirrored-Ok stub, Flipped;
    step 4 on planar faces, non-planar faces through Tutte+SD, a closed cube and a
    face with a hole; step 5 on those four meshes in double, float and Lattice). Passes.
  - Step 5 alone on every default-sweep case point under 10⁴ polygons (557 case points
    over the three coordinate types; 4 skipped): 111,949 faces, every corner UV finite,
    every face accepted, none zeroed.
  - The default chain (ABF++ requested) on the same points: 4,109 charts ended at step
    1: 3,997; 2: 9; 3: 10; 4: 93; 5: 0. None failed; 44 marked `wants_feedback`.
    Every point listed below is counted per coordinate type.
    - Step 4 because the chart isn't a disk (needs W14's cuts): C2 (3), C3 (9), C4
      (15), T1 (6), T2 (3), T6 (6), T7 (6).
    - Step 2, ABF++ rejected and LSCM accepted: D6 (3, NotConverged), Z1 (6, OverBound).
    - Step 3: C2 (3, ABF++ Flipped), D5 kind=1 (5, Overlaps), G2 (2, Overlaps).
    - Step 4 after steps 1–3 were rejected: D2 (8: OverBound, NotConverged, Flipped),
      D4 (9, OverBound), D5 (1, Overlaps), D6 (3, NotConverged), F4 (3, Overlaps), G2
      (4, Overlaps), G6 (2, Overlaps), T11 (2 of 3 charts at 3 points, NotConverged),
      T2 (3, Flipped or Overlaps), T4 (3, Overlaps), T9 (3, Overlaps).
    - G6 has a `kUnwrap` entry `Fallback(1)` ("the requested method is accepted"); in
      W13's chain it ends at step 4 (seeds 1 and 2, double). For the owner (W14's
      entry).
    - The other `Fallback(1)` entries (S1, D1, T3, Z2) end at step 1.
- **Existing results:** unchanged by construction. The mask is empty for every
  existing caller, `ChartMode::Faces` is used only by the chain, and acceptance is
  untouched. The existing long UV tests were not rerun.
- **Owner decisions (2026-12-07; "your decisions are fine"):**
  1. Step 5 projects each face along T(f)'s axis instead of one triangle per chart.
  2. The feedback order waits for W14; until then such charts go on to steps 2–3,
     marked `wants_feedback`.
  3. Steps 4 and 5's projections ignore pins; revisit if pinned charts end there.
  4. G6 ending at step 4 against its `Fallback(1)` entry is decided in W14.
  5. `test_uv_fallback_sweep` keeps Z1 at 10⁴ triangles (about 6 s).

## W14

Cuts, feedback and the seam pipeline, under §4's scope limits (2026-12-06). **Built
2026-12-07 on branch `uv-w14`.** Plan: [2026-12-07-uv-w14-cuts-feedback.md](2026-12-07-uv-w14-cuts-feedback.md)
(v2, after its fresh-context review).

- **Code (all in `ubertopo_uv`):**
  - `uv/chart/chart_set.h`, `.cc`: `ChartOptions::added_seams` (per edge row; empty by
    default).
  - `uv/chart/cut.h`, `.cc`: `plan_cut` (closed: shortest path between far-apart UV
    vertices; handles: tree–cotree cut graph, pruned; non-orientable: the orientation
    conflict edges), `is_chart_edge`. `uv/chart/graph.h`: CSR graph and Dijkstra with
    rank tie-breaks.
  - `uv/chart/feedback.h`, `.cc`: `plan_split` (worst area, two far-apart seeds,
    two-source region growing, one pinch-repair pass).
  - `uv/param/chain.h`, `.cc`: `ChainOptions::feedback`; `ChainChartReport::to_feedback`
    and `feedback_step`; `ChainAttempt::within_budget`; `ParamReport::to_feedback`.
  - `uv/seam_pipeline.h`, `.cc`: `unwrap_seams` (rounds of cuts, chain and feedback, per
    chart), `write_added_seams`, `format_seam_report`.
  - Tests: `test_uv_cuts` (small meshes, well under a second); `test_uv_expect_unwrap`
    (the `kUnwrap` entries: 16 small cases short, about 1 s;
    `test_uv_expect_unwrap_long` runs the whole default sweep, about 62 s, label `long`).
- **What the code settled:**
  - Per chart: each round builds a chart set over the unfinished faces only, so a
    finished chart is never rebuilt or re-solved. Tested: a strip accepted at step 1
    beside a grid that is split and a cube that is cut keeps its UVs bit for bit, equal
    to a run on its faces alone.
  - With cuts and feedback off, the pipeline's layout equals `parameterize`'s bit for bit
    (tested on three meshes).
  - Every pipeline run in the tests: final-set UVs finite, `inconsistent` = 0,
    `uncovered` = 0.
  - `write_added_seams` writes cut, split and face edges; the layout's own seams then
    rebuild the final set byte for byte (tested).
- **Deviations from the plan, for the owner:**
  - **Feedback before step 4 (W14's reading of §4.6; the one fix attempt for D2 and
    T2).** §4.6 sends a chart that step 1 rejects for a flip or a stalled solve to steps
    2–3, and says nothing about a chart that steps 2–3 then reject only for the bound or
    a self-overlap. As built, such a chart also goes to feedback (split on the layout of
    the step that rejected it) before step 4. Without it, D2 (r = 0.01, 10⁻⁴) ended at
    step 4 in 608–832 pieces and T2 seams=1 (float) in 128; with it D2 passes `Cut(4)` and
    T2 float ends in 8 pieces. **Recommend keeping it.**
  - Tree–cotree isn't shortened beyond pruning dangling branches; the Orient cut is an
    edge set, not one path; a face with holes is one dual node (can add extra cuts).
  - Seeds and region ties break by face persistent ID; the dual tree's BFS order follows
    UV vertex numbering (not permutation-invariant; W18's probes may want that).
- **Results (recorded, not tuned).** Default sweep, three coordinate types, 569 runs:
  535 entry checks pass, 10 known failures, 37 not measured (ProbeDiff: N1, N2, F3,
  for W18; C6's Tbd); no floor failure. The heavy sweep (`--long`) wasn't run.

  | Entry (kUnwrap) | Outcome |
  |---|---|
  | T1 `Cut(2)`, Flipped 0 | pass (one cut; the opened sphere is accepted whole) |
  | T2 p0 `Cut(1)`, angle ≤ 2; p2 angle ≤ 0.48; Flipped 0 | pass |
  | T2 p1 `Cut(2)` | pass in double and Lattice (2 pieces); **recorded** in float: 8 pieces (ABF++ and LSCM flip, Tutte+SD over the bound, feedback from its layout) |
  | T3 `Fallback(1)`, T5/T11/T12 Refuse, T10 charts | pass |
  | T4 p0 `Cut(2)`, SelfOverlaps 0; p1 charts ≤ 2 | pass (one split; no relaxed touch test) |
  | T6 `Cut(1)`, Flipped 0 | pass (Orient cut) |
  | T7 Mirrored 0, `Cut(2)` | pass |
  | T9 p0 `Cut(2)`, SelfOverlaps 0; p2 SelfOverlaps 0 | pass |
  | T9 p1 `Cut(2)` | **recorded**: ABF++ is accepted at step 1 (the inside slit's sides don't touch in its layout), so nothing is split |
  | T11 angle ≤ 2, Flipped 0 | pass (max 0.67) |
  | G1–G5 Flipped 0, Refuse AllNearDegenerate | pass |
  | G2 p3–5 `Cut(2)`, SelfOverlaps 0 | pass |
  | G6 Flipped 0, `Fallback(1)` | pass: every piece is accepted at step 1 after 6–7 Overlaps splits (7–8 pieces). See below |
  | F1–F5 entries | pass (F4 p2: 2 pieces) |
  | S1, D1, Z2 `Fallback(1)`; S3 SelfOverlaps | pass |
  | D2 Flipped 0, `Cut(4)` | pass (2 pieces), after the feedback-before-step-4 reading above |
  | D3, D6 Flipped 0; D6 p1 angle ≤ 2 | pass |
  | D4 p0 angle ≤ 0.53; `Cut(3)`; Flipped 0 | pass (3 pieces at most) |
  | D5 SelfOverlaps 0, `Cut(16)`, `Cut(128)` | pass (16 and 128 pieces; p5's `Cut(1024)` is in the heavy sweep, not run) |
  | P1, P6, P7 Refuse; P2 Mirrored 0; P4 Exact, Mirrored ≤ 1 | pass |
  | C1 charts; C3 `Cut(4)`, `Cut(8)`, Flipped 0; C5 Refuse; C6 Exact; K7 Exact | pass |
  | C2 p1 `Cut(2)`, `Exact` | **recorded**: ABF++ and LSCM flip, Tutte+SD's uncut annulus is within the default bound and accepted at step 3, so it is never split |
  | C2 p2 `Cut(4)`, Flipped 0 | pass |
  | Z1 p4 Flipped 0, `Cut(4)` | pass (2 pieces) |
  | N1, N2, F3 probes; C6 Tbd | not measured (W18; owner) |

- **Where charts end, against W13** (points under 10⁴ polygons, the same 4,109 input
  charts): W13 ended them at steps 1–5 as 3,997 / 9 / 10 / 93 / 0. W14's pipeline cuts 48
  of them and splits 553 times, giving 4,662 final pieces, ended at 4,654 / 3 / 3 / 2 / 0.
  - Step 2: D6 h=1 (3; ABF++ didn't converge, LSCM accepted).
  - Step 3: C2 kind=1 (3; above).
  - Step 4: one piece of D6 h=4 in double and float (48 faces: ABF++ and Tutte+SD don't
    converge, LSCM flips), after 7 splits.
  - No piece exhausted its feedback rounds; no chart failed to split.
  - Whole default sweep (with K1 n=100, Z2 10⁴ and the others over 10⁴ polygons): 34,118
    input charts, 34,671 pieces at 34,663 / 3 / 3 / 2 / 0.
- **G6 (W13 decision 4):** with feedback, G6 no longer reaches step 4. Its step-1 layouts
  are rejected Overlaps (a near-degenerate sliver on the boundary touching), feedback
  splits it 6–7 times, and every piece is accepted at step 1. By the rule used
  (`Fallback(step)` = the highest step any piece ended on), `Fallback(1)` passes.
  **Recommend:** keep `Fallback(1)` with that meaning, and add a `Cut(8)` (or a charts
  bound) to G6 if 7–8 pieces for a planar grid is more than the owner wants; the table is
  unchanged here.
- **For the owner:**
  1. Keep "feedback before step 4" for charts steps 2–3 reject only for the bound or an
     overlap? (Recommended: yes.)
  2. C2 kind=1's `Cut(2)` and `Exact` assumed the uncut annulus is over the bound; with
     ABF++ and LSCM flipping it, Tutte+SD's annulus is accepted within the bound.
     Recommend changing them to Bounded(angle and area p95 ≤ the default bound), or
     deciding that a step-3 result over some tighter limit should still be split.
  3. T9 kind=1's `Cut(2)` assumed an exact (touching) layout; ABF++'s isn't touching
     and is accepted. Recommend dropping that `Cut(2)` (its SelfOverlaps 0 entry passes).
  4. T2 seams=1 in float: 8 pieces against `Cut(2)`. Recommend recording it as known
     (feedback starts from Tutte+SD's layout there; double and Lattice give 2).
  5. G6: as above.
- **Existing results:** unchanged by construction: `added_seams` and
  `ChainOptions::feedback` are empty for every existing caller, and acceptance and the
  stages are untouched. The short tests pass (106 of 106, `test_blend_mesh` skipped);
  the existing long UV tests weren't rerun. `test_uv_expect_unwrap_long` passes (62 s).
- **Owner decisions (2026-12-07; "Go with recommendations for w14 questions"):**
  1. A chart that step 1 rejects for a flip or a stall, and steps 2–3 reject only for
     the bound or an overlap, goes to feedback before step 4 (kept as built).
  2. C2 p1's `Cut(2)` and `Exact` are replaced by the default angle and area p95 bounds:
     Tutte+SD's uncut annulus is within them.
  3. T9 p1's `Cut(2)` is dropped; its `SelfOverlaps` entry stays.
  4. T2 p1 in float (8 pieces against `Cut(2)`) is an accepted known failure.
  5. G6: the rule "a chart ends at the highest step any of its pieces reached" stays,
     and no piece-count entry is added.
  - After the table change the default sweep has 541 checks passing, 1 known failure
    (T2 p1 float) and 37 not measured.

## W15

Automatic charting, under §4's scope limits (2026-12-06). **Built 2026-12-07 on branch
`uv-w15`.** Plan: [2026-12-07-uv-w15-auto-charting.md](2026-12-07-uv-w15-auto-charting.md)
(v2, after its fresh-context review).

- **Code (all in `ubertopo_uv`):**
  - `uv/chart/auto.h`, `.cc`: `auto_chart` (farthest-point seeds, growth by priority,
    two Lloyd passes) and `chart_is_coplanar` (exact `orient3d` in C).
  - `uv/param/defaults.h`: `kChartMaxAngle` (75°), `kChartMaxCost` (1),
    `kChartCompactWeight` and `kChartBoundaryWeight` (0.5), `kChartLloydPasses` (2), fixed
    before C4 was run.
  - `uv/param/chain.h`, `.cc`: `PlaneMethod` and `ChainOptions::planar` (the planar fast
    path at step 1, merged with the requested method's output into one step-1 output).
  - `uv/chart/chart_set.h`, `.cc`: `ChartOptions::ignore_layout_seams`.
  - `uv/seam_pipeline.h`, `.cc`: `SeamOptions::initial_seams`, `ignore_layout_seams`,
    `planar_fast_path`; `SeamResult::auto_edges`, `piece_of_face`; `SeamReport::charted`
    (charts after charting and cuts), `planar`, `feedback_late`; `ChartingMode`,
    `AutoOptions`, `unwrap_auto`.
  - Tests: `test_uv_auto` (small meshes, well under a second), `test_uv_expect_auto` (C4,
    18 runs in 0.1 s, short). `support/uv_seam_report.h` holds the `RunReport` of a
    pipeline result, now shared with `test_uv_expect_unwrap` and uvlab.
  - uvlab: pseudo-methods `auto` and `unwrap` (`uvlab/pipeline.cc`) that run the
    pipeline and render its final set with the charts spread apart.
- **What the code settled:**
  - Every new option is off by default, so W13's chain and W14's pipeline are unchanged
    (tested: `unwrap_auto` in Seams mode equals `unwrap_seams` bit for bit).
  - Each automatic chart is a root of W14's pipeline (the root set is built with the
    auto seams), so cuts, feedback rounds and fallback stay per chart.
  - Every face joins within 75° of its chart's proxy at the time it joins (tested on a
    cylinder: worst 56.3°). The proxy moves afterwards; feedback would catch a chart then
    over the bound (none on C4).
  - Pinned charts don't take the planar fast path (the projection ignores pins; tested).
  - Rank-by-ID isn't separately tested: the builder fills rows in ID order, so a fresh
    complex can't have rows and IDs disagree (the review's finding). Two runs give the
    same partition and UVs byte for byte (tested).
- **C4 results (recorded, not tuned).** 18 runs, 54 entry checks pass, 6 recorded, no
  floor failure.

  | C4 entry (kAutoChart) | Outcome |
  |---|---|
  | p0 cube: charts ≤ 6, `Exact` | pass (6 planar charts, each by the planar fast path) |
  | p1 capped cylinder: charts ≤ 4 | **recorded** in all three types: 7 (double), 6 (float, Lattice) |
  | p2 sphere: charts ≤ 8 | pass (7, 6, 7) |
  | p3 torus: charts ≤ 8 | **recorded** in all three types: 20 (double), 18 (float, Lattice) |
  | p4 terrain: charts ≤ 2 | pass (1) |
  | p5 massing: charts ≤ 11, `Exact` | pass (11 planar charts) |
  | every point: angle p95 ≤ 2.0 | pass (worst chart's p95: 0.157, sphere in double) |
  | every point: Flipped 0 | pass |

- **Chart counts per mesh** (automatic charts = after cuts = final; double / float /
  Lattice):

  | Mesh | Faces | Charts | Coplanar | Notes |
  |---|---|---|---|---|
  | cube (3×3×3 voxels) | 54 | 6 / 6 / 6 | 6 | one per side |
  | capped cylinder (16 segments) | 64 | 7 / 6 / 6 | 2 | two caps, 4–5 side strips |
  | sphere (8 × 16) | 128 | 7 / 6 / 7 | 0 | |
  | torus (24 × 12) | 288 | 20 / 18 / 18 | 0 | includes a few one- or two-face charts |
  | terrain (16 × 16, triangles) | 512 | 1 / 1 / 1 | 0 | |
  | massing model | 46 | 11 / 11 / 11 | 11 | equals K5's seams |

  - No chart was cut or split, every chart was accepted at step 1 (ABF++ or the planar
    fast path), and no chart went through "feedback before step 4": C4's results don't
    depend on W14's pending decision 1.
  - Counts differ between coordinate types on the symmetric meshes (cylinder, sphere,
    torus): their costs tie exactly in double, and float or Lattice rounding of the
    positions breaks the ties differently (`docs/debugging.md`).
- **Why the two counts fail (predicted in the plan, so no fix attempt was spent):**
  one proxy normal per chart (the §4.4 rule, as xatlas does it) gives a cone of about
  56–64° for a face joined by one edge. A cylinder's side needs at least 3 such charts
  (4–5 here), and a torus's normals turn both ways. Meeting 4 and 8 would need cone
  proxies (D-charts) or a merge pass: a method change, not a tuning.
- **For the owner:**
  1. Review the counts on uvlab's renders:
     `ut_uvlab --cases=C4 --methods=auto,abf --coords=double --out=<dir>`, then open
     `<dir>/index.html`; each `auto` run's charts view shows the charts spread apart in
     their colours. Add `unwrap` to compare W14's seam pipeline.
  2. C4 p1 (cylinder ≤ 4) and p3 (torus ≤ 8): accept the measured counts (recommended:
     raise the entries to the counts above, or to 8 and 20, since the charts are within
     the bound and every one is accepted at step 1), or ask for a merge pass / cone
     proxies as new work.
  3. The torus's few one- and two-face charts come from leftover seeding after Lloyd's
     regrowth. A merge pass would also absorb them; not done (not in §4.4).
  4. `Charts` for `kAutoChart` now reads "charts after charting and cuts" (round 0's
     count after its cut passes, as `expect.h` defines it); `kUnwrap` keeps W14's final
     count. On C4 both are equal.
  5. Auto mode over a layout that already has seams: `write_added_seams` adds the auto
     seams but leaves the old ones, so rebuilding from the layout differs. Clearing them
     is W17's (noted for W17).
- **Existing results:** unchanged by construction: the new options default off and
  the existing callers don't set them; `kMaxAttempts` and acceptance are untouched. The
  short tests were rerun; the long UV tests weren't (nothing they run takes the new
  paths).

## W15b

Chart merging, the owner's decision of 2026-12-07 ("For 1, 2 Lets do chart merging now.
Recommendations for 3 are fine."). **Built 2026-12-07 on branch `uv-w15b`.** Plan:
[2026-12-07-uv-w15b-chart-merge.md](2026-12-07-uv-w15b-chart-merge.md) (v2, after its
fresh-context review).

- **Code (all in `ubertopo_uv`):**
  - `uv/chart/merge.h`, `.cc` (new): `merge_charts`, run by `unwrap_auto` between
    `auto_chart` and `unwrap_seams`.
  - `uv/chart/auto.h`: `MergeOptions`, `MergeReport`, `AutoChartReport::merge`; the
    header says the join-angle guarantee is the growth phase's.
  - `uv/param/defaults.h`: `kChartMergeAttemptsPerChart` (8), `kChartMergeWorkPerRow`
    (64), `kChartMergeMinWork` (2²⁶), fixed before C4 was run.
  - `uv/param/chain.h`, `.cc`: `run_chain_step`, the chain's per-step run made public so
    a candidate is judged as step 1 judges it.
  - `uv/seam_pipeline.h`, `.cc`: `AutoOptions::merge` (on by default).
  - Tests: `test_uv_auto` gains the cube's fold rejections, a capped cylinder (merging
    off equals a pass with no attempt allowed, bit for bit; merged charts are accepted at
    step 1 with no split; determinism) and a pinned chart that takes no part.
    `test_uv_expect_auto` prints the merge counts, checks that every piece ends at step 1
    with no split, and has no known failures left.
- **How it works:** a candidate (two neighbouring charts of one base chart) is built
  alone, must be one chart that is a disk or a disk with holes, and two coplanar charts
  must have a coplanar union; then it gets the pipeline's flip pass and step 1's method
  (`PlaneMethod` if coplanar, else the requested method) with its acceptance and the
  default bound. Smallest chart first (by faces, then id); neighbours by longest shared
  boundary. Pinned charts and charts that are already not disks take no part.
- **C4, before → after (double / float / Lattice).** 18 runs, 60 entry checks pass, no
  known failure left, no floor failure; 0.2 s (0.1 s before).

  | Mesh | Charts before | Charts after | Attempts | Merges | Rejections | Worst chart angle p95, before → after |
  |---|---|---|---|---|---|---|
  | cube | 6 / 6 / 6 | 6 / 6 / 6 | 12 / 12 / 12 | 0 | all folds | 0 → 0 |
  | capped cylinder | 7 / 6 / 6 | 2 / 2 / 2 | 7 / 6 / 6 | 5 / 4 / 4 | class 1 each; over bound 1 (double), flipped 1 (float, Lattice) | 0 → 0.75 / 0.68 / 0.89 |
  | sphere | 7 / 6 / 7 | 2 / 2 / 2 | 7 / 6 / 7 | 5 / 4 / 5 | class 1, flipped 1 each | 0.16 / 0.13 / 0.14 → 0.44 / 0.51 / 0.39 |
  | torus | 20 / 18 / 18 | 2 / 2 / 2 | 20 / 18 / 18 | 18 / 16 / 16 | class 2 (double, Lattice); class 1, flipped 1 (float) | 0.11 / 0.12 / 0.12 → 0.33 / 0.38 / 0.36 |
  | terrain | 1 | 1 | 0 | 0 | | 0.028 |
  | massing | 11 / 11 / 11 | 11 / 11 / 11 | 24 each | 0 | all folds | 0 → 0 |

  | C4 entry (kAutoChart) | Outcome |
  |---|---|
  | p0 cube: charts ≤ 6, `Exact` | pass (unchanged: every pair of sides is a fold) |
  | p1 capped cylinder: charts ≤ 4 | **pass** (2 in every type; was recorded) |
  | p2 sphere: charts ≤ 8 | pass (2) |
  | p3 torus: charts ≤ 8 | **pass** (2 in every type; was recorded) |
  | p4 terrain: charts ≤ 2 | pass (1) |
  | p5 massing: charts ≤ 11, `Exact` | pass (unchanged) |
  | every point: angle p95 ≤ 2.0, Flipped 0 | pass |

  - Every merged chart was accepted at step 1 by the pipeline, with no cut and no split:
    the one-chart build and the pipeline's agree, as the review predicted.
  - The tiny torus charts are gone (each was absorbed); the massing model keeps 5 charts
    of at most 2 faces, all planar, which only folds could merge.
  - Faces solved: cylinder 134–176, sphere 279–288, torus 1,138–1,377. Work at most
    41,458 of the 2²⁶ budget; no budget ran out.
  - The cylinder's caps lost the planar fast path: each cap merged into a half of the side
    (ABF++, not exact). No C4 entry asks for `Exact` there.
- **For the owner:**
  1. Merging goes as far as the default bound allows, so the counts land well under the
     limits (2 charts for the cylinder, sphere and torus), and the worst chart's angle p95
     rises from 0.11–0.16 to 0.33–0.89 (bound 2.0). Recommendation: review the renders
     (`ut_uvlab --cases=C4 --methods=auto,abf --coords=double --out=<dir>`). If the
     charts look too stretched, a stricter bound for merging alone is a one-constant
     decision; it isn't tuned here.
  2. C4's entries stay as they are (≤ 4 and ≤ 8 now pass); no table entry changed.
  3. A planar chart can merge into a curved one (a cylinder cap here), which trades the
     planar fast path's exact layout for fewer charts. Two planar charts never merge
     across a fold. Recommendation: keep.
- **Existing results:** the pass runs only in `unwrap_auto` (Auto and SeamsThenAuto);
  W13's chain, W14's `unwrap_seams` and every single stage are unchanged (`run_chain_step`
  only wraps the existing step). No long test calls `unwrap_auto`, so the long UV tests
  can't change and weren't rerun; the short tests and the UV pipeline tests were.
  Short tests (`-LE long`, -j2): 107 of 108 pass, 1 skipped (`test_blend_mesh`, no local
  corpus). `-R "unwrap|fallback|cuts|auto"`: 7 of 7 pass, including
  `test_uv_expect_unwrap_long` (56 s).
- **Owner decisions on W15b (2026-12-07; "ok for decisions 1-3"):**
  1. Merging has its own, stricter bound: a merged chart is kept only if its
     normalized angle and area p95 are both at most 0.5 (`kChartMergeAngleP95`,
     `kChartMergeAreaP95`; unwrap's split bound stays 2.0 and 2.5). Merging up to 2.0
     had left the cylinder, sphere and torus as two visibly stretched charts each.
     With it, C4's charts (double / float / Lattice): cylinder 2 / 4 / 2 (the side
     one undistorted rectangle, the caps joined by a strip), sphere 2 / 4 / 4, torus
     4 / 3 / 4; cube 6 and massing 11 unchanged. The bound rejected 1–4 merges per
     curved mesh. All 60 C4 checks still pass; the default sweep's `kUnwrap` is
     unchanged (541 pass, 1 known failure, 37 not measured).
  2. C4's limits (cylinder ≤ 4, torus ≤ 8) are kept.
  3. A planar chart may merge into a curved one; two planar charts never merge across
     a fold.

## W16

Packing, under §4's scope limits (2026-12-06). **Built 2026-12-08 on branch `uv-w16`.**
Plan: [2026-12-08-uv-w16-packing.md](2026-12-08-uv-w16-packing.md) (v2, after its
fresh-context review).

- **Code (all in `ubertopo_uv`, `uv/pack/`):**
  - `raster.h`, `.cc`: conservative coverage of a chart's triangles as row runs (a pixel
    grown by e, strict inequalities), Chebyshev dilation.
  - `place.h`, `.cc`: 1-bit page bitmaps with per-row longest free runs and per-64-row
    maxima, the bottom-left scan (`find_first`), the skyline, the minimum-area rectangle
    (`min_area_rect_dir`, no trig).
  - `pack.h`, `.cc`: `PackOptions` (Texture / Lightmap, UDIM / plain, Shape / Skyline,
    Fixed / Fit, groups, `first_page`, `keep_pinned_in_place`), `pack()`. `udim.h` and
    `lightmap.h` of the phase-3 file folded in here (the plan's change).
  - `report.h`, `.cc`: `PackReport`, `measure_pack()` (the independent check on the
    stored `float2`), `format_pack_report()`.
  - Tests: `test_uv_pack` (unit, 0.5 s), `test_uv_expect_pack` (the table; short:
    57 runs, 16 s; `test_uv_expect_pack_long` adds K1 p1, 60 runs, 30 s).
    `support/uv_pack_input.h` reads a layout's UVs per UV vertex and the front material
    as groups. The evaluator takes `EvalInput::pack` (`PackMeasure`) for Pages,
    PaddingViolations, Waste, TexelQuant, MixedPages and PinnedRescaled; with it the
    overlap test runs between charts and `NotInjective` adds chart pairs that cross,
    touch or contain.
  - K4's density is 1000 texels a metre (`cases_kz.cc`; the entry's reason updated). The
    Blender manifest still labels K4 "density=1024": it is recorded Blender output and
    the mesh (and its hash) didn't change, since the density is only a packing setting.
- **Defaults** (fixed before any case ran): texture 4096 texels, padding 4; lightmap
  padding 2; Fit to one page; ⌈p/2⌉ page border; 16 halvings and 8 bisections in Fit.
- **One fix attempt, spent on K1 p1** (`Waste ≤ 0.25`, 0.275 at first): masks were
  rasterized with the chart's box minimum at 0, so the coverage margin e always spilled
  into pixel −1 and each chart covered one texel more than the plan's "box minimum at e".
  Anchoring at e (as planned) gave 0.235. It also lowered waste on K1 p0, K5 at 64² and
  T5; every other number was unchanged. Not a tuning: it implements the plan as written.
- **Speed:** the scan first re-tests the mask row that collided last (the answer doesn't
  change); K5 at 4096 went from 14 s to 0.8 s a run (`docs/debugging.md`).
- **Results.** Every type (double, float, Lattice) gives the same numbers. 60 runs; 111
  entry checks pass, 6 recorded (2 entries × 3 types), none not measured, no floor
  failure. Padding violations are 0 on every run.

  | Case (point) | Pages | Density (texels/m) | Waste | Texel CV | Smallest gap | Outcome |
  |---|---|---|---|---|---|---|
  | K1 n=10 | 1 | 404.8 | 0.023 | 2·10⁻¹⁵ | 4 | pass (padding, waste ≤ 0.25) |
  | K1 n=100 (long) | 1 | 35.84 | 0.235 | 2·10⁻¹³ | 4 | pass |
  | K2 count=50, 500 | 1 | 510.1 | 0.007 | ≤ 4·10⁻¹⁵ | 4 | pass (CV ≤ 2⁻¹⁰, padding) |
  | K3 | 1 | 6.54 | 0.9999 | 0 | 4 | **recorded**: `Waste ≤ 0.5` (predicted) |
  | K4 (1000/m) | 16 | 1000 | 0.046 | 0 | > 4 | pass (pages ≤ 16, padding) |
  | K5 64², pad 2 | 1 | 2.31 | 0.463 | 0 | 2 | pass (≤ 0.6) |
  | K5 64², pad 4 | 1 | 1.71 | 0.704 | 0 | 4 | **recorded**: `Waste ≤ 0.6` |
  | K5 1 k², pad 2 / 4 | 1 | 42.35 / 42.15 | 0.292 / 0.298 | 0 | 2 / 4 | pass (≤ 0.35) |
  | K5 4 k², pad 2 / 4 | 1 | 170.1 / 170.0 | 0.286 / 0.287 | 0 | 2 / 4 | pass |
  | K6 (two groups) | 2 | 1020 | 0.504 | 0 | — | pass (mixed pages 0) |
  | K7 point, line | 0 | — | — | — | — | pass (`ZeroAreaChart`) |
  | P8 | 1 | 508.7 | 0.503 | 0 | 4 | pass (pinned rescaled 0, padding) |
  | T5 | 1 | 1360 | 0.247 | 0 | 4 | pass (`NotInjective` 0 with pairs) |
  | N4 tile 0 / 11 / 99, 8 k | 1 | 1021 | 0.006 | 0 | — | pass (texel quant 2.4·10⁻⁴ / 4.6·10⁻⁴ / 3.7·10⁻³ ≤ 2⁻⁷) |

  - Fit took 10–16 trials (K3 16); K4 one (fixed density). Pack time per run: ≤ 0.07 s
    for small cases, 0.8 s for K2, K5 at 4 k and the 4 k pages of K1 p0, 0.37 s for N4 at
    8 k, 1.5 s for K1 p1's 10⁴ charts (its unwrap takes 2.7 s).
- **Recorded for the owner:**
  1. K3 `Waste ≤ 0.5`: impossible with square pages, as the plan predicted. The 10⁴:1
     strip (625 m × 0.0625 m) sets the density, so the strips cover 10⁻⁴ of the page.
     Recommendation: drop the entry, or measure K3's waste over the strips' bounding
     boxes.
  2. K5 at 64², padding 4, `Waste ≤ 0.6`: 0.704. The charts are 2–20 texels across, so
     coverage, the half-texel inset and 4 texels of padding a chart dominate (the review
     estimated 0.60–0.64 for a shelf layout). Recommendation: raise the bound for that
     point to 0.75, or accept as a known failure.
  3. Groups take disjoint page ranges (group 0 from `first_page`, the next after it), so
     no tile holds two groups. The alternative, every group restarting at UDIM 1001 as
     separate texture sets do in DCC tools, would need MixedPages and padding measured
     per (group, tile). Recommendation: keep disjoint ranges until a consumer asks.
  4. §4.6's "alignment to an axis, for packing" is built as a rigid rotation (the
     minimum-area rectangle), not as a UV-space solver term that bends charts; nothing in
     the table needs the term. Recommendation: keep; add the term when a recipe needs it.
  5. Overflow under a page limit: if even Fit's smallest trial (d₀ / 2¹⁶) doesn't fit,
     that trial is used and the charts that don't fit are `Overflow` (not placed). A
     finer per-chart rule (the review's) isn't built. `keep_pinned_in_place` works for
     the first group only; other groups' pinned charts are translated (counted
     `kept_demoted`).
- **Left for W17:** writing the UVs and `uv.L.page`, pack mode `None`, `unwrap()` end to
  end.
- **Existing results:** `pack()` is new and nothing else calls it. The evaluator changes
  apply only when `EvalInput::pack` is set, and K4's density is read only by the pack
  test (`gen_k4` ignores it), so the other families' results can't change; the long UV
  tests other than the pipeline's weren't rerun. Short tests (`-LE long`, -j2): 109 of
  110 pass, 1 skipped (`test_blend_mesh`, no local corpus). `-R
  "unwrap|fallback|cuts|auto|pack"`: 10 of 10 pass, including
  `test_uv_expect_pack_long` (30 s) and `test_uv_expect_unwrap_long` (21 s).
- **Owner decisions (2026-12-08; "Yes use recommendations"):**
  1. K3's `Waste <= 0.5` is dropped: on a square page the 625 m strip sets the density,
     so the strips cover about 1e-4 of it whatever the packer does.
  2. K5 at 64² with padding 4 gets `Waste <= 0.75` (measured 0.704); 64² padding 2 keeps
     0.6.
  3. Groups keep disjoint page ranges; no tile holds two groups.
  4. Axis alignment stays a rigid rotation to the minimum-area rectangle; a solver term
     is added when a recipe needs it.
  5. Accepted as limits for now: overflow under a page limit uses Fit's smallest trial
     and marks the charts that don't fit `Overflow`; `keep_pinned_in_place` holds only in
     the first group (others are translated and counted `kept_demoted`).
  - After the table change: 114 `kPack` checks pass (long sweep), no known failures.

## W17

The API and the write path. **Built 2026-12-08 on branch `uv-w17`.** Plan:
[2026-12-08-uv-w17-api.md](2026-12-08-uv-w17-api.md) (v2, after its fresh-context
review).

- **Code:**
  - `topo/edit/`: `Editor::set_attr_bulk(g, column, rows, bytes)`, a new primitive
    (`OpKind::SetAttrBulk`, appended). Dynamic, non-Topo, ref-free columns only. Rows are
    captured for rollback and undo (`Editor::capture`, split out of `touch`) but not marked
    for the index, grid or `EditTess`, and the write isn't validated, so an unwrap through
    the editor costs no cache work. `apply_op` moved to `editor_impl_apply.h`, because
    `editor_impl_txn.h` was over 40 KB.
  - `uv/api.h`, `.cc`: `unwrap(Complex&, ...)` (bulk) and `unwrap(Editor&, ...)`, both
    applying one `UnwrapPlan` that `plan_unwrap` computes. `UnwrapOptions` covers the
    layout, the charting mode (`AutoOptions`, Seams by default), `include_apertures`,
    `determinism`, `PackOptions` and the two write flags. `UnwrapReport` holds the code,
    the pipeline, charting and pack reports, the flip counts, the excluded faces, the
    counts written, the chart-id offset and the undo steps.
  - `uv/pack/`: `PackMode::None`. `uv/seam_pipeline`: `SeamOptions::include_apertures`.
- **What is written:**
  - UVs on the final set's corners;
  - chart ids (offset past stale ids, NONE on excluded faces in the scope);
  - `uv.L.page` (the page number; NONE when a chart isn't placed or packing is off);
  - seams, by the plan's seam rule:
    - Auto mode clears the bits of edges whose faces are all charted;
    - a partial unwrap seams its scope boundary;
    - only bits that change are written.
- **Both paths are identical:** `test_uv_api --all` unwraps every default-sweep case point
  through the bulk path and the editor path on two complexes built alike. That is 693 runs
  over three types, with pack `None` everywhere, plain packing on the short list and the
  Pack cases, C4 in Auto mode, and C6 in Seams and Auto modes. The content hashes and the
  layout bytes are equal on every run (0 differ). The test also checks, on every run:
  - written corners are finite;
  - the client cache is untouched and still current;
  - the editor's cache isn't rebuilt and stays consistent;
  - a rebuild from the layout gives the result's charts;
  - pages match;
  - undo and redo restore the hashes.

  The kUnwrap entries on the read-back UVs give 541 pass, 1 known failure (T2 p1 float,
  W14's) and 40 not measured. These are W14's numbers; the not-measured count rose from 37
  to 40 because C6's single TBD became two entries per type.
- **C6** (`test_uv_expect_edit`, the owner's decision): the procedure is:
  1. a first unwrap;
  2. `split_edge` (1, 1)–(1, 2) and `split_face` of cell (0, 0);
  3. `changed_since` names exactly the 4 edited faces;
  4. the partial unwrap gives 1 chart, offset 2, with 4 boundary seams set;
  5. a full re-unwrap gives 4 charts. It differs from the partial result in 28 rows, as
     the owner allowed, because the boundary seams stay.

  UntouchedChanged is 0 and RerunDiff (editor against bulk on a fresh copy) is 0 in all
  three types. All 27 entry checks pass.
- **One fix attempt, spent on the editor path:** the first `set_attr_bulk` called
  `after_write` once after the loop. The editor then read its own writes as foreign, and
  the transaction wasn't journaled (`docs/debugging.md`).
- **Tests:**
  - `test_edit_attr_bulk` (new): refusals, undo/redo with `verify_redo`, rollback, a
    duplicate row, float2, bool and side columns, all four validation modes, no cache work;
  - `test_uv_api` (new): short, 128 runs in 12 s; `test_uv_api_long` (`--all`, label
    `long`, TIMEOUT 3600) takes 133 s;
  - `test_uv_expect_edit` (new; 0.5 s).
- **Runs:**
  - The short suite (`-LE long`, -j2): 113 of 113 pass; `test_blend_mesh` is skipped (no
    local corpus).
  - The full long suite (`-L long -j1`): 16 of 16 pass, including `test_edit_random`,
    `test_topo_determinism`, `test_tess_cache_road`, `test_daylit_road`, the UV pipeline's
    long tests and `test_uv_api_long`. `test_uv_api_long` took 1711 s in that run, before
    its packed runs were limited; the limited test was rerun alone (133 s, all pass).
- **Recorded for the owner:**
  1. **Undo steps (deviation from P5):** an unwrap is one undo step for its values, plus
     one barrier per column it had to add (seam, chart, page). The first unwrap of a
     layout that has never been packed is usually 3 steps; later ones are 1. A refusal
     after a barrier undoes the barriers. Recommendation: accept, since the columns can't
     be added inside a transaction.
  2. **Partial unwraps seam their scope boundary:** this keeps "rebuild from the layout =
     result" true. The cost is that a hand-seamed chart stays split, and C6's re-unwrap
     ends with 4 charts instead of 2. Recommendation: keep; add an option to widen the
     scope to whole touched charts if wanted.
  3. **A partial unwrap packs only its own charts**, onto the pages the options name, so
     with packing on they can overlap the charts it doesn't touch. Recommendation: accept
     as a limit; use pack `None` or a separate `first_page` for partial unwraps until
     packing around fixed charts is needed.
  4. **`uv.L.page`:** UDIM mode writes the tile index, although §4.2 says page is for
     non-UDIM modes. The column's default stays 0, so a face never written reads page 0.
     Recommendation: keep both, as documented in `api.h`.
  5. `Determinism::Relaxed` is accepted but behaves as Strict; no stage has a relaxed
     mode.
  6. **Packing is slow on long strips:** packing D5 (spiral strips, 10 and 100 turns)
     and G5 (n = 10⁴) takes about 25–100 s per `pack()` (W16's code, measured here).
     `test_uv_api` therefore packs only the short list and the Pack cases.
     Recommendation: a W16 follow-up if a consumer packs such charts.
- **Owner's decisions (2026-12-08):** "1: make a note of this in claude.md. go with your
  recommendations for 1-6."
  1. Accepted: an unwrap is one undo step for its values plus one per column it adds
     (noted in `CLAUDE.md`).
  2. Kept: partial unwraps seam their scope boundary; an option to widen the scope to
     whole touched charts only if wanted later.
  3. Accepted as a limit: a partial unwrap packs only its own charts (use pack `None` or
     a separate `first_page`).
  4. Kept: `uv.L.page` holds the UDIM tile index in UDIM mode, default 0.
  5. `Determinism::Relaxed` stays an alias of Strict for now.
  6. Slow packing of long strips is a W16 follow-up, done only if a consumer needs it.

## W18

Probes and determinism, measure only (the owner's narrowing, 2026-12-06). **Built
2026-12-08 on branch `uv-w18`.** Plan: [2026-12-08-uv-w18-probes.md](2026-12-08-uv-w18-probes.md)
(v2, after its fresh-context review).

- **Code:**
  - Tests: `test_uv_probes` (short, about 2 s) and `test_uv_probes_long` (`--all`, label
    `long`, about 310 s); `test_uv_determinism` (short, about 1 s) and
    `test_uv_determinism_long` (`--all`, label `long`, about 430 s).
  - Support: `UvTestMesh::vert_key` / `face_key` (IDs follow elements through a
    renumbering), corner maps and `jittered` in `uv_probe.h`, `uv_probe_diff.h` (the
    comparison), `EvalInput::probe` (`ProbeMeasure`) in the evaluator.
  - `tests/data/uv/determinism/win-clang-cl.txt` and `win-msvc.txt`: 647 layout hashes
    each, from the generated cases only.
  - One fix in shared code, `uv/chart/cut.cc` (below).
- **What doesn't gate:** no difference fails a test. `test_uv_probes` fails only if an
  exact probe's mesh doesn't build while its reference does, or an ID-keeping
  renumbering builds a different complex. `test_uv_determinism` fails only on a crash.
- **ProbeDiff entries (N1, N2, F3) are measured.** `test_uv_probes` supplies
  `EvalInput::probe`, and the entry gets an ordinary verdict; a Fail is printed as "over
  the bound (measured, not gated)". The family tests don't supply it, so they still
  count these entries as not measured ("measured by test_uv_probes"). The measure is
  `direct` (after the known undo) for N1 and N2, and `aligned` (after the best rigid fit)
  for F3. **Result: 204 of 204 within the bound** (six families, every type): N1 and N2
  are bit-identical to N2-p3, and F3 p3 and p4 equal p1 within 2^-30.
- **Thread counts (P1):** 647 runs (the default sweep, three types; pack `None`, plain
  packing on the Pack cases, C4 in Auto mode too), each at 1, 2 and N = 12 threads.
  **0 differ**, byte for byte over every layout column and the content hash.
  - "1" runs the unwrap as one pool task (chunked loops serial, ordering and
    factorization on one worker). "2" sets the band count to 2; the ordering and the
    factorization use the pool's 12 workers there, as under N, so both of the solver's
    extremes are compared but not two solver threads.
- **Compilers:** clang-cl and MSVC (`cl` 14.52), both Release on Windows x64: **0 of 647
  layout hashes differ.** Linux (gcc, clang, `-march=x86-64-v3`) wasn't run here; its CI
  job reports against these files without gating.
- **The probes** (pipeline in Seams mode on every default-sweep point; C4 in Auto mode
  too; table: runs, bit-identical, then by the worst difference relative to the chart's
  UV diameter):

  | Probe | Types | Runs | Bit-identical | ≤ 2^-30 | ≤ 2^-20 | ≤ 2^-10 | larger | n/a |
  |---|---|---|---|---|---|---|---|---|
  | scale 2^-20, 2^20, 2^7 (each) | D, F | 406 | 406 | | | | | |
  | translate | D | 119 | 119 | | | | | 87 (not exact) |
  | rotate (y, z, x) | D, F | 406 | 371 | 25 | 2 | 1 | 7 | |
  | (−x, −y, z) | D, F | 406 | 345 | 41 | | 3 | 17 | |
  | mirror (x, z, y) | D, F | 406 | 346 | 44 | 6 | 2 | 8 | |
  | loop heads | all | 587 | 148 | 386 | 27 | 2 | 24 | |
  | positions, polygons (IDs kept; each) | all | 587 | 587 (same complex) | | | | | |
  | IDs renumbered (no claim) | all | 587 | 83 | 296 | 118 | 3 | 87 | |
  | jitter 2^-20 L (no claim) | D | 200 | 0 | | 149 | 10 | 41 | 13 don't build |
  | rotation 0.3 rad (no claim) | D | 199 | 24 | 94 | 37 | 3 | 41 | 13 don't build |

  - **Exact, as the plan promised:** power-of-two scales and representable translations
    are bit-identical everywhere (P1's normalization); renumbering positions or polygons
    with IDs kept builds the same complex (the builder sorts by ID).
  - **Rounding:** most axis-map and loop-head differences are below 2^-40 of the
    diameter (sums in another order), well inside `kProbeTol`.
  - **No flip** changed under any exact probe, and no exact probe mirrored a chart.
- **Candidates for the owner** (an exact probe that changed the chart structure, the
  added seams, a fallback step or the flip count, or moved UVs more than 2^-10 of the
  diameter):
  1. **Loop heads (24 runs: D4, C4, Z1, D2, D6, D5, T2):** the feedback splits (and, in
     C4's Auto mode, the automatic seams) differ when only the loop heads rotate. Chart
     counts and steps are the same except D6 h=4 double (55 → 36 charts). Likely cause:
     `plan_split` sums a face's corner positions in corner order (its centroid), and the
     face graph is built in corner order, so rounding breaks the many exact ties of a
     grid differently. Not fixed (the one fix attempt went to the cut, below).
  2. **Axis maps (33 runs: C2, C3, C4, D2, D4, D6, F5, T11, Z1):** the same kind of
     outcome change (seams or chart counts) under an exact rotation or reflection. Where
     T(f) changed too, the cause is §5.3's known dependence of T(f) on the projection
     axis: cocircular planar quads (C2 kind=1's cylinder, 1 → 2
     charts and step 3 → 1) and non-planar faces (F5's wavy n-gons, up to 2^-6;
     `docs/debugging.md`). Where it didn't (D2, D4, D6, Z1), the feedback splits differ,
     as in item 1.
  3. **T(f) ties with a rounding-level effect (72 runs):** T(f) triangles changed under an
     axis map, UVs within 2^-20. Benign.
  4. **IDs renumbered (no claim):** 58 runs change structure or seams, as expected when
     tie-breaks move; T7 base=0 seed=1 comes out mirrored (its random fronts: the
     orientation follows the lowest face ID, which the renumbering moves).
  5. **Jitter and the inexact rotation (no claim):** where the outcome doesn't change, the
     jitter moves UVs by 2^-21 to 2^-24 of the diameter, about 0.06–0.5 × ε (the probe
     matrix); cases with exact ties (grids, C4, the D cases) can change their outcome. 13 moved meshes don't build (F2's crossing loops, C5, N3:
     points leave their planes) and count as not applicable.
- **One fix attempt (shared code), the cut graph's edge order:** the loop-head probe on C2
  kind=2 (holed torus) cut a different set of edges with the same chart count, UVs 0.76
  of the diameter apart. `uv/chart/cut.cc` ordered the chart graph's edges by
  chart-local UV vertex indices, which `ChartSet` numbers in order of first appearance
  over the corners (so by the loop heads); the cotree's BFS followed that order. Now the
  edges are keyed by their ends' persistent-ID ranks. C2 kind=2's loop-head difference
  fell to 2^-31. Every existing test result is unchanged (below).
- **Runs:**
  - Short suite (`-LE long`, -j2): 115 of 115 pass; `test_blend_mesh` skipped.
  - Full long suite (`-L long -j1`, after the cut fix): 17 of 18 passed on the first run;
    `test_uv_probes_long` failed its harness check because jittered and rotated meshes
    (no claim) that don't build were counted as harness failures. Those now count as not
    applicable, and the rerun of `test_uv_probes`, `test_uv_probes_long` and
    `test_uv_determinism` passes (311 s for the long one; the numbers above are the
    same in both runs). `test_uv_expect_unwrap_long` still gives
    541 pass, 1 known failure, 40 not measured, as in W14 and W17.
- **Plan deviations:** "2 threads" is two bands for the chunked loops only (above). The
  plan's "hashes ... which every CI job checks" became per-platform files that report and
  never gate (the owner's narrowing).
- **For the owner:**
  1. **Feedback splits depend on the loop heads** (candidate 1). Recommendation: one
     follow-up attempt in `uv/chart/feedback.cc`: sum each face's corners from its
     lowest-ID vertex and add the face graph's edges in edge-row order, then rerun the
     loop-head probe. Or accept it as a tie effect, since chart counts and steps hold
     except D6 h=4.
  2. **T(f) of cocircular or non-planar faces depends on the axes** (candidate 2), so
     an exact rotation can change the chart outcome (C2 kind=1: 1 → 2 charts).
     Recommendation: accept and record it as a limit of P1's "same UVs up to the
     similarity"; a fix would make `triangulate_poly`'s ties break by vertex ID, a
     change to `topo` outside UV's scope.
  3. **F3's bound `kProbeTol = 2^-30` is below `float2` resolution** (the review's
     finding 2). It passes today because F3's results are bit-identical or within
     2^-47, but any real reordering would fail it. Recommendation: express `ProbeDiff`
     bounds in float ulps of the chart's largest |u| (the test already prints it), or
     raise F3's bound to 2^-20.
  4. **Per-platform hashes:** clang-cl and MSVC agree on all 647. Recommendation: keep
     both files, rerun `test_uv_determinism --all --record` when an intended change
     moves the output, and add the Linux files from CI when it next runs.
  5. **T7 mirrored under renumbered IDs** (no claim): the orientation of a chart whose
     fronts disagree follows its lowest face ID. Recommendation: accept (it is the
     designed tie-break).
- **Owner's decisions (2026-12-08):** "Yes push master and go with recommendations".
  1. Feedback splits that follow the loop heads: one fix attempt in
     `uv/chart/feedback.cc` (W18b): each face's sums start at its lowest-ID vertex and
     the face graph's edges are added in edge-row order; then the loop-head probe is
     rerun. If differences remain, they are recorded and accepted as a tie effect.
  2. T(f) ties that follow the axes: accepted and recorded as a limit of P1's "same UVs
     up to the similarity"; `triangulate_poly` is not changed.
  3. `ProbeDiff` bounds are expressed in float ulps (W18b), since `kProbeTol` = 2^-30 is
     below `float2` resolution.
  4. Both hash files are kept; rerun `test_uv_determinism --all --record` after an
     intended output change, and add the Linux files from CI.
  5. T7 mirrored under renumbered IDs: accepted (the designed tie-break).

## W18b

Follow-ups to W18: the owner's decisions 1 and 3 (2026-12-08, "Yes push master and go
with recommendations"). **Built 2026-12-08 on branch `uv-w18b`.** Plan: the W18b section
of [2026-12-08-uv-w18-probes.md](2026-12-08-uv-w18-probes.md).

- **Decision 1, the one fix attempt** (`uv/chart/feedback.cc`, `plan_split`): each
  face's centroid sums its corners in vertex-ID order (lowest first; all of a face's
  loops, so faces with holes are covered too), and the face graph's edges are added in
  edge-row order, each edge's ends ordered by face rank.
- **The loop-head probe, before (W18) → after** (587 runs; bit-identical, then by the
  worst aligned difference relative to the chart's diameter):

  | | Bit-identical | ≤ 2^-30 | ≤ 2^-20 | ≤ 2^-10 | larger | Candidates |
  |---|---|---|---|---|---|---|
  | W18 | 148 | 386 | 27 | 2 | 24 | 24 (D4, C4, Z1, D2, D6, D5, T2) |
  | W18b | 148 | 387 | 28 | 2 | 22 | 22 (D4, C4, Z1, D2, D6, T2) |

  - D5 is no longer a candidate. The other 22 still split along different edges with
    the same chart counts and steps, except D6 h=4 double, still 55 → 36 charts.
  - **Outcome: not fixed. The remaining differences are accepted as a tie effect**, as
    the owner decided; no second attempt. Likely remaining sources (not verified): the
    pinch pass walks UV vertices in chart-local order, and the worst-area seed and the
    overlap faces follow the solver's UVs, which differ by rounding
    (`docs/debugging.md`).
  - Other probes moved by one or two runs between buckets (mirror: 6 → 5 at ≤ 2^-20, 8 → 9
    larger; rotate 0.3 rad: 94 → 93 at ≤ 2^-30; IDs renumbered: 83 → 82 identical, 87 → 88
    larger), as expected when split tie-breaks change.
- **Decision 3, `ProbeDiff` bounds in float ulps:**
  - `uv_probe_diff.h`: `direct_ulps` and the new `aligned_ulps` are in float ulps of the
    reference chart's UV diameter D, ulp(D) = 2^(floor(log2 D) − 23).
  - `expect.h`: `kProbeTol` (2^-30, relative) is replaced by `kProbeUlps` = 8. The
    reasoning sits beside it: one storage rounding of each coordinate of a UV within 4 D
    of the origin is at most 4 ulp(D) per axis, under 6 ulp(D) in all, plus slack for
    the rigid fit; about 2^-21 to 2^-20 of D. F3's entry uses it; N1 and N2 stay at 0.
  - `test_uv_probes` passes the ulp measure to the evaluator. **ProbeDiff: 204 of 204
    within the bound, every one at 0 ulps.** The probes still never gate.
  - The per-probe summary keeps its relative buckets; its "worst" column is now in ulps
    of D.
- **Output changes:** 2 of 647 layout hashes changed (D2 r=0.01 and D5 kind=1 turns=100,
  double). `win-clang-cl.txt` is re-recorded. **`win-msvc.txt` is not:** the worktree
  has no MSVC build dir, so those 2 lines are stale until someone reruns
  `test_uv_determinism --all --record` in an MSVC Release tree.
- **Unchanged:** the kUnwrap table (541 pass, 1 known failure, 40 not measured; splits
  553, could not split 0), C4's chart counts (cube 6, cylinder 2 / 4 / 2, sphere
  2 / 4 / 4, torus 4 / 3 / 4, terrain 1, massing 11; 60 of 60 checks pass), and thread
  determinism (647 runs, 0 differ at 1, 2 and 12 threads).
- **Runs** (clang-cl Release):
  - short suite (`-LE long`, -j2): 115 of 115 pass (`test_blend_mesh` skipped, no local
    corpus);
  - `test_uv_probes_long` (297 s) and `test_uv_determinism_long` (439 s) pass;
  - UV long tests (`-L long -R "unwrap|fallback|cuts|auto|pack|api"`): 4 of 4 pass
    (`test_uv_expect_pack_long`, `test_uv_expect_unwrap_long`, `test_uv_fallback_sweep`,
    `test_uv_api_long`; no long test matches "cuts" or "auto").

## W19

Benchmarks, the .blend meshes, a mutation run and the design doc, under §4's scope
limits (measure and record; propose targets, don't optimize). **Built 2026-12-08 on
branch `uv-w19`.** Plan: [2026-12-08-uv-w19.md](2026-12-08-uv-w19.md) (v2, after its
fresh-context review). Design doc: [design/uv.md](../design/uv.md) (DEC-026).

- **Code (tests and tools only; no shared code changed):**
  - `tests/bench_uv.cc` (manual target, not a ctest): `--stages`, `--charting`,
    `--unwrap [--all]`, each single-threaded (`--threads 1`: the call inside one pool
    task with one band) and threaded (the pool's 12 workers). `tests/support/uv_bench.h`
    holds Z1's mesh and `run_serial`, now shared with `bench_uv_xl`.
  - uvlab `--timing`: wall time by phase, printed and in `timing.json`; pipeline runs
    now record their time (`docs/debugging.md`).
  - `tools/uv/mutate.mjs`: the mutation run (below).
  - Seven small checks in six short tests, each killing a surviving mutant (below).
- **Strict against Relaxed: skipped.** `Determinism::Relaxed` behaves as Strict (W17
  decision 5), so the comparison would time the same code twice.
- **How it was measured:** clang-cl Release, the reference machine, one benchmark process
  at a time, nothing else running. Stages: `--kernel sse2` (W9b decision 3), best of 3.
  **Caveat:** on this day the machine ran the same code 2.2–2.4× slower than on
  2026-12-06: `bench_uv_xl --stage lscm --kind sphere --threads 1 --kernel sse2` took
  18.4 s against W9b's 7.7 s, with no code change under litestl `solve/` and the
  machine idle (`docs/debugging.md`). The M and L figures below may be high by a similar
  factor; the XL stage figures are W9b's (same code), with today's check beside them.

### §8.3's wall-time targets

Single-threaded figures are judged (§8.3); threaded ones are given for reference. Z1 is
a grid and a sphere cut pole to pole; on the grid LSCM is exact, so the nonlinear
stages are judged on the sphere.

| Stage | Size | Target | Measured, 1 thread | 12 threads | Verdict |
|---|---|---|---|---|---|
| LSCM (assembly, factor, solve) | M | 0.05 s | grid 0.024, sphere 0.020 | 0.022, 0.018 | met |
| | L | 0.8 s (goal 0.5) | grid 0.37, sphere 0.88–0.90 | 0.24, 0.57 | **missed** (sphere) |
| | XL | 10 s | W9b: grid 8.3, sphere 7.7; today 20.8, 18.6 | today 8.3, 8.2 | met on W9b's figure; missed today |
| ABF++ (to convergence) | M | 0.5 s | sphere 0.089 (7 Newton factorizations) | 0.082 | met |
| | L | 5 s | sphere 4.41–4.48 (6) | 2.33 | met |
| | XL | 60 s | W9b: sphere 29.1 | 11.6 | met |
| ARAP, 20 iterations, without the initializer | M | 0.1 s | sphere 0.025 | 0.025 | met |
| | L | 1 s | sphere 0.93, grid 0.87 | 0.64, 0.61 | met |
| | XL | 15 s | W9b: sphere 6.1 | 3.5 | met |
| Tutte+SD (to convergence) | M | 0.5 s | sphere 0.10 (10 factorizations) | 0.086 | met |
| | L | 5 s | sphere 6.23–6.24 (10) | 2.46–2.73 | **missed** |
| | XL | 180 s | W9b: sphere 44.2 | 14.1 | met |
| Charting from seams | M | 0.02 s | 0.004–0.005 | 0.004–0.005 | met |
| | L | 0.2 s | 0.05–0.15 | 0.05–0.16 | met |
| | XL | 2 s | 2.47–2.51 | 2.45–2.55 | **missed** |
| Automatic charting (`auto_chart` + merge) | M | 0.2 s | grid 0.008, Z2 0.009; sphere 0.011 + merge 0.30 | similar | **missed** (sphere, the merge) |
| | L | 2 s | grid 0.09, Z2 0.36; sphere 0.13 + merge 7.8 | sphere 0.41 + 8.5 | **missed** (sphere, the merge) |
| | XL | 20 s | grid 4.9, Z2 6.1; sphere 6.6 + merge 207 | sphere 6.6 + 112 | **missed** (sphere, the merge) |
| Packing, per 10⁴ charts | | 1 s | K1 n=100 (10⁴ charts): 4.35 s | 4.24 | **missed** |
| Every case, whole `unwrap` | | 10 s | 191 default-sweep points (double): `unwrap` ≤ 8.4 s on every one; with `pack()`, 6 over 10 s | | met for `unwrap`; **missed** with packing |

- **Sizes:** Z1 M/L/XL = 1.0·10⁴, 1.0·10⁵, 1.0·10⁶ triangles; Z2 at about 2 triangles a
  face (9.9·10⁴ and 1.0·10⁶ at L and XL; the XL point is outside its sweep).
- **Factor sizes** (`LinearStats`, L): LSCM grid nnz(L) 9.6·10⁶ (n = 101 246), sphere
  8.3·10⁶; ARAP's scalar Laplacian 2.1–2.5·10⁶; Tutte+SD and ABF++ 8.2·10⁶. XL: LSCM
  1.1·10⁸ (grid), 9.9·10⁷ (sphere).
- **Iterations** (L, sphere): ABF++ 6 Newton iterations; ARAP 13 local/global (47 on the
  grid); Tutte+SD 11 from LSCM's start.
- **Where the misses come from:**
  - **Automatic charting's merge pass** dominates on curved input: each candidate is
    solved by the requested method (ABF++) and judged, so on the sphere it costs several
    whole-mesh solves (7–8 attempts, 207 s at XL single-threaded). `auto_chart` itself is
    within every target (4.9–6.6 s at XL against 20 s).
  - **Packing** is slow on large or long charts, not on many small ones: one chart of
    10⁵ triangles packs in 16 s, of 10⁶ in 70 s; G5 (n = 10⁴) 121 s; D5 kind=1 turns=100
    252 s (W17 already recorded the strips). K1's 10⁴ charts take 4.4 s.
  - **Charting from seams at XL** (2.5 s) and **LSCM and Tutte+SD at L** are within
    1.1–1.25× of their targets, inside today's machine slowdown.
- **Whole unwrap, Z and the largest point of each group** (`bench_uv --unwrap`, 1 thread
  / 12 threads; `unwrap` then `pack`):
  - Z1 grid: 10⁵ 2.2 / 1.8 s (+ pack 16 s); 10⁶ 37 / 25 s (+ pack 70 s).
  - Z1 sphere: 10⁵ 10.1 / 7.0 s (ABF++ rejects the whole sphere, feedback splits it in 2,
    3 solves); 10⁶ 150 / 76 s (+ pack 65–71 s).
  - Z2: 10⁵ faces 4.7 / 3.9 s (+ pack 25 s).
  - K1 n=100: 8.4 / 6.3 s (+ pack 4.4 s); per-chart overhead, about 0.8 ms a chart.
  - Every other group's largest point: `unwrap` ≤ 5.8 s (D5 kind=0 turns=1000); packing
    as above.
- **Proposed targets for the owner** (each with the measured figure; no optimization was
  done):
  1. LSCM at L: 1.0 s (measured 0.88–0.90 s on the sphere); the 0.5 s goal stays.
  2. Tutte+SD at L: 8 s (measured 6.2 s).
  3. Charting from seams at XL: 3 s (measured 2.5 s).
  4. Automatic charting: keep M 0.2 / L 2 / XL 20 s for `auto_chart`, and give the
     merge pass its own target in whole-mesh solves of the requested method: at most 10
     (measured 7–8 attempts on the sphere), or cap its work at XL.
  5. Packing per 10⁴ small charts: 5 s (measured 4.4 s). Packing one large or long chart
     (16–250 s) goes with W17 decision 6's follow-up, only if a consumer needs it.
  6. Whole `unwrap` per case: keep 10 s for `unwrap` (met on every default point) and
     judge `pack()` separately under item 5; Z1's sphere at 10⁵ (10.1 s) is a heavy
     point: 15 s; Z1 and Z2 at XL: 180 s.
  7. Re-measure the M and L rows on a day the calibration run matches W9b's.

### The .blend meshes (OI-UV-1; private, local only)

- **How to run** (the report stays outside the repo; nothing from it is committed):

  ```
  ut_uvlab --out=<local dir> --cases=blend --blend-dir=<converted meshes>
           --methods=unwrap,auto,abf,lscm --coords=double,float --timing
  ```

  `test_blend_mesh` with `UBERTOPO_BLEND_DIR` set passes.
- **Aggregate result, not graded:** every mesh of the local corpus ran, every layout, in
  double and float; 0 errors. The pipeline in Seams mode (`unwrap`) and in Auto mode
  (`auto`) accepted every chart: no flips, no overlaps, every chart injective, worst
  angle p95 1.3 (the bound is 2.0). The single stages without the fallback (ABF++, LSCM)
  fail on most layouts (flips and overlaps), as expected of artists' seams. The slowest
  `unwrap` took under 8 s, on a mesh of under 2.5·10⁴ triangles.
- Some charts come out mirrored as a whole; uvlab reports that, and it is not a flip.

### uvlab's default report (OI-UV-11)

- `ut_uvlab --out=<dir> --timing` (400 runs, the two baselines, double): **20 s** today,
  not OI-UV-11's 55 s (and on a slow day for the machine, above), so the slowdown
  OI-UV-11 saw is not reproduced.
- Where the time goes: views (rendering and PNG compression) 16.7 s (83 %), run files
  0.8 s, build 0.5 s, metrics 0.45 s, chart sets 0.27 s, the methods 0.01 s.
- One case dominates the views: K1 n=100 (10⁴ charts) takes 2.6–5.9 s of rendering for
  its planar run, 0.37 s a view; no other run takes over 0.25 s.
- **Fix:** none needed in the renderer for OI-UV-11. The one cheap fix made was in the
  timing itself (pipeline runs reported 0 ns). Rendering a run's views in parallel would
  cut most of the 16.7 s; not done (not obvious, and the report is fast enough).

### The mutation run

- `node tools/uv/mutate.mjs [--only M01,M02] [--out file]`: 30 hand-made mutants over
  `uv/` (acceptance, classes, the chain and feedback, cuts, charting and merging,
  packing, the API, the nonlinear solves, metrics, the guard). Each is built and run
  against the short UV tests (`-LE long -R "uv|tess_overlay|dcc_serialize" -E
  compile_`, 40 tests, about 4 minutes a mutant); a journal in the build directory
  restores the source if the run is interrupted. litestl's `solve/` was not mutated
  (out of this run's scope; an option for the owner).
- **Result: 20 killed, 10 survived, 0 invalid.** Baseline and the final clean run: 40 of
  40 pass.
- **Killed by a new small test (7),** each checked with `--only` (7 of 7 killed):
  - M02 (accept.cc: a UV triangle of zero area isn't counted as flipped):
    `test_uv_pins` counts a 2 × 1 strip collapsed onto u as all flipped, in either
    orientation.
  - M16 (auto.cc: charts join within half the angle limit): `test_uv_auto` folds two
    quads by 50° (one chart) and 80° (two), with the cost terms and merging off.
  - M17 (merge.cc: merging ignores its own bound): `test_uv_auto`'s capped cylinder
    with `MergeOptions::angle_p95 = -1` merges nothing and counts
    `rejected_merge_bound`.
  - M21 (api.cc: chart ids of a partial unwrap start at the largest id outside the
    scope, not one past it): C6 in `test_uv_expect_edit` checks `chart_offset` and
    that no scope face's id is at or below the largest outside it.
  - M27 (tutte_sd.cc: Tutte+SD always starts from Tutte): `test_uv_expect_tutte_sd`
    checks a flat strip starts from LSCM's layout with the default options.
  - M28 (overlap.cc: neighbouring boundary segments folded back over each other aren't
    a touch): `test_uv_overlap` collapses one triangle onto a line, where every pair of
    boundary segments are neighbours.
  - M29 (metrics.cc: p95 computed as p90): `test_uv_metrics` measures a 12 × 1 strip
    with its last cell stretched (1/12 of the area): p95 is 1, p90 would be 0.
- **Explained (3):**
  - M12 (chain.cc: the feedback before step 4 also takes charts whose last attempt was
    step 1): equivalent. With feedback on, a step-1 rejection for the bound or an
    overlap already went to feedback or was marked to skip steps 2–3, so the dropped
    guard never decides anything.
  - M15 (cut.cc: a closed chart's cut starts at the root, not at a vertex far from it):
    the cut is valid from any start. Starting far away makes the second sweep find
    the chart's approximate diameter, a quality heuristic that no test grades.
  - M25 (nonlinear.cc: the gradient test loosened from 2⁻³⁰ to 10⁻³): the solves still
    converge to layouts that pass acceptance and the expectation table. The
    determinism test sees it (3 of 107 recorded clang-cl hashes change: C2 kind=1, in
    every coordinate type) but doesn't fail, by the owner's W18 decision (measure
    only). A test that pins a solve's iterations or final gradient would kill it;
    not added (it would pin a tolerance, not a behaviour).
- **Owner's decisions (2026-12-08):** "Ok we'll go with your recommendations".
  1. The proposed targets are accepted: LSCM at L 1.0 s (the 0.5 s goal stays);
     Tutte+SD at L 8 s; charting from seams at XL 3 s; `auto_chart` keeps M 0.2 / L 2 /
     XL 20 s, and the merge pass's target is at most 10 whole-mesh solves of the
     requested method (met: 7–8 on the sphere), with no optimization now; packing 5 s
     per 10⁴ small charts; whole `unwrap` 10 s per case with `pack()` judged separately,
     15 s for Z1's sphere at 10⁵ and 180 s for Z1 and Z2 at XL.
  2. Packing of large or long charts stays with W17 decision 6's follow-up, done only
     if a consumer needs it.
  3. The M and L rows are re-measured on a day whose calibration matches W9b
     (`bench_uv_xl --stage lscm --kind sphere --threads 1 --kernel sse2` about 7.7 s)
     before their misses are treated as real.
  4. Mutating litestl's `solve/` stays optional and is not done now; it belongs with a
     future substantial change to `solve/` or a second consumer of it, in litestl.
  5. M25: no test pinning a solve's final gradient, and the determinism hashes stay
     measure-only.
  6. uvlab's views are not rendered in parallel (20 s is fast enough).
