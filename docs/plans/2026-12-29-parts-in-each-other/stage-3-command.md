# Stage 3: the command

- **Status:** built on 2026-12-29. Stage 4, forgedcc, comes next. The plan: [2026-12-29-parts-in-each-other.md](../2026-12-29-parts-in-each-other.md).
- **The permanent test is written and compiles, but was never run,** as the owner asked. All results below come from throwaway programs.
- How to use the command: [procedural-generated-block.md](../../design/procedural-generated-block.md#parts-that-stand-in-each-other).

## What was built

- `ubertopo.generated.overlaps` in `dcc/proc/generated_overlaps.h` and `.cc`. The kit `ubertopo.procedural` registers it. It makes no undo step, and its inputs aren't remembered.
- It makes a `shape::OverlapPart` of each placement of each block that is `Ready`, with the object's world matrix, and calls `shape::find_part_overlaps`.
- The test: `tests/dcc/test_dcc_proc_generated_overlaps.cc`.

## An example answer

The fenced site with the lamp `l6` in the drive, as forgedcc would write it in JSON. The other nine groups are left out, and `REF` stands for a reference such as `@block(coredcc, 4c22...) : coredcc.Object`.

```json
{"notCompared": [],
 "groups": [
  {"objectA": {"ref": "REF"}, "nameA": "site", "tableA": "drive", "materialsA": ["asphalt"], "partsA": 1, "allPartsA": 1,
   "objectB": {"ref": "REF"}, "nameB": "lamps", "tableB": "poles", "materialsB": ["steel"], "partsB": 1, "allPartsB": 6,
   "pairCount": 1, "ballDiameter": 0.135,
   "pairs": [{"copyRowKeyB": "l6", "ballDiameter": 0.135, "point": [12, -25, 107.827]}]}],
 "undecided": [], "skipped": [], "notes": []}
```

## Numbers

One run each, while other programs may have been running.

| Input | Groups | JSON | Time |
|---|---|---|---|
| Fenced site, six blocks | 9 | 4,961 bytes | 0.9 to 1.2 s |
| The same in one block | 9 | 4,947 bytes | 1.1 s |
| With one of the mistakes below | 10 to 12 | 5,415 to 6,560 bytes | 0.8 to 1.3 s |
| 16 objects that show the trees, 6,704 trees in all, at the limit of work | 50 listed, 86 more | 38,345 bytes | 2.8 to 3.1 s |

- References to objects are about a quarter of the answer: 18 of them with 76 bytes each.

**Mistakes in the site, as a document with six blocks.** All give what stage 2 gave without a document:

| Mistake | Groups | What is added |
|---|---|---|
| Lamp in the drive, mast in the drive | 10 | drive / poles, drive / masts |
| Lamp in the office | 11 | buildings / poles through concrete; an arm wholly inside |
| Office on the fence | 12 | fence posts through brick and concrete, and through concrete; the fence through brick |
| Lamp and mast on the road | 11 | each through asphalt |
| Guard's hut in the office | 10 | buildings / buildings, wholly inside |
| Two lamps in one place | 11 | poles / poles, arms / arms |

New here:

| Mistake | Groups | What is added |
|---|---|---|
| Guard's hut in the gate | 10 | buildings / drive |
| Mast in the office | 10 | buildings / masts |
| All places removed | 11 | gate leaves / drive, and one leaf / ground |
| A gate post removed; the road moved away | 9 | Nothing, as the plan says |
| Guard's hut in the drive | None | An error in the graph fails all six blocks, and all six are in `notCompared` |

**Also shown:**

- An object moved into another one, scaled, mirrored, inside another one, with a parent, hidden, or not in the scene but given. An object whose own parts are placed, scaled and mirrored at the same time.
- Two objects that show one block: in one place there is a note, and apart their parts are compared.
- Blocks that are `NotRun`, `Stale`, `Failed` or `NoGraph`, beside blocks that are compared. An empty scene.
- Wrong inputs: no object, a deleted one, one of another type, a wrong name in `leaveOut`, a tolerance that is below 0 or infinite. coredcc itself refuses NaN.
- The saved document and the undo history are the same before and after a call, and a second call gives the same answer.

## What differs from the plan

- **The total is 15 million units, not 30.** The plan's text is corrected.
- **`leaveOut` with a name that no table has isn't refused if a block wasn't compared.** The tables of such a block aren't known, so the name can be right. A note says it. Otherwise one failed block would make a correct call fail.
- **An object whose matrix can't be inverted** is in `notCompared`. `ubertopo.complex.overlaps` refuses it if it is given.
- **At most 50 entries in each list.** `notes` says how many more there are. The plan has no limit, but 12 bodies in one place are already 66 groups.
- `NoGraph` is in `notCompared` too. The plan names the other three states.
- Numbers are rounded to 1 mm, or finer for small balls, to keep the answer short. The point stays in both parts.
- Fields without content are absent: keys and `insideA`, `insideB`.
- An empty scene gives a note, so that nobody reads the empty list as "no problem".

## Mistakes put into the code

19 changes, each taken out again. The clean code then passed all 41 checks.

- **18 were noticed:** the object's matrix left out, multiplied in the wrong order, or transposed; a stale block compared; every part counted as asked for; `leaveOut` or its note missing; the keys of the two sides swapped; the copy's key missing; the tolerance or `pairsPerGroup` not passed on; a wrong object on side B; a given object taken twice; an unknown name accepted; the note about parts in one place missing; no limit for the lists; a scale of 0 compared; -0 in a point.
- **One wasn't:** the total left at 30 million units. It only changes the time and the number in `skipped`. The permanent test checks that `skipped` is used, but not at which number.

## What wasn't tested

- The permanent test itself, other compilers, and builds with sanitizers.
- `undecided` with an entry: no input gave one. It is written by the same function as `skipped`.
- Parts with a broken face.
- The command through forgedcc: the size of the JSON comes from a program that writes values as `values.ts` in forgedcc does.

## What stage 4 has to know

- **Call `Generators::update` before the command,** in `command_run` and in scripts. Without it, an edit puts the blocks into `notCompared` as `Stale`, and after a file is loaded all are `NotRun`.
- **Tell models to read `notCompared` first,** and that nine groups are normal for the example site.
- The command's name is `ubertopo.generated.overlaps`. Its description and those of all fields are in the catalog, so the instructions for models only need a line.
- Absent fields are missing in the value, not null.
- An error that fails several blocks is in `notCompared` once for each block, with the same text.
- A long answer can have about 40 KB, if all 50 groups are listed.
- Names of tables come from the graph. The ground of the site is `tile`.
