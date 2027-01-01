# Calibrating simulations of CAD assemblies with printed parts

Calibration is feasible for ordinary users if the system does most of the work. It should generate the test coupons,
slice them with the user's own profile, say what to weigh and what to tap, and do the fitting. Stiffness is the easier
half. By our calculation, nine small beams, a scale, calipers and a phone microphone should give five of the six
stiffness constants of a solidly printed material to within about 5%, for small and fast movements. Slow loads need a
bending test as well, because plastic is softer under them, in one PLA study by 30 to 40%. Strength is harder to
calibrate than stiffness, and the strength between layers is hardest. Strength scatters, it can depend on how hot the
previous layer still was, and tapping or weighing a part doesn't reveal it. A strength figure therefore needs broken
specimens and a statistical margin.

Four conclusions follow.

- **A calibration belongs to a combination of filament, printer, nozzle, toolpath and moisture, not to "PLA".** The
  toolpath is the part we can check, because we have the slicer. The system should compare the toolpath of the coupon
  with that of the real part and say when they differ too much.
- **Known structure must be modelled, not fitted.** Walls, infill, voids and bead directions come from the slicer.
  Smeared into one fitted modulus, they can match the coupon perfectly and miss the next part by a factor of 1.9, as
  an example below shows.
- **Parts must be calibrated before joints.** In an assembly test, a small error in a part's stiffness turns up as a
  large error in the joint's.
- **Every calibration needs a test it was not fitted to.** A system that skips such a test can claim to have tuned the
  model. The system cannot claim that the model predicts.

## Four activities that are often confused

