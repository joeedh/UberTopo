# Patch surfaces, trimming and intersection edges

Status: **draft v0.1** (2026-12-20). A design, not an implementation plan, and not reviewed by a
fresh context. Per `CLAUDE.md`, a plan written from it must be pressure-tested first.

Grounding: [research/surface-intersection.md](../research/surface-intersection.md).

## 1. Scope

In scope:

- tensor-product B-spline surfaces as face surfaces, with room for rational ones;
- trimmed faces on them;
- edges defined as the intersection of two surfaces;
- tolerant edges, for data whose faces only nearly meet.

Out of scope: curved Booleans (DEC-022 stays polyhedral), fillet and offset operators, and the
STEP and IGES readers, which come last (§10).

## 2. Owner direction (2026-12-20)

- An edge between two trimmed patches stores which branches and cuts of the intersection it is.
  The curve is evaluated on demand to a precision the user chooses. No high-degree
  polynomials are stored.
- Importing NURBS is likely: STEP and IGES first, with our own readers, at the end.
- Intersection is needed for later procedural work.

## 3. Principles

1. **Topology is certified once; evaluation only refines.** No tolerance changes the number of
   branches.
2. **Definitions are stored and hashed. Approximations are cached and aren't.**
3. The code refuses any result that it can't prove, and names the reason. No step guesses.
4. **Strict determinism.** The same inputs give the same bits on any machine and thread count,
   with no dependence on what was evaluated earlier.
5. **Unattended use is the normal case.** Generators run on worker threads and can't ask a user.
6. **A run part.** All of this works without coredcc (DEC-027).

## 4. What exists, and what is missing

| Need | Today | Gap |
|---|---|---|
| Surface interface | `SurfaceEval`, `SurfaceKindOps` | B-spline kind; knot creases in v |
| Trim loops | Loops, holes, pcurves (`graph2`, `segment2`) | A general 2D B-spline pcurve |
| Triangulation `T(f)` | Planar or axis-projected | **Faces that project onto no axis** (§6) |
| Editing surfaced faces | Mostly refused (`SurfacedFace`) | Split, imprint, holes, join |
| Procedural edge | None | Intersection curve kind (§7) |
| Tolerant edge | `.e.tol`, capped by `.g.max_edge_tol` | A certified check for general pcurves |
| Ray queries | Gap bound on heightfields only (OI-P4c-1) | A bound for patches |

## 5. Surface kinds

### 5.1 `bspline_surface`

- A new pool kind in `curves/`: two degrees, two clamped knot vectors, a grid of control
  points, and a `rational` flag with weights.
- **Version 1 accepts non-rational entries only.** The flag and the weights are in the
  serialized form from the start, so adding rational evaluation needs no format change.
- **Bounds:** positions from the control hull, derivatives from the derivative control nets,
  with rounding allowances as in `curves/error_bound.h`.
- **Normal cones** for the loop test (§7.3) come from the derivative nets. This is a new
  method on `SurfaceEval`, `normal_bound(box)`. A kind that can't bound its normals returns
  "unknown", and the intersector refuses it.
- **Creases:** interior knots of full multiplicity make the surface C0. A face may not span
  one. The constructor splits the patch there, so no crease handling is needed in v.
- **Refused:** self-intersecting patches and patches with a vanishing normal in the interior.
  Proving either is an open item (OI-NS-4).

### 5.2 Analytic kinds

- Cylinder, cone, sphere, torus and surface of revolution, as their own kinds.
- They give exact intersections in the common cases (§7.6) and don't depend on rational
  B-splines.
- Plane stays implicit, as now.

### 5.3 Periodic surfaces and poles

The core model has no seam edges, and a closed periodic surface is a loopless face. So:

- a periodic kind reports its period, and loops live in the unwrapped parameter plane, with a
  winding number per direction;
- a pole (a parameter edge collapsed to a point) is a property of the kind, not a degenerate
  B-rep edge;
- an importer that meets a seam edge removes it by joining the two sides.

## 6. Faces that project onto no axis

This is the largest change. Radial order, regions, winding numbers, contacts, the face BVH and
the validator all read `T(f)`.

**Design: a third face class, "parametric".**

