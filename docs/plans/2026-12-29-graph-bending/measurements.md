# What was measured

Part of [bending and twisting shapes](../2026-12-29-graph-bending.md), a pressure-tested draft.

**These numbers belong to draft 1.** Its formula moved points between two cuts onto the true arc. The numbers for the formula of draft 2 are in the
[pressure test](pressure-test.md). For shapes without corners between the cuts both give the same volumes.

- **The prototype** was a throwaway test program of about 250 lines. It replaced a shape inside a test op, and then the real `body.finish` ran, with the full
  check unless stated. It isn't in the repository.
- **It used** `PathFinder` and a copy of `set_diagonals` that takes plain points.
- **The build** was `clang-cl-rel` on one Windows machine. Each time below is from one or two runs on a machine that other work shared.

## Volumes

The volume after the change, divided by the volume before.

| Shape | Change | Bands | Volume |
|---|---|---|---|
| Bar 0.3 × 0.3 × 2 m | Twist 90° | 1 | refused |
| | | 4 / 9 / 16 | 0.975 / 0.995 / 0.999 |
| | Bend 90° | 1 / 4 / 9 / 16 | 0.637 / 0.974 / 0.995 / 0.998 |
| Plate 0.3 × 0.01 × 2 m | Twist 90° | 4 / 9 / 16 | 0.975 / 0.994 / 0.997 |
| | Bend 90°, about either side | 4 / 9 / 16 | 0.973 / 0.994 / 0.998 or better |
| Bar of 2 cm, 10 cm beside the axis | Twist 1080° (corkscrew) | 36 / 108 | 0.959 / 0.996 |
| Bar of 1.2 cm | Twist 720° in 0.6 m | 72 | 0.999 |
| Bar, radius 0.64 m | Bend 180° | 18 | 0.995 |
| Bar, inner radius 9 mm | Bend 180° | 18 | 0.999 |
| Bar, inner radius below 0 | Bend 180° | 18 | refused, as it should be |
| L-shaped house, 6 storeys, windows, door | Twist 45° | 6 / 9 | 0.999 / 1.000 |
| House with a gable or hip roof | Twist 20° | 2 to 4 | 0.997 to 1.010 |
| Terrace of 80 m, 5 storeys, windows, door | Bend 45° to 359° | 5 to 36 | 0.998 to 0.999 |
| The same | Bend 90° | 4 / 9 / 18 / 36 | 0.994 / 0.999 / 1.000 / 1.000 |
| House with windows, axis along (1, 1, 1) | Twist 60° | 6 | 0.995 |

- A bar 200 m away from the axis twisted by 30 degrees in 3 bands: 0.995.
- No two points fell together, no face was impossible to cut, and none was impossible to split, in any run.

## Random shapes

- **Swept sections** (walls, copings, stars, wide and thin plates), in a random direction, with 10 degrees or less per band and the full check:

  | Run | Shapes | Bends made | Bends refused | Twists made | Twists refused |
  |---|---|---|---|---|---|
  | 1 | 473 | 240 | 6 | 226 | 1 |
  | 2 | 558 | 282 | 8 | 267 | 1 |

  - The bends that were refused in run 2 turned by 206 to 300 degrees with straight parts before or after. They stayed refused with 4 times as many bands, so the
    shape most likely really runs into itself there. Those of run 1 turned by 276 to 300 degrees.
  - The twist that was refused in run 2 was a thin coping that reaches 2 m from the axis. With 5 degrees per band it was accepted.
    The one in run 1 is of the same kind and wasn't tried again.
- **Buildings** with 1 to 6 storeys, two outlines, windows and doors, twisted by up to 30 degrees for each storey or bent slightly: 300 made, none refused. The volume of the twisted
  ones was right to 0.6 %.
- **Without splitting into triangles:** 473 swept sections. The worst volume was 2.24 times the right one, and most twisted ones were wrong by more than 2 %.
  60 buildings were wrong by up to 6 %.

## Ids and floors

- Tower with 40 storeys, from 90 to 60 degrees with 40 bands: all 8,484 points keep their ids.
- All 41 floors stay whole, and all their corners have one height.

## Times

The 40-storey tower has a plan of 20 × 16 m and 1,040 windows with panes and reveals.

| | Faces | The op | Body, quick check | Body, full check |
|---|---|---|---|---|
| Not twisted | 5,401 | – | 96 to 106 ms | 343 to 351 ms |
| Twisted 90°, 40 bands | 14,921 | 58 to 69 ms | 126 to 161 ms | 476 to 512 ms |
| Twisted 90°, 80 bands | 23,561 | 111 ms | – | 685 ms |

- 8 storeys, 8 bands: 2,985 faces, 12 ms for the op.
- The terrace of 80 m with 10 bands: 4,030 faces, 18 ms for the op and 137 ms for the body with the full check.
- A baluster with 72 bands: 586 faces, 3 ms for the op and 14 ms for the body with the full check.
- The prototype wasn't made fast. It copies no columns that a graph has added, which the real op has to do.

## What wasn't measured

- Other processors than x86-64.
- Drawing: how a twisted wall looks with flat and with smooth shading, and how many triangles are too many.
- Other compilers, ids of faces, corners very close to a cut and shapes twisted twice were left out here. The pressure test has them.
