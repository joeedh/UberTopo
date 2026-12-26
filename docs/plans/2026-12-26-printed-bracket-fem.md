# Plan: a bracket from UberTopo to CalculiX and back

**Status:** second draft, 2026-12-26, revised after a review by a fresh agent (recorded at the end). Set aside
the same day for later: not yet approved, and nothing is built. To take it up, read
[resume.md](2026-12-26-printed-bracket-fem/resume.md), which has the open questions, the recipes and the reference
numbers.

This is step 1 of the [simulation report](../research/physical-simulation/README.md). UberTopo makes a small bracket,
says where it is held and where it is loaded, has Gmsh fill it with a mesh and CalculiX solve it, and shows the answer
on the bracket. The owner will later print the same bracket on a Prusa MK4, so the prediction can be compared with a
measurement. Printing, slicing and measuring belong to step 2. Everything here is computed.

When the plan is done, one command will make the bracket and write a page that shows it bent and coloured by
deflection, with the deflection of the arm's end, the first natural frequencies, and a list of the checks that passed.
Changing the bracket and running the command again will keep the loads and supports where they belong, or will say
clearly why it can't.

## What a trial already showed

Before writing this, the whole chain was tried once with throwaway code: UberTopo's own Booleans, Gmsh 4.12.1 and
CalculiX 2.21. It works. Several of its results decide things below.

| Question | Result |
|---|---|
| Do the Booleans work on a finer grid? | Yes, unchanged, at every step tried from 2⁻¹³ to 2⁻²⁴ m. The bracket takes 10 to 20 ms. |
| Does the building grid distort a part this small? | Yes. Its 0.12 mm step makes the 8 mm arm 8.06 mm thick, and the result 2.4 % too stiff. |
| Do face IDs survive an edit? | Moving a hole kept all 43. |
| Do they always mean the same surface afterwards? | **No.** After a slot was cut through the arm's end, the ID stayed on one of the two pieces. A load on it would have covered 17 of 40 mm, with no warning. |
| Is the chain numerically right? | A beam with a known answer of 4.47111 mm came out at 4.47110 mm. |
| Does CalculiX notice a part that isn't held? | **No.** It reported deflections of 10¹² mm and exit code 0. |
| How much does the way of holding matter? | 7 % in deflection and 4 % in frequency, between holding only the back of the upright and holding both of its sides. |
| How long does it take? | Meshing takes about a second. Solving takes about 30 s on a 2 mm mesh and 2 s on a 4 mm one, for both analyses together. |

The trial code isn't kept. What it taught is written down here and in
[resume.md](2026-12-26-printed-bracket-fem/resume.md).

## The bracket

It is an L. A flat arm, 80 × 40 × 8 mm, lies along the bottom, and an upright, 60 mm high and also 8 mm thick, stands
at one end. A 10 mm hole goes through the arm, centred 55 mm from the back of the upright, and another through the
upright, centred 42 mm above the bottom. The shape is close to the one used in the report, so its numbers can be
compared, and it prints without supports when laid on its side.

The upright is clamped between two flat blocks, for example the front edge of a bench and a loose block, pressed
together with two clamps. The arm sticks out below. A weight of about 2 kg hangs from a bolt through the arm's hole.

```
   bench or  |upright|  loose        side view
   fixed     | 8 mm  |  block        blocks are flat, 40 mm wide,
   block     |       |  52 mm high,  and cover the whole upright
             |       |  up to 25 mm
             |       |  thick
             |       +------------------+
             |        arm, 8 mm    o    |  <- gauge touches here
             +--------------------------+
                                   |  bolt, 55 mm from the back
                                 2 kg
```

A block up to 25 mm thick leaves 22 mm to the middle of the bolt, enough for its head and a washer. An ordinary bench
vice is awkward: it would hold the bracket upside down, and the weight would then press the arm onto the jaw.

In the model, the whole back of the upright and its front above the arm are fixed, and a force of 20 N downward is
spread over the wall of the arm's hole. We predict two things: how far the arm's end moves when the weight is hung on,
averaged over the end face, and the first natural frequency **of the bare bracket, without the weight**. With 2 kg
hanging from it the bracket would swing at roughly 31 Hz, so the frequency has to be measured with the weight off.

For PETG with a stiffness of 1.8 GPa, the trial gives **0.447 mm and 286 Hz** on a 2 mm mesh. Finer meshes still raise
the deflection a little, towards about 0.455 mm. A stiffness 30 % lower or higher, which is how far published values
differ, gives 0.64 or 0.34 mm. That is large enough for a dial gauge that reads hundredths, and it shows why step 2
has to measure the filament.

