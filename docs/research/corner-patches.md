# Which surface should close a fillet corner?

Research for OQ-2 of [design/blends.md](../design/blends.md) (2026-12-29). It answers one
question: what construction the `corner` surface kind should use. It is not a plan.

How to read the evidence marks:

- **[n]** — checked against a source fetched for this note (list in §12).
- **(derived)** — worked out here, not taken from a source. **(derived, checked)** means a
  throwaway script also confirmed it numerically (§10).
- **(memory)** — recalled, not re-fetched. Treat as a lead, not a fact.

## 1. The answer

- **Use one N-sided transfinite patch built from corner interpolants**: the Gregory /
  Charrot–Gregory patch (1984–86), which Plowman and Charrot adapted to setback vertex blends
  (1996) and which ACIS is reported to use [1][5][6].
- The patch takes as input a loop of curves and the neighbours' tangent planes along those
  curves, and §5.4 of the design has exactly that data. It needs no control points and no linear solve.
- It meets any boundary curve kind exactly, in whatever parameter the curve already has, and its
  tangent plane equals the neighbour's along every tangent side by construction. Circular arcs
  need no rational form.
- The patch forms a single face over a polygon in (u, v). It adds no vertices and no edges inside the corner.
- Certified bounds are practical but are real work: the patch is a rational function of (u, v)
  composed with the boundary curves, so bounds come from interval arithmetic on value-and-derivative
  sets, not from a control net.
- Main risk: **shape**. The patch reproduces neither spheres nor tori (5.6 % radial error on a
  sphere octant, §10), so a corner changes shape visibly when its radii pass through a closed-form
  case. A prototype sweep should come before the plan (§9).
- Second risk: **an active US patent** on blending ribbons round a loop of curves (§8). The
  recommended construction was published 22 years before its priority date, but a lawyer should
  read the claims.
- Skip G2 continuity. No patch construction can keep G2 continuity at the patch's corners (§7).

## 2. What the patch must do

| Need | Source |
|---|---|
| N boundary curves of any kind; tangent to the neighbours | blends.md §5.4 |
| Same bits on every machine and thread count; refuse by name | nurbs-surfaces.md §3 |
| Bounds on evaluation error and on every partial to order 2, over a parameter box | `curves/surface.h` |
| Normal bounds over a box, for intersection | nurbs-surfaces.md §5.1 |
| Stays its own kind; NURBS only on request, to a tolerance | blends.md §2, §3.1 |
| No third-party code in the core | DEC-002 |
| One trimmed (u, v) region, no seam edges | nurbs-surfaces.md §5.3 |
| Lattice bodies round new vertices | blends.md §6 |

## 3. Four facts about the hole (all derived)

These decide more than the choice of formula does.

### 3.1 The loop

- Trim each fillet back along its edge by a plane across it. The cut is a **profile arc**: a
  circle if the plane is square to the edge, otherwise an ellipse.
- On each face, join the two contact lines that ended there with a **spring curve**.
- Three filleted edges give six sides. With zero setback the spring curves shrink to points and
  three sides remain. Várady and Rockwood describe the same 2n-sided layout [7].
- At a box corner with radii r_x, r_y, r_z, cutting the fillet on axis k at distance H − r_k from
  the vertex makes every spring curve a circular arc tangent to both contact lines, of radius
  H − r_i − r_j. H is the one free size. Every side is then a circular arc and every corner of
  the loop is a right angle. (derived, checked)
- At a general corner the three "equal tangent length" conditions may conflict, and then either one
  spring curve must be a conic or the cut must be slanted. The loop rule is a separate design task (§9).

### 3.2 Twists agree for analytic neighbours

- Let two sides meet at a corner with tangents p′ and q′, and let n_p, n_q be the neighbours'
  normals along them. A patch that is twice differentiable at the corner needs
  q′·n_p′ = p′·n_q′ there.
- A plane has n′ = 0. A cylinder's normal does not change along its axis. So wherever a spring
  curve leaves a profile arc along the contact line (a right-angled corner), both sides are zero
  and the condition holds. The same holds for a torus meridian against a latitude direction.
- So for planes, cylinders and tori the ribbons can be made twist-compatible by construction, and
  the patch is then a smooth rational function with no singular terms (N ≥ 4).
- For the general `blend` kind the condition will usually fail, and Gregory's rational twist is
  needed (§6.4).

