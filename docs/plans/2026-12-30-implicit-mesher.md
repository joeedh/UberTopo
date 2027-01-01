# Plan: mesher for implicit surfaces in C++

Stage 4 of [implicit-surfaces.md](../design/implicit-surfaces.md). Status: **built** (2026-12-31), see the [result](#result-2026-12-31).

## Result (2026-12-31)

`make_implicit_body` (`shape/implicit/implicit_body.h`) turns a graph into a closed body with names and materials, or gives an error with its place.

**Tests**

- **Before the rounding,** all 24 models have the same triangles as `mdc.py`, and vertices within 7e-14 cells. clang-cl, MSVC and gcc write the same bytes.
- **After the repair,** 22 models on 5 grids have no fault left and pass `check_body`. So do the 141 meshes of the [prototype's test](#test-of-the-repair).
- **Random graphs:** none of 3,600 gave a body that fails the check. 14 ended with an error of the repair, against 2,677 bodies (0.5 %).
- **All planted errors were found,** some only after the tests were improved.

**Times** of the 12 models of the second pilot, on 4 threads of a machine that was also doing other work:

| What | Target | Slowest model |
|---|---|---|
| Up to the finished body | 5 s | 2.1 s |
| The same with the full check | 7 s | 4.4 s |
| Memory | 1 GB | 390 MB |
| Repair, share of the time | 10 % | **21 to 38 %, missed** |
| q2C at half the cell size (822,000 triangles) | None | 8.3 s, 890 MB |

- **The repair misses its target,** because the whole mesh is searched twice for bad pairs, on one thread. That takes up to 0.6 s. The changes themselves take milliseconds.
  The total is well below its target, so nothing was made more complicated.
- **Most of the time goes into `build_body`,** about 1 s for 220,000 triangles.

**What differs from the plan**

- **36 sign cases need the correction** of step 3. The plan first said 18.
- **The search for small things** stops after 500,000 cells plus twice the number of crossings, and the report says so.
- **The repair gives up after 1,000 tries that found no change.** Without that, a formula made of noise took 30 s to fail. Repairs that succeed had at most 8.
  It also gives up after 2,000 changes, which take a few seconds. The test models need 28 at most.
- **A cut by something without a name** asks for the part that was cut, and ignores the names of tools on that way. By the plan's rule, `cut(cut(wall, part(bore)), slot)` had no name near the bore.
  At the border of the model's space the same rule holds.
- **`std::thread` instead of litestl's pool:** a generator that runs on the pool would wait for its own workers.

**Known limits**

- **Parts thinner than one grid step** (0.12 mm) may be refused. If such a part is a separate piece, it may be left out instead, and the report then has its box.
- **Flush faces of two named parts** in a turned model can get single triangles with the other part's name, since rounding decides there. Parts that overlap don't have this problem.
- **A finite jump in a formula** can move vertices by up to half a cell.

## Goal

- **Input:** a distance function as a graph (`implicit::Model`), the box it has to lie in, the cell size, and meters for each unit.
- **Output:** a closed `body` on the grid of 2⁻¹³ m, with names and materials of parts, or an error that names the place.
- **Method, decided by the owner:** manifold dual contouring (MDC), then a repair of the finished mesh.

**Not included:**

- The reader of the Python-like language. Tests give graphs directly, as those of the evaluator do.
- The graph op. Its input is the text of a program, so it comes with the reader. This plan makes the function that the op will call.
- The report, pictures and `measure` (stage 5). Cells of different sizes and joined flat faces (stage 7).

## What was tried before this plan

All of it on the 24 saved programs, with prototypes.

| Question | Answer |
|---|---|
| Is MDC good enough? | Yes, see the [comparison](2026-12-30-implicit-mesher-comparison.md#result-2026-12-30). `prototype/mdc.py` is the reference |
| Can small local changes repair every bad place? | Yes, see [below](#test-of-the-repair) |
| Is the existing body builder fast enough? | Yes: `build_body` takes 0.9 s for 180,000 triangles, the full check another 1.3 s. Both grow in proportion to the triangles, and use up to 1.5 KB for each |
| Can the Boolean engine repair a mesh? | Yes, but a whole mesh of 180,000 triangles takes 8 to 11 s. Small patches take milliseconds, but 2 of 30 runs failed |
| Does the design's warning "something small may be missing" work? | Not as written. It would list places in 17 of the 24 models where nothing is missing, 130 in one of them. With finer samples in the listed cells there are none in the 21 models tried |

## Decisions

1. **Repair by local changes, without the Boolean engine as a second way.** Nothing was ever left for it. It can be added if real models need it.
2. **The grid isn't moved to suit flat faces.** The design asks for it, because one unlucky position gave 452 bad cells. The repair fixed all of them, so moving the grid would only add work.
3. **The full check of the body is optional in use and always on in tests.** Instead, the mesher always repeats its own exact search for bad pairs on the finished mesh.
   That finds the same faults in about a sixth of the time. `build_body` alone doesn't refuse surfaces that cross.
4. **The mesher may use `topo/`,** for its tree of triangles and its quick test. The design allowed only `geom/`.
5. **The repair doesn't flip sides.** The first prototype did, but moving corners and collapsing sides is enough. That is less code, and the borders between parts shift less.
6. **Marks for parts go into the graph now,** so that names and materials can be tested before the reader exists.

## Where the code goes

| Files | Contents |
|---|---|
| `implicit/mesh/mesher.h`, `mesher.cc` | The function, its options, result, report and errors |
| `implicit/mesh/divide.h`, `.cc` | Dividing space into blocks of 4 cells, on threads |
| `implicit/mesh/cycles.h`, `.cc` | Which sides of a cell belong to one vertex, and the correction of the 36 cases |
| `implicit/mesh/contour.h`, `.cc` | Crossing points, vertices, triangles |
| `implicit/mesh/bad_pairs.h`, `.cc` | The exact test for a pair of triangles, and the search through a whole mesh |
| `implicit/mesh/repair.h`, `.cc` | The repair |
| `implicit/mesh/pieces.h`, `.cc` | Pieces, their volumes, and which lies in which |
| `implicit/eval/owner.cc` | Which part owns a point |
| `shape/implicit/implicit_body.h`, `.cc` | From triangles to a `body` |

- **Target `ubertopo_implicit_mesh`:** links `ubertopo_implicit` and `ubertopo_topo`. `ubertopo_shape` links it. Nothing includes coredcc (DEC-027).
- **`ubertopo_implicit` stays free of the rest of UberTopo.**

```cpp
struct MeshOptions {
  double lo[3], hi[3];       /* the space of the model, in its units */
  double cell;
  double meters_per_unit;
  int threads = 1;           /* the result doesn't depend on it */
  int64_t most_triangles = 1'000'000;
};
struct TriangleMesh {
  Vector<geom::Point<Lattice>> vertices;
  Vector<uint32_t> corners;                 /* 3 for each triangle */
  Vector<uint64_t> vertex_keys, face_keys;  /* cell and cycle, or grid edge and half; the same if other places change */
  Vector<int32_t> owner;                    /* a part for each triangle, or -1 */
  Vector<int32_t> piece;                    /* a connected surface for each triangle */
};
bool make_mesh(const Model &, const MeshOptions &, TriangleMesh &, MeshReport &, MeshFault &);
```

## Steps

### 1. Divide space

- **As in `bench_implicit.cc`:** cubes of 32 cells are divided down to blocks of 4. A cube whose interval has no 0 is skipped. The others get a shorter graph.
- **The grid** begins at `lo - 1.5037 cell`, as in all tests so far.
- **The box closes the surface.** The mesher takes `max(f, distance outside the box)`, with the distance along the axis that is furthest outside. A cube that is completely inside the box needs
  only f. If the box and not f decides at any crossing point, the report says that the model was cut off at its box.
- **Samples:** the 125 corners of each block. A value of 0 counts as outside.
- **Threads** take cubes from a shared counter. Each block's results are kept apart and sorted by the block's place afterwards, so the result is the same with any number of threads.

### 2. Crossing points

- **Each grid edge belongs to the cell at its lower end.** So each crossing is calculated once, in one block, with that block's graph.
- **Root search** as in `common.py`: regula falsi and bisection in turn, in batches, to 1e-7 of the two values. While one end has an infinite value,
  the search halves the interval and stops only by its length.
- **Slope:** differences of 1e-4 cell in both directions. The block's box has a margin of 2e-4 cell, so its graph holds there. A slope that is 0, infinite or not a number isn't used.
- **A value that is not a number** at a grid corner or in the root search is an error with its place.

### 3. Vertices

- **Cycles** follow the rule in `mdc.py`, as a table with 256 × 64 entries that is calculated once. The correction of the 36 cases looks at the neighbors across a face, and repeats until nothing changes.
- **Placement:** the point nearest to the tangent planes at the cycle's crossings, solved from their mean. Eigenvalues below 0.05 of the largest are left out. The vertex stays 2 % inside its cell.
  Changed on 2026-12-31: it may lie up to a cell outside, and [goes back](2026-12-31-implicit-edges.md) where that can't be repaired. That plan also changed the choice of diagonals.
- **The solver is our own,** for symmetric 3 × 3 matrices, with Jacobi rotations in a fixed order. So every compiler gives the same bits.

### 4. Triangles

- **One quad for each grid edge with a change of sign,** divided along the diagonal that `mdc.py` would take. Its two values for each quad are taken from the whole graph,
  since the middle of a diagonal can lie in another block. They include the box, like all others. That costs about 0.1 s in the slowest model.
- **Too many triangles:** the number is known after step 1. Above the limit the error states the smallest cell that would fit.

### 5. Rounding and repair

- **Round** each vertex to the nearest grid point. Nothing else is cleaned up.
- **Find the faults:** pairs of triangles that meet where they have no common corner or side, and triangles whose corners lie on one line. `TriangleTree` finds the
  pairs, `surely_apart` settles most of them, and an exact test made of `segment_triangle_meet` and the exact predicates decides the rest.
- **Repair the first fault, in order of triangle numbers.** Try these changes at its corners:
  - move a corner to one of its 26 neighbors on the grid,
  - collapse a side to either end or its middle, if the mesh stays manifold.
- **No corner ends up further than half a cell** from where it was.
- **Choose:** among the changes that clear all faults connected with this one, the one that sweeps the least volume. If there is none, the one that leaves the fewest faults.
  A change must leave fewer faults than before, so the repair always ends.
- **Triangles that the repair has changed** are kept in a short list beside the tree, since `TriangleTree` can't be updated.
- **At the end, after step 6, the whole mesh is searched again.** So an error in the repair's bookkeeping can't go unnoticed.
- **What is left is an error** with the place in the model's units, the number of faults there, and the advice to try another cell size.
- **Reference:** `prototype/repair.py` and `pairs.py`. Their arithmetic isn't copied: swept volumes need 128 bits for large cells.

### 6. Pieces

Repaired triangles don't cross, but a small piece can still be wrong: one false bubble in the tests was rounded flat and came back turned inside out.

- **Signed volume of each piece,** exact, with `SignedVolume<Lattice>` from `topo/face_volume.h`.
- **A piece is removed** if its volume is 0, or has another sign than before the rounding. The report counts them.
- **Nesting:** which piece lies directly in which, by an exact count of crossings (`geom/segment_tri.h`) for one vertex. Boxes rule out most pairs.
- **Solid and hollow pieces must alternate.** A piece that breaks this is a solid directly inside a solid, a hollow in a hollow, or a hollow in nothing. It is removed if it is smaller than a cell.
  Otherwise it is an error with its place. `build_body` accepts a solid inside a solid, so this step is the only guard.

### 7. Something small may be missing

- **Which cells:** those that have no change of sign in themselves or their neighbors, but can't be proven empty by the bounds, divided down to one cell.
- **They are sampled at a quarter of a cell.** Only if the sign changes there is the place listed. Cells that touch each other are one place.
- **Tested:** nothing listed in 21 models, at the cell size h and at half of it (three near-copies of others were left out). Balls with a radius of 0.2 cells or more that had vanished were all listed. Of those with 0.1 cells, a third.
- **Cost:** 0.02 to 1.5 s on one thread at h. The two fountains are by far the slowest.
- **What it doesn't see:** tunnels in a wall thinner than 1.3 cells, and small things right beside another surface. The thickness in the report of stage 5 will show thin walls.

### 8. Names and materials

- **A new operation `mark`** with the number of a part. It passes the value on.
- **Who owns a triangle:** the owner at the crossing point of its grid edge, which lies on the surface. So both triangles of a quad have the same one.
- **The rule, node by node:**
  - `mark`: its own part, unless its argument already has one. So a name for the whole doesn't erase the names of its parts.
  - `min`, `max`, `smooth_union`, `where`: the operand that decides the value there.
  - **A cut by something without a mark** belongs to the part that was cut:
    - A node acts as a cut if it is a `max` under an even number of minus signs, or a `min` or `smooth_union` under an odd number. The library's `smooth_cut` is `-smooth_union(-d, tool)`.
    - If its deciding operand has no owner, the other operand's owner is taken, but only if that mark is reached through an even number of minus signs. Otherwise the mark belongs to a tool.
    - A minus sign is the second operand of `sub`, or a factor that is a negative constant.
  - Other calculations: the first operand that has an owner. If two have different ones, the report says so.
- **Evaluated with the whole graph,** since a shorter one may have dropped the part that was cut. It is one point for each quad, and only for graphs with marks.

### 9. The body

- **One face for each triangle,** with its name in `sem.class` and its material in `mat.name`. Triangles without an owner get the model's name and material.
- **Ids:** derived from an id that the caller gives and from the cell or grid edge. A change in one place of a model keeps the ids elsewhere, as long as the grid stays.
- **Spaces:** one solid space for each solid piece, and one empty space for each closed hollow. Their ids come from the smallest vertex key of the piece.
  `build_body` checks them.
- **Then `build_body`,** and `check_body` if the caller asks for it.

## Limits and errors

| Error | When |
|---|---|
| Cell too small | Fewer than 6 grid steps (0.733 mm). The models of the experiment had 11 or more |
| Cell too large, or the model too far from the origin | More than 2¹⁶ steps (8 m) for a cell, or a coordinate beyond 2²⁶ steps (8,192 m), the range of a body |
| Grid too large | More than 2²⁰ cells along an axis, or 4 million cubes of 32 cells to begin with. Without this limit, a mostly empty space of 1 km with cells of 5 cm takes up to 22 minutes |
| Too many triangles, or too many blocks | A million triangles need about 1.5 GB as a body. For blocks the limit is 4 million: the formula has no useful bounds |
| Nothing there | No change of sign anywhere |
| Not a number | At a sampled point |
| Can't be repaired, or nested wrongly | With the place |

## Tests

| Test | Contents |
|---|---|
| `test_implicit_mesh` | Cycles of all 256 × 64 cases against the rule. Test shapes against the prototype: equal triangles, vertices within 1e-6 cells. Box, ball and hollow ball with exact pieces, spaces and volume. A surface that reaches out of the box. Infinite values. 1 and 4 threads give the same bytes |
| `test_implicit_repair` | The pair test against `topo::validate` and by brute force on small meshes. Random meshes with damaged vertices. Cells of 6 steps, and of 2¹⁶ steps far from the origin. All kinds of wrong nesting |
| `test_implicit_owner` | Small graphs with the owner written by hand, built like the library's `union`, `cut`, `smooth_cut`, `intersect` and `fade`, also inside each other, and the 8 cases of the review |
| `test_implicit_mesh_smoke` | One model with coarse cells and the full check, about 1 s under a sanitizer |
| `test_implicit_models` | The 12 models of the second pilot and the 10 different ones of the first, on 5 grids: `check_body` finds nothing, and the numbers of triangles and pieces and the Euler characteristic agree with the prototype before the rounding |
| `test_implicit_random` | Random graphs: a clean body or an error, at most 1 in 100 an error of the repair |

| Tests | Label | Where they run |
|---|---|---|
| `test_implicit_mesh`, `_repair`, `_owner` | `san_slow` | On every push in release builds, at most 5 s each. Under sanitizers in the scheduled full runs |
| `test_implicit_mesh_smoke` | None | Everywhere |
| `test_implicit_models`, `_random` | `long` | In the scheduled full runs, release builds |

- **`test_implicit_eval` gets the label `san_slow` too.** It takes 10 to 20 s in each sanitizer job of a push, and those jobs are over their time already.
- **Planted errors,** each of which must be found: no correction of the 36 cases, one vertex for each cell, the rule differs between neighbors, a quad turned, no link condition,
  a change's own triangles not tested, changed triangles missing from the list, no sign check for pieces, a hollow without its own space, owner by the shorter graph, blocks in the order in which they finish.
- **Models of the first pilot:** they are added to `tests/data/implicit/`, about 220 KB.

## Targets

| What | Target | Expected |
|---|---|---|
| Slowest of the 12 models at the experiment's cell size, on 4 threads, up to the finished body | 5 s. The design allows 10 s | 2.5 s |
| The same with the full check | 7 s | 4 s |
| Repair, share of the time | 10 % | 2 %, if a place takes a few milliseconds |
| Faults left in the 22 models on 5 grids | 0 | 0 |
| Memory in the slowest model | 1 GB | 300 MB |

If a target is missed, the result is reported to the owner before anything is made more complicated.

## Order of work

Each stage gets a fresh agent with a short brief, and its own commit.

1. **Steps 1 to 4:** the mesh before the rounding, compared with the prototype.
2. **Steps 5 and 6:** rounding, repair, pieces.
3. **Steps 7 and 9:** the body, the limits and errors, the list of small things.
4. **Step 8:** marks.
5. **Measuring:** all models at h, two of them at h/2, five grids. The results go into this document, and what was learned into the design and `docs/debugging/implicit.md`.

- **Local tests** stay under 10 minutes an hour. The full set of builds runs on GitHub.
- **Then a review of the code,** and a pull request if the owner asks for one.

## Test of the repair

**`prototype/repair.py` repaired every fault in 141 meshes** (2026-12-30), with nothing done between rounding and repair:

| Meshes | Number | Bad pairs | Collapsed triangles | Changes | Left |
|---|---|---|---|---|---|
| 22 models at h, 5 grids | 110 | 3,480 | 173 | 611 | 0 |
| q1D and q2C at h/2 | 2 | 688 | 93 | 165 | 0 |
| 15 models, scaled down to 6 steps in a cell | 15 | 7,563 | 1,207 | 1,118 | 0 |
| 7 test shapes at 12 and 6 steps in a cell | 14 | 1,043 | 472 | 346 | 0 |

- **For the models, the result was checked apart from the repair,** with the crossing test in C++ and the measures of the comparison. All stayed manifold, with the same Euler characteristic and number of pieces.
  The volume changed by at most 0.005 %.
- **No corner had to move more than half a cell.**
- **At 3 steps in a cell** a thin sheet kept 8 collapsed triangles, which is why the limit is 6.
- **An earlier version with flips and without the limit of half a cell** repaired 5,036 places in 267 meshes. Among them were vertices that weren't kept in their cells, and cells of 1 to 3 steps.
- **Not tested:** cells of different sizes, and how far the borders between parts shift.

## Review of the code (2026-12-31)

By an agent that hadn't seen how the code was written. It ran about 2,700 random formulas of its own, with infinite values, constants up to 1e12 and places far from the origin. All 1,178 bodies passed the full check, and at 340,000 points the inside of the body matched the formula, except for single points near repairs.

| Finding | Change |
|---|---|
| 1. If the values on the two sides of the surface differ by a factor of 1e6 or more, the surface lies in the wrong place, by up to a cell, and nothing says so | The tolerance of a crossing point comes from the smaller value |
| 2. `test_implicit_random` failed, because its formulas have parts and the test gave them no names | Names. This was already fixed when the review ended |
| 3. A formula with waves as fine as the cells is repaired for minutes: 78,506 changes in 276 s | At most 2,000 changes |
| 4. A plate of 10 x 10 cells that is thinner than a grid step is left out and counted as a bubble | The report has the box around the widest piece that was left out |
| 5. Wrong options: fewer than 2 triangles, negative cells with negative units, thousands of threads | Handled |
| 6. Four planted errors passed all tests: no margin around a block, no tolerance at the border of the space, no check of joined vertices, and a smaller box in the search for nested pieces | Tests for the first three. The box was larger than needed, so that code is gone |

**CI found one more mistake:** `test_implicit_owner` read a string that no longer existed, which only failed on Linux.

**Not checked:** memory use near the limits, and the names against a calculation of the reviewer's own. The `long` tests don't run under sanitizers.

## Review by a fresh agent (2026-12-30)

It found no reason to change the method. All findings were adopted.

| Finding | Change |
|---|---|
| 1. The rule for owners gave wrong names for `smooth_cut`, for a cut by a union of a marked and an unmarked tool, and for a union written with minus signs. The planned second implementation would have repeated the mistake | New rule, right in all 8 cases of the review. Cases written by hand |
| 2. 64 bits aren't enough within the stated limits, and the range of a body is 2²⁶ steps | 128 bits, existing exact functions, new limits, a test with large cells far away |
| 3. Flips aren't needed | Left out, and the prototype tested again without them |
| 4. A mistake in the repair would pass `build_body`, and `TriangleTree` can't be updated | Search through the whole mesh at the end, list of changed triangles |
| 5. `long` tests never run under sanitizers, and those jobs are over their time | New labels, a smoke test |
| 6. No limit for a huge empty grid | Limits on cells and cubes |
| 7. An infinite value ends the root search at its first guess | Rule for infinite values. What isn't a number is an error, except in slopes |
| 8. A model cut off at its box wasn't always reported | Reported by who decides at the crossing points |
| 9. Hollows in nothing, ids of spaces, diagonals at the box, and a wrong number of meshes (285, really 267) | Adopted |

**It also confirmed** that each crossing edge lies in a sampled block, that `build_body` accepts nested pieces with the right spaces, that jumps in a formula cause no trouble, and that fused multiply-add is switched off in all builds.
**It didn't check** the speed of the mesher, which doesn't exist yet, or other compilers.
