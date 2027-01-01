# 05 — Geometry Pools

Part of the [core data model design](README.md). Research basis:
[brep-topology/07](../../research/brep-topology/07-geometry-embedding.md),
[curves/README](../../research/curves/README.md),
[curves/curve-library-design](../../research/curves/curve-library-design.md),
[attributes-and-queries/embedded-geometry-attributes](../../research/attributes-and-queries/embedded-geometry-attributes.md).
The pool pattern is taken from Sculptcore's `DeformPool`.

> **Status (2026-11-29): P4c is done (DEC-024,
> [07 §18](07-topology-api.md#18-terrain-slopes-and-daylighting-p4c)).**
> - **`Heightfield` is `heightfield`:** a C1 Catmull–Rom bicubic over a regular grid,
>   with (u, v) the frame's (x, y). Its faces' pcurves are implicit, and their T(f) holds
>   the interior samples.
> - **Two kinds beyond §4's table:** `drape3`, a 2D curve lifted onto a heightfield, and
>   `slope3`, a road's cut and fill slopes on one side.
> - **Edges have a tolerance of their own,** `.e.tol`.
> - `Plane`, `Sweep`, `BSplineSurface`, and inversion and intersection queries for `road3`
>   and `slope3`, move to P4d.
>
> **Status (2026-11-21): P4b is done (DEC-019,
> [07 §17](07-topology-api.md#17-surfaces-pcurves-and-the-refined-skeleton-p4b)).**
> - **`RoadSurface` is `road3`,** narrower than §4's row: a ruled surface between
>   border heights, with t a horizontal offset rather than OpenDRIVE's tilted one.
> - **Pcurves are `graph2` (t = f(s)) and `segment2`,** on the coedges of surfaced faces
>   only. §1's "derived by projection when needed" and the per-edge primary flag are
>   not implemented: the flag bit stays reserved.
> - **Planar faces still have no stored `Plane`**, and `Heightfield`, `Sweep` and
>   `BSplineSurface` are not implemented. All four, with inversion and intersection
>   queries, are P4c.
>
> **Status (2026-11-18): P4a is done (DEC-018,
> [07 §16](07-topology-api.md#16-curves-and-the-geometry-store-p4a)).** `Complex`
> holds the geometry store, edges carry 3D curves (`cesaro2` horizontals through
> `alignment3`, `catenary3`, `polyline3`, `bspline`), and the editor splits, joins and
> welds curved edges. Pcurves, surfaces and `RoadSurface` remain for P4b.
>
> **Status (2026-11-18): the generic pool machinery is done (P1b, DEC-015)** in litestl
> `attr/` (`pool.h`, `pool_store.h`; guide in litestl `documentation/attributes.md`).
> **It supersedes the refcount design in §2.** The changes:
> - **Liveness is mark-and-sweep, not a refcount funnel.** `PoolStore::collect(roots)`
>   frees entries that aren't reachable from the owner's ref columns, from `RefRoot`
>   extras (the journal) and from inner refs. Ref columns are plain `Column<PoolRef>`.
> - **`GeomRef` is `attr::PoolRef { pool, slot }`** (`topo::GeomRef`, 8 bytes; `pool == 0` means none).
>   `pool` is the kind id, which is the store's registration order.
> - **The geometry store (`Complex::geom`) is a `PoolStore` with one `InternPool<T>` per kind.** It is a
>   value type: copying it is O(pages), and nodes are shared between snapshots.
> - **Every add interns**, which covers design §2's "optional interning".
> - **Variable-size entries**, refs inside entries (approximation caches → source),
>   `audit(roots)`, three-phase canonical renumbering, `import` between stores and a
>   two-level copy-on-write index (≥ 10⁵ entries benchmarked) are all provided.
> - **Built since (P4a-P4c):** curve and surface kinds, the `GeomRef` columns on the
>   complex, and the collect points (see
>   [07 §13](07-topology-api.md#13-pool-owner-contract-for-p4)). The sections below are
>   the original design; §2 is rewritten to match what was built.
> - **Not built:** a packed 4-byte `PoolRef` and N-API exposure of pools (see
>   [todos.md](../../../todos.md), "Value pools").

## 1. Attachment points

| Element | Column | Carries | Default when NONE |
|---|---|---|---|
| Edge | `.e.curve` : `GeomRef` + `.e.range` : `f64×2` | 3D carrier curve and parameter interval | Straight segment between the endpoint positions |
| Coedge | `.c.pcurve` : `GeomRef` | Curve in the face's (u, v) parameter space | None (not derived; pcurves exist on surfaced faces only) |
| Face | `.f.surface` : `GeomRef` + `Reversed` bit in `.f.flags` | Carrier surface | Plane through the loop (planar face) |
| Included edge on a face | `geom.pcurve` attribute (not built) | pcurve on the container face, since there is no coedge | — |
| Region | `medium.field` : `GeomRef` (optional; not built) | Volumetric field such as vegetation density | Homogeneous medium from material |

**Either the 3D curve or the pcurve can be primary.** (Design intent. Only the 3D curve is
primary today: `.e.geom_flags` bit `PcurvePrimary` is reserved and always 0.)
- **Roads:** the alignment is primary. It is defined in a road surface's (s, t)
  parameter space, and the 3D edge curve is derived from it.
- **Building edges:** usually primary in 3D.

## 2. `GeomRef` and pools

As built (P1b, DEC-015; P4a, DEC-018). Liveness is mark-and-sweep, not refcounts; the
refcount design this section first described was replaced. Guide: litestl
`documentation/attributes.md`; [03 §11](03-attributes.md).

```cpp
// topo/types.h
using GeomRef = litestl::attr::PoolRef;   // { uint32_t pool; uint32_t slot; }, 8 bytes, pool 0 = none

// litestl attr/pool_store.h: one InternPool<T> per kind, registered in order
class PoolStore {
  // intern(...) -> PoolRef; try_get<P>(ref); collect(roots); audit(roots, require_reachable);
  // canonicalize(roots); import(...) re-interns deeply between stores
};
```

- **Kinds** are registered in `curves::kinds()` (`curves/curve.h`); the pool id is the
  registration index + 1, so `pool` doubles as the kind id. Each kind is a pool value type
  plus a `KindOps` (curves) or `SurfaceKindOps` (surfaces). Dispatch is virtual per kind,
  never a switch.
- **The column stays a plain value type** (`Column<PoolRef>`), so reorder, swap, serialise
  and copy-on-write work untouched. Copying a `PoolRef` does not keep its entry alive.
- **Entries are immutable and interned.** Every add interns by canonical hash, so equal
  definitions share a slot. Many edges can share one carrier, for example adjacent lanes
  sharing a single offset curve, so that they meet *by sharing* rather than by tolerance.
  "Editing" = intern a new entry and reassign the column.
- **Liveness:** `collect(roots)` frees entries unreachable from the roots: the ref columns
  of every domain group and the global group (`GeomRoots`, `topo/geom_store.h`), `RefRoot`
  extras (the editor's journal), and inner refs (a `bspline` cache's `source`,
  `offset2.base`, `drape3.field`, ...). `audit(roots)` checks the same reachability and
  `PoolStore::version()` moves when slots may have been reused. Evaluators and refs must not
  be held across collect or canonicalize.
- **Accepted kinds per column** are enforced by `accept_geom_ref`: `.e.curve` 3D curves,
  `.c.pcurve` `graph2`/`segment2`, `.f.surface` `road3`/`slope3`/`heightfield`.
- **The store is a value type:** pools are paged like attribute columns, so copying it is
  O(pages) and snapshots share nodes.
- **Canonical renumbering** (`canonicalize`) before freeze and serialise reassigns slots in
  order of first reference by canonical element order. This removes Sculptcore's
  shard-dependent nondeterminism ([04 §8](04-identity-versions-journal.md#8-determinism-contract)).
- **Open set of kinds.** New curve or surface families need a `KindOps` and a registration,
  not changes to the core columns (DEC-007).
- **Pool ids are registration order,** so a reordered owner layout breaks old streams (todos.md).

**Precision.** The code declares no `Coord` template parameter on any pool type. Curves and surfaces are evaluated
in `double` in the tile frame ([02 §7](02-coordinates-and-predicates.md#7-what-is-not-templated-on-coord)).
Each entry records a **certified error bound** relative to its definition. The embedding
check in [01 §8](01-cell-complex.md#8-validation) compares vertex positions against the
carrier within that bound.

## 3. Layered geometry

```
Definition (exact / procedural)      e.g. CurvatureLawCurve, Catenary, RoadSurface(s,t)
   │  certified approximation (error ε₁, parameter map)
   ▼
Approximation cache                   B-spline (UberTopo-owned, DEC-003), per-segment polynomials
   │  tessellation (chord tolerance ε₂ ≥ ε₁, LOD-dependent)
   ▼
Tessellation                          produced by consumers, not stored in pools
```

**Approximation caches.**
- Caches are pool entries of their own and point back to their source:
  `BSplineCurve{source: GeomRef, range, max_error, param_map}`.
- They are **derived**. They can be dropped and regenerated deterministically.

**Tessellation.** Tessellation is a consumer product with its own design later. It isn't
`T(f)` ([07 §7.1](07-topology-api.md#71-the-triangles-of-a-face-topoface_tessh)), which `topo`
owns: `T(f)` triangulates a face's skeleton at a fixed tolerance for the exact tests, while
this one follows the carriers at a consumer's tolerance and LOD. Shared
edges are discretised once, so adjacent faces get crack-free tessellations.

## 4. Initial kinds

**Status:** this table is the design list. Built kinds (registry keys `curves.<name>`):
`cesaro2`, `offset2`, `alignment3`, `catenary3`, `polyline3`, `bspline`, `drape3`,
`graph2`, `segment2` (curves/pcurves) and `road3`, `slope3`, `heightfield` (surfaces).
Not built: `Line` as an entry (NONE is used), `CircularArc`, `BSplineSurface`, `Plane`,
`Sweep`, `MeshSurface`, `Revolution`/`Cylinder`/`Sphere`. Names differ: `CurvatureLawCurve` is
`cesaro2`, `SpaceAlignment` is `alignment3`, `RoadSurface` is `road3`.

**Curves** (3D carriers or 2D pcurves):

| Kind | Definition | Notes |
|---|---|---|
| `Line` | Implicit (NONE) | The common case; costs nothing |
| `CircularArc` | Centre, normal, radius, angles | Exact |
| `CurvatureLawCurve` | Start pose plus a sequence of segments, each with length and a pluggable κ(s) law (constant, linear = clothoid, polynomial, Bloss, sine, …) | The core road, rail and river primitive ([curves research](../../research/curves/README.md)). Evaluated by piecewise Gauss–Legendre or series integration, with certified per-piece polynomial caches |
| `OffsetCurve` | Base curve plus a width function w(s) | Lane edges. Approximated from the *exact* base's analytic derivatives, never from an approximation of the base. Cusps where w·κ = 1 are found analytically |
| `Catenary` | Endpoints, sag parameter, plane | Power lines and wires |
| `BSplineCurve` | Degree, knots, control points (optionally rational), plus an optional `source` | Either an approximation cache or a primary definition (imported) |
| `Polyline` | Points | Imported data, scans |
| `SpaceAlignment` | Horizontal CurvatureLawCurve plus a vertical profile (parabolic and other curves by station) | 3D road and rail alignments |

**Surfaces:**

| Kind | Definition | Notes |
|---|---|---|
| `Plane` | Implicit (NONE), or explicit for plane-shared faces (§5) | The common case |
| `RoadSurface` | SpaceAlignment plus cross-section (lane widths and crossfall as functions of station) | Exact (s, t) parameterisation. Lane borders are exact pcurves `t = b(s)` |
| `Sweep` | Profile curve, path curve and frame rule (gravity-referenced for roads and rail, rotation-minimising for pipes) | Walls on curves, kerbs, embankments |
| `Heightfield` | A window into a terrain grid/TIN with its own frame | Terrain faces |
| `BSplineSurface` | Tensor product, optionally rational | Imported, or cache |
| `MeshSurface` | Triangle set (positions plus optional normals) attached to a face | Photogrammetry and LiDAR-backed faces ([brep-topology/07](../../research/brep-topology/07-geometry-embedding.md)) |
| `Revolution`, `Cylinder`, `Sphere` | Analytic | Tanks, silos, domes |

## 5. Plane sharing (relevant to OI-1)

**Faces that share a plane.** When a generator produces coplanar faces *by intent*, for
example all panels of one facade, it can give them one explicit `Plane` entry. That makes
coplanarity a recorded fact rather than a numeric coincidence. It is also the input form
for plane-based exact Booleans (option b in
[02 §5](02-coordinates-and-predicates.md#5-the-plane-based-option-d2)).

**Exact planes.** For `Complex<Lattice>`, a `Plane` entry has **integer** coefficients:
`ax + by + cz + d = 0`, with the bit widths of the cad-kernels estimate. This is the one
pool kind that depends on `Coord`. It lives in a small `PlanePool<Coord>` rather than the
`double` pools.

## 6. Evaluation API (sketch)

```cpp
template <typename K> concept CurveKind = requires(const K &k, double t) {
  { k.eval(t) } -> std::same_as<math::Vec<double, 3>>;
  { k.deriv(t, int{}) } -> std::same_as<math::Vec<double, 3>>;
  { k.domain() } -> std::same_as<math::Vec<double, 2>>;
  { k.length(t, t) } -> std::same_as<double>;          // exact for arc-length-parameterised kinds
  { k.bound(t, t) };                                    // conservative AABB / turning bound
  { k.to_bspline(double{} /*max_error*/) };            // certified approximation
};
```

- **Batch evaluation** (`eval_many(span<double>, span<Vec3>)`) is the primary entry point.
  It is per kind, so the virtual call happens once per batch.
- Imprinting and road junctions require **projection, closest point** and intersection
  with planes. These operations are implemented per kind, with a generic B-spline
  fallback.
- **Library location.** The curve library lives in `ubertopo::curves`. B-splines live in
  UberTopo (DEC-003).

## 7. Testing

- **Clothoid and Fresnel accuracy** against an offline oracle: Bertolazzi–Frego
  `Clothoids`, used only as a test tool per DEC-002, plus high-precision reference
  values.
- **Certified bounds hold:** sample-based checks that the true deviation is at most
  `max_error` on random alignments, including near-zero curvature and very long spirals.
- **Offsets:** lane-edge offsets agree with independent dense sampling; cusp locations
  are found.
- **Pools:** `audit` after random edit sequences and after `collect` (no live entry freed,
  no dead entry reachable); canonical renumbering gives identical serialisation for
  different insertion orders. Covered by litestl `test_attr_pool*` and UberTopo
  `test_geom_store.cc`.