### 3.3 The patch cannot be tangent all round when a sharp edge reaches it

- Where an unfilleted edge between faces A and C ends on the hole, A and C have different normals
  at one point. No regular surface is tangent to both there.
- This is every partly selected vertex: two fillets of unequal radius, two of opposite
  convexity, or four edges with one left sharp.
- So each side of the loop needs a flag: **tangent** (ribbon from the neighbour) or **sharp**
  (position only). Transfinite patches take this without change; the 2011 paper shows a model
  that mixes both [1].
- blends.md §5.4 says the patch is "tangent to every surface around it". That holds only when
  every edge at the vertex is filleted.

### 3.4 Exact G2 is impossible at the loop's corners

- A loop corner sits on a contact line, where a plane (curvature 0) meets a cylinder (curvature
  1/r). The neighbours are only G1 with each other there.
- A patch that is G2 with the plane has zero curvature at that point. But its own boundary is
  the profile arc, with curvature 1/r. Both cannot hold.

## 4. Candidates

### 4.1 Corner-interpolant transfinite patch — recommended

- Charrot and Gregory's pentagon (1984) and Gregory's n-sided patch (1986) blend one interpolant
  per corner; each interpolant matches the two sides at that corner [1][2].
- Plowman and Charrot (1996) "tuned Gregory's patch to meet the requirements for setback vertex
  blending" [1].
- The blend weights have no singular points on the closed polygon (derived; §6.2).
- Where twists disagree, Gregory's rational twist applies [1][2].
- Weak points named by its own authors: little control of the middle, a higher cost than
  standard patches, and "the computation of derivatives is complex (normally discrete
  approximations are used)" [2]. The last matters to us: we need exact derivatives and bounds.
- The 2011 comparison found corner-based, side-based and generalized Coons patches hard to tell
  apart on ordinary input; defects appear "when the boundary segments have uneven lengths and are
  highly curved" [1].

### 4.2 Side-based transfinite patches (Kato; Várady's SB, GC, MP, MC)

- They blend one ribbon per side. Kato's weights are singular at the corners: the 2011 paper
  states the special side blend "is singular at the corner points" [1].
