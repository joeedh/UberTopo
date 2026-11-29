# P4c — Heightfield terrain and a daylit road (plan v1)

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
- **Status:** v1, not yet reviewed.

## 1. Scope: P4c now, P4d later

**P4c (this plan):**
- **`heightfield`**, a surface kind: a regular grid of height samples with a C1 bicubic
  interpolant. Its parameters are the frame's (x, y) (§3.1).
- **`drape3`**, a curve kind: a 2D curve lifted onto a heightfield, z = H(x, y). It lies on
  its heightfield by construction (§3.2).
- **`slope3`**, a surface kind: a cut or fill slope hinged on a road border, in the
  border's (s, t) (§3.3).
- **Daylighting** (`curves/daylight.h`): find where the slopes meet the terrain by root
  finding, and fit the daylight lines with a certified gap to the terrain (§4).
- **The complex** (§5):
  - accept rules for the new kinds;
  - **implicit pcurves** on heightfield faces;
  - a per-edge tolerance, **`.e.tol`**;
  - **interior points** in T(f) of heightfield faces;
  - the new validation checks, editor rules and BVH stamps;
  - **UTCX format 5**, with format 4 read through a migration.
- **The acceptance case** (§6): a heightfield terrain tile crossed by a road. The road has
  cut and fill slopes on both sides and switches between them along its length. Terrain
  faces conform to the daylight lines. The model is built, validated, queried by ray, edited
  (a re-profile that re-daylights), undone, frozen and round-tripped in `double` and
  `Lattice`. This replaces P4b's fill face for the daylit case and closes OI-P4b-4.

**Moved to P4d:**
- the surface kinds `Plane` (its exact form is a `Coord`-dependent pool, 05 §5), `Sweep`
  and `BSplineSurface`;
- the in-plane check of a planar face's curved carriers (OI-P4b-7);
- inversion and closest-point queries for `road3` and `slope3` (OI-P4b-6). Heightfield
  inversion is trivial (u, v) = (x, y) and comes with the kind;
- curve–curve and general curve–surface intersection: portals and bridges;
- junction surfaces;
- Bertolazzi–Frego G1 fitting, non-polynomial κ laws (OI-P4a-3), septic approximation;
- general topology edits on surfaced faces (OI-P4b-2);
- the pcurve-primary bit; automatic collect (OI-P4a-2); `detmath` speed (OI-P4a-4);
- ditches, berms and benches in the cross-section; a cut or fill too high for a slope, which
  needs a wall, bridge or tunnel.

## 2. Decisions (proposed DEC-023)

Decisions marked **(owner)** need the owner's confirmation before W1.

- **D1 — The heightfield is a C1 bicubic through the samples (owner).**
  - **Proposed:** a Catmull–Rom (cardinal, tension 0) tensor-product bicubic. It passes
    through every sample, is C1, and its second derivatives are bounded on every cell.
  - **Why not bilinear,** the usual DEM convention:
    - bilinear terrain has a crease along every grid line, so its second derivative is
      unbounded across them. Every certified check of P4b (`deriv_bound` over a box, then a
      second-order Taylor bound) would need the curve split at each grid-line crossing;
    - the daylight distance d(s) gets a kink at every crossing, so its fit needs a break
      there too;
    - normals jump at every grid line. That matters for acoustic reflections.
  - **Cost:** C1 is not what a DEM provider means by its samples. Importers that need
    bilinear semantics can resample.
  - **Boundary:** ghost samples outside the grid are extrapolated linearly
    (p₋₁ = 2p₀ − p₁), so the interpolant is defined on the whole closed grid rectangle and
    nowhere else.
- **D2 — T(f) of a heightfield face includes interior points (owner).**
  - The heightfield samples strictly inside the face join its CDT as free points. A
    sample is dropped if its cell touches the face's skeleton (§5.4).
  - **Why:** a terrain face is much larger than the sample spacing. Without interior points
    its T(f) is the flat CDT of its boundary. Ray queries, line of sight, region tests and
    radial order would then all see a terrain without its hills.
  - **Contract change (DEC-020):** T(f) then depends on the face's points, loops and
    surface. It still matches its neighbours along every edge, because interior points
    never lie on an edge.
  - **What T(f) still isn't:** it still doesn't equal the surface. Each face gets a
    certified bound on the vertical gap between them, `face_surface_gap(k, f)` (§5.5).
    That bound is reported, not validated.
