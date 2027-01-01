# Implicit surfaces

Problems in `implicit/eval/` (values, intervals and shortened graphs of distance functions) and in turning such a function into a mesh. Index: [debugging.md](../debugging.md).

## The interval of an outline is wrong only in a small box

- **Symptom:** a box inside a larger one gets an interval that doesn't hold the values there. It happens only with a shortened graph, and only where the coordinates of an
  `extrude` or a `sweep` are calculated, for example after a turn or a `mod`.
- **Cause:** the graph had been shortened for the larger box, so the outline had lost the edges that couldn't matter there. The intervals of a smaller box aren't always inside those of
  the larger one: if the box is flat, the shape's coordinates may get a wider interval by another way of rounding or bounding. The inside test then ran at a point whose edges were gone.
- **Fix / technique:** each shortened list stores the coordinates for which it holds (`PartList::where`), and intervals are cut off there. That is right, because every real point of the
  smaller box is also in the larger one.
- **How to spot it:** divide random graphs several times and compare with the whole graph, with flat boxes too. One division isn't enough.

## The distance to a flat ellipsoid loses half its digits

- **Symptom:** near the middle plane of the shortest axis, the distance is wrong by about 1e-9 to 1e-6 of its size, and values fall outside their interval.
- **Cause:** the usual unknown of the search for the nearest point, t, is close to -r² there (r is the shortest half axis). The needed value t + r² is the difference of two nearly equal numbers.
- **Fix / technique:** take s = t + r² as the unknown (`ellipsoid_lanes` in `implicit/eval/shapes.cc`), and calculate the distance from a formula that has its maximum at the
  root, so that a small error of s hardly matters.
- **How to spot it:** write a test that samples points on the planes of symmetry and beside those planes, and check that the interval contains each sampled value.

## Rounding spoils a whole flat face of a contoured mesh

- **Symptom:** after rounding to the grid of 2⁻¹³ m, dual contouring gives many touching or crossing triangles on one grid position, and few on another. Moving the grid by part of a cell changes their number a lot.
- **Cause:** the border between two layers of cells runs along a flat face. The surface switches between the layers, and vertices of both are kept only 2 % of a cell from the border. At 20 to 40 grid
  steps per cell that is about one step, so rounding puts them on the same points.
- **Fix / technique:** since vertices may leave their cells, those of such a face lie on it (`test_zero_at_grid_points`). In the mesh with the old places (`safe`) it still happens. Smaller cells make it
  worse there, since they have fewer steps.
- **How to spot it:** express the places of the bad pairs in cells. You have this cause if most of the bad pairs share nearly the same whole number in one coordinate.

## A model that is minus infinity inside gets vertices far from its surface

- **Symptom:** vertices of a ball lie up to 0.48 cells from it, if its values are minus infinity inside and finite outside. The mesh is closed, and with infinite values outside everything is right.
- **Cause:** the model was cut off at its space by `max(value, distance outside the space)`. That turns minus infinity into the distance, a finite number, so the rule "an infinite slope isn't used" didn't
  apply. The slope then went over a jump and pointed in a wrong direction.
- **Fix / technique:** minus infinity stays as it is inside the space (`ClosedModel::values` in `implicit/mesh/divide.cc`).
- **How to spot it:** print the slopes at crossing points together with the six values they come from. A finite jump in the model itself still has the same effect.

## Two meshers split a few quads along different diagonals

- **Symptom:** the vertices of two implementations are equal to 1e-11 cells, but a few quads at straight edges have the other diagonal.
- **Cause:** three corners of such a quad lie on a straight edge of the shape. One diagonal gives a triangle without area. Its normal is only rounding error, and so is the answer to whether it is folded.
- **Fix / technique:** a triangle without area counts as folded, in the mesher and in `mdc.py`. So the other diagonal is taken, and both give the same triangles for all test shapes.
- **How to spot it:** compute the area of each triangle that differs between the results.

## A thin sheet of a contoured mesh can't be repaired

- **Symptom:** `clean_mesh()` refuses a mesh with `Meeting`, and the place is on a wall or a ring that is very thin. With another position of the grid the same shape may pass.
- **Cause:** the part is thinner than one grid step. After the rounding, both of its sides lie on the same grid points over a larger area. One move or one joined side can't separate them,
  and doesn't leave fewer faults. In a test with 200 sheets for each thickness and 6 steps in a cell, 46 failed at 0.06 steps, 7 at 0.6 steps, and none from 0.9 steps on.
- **Fix / technique:** none in the repair. The part has to be thicker, or the grid finer.
- **How to spot it:** compare the local thickness of the shape with the grid step. You should suspect this cause when the part at the error is thinner than one grid step.

## A fold within one fan of triangles is hidden from random tests

- **Symptom:** with the test of a change's triangles against each other taken out of `repair.cc`, none of about 14,000 random meshes had a fault after the repair.
- **Cause:** where a moved vertex folds its own fan, a triangle of the fan nearly always hits one outside the fan too, and that alone rules the change out.
- **Fix / technique:** a constructed case, `test_own_triangles` in `test_implicit_repair.cc`: a flat, L-shaped fan that can only be folded onto itself.
- **How to spot it:** take each check out for a moment and see whether a test fails.

## The repair of a contoured mesh takes minutes

