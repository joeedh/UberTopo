# Transform models of procedural instance systems

- Surveyed and read: 2026-12-24.
- Marks on statements:
  - **[R]** the page was fetched and read. The fetch tool returns an extract made by a small model, not the raw page, so check exact wording before relying on it.
  - **[S]** seen only in a web search summary. The page itself was not read.
  - **[M]** from memory. Not checked.
  - **[I]** my inference.
- Numbers such as [R 3] point to the source list at the end.

## Summary: the direct answer

**Maya.** No, the procedural instancers do not use the transform stack for each instance.

- The particle instancer takes, per instance: position, rotation (Euler with a rotation order, or aim direction, or aim position), XYZ scale, XYZ shear, visibility and an object index [R 2][R 3].
- I found no per-instance rotate pivot, scale pivot, pivot translation, rotate axis, joint orient or inheritsTransform in its inputs [R 2][R 3].
- MASH ignores the source object's pivot, and each MASH point is its instance's pivot [R 4].
- Bifrost instances use position, a quaternion, and uniform or per-axis scale [R 5].
- Only ordinary DAG instances (several transform nodes above one shape) have the full stack, because each is a transform node [R 6][R 7].

**3ds Max.** Also no, as far as the documents show, but they say less.

- A cloned instance is a node with its own transforms, so it has the whole node model (controller, object offset) [R 8][R 9].
- Scatter gives each duplicate random offsets in translation, rotation and XYZ scale about its local axes [R 10].
- Particle Flow's Shape Instance ignores the reference object's position and rotation and keeps only its scale [R 11].
- Pivots appear only as settings on the prototype side (which point the geometry is centred on), not as values stored per instance [R 11][R 12][R 13].
- I could not find the internal per-instance storage of any of these.

## Comparison

"Pivot" means a pivot stored per instance. "?" means not confirmed.

| System | Per instance | Rotation form | Scale and shear | Pivot | Frame | Mirroring |
| --- | --- | --- | --- | --- | --- | --- |
| Maya particle instancer | position, rotation or aim, scale, shear, visibility, object index | Euler XYZ-type order, or aim vectors | per-axis; shear | none | instancer's local space | negative scale ? |
| Maya MASH | a matrix per point, built from position, rotation, scale | ? | per-axis [I] | none; the point is the pivot | instancer ? | ? |
| Maya Bifrost | point_position, point_orientation, point_size, point_scale | quaternion | uniform and per-axis; shear ? | none; master can be offset | ? | ? |
| 3ds Max node instance | full node | controller | per-axis about a scale axis [M] | yes, as for any node | parent | yes, parity [R 14] |
| 3ds Max Scatter, PFlow, Array | offsets or particle channels | ? | per-axis (Scatter); uniform % (Shape Instance) | none | duplicate's local axes (Scatter) | Array "Flip" on splines only |
| Houdini copy to points | point attributes | quaternion, N/up/v, or 3x3/4x4 matrix | pscale times scale; shear only through matrix [I] | yes, `pivot` attribute | SOP space | ? |
| Houdini packed primitive | P, pivot, 3x3 matrix | matrix | anything a 3x3 holds [I] | yes | geometry space | 3x3 can hold it [I] |
| USD PointInstancer | position, orientation, scale, prototype index, id | quaternion | 3-vector scale; no shear | none; prototype origin | instancer | negative scale flips orientation [I for instancers] |
| Fusion 360 | 3D matrix per occurrence | matrix | scaled matrix rejected [S] | none seen | assembly context (see below) | mirror makes a new component [S] |
| SolidWorks | MathTransform per component | 3x3 | one scale number, normally 1 | none | root assembly | opposite-hand part, or a placed copy |
| Onshape | 4x4 per occurrence | matrix | no assembly scale tool | none | top-level assembly, absolute | mirrored part is new geometry [I] |

## Maya

### Ordinary transforms and DAG instances
- Shapes hold no transform; one shape can sit under several transform nodes, which is how instancing works [R 6][R 7].
- A transform node composes, with row vectors: inverse scale pivot, scale, shear, scale pivot, scale pivot translation, inverse rotate pivot, rotate axis, rotation, rotate pivot, rotate pivot translation, translation [R 1].
- Rotation is Euler with `rotateOrder`; `rotateAxis` is a separate pre-rotation [R 1].
- `jointOrient` (joints), `inheritsTransform` and `offsetParentMatrix` also change how a node composes [M]. The page mentions `offsetParentMatrix` [R 1].

