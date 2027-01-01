# Solvers, and how simulation could fit into UberTopo

UberTopo could offer useful linear structural analysis sooner than its feature list suggests, because the numerical
core of it already exists. litestl has a parallel sparse factorization with bit-identical results. As a test we
wrote about fifty dense lines that assemble ten-node tetrahedra on top of it. On a plastic bracket with 119,000
unknowns it agreed with the open-source solver CalculiX to six digits for deflection, and to about one part in a
million for natural frequencies.

Most of the work lies on either side of that solve: bodies with true cylinders, STEP import, a volume mesher,
physical material data, and a way to run long jobs. Contact, plasticity, crash and fluid flow are different
matters. Mature programs exist for them, and rewriting those would be a poor use of effort.

We therefore propose:

1. Describe a simulation in UberTopo's own terms (parts, materials, loads, joints), and keep that description
   independent of any solver.
2. Start by running a mesher and CalculiX as separate programs, installed by the user.
3. Bring linear statics, natural frequencies and heat flow in-house on litestl's solver, with CalculiX as the
   check.
4. Leave contact with friction, plasticity, crash and flow to external programs.
5. Run slicers, meshers and solvers as jobs outside the procedural graph. A graph reads their stored results by
   content hash, so strict determinism survives.

The third-party rules used to cover only external format converters (DEC-004) and GPL code as an offline test check
(DEC-002). Since 26 December 2026 a feature may also depend on an external solver or mesher that the user installs
([DEC-030](../../decisions.md)).

## The software worth knowing

Releases and licences in this section were read from the projects' repositories or package pages on 26 December
2026, unless a link or note says otherwise.

### Structural solvers