Holes are polygons, since the kernel has no true cylinders. Going from 16 to 32 sides changed the deflection by 0.2 %.
The bracket uses 32, where the flats are within 0.03 mm of the circle, because it will also be printed. Stress at the
edge of a hole or in the sharp inner corner can't be trusted on such a shape, so the result page doesn't present a
peak stress.

### Grid and limits for small parts

**Mechanical parts get a grid step of 2⁻²⁰ m, which is just under a thousandth of a millimetre.** No printer or
ordinary machine tool works more finely. The kernel's coordinates then reach 64 m from the part's origin, far more
than any part needs. The step is also exactly 1/128 of the building grid's, so a building's coordinates can be carried
over without rounding if they are in reach. The Booleans refuse to mix the two in one operation, which is right.

The shortest edge a part may have for simulation is 0.1 mm. This is not a rule of the kernel. The export checks it,
because a much shorter edge forces Gmsh to make a crowd of tiny elements around it.

`shape/` and its limits stay as they are. The bracket doesn't use `shape/`; it is built with `ops/` and `csg/`, which
take the step from their input. The two constants and the bracket go in a new folder, `mech/`, whose target
`ubertopo_mech` links `ops` and `csg` and knows nothing about simulation.

One thing the trial found is easy to get wrong. A union keeps a wall between two solids unless both carry the same
material name, so an arm and an upright without one become two bodies with an internal face. The bracket gives both
the same name. If a part still has more than one solid region, the study refuses it and names this cause.

## How loads and supports find their faces

The report said to attach them to persistent IDs. The trial shows that a face ID alone is not enough. It survives an
edit, but it may then stand for only part of the old surface. A hole's wall is also many faces, and the number changes
with the number of sides.

So a face can carry a **name**, such as "arm hole" or "upright back". Names are an optional column on faces,
`sem.face_name`, holding a persistent ID derived from the text. The Booleans already copy such columns to every piece
that comes from a face. In the trial both halves of the slotted end kept their value, and so did all the faces that a
hole left behind.

Two things about names need care. First, one surface of the finished part can come from several solids. The back of
the upright is two faces, the lowest 8 mm from the arm's box and the rest from the upright's. If only the upright's
box carried the name, the lowest 8 mm would be left unheld. The answer would then be 11 % off, and nothing in
CalculiX's output would look wrong. So the bracket names the matching faces of both boxes, and where faces overlap
exactly, the first solid in the tree gives its name. A test compares the area behind every name with the area worked
out by hand, and the result page shows the held and loaded areas in colour with their sizes.

Second, the promise that names survive covers Booleans only. When an editor operation merges a named face with an
unnamed one, the name either spreads or is lost. That matters once people edit parts in forgedcc, and its plan has to
settle it.

The existing name columns in `shape/` hold numbers into a list belonging to one body. Those numbers would mean
different things in two operands of one Boolean, which is why this column holds IDs.

A load or support then refers to faces in one of two ways:

- **By name.** It covers every face with that name. Generators use this, and the bracket does.
- **By face ID.** This is for a face that a person picked. The study also records the area it had when it was picked.

Before every run, the references are looked up again. If a reference finds no face, the study stops and says which
load or support lost its place. If a face picked by ID has changed its area by more than 0.1 %, the study also stops,
because this is what the slotted end looks like. A way to confirm such a face comes with forgedcc, where people pick
faces. For a name, a change of area is normal when a dimension changes, so it is only listed in the result. The total
force stays the same in either case. It is spread evenly over whatever area there is now. A face may not be both held
and loaded: such a study is refused.

## What a study contains

A study is plain data in the run part, `sim/`, with nothing in it that belongs to one solver:

- the part's material: a name with meaning ("PETG, printed"), stiffness, Poisson's ratio and density, where each value
  came from, and how uncertain the stiffness is;
- the supports, each fixing a set of faces completely;
- the loads, each a total force in newtons on a set of faces;
- what to compute: deflection under the loads, and the first few natural frequencies;
- the mesh size, 2 mm for the bracket.

All values are in SI units. The first material is unfilled PETG at 1.8 GPa ± 30 %, Poisson's ratio 0.35 and 1270
kg/m³, the same in every direction. Printed parts aren't the same in every direction, but there is nothing to base a
better model on until step 2 has measured coupons. The part's own weight is left out, because the gauge is set to zero
after the bracket is mounted.

## Making the mesh