### Particle instancer
- Per-instance arrays: `position`, `rotation`, `scale` (default 1,1,1), `shear` (default 0,0,0), `visibility` [R 2].
- `rotationType`: 0 Euler, with `rotationOrder` (six orders) and degrees or radians; 1 `aimDirection`; 2 `aimPosition` [R 2].
- With several supplied, the order of preference is rotation, aim direction, aim position [R 2][R 15].
- Aim uses `aimAxis`, `aimUpAxis` and `aimWorldUp` [R 2][R 15].
- Values are read in the instancer node's local space, so moving the node moves all instances [R 15].
- Rotation is relative to the object's initial orientation [R 15].
- `objectIndex` picks the prototype and `cycleStartObject` feeds cycling [R 3]. Cycling steps a particle through the prototype list over its age [M].
- Prototypes are connected as hierarchies through their local matrices [R 2].
- Pivot: `createInstancerPivot` lets you move the source's pivot so instances rotate about it [R 16]. It is a setting for the instancer, not one per particle [I].
- The source object's own transform is commonly reported to offset instances; the usual fix is to move it to the origin and freeze transforms [S 17]. So the prototype's local matrix applies first, then the per-instance transform [I].
- Not found: the order in which the node composes its per-instance scale, shear, rotation and position.

### MASH (Instancer and Repro)
- The source object's pivot is ignored and each point acts as the pivot. To get a custom pivot, group the object and offset the mesh inside the group [R 4].
- The Python API gives a matrix per point (`getMatrix`, `setMatrix`) and builds one from position, rotation and scale (`createLocalMatrix`) [R 18].
- Not confirmed: the Repro node's array names, the Waiter node's stored form, rotation form, and shear.

### Bifrost
- `point_position`; `point_size` (float, uniform); `point_scale` (float3); `point_orientation` (float4 quaternion) [R 5].
- A `transform` on `geo_instance` offsets the master geometry, to correct a master that is away from the origin [R 5].
- Not confirmed: scopes, nested instances, shear.

### USD point instancer in Maya
- Maya had no tools to author point instancers; users author elsewhere or export from MASH [S 19]. The age of that report matters.
- Exporting a MASH instancer gives a USD PointInstancer [S 19].
- The data model is USD's (below), so no Maya pivots survive per instance [I].

## 3ds Max

### Instances, references and the node model
- Each instance has its own transforms, space warp bindings and object properties, and shares the base object and modifiers. References also share the base, with their own later modifiers [R 8].
- A node has a node transform (from its controller and parent) and an object-offset transform for the geometry only. The "pivot" is the node transform [R 9].
- The offset is position (`Point3`), rotation (`Quat`) and scale (`ScaleValue`), composed as scale, rotation, position [R 9]. `ScaleValue` is a scale vector plus a quaternion for its axes [M].
- Children inherit the node transform but not the offset [R 9].
- Moving only the pivot changes the node transform and adjusts the offset to cancel it [R 9].
- `Matrix3` is a 4x3 matrix of floats with row vectors. `Parity()` reports an odd number of negative scales, and the renderer then flips normals [R 14].
- PRS is the usual transform controller [M].

### Scatter compound object
- Random rotation, local translation and percent scale, all about each duplicate's local axes; optional translation on the face [R 10].
- "Lock Aspect Ratio" keeps scaling uniform; without it scaling can be non-uniform [R 10].
- "Base Scale" applies before any other transform [R 10]. The rest of the order is not documented there.
- Not confirmed: how the source's pivot is used.

### Particle Flow
- Shape Instance ignores rotation and position applied to the reference object and keeps only pure scale. Reset XForm bakes rotation into the particle shape [R 11].
- Its scale is one uniform percentage with variation. Grouped objects scale about their pivots; elements about the vertex average [R 11].
- The Rotation operator sets an orientation from a preset (random, horizontal, world, speed space) plus divergence [R 20].
- Not confirmed: the particle's orientation and scale storage (I remember a particle transform matrix in the SDK [M]).

