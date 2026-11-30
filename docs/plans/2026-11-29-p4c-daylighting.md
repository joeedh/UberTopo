# P4c — Heightfield terrain and a daylit road (plan v2)

- **Date:** 2026-11-29
- **Phase:** P4c in [06 §3](../design/core-data-model/06-modules-litestl-and-phasing.md#3-phased-delivery),
  after [P4b](2026-11-18-p4b-surfaces.md). The owner chose the acceptance case on
  2026-11-29: *a daylit road on heightfield terrain*. Everything else on P4b's P4c list
  moves to P4d (§1).
- **Inputs:**
  - [05 Geometry pools](../design/core-data-model/05-geometry-pools.md) §1 and §4
    (`Heightfield`: "a window into a terrain grid with its own frame");
  - [07 §17](../design/core-data-model/07-topology-api.md#17-surfaces-pcurves-and-the-refined-skeleton-p4b)
    and DEC-019 (what P4b built); DEC-020 (T(f) is owned by `topo`; `FaceTess` is its only
    producer);
  - [surfaces-from-curves](../research/curves/surfaces-from-curves.md) §2 (cut, fill and
    daylight lines);
  - OI-P4b-4 (the fill face is the CDT of its boundary, not an embankment).
- **Status:** v2, after a fresh-context review of v1 (§11). **The owner confirmed D1–D3 on
  2026-11-29** (Catmull–Rom, interior points in T(f), per-edge `.e.tol`). **Implemented
  2026-11-29** (W0–W7, DEC-024). §12 records how the code differs from this plan.

## 1. Scope: P4c now, P4d later

**P4c (this plan):**
- **`heightfield`**, a surface kind: a regular grid of height samples with a C1 bicubic
  interpolant. Its parameters are the frame's (x, y) (§3.1).
- **`drape3`**, a curve kind: a 2D curve lifted onto a heightfield, z = H(x, y). It lies on
  its heightfield by construction (§3.2).
- **`slope3`**, a surface kind: the cut and fill slopes on one side of a road, hinged on the
  road's outer border, in the border's (s, t) (§3.3).
- **Daylighting** (`curves/daylight.h`): find where the slopes meet the terrain by root
  finding, and fit the daylight lines with a certified gap to the terrain (§4).
- **The complex** (§5):
  - accept rules, and the validator's surface checks moved onto per-kind hooks;
  - **implicit pcurves** on heightfield faces;
  - a per-edge tolerance, **`.e.tol`**;
  - **interior points** in T(f) of heightfield faces;
  - the new validation checks, editor rules and BVH stamps;
  - **UTCX format 5**, with formats 3 and 4 read through a migration.
- **The acceptance case** (§6): a heightfield terrain tile crossed by a road. The road has
  cut and fill slopes on both sides and switches between them along its length. Terrain
  faces conform to the daylight lines. The model is built, validated, queried by ray, edited
  (a re-profile that re-daylights), undone, frozen and round-tripped in `double` and
  `Lattice`. This replaces P4b's fill face for the daylit case and closes OI-P4b-4.

**Moved to P4d:**
- the surface kinds `Plane` (its exact form is a `Coord`-dependent pool, 05 §5), `Sweep`
  and `BSplineSurface`;
- the in-plane check of a planar face's curved carriers (OI-P4b-7);
- inversion and closest-point queries for `road3` and `slope3` (OI-P4b-6), and a gap bound
  between their faces' T(f) and the surface. Heightfield inversion is trivial,
  (u, v) = (x, y), and comes with the kind;
- curve–curve and general curve–surface intersection: portals and bridges;
- junction surfaces;
- Bertolazzi–Frego G1 fitting, non-polynomial κ laws (OI-P4a-3), septic approximation;
- general topology edits on surfaced faces (OI-P4b-2);
- the pcurve-primary bit; automatic collect (OI-P4a-2); `detmath` speed (OI-P4a-4);
- ditches, berms and benches in the cross-section; a cut or fill too high for a slope, which
  needs a wall, bridge or tunnel.

## 2. Decisions (proposed DEC-024)

Decisions marked **(owner)** were confirmed by the owner on 2026-11-29.

- **D1 — The heightfield is a C1 bicubic through the samples (owner).**
  - **Proposed:** a Catmull–Rom (cardinal, tension 0) tensor-product bicubic. It passes
    through every sample and is C^{1,1}: C1, with second derivatives bounded on every
    cell, so a second-order Taylor bound with M the maximum over the cells is valid across
    grid lines.
  - **Why not bilinear,** the usual DEM convention:
    - bilinear terrain has a crease along every grid line. A certified check on the surface
      (`deriv_bound` over a box, then a Taylor bound) would have to split every box at the
      grid lines;
    - normals jump at every grid line, which matters for acoustic reflections.
    - Curves on the surface are split at grid lines either way (§3.2), because a curve's
      higher derivatives jump there even for C1 H. So D1 buys simpler surface bounds and
      continuous normals, not fewer curve pieces.
  - **Cost:** C1 is not what a DEM provider means by its samples. Importers that need
    bilinear semantics can resample (OI-P4c-5).
  - **Boundary:** ghost samples outside the grid are extrapolated linearly
    (p₋₁ = 2p₀ − p₁). The boundary cells' polynomials are used up to a fixed margin past
    the grid rectangle (one cell), so boxes padded by evaluation errors stay defined.
    Vertices must still lie inside the rectangle (§5.2).
- **D2 — T(f) of a heightfield face includes interior points (owner).**
  - The heightfield samples strictly inside the face join its CDT as free points. A
    sample is dropped if its cell touches the face's refined skeleton (§5.4).
  - **Why:** a terrain face is much larger than the sample spacing. Without interior points
    its T(f) is the flat CDT of its boundary. Ray queries, line of sight, region tests and
    radial order would all see a terrain without its hills.
  - **Contract change (DEC-020):** T(f) then depends on the face's points, loops and
    surface. It still matches its neighbours along every edge, because interior points
    never lie on an edge. A heightfield face whose surface ref doesn't resolve to a live
    `heightfield` gets no interior points, so T(f) stays deterministic on bad input.
  - **What T(f) still isn't:** it doesn't equal the surface. Each face gets a certified
    bound on the vertical gap between them, `face_surface_gap(k, f)` (§5.5). That bound is
    reported, not validated.
- **D3 — Edges get their own tolerance, `.e.tol` (owner).**
  - `.g.curve_tol` is 2⁻³⁰ frame units, which is right for structural geometry. A daylight
    line is an intersection curve fitted to two surfaces, and it can't be within 2⁻³⁰ of
    either. P4b's `deviation_ok` bounds the second derivative as |C″| + |(S∘γ)″|, so even a
    perfect fit can't be certified at 2⁻³⁰ within its 4096 subranges.
  - **Proposed:** a Topo edge column `.e.tol` (double, default 0). Every check that involves
    the edge adds it to its tolerance:
    - the endpoint rule;
    - `PcurveVertex` and `PcurveDeviation`;
    - the new heightfield checks.
    - At a vertex, the tolerance adds the largest `.e.tol` of its incident edges.
    - This follows OCCT's edge tolerance.
  - **Who writes it:** the daylight fitter writes the gap the validator's own function
    certifies on the final edges (§4). Every other edge keeps 0.
  - **Rules:**
    - `.e.tol` is finite, at least 0, and at most `.g.max_edge_tol`;
    - `.g.max_edge_tol` defaults to 2⁻⁴ frame units. Both are in frame units, as
      `skeleton_tol` is (OI-P4b-5), so a `Lattice` generator must set both;
    - propagation: `split_edge_at` and `split_impl` copy it to both halves; curved
      `join_edge` and `weld` take the larger; `compact` moves it with its row.
- **D4 — Pcurves on heightfield faces are implicit.**
  - A heightfield's (u, v) is the frame's (x, y), so an edge's pcurve is its own xy
    projection. Coedges of heightfield faces store none (`.c.pcurve` NONE).
  - P4b's rule that every coedge of a surfaced face has a pcurve becomes a per-kind
    property, `SurfaceKindOps::implicit_pcurves()`. It is true for `heightfield` and false
    for `road3` and `slope3`.
- **D5 — The slopes are a surface kind of their own, `slope3`: one entry per side of the
  road, over the road's whole domain.**
  - S(s, t) = r(s) + t·N(s) + (Z_h(s) + g(s)·σ·(t − b_h(s)))·e_z. The hinge (b_h, Z_h) is
    the road's outer border's own pair of `Fn1D`s, copied bit for bit with the same breaks
    and domain. g is the cross slope, piecewise constant, and σ = ±1 is the side.
  - **Why the whole domain:** `Fn1D` equality is bitwise, breaks included, and cutting a
    function to a run re-centres its first piece. A per-run entry would therefore lose the
    hinge's structural match with the road border, and fall back to a certified check
    at 2⁻³⁰ that fails (D3).
  - **The hinge is exact:** at t = b_h the height is Z_h + 0, the same operations as
    `road3`'s border evaluation at w = 0. So the hinge edge lies on both the shoulder
    (`road3`) and the slope structurally.
  - **Cut/fill switches are jumps in g,** allowed only at the switch stations. S is
    discontinuous in s there, except on the hinge (t = b_h), where the jump term vanishes.
    `special_u` reports them as cuts, and the error terms include a `max_jump`, as
    `road3`'s do (road.cc). Faces never span a switch: the daylight distance is 0 there,
    and the slope faces on either side meet only at the pinch vertex.
  - **No 0/0 at a switch.** A ruled `road3` link would compute its height slope as
    (Z₁ − Z₀)/(b₁ − b₀), which is 0/0 at the pinch. `slope3` stores g, so
    S_t = N + σ·g·e_z and |S_t| ≥ 1.
  - **The far side has no stored border.** Faces end where their loops do, and the
    daylight edge lies on the slope within its `.e.tol`.
  - **`road3` is unchanged,** so the format needs no `road3` migration.
- **D6 — The daylight edge is a P4a curve within tolerance of both surfaces.**
  - Its carrier is `alignment3(offset2(reference, b_o), Z_o)`, with b_o = b_h + σ·d and
    Z_o = Z_h + g·d as fitted `Fn1D`s. Its parameter is the station, as for road borders.
  - On `slope3` its pcurve is `graph2(t = b_o)`. The horizontal parts agree exactly, and the
    heights agree up to the rounding of the `Fn1D` arithmetic. That agreement is still
    certified only through `.e.tol` (D3): with `.e.tol` = 0 the slope-side check fails,
    and a test asserts it.
  - On the heightfield, the bound is the gap the validator's function certifies.
  - Neither side is structural. This is how CAD kernels store intersection curves.
- **D7 — The acceptance road crosses the whole tile.**
  - It runs from the west edge to the east edge, so it needs no end caps. Its end
    cross-sections are open sheet boundary, as the tile's own edges are.
  - **Ends:**
    - at the west end the start pose is exact: x = 0, heading east;
    - the east end's pose is computed, so it isn't exactly x = 2000 or heading 0. The
      station range is trimmed so that every corridor and daylight end vertex has x ≤ 2000;
    - the tile edge then gets one slanted `drape3` piece per side, from the last
      daylight vertex to the tile corner path.
  - Ends on terrain need junctions or ramps, which are P4d.

## 3. Kinds

All three are appended to `kinds()` after `road3`, so existing pool ids are unchanged.

### 3.1 `heightfield` (`curves/heightfield.h`)

- **Entry:**
  - origin (x₀, y₀) and spacing h, in frame units;
  - sizes nx, ny ≥ 2;
  - samples z[j·nx + i] (double, finite).
  - `make` refuses non-finite values, h ≤ 0, and nx·ny > 2²⁶.
  - It holds no refs, and it is variable-size (P1b).
- **Interpolant:** a Catmull–Rom bicubic per cell, with the boundary rules of D1.
  - S(u, v) = (u, v, H(u, v)), with S_u = (1, 0, H_u) and S_v = (0, 1, H_v).
  - The normal S_u × S_v = (−H_u, −H_v, 1) always points up.
  - One piece, and `special_u` is empty: H is C1.
- **Certified bounds** (the `SurfaceEval` contract):
  - `eval_error`: the rounding of the 16-term cell sum, by the γₙ bound over |terms|, plus
    the error of locating (u, v) in its cell.
  - `deriv_eval_error(2)` also covers the jump of second derivatives across grid lines,
    where `Side` doesn't pick the cell: it adds the largest such jump.
  - `deriv_bound(box, i, j)`: the maximum over the cells the box overlaps, each cell
    bounded from its 16 samples. There is no pyramid and no cache: an evaluator holds a
    pointer to the entry and costs nothing to make. Every caller's box is small (a
    bisection piece, an edge of at most 50 m, one triangle). Callers with large boxes get
    their cost measured in `bench_daylight`.
- **`interior_samples(box, out)`:** the sample points inside a box, row by row. T(f) reads
  them (§5.4).
- **Inversion:** `invert(p) = (p.x, p.y)`, plus the vertical gap p.z − H.

### 3.2 `drape3` (`curves/drape.h`)

- **Entry:** a heightfield ref, plus either:
  - a 2D base ref (`cesaro2` or `offset2`) and its parameter range; or
  - an inline segment (a, b) in frame xy, with parameter λ ∈ [0, 1].
- **The curve:** C(t) = (γ(t), H(γ(t))). Its derivatives follow from the chain rule.
- **Special parameters:** every crossing of γ with a grid line, with continuity 1. The
  curve contract makes `deriv_bound` infinite across a point where the curve isn't Cᵏ, and
  `approximate` reads the sixth derivative, so the crossings must be reported.
  - For a segment, the crossings are exact rational parameters.
  - For a 2D base, they are isolated by certified enclosure and reported as intervals,
    which the contract allows.
- **Certified bounds:**
  - eval error: H's eval error plus |∇H| times the error of γ;
  - derivative bounds between crossings: γ's derivative bounds and H's `deriv_bound` over
    γ's box.
- **Flattening and approximation:** the generic certified path of every P4a kind.
- **On its own heightfield** it lies there structurally. The heightfield kind's structural
  hook (§5.6) recognises a `drape3` that names the face's own heightfield entry.

### 3.3 `slope3` (`curves/slope.h`)

- **Entry:**
  - reference (a `cesaro2`);
  - hinge b_h, Z_h: the road border's own `Fn1D`s, with the same domain;
  - side σ (±1);
  - cross slope g: an `Fn1D` of constant pieces, on the same domain;
  - reach R > 0, the largest |t − b_h|, which bounds the domain.
- **The surface:** S(s, t) = r(s) + t·N(s) + Z(s, t)·e_z, with
  Z = Z_h(s) + g(s)·σ·(t − b_h(s)).
  - `domain_v(s)` = [b_h, b_h + σR], ordered.
  - `special_u` holds the breaks of b_h, Z_h and g. The breaks of g where g jumps are
    reported as cuts (D5).
- **`make` checks:**
  - a live `cesaro2` reference;
  - one common domain, inside the reference's;
  - g's pieces constant, with |g| ≤ 4 (steeper than any embankment);
  - no fold: 1 − t·κ > 0 over the whole reach, by `offset_valid` at b_h and b_h + σR.
- **Certified bounds:** as for `road3`'s, with Z linear in t, plus `max_jump`.

## 4. Daylighting (`curves/daylight.h`)

**Input:**
- the road: reference, the hinge border (b_h, Z_h) per side, and the station range;
- the heightfield;
- slopes: cut 1:m_c and fill 1:m_f (defaults 1:2 and 1:3);
- the largest daylight distance d_max;
- a sampling step Δ (default 1 m) and the target tolerance `tol`.

**Per station** (a ray in the cross-section):
- p_h = r + b_h·N, with ground height G = H(p_h).
- **Fill** if Z_h > G: g = −1/m_f. **Cut** otherwise: g = +1/m_c.
- Solve f(d) = Z_h + g·d − H(p_h + σ·d·N) = 0 for the first root in (0, d_max].
  - Walk the cells along the ray. On each cell, H along a line is a polynomial of degree 6
    in d.
  - Isolate roots by bisection on certified enclosures, then polish by Newton. This is
    deterministic: only + − × ÷, with fixed iteration counts.
- **Failure** if no root exists within d_max (terrain steeper than the slope), or if
  |f′(d)| is below a threshold (the slope is tangent to the terrain). The result reports
  the station and the reason.

**Cut/fill switches:**
- **Bracketing:** δ(s) = Z_h(s) − H(p_h(s)) is sampled every Δ. A sign change is refined
  by bisection to the switch station s*. Two switches within one Δ are missed. The
  generator guarantees there are none, and the fit refuses a run shorter than 2Δ.
- d(s*) = 0, and g jumps there (D5).
- **Station policy:** switch stations are added to the corridor's station list for both
  sides, so every face of the road and both slopes breaks there. A switch closer to a step
  station than the snap distance replaces it, as P4b's breaks do. So no face is a two-edge
  lens.

**Fit, per run** (a station interval between switches, per side):
- **Refit, on samples:**
  - d(s) is fitted by cubic Hermite pieces, with d′ = −f_s / f_d from the implicit function
    theorem. Ends at switches are pinned to d = 0.
  - A piece is halved while the sampled vertical gap |Z_o − H(xy)| exceeds tol/4.
- **Form the carrier:** b_o = b_h + σ·d and Z_o = Z_h + g·d, by `Fn1D::add`/`mul` on merged
  breaks. This adds one rounding per coefficient, re-centred where a hinge break falls
  inside a fit piece.
- **Certify on the final edges:**
  - The edges are cut at the station list, which differs from the fit's pieces.
  - The validator's own function (§5.6) runs on each final daylight edge, against both the
    heightfield and the slope.
  - Its bound already covers the rounding of Z_o, H's eval error, and |∇H| times the xy
    error.
  - If an edge's bound exceeds `tol`, the pieces under it are halved and the run refitted.
  - `.e.tol` is set from the certified bound, rounded up to a power of two, and never above
    `tol`.
- **Output:**
  - per side: one `slope3`'s g, the runs, each with b_o and Z_o, the switch stations, and
    each daylight edge's `.e.tol`;
  - the work done: roots, pieces, halvings and certifications.
- **Coordinate types:** the fit runs once, in double metres, from the metre definition.
  `Lattice` scales the result exactly, as P4b's generator does. The cross-type identity
  then holds by construction.

**Generator helper `build_daylight`** (`curves/daylight_build.h`), the counterpart of
`build_road`. It interns per side:
- one `slope3`, sharing the border's `Fn1D`s;
- the daylight carriers;
- the `graph2` pcurves of the daylight edges on the slope;
- the `segment2` pcurves of the cross edges.

## 5. The complex

### 5.1 Accept rules and columns

- `.f.surface` takes `road3`, `slope3` or `heightfield`.
- `.e.curve` takes `drape3`.
- **Refs:**
  - `drape3` names a `heightfield`, and optionally a `cesaro2` or `offset2`;
  - `slope3` names a `cesaro2`.
- **`.c.pcurve`:**
  - on `road3` and `slope3` faces: as P4b (`graph2` on curved edges, `segment2` on straight
    ones);
  - on `heightfield` faces: NONE (D4).
- **New columns:**
  - `.e.tol` (Topo, double, default 0; D3);
  - `.g.max_edge_tol` (Topo, double, default 2⁻⁴).
- **Hashes:**
  - Both columns are left out of the topology hash.
  - `hash_groups` filters only the global group today, so it gains an edge-group filter.
  - Test support's `is_geometry_column` gains `.e.tol`.

### 5.2 Heightfield faces

- **Projection:** a heightfield face must be projected along z, or planar with z as its
  triangulation axis. Its `Reversed` flag says whether its front faces down.
- **Edges:** every edge of a heightfield face must be curved and lie on the surface:
  - a `drape3` on the same entry is structural;
  - any other curved edge needs the certified vertical gap, at most `.e.tol` plus the
    usual terms.
  - A straight edge between two points of the surface is not on a curved heightfield, so
    it is in effect refused by the gap check.
- **Vertices:** each vertex is within tolerance of H at its xy, including the largest
  `.e.tol` of its edges (D3). A vertex outside the grid rectangle is an error.

### 5.3 Implicit pcurves

- **One helper, `coedge_pcurve(k, c)`.** `SurfacedFace`'s rules and every pcurve reader go
  through it.
  - It returns an evaluator (`Curve2`) with its component bounds, not a ref: the implicit
    xy projection of an edge is not a pool entry.
  - For a stored pcurve it wraps the entry's evaluator, as `components()` does today.
- A static check in W2 ensures no reader reads `.c.pcurve` directly.

### 5.4 Interior points in T(f) (D2)

- **Which samples:** `FaceTess::build` asks the surface's kind for interior points in the
  face's xy box. A sample is kept if:
  - it lies strictly inside the face's projected refined skeleton, after rounding to `C`;
  - its cell (the square of side h centred on it) doesn't touch any skeleton segment.
  - This keeps triangles near the boundary from being needles, and keeps every interior
    point off the boundary.
- **The selection costs O(samples + segments · cells crossed), not O(samples ·
  segments):**
  - each skeleton segment is rasterised onto the sample grid with the exact segment–box
    test in `C`, which marks the touched cells;
  - a scanline parity test over the segments' crossings of each sample row then decides
    inside or outside. It is exact in `C`, and skipped for marked cells.
- **The CDT:** `cdt_proj` gains free points.
  - They are inserted before the constraints, as every vertex already is, with the same
    SoS tie-breaking.
  - The projectability check ignores them.
  - Canonical: the result depends only on the point set and the loop edges.
- **Numbering:** corners from `FacePoints` first, then interior points in sample order.
  Readers that map a corner back to a coedge (`owner`) get NONE for interior points.
- **Readers W0 must adapt** (found in review):
  - `projected_third_vertices` (radial.h), which reads a triangle's apex from `fp.pts` by
    owner runs;
  - `FaceTess::ids()`;
  - face_bvh.cc, face_grid.cc and freeze.cc;
  - query/hits.cc, the regions files, validate_geom.cc and validate_grid.cc.
  - The CSG input refuses surfaced faces, so it needs no change.
- **What depends on T(f) now also depends on `.f.surface`:**
  - the BVH's stamps gain `.f.surface`;
  - `set_face_surface` re-sorts the face's radial cycles (`resort_face_edges`) and sets
    `regions_dirty` (§5.7);
  - `FrozenCaches`, the face grid and the editor's grid treat a surface write as a change
    to the face.
- **Other surfaced faces** (`road3`, `slope3`) add no interior points in P4c. Their faces
  are narrow strips between borders (OI-P4c-1).

### 5.5 `face_surface_gap(k, f)` (`topo/face_surface_gap.h`)

- **The bound,** per heightfield face, is on |T(f) − S| measured vertically. It is the
  maximum over T(f)'s triangles of the sum of:
  - ½·M·ℓ², where M bounds the directional second derivative
    (|H_uu| + 2|H_uv| + |H_vv|, from `deriv_bound` over the triangle's box) and ℓ is the
    triangle's longest edge;
  - the rounding of its corners;
  - the corners' own gap: interior samples are exact before rounding, and skeleton points
    are within their edges' tolerances.
- Queries can use it to widen a hit test. It isn't validated: a coarse face is valid, just
  less accurate.

### 5.6 Validation (`validate_surfaces.cc`)

**The surface checks move onto per-kind hooks** (`SurfaceKindOps`), since today they are
written for `road3` only (`SurfaceKind` refuses any other surface, and `face_link`,
`in_link` and `structural` read `Road3` borders). The hooks are:
- pieces: which piece holds a pcurve (road3: its link; slope3 and heightfield: one);
- structural edges: road3 borders on road3; the hinge on slope3; `drape3` on its own
  heightfield;
- `implicit_pcurves()` (D4);
- the parameter-space bounds of a pcurve, so `components()` works on an evaluator, not an
  entry.

**New checks**, after P4b's:
- `HeightfieldFace`: the projection rule of §5.2, and a vertex outside the grid.
- `SurfaceGap`: an edge of a heightfield face off the surface (certified), or a vertex off
  it. The same function certifies the daylight fit (§4).
- `EdgeTol`: `.e.tol` not finite, negative, or over `.g.max_edge_tol`.

**Changed checks:**
- `PcurveKind` allows NONE on implicit-pcurve kinds, and requires NONE there.
- The endpoint rule, `PcurveVertex` and `PcurveDeviation` add the edge's `.e.tol`, and the
  vertex's largest incident `.e.tol` (D3).
- `SurfaceOrientation` covers `slope3` and `heightfield`.

`Local` and `OnCommit` validate these per touched face, as P4b's surface checks are.

### 5.7 Editor

- **`set_face_surface`:**
  - takes the new kinds;
  - requires empty pcurves for an implicit-pcurve kind;
  - re-sorts the radial cycles of the face's edges, and sets `regions_dirty` when the
    face's T(f) can change, that is when the old or the new surface is a heightfield.
    Today it does neither.
- **`set_edge_tol(e, tol)`:** journaled.
- **Edits that keep working** on surfaced faces: `split_edge_at` and curved `join_edge`.
  Implicit pcurves need no rule, and `.e.tol` is propagated by D3's rules.
- **Still refused** with `SurfacedFace` (OI-P4b-2, P4d): `split_face`, `imprint` and the
  rest of P4b's list. Heightfield faces are no exception.

### 5.8 Format

- **UTCX format 5:**
  - the store has three more pools;
  - the edge group gains `.e.tol`;
  - the global group gains `.g.max_edge_tol`.
- **Formats 3 and 4** both read edges and globals into the current schema today, so both
  need the migration:
  - one legacy edge schema without `.e.tol`, and one legacy global schema without
    `.g.max_edge_tol`, each moved by `migrate_from`. Format 3 keeps its own older global
    schema, without `skeleton_tol`;
  - the hash helper generalises `format3_content_hash`. It takes the legacy groups and a
    pool limit: `kFormat3Pools` (6) or `kFormat4Pools` (9);
  - a format-4 fixture captured in W0, before any change.
- **Goldens:**
  - W1 (registration) keeps the structure hashes, with P4a's and P4b's proof;
  - W2 (the new columns) moves the content goldens again, and gives the reason.

## 6. The acceptance case (`tests/gen/daylit_road.h`, `test_daylit_road.cc`)

**The tile:**
- 2 km × 2 km of heightfield, 401 × 401 samples at 5 m;
- heights from a fixed smooth function, rounded to multiples of 2⁻⁴ m. Grades are at most
  12 %, gentler than either slope.

**Terrain faces:**
- 40 × 40 blocks of 50 m, each with the heightfield as its surface;
- edges are `drape3` segments along the block lines;
- each face's T(f) holds its interior samples, less those dropped by §5.4.

**The road:**
- **Alignment:** from x = 0, heading east. Line, clothoid, 300 m arc, clothoid, line, then
  the mirrored S back to about heading 0. The station range ends with x ≤ 2000 (D7).
- **Cross-section:** P4b's lanes and shoulders.
- **Profile:** crests and sags that give fills up to about 6 m and cuts up to about 8 m, and
  at least four cut/fill switches per side, each run longer than 2Δ.
- **Pinch angles:** at each switch, the angle between the hinge and the daylight edge,
  atan(d′(s*)), is checked against a threshold derived from `skeleton_tol` and the
  curvature: at least 4 times the chord rotation at the flattening tolerance.
- Everything is decided once in double metres and scaled exactly for `Lattice`, as P4b's
  generator does. `Lattice` sets `.g.skeleton_tol` and `.g.max_edge_tol` in quanta.

**Placing the road (one transaction):**
1. Daylight both sides (§4). Fail the test if any station fails.
2. Kill the terrain blocks that meet the corridor's footprint (between the two daylight
   lines) plus a 10 m buffer. Within the tile, this is a band from west to east.
3. Make:
   - the road's faces (P4b), with the switch stations in the station list;
   - the slope faces, per run and per station step. A run's first or last face pinches
     to the switch vertex;
   - two conforming terrain faces, north and south. Each is bounded by the band's staircase
     of block edges, the tile-edge `drape3` pieces (slanted at the east end), and the
     daylight edges. Each has the heightfield and its interior samples.
4. Set the daylight edges' `.e.tol` from the fitter's certified values, then validate.

**Checks:**
- **Validation:** `Full`, `Local` and `OnCommit` all pass.
- **Shells:** the terrain and the corridor make one sheet shell.
- **Radial degree:** 2 on every interior edge, 1 on the tile boundary and the corridor's end
  cross-sections.
- **Queries** through `FaceBvh`, on terrain only, since `road3` and `slope3` have no
  inversion or gap bound before P4d:
  - 10⁴ vertical rays at random xy hit exactly one face;
  - on terrain faces, |hit z − H| ≤ `face_surface_gap(f)`;
  - 10³ oblique line-of-sight segments that stay over terrain faces agree with a dense
    march over H, except within the gap bounds.
- **Edits:**
  - E1: split a daylight edge with `split_edge_at`, then join it back. `.e.tol` is kept,
    and both edits are undone.
  - E2: re-profile. In one transaction:
    - kill the corridor and the conforming faces;
    - raise the profile by 2 m over a 300 m stretch, and place again.
    - Assert that the new footprint stays inside the killed band.
    - The switches move, and the model validates. Undo restores the original bit for bit,
      and redo reproduces the new one.
  - E3: `set_position` of a terrain vertex by 1 m vertically. It is refused as `Invalid`,
    with both `SurfaceGap` and `CurveEndpoint` (the vertex's `drape3` edges).
  - E4: `split_face` on a terrain face. It is refused with `SurfacedFace`.
- **Freeze and I/O:** freeze, write, read, and compare content hashes; the same in
  `Lattice`. Format-3 and format-4 files read.
- **Determinism:**
  - the same goldens at 1 and 4 threads;
  - `double` and `Lattice` agree on a coordinate-free shape hash, as P4b's test does;
  - the daylight fit's `Fn1D`s are bit-identical across configurations.

## 7. Testing (beyond §6)

- **`test_curves_heightfield`:**
  - interpolation through samples, and C1 continuity across grid lines;
  - certified `eval_error`, `deriv_eval_error` and `deriv_bound` against the
    quad-precision oracle on random grids, at grid lines (both sides), in boundary cells
    and in the margin;
  - `interior_samples` order and bounds.
- **`test_curves_drape`:**
  - certified bounds against the oracle, between and across grid-line crossings;
  - flattening;
  - a segment base and a `cesaro2` base.
- **`test_curves_slope`:**
  - the hinge equals a `road3` border bit for bit;
  - the bounds, including `max_jump` at a switch;
  - `make` refusals: fold, steepness, domain, non-constant g.
- **`test_curves_daylight`:**
  - planar terrain, where the daylight distance has a closed form;
  - a terrain tangent to the slope, and a terrain steeper than the slope (both reported);
  - switches found, pinned and added to the stations; a run shorter than 2Δ refused;
  - the certified gap holds on dense samples against the oracle;
  - the work counters for a fixed case.
- **`test_geom_cdt` free points:**
  - canonical under insertion orders;
  - identical in `double` and `Lattice`;
  - SoS ties among free points and with constraints.
- **`test_face_tess`, heightfield faces:**
  - interior points kept and dropped by §5.4's rules; the rasterised selection equals
    brute force;
  - triangles match neighbours along edges;
  - the gap bound holds on dense samples;
  - every T(f) reader of §5.4's list on a face with interior points.
- **`test_validate_surfaces` additions:**
  - each new code, from a minimal bad complex;
  - `.e.tol` in each check it widens;
  - a daylight edge with `.e.tol` = 0, which fails on the slope side (D6).
- **`test_edit_surfaces` additions:**
  - `set_edge_tol` and its undo;
  - `.e.tol` through every primitive of D3's propagation list;
  - `set_face_surface` to and from a heightfield on a face with an edge of radial degree 3
    (a wall on terrain): radial order is re-sorted and regions go dirty.
- **`test_topo_legacy`:** the format-3 and format-4 fixtures.
- **The random edit test** keeps passing. The `SurfacedFace` refusals cover heightfield
  faces.
- **Mutations** (each must fail a test):
  - Catmull–Rom ghosts extrapolated as constants;
  - the grid-line jump left out of `deriv_eval_error(2)`;
  - `drape3` dropping its grid-line crossings;
  - interior points that ignore the cell-touch rule;
  - free points inserted after constraints;
  - `.e.tol` dropped from each check that reads it;
  - the implicit-pcurve rule letting a stored pcurve through;
  - a switch not pinned to d = 0, or not added to the stations;
  - `.e.tol` written from the fit rather than from the certification of the final edges;
  - `.f.surface` missing from the BVH stamps;
  - `set_face_surface` not re-sorting, or not dirtying regions;
  - the format-4 migration reading `.e.tol`;
  - `slope3` per run instead of per side.
- **Bench `bench_daylight`:**
  - the daylight fit, the interior-point selection, T(f), the full build, `Local`
    validation and the BVH build on the acceptance tile;
  - `bench_bvh` and `bench_regions` on the same tile.

## 8. Work items

- **W0 — inventory and fixtures:**
  - every reader of T(f) corners (the list in §5.4) and of `.c.pcurve`;
  - format-3 and format-4 fixtures;
  - `bench_bvh` and `bench_regions` baselines on P4b's road-on-terrain model.
- **W1 — `heightfield`:** the kind, its evaluator and the oracle; registration; the proof
  that the structure hashes don't move.
- **W2 — `drape3`, `slope3`, the surface hooks, `.e.tol`, implicit pcurves:**
  - the kinds;
  - the per-kind hooks of §5.6, with `road3` moved onto them first. That move is a refactor
    with no change in results, and it gets its own commit;
  - accept rules;
  - `coedge_pcurve` and its static check;
  - `.e.tol` in every check, with its propagation;
  - the new validation codes;
  - `set_edge_tol`;
  - UTCX format 5 and the format-3/4 migration; re-pinned content goldens.
- **W3 — interior points:**
  - `cdt_proj` free points;
  - `FaceTess` and the rasterised selection;
  - the T(f) readers;
  - the BVH stamps, and `set_face_surface`'s re-sort and dirtying;
  - `face_surface_gap`.
- **W4 — daylighting:** `daylight.h`, its tests, and `build_daylight`.
- **W5 — the acceptance generator** and its build, validation and query checks.
- **W6 — edits, freeze, I/O and determinism** on the acceptance case.
- **W7:** benches, the mutation run, DEC-024 and the docs:
  - 05, 07 §18, 06's P4 row;
  - `docs/debugging.md`;
  - the index.

**Order:** W0, W1, W2, W3, W4, W5, W6, W7. W4 needs W2 (it interns `slope3` and uses the
validator's gap function), and W3 needs W1. W3 and W4 may swap. Each item is a commit with a
green local check (`tools/check.mjs`).

## 9. Risks

- **R1 — T(f) consumers assume corners are skeleton points.** The review found
  `projected_third_vertices`, which would read out of range. W0's inventory and the
  reader tests of §7 are the guard. The owner-NONE sentinel asserts.
- **R2 — Radial order and region tests change** for any face whose T(f) gains interior
  points. Only heightfield faces do, and none exist before P4c, so no existing golden can
  move. The W1 proof checks this.
- **R3 — CDT cost.** The conforming faces are 2 km long with about 4·10³ interior points
  each. The 1.6·10³ block faces add about 1.3·10⁵ in total. The CDT is exact and
  O(n log n). If `bench_daylight` shows T(f) dominating a barrier, the conforming faces
  are split at block lines. That needs no new code, only more faces.
- **R4 — Fit pieces.** The certified bound is a sum of separate derivative bounds, so it is
  loose. Expect pieces of about 1 m, and some 10³ per side. Certification bisects inside a
  piece, as `deviation_ok` does, rather than splitting `Fn1D` pieces, so looseness costs
  time and not pieces. If pieces still run past 10⁴ per side, revisit D1 (a C2
  interpolant) or the fit's degree (quintic).
- **R5 — Pinch vertices.** The hinge edge and the daylight edge meet at an angle of
  atan(d′(s*)). Below the threshold of §6, the refined skeletons may touch
  (`SkeletonDegenerate`). The generator keeps the angle above the threshold, and the fit
  reports it. A real model needs a merge rule, which is P4d.
- **R6 — `Lattice` tolerances.** `.e.tol`, `.g.max_edge_tol` and `skeleton_tol` are in
  frame units (OI-P4b-5). The generator sets all three in quanta for `Lattice`.
- **R7 — Determinism of the fit.** It uses only + − × ÷ and fixed iteration counts,
  serially per run, and runs once in metres (§4). Nothing in it depends on thread count.

## 10. Open issues (proposed)

- **OI-P4c-1:** heightfield faces add interior points to T(f), but `road3` and `slope3`
  faces don't, and those have no gap bound. A wide slope on a sharp curve deviates from its
  T(f) by its sagitta across the strip. Ray queries are certified on terrain only.
- **OI-P4c-2:** a cut or fill that daylighting can't close (beyond d_max, or tangent) is an
  error, not a wall or a bridge.
- **OI-P4c-3:** the road must cross its tile from edge to edge. Ends on terrain need
  junctions or ramps.
- **OI-P4c-4:** `face_surface_gap` is a bound, not a check. Coarse faces are valid.
- **OI-P4c-5:** Catmull–Rom isn't the DEM's own interpolation. Importers resample.
- **OI-P4c-6:** two cut/fill switches within one sampling step are missed. The generator
  avoids them, and a real model needs adaptive bracketing.
- **OI-P4c-7:** a planar face stays planar under edits, even when it has a surface
  (its radial order follows its T(f), W7).
  - `split_edge_at` on the daylight edge of a pinch triangle is refused as
    `NonPlanarFace`, because the new vertex can't be exactly coplanar.
  - `set_position` of a corner of a heightfield block whose corners happen to be
    coplanar is refused the same way, before validation can report `SurfaceGap`.
  - A surfaced face could instead take a projection axis when it stops being planar,
    as one made non-planar from the start does. (Found in W6.)

## 11. Review (fresh context, 2026-11-29, of v1)

**Verdict:** adopt with changes. The overall approach was found sound: a C1 heightfield, a
`slope3` kind, `.e.tol`, and interior points.

**Confirmed:**
- `kinds()` has 9 entries, so the new pool ids follow `road3`; `kFormat4Pools` = 9 follows
  `kFormat3Pools` = 6;
- `curve_tol` defaults to 2⁻³⁰; `skeleton_tol` is outside the topology hash;
  `PoolReadLimits` allows a 2²⁶-sample entry;
- the CDT inserts every vertex before the constraints, with SoS on lexicographic ranks, so
  free points fit, and points off the constraints keep the edges matching;
- `road3` is exact at w = 0 (road.cc), and `slope3`'s Z_h + g·σ·0 is exact the same way;
- |S_t| ≥ 1 for `slope3`, and both new surfaces' normals point up;
- H along a ray through a cell has degree 6;
- Catmull–Rom is C^{1,1}, so the ⅛·M·h² and ½·M·ℓ² bounds hold with M the maximum over
  cells;
- the switch is transversal with 12 % grades;
- curved `join_edge` and `split_edge_at` are allowed on surfaced faces, and `split_face`
  is refused;
- `Fn1D::add` and `Fn1D::mul` exist; the CSG input refuses surfaced faces.

**Findings, all adopted:**
1. **Blocker:** one `slope3` per run contradicted D5. Cutting the hinge `Fn1D`s re-centres
   pieces, so the hinge would lose its structural match. Now one entry per side over the
   whole domain, with jumps in g as cuts and `max_jump` (D5, §3.3).
2. **Blocker:** the daylight edge can't pass on the slope at `curve_tol`, because
   `deviation_ok` bounds |C″| + |(S∘γ)″| (validate_surfaces.cc). It passes only through
   `.e.tol`. Now stated in D3 and D6, with a test.
3. **Blocker:** road and slope ray checks needed inversion or a gap bound, both P4d. Query
   checks now run on terrain only (§6, OI-P4c-1).
4. **Major:** the validator is written for `road3` only. Its checks move onto per-kind
   hooks, and `coedge_pcurve` returns an evaluator (§5.3, §5.6, W2).
5. **Major:** v1's evaluator cache described no existing mechanism (`ApproxCache` caches
   splines, not evaluators). The max-pyramid is dropped: bounds scan the overlapping cells
   per box (§3.1).
6. **Major:** `drape3` must report its grid-line crossings with continuity 1. Stated, with
   the effect on D1's argument (§3.2, D1).
7. **Major:** formats 3 and 4 both read edges and globals into the current schema. Both
   get legacy schemas, and the hash helper is generalised. The topology hash gets an edge
   filter, and W2 moves the content goldens (§5.1, §5.8).
8. **Major:** `projected_third_vertices` and other T(f) readers would break on interior
   points. Named in §5.4 and W0.
9. **Major:** `set_face_surface` must re-sort radial cycles and dirty regions, and T(f) is
   defined for a bad surface ref. A degree-3 test was added (§5.7, D2, §7).
10. **Major:** interior-sample selection was O(samples × segments). Now rasterised, with
    scanline parity (§5.4).
11. **Major:** `.g.max_edge_tol` must be set in `Lattice` too (D3, R6).
12. **Major:** the fit and the validator could disagree. `.e.tol` now comes from the
    validator's function on the final edges, and refit is separated from certification
    (§4, R4).
13. **Minor:** the east end isn't exact, so the station range is trimmed and a slanted
    tile-edge piece added (D7).
14. **Minor:** the margin past the grid for padded boxes (D1); the grid-line jump in
    `deriv_eval_error(2)` (§3.1); the directional second derivative and per-triangle
    maximum in `face_surface_gap` (§5.5).
15. **Minor:**
    - the switch-station policy and the shortest run (§4);
    - bracketing (§4, OI-P4c-6);
    - the pinch-angle threshold derived from `skeleton_tol` (§6, R5);
    - E3's two codes and E2's footprint check (§6);
    - incident `.e.tol` at vertices, and straight edges on heightfields (D3, §5.2);
    - `.e.tol` propagation (D3).
16. **Minor:** the fit runs once in metres (§4); W4 depends on W2 (§8); R3's point count.

## 12. Implementation notes

### W0 (2026-11-29)

**Fixtures:**
- `tests/data/utcx_f4.inc` holds three format-4 streams, captured by a one-off program at
  `dca68ba`:
  - the two format-3 city fixtures, read and written back;
  - the P4b road sheet (`support/road_sheet.h`): road3 surfaces, pcurves, built regions,
    frozen.
- `test_topo_legacy` checks them as today's format: the recorded hashes and issue counts,
  and a byte-identical write. W2 turns this into a migration test, as `one_f3` is.
- The Lattice city's structure hash equals its format-3 value, as it must.
- Only clang-cl wrote the bytes. gcc on CI reads them, and the test asserts the
  hashes there.

**Readers of T(f) corners**, by what they index with:
- **Corner indices into `FacePoints::pts`:**
  - `face_bvh.cc` (blocks, and the bad block's box);
  - `freeze.cc` (`FrozenCaches` stores the indices, and readers resolve them against a
    fresh gather);
  - `csg/input.cc` (refuses surfaced faces);
  - `radial.h`'s `projected_third_vertices`, which also walks `owner` runs.
- **Skeleton ids, through `FaceTess::ids()`:**
  - `face_grid.cc`, which stores triangles as ids and boxes them with `points_box(sk, …)`;
  - `validate_detail.h` (`face_tris`, for the contact checks), whose segment test reads
    `fp.ids` through `sk.is_vertex`.
- **`corner()`, which is independent of the numbering:** `face_tess.h`
  (`face_interior_points`, `point_on_face`), `face_volume.h`, `side_winding.h`,
  `query/hits.cc` and `validate_grid.cc`.
- **`points().ids` or `points().pts` over all points:** `face_volume.h` (the fan test and
  the box), and the bad block in `face_bvh.cc`.

**Design consequence for W3.** Because `FrozenCaches` and `FaceGrid` resolve stored
triangles without the `FaceTess` that made them, interior points can't live in `FaceTess`
alone:
- they join the `Skeleton`'s point table, one span per heightfield face, as flattening
  points do per edge;
- `FacePoints::gather(k, f, sk)` appends them after the loops, with their skeleton ids and
  `owner` NONE;
- `off` and the loop view stop at the last loop point.

Every reader of the list above then sees the same points in the same order. The ones that
walk `owner` runs or assume all points are on loops still change: `projected_third_vertices`,
`face_volume.h`'s box, the bad block, and `PolyView` users that read `pts.size()`.

**Readers of `.c.pcurve`** (outside tests):
- `validate_surfaces.cc` (two sites);
- `editor_impl_vertex_edge.h` (the split copy, and a check at the join);
- `editor_impl_curves.h` (the writers);
- `geom_store.cc` (accept), `remap.h`, `schema.h`, `io_detail.h` and `io_legacy.cc` (format
  plumbing).

Only the first two read pcurves as geometry. They move to `coedge_pcurve` in W2.

**Baselines** (clang-cl-rel, `dca68ba`, this machine; reported, not gated):

| bench | case | number |
|---|---|---|
| `bench_surfaces` | P4b road on terrain, `place_road` (OnCommit) | 160.6 ms f64, 186.2 ms Lattice |
| `bench_surfaces` | `validate(Global)`, terrain without / with the road | 22.1 / 116.8 ms f64 |
| `bench_surfaces` | the surface checks alone | 58.2 ms f64, 65.0 ms Lattice |
| `bench_regions` | road on terrain (1663 faces), `build_regions` | 7.1 ms |
| `bench_regions` | projected terrain (102 400 faces), `build_regions` | 35.7 ms |
| `bench_bvh` | projected terrain: `FaceTess` of every face, then the BVH build | 50.8 ms, 40.2 ms |
| `bench_bvh` | projected terrain: `ordered_hits` across / 1/20 | 53.5 µs / 4.0 µs per segment |

`bench_daylight` (W7) compares against these. The P4c tile has about 1.6·10³ faces, like
P4b's road case, but its T(f) holds about 1.3·10⁵ interior points.

### W1 (2026-11-29)

**What landed:**
- `curves/heightfield.{h,cc}`: the entry, `HeightfieldView` and the kind. It is
  registered after `road3`, with pool id 10.
- `test_curves_heightfield` checks it against a double-double oracle:
  - the worst computed error is 0.9 % of its certified bound;
  - the tightest order-2 bound is 2.7 times the sampled value.

**Changes from the plan:**
- **The cell is chosen exactly,** not by `floor` of the rounded q. An exact sign of
  u − x0 − i·h, by a grow-expansion, decides which cell holds u. The computed local
  coordinate then differs from the exact one only by rounding, never by a cell.
  - So `deriv_eval_error(2)` needs no grid-line jump term (§3.1 asked for one).
  - At a grid line, `Side` picks the one-sided limit, and `special_u` lists the interior
    lines with continuity 1.
- **Derived fields in the entry:** `zlo` and `zhi`, the range of the samples and ghosts,
  are computed by `make` and `read` and are not hashed or written. With them an evaluator
  costs O(1) to make. The rounding bound uses |z|; the location term uses the half-range,
  since derivative weights sum to 0.
- **`partial_bound`** bounds each overlapping cell over the whole cell (|a| ≤ 1). Only
  boundary cells widen for the margin. It is looser than a clipped box, but needs no
  rounding care at the box's edges.
- **UTCX format 5 lands in W1,** not W2: registering a pool already changes the stored
  hash.
  - Format 4 reads through `older_content_hash` over the first `kFormat4Pools` (9)
    pools.
  - W2's new columns join format 5 before anything is released.
  - `test_topo_legacy`'s format-4 test is now a migration test: same structure and
    topology hash, a different content hash, a format-5 round trip, and refusals.

**Goldens:** three content goldens moved, all from the pool count:
- `test_csg_repair`;
- `test_road_terrain` (terrain and road, `double` and `Lattice`);
- `test_edit_random` (seeds 1–3).

The proof: with `hash_body` temporarily hashing the store over its first 9 pools, all three
passed on their old values. The temporary change was then reverted, and the old values are
recorded beside the new ones.

### W2a, W2b (2026-11-29)

- **W2a:** the validator's road3-only parts moved onto two hooks, with no change in
  results (every golden and validation count held):
  - `SurfaceEval::piece_border(j)`: road3's borders. A kind without borders has one
    piece;
  - `SurfaceKindOps::structural_edge`: road3's border recognition, moved from the
    validator into the kind.
  - `SurfaceKind` now follows the store's accept rule for `.f.surface`.
  - `implicit_pcurves()` is declared, and its validator use lands in W2e.
  - The same commit fixes a race in `test_edit_bvh` that showed under load
    (`docs/debugging.md`).
- **W2b:** `.e.tol` and `.g.max_edge_tol`, as D3:
  - the checks and the propagation rules;
  - `set_edge_tol` (`OpKind::SetEdgeTol`);
  - formats 3 and 4 read through `Format4EdgeSchema` and `Format4GlobalSchema`, then
    migrate;
  - the topology hash leaves out both new columns. It still sees the groups' builtin
    counts, so it moves.
  - Goldens re-pinned with the reason: content goldens, and `test_topo_determinism`'s
    topology golden. The structure goldens, which leave geometry columns out, didn't
    move.
  - The vertex-tolerance helper is `vertex_edge_tol` in `validate.h`.
- **Rebased** onto master `415cc42`. DEC-023 is taken there (face BVHs in a coredcc
  scene), so this plan's decision record is DEC-024.
- **Still in W2:** the `drape3` and `slope3` kinds; heightfield and slope3 faces in the
  validator and editor (implicit pcurves, `HeightfieldFace`, `SurfaceGap`, accept
  rules); the `coedge_pcurve` helper.

### W2c, W2d (2026-11-29)

- **`drape3` is segments only in P4c.** A curved 2D base (`cesaro2`, `offset2`) needs
  chain-rule bounds to order 6 and certified crossing enclosures. Every acceptance edge
  is a segment: the block lines, the tile edges and the slanted east-end pieces. So the
  curved base moves to P4d, and `test_curves_drape` has no `cesaro2` case.
- **Crossings:**
  - Each grid-line crossing is reported as the largest double at or below its rational
    parameter. It is found by bisection over bit patterns with an 8-term exact sign of
    a + t(b − a) − (x₀ + f·h).
  - At a reported crossing, `Side` picks the cell before or after. The certified curve
    breaks at the reported parameter instead of the true one. The difference is at most
    S2·g² in value and 2·S2·g·|b − a| in slope, where g is under 2⁻⁵² |b − a|.
    `eval_error` and `deriv_eval_error(1)` include both terms (`drape.h`).
  - The first version picked the exact point's cell at the reported parameter.
    `approximate` then missed by the jump times h² (`docs/debugging.md`).
  - Measured: errors are within 1.4 % of their bounds over random grids, along grid
    lines, through vertices, and on near-axis-parallel segments.
- **Heightfield helpers** that the drape reuses:
  - `cell_partials` (a given cell's polynomial at any point);
  - `partial_bounds` (every order in one pass over the cells; `partial_bound` calls it
    with the same arithmetic);
  - `detail::exact_sign` and `detail::side_of_line`, moved to the header.
- **`slope3` as planned, with one clarification on g's jumps.** The jumps are one-sided
  through `su` and reported with continuity 0, the same as `road3` reports any jump. The
  error terms include `max_jump` of the hinge's own `Fn1D`s, as `road3`'s do, but not
  g's: the switch is a cut, and faces never span it.
  - The hinge matches `road3`'s border bit for bit, 312 comparisons over the road
    fixtures.
  - The z term's worst error uses 9 % of its bound.
- **Shared code for both surfaces:**
  - `detail::reference_terms` (the cesaro reference's error terms, moved out of
    `Road3View::bounds`);
  - `curves/error_bound.h` (the `EB` steps).
  - `road3`'s results are unchanged: `test_curves_road` passes as before.
- **Accept rules:** `.e.curve` takes `drape3`; inner refs are `drape3.field` a
  heightfield and `slope3.reference` a cesaro2; a bspline's source excludes the
  heightfield and `slope3` surfaces. `.f.surface` for the two new surfaces is W2e.
- **Pools:** `drape3` is pool 11 and `slope3` pool 12. The content goldens were re-pinned
  once for both. Hashed over the first 10 pools, the W2b values pass.

### W2e (2026-11-29)

- **`coedge_pcurve`** (`topo/coedge_pcurve.h`) returns an evaluator plus its component
  bounds:
  - stored `graph2`/`segment2` on `road3` and `slope3` faces;
  - on a heightfield, the edge's own xy: the carrier's (x, y) (`XYOfCurve`) or the
    chord's, held as a `segment2` that no store owns.
  - The pcurve and the edge are evaluated by the same calls, so S(γ) and the edge agree
    in x and y bit for bit, and the general deviation pass measures only the vertical
    gap.
  - The static test `check_pcurve_readers` (a CMake script) fails if a file outside its
    allowlist names `.c.pcurve`. The allowlist holds the schema, remap, legacy I/O, the
    accept rule, and the editor's ref copies and compares. A probe in `validate.cc` made
    it fail.
- **Validator** changes, on per-kind hooks:
  - `HeightfieldFace` (projected along z, or planar with axis z; every vertex inside the
    grid, exactly);
  - `SurfaceGap` (vertex: |z − H(x, y)| within tolerance; edge: the general pass);
  - `PcurveKind` requires NONE on implicit kinds;
  - a `drape3` on the face's own entry is structural (`HeightfieldKind::structural_edge`).
  - An implicit curved pcurve's certified box is checked against the domain plus the
    surface's new `margin()` (`docs/debugging.md`).
- **Editor:** `set_face_surface` refuses listed pcurves for an implicit kind. The
  re-sort and `regions_dirty` on a surface change wait for W3, where T(f) starts to
  depend on the surface.
- **Accept rule:** `.f.surface` takes `road3`, `slope3` or `heightfield`.
- **Tests:** `test_validate_heightfield` runs on `support/terrain_sheet.h`, a 100 m sheet
  of 4 × 4 drape-edged blocks:
  - one corruption per code;
  - an `.e.tol` that clears a chord's gap and a raised drape's gap. These exercise the
    certified pass on both implicit pcurve forms; the raised drape still fails at 1/8.
  - E3 (a raised vertex refused under `Local`, with `SurfaceGap` and `CurveEndpoint`);
  - E4 (`split_face` refused with `SurfacedFace`).
  - Lattice heightfield faces are covered by W5's acceptance case.

### W3 (2026-11-29)

- **Interior points** (`topo/face_samples.h`):
  - `SurfaceEval::interior_samples(box, out)` gives a kind's own sample points; only
    the heightfield has any. `SurfaceKindOps::samples_interior()` says whether a kind's
    surface changes T(f).
  - `select_face_samples` follows §5.4: rasterised marking of the cells the projected
    skeleton touches (each cell grown by a relative 2⁻²⁰), then scanline parity per row.
  - Only faces projected along z get samples.
- **Skeleton:**
  - interior points are numbered in the same table as flattening points, one span per
    face (`face_points(f)`), with `edge_of` NONE and `face_of_point(f)`.
  - `warm()` also prepares every surfaced face, and `prepare_face(f)` does it for one
    face (as `FaceBvh::update` needs).
  - `consecutive` never pairs a face point.
- **FacePoints:**
  - `gather_all` appends the interior points after the loops, with owner NONE.
  - `view()` now stops at `loop_end()`, so every polygon test still sees the loops
    alone. `all_view()` is the CDT's input.
- **CDT:** points after `off.back()` are free points. `convex_shortcut` now refuses a
  view that has any.
- **Readers:**
  - `projected_third_vertices` walks only the loops;
  - `face_grid`'s box takes the interior points;
  - `skel_point_on_face` puts a face point on its own face only;
  - `FaceBvh` stamps gain `.f.surface` (15 stamps);
  - freeze's T(f) copies and the rest read `FaceTess` and needed no change.
- **Editor:** `set_face_surface` on a z-projected face, when the old or new surface is
  sampled and the ref changes, sets `regions_dirty` and re-sorts the face's edges.
- **`face_surface_gap`** (`topo/face_surface_gap.h`) differs from §5.5 in two exact
  tightenings:
  - the Taylor term is ½·M·ℓ²/3, not ½·M·ℓ² (from Σwᵢ|cᵢ − p|² = R² − |p − o|²);
  - M = max(|H_uu|, |H_vv|) + |H_uv|, not the sum.
- **`partial_bounds` is tighter.** Where the box stays within the grid's cells (decided
  exactly), each cell is bounded by its largest Bernstein coefficient, and never looser
  than before. The margin keeps the power-basis bound. On the terrain sheet the gap
  bound fell from 30 m to 0.39 m, against 0.08 m seen (`docs/debugging.md`). The
  heightfield's oracle test still holds, with the tightest order-2 ratio now 1.03.
- **Tests:**
  - `test_validate_heightfield` gains `test_tess`: every block has 16 interior corners,
    all used, at their samples' heights, with area equal to the block's.
  - The new `test_face_interior` covers:
    - selection against a brute-force rule on 266 random faces (102 with a hole), also in
      `Lattice` and at 8× scale, which select the same samples;
    - CDT free points (Euler count, area, independence of insertion order);
    - the gap bound at random points of every triangle;
    - the editor's dirtying, and the BVH going stale and rebuilding.

### W4 (2026-11-29)

- **The certifier is shared** (`curves/deviation.h`):
  - `deviation_bound(edge, pcurve, surface, piece, lo, hi, tol)` is the validator's
    PcurveDeviation loop. It returns the largest accepted subrange bound, or +inf.
  - `PcurveComponents`, the pcurve geometry (`PcurveGeom`, which was `CoedgePcurve`) and
    `XYOfCurve` moved to curves/. `topo/coedge_pcurve.h` keeps aliases and
    `coedge_pcurve`.
  - The validator's results are unchanged: the suite and its goldens pass as they were.
- **The fit** (`curves/daylight.h`):
  - `fit_daylight` and `refit_daylight` follow §4, with `daylight_root` and
    `daylight_delta` as white boxes.
  - Root isolation reports a grazing contact only for an unresolved leaf that no root
    follows closely (`docs/debugging.md`).
  - Pieces are chained: each starts at the value its predecessor ends at, as
    `Fn1D::eval` computes it, so d has no provable jump.
  - A run that ends at a switch ends at 0 exactly, through a last piece of
    power-of-two length λ, a few ulps of the station. With the switch a break of both d
    and g, g·d's product pieces end at 0 exactly too.
  - `fit_fraction` (default 1/4) is the sampled check's share of tol.
- **Deviations from §4:**
  - **One carrier per side,** over the whole domain, not one per run. d is C0 through the
    switches (0 there), so `b_o`, `Z_o` and the carrier are continuous, and a station list
    that includes the switches cuts every edge at them. This means one `offset2`,
    `alignment3` and `graph2` per side.
  - **Certification bounds sit just under tol.** `deviation_bound` subdivides only until
    each subrange's bound is within tol, so the result, and the `.e.tol` written from
    it, is close to tol even where the true gap is much smaller. Seen/bound runs
    0.03–0.9 in the tests.
- **`build_daylight`** (`curves/daylight_build.h`):
  - interns the slope3 (once), the border, the carrier, its graph2 and the cross
    segment2s (NONE at a pinch);
  - certifies each daylight edge on both surfaces, halves the fit pieces under a
    failing edge, and refits, for up to 8 rounds;
  - writes `.e.tol` = min(pow2_up(bound), tol);
  - refuses stations that don't include every switch.
- **Tests:** `test_curves_daylight` covers:
  - planar closed forms (fill on both sides, and cut);
  - NoRoot, Tangent and OffGrid;
  - a switch: found, pinned exactly, g jumping, the build accepting the border, and a
    station list without the switch refused;
  - ShortRun;
  - on a curved road over rolling terrain at three settings, the certified `.e.tol`
    against dense samples on both surfaces, `.e.tol` = 0 failing on the slope side for
    every edge (D6), and a forced refinement converging in 3 rounds;
  - pinned work counters for two cases.

### W5 (2026-11-29)

- **The generator** is in three files:
  - `tests/gen/daylit_road.h` (`dr::`): the terrain function, the alignment, the road
    and `plan_daylit`, all in double metres. The plan fits both sides, chooses the
    stations, certifies on a metre store, checks the pinch angles, and chooses the
    killed blocks.
  - `tests/gen/daylit_road_place.h`: `Model<C>`, `build_terrain` and `place_daylit`,
    which scale the plan exactly into C.
  - `tests/test_daylit_road.cc`: the build, validation, region and query checks.
- **What the case produces:**
  - 65 stations, 8 switches per side, 89 killed blocks;
  - fills up to 6.07 m and cuts up to 8.44 m;
  - a smallest pinch ratio of 6.0, against the threshold of 4;
  - one certification round per side, in double and in `Lattice`;
  - 1897 faces and one sheet shell; 172 edges of radial degree 1 and 3797 of degree 2.
- **Queries:**
  - all 10⁴ vertical rays hit exactly one face;
  - on terrain, the largest |z − H| is 0.09 of the face's gap bound;
  - 914 of 10³ oblique segments are compared, with 423 crossings and no mismatches.
- **Deviations from §6:**
  - **Validation is `OnCommit`, then a `Global` validate.** `place_daylit` is one
    transaction whose intermediate states are invalid: the blocks are killed before the
    conforming faces replace them. `Full` and `Local` validate after every primitive,
    so they cannot run it.
  - **Stations:** two switches, one per side, may be as close as 0.1 m. Where the
    terrain is level across the road, both sides switch at nearly the same station.
    Every other pair of stations is at least 1 m apart.
  - **The oblique-segment check uses a band.** A run of march samples with
    |z − H| ≤ 2·(largest block gap bound) must pass from one side of the band to the
    other, and counts as one crossing. Segments with a run that returns to its side, or
    that end inside the band, are skipped. Skipping every segment that came within the
    band, as first written, skipped every crossing.
- **Changes to W3 and W4 code:**
  - **Interior points for planar faces.** A heightfield face can be planar: a block
    whose four corners are coplanar has no projection axis. Its T(f) runs along z
    (`planar_tess_axis`), but only z-projected faces got interior samples, so its
    gap bound was about 14 m. `Skeleton::face_points` and the editor's
    `set_face_surface` dirtying now use the axis T(f) is built along.
    `planar_tess_axis` moved from `face_tess.h` to `face_skeleton.h`.
  - **Exact zero at a switch without a micro-piece.** The few-ulp end piece of W4 put a
    kink within ulps of the switch. The skeleton flattens it into a near-zero segment,
    and the validator reported `SkeletonDegenerate`. Now the knot before a pinned end
    is placed so that the last interval is a power of two long. Its c1 is then moved by
    at most 16 ulps so that the Horner value at the end is exactly 0 (`zero_end`). The
    micro-piece stays as a fallback, counted in `DaylightWork::end_pieces`. The tests
    assert that the count is 0, and the pinned work counters moved by one.
  - **A graph2's pcurve box is not padded in u** (`PcurveGeom::components`). u is λ
    exactly. Padding by the pcurve error made a subrange ending at a slope3 reference
    break straddle it, where `deriv_bound` is +inf, so the edge never certified.
  - **Error messages** name the failing edge and surface (`build_daylight`), the
    close stations, and the pinch (`plan_daylit`).
- **Cost:** the test takes about 150 s (double and `Lattice` together) and is labelled
  `long`. A Global validate takes 15 s and placing takes 24 s per type.

### W6 (2026-11-29)

- **Edits** (`test_daylit_road.cc`):
  - **E1:** a daylight edge split at its middle with `split_edge_at` keeps its `.e.tol`
    on both pieces and after `join_edge`, and both edits undo to the same content hash.
    The edge is the first from the middle whose slope face is projected (OI-P4c-7).
  - **E2:** `plan_daylit` takes `PlanOptions`, a sin² bump on the profile target. The
    re-profile is +2 m over [95, 395] m, centred on the first of side 0's switches whose
    new kill set lies inside the placed band. `replace_daylit` kills the corridor and the
    conforming faces and places again, in one transaction. The fit changes, OnCommit
    validates, and undo and redo reproduce both content hashes.
  - **E3:** moving a terrain vertex up by 1 m is refused as `Invalid`, with `SurfaceGap`
    and `CurveEndpoint`. The vertex is a corner of four projected blocks (OI-P4c-7).
  - **E4:** `split_face` on a terrain block is refused as `SurfacedFace`.
- **Freeze and I/O:** freeze, write and read back after E2 and `rebuild_regions`, with
  equal content hashes. `test_topo_legacy` already reads format-3 and format-4
  streams, and neither format can hold a heightfield, so the acceptance case doesn't
  repeat that.
- **Determinism:**
  - pinned content hashes per type for the terrain, the placed road and the road
    after E2;
  - the whole sequence at 1 band reproduces every content hash of the 4-band run
    (Lattice only: double's goldens are pinned, and the shape hash ties its structure
    to Lattice's);
  - double and Lattice agree on the shape hash;
  - the plan's fits, stations and kill set are bit-identical at 1 and 4 bands.
- **Refactor:** `place_daylit`'s steps are `place_detail::place_body`, which runs inside
  the caller's transaction. `shape_hash` moved from `test_road_terrain.cc` to
  `tests/support/shape_hash.h`.
- **Validation after E2 is OnCommit only.** It validates everything the transaction
  touched, so the 15 s Global pass was dropped. For the same reason, the read-back
  model isn't validated again: its content hash equals that of the frozen, validated
  copy.
- **Also fixed:** `test_bvh_update` asserted that a worker thread had made progress, the
  pattern `docs/debugging.md` already warns about. It failed under `ctest -j8`. It now
  waits for one round.
- **Cost:** about 4.5 minutes alone and 5.3 under `ctest -j8` (two full types and a
  Lattice rerun). E2 is most of the edits' 50 s per type.

### W7 (2026-11-29)

- **Benchmark** (`bench_daylight`, clang-cl Release, one run each, reported and not
  gated):

  | | `double` | `Lattice` |
  |---|---|---|
  | both sides' fits (metres, median of 5) | 191 ms | — |
  | the whole plan, with certification on a metre store | 727 ms | — |
  | `build_terrain` (1600 blocks) | 12.5 s | 11.3 s |
  | `validate(Global)`, terrain alone | 5.3 s | 6.0 s |
  | `place_daylit`, no validation | 7.7 s | 9.7 s |
  | `place_daylit`, OnCommit | 22.0 s | 26.8 s |
  | `validate(Global)`, with the road (1897 faces) | 13.9 s | 17.5 s |
  | of which up to Embedding | 12.4 s | 13.1 s |
  | of which the surface checks | 7.1 s | 9.0 s |
  | skeleton `warm()` (127,737 interior points) | 1.5 s | 2.0 s |
  | T(f) of every face (383,431 triangles) | 253 ms | 289 ms |
  | `rebuild_regions` | 1.6 s | 2.0 s |
  | `FaceBvh` build | 1.7 s | 2.1 s |
  | 10⁴ vertical rays | 0.87 µs each | 0.92 µs each |

  - **The interior points cost about 100× P4b's road case.** T(f) has 383k triangles
    against a few thousand, and every reader of T(f) scales with it. P4b's case placed
    in 54 ms and validated in 140 ms.
  - **Not profiled yet.** Three suspects stand out:
    - `build_terrain` takes 12 s. The likely cause is its 1600 `set_face_surface` calls,
      each of which re-sorts the face's edges and so tessellates the face and its
      neighbours.
    - The Embedding layer re-tessellates every heightfield face.
    - The skeleton is rebuilt per operation.

    This should be profiled before a city-scale terrain, as P4b's W7 asked for its road.
  - `bench_bvh` and `bench_regions` keep their own models. The tile's BVH and regions
    costs are in `bench_daylight` instead.
  - The bench ran before the two fixes below. They change only which faces the radial
    sort tessellates, so the numbers should hold.
- **§7 mutation run:** 27 mutants, run natively (a P4c copy of P4b's runner, session
  tooling). They are §7's list plus the fixes from W5 and W7. 25 are killed, and the 2
  survivors are equivalent.
  - **Not run:** *`slope3` per run instead of per side*. One carrier per side is the
    design (W4's deviations), so no small edit expresses the other choice.
  - **§7 item 2, as built:** the heightfield decides a point's cell exactly, so
    `deriv_eval_error(2)` has no grid-line jump term to drop. The mutant decides the cell
    by `floor` alone, and `test_curves_heightfield` kills it.
  - **Equivalent survivors:**
    - *Free points inserted after the constraints.* `Triangulation::insert` doesn't grow
      its cavity across a constrained edge, and the CDT is unique. So the order of
      insertion can't change the result.
    - *`.f.surface` left out of the BVH stamps.* `set_face_surface` always writes
      `.f.flags` too, so that stamp moves whenever `.f.surface` does. The stamp stays,
      for any later writer of `.f.surface` alone.
  - **First-pass survivors, now killed:**
    - *The `.e.tol` range check removed:* its test, in `test_edit_curves`, wasn't in
      the mutant's list.
    - *`.e.tol` dropped from `PcurveVertex`:* no test needed the widening. In the
      new `test_pcurve_vertex_tol` (`test_edit_surfaces`), a road vertex moved up by
      2⁻⁶ is refused with `PcurveVertex`, then accepted once its edges carry 2⁻⁵.
    - *`set_face_surface` not re-sorting, and planar faces not dirtied:* no test
      changed a radial order through a surface. The new `test_wall_on_terrain`
      (`test_face_interior`) is a wall on terrain: an edge of radial degree 3 where a
      planar terrain face's T(f) passes a third face once the heightfield is set.
      Writing it found the two bugs below.
- **Bug: a planar heightfield face sorted by its plane.** The radial sort, in the editor
  and the validator alike, used the planar half-plane rule for every face without a
  projection axis. Since W5, a planar heightfield face has interior points, so its T(f)
  leaves the plane. Its radial position then disagreed with its geometry, and the
  validator, sharing the rule, didn't notice. Now `half_planes_from_tess` sends such a
  face down the T(f) path. `projected_third_vertices` accepts a planar face's T(f)
  wound either way about z, since a loop segment borders exactly one triangle.
- **Bug: `Skeleton::face_points` returned edge points on a cold skeleton.** It
  recorded its span's start before gathering the face's loops, and on a skeleton that
  isn't warm, that gather appends the edges' flattening points. Every caller so far had
  gathered the loops first, so nothing showed it until the radial sort above called
  `face_points` first. The span now starts after the gather.
  `test_face_points_cold` covers it.
- **The goldens didn't move.** The daylit road has no edge of radial degree 3, and a
  cycle of two faces has only one order.