- Incompatible twists need no special term, because the singular weights average them [1].
- The generalized Coons patch costs about 30 % less than the Gregory patch (466 against 652 ms
  for five sides in the paper's table); the midpoint patch adds one central control point for
  fullness [2].
- Rejected as the base: singular weights on every corner make derivative bounds harder, and the
  side-ribbon form is the one the active patent describes (§8).
- Worth keeping: the central control point of the midpoint patch, if the prototype shows the
  middle needs adjusting.

### 4.3 Gregory and rational boundary Gregory quads, by midpoint split

- A bicubic Gregory patch (Chiyokura and Kimura 1983) lets each interior control point depend on
  (u, v), so the two cross-boundary derivatives at a corner need not share a twist [3].
- The rational boundary Gregory patch (Chiyokura, Takamura, Konno, Harada 1991) takes rational
  Bézier boundaries, so it meets circular arcs exactly, and joins with G1 over irregular meshes
  [3][4]. A bicubic one converts to a rational Bézier patch of degree 11 by 11 [4].
- An N-sided hole is split through a centre point into N such quads.
- For us: N quads are N faces, with N spokes, a centre vertex and N mid-side vertices that also
  split the neighbours' edges. On a lattice body all N + 1 new vertices are rounded.
  nurbs-surfaces.md §6 already rejected "edges into the model that the user didn't draw".
- Boundaries must be rational Bézier, so a later `blend` contact curve can only be approximated.
- Each quad has Gregory's singular term at all four corners, and the seams are only G1.
- Rejected.

### 4.4 Bézier or B-spline quads, by midpoint split

- Piegl and Tiller (1999) fill an n-sided region with NURBS patches that interpolate the
  boundary curves and only approximate the cross-boundary derivatives; a 2006 extension holds the
  normal deviation inside an angular tolerance (search abstracts only) [8].
- Karčiauskas and Peters give exact G1 polynomial caps (bi-4, bi-5, some bi-3) that complete
  bi-2 and bi-3 spline surfaces (search abstracts only) [9]. Their input is a spline ring, not
  arcs and planes.
- For us: this is the form with the easiest bounds, since `bspline_surface` will already have
  them. But it has every topology cost of §4.3, polynomial pieces cannot meet arcs, and the
  NURBS route is G1 only to a tolerance.
- Rejected as the stored kind. Use this surface kind as the **output** of "convert to NURBS" (§9).

### 4.5 Control-point patches over a polygon (S-patch, generalized Bézier)

- Zhou and Qian (2010) blend polyhedral vertices with setbacks using **one rational S-patch**,
  with rational Bézier edge blends "which allows circular rounding"; the abstract calls earlier
  multi-quad setback methods prone to "twist compatibility problems and approximate solutions"
  (abstract only; full text not obtained) [10].
- An S-patch is a Bézier simplex in generalized barycentric coordinates, so it has a convex
  hull and no singular terms (memory).
- The generalized Bézier patch (Várady, Salvi, Karikó 2016) joins Bézier neighbours with G1 over
  a polygon domain [11]. Its weights are rational with 0/0 at the corners (memory).
- For us: the rational S-patch is the strongest alternative. Its bounds would be simpler and
  tighter. But it needs rational Bézier boundaries and planar faces, so it does not extend to
  "later general curves", and its control point count grows fast with N and depth.
- This report does not choose the scheme. **Revisit the scheme if the prototype rejects the §4.1
  patch on shape**, and obtain the paper first.

### 4.6 Energy and fairing fills

- OpenCascade's plate is "a surface … deform[ed] so that it conforms to a given number of curve or
  point constraints", then approximated by a B-spline [13].
- Constraints are sampled, the result is approximate, and tangency holds to a tolerance.
- Rejected as the definition. A small fairing solve could still tune free parameters of §4.1
  (ribbon lengths, a centre point) if a fixed rule proves too stiff.

### 4.7 Side by side

| | 4.1 corner transfinite | 4.2 side transfinite | 4.3 Gregory quads | 4.4 spline quads | 4.5 rational S-patch | 4.6 energy fill |
|---|---|---|---|---|---|---|
| Any curve kind met exactly | yes | yes | rational Bézier only | no | rational Bézier only | no |
| Exact tangency | yes | yes | yes | to tolerance, or special input | yes (planar faces) | to tolerance |
| One face, no new vertices | yes | yes | no | no | yes | yes |
| Singular terms | only N = 3 or bad twists | every corner | every quad corner | none | none | none |
| Bounds | interval, composed | interval, harder | closed form per quad | control net | control net | control net |
| Sharp sides mixed in | yes | yes | yes | yes | not known | yes |
| Solve needed | no | no | small | small to large | not known | yes |

## 5. What the kernels do

- **OpenCascade** (source, V7_8_0) [12]:
  - Three fillets: a torus or a sphere when the radii and faces allow.
  - Otherwise it rolls a blend across one "pivot" fillet along a circular guideline, with a
    constant radius or one that changes linearly between the two radii.
  - If that fails, `GeomFill_ConstrainedFilling(11, 20)`: a Coons-type fill of three or four
    sides approximated by a B-spline, which switches a corner's tangent field off when the two
    sides disagree.
  - More than three edges, or an irregular case: a plate through `GeomPlate_BuildPlateSurface`,
    ten sample points per curve, approximated to 1e-4 with degree up to 8 in up to 9 patches.
  - A comment in that file: "Using constraint order > 0 very often causes unpredicable
    undulations of solution."
- **ACIS**: two secondary sources say it uses the n-sided Gregory patch of Plowman and Charrot
  for vertex blends [5][6]. Products built on it expose a setback per edge (one recommends 1.5
  times the largest radius) and a bulge factor from 0 to 2 [14]. A translator's notes list the
  vertex blend as its own ACIS surface type and say some of its evaluators are less robust than
  others [15].
  So one kernel already keeps this patch as a procedural surface, as blends.md proposes.
- **CGM** (CATIA V5 help): "Blend corner" with a setback distance per edge, which "determines
  for each edge a free area measured from the vertex along the edge" where "the system adds
  material so as to improve the corner shape" [16]. The surface used is not documented.
- **Parasolid**: no public description found. Not verified.

## 6. The recommended construction

### 6.1 Formula

As written by Salvi, Kovács and Várady [2], with sides and corners numbered round the loop:

```
ribbon          R_i(s, d)  = P_i(s) + g(d) T_i(s)            g(d) = d / (2d + 1)
correction      Q_i(a, b)  = P_i(0) + g(b) T_i(0) + g(a) T_{i-1}(1) + g(a) g(b) W_i
corner piece    I_i        = R_{i-1}(s_{i-1}, a) + R_i(a, b) - Q_i(a, b)
                             with a = s_i, b = 1 - s_{i-1}
weight          B_i        = D_i / sum_j D_j,   D_i = product of d_k^2 over k not in {i-1, i}
patch           S(u, v)    = sum_i B_i I_i
```

- P_i is side i's curve on [0, 1]. T_i is its cross derivative. W_i is the twist at the corner
  where side i − 1 ends and side i starts.
- d_k is the distance from (u, v) to the line of side k of a regular N-gon.
- s_i = d_{i−1} / (d_{i−1} + d_{i+1}). With perpendicular distances this is Charrot and
  Gregory's radial projection [1] written as a ratio, and it is linear along side i. (derived)

### 6.2 Why it is well behaved (derived)

- The sum of the D_j is positive on the whole closed polygon, corners included, so the weights
  are smooth rational functions.
- For N ≥ 5 the denominator of s_i is positive on the closed polygon; for N = 4 it is constant.
- So with compatible twists and N ≥ 4 the patch is as smooth as its curves everywhere.
- N = 3: s_i is undefined at the opposite vertex, where its weight vanishes to second order.
  The patch stays C1 with bounded, discontinuous second derivatives at the corners.
- On side i only I_i and I_{i+1} have weight, both equal P_i, and the cross derivative is a
  combination of P_i′ and T_i. Both lie in the neighbour's tangent plane, so tangency is exact.

### 6.3 Ribbons

- T_i(s) = α_i(s) D_i(s) + β_i(s) P_i′(s), where D_i is a direction in the neighbour's tangent
  plane across the side: the axis for a cylinder's profile arc, the in-plane normal of the curve
  for a plane, n × P′ in general.
- α and β are cubic Hermite polynomials. Their end values come from T_i(0) = −P_{i−1}′(1) and
  T_i(1) = P_{i+1}′(0); their end slopes from the twists W.
- A sharp side uses the same form with D_i chosen by rule, since nothing constrains it.
- The rule for W and for any ribbon length factor must be fixed and versioned. The quick test
  showed it matters: one rule gave a small region of negative Gaussian curvature on a convex
  corner and another did not (§10).

### 6.4 Incompatible twists

- If the two sides give different twists W_a, W_b, replace W_i by (a W_b + b W_a) / (a + b),
  Gregory's 1974 device [2]. The assignment is the one that makes each side's cross derivative
  come out right. (derived)
- The term is a b times a bounded function, so second derivatives stay bounded but depend on the
  direction of approach at the corner. Third derivatives do not stay bounded. (derived)
- `eval` must define the corner value of S_uv by a fixed rule. `deriv_bound` is unaffected.

### 6.5 Determinism and exactness

- Only + − × ÷ are used beyond the curves' own evaluators, so the patch is as reproducible as
  they are. Arcs can keep their angle parameter, evaluated with the repo's own `sincos`.
- The entry should hold the definition only: per side a curve reference, range, direction, the
  tangent or sharp flag and the neighbour's surface reference, plus a scheme version. Ribbon
  coefficients and twists are derived when the evaluator is built, so the hash stays canonical.
- The boundary pcurves are the polygon's sides, linear in the curve parameter, and the boundary
  edges lie on the patch by construction (`structural_edge`).

### 6.6 Lattice bodies

- The patch has no interior vertex, so it adds no rounding of its own.
- It interpolates the stored curves, not the rounded vertices. The gap at each loop vertex is the
  one the fillet's own arcs already have.
- If rounding has moved a curve off its neighbour, tangency holds at matching points to the edge
  tolerance, which is what a declared contact checks (nurbs-surfaces.md §7.5).

### 6.7 Certified bounds

- Everything is a rational function of (u, v) composed with P_i, P_i′, P_i″ and T_i, T_i′, T_i″.
- Evaluate S on intervals carrying value, gradient and second derivatives (a two-variable,
  order-2 jet). Curve kinds supply their parts through `deriv_bound`.
- Denominators are bounded below by constants that depend only on N.
- `eval_error` and `deriv_eval_error` follow the forward analysis of `curves/error_bound.h`,
  applied to the same operation sequence.
- Normal bounds: enclose S_u and S_v over the box and take the cone of their cross product.
- The same enclosure proves the patch regular (normal never zero). If it cannot within a depth
  limit, the corner is refused.
- T_i″ needs the neighbour's normal differentiated twice along the curve, which is third-order
  data of the neighbour. Analytic kinds have it in closed form. `SurfaceEval` stops at order 2,
  so each kind needs a "normal along a curve" method with bounds.
- Bounds will be loose near corners and for boxes that straddle the polygon's edge. Clip boxes
  to the polygon; the evaluator has no meaning outside it (`margin()` = 0).
- This adds weight to OI-NS-3 (interval arithmetic in litestl).

### 6.8 Refusals

Each with its own name: loop not closed; fewer than three sides; two sides tangent at a corner;
tangent planes of two tangent sides disagree at their corner; a ribbon that does not point into
the hole; regularity not proved; a neighbour kind without the normal-along-curve method.

## 7. What G2 would cost

- At the corners: impossible (§3.4). Along the open sides it is possible in principle.
- It needs curvature ribbons (second cross derivatives), quintic blends, weights with cubed
  distances, and second-order compatibility terms at corners that cannot hold here.
- The 2011 paper notes that some schemes "generalize for G2 in a relatively natural manner" and
  others need "more complex reparameterization" [1].
- Bounds would need one more derivative order from every curve and neighbour.
- Rolling-ball fillets are themselves only G1 with their faces, so the body gains nothing.
- Inside, the recommended patch is already smoother than any split scheme: no seams.

## 8. Patents

Not legal advice. Status and dates are Google Patents' own estimates.

- **US 11,907,617 B2**, "Surface patch techniques for computational geometry", Cad Sense LLC
  (inventor A. Rockwood). Filed 2022-08-01, granted 2024-02-20, earliest priority shown
  2008-07-18, listed **active**, expected to expire 2029-07-20 [17].
  - Claim 1, paraphrased: form a loop of parametric curves; create ribbons along each curve,
    each running between the preceding and the following curve; blend the ribbons into a
    multi-sided patch; a portion of each ribbon is Gk-continuous with a portion of another, k
    set by criteria for optical smoothness. Claim 10 fixes G2 and not G3.
  - Dependent claims add a weighted sum, weights from distances to the curves, and distances
    measured in a "fundamental polygon".
  - Its description builds the patch from one lofted ribbon per side with weights equal to 1 on
    that side and 0 on the others: the side-based form of §4.2.
- Same family: US 8,836,701 and US 9,262,859 (listed expired), US 11,403,434 (listed expired;
  claims concern interactive editing), and a pending application US 2024/0193313 A1 whose claims
  were not read [17].
- Earlier FreeDesign family (US 7,196,702 and continuations, priority 1998): listed expired
  2019 [17].
- Ricoh's Gregory patch patents: US 5,619,625 (expired 2014) and US 6,198,979 (expired 2018)
  [3].
- No family members outside the US appeared on the pages read. Not checked further.
- **What this means.** The recommended construction follows publications of 1984, 1986 and 1996,
  long before 2008. Claim 1 as paraphrased is broad enough that someone could argue it reads on
  any ribbon blend. Before shipping: have the claims read by counsel; build from the pre-2008
  papers and keep that trail in the plan; avoid the patent's own variant (side ribbons lofted to
  a second curve, G2-but-not-G3 ribbon joins).