Every face of the bracket is a flat polygon, possibly with holes, and Gmsh's own file format can describe exactly
that. So the export writes the polygons, not triangles, and Gmsh is free to place its elements well. Each face is
written as a numbered surface, and Gmsh gives those numbers back with the mesh. That is how a triangle on the outside
of the mesh is traced to a face of the part. The export also keeps the list from number to persistent ID, because the
numbers themselves change from one export to the next.

On other parts, a face with a slanted edge can be bent by a fraction of a grid step, because the Booleans round its
corners to the grid. The kernel allows this, and Gmsh accepted such faces in the review's tests. The export accepts
them too.

Coordinates are written in millimetres, relative to the part's own origin. The export is a template over the
coordinate type, so it covers the bracket on its grid and also a body edited in forgedcc, which uses doubles. The
second case gets a test, since the trial didn't try it. A part with curved faces or edges, or one that isn't closed,
is refused.

The mesh is made of ten-node tetrahedra. Their force and stiffness are accurate with few elements, while the simpler
four-node kind is much too stiff in bending. Gmsh runs on one thread, because the report found that several threads
give a different mesh each time. In the trial, two runs on one thread gave identical files.

Gmsh also reads settings from the user's home folder, and the review found that such a file changes the mesh without a
word. So `GMSH_HOME` points at the run's own empty folder, and every mesh setting we depend on is written into the
input.

After reading the mesh, we compare it with the part. The triangles of each surface must add up to the area of its
face, and the elements to the volume of the part, both within a relative error of 10⁻⁵. Every element must also have a
positive volume. This catches a wrong number or a missing face before anything is solved.

## Solving, and reading the answer

One small writer turns a study and a mesh into CalculiX's input. Three points need care:

- **Units.** CalculiX has none. The writer converts to millimetres, newtons and tonnes per cubic millimetre in one
  place and says so in a comment at the top of the file. The trial also ran the same part in metres. The answers
  agreed.
- **Node order.** Gmsh and CalculiX number the last two nodes of a tetrahedron the other way round.
- **Spreading a force.** On a six-node triangle an even force goes entirely to the three nodes in the middle of the
  sides, a third of the triangle's share to each. Dividing it equally over all nodes is wrong.

The static analysis and the frequencies are two separate runs. CalculiX runs on one thread, because the report found
that four threads sometimes changed the result silently. The values are read from its result files, which have columns
of fixed width: two negative numbers can stand next to each other with no space between, so the reader cuts by
position and never splits at spaces.

Results stay on the nodes of the mesh, which have no lasting identity. They are stored together with their mesh and
with the list that leads back to the part's faces. They are not written into the part as attributes.

### Checks that stop a wrong answer

An exit code of 0 means little here, so a result is shown only if all of these hold:

1. Before the run: there is one solid region, a complete material, at least one support and one load, and no face is
   both held and loaded. No edge is shorter than 0.1 mm.
2. The mesh matches the part, as described above.
3. CalculiX has ended normally, its files are complete, and there is a finite value for every node.
4. In each direction, the reactions at the supports equal the applied force to within 0.1 % of the total. CalculiX
   leaves out force that lands on a held node, which happens where a loaded face touches a held one, so that share is
   taken off first and shown. In the review's test the share was 1.1 %.
5. The first frequency isn't close to zero: at least 1 Hz for a part like this. A part that can still turn or slide in
   some direction can pass check 4 with a plausible deflection, and only this check notices.
6. No point moves more than a tenth of the part's size. Beyond that, small-deflection theory no longer applies.

Each study is solved on two meshes, at the requested size and at twice that size. The result shows how much the
deflection and the first frequency changed between them, with a warning above 3 %. For the bracket, going from 4 to 2
mm changed the deflection by 1.2 % and the frequency by 0.6 %. The page says that the error that remains is probably
about as large as the change shown.

## Running other people's programs

UberTopo has no code yet that starts another program and waits for it. It is general-purpose, so it goes into litestl,
in `platform/`. It takes the program and a list of arguments, never a command line for a shell. It sets the working
folder and environment, gives the program no input, and sends its output to a file. It can stop the program, and
everything the program started, when a time limit is reached or the user cancels, and it can limit memory. The two
systems differ here:

- **Linux:** the program gets its own process group, which is stopped as a whole, and its memory limit is set just
  before it starts.
- **Windows:** a job object holds the program and its children, limits their memory and ends them together. Windows
  passes arguments as one string, so the list has to be quoted by the rules that programs use to split it again. A
  `.bat` or `.cmd` file is refused, because running one brings the shell back.
