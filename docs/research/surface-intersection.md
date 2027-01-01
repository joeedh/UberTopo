# Certified surface–surface intersection

Research, 2026-12-20. Not scheduled, and no decision has been taken.

This research studies a design that the owner proposed. A B-rep edge between two trimmed
patches stores that the edge lies on the intersection of the two surfaces, plus whatever is
needed to pick the right branch. The curve itself is computed only when asked for, to the
precision asked for.

## 1. Conclusions

- The design is sound, and it has a direct precedent: Hohmeyer's "exact intersection curve"
  object (1992).
- **Certify the topology once, when the edge is created.** Later evaluation only refines.
  Never let a precision request change the number of branches.
- **Transversal intersections can be certified with known methods.** A normal-cone test proves
  that a pair of sub-patches has no loop and no singular point, and it also yields a
  parameterization that doesn't depend on precision (§4).
- Tangential and singular contact causes the most difficulty. Recent work handles such
  contact by implicitization and resultants, at a high computing cost. Refuse it at first, and
  cover intentional tangency (fillets, smooth joins) by construction instead (§6).
- "Any precision" means down to what `double` supports at that point. The evaluator must
  report the bound it achieved.
- No published method found here is at once certified, complete for all degeneracies and
  cheap.

## 2. What "certified" has to mean

Each property is a separate guarantee, and many methods give only some of them.

| Property | Statement |
|---|---|
| Completeness | Every component is found, including small closed loops and isolated points |
| Isotopy | The stored branch graph has the topology of the true intersection |
| Identity | A parameter value names one point, whatever precision was requested |
| Accuracy | The returned point is within a proved bound of the true curve |
| Consistency | Both faces, and the edge's end vertices, agree on the same points |
| Honesty | A case that can't be proved is reported as unresolved, never guessed |

## 3. Families of methods

| Family | Idea | Strength | Weakness |
|---|---|---|---|
| Marching (tracing) | Step along the tangent n₁ × n₂ | Fast, accurate | Needs a start point on every component; can jump branches; fails near tangency |
| Lattice | Intersect isoparametric lines of one surface with the other | Simple | A coarse lattice misses loops |
| Subdivision | Split until boxes separate or pieces are simple | Can be complete | Slow near tangency; connecting the pieces near singular points is hard |
| Algebraic | Implicitize one surface, analyse the plane curve in the other's parameters | Can classify singular points | High degree, expensive, numerically delicate |
| Hybrid | Subdivision or algebra for topology, tracing for points | What practical systems do | Only as certified as the topology step |

The design here is a hybrid: subdivision for topology, then a solver inside proved boxes for
points.

## 4. Loop detection and precision-independent parameterization

### 4.1 Hohmeyer's criterion

Let N₁ and N₂ be sets containing all normals of two C¹ patches. Suppose vectors P₁ and P₂
exist with:

- P₁·n₁ > 0 and P₁·n₂ < 0, and
- P₂·n₁ > 0 and P₂·n₂ > 0, for all n₁ ∈ N₁, n₂ ∈ N₂.

Then (Hohmeyer 1992, theorem 4):

- the intersection is a set of curves and points, never an area;
- no curve closes into a loop or has a singular point;
- isolated points lie only on patch boundaries;
- with **P = P₁ × P₂**, the tangent of the intersection curve, T = n₁ × n₂, satisfies
  T·P > 0 everywhere.

The last line is the useful one:

- All components are found from boundary-curve-against-surface intersections, because nothing
  can hide in the interior.
- x·P increases strictly along each curve, so it is a parameter. It depends only on the stored
  vector, not on any tolerance.
- Points are ordered by x·P. With exactly two boundary hits there is exactly one curve.

The criterion needs only bounds on position and on the Gauss map (the set of normals), so it
isn't specific to NURBS. Related earlier tests: Sinha; Sederberg and Meyers (1988), which
bounds normals with cones.

The test fails whenever the surfaces have parallel normals somewhere in the pair of boxes. At
a true tangency, subdivision then never succeeds. A test that fails means "not proved", not
"there is a loop".

### 4.2 His stored curve object

- The two sub-patches.
- The parameterization vector P.
- A guess curve in each surface's parameter space.
- The two end points.

To evaluate at t, solve the two surfaces against the plane x·P = t, starting Newton from the
guess curves. The theorem guarantees that the solution in that pair of boxes is unique.

This is the owner's design. One gap for us: in floating point, Newton can leave the boxes, so
the step needs a certified check (§5).

### 4.3 Other parameterizations

