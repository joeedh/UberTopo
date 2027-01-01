# Measurements for the plan about sharp edges

These files belong to the [plan](../2026-12-31-implicit-edges.md). The code is throwaway.

- **`prototype.diff`** changes the mesher for the experiment. Environment variables choose the variant:
  - `UT_LEAVE`: how many cells a vertex may lie outside its cell. Without it, the mesher works as before.
  - `UT_BACK`: what happens to vertices at faults. 0: nothing, 1: all the way back, 2: half the way, then half again, then all of it, 3: the repair first, and 2 only if it fails.
  - `UT_CUT`: the cutoff for weak directions, 0.05 by default.
- **`model_tool.cc`** reads a program and writes its mesh, or evaluates it at given points. Compile and link it like `bench_implicit_mesh.cc`, as `model_tool.exe`.
- **`edges.py`** measures seven shapes with known edges, each in 12 random positions. It takes a minute.
- **`models.py`** measures the 12 programs of the [trial](../2026-12-31-implicit-language-trial.md). It needs `tasks.json`, the tasks of the
  [experiment](../2026-12-29-implicit-experiment-data/tasks-2.json) and of the [trial](../2026-12-31-implicit-language-trial-data/new-tasks/tasks.json) in one list.
