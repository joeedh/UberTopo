# 07 — Topology API (as implemented)

- **Status:** P2 complete 2026-11-18 (plan P2:
  P2a, then P2b with amendment A1). P3a editing complete 2026-11-18 (§14; plan
  P3). P4a curves (§16) and P4b surfaces
  (§17) complete 2026-11-21.
- **Scope:** the realised API of `geom/`, `ident/` and `topo/`. The design rationale
  stays in [01](01-cell-complex.md), [02](02-coordinates-and-predicates.md) and
  [04](04-identity-versions-journal.md); this file records names, contracts and the
  places where the implementation differs from the design.

## 1. Modules and targets

| Directory | CMake target | Kind | Contents |
|---|---|---|---|
| `source/ubertopo/geom/` | `ubertopo_geom` | header-only | `coord.h` (`Lattice`, `CoordTraits`, concepts, `TileFrame`), `predicates.h` (derived exact predicates), `segment_tri.h` (perturbed segment–triangle crossings, `exit_point`), `cdt/` (canonical exact CDT) |
| `source/ubertopo/ident/` | `ubertopo_ident` | header-only | `id.h` (`PersistentId`, domain tags, derivations), `ref.h` (`Ref`, `Handle`, `ContainerRef`) |
| `source/ubertopo/topo/` | `ubertopo_topo` | static | `types.h`, `schema.h/.cc`, `domain.h`, `complex.h`, `face_skeleton.h`, `face_tess.h` (T(f)), `face_volume.h`, `side_winding.h` (sums over faces), `radial.h`, `builder.h/.cc`, `regions.h/.cc`, `validate.h/.cc`, `validate_geom.cc`, `remap.h`, `freeze.h/.cc`, `io.h/.cc` |
| `source/ubertopo/tests/gen/` | (tests) | header-only | `buildings.h`: generators with ground-truth region labels |

- **Includes.** Include paths start at `source/`: `#include "ubertopo/topo/complex.h"`.
- **Linking tests.** litestl's `platform` is an OBJECT library, so its objects must be
  linked into each executable directly. `ut_test()` does this.

## 2. Coordinates (`geom/coord.h`)

- **`Lattice`** is a strong `int64_t`:
  - it has an `explicit` constructor, `+`, binary `-`, unary `-`, and comparisons;
  - it has no multiplication and no implicit conversions.
- **`CoordTraits<T>`** for `double`, `float` and `Lattice` provides:
  - `Point`, `Point2`;
  - `is_exact` (true only for `Lattice`, whose additions are exact);
  - `to_double`, `from_int`;
  - `orient2d`, `orient3d`, `incircle`, `incircle_sos` (rank tie-break), `compare`;
  - `orient2d_ext`, `orient3d_ext`: `Lattice` with a 30-bit range, for constructed points;
  - construction helpers: `from_int_pow2`, `ext_ok`, `add_exact` (`double` checks
    exactness with TwoSum).
- **Concepts.** The `CoordType` concept requires every member listed above. The `ExactCoord`
  concept also requires `is_exact`.
- **`Point<C>`** is `math::Vec<C, 3>`. litestl's `Vec` zero-fills with `T(0)`, so strong
  scalars work.
- **`TileFrame`:**
  - fields: `origin` (`double3`), `quantum_log2` (the quantum is always a power of two)
    and `frame_id`;
  - `to_lattice` rounds to the nearest quantum, and fails outside ±2²⁶ quanta or on
    non-finite input;
  - `to_local` is exact.

**Difference from design 02.** Design 02 has `Wide` in the traits. It is dropped:
litestl's predicates choose their own accumulator widths.

## 3. Derived predicates (`geom/predicates.h`)

All of these are exact, written once over `CoordType`, and take point spans (never
`topo` types).

| Function | Meaning |
|---|---|
| `drop_axis`, `orient2d_proj` | Projection dropping axis `k`, keeping `((k+1)%3, (k+2)%3)`. The sign equals the sign of the k-th component of `(b−a)×(c−a)`. `orient2d_proj_ext` is the same for constructed points |
| `vol3(a,b,c,d)` | `sign det[b−a, c−a, d−a]`, i.e. `−orient3d`. `vol3_ext` is the same for constructed points |
| `PolyView<C>` | Loops concatenated in `pts`, with offsets `off` |
| `project_axis` | Dominant axis of the approximate Newell normal, or −1 if it is zero |
| `loop_orientation_proj`, `outer_loop_proj`, `face_front_sign` | Exact orientation at the lexicographic-minimum vertex |
| `point_in_poly_proj` | `Outside` / `Inside` / `Boundary` (even-odd) |
| `segments_intersect_proj` | `None` / `Proper` / `Touch` / `Overlap` |
| `HalfPlane`, `radial_class`, `radial_compare` | Exact angular order about an edge axis |
| `interior_point4` | `4·(a+b+2c)/4`, which is exact (fails for `double` off a dyadic grid) |
| `ray_winding(p, tris, scale_log2)` | Signed crossings (see below) |
| `incircle_proj`, `incircle_sos_proj` | Projected `incircle`; the SoS variant breaks cocircular ties by rank (litestl `pred::incircle_sos`) |
| `project_axis_canonical` | `project_axis` with the Newell sum in canonical loop order (independent of loop heads and loop order) |

**`ray_winding`:**
- **Method.** It counts signed crossings along a segment from `p` to a far point
  `p + D·2^L`. `D` comes from a fixed table of 8 generic integer directions.
- **Degeneracies.** Any degenerate contact moves on to the next direction, and the
  number of retries is reported.
- **Lattice budget.** The segment test uses `orient3d<Bits=30>`, litestl's limit for that call, with a `static_assert` and a range check on the far point.
- **Boundary.** If `p` lies on a triangle the result is `Boundary`.
- **Who uses it:** only tests, as an independent oracle. The kernel uses `segment_tri`
  (below), through `SideWinding` (§7.2).

**`segment_tri(p, q, a, b, c)`** (`geom/segment_tri.h`) has no degenerate cases:
- **Perturbation.** `q` stands for `q + (ε, ε², ε³)` with ε infinitely small, and `p` isn't
  moved. Every triangle sees the same perturbed segment, and it meets no edge and no
  vertex. So a segment through an edge crosses the faces around it as one slightly beside
  it would.
- **Result:** `Miss`; `Boundary`, if `p` lies on the closed triangle; or `Cross`, with the
  side the segment ends on, and whether it ends exactly on the triangle (`at_end`).
- **Where a sign is zero,** the first nonzero `orient2d_proj_ext` over the three axes supplies
  the sign. The triangle must not be degenerate.
- **Not symmetric:** reversing a degenerate segment can give other crossings.
- **`exit_point(p, lo, hi, q)`** chooses a q for windings: just outside the box, by the side
  nearest to p.

### 3.1 Canonical CDT (`geom/cdt/`, amendment A1)

`triangulate_poly(PolyView, axis, out)` returns `Ok`, `NotProjectable` or
`HoleOrientation`. On success it outputs the exact constrained Delaunay triangulation of
the polygon in the projection along `axis`. It is `cdt_proj` with a shortcut for triangles
and strictly convex quads, and its results equal `cdt_proj`'s bit for bit. A face's
triangles come from `FaceTess` (§7.1), which calls it.

- **Uniqueness.** Cocircular ties are broken by Simulation of Simplicity with
  lexicographic ranks. The result depends only on the projected points and the loop
  edges, never on insertion order, loop heads or loop order, and it is the same in
  `double` and `Lattice`.
- **Algorithm:**
  - lexicographic incremental Bowyer–Watson with ghost triangles and a 1-D collinear
    start;
  - constraint insertion by Anglada cavity retriangulation, using the same perturbed
    `incircle`;
  - an orientation-rule inside test, which is also the projectability check
    (crossing, touching, nested or outside loops, duplicate projected points).
- **Output:** stored corner indices, in front winding, canonically ordered.
- **Test hook.** `cdt::detail::cdt_proj_ordered` takes vertex and constraint
  insertion orders.
- **Known limits.**
  - Sorted insertion can cost Θ(n²) flips when the points lie on a convex arc. Faces are
    small, and a convex-arc performance test with a time budget guards the worst case.
  - Terrain-scale general location needs a deterministic BRIO order (keyed RNG, then
    lexicographic order within each round). Not built yet.

## 4. Identity (`ident/`)

- **`PersistentId`** is `Hash128`.
- **Domain tags** (`ident::tag`): `GeneratorEmit` (256), `BuilderEdge`, `BuilderLoop`,
  `Region`, `OpDerived`, `TestOnly`, `FaceSide` (262).
