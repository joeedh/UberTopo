# Debugging: Numerics, curves and surfaces

Part of [the debugging guide](../debugging.md): predicates, determinism, certified bounds, root finding, pcurves.

## Predicate oracle mismatches only on subnormal inputs
- **Symptom:** rare `incircle` failures in `test_predicates` near-filter cases; every
  failing case contained a subnormal coordinate (`0x0.000...p-1022`).
- **Cause:** the generator perturbed a coordinate that was exactly 0 by "k ulps",
  producing subnormals. These lie outside the documented exact domain (0 or |x| in
  [2⁻¹⁵⁰, 2²⁰⁰]), where products underflow.
- **Fix / technique:** generators never perturb zero coordinates. Debug builds of the
  predicates abort on out-of-domain inputs; run the predicate tests in Debug once when
  changing generators. The builder and the editor keep stored positions inside the domain
  (`geom::to_input`), and so does `topo::read`, so an abort now means a constructed point.

## A test passes in Release and aborts in Debug and the sanitizer jobs: a huge coordinate
- **Symptom:** `test_face_grid` passed in every Release job and aborted under ASan and UBSan with
  "litestl::math::pred: input ... outside the exact domain".
- **Cause:** the test built a face with a coordinate of 1e300. The predicates are exact only for 0 and
  sizes from 2^-150 to 2^200 (about 1.6e60). Builds with assertions check this and abort; Release
  builds don't check.
- **Fix / technique:** keep a test's coordinates within 1.6e60, and run a test with extreme coordinates in
  Debug before pushing.
- **NaN stops them too:** `test_crossing_search` wrote NaN into a finished complex (2026-12-29). That part of the test now runs only
  with `NDEBUG`.
- The builder and the editor refuse such a coordinate now (`BadCoordinate`), and
  `topo::read` refuses a file that holds one.

## Attribute model suite diverges only in Release: NaN payloads
- **Symptom:** `test_attr_model` passed in Debug, under all sanitizers, and with gcc,
  but failed in clang Release. The only differing values were NaNs with different
  payloads (e.g. `0x7fc0000e` vs `0x7fc00001`).
- **Cause:** when arithmetic combines NaNs, IEEE 754 leaves the result's payload
  unspecified. On x86 the first operand's payload propagates, and an optimiser may
  legally swap the operands of commutative operations. The payload produced by
  Interpolate, WeightedMean or Sum therefore depends on the compiler and optimisation
  level.
- **Fix / technique:** arithmetic mix kernels canonicalise NaN results to the default
  quiet NaN (`0x7fc00000` / `0x7ff8000000000000`). Copy policies still preserve
  payloads. Any deterministic floating-point output must canonicalise NaNs produced by
  arithmetic. The model suite now prints the first differing index and the raw bytes
  on a content mismatch, which made this a one-run diagnosis.

## A curve's pieces bisect forever ("too many pieces")
- **Symptom:** `Cesaro2::make` refused simple curves (a 60 m cubic spiral, a 10 km chain) with "too many pieces", after bisecting to the depth limit.
- **Cause:** pieces were accepted only when their whole certified error was at most `kPieceTol·h`. Some terms are proportional to h, chiefly the heading uncertainty at the piece midpoint (δθ·h), so bisection cannot make them smaller relative to h. Once δθ is about 1e-14 rad, which a heading of 2.5 rad reaches through rounding alone, no piece can pass.
- **Fix / technique:** split an error budget into the terms bisection reduces faster than h (Taylor tail, coefficient uncertainty, recurrence rounding) and the terms proportional to h. Accept a piece on the first group, and keep both groups in the certified bound.

## A carrier fails `CurveEndpoint` at the end the test didn't build
- **Symptom:** a clothoid wire built as `make_vertex(a)`, `make_vertex(b)` at c(L),
  `make_edge(a, b)`, `set_edge_curve(e, ref, 0, L)` fails `CurveEndpoint` for some seeds,
  although b lies exactly on c(L).
