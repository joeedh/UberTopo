# Clearance, interference and wall thickness: what CAD tools do, and how

Research for [plans/2026-12-22-clearance-overlap-thickness.md](../../plans/2026-12-22-clearance-overlap-thickness.md),
2026-12-22.

- **Sources:** each claim has a link. Many SolidWorks help pages return only their navigation when
  fetched, so claims about SolidWorks rest on search excerpts of those pages.
- **"(derivation)"** marks reasoning of ours, not a cited fact.

## 1. Clearance (minimum distance)

| Tool | What it reports | Source |
|---|---|---|
| SolidWorks Clearance Verification | pairs closer than a minimum you set, each with its value; checks selected parts, or selected against the rest; reviewed pairs can be marked ignored | [help](https://help.solidworks.com/2017/English/SolidWorks/sldworks/HIDD_DVE_CLEARANCE.htm), [concept](https://help.solidworks.com/2017/english/SolidWorks/sldworks/c_Clearance_Verification_SWassy.htm) |
| SolidWorks Dynamic Clearance | a live minimum distance while a part is dragged, so it must be fast | [help](https://help.solidworks.com/2017/English/SolidWorks/sldworks/t_Dynamic_Clearance_SWassy.htm) |
| Creo Global Clearance | every pair of bodies within a clearance value, highlighted; saved with the model and updated on edit | [help](https://support.ptc.com/help/creo/creo_pma/r12/usascii/fundamentals/fundamentals/To_Display_Global_Clearance_Information.html) |
| Onshape Measure | min-to-min distance between selections | [help](https://cad.onshape.com/help/Content/View/measure_tool.htm) |
| Fusion 360 Measure | minimum distance, with XYZ deltas | [help](https://help.autodesk.com/view/fusion360/ENU/index.html?guid=SLD-MEASURE) |
| Navisworks Clearance clash | geometry within a set distance of other geometry (room for insulation, access) | [help](https://help.autodesk.com/cloudhelp/2019/ENU/Navisworks/files/GUID-B13377D4-8AFA-4E95-8435-C6DC4DF26AF4.htm) |
| Solibri Component Distance (SOL/222) | a rule for clearance, safety and access distances | [help](https://help.solibri.com/hc/en-us/articles/4406899817111-222-Component-Distance) |

**What callers need:**
- the distance and the two closest points (witness points);
- a threshold mode, "closer than t?", which can stop at the first pair under t. PQP has it as a
  separate, cheaper query than distance ([PQP](https://github.com/motion-planning/pqp));
- many pairs at once, returning only those that fail.

## 2. Overlap (interference)

| Tool | What it reports | Source |
|---|---|---|
| SolidWorks Interference Detection | interfering pairs and their volume; option "treat coincidence as interference"; option to ignore volumes below a value | [2024 help](https://help.solidworks.com/2024/english/SolidWorks/sldworks/HIDD_DVE_INTERFERENCE.htm), [what's new](https://help.solidworks.com/2015/English/WhatsNew/t_interference_detection_wn.htm) |
| Creo Global Interference | Quick: interfering pairs. Exact: also the volume. Quick results can be checked exactly later | [help](https://support.ptc.com/help/creo/creo_pma/r9.0/usascii/fundamentals/fundamentals/To_Display_Global_Interference_Information.html) |
| Fusion 360 Interference | groups sorted by volume; touching bodies (opt-in) appear with volume 0; the overlap can be cut from one body | [help](https://help.autodesk.com/cloudhelp/ENU/Fusion-Model/files/SLD-INTERFERENCE.htm) |
| Navisworks Hard clash | a negative distance (penetration depth); a tolerance drops clashes shallower than it | [help](https://help.autodesk.com/cloudhelp/2027/ENU/Navisworks-Clash-Detective/files/GUID-5B9E814A-A77E-45F1-B7C7-14BF67BB75B5.htm) |
| Autodesk Model Coordination | a fixed 0.5 mm tolerance | [FAQ](https://help.autodesk.com/cloudhelp/ENG/Coord-Clashes/files/Model_Coord_Clash_FAQs.html) |
| Solibri General Intersection | its tolerance is a volume (m³), not a distance | [API example](https://solibri.github.io/Developer-Platform/9.10.2/clashDetectionExample.html) |

**Lessons:**
- **Three outcomes per pair:** apart (with a distance), touching (volume 0), overlapping (with a
  depth or a volume).
- **Two styles of tolerance are in use,** depth (Navisworks) and volume (SolidWorks, Solibri).
- **Noise from facets is the common complaint.** SolidWorks says false positives occur "when curved
  geometries are coincident or close enough to cause facets to collide"
  ([help](https://help.solidworks.com/2025/English/SolidWorks/Sldworks/HIDD_DVE_INTERFERENCE.htm)).
  A user got a 0.00017 mm³ hit between flat parts ([forum](https://forum.solidworks.com/thread/113414)).
- **Volumes must be robust.** Creo 2 and 3 reported volumes larger than the parts until a fix
  ([PTC community](https://community.ptc.com/t5/3D-Part-Assembly-Design/Interferance-Report-Error/m-p/429503)).
- (derivation) Touching against overlapping can't be decided on facets of curved faces whose facets
  differ. DEC-020 defines the solid on UberTopo as T(f), so a test can decide flushness exactly there, but only
  for points that aren't moved. Objects placed by matrices are rounded, so flush faces can come out
  crossing by the rounding plus their surface gaps; a slack of that size is still needed.
- (derivation) A perturbed segment–triangle test (as in `geom/segment_tri.h`) counts crossings right
  but turns a touch into a crossing, and an "edge crosses a triangle's interior" rule misses crossings
  that run along triangulation diagonals. Overlap needs the exact intersection and a local test of both
  solids' cones there.

## 3. Wall thickness

### 3.1 Methods in use

| Tool | Methods | Notes | Source |
|---|---|---|---|
| Onshape | rolling ball, ray, and a gradient of each | ball: "largest sphere that fits inside the part at each surface point", as a diameter, continuous; ray: "sharp discontinuities, most obviously near sharp corners"; coarse result first, then refined | [help](https://cad.onshape.com/help/Content/View/thickness_analysis.htm) |
| Creo+ (2026) | rolling ball (default), ray | colour map with a legend | [what's new](https://support.ptc.com/help/creo/creo_plus/usascii/whats_new/analysis_3d_thickness.html) |
| NX Check Wall Thickness | Ray (default), RollingBall, VectorProject | "create ball at selected point", "show dynamic ball" | [NXOpen API](https://docs.plm.automation.siemens.com/data_services/resources/nx/12/nx_api/custom/en_US/nxopen_python_ref/NXOpen.Tooling.WallThicknessCheckerBuilder.html) |
| SolidWorks Thickness Analysis | not named | target thickness and thin regions, or a thick-region limit; "treat corners as zero thickness"; a face subset; a resolution setting; a report sorted by deviation | [help](https://help.solidworks.com/2017/English/SolidWorks/sldworks/t_displaying_thin_regions_of_part.htm), [GoEngineer](https://www.goengineer.com/blog/thickness-analysis-tool-solidworks-utilities), [API](https://help.solidworks.com/2026/English/api/swutilitiesapi/SOLIDWORKS.Interop.gtswutilities~SOLIDWORKS.Interop.gtswutilities.IThicknessAnalysis~RunThinAnalysis2.html) |
| Moldflow 3D | maximal ball | "a ball rolling inside a part would need to get smaller in order to reach edges", so corners read thinner | [help](https://help.autodesk.com/cloudhelp/2014/ENU/MoldflowComm/files/GUID-618D6B2E-E5F9-4232-8CBA-EAF4EE8FA7FD.htm) |
| Moldflow Dual Domain | distance between matched elements on opposite skins | | [help](https://help.autodesk.com/cloudhelp/2017/ENU/MoldflowInsight/files/GUID-98D4DCAD-C850-4DC0-85DA-FBB2915AF4DF.htm) |
| VGStudio | ray (within a search angle), sphere | ray suits parallel walls but leaves areas without a value; sphere gives a value everywhere | [Hexagon](https://volumegraphics.hexagon.com/en/explore-nde/our-stories/spheres-and-rays-wall-thickness-analysis.html) |
| Netfabb, Meshmixer | a critical minimum wall; thinner areas in red | | [Netfabb](https://help.autodesk.com/cloudhelp/2017/ENU/NETF/files/GUID-DB936297-C1DE-4BE7-8AC1-499CAF065C7B.htm) |
| Materialise online | voxels; depends on orientation | from a search excerpt; the page is gone | — |

- **Design limits for printing:** Form 4 minimum wall 0.2 mm, Form 3 0.4 mm unsupported
  ([Formlabs](https://formlabs.com/support/Design-Specs/)); metal (DMLS) about 2 mm
  ([Sculpteo](https://www.sculpteo.com/blog/2017/07/26/our-best-tips-about-wall-thickness-for-3d-printing/)).
  "Supported" (joined to other walls on two sides or more) is a topological condition that a thickness
  map doesn't show.
- **Which method when:** the sphere for moulding (thick sections, uniformity), the ray for milling (thin,
  deflection-prone features); "neither is suitable as a universal solution"
  ([arXiv 2609.15245](https://arxiv.org/abs/2609.15245)).
- **Not found:** sheet-metal checks, the SolidWorks algorithm, Materialise Magics' method.

### 3.2 No FEM

- **Every tool found measures thickness geometrically:** rays, rolling or maximal balls, voxels (§3.1).
- **Only Moldflow works in an FEM setting,** and its flow solver takes thickness as an input. It is
  measured by matched skins or maximal balls, not computed by the solver (§3.1).
- **Academic authors define thickness geometrically:**
  - Hildebrand and Rüegsegger 1997 define local thickness at a point as "the diameter of the largest sphere
    that contains the point and lies completely inside the structure", from a distance transform
    ([PMC](https://pmc.ncbi.nlm.nih.gov/articles/PMC6042828));
  - the maximal-sphere radius of the medial axis
    ([Imperial College](https://imperial.ac.uk/geometric-modelling/medial-axis));
  - the shape diameter function (Shapira et al. 2008), a cone of inward rays
    ([site](https://faculty.runi.ac.il/arik/site/mesh-partition.asp)).
- **Conclusion:** thickness by the largest inscribed sphere is a distance query, so it needs no FEM
  solver. FEM would answer whether a wall is strong or stiff enough, which is another question.

### 3.3 Weaknesses

- **Ray:** jumps at sharp corners; the far end has no relation to the near surface, so a narrow slot
  with an open line of sight reads thick; some points get no value; depends on the normal (Onshape,
  VGStudio above).
- **The sphere method** reads too thin at convex edges and corners, and reads zero at a sharp edge or corner. SolidWorks makes
  this an option ("treat corners as zero thickness"); Moldflow documents it. A round boss reads as its
  diameter, not as a wall.
- (derivation) At a point on a face at distance δ from a sharp convex edge, a ball tangent there must
  stay behind the neighbouring face's plane too, so its diameter goes to zero with δ (it is 2δ when the
  faces meet at 90°). Any rolling-ball map is therefore zero along sharp convex edges, and a
  minimum over the whole solid is always 0 unless points near convex edges are left out.
- (derivation) This holds at every convex crease, also between two triangles of one faceted face, however
  small the crease angle. So "near an edge of another face" isn't the right test for a corner. A better
  one is the separation angle ∠pcq: the angle at the ball's centre c between p and the contact q that
  limits the ball. An angle near 180° indicates a wall (so a knife edge, or the material above a V-notch's apex, still counts as a
  wall), and a much smaller angle indicates a corner. For q inside a face it equals the angle between the normals at p and q,
  but unlike that angle it is defined when q is on an edge. It is used to filter shrinking-ball medial
  points; it isn't part of Ma et al. 2012, and we haven't traced it to a paper.
- (derivation) A shrinking ball stopped early overestimates the radius (each step's radius is an upper
  bound). A certified value needs a bracket, with the fit test "distance from the centre, minus its
  absolute error bound, ≥ r" for the lower end, leaving out triangles in p's tangent plane. A relative
  slack in that test isn't safe: on a plate of thickness w, the distance from the centre is r − w, which
  passes a slack of ε r once r ≥ w / ε.

## 4. Algorithms to re-implement

### 4.1 Distance

- **Bounding-volume trees:** OBBTree (Gottschalk, Lin and Manocha 1996,
  [report](https://techreports.cs.unc.edu/papers/96-013.pdf)); PQP's swept-sphere volumes (Larsen et al.
  1999, [paper](https://gamma.cs.unc.edu/SSV/ssv.pdf)) with relative and absolute error parameters and a
  tolerance query that stops at the first pair under it.
- **Triangle–triangle distance:** the minimum of the six edge–triangle distances, or the triangles
  intersect (Eberly, Geometric Tools `DistTriangle3Triangle3`; Ericson, *Real-Time Collision Detection*,
  ch. 5). Built from segment–segment and point–triangle closest points.
- **GJK / EPA:** distance and penetration depth of convex sets
  ([arXiv 2304.07357](https://arxiv.org/html/2304.07357v2)). Not for non-convex solids.
- **Error from facets** (derivation): if each mesh is within Hausdorff distance εA, εB of its surface,
  then |d_mesh − d_true| ≤ εA + εB. To certify "clearance ≥ t", require d_mesh ≥ t + εA + εB, or refine
  the closest pair on the surfaces by Newton's method from the mesh's witnesses. Khoury and Shewchuk
  bound triangulation error by local feature size ([arXiv 1911.03424](https://arxiv.org/abs/1911.03424v1)).

### 4.2 Overlap

- **Yes or no:** tree broad phase, then triangle pairs by exact predicates (derivation).
- **Volume, exactly:** Boolean intersection, then its volume (Creo's and Fusion's exact path).
- **Volume, approximately:** inner sphere trees (Weller and Zachmann 2009,
  [paper](https://cgvr.cs.uni-bremen.de/papers/rss09/ist-rss.pdf)); or point samples in the overlap box,
  error O(h) (derivation).
- **Depth:** Navisworks reports one; EPA gives it for convex pieces only.
- (derivation) The diameter of the largest ball inside A ∩ B equals penetration depth for a slab-shaped
  overlap, but not in general: a 2 mm pin pushed 50 mm into a plate gives 2 mm.

### 4.3 Inscribed balls

- In the **shrinking ball** method (Ma, Bae and Choi 2012, Vis. Comput. 28:7–19), you start with a large ball tangent at
  p with centre p − r n; take the point q of the surface nearest the centre; if it is inside the ball,
  shrink r to the ball tangent at p through q, r = |p − q|² / (2 (q − p)·n_in); repeat until none is
  inside. A few nearest-point queries per sample. Used by TU Delft and Unreal's `FShrinkMedialBall`
  ([Unreal](https://dev.epicgames.com/documentation/unreal-engine/API/Plugins/GeometryAlgorithms/FShrinkMedialBall)).
  With an exact nearest-point query on the surface instead of a sample set, the result is the
  rolling-ball value of Onshape, Creo and NX (derivation).
- **Bisection by distance** (derivation): the ball of radius r tangent at p is inside iff the distance
  from its centre to the surface, leaving out the tangent plane's triangles, is at least r. Bisect on r;
  one nearest-point query per step.
- **On NURBS directly:** Lemasson et al. ([paper](https://dspace5old.zcu.cz/bitstream/11025/11924/1/Lemasson.pdf)),
  maximal surface-to-surface spheres, then edge-to-surface where a contact leaves the trim.
- **On voxels:** distance transform, ridge, sphere filling (Hildebrand and Rüegsegger; Dahl and Dahl 2023,
  [paper](https://openaccess.thecvf.com/content/CVPR2023W/CVMI/papers/Dahl_Fast_Local_Thickness_CVPRW_2023_paper.pdf)).
  The voxel size limits the accuracy. The method defines thickness by the largest ball that *contains* a point, rather than by a ball tangent at that point.
- **Sphere tracing** (Hart 1996, [paper](https://link.springer.com/doi/10.1007/s003710050084)): march a
  ray by steps of the distance to the surface. It speeds up the inward ray of the ray method.
