# Measurements for draft 2

- **The plan:** [2026-12-27-bent-faces.md](../2026-12-27-bent-faces.md).
- **How:** a throwaway version of `triangulate`, of the tolerance and of "split and move", with a program on the editor in `double`. A RelWithDebInfo build with clang-cl on Windows.
  None of the code is in the commit.
- Everything here was run for this draft, unless it says otherwise.

## The diagonal

- **The rule in detail:** each corner p becomes p + 0.05 (p · w) w, with w = (0.7845, 0.5217, 0.3352). The triangulation is the constrained Delaunay one of those points, reached by
  flipping diagonals from the present triangulation. Each flip is checked exactly.

### Twisted by 45°: volume divided by the right one

| Shape | Diagonals | 1 band | 4 | 16 | 64 |
|---|---|---|---|---|---|
| Box 4 × 4 × 4 | bent faces | 1.1381 | 1.0586 | 1.0160 | 1.0041 |
| | the rule | 0.9024 | 0.9936 | 0.9996 | 1.0000 |
| | alternating | 1.1381 | 0.9936 | 0.9996 | 1.0000 |
| Plate 10 × 4, thickness 1 | bent faces | 1.4032 | 1.1318 | 1.0344 | 1.0087 |
| Plate 10 × 4, thickness 0.2 | bent faces | 3.2653 | 1.6455 | 1.1636 | 1.0410 |
| Plate 10 × 4, thickness 0.05 | bent faces | 10.332 | 3.5952 | 1.6539 | 1.1636 |
| All three plates | the rule | 0.9024 | 0.9936 | 0.9996 | 1.0000 |
| Plate, thickness 0.05 | alternating | 10.332 | invalid | invalid | 1.0000 |
| Three-sided bar | bent faces | 1.3106 | 1.1062 | 1.0279 | 1.0071 |
| | the rule | 0.7663 | 0.9560 | 0.9902 | 0.9976 |
| | alternating | 1.3106 | 0.9936 | 0.9996 | 1.0000 |
| Five-sided bar | bent faces | 1.0736 | 1.0408 | 1.0115 | 1.0029 |
| | the rule | 0.8681 | 0.9841 | 0.9972 | 0.9994 |
| L-shaped wall, 0.2 thick | the rule | 0.9024 | 0.9936 | 0.9996 | 1.0000 |

- The plate of 0.05 gave the same numbers with its base turned by 30° and 45°, and with the axis 5 units away. In that last case the bent faces were right too.
- 40 random turns of the base with 4 bands: square and plate always 0.9936, three sides 0.9560 to 1.0311, five sides 0.9841 to 1.0030.
- A stretch of 1 %, 20 % or 100 % gave the same ranges as 5 %.
- Always cutting from the lowest corner did as well for rectangles. It says nothing about faces with more corners.

### Do the two sides of a plate match?

| Plates | Today's folds | The rule |
|---|---|---|
| 3 × 3 squares, tilted and turned by multiples of 15° (1,296 plates) | 321 plates with a mismatch | 0 |
| Discs with 12 corners, the same turns (1,296) | 687 | 0 |
| Flat, tapered, sheared or round walls in random directions (200 each) | 0 | 0 |
| Wedge, sides 5° apart, random directions (3,200 squares) | 160 squares | 112 squares |

- **What a mismatch costs:** a roof slab of 6 × 6 × 0.05, tilted by 35°, turned by 30° and twisted by 20°, at 20 places. Volume divided by the right one:

  | Squares | Split along today's folds | The rule |
  |---|---|---|
  | 1 × 1 | −5.861 to 7.820, some invalid | 0.980 |
  | 4 × 4 | 0.890 to 1.080, some invalid | 0.999 |
  | 12 × 12 | 0.995 to 1.001 | 1.000 |

### Curved plates, 8 × 8 squares, 0.02 thick

| Shape | Bent faces | The rule |
|---|---|---|
| Dome | 1.357 | 0.994 |
| Saddle | 1.791 | 0.999 |
| Waves | 1.860 | 0.955 |

- "Right" is the area of the curved surface times the thickness. The 4.5 % in the waves comes from the coarse grid: with 32 × 32 squares it is 0.3 %.

## Splitting

- **Holes:** 2,000 random prisms with 0 to 4 holes in each end. All were split, with the exact number of triangles, valid, the volume the same to 1.1e-15, and undo and redo exact.
- **Bent faces:** 300 random boxes with 3,000 bent faces. The volume was the same to 6.7e-16.
- **Moving a bent shape,** a box with one top corner raised by 2, 300 random moves and 300 turns about z. The table has how many changed the volume:

  | Base turned by | Moved | Turned | The same after the split |
  |---|---|---|---|
  | 0° | 0 | 145 | 0 and 0 |
  | 45° | 106 | 170 | 0 and 0 |
  | 30° | 161 | 141 | 0 and 0 |

- **A plate split first, then twisted,** then turned and moved 300 times: none refused, and the volume changed by 3.3e-11 at most.
- **Values:** a prism with 7 sides and 3 bands gave 52 triangles. All values on faces, sides and corners were right.
- **A value on the inside of a box** (a region column) went back to its default after one face was split. The solid mark was kept.

| Faces | Split | Undo | Redo | Undo data |
|---|---|---|---|---|
| 5,200 | 3.6 to 4.1 s | 0.03 s | 0.7 s | 5.8 MB |
| 20,400 | 16.3 to 17.6 s | 0.15 s | 2.9 s | 24.0 MB |
| 1 face with 100 corners | 0.09 s | | | 0.1 MB |
| 1 face with 1,000 corners | 7.5 s | | | 0.9 MB |
| 1 face with 4,000 corners | 124 s | | | 3.7 MB |

- For 5,200 faces: finding the triangles 0.02 s, cutting 0.5 s, the check for crossing faces 3.1 s.
- `set_positions` on all corners of the same mesh: 2.2 s as squares, 3.2 s as triangles.

## The tolerance

- **Turning a plate by its corners:** squares of 0.01, 1 and 100, at up to 100,000 from the origin, in the 11 combinations that could be built. Every turn was refused today, and none with the
  tolerance. Every twist was refused in both cases.
- 10 plates of each kind were turned 100 times more: none refused, all valid, at most 8.3 rounding steps off a plane.
- **Making a turned plate from arrays:** 800 of 800 refused today, none with the tolerance. With corners moved by a random 0.001, all were refused with the tolerance too.
- **At 100,000 from the origin** 103 of 200 plates, 0.2 thick, couldn't be completed with the tolerance on. Of plates turned only about z, which are exactly flat, the same number
  couldn't be made without it, so the tolerance probably isn't the cause [inferred].
- **Slanted boxes:** 200 at each of four distances.
  - Extrusions refused: 127, 126, 11 and 5 today, and 5 each time with the tolerance.
  - Holes refused: all today, and none with the tolerance. The same for tops 0.04 wide.
  - Three extrusions of thin boxes at 100,000 left a volume that couldn't be computed, with and without the tolerance.
- **A hole off a flat 4 × 4 face:** accepted up to 3e-6, refused from 1e-5.
- **A corner raised, then a hole:** refused for 2 and 0.02, accepted for 1e-5 and 1e-8. After a split, the hole was accepted in the flat half.

## Existing tests

- With the trial code in place these passed: `test_ops_extrude`, `test_ops_hole`, `test_edit_set_positions`, `test_edit_connect_loops`, `test_topo_validate`. The tolerance was off in them, except in
  the validation.
- **Not tried:** `float` and quantized meshes, commands through coredcc, forgedcc, pictures, curved edges, other compilers and a Debug build.
