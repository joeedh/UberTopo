# Is the material point method good enough for physical answers?

The material point method (MPM) can give physically valid answers, but engineers should seldom choose MPM for very
viscous mixing, and we found nobody who has shown MPM to be right there. Our recommendation depends on the question.

* **A full vessel of thick, simple fluid** (torque, pressure, stretching, how well it mixes): compute the flow with
  finite elements or a boundary method, and carry tracer particles in it. MPM adds errors here and solves no problem
  that the others have.
* **A partly filled mixer, folding surfaces, or a paste with a yield stress or elastic memory:** MPM is a reasonable
  candidate, because surfaces and material history come at no extra cost. Trust torque and flow patterns only after the
  checks listed at the end, and don't trust long-time mixing measures without a comparison against a second method.
* **Breaking, piling and flowing solids** (soil, snow, crash debris, crushed foam): this is MPM's home ground, with
  published comparisons to experiment.
* **Stiff parts that stay in one piece:** use ordinary finite elements ([assembly-fem.md](assembly-fem.md)).

Graphics programs built on MPM solve the same equations, so the difference between plausible and valid isn't the name of
the method. It lies in how walls, volume, time steps and particle spacing are handled, and in whether anyone measured
the result. We wrote a small MPM program to measure those effects; its results are in
[mpm-experiment.md](mpm-experiment.md) and are used below.

## How it works

In the finite element method (FEM), space is divided into elements, and an integral over each element is evaluated at
a few fixed points inside it. MPM uses an ordinary grid in the same way, but the integration points are particles that
travel with the material. Each carries mass, velocity, deformation and whatever history the material law needs. One
step has four parts: particles pass mass and momentum to the grid, forces are computed and the grid velocity is
updated, particles take their new velocity and deformation from the grid and move, and the grid is thrown away. Since
the grid never deforms, it never tangles, however far the material flows.

This also contains the method's main weakness. In FEM the integration points sit where theory says they should. In MPM
they sit wherever the flow has taken them.

