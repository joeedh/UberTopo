# Commercial liquid rocket engines: what simulation does, and what we could support

Simulation in rocket engine work narrows the choices, explains test results and carries them to nearby conditions. It
does not replace firing the engine. Structural and vibration models of separate parts are good once a test has
corrected them. Models of the life of a cooled chamber wall are often wrong by a factor of up to about two in cycles.
Combustion stability can't yet be predicted reliably enough to design from. The current NASA standard still asks for
[hot-fire tests of six engines for pump-fed systems, to twice the expected service life][s1], unless a smaller number
is justified.

For a small CAD kernel company the realistic part is the work around the specialised codes. That is parametric
geometry of cooled walls and manifolds, meshes for them, thermal and structural analysis of components, natural
frequencies, flow networks in one dimension, and records that tie a printed part to its machine, its build and its
test coupons. Combustion, cavitation, side loads and rotor stability should stay in codes built for them, with files
passed between. Rocket engines are also a poor first market. The parts we could do well are the ones that drones and
machined assemblies need too, so engine work should follow from those.

FDM plastic has a real but limited place here: water-flow models, fit checks, tooling, casting patterns and hybrid
fuel grains. It has none in the hot, high-pressure or liquid-oxygen parts of a liquid engine.

## The engine as an assembly

A liquid engine burns a fuel and an oxidiser in a chamber and expands the gas through a nozzle. In a pump-fed engine,
a turbopump (a turbine and one or more pumps, usually on one shaft) raises the propellants to high pressure. The
injector is the plate at the head of the chamber that mixes the fuel with the oxidiser. In a regeneratively cooled engine
one propellant first runs through narrow channels in the chamber wall and takes the wall's heat away. Ducts connect all
these parts, and flexible sections let the engine swing on its gimbal (the pivot used to steer) and take up thermal
growth.

Each part has its own dominant physics, yet the parts strongly affect each other. In several of the failures below the
trouble was a load that the design had not expected, and not a known problem solved inaccurately.

