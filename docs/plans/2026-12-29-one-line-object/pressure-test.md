# Pressure test of the plan for one object

- **When:** 2026-12-30, by a fresh agent with draft 1 of [the plan](../2026-12-29-one-line-object.md) and the code, on UberTopo `eb8c7ba` in forgedcc with an RTX 5050.
- **How:** throwaway scripts that aren't kept. No permanent test ran. [run] means that it was tried, [read] that it was only read in the code or the documents.

## The claims

| Claim of draft 1 | Result |
|---|---|
| No new op is needed | Held [run], also for three kinds, equal table names, and insulators that are attached on one kind and placed on the other |
| Faces keep their keys | Held [run]: all 252 faces have the same key, row keys, area, normal and material |
| Refs between tables lead to the right parts | Held [run]: the whole line was copied again with a pose, and it looked right |
| Repeated insulators are drawn as copies as before | Held [run]: 24 copies, before 12 and 12 |
| The cut view and the overlaps command lose nothing that matters | **Broke** [run]: see below |
| Materials set in the masts' groups arrive at the copies | Held [run]: the same picture as with materials set after the copying |
| About 7 more nodes in the root | Held [run]: 7 are added, and one that isn't needed any more goes. 13 for three kinds |
| About 270 masts in the long line | **Broke:** there are 291 |

## What fails or is lost

1. **A cut no longer reports a wire that is inside a mast.** Parts of one object aren't compared with its wires. With three objects a cut marked where a wire ends in its insulator. That overlap is intended, but a wire that wrongly goes through a tower isn't reported either [read]. `ubertopo.generated.overlaps` never compares wires.
2. **A material on only one kind of mast stops the whole line.** The column `material` reaches the wire ends through `place.connectors`, and `merge` then reports that only one table has it.
3. **Wires without a material get that of the insulators,** because they inherit the column.
4. **A material that is renamed or deleted turns its parts grey,** with a warning, because the parts find it by its name.
5. **A saved reference to a face of the object `Towers` isn't found** after that object is gone. The same key works in the new object.
6. **Names for `leaveOut` in the overlaps command change,** because the towers' tables have other names.
7. **More data goes to the GPU:** turning one mast of the long line sends 883 KB instead of 51 KB, because all masts are one mesh. The frame times varied too much to show a difference.

## Why the pictures differ a little

- It is the sun's shadows. Without shadows, no pixel differs, and the depth is the same everywhere [run].
- The shadow map is fitted to the boxes of the objects [read], and one object has one large box. So the map probably lies a little differently. The maps themselves weren't compared.

## What worked [run]

- No towers, no plain masts, a closed line, a mirrored tower, and the line copied twice.
- Two objects that show the same graph: a click gives the one that was clicked.
- `random.pick` inside the masts' groups, and undo and redo of an angle.

## Not checked

- A wire that really goes through a pole, `random.pick` after the copying, and whether the wires of a mirrored tower cross.
- Saving and loading, the viewer, the headless mode, longer lines, and WARP.