- **Derivations:**
  - `derive(tag, fields…)`, where the fields are typed (integers by width and
    signedness, strings, IDs, canonical doubles);
  - `derive_generator`;
  - `edge_id` (unordered);
  - `loop_id`, `face_side_id`;
  - `unbounded_region_id`, `region_id(hint, min side)`, `region_id_from_sides`.
- **Goldens** are pinned in `test_ident.cc`. They are part of the determinism contract.
- **`ElemKind`** is the design's `Domain` enum, renamed so it doesn't clash with
  `topo::Domain`.
- **References:**
  - `Ref<K>`, with an explicit constructor and no cross-kind conversion (compile-fail
    tests);
  - `Handle<K>{index, gen}`;
  - `ContainerRef`, with a 2-bit kind plus a 30-bit index. Zero means none, and
    construction is range-checked.

## 5. Domains and schemas (`topo/schema.h`, `topo/domain.h`)

**Schemas.** Every domain is a compile-time `attr::Schema`. The column names follow
design 01 §2, plus:
- **Shared bookkeeping**, with the same name in every domain:
  - `.id` (`h128`), on Vertex, Edge, Loop, Face and Region;
  - `.gen` (u32);
  - `.live` (bool).
- **`.v.container_hint` and `.e.container_hint`** (`h128`): region hints from the
  builder, which `build_regions()` resolves (P2b).
- **`.fs.hint`** (`h128`): the generator region hint of each face side.
- **`GlobalSchema`** (a group of size 1): `.g.allows_projectable` records the A1
  opt-in.
- **Projected faces** carry `face_flags::ProjAxisMask` (`(axis + 1) << 4`). Use
  `proj_axis(flags)` and `with_proj_axis`. The mark means "not exactly flat", so in a `double` mesh a
  flat face that rounding left a little off has it too (DEC-031). To ask whether a face is bent, call
  `face_is_bent` ("Flat enough" in §8).

**Flags.** Every link column carries the **`Topo`** flag. Design 01's "D" marker means
*recomputable*, not litestl's `Derived` flag: litestl excludes `Derived` columns from
hashes and bytes, so that flag is reserved for freeze caches.

**`Domain<S>`:**
- `alloc` (LIFO reuse);
- `alloc_n` (dense append);
- `free` resets every column **except `.gen`**, then bumps `.gen`;
- `live`, `for_each_live`, `handle`, `resolve`;
- `rebuild_allocator`;
- copying a domain is a snapshot.

**`FaceDomain`** owns the face-side rows (`2f + side`), so faces and sides are only ever
allocated, freed or permuted together.

## 6. Complex (`topo/complex.h`)

- **`ComplexBase`** (non-template) holds the edge, coedge, loop, face, shell and region
  domains, plus `global`, `frame` and `regions_dirty`.
- **Navigation:**
  - `edge_of`, `start_vert`, `end_vert`, `next`/`prev`, `radial_next`/`prev`;
  - `sense`, `side_toward_next`;
  - `face_of`, `first_loop`/`next_loop`, `region`/`shell(f, side)`.
- **Guarded walks.** `for_each_loop`, `for_each_coedge`, `for_each_radial` and
  `for_each_disk_edge` return `false` on a cycle that doesn't close, instead of
  looping.
- **`Complex<C>`** adds the vertex domain (`pos` is the only `Coord`-typed column) and
  the accessors `pos`, `vert_id`, `vert_edge`, `vert_container` and
  `for_each_edge_at`.
- **Versions.** `version()` is the maximum group version, and changes after any
  mutation. `frozen()` and `caches_valid()` compare stored stamps against it.
- **`FrozenCaches`** (built by `freeze` and `read`; not serialised):
  - vertex → edges;
  - shell → face sides;
  - face and region inclusions;
  - copies of the projected faces' `T(f)` (§7.1). Planar faces have none here.

## 7. Radial order (`topo/radial.h`)

- **`FaceFrame{axis, sigma}`**, computed per face.
- **`coedge_half_plane`.** `q` is the first vertex of the coedge's loop after the edge
  that isn't on the edge line. `s` is +1 if `q` is on the interior side.
- **`radial_order(k, e, coedges, half_plane_of, out, tie)`:**
  - takes a per-coedge half-plane provider: the planar rule, or for projected faces the
    third vertex of the coedge's `T(f)` triangle with `s = +1`
    (`projected_third_vertices`);
  - sorts counter-clockwise about `vs[0]→vs[1]`, starting at the coedge whose face has
    the smallest ID;
  - exactly equal angles are tie-broken by face ID and reported.
- **Verification.** The wedge rule and this order are checked against each other by
  invariant W on real models (`test_topo_validate`).

### 7.1 The triangles of a face (`topo/face_tess.h`)

`FaceTess<C>::build(k, f, sk)` makes `T(f)`, the triangulation of a face's refined skeleton
(§17), for planar and projected faces alike (DEC-020). It is the only place that does.

- **Contract.** If `build` is true:
  - the triangles have disjoint interiors and cover exactly the face;
  - none is degenerate, and all wind with the face's front;
  - along an edge they match those of the other faces on it;
  - as a set of point triples they depend only on the points and loops. Corner indices
    and order follow `FacePoints`, so they depend on the loop heads.
- In the remaining case, a loop crosses or touches itself or another loop. The function
  then sets **`build` to false** and returns no triangles. The builder accepts some such planar faces, and
  `validate(Global)` reports them.
- **Axis.** The stored one of a projected face. For a planar face, `project_axis_canonical`,
  or the first other axis if the face is degenerate along that one, which rounding can do
  to slivers.
- **Who calls `triangulate_poly` directly:** only code that asks whether a polygon
  triangulates, namely `classify_face` (before there is a face) and the validator's
  `NotProjectable`. The builder uses `classify_face`'s triangles as `T(f)`, which they are.
- **Copies** are kept by `FrozenCaches` and `FaceGrid` (large faces).
- Do not use `T(f)` as a render mesh, because `T(f)` follows neither curved carriers nor a tolerance.
- **`face_interior_points(tess, fn)`** calls `fn` with exact points strictly inside the
  face, times 4, until it returns true.
- **`point_on_face(k, f, p, sk)`:** is p on the face, boundary included? This is what a face
  container means.
  - For a planar face, `point_on_face` returns true when p lies exactly in the face's plane and not outside the face's loops. The plane is that of
    the stored vertices, or of the skeleton if those are degenerate (`face_plane_points`,
    the choice of `face_planar_rule`). It needs no T(f).
  - A projected face: p is on T(f). If the face is flat enough, p may be off its plane by the
    tolerance ("Flat enough" in §8).
  - In a planar face with curved edges, flattening points can be off the plane, and so can
    T(f). There a `Boundary` of `SideWinding`, which is about T(f), can differ.

### 7.2 Sums over faces (`topo/face_volume.h`, `topo/side_winding.h`)

Neither gives out triangles.

- **`add_face_volume(k, f, sk, tess, vol, box)`** adds the signed volume under a face, and
  its points to a box.
  - Planar faces with straight edges are summed over loop fans, which need no triangulation
    and work for loops that aren't simple.
  - Any other face is summed over T(f). Its points need not be coplanar, so a fan would
    bound another surface, and one that depends on the loop heads.
  - False if a projected face has no T(f).
- **`SideWinding`:** `add` face sides, `finish`, then `winding(p, scale_log2)`.
  - The result is `Ok` with the winding, `Boundary` (p is on a face) or `OutOfRange`.
  - It sums `segment_tri` over T(f) along one short segment, after a flat cull by boxes
    in `float`. Rounding is monotone, so the cull loses nothing.
  - `crossings(p, q, scale_log2)` is the same sum along a given segment. A caller that knows
    which faces the segment meets adds only those, with `add_triangle` for single triangles
    of T(f).
  - A planar face without T(f) is added as its fan. Windings off the fan are right, but
    `Boundary` can then mean a point beside the face.
  - After `finish` it holds only points, is immutable, and may be shared by threads.
    `clear` starts another set and keeps the memory.

### 7.3 Which layer to use