### Array modifier (2023.2 and later)
- "Center By" (with Array By Element) sets each clone's pivot to its centre; otherwise each element keeps its position relative to the source's pivot [R 12].
- Rotation and scale can vary per clone, with several methods; some only for Grid distribution [S 21].
- A forum report says it works from a centred pivot rather than the object's [S 22].
- Not confirmed: stored form, order of application.

### MCG and MassFX
- A 2015 Autodesk handout describes MCG tools passing arrays of matrices between modifiers [S 23].
- MassFX is a physics simulator rather than an instancer [M]; not surveyed.

### Third party
- **tyFlow (third party).** Shape operator: scale override as a percentage with variation; options to centre pivots or keep each group member's pivot [R 13]. Internal storage not documented there.
- **Chaos Scatter (third party).** Per-axis rotation and scale ranges, optional uniform scale, translation ranges, "preserve model rotation / scale" toggles [R 24]. The original object's pivot is the point instances rotate and scale about [S 25].
- **Forest Pack (third party).** Random XYZ translation, rotation and scale with "Lock aspect ratio"; a mirroring option whose implementation is not described [R 26].

## Houdini

### Copy to points
- Attributes and formulas, all [R 27]:
  - `P` and `trans` add to give T.
  - `orient`: quaternion. Without it, `N` (+Z) and `up` (+Y) align the copy, with `v` used when `N` is missing.
  - `rot`: an extra quaternion applied after the orientation.
  - `pscale` (uniform) and `scale` (per-axis) multiply.
  - `pivot`: a local point; its matrix X translates by minus pivot.
  - `transform`: a 3x3 or 4x4 matrix that overrides everything except `P`, `pivot` and `trans`.
- Order (row vectors, left first):
  - with `transform`: X * M * T
  - else with `orient`: X * S * (O * R) * T
  - in every other case the transform is X * S * L * R * T, where L is the alignment from N or v
    and up.
- So precedence is: `transform`, then `orient`, then N/up, then v [R 27].

### Packed primitives
- One transform per primitive over shared geometry [R 28].
- The transform is `P` plus a `transform` intrinsic; a separate `pivot` intrinsic exists, and `setpackedtransform` ignores it [R 29].
- `packedfulltransform` includes what the simple getter and setter ignore [R 29].
- The `transform` intrinsic is 3x3, and `packedfulltransform` is a 4x4 that is read-only according to users [S 30].
- full = translate(-pivot) * transform3x3 * translate(P) [M].

### Object-level instancing
- The instance object has translate, rotate, scale, uniform scale, pivot, a selectable transform and rotation order, and a pre-transform; each instance's position comes from its point [R 31].
- Extracting a pre-transform into parameters cannot fully remove shear [R 31].
- Point attributes can vary the transform and `instancepath` picks the object [R 32].

### Solaris point instancer
- `P` becomes `positions`, `orient` (else N/up) becomes `orientations`, `scale` and `pscale` become `scales`, `v`, `accel`, `w` become the motion arrays [R 33].
- `usdxform` (matrix4d per point) records the instancer's world transform for round trips [R 33].
- The copy-to-points `pivot` is not listed, so it has no USD array [I].

## Fusion 360

- `Occurrence.transform2` is a read and write `Matrix3D` giving position and orientation "in its assembly context". It replaced `transform`, which could return wrong results [R 34]. The page does not say whether it is relative to the parent or the root.
- Autodesk's Gallery dataset (an export format, not the API) gives each occurrence's transform relative to its parent, as a coordinate system [R 35]. Distances are in cm and angles in radians [R 35].
- A user who scaled a matrix axis got "invalid argument transform" from `addNewComponent` [S 36]. I found no official statement that occurrences forbid scale or reflection.
- Mirroring normally creates a new component with its own BOM line [S 37]; patterns keep the same component [S 37].
- Joints are stored apart from the occurrence transform: a joint has its two geometries or origins, offset, angle and a flip flag [S 38]. As-built joints have no offset, angle or flip, because they do not move the parts [S 38].
- Joint origins have angle, XYZ offset, flip and reorient settings [S 39].

## SolidWorks

