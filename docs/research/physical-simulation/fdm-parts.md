# Predicting how FDM parts behave, from the slicer's toolpath

The stiffness of a printed part can be predicted from its G-code well enough to be useful. Its strength cannot, unless
the user tests their own filament, printer and profile. The best open comparison we found puts tensile stiffness
within 6% of measurement for 10 of 13 published specimens. With strength data taken from the literature, the same
tool's failure loads came out between [57% and 120% of the measured
ones](https://github.com/nickalma/laminax/blob/main/VALIDATION.md). Stiffness depends mostly on where the plastic is
and which way the beads run, and the G-code says both. Strength also depends on the filament, the printer and small
flaws. Those specimens were flat bars pulled along their layers, the easier case. A part loaded through its layers
relies on the bonds and grooves between them, which the G-code only hints at.

A sensible system would run the user's slicer as a separate program, read its G-code, and record two things on an
ordinary finite element mesh of the CAD part: how much plastic each element contains, and which way it runs. It would
treat infill as a uniform material with calculated average properties, and check the interfaces between layers with a
failure rule of their own. Modelling individual beads is worth its cost for a small detail or for deriving those
averages, not for a whole part. Simulating the print itself helps with warping, but isn't yet a dependable source of
strength values.

## What sets the properties

Three directions matter: 1 along the bead, 2 across the bead within the layer, and 3 through the layers. A material
with different properties along three perpendicular axes is called orthotropic. Its elastic behaviour takes nine
constants: three stiffnesses E, three shear stiffnesses G and three Poisson's ratios.

**Direction.** The stiffness of unfilled plastic depends only mildly on direction, but its strength depends strongly
on direction. The strengths below are in MPa.

| Material and source | Along the bead, or in plane | Across the bead, in plane | Through the layers |
|---|---|---|---|
| PLA, [one study, as used by LAMINAX](https://github.com/nickalma/laminax/blob/main/materials/pla.json) | 46.6 | 35.1 | 30.9 |
| PLA, [two studies](https://www.osti.gov/servlets/purl/1808415) | 55, 56 | | 37, 24 |
| ABS on small printers, [three studies](https://www.osti.gov/servlets/purl/1808415) | 29 to 34 | | 6.6 to 18 |
| PETG, [one study](https://pmc.ncbi.nlm.nih.gov/articles/PMC12349189/) | 50.4 | 22.5 ± 4.6 | |
| Ultem 9085, [one laboratory](https://pmc.ncbi.nlm.nih.gov/articles/PMC11768093/) | 73 to 84 | | 27 ± 5 |
| Ultem 9085, [maker's datasheet](https://www.stratasys.com/-/media/files/material-spec-sheets/MDS_FDM_ULTEM9085_1020a.pdf) | 77 | | 59 |

An Oak Ridge paper calls a loss of [50 to 75% through the layers common](https://www.osti.gov/servlets/purl/1808415).
Six studies of PLA alone range [from 12 to 36 MPa](https://github.com/nickalma/laminax/blob/main/materials/pla.json).
The two Ultem rows show why a datasheet can't replace a test: the laboratory's upright bars broke at less than half
the maker's figure. Stiffness varies less. The PLA study measured 2.70, 2.58 and 2.25 GPa in directions 1, 2 and 3,
the PETG study 2.33 and 2.19 GPa in directions 1 and 2, and the Ultem laboratory 2.6 GPa in plane and 2.1 GPa upright.

PETG shows that naming the material doesn't settle even its stiffness. Against the 2.33 GPa above, the datasheet used
in [drones.md](drones.md) gives 1.5 GPa, and another study's value fell [from 1.51 to 0.89
GPa](https://pmc.ncbi.nlm.nih.gov/articles/PMC11901100/) as its bars got thicker, which suggests that the test method
matters too. Before any test we would assume about 1.8 GPa ± 30%, which covers both 1.5 and 2.33. The strengths quoted
there, 47 to 50 MPa in plane and 30 MPa through the layers, agree with the table for loads along the beads. Across the
beads, the table's PETG held only about 22 MPa.

Short carbon fibres line up with the bead, so they stiffen a part within its layers and do little for the bond between
them. Orientation then matters more. Stratasys Nylon 12CF is quoted at [9.46 GPa in the strong orientation and 3.00
GPa upright](https://rapidmade.com/isotropic-vs-anisotropic-strength-in-3d-printing/), and on large printers 20%
carbon fibre in ABS raised the strength loss through the layers [from 25 to
88%](https://www.osti.gov/servlets/purl/1808415). Continuous-fibre parts are laminated composites and belong in
composite methods, and the slicers below don't describe their fibre paths.

**Walls, skins and infill.** Walls are loops that follow the outline. Skins are the solid top and bottom layers.
Infill is a sparse lattice between them. Walls and skins carry most of the load. In one set of PLA tensile bars,
adding skins to sparse gyroid infill without walls raised strength [from 2.5 to 28
MPa](https://pmc.ncbi.nlm.nih.gov/articles/PMC13861096/), while grid infill between 10 and 60% barely changed the
bar's stiffness. The first skin layer over sparse infill deserves suspicion, because it is laid in air and its beads
aren't pressed together. Ignoring that overestimated the stiffness of one set of thin beams by [about 60% with no
infill](https://github.com/nickalma/laminax/blob/main/VALIDATION.md).

**Bond or groove?** There is a real dispute about why parts are weak through the layers. One view is that the
interface cools before the polymer chains have diffused across it. NIST's tear tests on ABS support this. The bond
toughened as the weld stayed hot for longer, but [never passed 70% of the bulk
value](https://pmc.ncbi.nlm.nih.gov/articles/PMC5684701/). Nozzle temperature mattered much more than print speed. The
other view, from Allum, Gleadall and colleagues, is that in PLA the bond [reaches the strength of the
filament](https://hull-repository.worktribe.com/output/4511720/interlayer-bonding-has-bulk-material-strength-in-extrusion-additive-manufacturing-new-understanding-of-anisotropy),
and that the grooves between beads weaken the part by reducing its load-bearing area and concentrating strain. They
saw [no effect of print speed or layer
time](http://fullcontrolgcode.com/wp-content/uploads/2020/07/Author-version-Interlayer-bonding-has-bulk-material-strength-in-extrusion-additive-manufacturing-New-understanding-of-anisotropy.pdf).

We think both can be right, for different polymers and conditions. A small PLA part on a well-tuned printer may bond
fully, so that geometry sets its strength. Large parts, strong fans and polymers that solidify at high temperature
leave the bond incomplete. A model should let interlayer strength depend on layer time and temperature, keep it flat
until tests show otherwise, and warn when a part goes outside the tested range.

**Voids.** The G-code can't show them. PrusaSlicer models a bead as a rectangle with rounded ends, and spaces
neighbours so that [their volume exactly fills the
layer](https://github.com/prusa3d/PrusaSlicer/blob/version_2.9.8/src/libslic3r/Flow.cpp). A solid region is therefore
full on paper, whereas CT scans of nominally solid bars in four plastics found [4 to 11%
porosity](https://pmc.ncbi.nlm.nih.gov/articles/PMC12845617/). The real figure has to come from weighing or
sectioning.

**Heat, moisture and crystallinity.** The heat deflection temperature (HDT), at which a loaded bar in a standard test
bends by a set amount, is a rough ceiling for load-bearing use. Creep matters well below it.

| Filament | HDT at 0.45 MPa | HDT at 1.80 MPa |
|---|---|---|
| [Prusament PLA](https://prusament.com/wp-content/uploads/2022/10/PLA_Prusament_TDS_2021_10_EN.pdf) | 55 °C | 55 °C |
| PETG ([second-hand](https://filamentspecs.com/filament-heat-deflection-temperature/)) | 68 °C | not seen |
| [Prusament ASA](https://prusament.com/wp-content/uploads/2022/10/ASA_Prusament_TDS_2022_16_EN.pdf) | 93 °C | 86 °C |
| [Prusament PC Blend](https://prusament.com/wp-content/uploads/2022/10/PCBlend_Prusament_TDS_2022_16_EN.pdf) | 113 °C | 93 °C |
| [Prusament PA11 carbon fibre](https://prusament.com/wp-content/uploads/2022/08/TDS_PA11CFB.pdf) | 192 °C | 152 °C |

Nylons must be tested in the moisture state they will serve in. Polymaker's PA6-CF20 has [109 MPa in plane and 54 MPa
through the layers when dry, but only 26 MPa through the layers when
moist](https://fiberon.polymaker.com/wp-content/uploads/TDS_FIBERON-PA6-CF20_V1.1_EN.pdf). Moisture in the filament
during printing is a separate problem, because it makes voids. PEEK crystallises so fast that its layers bond badly:
upright strength is typically [about 25% of moulded, against about 80% for two slower-crystallising
relatives](https://pmc.ncbi.nlm.nih.gov/articles/PMC11644239/). Annealing strengthened one of those two along the
beads, but not the bond of either. For carbon-filled PEEK, a 230 °C chamber raised interlayer strength [from 7 to 36
MPa](https://www.sciencedirect.com/science/article/abs/pii/S1359835X21002542).

**Scatter.** Bars printed together agree well in stiffness and strength, with a coefficient of variation (standard
deviation over mean) [below 3.3%](https://pmc.ncbi.nlm.nih.gov/articles/PMC13861096/), but badly in strain at failure,
up to 21%. Differences between printers, filaments and laboratories are far larger, as the tables show. We found no
study that sent one G-code file to many printers and compared strengths, although that is exactly the uncertainty a
user faces before calibrating.

**Thermal behaviour.** Solid printed PLA, PETG and ABS conducted [0.18, 0.20 and 0.17 W/mK near 22
°C](https://pmc.ncbi.nlm.nih.gov/articles/PMC12428860/) in one study, falling by about 30% at 40% infill. Fillers make
conductivity directional: a graphite-filled ABS gave [0.37 or 0.25
W/mK](https://pmc.ncbi.nlm.nih.gov/articles/PMC8512748/) depending on build orientation. Thermal expansion is
[directional in Ultem 9085](https://pmc.ncbi.nlm.nih.gov/articles/PMC11768093/), which matters when a part is bolted
to metal.

## What the slicer gives

### Running it without its window

| | PrusaSlicer 2.9 | OrcaSlicer | Bambu Studio | CuraEngine |
|---|---|---|---|---|
| Slice | `--export-gcode`, `--output` | `--slice 0`, `--outputdir`, `--export-3mf` | same as Orca | `slice -l part.stl -o out.gcode` |
| Profiles | `--load`, or `--printer-profile`, `--print-profile`, `--material-profile` by name | `--load-settings "machine.json;process.json"`, `--load-filaments` | same, but files must be complete, not inherited | `-j` definitions, `-r` resolved settings, `-s key=value` |
| Role comment | `;TYPE:External perimeter` | `;TYPE:Outer wall`; for Bambu printers `; FEATURE: Outer wall` | `; FEATURE: Outer wall` | `;TYPE:WALL-OUTER` |
| Bead size comments | `;WIDTH:`, `;HEIGHT:` | the same; for Bambu printers `; LINE_WIDTH:`, `; LAYER_HEIGHT:` | `; LINE_WIDTH:`, `; LAYER_HEIGHT:` | none |

These come from PrusaSlicer's
[options](https://github.com/prusa3d/PrusaSlicer/blob/version_2.9.8/src/libslic3r/PrintConfig.cpp) and
[tags](https://github.com/prusa3d/PrusaSlicer/blob/version_2.9.8/src/libslic3r/GCode/GCodeProcessor.cpp), Orca's
[command guide](https://github.com/OrcaSlicer/OrcaSlicer/wiki/cli_mode) and
[tags](https://github.com/OrcaSlicer/OrcaSlicer/blob/main/src/libslic3r/GCode/GCodeProcessor.cpp), Bambu's [command
manual](https://github.com/bambulab/BambuStudio/wiki/Command-Line-Usage), and CuraEngine's [usage
text](https://github.com/Ultimaker/CuraEngine/blob/main/src/Application.cpp) and [G-code
writer](https://github.com/Ultimaker/CuraEngine/blob/main/src/gcode/GCodeExport.cpp).

Getting the user's exact settings is harder than slicing. The most reliable input is a 3MF project saved by the same
slicer, since it carries geometry, placement and settings together. PrusaSlicer 2.9 keeps the settings in
[`Metadata/Slic3r_PE.config`](https://github.com/prusa3d/PrusaSlicer/blob/version_2.9.8/src/libslic3r/Format/3mf.cpp)
and Bambu Studio in
[`Metadata/project_settings.config`](https://github.com/bambulab/BambuStudio/blob/master/src/libslic3r/Format/bbs_3mf.cpp).
Settings don't cross between slicers. PrusaSlicer opens a Bambu or Orca project [as shapes
only](https://github.com/prusa3d/PrusaSlicer/blob/version_3.0.0-beta1/doc/3mf-import-matrix.md).

CuraEngine is awkward, because it is only the back end and the Cura application computes the final settings. A project
that called the engine directly [got six bottom layers instead of
four](https://github.com/nickalma/laminax/blob/main/VALIDATION.md), because one derived setting kept its default. For
Cura users, reading a G-code file they export is safer.

Versions matter as well. In the PrusaSlicer 3.0 beta, `--load` takes [a single JSON
file](https://github.com/prusa3d/PrusaSlicer/blob/version_3.0.0-beta1/src/slic3r-app-launcher/src/Slic3r/App/Launcher/ReadCLI.cpp),
where 2.9 accepts several config files. Each result should record the slicer, its version and a hash of the settings,
and small reference parts should be sliced again after each update.

### What is in the file, and what isn't

The G-code gives every commanded move with its extruded length, and commands for nozzle, bed and sometimes chamber
temperature, fan, speed and usually acceleration. PrusaSlicer, Orca and Bambu Studio add role, width and height
comments, written [only when a value
changes](https://github.com/prusa3d/PrusaSlicer/blob/version_2.9.8/src/libslic3r/GCode.cpp), and append their
settings, which name the infill pattern. CuraEngine writes elapsed time for each layer instead. The file lacks:

- the system should record the actual temperature of the plastic, and of the air around the plastic;
- the true flow, bead shape and voids, since it holds commands and not measurements;
- what the firmware does with it, such as its own speed limits and pressure compensation;
- the filament's batch, age and moisture;
- anything mechanical, because slicer profiles hold density, temperatures and cost, not strength.

### Rebuilding beads and time

A reader keeps the machine state while it goes through the file, and writes one record per extruding move: end points,
role, layer, width, height, volume, speed, fan, temperature and time. PrusaSlicer's preview rebuilds [almost exactly
this record](https://github.com/prusa3d/PrusaSlicer/blob/version_2.9.8/src/libslic3r/GCode/GCodeProcessor.hpp), which
shows that it can be done. Volume should come from the extruded length times the filament's cross-section, because
that is what the machine pushes out. Where width is missing, it follows from volume, length and layer height. The
filament diameter must be known: Cura doesn't write it, and assuming 1.75 mm for 2.85 mm filament finds only [38% of
the material](https://github.com/nickalma/laminax/blob/main/VALIDATION.md).

Time needs a motion model with acceleration and cornering limits, because short moves never reach their commanded
speed. The slicer's own total is a check on it. Two quantities are then worth keeping for each bead: the layer time,
and the time since the layer below was laid at that spot.

Some cases need particular care:

- **Arcs.** Split `G2`/`G3` moves by a chord tolerance and take the direction from the tangent.
- **Variable-width walls** (the Arachne generator). G-code can't vary width within a move, so the slicer writes a chain of
  short segments of constant width. Width belongs to the segment, never to the wall.
- **Non-planar paths.** Direction 3 is then the local normal of the printed surface, not the machine's Z axis, so the
  data model should store a full rotation per sample from the start. A 2026 framework derives
  [such directions from non-planar G-code](https://link.springer.com/article/10.1007/s40964-026-01598-8), with
  [published code and data](https://zenodo.org/records/18541375).
- **Several materials.** Each filament needs its own constants, and the interface between two polymers its own strength,
  which may be close to zero. Drop the prime tower, skirt and supports.
- **Binary G-code.** Ask PrusaSlicer for text output, or decode its [public format](https://github.com/prusa3d/libbgcode/blob/main/doc/specifications.md).
- **Placement.** Slicers move, rotate and arrange parts. Turn that off or recover the transform. Matching shapes
  afterwards [can choose the upside-down one](https://github.com/nickalma/laminax/blob/main/VALIDATION.md) for nearly
  symmetric parts.

### Licences

All four slicers in the table are under the AGPLv3 (the Cura application around CuraEngine is LGPLv3). Linking their
code into UberTopo would make a combined work that must be distributed under compatible terms. The Free Software
Foundation says that programs communicating through command-line arguments, pipes or sockets are [normally separate
programs](https://www.gnu.org/licenses/gpl-faq.html), though exchanging complex internal data can change that. Running
the user's own installed copy and reading its files is about as arm's-length as this gets, and it fits DEC-002.
Shipping a slicer with UberTopo (or hosting a modified one) adds obligations. [OrcaSlicer's
README](https://github.com/OrcaSlicer/OrcaSlicer/blob/main/README.md) also reads the licence very broadly. Take legal
advice before shipping or hosting a slicer. Write the G-code reader from the format, not by copying slicer source.

## From toolpath to material

There are five practical levels of detail. The accuracy column is for stiffness unless stated.

| Level | What the model holds | Data it needs | Cost | Published accuracy |
|---|---|---|---|---|
| 1. Whole-part factor | Solid part with reduced stiffness and strength | A coupon per infill setting and orientation | An ordinary solve | None found that carries over to other shapes |
| 2. Zones | Walls, skins and infill as regions, each orthotropic | Wall count, infill pattern and density, orthotropic constants | An ordinary solve | Close for simple coupons, worst at [±45°](https://iris.polito.it/retrieve/handle/11583/2955150/e384c434-a117-d4b2-e053-9f05fe0a1d67/16_Torre_Brischetto_3x3_Rev_04.pdf) |
| 3. Per element from beads | Wall, skin and infill fractions and bead direction in every element | G-code and the same constants | An ordinary solve plus the mapping | [Within 6%](https://github.com/nickalma/laminax/blob/main/VALIDATION.md) for 10 of 13 tensile coupons, 9 to 19% low for the other 3 |
| 4. Bead-resolved cell | A small repeating block, giving averages for levels 2 and 3 | Bead shape, contact width, polymer data | Small, once per pattern | Depends on the assumed voids |
| 5. Bead-resolved part | Every bead and interface | All of the above, plus interface fracture data | Very high | Reproduces [how strength falls with bead angle](https://arxiv.org/pdf/2502.19911) in small coupons, after fitting to one of them |

Level 5 is costly. A model of part of one layer of a tensile bar needed [500,000 elements and about 24
hours on 96 processors](https://arxiv.org/pdf/2502.19911), and its authors called the whole bar impractical.

**Infill as a uniform material.** Because infill repeats, one cell can be solved in detail and replaced by a uniform
material with the same average response. This is called homogenisation. It works when the part is several cells thick,
and is weakest in thin sections and next to point loads. One infill percentage is not enough to describe the result.
Calculated cells at 20% density show a grid keeping [11% of solid stiffness along its lines, 20% vertically and only
0.2% in shear within the layer, against about 7% in every direction and 8% in shear for a
gyroid](https://github.com/nickalma/laminax/blob/main/materials/infill_cells.json). A grid is therefore a poor choice
where infill must resist in-plane shear, although walls and skins usually hide this. These are ideal cells. Real ones
are probably softer, as [metal-printed gyroids were](https://arxiv.org/pdf/2506.04028) against calculation. The
averages also miss buckling: at low density, thin infill walls in a PA6-CF study [buckled before the material
yielded](https://link.springer.com/article/10.1007/s00170-026-18397-8). Compression of
infill needs its own limit.

**Mapping from beads.** Each element should collect bead volume by role, and an average of the *stiffness matrices*
rotated to their bead directions. That average is right for layers stretched together in their plane, and somewhat too
stiff for loads through them. Averaging the angles instead is a tempting error. Skins that alternate between +45°
and −45° then average to 0°, their strongest direction, which [happened in a real
tool](https://github.com/nickalma/laminax/blob/main/VALIDATION.md). A common shortcut, one orientation per element,
[loses mixed directions in the same way](https://publikationen.bibliothek.kit.edu/1000187019/169659455).

**Recommendation.** Use level 3 by default, with infill properties from precomputed level 4 cells, on the CAD part's
own mesh of quadratic tetrahedra. Once the G-code reader exists it costs little more than level 1, and it doesn't have
to guess what the slicer did. In the open implementation, meshes had [43,000 to 207,000 elements, and 13 tests ran in
about 8 minutes](https://github.com/nickalma/laminax/blob/main/VALIDATION.md). Level 2 is the fallback for a part not
yet sliced, and level 1 is for first sizing. Go to level 5 only for a sub-millimetre detail such as a snap-fit root or
an insert boss, cut out as a small model that takes its boundary motion from the level 3 solution.

LAMINAX, the tool behind many of these figures, is a new one-person project under the MIT licence. Its tests cover
coupons and beams, not real parts with stress concentrations, so it is a useful example and not an authority.

[calibration.md](calibration.md) defines its constants per bead direction and rotates them for each orientation, and
we agree. The limits are strength and layer time. Turning a part changes its layer times, and direction 3 strength
includes the groove, so a wall one bead thick may not match a thick coupon.

## Strength and failure

**How parts fail.** Loaded along the beads, a part yields or tears. Loaded through the layers, it separates suddenly
along one interface with little warning. Every layer line is a small notch. The seam, where each wall loop starts and
stops, is a larger one, and is [where tearing starts](https://link.springer.com/article/10.1007/s40430-026-06636-8) in
printed ABS tubes. We found no controlled measurement of the strength it costs, but the G-code shows where seams are,
so software can flag one at a stress peak.

**Failure rules.** The Tsai-Wu criterion combines all stress components into one quadratic expression fitted to the
measured strengths. It doesn't say *how* the part fails, and one of its coefficients needs a test under combined loads
that few people do. Hashin's criterion splits failure into modes, which suits printed parts better. Tests on printed
ABS found [considerable interaction between
stresses](https://www.researchgate.net/publication/333047433_Validating_a_Failure_Surface_Developed_for_ABS_Fused_Filament_Fabrication_Parts_through_Complex_Loading_Experiments),
so checking each stress on its own isn't enough.

We recommend two separate checks. The first treats each layer interface as a weak plane. The check takes the pull σ₃
and the shear τ on the interface, counts σ₃ only when it is tensile, and requires (σ₃/Z)² + (τ/S)² < 1, where Z and S
are the measured interlayer tensile and shear strengths. For PLA, one study measured [S = 18 MPa between layers,
against 35 MPa within a layer](https://github.com/nickalma/laminax/blob/main/materials/pla.json). The second applies
Tsai-Wu or Hashin within the layer. Reporting them separately tells the user whether to turn the part or thicken it.

**Sharp corners.** In a linear model the stress at a perfectly sharp inner corner grows without limit as the mesh gets
finer, so comparing peak stress with strength gives an answer that depends on the mesh. This matters more here than
for metals, because the interface is brittle and can't yield to spread the load. One cure is to average stress over a
fixed length. The other is fracture mechanics, which uses the energy needed to grow a crack per unit area (the
toughness G). Published interlayer values depend on the path as well as the polymer. One study found [0.75 to 2.4 kJ/m²
with all beads in one direction, 2 with layers alternating at 0/90° and 3.9 at
±45°](https://link.springer.com/article/10.1007/s00170-023-12223-1). A cohesive
zone, a layer of special elements that open with a set strength and toughness, handles both starting and growing a
crack. Its damaged region is roughly EG/Z² long, which is 2 to 9 mm for those toughness values with the PLA stiffness
and strength above (our estimate, mixing sources). Several elements must span it, so they need to be about half a
millimetre or less. Cohesive zones are therefore affordable on a few chosen interfaces, though not on every layer.

**Fatigue.** Repeated loading cuts allowable stress severely, and the strongest plastic isn't always the best at it. A
2026 study with loads up to a million cycles found fatigue limits of [25% of tensile strength for ASA, 17% for nylon
12, 15% for PC-ABS and only 7% for PC](https://pmc.ncbi.nlm.nih.gov/articles/PMC12845617/). PC was the strongest in a
single pull and also the most porous. The bars were flat, so fatigue between layers, probably worse, wasn't tested. A
system could warn when a cyclic stress passes a small fraction of static strength. Predicting a life needs the user's
own fatigue tests.

**Creep, bolts and inserts.** Creep is slow continued strain under steady load. The same process makes stress fall
when the strain is held, which is called relaxation. Printed PETG held at half its strength [crept by about 5% of its
elastic strain in five hours](https://pmc.ncbi.nlm.nih.gov/articles/PMC12349189/), and by twice that in twenty. At 70%
of strength, loaded along the beads, it was 25% in five hours. Up to about half the strength, one set of time constants
served both bead directions, with only the elastic constants differing. If that holds for other filaments, one creep
test per filament and temperature may be enough at moderate stress.

A bolt through plastic is the common case. An M3 steel bolt with a 10 mm grip at 500 N stretches about 0.005 mm, while
the plastic under a 7 mm washer compresses roughly ten times more (our estimate). The plastic is the soft spring, so
the clamping force falls almost in step with its relaxation. From the creep figures above, a moderately loaded PETG
joint at room temperature would lose about 5% in five hours and 10% in a day, and go on losing (our estimate). Heat
makes it much worse. We found no measured preload loss that we trust. The practical answer is a
metal sleeve that carries the clamp load. [assembly-fem.md](assembly-fem.md) covers the joint itself. For heat-set
inserts we found [one recent PLA study](https://www.mdpi.com/2673-4591/157/1/40) of wall thickness and infill. Treat
an insert as a component with a tested pull-out load, and check only the plastic around it.

**How good are blind predictions?** Few have been tried in public. NIST's 2018 benchmark set a challenge on printed
polycarbonate and received [one polymer submission against 45 for
metals](https://escholarship.org/content/qt3261t4pd/qt3261t4pd_noSplash_29bb6dd8450b8105ab75d2632db44fc6.pdf). We
found no contest where teams predicted the failure load of a printed polymer part before it was tested. Claims of 10%
accuracy, such as [weld theory for ABS and
polycarbonate](https://www.emerald.com/insight/content/doi/10.1108/RPJ-02-2017-0026/full/html), concern coupons.

An uncalibrated failure load should therefore be shown as a range. [calibration.md](calibration.md) assumes ±30% on
in-plane stiffness and a factor of two to three on interlayer strength. The data here support both for common unfilled
filaments, if the factor means the whole span from lowest to highest. PLA spans a factor of three and ABS on small
printers 2.7, or about 1.7 either way from the middle. Fibre-filled and high-temperature grades need wider ranges.

## Simulating the printing

Printing can be simulated by switching elements on in toolpath order, letting them cool, and letting them shrink
against what is already solid. This predicts warping moderately well. A PLA model driven by G-code differed from
measurement by [10.6% on average](https://pmc.ncbi.nlm.nih.gov/articles/PMC12525860/), and its authors list similar
studies at 8 to 15%. Residual stress, the stress locked in after cooling, is much less certain, because [it often
isn't measured](https://link.springer.com/article/10.1007/s40964-026-01947-7). These models also need polymer data
over the whole temperature range, and have to represent the part coming off the bed.

Temperature alone is cheaper. A voxel model has been reported to run [faster than the print
itself](https://www.sciencedirect.com/science/article/abs/pii/S0168874X2500099X). Getting from temperature to bond
strength takes a healing model, in which chains wriggle across the interface (reptation) and strength grows with time
spent hot. The window is short: in one NIST example the ABS weld [cooled to its glass transition in 1.7
seconds](https://pmc.ncbi.nlm.nih.gov/articles/PMC5684701/). Coogan and Kazmer, working with polystyrene, found that
[incomplete contact cost strength in every part and incomplete diffusion only in
some](https://www.sciencedirect.com/science/article/abs/pii/S2214860420307405), so a thermal model alone would miss
part of the loss.

A useful first version needs neither. It computes both times for every bead, and marks where they fall outside the
range covered by the user's coupons.

## What a model needs to know

All values belong to a combination of filament, printer, nozzle and profile, in directions 1, 2 and 3 as defined
above. [calibration.md](calibration.md) explains how to measure them.

**Minimum**, for useful stiffness and an indicative failure load:

1. Density and void fraction of a solid printed coupon, plus filament diameter and flow.
2. E₁, stiffness along the bead. For unfilled plastic, E₂ and E₃ can be scaled from published ratios and Poisson's ratio assumed.
3. X, tensile strength along the bead.
4. Z, tensile strength between layers, with its scatter. We expect this number to decide most outcomes.
5. The layer time and settings of those coupons, so the software knows the range they cover.
6. The service temperature and the filament's HDT, used as a limit.

**A better set of measurements**, for a decision with a margin, adds the following:

7. Fibre-filled grades require E₂, E₃, G₁₂ and G₁₃ (two more stiffnesses and two shear stiffnesses).
8. Y, strength across the bead; S₁₂, shear strength within the layer; S₁₃, shear strength between layers.
9. Compressive strengths, at least in direction 3.
10. Z at three or more layer times or interface temperatures, covering the parts to be printed.
11. Creep or relaxation at service temperature, at two or more stress levels.
12. Interlayer toughness G in opening.
13. Stiffness and strength at service temperature, and for nylons in the service moisture state.
14. Bending of a beam with sparse infill, to check the infill cells and the bridged skin.
15. Thermal expansion in the layer and through it, and conductivity, where heat or metal joints matter.

**Full**, for research, qualification or a critical part:

16. All nine elastic constants, and strengths under combined loads.
17. Interlayer toughness in shear and in mixed opening and shear.
18. Fatigue curves along the beads and between layers, notched and plain.
19. Distributions instead of means, between coupons, prints, spools and printers.
20. Crystallinity, viscosity, relaxation spectrum and temperature-dependent heat properties, for print simulation.
21. Real bead shapes, voids and contact widths from microscopy or CT.

## Sources and limits

**Read directly, in whole or in the relevant parts:** the slicer source files, Bambu's command manual, the binary
G-code specification, LAMINAX's documents and data files, the Oak Ridge paper, the bead-resolved fracture paper and
the lattice paper on arXiv, and the papers linked to PMC, namely NIST on welds, Ultem 9085, PETG creep, PETG
stiffness, PEEK's relatives, the PLA infill study, fatigue, warping, thermal conductivity and the anisotropy review.
Orca's command guide was read through a summarising tool.

**Known only from abstracts or search extracts:** everything else, including every datasheet, the vendor and blog
pages, the FSF's FAQ, and the work of Allum and of Coogan and Kazmer. Check those before designing with their numbers,
above all the datasheet strengths, the moisture figures and the toughness values. The toughness study's abstract
doesn't name its polymer, which is probably PLA. LAMINAX's results are its author's own and we haven't rerun them. We
didn't install or run any slicer. Option names come from PrusaSlicer 2.9.8 and from the others' development branches
in December 2026.

**Looked for and not found:** a multi-printer comparison of tensile strength, a public blind prediction of part
strength, a measured strength penalty for the seam, reliable long-term preload data for any filament, and measured
errors of Tsai-Wu or Hashin on printed parts.