## 9. What has to be built

1. **The loop rule** decides where to cut each fillet, which spring curves to use, which sides are
   tangent and which sharp, and how large the setback is. Fixed and versioned. Not part of OQ-2 but the patch is
   useless without it.
2. **Normal-along-curve** on every surface kind a corner can touch, with bounds to order 2.
3. **Interval jets** (two variables, order 2), probably in litestl.
4. **The `corner` kind**: entry, evaluator with exact partials to order 2, the bounds of §6.7,
   `normal_bound`, the regularity proof, the refusals of §6.8, cases N = 3 and N = 4.
5. **Parametric faces** (nurbs-surfaces.md §6). The patch projects onto no axis.
6. **Declared tangent contacts** on its tangent sides.
7. **NURBS on request**: split at the centre into N quads and fit each to the tolerance, or fit
   one trimmed surface. Report the error.
8. **Tests**: tangency on every side; bounds against the quadrature oracle; same bits across
   threads; the corner sweep of blends.md §8; shape near the sphere and torus cases.

## 10. Risks, and the prototype to run first

A throwaway script (numpy; not in the repo) implemented §6.1–6.3 for circular-arc sides and
checked it by finite differences:

| Case | Result |
|---|---|
| Sphere octant, 3 sides, exact answer r = 1 | radius 1.0000 to 1.0556; convex |
| Box corner, r = 1, 1, 1, 6 sides, H = 3 | convex; mean curvature 0.19 to 0.96 |
| Same, H = 2.3 | convex; one ribbon rule gave 1.2 % of samples with K < 0 |
| Box corner, r = 1, 0.6, 0.3, H = 2.2 | convex; stays inside the body |
| All | boundary position and normal error below 1e-9 (finite-difference noise); twists compatible to 1e-16 |