- `IMathTransform.ArrayData` is 16 doubles: 9 rotation, 3 translation, 1 scale, 3 unused [S 40][R 41, third party].
- So the form allows one uniform scale and no separate per-axis scale [I]. For components it is normally 1 [S 40].
- `IComponent2.Transform2` relates the component's origin to the root assembly's origin, so nested transforms need no multiplying [R 42, third party].
- Mirror Components has two results: a mirrored instance (the same part placed symmetrically) or an opposite-hand version (new hand-specific geometry, as a new file or derived configuration, linked to the seed) [S 43][S 44].
- A mirrored instance therefore stays a rigid placement, with no reflection in its matrix [M].
- Mates are features solved separately from the stored placement [M]. Mated and dragged components both read their place from `Transform2` [R 42].
- Component patterns can keep flexible subassemblies moving with the seed [S 45].
- The official API and help pages need JavaScript and returned no content to the fetch tool.

## Onshape

- Each occurrence has a 4x4 row-major affine matrix, object to world, in metres, with bottom row 0,0,0,1 [R 46].
- Occurrence transforms are absolute, in the top-level assembly's frame, not relative to the parent. Occurrences are identified by a path of instance ids [R 46].
- Mate connectors are coordinate systems. One defined in a Part Studio is reused on every instance of the part [R 47]. In the API, the mate's two connector frames are given in each occurrence's own frame [R 48, forum].
- Mates move occurrences; the result is in the occurrence transform, while the mate is a separate feature [R 46].
- Assembly mirror offers a "Transform" action (copy and reposition, for symmetric parts) as distinct from making a mirrored part [R 49].
- Replicate copies one mate to matching geometry; the results can be dissolved into ordinary mates [R 50].
- Assemblies had no scale tool (2016 forum answer) [R 51].
- Not confirmed: whether the API accepts or rejects a scaled or reflected matrix.
- The standard library says a mirrored coordinate system is not right-handed and its `coordSystem` value is then undefined [S 52]. Coordinate systems there are therefore right-handed only [I].

## USD PointInstancer

- Arrays: `protoIndices`, `positions` (float3), `orientations` (half quaternion) or `orientationsf` (float), `scales` (float3), optional ids, velocities and angular velocities [R 53].
- Order, innermost first: prototype root's own transform, scale, orientation, position, then the instancer's transform [R 53].
- Orientation is a unit quaternion about the prototype's origin; there is no pivot [R 53].
- Computed matrices are double [R 53]. About 32 bytes per instance against 64 for a float matrix [R 53].
- Nested instancers are allowed: a prototype may contain a PointInstancer [S 54].
- An odd number of negative scales flips a gprim's effective orientation, detected by the determinant [R 55].

## What this suggests for a placement record

Everything in this section is my own inference. I take the phrase "a quaternion with no scaling to length 1" to mean that nobody normalises the stored quaternion to unit length.

### What others have that the design lacks
- **A pivot per instance.** Only Houdini has one, apart from ordinary node instances in Maya and 3ds Max. USD, Bifrost, MASH, the particle instancer and the CAD assemblies do without.
- **Per-axis scale.** Common in DCCs and USD, absent in the CAD assemblies (SolidWorks has one uniform number).
- **Shear.** Only the Maya instancer and matrix forms carry it. Nothing suggests a placement record needs it.
- **Aim vectors and other alternative rotation forms.** These are inputs for authoring; one stored form is enough.
- **A stable instance id** (USD `ids`) and a **prototype index**. Worth checking the record has equivalents.

### Is a pivot needed?
- Not for placement. With a prototype origin and named connectors, attaching means: instance frame = target frame composed with the inverse of the own connector's frame. The connector plays the part of the pivot.
- Houdini's `pivot` only chooses which prototype point lands on `P`, which naming a connector already does.
- A turn "about the hinge" can be computed when editing: rotate the frame and position about the connector, then store the result.
- Animation or adjustable joints would want the joint value (angle, offset) stored beside the attachment, as CAD does, not a pivot in the placement.
- A prototype whose origin is badly placed should be fixed once on the prototype (Bifrost's master offset, Max's object offset), not per instance.

### Where size goes in the order
- Apply it first, in the prototype's frame: world = position + rotate(q, mirror(size * v)). This matches USD and Houdini (scale, rotate, translate).
- With mirroring across a plane of the prototype's own axes, size and mirror are both diagonal, so their order between each other does not matter. A mirror across any other plane would make it matter.
- Connector positions scale with the size. Connector axes must stay directions: do not scale them, or renormalise and re-orthogonalise them under per-axis size.
- Attachment must use the sized connector position, so size has to be resolved before the frame is solved.

