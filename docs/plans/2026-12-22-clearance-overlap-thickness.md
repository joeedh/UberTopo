# Clearance, wall thickness and overlap

Status: **v4 (2026-12-22), after three fresh-context reviews** (the third of stages 0–2 only; see the
reviews at the end). The owner approved building stages 0–2; stages 0–2 are built (see the As built
sections at the end).
- Stages 1 (clearance) and 2 (thickness) are ready for the owner.
- Stage 3 (overlap) was an outline. It is built from a plan of its own,
  [2026-12-24-overlap.md](2026-12-24-overlap.md).

- **Asked for by** forgedcc (cut view plan, forgedcc `docs/plans/2026-12-19-cut-view.md`, "For
  ubertopo"); it was an entry of
  [host-requests.md](../design/host-requests.md), removed once all three were built. forgedcc's reason: a CAD agent asks these; a picture
  can suggest a gap, only the kernel can say how big it is.
- **The owner approved planning all three** (2026-12-22): "ok let's do clearance, overlap and wall
  thickness, for wall thickness largest sphere that fits inside sounds like a good definition, but have
  the planning agent check what cad workflows need. if wall thickness requires a fem solver it should
  be its own plan that will be scheduled by the forge-planner session."
- **Research:** [research/cad-kernels/clearance-and-thickness.md](../research/cad-kernels/clearance-and-thickness.md).
- **Read at:** UberTopo `origin/master` of 2026-12-22.

## Goal

Read-only queries, each a plain function in `topo/` with a thin coredcc command in `dcc/` (DEC-027):
1. **Clearance:** the minimum distance between two shapes, and where it is.
2. **Wall thickness:** how thick a solid is at each place, by the largest ball that fits inside.
3. **Overlap:** whether two solids' interiors meet, and how deep.

Clearance and thickness each ship alone. Overlap comes last.

## No FEM, so thickness stays in this plan

- **Every tool found measures thickness geometrically:** Onshape, Creo and NX by rolling ball and by ray;
  Moldflow 3D by maximal ball; VGStudio by sphere and ray; Netfabb and Materialise by meshes or voxels
  (research §3).
- **Moldflow is the only FEM context.** There thickness is an input to the flow solver, measured
  geometrically first.
- **The academic definitions are geometric** (Hildebrand and Rüegsegger 1997; the medial axis; the shape
  diameter function).
- **So:** the largest inscribed ball comes from repeated nearest-point queries. No FEM solver is needed,
  and forge-planner needs no separate plan. FEM would answer a different question (is the wall strong
  enough), which nobody has asked.

## What workflows need (research §1–3)

| Query | Outputs tools give | Tolerance | Notes |
|---|---|---|---|
| Clearance | distance, two witness points; only pairs under a threshold | a minimum clearance | Dynamic clearance during drags must be fast. PQP makes "closer than t?" cheaper than distance |
| Thickness | colour map; minimum and maximum with locations; regions under a target; a ball at a picked point (NX) | a target thickness | Rolling ball and ray are both offered everywhere. The ball reads 0 at sharp convex corners (SolidWorks: "treat corners as zero thickness") |
| Overlap | pairs, volume (Creo, SolidWorks, Fusion), depth (Navisworks) | depth (Navisworks; 0.5 mm in Model Coordination) or volume (SolidWorks, Solibri) | Touching is its own outcome. Facet noise on coincident curved faces is the common complaint |

A CAD agent asks: "how far is the pipe from the wall?", "does the door hit the frame?", "is any wall
thinner than 2 mm?", "how thick is this slab?"

## Inputs

### What the content is made of

- **Generated buildings aren't solids.** Their walls are meant to be single faces with a thickness
  attribute, and their rooms are stated Empty (PD-004). No region of such a building is Solid.
- **That attribute doesn't exist yet.** No thickness `AttrDef` is declared in `source/`, and the only
  building generator is in `tests/gen/`. So nothing here reads it; walls offset by their thickness are
  under "Later, if asked".
- **Terrain is a sheet** inside the outside region, also not a solid.
- **So clearance takes surface sets** (any face sides, sheets included), and thickness and overlap take
  solids.

### Surface sets and solids

- **A surface set** is a set of face sides of one complex. Its geometry is the T(f) of those faces.
  `surface_of_faces(k, sides)`, `surface_of_complex(k)`, `surface_of_solid(solid)`.
- **A solid** is a set of regions of one complex, taken as the closure of their union.
  - `solid_of_region(k, r)`, `solid_of_regions(k, list)`, `solid_of_occupancy(k)` (every region stated
    `Solid`, DEC-028).
  - **Its boundary:** every face side whose region is in the set while the other side's isn't. Faces with
    both sides in the set (partitions, sheets inside) or neither are ignored.
  - **Closed by construction:** regions of a valid complex are disjoint cells bounded by their faces.
  - **Non-manifold is fine:** regions meeting at an edge or a point make one pinched solid.
  - **Region 0** (the outside) can't be in a set.
- **Refused:** `regions_dirty`; an empty set; `solid_of_occupancy` with no region stated `Solid`; a face of
  the set without T(f) (`Incomplete`).
- **The geometry is T(f),** as for regions, `locate` and the face BVH (DEC-020). How far T(f) can be from
  the intended surface is reported beside each answer ("Accuracy").

### Placement, frames and types

- **The work type is `double`.** A `Lattice` input converts exactly (power-of-two quantum,
  `TileFrame::to_local`), at the cost of a `double` tree for it. Placing a `double` input into a
  `Lattice` frame would round to quanta, so it is never done.
- **Positions are tile-local** in `Complex::frame`.
- **In the API,** a placement is the frame followed by an affine map (3×4 `double`) into a common frame.
- **In dcc,** the placement is the object's world matrix alone. `ubertopo.complex.newObject` already puts
  the frame's origin there (`dcc/complex_object.h`), so the frame isn't added twice.
- **Which frame the work is done in:** the input with fewer triangles *in its set* is placed into the
  other's frame, so the other keeps its face BVH, filtered to its set. The answer is mapped back.
  - A `FaceBvh<Lattice>` stores raw `int32` values (`BlockScalar`), which convert exactly, so a
    node-source adapter reuses it. `float` inputs convert exactly too.
- **No rounding** for one complex with one placement. **Same-complex shortcuts** (a shared face or region)
  need the same object, or equal matrices: two objects can show one block at different places.
- **Otherwise** each placed point is rounded. `place_eps`, the bound on that rounding, is derived in stage
  0 from the matrices' entries and the coordinates' magnitude. It includes the error of computing
  inverse(M_B) · M_A, which grows with the condition number of M_B. `near_eps` in
  `dcc/complex_occupancy_at.h` is a 2⁻⁴⁰ heuristic, not a derived bound, so it isn't reused.
- **Placed triangles can degenerate or flip** after rotation and rounding (T(f) is non-degenerate only in
  its own frame, `face_tess.h`). Stage 1 drops none:
  - distance and `tri_meet` don't need orientation, so flipped triangles stay;
  - an exactly degenerate triangle counts as its three segments for distance and meeting;
  - point location skips only exactly degenerate triangles. That is sound: a generically perturbed
    segment never meets a zero-area triangle.
  - Stage 3 refuses such placements (`BadPlacement`), since its exact tests need non-degenerate triangles.
- **Mirrors** (determinant < 0) flip orientation. Placed triangles are rewound.
- **Thickness** is measured in the complex's own frame and scaled. Its placement must be a similarity
  (rotation, uniform scale, translation, mirror); others are refused.

## Accuracy

| Source | Size | Reported as |
|---|---|---|
| Arithmetic | derived bound per primitive, c · 2⁻⁵³ · local magnitude | in the interval |
| Placement | `place_eps`; 0 for one complex, one placement | in the interval |
| T(f) against the intended surface | per face, below | in the interval; `gap_known` |

**How far T(f) can be from the intended surface, per face:**
- planar, straight edges: 0;
- curved edges: `skeleton_tol` plus the rounding of the carrier's points (`topo/face_skeleton.h`). In
  `Lattice`, `skeleton_tol` is in quanta (default 2⁻⁶), so the rounding to a lattice point (up to √3/2
  quantum) dominates;
- an edge with `.e.tol` (a daylight line's certified gap): plus that;
- a heightfield face: plus `face_surface_gap`;
- road and slope surfaces: no bound yet, so `gap_known` is false;
- a curved edge that didn't flatten (no evaluator, tolerance below the evaluation error, rounding out of
  range; `Skeleton::failed()`, `topo/face_skeleton.h`): T(f) uses the chord, the gap is unbounded, and
  `gap_known` is false;
- a face without a surface whose edges are straight: 0. With curved edges, the curved-edge entry applies.
  There is no cylinder surface kind; a "cylinder" is planar facets.

## Stage 0: primitives

| File | Contents |
|---|---|
| `geom/tri_distance.h` | point–triangle, segment–segment, triangle–triangle closest points in `double`, each with a derived error bound. Relative to one corner, so the error scales with the triangles' size |
| `geom/tri_meet.h` | do two triangles meet (closed)? Exact, from `orient3d` and `orient2d` signs of their corners, without perturbation |
| `spatial/near_pairs.h` | dual traversals of two trees, nearest box pairs first, with a cutoff `fn` may lower. Over a node-source interface, so they run on a `BoxTree` and on `Treelets` (the face BVH is a top tree over treelets). Box distances rounded down |
| `topo/query/shape.h` | `SurfaceSet<C>`, `Solid<C>`, `Placement`, the constructors, `placed_triangles` (with face, side and triangle index), `PlacedTree`, `place_eps` |
| `topo/query/nearest.h` | the closest point of a surface set to p, with its face and an error bound; over the face BVH (filtered) or a `PlacedTree` |

- **Triangle distance** is 0 if they meet, else the least of six edge–triangle distances (Eberly; Ericson
  ch. 5).
- **Slivers:** closest-point formulas divide by about |ab × ac|², so the error grows by a shape factor of
  about |ab| |ac| / |ab × ac|. The bound carries that factor, and the local magnitude includes the
  distance between the two triangles' base corners. Past a shape-factor limit the triangle is measured by
  its edges only. Barycentrics are clamped, so a witness point is always on the triangle (for d_high).
- **`tri_meet` doesn't use `geom/segment_tri.h`,** which moves the segment's end by (e, e², e³). That is
  right for counting crossings, wrong for deciding a touch.

## Stage 1: clearance

### Definition

- **Value:** d = min |p − q| over p in A, q in B, as an interval [d_low, d_high].
- **Witness:** p on A, q on B, their faces and triangles of T(f).
- **Status,** first match wins:
  1. `Inside`: the interiors overlap while the surfaces are disjoint. One solid, or a component of it, is
     inside the other's material; d is the gap between the surfaces. For a solid against a surface set,
     a component of the surface set inside the solid gives `Inside` too;
  2. `Meeting`: `tri_meet` found a meeting pair. d is in [0, s], where s is the slack (`place_eps` plus the
     gaps of the meeting faces): with s > 0, meeting triangles don't prove the intended surfaces meet.
     Touching or overlapping is stage 3's question;
  3. `Apart`: d_low > 0;
  4. `Contact`: everything else (no meeting pair found, but d_low ≤ 0). Flush objects whose rounding left
     a gap land here.
  - With options, instead of 2–4: `Beyond` (d_low > `max_distance`), `Under` (d_high < t), `NotUnder`
    (d_low ≥ t), `Straddles` (otherwise). `Inside` still comes first.
- **Options:** `max_distance` (stop and say `Beyond`); `threshold` t (stop at the first pair under t, PQP's
  tolerance query); `abs_err`, `rel_err` (stop when within this of the lower bound; 0 by default).
- **Containment runs under every option.** It needs disjoint surfaces. A full search proves that; an early
  stop doesn't, so after one the search goes on only to check that no unexamined pair has meeting boxes.
- **Same complex, same placement:** two sets that share a face are `Meeting` without a search.

### Algorithm

1. Make the surface sets; take the larger one's face BVH, and a `PlacedTree` for the smaller.
2. Dual traversal, nearest pairs first. The cutoff is the best distance so far, or `max_distance`, or t.
   Each pair's bound is lowered by both faces' gaps, so faces with large gaps are searched further.
3. Leaf pairs: `tri_meet` if the boxes meet (d = 0, stop), else the triangle distance.
4. **Containment, when no pair meets** and at least one input is a solid: the surfaces are disjoint, so
   each connected component of one input is wholly inside the other solid or wholly outside. Locate one
   vertex of each component in the solid; inside means winding number exactly 1. Only components whose
   box is inside the solid's box are tested. Point location is `SideWinding<double>::add_triangle` over
   the placed triangles (it takes any points, `topo/side_winding.h`), by brute force: a few points per
   query.
5. **The interval:**
   - d_high = d plus the arithmetic, placement and surface errors at the witness pair. The surface error
     is included because the intended surface can be concave between T(f)'s points;
   - d_low = the least, over pairs the search couldn't prune, of their T(f) distance minus their gaps and
     errors;
   - if `gap_known` is false for a face that matters, d_low isn't certified and the result says so.
- **Worst case:** two large parallel walls a little apart test O(n) pairs. That is inherent.

### Command

`ubertopo.complex.clearance`, read-only (`CommandFlags::NoUndo`, as `ubertopo.complex.listLayouts`). Every
input is `NotRemembered`.

| Inputs | Outputs |
|---|---|
| `objectA`, `faceA`, `sideA`, `solidA` (bool), the same for B, `maxDistance`, `threshold` | `status` (`APART`, `MEETING`, `CONTACT`, `INSIDE`, `BEYOND`, `UNDER`, `NOT_UNDER`, `STRADDLES`), `distance`, `distanceLow`, `distanceHigh`, `pointA`, `pointB` (world), `faceA`, `faceB`, `gapKnown` |

- **An input** is an object (block and matrix). With `solid`, a face and side name one region, or without
  a face every region stated `Solid`. Without `solid`, a face names that face only, or without a face it is
  the whole complex.
- **Refusals** are sentences, as in the occupancy commands: dirty regions
  (rebuilt on a scratch copy since 2026-12-23), no solid region, a face that is gone, a deleted block, a matrix that can't be inverted.
- The block's regions aren't rebuilt: a query doesn't edit (open question 5).

### Tests

- **Oracles:**
  - exact squared distances (vertex–vertex, vertex–edge, vertex–plane, edge–edge) on arbitrary `double`
    triangles, read as dyadic rationals in litestl's `WideInt<N>` (about 280 bits, past `Int256`). The
    `double` answer must be within its bound. `Lattice` alone can't test far from the origin (|raw| ≤
    2²⁶). Adversarial cases: slivers, long thin triangles far from the origin, nearly parallel edges;
  - brute force over every triangle pair on small models;
  - analytic answers for boxes, rotated boxes, prisms and faceted tubes. Arcs with `skeleton_tol`: the
    analytic answer lies in [d_low, d_high].
