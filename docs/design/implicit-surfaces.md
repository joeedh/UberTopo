# Implicit surfaces that language models can write and check

Status: **draft v0.4** (2026-12-30), rewritten around formulas after the [experiment](../plans/2026-12-29-implicit-experiment-outcome.md).
The reader (`implicit/lang/`), the evaluator (`implicit/eval/`) and the mesher (`implicit/mesh/`, `shape/implicit/`) are built. No fresh context has reviewed this document. A plan made from it must be pressure-tested first (`CLAUDE.md`).

## In short

- **A model is a short program in a small subset of Python.** It defines `sdf(p)`, which returns the distance from a point to the surface.
  This is the language that the experiment's code runs used.
- **UberTopo reads the program itself,** turns it into a fixed graph of calculations, and meshes the surface into an ordinary `body` with
  sharp edges.
- **Every build answers with pictures and a few numbers.** A `measure` line prints any other value that the writer wants to know.
- **Two uses, both important** (owner): organic shapes such as trunks, rocks and coral, and hard-surface shapes with flat faces and sharp edges.
- **First step: a [speed test](#stage-1-the-speed-test).** Its counting part passed: empty space can be skipped in all 12 programs that decide, free formulas included.
  In C++ the slowest of them needs 0.6 s for all evaluations of a mesher.

## Decisions by the owner

- **2026-12-29:** "it would be nice to do hard surface modeling if we can implement one of the hard surface meshing algorithms.  organic
  modelling is also an important use case." A small language of its own is a good idea.
- **2026-12-30:** "Yes" to rewriting this document with the tested Python-like language as its base, the additions marked as untested, and the
  speed test as the first stage. This replaces the language of named parts, which is kept as
  [design-named-parts.md](../plans/2026-12-29-implicit-experiment-data/design-named-parts.md).
- **2026-12-30:** "Yes" to manifold dual contouring, with a repair step for the finished mesh in the C++ mesher.

## What is tested and what isn't

"Tested" means used by Opus 5.6 in the second pilot, where the 12 code runs met all 130 targets. Six of them had analysis tools as well.

| Part of the design | State |
|---|---|
| The language: `sdf(p)`, arithmetic, functions, loops, the library of shapes | Tested |
| Mesher with sharp edges, on a grid of equal cells | Tested as a prototype in Python. The method now chosen was tested on the same programs, but not used by agents |
| Pictures with every build, and a larger one from any direction on request | Tested |
| A short comparison with the build before | Tested, in the six runs that had tools |
| Size, volume, pieces, through-holes and closed hollows with every build | Tested, in the same six runs |
| Sections, as a picture and as text | Tested, in the same six runs |
| Center of mass, and the size of each hole | **Untested.** Agents worked out the center of mass by hand |
| `measure` | **Untested.** Some agents without tools drew bar charts of such values |
| Names and materials for parts | **Untested** in this language |
| `revolve`, `around`, `curve` | **Untested** as library functions, but agents wrote their own versions |
| Skipping empty space with free formulas | Tested in the [speed test](../plans/2026-12-30-implicit-speed-test.md#results-2026-12-30) and [in C++](../plans/2026-12-30-implicit-evaluator.md#results-2026-12-30) |
| Cells of different sizes, joined flat faces, vertices moved onto exact edges | **Untested** |

The experiment says nothing about weaker models or about models with hundreds of parts.

## Scope

- **In:** organic shapes, hard-surface shapes such as housings, brackets and street furniture, and rough or carved surfaces.
- **Out: generated buildings and roads, and parts that need exact dimensions or exact round faces.** They stay with exact Booleans (DEC-022) and with
  the fillets of [blends.md](blends.md). A round face made here is always triangles.
- Wires, fences and masts are out of scope, because the cells would have to be smaller than the wire. The ops `wire.span` and `sweep` already exist for such parts.
- **Not a new kind of stored geometry.** The B-rep doesn't learn about distance functions. Only the program and the finished body exist.

## The language

```
T = 8                                                 # a named number
def sdf(p):
    base = box(move(p, (0, 0, T/2)), 80, 40, T)
    post = cylinder(move(p, (15, 0, T + 25)), 10, 50)
    bore = cylinder(move(p, (15, 0, 30)), 4, 200)
    return cut(union(base, post), bore)
```

### The tested base

- **The definition is the manual that the agents got:** [manual-code.md](../plans/2026-12-29-implicit-experiment-data/manual-code.md). The exact
  behavior is in [codelang.py](../plans/2026-12-29-implicit-experiment-data/prototype/codelang.py) and
  [shapes.py](../plans/2026-12-29-implicit-experiment-data/prototype/shapes.py).
- **Shapes:** `sphere`, `ellipsoid`, `box`, `cylinder`, `cone`, `sweep`, `extrude`. Boxes and cylinders have `round` and `chamfer`, and sharp edges otherwise.
- **Positions:** `move`, `turn`, `mirror`.
- **Joints:** `union`, `intersect` and `cut` are sharp. `smooth_union` and `smooth_cut` are rounded. `fade` limits a blend to the neighborhood of a joint.
- **Python:** assignments, functions, `if`, `for`, list comprehensions, and about 30 functions of `np`. No imports, classes or `while`.
- The programs use Python's syntax because language models know Python, and the tests were made with Python. A syntax of our own would need a new test.
- Running a program needs no Python. UberTopo has its own reader for the Python subset (DEC-002), as the prototype had. A program can call
  nothing outside the subset, and there are limits on steps and sizes.
- **What a writer needs to know** is in the [manual](../implicit-language.md), which also covers the additions below.
- **An error gives the line, the reason and the valid choices,** for example ``line 12: unknown name `lim`. Did you mean `limb`?``

### Additions to the library

The 12 programs of the second pilot are saved in
[results-pilot-2.json](../plans/2026-12-29-implicit-experiment-data/results-pilot-2.json). Agents wrote the same helpers again and again, so the library has them now:

| Addition | What it does | Agents that wrote it themselves |
|---|---|---|
| `curve(points, n)` | A smooth curve through points, for `sweep` and `extrude` | 4 of 12, in stump, fountain and coral |
| `revolve(p, outline)` | Turns an outline around the z axis | Both fountains, by bending the space of `extrude` |
| `around(p, count)` | Repeats a shape around the z axis | Both fountains, with `np.mod` of the angle |

The [trial of the finished language](../plans/2026-12-31-implicit-language-trial.md) added two more: `smooth_intersect(a, b, k)`, and `np.interp`.

- **`around` needs care:** the distance is wrong where a copy reaches into its neighbor's sector. The evaluator can't see that, so the manual must say it.

### Names and materials

```
bark = part(trunk + 0.4*np.sin(9*angle), 'trunk', 'bark')
```

- **`part(d, name, material)` returns d unchanged** and marks it. Both reach the faces of the body, and the report can list each part.
- **It is optional.** A program without it gives one part with the name of the model.
- **Which part owns a point:** in unions, blends and cuts, the operand that decides the value there. A formula on one marked distance keeps its mark. If a
  formula mixes two marked distances in another way, the first one counts and the report says so.
- If the cutting shape is marked, the surface of a cut belongs to the cutting shape. Otherwise the surface of a cut belongs to the part that was cut.
- **Copies in a loop** may share a name or get a number: `part(d, 'limb', 'bark', i)` gives `limb[3]`.

### Measuring

```
def sdf(p):
    ...
    measure('gap under the arch', arch_bottom - ground)      # a formula of plain numbers
    measure('water', volume(water))                          # water is a distance, like any shape
    measure('gap', clearance('pearl', 'thumb'))              # names of parts
    return d
```

- **It prints a value with each build** and changes nothing. It can stand anywhere in the program. The first functions are `volume`, `area`, `center`, `clearance` and `thickness`.
- **`volume` takes any distance,** so a writer can ask for the volume of a hollow that isn't a part of the model.
- **The value can't steer the shape,** because it is known only after meshing. One run did want that: it calculated the stump's volume on its
  own grid of points and chose the flare of the trunk from it. If this comes up often, a search for one value can be added.

### Units and space

- **The caller gives three things,** as in the experiment: the unit of the numbers, the box in which the model has to lie, and the size of the smallest detail.
- Where a surface touches the box, the surface is closed at the box, and the report mentions the closing.
- Library functions take angles in degrees, and `np` functions take angles in radians. The tests used the same units.

### Left out for now

- **Attachments such as "on the trunk at 3 m, heading 140".** No code run needed them. A library function can find such a point later.
- **Requirements that pass or fail.** `measure` gives the value and the writer judges.
- A program can't calculate with arrays of points that the program makes itself. One of the 12 programs did so, for the volume mentioned above.
  The language supports only small vectors and lists of points.

## How it is computed

### From program to graph

- **The program is run once, with p as an unknown.** Loops and `if` can't depend on p (the tested language refuses that as well, and asks for `np.where`), so
  they unroll into a fixed graph of calculations.
- **The library shapes are single nodes** with their own fast code. A sweep of 60 cones is one node, not 60.
- UberTopo evaluates, bounds and hashes the graph, not the program text. Changes to spaces and comments leave the graph the same.

### Skipping empty space

This is the hard part. Without it, the six models of the second pilot need 4 to 11 million samples each at the experiment's cell sizes, and eight times
as many when the cell is halved.

**The programs show why one simple bound isn't enough:**

- **They aren't true distances.** Bark, fluting and bent space change the steepness. Five of the 12 programs corrected it by hand, some exactly
  and some with a guess such as `return 0.85*d`. A guess can't be trusted, so the evaluator works out its own bounds.
- Some programs use angles. The function `np.arctan2` jumps by a full turn on one side, and is infinitely steep at the axis. Seven of the 12 programs use it.
- Some programs use `np.where` and `np.mod`, and both functions can give values that jump.

**The method:** for a box in space, every node gives two bounds.

1. **An interval that holds all its values in the box.** It works for jumps too, but gets too wide when the same coordinate appears
   several times, as it does after a turn. It is infinite after a division by something that can be 0.
2. **A bound on its steepness in the box.** Together with the value in the middle it often gives a much tighter interval. It is infinite at a jump, and
   then only the first bound counts.

- **The tighter one is used.** If the interval doesn't contain 0, the box holds no surface and is skipped. Otherwise it is divided.
- Library shapes have exact values and a steepness of 1, so the second bound works well for library shapes.
- **The graph gets smaller with the box.** If one side of a union is always smaller there, the other side is dropped. A smooth union
  becomes a plain one where the two distances differ by at least its size k.
- **Bounds are widened by an allowance for rounding,** so a skipped box is proven to be empty.
- **This is known to work for large formulas:** [Keeter 2020](https://www.mattkeeter.com/research/mpr/) skips regions and shortens formulas with intervals, and needs only
  that the surface function is continuous. [Barbier et al. 2025](https://diglib.eg.org/handle/10.1111/cgf70057) prune with a bound on steepness.
  Neither tells how well it works for programs like ours, so the speed test counted it.

The counts lead to these conclusions about the evaluator:

- **Start with intervals alone.** They need at most 3 % more work than both bounds together, as long as library shapes use their steepness of 1. The second
  bound can be added if a program needs it.
- **Stop dividing at blocks of about 4 cells** and sample those. Otherwise most of the work is the bounds themselves.
- **Shorten the graph.** In a single cell only 4 to 17 % of a program is still undecided.

### Blends

- `smooth_union(a, b, k)` = min(a, b) − max(k − |a − b|, 0)² / 4k. Where two surfaces meet at a right angle, the blend begins at the distance k from the corner.
- **This holds only for true distances.** On a formula that is too steep, the blend comes out smaller. The manual must say so.
- **`fade` keeps a blend at its joint,** so an arm that hangs beside the hip doesn't grow onto it. Three of the 12 programs used it.
- The order of several smooth unions changes the result a little. The design accepts the difference, since the program states the order.

## From distance function to body

- **The result is an ordinary `body`:** closed, frozen, on the grid of 2⁻¹³ m (0.12 mm), made of triangles.
- **Faces carry the name of their part** in `sem.class` and its material in `mat.name`. Along a blend the border between two names is jagged, by up to a cell.
- **Method: manifold dual contouring** ([Schaefer, Ju and Warren 2007](https://people.engr.tamu.edu/schaefer/research/dualsimp_tvcg.pdf)), chosen by the
  [comparison](#why-manifold-dual-contouring) and confirmed by the owner.
  - A cell gets one vertex for each separate sheet of surface that passes through it, placed where the smooth pieces of that sheet meet.
    Each grid edge that crosses the surface joins the four vertices around it.
  - **It keeps sharp edges and is always manifold,** with a correction for 36 cases that the paper overlooks. **It can cross itself,** though rarely.
- **Equal cells come first,** since they were tested. Cells of different sizes, which the method allows, come when a model needs them.
- **Crossings are found exactly and repaired on the finished mesh.** Most come from rounding to the grid. Smaller cells don't always help, so the mesher needs a repair step:
  it moves a corner by one grid step or collapses a side, wherever that leaves fewer bad places. This repaired every place in the
  [tests](../plans/2026-12-30-implicit-mesher.md#test-of-the-repair). If a place can't be repaired, the build fails and names the place.
- **A large flat face right at the border of a layer of cells** gets many bad places by rounding. The repair handles them, so the grid isn't moved to avoid this.
- The evaluator must report thin parts that it might miss. The evaluator samples a cell more finely if it can't prove the cell empty and finds no surface in or beside the cell. If the surface shows up there, the report lists
  the place. In 21 of the programs this gave no false entry (the other three are near-copies). It doesn't see sheets thinner than 1.3 cells that got tunnels or holes. The thickness in the report shows those.
- **Later: fewer triangles on flat faces.** Triangles that lie exactly in one plane after rounding can be joined, so an upright box becomes 6 faces.

### Why manifold dual contouring

| Method | Sharp edges | Always manifold | Never crosses itself |
|---|---|---|---|
| [Dual contouring](https://www.cs.wustl.edu/~taoju/research/dualContour.pdf) (Ju et al. 2002) | Yes | No | No |
| Intersection-free contouring (Ju and Udeshi 2006) | Yes | No | Yes |
| Manifold dual contouring (Schaefer, Ju and Warren 2007) | Yes | Yes | No |
| Manson and Schaefer 2010 | Yes | Yes | Yes |

- **All four work on an octree,** so cells of different sizes don't decide between them.
- **The last two were [compared](../plans/2026-12-30-implicit-mesher-comparison.md#result-2026-12-30)** (2026-12-30) as prototypes on the 24 saved programs, with equal numbers of triangles
  and a rule that was fixed before.
  - **Manifold dual contouring wins on accuracy** (0.36 of the other's distance from the surface) **and on places spoiled by rounding** (155 cells against 1,136).
    Its triangles have better shapes too.
  - At the planned grid, the mesh didn't cross itself before rounding in any of the 24 programs. On four other grids there were 12 crossings in 96 runs.
  - Manson and Schaefer's method gives better results on thin sheets and on very sharp edges. Their method is also proven not to cross itself, but the proof doesn't cover rounding.
  - **Work:** no clear difference.
- **Smaller cells aren't enough against crossings.** They repaired those 12, but not one that appeared at half the cell size. This is why the repair step is needed.
- **The speed test doesn't depend on it,** since every method can use the same bounds to skip empty space.

## What a build answers

An example with invented numbers:

```
stump: built, cell 1.2 cm
size 212 x 208 x 131 cm, volume 448 l, center of mass (1.2, -0.8, 41) cm
1 piece, 1 through-hole (opening about 21 cm), no closed hollows
parts: trunk, root[0..4], arch, fungus[0..3]
measure  water below the sill: 13.1 l (mesh)
WARN     something smaller than a cell is missing near (22, 4, 128) cm, on trunk
```

- **Pictures come with it:** front, side, top and one from an angle, with a scale grid. UberTopo makes them itself, without a GPU, so that they work everywhere.
- The report is text first, and the text is short. The report lists the worst problem first. A list has a limit and states how many entries it left out.
- **Holes come with their size.** In the experiment one agent lost six builds to holes that were tiny burrs of the mesh.
- **Every number says how sure it is:** `mesh` is measured on the finished body, `sampled` can miss something smaller than the stated distance.
- **A value that can't be given** is reported with its reason, never as 0.

### Analysis tools

- **First: a larger picture** from any direction, and **sections.** Sections were used most by far, 142 of 225 calls in the runs with tools. A section gives the outline in a plane as a picture, and the extent, area and holes of each
  region as text.
- **Second: `clearance` and `thickness`,** through `measure`. Both exist for complexes.
- **Later, only when a need shows up:** explaining a point, comparing two builds part by part, profiles along an axis, sensitivity, fitting to targets, and comparing
  with a reference. Sketches of all of them are in [design-named-parts.md](../plans/2026-12-29-implicit-experiment-data/design-named-parts.md).

## Where the code goes

| Folder | Contents | Depends on |
|---|---|---|
| `implicit/lang/` | Reader of the program, and the graph it builds | litestl |
| `implicit/eval/` | Library shapes, values, slopes, bounds, shortened graphs | litestl |
| `implicit/mesh/` | Contouring into triangles with the number of their part, and their repair | `implicit/eval/`, `geom/`, `topo/` |
| `shape/implicit/` | From a mesh to a `body`, the report, and the graph op `body.implicit` | `proc/`, `implicit/` |
| `topo/query/` | Sections and measurements, for every solid object. Planned | `topo/` |
| `dcc/proc/` | The commands `ubertopo.implicit.new` and `ubertopo.implicit.set` | coredcc |

- **Everything except `dcc/` works without coredcc** (DEC-027).
- **`implicit` and not `field`,** because UberTopo already says "field" for wind, noise and other volumes.
- **The same program gives the same bits everywhere.** Functions such as sine come from litestl's `detmath`. The reader writes a tangent as sine divided by cosine, and the evaluator calculates
  powers from `detmath`'s logarithm and exponential.
- **CPU only at first.** No third-party code (DEC-002). libfive and Fidget stay references for ideas.

## In a document

A model is an object that shows a [generated block](procedural-generated-block.md), like a building. Its graph has one node, `body.implicit`.

- **The node** takes the program, its unit, two corners of its space and the smallest detail. The cells are a third of the detail. It gives the `body` and the `report`.
  Other graphs can use the same node between others.
- **A language model reads the report.** It gives the size of the cells, size, volume, pieces, hollows, and each part with its surface and extent. It warns of each thing that the mesh doesn't
  show as the program has it. The block has it in its member `texts`.
- **The commands** make such an object, or change its program and settings. Each is one undo step, which holds text and numbers. They read the program first, so a mistake in it is refused with its line and
  changes nothing.
- **The commands don't run the mesher.** The host's next `Generators::update()` runs it. What goes wrong there is in the block's member `error`, with the line of the program or the place in the model.

### After an error

With `partialResults` on, the object shows how far the mesher got ([how that works in a block](procedural-generated-block.md#partial-results)). It is an input of both commands, and off by default.

| Error | What the object shows |
|---|---|
| The mesh can't be repaired | The mesh as it was then. Triangles that cross each other or have no area are marked, with those around them |
| A solid lies in a solid, or a hollow in a hollow or in nothing | The mesh, with the whole piece marked that is in the wrong place. It may be inside another one, so cut the object open to see it |
| A body can't be made from the mesh | The mesh. The triangles that the body names are marked |
| Too many triangles | The model with the larger detail that the error proposes |
| The program gives no number somewhere | The model with such places counted as empty. The surface beside them is marked |
| Anything else, such as a mistake in the program or no surface at all | Nothing |

- Marked triangles have the material `fault`.
- **The mesher runs a second time after too many triangles or a missing number.** The second run can take longer than the first. If it fails too, the object shows nothing.

Planned next: [sections, measurements, and `measure` in programs](../plans/2026-12-31-implicit-report.md).

## Stage 1: the speed test

Plan: [2026-12-30-implicit-speed-test.md](../plans/2026-12-30-implicit-speed-test.md).

**State:** done (2026-12-30). All three limits hold.

- No surface was skipped, and the work grew 3.9 to 4.2 times when the cell was halved.
- At half the experiment's cell size the work is 3 to 13 % of sampling everything, except for the two fountains with 21 and 30 %.
- In C++ on 4 threads, all evaluations of a mesher take at most 0.57 s at the experiment's cell size and 1.63 s at half of it. Making the triangles isn't included.
  Results: [2026-12-30-implicit-evaluator.md](../plans/2026-12-30-implicit-evaluator.md#results-2026-12-30).

**The question:** can the bounds skip enough empty space in programs that language models really write?

- **Test models:** the 24 saved programs of the code runs in both pilots, at the experiment's cell sizes. The one that calculates its own volume gets the resulting number
  written in. The 12 of the first pilot are short, so the 12 of the second decide.
- **First part, counting:** a throwaway Python version of the two bounds. It counts the boxes and samples, so the machine's load doesn't matter.
- **Second part, timing:** only if the counts are good. A minimal evaluator in C++, without names, reports or commands.

**Limits,** approved by the owner before the first measurement:

| Question | Limit |
|---|---|
| Is a cell with surface ever skipped? Checked against samples on a grid twice as fine | Never, in any model |
| How much does the work (samples and bounds) grow when the cell is halved? The surface alone gives 4 times, the full space 8 times | At most 5 times, in at least 10 of the 12 models |
| How long does the slowest model take to mesh in C++ on 4 threads? | At most 10 s |

- **The counts are taken with each bound alone as well,** to see whether both are needed.

**If it fails:**

1. **Look at which formulas are to blame,** and give those a library function with a good bound, for example for grooves around an axis.
2. **If that isn't enough, restrict free formulas** to roughening a library shape by at most a stated amount: `rough(d, formula, 0.8)`. Then the shape bounds
   the space and the formula can't break it. That departs from the tested language, so it needs the owner's decision.
3. **Dense sampling stays possible** for small models. It was enough for the experiment.

## Later stages

| Stage | Contents | Done when |
|---|---|---|
| 2 | Reader, graph and evaluator with bounds. **Done:** the evaluator and the [reader](../plans/2026-12-31-implicit-reader.md) | The 24 programs give the same values as the prototype. Random programs never exceed their bounds |
| 3 | [Comparison of two meshers](#why-manifold-dual-contouring), as prototypes. **Done** | One is chosen by its results |
| 4 | [Mesher to a `body`](../plans/2026-12-30-implicit-mesher.md), with repair of crossings, names and materials. **Done.** The graph op came with stage 5 | The 24 programs and random ones give closed bodies that pass the `full` check, or an error that names the place |
| 5 | [Graph node, commands, report, partial results, sections, `measure`](../plans/2026-12-31-implicit-report.md). **Done:** the node, the commands, the report and partial results. Pictures come from the host | The numbers agree with the experiment's separate judge |
| 6 | A small check with language models on the finished system: do the untested additions help, or at least do no harm? | Agreed with the owner before it runs, since it costs money. The second pilot cost $20 for 24 runs |
| 7 | Existing bodies as shapes, noise, cells of different sizes, joined flat faces, more tools | Chosen by need |

## Not included

- Distance functions as faces of the B-rep, and exact conversion to other surfaces.
- Sculpting with brushes, voxel storage, animation and neural fields.

## Open questions

1. Where is the border with exact Booleans? Exact Booleans and implicit surfaces can both make a bracket with holes. Recommended: exact Booleans where dimensions or face IDs matter
   later, this where shapes blend or a language model writes them.