### Traps
- **Nesting with per-axis size.** A parent's per-axis size over a rotated child gives shear, which position plus quaternion cannot hold. Choose one: uniform size only; per-axis size that does not pass to children as a transform; or size as a parameter the prototype is rebuilt from.
- **Uniform size** composes cleanly: child position scales, child size multiplies.
- A **negative size** could also mirror an instance, which duplicates the flag. Reject negative sizes and keep the flag.
- **Non-unit quaternion.** The rotation formula must divide by the squared length, or q v q* also scales by it. USD expects unit quaternions, so normalise on export.
- **Mirrored flag on export.** USD arrays have no flag: export needs a negative scale or a mirrored copy of the prototype. CAD assemblies tend to want a separate opposite-hand part.
- **Precision.** USD positions are float and orientations often half; a double record loses precision on export.

## Could not confirm

- Order of composition inside the Maya particle instancer; MASH and Repro array layouts; Bifrost nesting.
- Per-instance storage in Particle Flow, the Array modifier and Scatter; how Scatter uses pivots; whether 3ds Max procedural systems include the object offset.
- Whether Fusion or Onshape accept a reflected or scaled occurrence matrix; whether Fusion's `transform2` is absolute.
- SolidWorks official API text (only search summaries and third-party pages).
- Numeric precision for every system except USD, 3ds Max's `Matrix3` and SolidWorks' doubles.

## Sources

All accessed 2026-12-24. The mark on each citation says how it was read.