| Choice | Problem |
|---|---|
| Arc length | Its value changes with the precision it was computed at |
| A parameter of one surface | Fails where the curve turns back in that parameter |
| Fitted spline parameter | Belongs to the cache, not to the definition |
| Planes normal to chords between stored marked points | Workable; needs its own uniqueness proof per chord |
| x·P per certified segment | Recommended: proved monotone by the test that certifies the segment |

## 5. Certifying points and arcs

- A square system has as many equations as unknowns. **Interval Newton and Krawczyk tests**
  can prove that such a system has exactly one solution in a box. The tests apply to a curve
  point at parameter t, because the two surfaces give three equations and the plane at t gives
  a fourth, in four unknowns.
- **Certified path tracking** repeats the test along the curve. Burr, Byrd and Lee (2025) build
  an isotopic approximation of one component of a smooth implicit curve, with a tube around it,
  and terminate on every regular curve. It does not find the other components.
- **Validated ODE tracing** (Mukundan and others, 2004) integrates the curve with guaranteed
  error bounds, building on Grandine and Klein's differential-algebraic formulation. Read as
  an abstract only.
- **Projected polyhedron solvers** (Sherbrooke and Patrikalakis, 1993) isolate all roots of
  Bernstein polynomial systems, with an interval variant. They fit start points and
  characteristic points.

## 6. Degenerate cases

| Case | Example | Suggested handling |
|---|---|---|
| Tangent along a curve | Fillet meeting a wall, pipe elbow joining a pipe | Declare it at construction: the constructor knows the contact curve |
| Isolated touching point | Sphere resting on a plane | Analytic pairs by formula; otherwise refuse |
| Crossing branches | Equal-radius cylinders | Analytic pairs by formula; otherwise refuse, later a singular-point solver |
| Overlapping area | Two patches cut from one surface | Detect shared surface entries; otherwise refuse |
| Tangency at a patch boundary | Two patches joined smoothly | Declare it at construction |
| Near-tangency | Grazing surfaces | Succeeds in principle, but cost and error grow; cap the depth and refuse |
| Self-intersecting patch | Offset past the radius of curvature | Refuse when the surface is accepted |

- Designed models often contain these contacts. A designer chose them, so UberTopo cannot
  perturb the geometry to remove them.
- UberTopo already has a route for "true by construction": `SurfaceKindOps::structural_edge`
  (`curves/surface.h`), used for road borders.

## 7. Methods that handle singular cases

- Yang, Jia and Yan (2023) published a method for B-spline intersection with guaranteed
  topology. The method:
  - Implicitizes one surface with moving planes and a Dixon matrix, determines the topology of
    the resulting plane curve from critical, boundary and auxiliary points, clips it to the
    patch domains, then traces.
  - Covers crossing singularities, tangent points and curves, high-order contact, isolated
    points and boundary intersections.
  - Compares against OpenCASCADE, ACIS and SISL.
  - The authors name computing cost as the limitation.
  - Read from the slides' text only; the paper and timing tables were not read.
- Hass, Farouki, Han, Song and Sederberg published the following work in 2007.
  - Proves a topology resolution for two polynomial or rational patches, and splits both
    domains into paired rectangles, each pair holding one monotone segment.
  - The proof assumes that the lower-dimensional polynomial systems can be solved to any
    precision, and that singular points are isolated.
  - Meant as input to perturbing the surfaces so that they agree exactly with a chosen curve.
- **Hohmeyer (1992)** finds all curves when there is no singular point, and otherwise finds and
  reports at least one. Chapter 6 adds auxiliary equations to locate singular points faster.
- **Gao, Lin and Li (2026)** recover topology from subdivision point clouds with the Mapper
  method. The claim of correctness rests on experiments, not proof.

## 8. Exact special cases

- Plane ∩ plane, plane ∩ sphere, sphere ∩ sphere and coaxial surfaces of revolution give lines
  and circles. Plane ∩ cylinder and plane ∩ cone give conics.
- Any two quadrics with rational coefficients can be parameterized exactly (Dupont, Lazard,
  Lazard and Petitjean, 2008, three parts).
- These cover most tanks, pipes and domes, including their singular cases. They should bypass
  the general solver.

## 9. Alternatives to a procedural edge

| Approach | What is stored | Trade-off |
|---|---|---|
| Procedural edge (this design) | Surfaces, branch data | Exact definition; needs a solver at evaluation |
| Fitted curve with a tolerance | An approximating curve and pcurves | Simple and fast; on neither surface. UberTopo's daylight edge does this (DEC-024 D6) |
| Perturb the surfaces | New control points and an exact curve | Watertight, but changes the designer's surfaces (Song and others 2004) |
| Convert to watertight T-splines | Untrimmed T-spline | No trims left, but approximate (Sederberg and others 2008) |
| Tessellate first | Polyhedra | Exact Booleans already exist (DEC-022); curvature is gone |