- **D3 — Edges get their own tolerance, `.e.tol` (owner).**
  - `.g.curve_tol` is 2⁻³⁰ frame units, which is right for structural geometry. A
    daylight line is an intersection curve fitted to two surfaces, and it can't be within
    2⁻³⁰ of either at a sane number of pieces.
  - **Proposed:** a Topo edge column `.e.tol` (double, default 0). Every check that
    involves the edge adds it to its tolerance: the endpoint rule, `PcurveVertex`,
    `PcurveDeviation` and the new heightfield checks. This follows OCCT's edge tolerance.
  - The daylight fitter writes the gap it certified. Every other edge keeps 0.
  - **Rules:**
    - `.e.tol` is finite, at least 0, and at most `.g.max_edge_tol` (default 2⁻⁴ frame
      units);
    - `split_edge_at` copies it to both halves, and `join_edge` takes the larger.
- **D4 — Pcurves on heightfield faces are implicit.**
  - A heightfield's (u, v) is the frame's (x, y), so an edge's pcurve is its own xy
    projection. Coedges of heightfield faces store none (`.c.pcurve` NONE).
  - P4b's rule that every coedge of a surfaced face has a pcurve becomes a per-kind
    property: `SurfaceKindOps::implicit_pcurves()`. It is true for `heightfield` and false
    for `road3` and `slope3`.
- **D5 — The slope is a surface kind of its own, `slope3`, not a `road3` link.**
  - S(s, t) = r(s) + t·N(s) + (Z_h(s) + g(s)·σ·(t − b_h(s)))·e_z. The hinge is
    (b_h, Z_h), a copy of the road's outer border. g is the cross slope and σ = ±1 is the
    side.
  - **The hinge is exact:** at t = b_h the height is Z_h bit for bit. So the hinge edge lies
    on both the shoulder (`road3`) and the slope structurally.
  - **The far side has no stored border.** Faces end where their loops do, and the
    daylight edge lies on the slope within its `.e.tol`.
  - **No 0/0 at a cut/fill switch.** There the daylight distance d reaches 0, and the
    slope face pinches to a point. A ruled `road3` link would compute its height slope as
    (Z₁ − Z₀)/(b₁ − b₀) → 0/0. `slope3` stores the slope g, so S_t = N + σ·g·e_z is never 0.
    Only the face's domain pinches, not the surface.
  - **`road3` is unchanged,** so the format needs no `road3` migration.
- **D6 — The daylight edge is a P4a curve within tolerance of both surfaces.**
  - Its carrier is `alignment3(offset2(reference, b_o), Z_o)`, with b_o = b_h + σ·d and
    Z_o = Z_h + g·d as fitted `Fn1D`s. Its parameter is the station, as for road borders.
  - On `slope3` its pcurve is `graph2(t = b_o)`. The horizontal parts agree exactly, and the
    heights agree up to the rounding of the `Fn1D` arithmetic.
  - On the heightfield it is within the gap the fitter certified, which it writes to
    `.e.tol`.
  - Neither side is structural. This is how CAD kernels store intersection curves.
- **D7 — The acceptance road crosses the whole tile.** It runs from the west edge to the
  east edge, perpendicular to both, so it needs no end caps. Its end cross-sections are
  open sheet boundary, as the tile's own edges are. Ends on terrain need junctions or
  ramps, which are P4d.

## 3. Kinds

All three are appended to `kinds()` after `road3`, so existing pool ids are unchanged.

### 3.1 `heightfield` (`curves/heightfield.h`)

- **Entry:**
  - origin (x₀, y₀) and spacing h, in frame units;
  - sizes nx, ny ≥ 2;
  - samples z[j·nx + i] (double, finite).
  - `make` refuses non-finite values, h ≤ 0, and nx·ny > 2²⁶.
  - It holds no refs, and it is variable-size (P1b).