1. <https://help.autodesk.com/cloudhelp/2024/ENU/Maya-Tech-Docs/Nodes/transform.html>
2. <https://help.autodesk.com/cloudhelp/2024/ENU/Maya-Tech-Docs/Nodes/instancer.html>
3. <https://help.autodesk.com/cloudhelp/2023/ENU/Maya-Tech-Docs/Commands/particleInstancer.html>
4. <https://help.autodesk.com/cloudhelp/2024/ENU/Maya-MotionGraphics/files/GUID-5D25DB01-1250-4667-9240-B3E522848C97.htm>
5. <https://help.autodesk.com/cloudhelp/ENU/Bifrost-Common/files/create-instances-of-geometric-objects/Bifrost_Common_create_instances_of_geometric_objects_instance_pose_html.html>
6. <https://help.autodesk.com/cloudhelp/2024/ENU/Maya-Basics/files/GUID-5029CF89-D420-4236-A7CF-884610828B70.htm>
7. <https://help.autodesk.com/view/MAYAUL/2024/ENU/?guid=Maya_SDK_DAG_Hierarchy_Nodes_html> (search summary only)
8. <https://help.autodesk.com/cloudhelp/2015/ENU/3DSMax/files/GUID-9F0E9AC3-FAE6-46A6-83F3-591084220B12.htm>
9. <https://help.autodesk.com/cloudhelp/2023/ENU/Max-Developer-Help/3ds_max_sdk_features/modeling/transformation_and_rotation/object_offset_transformation.html>
10. <https://download.autodesk.com/us/3dsmax/2012help/files/GUID-AE42BEFF-2E64-4E7A-B14E-432795894A1-237.htm>
11. <https://help.autodesk.com/cloudhelp/2016/ENU/3DSMax/files/GUID-B2DFC985-CD43-45DC-9CAC-F3052497B452.htm>
12. <https://help.autodesk.com/cloudhelp/2023/ENU/3DSMax-Modifiers/files/GUID-2131E13F-B1A8-4C10-9FE4-2F13030BEA4C.htm>
13. <https://docs.tyflow.com/tyflow_particles/operators/shape/>
14. <https://help.autodesk.com/cloudhelp/2023/ENU/Max-Developer-Help/cpp_ref/class_matrix3.html>
15. <https://help.autodesk.com/cloudhelp/2018/ENU/Maya-SimulationEffects/files/GUID-ACFB3358-B65A-404F-B79A-8701C7027D6B.htm>
16. <https://download.autodesk.com/us/maya/2011help/files/Particles_Instance_geometry_to_particles_single_and_animated.htm>
17. <https://rmanwiki-26.pixar.com/space/RFM26/21037091/Instances+in+Maya>
18. <https://help.autodesk.com/cloudhelp/2018/ENU/Maya-Tech-Docs/MASH/openMASH.html>
19. <https://github.com/Autodesk/maya-usd/issues/403>
20. <https://help.autodesk.com/cloudhelp/2021/ENU/3DSMax-Simulation-Effects/files/GUID-CB14765E-FF9E-4C59-84E0-5C6E073D7641.htm>
21. <https://docs.itoosoft.com/fps/clone> (one of the pages behind the search summary; which page held the statement is not certain)
22. <https://forums.autodesk.com/t5/3ds-max-forum/wrong-pivot-position-using-array-tool-new-modifier-in-2023/td-p/11687701>
23. <https://static.au-uw2-prd.autodesk.com/ME11119_handout_11119_AU_202015_20Creating_20Procedural_20Entourage_20with_20MCG.pdf>
24. <https://documentation.chaos.com/space/CRMAX/124525180/Chaos+Scatter>
25. <https://support.chaos.com/hc/en-us/articles/4953359913617-How-to-use-Chaos-Scatter-with-Corona-for-3ds-Max-Advanced-Features>
26. <https://docs.itoosoft.com/forestpack/forest-plugin/transform>
27. <https://www.sidefx.com/docs/houdini/copy/instanceattrs>
28. <https://www.sidefx.com/docs/houdini/nodes/sop/pack.html>
29. <https://www.sidefx.com/docs/houdini/vex/functions/setpackedtransform.html>
30. <https://crudo.dev/docs/houdini/intrinsic-attributes/>
31. <https://www.sidefx.com/docs/houdini/nodes/obj/instance.html>
32. <https://www.sidefx.com/docs/houdini/copy/instancing.html>
33. <https://www.sidefx.com/docs/houdini/nodes/lop/pointinstancer.html>
34. <https://help.autodesk.com/view/fusion360/ENU/?guid=GUID-7231EE6E-FB14-4370-AEE5-F9AE7419B97B>
35. <https://github.com/AutodeskAILab/Fusion360GalleryDataset/blob/master/docs/assembly.md>
36. <https://forums.autodesk.com/t5/fusion-api-and-scripts-forum/occurrence-creation-failing-invalid-argument-transform/td-p/12356703>
37. <https://www.autodesk.com/support/technical/article/caas/sfdcarticles/sfdcarticles/Mirrored-components-appear-separately-in-Fusion-360-Part-List.html>
38. <https://github.com/AutodeskAILab/Fusion360GalleryDataset/blob/master/docs/assembly_joint.md> (the joint statements came from the search summary)
39. <https://help.autodesk.com/view/fusion360/ENU/?guid=GUID-DF48D1FE-01AF-473E-B1D9-C634EFC4C053>
40. <https://help.solidworks.com/2022/english/api/sldworksapi/SolidWorks.Interop.sldworks~SolidWorks.Interop.sldworks.IMathTransform~ArrayData.html>
41. <https://cadbooster.com/understanding-math-and-mathtransform-in-the-solidworks-api/>
42. <https://www.codestack.net/solidworks-api/geometry/transformation/assembly-component-transformation/>
43. <https://help.solidworks.com/2016/English/SolidWorks/sldworks/c_mirror_components.htm>
44. <https://help.solidworks.com/2022/english/SolidWorks/sldworks/t_mirror_creating_opposite-hand_versions.htm>
45. <https://help.solidworks.com/2021/english/solidworks/sldworks/r_linear_component_pattern_pm.htm>
46. <https://onshape-public.github.io/docs/api-adv/assemblies/>
47. <https://cad.onshape.com/help/Content/mateconnector.htm>
48. <https://forum.onshape.com/discussion/11568/is-the-origin-in-matedcs-in-assembly-definition-api-a-local-coordinate-or-global-coordinate>
49. <https://cad.onshape.com/help/Content/Assembly/assembly_mirror.htm>
50. <https://cad.onshape.com/help/Content/replicate.htm>
51. <https://forum.onshape.com/discussion/3685/is-there-a-way-to-scale-an-assembly-or-would-i-have-to-scale-each-part-individually>
52. <https://cad.onshape.com/FsDoc/library.html>
53. <https://openusd.org/release/api/class_usd_geom_point_instancer.html>
54. <https://github.com/PixarAnimationStudios/OpenUSD/wiki/PointInstancer-Object-Model>
55. <https://openusd.org/dev/user_guides/schemas/usdGeom/overview.html>