- **Symptom:** `make_mesh()` hardly ends for a small model of waves or noise. With 28 cells on each axis it took 30 s, and ended with `cant_be_repaired`.
- **Cause:** a grid cell was about half as long as a wave of the surface. At that resolution the mesh crossed itself all over, with 15,600 bad pairs in one small mesh. For half of them no change helps. Each of these costs about a millisecond, and is tried
  again in every round.
- **Fix / technique:** the repair ends after 1,000 tries that found no change (`kMostHopeless` in `implicit/mesh/repair.cc`). Repairs that succeed had 8 of them at most, in 600 random graphs, 22 models and the damaged meshes of
  `test_implicit_repair`.
  Waves about three cells long can be repaired, but with thousands of changes at 3 ms each, so there is also a limit of 2,000 changes (`kMostChanges`).
- **How to spot it:** count the bad pairs, and compare your count with the counts from the experiment's models. The models of the experiment have about 100.

## Two equal faults differ in `memcmp`

- **Symptom:** `test_implicit_mesh` reports different `MeshFault`s for one thread and for four, although every number in the two faults matches.
- **Cause:** there are unused bytes between the kind and the place. An assignment from a temporary object needn't copy or clear them.
- **Fix / technique:** compare with `==`.
- **How to spot it:** look for a struct that declares a small member before a larger member.

## A surface moves by half a cell when the values are large

- **Symptom:** a box of 1 m whose formula is multiplied by 1e9 becomes 0.9 m wide. The report is clean.
- **Cause:** the search for a crossing point ended as soon as the value was below a part of the sum of the values at both ends. If one end is a billion times larger, the value at the other end already is below that.
- **Fix / technique:** take the part of the smaller value (`root_tolerance` in `implicit/mesh/contour.cc`).
- **How to spot it:** multiply the formula by a constant. The mesh must stay the same.

## A test reads garbage on Linux, but not on Windows

- **Symptom:** `test_implicit_owner` fails on Linux, at the first line of a text that is right.
- **Cause:** a reader that keeps a pointer into a `std::string` was given a temporary one, which was gone after that line. On Windows its memory happened to be untouched. The ASan job of the push tier doesn't run this test, as it is `san_slow`.
- **Fix / technique:** the constructor for temporary strings is deleted, so this no longer compiles.
- **How to spot it:** AddressSanitizer reports the fault when you run the test in an ASan build.

## The names of two flush parts are speckled

- **Symptom:** two parts with names have faces in the same plane, and `find_owners` gives single points of the shared face the name of the second part. Without a turn, the whole face has the first name.
- **Cause:** the values of both parts should be equal there, and then the first part counts. After a turn they differ in the last digits, so rounding decides. In a test with two boxes turned about
  two axes, 5 % of 40,000 points got the second name.
- **Fix / technique:** none in `find_owners`: it compares exactly, as the values do. Whoever names faces has to smooth it out over neighboring faces, or the parts have to overlap instead of being flush.
- **How to spot it:** compare the values of both parts at such a point. They differ only in the last digits.

## A function of a program returns the value of another function

- **Symptom:** in the modeling language, `return [f(x) for x in l]` gives the last `f(x)` instead of the list, or a false error such as "a list is needed here, not one number for each point".
- **Cause:** the interpreter calculated a `return` straight into the member that holds the result of the function that ended last. The list was put there first, and then each call of `f` replaced it.
- **Fix / technique:** `return` calculates into a local value and stores it at the end (`implicit/lang/run.cc`).
- **How to spot it:** assign the value to a name and return the name. If that works, something writes to the result too early.

## Sharp edges at an angle to the grid are jagged

- **Symptom:** the edges of a turned box or the ridge of a turned profile look like a saw, while a box along the axes is clean. Up to 0.6 cells of a 90° edge and 0.8 cells of a 62° ridge are missing, and
  smaller cells don't change that. Single vertices can also lie up to 0.3 cells beyond a flat face.
- **Cause:** the mesher kept each vertex 2 % inside its cell, also if the edge runs just outside.
- **Fix / technique:** vertices may lie up to a cell outside their own ([plan](../plans/2026-12-31-implicit-edges.md)). The mesher also makes a second mesh with the old places. Where the repair fails or
  drops a piece, vertices go back towards them, and as a last resort the whole second mesh is used (`clean_mesh` with `safe` in `implicit/mesh/clean.cc`).
- Edges can stay jagged for two reasons. The angle may be under about 25°, where `solve_planes` drops the directions that the planes barely constrain. The mesher may also have used the second mesh. Then `MeshReport::dropped_pieces`
  is often more than 0.
- **How to spot it:** measure the distance from points on the true edge to the mesh, in cells. Checking only the vertices hides it, because they lie near the surface on both sides of the edge.

## A mesh depends on the number of threads only at equally long diagonals

- **Symptom:** some quads of a mesh have the other diagonal with another number of threads, or from run to run. All vertices are the same.
- **Cause:** if both diagonals are equally good and equally long, the keys of the vertices decide. The mesh had no keys, so the code read past the end of an empty `Vector`, whose `operator[]` doesn't check the index.
- **Fix / technique:** both meshes use the keys of the first one (`QuadSplitter` in `implicit/mesh/contour.cc`).
- **How to spot it:** for a quad that differs between the runs, print the value of each diagonal. If they are the same in both runs, the decision uses something else. AddressSanitizer finds it at once.