- Its `T(f)` is a triangulation in (u, v), lifted to 3D by evaluating S.
- Loops are flattened through their pcurves into (u, v). Shared edges contribute the same 3D
  points to every face on them.
- Interior points are added until the gap between `T(f)` and S has a certified bound below
  `.g.skeleton_tol`. `interior_samples` already provides the hook.
- The bound is stored with the face, so queries can report it.

Consequences:

- Exact predicates decide about `T(f)`, not about S. Curved faces already have the same
  limit, but the differences between `T(f)` and S now matter more.
- **Two faces closer together than the tolerance can cross in `T(f)`.** The validator
  refines both before reporting a contact. If they still cross at the refinement limit, it
  reports that the geometry is unresolved at this tolerance, not that the topology is wrong.
  Accepted by the owner (2026-12-20).
- **A face that closes on itself** can't be bounded by a single `T(f)` projection test. The
  self-contact check runs on the 3D triangles.

Rejected alternative: cutting every curved face into axis-projectable pieces. It would put
edges into the model that the user didn't draw, and they would move when the surface does.

## 7. Intersection edges

### 7.1 The stored entry

A new curve kind, `ssi3`, whose entry holds:

- references to two surface entries;
- an ordered list of **certified segments**, each with:
  - a parameter box on each surface;
  - a unit vector P and the range of x·P;
  - a coarse guess in each surface's parameters;
- the **certificate**: proved, or declared by construction (§7.5).

- The entry's size depends on the shape of the branch, never on a requested precision.
- Each entry holds one arc of a branch, and the arc has no singular point inside. Singular points and branch
  ends are vertices, so which branch an edge lies on is fixed by its own boxes.
- **Cuts** are not stored in the entry. They are the edge's `.e.range` on the arc, so splitting
  an edge shares the entry, as curved edges do now.

### 7.2 Parameterization

- Within a segment, t advances with x·P: t = t_k + (x − x_k)·P_k.
- t is continuous and increasing along the arc, and depends on no tolerance.
- A closed branch needs at least two segments and at least one vertex.

### 7.3 Building it

```
intersect(surface A, box A, surface B, box B, options) -> status, branches, vertices
```

1. Subdivide the pair of boxes, dropping pairs whose bounds don't overlap.
2. For each surviving pair, apply the normal-cone test (research §4.1). A pass proves there is
   no loop or singular point, and gives P.
3. Find the points where each patch's boundary crosses the other surface, and prove each is
   unique with a Krawczyk test.
4. Connect them in order of x·P, and join segments across neighbouring pairs.
5. If any pair still fails at the depth limit, the intersection call reports an **unresolved** status.

The subdivision order and the choice of P are fixed rules, so the entry is bit-reproducible
and interns correctly.

### 7.4 Evaluating it

- `ssi3` implements `CurveEval<3>`. Segment joints are special parameters.
- `eval` solves A = B with x·P = x(t) from the stored guess, and accepts only a root proved to
  lie in the segment's boxes.
- **Precision:** `eval` always converges to the floor `double` allows, and `eval_error` reports
  it. The user's precision controls sampling: flattening and spline fitting take a tolerance,
  as they do for every curve kind. So no new interface is needed.
- **Derivatives:** r′ = T / (T·P) with T = n_A × n_B; higher orders by implicit
  differentiation.
- The code gets pcurves by reading the (u, v) values of the same solve. A coedge on an `ssi3` edge stores no pcurve. The design thereby
  extends `implicit_pcurves` from a property of the surface kind to a property of the
  surface and curve pair.
- **Validation:** the edge lies on both surfaces by construction, so the check is that the
  entry's two references match the faces' surfaces.

### 7.5 Tangent and singular cases

The normal-cone test can't pass at a tangency. In order of preference:

1. **Declared contact.** The operator that makes a smooth join (fillet, sweep, pipe elbow)
   already knows the contact curve. It stores that curve with the certificate "declared", and
   the validator checks position and normal agreement to the edge tolerance.
2. **Analytic pairs** (§7.6), which have closed forms, singular cases included.
3. **Fallback to a tolerant edge** (§8), when the caller asks for it.
4. **Refuse**, with the report of §7.8. The owner accepted refusing undeclared tangent cases
   (2026-12-20).