Sulsky, Chen and Schreyer published the method for solids [in
1994](https://users.cs.utah.edu/~mhall/cs6963s09/lectures/Sulsky_1994.pdf), extending [FLIP, a particle method for
fluids from 1986](https://en.wikipedia.org/wiki/Material_point_method). It has since developed in
[mechanics](https://research.monash.edu/en/publications/material-point-method-after-25-years-theory-implementation-and-ap/)
and, starting with snow in 2013, in [computer graphics](https://arxiv.org/abs/2610.09822). The variants are easiest to
understand by the error each removes.

**Shape functions** spread a particle over the grid. The original linear ones have a slope that jumps at cell borders,
so the force jumps when a particle crosses one. This is cell-crossing noise. GIMP gives each particle a width, which
smooths the jump but leaves gaps between particles when the material stretches. CPDI deforms the width with the
material, which closes the gaps until the particle shape itself becomes extreme ([overview of
both](https://www.osti.gov/servlets/purl/1578005)). Quadratic or cubic B-splines [remove the crossing error and
converge faster](https://arxiv.org/abs/1902.01169), at the price of reaching further into walls. MLS-MPM is a cheaper
way to compute the forces; its authors report about twice the speed and ["almost identical visual
results"](https://dx.doi.org/10.1145/3197517.3201293), which says nothing about measured accuracy. Total Lagrangian
MPM keeps the grid tied to the undeformed shape. It [has no crossing
error](https://link.springer.com/10.1007/s40571-021-00399-w), but isn't suited to material that mixes, because
neighbours have to stay neighbours.

**Transfers** decide how velocity goes back to the particles. PIC reads it from the grid, which is stable but smooths
the velocity every step and loses rotation. FLIP adds only the change, which avoids the smoothing but keeps motions
the grid can't see (null modes), so particles jitter. APIC also stores a local velocity gradient on each particle. It
[conserves linear and angular momentum and filters the null modes](https://arxiv.org/abs/1603.06188). PolyPIC keeps
more local motion, and [XPIC and FMPM](https://arxiv.org/abs/2604.07307) remove PIC's smoothing by repeated
correction; their author warns that high orders need shorter steps.

**Time steps** are explicit (forces from the old state, cheap steps that must be tiny) or implicit (a system of
equations per step, and long steps).

## Which errors matter in thick fluids

Mixing silicone, epoxy or dough is creeping flow. The Reynolds number, inertia divided by viscous force, is far below 1.
For example, a blade speed of 0.1 m/s, a 0.1 m vessel, a density of 1000 kg/m³ and a viscosity of 1000 Pa s give a
Reynolds number of 0.01. Such low numbers change which of MPM's known errors are important.

Critics of MPM complain most about **smoothing by the transfer**, and in creeping flow the amount of smoothing depends
entirely on the time stepping. Our analysis and tests agree that PIC with explicit steps triples the viscosity at half
the step limit, at every grid size. No refinement helps. APIC and FLIP converge. With implicit steps that move the
material a fifth of a cell, PIC's false viscosity is about Re_h, the Reynolds number of one cell, as a fraction of the
real one. For the mixer above on a 1 mm grid, the false viscosity is 0.0001 of the real viscosity. A creeping fluid
doesn't remember its velocity, so little harm comes from smoothing the velocity. The usual advice to avoid PIC is right
for splashing water and irrelevant for implicit creeping flow.

**Walls** then become the largest avoidable error. The usual graphics shortcut sets the velocity on grid nodes inside
the solid, which with B-splines lets the fluid slip. In our test between two cylinders the torque was 59% low with 4
cells across the gap and still 17% low with 32. Setting the nodes up to three quarters of a cell outside the solid as
well cut the first figure to about 10%. Imposing the velocity on the true surface by a penalty brought it within 2%,
or 8% in the worst combination of few particles and grid position. The [mixed MPM of Chandra and
others](https://arxiv.org/abs/2402.11719) lists better boundary methods as work still to be done, and [cut-cell
MPM](https://www.sciencedirect.com/science/article/abs/pii/S0021999126004729) is appearing. A mixer's torque comes
mostly from thin gaps between blade and wall, so a code whose wall treatment is unknown shouldn't be used for torque
at all.

**Volume and pressure** come next. A nearly incompressible fluid checked for volume change at every particle has more
constraints than freedoms. The velocity may then be too stiff, called locking, and the pressure oscillates. MPM is
[known to do this](https://arxiv.org/abs/2407.03826), and the cures are borrowed from FEM: average the volume change over
a cell ([F-bar](https://arxiv.org/abs/2209.02466)), or solve for pressure as a separate unknown on a suitably chosen
pair of shape functions ([an example with B-splines](https://www.osti.gov/pages/biblio/2377718)). In our smooth test flow
velocity didn't lock but pressure noise grew with stiffness, and averaging cut it by up to 16 times. Averaging also made
the stretching of mixed fluid worse, so it isn't free.

We would worry most about the error from **particle spacing**. Shear and stagnation points pull the particles into
streaks and open gaps, and the integrals over those cells go wrong. Chandra and others say so plainly: MPM fluid
simulation ["often faces challenges related to poor numerical integration, primarily due to particle clustering in
regions with significant shearing"](https://arxiv.org/abs/2402.11719). In our mixing test the spacing became random,
and the error in stretching then depended on particles per cell and hardly on grid size: 11 to 12% with 4 per cell, 3%
with 9 and 1 to 2% with 16, after two mixing periods with cell averaging. Refining the grid, the first thing an
engineer would try, didn't converge. The torque between our cylinders behaved alike. After two turns with 4 particles
per cell it was 10 to 30% low with 4 cells across the gap and 14 to 19% low with 8, but 3 to 5% and 2 to 3% low with
16 per cell. In 3D the same spacing needs 8, 27 and 64 per cell. Moving particles slightly to even them out helps; the
same authors' version relieves clumping but doesn't make the spacing equal.

**Order of convergence** in practice is thus lower than the shape functions promise. The mixed method above converged
about linearly on a shear flow over a porous layer, with errors below 2% at 80 cells across, and quadratically only for
pure seepage. A related stabilised method found that its [volume error converges more slowly than
linearly](https://www.sciencedirect.com/science/article/pii/S0045782523007673).

**Surface tension** can be added [with contact angles and exact momentum
conservation](https://arxiv.org/abs/2101.12408), shown on graphics examples. It rarely matters while the mixer turns,
since viscous stress (1000 Pa s at 10/s gives 10,000 Pa) is far above the few tens of pascals of surface tension on a
millimetre curve (our estimate, 0.02 to 0.07 N/m). It does matter for slow levelling and small bubbles.

## Time steps and cost

An explicit step is limited by how fast viscosity spreads momentum over a cell: in 3D about density times h² divided by
6 times the viscosity. The sound speed sets a second limit of h/c. All numbers in this section are our estimates, for
1 mm cells, a density of 1000 kg/m³ and ten minutes of mixing.

| Viscosity (Pa s) | Viscous step limit | Steps for ten minutes |
|---|---|---|
| 100 | 1.7 µs | 3.6 × 10⁸ |
| 1,000 | 0.17 µs | 3.6 × 10⁹ |
| 10,000 | 0.017 µs | 3.6 × 10¹⁰ |

One litre at 1 mm is a million cells, or 8 million particles at the low 3D density of 8 per cell. If a GPU updated 10⁹
particles per second, which we assume and haven't measured, the middle row would take 333 days.

Two tricks shorten this, both by changing the physics. A sound speed lower than the real 1500 m/s or so is allowed
while the fluid still behaves as incompressible. With 1000 Pa s at a shear rate of 100/s the stress is 10⁵ Pa, and
keeping compression to 1% needs a modulus of 10⁷ Pa, so 100 m/s is enough. That relaxes only the sound limit (10 µs),
which isn't the tight one. Raising the density lengthens the viscous step by the same factor and raises the Reynolds
number too. Our mixer starts at 0.01 and has room for a factor of 10 to 100 before inertia shows. At 100 the middle
row takes 3 days for a litre, still at too few particles. Lowering the viscosity is the same trick; one twin-screw
study with the particle method SPH [cut it to a ten-thousandth of the measured
fluid's](https://onlinelibrary.wiley.com/doi/10.1155/2023/8383763). That keeps a simple fluid's flow pattern if
inertia stays small. It isn't safe with a yield stress, gravity or surface tension unless they are scaled as well.

Implicit steps are limited by motion. A fifth of a cell per step at 0.1 m/s is 2 ms, or 300,000 steps. Each solves a
stiff system that couples velocity and pressure. Our simple solver needed 50 to 250 iterations without walls and over
2,000 with cut cells, so a serious one needs a multigrid preconditioner built for this problem. As of 2025 the authors
of [GeoWarp](https://arxiv.org/abs/2507.09435) said no open high-performance implicit MPM code existed for
geomechanics before theirs.

There is one real exception. In a strongly elastic paste, stress builds up through elasticity and relaxes over a time
of viscosity divided by elastic modulus. If that time is much longer than the step, elastic waves set the limit in
place of viscosity. With 1000 Pa s and 10⁵ Pa it is 10 ms, and the shear waves at 10 m/s would allow steps near 0.1
ms. To stay nearly incompressible the paste also needs a bulk modulus around 100 times higher, whose sound waves at
100 m/s bring the step down to 10 µs unless pressure is solved implicitly. That is 6 × 10⁷ steps, or about 6 days for
our litre by the same assumptions. Explicit MPM is then within reach, though any purely viscous part of the stress
brings the old limit back.

## What a mixing answer needs

A viscous mixer blends by stretching and folding, not by turbulence. The useful results are:

* **Striation thickness**, the width of the alternating layers of the two materials. It shrinks as the fluid stretches.
* **Stretching rate**. In chaotic flow the stretch grows exponentially; the rate is the Lyapunov exponent. Its map
  over the vessel shows islands that never mix.
* **Residence time**, how long material stays, for continuous machines.
* **Concentration after diffusion**. Molecular diffusion finishes the job only once layers are thin. With 10⁻¹⁰ m²/s and
  10/s of stretching, layers stop thinning near 3 µm (the square root of their ratio, our estimate). No grid for a whole
  vessel resolves that.
* **Torque and power.** The power number is power divided by density, speed cubed and diameter to the fifth. In creeping
  flow it is a constant over the Reynolds number, which gives an easy check: torque must be proportional to speed.

MPM particles carry composition, temperature history and deformation without numerical diffusion, which grid methods
for concentration can't claim. This is real, but not unique, because tracers in any computed flow do the same. It is
also not sufficient. A particle's stretch comes from the computed velocity gradient, so it inherits the errors above.
Our MPM runs always underestimated stretching. Molecular diffusion needs a transfer between particles, where a
careless scheme brings numerical diffusion back.

Individual paths can't be predicted by any method. [Souvaliotis, Jana and
Ottino](https://zendy.io/title/10.1002/aic.690410702) showed in 1995 that in chaotic flow numerical errors are stretched
like material lines and can exceed 100% of a line's length. In our test even the most accurate method lost the particle
positions after five periods, while its mean stretching was still right to 0.2%. A validation should therefore compare
stretching statistics, residence time distributions, islands and torque, and not a picture or a single path.

### Compute the flow once, then carry the material

In creeping flow of a simple fluid, the velocity at any moment depends only on where the blades are and how fast they
move. It has no memory. For a full mixer it is enough to solve a few hundred blade positions over one cycle, store them,
and send as many tracers as wanted through as many turns as wanted. MPM solves the same flow again hundreds of thousands
of times, with integration points that get worse as mixing gets better.

In our mixing test, holding the integration points still and moving separate tracers cut the error in stretching from
between 0.5 and 12% to 0.05% or less after two periods, and the solver needed a third to a sixth of the iterations.
That is FEM with tracers, on the same grid with the same shape functions.

## The other methods

| Method | Strong at | Weak at, for viscous mixing | Evidence we found |
|---|---|---|---|
| FEM with a mesh fitted to the walls | Pressure, torque, thin gaps | Remeshing moving, meshing blades; free surfaces | Twin-screw flow [compared with laser velocity measurements](https://arxiv.org/abs/1901.00725); coarsest mesh within 3% of the fine one |
| FEM on a fixed mesh, solid imposed on it (fictitious domain, immersed boundary) | Any blade motion, easy meshing | [Accuracy in small gaps](https://arxiv.org/abs/1905.11829), which enriched elements (XFEM) reduce | [Batch and twin-screw mixers](https://perso.uclouvain.be/vincent.legat/papers/2004-AlsteensLegatAvalosse.pdf) |
| Boundary elements | Only surfaces are meshed; fine gaps | Newtonian fluids; dense matrices | None looked for |
| Finite volume, with a moving mesh or with the solid imposed on a fixed one (OpenFOAM, FLOW-3D) | Mature, free surfaces by volume of fluid | Thin gaps; surface smears; [standard solvers fail or need tiny steps when paste and air differ greatly in viscosity](https://arxiv.org/abs/2605.11896) | [Partly filled sigma-blade mixer](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC10146645/), fitted to measured temperatures with a mean error of 1.7 °C |
| Mapping method | Millions of cycles at little cost, on a known flow | Needs that flow; some numerical diffusion | [Twin-screw optimisation](https://research.tue.nl/en/publications/analysis-and-optimization-of-mixing-inside-twin-screw-extruders/) |
| PFEM (particles remeshed every step) | Free surfaces with FEM accuracy | Volume errors from remeshing; cost | [3D printed concrete against lab prints](https://www.researchgate.net/publication/343336443) |
| SPH and MPS (particles without a grid) | Partial filling, splitting | Same explicit limit; walls; [rotation errors in very viscous fluid](https://www.degruyterbrill.com/document/doi/10.3139/217.3727/pdf) | [Partly filled twin screw against flow visualisation](https://www.sciencedirect.com/science/article/abs/pii/S000925092501019X) |
| Lattice Boltzmann | Fast on GPUs, complex shapes | Steps shrink with viscosity as in explicit MPM; sharp viscosity contrasts | None looked for |
| MPM | Free surfaces, history, solids and fluids together | Everything in the section on errors | None for this use; see below |

Where the table cites no source for a weakness, it is our judgement from how the methods work. Published mixer models of
the first kinds report useful accuracy: a [planetary mixer study](https://www.mdpi.com/2076-3417/16/10/5039) found average
deviations of about 10.5% and 7.8% for two test fluids. That is a fair target for any newcomer.

MPM earns its place when several difficulties meet: the vessel is partly full, the surface folds over and traps air,
the paste holds its shape below a yield stress or springs back, and soft solids are present. The velocity then does
depend on history, so the trick of storing one cycle fails, and a mesh would need constant rebuilding.

## What has been validated

We searched for MPM applied to twin screws, kneaders, dough, silicone, polymer melts, granulation, concrete mixers and
stirring, in about a dozen extended web searches and in the full listings of arXiv and OSTI. We found **no MPM study
compared with experiment for a twin screw or any similar mixer of very viscous material**. An absence from these
indexes isn't proof, but it agrees with the state of the methods. The nearest work is this:

* [DiffStir](https://arxiv.org/abs/2311.05137) has a robot stir liquids with a rod and fits their viscosity with
  differentiable MPM. The fitted model had a mean error of 349 mPa s, and 56 only after a learned correction for
  systematic error. DiffStir's final viscosity values were 5 to 18% low for five fluids and 15% high for the sixth,
  none above 3 Pa s. The study fits one force and does not predict mixing, but the need for a correction is
  informative.
* [Sandoval and Ganzenmüller](https://publica.fraunhofer.de/entities/publication/c34b582f-9d54-4b8e-bedc-f83000b91b3e)
  tested APIC on Couette and pipe flow for hot-melt extrusion, and compared the extrusion itself with experiment only
  qualitatively.
* Granular Taylor-Couette flow, a dry relative of a mixer, matched the measured angular velocity with a [mean error of
  0.9%](https://arxiv.org/abs/2111.01523).

For other materials the evidence is better, though quality varies:

| Subject | Result |
|---|---|
| Yield-stress fluid in a channel, and slump | [Agrees with the analytic solutions](https://arxiv.org/abs/2512.23364) in plots, 50 cells across |
| Fresh concrete slump flow | [Within ±15 mm](https://arxiv.org/abs/2512.23364) for the mix used in calibration. The loss of spread after resting came out as 39 and 60 mm where 35 and 75 were measured, after one parameter had been fitted to those same tests |
| Concrete slump, earlier study | [Within the experimental margin](https://arxiv.org/abs/2104.11792) for concrete that hadn't rested, though the model keeps creeping because a yield stress was approximated by a very high viscosity. After resting it lost about 100 mm of spread where 15 to 20 were measured; the authors suspect the test |
| Viscoelastic start-up flow (Oldroyd-B) | [Second-order convergence](https://link.springer.com/article/10.1007/s40571-018-0215-6) |
| Digging and wheels in sand | [Force within 0.5%, wheel load 5.2%](https://arxiv.org/abs/2111.01523). A softened material, used to save time, raised the force error to 15.8% |
| Column of grains collapsing | [Excellent with the locking cure, run-out too long without](https://arxiv.org/abs/2609.26104). Elsewhere MPM is reported [to overestimate run-out](https://meetingorganizer.copernicus.org/EGU2020/EGU2020-12977.html) |
| Avalanches | [Real-scale comparison at Vallée de la Sionne](https://link.springer.com/article/10.1007/s10346-021-01692-8) |
| Metal cylinder impact | [Good near room temperature](https://arxiv.org/abs/1201.2476); for aluminium at 655 K and 354 m/s two of the models missed the final length by almost 100%, which the author blames partly on the material law and partly on the mesh |

Two patterns stand out. Where MPM agrees with experiment, some parameter was often fitted to the same kind of
experiment, so it shows that the model can fit and not that it predicts. And the best numbers come from granular and
solid materials, which we think are compressible enough to avoid the worst of the volume problem.

Graphics papers are a different kind of evidence. They compare pictures, frame times and stability. Some of their
ideas are exactly what accuracy needs: treating [viscosity and pressure in one
solve](https://uwspace.uwaterloo.ca/bitstream/10012/12692/1/Larionov2017-a.pdf) was introduced because separate solves
made threads of fluid buckle wrongly, and [second-order implicit MPM for viscoelastic
liquids](https://par.nsf.gov/servlets/purl/10290710) reproduces coiling. We found no measured comparison in the
latter. Such code is a good starting point and not evidence.

## Elsewhere in this project

**FDM bead deposition.** A molten bead squashed onto a cold layer has a free surface, cooling, and a viscosity that
rises steeply. These traits suit MPM, and a bead is small enough to resolve. We found a [thesis on MPM for extrusion
printing](https://escholarship.org/uc/item/46x82947) and no MPM comparison with measured printed beads. Concrete
printing has been compared with real prints using PFEM and
[SPH](https://www.sciencedirect.com/science/article/abs/pii/S0045782524000173). MPM could serve offline, to learn how
bead shape and contact width follow from settings. MPM isn't a way to simulate a whole print, for which switching
elements on along the toolpath is the right tool ([fdm-parts.md](fdm-parts.md)).

**Crash with fragments, crushed foam, soil and snow** are the best uses, if the
project ever attempts them. Crash is not proposed as a first step ([drones.md](drones.md)).
Fragmentation needs care: MPM material also separates when particles drift more than a cell apart, a purely numerical
fracture, so the breaking law must act before that.

**Propellants** and other energetic pastes behave as yield-stress fluids with solids, and everything above applies. We
have looked at the general fluid mechanics only. [rocket-engines.md](rocket-engines.md) covers liquid engines.

**Stiff parts, bolted joints, vibration modes and stress in intact parts** should not use MPM. FEM has better
integration points, exact boundaries and mature solvers for these, and a grid that forgets its state each step gives
nothing back.

## Software

Licences matter because the core avoids third-party code and never links GPL code.
[solvers-and-integration.md](solvers-and-integration.md) covers how external solvers would connect.

| Code | Licence | What it is, and validation we saw |
|---|---|---|
| [Taichi](https://github.com/taichi-dev/taichi) | Apache 2.0 | A language for GPU kernels; its MPM examples are for graphics |
| [NVIDIA Warp](https://github.com/NVIDIA/warp) | Apache 2.0 | GPU kernels with derivatives from Python; GeoWarp builds on it and is checked on geomechanics problems |
| [Genesis](https://github.com/Genesis-Embodied-AI/Genesis) | Apache 2.0 | Robot simulator with an MPM part; we found no measured validation of it |
| [Karamelo](https://github.com/adevaucorbeil/karamelo) | GPL 2 | C++ research code for solids and impact, including total Lagrangian MPM |
| [GEOS](https://github.com/GEOS-DEV/GEOS) | LGPL 2.1 | Large geoscience code that includes an MPM solver |
| [Uintah](https://uintah.sci.utah.edu/uintah-license/) | MIT | Long-lived C++ code; the cylinder impact study above |
| [CB-Geo](https://github.com/cb-geo/mpm), [Anura3D](https://github.com/Anura3D/Anura3D_OpenSource) | MIT; not confirmed | Geotechnical codes; landslides, slumps and similar |

None is a ready mixer simulator, and none we saw has a validated incompressible creeping-flow solver with moving curved
walls. Someone wanting an answer about a mixer this month should use a commercial FEM package, or OpenFOAM if the vessel
is full; for a partly filled one its standard solvers have the viscosity trouble noted in the table above. For our own
experiments Warp is the natural base.

## Verdict

For very viscous mixing we would accept MPM's answer as follows.

| Question | Trust | Use otherwise |
|---|---|---|
| Where does the paste go in a partly filled vessel? Does it fold, bridge or climb? | Yes, after checks 1 to 5 | Volume of fluid, SPH or PFEM |
| Torque and power | Within 10 to 20%, after checks 1 to 6, with a wall treatment on the true surface and well over 8 particles per cell in 3D | FEM with a fitted mesh |
| Peak pressure or shear in thin gaps | No, unless at least 4 cells span the gap, which is rarely affordable | FEM, or lubrication theory for the gap |
| Mean stretching over a few turns | Only if doubling particles per cell leaves it unchanged | FEM with tracers |
| Long-time striation thickness, islands, residence time tails | No | FEM with tracers, or the mapping method |
| Ranking two blade shapes in a full vessel | No, while the difference is smaller than the errors above | FEM with tracers |
| Exact position of a given blob after many turns | No | No method |

The torque range is our judgement. Our own errors after two turns were 2 to 6% with 9 or 16 particles per cell in 2D
and 10 to 30% with 4, in an easy geometry with the viscosity known exactly. Four cells across a 0.5 mm gap means cells
of 0.125 mm, or 5 × 10⁸ cells for a litre on a uniform grid.

The checks, in order of cost:

1. Fluid between turning cylinders at the real viscosity, with the grid not aligned to the walls, for **at least two
   full turns**. Torque must be constant and correct.
2. Particles per cell increased at a fixed grid, and separately the grid refined at fixed particles per cell. Both
   must converge. Refinement alone can look converged at the wrong value.
3. Halved time step, doubled stiffness, and halved artificial density or raised viscosity if any scaling is used.
4. Torque proportional to speed for a Newtonian fluid, and total volume and each particle's volume conserved.
5. A yield-stress or viscoelastic flow with an analytic solution, if the material has those properties.
6. A measured case with the same class of fluid: torque against speed, then dye or particle positions. Fit the
   material on a rheometer and leave the mixer data for the test ([calibration.md](calibration.md)).

If we ever build this, the order that follows from the evidence is an implicit creeping-flow solver on a fixed grid with
walls on the true surface, still integration points in full cells and separate tracers, with moving material points only
near free surfaces and in materials with memory. That keeps MPM where it is needed and FEM accuracy elsewhere. Nobody
has published or tested the design proposed here.

## Sources and limits

We opened the full text, mostly reading the parts used, of the arXiv papers cited here on
[mixed MPM](https://arxiv.org/abs/2402.11719), [APIC](https://arxiv.org/abs/1603.06188),
[FMPM](https://arxiv.org/abs/2604.07307), [B-spline MPM](https://arxiv.org/abs/1902.01169),
[locking](https://arxiv.org/abs/2407.03826) (two more on [F-bar](https://arxiv.org/abs/2209.02466) and
[geotechnics](https://arxiv.org/abs/2609.26104)), [DiffStir](https://arxiv.org/abs/2311.05137),
[thixotropic](https://arxiv.org/abs/2512.23364) and [tremie](https://arxiv.org/abs/2104.11792) concrete,
[granular flow](https://arxiv.org/abs/2111.01523), [impact](https://arxiv.org/abs/1201.2476),
[surface tension](https://arxiv.org/abs/2101.12408), [GeoWarp](https://arxiv.org/abs/2507.09435), the two twin-screw FEM
papers and [polymer mixing in OpenFOAM](https://arxiv.org/abs/2605.11896), and of the sigma-blade paper and the OSTI paper
on mixed B-splines.

Everything else is known only from abstracts or search extracts, because most publisher and repository sites couldn't
be opened. That includes the 1994 paper, both reviews, Souvaliotis, the hot-melt extrusion paper, the viscoelastic MPM
paper, the printing thesis, all SPH, PFEM and mapping papers, the other mixer measurements and the avalanche study.
The extrusion paper and the thesis deserve a full reading, since either might hold a measured comparison we missed.

Licences for Taichi, Warp, Genesis, Karamelo, GEOS and CB-Geo were read from their repositories, and Uintah's from a
search extract. We looked for and didn't find: MPM against measurements for a viscous mixer, MPM against measured
printed beads, and an independent accuracy comparison of MPM, SPH and FEM on one mixing problem. The last would settle
more than any argument here.
