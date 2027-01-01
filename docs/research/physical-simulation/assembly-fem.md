# Finite element analysis of CAD assemblies

The finite element method (FEM) divides a body into small cells ("elements"), assumes a simple displacement
field inside each, and solves a large sparse linear system for the displacements of the nodes. For a single
part made of a known metal this is mature technology. An assembly is harder, mostly because the behaviour of
the places where parts touch is not known well enough to put into the equations.

The main conclusions:

- **Joints limit the accuracy, not the mesh or the solver.** In a blind test on one thin plate held by bolts, six of
  eight research groups agreed with each other within ±4 % on the lowest natural frequency, yet all six were above the
  measured value, by about 10 % on average. Their damping figures differed by a factor of more than a hundred. A
  useful system treats each joint as an object with uncertain properties and reports a range.
- **Quadratic tetrahedra are the right default element,** with shells for thin walls. Automatic hexahedral
  meshing of arbitrary parts is still unsolved and isn't needed for most of this work.
- **UberTopo's shared faces give bonded, multi-material meshes almost for free, but they are the wrong default
  for bolted parts,** because two parts that share a face can't slide or separate. The larger obstacle is that the
  kernel has no cylinder: holes, pins and shafts are prisms, which spoils contact pressure and stress around holes.
- **Linear statics, natural frequencies and steady heat flow are worth offering first.** Stiffness, load paths and low
  natural frequencies are useful if the joints are bracketed. Peak stress needs care, and joint slip, damping and
  failure load should never be shown as a single number.

## Joints decide the accuracy

### What the benchmarks show

