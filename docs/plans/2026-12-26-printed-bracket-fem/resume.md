# Taking up the bracket plan again

Set aside on 2026-12-26, before any of it was built. The plan is
[2026-12-26-printed-bracket-fem.md](../2026-12-26-printed-bracket-fem.md); read that first. This page adds what a new
session can't get from the plan or the source: what is undecided, how to repeat the trial, and the numbers to expect.
The trial's own code was thrown away.

## Ask the owner first

None of these has been answered.

1. Is the plan approved, including the 2⁻²⁰ m grid for mechanical parts? If so, add the grid to `docs/decisions.md`
   (DEC-030 was the last entry on 2026-12-26) and change the plan's status line.
2. Can the upright be clamped between two flat blocks, as in the plan's sketch?
3. Will Gmsh and CalculiX run on the owner's Windows machine?

Already settled in DEC-030: external solvers and meshers may be run as separate programs, mechanical parts are a
supported scale, the owner will install a slicer, and the printer is a Prusa MK4. The filament is not known; the plan
assumes PETG.

Only question 1 blocks stage 1. Question 2 affects which faces get names, and question 3 affects stage 2.

## Before starting

- Check that the kernel still behaves as in the table below. The trial ran on commit `772335d`, with litestl at
  `818e036`.
- The plan has already had its review by a fresh agent. Have it reviewed again only if it changes in substance.
- Start with stage 1, the bracket and its face names. It needs neither external program.
- For the rest, on Ubuntu 24.04, `apt-get install gmsh calculix-ccx` gives the trial's versions, 4.12.1 and 2.21.

## Building the bracket

All sizes are in millimetres. The solids are `ops::box_arrays` and `ops::prism_arrays`, which take metres. The tree is
a difference whose first child is the union of the two boxes.

| Leaf | Solid | Placed at |
|---|---|---|
| arm | box 80 × 40 × 8 | 0, 0, 0 |
| upright | box 8 × 40 × 60 | 0, 0, 0 |
| arm hole | 32-sided prism, radius 5, height 12 | 55, 20, −2 |
| upright hole | the same, turned so that its axis is x (`axis = {2, 0, 1}`) | −2, 20, 42 |
| slot, only for the edit tests | box 20 × 6 × 12 | 70, 17, −2 |

- `CsgLeaf.place.offset` is in grid steps, and `BoolOptions.frame.quantum_log2` must equal the operands'.
- Every region of every operand needs a `LabelRule` with the same `name`. Otherwise the union keeps the wall between
  the boxes, and Gmsh fails.
- `BoolReport.output.sources` and `face_of` give the leaf and face that each face of the result came from.
- `ops::build_from_arrays` exists only for doubles. The trial filled a `topo::Builder<geom::Lattice>` itself, then
  called `topo::build_regions`.
- A small program built outside CMake must use the libraries' own compile flags, above all
  `-DLITESTL_WRITE_GUARD=0 -DNDEBUG` for a Release build. With other flags it hangs in `Builder::build`.

The result has 75 faces and 142 vertices with 32-sided holes, and 43 faces with 16-sided ones. Its volume is about
40,993.3 mm³ with 32 sides and 41,017.3 mm³ with 16.

## Gmsh

The input lists points, lines, then for each face its loops, a plane surface and a physical surface with the same
number. A minus sign means that a loop runs along the line backwards.

```
lc=2;
Point(1)={56.913375854492188,15.380859375,8.0003738403320312,lc};
Line(1)={1,2};
Curve Loop(76)={-159,-68,69,214};
Curve Loop(77)={-163,162,-128, ... };
Plane Surface(73)={76,77};
Physical Surface("F73",73)={73};
Surface Loop(1)={1,2, ... ,75};
Volume(1)={1};
Physical Volume("PART",1)={1};
Mesh.MeshSizeExtendFromBoundary=0;
Mesh.MeshSizeFromPoints=1;
Mesh.MeshSizeMax=lc;
```

```
GMSH_HOME=<empty folder> gmsh part.geo -3 -order 2 -nt 1 -format msh22 -o part.msh
```

In the mesh file, an element's fourth number is its physical surface or volume. Type 9 is a six-node triangle and type
11 a ten-node tetrahedron. If a surface is missing, Gmsh exits with 1 **but still writes a mesh file**.