- **WASM:** litestl also builds there, so it gets a version that always says it can't.

`sim/` uses this to run a study in a new temporary folder, which is deleted afterwards unless the caller asks to keep
it. The file names inside are short and fixed, so that a long or unusual folder name never reaches CalculiX. The call
blocks and is meant for a worker thread. It reports which phase it is in and can be cancelled. It is not a node of the
procedural graph, because a run of the graph can't be cancelled, and it shouldn't start programs.

Gmsh and CalculiX are found through an explicit setting, then the environment variables `UBERTOPO_GMSH` and
`UBERTOPO_CCX`, then the normal search path. If one is missing, the message says which and how to set it. Their
versions are read and shown with the result. `ccx -v` prints its version but ends with exit code 201, which here is no
failure. The trial used Gmsh 4.12.1 and CalculiX 2.21. Another version is allowed, and the result page says that it
hasn't been tested.

Results aren't stored between runs in this plan. A run takes half a minute, and the tool only does what it is asked.
When forgedcc shows results, it will need them stored under a hash of everything they depend on, and will have to mark
them as old when the part changes. That belongs to its plan.

## Showing it

First comes a command-line tool, `ut_sim`, which needs no document and so no coredcc. It makes the bracket from its
dimensions, runs the study and writes one HTML page that works without a network. The page has a view that can be
turned, with the bracket coloured by deflection and a slider that exaggerates the bend. It also has the numbers, the
checks, the mesh comparison, and a table that lists the deflection for each named face. This follows `ut_uvlab`, which
also writes a page for people to read.

Then the result should appear in forgedcc on the model itself. This is the author part, in `dcc/`, and it is only an
outline here: a block that refers to a part and holds the study, commands to add a load or support to selected faces,
stored results that are marked when they are old, and a mesh for the renderer with a value for each vertex. How
forgedcc would turn such values into colours is not something we could check from this repository, since it depends on
forgedcc's materials. So this stage gets its own short plan when the tool works.

## Order of work

Each stage ends with its tests passing and a commit. The sizes are guesses in lines of code, tests not counted.

| Stage | Work | Size | It is done when |
|---|---|---|---|
| 1 | `mech/`: the grid step, the bracket, face names | 300 | The bracket has the right volume, one region, and the right area behind every name; names survive the edits listed under Tests |
| 2 | litestl: starting and stopping a program | 500 | Its test, which is among UberTopo's because litestl's own tests don't run on Windows in CI, passes on Windows and Linux: cancelling, a time limit, a child process, arguments with spaces and quotes |
| 3 | `sim/`: studies, looking up faces, the export, reading and checking the mesh | 700 | The bracket goes through Gmsh and comes back with every face matched |
| 4 | `sim/`: CalculiX input and results, the checks, running a study | 700 | The beam below gives the known answer; the bad cases are refused |
| 5 | `ut_sim` and its page | 500 | The owner has seen the bracket's page and the predicted numbers |
| 6 | forgedcc, by its own plan | open | |

Stage 2 comes early because it is the only part that depends on the operating system, and the owner's programs may run
on Windows, which the trial did not cover. Its commit goes to a feature branch of litestl, and the submodule pointer
here moves after that.

After stage 5 the prediction is written down, with the versions and the mesh, before the bracket is printed. Then the
measurement can't influence it.

## Tests