| Question | Use | Not |
|---|---|---|
| Does this polygon triangulate? (There may be no face yet) | `triangulate_poly` (§3.1) | |
| The triangles of a face; a point inside it; is a point on it | `FaceTess`, `face_interior_points`, `point_on_face` (§7.1) | a fan; `triangulate_poly` on a face |
| The signed volume under a face | `add_face_volume` (§7.2) | |
| Is a point inside a shell or region? | `SideWinding` (§7.2) | `ray_winding` |
| Does a given segment cross a triangle? | `segment_tri` (§3) | |
| Which faces does a segment cross, over the whole complex? | `FaceQuery::crossings` (`design/spatial-queries.md`) | a fresh `T(f)` of every face |
| Which region holds a point? | `FaceQuery::locate` (`design/spatial-queries.md`) | `SideWinding` of every region |
| Which faces does a segment cross, in order, and which regions does it pass? | `FaceQuery::ordered_hits`, `spans`, `first_blocking`, `any_blocking` (`design/spatial-queries.md`) | `crossings`, sorted by a t from signs |
| A point on a face, moved just off it to one side | `FaceQuery::offset_to_side` (`design/spatial-queries.md`) | a tolerance along the ray |
| Regions along a segment through several overlapping bodies or instances | `merge_spans` over each one's `spans` (`design/spatial-queries.md`) | one complex holding overlapping bodies |
| Many points or segments at once | the batch overloads of `FaceQuery` (`design/spatial-queries.md`) | a loop of single queries over threads by hand |
| The boundary of a face, as points | `FacePoints` with a `Skeleton` (§17) | stored vertices, if edges can be curved |
| A mesh to draw or to simulate with | not in the kernel (design 05 §3) | T(f) |

- **Why the code does not expose fans.** The triangles of a loop's fan form a signed chain. Its sums are right, because the parts
  outside the face cancel, but its triangles can lie outside the face. So only
  `face_volume.h` and `side_winding.h` make fans, and neither gives them out (DEC-020).
- **Who uses what:**

| | 7.1 | `add_face_volume` | `SideWinding` |
|---|---|---|---|
| `build_regions` | test points | shell volumes | nesting |
| Validator | contacts, radial order at projected faces, face containers | | region containers |
| Builder, editor | radial order at projected faces | | |
| Editor grid, frozen caches | copies of T(f) | | |
| `FaceBvh` (`design/spatial-queries.md`) | T(f) of every face, in blocks | | |

## 8. Builder (`topo/builder.h`)

**API.** `Builder<C>::vertex(id, p, ContainerHint)`, `face(id, loops, front_hint,
back_hint, flags)`, `wire(id, a, b, ContainerHint)`, then
`build(out, report, policy)`.