## CalculiX

```
*NODE,NSET=ALL
1,56.9133758545,15.380859375,8.00037384033
*ELEMENT,TYPE=C3D10,ELSET=PART
1,<ten nodes, the last two swapped>
*NSET,NSET=WALL
<one held node per line, with a comma>
*NSET,NSET=LOAD
<nodes whose movement is wanted>
*MATERIAL,NAME=M
*ELASTIC
1800,0.35
*DENSITY
1.27e-09
*SOLID SECTION,ELSET=PART,MATERIAL=M
*BOUNDARY
WALL,1,3
```

The static run continues with the forces, one line per node and direction. A triangle's share goes to its three
mid-side nodes, a third each.

```
*STEP
*STATIC
*CLOAD
<node>,3,<force in N, negative is down>
*NODE PRINT,NSET=LOAD
U
*NODE PRINT,NSET=WALL,TOTALS=ONLY
RF
*NODE FILE
U
*END STEP
```

The frequency run has this instead:

```
*STEP
*FREQUENCY
4
*NODE FILE
U
*END STEP
```

Run it as `ccx -i job`, without the `.inp`, in the job's own folder. Set `OMP_NUM_THREADS`,
`CCX_NPROC_EQUATION_SOLVER` and `CCX_NPROC_RESULTS` to 1.

- **`job.dat`** holds the printed movements, the line `total force (fx,fy,fz)` and the frequencies. The frequency in Hz
  is the fourth column of its table.
- **`job.frd`** holds the movement of every node, after a line with `DISP`. A data line is ` -1`, then the node number
  in 10 columns, then 12 columns per value, with nothing between two values:
  `-1         1 2.89763E-02 1.64898E-03-2.70480E-01`. Values have six significant digits.
- **Exit codes:** 0 even when nothing holds the part. 201 when the material is missing, when the last two nodes weren't
  swapped, and also after `ccx -v`.

## Numbers to compare with

The bracket with 32-sided holes, both sides of the upright held, 20 N on the arm hole's wall, 1.8 GPa, Poisson's ratio
0.35, 1270 kg/m³. The arm's end is the average over the nodes of its end face.

| Mesh | Arm's end | First frequency |
|---|---|---|
| 6 mm | 0.4326 mm | 290.9 Hz |
| 4 mm | 0.4419 mm | 287.8 Hz |
| 3 mm | 0.4436 mm | 287.2 Hz |
| 2 mm | 0.4471 mm | 286.1 Hz |
| 1.5 mm | 0.4491 mm | not computed |
| 2 mm, only the back held | 0.4806 mm | 275.7 Hz |

At 2 mm the next three frequencies are 994.6, 1117 and 1630 Hz. That mesh has 135,237 unknowns, its mesh file is 5 MB
and its `.frd` 13 MB. The two runs took 11 s and 17 s on one thread.

For the beam, 100 × 10 × 10 mm with 20 N and 1.8 GPa, Poisson's ratio 0 gave 4.4700 mm on a 5 mm mesh and 4.4711 mm on
a 2.5 mm one. Theory, bending and shear together, gives 4.47111 mm. With a ratio of 0.35 the answer is 4.431 mm, lower
because the held end can't contract sideways.

## What the kernel did

| Test | Result |
|---|---|
| Grid steps of 2⁻¹³, 2⁻¹⁷, 2⁻²⁰, 2⁻²³ and 2⁻²⁴ m | All succeeded, with no repair |
| Moving the arm's hole from 55 to 50 mm | All 43 face IDs kept |
| Changing a hole from 16 to 24 sides | IDs are given by position, so an ID that stays can mean a different side, or a cap |
| Cutting the slot | The end's ID stays on the 17 mm piece; the 17 mm piece on the other side gets a new one |
| A column on the operands' faces | Copied to every piece, whole numbers and IDs alike, and to the walls of holes |
| The back of the upright, x = 0 | Two faces, 0 to 8 mm from the arm and 8 to 60 mm from the upright |
| Slanted cuts of the arm's end | A slightly bent face each time; Gmsh accepted it, area off by 6·10⁻⁸ |

Where coplanar faces of two operands overlap, the first leaf in tree order wins (`csg/select.cc`).