- **Cases:**
  - boxes at known gaps on each axis and diagonally, under rotation and mirror matrices;
  - a box strictly inside another (`Inside`); a box in a room, from inside; a box inside another's cavity
    (`Apart`);
  - two regions of one complex sharing a face (`Meeting`); the same block shown by two objects at
    different places (no shortcut);
  - a solid with an inner partition (partition faces ignored);
  - terrain sheet against a box; `Lattice` against `double`;
  - `max_distance`, `threshold`, `Straddles`;
  - flush boxes placed by matrices that don't round exactly (`Contact` or `Meeting`, never `Apart`);
  - a faceted pin in a hole of rotated arcs;
  - a sliver under rotation that degenerates or flips; B piercing a flipped triangle (`Meeting`);
  - flush boxes 10⁻¹⁵ apart after placement (`Contact`);
  - `Inside` under `max_distance` and `threshold`; a sheet inside a solid (`Inside`);
  - B inside A near A's inner partition.
- **Mutants:** partition faces included (killed by the last case); containment skipped; mirrors not
  rewound (killed because inside means winding exactly 1); error bound 0; surface gap left out of d_high;
  placement not applied to the smaller input. Each must fail a test.
- **Command tests** (`tests/dcc/test_dcc_clearance.cc`): world matrices, faces as `faceAt` writes them,
  every refusal, content hash and undo history unchanged.

