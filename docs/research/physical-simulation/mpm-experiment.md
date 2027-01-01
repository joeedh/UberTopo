# Testing a small MPM program against flows with known answers

Our team wrote a 2D material point program and ran it on five flows whose exact solutions are known. Three results of
those runs matter for the question in [material-point-method.md](material-point-method.md), which also explains the
terms used here.

* The numerical viscosity that MPM is known for is harmless in very viscous flow if the time steps are implicit. With
  explicit steps and the oldest transfer (PIC) it is fatal, and a finer grid doesn't help.
* Walls set on grid nodes gave torque errors of 27% with 16 cells across a gap. A penalty on the true wall surface
  brought the error to 1%, or 0.1% with more particles, before the particles had moved far.
* As the fluid circulates, the particles lose their regular spacing and the computed velocity gets worse. In a mixing
  flow this error did not shrink when the grid was refined. It shrank only with more particles per cell. A variant of
  the same program (with integration points that stay still and separate tracers carried along) had about a tenth of the
  stretching error or less.

The third result counts against using MPM to compute the flow in a full, steady mixer. It didn't show up
in short runs, so a short check would have passed.

## The program

[mpm-experiment/mpm2d.cc](mpm-experiment/mpm2d.cc) is one C++20 file of 436 lines without dependencies.

```
g++ -O3 -march=native -fopenmp -std=c++20 mpm2d.cc -o mpm2d
./mpm2d mixing n=32 ppd=3 cfl=0.5 tol=1e-5 periods=5
```

The tests are `wave`, `poiseuille`, `locking`, `couette` and `mixing`; `struct Opt` lists the options. The fluid is
Newtonian with viscosity mu and almost incompressible: a pressure K times the volume change resists compression, with K
given in units of mu U/L (viscosity times velocity over length). Shape functions are quadratic B-splines on a square
grid. The transfers are PIC, FLIP, a blend of the two, or APIC. Time steps are explicit, or implicit (backward Euler)
with a conjugate gradient solver. The Reynolds number, the ratio of inertia to viscous force, is 0.01 unless stated.

A domain is `n` cells wide and particles start as a regular lattice of `ppd` by `ppd` per cell. We write "4 per cell"
for ppd=2. In 3D the same spacing needs 8, 27 or 64 particles per cell in place of 4, 9 or 16.

## Transfer dissipation

A sine-shaped shear wave dies away at a rate set by viscosity, so the measured rate gives the scheme's effective
viscosity. The table lists the extra viscosity as a fraction of the real one, with explicit steps at half the viscous
limit h²/(4 nu), where nu is mu divided by density.

| Cells per wavelength | PIC | FLIP | APIC |
|---|---|---|---|
| 16 | +1.970 | −0.069 | −0.003 |
| 32 | +1.993 | −0.018 | −0.001 |
| 64 | +1.998 | −0.004 | −0.000 |

PIC triples the viscosity at every resolution. The reason can be derived. One PIC step smooths velocity as a diffusion
of size h²/(4 dt) would, and since an explicit step must be proportional to h²/nu, the ratio of false to real viscosity
is constant: one over the fraction of the limit being used. Shorter steps make it worse. At 32 cells and a fiftieth of
the limit we measured +50 for PIC, +2.5 for the common blend with 95% FLIP, +0.17 for APIC and −0.02 for FLIP.

With implicit steps the step length is set by the flow, dt = C h/U. The ratio then becomes Re_h/(4C), where Re_h = U
h/nu is the Reynolds number of one cell. We checked this in the steady cellular flow of the next section but one, with
32 cells and C = 0.2. At Re = 1 the formula predicts that PIC loses 3.9% of the velocity, and early in the run (time
0.1) it had lost 3.9%. At Re = 0.01 the choice of transfer changed the velocity by 0.04%. Smoothing the velocity only
matters when the velocity at the next step remembers it, and in creeping flow it doesn't.

Particles placed at random, 4 per cell, moved the FLIP result at 32 cells from −0.018 to −0.043, and 16 per cell
brought it back to −0.018.

## Walls

### On grid nodes

The simplest wall sets the velocity to zero at every node in the solid. The quadratic shape functions reach past the
last solid node into the fluid, so the fluid slips. In a straight channel (Poiseuille flow), implicit FLIP gave these
errors in flow rate:

| Cells across | Wall on a grid line | Wall halfway between grid lines |
|---|---|---|
| 8 | +21% | +151% |
| 16 | +11% | +76% |
| 32 | +5.7% | +38% |

An independent 1D calculation with the same shape functions and no particles gave the same numbers within two points
(+21%, +11%, +5.7%; +153%, +76%, +38%), so this error belongs to the wall treatment. It falls only in proportion
to the cell size.

One run shows how a wrong model can look right. PIC, with 16 cells across, had a flow rate error of 0.3%, because its
false viscosity happened to cancel the slip at the walls. The velocity profile was 2.4% off.

### On the true surface