A bolted joint is not rigid. Near the bolt the parts are pressed together and move as one. Further out the
pressure falls to zero, and the surfaces slide by micrometres or separate. That sliding lowers the stiffness
and turns vibration into heat, which is where most of a structure's damping can come from:
a paper on the S4 bolted beam benchmark cites a figure of
[up to 90 % of the damping in some structures](https://www.osti.gov/biblio/1787525).

The best open evidence on predictability is the [Tribomechadynamics Research
Challenge](https://www.osti.gov/servlets/purl/2475739). The object was a thin plate bolted at both ends to angled
supports that bend it slightly. Eight research groups predicted its lowest mode before the results of the test were
known. Two results matter here:

- **Frequency at small amplitude.** Without two outliers, the predictions lie within ±4 % of each other. The close
  spread shows that the groups agreed with one another and says nothing about their accuracy. Read off the paper's
  plot, those six groups gave 111 to 120 Hz against a measured mean near 105 Hz, so they were 6 to 14 % too high.
  Since frequency goes with the square root of stiffness, their models were roughly 20 % too stiff (our
  calculation). The outliers were about 28 % low and 21 % high. The authors put the common offset down to
  differences between the drawing and the plate as made.
- **Damping.** The test specimens showed damping ratios of about 0.3 to 0.7 %, while the groups predicted values from
  about 0.002 % to 1.5 %. Many groups predicted no damping at small amplitude.

These were specialists working on one joint. The hardware itself varies too. Taking a plate of that design apart and
reassembling it changed the frequency [by less than 2 %](https://arxiv.org/abs/2403.07438), under laboratory care. In
bolted panels, resonances moved by [roughly ±1.5 % to ±3.5 % from one installation to the
next](https://www.hambricacoustics.com/Jerome_Shepherd_Hambric_NOVEM2023_Bolted_panels_final.pdf), depending on the
flange thickness. Damping scatters more than frequency, which the same plate study calls typical of jointed
structures.

Complete assemblies do worse than single joints. For a vibration test of an Orion service module test article,
engineers [stacked models whose main parts had been matched to their own
tests](https://ntrs.nasa.gov/citations/20190001819). Before correction, the lowest five frequencies of the stack
differed from the low-level test by 34 to 62 %. At high level, where the joints were working, the bending and axial
modes were up to 22 % off and torsion 41 %.

Errors in damping matter because at resonance nothing else limits the response. If the damping is wrong by a factor of
two, the resonant stress is wrong by two under a steady tone and by about 1.4 under random vibration (our calculation,
from the single-mass formulas).

### Preload

The clamping force of a bolt, its preload, controls all of the above, and a torque wrench sets it badly. For joints
tightened by torque without test data, NASA's fastener standard requires an assumed preload variation of at least
[±25 % for lubricated and ±35 % for non-lubricated bolts](https://standards.nasa.gov/standard/NASA/NASA-STD-5020), and
it demands tests where separation would make the joint fail. Preload then falls without the bolt turning, as rough
surfaces bed in, and
[small diameters and short clamped lengths make this worse](https://www.boltscience.com/pages/embedding.htm).
That describes most screws in a small drone. Plastic parts also creep ([fdm-parts.md](fdm-parts.md)).

So a bolt needs both a minimum preload, which decides whether the joint slips or opens, and a maximum, which decides
whether the bolt or the part under its head yields.

### How to model each kind of joint

There are three ways to connect two meshes, in order of cost:

1. **Shared nodes.** The meshes match at the interface and the parts are welded together numerically.
2. **Tied, or mortar.** The meshes don't match. Simple schemes force each node of one side onto the other side's
   surface. Mortar methods enforce the match in an averaged sense over the surface. The difference is
   visible: node-to-surface schemes [generally fail the patch test and converge more slowly](https://www.imperial.ac.uk/media/imperial-college/research-centres-and-groups/dynamics/laursenandyang.pdf)
   (the patch test asks whether a constant stress passes through the interface undisturbed), whereas
   [mortar methods pass it](https://arxiv.org/pdf/2006.06677v2).
3. **Frictional contact.** The surfaces may separate and slide. The set of touching points is unknown, so the
   problem becomes nonlinear and has to be solved repeatedly along a loading path.

A common intermediate is to solve the bolt tightening once with contact, then tie the nodes that ended up touching and
continue with a linear model. Sandia did this for a [pair of bolted C-shaped
beams](https://www.osti.gov/servlets/purl/1573568). Using the measured shape of the interface brought the frequencies
that depend on the joint within about 1 %, against about 3 % for perfectly flat surfaces. The beams themselves had
been calibrated first, and few users have such scans.

| Joint | Practical model | What stays uncertain |
|---|---|---|
| Bolt, for stiffness and vibration | A beam for the shank, parts tied over an area around the hole | The size of the tied area; damping |
| Bolt, for strength of the joint | Solid bolt with preload and frictional contact, threads tied | Preload and friction, so slip load |
| Threaded insert | Tied to the part, with pull-out checked against test data | Pull-out strength in the user's material |
| Press fit | Contact with initial overlap | Real interference after tolerance and roughness; friction |
| Adhesive | Thin elastic layer; cohesive elements for failure | Surface preparation, thickness, ageing |
| Weld | Shared nodes; stress read a short distance away | Local shape of the weld, residual stress |
| Rolling bearing | A stiffness matrix between shaft and housing | Stiffness, which depends on load and preload |

Some detail behind the rows:

- **Bolts.** In a study with a static experiment and a modal test, a
  [solid bolt with surface contact matched best, and a simpler model that couples the bolt head's motion to the flange was judged the best value for its cost](https://www.bohrium.com/paper-details/finite-element-analysis-and-modeling-of-structure-with-bolted-joints/812068511558926340-3884).
- **Press fits.** The torque or force a fit holds is proportional to pressure and friction. The interference, often a
  few hundredths of a millimetre (our estimate), is comparable to machining tolerance and roughness. The usual correction
  for roughness [has been empirical](https://link.springer.com/10.1007/s11249-022-01688-y).
- **Adhesives.** A thesis whose joint models used separately measured adhesive properties, not tuned to the
  joints, predicted peak loads [2 to 19 % from the tests on average](https://uwspace.uwaterloo.ca/items/70b51f36-6c19-4355-8373-027c2829c9ae).
- **Bearings.** Radial stiffness is [nonlinear, varying with load and the position of the rolling elements](https://ideas.repec.org/a/hin/jnlmpe/9955398.html),
  and the full matrix [couples radial, axial and tilting motion](https://www.osti.gov/biblio/1115768).
  A table from the bearing's data is enough.
- **Heat.** Joints are just as uncertain thermally. A paper on bolted joints notes that contact conductance
  [isn't known within a narrow range, because it depends on finish, preload and assembly history](https://doi.org/10.1615/IHTC17.70-10).

### Fit-up

CAD parts fit perfectly; real ones have gaps. Tightening a bolt over a gap bends the parts, spends preload on closing
it, and leaves a contact patch different from the nominal one. In the plate study above, turning the slightly curved
plate over [moved the frequency by about 6 %](https://arxiv.org/abs/2403.07438), from 101 to 107 Hz, several times the
effect of reassembly. We found no general rule for the size of this effect. The practical approach is to let the user
state a gap or flatness tolerance on a joint and run the extremes.

## From B-rep to something solvable

### Why this step dominates the work

A 2005 Sandia study of its own analysts put [32 % of the effort of an analysis into cutting up geometry so that it
could be meshed, 21 % into creating the analysis solid model and 14 % into
meshing](https://www.osti.gov/servlets/purl/876325). Running the simulation took 4 %. The figures partly reflect the
labour of making hexahedral meshes, and analysts who used tetrahedra spent less, but they show where a kernel can help
more than a solver can.

### Defeaturing

Fillets, engraved text and screw holes force tiny elements where nothing of interest happens. Removing them is
"defeaturing". Going by size alone is unsafe: a small fillet at a loaded inner corner can be the most
important feature in the part, and an equally small one on a free edge is irrelevant. What counts is how
much the removal changes the answer. Buffa, Chanon and Vázquez give [an error estimator for exactly
this](https://arxiv.org/abs/2007.11525), depending explicitly on feature size. It was derived for heat-conduction-type
(Poisson) problems with one feature, and later work [extends it to several features and to linear
elasticity](https://arxiv.org/html/2508.13886v1). In practice one analyses the simplified part, estimates where the
removed features matter, and restores those.

UberTopo can suppress features easily where it made them, because it stores a Boolean result as a
[tree of operands](../../design/core-data-model/08-booleans.md): leave out the operand and the hole is gone. In imported
geometry, features must be recognised first.

### Tetrahedra, hexahedra, shells

Tetrahedral meshing of a clean closed surface is close to solved. One constrained Delaunay method, which
preserves the input surface exactly, reports
[success on all 4,408 valid models of the Thingi10k set](https://arxiv.org/abs/2309.09805). The TetWild family
accepts dirty input and moves the surface within a tolerance instead. A comparison over 4,540 models
measured [average times of 2 s for TetGen, 19 s for CGAL, 38 s for fTetWild and 137 s for TetWild](https://arxiv.org/pdf/2109.14434).
A kernel that delivers valid solids can use the fast ones.

Automatic meshing with hexahedra (bricks) isn't solved. The 2022 survey says
[no known method combines all the wanted properties](https://boris.unibe.ch/173007/1/3554920.pdf). Swept parts, such as
extrusions, remain easy, and a kernel that knows a part was extruded can hex-mesh it by sweeping.

Thin walls are the largest saving available. Take a 200 × 100 mm panel, 1.5 mm thick. Quadratic tetrahedra
as large as the thickness need about 320,000 unknowns; 5 mm shell elements need about 5,000 (our
estimates). A shell element is a surface with a thickness and with rotations at its nodes, and
a beam is the same idea for a line. To use shells, the solid must first be reduced to its middle surface. The
standard method pairs opposite faces and builds a sheet between them, and
[it depends on the order of merging and on hand-set thresholds](https://arxiv.org/pdf/2606.01891). The recurring
failures are [T-junctions, where the sheets no longer meet, plate edges and changing thickness](https://www.liverpool.ac.uk/media/livacuk/icenite/ICE,NITe,midsurf,deliverable.pdf).

UberTopo would do better to avoid extraction. If a design starts as a sheet with a thickness, the solid is derived from
the shell model, and only imported solids need mid-surfaces.

### Methods without a body-fitted mesh

**Immersed methods** (finite cell, CutFEM) put the part into a regular grid and integrate only over the material
inside each cell. Meshing disappears, and the kernel must instead say quickly and reliably whether a point is
inside and what the volume and surface integrals over a cut cell are. One group handles
[flawed CAD models directly this way, with intersection tests and a flood fill to decide inside from outside](https://arxiv.org/abs/1810.02620v2).
The known difficulty is cells that contain only a sliver of material, because
[the conditioning of the equations degrades with the smallest volume fraction](https://repository.tudelft.nl/record/uuid:ba66a8e4-c7e9-4804-be46-fab1ff521700).
There are [established remedies](https://research.tudelft.nl/en/publications/stability-and-conditioning-of-immersed-finite-element-methods-ana).
These methods suit bulky or lattice-filled parts. They suit thin walls badly, since the grid must resolve the
thickness, and contact has to be imposed on surfaces that cross cells.

**Isogeometric analysis** uses the CAD splines themselves as the basis functions. Its weakness is that CAD
solids are trimmed surface patches, not volumes. Trimming
[leaves the underlying patch unchanged and often leaves small gaps between neighbouring patches](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC6209080/),
so the promise of using the CAD model directly holds for shells more than for solids. UberTopo has no spline
surfaces yet.

**Commercial tools sold as meshless** include both approaches described above. Altair SimSolid approximates the field
[over whole parts, each part acting as one "element"](https://help.altair.com/ss/en_us/topics/simsolid/get_started/background_theoretical_r.htm).
Intact.Simulation uses [a background grid with ordinary finite elements and special quadrature](https://intact-solutions.com/immersed-method-of-moments-imm/).
The accuracy comparisons we found come from the vendors, and none covers a large contact assembly.

## What UberTopo's kernel makes easier and harder

The [cell complex](../../design/core-data-model/01-cell-complex.md) stores a wall between two volumes once, as one
face with a region on each side. That helps in four ways:

- **Matching meshes follow from the topology.** Other pipelines get there by an extra step: with Gmsh, touching volumes
  mesh separately until [their duplicated faces are merged with a fragment operation](https://onelab.info/pipermail/gmsh/2017/011196.html).
  Here a face is triangulated once and both volumes use it.
- **The volumes are closed.** Regions are separated by exact tests, and a region can state whether it is solid
  or empty. Native geometry needs no gap closing or healing.
- **Shells and beams already have a place.** A face with the same region on both sides is a sheet, several sheets
  may meet along one edge, and a wire edge can lie in space. A mixed solid, shell and beam model fits as it is.
- **Conditions have somewhere to live.** Loads go on faces, contact on face sides and materials on regions, and
  persistent IDs can keep them attached through edits.

There are also difficulties, and the first is a trap:

- **A shared face means glued.** Two plates merged into one complex, once meshed, have common nodes and behave as one
  piece. For sliding or opening, the mesh nodes on that face must be duplicated, with contact between
  the copies. The user or a joint must therefore state whether a shared face is bonded or in contact. Boolean union
  makes it worse, because solids with the same name fuse and the interface vanishes.
- **There are no cylinders.** The cylinder primitive is a prism with a chosen number of sides
  (`source/ubertopo/ops/primitives.h`), Booleans refuse faces that lie on a curved surface, and the curved surfaces
  that exist are for roads and terrain. A 10 mm hole made with 64 sides is off by 6 µm at the middle of each facet, and with 32 sides by 24 µm
  (our calculation), which is comparable to the whole interference of a press fit. Facets also cause [noise in the
  contact pressure](https://docs.software.vt.edu/abaqusv2025/English/SIMACAEITNRefMap/simaitn-c-smoothsurfaces.htm),
  which Abaqus corrects only where it knows the true surface. Each inner facet edge is also a false sharp corner. On
  faceted holes, quadratic elements still work, but [raising the order further makes the result
  worse](https://arxiv.org/abs/2204.01722), because the elements then resolve those corners. An attribute saying
  "these facets approximate this cylinder" would let a mesher put curved elements on the true surface before curved
  Booleans exist.
- **Placed parts aren't exact.** A Boolean places its operands by right-angle rotations and whole-step
  translations. A bracket at 17° must be rounded, and its face then meets its neighbour only nearly. Separately placed
  parts therefore need a search for nearly coincident faces within a tolerance. The existing [overlap and clearance queries](../../plans/2026-12-24-overlap.md) are a start.
- **The grid is set for buildings.** At its usual step of 2⁻¹³ m (0.12 mm) the lattice is too coarse for fits. The range
  allows a step of about 1 µm in a box of ±64 m (our calculation), so this is a matter of choice for a part.
- **Purchased parts arrive as STEP files,** which the kernel can't read. Reading them is
  [planned as the last step of the surface work](../../design/nurbs-surfaces.md). Until then, motors, bearings and
  fasteners have to be parametric stand-ins with a mass and a stiffness, which is often the right model anyway.

One conforming complex therefore suits bonded, welded and multi-material parts. For bolted machines, separate part
meshes joined by mortar or contact are more practical: moving one part doesn't remesh the others, and repeated parts
are meshed once.

## Elements and how they fail

A bad element gives a smooth, wrong answer without any warning. The failures to design against are:

- **Locking.** Four-node tetrahedra can't bend; they have constant strain, so they stretch and shear instead
  and make the part too stiff. A comparison on 3,200 meshed models found that
  [linear tetrahedra perform poorly because of locking, and quadratic ones do as well as or better than ordinary hexahedra](https://dl.acm.org/doi/fullHtml/10.1145/3508372).
  Linear hexahedra with full integration also lock, being
  [too stiff in bending](https://ceae-server.colorado.edu/v2016/books/gsa/ch04s01.html).
- **Volumetric locking.** Rubber, and metal during plastic flow, hardly change volume. An element that must keep
  its volume at too many points can't deform at all. Abaqus warns that its
  [fully integrated quadratic solids are very susceptible](https://abaqus-docs.mit.edu/2017/English/SIMACAEGSARefMap/simagsa-c-matelastoplast.htm).
  The cure is a mixed element with pressure as an extra unknown.
- **Hourglassing.** Evaluating a linear brick at one point removes locking and saves time, but some deformations then
  cost no energy and the mesh can fold into zigzags. Codes add artificial stiffness against it and
  [recommend reasonably fine meshes](https://abaqus-docs.mit.edu/2017/English/SIMACAEGSARefMap/simagsa-c-ctmselecting.htm).
- **Thin walls meshed with solids.** In a plate bending test, one layer of quadratic solids
  [was as accurate as shells, while one layer of linear solids was completely unreliable](https://www.engineering.com/shell-or-solid-elements-for-thin-walled-parts/).

Four-node tetrahedra should therefore not be offered for stress analysis at all. Ten-node tetrahedra need one precaution: Abaqus says to use them in contact
[only with surface-to-surface discretisation](https://docs.software.vt.edu/abaqusv2025/English/SIMACAEELMRefMap/simaelm-c-solidcont.htm),
which again favours mortar-type contact.

## Which analyses matter

| Analysis | Question it answers | How it treats joints |
|---|---|---|
| Linear static | How far does it bend, where does load flow? | Fixed as tied or open |
| Modal | At which frequencies does it resonate? | Fixed; linearised about the bolted state |
| Harmonic, random vibration | How hard does it shake at given input? | Fixed, and joint damping is an input |
| Linear buckling | At what load does a slender part snap sideways? | Fixed |
| Heat flow, thermal stress | How hot, and what does expansion do? | Conductance is an input |
| Nonlinear quasi-static | Does the joint slip or open? Does the part yield? | Contact and friction solved |
| Explicit dynamics | What happens in a crash or drop? | Contact at every step |
| Fatigue | How many load cycles until a crack? | Takes stresses from the above |
| Flexible multibody | How do a mechanism's motion and flexibility interact? | Joints as constraints or stiffnesses |

**Vibration analyses are linear.** Ansys states that in random vibration
[contact stiffness is taken from the initial state and never changed](https://ansyshelp.ansys.com/public/Views/Secured/corp/v251/en/wb_sim/ds_spectral_analysis_type.html).
A joint that would open or slip under the real load is treated as intact.

**Linear buckling is optimistic.** Real thin shells have small dents that trigger collapse early. Tested cylinders
have buckled [at as little as 10 % of the theoretical load](https://ntrs.nasa.gov/citations/20205011530), with wide
scatter between nominally identical shells, so the calculated load is multiplied by an empirical "knockdown" factor.

**Explicit dynamics is priced by the smallest element.** It steps through time without solving equations, but a step
can't be longer than sound takes to cross the smallest element. For 1 mm in steel or aluminium that is about
0.2 µs, so a 10 ms impact takes some 50,000 steps (our estimate, from a wave speed near 5 km/s). One sliver tetrahedron can slow the
whole run. The usual workaround,
[adding artificial mass to the smallest elements](https://lsdyna.ansys.com/mass-scaling/), changes the physics slightly.

**Fatigue amplifies stress errors.** Life typically falls with the 5th to 10th power of stress, so a stress error of
10 % changes the life by a factor of about 1.6 to 2.6 (our calculation).
At welds the calculated stress never converges, so codes of practice extrapolate from
[points 0.4 and 1.0 plate thicknesses away](https://www.twi-global.com/technical-knowledge/published-papers/recommended-hot-spot-stress-design-s-n-curves-for-fatigue-assessment-of-fpsos-june-2001)
and use life curves calibrated for that recipe.

**Mechanisms need smaller models.** A folding arm or a gimbal undergoes large rotations while its parts deform slightly.
The Craig-Bampton method replaces each part's mesh with its [vibration modes with the interface held still, plus one
static shape per interface unknown](https://www.osti.gov/servlets/purl/1406960). A part with a million unknowns
becomes a matrix of perhaps a hundred. It also suits caching: change one part and only that part is reduced again. Two
limits apply:

- Every interface unknown is kept, so a large contact patch makes the reduced model big again unless the interface is
  reduced too, which is the subject of that paper.
- NASA's guidance is to keep modes to [at least 1.5 times the highest frequency of
  interest](https://ntrs.nasa.gov/citations/20240008217). In the case studied there, results settled only at about
  eight times, so the cutoff has to be checked.

## Solving at assembly scale

As a guide to size: forty parts with 100,000 to 300,000 unknowns each give 4 to 12 million (our estimate for
quadratic tetrahedra without heavy local refinement).

**Direct solvers** factorise the matrix. They are robust, indifferent to bad element shapes, and cheap for repeated
loads. They cost memory: Ansys gives
[about 10 to 20 GB per million unknowns for the factor, and 1 GB for the matrix itself](https://ansyshelp.ansys.com/public/Views/Secured/corp/v271/en/ans_per/perlineqsolv.html).
By that figure the assembly above needs 40 to 240 GB, so a workstation handles the lower end. Above that
the need grows faster than the number of unknowns.

**Iterative solvers** need far less memory. For elasticity the usual choice is conjugate gradients preconditioned by algebraic
multigrid, which builds a hierarchy of coarser systems from the matrix. It works well only if told how
rigid bodies move, [as six vectors computed from the node coordinates](https://arxiv.org/pdf/2202.09056). The iteration
count rises with stretched elements, thin walls, nearly incompressible materials and big stiffness jumps. Steel
screws in thin plastic shells bring most of these at once.

**Contact makes both harder.** If contact forces are extra unknowns, the system is no longer positive definite and
standard multigrid doesn't apply. If contact is imposed by stiff springs, the matrix is ill-conditioned. Remedies are
current research: [multigrid that carries the contact constraints to the coarse
levels](https://arxiv.org/abs/1912.09056v4), and [a filtered version that treats the directions disturbed by contact
separately](https://arxiv.org/html/2505.18576v1), run on up to about 300 million unknowns, but without friction. For a
product on one machine, we would plan for linear problems up to roughly ten million unknowns and frictional contact up
to about a million (our judgement, not a published limit).

Incremental Potential Contact, from computer graphics, [guarantees states without intersections](https://par.nsf.gov/servlets/purl/10170679),
at the price of smoothed friction and [ill-conditioned systems](https://arxiv.org/html/2407.00046v1). It is attractive
for snap-fits, soft parts and large motion. We found no validation against bolted-joint measurements.

**GPUs** help in two ways:

- A GPU direct solver gave COMSOL [nearly five times the speed of a dual-Xeon machine at 0.9 to 2.4 million unknowns, and
  twice in a wheel-rim stress example](https://www.comsol.com/release/6.4/gpu-acceleration). These are vendor figures, and GPU
  memory limits the size.
- Methods that never assemble the matrix, combined with multigrid, make [high-order elements cheaper per unknown than
  low-order ones](https://arxiv.org/abs/2204.01722). They need curved elements on curved surfaces, for the reason
  given above.

[solvers-and-integration.md](solvers-and-integration.md) covers the available codes and their licences.

## What can be trusted

Three questions have to be answered separately.

**Is the code right?** The strongest test is the method of manufactured solutions: choose a displacement field, derive
the load that would cause it, and check that the error falls at the theoretical rate. A commercial solver tested this
way showed [second-order convergence of displacement](https://arxiv.org/pdf/1902.07608) with linear elements. Stress
is a derivative of displacement and converges one order more slowly, so displacement is the better result on any given
mesh. The NAFEMS benchmarks are standard problems with agreed answers. In
LE10, a thick plate with a target stress of 5.38 MPa, COMSOL's example
[is about 6 % off on a coarse mesh](https://doc.comsol.com/6.4/doc/com.comsol.help.models.sme.thick_plate/thick_plate.html):
correct code, poor mesh.

To check **whether the mesh is fine enough**, refine the mesh and compare the results. At a sharp inner corner the
comparison never settles, because the exact elastic stress there is infinite:
[the reported value just grows as the elements shrink](https://help.solidworks.com/2017/english/solidworks/cworks/r_assessing_stress_hot_spots.htm).
Such corners also slow convergence elsewhere, unless
[the mesh is graded towards them](https://arxiv.org/html/2407.03303v1). A kernel knows where its sharp inner edges are.
It can mark them, refuse to report a peak there, and offer the stress a set distance away or a fillet.

Engineers can learn **whether the model behaves like the real thing** only from tests, preferably blind ones. In
Sandia's first fracture challenge, [the predictions of thirteen teams varied widely, with a "striking lack of
consistency"](https://link.springer.com/article/10.1007/s10704-013-9904-6). In the second, [eight of fourteen teams
came within 10 % of the experimental scatter up to the peak load](https://www.osti.gov/servlets/purl/1346780), and the
onset of cracking stayed hard to predict. Experts studied these tests, and the specimens were single metal parts.

The percentages below are our judgement for metal parts with known properties and a converged mesh. They are informed by
the sources above but are not measured limits.

| Output | How far to trust it |
|---|---|
| Mass, centre of gravity | As good as the CAD model and densities |
| Load path, reaction forces | Good if the supports are right |
| Displacement of a part | Within a few per cent |
| Displacement of a bolted assembly | About 10 to 30 %, set by joint stiffness |
| Low natural frequencies | About 10 % for one careful joint; 20 % or more for an untested assembly |
| Stress away from joints and corners | About 10 % |
| Peak stress at a fillet | Good only with local refinement and the true radius |
| Peak stress at a sharp corner or under a bolt head | Meaningless as a number |
| Resonant response, damping | A factor of ten or more without a test |
| Joint slip load | No better than friction and preload, so ±30 % or more |
| Buckling of thin shells | Upper bound only |
| Failure load, fatigue life | Failure load for ranking designs; life to an order of magnitude |

For comparison, the target for matching the Orion model to its test was frequencies within 5 %. After months of work
most were within about 7 %, and even then [the model shared the load wrongly between parallel
paths](https://ntrs.nasa.gov/citations/20190001819). [calibration.md](calibration.md) covers how measurements feed
back into the model.

## What this suggests for UberTopo

1. **Describe joints first.** A joint record names its two faces or parts, its kind, and ranges for preload, friction,
   stiffness, damping and gap. It is useful with any solver.
2. **Run two bounding cases by default:** joints as stiff as possible (bonded over the whole contact area) and as soft
   as reasonable (tied only near the bolts). If both satisfy the requirement, joint detail doesn't matter. If they
   disagree, the user knows what to test. Two linear solutions usually cost less than one with contact. They should
   bracket stiffness and most low frequencies, though not local stress or damping. In the C-beam study a similar pair
   bracketed the measured frequencies of the bending modes that work the joint, but not of every mode. Errors in shape
   or fit-up also fall outside the bracket.
3. **Build the geometry-to-mesh step around the kernel's strengths:** surface meshes shared across regions, facets that remember
   their cylinder, node duplication on contact faces, marked sharp corners, and shells from designed sheets. Volume meshing and
   solving can be borrowed.
4. **Start with linear statics, modes and heat flow on ten-node tetrahedra and shells.** Add preloaded contact next, since
   it answers whether joints slip and open. Leave crash, crack growth and detailed friction damping to external codes.
5. **Keep an immersed solver in mind for printed parts,** where infill makes body-fitted meshing impractical.

## Sources and limits

**Opened and checked:** the Tribomechadynamics paper, the plate reassembly study, the Orion test report, the current
NASA fastener standard (5020B), the Sandia reports on C-beams, analysts' time, model reduction and the second fracture
challenge, NASA's papers on buckling and mode cutoffs, the paper on trimmed surfaces, and the arXiv papers. The
frequencies and damping quoted from the Tribomechadynamics paper are our readings from its plots, good to about 1 Hz
for frequency.

**Everything else is known only from search extracts or abstracts,** because the pages were unreachable: chiefly the
software vendors' documentation, the bolted-panel scatter, the notes on embedding, press fits, adhesives, bearings and
contact conductance, the element comparison, the hexahedral survey, the first fracture challenge and the weld recipe.
Check those numbers before they set a requirement. The 90 % damping share is second-hand: the paper takes it from an
earlier one.

The statements about UberTopo come from its design documents and headers, read directly in December 2026.

We looked for these and didn't find them: joint stiffness errors over many different assemblies; a general rule for
fit-up gaps; GPU solve times for bolted assemblies with contact; and an independent assessment of meshless commercial
tools on contact assemblies.