*Verification* asks whether the equations are solved correctly: is the code right, is the mesh fine enough?
*Calibration* adjusts parameters so that the model agrees better with measurements. NASA's modelling standard notes
that it is [also called
tuning](https://standards.nasa.gov/sites/default/files/standards/NASA/B/1/NASA-STD-7009B-Final-3-5-2024.pdf).
*Validation* measures how far the model's predictions are from reality for the intended use. *Uncertainty
quantification* puts a range on the result, given what is not known about inputs, parameters, numerics and the model
itself.

[Verification comes first, then calibration if it is used, then
validation](https://link.springer.com/article/10.1186/2193-9772-1-2). If a coarse mesh makes a part 10% too stiff and
we calibrate anyway, the modulus absorbs the error and is wrong on every other mesh. NAFEMS, the
engineering-simulation association, treats [calibration as improving the model, and validation as assessing it with
data not used for
calibration](https://www.nafems.org/blog/posts/model-calibration-and-model-validation-whats-the-difference/).

The standards would change our design in four places.

- **ASME V&V 10** (solid mechanics) supplies the vocabulary. For us it means that a fitting run and a validation run
  are different kinds of record.
- **ASME V&V 20** (fluids and heat transfer) supplies a usable comparison. The [error is simulation minus
  experiment](https://www.osti.gov/servlets/purl/1368927), and it is reported with a validation uncertainty that
  combines [numerical, input and measurement uncertainty](https://nvlpubs.nist.gov/nistpubs/ir/2020/NIST.IR.8298.pdf).
  Suppose the prediction is 8% low and these uncertainties are 1%, 8% and 3%. Combined as independent errors they give
  8.6%, so the test can't tell the model from a perfect one. That is weak evidence for the model, not proof.
- **ASME V&V 40** (medical devices) ties the evidence required to [how much the decision leans on the model and how
  bad a wrong decision would be](https://www.fda.gov/media/154985/download). So the system should ask what the answer
  is for.
- **NASA-STD-7009** defines *limits of operation*, the boundary within which a model's results are acceptable, and
  scores the pedigree of its inputs. Both ideas can become stored fields.

## What belongs to which level

A printed part's behaviour comes from several nested sources, and each has its own reasons to change. The parameters
are the ones listed at the end of [fdm-parts.md](fdm-parts.md). Directions 1, 2 and 3 run along the bead, across it
within the layer, and through the layers. The list has stiffnesses E₁, E₂ and E₃, shear stiffnesses G₁₂, G₁₃ and G₂₃,
and tensile strengths X, Y and Z in the same three directions. It adds the dependence of Z on layer time and
temperature, density and void fraction, and creep.

| Level | What to calibrate there | What carries over | What makes it stale |
|---|---|---|---|
| Filament type and brand | Prior ranges for modulus and strength; shape of the temperature and creep laws | Ratios and trends, as starting guesses | New brand, colour or filler |
| Spool | Solid density, a scale factor on stiffness and strength | Across parts printed from that spool | New spool, moisture, age |
| Printer and nozzle | Real extrusion width and flow, real temperatures and layer times | Geometry and flow corrections, across similar filaments | New nozzle or diameter, worn nozzle, firmware, fan or enclosure change |
| Slicer profile | Void fraction, bonding between beads and layers | Only within a range of bead shape, temperature, fan and layer time | Any change that moves the toolpath outside that range |
| Orientation | Nothing | The bead-level constants are simply rotated | Not applicable |
| Part | Nothing, ideally; use it for validation | Not applicable | Changed geometry or slicing |
| Joint | Stiffness, slip load, damping, preload loss | Same hardware, torque, hole and clamped material | Reassembly, relaxation, wear |
| Assembly | Overall damping; checks of the rest | Little | Any of the above |

If the constants describe a small volume of parallel beads, printing a part on its side needs no new constant, because
the toolpath says which way the beads now point. If the same beads seem to need different constants in another
orientation, either the physics is incomplete or turning the part has changed its layer time.

The spool deserves its own level because brands differ more than users expect. One comparison found [tensile strengths
from about 19 to 37 MPa across five PLA filaments, though only about 13% spread among the four conventional
ones](https://www.mdpi.com/2073-4360/18/7/855/htm).

Printers matter too. NIST printed one test part three times on each of seven consumer printers and found [individual
printers fairly consistent but large differences between
them](https://utw10945.utweb.utexas.edu/sites/default/files/2015/2015-120-Moylan.pdf). That was geometry, not
strength. A PETG study of two printers found a [significant effect of the printer on tensile strength, but no
significant interaction between printer and layer orientation](https://doi.org/10.3390/jmmp10020064). If that holds
more widely, a new printer mostly needs a scale factor, not a full set of tests.

### Noticing that a calibration is stale

Hashing the slicer settings is the obvious method, but a hash solves only half of the problem. OrcaSlicer and
PrusaSlicer can [write their full settings into the
G-code](https://github.com/OrcaSlicer/OrcaSlicer/wiki/printer_basic_information_advanced), and a header line gives the
slicer's name and version. However, a hash of everything changes when a profile is renamed, and stays the same when a
new slicer version generates different paths from identical settings.

We would keep three records instead. The first is a hash of the settings that affect the material: nozzle diameter,
layer height, line widths, flow ratio, temperatures, fan, speeds and accelerations, minimum layer time, wall count,
and infill pattern and density. A change prompts a check, not an automatic rejection. The second is a *toolpath
fingerprint* computed from the G-code: the distributions of bead width and height, bead direction, layer time, nozzle
temperature and fan speed, weighted by extruded volume. This one decides whether a calibration still applies, because
it describes what the printer was told to do. The third is the slicer version. When it changes, the system re-slices
the same coupon and compares fingerprints, and nothing needs printing unless they differ.

None of this sees moisture, a worn nozzle or a clogged fan, so each new spool also needs a physical check. One beam,
weighed and tapped, reveals a change in flow or stiffness. It would probably miss weak layer bonding, so a second,
upright bar should be broken with weights. Moisture matters most for nylon, whose [yield and ultimate strength fall
with filament moisture](https://www.mdpi.com/2227-7080/13/8/376), so the system should record how the filament was
dried and stored.

## Coupons must be printed like the part

A coupon is useful only if its material is the same as the part's. Layer time is the clearest case. The bond between
layers forms in about a second: NIST measured the weld region in ABS [cooling at about 100 °C per second and staying
above the glass transition for roughly one second](https://pmc.ncbi.nlm.nih.gov/articles/PMC5695713/). How warm the
lower layer is when the next one arrives depends on how long the layer took. How much that matters depends on the
polymer and the printer. In a careful PLA study, [an eightfold change in layer time made no difference, and the bond
was as strong as the bulk](https://pmc.ncbi.nlm.nih.gov/articles/PMC10280202/). Another found that the interval
between layers [strongly affected strength in upright PLA bars but hardly affected
stiffness](https://link.springer.com/article/10.1007/s00170-024-14111-8). The trend must therefore be measured and not
assumed.

Now take an upright bar with a 15 × 4 mm section. At a 0.45 mm bead width and 100 mm/s, a layer takes about 1.3
seconds before any minimum layer time applies (our arithmetic). A layer of the real part may take a minute. The bar
would be printed hotter, and its strength could be too optimistic for the part. The system writes the job, so it can
print several bars at once, add a sacrificial tower, or change the speed, until the coupon's layer times match the
part's. A set at three layer times that bracket the part's range then gives the trend.

Coupons for the bead constants should have solid parallel lines in one direction and as few walls as the slicer
allows, because walls add beads in another direction. How the coupon is made matters as well. One study got [about 31
MPa from directly printed tensile bars, but 23 to 28 MPa from bars cut from a printed
sheet](https://link.springer.com/article/10.1007/s00170-024-13572-1), so the two kinds should never be mixed.

Coupons should go through the user's own slicer and profile, with any override, such as the infill angle, recorded.

## Three tiers of effort

### No measurements

The system starts from published values and wide ranges. For common unfilled filaments we would assume ±30% on
stiffness within the layer, and a factor of two to three between the lowest and highest plausible strength between
layers. That is a factor of about 1.4 to 1.7 either way from the middle. For PETG the centre for stiffness would be
about 1.8 GPa, between datasheet and laboratory values. Published strengths between layers for solid PLA run [from 12
to 36 MPa](https://github.com/nickalma/laminax/blob/main/materials/pla.json), and for ABS on small printers [from 6.6
to 18 MPa](https://www.osti.gov/servlets/purl/1808415).

Filled and high-temperature grades need wider ranges. In the same source, the strength lost through the layers ranges
from 34% for one carbon-filled PLA to 88% for a carbon-filled ABS, a factor of more than five in what remains. For
carbon-filled PEEK, a hot print chamber raised strength between layers [from 7 to 36
MPa](https://www.sciencedirect.com/science/article/abs/pii/S1359835X21002542). Such ranges are enough to compare two
designs in the same material, but not to state a safety factor. Weighing the finished part costs nothing and already
helps: a part lighter than the slicer intended was under-extruded.

### A scale, calipers, weights and a phone

This is the tier we would design for. The system prints three beams, about 120 × 15 × 4 mm and 9 g each: one flat with
beads along its length, one flat with beads across it, and one standing upright. Three copies of each make nine.

The user weighs and measures each beam, rests it on two soft supports at the points that barely move in its first
bending mode (22% in from each end), taps it, and records the sound. The pitch gives stiffness. This is the *impulse
excitation technique*, covered by ASTM E1876. [The standard's formulas assume a homogeneous, isotropic material, and
it warns that anisotropy can put the modulus up to 20% too low](https://store.astm.org/e1876-22.html), so we would fit
an orthotropic beam model instead. It has been applied to [printed nylon with carbon
fibre](https://pmc.ncbi.nlm.nih.gov/articles/PMC12349369). On uniform metal bars, a phone microphone [mostly agreed
with a professional system to better than 1%](https://pmc.ncbi.nlm.nih.gov/articles/PMC10302485).

Many printers already carry an accelerometer for input shaping, and Klipper can [write its raw data to a
file](https://github.com/Klipper3d/klipper/blob/master/docs/Measuring_Resonances.md). It isn't a good substitute for
the microphone on these beams. By our calculation, 1.5 g of sensor board on the end of a 9 g beam lowers the first
frequency by 16%, which would be read as a 30% loss of modulus. At the [default rate of 3200 samples per
second](https://github.com/Klipper3d/klipper/blob/master/docs/Config_Reference.md) it also sees nothing above 1600 Hz,
and the twist frequency here is near 1800 Hz. It suits heavier things such as a whole assembly, where its mass can be
added to the model.

Static bending is needed as well, because tapping measures the material at very small, fast strains and a loaded
bracket sees slow, large ones. In one comparison, [tapping gave 3.1 to 3.6 GPa for PLA and a tensile test about 2.1
GPa](https://pmc.ncbi.nlm.nih.gov/articles/PMC8746243/), while for ABS the two agreed within about 4%. In the nylon
study they differed by 23%. The system should therefore store both values and use the slow one for steady loads.

A 200 g weight on a 100 mm cantilever of this section deflects it by about 2.7 mm if the modulus is 3 GPa. A phone
photo might resolve 0.1 mm, or 4%, but the clamp's own give is easily larger. Three-point bending avoids the clamp but
deflects only 0.85 mm for 1 kg. Leaving the weight on for an hour, a day and a week gives a first creep curve.

Strength comes from breaking the beams afterwards in three-point bending, using a bucket slowly filled with water. For
the upright beam over a 100 mm span, 25 MPa needs about 4 kg, and 60 MPa along the beads needs about 10 kg. Eye
protection is needed. Five specimens per direction is a sensible minimum, plus five upright bars at each of two
further layer times. Bending usually gives higher values than tension, because less material sees the peak stress, so
the result must be stored as bending strength.

Density gives the void fraction only roughly. If the solid filament's density is known to 1%, a true 5% can only be
placed between about 4% and 6%, and the ridged surface makes calipers overestimate volume.

### A testing machine

A laboratory adds controlled loading and direct strain measurement. ASTM D638 and ISO 527 (tension) and ASTM D790
(bending) are the usual starting points, but D638 and ISO 527 [don't define how to produce printed
specimens](https://iris.unimore.it/retrieve/fe0ada3f-a8f4-4a20-a9f0-93379e69fe99/1-s2.0-S0142941822003804-main.pdf).
[ASTM F3489](https://store.astm.org/f3489-23.html) guides their use on material-extrusion parts. For the energy needed
to split layers apart, researchers adapt ASTM D5528, a test for fibre composites, sometimes [without being able to
keep its recommended proportions](https://www.osti.gov/pages/servlets/purl/2582984).

*Digital image correlation* (DIC) tracks a speckle pattern with cameras to give strain over a whole surface. It
provides the Poisson's ratios that the beams can't, and one specimen can yield several constants when a finite element
model is fitted to the full field. It has been [combined with finite element fitting on printed
PETG](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC11901100/).

The accuracies below are our estimates for the *average* behaviour of one spool on one printer. They draw on the
calculation in the next section, and they exclude the scatter between individual parts.

| Tier | What it identifies | Specimens | Stiffness | Strength between layers |
|---|---|---|---|---|
| None | Nothing | 0, or weigh the part | ±30%, unfilled filaments | Factor of 2 to 3, lowest to highest |
| Home | E₁, E₂, E₃, G₁₂, G₁₃, bending strengths in directions 1 to 3, layer-time trend, early creep | 9 beams for stiffness, then about 15 more for strength | ±5% for fast, small strains; about ±10% for slow loads, by bending | ±15% to 20% |
| Laboratory | The above, plus Poisson's ratios, X, Y, Z in tension, shear strengths, interlayer toughness, creep at temperature | 5 or more per direction and condition; 18 or more for allowables | ±2% to 3% | ±5% to 10% |

## What the beams can and can't tell us

A tapped beam's first bending frequency *f* gives its Young's modulus as E = 0.946 *m f*² *L*³ / (*b t*³), for mass
*m*, length *L*, width *b* and thickness *t* (derived here from the equation of a slender free beam). Each input's
percentage error is multiplied by its exponent. An error of 0.05 mm in a 4 mm thickness is 1.25%, and becomes 3.75% in
E. Mass counts once and frequency twice, and a phone recording should give frequency to better than 1%. Thickness is
what limits accuracy, so thick coupons are better than thin ones. In strength tests by bending, thickness is squared.
It helps to tap the beam again on its narrow edge, so that it bends in the direction of its width. The 15 mm dimension
is now the one that is cubed, and a 0.05 mm error in each dimension costs 1% through the width and 1.25% through the
thickness.

We checked what the three orientations identify with a small numpy calculation on synthetic data. It models each beam
as uniform and orthotropic, with bending in both directions (including shear deformation) and twist. The assumed truth
was 3.0, 2.6 and 2.3 GPa for E₁, E₂ and E₃, and 1.0, 0.95 and 0.85 GPa for G₁₂, G₁₃ and G₂₃. Assumed measurement
errors, one standard deviation each, were 0.3% in frequency, 0.03 mm in width and thickness, 0.1 mm in length and 0.01
g in mass. Prior knowledge was ±30% on every constant.

| Measurements | E₁, E₂, E₃ | G₁₂ | G₁₃ | G₂₃ |
|---|---|---|---|---|
| All three beams, all three frequencies | 1.1%, 1.1%, 1.1% | 1.1% | 1.9% | 13% |
| All three beams, flatwise bending only | 2.3%, 2.3%, 2.3% | 30% | 30% | 30% |
| Two flat beams, all frequencies | 1.1%, 1.1%, **30%** | 2.5% | 23% | 22% |
| Three copies of each beam, with 5% scatter between specimens | 2.5%, 2.6%, 3.0% | 2.7% | 4.1% | 23% |

A value of 30% means that the measurement taught us nothing. As a check, we simulated 200 noisy sets of the full
measurements and refitted each by plain least squares. That gave 1.6% to 1.7% for the Young's moduli, and 2.1%, 3.1%
and 25% for the shear moduli, so the pattern holds but the best figures depend on weighting the data well.

Printing more flat specimens therefore cannot reveal the stiffness between layers. Bending alone says nothing about
shear, so the twist frequency is needed. G₂₃ stays poorly known, because a beam's twist is governed mostly by shear in
its wide face; an 8 mm thick beam reduced its error from 13% to 3.5%. Poisson's ratios hardly affect these
frequencies. Once the measurements are careful, scatter between specimens dominates, so another copy is worth more
than a better instrument.

The calculation is optimistic, because it assumes a uniform beam and ideal supports. Walls, skins and uneven surfaces
break the first assumption, so the real fit should use a finite element model of the sliced beam.

## Fitting the parameters

**Start with weighted least squares with priors.** There are fewer than ten parameters per material, and the response
changes smoothly with them. This is also the simplest form of *Bayesian calibration*, in which a prior belief is
combined with measurements to give a distribution of plausible values instead of one best value.

**Then share information between spools and printers.** In a *hierarchical model*, each spool has its own parameters,
but they are drawn from a population whose centre and spread are also estimated. A new spool starts at the average and
moves away as its own data arrive. Suppose spools of a type vary by 8% and specimens by 5%. With no test, the next
part's stiffness is uncertain by 9.4%. One coupon brings that to 6.6%, and five only to 5.4%, because the specimen
scatter remains (our arithmetic). Ordinary Bayesian updating instead [treats differences between specimens as
measurement noise](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC7412196/), so its ranges shrink towards zero with more
data although the parts still vary. The nearest work we found on printed parts is a [Bayesian update of their elastic
moduli with a finite element model and a random-forest
surrogate](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC12680227/).

**Allow for the model being wrong.** Kennedy and O'Hagan's framework writes a measurement as the model's output, plus
a *discrepancy* that stands for missing physics, plus noise. The difficulty is that discrepancy and parameters can
explain the same data. Brynjarsdóttir and O'Hagan showed that ignoring discrepancy [biases the parameters, and that
adding it helps only with realistic prior knowledge of what is
missing](https://tonyohagan.co.uk/academic/abs/simmach.html).

Printed parts offer a plain example (our arithmetic). A bar has solid skins 0.8 mm thick, with a modulus of 3 GPa,
over infill that behaves like 0.4 GPa. Someone models it as uniform and fits one modulus to a bending test of a 4 mm
bar. The skins carry most of the bending, so the fit gives 2.44 GPa and matches perfectly. The same bar in tension
behaves like 1.44 GPa, so the model is 1.7 times too stiff, and a 12 mm bar in bending like 1.31 GPa, 1.9 times too
stiff. More 4 mm bending tests would never reveal this, but one held-out test at another thickness would. When errors
follow such a pattern, the system should suggest missing physics instead of fitting again.

**Use surrogates where a run is slow.** A *surrogate* is a cheap approximation trained on a few full simulations.
Contact, creep and fracture will need one; linear stiffness hardly will.

**Choose the next test by what it does for the question.** Statisticians call such planning optimal experimental
design. The method has been used, on simulated data, to [choose load paths for calibrating anisotropic
plasticity](https://arxiv.org/pdf/2308.10702). We tried a simple version on the beams, for a part whose deflection
depends mostly on E₁ (weight 0.6) and E₃ (0.3). With ±25% priors, the prediction was uncertain by 17%. Tapping the
beam with beads along it edgewise brought this uncertainty to 8%, tapping the upright beam edgewise brought it to 3.4%,
and three further tests only to 2.3%. The system could use the method to advise which beam to print next.

## Strength needs its own statistics

A stiffness is an average over the whole part, but a break starts at the worst spot. The mean strength of five coupons
is therefore not a safe design value.

The first correction needed is for *few specimens*. Aerospace uses *allowables*: a B-basis value is one that [at least
90% of the population exceeds, with 95% confidence; for A-basis it is
99%](https://ntrs.nasa.gov/api/citations/20070031963/downloads/20070031963.pdf). For normally distributed strengths,
a B-basis value lies several standard deviations below the mean. We computed the number of standard deviations by
simulation: 6.2 for three specimens, 3.4 for five, 2.4 for ten and 2.0 for eighteen. If strength scatters by 10%, five
specimens justify only 66% of their mean and three justify 38%. Formal requirements are stricter, because they must also
capture variation between batches. The composites handbook MIL-HDBK-17 asks for at least five batches and 55 specimens
for A-basis, even under its reduced sampling (same source). Five coupons from one spool are one batch, so the system
should call its result a "lower estimate for this spool" and never an allowable.

The second is for *size*. A larger stressed volume is likelier to contain a bad spot. The Weibull distribution
describes this with one number, the modulus *m*: high means consistent. With 100 times the volume, strength falls to
63% for *m* = 10 and 86% for *m* = 30. One study of printed ABS found [moduli between 26 and 69, depending on
orientation](https://www.emerald.com/rpj/article/23/2/320/455366/Effect-of-build-orientation-on-the-mechanical), while
another reports [scatter as high as in technical ceramics](https://www.nature.com/articles/s41598-018-33863-4). For
layer bonds, interface area or the number of layers may be a better measure than volume. Until there is data, coupons
and critical regions should have similar size, and the size correction should be shown as an assumption.

## Joints and assemblies

Joints are the least repeatable part of an assembly. In tests of a [bolted plate taken apart and
reassembled](https://arxiv.org/abs/2403.07438), frequency repeated within 2% while damping scattered more, which the
authors call typical of jointed structures. Surfaces touch at different spots, bolts tightened in another order clamp
differently, and [torque predicts bolt tension poorly because friction
varies](https://s3vi.ndc.nasa.gov/ssri-kb/static/resources/GSFC_8929_TN1475-1.pdf). In plastic the preload also
relaxes over time. Calibrating a joint therefore means taking it apart and reassembling it several times, not
measuring it once very carefully.

It also means isolating the joint. Treat a part and a joint as two springs in series, where the assembly's frequency
depends on their combined stiffness. If the joint is ten times as stiff as the part, a 1% error in frequency becomes a
22% error in joint stiffness, and a 5% error in the part's stiffness becomes 50% (our arithmetic). If the two are
equally stiff, the figures are 4% and 5%. So calibrate the material on beams. Validate each part alone, hung on soft
cords. Then test a small joint coupon, two short bars with the real bolt, insert or adhesive, designed so that the
joint is the softest thing in it. Only then test the assembly. If its frequency doesn't respond to the joint's
stiffness, the joint can't be calibrated from it.

What to measure depends on the joint. For bolts the system should measure stiffness and damping at two or three
vibration levels, because slip makes both depend on amplitude. For heat-set inserts the quantities are pull-out and
twist-out strength, and preload after days. An adhesive joint needs a measurement of shear stiffness at the real bond
thickness.

In a *modal test* the structure is tapped at many points to find its natural frequencies, damping and mode shapes. The
*modal assurance criterion* (MAC) then compares a measured shape with a computed one, giving 1 for identical shapes
and 0 for unrelated ones. It keeps the fit from matching the right frequency to the wrong mode. It [ignores frequency,
and can be high simply because too few points were
measured](https://community.sw.siemens.com/articles/en_US/Knowledge/modal-assurance-criterion-mac), so both checks are
needed. How assemblies are modelled is covered in [assembly-fem.md](assembly-fem.md).

## Heat and fluids

Thermal models are mostly limited by boundaries, not by materials. The uncertain numbers are the heat lost to air and
the contact resistance between parts. A useful home test is to warm a part with a resistor of known power, log a few
thermocouples until the temperature is steady, then switch off and log the cooling. Steady state fixes the total heat
loss, and the cooling rate then fixes the heat capacity. The printing process needs a separate calibration, since it
sets the layer temperature that governs bonding. We found none published for desktop polymer printers.

In fluid models the danger is tuning a turbulence constant until one quantity matches at one speed. We would calibrate
only inputs that can be measured apart, such as viscosity against shear rate, and use the flow experiment itself for
validation. [material-point-method.md](material-point-method.md) covers viscous fluids.

## What the user should see

Every result should appear as a range, with the largest cause named: "deflection 2.1 to 2.6 mm; most of the range is
the stiffness between layers, which hasn't been measured".

The system also needs a domain in which it has evidence, described by quantities and not part names: bead shape, layer
time, temperature, humidity, stress direction, stress level as a fraction of strength, load duration, wall thickness
and joint type. Inside the domain it answers. Slightly outside, it widens the range and says why. Far outside, it
should decline to give a number and say which test would allow one. An example is a load held for a year when creep
was measured for a week. The system should decline individual results and keep using the model for the rest.

A stored record should let anyone retrace a result: raw measurements (including the sound file), G-code and
fingerprint, slicer version, filament and drying history, instruments, fitted distribution, model and mesh version,
and validation comparisons. Results should point at the exact calibration version they used, so that the system can
list what depends on one that is replaced. Held-out data should be marked before fitting, because choosing afterwards
which test was "the validation" defeats its purpose.

## How aerospace does it

Aircraft structures follow the *building-block approach*: tests and analysis at [coupon, element, detail and
subcomponent level](https://www.faa.gov/documentLibrary/media/Advisory_Circular/AC_20-107B_with_change_1.pdf), with
fewer and more complex specimens at each step. Each level calibrates what is new to it and tests predictions made from
the level below. The approach relies on a material and process held to a specification, which our users seldom have.

Launch and spacecraft structures must also show that their dynamic model matches a modal test.
[NASA-STD-5002](https://standards.nasa.gov/standard/NASA/NASA-STD-5002) requires frequencies of the significant modes
to agree within 5% after correlation. It also requires a cross-orthogonality of at least 0.9 between matching modes
and below 0.1 between others; this is a comparison like MAC, but weighted by mass. Revision B, of March 2026, keeps
these numbers. European practice, in a transcribed copy of an [ECSS handbook
table](https://www.scribd.com/document/228347181/Ecss-e-Hb-32-26a-19february2013), asks for MAC above 0.9 and
frequencies within 3% for the main bending modes, and 0.85 and 5% for other modes that carry over 10% of the mass.

These are good targets for us, but they are met *after* tuning, so they show a good fit and not proven prediction. An
[Orion test article](https://ntrs.nasa.gov/citations/20190001819) shows the problem. Its main parts had been matched
to their own tests, yet the assembled model's lowest five frequencies were at first 34 to 62% off. After tuning most
were within about 7%, but the model still divided the load wrongly between parallel paths. Tests should therefore
measure strain or load as well.

For a printed drone arm whose material and joints have been calibrated separately, we would aim for about 10% on the
first frequencies before any tuning of the assembly. The uses themselves are in [drones.md](drones.md) and
[rocket-engines.md](rocket-engines.md). For flight hardware the system should help plan tests, never replace them.

## What we would build first

The first version could be small: a coupon generator that slices through the user's profile; a screen that takes
masses, dimensions and sound recordings; a least-squares fit with priors for the six stiffness constants; the toolpath
fingerprint; and a stored record with one held-out test. That test can be a printed L-shaped bracket with the user's
usual walls and infill, loaded with a weight. It differs from the beams in thickness, bead directions and layer time,
so it would catch the errors described above.

Strength between layers with a layer-time trend should come second, then joints, then creep. Pooling data between
users should wait until the records carry enough process data to be comparable.

## Sources and limits

**Opened and checked:** NASA-STD-5002 (revisions A and B) and NASA-STD-7009B, the NASA slides on allowables, the Orion
report, the plate study, Klipper's documentation, LAMINAX's data file, the OSTI reports, the arXiv paper on choosing
tests, and the papers linked to PMC.

**Everything else is known only from search extracts or abstracts,** including the ASTM and ASME standards, the
vendors' pages, the two-printer PETG study, the PEEK chamber result and the second layer-time study. The ECSS values
are the weakest: we couldn't confirm them in a second source.

The calculations marked as ours were done for this report. They use assumed properties and synthetic data and have not
been compared with an experiment. We have no data to set the thresholds for "slightly" and "far" outside the domain.

We looked for and did not find: spool-to-spool variation within one product; strength scatter for one G-code file on
several identical printers; a hierarchical calibration; a Weibull size study of layer bonds; and long-term preload
data for inserts in printed plastic.