**[CalculiX](https://github.com/Dhondtguido/CalculiX)** is our first choice as an external solver. It is one
program that reads one text file (a "deck") and writes results. Its README says the input format is based on that
of Abaqus, the commercial standard, so an exporter for one nearly serves the other. The source has routines for
bolt preload, mortar contact (which couples two surfaces whose meshes don't match), natural frequencies, cyclic
symmetry, heat transfer and radiation. Those are most of the things that [assembly-fem.md](assembly-fem.md) and
[rocket-engines.md](rocket-engines.md) ask for. Version 2.24 appeared in November 2026. The README names a single
author for the solver, which is a risk. Its licence is the GPL, version 2.

It must be run with one solver thread. Its default linear solver, SPOOLES, has [a known fault with several
threads](https://github.com/Dhondtguido/CalculiX/issues/74), still open, that silently changes results. One
user measured wrong static answers in 1 to 2% of runs on an ordinary PC. We saw it too: with four threads, four of seven runs of the
frequency test below gave different numbers, up to 0.1% off, without any warning. Five runs on one thread agreed in
every printed digit. Setting `CCX_NPROC_EQUATION_SOLVER=1` avoids it.

**[Code_Aster](https://gitlab.com/codeaster/src)**, from the French utility EDF, is the stronger second opinion.
EDF publishes [the source, the test cases and more than 23,000 pages of
documentation](https://www.edf.fr/groupe-edf/innover/rd-un-savoir-faire-mondial/nos-offres/nos-logiciels-et-codes-de-calcul/codeaster).
Those test cases with known answers would be valuable even if we never ran the program. Code_Aster takes more work to
install and to drive, and much of the documentation is in French. The license is the GPL version 3, and EDF tagged
release 18.2.2 this week.

**[Elmer](https://github.com/ElmerCSC/elmerfem)** suits problems that couple heat, electromagnetics and mechanics,
such as a motor. Its main library is LGPL, but [most physics modules are
GPL](https://github.com/ElmerCSC/elmerfem/blob/devel/license_texts/ElmerLicensePolicy.md).

### Libraries for writing a solver

These are toolkits, not finished analysis programs. [MFEM](https://github.com/mfem/mfem) (BSD, 4.10) is the one we
would study most closely: C++, high-order elements, GPU support and a licence without conditions that matter here.
[deal.II](https://github.com/dealii/dealii) (Apache or LGPL, 9.8) has the best teaching material in our judgement.
[FEniCSx](https://github.com/FEniCS/dolfinx) (LGPL, 0.12) compiles equations written almost as in a textbook, which
makes it good for trying a formulation before writing it in C++. [MOOSE](https://github.com/idaholab/moose) (LGPL)
and [Kratos](https://github.com/KratosMultiphysics/Kratos) (BSD with an advertising clause) are large frameworks
for coupled physics. Adopting one would mean adopting its architecture.

Below them sit the linear solvers. [PETSc](https://github.com/petsc/petsc) (BSD) offers nearly every method behind
one interface, and [hypre](https://github.com/hypre-space/hypre) (Apache or MIT) is the reference for algebraic
multigrid, the method UberTopo would need for large models. DEC-002 rules out linking any of these, but all can be
read, and the permissively licensed ones can be run offline to check our own code.

### Fluids, motion and coupling

For flow, [OpenFOAM](https://github.com/OpenFOAM/OpenFOAM-dev) (GPL) is the general choice and
[SU2](https://github.com/su2code/SU2) (LGPL) is stronger where the aim is to optimise an aerodynamic shape. For
moving mechanisms, [Project Chrono](https://github.com/projectchrono/chrono) (BSD) is aimed at engineering, with
flexible bodies and vehicles, while [MuJoCo](https://github.com/google-deepmind/mujoco) (Apache) is faster to set
up and comes from robotics. [preCICE](https://github.com/precice/precice) (LGPL) couples separate solvers, for
example flow and structure, by exchanging values on their common surface.

### GPU and differentiable codes

A differentiable solver returns not only a result but its derivative with respect to the inputs, which is exactly
what fitting material constants needs ([calibration.md](calibration.md)). [NVIDIA
Warp](https://github.com/NVIDIA/warp) (Apache) compiles Python functions to GPU code with derivatives.
[Newton](https://github.com/newton-physics/newton), built on it, targets robots; [NVIDIA names MuJoCo Warp as its
main backend](https://developer.nvidia.com/newton-physics). We found no independent test of its accuracy for stress
analysis. [JAX-FEM](https://github.com/deepmodeling/jax-fem) is real FEM with derivatives, including plasticity,
but its licence is GPL 3. [material-point-method.md](material-point-method.md) covers particle codes. For linear
elasticity none of this is necessary: the derivative of a displacement with respect to a stiffness constant needs
one more solve with the matrix that is already factorised.

### Volume meshers

A volume mesher fills a closed surface with tetrahedra. This is the piece we would least like to write, and also
the piece where licences are most awkward.

| | What it does best | Licence | State |
|---|---|---|---|
| [Gmsh](https://pypi.org/project/gmsh/) | Good quadratic meshes with size control; reads STEP; writes CalculiX decks | GPL; AGPL 3 for the 5.0 packages | 5.0.0, December 2026 |
| [Netgen](https://github.com/NGSolve/netgen) | Similar range, usable as a library | LGPL 2.1 | October 2026 |
| [TetGen](https://wias-berlin.de/software/tetgen/FAQ-license.jsp) | Fills an exact triangulated surface without changing it | [AGPL 3, or a paid licence](https://wias-berlin.de/software/tetgen/FAQ-license.jsp) | 1.6 (2020) |
| [fTetWild](https://github.com/wildmeshing/fTetWild) | Accepts broken input; moves the surface within a tolerance | MPL 2.0 | Active, no releases |
| [MMG](https://github.com/MmgTools/mmg) | Improves and refines an existing mesh | LGPL | 5.8, 2024 |

Gmsh is the practical default and fTetWild the fallback for bad input. fTetWild's moved surface is a real
disadvantage here, because faces would lose the exact correspondence that lets loads follow them. The change in
Gmsh 5 needs attention. Its own code is still GPL, but [the packages on PyPI](https://pypi.org/project/gmsh/) bundle
AGPL components, and its credits file says that such a build is under the AGPL as a whole. Those conditions also reach
programs offered over a network. Version 4.15 was still GPL.

### Commercial tools, and a warning from FDM

The large general programs (Ansys, Abaqus, Nastran, COMSOL) set the scope that experts expect. The simulation
modules inside CAD programs are the better model for workflow, because their users are designers. Fusion, for
example, [finds contacts between bodies automatically and makes them bonded by
default](https://help.autodesk.com/cloudhelp/ENU/Fusion-Simulate/files/SIM-AUTOMATIC-CONTACTS.htm). That gives an
answer at once, and one that is too stiff wherever parts can really separate.
[SimScale](https://www.simscale.com/open-source/) shows that a commercial product can be built on Code_Aster,
CalculiX and OpenFOAM. nTop, a design tool for lattices, solves simple cases itself and [exports decks to Abaqus,
Ansys and LS-DYNA](https://learn.ntop.com/lessons/importing-and-exporting-simulation-data) for the rest. That is
the split we propose.

For printed parts, the expert tools already use the toolpath. Abaqus has [a module that intersects a toolpath with a
mesh](https://docs.software.vt.edu/abaqusv2024/English/SIMACAEANLRefMap/simaanl-c-amtoolpathmeshintersect-activating-toolpath-mesh.htm)
to decide what each element contains and when it is laid down. Markforged's software could [pass its toolpaths to
Digimat, which mapped the fibre directions onto the
mesh](https://www.compositesworld.com/kc/techdays-design-simulation-testing/articles/how-to-validate-3d-printed-composite-part-performance)
and was calibrated on printed coupons.

The tool closest to our purpose no longer exists in its original form. Teton's SmartSlice was a finite element check
inside Cura, the slicer of Ultimaker. [It launched in
2020](https://www.compositesworld.com/products/teton-launches-smart-slice-simulation-3d-printing-tool), [Markforged
bought the company in 2022](https://www.voxelmatters.com/teton-simulation-software-acquired-by-markforged/), and the
technology became [a feature of a Markforged subscription](https://markforged.com/simulation) for that firm's own
printers. Autodesk's Helius composite tools were [withdrawn the same
year](https://www.autodesk.com/products/helius-pfa/overview). We found no current vendor-neutral product that reads an
ordinary user's slicer output and predicts strength. That is an opening. It may also be a sign that calibrating other
people's printers was hard to sell, and we found no public account of which.

### File formats

Three formats are enough to begin with, and a fourth is needed for purchased parts:

- **The Abaqus/CalculiX deck** for sending models out. It is plain text, with named sets of nodes and elements, so
  our names can travel with the mesh.
- **VTK's formats** for results that ParaView or another viewer should open. The XML form (VTU) is simple to write.
  The newer HDF5 form supports time series, but its documentation still [calls it
  incomplete](https://docs.vtk.org/en/latest/vtk_file_formats/vtkhdf_file_format/vtkhdf_status.html).
- **3MF** for printing. It also has [a volumetric extension](https://github.com/3MFConsortium/spec_volumetric) for
  properties that vary through a part. We found no slicer that uses it for strength.
- **STEP AP242** for incoming parts. The standard can also carry [assembly motion and triangulated
  shapes](https://www.prostep.org/mediathek/fact-sheets/iso-10303-242).

Nastran's bulk data format comes next if aerospace partners matter. Exodus, MED and CGNS can wait: they serve
particular codes (MOOSE and other US laboratory codes, Code_Aster, and flow solvers). For system models, such as an
engine cycle or a drone's controller, [FMI](https://fmi-standard.org/) packages a simulation as a component that
other tools can run, and its site lists more than 230 supporting tools. It fits exporting a reduced model of an
assembly, not exchanging meshes.

## What UberTopo already has

**A sparse direct solver.** litestl's `solve/` directory holds a multifrontal LDLᵀ factorization: it orders the
unknowns so that the matrix splits into independent dense blocks and factorises them in parallel. It was written for
UV unwrapping, and it is documented to give the same bits on any machine and thread count. It accepts only positive
definite matrices, so ties between parts must be eliminated from the equations or added as stiff springs, not as extra
unknowns. Eigen, the vendored alternative, offers simple direct factorizations and conjugate gradients, but no blocked
Cholesky of its own, no multigrid and no eigenvalue solver for sparse matrices. For this purpose litestl's solver is
already the better one.

**Topology that knows both sides of a wall.** Regions, shared faces and persistent IDs give a matching
multi-material mesh and stable places to attach loads. [assembly-fem.md](assembly-fem.md) explains this, and the
trap that goes with it: a shared face means *bonded*. Anything that can slide or open must be stated as a joint,
with separate nodes on each side.

**Certified distance queries.** The clearance query (`source/ubertopo/topo/query/clearance.h`) returns a proven
interval for the distance between two placed bodies and the faces that attain it. This is the right test for "do
these parts touch?". It reports the nearest place, however, not the whole contact area, so finding every pair of
touching faces needs another query on the same search structure.

**Connectors and mates.** Prototypes carry named connectors, and a `fastened` mate places one part on another
([procedural-placements.md](../../design/procedural-placements.md)). It is the natural owner of a joint record:
bolt size, preload, friction. Hinges and sliders are planned, not built.

**Typed attribute columns.** A schema carries a unit and a physical quantity (DEC-007), and DEC-012's families of
attributes, used today for several UV layouts, would suit several load cases. Regions record whether they are solid
or empty, and DEC-028 explicitly leaves materials for later, stored beside that.

**A deterministic graph evaluator with a content-hashed cache,** and a hook for data from outside, discussed below.

## What is missing

We checked the two largest gaps against the source. **There are no true cylinders in solid modelling.** The cylinder
primitive in `source/ubertopo/ops/primitives.h` is a prism, Booleans refuse faces that lie on a curved surface, and
the curved surface kinds that exist serve roads, slopes and terrain. **STEP can't be read**; a reader of our own is
[planned as the last step of the surface work](../../design/nurbs-surfaces.md). Until then, an external converter
built on [Open CASCADE](https://github.com/Open-Cascade-SAS/OCCT) (LGPL with an exception) could deliver a
triangulated part whose triangles remember their original face and its cylinder or plane. DEC-004 already allows
such a converter.

The other gaps:

- **Scale.** The `shape` module's grid is 2⁻¹³ m, about 0.12 mm, and its shortest permitted outline side is 1 cm
  (`source/ubertopo/shape/units.h`). A printed layer is of the same order as the grid. The kernel itself accepts a
  finer step, so mechanical parts need their own frame with a step near 1 µm, and different limits.
- **Volume meshing,** including the promotion of straight edges to curved ones on faces that approximate a
  cylinder.
- **Materials** with density, elastic constants, conductivity, strength, their directions, scatter and source.
- **A load and joint model** that refers to persistent IDs and says what happens when a face it names disappears.
- **Results.** A stress field lives on mesh nodes, which have no persistent identity. Results must be stored with
  their own mesh, plus a map from mesh faces to B-rep faces, not as attributes of the model.
- **Export for slicers.** We found no STL or 3MF writer in the source. It is a small piece, but printing needs it.
- **Long jobs.** The evaluator has no cancellation, progress report or cache on disk that we could find. Its cache
  is in memory.

## How far our own solver would reach

The cost of a direct solver depends on the shape of the part. The factor contains many more nonzeros than the
matrix, and in three dimensions this "fill" grows faster than the model. The arithmetic grows with [the power 3/2
of the unknowns in 2D and with their square in 3D](https://arxiv.org/abs/2511.07773). We measured litestl's solver
on elasticity problems, on a 4-core 2.1 GHz virtual machine with 15 GB of memory.
Ordering the unknowns took another 0.5 to 8 s:

| Model | Unknowns | Factor entries | Factorise | Peak memory |
|---|---|---|---|---|
| Solid cube, 32³ cells | 104,544 | 113 M | 4.7 s | 1.9 GB |
| Solid cube, 40³ cells | 201,720 | 282 M | 15.9 s | 4.5 GB |
| Solid cube, 64³ cells | 811,200 | needs 18.9 GB | out of memory | – |
| Plate, 200 × 100 × 4 cells | 303,000 | 172 M | 3.9 s | 2.4 GB |
| Plate, 400 × 200 × 4 cells | 1,206,000 | 823 M | 48 s | 10.8 GB |
| Bracket with two holes, ten-node tetrahedra | 118,617 | 57 M | 3.3 s | not recorded |

Most drone and printed parts resemble the plate and the bracket more than the cube. So on a workstation with 64 GB
the existing solver should handle single parts and small assemblies of one to a few million unknowns (our estimate
by extrapolation). The forty-part assembly in [assembly-fem.md](assembly-fem.md), with 4 to 12 million, is beyond
comfortable reach.

The usual remedy is an iterative method, which needs little memory, but a simple one is not enough. Conjugate
gradients with a block-diagonal preconditioner took 357 iterations and 9 s on the 40³ cube, faster than
factorising. On the smaller plate, however, it needed 4,076 iterations and 139 s, against about 6 s for the direct
solver with its ordering step. (The iterative code used one thread and the direct solver four, which can't explain
a factor of more than twenty.) Thin parts are what we expect to see, so the step after the direct solver is
multigrid, not plain conjugate gradients. It must be a form made for elasticity, whose coarse levels can represent
rigid motions, because simple multigrid also slows down on thin parts.

The bracket is an L-shaped part of 80 × 40 × 60 mm, held at one end and loaded with 20 N. Our prototype and
CalculiX 2.21 read the same mesh:

| | Prototype on litestl | CalculiX |
|---|---|---|
| Mean deflection of the loaded face | 0.799861 mm | 0.799861 mm |
| First natural frequency | 301.33 Hz | 301.33 Hz |
| Fourth natural frequency | 1719.11 Hz | 1719.11 Hz |
| Static run, whole program | about 5 s | 13 s |
| Five frequencies, whole program | about 26 s | 18 s |

The prototype used four threads and CalculiX one. A hand calculation gives similar values: a cantilever 72 mm long
with the plate's cross-section deflects 0.69 mm and vibrates at 324 Hz, and the real joint to the upright is softer
than a rigid wall. The agreement shows that both programs solve the same equations correctly on one mesh, not that
either predicts a real bracket. The speed is no verdict on CalculiX, since we ran Ubuntu's old package, and newer
builds can use faster solvers. Our frequency code is the simplest that works, and a proper Lanczos method should be
several times faster (our estimate).

### What in-house statics and modes would cost

The numerical core is small and the product around it isn't. As a rough estimate, in lines of C++ including tests:

| Piece | Our estimate | Reasoning |
|---|---|---|
| Tetrahedral and shell elements, loads, supports, bonded ties, stress recovery | 5,000–8,000 | The prototype is 50 dense lines for one element, two load types and no error checks |
| Eigenvalue solver and rigid-motion detection | 1,000–2,000 | Sits on the existing factorization |
| Multigrid for elasticity | 2,000–4,000 | litestl's whole `solve/` directory is 9,600 lines. The least certain row, because thin parts are hard for it |
| Volume mesher | 20,000 or more | fTetWild's source is about 28,000 lines and TetGen's main file 36,500 |
| Contact, plasticity, large deformation | not advised | CalculiX's source is about 338,000 lines, much of it for this |

These could be wrong by a factor of two either way. They leave out what every route needs, including the external one:
the simulation description, deck and result files, the job runner, the G-code reader and the user interface. Together
those may well cost more than the first two rows. The order is more certain: the mesher costs more than the
solver, so an external mesher should outlive an external solver.

## Separate program, library, or our own

**Running a separate program** gives the widest physics for the least code, and a failure in it can't take UberTopo
down. The price is installation, version differences, text files, and results that depend on someone else's build. A
GPL program may be used this way: the Free Software Foundation says that programs which communicate through pipes,
sockets and command-line arguments [are normally separate](https://www.gnu.org/licenses/gpl-faq.html), so the GPL
doesn't extend to the caller. It adds that exchanging complex internal data structures can change that. [A German
legal institute is more
cautious](https://www.ifross.org/en/program-forks-gpl-licensed-program-system-or-vice-versa-call-derivative-work)
about closer forms of communication. A documented input deck written to disk is the clearest case. If the user
installs the program we distribute nothing. If we ship it, we must also supply its source and licence. This is our
reading, not legal advice.

**Linking a library** would put MFEM or hypre inside the process, fast and without files. The licences allow it,
but DEC-002 doesn't, and the libraries wouldn't share litestl's bit-exactness. We see no need strong enough to
reopen that rule now.

**Writing our own** fits where the method is settled, the code is modest and close ties to the model matter. Linear
statics, modes and heat flow meet all three conditions. It would also be the only solver allowed inside a strict
procedural run.

## Running the user's slicer

[fdm-parts.md](fdm-parts.md) covers the options of each slicer and what its output contains. Here the question is
how to treat it as an external program.

**Finding it.** Look at a path the user set, then the usual install places, and ask the program for its version.
Always show what was found. PrusaSlicer's current README says that its Linux version is [distributed only through
Flathub](https://github.com/prusa3d/PrusaSlicer), so there may be no ordinary executable to find, and the sandbox
sees only certain folders. The working directory must be one that it can read.

**Profiles.** The user's profiles sit in the slicer's own settings folder, and some inherit from others. A project
file saved by the slicer is safer than rebuilding them. We should copy the resolved settings into the simulation
record, because the user will edit the profile later.

**Safety.** The slicer is trusted, since the user chose it, but project files from others may not be. A PrusaSlicer
profile can name a script to run on the finished G-code. Version 2.7.2 asks "Continue(Y/N)?" on the console when it
loads such a profile. Our first attempt hung there, because nobody was at the console. With console input closed it
stopped at once, wrote no file, and still reported success. So close the program's input, set limits on time and
memory, use a new temporary folder, and check that the output exists. Pass arguments as a list, never through a
shell, and remove script settings from projects that the user didn't write.

**Determinism.** We sliced the bracket with PrusaSlicer 2.7.2 five times, once restricted to a single processor and
once under another file name. The 4.6 MB files were identical except for the first line, which [contains the time
of day](https://github.com/prusa3d/PrusaSlicer/blob/version_2.9.8/src/libslic3r/utils.cpp). So the key for a cached
run is the hash of program version, geometry and resolved settings, and the hash of the *output* must skip that
line. This was one part, one old version and one machine. We didn't test other operating systems, where rounding
may differ, or OrcaSlicer.

The cache key says when a slicer run can be reused. It doesn't say whether a material calibration still applies. A
new slicer version may change the paths under identical settings, so [calibration.md](calibration.md) asks for a
fingerprint computed from the G-code itself, and we agree. The two should be stored separately.

**Meshers need the same care.** Gmsh gave identical files in repeated runs on one thread, but a different mesh in
every run on four threads, both in version 4.12 and in the new 5.0. If a mesh must be reproducible, run Gmsh with
one thread, or keep the mesh and never regenerate it.

## Fitting external runs to the graph evaluator

The evaluator assumes that an operation is a pure function: equal inputs give equal bits. It uses that to skip
work, and a strict run is refused if any operation isn't marked exact. An external program breaks the assumption.
It may be missing, may be a different version on another computer, may take an hour, and may fail for reasons that
aren't in its inputs.

The evaluator already has a mechanism we can copy. Large grids aren't stored in a graph's text. The text names a
hash, and a `DataSource` (`source/ubertopo/proc/data_source.h`) supplies the grid and is checked against that hash.
Simulation could work the same way:

- A **job** runs outside the evaluator. It takes a request (program, version, input hashes, settings), runs the
  program, checks the result and stores it on disk under the hash of its content, together with a record of the
  request.
- The **graph** refers to the result by that content hash. A strict run reads it, or stops with an error naming the
  hash that is missing. It never starts a program.
- When an upstream dimension changes, the request no longer matches and the result is **stale**. The author sees
  the old result marked as old, and decides when to run again. In ordinary fast runs this could happen
  automatically for quick jobs.

This also answers progress and cancellation. The job owns a process, can stop it, and can read its progress from
the log, so the evaluator needs no change. An in-house linear solver could be an ordinary operation as well, at least
for models that solve in seconds, provided that its element code is written to be bit-exact like the factorization.

A design loop, such as "thicken the rib until the first frequency exceeds 80 Hz", would then run at the job level,
evaluating the graph many times. Hiding such a loop inside one graph operation would make it impossible to stop or
inspect.

### Where the code goes

DEC-027 asks for a run part without coredcc and, if needed, an author part. That split is natural here. The run
part (say `sim/`) would hold the simulation description, meshing, deck writing, result reading, the in-house solver
and the job runner, and would be usable from tests and batch programs. The author part, in `dcc/`, would hold the
commands for placing loads and choosing materials, the job list and the display of results. The job runner is
general, so starting processes with limits probably belongs in litestl.

### Units, frames and size

Decks carry no units. A model in metres with a modulus in megapascals runs without complaint and is wrong by a
million. UberTopo works in metres, so writing every deck in SI units is the safest internal choice. FDM users and most
published decks think in millimetres, newtons and tonnes. The writer should convert in one place, state the system in a
comment, and be tested by a cantilever with a known answer. Each mesh should be written relative to a local origin
near the part.

Results are large. One static load case for the 119,000-unknown bracket gave a 12 MB text file from CalculiX. Ten
million unknowns and fifty saved states would then come to about 50 GB (our extrapolation). We should convert to a
binary form at once, keep displacements, and recompute stress where it is asked for. By default keep summaries,
such as reactions and peak values by region, with the model, and treat full fields as a cache that may be deleted.

## A proposed order of steps

Each step gives something usable and answers a question that decides whether the next is worthwhile. The
order is a proposal.

1. **One part, end to end, with external programs.** A mechanical-scale frame, materials and loads on persistent
   IDs, export to Gmsh and CalculiX, results shown on the model. *It proves* that loads survive an edit and that
   the geometry is clean enough to mesh. Until step 5, holes are polygons, so deflections and frequencies can be
   trusted but not peak stresses at a hole.
2. **The same on litestl's solver,** for statics and frequencies, compared automatically with CalculiX and with
   published benchmarks such as [the thick plate
   LE10](https://abaqus-docs.mit.edu/2017/English/SIMACAEBMKRefMap/simabmk-c-le10.htm). *It proves* that ordinary
   parts can be analysed with nothing installed except a mesher.
3. **One printed part through the user's slicer,** with bead directions mapped to elements, constants from a few printed
   coupons, and a printed bracket as the test. *It proves*, or disproves, that toolpath data improves a prediction enough to matter. This is the step
   with the most to learn. It needs only step 1 and an STL or 3MF export, so it could run alongside step 2.
4. **Joints.** Bonded and near-bolt bounding cases in-house, then preloaded contact through CalculiX. *It proves*
   that a joint record is a sufficient description of an assembly.
5. **Geometry for real parts:** facets that remember their cylinder, a STEP converter, and later true curved
   solids. *It proves* that purchased and imported parts can be used. If the first users bring STEP files, this
   should move up to second place.
6. **Size:** multigrid, and only then our own mesher or a GPU, if measurements ask for them.

The main alternative is to stop after a good exporter and leave analysis to other tools. Exporting alone costs the least
and honestly admits that the expertise lies in those tools. The alternative gives up quick feedback while designing, and
it gives up the link with slicer and calibration, which is the part that other tools don't offer. The opposite, building
the in-house solver first, would delay everything we can only learn from real parts. We need an external solver as a
check anyway.

The owner has decided that external solvers and meshers may be used if the user installs them, and that mechanical
parts are a supported scale (DEC-030). The limits and the grid step for such parts are still to be chosen.

## Sources and limits

**Measured by us,** on 26 December 2026, with throwaway code that isn't in the repository: the two solver tables, the
slicer, Gmsh and CalculiX repeatability tests, and the file sizes. A second reader reran the bracket, both smaller
grids and the Gmsh test, with the same results apart from timing. The cubes and plates used eight-node bricks on
regular grids. Each timing is a single run on a shared virtual machine, so treat times as rough. litestl was at the
commit that UberTopo pins.

**Read directly:** UberTopo's source and design documents; the repositories, tags and licence files of the solvers
and slicers (not their full documentation); package pages on PyPI. The line counts come from the same sources,
TetGen's from a copy in a Python wrapper. The CalculiX features were identified from the names of its source files
and from an extract of an older manual. We ran only its linear statics and frequencies.

**Seen only as search extracts or summaries:** the CalculiX fault report, the commercial products, SmartSlice's
history, Code_Aster's documentation figures, SimScale's use of open solvers, TetGen's licence page, the FMI and VTK
statements, and the GNU licence FAQ, whose site we couldn't open. Of the paper on the growth of factorization cost we
read only the relevant passages.

**Looked for and not found:** a statement from any slicer's makers about repeatable output; the state of SmartSlice's
technology after 2022 beyond Markforged's own page; and independent accuracy tests of the GPU engines for stress
analysis.