- **Interpolant:** a Catmull–Rom bicubic per cell, with the boundary ghosts of D1.
  - S(u, v) = (u, v, H(u, v)), with S_u = (1, 0, H_u) and S_v = (0, 1, H_v).
  - The normal S_u × S_v = (−H_u, −H_v, 1) always points up.
  - The domain is the closed grid rectangle. The kind has one piece and no creases, and
    `special_u` is empty: H is C1.
- **Certified bounds** (the `SurfaceEval` contract):
  - `eval_error`: the rounding of the 16-term cell sum, by the usual γₙ bound over |terms|,
    plus the error of locating (u, v) in its cell. The cell's coefficients are exact data
    times fixed weights.
  - `deriv_bound(box, i, j)`: the maximum over the cells the box overlaps. For order 2 it
    is the larger of the one-sided values at each grid line.
  - Per-cell maxima come from a max-pyramid over cells, built once per evaluator. Each box
    query then costs O(log n), not O(cells). Evaluators are cached per ref, as P4a's
    `ApproxCache` is.
- **`interior_samples(box, out)`:** the sample points inside a box, in a fixed order (row
  by row). T(f) reads them (§5.4).
- **Inversion:** `invert(p) = (p.x, p.y)`, plus the vertical gap p.z − H.

### 3.2 `drape3` (`curves/drape.h`)

- **Entry:** a heightfield ref, plus either:
  - a 2D base ref (`cesaro2` or `offset2`) and its parameter range; or
  - an inline segment (a, b) in frame xy, with parameter λ ∈ [0, 1].
- **The curve:** C(t) = (γ(t), H(γ(t))). Its derivatives follow from the chain rule.
- **Certified bounds:**
  - eval error: H's eval error plus |∇H| times the error of γ;
  - derivative bounds: γ's derivative bounds and H's `deriv_bound` over γ's box.
- **Flattening and `ApproxCache`:** as for every P4a kind, through the generic certified
  path.
- **On its own heightfield** it lies there structurally: the validator recognises a
  `drape3` on the face's heightfield entry, as P4b recognises road borders.

### 3.3 `slope3` (`curves/slope.h`)

