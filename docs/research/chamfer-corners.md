# How other programs join chamfers where convex and concave edges meet

Checked on 2026-12-30 for the question whether chamfers need a patch at such corners. The outcome is in
[corner-styles.md](../plans/2026-12-30-chamfers/corner-styles.md).

- **[run]** means that the program was run on our own test corners, with all distances 1 unless a line says otherwise.
- The tag **[page]** marks a statement that comes from the program's help page.

## The corners

- The **box on a slab** model puts a box on top of a slab. At the corner we study, the box's upright edge is convex, and the two edges where the box meets the slab are concave. If you treat the inside corner of an L as empty space, that corner has the same shape.
- In the results table below, the column "Three edges" reports runs that chamfer all three edges at the studied vertex of the box on a slab. The column "Two edges" reports runs that chamfer the upright edge and one of the two concave edges.

## Results

| Program | Three edges | Two edges, one convex and one concave |
|---|---|---|
| OpenCASCADE, through gmsh 5.0.0 [run] | A patch with four sides. Each chamfer at the foot ends square to its edge. The patch is flat with equal distances, and with 1.7 at the upright edge and 0.7 at the foot. It is a B-spline surface with 1, 0.6 and 1.4 | A curved patch between the ends of the chamfers. On the L it is distorted and reaches 3 units along the edge that isn't chamfered |
| Blender 5.3, one segment [run] | Outer miter `Sharp` (default): a flat triangle through the points where the chamfers' borders meet on each face. `Arc`: the same patch with four sides as OpenCASCADE. `Patch`: a bent face with five sides | No patch. The old vertex stays, and both chamfers are bent |
| Fusion [page] | A choice of "Chamfer" ("Creates a chamfer to join beveled edges at the corner"), "Miter" and "Blend" | Nothing is said |
| T-FLEX CAD 17 [page] | "Vertex chamfer can not be created when edges of opposite convexity meet at this vertex" | "Blending a pair of edges of the opposite convexity is impossible for chamfers" |
| COMSOL 6.3 [page] | "Y-shaped chamfer" for a vertex where three or more edges meet "and there are two chamfer surfaces of different convexity". "In some cases, using this option is necessary for the operation to succeed" | The same option. The page doesn't describe the shape |

- **Not covered:** the help pages of Creo and SolidWorks couldn't be read. 3ds Max has five miter types for meshes, but its page says nothing about convex and
  concave edges.
- **None of the programs that were run lets one chamfer run through under the other,** as our `point` style does.
- **A patch isn't needed for a valid body.** The `point` style closes these corners with flat faces only.

## Sources

- [COMSOL: Chamfer (3D)](https://doc.comsol.com/6.3/doc/com.comsol.help.design/design_ug_function.5.40.html)
- [Fusion: Chamfer reference](https://help.autodesk.com/cloudhelp/ENU/Fusion-Model/files/SLD-REF-CHAMFER.htm)
- [T-FLEX: Main concepts of vertex blend](https://www.tflex.com/help/eng/T-FLEX%20CAD/17/specifics_of_blending_sets_of_.htm) and
  [Create vertex blend](https://www.tflex.com/help/eng/T-FLEX%20CAD/17/blendedges_vertices.htm)
- [3ds Max: Chamfer Vertices/Edges/Borders](https://help.autodesk.com/cloudhelp/2021/ENU/3DSMax-Modeling/files/GUID-FB852041-9E26-4F4A-9E17-154CD4CB504A.htm)
