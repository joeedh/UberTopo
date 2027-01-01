# Fillets, chamfers and blends

Status: **draft v0.2** (2026-12-29). This is a design, not an implementation plan, and no fresh
context has reviewed it. A plan written from it must be pressure-tested first (`CLAUDE.md`).

## 1. Scope

- Chamfers and rolling-ball fillets on B-rep edges, **including their corners**.
- This is for the exact model. Rounding that only affects rendering stays a separate, visual
  step ([research §4](../research/cad-kernels/booleans-and-operations.md)).
- Out of scope for now: variable radius, blends that run past the end of a face or swallow a
  neighbouring face, and edges with other than two faces.

## 2. Owner direction (2026-12-29)

> "we don't need to convert the blend/fillet to nurbs at all unless requested by the user, the
> brep can store both"

> "I'd like blends reasonably early; I'd like to solve all the corner cases sooner rather then
> later."

> On a three-chamfer corner, point or flat triangle: "presumably both should be allowed?"

> On keeping each blend as an editable feature: "yes".

> On the material of a blend face: "it should be user-settible to automatic, sidea, sideb, or a
> custom material."

## 3. How blends are stored

### 3.1 Surfaces

| Blend | Face surface |
|---|---|
| Chamfer between planes | none (planar face) |
| Fillet on a straight edge between planes | `cylinder` |
| Fillet on a circle between a plane and a coaxial surface | `torus` |
| Chamfer on such a circle | `cone` |
| Fillet corners | `sphere`, `torus` or `corner` (§5) |
| Fillet on any other edge | `blend` |

- Each is an entry in the geometry pool, registered as a `SurfaceKindOps`.
- A NURBS face that is a plane or a cylinder within tolerance can be recognised as one and blended
  analytically.
- **Conversion happens only on request.** Cylinders, cones, tori and spheres convert exactly to
  rational B-splines (the NURBS design's first version is non-rational only, so this waits for
  rational support). `corner` and `blend` surfaces are fitted to a tolerance the user gives, and
  the result reports the error.

### 3.2 New kinds

- **`cylinder`:** origin, unit axis, reference direction, radius. u runs along the axis and v is
  the angle. Derivative bounds are closed-form. A concave fillet uses the same entry with the
  face's `Reversed` flag set as needed.
- **`circle3`:** a circular arc curve. Every fillet needs it
  ([05 §4](core-data-model/05-geometry-pools.md) lists it as `CircularArc`, not built).
- **`ellipse3`:** an elliptical arc, for mitres (§5.2) and ends cut at an angle.
- **`sphere`, `torus`, `cone`:** as the names say.
- **`corner`:** a smooth patch over a loop of boundary curves, tangent to the neighbouring faces
  (§5.4).
- The **`blend`** entry (later) will store the two support surfaces, the radius and the side of each surface. Its contact and
  centre curves are computed, like `ssi3` edges. The hard part is certified derivative bounds.

### 3.3 Editable features

- Each blend operation leaves a **feature record**:
  - chamfer or fillet, the edges (by their IDs from before the blend), and the radius or
    distances;
  - the corner style and the material setting, with any per-edge or per-corner overrides;
  - the removed vertex positions, so that removing the blend restores the edge bit for bit.
- The record is an interned entry in the pool store. A new face column refers to it from every face
  the operation made, so unused records are collected like other geometry.
- **Changing a feature** removes the blend and applies it again, in one transaction. The faces are
  extended back to their sharp edge. Edits elsewhere on the body are kept.
- If later edits have cut the blend faces, the change is refused with that reason.
- In a procedural graph the blend node is already the editable feature. The record serves bodies
  that are edited directly.

## 4. The operators

- Plain functions in `ops/` over `Editor<C>` (DEC-027). coredcc commands only check inputs and
  call them.
- Inputs: a body, a set of edges, a radius (fillet) or one or two distances (chamfer), a corner
  style and a material setting.
- A selected edge can carry its own radius or distances.
- The call is one transaction. If any edge or corner can't be blended, nothing changes.
- A graph's bodies are finished values, so the graph node makes a new body.

### 4.1 Steps

1. Check the selected edges and group them into chains and corners.
2. Solve every corner and contact line before changing topology, so that a refusal costs nothing.
3. Put new vertices on the neighbouring edges and split the support faces along the contact lines.
4. Remove the strips and old edges, and trim the end faces.
5. Make the blend and corner faces. For fillets, set surfaces and pcurves with
   `set_face_surface`.
6. Derive the new elements' persistent IDs from the old edges' and vertices' IDs.

A fillet on a straight edge between planes has its contact lines r·tan(θ/2) from the edge, where θ
is the angle between the faces' normals. At a 90° edge that is r.

### 4.2 Material