## Stage 2: wall thickness

### Definition

- **Local thickness at a boundary point p** (rolling ball): the diameter of the largest ball inside the
  solid that touches p. Its centre lies on the inward normal n at p. This is the owner's "largest sphere
  that fits inside" applied at each point, as Onshape, Creo, NX and Moldflow use it.
- **Largest inscribed ball:** the largest ball in the whole solid, the maximum of the local thickness.
  It is the other reading of the owner's words (open question 2).
- **Ray thickness** (option): the distance along the inward normal to the first boundary face.
- **Corners.** The local thickness goes to 0 at every convex crease, also between triangles of one faceted
  face. A sample is classified by the **separation angle** ∠pcq: the angle at the ball's centre c between
  p and the contact q that limits the ball.
  - Over 120°: a **wall**. Its value counts.
  - Otherwise a **corner**. It is left out of the minimum unless `corners_as_zero` (SolidWorks' option), and
    isn't refined.
  - When q is inside a face, ∠pcq equals the angle between the normals at p and q. It is also defined when
    q is on an edge or a vertex: at the apex of a V-notch it is 180°, so the thin material above the notch
    is a wall. A knife edge is a wall too.
  - The 120° is arbitrary for chamfers, so it is an option (open question 3).
- **Outputs:** minimum wall thickness with point, face and opposite point; maximum likewise; the largest
  ball; with a target, the faces with a wall sample under it; the samples (point, face, bracket, class), if
  asked; the number that didn't converge; a probe at one point (NX's "create ball at selected point").

### Algorithm

- **Samples:** spacing h = √(area / N), with N = `target_samples` (default 10⁴), so the count follows the
  area, not the box. A grid of spacing h on each boundary triangle, at least one per triangle (its
  centroid), never on an edge. A sample closer than 10⁻⁶ h to an edge of its triangle is moved to the
  centroid of the part of the triangle away from that edge, so a near-coplanar neighbour on a projected
  face doesn't fail every fit test.
- **Refinement** in deterministic rounds: each round reads only the previous round's values, so the
  result doesn't depend on the band count.
  - A triangle is split where neighbouring samples (on it or across its edges) differ by more than a
    quarter, or where a bracket straddles the target. A uniform wall under the target isn't refined.
  - Spacing never goes below `min_spacing` (default h / 64). At most 6 rounds. Corners aren't refined.
  - When `max_samples` would be passed, the triangles to split are taken in order of the largest
    difference, ties by triangle index, until the cap.
- **The fit test** for radius r at p: c = p + r n, rounded. The ball fits iff the distance from c to the
  boundary, minus its derived absolute error bound, is at least r.
  - Triangles lying in p's tangent plane are left out of that distance. They can't enter the open ball,
    and without this every ball would touch p's own face and fail. As c is rounded, the ball could dip
    through that plane by O(ulp · r), so the distance from c to the plane counts too.
  - There is no relative slack. (v2 had one, and with it a 2 mm × 1 m plate passed a 0.7 m ball.)
- **The bracket** [r_lo, r_hi]:
  - shrinking ball for speed (Ma et al. 2012): from r = half the box diagonal, q = nearest(c); if q is
    inside, r' = |p − q|² / (2 (q − p)·n). r' is computed from a rounded q and can have a tiny
    denominator, so it becomes r_hi only if the ball of radius r' fails certifiably (distance from its
    centre plus the error bound < r'). Otherwise it is only a guess for the bisection;
  - "a step counts as a pass" means r_lo raised from a shrinking-ball step without a fit test. Never;
  - r_lo starts at 0 and rises only by the fit test;
  - bisection between them until r_hi − r_lo is under 1% of r_hi, or 40 steps. A sample that doesn't get
    there is reported with its bracket as unconverged.
- **The minimum is reported from r_lo,** so at the samples "thinner than t?" is never wrongly "no". Between
  samples nothing is certified: a web between two holes can be thinnest between samples. The result
  reports the spacing used. A sample whose bracket straddles t is reported as such.
- **The maximum** is reported from r_lo too (a ball that fits); its r_hi is given beside it.
- **The bracket is on T(f).** Surface gaps aren't added; `gap_known` and the largest gap of the solid are
  reported beside it.
- **The class** comes from the contact at r_hi.
- **Largest inscribed ball:** from the best sample, move the centre away from its nearest point, then
  re-centre between the two nearest contacts, until the ball stops growing. Each step is checked by the fit
  test, so the result is a ball that fits.
- **Ray method:** `FaceQuery::first_blocking` from p moved inside by `offset_to_side`, along n, with the
  solid's boundary faces blocking and others passing. Thickness works in the complex's own frame, so the
  face BVH and `FaceQuery` apply directly.

### Commands

| Command | Inputs | Outputs |
|---|---|---|
| `ubertopo.complex.thickness` | `object`, `face`, `side`, `faces`, `method` (`BALL`, `RAY`), `target`, `targetSamples`, `cornersAsZero`, `cornerAngle`, `maxSamples`, `samples` (bool) | `min`, `minPoint`, `minOpposite`, `minFace`, `max`, `maxPoint`, `ball` (centre, diameter), `thinFaces`, `sampleList`, `sampleCount`, `unconverged` |
| `ubertopo.complex.thicknessAt` | `object`, `face`, `point` (world) | `diameterLow`, `diameterHigh`, `centre`, `opposite`, `oppositeFace`, `class` |

