# Plan: one click selects a whole power line

- **Status:** draft 3. The owner answered both questions on 2026-12-30 ([PD-050](../procedural-decisions/from-pd-050.md#pd-050-one-object-for-a-whole-line-and-assemblymerge-2026-12-30)): one object, and the op now. Draft 1 was [pressure-tested](2026-12-29-one-line-object/pressure-test.md). The op was tested with a prototype after that, and both stages are built: [the op](2026-12-29-one-line-object/stage-1-op.md) and [forgedcc](2026-12-29-one-line-object/stage-2-forgedcc.md).
- **Where it comes from:** the owner approved that a click on a wire selects the object ([PD-039](../procedural-decisions.md#pd-039-wires-as-copies-two-simple-answers-2026-12-26)), so that a click selects the whole power line. The line with [two kinds of mast](2026-12-29-merge-tables.md) shows its masts, towers and wires as three objects. A click there selects only one of the three.

## The idea

- **Put the whole line into one assembly, and show it with one object.** The code for clicks stays as it is.
- **The new op `assembly.merge`** puts the towers' assembly behind that of the masts. The wires are added last, with `assembly.add`.
- **It also works without the op:** `assembly.table` takes each table out, and `assembly.add` puts it into the other assembly under a new name.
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
- **Without the op it takes 7 more nodes in the root:** two for each of the towers' three tables, and one for the wires. The node that made the wires' own assembly goes. Each mast group gets 2 for its material. With the op it is 2 nodes instead of 7, for any number of tables.

## The op `assembly.merge`

```
op assembly.merge 1 exact in first:assembly in second:assembly in prefix:string="" out parts:assembly
```

- **The result** has the tables of `first`, and after them those of `second`. Rows, ids, columns, refs and random numbers stay as they are.
- **`prefix`** is put before every name of `second`: with `tower `, `poles` becomes `tower poles`. The names of `first` stay.
- **Both have a table with one name:** an error that names it and mentions `prefix`. Tables are never put together into one, because their columns may differ. For that there is `merge`.
- **An id that both have** is an error, as in `assembly.add`. This is also what happens if an assembly is merged with itself. Ids are checked before names, because a prefix doesn't help here.
- **Limits:** at most 4,096 tables in the result, and 4,096 bytes in a new name. Tables without rows don't count for the limit of rows, so without this a short graph could make them without end.
- **More than two assemblies:** one `assembly.merge` after another.
- **Why not a list of assemblies as input:** no op has a list of whole values. Two inputs are like `merge`.

## Stages

1. **UberTopo.** The op with its permanent tests, a kept text, and the guide. In [procedural-assembly-copies.md](../design/procedural-assembly-copies.md), a short section "The whole line as one object": the steps, and these points:
   - **Set a material in every kind of mast,** or `merge` stops. Give `wire.span` one too, or the wires get that of the insulators.
   - **Materials are found by name,** so a renamed one has to be renamed in the graph too.
   - **Separate objects are better** to check wires with a cut, to keep the masts visible while the wires have an error, and to hide a part or give it other shadows or smooth normals.
2. **forgedcc,** after stage 1 is merged and pinned. `tests/node/mast_line_maker.ts` makes one object, `Line`. The test checks that a click on a wire, a mast and a tower gives this object, and the pictures are drawn again. No C++ changes.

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

Both are answered (PD-050):

1. **Should the whole line be one object?** Yes. An error in the wires then makes the masts disappear too, and a cut no longer reports a wire that goes through a mast. Separate objects stay possible.
2. **Should there be a new op that puts two assemblies together in one step?** Yes, now. The session had recommended to wait.