**Without Gmsh or CalculiX,** in the ordinary push tier. These use a small cube whose mesh and results are stored in
the repository (a few kilobytes; the bracket's coarsest result is already 1 MB). They cover the export text, both
readers, damaged and cut-off files, the force on each node, units, and the checks, each with a case that makes it
fail. The checks are tested on result files altered by hand, because check 1 would stop most bad studies before they
reached the later ones.

The test of the force on each node matters more than it seems. The review spread the force wrongly on purpose, and the
bracket's deflection changed by only 0.02 %. So no comparison of deflections would ever find that mistake.

The edits are tested here too, since they need no solver:

| Edit | What must happen |
|---|---|
| Move the arm's hole by 5 mm | The load follows it |
| Change the hole from 32 to 24 sides | The load covers the whole wall |
| Make the arm thicker | Loads and supports stay; the change of area is listed |
| Cut a slot through the arm's end, load by name | Both pieces are loaded, and the total force is unchanged |
| The same, load by face ID | The study stops and says that the face has changed |
| Remove the hole | The study stops and names the load that has lost its faces |
| Cut the arm's end at a slant | The names stay, and the export accepts the result |

**With both programs,** in the full tier only. These tests are labelled `long`, so that push CI leaves them out even
though they are quick. `docs/building.md` gets a sentence for this second meaning of the label, and a row for `sim/`
in its table of areas. In `ci-full.yml`, the `gcc-rel` job alone installs the two programs from Ubuntu's packages,
which are the trial's versions, and sets a variable that turns a missing program into a failure. Everywhere else a
missing program makes the tests skip, and ctest reports them as skipped. The test program goes on
`UT_BUILD_FULL_TIER`'s list. Windows CI has no simple package for CalculiX, so the owner's machine is the check there,
once at the end of stage 4.

- **The beam.** 100 × 10 × 10 mm, held at one end, loaded with 20 N at the other, 1.8 GPa, a 5 mm mesh, Poisson's
  ratio 0. Beam theory gives 4.4711 mm, and the test allows 0.2 %; the trial was 0.03 % off. The first frequency must
  be within 1 % of the 192.3 Hz of simple beam theory, which is slightly too high for a beam this thick; the trial
  gave 191.1.
- **The same beam with a Poisson's ratio of 0.35,** compared with a stored value, because the first case would not
  notice a wrong one.
- **The bracket,** compared with stored values within 1 %, so that a new version of either program shows up as a
  change and not as a mystery.
- **The same study twice** gives the same numbers.
- **A wrong path, a cancelled run and a time limit** each end with the right message and leave no program running and
  no folder behind.

Together these should take about a minute; the bracket's test uses the 4 mm mesh.

## Left out on purpose

- Printing and slicing, STL and 3MF files, coupons and measurements: step 2.
- Our own solver, assemblies and joints, true cylinders, STEP files, and trustworthy peak stresses: later steps.
- Stiffness that depends on direction: with step 2, when there is something to base it on.
- Pressure, gravity, partly fixed supports, heat, and large deflections. The bracket needs none of them.
- Moving `shape/` to the finer grid.

## Questions for the owner

1. **Can you hold it as in the sketch?** The plan assumes the upright is clamped between two flat blocks that cover
   it. If you would rather bolt it to something through its hole, only the back is held, and the expected deflection
   rises by 7 % or more. Please don't use the bolt and the blocks together, since then neither model fits.
2. **Will Gmsh and CalculiX run on Windows?** The plan assumes so, and that is why it starts programs on both systems.

The filament can wait. Only the material's numbers depend on it, and they are replaced in step 2.

If you approve the plan, the grid step for mechanical parts goes into the decision log.

## What the review found

An agent that had not seen how this plan came about checked the first draft on 2026-12-26 against the source and with
the real programs. It found no reason to change the approach. These are its findings and what changed.

| # | Finding | Change |
|---|---|---|
| 1 | The back of the upright is two faces. A support named on one of them gave a result 11 % off that passed every check. | Both are named; the area behind every name is tested and shown |
| 2 | The check on reactions refused a correct study where loaded and held faces touch, and passed a part that could still slide. | The check allows for force on held nodes; a check on the first frequency is new; a face can't be both held and loaded |
| 3 | The predicted numbers came from a finer mesh than the plan's 3 mm, which isn't fine enough. | The mesh is 2 mm, and the numbers are from it. The page states the remaining error |
| 4 | The plan didn't say that the frequency is that of the bracket without the weight. | It does now |
| 5 | Booleans can leave faces very slightly bent, which the draft would have refused. | They are accepted, with a stated tolerance and a test |
| 6 | Gmsh reads the user's own settings, which changed the mesh silently. | They are shut out |
| 7 | The part that runs programs lacked what Windows needs, and its test would not have run there in CI. | Both are described; the test moved to UberTopo |
| 8 | Neither the beam nor the bracket notices a wrongly spread force, and the beam ignored Poisson's ratio. | This is said, and a second beam is added |
| 9 | CI details were missing: label, skipping, build list, table of areas. | Added |
| 10 | An ordinary vice would get in the way of the weight. | A sketch with clearances, and a different way to hold the bracket |
| 11 | Stored results and confirming a picked face are more than one bracket needs. | Moved to the forgedcc plan |
| 12 | Names aren't safe when the editor merges faces. | The promise is limited to Booleans |
| 13 | `sem.face_name` was missing from the list of columns in the design docs. | It is added there in stage 1 |

Two things remain untested: anything on Windows, and stopping a running program. The numbers after finding 3 were
computed again for this draft, with the bracket's real 32-sided holes.