- **Cause:** `make_edge` stores the ends in its own order, so `edge_verts(e)[0]` is not
  always `a`. The range (t0, t1) refers to `vs[0]` and `vs[1]`.
- **Fix / technique:** read `k.edge_verts(e)` and pass (L, 0) when `vs[0] != a`. To
  diagnose, print the carrier at both range ends next to both stored vertices: the end
  that matches exactly is not the failing one.

## Root clusters just inside a segment end make sliver pieces
- **Symptom:** the approximation of a curve gave pieces a few ulps long next to a
  segment join.
- **Cause:** the root partition cut at every root of the derivative polynomials,
  including clusters of roots within rounding of the segment end, where nothing
  changes.
- **Fix / technique:** cut only at the curve's breaks (continuity < `kSmooth`).
  Features (C∞ special parameters) are places, not cuts (plan P4a §11, W3).

## A certified bound that is secretly NaN
- **Symptom:** `test_piece_terms` (the white-box test of `cesaro2`'s error terms)
  found `tail` and `local_err` NaN on long pieces: `slow_spiral`'s 5 km piece, and a
  1.5 km clothoid. The oracle test had passed on the same fixtures for weeks.
- **Cause:**
  - The majorant series multiplied a coefficient c_k (underflowing to 0) by rr^k
    (overflowing to ∞), and 0·∞ = NaN.
  - The NaN then hid twice:
    1. `std::max(max_piece, p.err)` keeps the left operand when the right is NaN, so
       the curve's `eval_error` came out finite;
    2. `err > bound` is false when the bound is NaN.
- **Fix / technique:**
  - Carry such series scaled (`c_k rr^k`, bounded by e^bend).
  - Refuse non-finite bounds where they are assembled.
  - In tests, check `std::isfinite` before any comparison with a bound. Every
    comparison against NaN passes vacuously.

## A vertex on a break fails `PcurveVertex` although S matches it bit for bit
- **Symptom:** in the road-on-terrain case, road faces failed `PcurveVertex` at
  vertices on a profile or width break (s = 200, 350, 820 m). S at the pcurve's
  end, the carrier and the vertex agreed to the last bit.
- **Cause:** two faults combined.
  - `Fn1D::range(s, s)` at a break returned the empty range [inf, -inf]. A
    padding of a few ulps around the break rounded back to the break itself, and
    the pieces at `Side::Above` and `Side::Below` came out in the wrong order.
  - `road3`'s `deriv_bound_piece` built from that empty range came out +inf or
    NaN, and the validator's tolerance multiplied it by the pcurve's error. When
    that error is 0 (a constant border), inf * 0 is NaN, and a NaN tolerance
    fails every comparison.
- **Fix / technique:**
  - A point range at a break now covers both one-sided pieces.
  - The validator's bound-times-error terms skip a zero weight (`weighted`).
  - To find it, print the distance and each input of the tolerance at one
    failing vertex. Matching values with a failing check point at the
    tolerance.
  - Test fixtures whose stations avoid every break never reach this.

## A certified approximation misses by the size of a derivative jump

- **Symptom:** `approximate` on a `drape3` succeeded at tolerance 10⁻⁶, but the spline
  was off by up to 2·10⁻³ at some parameters. Every one of the curve's own bounds
  (`eval_error`, `deriv_eval_error`, `deriv_bound`) held against the oracle.
- **Cause:** the crossing a drape reports is the largest double at or below the true one,
  so at that parameter the exact point still lies in the cell before the crossing. `eval`
  with `Side::Above` returned that cell's derivatives. The Hermite fit on the piece
  starting there then took its end data from the wrong cell, giving an error of about the
  second-derivative jump times h².
- **Fix / technique:** at a reported special parameter, `Side` must pick the piece that
  the range on that side uses, even when the exact break lies just past the reported
  value. Bound the small difference this makes in `eval_error`, as `drape.h` does. To
  find this class of bug, check an approximation against an oracle, not only the curve's
  bounds: each bound can hold on its own while the pieces' end data disagree.

## An edge on a domain's boundary is reported outside it

- **Symptom:** the first heightfield sheet reported `PcurveRange` on every coedge of
  its boundary blocks. Those edges are `drape3` segments lying exactly on the grid's
  boundary lines.
- **Cause:** `curves::bounds(c, t0, t1)` pads its box in every coordinate by the curve's
  second-derivative bound, which is a norm. A drape along x = 0 has a constant x, but
  its z'' is large, so its certified x range reached about 0.1 m below 0.
- **Fix / technique:** don't test a certified box against a closed domain whose boundary
  the curve may lie on. The validator checks the vertices exactly against the grid, and
  checks an implicit pcurve's box against the domain plus the surface's `margin()`,
  where `eval` and the bounds still hold (one cell for a heightfield).

## A certified bound is far looser than the quantity it bounds

- **Symptom:** `face_surface_gap` on the terrain sheet came out at 30 m for 5 m
  triangles, while the vertical gap seen at random points was under 0.1 m. Every bound
  held; it was just useless.
- **Cause:** three separate losses multiplied.
  - `partial_bounds` summed the absolute values of each cell's power-basis coefficients.
    Catmull–Rom coefficients are large and cancel, so the sum ran about 40 times the
    true second derivative.
  - Boxes lying exactly on the grid's outer lines took the margin path, because the
    cell test padded q by 2⁻⁴⁰ and so placed the box's end just outside its cell.
  - The Taylor term used ½·M·ℓ², with M = |H_uu| + 2|H_uv| + |H_vv|.
- **Fix / technique:**
  - Bound each cell by the largest Bernstein coefficient of the derivative, wherever
    the box stays within the cell's lines. Those weights are exact small dyadics.
  - Decide "within the cell's lines" exactly (`detail::side_of_line`), not with a
    padded quotient.
  - Use the identity Σwᵢ|cᵢ − p|² = R² − |p − o|², so the Taylor term is at most
    ½·M·ℓ²/3, with M = max(|H_uu|, |H_vv|) + |H_uv|.
  - Together these brought the bound to 0.39 m, five times the gap seen.
  - To find this class of problem, print each term of a bound on the worst case. A
    test that only checks that a bound holds will never flag one that is too loose.

## A root finder reports every simple root as a grazing contact

- **Symptom:** `daylight_root` returned `Tangent` on planar terrain, where every root is
  simple and |f′| is about 0.43.
- **Cause:** root isolation excludes an interval when |f(a)| + |f(b)| > L·(b − a), with L
  a Lipschitz bound. For an interval that ends just before a simple root, the sum is
  about |f′|·(b − a), and L is only a little larger than |f′|. So no interval next to the
  root can be excluded, and bisection reaches a leaf with no sign change. The first
  version reported that leaf as a tangent.
- **Fix / technique:** an unresolved leaf counts as a grazing contact only if no
  bracketed root follows within a few leaf widths. Leaves next to a simple root lie
  within about (L/|f′|)·leaf of it. Keep the `|f′| ≥ min_slope_gap` test at the root for
  near-tangents that do change sign.

## A pinned end makes the fit fail however finely it is refined

- **Symptom:** `build_daylight` at tol 2⁻¹⁴ could not certify the edge ending at a
  cut/fill switch. Each round halved every fit piece under that edge, and after 8 rounds
  the ground side still returned +inf.
- **Cause:** the fit made the last Hermite piece end at 0 at the position s* − λ. After the last Hermite piece came one more piece with a power-of-two length λ, which made d exactly 0 at the switch. With λ ≈ 2⁻¹⁰ m, the
  true d at s* − λ is |d′|·λ ≈ 10⁻⁴, so the fit was off by more than tol there. No amount
  of halving moves that point.
- **Fix / technique:**
  - Take λ a few ulps of the station (2⁻⁴⁸ of its magnitude), with s* − λ checked to be
    exact. The error |d′|·λ is then negligible.
  - That fix in turn caused `SkeletonDegenerate`; see "A kink a few ulps long" below.
    The micro-piece is now only a fallback.
  - When refinement doesn't converge, print each round's failing edges and their
    bounds. A failure that never moves comes from a construction step, not from the
    fit's resolution.

## An edge never certifies, but only next to a surface break

- **Symptom:** `build_daylight` gave up after 8 rounds on one edge, whose ends were at
  the road's breaks. The certifier's subrange cap was hit on subranges a few ulps
  wide at the break, with `Mss` = +inf.
- **Cause:** `deviation_bound` cuts the edge at the surface's breaks in u, so no
  subrange should straddle one. But `PcurveGeom::components` padded the pcurve's box by
  the pcurve's error in both u and v. For a graph2, u is λ exactly. The padded box
  reached across the slope3's reference break, where `deriv_bound` is +inf. Halving
  can't help, because the padding doesn't shrink with the subrange.
- **Fix / technique:**
  - Don't pad a coordinate that is exact. For a graph2, pad only v.
  - When a certifier fails, print the box and every derivative bound of the subrange
    it gave up on. An infinite bound at a cut point means the box reaches past the cut.

## A kink a few ulps long makes a face degenerate

- **Symptom:** `place_daylit` failed with `SkeletonDegenerate` on the slope faces next
  to each cut/fill switch.
- **Cause:** to end exactly at 0 at the switch, the fit's last piece ended a few ulps
  early, and a short linear piece followed. The daylight edge then had a curvature
  break a few ulps from its end. The face skeleton puts a point at every break, so it
  had a segment of near-zero length.
- **Fix / technique:**
  - Get the exact 0 without a break. Make the last interval a power of two long. Then
    move the piece's c1 by a few ulps until the Horner value at the end is exactly 0
    (`zero_end` in `curves/daylight.cc`).
  - An exactness trick that adds a break moves the problem to whatever samples breaks.
    Count how often a fallback is used (`DaylightWork::end_pieces`), and assert that it
    isn't.

## A heightfield face's gap bound is metres, not centimetres

- **Symptom:** in the daylit-road test, `face_surface_gap` was about 14 m on some
  terrain blocks and 0.4 m on others. The test skipped every oblique segment, because
  each one came within twice the largest bound of the terrain.
- **Cause:** interior samples went only to faces projected along z. A block whose four
  corners are coplanar is planar and has no projection axis. Its T(f) is built along z
  anyway (`planar_tess_axis`), but with no interior points, so the gap bound covered
  the whole 50 m block.
- **Fix / technique:**
  - Decide "T(f) is along z" the way the tessellator does: the projection axis, or
    `planar_tess_axis` for a planar face. Use it in `Skeleton::face_points` and in the
    editor's dirtying.
  - Print the gap bound per face, not just the maximum. Outliers point to a class of
    face that took a different path.

## A pcurve fails at every vertex of one side

- **Symptom:** `place_daylit` failed with about a hundred `PcurveVertex` issues, on
  coedges of the cross edges on one side of the road only.
- **Cause:** `build_daylight` interns each cross pcurve as a segment2 from the hinge
  to the daylight. On the side where the cross edge was made from the daylight vertex to
  the hinge, the pcurve ran backwards along it.
- **Fix / technique:** reverse the segment2 when the edge's first vertex isn't the
  hinge. A pcurve failure on only one side of a symmetric construction is usually a
  direction mismatch.

## Adaptive predicate tests never reach stages B to D

- **Symptom:** the litestl predicate stage counters (`LITESTL_PRED_STATS`) show stage A for nearly every
  case. Stages B, C and D stay near zero, so the exact code is untested.
- **Cause:** uniform random inputs are far from degenerate. The static filter decides almost all of them.
- **Fix / technique:** add generators that make exact degeneracies with inexact differences, then
  check the counters: power-of-two multiples of base vectors (exact zeros for all four predicates),
  lattice configurations with 1 to 4096 ulp perturbations (reaches B), and rational parametrisations
  of co-circular and co-spherical sets. Require at least 10^4 hits per stage of each predicate.
  See [numerics-foundations.md](../design/numerics-foundations.md#test-design).

## A count is one too small on some turned walls

- **Symptom:** `layout.grid` put one window on a wall of 6 m where two bays fit exactly, but only on walls of some turned
  buildings. The same wall along an axis had both.
- **Cause:** `extrude` rounds the points to a grid of 2⁻¹³ m, so a slanted wall can be up to 0.17 mm shorter than in the
  outline. The number of bays is a length divided by the spacing and rounded down, and 1.99998 becomes 1.
- **Fix / technique:**
  - Allow a shortage above the largest rounding error, here 0.5 mm, and never more than a small part of a bay.
  - Any `floor` of a length measured on rounded points has this fault. Test it with sizes that fit exactly, at many
    angles: 351 of 800 walls at 200 angles were too short (`test_shape_openings`). Random sizes nearly never show it.

## A steep wire on the grid fails with SkeletonDegenerate

- **Symptom:** the full check reported `SkeletonDegenerate` for a steep, tight catenary
  in a `Complex<Lattice>`. Shallow wires passed, but `build_regions` took 0.25 ms for a
  single edge.
- **Cause:** `.g.skeleton_tol` is in frame units, and its default of 2⁻⁶ is meant for
  metres. On the grid that is 1/64 of a step of 0.12 mm. The curve's own evaluation
  error was larger, so no flattening could meet it. For the other wires it was only slow.
- **Fix / technique:**
  - Set `.g.skeleton_tol` before `build_regions` when a generator puts curves on the
    grid. `shape/body/body.cc` uses 8 steps, about 1 mm.
  - Compare the curve's `eval_error()` with the tolerance, and refuse the curve with a
    message of your own if it is too large.

## A straight line on a road over a joint: refused, or a jump accepted

- **Symptom, two faults in `curves/deviation.cc`:**
  - `PcurveDeviation` for a straight edge that crosses a road at a slant, where its reference line goes from one piece to
    the next with another change of curvature. No tolerance helped.
  - An edge was accepted although the surface lay metres away from it: `slope3` with a gradient that jumps from -0.5 to
    0.5 at u = 306.5795, and an edge from u = 2.74 to 1208.55. The certified bound was 2e-11 m, and the real deviation
    2.5 m. Of 2,000 such edges, 78 were accepted.
- **Cause:** both come from the surface's joints, which a slanted segment2 crosses at a lambda that is rounded.
  - The box of the piece on one side reached a little over the joint, where the derivatives have no bound.
  - The end of a piece was sampled at the rounded lambda. Its u could lie past the joint, and then the sample came from
    the other side. The deviation just before the joint was never measured. Only a slope whose gradient jumps can show
    this, because the other surfaces are continuous. No generator makes a face over such a jump, and the check doesn't
    look for one.
- **Fix / technique:**
  - The joints cut the line into strips, and each strip is proved by itself. Its samples are taken on its own side, and
    its box ends at its joints. A strip that is a single rounded lambda is proved too.
  - Bounds of curved edges keep every bit, so the tolerances that `build_daylight` writes and all hashes stay the same.
    `test_curves_deviation` has a hash of 2,400 such bounds from before the change.
  - To find such a fault, give the proof edges that are wrong by a known distance. Edges that are right show only that
    it accepts enough. The fault needs a long edge, because the rounding of u grows with the edge's length.

## Reading a damaged path takes 20 seconds
- **Symptom:** `test_shape_bends` took 44 s, nearly all of it in the test that changes single bytes of a
  saved path. Every other test of a path takes milliseconds.
- **Cause:** a changed byte can give a bend a transition of 1e-306 m or less. Its curvature then grows at
  nearly the largest rate that a number can have. `Cesaro2::make` finds no piece with a small error, halves
  the curve up to its limits, and gives up after about 22 s. Very long bends (a radius of 1e300 m) and
  transitions of 1e-300 m are no problem.
- **Fix / technique:** a transition is 0 or at least a step of 2⁻¹³ m. `check_bend` (`shape/path/path.cc`) refuses
  others, and `curve.alignment` counts them as 0. To find such a value, call the function with every single
  bit of its numbers changed, and print the slow ones. Guessing huge and tiny values by hand missed it.

## A road over rough ground takes minutes to be refused
- **Symptom:** `corridor.fit` with samples every 10 cm and noise of 3 m ran for more than 3 minutes. On all
  other ground it takes less than 1 s.
- **Cause:** a foot that isn't close enough to the ground gets twice as many pieces, at most 10 times. That loop
  ran inside a second one, for the proof, which also had 10 rounds. So a foot that can never fit was halved up to
  100 times, and each round costs more than the one before.
- **Fix / technique:** `SlopeFit` counts its rounds, and both loops share the limit of 10. The same road is
  refused after 6 s. To find such a fault, try inputs that can't succeed, and look at the time and not only at
  the message.

## cutBands refuses a side that looks upright
- **Symptom:** `ubertopo.complex.cutBands` failed with `NotOnEdge` ("the coordinates can't hold a new corner on this
  edge exactly") on a face with a side from (4, 0) to (4 - 2^-51, 4). With x = 4 exactly, or a little more than 4, it
  worked. It also failed on plates with a round hole that were cut along x and then along y. The first cuts go through
  corners of the hole that lie above each other except for rounding, and so they make such edges.
- **Cause:** `split_edges` compared a new point with the edge's ends in lexicographic order, and expected the same
  answer as for the two ends. But points on an edge aren't always in that order. A point in the middle is rounded to
  the x of one end. Then y decides, and here y rises while x falls.
- **Fix / technique:**
  - The first coordinate in which two points of the edge differ has to change as it does from the edge's start to its
    end (`further_on` in `editor_impl_fractions.h`). Points that are equal are refused as before.
  - The search for a cut's way round a hole had a related fault (`on_segment` in `ops/bands_find.h`). It found out along
    the face's axis whether a corner is on a line, but compared the points with all three coordinates. On a face square
    to x, rounding in x could hide a corner that was in the way, and the cut was refused with `NotProjectable` or
    `HoleOnChord`.
  - **How to spot it:** search the code for lexicographic comparisons. Such comparisons give correct results when the
    code finds an extreme point, sorts, or orders points that lie exactly on one line. It is wrong for points that were rounded onto a line. To test such code, move single
    coordinates of an ordinary mesh by one rounding step, in both directions. Turned meshes don't show the fault.

## Two nearly parallel faces seem to cross at the edge that they share

- **Symptom:** the chamfer corner solver finds two ways for a corner, and the exact checker three. The missing way is valid.
- **Cause:** the two planes were only 0.0016 radians apart. The line in which they meet was computed 5e-8 beside their common edge, and the
  tolerance there was 2e-8. So the faces seemed to meet outside the edge.
- **Fix / technique:** the error of that line is the rounding error divided by the sine of the angle between the planes, so the tolerance has
  to be divided by it too (`Outline::shared_near` in `ops/chamfer/corner_region.cc`).

## Equal chamfers on a pyramid are refused, but only on the lattice

- **Symptom:** the chamfer corner solver refuses a convex corner with `TooManyPlanes`, although there is no limit for convex corners. A slightly
  different distance works. Of 3,000 regular pyramids with rounded corners, 283 were refused.
- **Cause:** on a regular pyramid, every chamfer passes through a single common point. With corners rounded to the lattice, they meet in several points a few
  steps apart. Those that round to the same lattice point became one and the others didn't, so an outline ran back along itself. The solver took
  the corner for one with several ways, which has the limit.
- **Fix / technique:** merging the points that share a cell isn't enough, since two close points can lie in neighbouring cells. If the
  outlines come out wrong, `find_convex` (`ops/chamfer/corner_search.cc`) tries again with 2, 4, 8 and 16 steps.
- **The outlines can also be right before rounding and wrong after it,** when points half a step apart are rounded to places in another order. Then the
  editor refuses, and `ops::chamfer` plans again with points up to 16 steps apart made one.
- **How to spot it:** besides random shapes, test regular shapes after rounding. Random corners almost never have more than three planes near one
  point. Turn the shape too: with equal chamfers at the tip of a tilted pyramid, 11 of 400 failed, but only 1 in 2,000 calls of a random
  sweep.

## A small chamfer doesn't fit, but a slightly larger one does

- **Symptom:** `ops::chamfer` on the lattice refuses two equal chamfers at one corner with `DegenerateLoop`, "a chamfer doesn't fit on this face". About one
  size in 250 is refused.
- **Cause:** three planes or more meet in one point there. The corner solver had two points 0.01 steps apart, on different sides of the boundary between
  two lattice cells, so it kept both. The planner then puts points exactly onto old edges, and both landed in the same place.
- **Fix / technique:** decide which points are the same after the last change of their coordinates, not before
  (`join_points` in `ops/chamfer/corner_join.cc`).
- **How to spot it:** increase the distances. An operator that refused for lack of room must still refuse. The sweep in `test_ops_chamfer_sweep` checks that.

## Two faces cross after a chamfer where opposite faces lie in one plane

- **Symptom:** on the lattice, `ops::chamfer` refuses an edge at the inner corner of a tower on an L with `FaceIntersection` or `DegenerateLoop`. It happens
  only in some turns of the body, and there only at some sizes.
- **Cause:** rounding turns the opposite faces against each other by about 0.0001. For the solver's exact coordinates, a face then has a strip that is
  0.006 steps wide, which is valid. After rounding, the strip can be inside out.
- **Fix / technique:** prefer ways without strips that are narrower than a rounding step (`Outline::simple` in
  `ops/chamfer/corner_region.cc`), but don't forbid them. The edge of a thin wedge has such strips and no other way. A tolerance for arithmetic errors, here 1e-11, isn't enough if the result is rounded to a lattice.
- **How to spot it:** print the new outlines with rounded coordinates, and look for three points in a row that nearly lie on one line and turn back.

## Two triangles of a corner patch lie on each other, and the solver says they only touch

- **Symptom:** `ops::chamfer` with the corner style `flat` or `square` refuses a body with `FaceIntersection`, although the corner solver found a patch
  that fits. It happens where several contact lines lie in one plane.
- **Cause:** two triangles with a common side were folded onto each other. Their planes differed by a rounding error, so the check for crossings
  (`Outline::meets`) saw two faces that share a side and nothing else.
- **Fix / technique:** compare the directions in which the two faces leave the common side. If they are the same within a rounding step, the faces
  lie on each other (`Patch::folded` and `Patch::covers_corner` in `ops/chamfer/corner_style.cc`).
- **How to spot it:** you will rarely see the fault with random corners, which seldom put two contact lines in one plane. Use cube corners with random whole distances
  (`test_on_each_other` in `test_ops_chamfer_style`).

## A chamfer leaves its plane beside a divided face

- **Symptom:** `ops::chamfer` on the lattice or with `float` returns a valid body, but one point of a chamfer is 5 to 80 steps off its plane. With `double` it is right. It happens at a vertex where an old
  edge divides a flat face, and only at some angles.
- **Cause:** the corner solver takes the line where the planes of the edge's two faces meet. Both faces are nearly one plane, and their normals come from rounded
  coordinates, so the direction of that line is rounding error. The point was right for the solver's line. It was then moved to the closest place on the real edge, and that isn't in the chamfer.
- **Fix / technique:** when you need a point on a real edge, compute the intersection of that edge with the other plane. Don't move a point there that was computed with another line
  (`Planner::along_edge` in `ops/chamfer/chamfer_plan.cc`). Afterwards, check the rounded point against everything that it should lie on (`Planner::in_place`).
- **How to spot it:** validation doesn't find it, because each face is still flat enough. Measure how far the new points are from planes that are computed from the old body. Use prisms
  with a divided top at many angles (`test_ops_chamfer_lattice`).

## An unfolded face loses length beside a very short edge

- **Symptom:** a patch of `ops::chamfer` has UVs that are too short by up to 0.04 units (float), although unfolding should keep lengths. It happens only beside a chamfer
  a few rounding steps wide.
- **Cause:** the face was unfolded with two directions: along the shared edge, and across it (`cross(normal, along)`). A short edge between rounded points can stand out of the
  face's plane, and then these two directions don't span that plane. The part of each distance that points out of it is lost.
- **Fix / technique:** take the direction across first, `unit(cross(normal, edge))`, and then `along = cross(across, normal)`. Both lie in the plane, whatever the edge is
  (`Mixer::of_patch` in `ops/chamfer/chamfer_values.cc`).
- **How to spot it:** test with one very narrow chamfer beside wide ones. If all are equally narrow, the lost lengths are as small as rounding.

## A dividing edge ends in the wrong place after its neighbor was moved

- **Symptom:** a chamfer corner in the middle of a straight edge has the right corners, but the outline of one face is wrong. It happens only if two dividing edges on one side end close to each other, or
  close to the same corner of the step. That was 6 of 6,000 random corners.
- **Cause:** a dividing edge that misses a corner by rounding is moved to end there. The face was then cut along the moved edge, and the next edge was tested against the outline that was left. That edge could now meet the cut instead of the contact
  line, or be moved to the new end of its neighbor.
- **Fix / technique:** when input is moved to nearby points, find all targets first, in the original outline. Only then start to change it (`Divider::divide` in `ops/chamfer/corner_divide.cc`).
- **How to spot it:** the random test `test_ops_chamfer_line` must draw half of its dividing edges within 0.002 of square. The test must also allow up to three edges on one side and compare whole outlines. A test with evenly spread angles will almost never reproduce the fault.

## A divided face makes the corner solver refuse an edge

- **Symptom:** `ops::chamfer` refuses a vertex in the middle of a straight edge with `BadCorner`, "an edge doesn't lie in the planes of its faces". Or an edge that divides a face ends in the wrong place. The failure appears on the lattice and
  with `float` at some angles only, and it has never appeared with `double`.
- **Cause:** the direction of the dividing edge was the cross product of the normals of its two faces. After rounding, these normals differ by a few 1e-4, so the direction was mostly rounding error, up to 0.019 off.
- **Fix / technique:** give all faces that count as one plane the normal of the largest one. Take the direction from the edge's own ends and put it into that plane (`Planner::make_straight` in `ops/chamfer/chamfer_plan.cc`).
- **A trap with the same cause:** distances that should be equal but differ by rounding have to be made equal along the whole line. Doing it at one vertex bends the chamfer, because its other end keeps the old distance.
- **How to spot it:** turn boxes with divided faces by random angles, and compare the refusals with those of `double` (`test_ops_chamfer_in_line_random`).

## A straight rim gives another chamfer on the lattice than with double

- **Symptom:** a chamfer that ends at the rim of an open sheet is up to 2 units off, or refused with "an edge doesn't lie in the planes of its faces". The failure needs lattice coordinates, a straight rim and particular angles.
- **Cause:** the plane between the two rim edges comes from their cross product. If they are in one line, that is only rounding error.
- **Fix / technique:** decide from the edges' lengths whether the rim is straight. Then use the line through the far ends as the direction of both edges, and turn the normals of both faces beside the rim so that the faces contain it
  (`Planner::corner_of` in `ops/chamfer/chamfer_plan.cc`).
- **A trap:** do not use the flatness of a lattice face to bound how far rounding turned the face. An exactly flat face can still have turned. `PlanFace::rounding` is the limit to use when two normals are compared.
- **How to spot it:** turn one sheet by 200 angles and compare the points with those of `double` (`test_ops_chamfer_rim`).

## A body far from the origin can't be built, or an edit ends in RegionsFailed

- **Symptom:** a valid closed body of size 10 at a distance of about 10^6 has no regions: `build_regions` fails with `DegenerateShell`, or
  `rebuild_regions` with `RegionsFailed` after an edit that worked (2026-12-31, the tests of `ubertopo.complex.chamfer`).
- **Cause:** `SignedVolume` (`topo/face_volume.h`) measures the volume from the origin. Its rounding grows with the cube of the distance, until the
  sign isn't certain any more. That begins at about 10^5 times the body's size.
- **Fix / technique:** move the body closer to the origin. A test that needs a failing rebuild can try turned boxes at 10^6.