The builder's **output** depends only on which items the caller emitted, treated as a *set*:
- **Coordinate range.** The exact predicates take 0 and sizes from 2^-150 to 2^200 (about 1.6e60).
  The builder and the editor keep every position they store within that (`geom::to_input`), in
  Release builds too:
  - A NaN, an infinity or a larger size is refused: `BuildCode::BadCoordinate` from `build()`,
    `EditCode::BadCoordinate` from an edit.
  - A smaller size that isn't 0 is stored as 0. Rounding in a rotation can leave such a value where
    0 was meant, so refusing it would fail harmless edits.
  - Positions that are computed (an extrude's offset, `split_edge_at`) are checked after the
    computation. `extrude` checks them before it changes anything.
  - `float` takes every finite value. The lattice's limit is 2^26 quanta.
  - `read` checks every live vertex, in every format and with `validate` off too, after the hash. It
    refuses a stream with a position out of range. A coordinate that is too small is read as 0, which
    changes the content hash.
  - Not covered: a complex's frame origin, and points given to queries.
- **Welding.** Vertices weld by ID. `weld_equal_positions` also welds bitwise-equal
  positions, keeping the smaller ID.
- **Ordering.** Every domain is dense and in sorted-key order:
  - vertices by ID;
  - edges by vertex pair, with `vs[0]` the smaller ID;
  - faces by ID;
  - loops by (face, ordinal);
  - coedges by (face, loop, position).
- **Cycles.** Disk cycles are in edge-index order.

**Errors and warnings.** Any error makes the whole build fail, and `BuildCode` lists the
error codes. The builder emits a single kind of warning, `RadialTie`.

**Flat enough** (`topo/flat_enough.h`, DEC-031; only `double`):
- **The rule.** A face is flat if all its corners, those of its holes included, are within a tolerance of
  one plane. The tolerance is the larger of
  - a millionth of the narrow side (area divided by length), at most 0.000025 units, and
  - 16 rounding steps of the largest coordinate.
- **Corners added on an edge** must not change the answer: neither the plane, nor the distance from it, nor the
  narrow side may depend on how many corners an edge has.
- Meshes with **`float` and `Lattice`** coordinates use no flatness tolerance. The builder counts a face in such a mesh as flat only if the face is exactly flat.
- **What the builder does.** The builder accepts a face that passes the flatness tolerance without being
  exactly flat, and the caller does not need to set `allow_projectable_faces` for such a face. It gets `ProjAxis` and is triangulated like a projected face.
- **Asking.** Call `face_is_bent(k, f, sk)` to find out whether a face is bent, and do not infer the answer from other functions. The result of
  `face_proj_axis` only describes how the code makes T(f). The function `face_flatness` returns the plane, the tolerance and how far the face is off it.

**Projectable faces** (amendment A1; `BuildPolicy::allow_projectable_faces`, off by
default):
- **Acceptance.** A non-planar face is accepted if `cdt_proj` succeeds. The dominant
  canonical Newell axis is tried first, then the other two axes in index order.
- **Output.** The builder sets `ProjAxis` on the face and `.g.allows_projectable` on
  the complex, and counts the face in `BuildReport::projected_faces`.
- **Codes:** `NotProjectable`, `ReservedFaceFlags` (the client set the bits) and
  `WireOnProjectedFace`.

**Containers.** `ContainerHint`:
- face hints are resolved immediately;
- region hints are stored in `*.container_hint` until regions exist.

**Determinism.** Parallel phases use fixed chunks and write into buffers. Columns are
then filled with page-parallel `parallel_write`. The output is identical at 1, 2, 4
and 12 bands.

## 9. Validator (`topo/validate.h`, `validate_geom.cc`)

**API.** `validate(complex, level)` returns a `ValidationReport`: issues of
`{ValidateCode, ElemKind, index}`, capped at 256, with a running total. A layer runs only
if the previous ones are clean.

| Level | Checks |
|---|---|
| `Combinatorial` | Dead references; edge endpoints; coedge links, chain and start vertex; loops; loopless faces; a face using an edge twice; radial and disk cycles; containers; duplicate IDs; **Euler–Poincaré per vertex** (`VertexLink`); when regions are current, invariant W, shell partition, shell/region consistency and the unbounded region |
| `Embedding` | Exact planarity of unflagged faces; projected-face flag, axis, projectability, and the opt-in for faces that are not flat enough; hole winding; radial order re-derived from geometry; container geometry: in its region (`SideWinding` about the region's sides; a point on a face isn't inside) or on its face (`point_on_face`) |
| `Global` | Loop simplicity and holes inside; exact face–face contact for the pairs whose bounding boxes meet, found by box trees (contact allowed only at shared vertices and along shared edges, or between sheets that both have the mark `MayCross`); `build_regions()` on a copy matches the stored regions |

**Faces that may cross** (DEC-032, `topo/may_cross.h`, [01 §6.1](01-cell-complex.md#61-sheets-that-cross-each-other)):
- **`may_cross(k, f)`** applies the rule to one face. The function returns true if the face has `face_flags::MayCross`, and both of its sides are in the same region,
  or it is newer than the regions. A pair is left out if it holds for both. Such
  faces have a search tree of their own, which none of them asks, so permitted pairs aren't even found. The grid, which
  small edits use, finds them and drops them before the exact test.
- **`CrossingRule::Never`**, a parameter of `validate`, `validate_global` and `validate_global_grid`, turns the permission
  off. Use it where the code after it needs a mesh in which nothing crosses. The Booleans, bodies and joins do.
- While the regions are out of date, **the answer is provisional.** Rebuild the regions first to get a final answer.
- **`ValidationIssue::crossing`** says of a `FaceIntersection` whether both faces bound nothing, which of them has the mark, and
  whether `rebuild_regions` found it (`now_solid`). It is written down because the faces of a refused edit may be gone.
  `crossed_faces(k, report)` (`topo/edit/report_element.h`) gives the keys of the two faces with it.
- **`AllowedCrossings`**, a parameter of `validate` and `validate_global`, collects the pairs that cross with permission, up
  to a limit. It needs a search of its own, which ends when the list is full. Pass it only if the pairs are wanted.
- **`first_crossings(k, out)`** (`topo/first_crossings.h`) looks for the first few pairs that cross in a new mesh from
  arrays. The search has a budget and may stop early, and the result then reports that the search skipped some pairs. It is for the warning of
  `ubertopo.complex.make` and doesn't replace `validate`.
- **`joined_faces(k)`** (`topo/query/joined_faces.h`) says which faces are joined to each other over shared edges.

**Vertex link (Euler–Poincaré).** At each vertex, the radial orders define a rotation
system on the link graph:
- The code builds a graph and creates a **node** in the graph for each face edge at the vertex.
- **Arcs** are the face corners there.
- **The check.** The number of sectors (orbits of the wedge relation on corner sides)
  must equal *corners − nodes + 2 × link components*, the count for a planar embedding
  of each component.
- **What it catches.** It needs no ground truth, and it catches radial orders that no
  planar link admits, such as a reversed three-face cycle.

**Container geometry** (`ContainerGeometry`):
- **Region containers** are tested region by region. Each region's sides are gathered once,
  so a check costs one cull over the boundary's triangles per point.
- **Region 0, with a grid** (§15): only the faces along one short segment to the nearest
  side of the grid's bounds (`vdetail::Region0Winding`).
- **Edges:** both ends are in the container. What lies between is `WireCrossesFace`'s.
- **Skipped** while regions are dirty; barriers check it then.

## 10. Regions (`topo/regions.h`)

`build_regions(k, report)` is all-or-nothing. On success it writes `.f.region`,
`.f.shell`, the face-side chains, the shells and regions, and the resolved containers,
and it clears `regions_dirty`. The engine is `RegionBuilder` in `topo/regions/`. Face,
side and container columns are compared first, so a rebuild that changes nothing leaves
their pages and versions alone.

1. **Shells.** Union-find over wedges. A sheet boundary (a radial cycle of one coedge)
   joins both sides of its face with no special case. Shells are indexed by their
   minimal face-side ID.
2. **Shell kind and volume.**
   - **Sheet shells** hold both sides of every face they touch.
   - **Other shells** get an exact signed volume (`Int128`) in `Lattice`, or a filtered
     sum with an error bound in `double`. Normals point away from the side's region.
     `V > 0` is an outer shell, `V < 0` a cavity shell, and an uncertified value is a
     `DegenerateShell` error.
3. **Nesting.**
   - Cavity and sheet shells join the region of the innermost outer shell that
     contains them, the one with the smallest volume.
   - Sharing a face on opposite sides means "not inside".
   - Otherwise the candidate's winding (`SideWinding`, §7.2) about a test point decides.
     The code first looks for a vertex that does not belong to the candidate and uses it
     as the test point. If no such vertex exists, the code takes a point inside a
     face (`face_interior_points`). Faces without T(f) are skipped there, so a shell can
     have no test point (`NoTestPoint`).
   - The candidate's fins, the faces with both sides in it, are left out: their sides cancel. So a sheet that touches a
     fin is placed like any other (plan 2026-12-28-crossing-sheets, stage 1).
   - A test point on any other face of the candidate is `TouchingShell`. `NestingDegenerate` means
     that a test left the coordinates' range.
   - Only the outer shells that are candidates are triangulated, each once.
4. **IDs.**
   - Region 0 is `unbounded_region_id()`.
   - A hinted region gets `region_id(hint, min side ID)`; an unhinted one gets
     `region_id_from_sides`.
   - Warnings: `HintConflict` (the majority hint wins) and `DuplicateHint`.
5. **Other output:**
   - non-`Topo` region columns are carried over by persistent ID (CopyFirst);
   - region container hints are resolved;
   - errors: `UnresolvedContainerHint`, `AmbiguousContainerHint`, `TouchingShell`,
     `NestingDegenerate`, `NoTestPoint`.

**Precondition.** The complex passes the combinatorial validator.
**Measured (BVH plan W4a, W4b, 2026-11-24/25):**
- `build_regions`, hall (21 600 faces, 2000 cavity shells): 417–447 ms before, 18–20 ms after.
  City (1.1·10⁵ faces) 41 → 41–48 ms; terrain 56 → 27–33 ms, as convex quads skip the CDT.
- Container checks, 10⁴ sensors outdoors with a grid: 1 229 → 234 ms. 100 outdoors: 1 043 → 30 ms
  without a grid, 11 → 0.6 ms with one.

**Behaviour:** nesting and container checks sum over T(f) (§7.2), not over loop fans. A fan of
a hole or a notch covers it, which gave false `TouchingShell` errors and sheets in the wrong
region. Where the old build succeeded, a shell can move to another region, and a shell with no
triangulated face gets `NoTestPoint`.

**Limits:** test points depend on vertex order (IDs are hashed), so contact between two shells
is found only when the test point lies on it, as before. Pointer: `docs/debugging.md`,
"`TouchingShell` although the shells don't touch".

## 11. Freeze, thaw, serialisation, hashes

**`freeze(k)`** returns `Ok`, `AlreadyFrozen` (a no-op) or `RegionsDirty`.

- **Order:**
  - vertices, edges and faces are renumbered by the Morton code of their position,
    edge midpoint or corner centroid, in lattice quanta quantised to 21 bits per axis
    over the tile frame's fixed extent, ties by persistent ID;
  - loops follow faces, coedges are contiguous per loop, and face sides follow faces;
  - shells and regions keep `build_regions()`'s order.
- **Remap.** Every index column is remapped through `topo/remap.h`. Each schema column
  has a `RemapRule`, and `schema_covered<S>` is checked by `static_assert`
  (compile-fail test).
- **Generations.** An element that moves gets `max(own gen, slot's old gen) + 1`;
  unmoved elements keep their generation and handles.
- **Caches** are rebuilt.

**`thaw(k)`** returns a copy without caches.

**`write` / `read`:**
- **Stream:** magic `UTCX`, format 1, coordinate key, tile frame, the `regions_dirty`
  and frozen flags, then the groups (vertices, edges, coedges, loops, faces, face
  sides, shells, regions, global), then the trailing `content_hash`.
- **`read`** checks layouts and the hash, rebuilds the allocators and caches, and
  replaces the target only on success.

**Hashes:**
- `content_hash` covers everything serialised.
- `topology_hash` leaves out vertex positions, the coordinate key and the frame's
  geometry. It is equal across `double` and `Lattice` for the same model, and is
  pinned in `test_topo_determinism`.

## 12. Test generators (`tests/gen/buildings.h`)

**Families:**
- room grids, with thin or thick walls and glazed or open windows;
- courtyard;
- pillar room;
- sealed cavity;
- room > pillar > void;
- fence;
- sensor and wire;
- sloped, projected roof;
- random city.

**Ground truth.** Every face side carries its ground-truth region label as its hint,
and the tests require the computed partition to equal the labelling exactly.

**Construction:**
- vertices are keyed by grid position, and shared walls are emitted once;
- coordinates are integers: `Lattice` uses them directly, and `double` uses them times
  2^-8, with a tile frame quantum of 2^-8.

## 13. Pool owner contract (for P4)

P1b (DEC-015) delivered litestl's value pools. When P4 adds a `GeometryStore` to
`Complex`, the complex must follow this contract, which `test_smoke_pools` exercises:

**Holding the store and refs:**
- **Store by value.** `Complex` holds a `PoolStore` by value. Kinds are registered in
  the constructor in a fixed order, and new kinds are appended. Copy and move stay
  defaulted, because nothing points into the store.
- **Ref columns** are `AttrDef<..., attr::Column<attr::PoolRef>>` schema entries, for
  example `.e.curve`, `.c.pcurve` and `.f.surface`. A custom column holding refs must
  override the six `ColumnBase` ref hooks.

**Roots and collection:**
- **Roots.** All domain groups go in schema order, plus the journal and any weak cache
  maps (`RefRoot`, with `prune`). `Roots::accept` enforces kinds per column, for
  example curve kinds only on `.e.curve`.
- **Collect points** must be deterministic: the end of a primitive or a batch, a
  threshold on `taken_since_collect()`, and before freeze, canonicalisation or write.
  Never hold a `PoolRef` outside a root across a collect.
- **Approximation caches** live in Derived columns, in entries that reference their
  source through an inner ref, or in a pruned weak map. An external memo keyed by
  `PoolRef` must check `PoolStore::version()`.

**Freeze and I/O:**
- **Freeze** canonicalises the store after the permutes, as design 04 §8.4 requires.
- **Write and hashes.** `write` canonicalises a copy and then writes the store before
  the groups. `content_hash` includes the canonical store hash, because a group hash
  alone hashes slot numbers.
- **Read** is strict: a fresh complex, then `store.read`, the group reads,
  `audit(require_reachable)`, and a `canonicalize` that must report no change; then
  move-assign. Once pools join the complex, its stream gets a new format version.

**Other owners and projected faces:**
- **Merging or importing from another complex** goes through `import` and
  `import_rows`, never through raw ref copies.
- **Projected faces** (DEC-014) whose triangulation becomes a pool entry follow the same
  rules. Their edit rules are P3's.

## 14. Editing (`topo/edit/`, P3a)

**The editor.** `Editor<C>(complex, journal = nullptr, rules = nullptr, options)` is
the only writer of a complex during editing.
- **Transactions:**
  - `begin(label)` / `commit()` / `rollback()` group primitives into one undo unit.
    Nested `begin` is a savepoint.
  - Every primitive is its own savepoint, so a failure rolls back exactly that
    primitive.
  - A failed or rolled-back edit leaves a **bit-identical content hash**.
- **Results.** Primitives return an `EditCode`. `report()` gives the element
  concerned, a detail string and, for `Invalid`, the validator's report.
- **Validation modes** (`EditorOptions::validate`):
  - `Full`: `validate(k, Global)` after every primitive;
  - `Local`: `validate_local` over the touched elements and their one-ring (P3b, §15);
  - `OnCommit` (P3b): `validate_local` once, at the outermost commit, over everything
    the transaction touched;
  - `None`.
- **Frozen complexes are refused.** Columns may not be added or removed inside a
  transaction.

**Primitives** (one that stores a position refuses a coordinate out of range with `BadCoordinate`; §8, "Coordinate range"):

| Primitive | Notes |
|---|---|
| `make_vertex(p, id)` / `kill_vertex(v)` | Kill needs an isolated vertex |
| `make_edge(a, b, id = edge_id)` / `kill_edge(e)` | A wire. Runs from the smaller vertex ID; kill needs a wire |
| `set_position(v, p)` | Flat faces must stay flat enough. Projected faces that become planar drop their axis. Every edge of every face at `v` is re-sorted; regions go dirty |
| `embed_vertex` / `embed_edge(x, EmbedTarget)` | Face, region (writes the region's hint; needs current regions) or none |
| `split_edge(e, p)` / `join_edge(v)` | `p` strictly inside `e`, exactly. Halves get `derive(OpDerived, e.id, "split_edge", r)`; the vertex gets `"split_edge.v"`. The join survivor is the smaller ID |
| `split_edges(cuts)` | Many edges at fractions of their length, in one step (§15.3) |
| `make_face(loops, id, flags, hints)` / `kill_face(f)` | Over existing edges, with no embedded vertices or wires. Classified like the builder (`face_geom.h`). Coedges are inserted by re-sorting radial cycles; a tie fails. Kill refuses faces with inclusions or the last carrier of a used hint |
| `split_face(f, a, b)` / `join_faces(e)` | A chord between non-adjacent vertices of the outer loop. The child holding the chord coedge `a → b` keeps `f`'s slot. Children get `derive(OpDerived, f.id, "split_face", 0 or 1)`. Holes and inclusions follow by exact point tests. A join needs two faces in one plane (within the tolerance, in a `double` mesh) sharing only `e`, with consistent fronts and equal flags and hints |
| `flip_face(f)` | Reverses loops, swaps side rows and hints, toggles `Reversed`; regions go dirty |
| `set_side_hint(f, side, h)` | Regions go dirty; refuses removing the last carrier of a used hint |
| `set_attr(group, row, column, bytes)` | Journaled write of a non-`Topo` column (not `pos`) |
| `set_may_cross(faces, on)` | Sets or takes away the mark `MayCross` (§9), for the whole list or none. Setting it is never refused, also on a face that bounds a solid, where it does nothing. Taking it away is refused while a face crosses another. Splits, bands, triangles and holes keep the mark, a join needs it on both faces or on neither, and the sides of `ops::extrude` take it from the face they stand on |
| `rebuild_regions()` | A barrier: `build_regions`, then validation; it snapshots the complex for undo. Marked faces that bounded nothing before and bound a solid now are checked for crossings, in every mode but `None`. If they cross, the refusal's detail says so and its report has both faces. `Full` mode validates to Embedding. `Local` and `OnCommit` run `validate_regions` (the combinatorial checks that read regions: containers, region IDs, shells, regions, invariant W) and `ContainerGeometry` on region-contained elements, the one geometric check that reads regions (plan 2026-11-22). Earlier commits validated the topology and geometry the barrier leaves unchanged. An editor never validates the complex it is given: validate a built or loaded complex before editing it in `Local` or `OnCommit` |

**Regions are derived.** Only `rebuild_regions` writes region and shell columns.
- Face edits (make, kill, split, join, flip, hints) set `regions_dirty`.
- Wire, vertex and planar `split_edge` / `join_edge` edits keep regions.

**Journal.** A `Journal<C>` holds the applied and undone transactions.
- **Undo** is physical: the row captures, then allocator events in reverse, then group
  sizes.
- **Redo** re-executes the recorded ops.
- **Lineage** is queried with `forward(id)` / `backward(id)`.
- **Truncation.** A write outside the editor truncates the journal at the next
  `begin`.
- **Pool roots.** `JournalRoots<C>` registers captured bytes, barrier snapshots and
  `SetAttr` payloads as a `PoolStore` root.

**Propagation.** Per-event policies come from `propagate.h`; overrides come from
`PropagationRules` (`conserved(group, name)` = split by measure, sum on merge).
- `pos` is never mixed.
- Temp and Derived columns reset.
- Corners (coedge columns) follow loop changes.

**Allocation.** `Domain::alloc` takes the **lowest free slot** (a min-heap). The
allocation sequence therefore depends only on `.live`, both in memory and after
`read` / `permute`.

**Not in P3a:**
- `add_hole`, `imprint`, `merge_vertices` (§15), `connect_loops` (§15.1);
- compaction and the generation floor;
- incremental regions;
- wire–face crossing checks (a gap the P2 validator has too).

## 15. Editing additions (P3b)

Plan [2026-11-18-p3b-editing.md](../../plans/2026-11-18-p3b-editing.md); DEC-017.

**Generation floor** (`topo/domain.h`):
- Each domain keeps `gen_floor()`. `permute` raises it over the indices it drops, and
  appended slots start at it, so a handle into a dropped slot never resolves again.
- `replace_generations(old, same)` (region rebuilds) keeps the generations of rows
  that are unchanged: shells with the same first side, regions with the same ID.
- UTCX format 2 serialises the seven floors after the header flags. Format 1 still
  reads, with floors 0. Floors enter `content_hash` only when one is non-zero.
- Journaled history is not covered: rollback and undo restore generations exactly.

**Barriers.** `compact()` (`topo/compact.h`) and `rebuild_regions()` are snapshot
transactions of their own. Both are refused inside a transaction (`OpenTransaction`)
and both are redone by running them again.

**Regions** (`topo/regions.cc`):
- **Region IDs.** A hinted region whose winning hint no other region wins gets
  `region_id_from_hint(h)`. Regions that share a winner keep `region_id(h, min side)`.
- The code resolves **container hints** in this order:
  1. the unique region that wins the hint;
  2. if several regions win it: `AmbiguousContainerHint`;
  3. if none does: the unique minority carrier other than region 0, else ambiguous or
     unresolved.

**Primitives:**
- `imprint(f, chain)`: the chain is a path of wires embedded in `f`, given in order.
  - An open path between two outer-loop vertices splits `f`, with the same IDs and
    slot rule as `split_face`, which is now its one-edge case.
  - A closed cycle becomes a hole of `f`, filled by a new face
    `derive(f, "imprint.island", min chain edge ID)`.
  - Inclusions inside the cycle move to the new face.
- `unimprint(e)` walks the maximal two-face chain through `e` and merges the two faces.
  The chain becomes wires embedded in the survivor (the smaller face ID).
- `add_hole(f, cycle)` and `remove_hole(f, loop)`. A removed hole's edges and vertices
  become inclusions of `f`.
- `weld(pairs)`:
  - each pair of coincident vertices merges into the smaller ID;
  - edges that become parallel fuse into the smaller edge ID, with coedge senses
    recomputed and the radial cycle re-sorted;
  - a merged vertex's container is none if it is a face vertex, else the face
    container, else the region container (conflicts are refused).
- `make_edge(a, b, id, &e, in)` can create the wire already embedded. A wire lying in a
  face must be made that way, or the validator reports `WireCrossesFace`.
- `connect_loops(f, path)` and `disconnect_loops(e)`: §15.1.
- New codes: `ChainNotSimple`, `NotEmbedded`, `HoleInside` (OI-P3b-1: cycles around
  existing holes are refused), `EdgeShared`, `Coincident`.

**Derived editor state** (`edit/editor_index.h`, `edit/editor_grid.h`,
`edit/editor_bvh.h`, `edit/editor_region_hints.h`):
- **What is kept:** the ID, hint and face-inclusion index, a face-box grid
  (`topo/face_grid.h`), the face BVH (`topo/face_bvh.h`, handed out by `face_bvh()`;
  `design/spatial-queries.md` §2.3), and a cache of regions' winning hints. Nothing but
  that cache depends on region indices.
- **How:** the index, the grid and the face BVH are maintained by dirty rows. `touch`,
  `alloc` and `restore` mark rows; a flush re-reads them from the current state. The grid
  and the BVH share the mapping from rows to faces (`edit/rows_to_faces.h`).
- **Barriers and outside writes:**
  - `compact` and its undo rebuild all three eagerly, since they renumber rows.
  - `rebuild_regions` and its undo re-key only hinted elements whose container was or
    becomes a face (`EditIndex::refresh_containers`), and leave the grid and the BVH,
    which hold geometry only. A failed `rebuild_regions` rolls back before touching any.
  - A write outside the editor invalidates all three, and they are rebuilt on next use, also when it
    came while a transaction was open. The index has its own version stamp, since a lookup rebuilds it alone.
- **Winning hints** are rebuilt, in O(F), by the first embed into a region after
  `.fs.hint` or `.f.region` changed (the cache remembers their version stamps). On 1.1·10⁵ faces that first embed costs 11–16 ms; the barrier itself does not touch the votes.
- **Grid cells** come in levels: the side at level 0 is the smallest power of two at least
  the median face-box extent, and doubles with each level.
  - It is chosen when the grid is built, and again once the faces updated since then come to at least half
    of those there were then (64 at the least). The grid is built again only if the size is another one.
  - The number, order and content of the issues that a check reports don't depend on it.
- **Large faces** spanning more than 64 cells of level 0 are entered by the boxes of their
  T(f) triangles, each at the finest level where it spans at most 64. So the grid's memory
  doesn't depend on how large a face is (plan `plans/2026-12-23-face-grid-levels.md`).
- **Wires** are entered along their segments, at a level that cuts none into more than 64 pieces.
- **Queries** report entries as far away as a cell of their level. Callers test the boxes.

**Filtered validation:**
- **Combinatorial** (`validate_local.cc`): the listed rows and their one-ring. The
  scope is listed in the file header. IDs go through the index (`IdOracle`).
- **Embedding:** iterates the filter lists. Region containment costs the region's
  boundary, once per region, except region 0, which uses one segment through the grid per
  point. It ends just outside the grid's bounds, on the nearest side. The grid's records
  give the triangles of large faces; T(f) is made for the others met, and kept for those
  with curved edges.
- **Global** (`validate_grid.cc`): contact tests against neighbours only, with
  sparse per-call storage. A pair of triangles gets a cheap exact test first, and the
  full one if that leaves it open (`triangle_pair.h`).
  - The neighbours come from the grid. If at least half of the mesh's triangles are searched
    for, they come from a tree over all triangles' boxes (`triangle_tree.h`), which is built for
    this one check and dropped. The reports are the same (plan
    `plans/2026-12-28-faster-set-positions/stage-3-tree.md`).
  - Faces that may cross are in a second tree. If only such faces are searched for, much smaller
    parts get the trees too (`plans/2026-12-28-crossing-sheets/stage-4-speed.md`).
- **The oracle:** `validate(k, Global)` stays unfiltered.

**Redo** never validates. `EditorOptions::verify_redo` (on by default in debug builds)
compares the content hash stored at commit and fails with `JournalStale` on a
mismatch.

### 15.1 Cuts through holes

Plan 2026-11-24-connect-loops.md; DEC-021.

- **`connect_loops(f, path)`** splits `f` along chords that run through its holes.
  - **The path:** a vertex of the outer loop, then two vertices of each hole the cut meets
    (where it enters and where it leaves), then another vertex of the outer loop.
  - **The result:** one chord per gap. Each cut hole's loop is shared out between the two
    children's outer loops, and its row is freed. Other holes and inclusions go to the
    child that contains them.
  - **IDs and slots:** `derive(f, "connect_loops", 0 | 1)`. The child with the chord
    coedges in the path's direction keeps `f`'s slot.
  - **Refusals:** `BadArgument`, `SurfacedFace`, `NotInLoop`, `NotOuterLoop` (an end on a
    hole, or a middle on the outer loop), `ChainNotSimple` (a hole entered and left at one
    vertex, or on two holes, or cut twice), `EdgeExists`, `HoleOnChord`,
    `InclusionOnChord`, `DegenerateLoop`. Crossing chords are `Invalid`.
- **`disconnect_loops(e)`** joins two faces that share m >= 2 separate edges, from any of
  those edges, and removes them.
  - The two loops become m: the new outer loop first, then the holes.
  - The cycle count must be m, else `NotJoinable`: the union is not planar. Gluing two disks along m segments gives m − 2g cycles, and g > 0 only for overlapping projected faces.
  - It also joins a strip across a hole to the face around it.
  - Refused with `NotJoinable`: shared edges that meet (`unimprint`'s case), one shared
    edge (`join_faces`' case), a third face on a shared edge, a shared vertex elsewhere,
    or a union that isn't planar.
  - Not an exact inverse: IDs differ. Undo is exact.
- **Both are in `edit/editor_impl_connect.h`.** The cut itself is
  `split_core` (`edit/editor_impl_split.h`), shared with `split_face` and `imprint`.

### 15.2 Splitting faces into triangles

Plan [2026-12-27-bent-faces.md](../../plans/2026-12-27-bent-faces.md), stage 2. The command is `ubertopo.complex.triangulate`.

- **`ops::triangulate(ed, faces, out)`** (`ops/triangulate.h`) cuts faces into triangles with `split_face` and `connect_loops`, all or nothing.
  - **A flat face,** also one that is flat except for rounding, gets the constrained Delaunay triangulation of its corners with space stretched by 5 % along a fixed direction (`ops/diagonals.h`).
    So parallel faces of the same shape get the same diagonals.
  - **A bent face** is cut along the triangles of its T(f), so its shape stays.
  - **The order of the cuts** (`ops/face_cutter.h`, `ops/cut_search.h`) decides the triangles' ids, which files keep, so it must not change.
- **`ops::set_positions_split`** splits only the faces that a move would bend, and then moves the corners. Listed corners that stay where they are, to the last bit, are left out, as in `Editor::set_positions`. `ubertopo.complex.setPositions` calls it when `split` is set. When no face would be bent and every vertex is at its position already, to the last bit, it writes nothing, and the command adds no undo step.
- **`Editor::surface_kept(faces)`** tells an `OnCommit` validation that cutting didn't move these faces' surface, so it needn't look for what they cross. It counts only if the transaction has done nothing
  but cut faces. It must not be used for faces that are flat except for rounding, because their surface moves a little.
- **`EditorOptions::flat_at_commit`** lets a piece of a face be out of flat until the commit, for an operator that goes on cutting until only triangles are left.
- **`EditorOptions::cycles_at_commit`** is for an operator that cuts faces many times (plan [2026-12-27-turned-cuts.md](../../plans/2026-12-27-turned-cuts.md)).
  - `split_face` and `connect_loops` then don't sort the radial cycles round the pieces of a face that is flat except for rounding. Until they are sorted, an edge has the right coedges, but maybe not in order.
  - `Editor::sort_cycles()` sorts them once. Any other primitive and every commit of a transaction do it too, and can then be refused with `RadialTie` for an earlier cut.
  - `ops::triangulate` and `ops::cut_bands` use it through `cut_sorting_once` (`ops/op_support.h`). If the sorting fails, they run again and sort after each cut, so that the refusal names the right face.
  - Redo sorts when the first run did.

### 15.3 Cutting faces into bands

Plan [2026-12-27-mesh-bands.md](../../plans/2026-12-27-mesh-bands.md), stage 2, with its [outcome](../../plans/2026-12-27-mesh-bands/outcome-stage-2.md). The command is `ubertopo.complex.cutBands`.

- **`ops::cut_bands(ed, faces, cuts, out)`** (`ops/bands.h`) divides every face that one of the parallel cuts crosses, all or nothing. `BandCuts` has the direction with a number of bands or a list of places, at most 1,000.
  - **First all edges** get their corners, in one `split_edges`. Then the faces are divided with `split_face` and `connect_loops`, all of them once before any of them twice.
  - The code identifies **corners on a cut** by their level, a whole number, and does not compare coordinates again.
  - **`PathFinder`** (`ops/bands_find.h`) finds the next cut through one face, through its holes too. It needs only points, keys and levels, no editor.
  - **Refused:** bent faces, curved edges and surfaces, points and wires on a cut, and slanted directions in `float` and quantized meshes.
- **`Editor::split_edges(cuts)`** (`edit/editor_impl_fractions.h`) splits many edges at fractions of their length, as one primitive with its own journal entry.
  - Points and values come from the ends of the whole edge. For a cut square to an axis the caller gives the exact coordinate too.
  - All faces round the edges are checked for flatness before any edge is sorted. Otherwise a face that still counts as exactly flat can seem to lie on its neighbor (`RadialTie`).
  - The keys come from the edge's key and the fraction. One that is taken gets a number added until it is free. The journal keeps the keys for redo.

### 15.4 Chamfers

Plan [2026-12-30-chamfers.md](../../plans/2026-12-30-chamfers.md). The commands are `ubertopo.complex.chamfer` and the query `ubertopo.complex.chamferCorners`, with [a guide for tools](../chamfer-commands.md).

- **`ops::chamfer(ed, input, out)`** (`ops/chamfer/chamfer.h`) replaces straight edges between flat faces by chamfers, all or nothing. It commits a transaction of its own, because it tries again with other corners if the validation at the commit fails. So it must not be called inside another transaction.
- **`ops::chamfer_corners(ed, input, out)`** (`ops/chamfer/chamfer_corners.h`) plans the same without editing, and lists the shapes that each corner can have.
- **The command** then rebuilds the regions and calls `uv::keep_islands()`, so that UV islands stay apart. It takes over all transactions as one undo step.

## 16. Curves and the geometry store (P4a)

Plan 2026-11-18-p4a-curves.md; DEC-018.

**The store** (`topo/complex.h`, `topo/geom_store.h`):
- `ComplexBase::geom` is an `attr::PoolStore` with the curve kinds registered in plan
  order (`curves::register_pools`).
- `GeomRoots` / `GeomMutRoots` give the store its roots: the domain groups in stream
  order, plus extra roots such as `JournalRoots` and `ApproxCache`.
- The accept rule (`accept_geom_ref`):
  - `.e.curve` takes `alignment3`, `catenary3`, `polyline3` and 3D `bspline`;
  - `.c.pcurve` and `.f.surface` take nothing yet;
  - an `offset2` names a `cesaro2`, and an `alignment3` names a `cesaro2` or an
    `offset2`.
- `frozen()` also requires the store's version to be the one freeze left. Interning a
  new entry thaws.

**Columns:**
- `.e.curve` (`PoolRef`);
- `.e.range` (`double2`, (0, 0) for a straight edge);
- `.e.geom_flags` (must be 0 in P4a);
- `.g.curve_tol` (default 2⁻³⁰ frame units).

All four are Topo.

**Hashes and I/O** (`topo/io.cc`, `topo/io_legacy.cc`):
- Both hashes map refs through `PoolStore::canonical_map`. `content_hash` adds the
  store's reachable entries in canonical order.
- **UTCX format 3:** header, floors, canonical store, groups, trailing hash. `write`
  works on a canonicalised copy.
- **`read`:** audit with `require_reachable`, then canonicalize (which must report no
  change), then the hash check.
- **Formats 1 and 2** read through the legacy schemas. Their geometry refs must all be
  NONE, and `AttrGroup::migrate_from` moves the rest into a fresh complex.
- `freeze` audits the store first (`FreezeResult::GeometryInvalid`) and canonicalises it
  after the permutes.

**Carriers** (`topo/curve_geom.h`):
- **`edge_carrier(store, ref, t0, t1)`** checks:
  - the kind;
  - the range: inside the domain, distinct ends, no offset fold.
- **`on_carrier`** applies the endpoint rule: |c(t) − p| ≤ eval_error +
  √3·rounding_C(p) + curve_tol, with an allowance for the distance computation.
- **`round_point`** is round_C, the rounding from frame-local doubles to a stored point.

**Editor** (`edit/editor_impl_curves.h`):
- **`intern_curve(kind, def, &ref)`** validates the definition through the kind's
  write/read round trip. Its inner refs must be live and accepted, and its evaluator
  must build. It is not journaled.
- **`set_edge_curve(e, ref, t0, t1)`:** NONE clears the carrier, with range (0, 0). The
  endpoint rule is checked by validation.
- **`split_edge_at(e, t)`:**
  - the new vertex goes at round_C(c(t)), and the ranges split at t;
  - incident flat faces must stay flat enough;
  - regions become dirty.

  `split_edge` refuses curved edges (`CurvedEdge`).
- **`join_edge`** joins curved edges on one carrier whose ranges meet bit for bit at the
  vertex and run on. Their propagation weights are parameter lengths.
- **`weld`** fuses only straight edges, or the same carrier between the same vertices.
- **`collect_geometry(extra)`** is refused inside a transaction. Barriers collect after
  they commit. Barrier undo keeps the live store.

**Validation** (`validate_curves.cc`, at the start of the embedding layer):
- `CurveKind`;
- `CurveRange`;
- `CurveEndpoint`;
- `GeometryUnsupported` (pcurves, surfaces, non-zero `.e.geom_flags`).

**Transcendentals and bounds** (`math/detmath.h` in litestl):
- Curve code calls no `std::` sin, cos, exp, cosh, sinh or asinh, because design 04 §8 forbids them on decision paths.
- `detmath` gives the same bits under clang, gcc and MSVC. Each function has a stated ulp bound, which feeds `eval_error`.
- `test_detmath` checks each function against the oracle values and a golden table. Throughput is reported by `bench_curves`, not gated.

**Approximation** (`curves/approx.h`, `approximate`):
- Pieces are quintic Hermite, from (r, r', r'') at each end (one-sided at special parameters).
- Piece error: h⁶/(2⁶·6!)·√D·deriv_bound(6), plus Λ-weighted eval and derivative errors, plus the Bézier conversion rounding. Bisect while it exceeds tol.
- Knot multiplicity at a join is 5 − min(continuity, 2): 3 at C2, 4 at a κ jump (C1), 5 at a polyline corner (C0).
- `ApproxCache` is a weak map from (source ref, tol) to the B-spline ref. It is a `RefRoot` with `prune`, checked against `PoolStore::version()`. The editor keeps no approximations in P4a.

**Oracle** (`tools/curve_oracle/`): a GCC-only tool using `__float128` and libquadmath, built in WSL. It runs composite Gauss–Legendre on e^{iθ(s)} in quad, at two panel counts that must agree to 10⁻²⁸. It writes `tests/data/curve_oracle.inc` (hex doubles, checked in). It is never linked and never in ctest; rerun it by hand when the fixture set changes.

**Limits** (plan §9):
- No automatic collect (OI-P4a-2): unreferenced entries stay until a barrier or `collect_geometry()`.
- κ laws are degree ≤ 3 (OI-P4a-3). Arc length is exact only for `ArcLength` kinds.
- `detmath` may be slower than libm (OI-P4a-4).

## 17. Surfaces, pcurves and the refined skeleton (P4b)

Plan 2026-11-18-p4b-surfaces.md; DEC-019.

**Kinds** (`curves/`):
- **`road3`** (`road.h`): a ruled road surface over a `cesaro2` reference. S(s, t) =
  r(s) + t·N(s) + Z(s, t)·e_z, with t a horizontal offset and Z linear in t between
  border heights. Each link (the strip between two borders) is one piece.
- **`graph2`** (t = f(s)) and **`segment2`** (`pcurve.h`): pcurves in a surface's
  (s, t) space. Their pieces are `Fn1D`s (`fn1d.h`): polynomials in σ = s − break.
- **`SurfaceEval`** (`surface.h`): `eval(u, v, n, out)` gives S and its partials to
  order 2, with one-sided limits at breaks. `eval_piece` evaluates on a given link.
  It also reports `eval_error`, `deriv_eval_error(k)` and box derivative bounds.
- **`build_road`** (`gen/road/road_build.h`), a generator helper and not a kind: from a
  reference, a centre profile and a cross-section of links, it interns the `road3`
  and each border's `offset2`, `alignment3` carrier and `graph2` pcurve.

**Accept rules and columns:**
- `.f.surface` takes `road3`. The face flag `Reversed` gives its orientation.
- `.c.pcurve` takes `graph2` on a curved edge's coedge and `segment2` on a straight
  edge's, only where the coedge's face has a surface. Every coedge of a surfaced face
  has one.
- `road3` names a `cesaro2`. Nothing names a `road3`, `graph2` or `segment2`.
- **Same parameter:** a curved edge's pcurve takes the edge's carrier parameter over
  `.e.range`; a straight edge's takes λ ∈ [0, 1] from `vs[0]` to `vs[1]`.
- `.g.skeleton_tol`: Topo, `double`, default 2⁻⁶ frame units. It is left out of the
  topology hash (it is in frame units).

**The refined skeleton** (`topo/face_skeleton.h`):
- **`Skeleton<C>`** holds each curved edge's flattening at `skeleton_tol`, rounded to
  `C`. Its points are numbered from the vertex count, in one table per validation pass
  or editor operation. `warm()` fills it up front for parallel readers.
- **`FacePoints::gather(k, f, sk)`** expands a face's loops to skeleton points (`ids`,
  with the `owner` coedge of each). `gather(k, f)` stays vertices-only.
- **Readers:** projection and T(f), radial order, contacts (`skel_point_on_face`,
  `skel_segment_on_face`), wire–face tests, containers, regions, face boxes and the
  editor's grid.
- **`face_planar_rule`** (`face_geom.h`): the stored vertices decide planarity, unless
  they are degenerate (a loop of arcs), when the skeleton decides.
- With no curved edges, everything reads exactly the stored vertices.

**Editor** (`edit/editor_impl_curves.h`):
- **`intern_geom(kind, def, &ref)`** takes every kind (`intern_curve` is its P4a
  name).
- **`set_face_surface(f, ref, reversed, pcurves)`** sets a face's surface, its
  `Reversed` flag and every coedge's pcurve in one journaled step, so every validation
  mode sees a whole surfaced face. NONE clears all three.
- **`set_coedge_pcurve(c, ref)`** is journaled.
- `split_edge_at` and curved `join_edge` keep pcurve refs.
- **`SurfacedFace`** refuses the edits that would need pcurve rules on a surfaced face:
  `split_edge` and `join_edge` on straight edges, `split_face`, `join_faces`,
  `imprint`, `unimprint`, `add_hole`, `remove_hole` and `weld` (OI-P4b-2).

**Validation** (`validate_surfaces.cc`, after the curve checks), per surfaced face:
- `SurfaceKind`, `PcurveKind`, `PcurveRange`: refs, kinds and domains;
- `SurfaceLink`: one link holds every pcurve;
- `PcurveVertex`: S(pcurve) at each coedge end against its vertex;
- `PcurveDeviation`: the edge against S(pcurve) along its range, structurally for road
  borders and by a second-order bound otherwise;
- `SurfaceOrientation`: `Reversed` against the surface normal.

`SkeletonDegenerate` reports a refined skeleton that touches its own loop or another,
and a curved edge that doesn't flatten at `skeleton_tol`. `GeometryUnsupported` now
means only a non-zero `.e.geom_flags`.

**Format and I/O:** UTCX format 4 (`kComplexFormat`). The new kinds are appended to
the store. Format 3 reads through a migration that checks its stored hash over the
first `kFormat3Pools` (6) pools.

**The acceptance generator** (`tests/gen/road_terrain.h`): a 2 km terrain sheet of
40 × 40 projected quads, and a 1.2 km road placed into it in one transaction. The
transaction kills the cells under the road, adds road faces with their surface and
pcurves, and makes a fill face from the hole's boundary to the road's outline. It
builds in `double` and `Lattice`, whose definitions differ only by an exact power-of-two
scale.

**Rejected alternatives** (DEC-019):
- OpenDRIVE rotates t about the reference line by the superelevation angle. The road keeps t horizontal (owner, OI-P4b-3), so each border's footprint is exactly `offset2(reference, b_k)`.
- Literal imprinting of the road into the terrain needs vertices on both a straight terrain edge and a road border, which exist only if the road follows the terrain exactly. The acceptance case uses hole and fill instead.

**Limits** (plan §10):
- Contacts and regions are decided on the refined skeleton, within `skeleton_tol` of the true geometry (OI-P4b-1).
- `skeleton_tol` is in frame units, which are quanta for `Lattice`, so `Lattice` generators must set it (OI-P4b-5).
- The fill face is the CDT of its boundary, not an embankment design (OI-P4b-4).
- No inversion queries: nothing maps a point to (s, t) (OI-P4b-6).
- Planarity is decided on stored vertices, so a planar face's curved carriers are not checked against its plane (OI-P4b-7).

## 18. Terrain, slopes and daylighting (P4c)

Plan 2026-11-29-p4c-daylighting.md; DEC-024.

**Kinds** (`curves/`):
- **`heightfield`** (`heightfield.h`): a grid (x0, y0, h, nx, ny) of heights. H is the
  Catmull–Rom tensor-product bicubic: it passes through every sample and is C1.
  - Ghost samples are extrapolated linearly, and the boundary cells extend one cell past
    the grid (the margin).
  - The cell holding a point is decided exactly. `special_u` and `special_v` list the grid
    lines.
  - `interior_samples(box, out)` lists the samples in a box, for T(f).
- **`drape3`** (`drape.h`): a 2D base (a segment or a `cesaro2`) lifted onto a
  heightfield, z = H(x, y). Its grid-line crossings are special parameters.
- **`slope3`** (`slope.h`): the cut and fill slopes on one side of a road, over the road's
  whole domain.
  - S(s, t) = r(s) + t·N(s) + (Z_h(s) + g(s)·σ·(t − b_h(s)))·e_z, where (b_h, Z_h) denotes the
    road border's own `Fn1D` pair.
  - g is piecewise constant and jumps only at cut/fill switches.
- **Daylighting** (`daylight.h`), not a kind: `fit_daylight` finds the switches and the
  daylight distance d(s) by root finding, and fits d with Hermite pieces. A run ending at a
  switch ends at d = 0 exactly. Failures name a reason and a station (`DaylightFail`).
- **`build_daylight`** (`gen/road/daylight_build.h`), a generator helper: interns one side's
  `slope3`, the daylight carrier with its `graph2` pcurve, and the cross `segment2`s. It
  then certifies each daylight edge on both surfaces, refining the fit for up to 8
  rounds, and returns each edge's `.e.tol`.
- **`deviation_bound`** (`deviation.h`): the validator's PcurveDeviation loop, shared with
  `build_daylight`.

**Columns and rules:**
- The topology hash omits **`.e.tol`** (Topo `double`, default 0) and **`.g.max_edge_tol`**
  (default 2⁻⁴ frame units).
  - Every check involving the edge adds its `.e.tol`, and a vertex adds the largest of
    its edges'.
  - `set_edge_tol(e, tol)` sets one.
  - Splits copy it, and curved joins and welds take the larger.
- **Implicit pcurves:** where `SurfaceKindOps::implicit_pcurves()` is true (heightfield),
  coedges store no pcurve. `coedge_pcurve` gives the edge's xy projection instead.
- **New codes:** `EdgeTol`, `HeightfieldFace` (not triangulated along z, or a vertex off
  the grid), and `SurfaceGap` (a vertex or edge off the heightfield beyond its
  tolerance, certified).

**T(f) of a heightfield face** (`topo/face_skeleton.h`, `face_samples.h`, `face_tess.h`):
- **Which faces:** a face triangulated along z, either projected along z or planar with
  `planar_tess_axis` 2.
- **Interior points:** the samples whose cells touch none of the face's refined skeleton
  (`select_face_samples`). They are skeleton points too, after the loops:
  `Skeleton::face_points(f)`, `FacePoints::gather_all` and `all_view()`. `view()` still
  stops at the loops.
- `cdt_proj` takes points after the last loop as free points.
- **`face_surface_gap(k, f, sk)`** (`face_surface_gap.h`) bounds the vertical gap between
  T(f) and the surface. It is −1 for a face without an implicit-pcurve surface.
- **BVH stamps** include `.f.surface`. `set_face_surface` re-sorts the face's edges and
  dirties regions when T(f) changes.
- **Radial order:** a planar face whose T(f) has interior points is sorted by its T(f)
  triangle at the edge, as a projected face is (`half_planes_from_tess`), not by its
  plane.

**Limits:**
- A planar face stays planar under `split_edge_at` and `set_position`, even with a
  surface (OI-P4c-7).
- `road3` and `slope3` faces have no gap bound, so ray queries are certified on terrain
  only (OI-P4c-1).

- Daylighting that cannot close (beyond d_max, or tangent) is an error, not a wall or a bridge (OI-P4c-2).
- The road must cross its tile edge to edge; ends on terrain need junctions or ramps (OI-P4c-3).
- The DEM uses a different interpolation from Catmull–Rom, so importers resample (OI-P4c-5).
- Two cut/fill switches within one sampling step are missed, and the generator avoids them (OI-P4c-6).

**I/O:** UTCX format 5. Formats 3 and 4 read through a migration that adds `.e.tol` and
`.g.max_edge_tol` at their defaults.

**Tests:**
- `test_curves_heightfield`, `test_curves_drape`, `test_curves_slope`, `test_curves_daylight`;
- `test_face_interior`;
- `test_daylit_road`, the acceptance case;
- `bench_daylight`.
