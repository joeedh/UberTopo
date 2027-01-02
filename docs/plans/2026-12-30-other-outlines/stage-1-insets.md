# Stage 1: moving outlines

- **Status:** built. The new permanent tests are compiled, but were not run. See [what wasn't tested](#what-wasnt-tested).
- **Plan:** [buildings with other outlines](../2026-12-30-other-outlines.md), decision [PD-055](../../procedural-decisions/from-pd-050.md#pd-055-buildings-with-other-outlines-2026-12-30).
- **Guide:** [moving an outline](../../design/procedural-buildings.md#moving-an-outline).

## What was built

- **The calculation** (the straight skeleton) in `source/ubertopo/shape/skeleton/`:
  - `skeleton.h`: `make_skeleton` gives a face for each side, and for each node its place and distance. Stage 2 can build roofs from it.
  - `move_outline.h`: `move_outline` gives an outline moved by a distance.
  - `wavefront.h` is internal: the sides on their way, and what happens to them.
- **The op `profile.inset`** in `source/ubertopo/shape/profile/inset.cc`.
- **Tests:** `tests/test_shape_inset.cc`, in the program `ut_tests_shape`. `tests/support/outline_cells.h` is a second, slow calculation for outlines with right angles, which the tests compare with.

## For stage 2

- Call `make_skeleton(outline, {tolerance}, skeleton, why)` with the values of `kSkeletonTolerances`, one after the other, until one works.
- `skeleton.face(side)` has the nodes around a face, counter-clockwise. The first two are the ends of the side.
- `skeleton.nodes[n].distance` times the pitch is the height above the eaves.
- `make_skeleton` doesn't check that there are at most `kMaxSkeletonCorners` (256) corners. The caller has to.

## What differs from the plan

- **Two more errors:** for a move outwards of more than 67,108,864 m, the limit for coordinates, and for an outline where no tolerance gives a result without faults. The second one never came up.
- **More than 256 corners are refused for a distance of 0 as well,** so that the error doesn't come and go with the distance.
- **A side shorter than 1 cm isn't always left out.** It stays, and gives the error about 1 cm, if its neighbours are nearly parallel, if they would meet more than 5 cm away, or if its ring has only three corners.
- **Results of a stopped run are checked as well:** closed faces and the right area. The prototype checked only whole runs.
- **Corners are calculated again** as the place where their two moved sides meet. Along the axes, the sides of a result are therefore exactly straight.
- **A courtyard can fall apart when it is moved outwards.** That is no error: it becomes several courtyards.

## Fixed later

- **What was wrong:** half a wing's width was an error. On a wing 5 m wide, 2.4 m and 2.7 m worked, but not 2.5 m, which is the number that people type. At 2.5 m the wing is a line without an area. The same happened where a courtyard just touches a wall.
- **Now:** if the result has parts closer than 1 cm, the op looks 1 mm and then 5.5 mm further, takes the sides that are left there, and puts their corners where they belong for the distance that was asked for. Results that had no such fault are the same as before.
- **Where the outline falls apart,** the message now says so at exactly that distance too. It said "cross or touch".
- **Checked** with a throwaway program: 28,086 moves of outlines with right angles, at the critical distances and up to 5 mm beside them. 17,603 were made, all with their corners at the right distance. 8,607 were refused because the outline ended, and 1,876 in the last 5 mm before that. None was refused elsewhere.

## Known limits

- A wing that is a little wider at its end than where it begins falls apart by the rule of PD-055, so it is an error. With parallel sides it vanishes.
- Between nearly parallel sides, a corner can be up to 1 mm beside its lines. The largest value measured was 0.54 mm.

## What was measured

All with throwaway programs, which aren't in the repository.

| What | How many | Result |
|---|---|---|
| Against the prototype, with several tolerances for each outline | 41,403 random outlines, 234,322 runs | Good in both: 226,855, the same to the last bit. One run was good only in the prototype, and another tolerance solved that outline. No outline was left without a result |
| Runs that stop at a distance, against the prototype | 82,806 | No difference. The new check refused 12, and then the next tolerance is tried |
| The op on outlines with right angles, against the slow calculation | 33,952 moves | 29,673 made, all with the right area, parts and courtyards. 4,213 refused because the outline ended, 66 because of the 1 cm |
| The distance in the message, for outlines with right angles | 2,131 | 5.2 mm below it all worked, 0.5 mm above it all were refused |
| The op on slanted outlines | 8,822 moves | 8,336 made, all corners at the right distance. 486 refused. The named distances were right to 0.2 mm |
| Two half moves against a whole one | 8,328 | The areas differ by at most 2.5 cm² |
| Other compiler settings: no optimisation, AVX2, uninitialised memory filled with a pattern | 7,598 moves each | The same bits. All with clang-cl on Windows |

- **Times:** the slowest skeleton took 0.06 s. A round outline with 256 corners took about 1.3 ms in the op, because it stops at its distance.

## What wasn't tested

- **No permanent test was run,** as the owner asked for now. That includes the new file and the older tests of the shapes. `ut_tests_shape` and `ut_tests_dcc_proc` compile.
- Throwaway programs gave the values that the new tests expect: the known cases, keys, ids, messages, and saving and loading.
- **gcc and MSVC:** nothing was compiled with them. The test has a hash of 400 moves that has to be the same with every compiler.