- **Entry:**
  - reference (a `cesaro2`);
  - hinge b_h, Z_h (`Fn1D`s: copies of the road border's, bit for bit);
  - side σ (±1);
  - cross slope g (`Fn1D`, piecewise constant in practice);
  - reach R > 0, the largest |t − b_h| (it bounds the domain).
- **The surface:** S(s, t) = r(s) + t·N(s) + Z(s, t)·e_z, with
  Z = Z_h(s) + g(s)·σ·(t − b_h(s)).
  - At t = b_h: `t·N` and `Z_h` are the same operations as `road3`'s border evaluation.
    §3.2 of P4b pins this, so the hinge is bit for bit equal to the border carrier.
  - `domain_v(s)` = [b_h, b_h + σR], ordered.
  - `special_u` holds the breaks of b_h, Z_h and g. A jump in g is a crease in s, and the
    acceptance case puts a pinch vertex there.
- **`make` checks:**
  - a live `cesaro2` reference;
  - a common domain inside the reference's;
  - |g| ≤ 4, which is steeper than any embankment;
  - no fold: 1 − t·κ > 0 over the whole reach, by `offset_valid` at b_h and b_h + σR.
- **Certified bounds:** as for `road3`'s, with Z linear in t.

## 4. Daylighting (`curves/daylight.h`)

**Input:**
- the road: reference, the hinge border (b_h, Z_h) per side, and the station range;
- the heightfield;
- slopes: cut 1:m_c and fill 1:m_f (defaults 1:2 and 1:3);
- the largest daylight distance d_max;
- the tolerance `tol` (frame units).

**Per station** (a ray in the cross-section):
- p_h = r + b_h·N, with ground height G = H(p_h).
- **Fill** if Z_h > G: g = −1/m_f. **Cut** otherwise: g = +1/m_c.
- Solve f(d) = Z_h + g·d − H(p_h + σ·d·N) = 0 for the first root in (0, d_max].
  - Walk the cells along the ray. On each cell, H along a line is a bicubic restricted to a
    line, a polynomial of degree 6 in d.
  - Isolate roots by Sturm-free bisection on certified enclosures, then polish by Newton.
    This is deterministic: only + − × ÷.
- **Failure** if no root exists within d_max (terrain steeper than the slope), or if
  |f′(d)| is below a threshold (the slope is tangent to the terrain). The result reports
  the station and the reason.

**Cut/fill switches:**
- Where Z_h − G changes sign, the switch station s* is found by bisection on
  Z_h(s) − H(p_h(s)).
- d(s*) = 0 there. g jumps there, and the daylight line has a break.

**Fit, per run** (a maximal station interval between switches, per side):
- d(s) is fitted by cubic Hermite pieces. The derivative comes from the implicit function
  theorem: d′ = −f_s / f_d. Endpoints at switches are pinned to d = 0.
- b_o = b_h + σ·d and Z_o = Z_h + g·d are formed by `Fn1D` arithmetic on merged breaks.
  This adds one rounding per coefficient, re-centred where a hinge break falls inside a
  fit piece.
- **Certify per piece:** the vertical gap e(s) = Z_o(s) − H(xy(s)), with xy(s) from
  `offset2(reference, b_o)`.
  - The bound is the largest |e| at the piece's ends and midpoint, plus ⅛·M·Δs². M bounds
    |e″| from `alignment3`'s and `offset2`'s derivative bounds, and H's `deriv_bound` over
    the piece's xy box.
  - A piece whose bound is over tol/2 is halved, down to a minimum piece length.
  - The same function is the validator's heightfield check (§5.6), so the fit and the
    validator can't disagree on what certified means.
- **Output:**
  - per side: the runs, with b_o, Z_o, g, the switch stations, and the largest certified
    gap (written to `.e.tol` of the daylight edges);
  - the work done: roots, pieces and halvings.

**Generator helper `build_daylight`** (`curves/daylight_build.h`), the counterpart of
`build_road`. It interns per side:
- one `slope3` per run;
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
  - Both are geometry columns: they are left out of the topology hash, as
    `.g.skeleton_tol` is.

### 5.2 Heightfield faces

- **Projection:** a heightfield face must be projected along z, or planar with z as its
  triangulation axis. Its `Reversed` flag says whether its front faces down.
- **Edges:** every edge of a heightfield face must lie on the surface:
  - a `drape3` on the same entry is structural;
  - any other edge needs the certified vertical gap, at most `.e.tol` plus the usual
    terms.
- **Vertices:** each vertex is within tolerance of H at its xy. A vertex outside the grid
  rectangle is an error.

### 5.3 Implicit pcurves

`SurfacedFace`'s rules and every pcurve reader go through one helper,
`coedge_pcurve(k, c)`. It returns the stored ref, or the implicit xy projection for a kind
with implicit pcurves. A static check in W2 ensures no reader reads `.c.pcurve` directly.

### 5.4 Interior points in T(f) (D2)

- **Which samples:** `FaceTess::build` asks the surface's kind for interior points in the
  face's xy box. A sample is kept if:
  - it is strictly inside the face's projected refined skeleton (exact point-in-polygon in
    `C`, after rounding the sample to `C`);
  - its cell (the square of side h centred on it) doesn't touch any skeleton segment, by
    an exact segment–box test in `C`. This keeps triangles near the boundary from being
    needles, and keeps every interior point off the boundary.
- **The CDT:** `cdt_proj` gains free points.
  - They are inserted before the constraints, with the same Simulation of Simplicity
    (SoS) tie-breaking.
  - The projectability check ignores them.
  - Canonical: the result depends only on the point set and the loop edges.
- **Numbering:** corners from `FacePoints` first, then interior points in sample order.
  Readers that map a corner back to a coedge (`owner`) get NONE for interior points. W0
  inventories every T(f) reader, as P4b W0 did for the skeleton.