| Setting | Meaning |
|---|---|
| `automatic` (default) | If both sides match, that material. Otherwise the side with the larger area before blending; a tie goes to the face with the smaller ID. |
| `side A` | The material of side A |
| `side B` | The material of side B |
| custom | A named material. Generators name materials by meaning. |

- **Side A** is the face on the left when walking a chain of edges, seen from outside, from its
  end with the smaller ID. A caller can instead name a face, and that face's side is A.
- **Edges in one straight line** share their side A. `automatic` compares the areas of the line's
  whole sides (owner, 2026-12-31). So a vertex in the middle of an edge, or a divided face beside
  it, doesn't change the material
  ([rules](../plans/2026-12-30-chamfers/remaining-corners.md#side-a-and-the-distances)).
- **Corner faces** under `automatic`, `side A` or `side B` take the material that most of the
  adjoining blend faces have, with ties going to the larger total area. A corner can be overridden.
- Other face attributes and the UV layout follow the same source face.

### 4.3 Refusals

A refusal names the reason and the edge or vertex and, where it can, the largest radius that would
fit ([NURBS design §7.8](nurbs-surfaces.md)).

- An edge doesn't have exactly two faces, or its faces are parallel.
- A contact line leaves its support face, or crosses a hole or another blend.
- Something a later stage of §7 adds is needed.

## 5. Corners

A corner is a vertex that a selected edge reaches. What it needs depends on how many of its edges
are selected, whether they are convex or concave, the radii, and the angles.

### 5.1 Chamfers

Between planar faces, chamfer corners need only planes. A cone chamfer on a circular edge leaves
conic cuts at a corner.

- **A chamfer's plane** is fixed by its two distances on the edge's own two original faces. Other
  chamfers never change it, so there is no order of chamfers.
- **A corner** joins the planes around the vertex, each used once. Convex, concave and mixed corners all follow the same rule. If several ways are valid, the one with the shortest new edges is taken
  (owner, 2026-12-30), and the user can choose another. The
  [chamfer plan](../plans/2026-12-30-chamfers.md) has the rules.
- **At the rim of an open sheet,** a chamfer ends on the rim edges. They get shorter or longer, and a new
  rim edge joins their ends. An edge that is itself part of the rim can't be chamfered
  ([as built](../plans/2026-12-30-chamfers/remaining-corners-as-built.md#step-3-open-sheets)).
- **If several groups of faces touch only in a vertex,** each group is chamfered as if it were alone. The
  vertex stays if a group without a chamfer uses it, or if a new point is in the same place
  ([as built](../plans/2026-12-30-chamfers/remaining-corners-as-built.md#step-4-several-fans)).
- **Rare corners have no way.** They are refused by name and logged (owner, 2026-12-30).
- **Corner style `point`** (default if all chamfered edges are convex or all concave): nothing more.
- **Corner style `flat`:** a flat patch through the points where the contact lines meet on each
  original face. With three edges there are three points. With more, the points may not share a
  plane, and the corner is then made of triangles. The chamfers end at the patch, so they can't cut
  its points away. If the patch doesn't fit, the corner uses the `point` style, and the operator
  reports it.
- **Where convex and concave edges are chamfered,** the operator uses `flat` unless told otherwise (owner, 2026-12-30). The
  [corner styles](../plans/2026-12-30-chamfers/corner-styles.md) have the rules and a third style, `square`.

### 5.2 Fillets with closed forms

| Edges at the vertex that are filleted | Condition | Result |
|---|---|---|
| One of three | end face at right angles | arc end |
| One of three | end face at an angle | `ellipse3` end |
| Two, both convex or both concave | equal radius and equal dihedral angles | mitre along an ellipse |
| Two, both convex or both concave | equal radius, unequal dihedral angles | two elliptical arcs and a short sharp edge |
| Three, all convex or all concave | equal radius | `sphere` patch bounded by three arcs |
| Three, one of the other convexity | that edge perpendicular to the face opposite it; the other two radii equal | `torus` section |
| Three, all alike | one edge perpendicular to the face opposite it, with a radius larger than the other two, which are equal | `torus` section |

- The face opposite an edge is the third face at the vertex, the one that doesn't touch the edge.
  The angle between the edge's own two faces is free, so every top corner of an extruded prism
  qualifies for a torus case.
- The torus cases work by filleting one edge first. The other two then roll along a line, an arc
  and a line, and the arc gives the torus. For radius R on the first edge and r on the others, its
  major radius is R + r when the first edge has the other convexity, and R − r when all are alike.
- **Order is part of the result.** The operator uses a fixed order (other convexity first, then
  largest radius first), so the same inputs give the same corner.
- A run of edges that are already tangent to each other is blended as one chain.

### 5.3 Fillets without closed forms

- Unequal radii that the table doesn't cover, including three different radii. Two filleted
  edges alone can also take the sharp mitre of §5.4.
- Two edges of opposite convexity.
- Torus cases where the first edge isn't perpendicular to the face opposite it.
- More than three edges at a vertex, unless one sphere happens to touch every face.

### 5.4 The `corner` patch

- One fallback closes all of §5.3: trim the fillets back from the vertex and fill the hole with a
  patch that is tangent to the surfaces around it. This is often called a setback corner.
- Where an unfilleted sharp edge ends on the patch, it can't be tangent to both of that edge's
  faces. Each side of the input is marked tangent or sharp.
- Two fillets of unequal radius meet by default in a sharp mitre along their intersection curve,
  which is exact and needs no new surface. The smooth patch is an option. The mitre curve of two
  unequal cylinders isn't an ellipse, so it needs an `ssi3` edge.
- It is not a rolling-ball surface. Its shape is a choice, so the construction must be fixed and
  deterministic.
- Its input is the boundary loop and the neighbours' normals along it, so any number of sides is
  handled the same way.
- **Proposed construction:** one Gregory (Charrot–Gregory) patch over a regular N-gon
  ([research](../research/corner-patches.md)). It needs a shape prototype before a plan.

## 6. What the kernel has to gain

| Gap | Today | Needed for |
|---|---|---|
| Arc and ellipse curves | none | every fillet |
| `cylinder`, `sphere`, `torus` | surfaces are `road3`, `slope3`, `heightfield` | fillets and their corners |
| Editing surfaced faces | refused (`SurfacedFace`) | a second blend, changing a feature |
| Faces that project onto no axis | not supported | fillets at general orientations, most corner patches |
| Booleans on surfaced faces | refused (`csg/`) | none, but see below |
| Smooth normals for drawing | special code for roads | fillets that look round |

- Blends depend more on **parametric faces** ([NURBS design §6](nurbs-surfaces.md)) than on any other
  prerequisite, and blends now give a reason to build parametric faces early. A quarter cylinder on an axis-aligned box edge
  works without them, with thin triangles along one side.
- **Booleans** are polyhedral (DEC-022), so a filleted body can't be an operand. Generators cut
  openings first and fillet last.
- **Flatness.** Graph bodies use `Lattice` coordinates, so the operator rounds new vertices, and a slanted
  face may then deviate from exact flatness. Those bodies allow projectable faces (`shape/body/body.cc`), so
  such a face is valid if it projects along an axis. A `Lattice` mesh without that opt-in has to
  take the face as triangles.
- **Planar faces with arcs.** The validator doesn't check a planar face's curved edges against its
  plane (OI-P4b-7). Add the check with the first fillet.
- **Tangency.** The operator declares the contact curves it builds
  ([NURBS design §7.5](nurbs-surfaces.md)).

## 7. Order of work

1. **Chamfers with every corner case,** both corner styles, material settings and feature records.
   This proves the topology edits, the corner handling and the editing without new geometry.
2. **Straight-edge fillets:** `circle3`, `ellipse3`, `cylinder`, ends and two-edge mitres,
   axis-aligned first.
3. **Parametric faces,** then `sphere` and `torus`. This completes §5.2 at any orientation.
4. **The `corner` patch,** which completes the corner cases.
5. Circular input edges (`torus`, `cone`; today's cylinder primitive is a polygonal prism), then
   the general `blend` kind.

## 8. Testing

- A generated sweep over corner cases: every count of edges at a vertex, every selection, both
  convexities, equal and unequal radii, right and other angles. Each must either give a valid body
  or a named refusal. After stage 4 only the rare chamfer corners of §5.1 may be refused.
- Volume and area of blended boxes against closed forms.
- Normals match along every contact curve.
- Removing a feature restores the body bit for bit, and each refusal leaves the body unchanged.
- The same inputs give the same bits and the same IDs.

## 9. Open questions

- **OQ-2:** do we accept the Gregory patch of §5.4? It waits on the prototype, and on the patent
  noted in the research (US 11,907,617).

Closed:

- **OQ-3:** which distance a later chamfer uses across an earlier chamfer's face. The question doesn't
  arise, as chamfers have no order (§5.1; chamfer plan approved by the owner, 2026-12-30).
- **OQ-1:** the `automatic` material rule of §4.2 is accepted (owner, 2026-12-29).
- **OQ-4:** two fillets of unequal radius support both a sharp mitre (the default) and a smooth
  patch (owner, 2026-12-29).
- **Flat corners:** the flat patch is used wherever it fits. If it doesn't fit, the corner uses the
  `point` style and the operator reports it (owner, 2026-12-30). This replaces the decision of
  2026-12-29, by which a corner also used `point` if another chamfer cut away a point of the patch.
