# Measurements for the plan about reports and sections

These files belong to the [plan](../2026-12-31-implicit-report.md). The code is throwaway, and was run from a folder next to that of the
[measurements for the edges](../2026-12-31-implicit-edges-data/README.md), whose `models.py` it imports as `md`.

- **`measure_tool.cc`** meshes a program, makes the body, and writes the lengths of rays through it, as found by `topo::thickness`. Compile and link it like `bench_implicit_mesh.cc`.
  The times of the rolling balls in the plan come from an earlier state of it, with `ThicknessMethod::Ball`.
- **`go.py`** runs it on the 12 programs of the [trial](../2026-12-31-implicit-language-trial.md).
- **`rays.py`** filters the rays and prints the least thickness of each program.
- **`sec.py`** cuts 15 sections from each mesh and compares them with the program, sampled in the same plane.
- **`gaps.py`** prints the least gap between the regions of sections through the stag.
- **`patches.py`** finds the least thickness that holds over a patch of one cell's area, for three angles of the filter, and the sections at the two half steps next to z = 0.
- **`holes.py` and `holes_rerooted.py`** are the reviewer's trial of finding the size of through-holes with loops over a spanning tree.
- **`shapes.py`** makes the simple shapes for those two, and is the reviewer's first trial of thickness on plates, tubes, bowls and wedges.
- **`ties.py`** cuts sections exactly through vertices, with the rule that none lies in the plane, also on turned models.
- **`scene_tool.cc` and `scene_go.py`** measure what the [research on scene objects](../../research/implicit-scene-objects.md) reports: graph runs, memory, and rays against the mesh and the program.
- **`run_tool.cc`** is `scene_tool.cc` with ids from the graph. The times of step 1 come from it.