- Read-only as above.
- **`sampleList`** (forgedcc's choice, 2026-12-22; open question 6): per sample its face index, its position,
  its diameter interval and its corner/wall flag. forgedcc splats the samples onto the surface for a colour
  map and uses the flag for the legend. No column is written; if one ever is, it is per corner.
- **`face` and `side`** name the solid (one region), as in clearance; without them it is every region
  stated `Solid`. A `faces` list input restricts where samples are taken (SolidWorks' "faces for local
  analysis"); the whole solid still blocks the balls.
- **Similarity check:** the matrix's 3×3 part M must satisfy |MᵀM − s²I| ≤ 2⁻³⁰ s² entrywise. Otherwise
  refused.
- **`thicknessAt`:** the world point goes into the complex's frame and is projected onto the nearest point
  of the named face's T(f). On an edge or a vertex of T(f) it is moved to the nearest triangle interior,
  10⁻⁶ of that triangle's size inside, and the output says so.

### Tests

- **Oracles:** analytic answers carry the definition (plates, tubes, boxes, wedges). A bisection with a
  brute-force nearest point shares the definition and the tangent-plane rule with the code, so it checks
  only the tree search.
- **Cases:**
  - a plate of thickness w (w away from edges, corners near them); a 2 mm × 1 m plate (no huge ball);
  - a faceted tube (R − r on its walls), with no thin readings on its convex creases;
  - a V-notch from below with opening under 60° (the material above the apex is a wall, reported thin; at
    90° the normal angle would already read a wall); a knife-edge wedge between two adjacent faces
    (separation about 160°); a drill-point cone; a sharp-rimmed void;
  - a web between two holes, thinnest between samples: the reported minimum is at or above the true one,
    within what the reported spacing allows;
  - a uniform 2 mm plate against a 3 mm target: no refinement explosion;
  - an L-bracket (the inner corner isn't a corner); a slot (ray and ball differ as expected);
  - a box's largest ball (its smallest side); a sliver triangle gets a sample;
  - brackets contain the oracle's value; unconverged samples are counted; refinement stops at
    `min_spacing`;
  - the same result at any band count; non-similarity matrices refused.
- **Mutants:**
  - inward normal flipped;
  - minimum taken from r_hi (killed by a test with bisection capped at a few steps, and by asserting that
    the minimum equals the least r_lo of the samples);
  - r_lo raised by a shrinking-ball step without a fit test;
  - tangent-plane triangles not left out;
  - the separation angle replaced by the normal angle (killed by the V-notch under 60°);
  - the corner rule replaced by face adjacency (killed by the knife edge, whose faces are adjacent).
- **Command tests** (`tests/dcc/test_dcc_thickness.cc`), as for clearance.

## Stage 3: overlap (outline; needs its own focused review before it is built)

**Replaced on 2026-12-24** by a plan of its own, [2026-12-24-overlap.md](2026-12-24-overlap.md), which defines
overlap by a tolerance and so needs no exact test at edges and corners.

Both reviews found the overlap test the hard part. v1's and v2's rules were each broken. This is the
current outline, with what a design must settle.

### Definition

- **Overlapping:** the interiors meet. **Touching:** they meet, the interiors don't. **Apart:** they don't
  meet.
- **Within one complex and one placement,** disjoint region sets can't overlap (regions are disjoint
  cells). Sets sharing a region overlap by that region.
- **Depth:** the diameter of a ball found inside both, a certified lower bound. It isn't penetration depth
  in general: a 2 mm pin pushed 50 mm into a plate gives 2 mm.
- **Contact:** an overlap not certified deeper than the slack s (placement rounding plus surface gaps). No
  upper bound on depth is computed, so `Contact` means "touching, or overlapping by an amount not shown to
  exceed s". If `gap_known` is false, s is unknown, and every uncertified overlap is `Contact` with a flag.
- **Tolerance** τ: a depth tolerance on top of s (open question 4).

### Outline

1. **Candidate pairs:** dual traversal for boxes that meet; `tri_meet`. Placements with degenerate placed
   triangles are refused.
2. **A star per vertex and edge of the placed boundary:** every boundary triangle at that vertex or edge,
   across faces. T(f) conforms along edges, so equal coordinates match. At a non-manifold edge there are
   four or more triangles, sorted radially (`HalfPlane`, `radial_class` in `geom/predicates.h`).
3. **Local test** at each meeting: do the two solids' local cones at a point x of the meeting have
   interiors that meet?
   - Every cone's planes pass through x, so all signs come from `orient3d` on T(f) corners, never on the
     rational point x (the predicates take `Point<C>` and power-of-two scaled points only).
   - Cases to design and prove: face–face (half-spaces); edge–face; edge–edge, including edges that touch
     at one point only (wedges {z ≤ −k|y|} about x and {z ≥ k|x|} about y meet only at the origin);
     vertex–anything, where the cone is a general, possibly pinched, non-convex cone and the test is an
     intersection of spherical polygons, with coplanar and shared rays.
4. **Containment** only for components of one boundary that meet no triangle of the other. Then any vertex
   works, located by `SideWinding::add_triangle`. Components that meet the other's boundary are decided by
   the local tests. A component lying wholly on the other's boundary is decided by the coplanar case.
5. **Depth:** from boundary points inside the other solid, grow a ball inward along n with the fit test
   against both boundaries (stage 2's test). A ball of radius r > s/2 makes the overlap certain.
6. **Clearance after stage 3:** `Meeting` from two solids runs the whole overlap test (not just the first
   meeting pair's local test) and reports its status.

### For the focused review

- Prove: interiors meet ⇒ some local test says so, or a component's vertex is inside the other.
- Design and test the vertex–vertex cone test.
- **Test cases kept for it:** a cube resting edge-down on a face (touching); a cube's edge pushed into a face
  (overlapping); crossed roof ridges meeting at one point (touching); a tetrahedron inscribed in a box with
  its vertices on the box's faces (overlapping); pinched cubes; mirrors; flush placed boxes (`Contact`); a
  faceted pin in a rotated-arc hole (`Contact`); identical solids.
- **Oracle:** the exact Booleans on random `Lattice` operands. Their output is rounded and repair drops
  slivers (DEC-022), so a disagreement is allowed only under area × 3 quanta, and counted.
- **Mutants:** the perturbed `segment_tri` deciding touches; only one triangle's plane used at an edge.
- **Sampled volume** (stratified points located in both) can follow if forgedcc asks. Its error must be
  stated as absolute, or capped by samples and reported: a thin interference at 10⁻³ of the box needs about
  10⁷ samples for 1% relative error.

## Performance targets

Single thread unless said; `double`; Release. Sizes from `design/spatial-queries.md` §6 (city 1.1·10⁵ faces,
tree build 54 ms on the default bands, 125 ms on one, T(f) included).

| Case | Target |
|---|---|
| Clearance, two parts of ~2000 triangles each, apart | < 0.5 ms with the larger's tree current; placing the smaller < 1 ms |
| Clearance, a drone-sized solid against a city block (whole complex as a surface set), the block's tree current | < 1 ms |
| The same, the first query after a load | plus the block's tree build |
| Clearance, two parallel walls of 10⁴ triangles, 1 mm apart (worst case) | < 20 ms |
| Clearance of a solid made by occupancy in a 10⁵-face complex | plus the boundary classification, O(faces), < 5 ms |
| Thickness, 10⁴ samples (the default) on a 10⁴-triangle solid | < 300 ms on 8 bands (about 20 nearest queries a sample at 5–10 µs) |
| `thickness_at` | < 100 µs |

Benchmarks go in `bench_clearance.cc`, not in the test tiers.

## Stages and order

| Stage | Contents | Ships |
|---|---|---|
| 0 | `tri_distance.h`, `tri_meet.h`, `near_pairs.h`, `shape.h`, `nearest.h` | with 1 |
| 1 | clearance and its command | alone |
| 2 | thickness and its commands | alone, after 0 |
| 3 | overlap: focused design review, then build | after its review |

- Each stage gets a fresh-context review of its as-built code before it ships.
- **Tiers:** unit, analytic and command tests go in the push tier. Random oracles at full size are labelled
  `long` with their measured time. building.md's table of areas gets a row.

## Later, if asked

Nobody has asked for these; forgedcc works on `double` documents.
- Exact overlap volume through the Booleans, for `Lattice` operands on the grid (`csg/`).
- Full overlap depth (the largest ball in A ∩ B).
- Sampled overlap volume (see stage 3).
- One-face walls offset by their thickness, once the attribute exists. Open question 1 must say whether the
  face is the wall's centre plane or a side. A distance minus half the thickness is a ball sweep, not a
  slab: it rounds free ends and outer corners, so it can exceed the true distance by (√2 − 1) · t/2 (6 cm
  for 30 cm walls).
- Clearance from a drone's path (a polyline swept by a radius): see
  [query-types-and-api.md](../research/attributes-and-queries/query-types-and-api.md).
- Caching placed trees per block; one input against every object in a scene through coredcc's `SceneBvh`;
  a thickness column for colour maps; Newton refinement on exact surfaces once NURBS land.

## Risks

- **Overlap** may stay hard: two designs were broken. That is why it is last and reviewed alone.
- **Thin spots between thickness samples** can be missed. Brackets are certified only at the samples;
  refinement and the reported spacing mitigate this.
- **The corner angle** is a heuristic for chamfers.
- **The slack** of placed documents hides real overlaps shallower than it, and road and slope faces have no
  gap bound yet.

## Open questions for the owner

1. **One-face walls.** Generated walls are meant to be single faces with a thickness attribute (PD-004),
   which doesn't exist yet. Clearance measures to the face itself for now. When the attribute lands, is the
   face the wall's centre plane or one side, and should clearance offset walls? Recommendation: leave it
   until the attribute exists.
2. **Which number is "the" thickness?** The rolling ball at each point (a map, whose minimum answers "too
   thin?"), or the single largest ball (the thickest place)? Recommendation: the rolling ball is the
   definition; the largest ball is reported as the maximum.
3. **Corners:** a separation angle over 120° is a wall, else a corner, and corners are left out of the
   minimum by default (`cornersAsZero` as an option). Recommendation: yes.
4. **Overlap tolerance** (stage 3): a depth tolerance on top of the slack, 0 by default? Recommendation: yes,
   and leave volume tolerances to the caller.
5. **Dirty regions:** the commands refuse them. Should they rebuild on a scratch copy instead, as
   `setOccupancy` does? Recommendation: refuse; forgedcc rebuilds.
   - **Changed on 2026-12-23:** the commands rebuild on a scratch copy
     ([2026-12-23-complex-feedback-commands.md](2026-12-23-complex-feedback-commands.md), "As built, part 1").
6. **Colour maps:** is a list of samples enough for forgedcc, or does it want a column (an edit, with undo)?
   - **Answered by forgedcc (2026-12-22): the list of samples.** It needs each sample's face index and
     position, to splat it onto the surface, and the corner/wall flag, for a legend. If a column is ever
     written, it is per corner. Stage 2's `thickness` output carries those fields.
7. **Scope:** are stages 1 and 2 enough for now, with overlap after its own review, and the items under
   "Later, if asked" left until someone asks?

## Review of v1 (fresh context, 2026-12-22)

All 15 findings and the low ones were checked in the code and taken. The main ones: `segment_tri` is
perturbed, so it can't decide touches; containment needs more than one point per component; a solid inside
another isn't apart; generated buildings aren't solids (PD-004); the exact volume route needs `Lattice` on
the grid; creases read thin and an early-stopped shrinking ball overestimates; surface gaps were
incomplete; `TileFrame` and the two-level face BVH were ignored.

## Review of v2 (fresh context, 2026-12-22)

All findings were checked in the code and taken; v3 restructured the plan around them. The main ones:
overlap depth from boundary witnesses was always 0; a relative slack made the thickness fit test pass
huge balls; vertex and point cone tests were underspecified (now left to stage 3's own review);
placed triangles can degenerate; `SideWinding::add_triangle` already takes arbitrary points; the thickness
attribute doesn't exist yet, and a wall offset is a ball sweep, not a slab; the corner rule became the
separation angle ∠pcq, whose attribution to Ma et al. was wrong.

## Review of v3 stages 0–2 (fresh context, 2026-12-22)

No critical findings. Checked in the code: `Skeleton::failed()` and the chord fallback
(`topo/face_skeleton.h`); `Lattice` raw ≤ 2²⁶ (`geom/coord.h`); `WideInt<N>` is generic, `Int256` is
`WideInt<4>` (`litestl/math/wideint.h`); `FaceBvh<Lattice>` stores `int32` (`BlockScalar`, `face_bvh.h`).

| # | Finding | Taken? | Change in v4, or why not |
|---|---|---|---|
| 1 | `Contact` could never be reported (d_high ≤ s needs d + err ≤ 0) | Taken | statuses as a partition with precedence: `Inside`, `Meeting`, `Apart`, else `Contact` |
| 2 | dropping flipped placed triangles can hide a meeting and breaks disjointness | Taken | nothing dropped; degenerate triangles as segments; winding skips only exactly degenerate ones; a piercing test |
| 3 | an edge that didn't flatten has an unbounded gap | Taken | `gap_known` false via `Skeleton::failed()` |
| 4 | the distance bound fails for slivers; `Lattice` oracle can't test far from the origin; vertex–edge missing | Taken | shape factor and edge fallback; clamped barycentrics; dyadic `double` oracle in `WideInt<N>`; vertex–edge added |
| 5 | r_hi from the shrinking ball isn't certified | Taken | accepted only if the ball fails certifiably |
| 6 | "never wrongly no" holds only at samples | Taken | qualified; Risks agree; a web-between-holes test |
| 7 | refinement misfires and explodes on uniform thin walls; `max_samples` order unspecified | Taken | neighbours and straddling brackets only; ordered by difference, ties by index |
| 8 | default spacing gives ~10⁵ samples; target too low | Taken | spacing from area and a sample count; target 300 ms |
| 9 | `Inside` skipped under options; early stops; sheets inside a solid | Taken | containment under every option, with a check after early stops; `Inside` defined by interiors; surface-set components located too |
| 10 | `Meeting` isn't certified once placed | Taken | `Meeting` carries [0, s] |
| 11 | mutants that can't be killed | Taken | box round-up mutant and its test dropped; r_hi mutant killed by capped bisection and an assertion; V-notch under 60°; knife edge kills the adjacency mutant; winding exactly 1; a partition case; the shrinking-ball mutant defined |
| 12 | choose the placed input by set size | Taken | stated |
| 13 | `Lattice` trees store `int32`; `float` | Taken | adapter reuses it; `float` mentioned |
| 14 | rounded c can dip through the tangent plane | Taken | distance to that plane counts in the fit test |
| 15 | spec gaps: similarity tolerance, `thicknessAt` projection, the `face` input, the maximum's bound, gaps in the bracket | Taken | all five specified |
| 16 | sliver samples near edges on projected faces fail every fit | Taken | samples moved away from edges |
| 17 | the bisection oracle shares the definition | Taken | analytic cases carry it; said so |

**Confirmed by the review, unchanged:** `SideWinding::add_triangle` on arbitrary points; per-component
containment complete once boundaries are disjoint, with a sound box prefilter; the tangent-plane exclusion;
the fit test's monotonicity; `face_surface_gap`; pruning for d_low; stages 1 and 2 each shippable on stage 0
alone (stage 2 needs only `nearest.h` and `shape.h`).

## As built: stages 0 and 1 (2026-12-22)

Built: `geom/tri_distance.h`, `geom/tri_meet.h`, `spatial/near_pairs.h`, `topo/query/shape.h`,
`topo/query/placed.h`, `topo/query/clearance.h` / `clearance_impl.h` / `clearance.cc`,
`dcc/complex_clearance.h` (registered in `complex_api.h`). Tests: `test_tri_distance`, `test_tri_meet`,
`test_near_pairs`, `test_clearance`, `dcc/test_dcc_clearance`; the two random ones also as
`test_tri_distance_long` and `test_clearance_long` (label `long`).

### Where it differs from the plan, and why

- **The triangle distance interval comes from a separating axis, not a shape-factor bound.** d_high is
  |p − q| plus the witnesses' rounding (128 u M). d_low projects both triangles on r = p − q: (min_A r·x −
  max_B r·y) / |r|, less the rounding of the dot products. That holds for any p and q, so slivers need no
  shape factor and no fallback to edges; a bad witness only widens the interval. Everything is relative to
  A's first corner, and M is the local magnitude. On well-shaped triangles the width is within 2⁻⁴⁰ M.
- **The oracle uses `BigInt`** (`tests/support/bigint_oracle.h`): exact squared distances of disjoint
  triangles as rationals, not `WideInt<N>`. The meet oracle is an exact separating-axis test on small
  integer corners.
- **Placement code is in `topo/query/placed.h`,** not `shape.h`: `PlaceMap`, `placed_triangles`,
  `PlacedTree`.
- **The work frame needs a similarity.** One complex under one similarity placement works in its own frame.
  Otherwise the smaller set goes into the larger one's frame only if the larger one's placement is a
  similarity (|MᵀM − s²I| ≤ 2⁻³⁰ s²) and its inverse is certified (residual ρ < 1/2; place_eps grows by
  |Inv| / (1 − ρ)). Otherwise both go to the common frame. Under a shear the plan's choice would measure
  distances in a frame that distorts them. Distances in a local frame are scaled by σ_lo and σ_hi.
- **Statuses with options:** `Beyond` only with `max_distance`; `Under`, `NotUnder`, `Straddles` only with a
  threshold, and they replace `Meeting`, `Apart` and `Contact`. `Inside` comes first under every option.
- **The reported `low` is clamped to ≥ 0.**
- **`face_gap` includes `.e.tol` on every face,** not only on curved ones: a tolerant edge is a gap
  wherever it is.
- **Containment components are joined through edges only** (breadth-first through radial cycles), so two
  sheets touching at a vertex are two components. A finer partition is still correct: each part is
  connected and disjoint from the other surface.
- **A `Meeting` witness is an approximate point of the meeting** (where an edge crosses the other
  triangle), for reporting only.
- **Command:** `faceA` and `faceB` are Optional inputs and outputs (a pointer can't default to null).
  `maxDistance` and `threshold` are off when negative. The outputs `faceA` and `faceB` are unset without a
  witness. A refused input or a face of the other object's complex is refused with a sentence; the
  outside, named as a solid by a face and side, is refused too.

### Not done

- The "faceted pin in a hole of rotated arcs" case and an arc-edge sheet case: no arc fixture in
  `test_clearance` yet. Curved edges are covered only through `face_gap`'s code.
- `nearest.h` (stage 2) and a clearance benchmark (`bench_clearance.cc`).
- An MSVC `/bigobj` for `test_dcc_clearance`, if MSVC ASan needs it (see `docs/debugging.md`, C1128).

### Tests and mutants

- **Local runs (Windows, clang Release):** `test_tri_distance` 0.37 s, `test_tri_meet` 0.77 s,
  `test_near_pairs` 0.32 s, `test_clearance` 0.30 s (60 random prism pairs against brute force),
  `test_dcc_clearance` 0.13 s. `--long`: `test_tri_distance` 12.5 s, `test_clearance` 6.3 s (2000 pairs);
  these two are labelled `long`.
- **Mutants, one at a time, all killed:**

| Mutant | Killed by |
|---|---|
| partition faces included (`surface_of_solid` keeps faces with both sides solid) | `test_clearance` |
| containment skipped | `test_clearance` |
| mirrors not rewound in `placed_triangles` | `test_clearance` |
| error bound 0, d_high (`hi = n`) | `test_tri_distance` (`test_clearance` passes) |
| error bound 0, d_low (no rounding margins) | `test_tri_distance` (`test_clearance` passes) |
| surface gap left out of d_high | `test_clearance` |
| placement not applied to the smaller input | `test_clearance` |
| `NoUndo` dropped from the command | `test_dcc_clearance` |

### Review of the build (fresh context, 2026-12-22)

All seven findings were checked in the code and fixed.

| # | Finding | Fix |
|---|---|---|
| 1 | face gaps, in each set's own metres, weren't scaled by the placement | `PlaceMap::stretch()`: σ_hi(S) in the common frame, σ_hi(S)/σ_lo(L) in a local one; per-face gaps and `max_gap` are multiplied by it |
| 2 | a threshold stop left the rest of the leaf pair out of d_low | the leaf pair's box bound, less the largest slack, goes into d_low |
| 3 | `gap_known` ignored faces with unknown gaps that were skipped | skipped pairs count when either set has an unknown gap. `gap_known` is false if a face with an unknown gap could be within d_high |
| 4 | a `Meeting` witness could come from a pair that doesn't meet | a meeting pair is always the witness; d_high is still the least pair high |
| 5 | `frame_placement`'s rounding isn't in place_eps | documented: the returned placement is the one measured by. Nothing uses it yet |
| 6 | `tri_distance` read uninitialised witnesses on non-finite input | the witnesses are initialised; with a non-finite corner or witness, lo = 0 and hi = ∞ |
| 7 | the command copied the face BVH in `canRun` and `exec` | only `exec` takes it. The copy shares the editor's buffers, so it was a flush rather than a deep copy |

New tests:
- `test_clearance`:
  - `scaled_gaps`: a gap under a scale of 10, in a local and in the common frame, with early stops;
  - `scaled_gap_one_edge`: the gap only on faces that aren't nearest, so `max_gap` decides;
  - `unknown_gaps`: `gap_known` false, with and without a threshold stop, and on the road sheet;
  - `threshold_in_a_leaf`: a quad's two triangles in one leaf.
- The brute force now has three kinds of placement: a turn (a local frame), a shear with a non-uniform scale
  (the common frame) and a scale of 10. Each run has a random option (threshold, `abs_err` or
  `max_distance`).
  - It checks that the exact distance of the placed triangles (BigInt), within their place_eps, is in
    [low, high].
  - It checks that the width is at most 8 (e + place_eps) + 2⁻³⁶ + 2⁻²⁸ d.
  - It checks that each status agrees with the exact distance.
- `test_tri_distance`: NaN and infinite corners.
- `test_dcc_clearance`: a scaled object with gaps (`Apart`, then `Contact`); the refusal of a face without
  triangles (a pentagram).

Timings after the review:
- `test_clearance`: 1.7 s (it was 0.3 s; the BigInt checks and the road sheet).
- `test_clearance --long`: 52 s.
- The other tests are unchanged.

Mutants, after the review:
- The eight above are still killed.
- Six new mutants were planted. Five are killed:
  - face gaps not stretched: `test_clearance`, `test_dcc_clearance`;
  - `max_gap` not stretched: `test_clearance` (`scaled_gap_one_edge`);
  - the leaf's box bound not counted after a threshold stop: `test_clearance` (`threshold_in_a_leaf`);
  - skipped pairs with unknown gaps ignored: `test_clearance`;
  - non-finite input certified: `test_tri_distance`.
- **The meeting-witness mutant survives.** Choosing the witness by least high only differs from the fix when
  a pair that doesn't meet, of a face with a smaller gap, is measured before a meeting pair in the same leaf.
  Nearest-first order makes that rare, and no test builds it.
- `/bigobj` was added for `test_dcc_clearance` under MSVC.

## As built: stage 2 (2026-12-22)

Built: `topo/query/nearest.h` (stage 0's last primitive), `topo/query/sides.h` (the two input sides,
moved out of `clearance_impl.h` so nearest points share them), `topo/query/thickness.h` /
`thickness_impl.h` / `thickness.cc` (double, float, Lattice), `dcc/complex_thickness.h`
(`ubertopo.complex.thickness`, `ubertopo.complex.thicknessAt`, registered in `complex_api.h`). Tests:
`test_thickness`, `dcc/test_dcc_thickness` (with `/bigobj` under MSVC), both push tier.

### Where it differs from the plan, and why

- **The fit test's slack.** (Revised after the review below.) The rounded centre c is within eps_c of the
  exact one c\* = p\* + r n\*; eps_c holds the normal's error, which is large on slivers. A ball fits if
  every triangle is at least need = r − η − eps_c from c, with η = 2⁻⁴² (|p| + the size of p's triangle +
  2r), an absolute slack. The reported radius is need − eps_c, the radius of a ball about c\* that fits.
  Without η, the rounded c dips through p's plane and no ball fits, as the plan says.
- **The tangent-plane rule is a plane bound.** (Revised after the review below.) Each triangle counts by
  the larger of its point-triangle bound and its plane's distance from c. The plane's distance comes from
  orient3d's value, so its error is relative to the distance (2⁻⁴⁵), not to the triangle's size. So p's
  own triangle and coplanar or nearly coplanar neighbours of any size don't fail a ball whose exact centre
  is r above p's plane. Two earlier versions were weaker:
  - The first, a half-space bound on every triangle, had a surviving mutant.
  - The second exempted only exactly coplanar triangles (by orient3d), which left a large neighbour that
    was off-plane by rounding failing every ball.
  - `coplanar_neighbour` (exact) and `rotated_neighbour` (rounded by a turn) test both cases.
- **What is certified.** A wall's low is certified. If a ball of radius ρ about c\* fits, the touching
  ball fits at ρ − (r − ρ)/(1 − cos ∠pcq) at worst, and for a wall (over 120°) that is within the low. A
  corner's low is not certified, because the factor is unbounded for a near-tangent contact. Corners are
  left out of the minimum or read 0. A wall thinner than about η (a fin of two coincident faces, say)
  reads thick, so "never wrongly no" holds only above that floor. `thickness.h` says both.
- **Samples are a lattice, not a grid per triangle.** A grid of spacing h on each triangle put up to
  13 times too many samples on long thin triangles (59 000 for a target of 10⁴ on a faceted prism). Each
  triangle now takes the points of a square lattice, anchored at the frame's origin, in the plane of the
  two axes other than its normal's dominant one (spacing h √|n_dom|); one with none gets its centroid.
  Faces share the lattice, so the count follows their area. A model of many thin triangles still gets
  about one sample per triangle (18 773 for 10⁴ on the bench model below).
- **Refinement halves a triangle's spacing; it doesn't split triangles.** "Neighbouring samples" are wall
  samples on the triangle or an edge-neighbour within 1.5 times the coarser spacing (a cell hash), so a
  smooth map stops being refined as spacing falls. Comparing all of a triangle's and its neighbours'
  samples instead refined a V-notch plate to 190 000 samples.
- **`max_samples` defaults to 4 `target_samples`** (the plan gave no number). Straddling triangles come
  before the others.
- **The shrinking ball starts at half the least extent of the solid's box,** not half its diagonal: a ball
  inside the solid lies in its box. That is also the first certified high.
- **Uncertain fit tests.** A ball that fails but not certifiably (a contact within the error of the sphere)
  leaves high unchanged, so bisection could close on it with high still at its start and the class taken
  from a far contact. The next probe then goes to 1 + `rel_width`/4 above it, which certifies high.
- **`max_steps`** (40) counts shrinking steps and bisection steps together.
- **The class's contact** is the nearest triangle inside the failing ball at high. When the first ball fits,
  one more test at high (1 + `rel_width`) finds it.
- **The ray method** casts its own ray through the face BVH (Möller–Trumbore, hits within 2⁻³⁰ of p left
  out) instead of `FaceQuery::first_blocking`. That works for every coordinate type without rounding p to
  `Lattice`, and needs no regions. Like the plan's, it isn't certified. Its barycentric test reaches
  2⁻³⁰ past each edge, so a ray through a shared edge can't slip between the two triangles. A ray that
  still misses gives an unconverged sample that is neither a wall nor in the minimum.
- **The largest ball** steps its centre away from the nearest point, growing the step when the certified
  distance grows and halving it when not; each step is shorter than that distance, so the ball stays
  inside. There is no separate re-centring between two contacts.
- **Commands.**
  - `thicknessAt` takes `side` too: `face` and `side` name the solid, as for `thickness`, and the point is
    projected onto `face` (any boundary face without one). A face with the solid on both sides is refused.
  - Outputs beyond the plan's table:
    - `thickness`: `minHigh` and `maxHigh` (the highs beside the lows), `ballCentre` and `ballDiameter`
      (the plan's `ball`), `spacing` and `gapKnown`;
    - `thicknessAt`: `point` (the projected point), `converged` and `moved`.
  - `min` and `max` are left out without a wall sample (they were −1 until 2026-12-23, see
    [2026-12-23-complex-feedback-commands.md](2026-12-23-complex-feedback-commands.md)).
  - A `sampleList` item is `{face (row), position, low, high, wall}`.
  - `faces` is a list of Optional pointers with an empty default (coredcc's rules, `docs/debugging.md`).
  - The shared input code of `complex_clearance.h` became `resolve_shape` and `face_row`.

### Not done

- Cases: the drill-point cone, the sharp-rimmed void and the slot. Ray against ball is tested on the
  knife-edge wedge, against the convex oracle.
- `bench_clearance.cc`: the measurements below came from a scratch program outside the repository.
- `thickness_at` misses its target (below).

### Tests, mutants and performance

- **Local runs (Windows, clang Release), after the review fixes:** `test_thickness` 1.0 s,
  `test_dcc_thickness` 0.17 s, `test_clearance` 1.75 s, `test_dcc_clearance` 0.19 s.
- **The convex oracle** (boxes, the knife-edge wedge, a hexagonal prism): the ball touching p inside every
  half-space has radius min over the other planes of h / (1 − n·m), its contact on that plane. Every
  sample's bracket, converged or not, must hold it within 10⁻¹⁵ of it (the oracle's own rounding, far
  below η). Every converged sample's class must agree except near ties, and every ray must equal
  min h / (−n·m). The normals come from the centroid, not from the code's winding.
- **Mutants of the first build, one at a time, all killed:**

| Mutant | Killed by |
|---|---|
| inward normal flipped | `test_thickness` (plate) |
| minimum taken from r_hi | `test_thickness` (plate; the minimum is the least low) |
| r_lo raised by a shrinking step without a fit test | `test_thickness` (convex oracle) |
| tangent-plane triangles not left out | `test_thickness` (`coplanar_neighbour`) |
| separation angle replaced by the normal angle | `test_thickness` (V-notch under 60°) |
| corner rule replaced by face adjacency | `test_thickness` (knife edge; convex oracle) |
| `NoUndo` dropped from `thicknessAt` | `test_dcc_thickness` |

- **Performance** (Release, the default options; a 2500-gon prism of 9 996 triangles, 18 773 samples):

| Case | Measured | Target |
|---|---|---|
| `thickness`, 8 bands | 570 ms (610 ms after the review's plane bound): 30–32 µs a sample, so 300–325 ms for 10⁴ samples | < 300 ms for 10⁴ |
| `thickness`, 1 band | 2.5 s (2.7 s) | |
| `thickness_at` | 235 µs (276 µs) | < 100 µs |

  - A sample takes about 8 fit tests, each about 16 µs: 5 leaves, 34 triangles and 15 point–triangle
    distances.
  - `thickness_at` is one sample and a projection. Meeting its target needs fewer fit tests a sample,
    for instance a first ball nearer than half the box.

### Review of the stage 2 build (fresh context, 2026-12-22)

Every finding was checked in the code first. All of them held, and all were fixed.

| # | Finding | Fix |
|---|---|---|
| M1 | `thickness_at` never set `BTri::longest`, so η was smaller than in `thickness()` | `make_btri` builds every boundary triangle in both places |
| M2 | η didn't cover the normal's error, so on a sliver the rounded centre leaves the normal line by more than η and the low could overstate | need = r − η − eps_c, and the low is need − eps_c, a ball about the exact centre |
| M3 | a large neighbour that is nearly but not exactly coplanar was measured by its point-triangle bound, whose error (about 12 u of its size) can exceed η, so every fit was uncertain | every triangle counts by the larger of its point-triangle bound and its plane's distance from c, through orient3d's value, whose error is relative to the distance. This replaces the exact-coplanar exemption |
| L1 | corner brackets aren't certified: the radius error is η/(1 − cos ∠pcq) | documented in `thickness.h`: walls are certified (the factor is under 1 over 120°), corners aren't, and they are left out of the minimum or read 0 |
| L2 | walls thinner than about η read thick | documented in `thickness.h` as the floor of "never wrongly no" |
| L3 | a ray miss counted as a wall with low 0, so the minimum was 0; Möller–Trumbore isn't watertight on shared edges | the barycentric test reaches 2⁻³⁰ past each edge; a miss is unconverged and not a wall |
| L4 | every sample near an edge moved to one barycentric point, so samples could coincide | the sample moves along the height to 2·10⁻⁶ h from the edge, taking the move from the other two coordinates |
| L5 | `cornerAngle` wasn't checked | refused outside (0, 180]; the bag already refuses NaN |
| nit | `thin_faces` compared the low without the reported (1 − 4u) factor | the same factor in both |

New and tightened tests:
- `test_thickness`:
  - `check_convex` checks low ≤ want and high ≥ want for every sample, converged or not, within 10⁻¹⁵;
  - `long_plate`: `thickness_at` on 3.9 m triangles (M1);
  - `sliver`: forty sliver triangles (angles 0.5–4 µrad) in the wedge's face, evaluated directly, with the
    normal set off by 0.9 eps_n, because exact corners give an exact normal. The bracket must hold the
    oracle, and a fit just under the truth must not fail certifiably (M2). It also checks that a ray out of a
    box misses and gives a sample that isn't a wall (L3);
  - `rotated_neighbour`: `coplanar_neighbour` turned by 0.3 rad, its corners rounded, built as projectable
    faces (M3);
  - `distinct_samples`: no two samples at one point, at four sample counts (L4);
  - float and Lattice on the knife-edge wedge, against the oracle;
  - `nearest_brute`: brackets exact, width under 2⁻⁴⁶, distance within 2⁻⁴⁸; with a `max_distance` below
    the answer, nothing found and low between that distance and the answer.
- `test_dcc_thickness`:
  - a gone face (checks the message);
  - a null `faces` item;
  - a `faces` item inside the solid (two stacked solid boxes);
  - `thicknessAt` on a sheet inside a solid ("both sides");
  - `cornerAngle` of 0, −10, 200 and NaN.

Mutants after the review, one at a time:

| Mutant | Result |
|---|---|
| the 7 mutants of the first build (the tangent-plane one now drops the plane bound) | all killed, as before |
| low taken as r, with no slack | killed (plate, convex oracle) |
| need without eps_c (M2) | killed (`sliver`) |
| a ray miss counted as a wall | killed (`sliver`'s ray check) |
| `cornerAngle` unchecked | killed (`test_dcc_thickness`) |
| `thickness_at` without `longest` (M1) | survives: since the M3 fix, the plane bound clears p's own triangle and its neighbours whatever η is, so `longest` in η no longer decides a fit. The fix is kept for consistency |
| `fails` without eps_c | survives, and is equivalent: a contact needs d < need = r − η − eps_c, so hi + eps_c < r already holds, up to hi − d, which is below η |
| the low as need, not need − eps_c | survives: for a wall, the first eps_c already covers the centre's offset projected on the contact direction (at most sin 60° of it). The second is needed for the proof through c\*, and for corners |
| the plane bound without its error terms | survives: the error is 2⁻⁴⁵ of the distance, below the oracle's resolution (10⁻¹⁵), and η is 8 times larger |

Cost: the plane bound makes `thickness` about 6% slower and `thickness_at` about 17% slower (see the
performance table above).
