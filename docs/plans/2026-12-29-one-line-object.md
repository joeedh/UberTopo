# Plan: one click selects a whole power line

- **Status:** draft 1. Not pressure-tested yet, and nothing is built.
- **Where it comes from:** the owner approved that a click on a wire selects the object ([PD-039](../procedural-decisions.md#pd-039-wires-as-copies-two-simple-answers-2026-12-26)), so that a click selects the whole power line. The line with [two kinds of mast](2026-12-29-merge-tables.md) shows its masts, towers and wires as three objects. A click there selects only one of the three.

## The idea

- **Put the whole line into one assembly, and show it with one object.** The code for clicks stays as it is.
- **The nodes for this exist:** `assembly.table` takes each table out of the towers' assembly, and `assembly.add` puts it into the masts' assembly under another name. The wires are added last.
- **The kinds need materials by name.** With an object each, every kind could have the material of its object. In one object, each part needs the column `material`: `column.text` makes it and `attr.set` writes it, once in the group that makes the mast.

## What a prototype showed

A script in forgedcc built the line both ways, on an RTX 5050 with clang-cl. The long line has about 270 masts and 580 wires.

| Question | Three objects | One object |
|---|---|---|
| A click on a wire selects | The wires | The whole line |
| A click on a mast or tower selects | All masts, or all towers | The whole line |
| `rowsOf` finds the angle of a clicked tower | Yes | Yes |
| The wires have an error, such as a negative radius | Only the wires disappear | **The whole line disappears** |
| Update after turning a mast, 8 masts | 4.2 to 4.5 ms | 4.5 to 4.6 ms |
| The same, long line | 14.1 to 14.8 ms | 16.2 to 16.7 ms |
| Reading the scene for a picture, long line | 0.7 ms | 2.2 to 2.4 ms |

- **The pictures look the same.** 300 of 495,000 pixels differ, by at most 15 of 255. The cause wasn't looked for.
- **The prototype added 26 nodes.** It set the materials after the copying. Setting them inside the masts' groups should leave about 7 nodes in the root: two for each of the towers' three tables, and one for the wires (counted, not run).

## Stages

1. **UberTopo, documents only.** In the guide [procedural-assembly-copies.md](../design/procedural-assembly-copies.md), a short section "The whole line as one object": the steps, the materials, and when separate objects are better.
2. **forgedcc.** `tests/node/mast_line_maker.ts` makes one object, `Line`. The test checks that a click on a wire, a mast and a tower gives this object, and the pictures are drawn again. No C++ changes.

- **The kept graph `mast_line_merged` stays as it is.** Its text can't change, so the script adds the nodes.

## What stays the same

- `pickKey` gives nothing for a wire, and `cdcc.pick` names its object. A wire still has no name of its own.
- Graphs that show their parts as separate objects still work.

## Claims to test

1. No new op is needed, also if the kinds have tables with the same names or insulators that are attached on one kind and only placed on the other.
2. The keys of faces are the same as with three objects, so a reference to a face only changes its block.
3. Refs between the tables, such as `attached_to`, still lead to the right parts.
4. Wires and repeated insulators are drawn as copies as before.
5. The cut view and `ubertopo.generated.overlaps` report nothing new, and lose nothing that matters.
6. Materials set inside the masts' groups arrive at the copies.

## For the owner

1. **Should the whole line be one object, although an error in its wires then makes the masts disappear too?** Recommendation: yes. It is what a click should do, and the error message still names the wrong value. Separate objects stay possible, and the guide says when to use them.
2. **Should there be a new op that puts two assemblies together in one step?** Recommendation: not now. It would save about 5 nodes for each further kind of mast. It can be added later without changing old graphs.