Parasolid is reported to have a procedural intersection-curve type: chart points, the two
surfaces and a rule for tangents and parameterization. The source is a 2010 blog comparing
kernels, not Parasolid's documentation.

## 10. Proposed shape for UberTopo

This section is a proposal, not a finding from the literature.

### 10.1 Three layers

1. **Topology** (certified once): branches, end vertices, singular vertices.
2. **Definition** (stored, hashed): see §10.2.
3. **Approximations** (cached, never hashed): the edge is approximated by splines and polylines
   at a tolerance, much as `curves::ApproxCache` does for curves.

### 10.2 What an edge's curve entry stores

- References to the two surface pool entries.
- A list of certified segments, each with:
  - a parameter box on each surface;
  - the vector P and the range of x·P;
  - a coarse guess in each surface's parameters.
- The certification status: proved, or declared by construction.

The entry grows with the number of segments, not with the requested precision. A closed loop
needs at least two segments, since x·P cannot increase all the way around.

### 10.3 Fit with the existing interfaces

- It would be a new curve kind implementing `CurveEval<3>` (`curves/curve.h`), with the
  segment joints as special parameters.
- `eval`: certified solve in the segment's boxes.
- `deriv_bound`: r′ = T / (T·P), and higher orders follow by implicit differentiation. The
  bounds need a lower bound on T·P over the box, which grows poor near tangency. Orders up to
  `kMaxEvalDeriv` = 6 need checking.
- The pcurves are the same solve read in (u, v), so they need no separate definition. They
  would use the same parameter as the edge, as the current pcurve rule requires.
- A vertex where the curve meets a third surface is a three-surface solve.
- Both faces must tessellate from the same cached samples.

### 10.4 Determinism and identity

- The definition must be bit-identical across machines and thread counts, because pool
  entries are interned by hash. Fix the subdivision order and the choice of P.
- A result must not depend on what was asked before: no warm start from a previous query.
- When a surface is edited, the intersection is computed afresh. Matching old edges to new
  ones, so IDs and attributes survive, is a separate problem (not surveyed here).

### 10.5 Suggested order of work

1. Exact analytic pairs (§8) as ordinary curve kinds.
2. Plane ∩ heightfield, a real need (shorelines) with one piecewise bicubic surface. It
   exercises certification, storage and evaluation on a small scale.
3. Transversal non-rational patch pairs; everything else refused with a named reason.
4. Declared tangency from constructors such as fillet and sweep.
5. Singular points, then rational surfaces, only if a use needs them.

Earlier research advised against building a general NURBS intersection engine
([cad-kernels/representations.md](cad-kernels/representations.md)). Steps 3 to 5 would reverse
that advice and need the owner's decision.

### 10.6 Testing

- Surface pairs built from known intersections, including many tiny loops and near-tangencies.
- Property tests: points lie on both surfaces within the reported bound; counts and topology
  don't change with tolerance, subdivision order or a rigid motion.
- A third-party kernel only as an offline oracle, never linked (CLAUDE.md).

### 10.7 Imported NURBS (expected, owner 2026-12-20)

The owner expects to import NURBS. That changes the priorities above.

- **Imported edges are not procedural intersection edges.** A trimmed model arrives with its
  trim curves already approximated, and neighbouring faces agree only within a tolerance. The
  true surfaces may miss or overlap each other there, so there may be no intersection to certify.
- **So import needs a tolerant edge:** a stored curve, a pcurve per face, and a recorded bound on
  how far they disagree. This is the fitted-curve row of §9, and it extends the per-edge
  `.e.tol` we have.
- **Import doesn't need an intersector.** It needs rational B-spline curves and surfaces with
  certified bounds, trimmed faces with inner loops, periodic seams and collapsed edges
  (poles), shared-edge tessellation, and checking and repair of gaps.
- **Rational surfaces move up.** Imported cylinders, spheres and fillets are commonly rational,
  so import can't start without them, whether or not §10.5 has reached rational surfaces.
- **The intersector is needed only for editing:** trimming or combining imported patches. An
  untouched imported edge stays tolerant; a re-trimmed one becomes procedural.
- **Tangent joins will be common** in imported models, and nothing declares them. They stay
  tolerant edges. Re-intersecting along one is refused until singular cases are handled.
- **File parsing:** our own readers (see below).

