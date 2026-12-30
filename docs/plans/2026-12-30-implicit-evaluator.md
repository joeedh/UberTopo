# Evaluator for implicit surfaces, and the timing part of the speed test

Status: **done** (2026-12-30), the limit holds, see [Results](#results-2026-12-30). The plan was [reviewed](#review-by-a-fresh-agent-2026-12-30) before, and all 9 findings were adopted. The owner approved this plan, its review, building it in the repo and timing the 12 models.

- Design: [implicit-surfaces.md](../design/implicit-surfaces.md), sections "How it is computed" and "Stage 1".
- The counting part, which passed: [2026-12-30-implicit-speed-test.md](2026-12-30-implicit-speed-test.md).

## Goal

- **Answer one question:** does the slowest of the 12 models take at most 10 s in C++ on 4 threads?
- **Keep the code that answers it.** It becomes `implicit/eval/` of the design, so it is written as library code, with tests.

## What is built

| Piece | Place | Contents |
|---|---|---|
| Graph | `source/ubertopo/implicit/eval/` | Nodes in order, constants, parameters of shapes; a check of the input (arguments come before their node, right number of parameters) |
| Shapes | same | `sphere`, `ellipsoid`, `box`, `cylinder`, `cone`, `sweep`, `extrude`, for many points at once |
| Values | same | The graph at up to 512 points in one call |
| Intervals | same | The interval of every node over one cube, and which operands can matter there |
| Shortening | same | A shorter graph for a cube, made from its parent's |
| Test program | `source/ubertopo/tests/test_implicit_eval.cc` | The checks below |
| Timing program | `source/ubertopo/tests/bench_implicit.cc`, as its own program `ut_bench_implicit` | The measurement below. `ut_bench` links parts that another session is changing |
| The 12 graphs | `source/ubertopo/tests/data/implicit/*.txt` | Exported from the Python tracer, each with 250 reference values and Python's counts of cubes |

- **New target `ubertopo_implicit`,** which depends on litestl only (`detmath`, `util`). No coredcc (DEC-027), no `geom/`.
- **The reader of the text files belongs to the tests.** The reader of the modeling language is a later stage.

- **Operations:** `x`, `y`, `z`, `const`, `add`, `sub`, `mul`, `div`, `min`, `max`, `abs`, `norm2`, `norm3`, `sqrt`, `sin`, `cos`, `exp`, `atan2`, `mod`, `lt`, `le`, `and`,
  `or`, `where`, `smooth_union` and the 7 shapes. That covers the 12 graphs. The check of the input refuses all others (`log`, `asin`, `acos`, `pow`, `floor`, `sign`).

**Not built:** the language, the mesher, names and materials, slopes, reports, commands.

## How it works

1. **Numbers are `double`.** Sine, cosine, exponential, logarithm and the angle functions come from `detmath`, because the design promises the same bits everywhere.
2. **Points are evaluated in batches,** one array for each node. Loops over a batch have no branches where possible, so that the compiler can use SIMD.
3. **Bounds are intervals only.** The counting part showed that the steepness bounds save at most 3 %. The rules are those of the counting part's variant "interval only":
   - a library shape has the value at the middle of its coordinates' box ± half that box's diagonal,
   - `x*x` is a square, and `norm` is a length,
   - `smooth_union` follows from the ends of a, b and k,
   - `atan2` jumps only where x < 0 and y can be negative or -0 (`y.lo <= 0`),
   - `mod` and `where` give the whole range when undecided.
   - Everything is widened by an allowance for rounding, relative to the largest of value, coordinates and the shape's own size.
   - **Not a number:** a node that could give NaN at a point of the cube (`sqrt` of a negative number, `div` by a range that contains 0, an angle beyond `detmath`'s limit) is marked.
     Neither it nor anything calculated from it is used to drop an operand or to skip a cube.
   - **The input check refuses** a condition of `where`, `and` or `or` that isn't a comparison, `mod` by anything but a positive constant, and an outline that repeats a vertex.
4. **Shortening.** For a cube that isn't skipped:
   - `min` and `max` lose the operand that can't win. `smooth_union` becomes the smaller operand where the two are at least k apart. `where` with a decided condition becomes one branch.
   - `sweep` loses cones that can't be nearest. `extrude` loses edges that can't be nearest, and tests the inside only with edges whose y range meets the cube.
   - Nodes that nothing needs any more are dropped.
   - **The shortened graph gives the same bits as the whole one** at every point of the cube. That makes it easy to test. The test for "nearest" has an allowance for rounding.
   - **Cubes are bounded with a margin of 2e-4 h on each side,** because the differences for slopes are taken 1e-4 h to each side of a corner, which is outside a block when the
     corner lies on its side. Without the margin a dropped edge of an outline could turn the sign there.
   - **`ellipsoid` iterates for each point on its own,** so a value doesn't depend on which other points are in the batch.
5. **Dividing.** Cubes of 32 cells are divided by 8 down to blocks of B cells, and the corners of the remaining blocks are sampled: (B + 1)³ points. B is 4, or 8 if that is faster in sum over
   the 12 models. One value of B holds for all models.
6. **Threads.** The cubes of 32 cells are the tasks, taken from a shared counter by 4 threads. Each thread has its own memory for graphs and values.

## What is timed

- **The grid** is that of the counting part: cell h of the experiment, origin `lo - 1.5037 h`.
- **All evaluations that a mesher needs,** and not only the cells' corners. The prototype of Manson and Schaefer's method takes about 14 samples for each cell near the surface:
  value and 6 differences at one corner, and one value for each of 3 edges, 3 faces and the cell. So after sampling a block, 13 more values are calculated for each
  cell that the prototype would mesh (different signs at its corners, or smallest |value| ≤ 1.5 × (largest − smallest value)).
- **And its root search:** the prototype then looks for the zero on every cut edge of a tetrahedron. That took 47 to 67 values for each cell with different signs. So 65 more
  values at points in such a cell are calculated.
- **Not timed:** placing the vertices, making and joining triangles, and rounding them. That is stated with the result.
- **Four parts are timed separately:** bounds and shortening, corners, slopes and free vertices, root search. All four count.
- **For comparison:** the time for sampling the full grid with the whole graph, from a sample of blocks.

**Limit, fixed before the first measurement:**

- **At most 10 s for the slowest of the 12 models on 4 threads, at the experiment's cell size h.** The design states the test at these cell sizes.
- **The times at h/2 are reported as well,** where the work is about 4 times as much, and it is said whether 10 s hold there too.
- The value that counts is the median of 5 runs of wall time. The best run, the processor time of all threads and the machine's load are reported beside it, because
  other sessions build on this machine. If median and best differ by more than 20 %, the 5 runs of that model are repeated, at most twice.
- **Compiler flags are the project's** (preset `clang-cl-rel`). A run with AVX2 is reported separately and doesn't count.

**Forecast of the review:** 1 to 3 s at h and 4 to 12 s at h/2 for the slowest model. More than 5 s at h would point to a flaw in the code.

## Checks

1. **Values:** at the 250 reference points of each model within 1e-9 of the model's size.
2. **Every operation and shape on its own,** with random inputs: values lie in the interval. This includes boxes at the axis, at the back of the angle, at sector borders, and flat or tiny boxes.
3. **Every node of the 12 models:** in random cubes of all sizes, sampled values lie in the node's interval.
4. **Same bits after shortening,** in random graphs and in kept blocks of the 12 models, with points in the margin too. One case is an outline with a corner 5e-5 h outside the
   cube. Batches of 1, 7 and 512 points give the same bits.
5. **Cubes:** the numbers of cubes and of kept cubes equal Python's on the levels 32, 16, 8 and 4, without the margin. Any difference is explained. This checks the intervals and says nothing about shortening.
6. **No surface is skipped:** every skipped cube is sampled with half the cell's step, at h and at h/2, **with the whole graph,** because a wrong shortening could hide itself. No wrong sign and no value outside the interval. That is too slow for ctest, so the timing program does it on request.
7. **Threads:** 1 and 4 threads give the same counts and the same checksum over all values. The checksum doesn't depend on the order of the tasks.
8. **Planted errors,** put in one at a time, and the checks must find each:
   - in intervals: half the diagonal for a shape, `atan2` without its jump, `mod` without its jump, `smooth_union` with the wrong end of k,
   - in shortening: `sweep` with the radius r instead of 2r, `extrude` without an edge that its y range needs, `smooth_union` that ignores k, a child shortened with the
     list of the wrong parent, no margin.

- **In ctest:** 1 to 5 and 7 with small samples, 1 to 2 s in Release, since the sanitizer builds are far slower.
- **Compilers:** `clang-cl` locally. The Linux and MSVC builds come with CI when the owner asks for a commit.

## Order of work

| Step | Who | Done when |
|---|---|---|
| 1. Export the graphs | main session | done |
| 2. Library and checks 1 to 5 and 8 | a fresh agent | The test program passes and finds the planted errors |
| 3. Timing program, checks 6 and 7, first measurement | another fresh agent | Table of the 12 models |
| 4. Review of the code and a repeat of the measurement | main session | Results written here |

- **A build tree of its own,** outside `build/`, since other sessions build there. At most 4 compile jobs.
- **`CMakeLists.txt` in `source/ubertopo/` and `tests/` have changes by another session.** Only lines are added, and nothing else is touched.
- **Registration:** `ubertopo_implicit` also goes into the list of the shared test library, and `data/implicit` gets `-text` in `.gitattributes`.
- **Nothing is committed** until the owner asks.

## What follows

- **At most 10 s:** the design's stage 1 is complete. Next would be the comparison of the two meshers, which the owner decides on.
- **More than 10 s:** a profile shows where the time goes. Improvements that keep the bits, such as SIMD versions of slow functions, may be tried and are reported with the first
  result. After that, the ways out in the design are put to the owner.

## Results (2026-12-30)

**The limit holds:** the slowest model takes 0.57 s at h and 1.63 s at h/2, where 10 s were allowed at h.

Medians of 5 runs on 4 threads, clang-cl, Core Ultra 9 386H, blocks of 4 cells. The last column is an estimate for sampling only the corners of the full grid, with the whole graph:

| Model | At h, s | At h/2, s | Values at h, millions | Corners of the full grid at h, s |
|---|---|---|---|---|
| q1C stump | 0.47 | 1.36 | 7.0 | 3.9 |
| q1D stump | 0.51 | 1.63 | 7.0 | 3.2 |
| q2C fountain | 0.45 | 1.24 | 12.8 | 2.4 |
| q2D fountain | 0.57 | 1.49 | 14.5 | 2.8 |
| q3C coral | 0.13 | 0.42 | 11.0 | 1.9 |
| q3D coral | 0.12 | 0.34 | 10.8 | 3.4 |
| q4C hydrant | 0.10 | 0.30 | 16.4 | 1.0 |
| q4D hydrant | 0.09 | 0.28 | 15.4 | 1.0 |
| q5C crab | 0.26 | 0.74 | 5.6 | 1.8 |
| q5D crab | 0.25 | 0.73 | 5.7 | 1.7 |
| q6C weather station | 0.03 | 0.08 | 3.5 | 1.2 |
| q6D weather station | 0.03 | 0.08 | 3.5 | 1.1 |

- **A repeat by the main session** gave the same times within 3 % for every model that takes over 0.1 s, and the same checksums.
- **Where the time goes:** root search 41 to 50 %, slopes and free vertices 31 to 40 %, corners 7 to 19 %, bounds and shortening 3 to 11 %.
- **Slow functions:** in q1D, `sin` takes 61 % of the time for values. In q2D, `extrude` takes 52 %. A SIMD version of `sin` would be the first thing to improve, if it is ever needed.
- **Blocks of 4 cells** are better than blocks of 8: 3.0 s against 5.1 s for all 12 models at h.
- **AVX2** gives the same bits. In sum over the models it saves about 23 % at h and 17 % at h/2.
- **Load:** other programs used 2 to 7 of the 16 processors.

**Checks:**

| Check | Result |
|---|---|
| 1. Reference values | Largest difference 2.1e-16 of the model's size |
| 2, 3. Intervals | About 1.2 million, all hold |
| 4. Same bits after shortening | No difference, with random graphs and all 12 models |
| 5. Cubes | Equal to Python's in all 12 models |
| 6. Skipped cubes, whole graph | 1.0 billion points at h and 7.1 billion at h/2: no wrong sign, none outside its interval |
| 7. Threads | 1 and 4 threads give the same counts and checksums. 4 threads are 3.8 to 4.1 times as fast |
| 8. Planted errors | All 9 found. `sweep` with r instead of 2r was found only after a test was added |

**Changed from the plan:**

- **A gap in the plan's shortening:** a small box can give an outline coordinates that reach outside those of the larger box, where the shortened list doesn't hold. Lists now store the
  coordinates they hold for. See [debugging/implicit.md](../debugging/implicit.md).
- **No allowance for `+ - × ÷`, `sqrt`, `min`, `max` and `abs`,** since their rounding keeps the order of numbers.

**What this doesn't show:**

- **The time for triangles:** placing vertices, joining and rounding aren't built.
- **A real root search** goes step by step in smaller batches, so it may be slower than the 65 values at once that were timed.
- **Other compilers:** the test passes locally with clang-cl and MSVC on Windows. Linux builds are left to CI. It takes 4 to 5 s in Release, more than planned. Its time under the sanitizers isn't known, so it may need the label `san_slow`.

## Review by a fresh agent (2026-12-30)

It called the design sound and asked for changes to the timing, the checks and four rules. All 9 findings were adopted.

| Finding | Change |
|---|---|
| 1. The root search on cut edges was missing, about half of the mesher's samples | Fourth timed part |
| 2. Differences for slopes leave the cube that the graph was shortened for. In a constructed case the value was +1.5 where −1.0 is right | Margin, and that case as a test |
| 3. Sampling skipped cubes with a shortened graph can hide a wrong shortening | The whole graph, and a comparison in the 12 models |
| 4. `ellipsoid` stopped when a whole batch was done, so values depended on the batch | Each point on its own |
| 5. The tolerance of 0.1 % in cube counts would let real errors pass | Equality |
| 6. NaN could come out of a node with a finite interval | Mark, and refuse in the input check |
| 7. "All operations" was undefined | List |
| 8. Separate agents for each stage, separate timing program, registration, line ends, test time, index | Adopted |
| 9. Load of the machine, and which errors are planted | Rule for repeating, list |

It also measured that shortening gives the same bits: no difference at 64,000 points in about 1,000 cubes of six models.
