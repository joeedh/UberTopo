# Structural and physical simulation of drones

For a small multirotor the most useful simulation is also one of the cheapest: a vibration analysis of the whole
airframe, compared with the speeds at which its rotors turn. Strength in normal flight is rarely the problem. In the
worked example below, a printed 5-inch-class arm carries full thrust at about 7 MPa in a plastic that breaks at 22 to
50 MPa depending on direction, yet its lowest natural frequency (a frequency at which the part rings by itself) sits
where the rotors pass on every spool-up. The remaining failures come from crashes, clamped plastic that creeps, and
heat from the motors, and those need material data more than they need a better solver.

Three conclusions follow for a system that may be built here.

1. Offer modal analysis (computing natural frequencies and their shapes) and static load cases on assemblies first,
   with joints that have a finite stiffness, and check them with a tap test. Joints and print settings matter as much
   as the mesh.
2. Offer a simple rotor model: thrust, torque, blade-root stress and the tones a rotor makes. This serves both drone
   design and the sensor simulations that UberTopo exists for.
3. Leave crash simulation, blade-resolved flow and predicted fatigue life out of the first version. Credible
   crash models have needed large test programmes, and we found no suitable fatigue data for printed arms.

## Stiffness, frequencies and vibration

### What shakes a drone

A rotor that turns at Ω revolutions per second pushes on its arm at Ω, because no propeller is perfectly balanced, and
at BΩ, where B is the number of blades, because each blade pushes air against the arm as it passes. The second is the
blade-pass frequency. Both have harmonics. A manufacturer's bench table for a common 5-inch motor and three-blade
propeller gives [534 g of thrust at 18,791 rpm and 1,656 g at 28,284
rpm](https://store.tmotor.com/goods-1106-V2306+V20.html), so shaft rates of 313 and 471 Hz. Thrust varies with the
square of speed, so a 650 g quadcopter hovers near 10,400 rpm: 173 Hz at the shaft and 520 Hz at blade pass (our
estimate). A 10-inch two-blade rotor carrying 4.5 N turns at about 90 Hz, with blade pass near 180 Hz (our estimate,
with an assumed thrust coefficient of 0.11).

A structure responds weakly below its natural frequency and can isolate vibration well above it. Close to it the
response is limited only by damping, and printed plastic has little. One study of printed PLA beams found damping
ratios [up to 0.0163](https://dspace.lib.cranfield.ac.uk/items/08aa5e25-4678-4cb2-b484-5cee548148b7/full), which means
a steady force at resonance moves the part about 30 times further than the same force applied slowly. Real joints add
damping by rubbing, by an amount that has to be measured.

### Published frequencies

Few measured values are published, and the two frequencies below are both computed. We found none for a printed arm
with its material and joints documented.

* An F450-type frame (450 mm across, ABS arms 210 mm long) has a first mode of [47.0 Hz and a second of 135
  Hz](https://dergipark.org.tr/en/download/article-file/4811441). These are finite-element results for one arm by
  itself.
* On a petrol-engined quadrotor, a boom with its vertical brace had a computed sideways mode at [45.3
  Hz](https://arxiv.org/pdf/1708.02922), below the 83.3 Hz blade-pass rate at its operating speed. The frame wagged
  violently sideways as the engines ran up, and horizontal braces cured it. The paper gives no measured frequency.
* A 2026 study blamed a quadrotor's strong vibration on a [sideways arm mode close to the excitation
  frequency](https://www.jnwpu.org/articles/jnwpu/abs/2026/02/jnwpu2026442p247/jnwpu2026442p247.html). Bracing rods
  cured it. The abstract gives no frequencies.

Two of these name a sideways mode, which a designer thinking only about lift would miss. Accuracy is modest too. One
study that compared arm frequencies with flight data reports agreement of [76% for a hand formula and 84% for finite
elements](https://cris.utec.edu.pe/en/publications/critical-modal-frequency-in-quadcopters-an-analytical-and-simulat/).
We would therefore expect errors of 20% or more in an assembly that nobody has tested, and show frequencies as bands.

### Vibration at the flight controller and the camera

The flight controller estimates attitude from an inertial measurement unit (IMU: accelerometers and gyroscopes on a
chip). ArduPilot's documentation treats levels [below 30 m/s² as normally acceptable and above 60 m/s² as nearly
always a problem](https://ardupilot.org/copter/docs/common-measuring-vibration.html) for holding position or height,
where the level is the standard deviation of the accelerometer signal. A simulation should report it, since it is the
nearest thing to a published limit.

A chip maker measured a [2.8 g peak near 300 Hz at half
thrust](https://www.analog.com/en/resources/technical-articles/vibration-effects-drone-imus.html) on a commercial
5-inch quadcopter, along with sensor errors that the vibration caused. The 300 Hz peak is close to the 313 Hz shaft
rate in the bench table above, so we think rotor imbalance mainly causes it and a frame mode does not, though the
source doesn't settle the question. The cures differ. Balancing or a [notch filter that follows motor
speed](https://ardupilot.org/copter/docs/common-imu-notch-filtering.html) handles imbalance, while a frame mode stays
at one frequency and calls for a stiffer or better damped structure.

Most small cameras expose the image line by line, so vibration [distorts the
picture](https://www.unmannedsystemstechnology.com/feature/how-rolling-shutters-propeller-imbalances-distort-uav-footage/).
A soft mount isolates the camera only well above the mount's own frequency. The calculation needed is a frequency
response: apply the rotor's force at the motor, sweep the frequency, and read the motion at the IMU and camera.

### Motor mounts, joints and inserts

A joint between a printed part and a carbon tube or plate is usually softer than the parts it joins, and no CAD file
records its stiffness. Our estimates below show a plausible range of clamp stiffness halving the frequency of a tube
arm. General methods are in [assembly-fem.md](assembly-fem.md); three points matter for drones.

Clamping stress can exceed flight stress. An M3 screw tightened to only 300 N presses about 10 MPa into the plastic
under a 7 mm washer (our estimate), more than full thrust causes in the arm. Plastic held under constant stress
creeps, so the joint loosens, stiffness falls and the frequencies drift downward over hours, faster next to a warm
motor. We found no measured preload loss for PLA or PETG joints, so this has to be tested.

Metal inserts depend on the walls around them. One study found that a [2.4 mm wall was needed for full pull-out
force](https://www.mdpi.com/2504-4494/7/1/42) with its insert and that more wall added little. The slicer's toolpath
shows that without any simulation.

Print direction decides whether a boss or arm root is loaded along the extruded strands or across the layers. Printed
PETG tested by one group broke at [50 MPa along the strands but 22 MPa across strands within a
layer](https://pmc.ncbi.nlm.nih.gov/articles/PMC12349189/), and another paper quotes [30 MPa across the
layers](https://espace2.etsmtl.ca/32374/1/83%20-%20Weibull%20analysis%20of%20the%20effect%20of%20d.pdf). The general
model is in [fdm-parts.md](fdm-parts.md).

### Fatigue, landings and crashes

At 173 Hz a hovering arm collects a million load cycles in 96 minutes, so fatigue data for a few thousand cycles say
little about a drone. Fatigue curves for [PLA and PETG](https://www.mdpi.com/2073-4360/16/13/1868) exist, but the ones
we found are for small specimens at room temperature with one print direction. A useful early feature is therefore a
warning when cyclic stress exceeds a small, user-set fraction of static strength, not a life in hours.

Landing and crash loads size most small frames. We found no good published set of touchdown accelerations for small
multirotors, so a drop height or a speed must come from the user. A 2025 study of a printed sub-250 g frame used [a 5
m/s crash case](https://www.mdpi.com/2504-446X/9/11/789) in nonlinear static and transient analysis, together with
bench and flight tests.

Energy shows why strength formulas mislead here. A 650 g drone at 5 m/s carries 8.1 J, but the printed arm in the
example below and its clamp can store only about 1 J before the plastic reaches its tensile strength (our estimate).
The rest must go into breaking, plastic deformation, bounce or other parts. What helps is ductility, a sacrificial arm
that is cheap to reprint, or a load path that spares the battery, and a static "equivalent g" analysis can compare
designs for that but can't predict survival.

## Worked example: one arm of a 5-inch quadcopter

All of this is our estimate, done with beam formulas and checked with a script. The arm is printed flat in PETG with
its strands laid along its length, 20 mm wide and 10 mm high, with 90 mm from its clamp to the motor axis. Its walls
are 1.8 mm thick, with 1.2 mm of solid layers above and below, and we ignore the stiffness of the 15% infill. The
tensile modulus is [2.33 GPa, measured along the strands](https://pmc.ncbi.nlm.nih.gov/articles/PMC12349189/) of PETG
from one printer, and we assume a density of 1.27 g/cm³. Another filament's datasheet gives [1.5
GPa](https://cdn.shopify.com/s/files/1/1745/6181/files/PETG_TechSheet_ENG.pdf). Speed matters too: in one study
[tapped PLA gave 3.1 to 3.6 GPa and a slow tensile test 2.1](https://pmc.ncbi.nlm.nih.gov/articles/PMC8746243/), so
the arm may ring higher than this slow-test value suggests. The motor, propeller and screws weigh 40 g, based on
[about 33 g for a similar motor](https://www.ligpower.com/jp/product/v2306_5-v2-fpv-motor.html) and [4 g for a
propeller](https://www.getfpv.com/gemfan-hurricane-51466-propeller-set-of-4.html). Full thrust is 16.2 N, the bench
figure above.

Treat the arm as a cantilever with a mass on its end. The second moment of area, which measures how the cross-section
resists bending, is I = 1,067 mm⁴ for this shell (1,667 mm⁴ if solid). The tip stiffness is k = 3EI/L³ = 10.2 N/mm.
The moving mass is the 40 g plus 0.243 of the arm's 10.8 g, or 42.6 g. The first frequency with a rigid clamp is f =
√(k/m)/2π = 78 Hz up and down, and 149 Hz sideways. Now give the clamp a rotational stiffness of 200 N·m/rad
vertically and 600 sideways. The frequencies fall to 66 and 121 Hz, and full thrust deflects the tip by 2.2 mm. The
root bending moment is 1.46 N·m, the largest stress 6.8 MPa, and two rows of screws 16 mm apart carry 91 N per row.

The formula leaves out three things that matter. First, the motor is not a point. Its centre sits above the arm, so
sideways motion also twists the arm. With that centre assumed 15 mm up, and the arm's twisting included, the sideways
mode falls from 121 to about 104 Hz, the vertical one only to 63 Hz, and two more modes appear near 300 and 400 Hz, in
which the motor rocks on the end of the arm. The shaft rate crosses those between half and full throttle, so the
lowest mode isn't the only one to check.

Second, a drone in the air has no clamp holding it. When all four arms move up together, a 480 g body moves down, which
raises that mode by about 16%, so a bench test and a flight log will differ. Third, the strands of the top and bottom
skins usually run diagonally unless the slicer is told otherwise, which lowers the modulus.

The strength margin is large, about 7 along the strands, 4 if the arm were printed upright so that the stress crossed
the layers, and 3 across strands. The frequency is the concern. The rotor passes 66 to 78 Hz at 3,900 to 4,700 rpm,
near idle, and the sideways mode near 6,200 to 7,300 rpm, which it may reach in a descent. An imbalance at grade G6.3,
the grade that [UAV propellers are typically balanced
to](https://www.tytorobotics.com/blogs/articles/drone-propeller-balancing-standards), on 25 g of rotating parts gives
only 0.1 N at the 104 Hz sideways resonance, if the balance was graded at that speed. With the damping ratio of 0.016
it would still shake the motor at about 75 m/s² if the rotor stayed there. Graded at full speed instead, the force is
about a fifth of that. A 5 mm thick, 12 mm wide carbon plate arm of the same length, with an in-plane modulus of
[about 45 GPa](https://media.easycomposites.co.uk/datasheets/EC-TDS-High-Strength-Carbon-Sheet.pdf) used for bending,
comes out at 118 Hz vertically and 283 Hz sideways by the same formula, either side of the 173 Hz hover rate. But a
flat plate twists easily. With the motor's height included, and a shear modulus assumed between 3 and 5 GPa, a
twisting mode appears at about 125 to 170 Hz, close to hover. A model with bending alone would have approved that arm.

The table shows how far the 66 Hz of the simple formula moves as each input runs over a plausible range, with the
others fixed.

| Input | Range assumed | Frequency | Can it be known beforehand? |
|---|---|---|---|
| Walls and infill ignored, arm taken as solid | shell or solid | 66 to 73 Hz (+12%) | Yes, from the slicer's toolpath |
| Clamp stiffness | 100 to 600 N·m/rad | 58 to 73 Hz (−12 to +12%) | Poorly; needs a test |
| PETG modulus along the arm | 1.5 to 3.0 GPa | 56 to 72 Hz (−15 to +9%) | Partly; needs a tapped coupon |
| Effective free length | 95 to 85 mm | 61 to 71 Hz (−7 to +8%) | Partly; depends where the clamp grips |
| Tip mass | 44 to 36 g | 63 to 69 Hz (−4 to +5%) | Yes, weigh it |
| Printed height | 9.8 to 10.2 mm | 64 to 67 Hz (±2%) | Yes, measure it |

If the last five vary together and at random, 90% of results fall between 56 and 80 Hz. The clamp and the modulus
dominate, about equally. Treating the print as solid is nearly as large an error, but an avoidable one, which is the
practical value of having the user's slicer. One tap test on the drone can't separate modulus from clamp, since a
softer clamp and a softer plastic both lower the frequency. Tapping the arm by itself, unclamped, gives the modulus to
use for vibration. Hanging a weight from it gives the slower one, for deflection under thrust (see
[calibration.md](calibration.md)).

On a 10-inch drone the joint takes over. Take a 16 mm carbon tube with a 14 mm bore, 180 mm free and carrying 100 g,
with an assumed modulus of 70 GPa because [the tube's listing gives no
stiffness](https://www.easycomposites.eu/16mm-woven-finish-carbon-fibre-tube). It rings at 108 Hz in a rigid clamp, 95
Hz with a clamp of 5,000 N·m/rad, 76 Hz at 1,500 and 54 Hz at 500. The rotor's hover rate is about 90 Hz, so whether
this drone has a problem depends on a number that no drawing contains.

## Propellers

### Predicting thrust

Blade element momentum theory (BEMT) cuts the blade into strips, looks up lift and drag for each strip's
cross-section, and balances the result against the momentum given to the air. It runs in milliseconds. BEMT is weakest
in its lift and drag tables. Small rotors work at low Reynolds number, the ratio of inertial to viscous effects in the
flow, and [below about 100,000 performance degrades and tables become
uncertain](https://iris.polito.it/retrieve/handle/11583/2970268/599554), particularly in hover. One university study
found errors of [about 18% in thrust and torque coefficients, cut to about 6% with
corrections](https://eprints.soton.ac.uk/504561), for a 10-inch propeller moving forward at cruise-like conditions. We
found no comparable figure for hover. A comparison with CFD (computational fluid dynamics, which solves for the air on
a grid) found BEMT [acceptable where the flow stays mostly attached and the blades are
slender](https://saemobilus.sae.org/content/2013-01-2270).

For drones on the market, measured data beat both. The [UIUC propeller
database](https://m-selig.ae.illinois.edu/props/propDB.html) holds wind-tunnel and static results for about 200
off-the-shelf propellers in its first two volumes. [Volume
2](https://m-selig.ae.illinois.edu/props/volume-2/propDB-volume-2.html) includes four 3D-printed designs made in [5-
and 9-inch sizes](https://m-selig.web.engr.illinois.edu/pubs/DetersAnandaSelig-2014-AIAA-2014-2151.pdf). Those four
are the natural test for a geometry-to-thrust chain, because shape and performance are both known. CFD is worth its
cost for interactions that BEMT leaves out, such as a rotor close to an arm.

### Are printed propellers safe?

No prediction of that speed can be trusted, and a first system shouldn't claim to give one. A spinning blade pulls on
its own root. For a blade of uniform section the stress is ½ρV², where ρ is density and V the tip speed, whatever the
diameter. One maker's limits for its moulded propellers are [105,000 rpm divided by the diameter in inches for
multirotor types and 150,000 for thin electric types](https://www.apcprop.com/technical-information/rpm-limits), or tip
speeds of 140 and 200 m/s. For PETG those give 12 and 25 MPa from rotation alone, before thrust and vibration (our
estimate; a tapered blade has less, a sharp root corner more). The upper figure is close to the 30 MPa quoted across
layers and above the 22 MPa measured across strands. A blade printed standing on its hub puts that stress across the
layers, and one printed flat keeps it along them but has a stepped, rough surface.

Test results are few and mixed. A printed PLA toroidal propeller [came apart between its layers at 21,000
rpm](https://engrxiv.org/preprint/view/6524), at only 239 g of thrust. A 2026 study of a 9.4-inch PETG propeller
screened designs with BEMT and direction-dependent finite elements against [a 40 MPa stress limit and a tip deflection
of 3% of
radius](https://www.frontiersin.org/journals/mechanical-engineering/articles/10.3389/fmech.2026.1948017/full); that is
about the right fidelity, although 40 MPa would be unsafe across layers. Printed propellers can be simulated for
thrust and compared with each other for stress, but release for flight needs a spin test behind a shield, above the
highest operating speed.

Bending under load changes blade angle and therefore thrust. A recent test of a small commercial propeller in hover at
3,000 to 5,000 rpm found [bending up to about 2% of the local radius and less than 1° of
twist](https://arxiv.org/pdf/2611.07862), so a rigid blade is a fair first assumption for a stiff propeller.

## Fixed wings

A wing raises questions that a multirotor doesn't, because the air's force depends on how the wing has deformed. In
divergence, lift twists the wing nose-up, which increases the lift, until above some airspeed the structure can't
hold. In flutter, bending and twisting feed each other and draw energy from the flow. Control surfaces can join in, or
lose their effect when the wing twists against them. All three depend on torsional stiffness, which is where foamed
and thin-walled prints are weak.

Small aircraft are not exempt. A 3 m, 6.7 kg research flying wing was [lost to flutter slightly above 30
m/s](https://dept.aem.umn.edu/~AeroServoElastic/Papers/2016/TheisEtAl_16AIAA_RobustControlDesignForActiveFlutterSuppression.pdf).
The group's method suits this problem well: a beam model of the structure, [corrected with a ground vibration
test](https://dept.aem.umn.edu/~AeroServoElastic/Papers/2015/GuptaEtAl_15AIAA_UpdatingAFiniteElementBasedStructuralModelOfSmallFlexAC.pdf),
and an aerodynamic model that represents the wing as a sheet of vortices (a vortex lattice, or its unsteady relative,
the doublet lattice) in place of the full flow. The open-source code SHARPy combines [such beams with an unsteady
vortex lattice](https://spiral.imperial.ac.uk/entities/publication/1892f3d6-d391-45fc-b290-ed3acf68185c) and has been
compared with the Pazy wing, a wind-tunnel benchmark. A related panel method placed both of that wing's flutter
regions [within the experimental
range](https://repository.tudelft.nl/record/uuid:982fbd7c-8331-4be2-a543-57e2f210136a). For printed material, a model
with two degrees of freedom gave [a flutter speed of 11.7 m/s for thin tapered PLA
plates](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC11901434/), and five of them fluttered in a wind tunnel at 10.5
to 12.5 m/s.

Lightweight foaming PLA (LW-PLA) contains an agent that expands in the nozzle. By changing temperature, feed rate and
infill, one study obtained [densities from 0.24 to 1.17 g/cm³ and moduli from 0.24 to 3.7
GPa](https://real.mtak.hu/217569/1/EPL-0012184_article.pdf) from one filament. A single stiffness for "LW-PLA"
therefore means little: it must be tied to the slicer profile, and weighing the part is the first check. Since the
foam is so soft, a carbon spar usually carries bending and the printed skin carries twist. A sensible model has beam
elements for the spar and shells for the skin.

The first version can stop at static bending and twist, natural frequencies, and a divergence speed from strip theory.
A flutter speed is worth adding after a ground vibration test can be read in, since without one it would be more
precise than true. For VTOL aircraft, wing modes have to be checked against the lift rotors as well.

## Heat

Printed plastics lose stiffness at temperatures that drones reach. The usual datasheet figure is the heat deflection
temperature (HDT), at which a loaded bar sags by a set amount. At 0.45 MPa it is [55 °C for one
PLA](https://cdn.shopify.com/s/files/1/1745/6181/files/PRUSA_PLA_TechSheet_ENG.pdf), [74 °C for a flame-retardant
PETG](https://cdn.shopify.com/s/files/1/1745/6181/files/prusament-petg-v0-technical-data-sheet.pdf) and [92 °C for one
ASA](https://cdn.shopify.com/s/files/1/0919/6571/8867/files/purefil_ASA_Material_data_sheet.pdf). HDT ranks materials
but isn't a design limit, since creep begins well below it.

The 5-inch motor in the bench table reached [89 °C on its surface, in 25 °C
air](https://store.tmotor.com/goods-1106-V2306+V20.html), after a minute at full throttle. Its mounting face is cooler
and in the propeller's airflow, but PLA under such a motor is a poor choice without a spacer, and ASA has little
margin. Lithium batteries, with a [60 °C operating
limit](https://cese.ewi.tudelft.nl/embedded-systems-lab/resources/lipo-usage.html), usually suffer before the plastic
around them does.

Sun matters even without motors. European glider practice tests primary structure [at 54
°C](https://www.aviation.govt.nz/assets/aircraft/composite-seminar/caa-glider-lessons.pdf), and that temperature is
associated with [white
surfaces](https://ts.journals.publicknowledgeproject.org/index.php/ts/article/download/205/190/770). Dark surfaces get
hotter, so a dark PLA airframe left in the sun can warp before take-off.

A network of a few heat capacities and resistances per part is adequate, because the largest unknowns are motor losses
and cooling by the propeller's flow. [Measured cooling correlations for small drone
motors](https://doi.org/10.3390/aerospace11050401) have been published. The useful output is a temperature for each
part, passed to the structural model as a reduced modulus and strength. A thermocouple under the motor during a hover
checks it.

## Collision studies as an example of validated impact simulation

The FAA's ASSURE university programme and EASA both paid for simulations of small drones striking crewed aircraft. For
UberTopo their interest is what it took to make a crash model believable. They use explicit dynamics, a method that
advances in very small time steps and suits contact and breakage.

The ASSURE quadcopter model was made by a [building-block
approach](https://www.fire.tc.faa.gov/2019Conference/files/Crash_Dynamics_I_Injury_Assessment_and_Criteria/GomezUSAAirborneCollision/GomezUASAirborneCollisionAbs.pdf),
which means validating materials and components before the whole drone. [Tests at Montana State
University](https://scholarworks.montana.edu/handle/1/17672) launched quadcopters at aircraft parts to supply
validation data. Even so, the programme's [2021
report](https://www.assureuas.org/wp-content/uploads/2021/12/ASSURE_2021-Annual-Report_Web-Version.pdf) says that the
component models needed more validation before use at the higher speeds of engine ingestion. The clearest published
measure of accuracy that we found is a 2025 paper that fired DJI Phantom 3 quadcopters at aluminium plates at 70 and
130 m/s. Its models predicted [peak load within 20% and central deflection within
10%](https://publications.polymtl.ca/63288/). EASA's three-year project cost [about €1.8
million](https://www.easa.europa.eu/en/research-projects/vulnerability-manned-aircraft-drone-strikes).

So 20% on peak force is what specialists reached for one injection-moulded product after testing its components one by
one. A printed drone adds layers, unknown bonding and strain-rate effects. A first system should use energy balances
and comparisons between designs. If crash simulation is wanted later, it should be exported to an existing explicit
code ([solvers-and-integration.md](solvers-and-integration.md)), and the first validation should be dropping a single
arm.

## Sound, as an input to acoustic detection

UberTopo's detection work needs a source model, and
[acoustic-drone-localization.md](../simulation-requirements/acoustic-drone-localization.md) describes how that source
is used. What matters here is which parts of the signature follow from geometry and speed.

The frequencies of the rotor tones are simple: harmonics of the shaft and blade-pass rates, known as soon as the
speeds are. The steady part of their strength follows from blade loads and shape. For a lone small rotor in hover, a
NASA paper reports good agreement from [an acoustic solver fed by either CFD or blade
elements](https://ntrs.nasa.gov/citations/20180001470). It also shows that an arm close under the rotor can radiate as
much sound as the blades or more, because the blades' wash beats on its surface. Later work found that [raising the
rotors away from the airframe](https://ntrs.nasa.gov/citations/20220006250) lowered noise by nearly 8 dBA in forward
flight. Arm shape and rotor clearance therefore belong in a source model, and a drone's CAD geometry supplies both. A
calculation that uses the rotor alone will understate the higher harmonics. Broadband noise, the hiss from turbulence,
can be estimated with [methods that NASA has compared with wind-tunnel tests of small
rotors](https://ntrs.nasa.gov/citations/20220010078).

A structural model could contribute more narrowly. NASA found that motor noise radiates mostly near [a vibration mode
of the motor's rotating case at about 5,000 Hz, and that mounting the motor increased radiation near another mode at
about 1,200 Hz](https://ntrs.nasa.gov/citations/20180007415). Those modes are predictable from the motor's geometry,
but the electromagnetic force that drives them depends on the winding and the speed controller, which a user rarely
has. Apart from the wash on the arms described above, our judgement is that the vibration of the airframe radiates
little compared with the rotors at blade-pass frequencies, because its panels are small beside the wavelength (0.7 m
at 520 Hz). We found no measurement that separates the two, so this should be tested.

Neither model gives the unsteadiness that shapes the sound of a real drone. The flight controller varies
the four speeds constantly. A modelling study found that [periodic changes in speed add extra tones and random changes
raise the level over a wide
band](https://resolve.cambridge.org/core/product/C85346F3C57EFD2BD9F6B76DFBF492C8/core-reader), even when the changes
are small. Modelling those changes needs a flight and control simulation with wind, or recordings. A sound chain should
therefore join a flight simulation (speeds over time), a rotor model (tones and hiss per rotor) and measured motor
spectra, and be checked against a recording of one motor and propeller on a stand. The same speeds and blade geometry
drive the blade flashes that radar sees ([rf-propagation.md](../simulation-requirements/rf-propagation.md)).

## What the rules ask for

For most small drones, very little that a simulation would answer. The person who asks is the customer, and no regulator is involved.

In the USA, the Part 107 rules for flight over people limit injury and not structural strength. [Category
2](https://www.law.cornell.edu/cfr/text/14/107.120) requires that an impact be no more severe than a rigid object
transferring 11 foot-pounds (15 J), and Category 3 raises that [to 25 foot-pounds (34
J)](https://www.faraim.org/faa/far/cfr/title-14/part-107/section-107.125/title-14-part-107-sec107-125.html). Neither
allows exposed rotating parts that would cut skin.

In the EU, the product rules for class-marked drones ask for [the requisite mechanical strength, with any necessary
safety
factor](https://www.easa.europa.eu/en/document-library/easy-access-rules/online-publications/easy-access-rules-unmanned-aircraft-systems?page=19),
to withstand the stresses of use without breakage or deformation that would interfere with safe flight. For riskier
operations EASA has a [special condition for light unmanned
aircraft](https://www.easa.europa.eu/sites/default/files/dfu/special_condition_sc_light-uas_medium_risk_01.pdf). Its
table of accepted means of compliance points to [EUROCAE ED-325 volume 1 for vibration and buffeting and for strength
and deformation](https://www.easa.europa.eu/en/downloads/142274/en), and marks structural durability as still in work.
The UK has a [route based on functional
tests](https://consultations.caa.co.uk/airworthiness-policy-team/part-21-aircraft-airworthiness-special-conditions/user_uploads/12_uk-means-of-compliance-with-sc-light-uas-medium-risk-01---uas-operated-in-sail-iii-and-below.pdf)
for lower risk levels, so testing, not analysis, is the normal evidence at this size.

One design requirement follows: a report should list its load cases, safety factors, material sources, assumptions and
test comparisons, so that it can support a compliance file even though it can't replace the test.

## What a first system should offer

The order follows how often the answer changes a design, how far it can be trusted, and how cheaply a user can check
it.

| Analysis | Fidelity to start with | Cheap check | Main weakness |
|---|---|---|---|
| Natural frequencies against rotor speeds | Whole airframe; solids or shells for prints, beams for tubes, motors as rigid bodies at their true height, joints as springs | Tap the arm with an accelerometer or phone microphone attached or near | Joint stiffness, modulus |
| Frequency response at the IMU and camera | Same modes, imbalance force at each motor, measured damping | Flight controller's log during a slow throttle sweep | Damping, actual imbalance |
| Thrust, manoeuvre and landing strength | Linear static, layer-direction strength, user-set load factors | Hang weights from the arm, measure deflection, then break one | Layer strength, stress at screw holes |
| Rotor thrust, torque and tones | BEMT with a measured-data override | Thrust stand with speed reading and a microphone | Low-Reynolds data; steady flow only |
| Temperature of printed parts | Lumped thermal network, then reduced modulus | Thermocouple under a motor in hover | Motor losses, airflow |
| Wing bending, twist and divergence | Beam and shell with strip theory or vortex lattice | Sandbags for bending, a weight on an arm for twist | Foamed-plastic stiffness |

The tap test deserves support inside the tool: record a tap, find the peaks, match them to computed shapes, and adjust
joint stiffness and modulus within stated limits. Attached sensors must be light, because [an accelerometer can change
the dynamics of a thin, light part](https://real.mtak.hu/247145/1/Contribution_578_final_1.pdf). In the example, 5 g
would lower the frequency by about 5%. A hanging-weight test adds an independent measurement, and supplies the
stiffness for slow loads.

For UberTopo's kernel this means that parts need material, print profile and mass; joints need to be explicit objects
with a type and a stiffness range; and motors, rotors and batteries need to be recognised as lumped bodies with speeds
and heat output. The same assembly can then give the detection simulations their rotor positions, blade shapes and arm
clearances. That shared use is a stronger reason for UberTopo to have a drone model than any one of the structural
analyses.

## Sources and limits

We opened the papers hosted by arXiv, PubMed Central and NASA's report server: the petrol quadrotor, the propeller
deformation test, the PETG and PLA papers, and the four NASA noise studies. **Everything else comes from abstracts and
extracts returned by web search**, because the hosts were blocked. Check such figures in the original before using
them in code or a safety decision.

* A second search confirmed the 50% throttle row of the motor bench table, the F450 values, the 76 and 84% accuracies,
  the PLA damping ratio, the 1.5 GPa datasheet value and the conditions of the 2025 plate-impact tests, but not its
  20% figure for peak load.
* The following are weaker. The PETG strength of 30 MPa across layers is quoted second-hand from an older datasheet,
  and the 2.33 GPa, 50 and 22 MPa are one group's earlier results, repeated in the paper we opened. No fast,
  small-strain modulus for printed PETG turned up, so the 3.0 GPa in the table is an allowance based on PLA. The motor
  figures come from a manufacturer's own bench.
* Besides the gaps named in the text, we looked for and didn't find the stiffness of printed tube clamps, burst speeds
  of printed propellers, and the text of the EASA special condition's structural paragraphs.
* The worked example uses beam formulas, an assumed motor height and assumed clamp stiffnesses. It shows which inputs
  matter and isn't design data.