**Formats and later needs (owner, 2026-12-20):** STEP and IGES first. Intersection will be
needed later, for procedural work.

- STEP can carry the solid's topology. IGES files often hold loose trimmed surfaces, so expect
  to stitch faces together on import.
- Procedural generation runs unattended, on worker threads and in batches. A refused
  intersection there is a generator failure, not something a user can fix. So generators should
  declare tangent contacts, use the exact pairs of §8 where they can, and have a defined
  fallback to a tolerant edge.
- Cost per edge (OI-SSI-3) and determinism (§10.4) matter more than in interactive trimming.

**Order and readers (owner, 2026-12-20):** we write our own STEP and IGES readers, and import
comes last. §10.5 stays the order of work, with import after it. Rational surfaces, tolerant
trimmed faces and gap repair are needed only when import starts, but the surface and edge
representations built before then should leave room for them.

## 11. Open questions

- **OI-SSI-1:** which pairs of surface types does UberTopo need to intersect? The project
  expects to import NURBS (§10.7). It has not yet decided whether imported models must be
  re-trimmed or combined, or only viewed, queried and simulated.
- **OI-SSI-2:** is refusing tangential contact acceptable to users of the trim operation?
- **OI-SSI-3:** how much does certification cost per edge? Not measured, and no source read
  here gives figures we can reuse.
- **OI-SSI-4:** how should the normal-cone and Krawczyk tests bound their rounding errors?
  UberTopo's curve code uses explicit rounding allowances, not interval arithmetic.
- **OI-SSI-5:** how does an edge behave when its surfaces move during interactive editing?

## 12. Sources and how far each was read

| Source | Read |
|---|---|
| M. E. Hohmeyer, *Robust and Efficient Surface Intersection for Solid Modeling*, PhD thesis, UCB/CSD-92-681, 1992. [PDF](https://www2.eecs.berkeley.edu/Pubs/TechRpts/1992/CSD-92-681.pdf) | Abstract, contents, loop theorem, curve object, start of singularities |
| J. Hass, R. Farouki, C. Y. Han, X. Song, T. Sederberg, "Guaranteed consistency of surface intersections and trimmed surfaces…", *Adv. Comput. Math.* 27, 2007. [PDF](https://www.math.ucdavis.edu/~hass/Research/Papers/GeomDesign/Consistency.pdf) | Parts |
| J. Yang, X. Jia, D.-M. Yan, "Topology Guaranteed B-Spline Surface/Surface Intersection", *ACM TOG* 42(6), 2023, doi:10.1145/3618349. [Slides](https://yangjieyin.github.io/homepage/ACMTOG2023/SIGA23-slides.pdf) | Slide text only |
| M. Burr, M. Byrd, K. Lee, "Certified algebraic curve projections by path tracking", ISSAC 2025. [arXiv](https://arxiv.org/abs/2502.05357) | Abstract and introduction |
| C. Gao, H. Lin, G. Li, "Topology Understanding of B-Spline Surface/Surface Intersection with Mapper", 2026. [arXiv](https://arxiv.org/abs/2604.12631) | Abstract, introduction, related work |
| H. Mukundan, K. Ko, T. Maekawa, T. Sakkalis, N. Patrikalakis, "Tracing surface intersections with validated ODE system solver", 2004 | Search excerpt |
| T. Grandine, F. Klein, "A new approach to the surface intersection problem", *CAGD* 14, 1997 | Through citing works |
| T. Sederberg, R. Meyers, "Loop detection in surface patch intersections", *CAGD* 5, 1988 | Through citing works |
| N. Patrikalakis, T. Maekawa, W. Cho, *Shape Interrogation*, [hyperbook](https://web.mit.edu/hyperbook/Patrikalakis-Maekawa-Cho/) | Contents and one section introduction |
| L. Dupont, D. Lazard, S. Lazard, S. Petitjean, "Near-optimal parameterization of the intersection of quadrics" I–III, *J. Symbolic Comput.*, 2008. [Part I](https://hal.archives-ouvertes.fr/inria-00071229) | Search excerpt |
| X. Song, T. Sederberg and others, "Linear perturbation methods…", *CAGD* 21, 2004 | Through Hass and others |
| T. Sederberg and others, "Watertight trimmed NURBS", *ACM TOG* 27, 2008 | Search excerpt |
| [Open CASCADE notes](https://opencascade.blogspot.com/2010/10), 2010 (kernel data models) | Page summary |

Not surveyed: Krishnan and Manocha (1997) beyond its abstract, Bartoň and Elber's no-loop
tests, and the documentation of ACIS, Parasolid and STEP.
