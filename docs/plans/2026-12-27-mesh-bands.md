# Cutting a finished mesh into bands

- **Status:** draft 1, not pressure-tested. Nothing is built.
- **Date:** 2026-12-27, written against `26fd24b`.
- **Asked by:** the owner, who decided on 2026-12-27 that scripts get a command for this. It is stage 3 of `docs/plans/2026-12-27-bent-faces.md` (on the branch `bent-faces`), called "the parent plan" here.
- **Marks:** [run] was tried in a throwaway program, together with the parent plan's prototype. [read] was seen in the code. [inferred] wasn't checked.

## Summary

- **The problem.** A shape can only bend where it has corners. A finished box has them only at its ends, so twisting it by 45° loses 10 % of its volume.
- **The recommendation: one command, `ubertopo.complex.cutBands`.** The caller gives a direction and a number of bands, and may give a start and an end.
  Every face that a cut crosses is divided there. The shape doesn't change.
- **It works for all four uses that were asked for** [run]: a twisted box, a bend in the middle of a plate, a plate curved in two directions, and a cube smoothed into a ball.
  For the box and the plates, the volumes are the same as for meshes made with bands from the start.
- **It is a new function on the editor's existing operations,** which split edges and faces. The booleans can't do it for the meshes that scripts make.
- **It needs stage 1 of the parent plan,** the tolerance for rounding. Without it, 185 to 189 of 200 ordinary prisms were refused, and all of the prisms with corners on a grid [run].
- **Speed:** cutting a box into 20,400 faces took 142 s at first, and 11.5 s after a small repair in the check for crossing faces [run].

## For the owner

1. **Is a direction with a number of bands enough, without a list of freely chosen cuts?**
   - Recommended: yes. It is the form that is hardest to get wrong, and it covers the four uses.
   - What a user notices: "twist this box" is one call, and a plate that curves in two directions takes two. Bands of different widths take one call for each width. A list can be added later.

## How a caller says where the cuts go

The helper in forgedcc, with the command's inputs of the same names (`faces` is `elements` there):

```ts
cutBands(ctx, 'Box', {along: [0, 0, 1], count: 16})                 // twist a box about z
cutBands(ctx, 'Plate', {along: [1, 0, 0], count: 8, from: 4, to: 6}) // bend a plate between x = 4 and x = 6
```

- **`along`** is the direction in which the bands follow each other. The cuts are square to it. Its length doesn't matter.
- **`count`** is the number of bands between `from` and `to`. All of them have the same width.
- **`from` and `to`** are distances along the direction from the mesh's origin, so x coordinates for `[1, 0, 0]`. Left out, they are the two ends of the chosen faces.
- **There are cuts at `from` and `to` too,** because a bend needs corners where it starts and stops. At the ends of the mesh there is nothing to cut, so nothing happens there.
- **`faces`** limits the cuts to some faces. Left out, all faces are cut. An empty list is refused, as in the parent plan.
- **One cut** is `from` equal to `to`, without `count` [inferred].

| Use | Calls | Result [run] |
|---|---|---|
| Twist a box of 4 × 4 × 4 by 45° | 1 | volume 0.902 of the right one with 1 band, 0.994 with 4, 1.000 with 16 |
| Bend a sheet 0.2 thick by 90° in its middle, inner radius 1 | 1 | 0.937 with 1 band, 0.996 with 4, 0.999 with 8. No face had to be split into triangles |
| Curve a plate of 8 × 8 into a dome | 2 | same volume as a plate made as a grid, to 4 digits |
| Smooth a cube into a ball | 3 | 0.983 with 8 bands a side, 0.996 with 16 |

What the other forms would have cost [inferred]:

- **A list of planes,** each with a point and a normal: covers everything, but takes six numbers for each cut, and one wrong normal gives a skewed cut that nothing reports.
- **A list of distances:** the most general simple form. The caller has to compute the list, and is easily off by one or forgets the ends of the bend.
- **A largest width:** the caller doesn't know how many faces come out, and the direction is needed anyway.
- **"Around this bend":** the command would have to know about bends. The parent plan leaves those commands out.
- **Several directions in one call:** harder to explain. `undoGroup` already makes several calls one undo step [read, forgedcc's `steps.ts`].

**Refusals** say what to do next:

- No cut meets the faces: "along this direction the faces reach from 0 to 4" [run, without the wording].
- `count` is 1 and neither end is given, so there is nothing to cut; a direction of length zero; cuts closer together than rounding allows.

## What is cut

- **Every chosen face that a cut crosses,** also a face between two solids. Two boxes that share a face stayed two solids [run].
- **Only the surface.** A cut adds corners and edges, and doesn't divide the inside.
- **A face that isn't chosen** isn't cut, but gets new corners on the edges it shares with one that is.
- **Loose wires** aren't cut, because they belong to no face.

| Case | What happens |
|---|---|
| L-shaped faces, combs, U-shaped holes | each crossing is cut on its own [run] |
| A cut crosses holes | the cut goes from the outline to the hole and on from its other side [run] |
| A cut only touches a hole at one corner | the face needs one more cut, from another corner of the hole to the outline, because a loop may not touch itself. The command adds it [run] |
| A cut through a corner, or along an edge or a face | uses what is there [run] |
| A cut almost through a corner | uses that corner if it is closer than a millionth of the band's width, or 16 rounding steps. Otherwise there is a very narrow piece [run] |
| Points or wires on a face, beside the cut | stay, on the right piece [run] |
| Points or wires on the cut | refused, naming them, as when splitting into triangles [run] |
| Edges with more than two faces | all faces round the edge get the new corner [run, with the two boxes] |
| Curved edges and faces with a curved surface | refused, naming the edge or face [read] |
| Faces that are really bent | refused: "split it into triangles first". Cutting would fold the face again and change the shape. After a split it works [run] |
| The same call again | changes nothing and adds no undo step [run] |

**Trial with random shapes:** 1,186 prisms with up to 4 holes in each end, cut along x, diagonally and in random directions, some of them turned, some with corners on the cuts. None was refused, all were
valid, and no face was left across a cut. The volume changed by less than 1e-14 of its size, and undo and redo were exact [run].

## Rounding, and what it needs from stage 1

- **If the direction is an axis,** the new corners have exactly the coordinate that was asked for. On slanted edges they are still off the edge by up to about a rounding step.
- **Today that is refused** before any face is looked at: `split_edge` wants a point exactly on the edge [read, `editor_impl_vertex_edge.h:312`].
- **The new corners are well inside the tolerance.** On turned plates, up to 1,000 units from the origin, the worst was 2.5 rounding steps off its plane. The tolerance is at least 16 [run].

Three things follow:

1. **Edges are split at a fraction, not at a point.** A new primitive takes an edge and a list of fractions, computes the points itself, and then asks the shared function once for each face around it.
   `split_edge_at` does this for curved edges already [read, `editor.h`]. Passing points failed for one turned box [run], probably because a short piece near the origin has smaller rounding steps than the whole edge [inferred].
2. **A request to stage 1: adding corners on an edge must not change whether a face counts as flat.** The prototype measured from the average of the corners, and that average moves when corners are added. 19 of 100 squares
   with corners rounded to 32-bit numbers were refused at 64 bands. Measured from the middle between the highest and lowest corner, none of 40 were [run]. The measure for the face's length needs the same care.
3. **Narrow bands have a smaller tolerance,** because it follows the narrow side. That matters only for faces with many corners that were rounded before. For a disc with 48 corners in 32-bit numbers,
   7 of 29 were refused at 16 bands and 27 of 29 at 64. None were after splitting it into triangles first [run]. The message says: "use fewer bands, or split this face first".

## Values, keys and outputs

| What | After the cut |
|---|---|
| Materials and other values on faces and their sides | copied to every piece [run] |
| UVs and values at vertices | interpolated along the cut edge. All 218 corners were right, to rounding [run] |
| Edge values and seams | both halves of a cut edge keep the value. New edges have the column's default, so they are no seam [run] |
| Solid and empty marks | copied to every piece [read, `editor_impl_split.h`] |
| Other values on a solid's inside | can be lost [run], as in the parent plan |
| Keys of old vertices, uncut edges and uncut faces | stay |
| Keys of cut faces and cut edges | are gone until undo |
| New keys | follow from the old ones. A reversed list of faces gave the same keys [run] |

- **Outputs:** `faceIds` (the pieces) and `sourceIds` (the face that each came from), as in the parent plan's `triangulate`. Also `vertIds`, the new corners, and `version`. Faces that weren't cut aren't listed.
- **The helper also returns `faces`:** the chosen faces as they are now, pieces and uncut ones. A second call in another direction needs that list.

## Bands first, then split and bend

- **The parent plan's diagonals still match after bands were cut.** For the box, for plates 0.2 and 0.05 thick, for a plate turned by 30° and for an L-shaped wall, the volumes were equal to 4 digits to those of meshes made
  with bands: 0.994 with 4 bands, 1.000 with 16 and 64 [run]. The same holds for a thin plate turned at random and cut along its own long side [run].
- **A bend round an axis needs no triangles:** each band stays flat. With a round hole in the bend it does, because the hole has corners between the cuts. The option `split` of `setPositions` handled that, with volumes
  of 0.997 at 4 bands and 0.999 at 8 [run].
- **The other order also works** [run], but gives many more faces.

## What it is built on

| Base | For | Against |
|---|---|---|
| **`split_edge`, `split_face` and `connect_loops`** (recommended) | Work on every mesh, carry values, go through holes, and are undone exactly | The command has to find the cuts and their order itself, about 400 lines in the prototype |
| Imprint | Made for drawing lines on faces | Needs a wire on the face for each cut first. It can't cross a hole [read, `editor_impl_imprint.h`], and it ends in the same function as `split_face` |
| Booleans | Handle every crossing | Only for quantized meshes [read, `csg/evaluate.h:50`], and make a new mesh. They join pieces of one face again, so the cuts would vanish [read, `csg/merge.cc:81`] |
| `dcc/region_clip.h` | – | Only answers whether something is inside a region [read] |

- **The steps:** find the corners that are on a cut, split the edges, find the cuts in each face, and divide the face at the cut nearest its middle until none is left.
- **`ops/bands.h`** is a plain function over `Editor<C>`. The command checks the inputs and calls it.
- **All or nothing, and one undo step** [run].

## Speed

| What, in one call [run] | Time | Of that, the check for crossing faces |
|---|---|---|
| A box, second call: 402 to 20,400 faces | 11.5 s (142 s before the repair) | 7.7 s (138 s) |
| A mesh of 20,400 faces, one cut | 0.5 s | 0.3 s |
| The same, 9 cuts | 2.5 s | 2.0 s |
| A disc with 1,000 corners, 99 cuts | 1.5 s | 1.0 s |

- **The repair:** the check sorts faces into cells whose size is chosen once, from the faces at that time [read, `face_grid.cc:255`]. After a box was cut into small pieces, nearly all of them were in the same few
  cells. When more than half of the faces have changed, the cells are now chosen again.
- **The check isn't skipped.** The surface stays the same only for faces that are exactly flat. The others are folded again within the tolerance, which can push them through another solid that is closer than that (found by the parent plan's second
  pressure test). Skipping it for exact cuts can come later.