Risks:

- **Shape.** No sphere or torus reproduction, so results jump at the edge of the closed-form
  cases. Large setbacks flatten the corner: with H = 3 the middle sat at 0.67 on each axis where
  the rolling-ball sphere would be at 0.42.
- Nothing in the literature fixes the twist, the ribbon length or g, and we may pick a regular or
  irregular polygon. The 2011
  paper recommends irregular polygons for uneven sides [1]; a regular one keeps the constants of
  §6.7 fixed.
- **Bound quality** near corners, and the cost of the regularity proof.
- **Third-order data** from neighbours (§6.7).
- **The patent** (§8).
- **Tangent joints in the loop** (a line running into an arc) are refused as written. They need
  merged sides or a polygon with a straight angle.

Prototype, before the plan:

- Extend the script to mixed convexity, non-right angles, four and five edges, sharp sides,
  elliptical cuts and incompatible twists.
- Replace finite differences by exact derivatives on intervals and measure how tight the bounds
  are and how deep the regularity proof must subdivide.
- Compare rule variants by curvature range and by distance from the sphere and torus answers as
  the radii approach equality. Try the midpoint patch's centre point.
- Use `salvipeter/transfinite` (MIT, C++) as an offline oracle; it implements the corner-based,
  side-based, midpoint and S-patch forms [18].