Overlapping surfaces are detected only when both faces name one surface entry. Otherwise the
call is unresolved. A general singular-point solver is not part of this design.

### 7.6 Analytic pairs

Plane, sphere and coaxial pairs give lines and circles; plane with cylinder or cone gives
conics. These are stored as ordinary curve kinds, not `ssi3`. Other quadric pairs can be added
later from the published exact parameterizations.

### 7.7 When a surface changes

Pool entries are immutable, so a changed surface is a new entry and the edge must be computed
again. The generator or operator does that, and assigns persistent IDs from the two faces'
IDs and a branch key. Keeping IDs when branches appear, vanish or merge is open (OI-NS-2).

### 7.8 Feedback to generators

**Owner (2026-12-20):** giving generators feedback is acceptable in general, and fillet systems
will need it. A refusal or unresolved result is therefore data a caller can act on, not only an
error.

- **Status:** ok, or unresolved or refused with a named reason: tangential, overlap, singular
  point, depth limit, faces closer than the tolerance, unsupported surface.
- **Where:** the parameter boxes on both surfaces, and a 3D box.
- **How close:** what could be measured there, as bounds: the gap between the surfaces, the
  angle between their normals, the depth reached.
- **Partial results:** the branches that were certified, marked as incomplete. They are for
  diagnosis and are never written into the model.
- **Retrying** is the caller's decision, for example with another fillet radius or by declaring
  a tangent contact. The intersector never changes its inputs.
- **Deterministic:** the same inputs give the same report, so a generator that reacts to it
  stays reproducible.

A fillet operator needs this to say why a radius doesn't fit: the rolling surface leaves a face,
or meets another one without a clean crossing.

## 8. Tolerant edges

- A stored 3D curve, a pcurve per face, and `.e.tol` bounding their disagreement. This is how
  daylight edges work (DEC-024 D6).
- Needed from the start as the fallback in §7.5, and later for import.
- Import will need tolerances above `.g.max_edge_tol`'s default. That is a per-file setting,
  not a change of default.

## 9. Operators

Plain functions over `Editor<C>`, per DEC-027:

- **intersect and imprint:** run §7.3, then split both faces along the branches;
- **trim:** imprint, then delete the unwanted side.

Both do their 2D work in (u, v), so the `SurfacedFace` refusals of `split_face`, `imprint`,
`add_hole`, `join_faces` and `weld` must be lifted for parametric faces.

## 10. Order of work

1. Analytic pairs.
2. Plane ∩ heightfield, which exercises certification and `ssi3` on an existing surface.
3. `bspline_surface` and parametric faces.
4. Transversal patch intersection, imprint and trim.
5. Declared tangent contacts.
6. Singular cases and rational surfaces, as procedural work needs them.
7. STEP and IGES readers, gap repair and stitching.

Steps 3 and 4 reverse earlier advice against a general intersector
([cad-kernels/representations.md](../research/cad-kernels/representations.md)). The design reverses the advice because of the owner's
two requirements, import and procedural intersection. A decision entry belongs
in `decisions.md` when the owner approves this design.

## 11. Testing

- Pairs built from known intersections, with many small loops and near-tangent cases.
- Properties: points lie on both surfaces within the reported bound; topology is unchanged by
  subdivision order, tolerance or a rigid motion; entries are bit-identical across thread
  counts.
- Refusals are tested as carefully as successes: every degenerate case must return its reason.
- Third-party kernels serve only as offline oracles.

## 12. Open items

- **OI-NS-1:** how much does certification cost per edge? Measure at step 2, before step 4 is
  planned.
- **OI-NS-2:** IDs and attributes when branches change.
- **OI-NS-3:** explicit rounding allowances or interval arithmetic for the normal-cone and
  Krawczyk tests? Interval arithmetic would go into litestl.
- **OI-NS-4:** the design has no method yet to prove that a patch is regular and doesn't intersect itself.
- **OI-NS-5:** `CurveEval` allows derivatives to order 6. How many does `ssi3` have to give?
- **OI-NS-6:** which generators need intersection first? Fillet systems are one that will need
  its feedback (§7.8).
- **OI-NS-7:** does `T(f)` at one fixed tolerance serve parts whose sizes differ by orders of
  magnitude?