- **What depends on T(f) now also depends on `.f.surface`:**
  - the BVH's stamps gain `.f.surface`;
  - `set_face_surface` sets `regions_dirty` if the face's T(f) changes;
  - `FrozenCaches`, the face grid and the editor's grid treat a surface write as a change
    to the face.
- **Other surfaced faces** (`road3`, `slope3`) add no interior points in P4c. Their faces
  are narrow strips between borders.

### 5.5 `face_surface_gap(k, f)` (`topo/face_surface_gap.h`)

- **The bound** on |T(f) − S| measured vertically, per heightfield face, is the sum of:
  - ½·M·ℓ² per triangle, with M from `deriv_bound` over the triangle's box and ℓ its
    longest edge;
  - the rounding of its corners;
  - the corners' own gap: interior samples are exact before rounding, and skeleton points
    are within their edges' tolerances.
- Queries can use it to widen a hit test. It isn't validated: a coarse face is valid, just
  less accurate.

### 5.6 Validation (`validate_surfaces.cc`)

**New checks**, after P4b's:
- `HeightfieldFace`: the projection rule of §5.2, and a vertex outside the grid.
- `SurfaceGap`: an edge of a heightfield face off the surface (certified, §4's function), or
  a vertex off it.
- `EdgeTol`: `.e.tol` not finite, negative, or over `.g.max_edge_tol`.

**Changed checks:**
- `PcurveKind` allows NONE on implicit-pcurve kinds, and requires NONE there.
- The endpoint rule, `PcurveVertex` and `PcurveDeviation` add the edge's `.e.tol`.
- `SurfaceOrientation` covers `slope3` and `heightfield`.
- Structural recognition covers:
  - `drape3` on its own heightfield;
  - a `slope3` hinge that equals a `road3` border bit for bit (the same `alignment3` and
    `offset2` entries).

`Local` and `OnCommit` validate these per touched face, as P4b's surface checks are.

### 5.7 Editor

- **`set_face_surface`** takes the new kinds. For an implicit-pcurve kind it requires empty
  pcurves.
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
- **Format 4** reads through a migration, as format 3 does:
  - legacy edge and global schemas, moved by `migrate_from`;
  - the stored hash checked over the first `kFormat4Pools` (9) pools;
  - a format-4 fixture captured in W0, before any change.
- **Goldens:** re-pinned in W1, with P4a's and P4b's proof that the structure hashes don't
  move from registration alone.

## 6. The acceptance case (`tests/gen/daylit_road.h`, `test_daylit_road.cc`)

**The tile:**
- 2 km × 2 km of heightfield, 401 × 401 samples at 5 m;
- heights from a fixed smooth function, rounded to multiples of 2⁻⁴ m. Grades are at most
  12 %, gentler than either slope.

**Terrain faces:**
- 40 × 40 blocks of 50 m, each with the heightfield as its surface;
- edges are `drape3` segments along the block lines;
- each face's T(f) holds its 9 × 9 interior samples, less those dropped by §5.4.

**The road:**
- **Alignment:** from x = 0 to x = 2000, heading exactly east at both ends. Line,
  clothoid, 300 m arc, clothoid, line, then the mirrored S back to heading 0, so the
  cross-sections at the ends are along y.
- **Cross-section:** P4b's lanes and shoulders.
- **Profile:** crests and sags that give fills up to about 6 m and cuts up to about 8 m, and
  at least four cut/fill switches per side.
- Everything is decided once in double metres and scaled exactly for `Lattice`, as P4b's
  generator does.

**Placing the road (one transaction):**
1. Daylight both sides (§4). Fail the test if any station fails.
2. Kill the terrain blocks that meet the corridor's footprint (between the two daylight
   lines) plus a 10 m buffer. Within the tile, this is a band from west to east.
3. Make:
   - the road's faces (P4b);
   - the slope faces per run and per 50 m station step. A run's first or last face pinches
     to the switch vertex;
   - two conforming terrain faces, north and south. Each is bounded by the band's staircase
     of block edges, the tile-edge `drape3` pieces, and the daylight edges. Each has the
     heightfield and its interior samples.