- Decide then whether §4.1 stands or the rational S-patch is needed.

## 11. Errors and gaps found in blends.md §5

All derived here. The design was not edited.

1. **§5.2 states too strict a condition in its torus rows, and §5.3 does the same for "torus cases
   where the faces aren't at right angles".** (derived; the all-alike row was checked numerically at plan
   angles of 35°, 60°, 90° and 120°, and the other row follows by the same argument)
   - The torus appears because the first fillet is a cylinder square to the third face, so the
     other two fillets roll round a circle. That needs only the first edge to be perpendicular
     to the third face, that is, both of its faces at right angles to the third.
   - The angle between those two faces is free. Every top corner of an extruded prism qualifies,
     at any plan angle.
   - As written, §5.3 sends those corners to the `corner` patch for no reason.
   - The all-alike row also needs R > r strictly; R = r is the sphere.
2. **The mitre row of §5.2 needs more than equal radius.** (derived, checked)
   - Two cylinders of equal radius always have crossing axes here, so they do meet in a plane
     ellipse.
   - But the ellipse reaches the third edge only if the two filleted edges have **equal dihedral
     angles**. A cube and a prism top do; a corner with one leaning wall does not (20° lean:
     the fillets reach the third edge at 0.70 r and 1.06 r).
   - Otherwise one fillet runs past the mitre and is cut by the third face in a second elliptical
     arc, with a short sharp edge there. Still conics only, but a different result from the
     table's.
3. **§5.4 requires a patch "tangent to every surface around it", and no patch can meet that
   requirement at partly selected vertices** (§3.3). The patch input needs sharp sides.
4. **§5.3 lists two fillets of unequal radius as needing the patch.** A sharp mitre along the
   cylinder–cylinder intersection is exact and needs no new surface, only an intersection edge
   (`ssi3`, or the quadric pair of nurbs-surfaces.md §7.6). It matches the equal-radius mitre
   row. This is an option to weigh, not an error.
5. **§5.1, "chamfer corners need only planes":** true when every face at the vertex is planar,
   which the section assumes without saying. §3.1 makes a chamfer on a circular edge a `cone`,
   and where such a chamfer ends at a corner the cuts are conics. The cut-with-planes rule itself
   is sound for convex, concave and mixed cases.
