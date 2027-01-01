# Chamfers in a tool: the command and the query

How a tool or a script chamfers the edges of a complex. The commands' own descriptions list every input and output. How chamfers are made is in
[the chamfer plan](../plans/2026-12-30-chamfers.md), and what was built for these two commands in [stage-4-as-built.md](../plans/2026-12-30-chamfers/stage-4-as-built.md).

- **`ubertopo.complex.chamfer`** replaces straight edges between flat faces by chamfers. It is one undo step, and it changes all edges or none.
- **`ubertopo.complex.chamferCorners`** takes the same inputs and changes nothing. It lists the shapes that each corner can have, and tells how large the distances can be.

## Example

Ask, show the shapes, chamfer with the one that the user picks, and then drag the distance. This is TypeScript with coredcc's `run` and `rerunLast`.

```ts
const edges = {block, keys: edgeKeys} // block: as for every other ubertopo.complex command

// 1. What is possible?
let distance = 0.2
let query = run(ctx, 'ubertopo.complex.chamferCorners', {...edges, distance})
if (query.scale !== undefined && query.scale <= 1) {
  // too long for the edge query.tooLongKey, so ask again with what fits
  distance *= query.scale * 0.99
  query = run(ctx, 'ubertopo.complex.chamferCorners', {...edges, distance})
}

// 2. Show the shapes of one corner. Options that don't fit can be shown greyed out, with the reason.
const corner = query.corners[0]
for (const option of corner.options) {
  const s = option.segments // a Uint8Array with 6 doubles for each line, in the mesh's own coordinates
  const lines = new Float64Array(s.slice().buffer)
  showChoice(lines, option.fits, option === corner.options[corner.choice])
}

// 3. Chamfer with the shape that the user picked. Both values go back unchanged.
const picked = corner.options[await userChoice()]
const corners = [{key: corner.key, style: picked.style, way: picked.way}] // no way for FLAT and SQUARE
const made = run(ctx, 'ubertopo.complex.chamfer', {...edges, distance, corners})

// 4. Drag the distance. Everything else stays as it was in step 3.
onDrag((d) => {
  try {
    rerunLast(ctx, {distance: d})
  } catch (e) {
    showReason(e) // for example too long. The last chamfer that worked is still there
  }
})
```

## What to look out for

**The query**

- **Ask before the chamfer.** Afterwards the edges are gone, and the query refuses their keys. To ask again, undo first.
- **Send the query what the command will get,** with all edges and distances. What fits at a corner depends on everything that is chamfered there.
- **Ask again when the distance changes much.** A shape that fits now may not fit then. `segments` are for these distances only.
- **The distances times `scale`** leave nothing of the shortest edge, so stay a little below.
- **If `scale` is 1 or less,** `choice` and `fellBack` describe corners that can't be made.
- **An option can need a longer edge than the one chosen now.** Then the command refuses it with `TooLong`.
- **The command can still refuse** what the query lists, if faces cross somewhere away from the corners, if the mesh is so far from its origin that it can't be told what is solid, or if a key is taken.

**Corners**

- **A way is valid as long as the keys of the faces and edges around the corner.** It can be stored in a script and works for other distances.
- When a chosen shape is no longer possible, the command builds the chamfer with the best `POINT` method and reports the substitution in `fellBack`.
- **Groups of faces that only touch at the vertex** are listed as corners of their own, with the same `key`. `faceKeys` tells them apart. A style counts for all of them. A way goes to one, and the others then get `POINT`.

**Dragging**

- **Leave out `expectVersion`.** Each new run undoes the old one, which changes the version, and so it would be refused.
- **`rerunLast` returns no outputs.** A tool that needs `faceIds` or `fellBack` while dragging has to undo and run the command itself. The same edges and `seed` give the same new keys.
- **After an undo or a redo** there is no last command. Run the command again.
- **If the first call had `distances`,** drag with `distances`.
- **Speed:** with 100,000 faces a new run took 50 to 90 ms, and the query 0.3 ms.

**UVs**

- **Islands stay apart:** new edges become seams where two islands would otherwise grow together. `seams` tells how many.
- The command carries the existing UVs over and does not lay them out again. Run `ubertopo.complex.unwrap` for that.
