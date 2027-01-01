# Measurements for the plan about sharp edges

These files belong to the [plan](../2026-12-31-implicit-edges.md). The code is throwaway.
The two diffs are for the mesher at commit `35149021`, before this change. The tools also work with the finished mesher, which ignores the variables. The numbers in the plan's outcome come from them.

- **`prototype.diff`** changes the mesher for the experiment. Environment variables choose the variant:
  - `UT_LEAVE`: how many cells a vertex may lie outside its cell. Without it, the mesher works as before.
  - `UT_BACK`: what happens to vertices at faults. 0: nothing, 1: all the way back, 2: half the way, then half again, then all of it, 3: the repair first, and 2 only if it fails.
  - `UT_CUT`: the cutoff for weak directions, 0.05 by default.
- **`model_tool.cc`** reads a program and writes its mesh, or evaluates it at given points. Compile and link it like `bench_implicit_mesh.cc`, as `model_tool.exe`.
- **`edges.py`** measures seven shapes with known edges, each in 12 random positions. It takes a minute.
- **`models.py`** measures the 12 programs of the [trial](../2026-12-31-implicit-language-trial.md). It needs `tasks.json`, the tasks of the
  [experiment](../2026-12-29-implicit-experiment-data/tasks-2.json) and of the [trial](../2026-12-31-implicit-language-trial-data/new-tasks/tasks.json) in one list.
- **`prototype-2.diff`** is the reviewer's version, also against the unchanged mesher. It has more variables. Draft 2 of the plan is
  `UT_LEAVE=1 UT_BACK=4 UT_TIE=.01 UT_SAFE=1 UT_REDO=1 UT_ROUNDS=5`.
  - `UT_TIE`: the new choice of diagonals, and how close the two have to be. Alone, it is step A.
  - `UT_BACK=4`: go back near the place that failed. `UT_ROUNDS`: how often at most.
  - `UT_SAFE`: a dropped piece counts as a failure, and signs come from today's mesh. `UT_REDO`: the restart repeats the diagonals.
  - `UT_FOLD=1`: draft 1's rule against folded triangles, which was dropped.
- **`random_tool.cc`** meshes the random graphs of `implicit_random.h`.
