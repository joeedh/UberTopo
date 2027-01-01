# Physical simulation of CAD assemblies, including printed parts

This report asks what it would take for UberTopo to predict how a real assembly behaves: how far it bends, at what
frequencies it rings, how hot it gets and when it breaks. Some of the parts are printed on the user's own FDM
machine, and we assume that the system can run the user's own slicer.

**The useful first product is modest and within reach.** It computes deflections and natural frequencies of single
parts and small assemblies, reads the slicer's toolpath to know where the plastic is and which way it runs, and has
the user print and test a few small beams so that the numbers fit their own printer. litestl already contains a
parallel sparse solver good enough for this. In a test on a plastic bracket, about fifty dense lines on top of it
matched the established open-source program CalculiX to six digits.

**Accuracy depends far more on the joints between parts and on the strength between printed layers than on the solver.**
Users have to measure both. We therefore recommend putting more effort into calibration and into honest ranges
than into numerics.

**The link between slicer, calibration and assembly model is the part that other tools lack.** We found no current
vendor-neutral product that reads an ordinary user's slicer output and predicts strength. One that came close,
SmartSlice, was bought by a printer maker in 2022. This may be an opening, or a sign that calibrating other people's
printers was hard to sell.

## How far results can be trusted

These are our estimates, based on the sources in the linked files. They assume a careful model and correct loads.

| Quantity | Before any test | After calibration |
|---|---|---|
| Stiffness of a printed part | ±30% for common unfilled filaments | About 5% for small fast movements, about 10% for slow loads |
| Strength between printed layers | A factor of 2 to 3 from lowest to highest | ±15 to 20% on the average with home tests; single parts scatter more |
| Lowest frequencies of an assembly | 20% off or more; 10% with one careful joint | About 10% if parts and joints were calibrated separately |
| Deflection of a bolted assembly | 10 to 30% off | Not established |
| Load at which a joint slips | ±30% or more | Not established |
| Peak stress at a sharp inner corner | Meaningless, since it grows as the mesh is refined | The same |

The stiffness figures after calibration come from our own calculation with synthetic data. Nobody has printed the
beams yet. The published evidence for joints is sobering. In a blind test on one bolted plate, six of eight research
groups agreed closely with each other, and all six were 6 to 14% above the measured frequency. Every result should
therefore be shown as a range, with its largest cause named. [assembly-fem.md](assembly-fem.md) explains the
reasons.

## How calibration would work

The user picks a filament and a print profile. The system generates small test beams, slices them with that profile
and tells the user what to do with them. Three levels of effort make sense:

1. **Nothing measured.** The system uses published ranges and shows wide results.
2. **An evening of home testing.** A user at home can measure stiffness with nine printed beams. The user weighs and
   measures the beams, taps them near a phone microphone and hangs a weight from one. Breaking about fifteen more beams
   gives a first value for strength, including the strength between layers.
3. **A laboratory.** This gives strength with a proper statistical margin, creep, and behaviour when hot or moist.

The slicer makes this work in two ways. It tells the model where walls, infill and beads really are, so that the fit
only has to find the properties of the plastic. If walls and infill are smeared into one fitted stiffness instead,
the model matches the coupon and misses the next part by a factor of almost two. The slicer also lets the system
compare the toolpath of the coupon with that of the part, and warn when a calibration doesn't apply, for example
because the part's layers have much longer to cool.

Two rules protect the user from false confidence. Parts are calibrated before the joints that connect them, and one
test is always held back from the fit to check the prediction. [calibration.md](calibration.md) has the details, and
[fdm-parts.md](fdm-parts.md) describes the material model.

## Where it would be used

**Drones are the best first use.** For a small multirotor the most valuable analysis is also a cheap one: the
natural frequencies of the whole airframe against the speeds of its rotors. In our worked example a printed arm
carries full thrust easily, yet its lowest frequency lies between 56 and 80 Hz, depending on the clamp and the
plastic, which the rotors pass on every start. A user can check the answer by tapping the arm. A simple rotor model
would come next. It serves the design, and it also gives UberTopo's acoustic detection work a sound source.
[drones.md](drones.md) also covers fixed wings, heat, collisions and regulations.

**Rocket engines are a poor first market, but a useful guide to what comes later.** The specialised codes for
combustion, cavitation and rotor stability should stay where they are. A CAD kernel could contribute the geometry
and meshes of cooled walls, vibration checks of small lines and brackets, component analysis, and records that tie a
part to its build and test coupons. Drones and machined assemblies need most of that too. FDM plastic belongs in
water-flow models, tooling, casting patterns and hybrid fuel grains, never in the hot or high-pressure parts.
[rocket-engines.md](rocket-engines.md) goes through the engine part by part.

## The material point method

The material point method (MPM) moves particles through a grid that is thrown away after every step, so it can
follow any amount of flow, folding or breaking. The question was whether it gives physically valid answers and not
just plausible pictures, with the mixing of very viscous fluids as the example.