The second kind of wall is a line of points on the real surface, each pulling the nearby fluid towards the wall velocity
with stiffness gamma mu/h. We tested it on Taylor-Couette flow: fluid between two cylinders, the inner one (radius 0.2)
turning and the outer one (radius 0.4) still. The exact torque is known. Here gamma = 1000, K = 100 and the particles
have hardly moved. The cylinders' centre is moved off the grid by 0.3 of a cell in x and 0.11 in y (`couette shift=0.3
k=100 tol=1e-5 turns=0.0002`), so that the walls don't line up with the grid.

| Cells across the gap | Torque error, node walls, 16 per cell | Surface walls, 4 per cell | 9 per cell | 16 per cell |
|---|---|---|---|---|
| 2 | −81% | −0.2% | +0.6% | +1.5% |
| 4 | −59% | −0.9% | −0.8% | −0.2% |
| 8 | −43% | −1.6% | −1.1% | +0.0% |
| 16 | −27% | −1.0% | −0.8% | −0.1% |
| 32 | −17% | not run | not run | not run |

With 16 particles per cell the velocity error with surface walls fell from 4.3% to 1.3%, 0.5% and 0.2%, between first
and second order. With 4 per cell it stalled near 2%, because the cells cut by a wall are then integrated badly. The
torque was off by 2.4% with one cell across a narrow gap (inner radius 0.36) and by 1.0% with two.

The position on the grid matters when cells or particles are few. With 4 cells across the gap we tried eight positions.
Node walls gave −56 to −74%. Surface walls gave −1.3 to +0.1% with 16 particles per cell, −1.5 to +1.6% with 9, and
−2.4 to +0.7% with 4, except for −7.7% when the cylinders were centred on a grid node.

Node walls can be improved cheaply by also fixing nodes a little outside the solid. In three positions, fixing those
up to 0.75 of a cell away gave −0.5 to +11% with 4 cells across the gap and +0.2 to +1.2% with 16. The best distance
has to be found by trial, and we tested it on this flow only.

The price is the solver. Our simple preconditioner (Jacobi, which only scales each equation by its diagonal) needed 200
to 1,500 iterations per step. The stiffness gamma also matters: gamma = 10 gave −4.1% torque and gamma = 100 gave −0.5%.

### After two turns

The runs above last a small part of a turn. With 4 cells across the gap we let the inner cylinder turn twice:

| Turns | Torque error, 4 per cell | 9 per cell | 16 per cell |
|---|---|---|---|
| 0.08 | −0.4% | −0.3% | −0.2% |
| 0.32 | −2.8% | −0.5% | −0.3% |
| 1.3 | −9.8% | −4.7% | −1.9% |
| 2.0 | −9.8% | −6.3% | −2.9% |

The exact torque is constant. The computed one drifts as shear pulls the lattice of particles out of shape. (These
runs use `shift=0.3 k=1000 cfl=0.5 tol=1e-4`.) Other positions on the grid gave −10 to −30% after two turns with 4 per
cell, and −2 to −6% with 9 or 16. A finer grid didn't help where particles were few: with 8 cells across the gap the
errors were −14% (−19% when centred on a node) with 4 per cell, −5% with 9 and −2 to −3% with 16. So the pattern of
the mixing test below also appears in a flow driven by walls.

## Steady cells

This flow is a pattern of eddies held in place by a known body force (`locking`). Its exact pressure is zero, so any
computed pressure is error. The grid is 32 by 32 with K = 10,000, and time is in units of L/U, so at time 1 the fastest
fluid has crossed two of the eddies.

| Time | Velocity error, 4 per cell | 9 per cell | 16 per cell | Pressure error, 16 per cell |
|---|---|---|---|---|
| 0.1 | 0.3% | 0.1% | 0.1% | 0.15 mu U/L |
| 0.2 | 1.9% | 0.2% | 0.2% | 0.65 |
| 0.4 | 8.6% | 6.8% | 4.8% | 2.6 |
| 0.8 | 9.8% | 14.9% | 7.2% | 2.0 |
| 1.6 | 5.0% | 12.6% | 6.8% | 2.0 |
| 3.2 | 9.7% | 6.0% | 3.2% | 1.3 |

The largest viscous stress in this flow is 12.6 mu U/L, so the pressure error is 10 to 20% of the stress. On a 64 by 64
grid with 9 per cell the velocity error was 0.1% at time 0.2, then 5.1% at 0.8 and 4.6% at 1.6.

The cause is at the stagnation points between eddies, where fluid arrives along one direction and leaves along the
other. Particles spread along the outgoing direction exponentially, a gap wider than a cell opens, and the integral over
that cell is wrong. More particles delay this. They don't prevent it.

At time 0.1, before the damage, we looked for locking, the false stiffness that appears when a nearly incompressible
material is checked at too many points. The velocity showed none: its error stayed below 0.3% from K = 100 to 100,000.
The pressure did. Its error with 9 per cell grew from 0.12 to 25 mu U/L, or from 0.11 to 1.6 when the volume change
was averaged over each cell, the standard cure.

## Mixing

The last test is the sine flow, a standard model of chaotic mixing. The fluid is sheared along x for half a period, then
along y, with a sine profile of amplitude 0.8 of the domain width. Each particle's exact path has a closed form. So does
its exact stretching, meaning how much a small line of fluid at that place has been lengthened, computed from the
deformation gradient carried by the particle. The mean logarithm of the stretch grows by about 1.95 per period, so
neighbouring points separate by a factor of about 7 each period.

We compare three methods: MPM with the volume change averaged over cells, MPM without averaging, and "still points", in
which the integration points stay on their lattice and separate tracers are carried by the computed velocity. The third
is in effect a finite element solution with tracers. The numbers are the error of the mean log stretch, in percent.

| Grid, particles per cell | Averaged MPM, period 2 | Period 3 | Plain MPM, period 2 | Period 3 | Still points, period 2 | Period 3 |
|---|---|---|---|---|---|---|
| 32², 4 | −12.3 | −18.2 | −4.0 | −6.7 | +0.02 | +0.01 |
| 64², 4 | −10.7 | −18.3 | −4.9 | −8.4 | +0.00 | −0.03 |
| 32², 9 | −2.6 | −5.3 | −1.3 | −2.9 | −0.05 | −0.37 |
| 64², 9 | −3.3 | −5.5 | −1.7 | −2.6 | −0.02 | +0.03 |
| 32², 16 | −1.3 | −2.4 | −0.5 | −1.3 | −0.01 | −0.00 |
| 64², 16 | −1.6 | not run | not run | not run | −0.01 | not run |

Going from 32² to 64² changed the MPM errors little, in either direction. Going from 4 to 16 particles cut them by a
factor of five to nine. After five periods at 32² the averaged version was at −40%, −16% and −4% for 4, 9 and 16 per
cell, plain MPM at −12%, −4% and −2%, and still points at −1.4%, −0.6% and −0.2%. MPM always underestimated the
stretching.

The explanation is again the particle arrangement. Mixing turns any starting lattice into something close to a random
scatter. The spread of the number of particles per cell settled at 0.45 to 0.6 of the mean for 4 per cell, about 0.35
for 9 and 0.25 to 0.3 for 16, close to the one over square root of the count (0.50, 0.33, 0.25) that chance would
give. An integral over random points has an error that depends on how many points a cell has and not on the cell's size.
With 4 per cell, 1 to 3% of the cells were empty.

The body force that drives this flow is summed over the same uneven particles, so we checked that it isn't the cause.
With the force summed over a regular lattice instead, averaged MPM at period 2 gave −12.8%, −2.7% and −1.3% at 32² and
−10.7% and −3.3% at 64², almost the same as in the table.

Averaging the volume change helped the pressure in the eddies but hurt here. A particle's deformation gradient should
keep a determinant of 1, because the volume doesn't change. After five periods with 9 per cell the mean deviation was
0.15 with averaging, 0.012 without, and below 0.00001 with still points.

Two measures behave differently from stretching:

* Positions are lost by all methods. With 16 per cell at 32², the root mean square position error after two and five
  periods was 0.037 and 0.41 for averaged MPM, and 0.002 and 0.29 for still points. Two unrelated points in this box are
  0.41 apart on average, so after five periods nothing is left of the individual path. Chaos multiplies any small error
  by 7 each period.
* Coarse statistics survive. We coloured half the fluid and measured how uneven the colour was in 16 by 16 boxes. Even
  the averaged 4-per-cell run gave 0.100 after two periods where the exact particles gave 0.105. At later times the
  measure itself is dominated by the number of particles per box. A blend that looks right is therefore weak evidence.

Changing the time step from 0.2 to 0.5 h/U, the transfer to APIC or FLIP, or the path integration from midpoint to Euler
moved the 4-per-cell stretching error by less than half a point. K from 1,000 to 10,000 did as little; K = 100 made it
worse (−17%).

## What this doesn't show

It is one program in 2D with a Newtonian fluid, no free surface and at most 64 cells across in the mixing test. It has
none of the published cures for uneven particles, such as shifting particles
([δ-correction](https://arxiv.org/abs/2402.11719)), adding and removing them, or shape functions that follow the
particle's deformation. These may reduce the error a great deal, and testing the first would be the natural next step.
A program that uses them has to show that they don't disturb the history the particles carry, the main reason for having
particles at all.

The sizes of the errors depend on the flow. We would expect the pattern to carry over: errors that grow with accumulated
strain, that follow particles per cell, and that short runs don't show.

The derivations of the PIC formulas are ours, for particles spread evenly, and the measurements above are their only
check. The periodic boxes have no walls to hold the fluid, so the program subtracts the net force that uneven
particles leave. Before we did that the eddies drifted away as a whole after long runs; the mixing results were the
same either way.