4. Set the daylight edges' `.e.tol`, then validate.

**Checks:**
- **Validation:** `Full`, `Local` and `OnCommit` all pass.
- **Shells:** the terrain and the corridor make one sheet shell.
- **Radial degree:** 2 on every interior edge, 1 on the tile boundary and the corridor's end
  cross-sections.
- **Queries** through `FaceBvh`:
  - 10⁴ vertical rays at random xy hit exactly one face;
  - on terrain faces, |hit z − H| ≤ `face_surface_gap(f)`;
  - on road and slope faces, the hit is within the certified distance of the surface;
  - 10³ oblique line-of-sight segments agree with a dense march over the true surfaces,
    except within the gap bounds.
- **Edits:**
  - E1: split a daylight edge with `split_edge_at`, then join it back. `.e.tol` is kept,
    and both edits are undone.
  - E2: re-profile. In one transaction, kill the corridor and the conforming faces, raise
    the profile by 2 m over a 300 m stretch, and place again. The switches move, and the
    model validates. Undo restores the original bit for bit, and redo reproduces the new
    one.
  - E3: `set_position` of a terrain vertex by 1 m vertically. It is refused as `Invalid`
    (`SurfaceGap`).
  - E4: `split_face` on a terrain face. It is refused with `SurfacedFace`.
- **Freeze and I/O:** freeze, write, read, and compare content hashes; the same in
  `Lattice`. A format-4 file reads.
- **Determinism:**
  - the same goldens at 1 and 4 threads;
  - `double` and `Lattice` agree on a coordinate-free shape hash, as P4b's test does;
  - the daylight fit's `Fn1D`s are bit-identical across configurations.

## 7. Testing (beyond §6)

- **`test_curves_heightfield`:**
  - interpolation through samples, and C1 continuity across grid lines;
  - certified `eval_error` and `deriv_bound` against the quad-precision oracle on random
    grids, including at grid lines and in boundary cells;
  - the max-pyramid against brute force;
  - `interior_samples` order and bounds.
- **`test_curves_drape`:** certified bounds against the oracle; flattening; a segment and a
  `cesaro2` base.
- **`test_curves_slope`:**
  - the hinge equals a `road3` border bit for bit;
  - the bounds;
  - `make` refusals (fold, steepness, domain).
- **`test_curves_daylight`:**
  - planar terrain, where the daylight distance has a closed form;
  - a terrain tangent to the slope, and a terrain steeper than the slope (both reported);
  - switches found and pinned;
  - the certified gap holds on dense samples against the oracle;
  - the work counters for a fixed case.
- **`test_geom_cdt` free points:**
  - canonical under insertion orders;
  - identical in `double` and `Lattice`;
  - SoS ties among free points and with constraints.
- **`test_face_tess`, heightfield faces:**
  - interior points kept and dropped by §5.4's rules;
  - triangles match neighbours along edges;
  - the gap bound holds on dense samples.
- **`test_validate_surfaces` additions:** each new code from a minimal bad complex, and
  `.e.tol` in each check it widens.
- **`test_edit_surfaces` additions:** `set_edge_tol`, its undo, and `.e.tol` through split
  and join.
- **`test_topo_legacy`:** the format-4 fixture.
- **The random edit test** keeps passing. The `SurfacedFace` refusals cover heightfield
  faces.
- **Mutations** (each must fail a test):
  - Catmull–Rom ghosts extrapolated as constants;
  - a pyramid level off by one;
  - interior points that ignore the cell-touch rule;
  - free points inserted after constraints;
  - `.e.tol` dropped from each check that reads it;
  - the implicit-pcurve rule letting a stored pcurve through;
  - the daylight halving test using the gap rather than the gap bound;
  - a switch not pinned to d = 0;
  - `.f.surface` missing from the BVH stamps;
  - `set_face_surface` not dirtying regions;
  - the format-4 migration reading `.e.tol`.
- **Bench `bench_daylight`:**
  - the daylight fit, T(f) with interior points, the full build, `Local` validation and
    the BVH build on the acceptance tile;
  - `bench_bvh` and `bench_regions` on the same tile.