**For a full vessel of thick, simple fluid, use another method.** Finite elements with tracer particles are more
accurate and cheaper there. As the fluid mixes, MPM's particles lose their even spacing and the computed flow gets
worse. In our 2D test program, refining the grid didn't reduce that error. Only more particles per cell did, and
short runs didn't show the problem at all. The same program with fixed integration points and separate tracers had
about a tenth of the error or less.

**MPM is a reasonable candidate where several difficulties meet:** a partly filled mixer, surfaces that fold over,
and pastes that hold their shape or spring back. It needs implicit time steps and walls placed on the true surface.
With walls on grid points, which is the usual shortcut, our computed torque was 56 to 74% too low with four grid
cells between the walls. We found no published MPM study of a twin-screw or similar viscous mixer that was compared
with experiment, so anyone using it there would have to validate it themselves. The method's proven ground is soil,
snow and other breaking or piling solids.

For assemblies and printed parts it offers nothing that finite elements don't do better, and it isn't in the plan
below. [material-point-method.md](material-point-method.md) compares the alternatives and lists the checks an MPM
result should pass. [mpm-experiment.md](mpm-experiment.md) gives our measurements, and the program is beside it.

## What we recommend building

The order is chosen so that the largest uncertainty, whether slicer data and calibration really improve a
prediction, is tested early and at low cost. [solvers-and-integration.md](solvers-and-integration.md) lists the same
steps with 2 and 3 the other way round, and says that they can overlap.

1. **One part from end to end, using external programs.** Materials, loads and supports attach to UberTopo's
   persistent IDs, Gmsh makes the mesh, CalculiX solves, and the result appears on the model. There is a
   [plan](../../plans/2026-12-26-printed-bracket-fem.md) for this step, not started.
2. **One printed bracket.** Add an STL or 3MF export, a G-code reader, the coupon generator and the stiffness fit.
   Predict the bracket's deflection and first frequency, then print it and measure. If the toolpath model does no
   better than a plain solid with a reduced stiffness, stop and reconsider.
3. **Our own solver for statics and frequencies,** on litestl, with CalculiX as the check. This can run alongside
   step 2.
4. **Joints and a whole drone airframe.** Each joint becomes an object with a type and a range of stiffness, and the
   system reports a stiff and a soft case. Contact with preload goes to CalculiX.
5. **Real mechanical geometry.** Facets that remember their cylinder come first, then an external STEP converter.
   This moves up if the first users bring STEP files.
6. **Larger models,** through a multigrid solver, if measurements ask for it.

We advise against writing our own contact, plasticity, crash or fluid solver, and against writing a volume mesher
now. [solvers-and-integration.md](solvers-and-integration.md) gives measured sizes and speeds, rough code estimates,
and a way to keep these runs out of the procedural graph so that its strict determinism survives.

Three gaps in UberTopo matter most. It has no true cylinders in solid modelling, so stress around holes can't be
trusted until step 5. It can't read STEP. And two parts that share a face are glued together in any mesh made from
them, which is right for a weld and wrong for a bolted joint.

CalculiX must be run with one solver thread. With four threads, four of our seven frequency runs gave slightly wrong
numbers without any warning. This is a known open fault.

## What the owner decided

On 26 December 2026 the owner answered the three questions this report raised
([DEC-030](../../decisions.md)):

1. **A feature may depend on an external solver and mesher,** as separate programs that the user installs and that are
   never linked. Step 1 can therefore start with Gmsh and CalculiX.
2. **Mechanical parts are a supported scale.** The `shape` module's grid of about 0.12 mm and shortest side of 1 cm are
   too coarse for them. The kernel itself accepts a finer step, and the limits for parts still have to be chosen.
3. **The owner will install a slicer for the printed bracket in step 2.** We recommend doing that test before building
   anything larger, because it could show cheaply that the idea doesn't work.

## The files

| File | Question it answers |
|---|---|
| [assembly-fem.md](assembly-fem.md) | How are assemblies analysed, and why are joints so hard? |
| [fdm-parts.md](fdm-parts.md) | What can the slicer's output tell us about a printed part? |
| [calibration.md](calibration.md) | What should a user print, measure and fit? |
| [material-point-method.md](material-point-method.md) | When is the material point method physically valid? |
| [mpm-experiment.md](mpm-experiment.md) | How large are its errors on flows with known answers? |
| [drones.md](drones.md) | Which simulations help a drone designer? |
| [rocket-engines.md](rocket-engines.md) | What does simulation do in engine work, and which part could we support? |
| [solvers-and-integration.md](solvers-and-integration.md) | Which software exists, and how would it fit into UberTopo? |

## How this was checked

Each file was written by one agent and checked by another, which opened sources and repeated calculations. The
sources that could only be read as abstracts or search extracts are listed at the end of each file, and their
numbers need checking before anyone designs with them. The timings come from single runs on a shared virtual
machine. Nothing was printed or physically tested for this report.