6. **§5.1 gaps, not errors:**
   - `flat` style: the three defining points need not lie on the body. At a box corner with
     chamfer distances a, b, c, the point on the face between a and c is cut away when
     b > a + c. A rule or a refusal is needed.
   - Mixed order: a later chamfer that "runs across" an earlier chamfer's face meets a new edge.
     Which distance it uses there, when the two later chamfers differ, is not said.
7. Confirmed as written: the arc and ellipse ends, the sphere row (at any angles), R ± r for the
   torus radii, "two edges of opposite convexity" having no closed form, the sphere exception
   for more than three edges (it also needs every radius equal to that sphere's), and
   r·tan(θ/2).

## 12. Sources

1. Várady, Rockwood, Salvi, "Transfinite surface interpolation over irregular n-sided domains",
   *Computer-Aided Design* 43 (2011) 1330–1340. Full text read.
   https://kevinpolisano.github.io/pdf-storage/M2-MSIAM/Modelisation_surfacique/MS_article.pdf
2. Salvi, Kovács, Várady, "Computationally efficient transfinite patches with fullness control",
   arXiv:2002.11212 (2020). Full text read. Cites Gregory 1974 ("Smooth interpolation without
   twist constraints") and Gregory 1986 ("n-sided surface patches").
3. US 6,198,979 and US 5,619,625 (Ricoh), Google Patents pages; the first cites Chiyokura and
   Kimura 1983 and Chiyokura et al. 1991. https://patents.google.com/patent/US6198979 ·
   https://patents.google.com/patent/US5619625
4. Search abstracts for Chiyokura, Takamura, Konno, Harada, "G1 surface interpolation over
   irregular meshes with rational curves" (1991) and the degree-11 conversion. Not read in full.
5. Southern, Dodgson, "A smooth manifold based construction of approximating lofted surfaces",
   UCAM-CL-TR-699 (2007): "n-sided Gregory patches [Plowman and Charrot, 1996] are used in the
   ACIS modelling kernel." https://www.cl.cam.ac.uk/techreports/UCAM-CL-TR-699.pdf
6. DTIC ADP012035, a survey of n-sided patches: "ACIS also supports vertex blends using Charrot."
   Search snippet only; the PDF refused the fetch.
7. Várady, Rockwood, "Geometric construction for setback vertex blending", *Computer-Aided
   Design* 29(6) (1997) 413–425. Abstract via search only. I found no copy of "Vertex blending: problems and solutions" by Várady
   and Hoffmann (1998).
8. Piegl, Tiller, "Filling n-sided regions with NURBS patches", *The Visual Computer* 15 (1999)
   77–89; Yang et al., *Computer-Aided Design* 38 (2006). Abstracts via search only.
9. Karčiauskas and Peters, papers at https://www.cise.ufl.edu/research/SurfLab/papers/
   (kk12bi5, 14bi234, 21unify, 23spmcaps). Abstracts via search only.
10. Zhou, Qian, "Polyhedral vertex blending with setbacks using rational S-patches", *Computer
    Aided Geometric Design* 27(3) (2010) 233–244. Abstract via search only.
11. Várady, Salvi, Karikó, "A multi-sided Bézier patch with a simple control structure",
    *Computer Graphics Forum* 35(2) (2016) 307–317. Abstract via search only.
12. OpenCascade V7_8_0 source (LGPL; read, not copied): `ChFi3d_FilBuilder_C3.cxx`,
    `ChFi3d_Builder_CnCrn.cxx`, `GeomFill_ConstrainedFilling.cxx`, under
    https://raw.githubusercontent.com/Open-Cascade-SAS/OCCT/V7_8_0/src/
13. OpenCascade modeling algorithms guide.
    https://occt3d.com/dev/doc/overview/html/occt_user_guides__modeling_algos.html
14. KeyCreator and AVEVA help pages on vertex blends. Search snippets only.
15. HOOPS Exchange ACIS reader notes. Search snippet only.
    https://docs.techsoft3d.com/hoops/exchange/start/format/acis_reader.html
16. CATIA V5 help, edge fillet with "Blend corner(s)" (a university mirror).
    https://www.staff.city.ac.uk/~ra600/ME2105/Catia%20course/CATIA%20Tutorials/prtug_C2/prtugbt0614.htm
17. Google Patents pages for US 11,907,617, US 11,403,434, US 9,262,859, US 8,836,701 and
    US 7,196,702. Claims were read as summaries, not verbatim.
    https://patents.google.com/patent/US11907617
18. https://github.com/salvipeter/transfinite (MIT).