| Part | Governing physics | A failure on record |
|---|---|---|
| Chamber wall | Heat transfer, plastic strain and creep in thin copper | Japan's LE-9: the thin inner wall [deformed at high temperature, and repeated deformation opened holes][s2] |
| Nozzle | Heating, start and stop side loads, buckling | Blue Origin NS-23: structural failure from [engine temperatures higher than expected](https://www.faa.gov/newsroom/faa-closes-blue-origin-mishap-investigation) |
| Injector | Mixing, flames, acoustics | F-1: [spontaneous instability with amplitudes well above 100% of mean chamber pressure](https://mail.enginehistory.org/Rockets/RPE08.11/F-1CombustionInstabilityComprehensiveReview.pdf) in 20 early tests |
| Turbine | Blade vibration, fatigue, heat | Shuttle main engine: [three blade failures by high-cycle fatigue](https://ntrs.nasa.gov/citations/19850018575) in early test runs |
| Pump inlet stage | Cavitation, flow-induced vibration | H-II flight 8: [fatigue crack in a hydrogen pump inducer blade][s3] |
| Rotor, seals, bearings | Rotor dynamics, leakage flow | Shuttle fuel pump: [whirl at about half of shaft speed](http://www.enginehistory.org/Rockets/SSME/SSME4_2.pdf) |
| Ducts, liners, bellows | Flow-induced vibration, fatigue | Shuttle: [cracks in the hydrogen feedline flow liner](https://ntrs.nasa.gov/citations/20050198895) at the gimbal joint |
| Small lines and clamps | Random vibration, fit | Falcon 9, July 2024: [a pressure sense line cracked by fatigue, with a clamp that had loosened](https://news.satnews.com/2024/07/28/update-the-spacex-mishap-report-falcon-9-returns-to-flight/) |
| Mounts and thrust frame | Structural modes coupled to the feed system | Apollo 13: the centre engine of the second stage [reached an estimated 34 g and shut down][s4] |

The Falcon 9 case is the closest to a CAD system's work. The line was a small clamped tube. An assembly model that
finds every slender line and shows its natural frequency with the clamp tight and loose addresses that kind of failure
with ordinary FEM. The H-II crack started at [a machining mark 15 micrometres deep that was within the design
standard][s3]. No CAD model holds that, so surface condition has to enter through material data and margins.

NASA's SP-8000 monographs, for example on [cooled chambers][s11], [inducers][s12], [lines and
bellows](https://ntrs.nasa.gov/citations/19780008146), [combustion
stability](https://ntrs.nasa.gov/citations/19750020175), [valves](https://ntrs.nasa.gov/citations/19740019163) and
[pogo][s13], are half a century old, but free, and describe the simple models a new tool can be checked against.

## Cooled chamber walls

The wall between flame and coolant is thin so that heat can leave quickly. In LE-9 it is [about 0.7 mm][s2]. During a
firing the hot face wants to expand, the cold outer jacket stops it, and the copper yields in compression. At shutdown
it is pulled back. Each firing repeats this plastic strain, and slow flow under load at high temperature (creep) adds
to it. The wall gradually thins and bulges into the hot gas over each channel, until the section looks like the roof
of a dog house and splits. NASA fired five small chambers to failure and reported in 1981 that [this ratcheting went
on in every one until a crack formed][s5]. Early life procedures that assumed simple thermal fatigue were ["generally
not successful"](https://ntrs.nasa.gov/citations/19790012166) because that was not the real mechanism.

### Getting the temperature

The wall temperature needs a conjugate heat transfer analysis, one that solves the hot gas, the metal and the coolant
together because each sets the others' boundary conditions. The hot-gas side is the weakest link. The usual shortcut
is the Bartz equation, an old correlation for heat transfer in nozzles. A student-engine study found that it [may need
its constant cut by up to 25%, and that the untuned wall temperature was off by about 100
K](https://www.eucass.eu/doi/EUCASS2023-035.pdf) against a CFD reference; after tuning, the error fell to as little as
8%.

CFD of the flame does better on totals than on peaks. For a single hydrogen-oxygen injector tested at Penn State,
NASA's code gave [total wall heat within about 6% of the measurement at four
pressures](https://tfaws.nasa.gov/TFAWS06/Proceedings/Aerothermal-Propulsion/Papers/TFAWS06-1039_Paper_Westra.pdf).
Another steady CFD study of a combustor of this type reported [a peak heat flux of about 9 MW/m² where about 16 was
measured](https://elib.dlr.de/99741/1/jpp%20zhukov%202015.pdf). Both can be true: a total can be right while the local
peak, which decides where the wall fails, is badly wrong. Published wall heat fluxes for subscale chambers carry
[roughly 5 to 10% uncertainty](https://www.researchgate.net/publication/225000640).

The coolant is often supercritical, meaning above the pressure at which liquid and gas are distinct. Its density and
heat capacity then change steeply over a small temperature range, and near a hot wall this can make cooling suddenly
worse, which is called heat transfer deterioration. For supercritical methane, a RANS model (CFD that averages the
turbulence out) reproduced the overall heat transfer coefficient [to within
10%](https://www.researchgate.net/publication/297677649), but the correlations used in quick models are [less accurate
for methane in rectangular channels](https://www.sciencedirect.com/science/article/abs/pii/S1359431118346726), the
shape engines use.

A 10% error in heat flux matters as follows (our estimate). The hot-face temperature is roughly the coolant
temperature plus a rise proportional to the flux. With coolant at 200 K and the wall at 800 K, a 10% error in flux
moves the wall by about 60 K. Copper alloys soften and creep faster as they heat, so a temperature error of that size
changes life much more than it changes stress.

### Predicting life

The table compares predicted with observed cycles for chambers and for a DLR thermo-mechanical fatigue panel. Such a
panel is [a small section of wall, typically seven channels, heated by a laser](https://elib.dlr.de/138646/) in place
of a full engine.

| Test article | Predicted cycles | Observed cycles | Predicted / observed |
|---|---|---|---|
| [NARloy-Z copper chambers, NASA 1981][s5] | 200 | 154 and 301 | 1.3 and 0.66 |
| [Amzirc copper chamber, same report][s5] | 500 | about 250 | 2 |
| [Pure copper chambers, same report][s5] | 200 | 193 and 202 | 1.0 |
| [DLR panel, damage model][s6] | 122 | 174 | 0.70 |
| [Same panel, model with crack closure][s6] | about 150 | 174 | 0.86 |

The two NARloy-Z chambers differed from each other by nearly a factor of two, so the best possible model would still
miss one of them by a wide margin. The report contradicts itself on the pure copper pair: its numbers agree as shown,
while its text says that they lasted twice as long as predicted. The DLR predictions count to the start of a small
crack and the tests to visible failure, which accounts for part of the difference. Later DLR work reports [very good
agreement for a panel that lasted 369 cycles](https://elib.dlr.de/131273/1/DLR-FB-2019-23_GordanThiede.pdf), with a
model whose material parameters had been fitted and extended for that alloy. A recent Italian study says that the
modelling difficulties [often lead to overestimated life, and so to long test campaigns run to
failure](https://iris.polito.it/handle/11583/3007723). We take from this that the calculation ranks designs well, gives
absolute life within about a factor of two when the material is well characterised, and shouldn't be trusted for more
than that without a test of the same alloy and channel shape.

The analysis itself is affordable if the repeated geometry is used. A two-dimensional slice through half a channel is
a mesh of hundreds to a few thousand elements. A whole chamber wall is another matter. A chamber 0.5 m across and 0.5
m long has about 0.8 m² of wall; at 0.15 mm per element and five through the thickness that is about 175 million
elements, before any plasticity over many cycles (our estimate). The slice has a price: a comparison of the two found
that [a plane-strain slice adds false axial stress, and is slightly more conservative than
3D](https://www.researchgate.net/publication/284364910). A kernel that knows the wall is one channel repeated around
an axis can produce the slice, a one-channel 3D sector, and the full part from the same description. A general mesher
given a STEP file has to rediscover that.

## Turbopumps

Turbopumps are mostly designed with lumped and one-dimensional models, and 3D analysis checks the parts those can't
see. A lumped model reduces a component to a few numbers, such as a stiffness or a flow coefficient.

**Rotor dynamics** asks whether the shaft will vibrate dangerously at some speed. The rotor is a simple beam model.
The hard inputs are the forces of the fluid in the seals, which act as springs and dampers and can feed energy into a
whirling motion. In the Shuttle fuel pump the whirl held back engine testing for several months in 1976, and was cured
by [stiffening the shaft and supports and adding damping through the
seals](https://ntrs.nasa.gov/citations/19780064564). Seal forces are still predicted unevenly: a 2025 tutorial says of
gas seals that [neither simple nor CFD models always predict the force coefficients
accurately](https://rotorlab.tamu.edu/TRIBGROUP/Tutorial%20GT2025-TOB-23-02%20Gas%20Seals.pdf). A stability margin
calculated from such inputs needs measured seal data behind it.

**Blade vibration** causes high-cycle fatigue: millions of small stress cycles, driven by wakes from the stationary
vanes upstream. FEM gives blade frequencies well. Damping, which sets how large a resonance grows, comes mainly from
test. Liquid around a pump part moves with it and lowers its frequencies, by [24 to 31% in liquid oxygen][s12] for two
inducers in an old NASA monograph and by [30 to 41%](https://ntrs.nasa.gov/citations/20170008164) in a recent
calculation for another. A modal analysis has to include the liquid. LE-9 shows how even the diagnosis can shift.
Turbine cracks found in 2020 were [first put down to resonance, and later cracks to flutter][s2], a vibration that the
flow itself excites. JAXA then ran [large flutter simulations and checked their damping against
tests](https://www.jss.jaxa.jp/mediadir/2024/08/R23EK2305.pdf).

**Cavitation** is boiling where the local pressure falls too low, usually in the inducer, the screw-like first pump
stage. Predictions of when the pump loses head are uneven. In water tests of the Fastrac oxygen pump, [suction
performance was far worse than predicted](https://ntrs.nasa.gov/citations/20020050420) at every flow rate tested, and
the pump missed its requirement. Water, the usual substitute for the real propellant, misleads in its own way: in
simulations of one inducer, [liquid oxygen cooled as it boiled, which delayed and softened the loss of
head](https://ntrs.nasa.gov/citations/20040086685).

Cheap models do well on **leakage and axial thrust**. NASA's network code GFSSP [matched the pressures and
temperatures measured inside one turbopump well](https://ntrs.nasa.gov/citations/19980197470), given some boundary
values from the test. The study calculated the axial thrust and did not measure it, and changing one loss coefficient
moved the calculated thrust by up to 55%. On another pump the code matched most pressures but [missed one drain line,
probably because a seal had lifted off its seat](https://www.nasa.gov/wp-content/uploads/2024/04/gfssp-turbopump-aiaa1999.pdf).
In such models the error comes from a gap, area or loss that isn't what was assumed.

## Combustion and injectors

Large-eddy simulation (LES) computes the larger turbulent motions and models the smaller ones. It is needed when the
unsteady flame matters, and it is expensive.

| Case | Reported cost |
|---|---|
| [One injector element, methane-oxygen, two-dimensional and without a turbulence model](https://arxiv.org/pdf/2512.18595) | about 4,200 core-hours per run |
| [42-injector subscale chamber, JAXA](https://www.jss.jaxa.jp/mediadir/2025/08/R24ECMP16.pdf) | about 70 hours on 1,000 CPUs; an instability study was expected to need ten times that |
| [3D subscale methane chamber, TU Munich slides](https://www.researchgate.net/publication/338147497) | about 500,000 CPU-hours; full scale expected to need several million |

These are orders of magnitude; the definitions of a CPU-hour differ, and the first row is a lower bound because it
isn't a 3D calculation.

Combustion instability is a feedback between the flame and the sound waves of the chamber. It can destroy an engine
within a fraction of a second. The F-1 engine needed [over 2,000 full-scale
tests](https://repository.gatech.edu/server/api/core/bitstreams/658f541d-29a9-4047-9e74-5c69060d5460/content) to cure
it, mainly by trying injector patterns and baffles. Acoustic models give the frequencies and mode shapes of a chamber
cheaply. The harder question is whether the flame will feed a mode, and LES now sometimes reproduces that. For a
42-injector hydrogen test chamber it became [unstable by itself for the first time only when the fuel temperature was
raised](https://www.eucass.eu/doi/EUCASS2017-352.pdf), and the authors say that this did not agree with the
experiment. A NASA-hosted paper from 2004 judged that the instability calculations then in use had [limited value for
prediction](https://ntrs.nasa.gov/citations/20040085915). Today's tools are better at explaining an instability that
has been seen, but we found no source that claims a reliable prediction for a new injector ahead of test.

Hot-fire testing therefore remains, for three reasons that better solvers don't remove. Stability depends on small
features and on operating conditions that the model doesn't know. The test finds loads nobody thought to model. And
each build differs from the last, so NASA also asks for [an acceptance firing of every engine][s1].

## Loads on the whole engine

**Side loads.** At start and stop the nozzle is too large for the pressure inside it. The flow separates from the wall
unevenly and pushes the nozzle sideways. The largest loads come [when the separation switches from one pattern to
another](https://www.researchgate.net/publication/245435229), and [buckling under them is the main failure mode for
most nozzles][s7]. Coupled flow and structure simulation shows that [the bending of the nozzle changes the
load](https://www.sciencedirect.com/science/article/abs/pii/S0045793013000467). The error can be large. In a [NASA
comparison from 2007](https://ntrs.nasa.gov/citations/20070031864) the computed strains in a nozzle were almost 100%
above the measured ones, 60% above with a different damping value, and half the measured ones after another change.

**Pogo** is a feedback between the vehicle's lengthwise vibration, the pressure in the feed lines and the thrust, at
[5 to 60 Hz][s13]. It is handled with small linear models of vehicle, line and pump. The usual fix is a gas-filled
accumulator in the line. The model is easy; the uncertain input is how springy the cavitating pump inlet is, which is
one purpose of [water tests such as Airbus's at the von Karman Institute][s8]. Apollo 13 flew without the available
fix, [partly because an analysis had predicted that the vibration would limit itself][s4]. It grew until the engine
shut down, and one more cycle of growth might have broken the structure.

**Random vibration.** Components are designed to a vibration spectrum. For a new engine it is [scaled from
measurements on earlier engines](https://standards.nasa.gov/sites/default/files/standards/MSFC/B/0/msfc-std-3676b.pdf)
by thrust, exhaust velocity and weight, because it can't be computed from first principles. An FEM of the engine then
turns the spectrum into loads. For NASA's Fastrac engine this gave [loads so high that the pure system-model approach
was abandoned][s9], and the programme ended before useful hot-fire strain data existed to settle it. A later deck by
the same group says that most methods used so far give loads that are [almost always over-conservative][s7].

**Shock** from pyrotechnic devices contains frequencies above the useful range of FEM. NASA's standard [warns that
analysis may be unsuitable there and requires
tests](https://s3vi.ndc.nasa.gov/ssri-kb/static/resources/NASA-STD-7003A.pdf). We shouldn't offer shock verification.

**Ducts and bellows.** Flow over the folds of a bellows can lock onto its vibration. NASA uses [a semi-empirical model
fitted to many tests](https://ntrs.nasa.gov/citations/19840014844). A CAD system could run it on every bellows in an
assembly, but the same report found the computed spring rate up to 52% wrong with the vendor's dimensions and about
14% with measured ones.

## System models and their link to 3D

A system model represents the engine as connected components, each with a few equations: pumps by performance curves,
lines by friction and inertia, chambers by chemical equilibrium. It gives the steady balance, start-up and shutdown in
seconds to minutes of computing (our estimate). For DLR's LUMEN engine an EcosimPro model is reported to reproduce
pressures, temperatures, speeds and flows [within about
5%](https://ecosimpro.com/wp-content/uploads/2026/09/SP2026_630_paper.pdf). That accuracy depends on component data. A
second paper on the same model [validates steady load points only](https://www.eucass.eu/doi/EUCASS2025-105.pdf), so
the claim for transients rests on less.

Coupling to 3D is normally one-way and by table. The system model gives pressures and flows to the 3D analysis, which
returns a pressure drop, a heat load or a pump curve. This suits us: a kernel can measure lengths, areas, bends and
volumes from the CAD model and write the network, so that the two don't drift apart. The chemistry doesn't have to be
written either: NASA's equilibrium code CEA is [available as an installable open package](https://nasa.github.io/cea).
Other codes are in [solvers-and-integration.md](solvers-and-integration.md).

## Printed metal, and what it shares with FDM

Printed metal is now normal in commercial engines. Rocket Lab's Rutherford is described as one of the first orbital
engines with [all its primary components
printed](https://theconversation.com/3d-printed-rocket-engines-the-technology-driving-the-private-sector-space-race-168146).
The main process is laser powder bed fusion, which melts thin layers of powder; directed energy deposition, which
feeds powder or wire into a melt pool, serves for large nozzles. The usual alloys include nickel alloys such as
Inconel 718 and copper alloys such as NASA's GRCop-42.

The material data is far better than for FDM plastics. After hot isostatic pressing (heat and gas pressure that close
pores), GRCop-42 from two different machines measured [yield strengths of 173 and 172 MPa and tensile strengths of 359
and 355 MPa][s10].

Good coupons do not make a good part, though. Two NASA chambers were built on the same plate with the same process.
One [ran 51 starts; the other tore apart after 9 starts and 83 seconds](https://ntrs.nasa.gov/citations/20220016137).
The cause was [porosity at layers where the build had been
interrupted](https://www.sciencedirect.com/science/article/pii/S1350630725004510), from a poor restart procedure, a
dirty lens and perhaps oxidised powder. The build log recorded the stops but no fault. In a third chamber, never
fired, the porosity at those layers was [0.7 to 1.9%, against 0.5% elsewhere in the chamber and 0.006% in a tensile
bar](https://ntrs.nasa.gov/citations/20220016137). Bars restarted on purpose were as strong as others, so a pause
isn't harmful in itself; how the machine restarts decides. A simulation with textbook properties would have passed
both chambers. For FDM too, a pause or a filament change belongs in the model of the part, at the layer where it
happened.

| | Printed metal | FDM plastic |
|---|---|---|
| Path information | Laser scan path, often hard to get in full from the machine (our judgement) | G-code from the user's slicer, complete and readable |
| Main cause of directional strength | Grain texture and flaws; reduced by heat treatment and pressing | Bonds between beads and layers; remains in the part |
| Typical dangerous defects | Lack of fusion, pores, restart layers, rough surface | Voids between beads, weak layers, seams |
| Surface | [Below about 9 µm at best in NASA's GRCop-42 work][s10]; matters for fatigue and flow | Bead-sized ridges; sets the usable wall thickness |
| Process simulation aims at | Distortion, support failure, residual stress | Warping, bond temperature |
| Calibration unit | Machine, powder, parameters, heat treatment | Printer, filament, profile |

Roughness acts twice. For Inconel 718, one study put the fatigue limit of machined surfaces [about 175 MPa above
as-built ones](https://www.academia.edu/86431263), though [another at 550 °C found the
reverse](https://hal.science/hal-04570536v1/file/SP_Effect_on_brut_FA.pdf), which it put down to how the outer contour
was scanned. In thin walls with narrow channels, [as-built surfaces shortened high-cycle life
markedly](https://sciencedirect.com/science/article/abs/pii/S2214860422006534). Inside a channel nobody can machine
it, and there roughness also sets the pressure drop.

Process simulation usually applies a fitted shrinkage to each layer, the inherent strain method. A 2021 paper cites
earlier work that predicted the distortion of simple Inconel 718 blocks [with about 10%
accuracy](https://irep.ntu.ac.uk/id/eprint/44079/1/1463681_Afazov.pdf); [a
review](https://www.researchgate.net/publication/363388219) adds that the method can't predict every kind of
deformation. The same kind of solver would serve FDM warping. The solver, a material orientation field derived from a
path, coupon records and the statistics can be shared. The numbers can't. The FDM side is in
[fdm-parts.md](fdm-parts.md).

### NASA's process control as a model

[NASA-STD-6030][s14] (parts) and
[NASA-STD-6033](https://standards.nasa.gov/system/files/tmp/2026-01-071%20NASA-STD-6033%20-%20Final%20revalidated.pdf)
(machines and facilities) rest on an idea that suits us: strength belongs to a controlled process and not to a
material name. The chain begins with [a qualified process, recorded per
machine](https://www.nasa.gov/organizations/nesc/nasa-additive-manufacturing-standards-support-human-spaceflight/).
Material data is collected only from qualified processes. Test pieces are printed with the parts, and their results
are compared with a reference distribution by statistical control charts. For the most critical classes of part, each
build carries [six tensile and two high-cycle fatigue coupons][s14]; the lowest class of part needs two tensile ones.
The process records a nonconformance for a result outside the chart (or for any unplanned stop of the build). The failed
chamber was a development part and not subject to this standard.

For our system that means a material record keyed by machine, feedstock, parameter set and post-treatment, with raw
coupon results attached and a warning when a new coupon falls outside the history. It would work unchanged for an FDM
printer, filament and slicer profile. How the data then sets the model is in [calibration.md](calibration.md).

## Where FDM plastic belongs in engine work

**Flow models.** Water or air at low pressure can be run through a printed plastic part to see its flow and measure
its pressure drop. A water-test inducer for a 120 kN oxygen pump was [printed in ABS at 1.3 times full size][s8], and
run at 1,500 rpm in place of 25,000. For fine orifices the printer's tolerance dominates. A student injector in resin,
a finer process than FDM, first showed [flow well below theory, and needed its sizes corrected for
shrinkage](https://nasa.epscorspo.nevada.edu/wp-content/uploads/2024/05/Chung-Gavin_SpaceVision-2023-Poster.pdf). FDM
is therefore suitable for manifolds, ducts and enlarged models, and not for real-size injector holes. Simulation can
check that the print holds the test pressure and correct the flow for the shape as printed.

**Tooling, ground hardware and fit checks.** United Launch Alliance used FDM [mainly for
tooling](https://www.stratasys.com/explore/blog/atlas-v-rocket-3d-printing), and then for Atlas V air ducts. The
source is the printer's maker.

**Casting patterns.** A printed pattern can replace wax in investment casting. A steel pump impeller was [cast from a
PLA pattern](https://iopscience.iop.org/article/10.1088/2053-1591/ada5be) in a 2025 study, and one thesis found that
[some PLA types burn out well while ABS, PETG and polycarbonate leave ash or crack the
shell](https://aaltodoc.aalto.fi/server/api/core/bitstreams/2c031b46-96af-4489-8419-8f599386311e/content).

**Hybrid rocket fuel.** A hybrid engine burns a solid fuel with a liquid or gaseous oxidiser, so there the plastic is
the propellant. Printed ABS burned slightly slower than the usual cast rubber fuel in nitrous oxide, but [more
consistently from one firing to the next](https://www.researchgate.net/publication/334484045). The burn rate has to be
measured.

**Where it doesn't belong.** Plastic can't stand hot gas. Polymers also [ignite in oxygen at lower temperatures and
pressures than metals generally do](https://ntrs.nasa.gov/citations/19960021046), and we found no published
qualification of ABS or PLA for liquid oxygen. High-pressure lines, pump housings and rotating parts are excluded too,
because layer strength, creep and leakage are uncertain just where failure is most dangerous. The system should warn,
not calculate a margin, if a user assigns an FDM material to such a part.

## Validation, margins and trust

Engine programmes build confidence in steps. Coupons give material data, component rigs give pump curves and seal
forces, subscale chambers give heat flux, a modal test corrects the structural model, and the firing of the whole
engine checks the rest. Each step calibrates the model used for the next. For structures the target is explicit.
NASA-STD-5002, written for spacecraft loads, wants the corrected model's [significant natural frequencies within 5% of
test](https://standards.nasa.gov/system/files/tmp/Final%20Approved%20NASA-STD-5002_REV%20B%20-%2003-10-2026.pdf).

Firing data has gaps. Nothing survives in the flame, so wall heat flux is derived from thermocouples in the metal or
from the heating of the coolant. NASA authors also note that the environment is so complex that it is [sometimes
difficult to get meaningful results][s9].

What remains uncertain is covered by margins. NASA-STD-5012, the strength and life standard for liquid engines, wants
a calculated life of at least [4 times the service life for low-cycle fatigue and 10 times for high-cycle fatigue and
creep][s1], with stress or strain first raised by 1.15 to 1.25. For metal parts under pressure or rotation the factors
on static strength are 1.1 on yield and 1.5 on ultimate. The factor of 4 fits the table above, where the worst
optimistic error was 2. A tool should show such factors as inputs that belong to a named standard.

## What a small CAD kernel company could support

In the order we would consider them; all but the second are useful outside rocketry:

1. **Assembly checks with ordinary FEM.** Natural frequencies of lines, brackets and nozzles, with clamps and bolts
   whose stiffness can be varied, and response to a given vibration spectrum. The methods are standard
   ([assembly-fem.md](assembly-fem.md)), and the Falcon 9 line shows the need. Added mass of contained liquid has to
   be included.
2. **Cooled-wall geometry and meshes.** Channels swept over a contour, manifolds, ribs, and one description that gives
   a slice, a sector and the full part. A kernel has a real advantage over a general mesher on this item.
3. **One-dimensional networks taken from CAD,** with lengths, areas and bends measured from the model. We could solve
   simple steady networks and export larger ones.
4. **Thermal and elastic-plastic analysis of components,** with heat transfer coefficients supplied by the user or by
   a correlation that is named in the result. Offer life only as a ranking until the user has loaded test data for the
   alloy and channel.
5. **Records of printed parts and coupons,** as described above, shared with FDM.

The items to leave to others are LES and combustion stability, cavitation, seal coefficients and rotor stability,
flutter, side loads, supercritical CFD, and shock. We would write geometry, named surfaces and meshes for them, and
read back temperature, pressure and heat-flux fields and map them onto our own structural mesh. We should own the code
that maps those fields.

Two conditions could change this plan. The customers are few, and many have in-house tools and strict limits on where
data goes. In the US, technical data on [rockets and their components falls under export
control](https://www.govinfo.gov/content/pkg/CFR-2017-title22-vol1/pdf/CFR-2017-title22-vol1-sec121-1.pdf). A
cloud-only product would shut out many of them, so solvers and records should be able to run on the customer's own
machines. We should take legal advice before we hold engine data ourselves. The other condition is data: without an
engine partner who shares hot-fire results, item 4 can't be validated, and we should then stop at temperatures and
stresses and say nothing about life.

## Sources and limits

The NASA reports and standards linked here from ntrs.nasa.gov and standards.nasa.gov, and the arXiv paper, were opened
and the figures checked in them, with three exceptions: for the Shuttle fuel pump whirl only the abstract is
available, and MSFC-STD-3676 and the SP-8000 volumes were read only at the passages used. All other sources, including
DLR, JAXA, EUCASS, journals and news, were blocked. We know them only from extracts returned by a web search, so check
their numbers before relying on them.

Points with weaker support:

- The DLR panel rows come from extracts: 122 cycles, and 26 more when crack closure is modelled.
- The LE-9 details come from the Japanese press and not from a JAXA report.
- The JAXA cost is given as "70,000 NH", a unit the extract doesn't define, so we quoted hours and processors only.
- Cells without a link in the metal and FDM table are general knowledge.

We looked for measured against predicted loads from an engine hot-fire, and for dimensional errors of printed channels
against CAD, and didn't find them.

[s1]: https://standards.nasa.gov/sites/default/files/standards/NASA/C/1/Final-NASA-STD-5012C-11-20-2026-Change-1-Version.pdf
[s2]: https://news.mynavi.jp/techplus/article/20220131-2261045/
[s3]: https://www.nims.go.jp/eng/nims/publicity/publication/nimsnow/2020/lecian00000r4e1b-att/NN_EN_2020_no5_web.pdf
[s4]: https://ntrs.nasa.gov/citations/20080018689
[s5]: https://ntrs.nasa.gov/citations/19810011648
[s6]: https://www.researchgate.net/publication/305632726
[s7]: https://ntrs.nasa.gov/citations/20160005693
[s8]: https://www.eucass.eu/component/docindexer/?task=download&id=3607
[s9]: https://ntrs.nasa.gov/citations/20070031993
[s10]: https://ntrs.nasa.gov/citations/20190030433
[s11]: https://ntrs.nasa.gov/citations/19730022965
[s12]: https://ntrs.nasa.gov/citations/19710025474
[s13]: https://ntrs.nasa.gov/citations/19710016604
[s14]: https://standards.nasa.gov/system/files/tmp/2021-04-21%20NASA-STD-6030-REVALIDATED%204-3-2026.pdf
