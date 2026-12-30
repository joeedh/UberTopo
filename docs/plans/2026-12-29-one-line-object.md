# Plan: one click selects a whole power line

- **Status:** draft 2, after a [pressure test](2026-12-29-one-line-object/pressure-test.md). Nothing is built. It waits for the owner's answers to [two questions](#for-the-owner).
- **Where it comes from:** the owner approved that a click on a wire selects the object ([PD-039](../procedural-decisions.md#pd-039-wires-as-copies-two-simple-answers-2026-12-26)), so that a click selects the whole power line. The line with [two kinds of mast](2026-12-29-merge-tables.md) shows its masts, towers and wires as three objects. A click there selects only one of the three.

## The idea

- **Put the whole line into one assembly, and show it with one object.** The code for clicks stays as it is.
- **The nodes for this exist:** `assembly.table` takes each table out of the towers' assembly, and `assembly.add` puts it into the masts' assembly under another name. The wires are added last.
- **The kinds need materials by name.** With an object each, every kind could have the material of its object. In one object, each part needs the column `material`. `column.text` makes it and `attr.set` writes it, once for the poles in the group that makes the mast. Arms and insulators inherit it.

## What a prototype showed

A script in forgedcc built the line both ways, on an RTX 5050 with clang-cl. The long line has 291 masts and 580 wires.

| Question | Three objects | One object |
|---|---|---|
| A click on a wire selects | The wires | The whole line |
| A click on a mast or tower selects | All masts, or all towers | The whole line |
| `rowsOf` finds the angle of a clicked tower | Yes | Yes |
| The wires have an error, such as a negative radius | Only the wires disappear | **The whole line disappears** |
| Update after turning a mast, 8 masts | 4.2 to 4.5 ms | 4.5 to 4.6 ms |
| The same, long line | 14.1 to 14.8 ms | 16.2 to 16.7 ms |
| Reading the scene for a picture, long line | 0.7 ms | 2.2 to 2.4 ms |
| Sent to the GPU after turning one mast, long line | 51 KB | 883 KB |
| A cut shows where a wire is inside a mast | Yes | **No** |

- **The pictures look the same.** 300 of 495,000 pixels differ, by at most 15 of 255. All of them are in the sun's shadows, whose map is fitted to the objects.
- **It takes 7 more nodes in the root:** two for each of the towers' three tables, and one for the wires. The node that made the wires' own assembly goes. Each mast group gets 2 for its material.

## Stages

1. **UberTopo, documents only.** In the guide [procedural-assembly-copies.md](../design/procedural-assembly-copies.md), a short section "The whole line as one object": the steps, and these points:
   - **Set a material in every kind of mast,** or `merge` stops. Give `wire.span` one too, or the wires get that of the insulators.
   - **Materials are found by name,** so a renamed one has to be renamed in the graph too.
   - **Separate objects are better** to check wires with a cut, to keep the masts visible while the wires have an error, and to hide a part or give it other shadows or smooth normals.
2. **forgedcc.** `tests/node/mast_line_maker.ts` makes one object, `Line`. The test checks that a click on a wire, a mast and a tower gives this object, and the pictures are drawn again. No C++ changes.

- **The kept graph `mast_line_merged` stays as it is.** Its text can't change, so the script adds the nodes.

## What stays the same

- `pickKey` gives nothing for a wire, and `cdcc.pick` names its object. A wire still has no name of its own.
- Graphs that show their parts as separate objects still work.

## What the pressure test changed

- **A cut loses something:** it no longer reports a wire that goes through a mast. This is now in the first question.
- **Two traps for the guide:** a material on only one kind, and wires without one.
- **Fewer nodes for the material:** once for the poles is enough.
- **Corrected:** the number of masts, and why the pictures differ.

## For the owner

1. **Should the whole line be one object?** Recommendation: yes, because a click then does what it should. There are two disadvantages:
   - An error in the wires makes the masts disappear too. The message still names the wrong value.
   - A cut no longer reports a wire that goes through a mast, and nothing else does.
   - Separate objects stay possible, and the guide says when to use them.
2. **Should there be a new op that puts two assemblies together in one step?** Recommendation: not now. It would save about 5 nodes for each further kind of mast. It can be added later without changing old graphs.