## 8. Work items

- **W0 — inventory and fixtures.**
  - Every reader of T(f) corners and of `.c.pcurve`.
  - A format-4 fixture.
  - `bench_bvh` and `bench_regions` baselines on P4b's road-on-terrain model.
- **W1 — `heightfield`:** the kind, its evaluator, the max-pyramid and the oracle;
  registration; re-pinned goldens with the proof.
- **W2 — `drape3`, `slope3`, `.e.tol`, implicit pcurves:**
  - the kinds;
  - accept rules;
  - `coedge_pcurve` and its static check;
  - `.e.tol` in every check;
  - the new validation codes;
  - `set_edge_tol`;
  - UTCX format 5 and the format-4 migration.
- **W3 — interior points:**
  - `cdt_proj` free points;
  - `FaceTess`;
  - the corner-owner readers;
  - the BVH stamps and the editor's dirtying rules;
  - `face_surface_gap`.
- **W4 — daylighting:** `daylight.h`, its tests, and `build_daylight`.
- **W5 — the acceptance generator** and its build, validation and query checks.
- **W6 — edits, freeze, I/O and determinism** on the acceptance case.
- **W7:** benches, the mutation run, DEC-023 and the docs:
  - 05, 07 §18, 06's P4 row;
  - `docs/debugging.md`;
  - the index.

**Order:** W0, W1, W2, W3, W4, W5, W6, W7. W3 and W4 depend on W1 only and may swap.
Each item is a commit with a green local check (`tools/check.mjs`).

## 9. Risks

- **R1 — T(f) consumers assume corners are skeleton points.** W0's inventory is the guard.
  A reader that maps corners to coedges and was missed fails the heightfield tests, which
  use an owner-NONE sentinel that asserts.
- **R2 — Radial order and region tests change** for any face whose T(f) gains interior
  points. Only heightfield faces do, and none exist before P4c, so no existing golden can
  move. The W1 proof checks this.
- **R3 — CDT cost.** The conforming faces are 2 km long with some 20 000 interior points
  each. The CDT is exact and O(n log n), and the 1.6·10³ block faces add some 1.3·10⁵ in
  total. If `bench_daylight` shows T(f) dominating a barrier, the conforming faces are
  split at block lines. That needs no new code, only more faces.
- **R4 — Fit pieces.** Halving to tol/2 = 2⁻⁹ m on a C1 interpolant should give pieces of
  a few metres. If the count runs past 10⁴ per side, D1 is revisited: a smoother (C2)
  interpolant or a quintic fit.
- **R5 — Pinch vertices.** The hinge edge and the daylight edge meet at an angle of
  atan(d′(s*)). A terrain nearly parallel to the profile at a switch makes that angle tiny,
  and the refined skeletons may touch (`SkeletonDegenerate`). The generator keeps the
  angle above 1° and the daylight fit reports it. A real model needs a merge rule, which is
  P4d.
- **R6 — `Lattice` and `.e.tol`.** `.e.tol` is in frame units (as OI-P4b-5). The generator
  sets it in quanta for `Lattice`.
- **R7 — Determinism of the fit.** It uses only + − × ÷ and fixed iteration counts, serially
  per run. Nothing in it depends on thread count.

## 10. Open issues (proposed)

- **OI-P4c-1:** heightfield faces add interior points to T(f), but `road3` and `slope3`
  faces don't. A wide slope on a sharp curve deviates from its T(f) by its sagitta across
  the strip.
- **OI-P4c-2:** a cut or fill that daylighting can't close (beyond d_max, or tangent) is an
  error, not a wall or a bridge.
- **OI-P4c-3:** the road must cross its tile from edge to edge. Ends on terrain need
  junctions or ramps.
- **OI-P4c-4:** `face_surface_gap` is a bound, not a check. Coarse faces are valid.
- **OI-P4c-5:** Catmull–Rom isn't the DEM's own interpolation. Importers resample.

## 11. Review

(To be filled in by the fresh-context review.)