- **A turned box** took 3.3 s for 402 faces, mostly because each new corner checked its whole faces again [inferred]. The new primitive checks once.
- Undoing the 20,400 faces took 0.1 s and redoing them 3.9 s.

## What the procedural graph can share

- **The seam is the function that finds the cuts:** from outlines and planes to the places on edges and the pairs of corners to connect. It needs no editor, so it should be a file of its own.
- **The writing isn't shared.** PD-005 keeps operators that change a mesh on the editor, and shapes in the graph have their points on whole steps [read, `shape/shape.h`].

## Stages

1. **UberTopo,** after stage 1 of the parent plan. It doesn't need stage 2, but the tests that bend do.
   - The primitive that splits an edge at fractions, the repair of the cells, `ops/bands`, and the command with its messages.
   - Tests: the table of cases; 200 random prisms with holes; volumes of the twisted box, the thin plate and the bent sheet; all values and keys; undo and redo; the same call twice; refusals that leave the mesh
     as it was; `float` and quantized meshes; a time limit for 20,000 faces, by hand.
2. **forgedcc** (for its session).
   - `cutBands` in `geometry.ts`, which drops the cached view like the other edits.
   - `docs/scripting-geometry.md`, "Editing": the two calls above, and the order: holes first, then bands, then one `setPositions` with `split`. `docs/plugins.md`, "Flat faces": the function for plugins.
   - Then the trial with a model that the parent plan has: "twist this box", "bend this plate in its middle".

## Left out on purpose

- Bands of different widths, cuts that aren't parallel, and cuts in several directions in one call.
- Commands that bend, and choosing the number of bands from an angle. The guide says how many are enough: for 45°, 4 bands are within 1 % and 16 within 0.1 %.
- Joining bands into larger faces again, dividing the inside of a solid, and going round points and wires on a cut.
- The graph's ops, which get a plan of their own.

## Not checked yet

- **Quantized and `float` meshes.** They don't get the tolerance, so most slanted cuts would be refused there. Open: should the command say so at once?
- **Far from the origin:** 100,000 units away, working out which side is solid failed after the cut for 41 of 115 turned plates 4 wide. 5 of 120 couldn't even be made there. More faces make the check of the
  volume less certain [inferred]. Up to 1,000 units there was no failure [run].
- Everything through coredcc and forgedcc: the command, drags, pictures and saved files.
- Curved edges, and edges with more than two faces outside the two boxes.
