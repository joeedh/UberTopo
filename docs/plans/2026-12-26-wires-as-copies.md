# Wires of generated power lines, drawn as copies

Status: **draft 2** (2026-12-26), after the [pressure test](2026-12-26-wires-as-copies/pressure-test.md). The owner answered both questions as recommended
([PD-039](../procedural-decisions.md#pd-039-wires-as-copies-two-simple-answers-2026-12-26)). **Done and merged:** both stages in UberTopo#29
([outcome](2026-12-26-wires-as-copies/outcome.md)), forgedcc's part in forgedcc#130.

What draft 2 changed:
- forgedcc has more to change. Otherwise every picture with bounced light warns about copies, for buildings without wires too, and a
  cut through a pole reports an overlap.
- A rectangle that selects objects tests the tubes' triangles, not only their boxes.
- `materials` lists the wires' names too. A wire's hit has the domain Face.
- The limit of the tube's error is only for wires that aren't bent sharply.
- Pictures, a moved pole and forgedcc's times are no longer open.

Marks: [run] a throwaway prototype did it, [read] seen in the code, [inferred] follows from those, **not checked**.

## Summary

- `ubertopo.Generated` shows a graph's output as one mesh. Wires have no faces, so today they are only counted.
- The block will also implement coredcc's `RenderInstances` and list its wires as copies of thin tubes. forgedcc draws such a
  list already.
- A tube follows the wire's own catenary to within half of the wire's radius. It has 6 sides and closed ends, about 190 triangles
  for a wire of 40 m.
- Wires with the same span, height difference, sag and radius share a tube. The kept power line has 32 wires and 28 tubes [run].
- The numbers in a pick change. A face of the block's own mesh gets instance -1 and its number in the picture. An instance of 0 or
  more is a wire.
- A click on a wire selects the object.

## For the owner

Both were answered with yes on 2026-12-26 (PD-039).

1. **Is it enough that a click on a wire selects the object, without naming the wire?** A name needs a new list of wires in the
   document's paths, with its own rules for undo and lost wires. Nothing uses one yet. I recommend yes.
2. **May thin wires look rough in two cases?** Both are the renderer's work, for all thin things. I recommend doing nothing now.
   - Far wires are dotted in a picture with 1 sample. With 64 they fade evenly [run]. A wire of 2 cm is thinner than a pixel
     beyond about 22 m (1,024 pixels high, 50° view) [inferred].
   - A wire's shadow on the ground is a row of spots, with 1 sample and with 64 [run]. The wire is thinner than a texel of the
     shadow map [inferred].

## The tube

- **Sides:** 6, with smooth normals around and along the wire. The width seen from the side is then between 87% and 100% of the
  real one.
- **Pieces:** equal steps in plan, `n = ceil(d / sqrt(8 a e))`, at least 1 and at most 256.
  - `d` is the span in plan, `a` the catenary's own parameter, `e` the allowed error.
  - A chord over a step `dx` is `dx² / (8 a)` away from the curve, at every slope. This holds while `dx` is small against `a`.
  - 200,000 random wires [run]: the error is at most 1.01 `e` while the sag is below a tenth of the span, and at most 1.36 `e`
    for the deepest wires. A test allows 1.4 `e` where `a` is at least 4 radii.
  - In sharper bends the error reached 1.57 `e`, still below the radius, and some tubes fold over themselves [run]. The worst cases
    had `a` below the radius, which no real wire has. They are drawn as they are.
  - With a radius of 1 cm, only a sag of more than about 330 m needs more than 256 pieces [inferred]. Those get a larger error.
    With a radius of 1 mm, spans of 1 to 8 km were up to 47 mm off [run].
- **`e` is half of the radius,** so the drawn tube always overlaps the real wire. The kept line's 32 wires have 6,112
  triangles, and at most 16 pieces each [run].
- **Ends:** closed, with a flat cap of 4 triangles. The cut view fills closed meshes only [read].
- **Size:** `12 n + 8` triangles and `6 (n + 1) + 12` vertices.
- **One face number** for the whole tube, so that outlines don't show its edges. No UVs.
- **Where it starts:** a wire's frame stands exactly on its first connector [read]. In the kept line the conductors start 0.015 mm
  from the insulator's face, and the earth wires start inside the pole, 95 mm from its surface [run].
- **Where it ends:** the block's own curve has both ends in whole steps of 1/8192 m; `a` is a double [run]. So the far end is
  rounded. Between a wire's end and the next one's start there are at most 0.08 mm in the kept line [run].
- **Long lines:** a list has its transforms as floats. In a line 40 km long the same gap is up to 1.7 mm [run]. The block's own mesh
  has floats too, so poles are off by as much [inferred].
- Where a line turns at a pole, two closed ends meet at an angle. The gap outside the bend is smaller than the radius for turns
  below 60° [inferred], and is left as it is. In the kept line it shows as a small notch from 1 m away [run].

## Tubes and copies

- **A prototype's key** is a hash of: a version number of the tube code, the vector between the ends in steps, `a`, and the radius.
  Material, ids and place aren't in it.
- Two wires that differ only by a turn about the vertical or a shift share a tube, since `wire.span` puts both in the same frame
  [read]. On flat ground a line needs about one tube for each kind of wire. On uneven ground nearly every pair of poles has its own:
  4,208 wires had 2,094 tubes [run].
- **What is listed:** the wires of `PlacedMesh::placements`. `build_placed_mesh` has already dropped a body that is there twice with the
  same id in the same place, so its wires are listed once, as its faces are.
- **A copy's key** is a hash of the placement's id, the wire's id in its body, and a count for placements that have the same id in
  different places.
  All 4,208 keys were different, and the same after a second run [run].
- **The list's version** comes from the process's counter, as the mesh's does.
  - If the new list has the same content as the block's last one, the block keeps the old list with its version. The list is
    therefore a member of the block's output, not of `GeneratedPicking`, which blocks share by content.
  - After a failed run and its repair the list has a new version, and the same keys and tubes [run]. That costs one upload.
  - Two blocks that show the same graph have a list each, with the same keys [inferred].
  - With another seed for the poles' materials, the mesh changed and the list didn't [run].
  - A block without wires has an empty list with version 1.
- **A moved pole** changes the wires at that pole only: 8 of 4,192 got another tube, and 4 of them another place. No key came or
  went. Undo gives the first list again [run].
- **Tubes aren't stored.** The list keeps each tube's few numbers, and `fillPrototype` makes the triangles when it is asked.
- **Material:** each wire's name as it is (`steel`), else the placement's, as for faces. Different materials don't need different
  tubes, because a copy states its own material.

## Picking

### The conflict

- Today a hit's `instance` is a place in `PlacedMesh::placements` and `element` a face of that placement's body.
- coredcc's `pickScene` asks `instanceKey` for every instance of 0 or more, as soon as the block has `RenderInstances` [read].
- With a list added and nothing else changed, 61 of 200 clicks gave a face of the block's own mesh together with the key of an
  unrelated wire [run].

### The new numbers

| Hit | `domain` | `instance` | `element` | `instanceKey` |
|---|---|---|---|---|
| A face of the block's own mesh | Face | -1 | its number in the picture | 0 |
| A wire | Face | its place in the list | 0 | the copy's key |

- **How:** `InstanceIndex` writes the place into each hit. So the block picks its own mesh into a sink of its own, with one
  prototype for each placement, and adds that sink's result with instance -1. coredcc doesn't change.
- All 4,424 clicks that hit a face gave the same face as today, at the same distance and in about the same time [run].

### What changes with it

- `picture_face` becomes "the element, if the instance is -1". It gives no face for a wire. `picked_face` gives -1 and the number.
- `generated_hit_ref` gives no reference for a wire.
- forgedcc's `pickKey` keeps its parameters, since it passes both numbers on [read]. On a wire it gives `undefined` [run].
- Region picks of faces give the same numbers as now, never wires. Region picks of instances give wires.
- **A rectangle that selects objects** asks every domain of `domains()`, which now has Instance [read]. coredcc's `InstanceIndex`
  compares turned boxes only, and the box of a hanging wire is mostly air. 24 of 24 small rectangles in the air near a wire selected
  the line [run].
  - So the block takes candidates from `InstanceIndex` and then tests the tube's triangles, as it does for faces. A tube whose
    box is wholly inside the rectangle is taken without that.
    `test_dcc_proc_generated_picking` already states the rule: an object is in a region if a face is, not if only its box is.
- Saved selections and undo aren't affected: they hold ids, not a hit's numbers [read].
- Tests in `test_dcc_proc_generated`, `…_picking` and `…_faces` state the old numbers and have to change. That is the only reason
  for which an existing check may be edited.

### Clicks on wires

- Picking tests the tube's triangles, the same ones that the picture has.
- coredcc's shape for a rod would be faster to test, but a thin shape wins over the wall behind it, within the whole pick radius
  [read]. A click on a wall near a wire would then select the wire.
- With triangles the wall wins, because it covers the pixel. Over the sky, a wire within the pick radius is found.
- 12,000 clicks on faces and on or near wires, half of them with a radius of 8 pixels: no click that covered a face gave a wire that
  only was near, and none gave another face than without wires [run].
- A click takes 0.06 to 0.18 ms with wires and 0.01 to 0.09 ms without [run]. No search structure for the tubes is needed.

## The block's members, and hosts

- **`wires`** stays the count. Its description becomes "How many wires are shown".
- **`localBounds`** includes the tubes, as coredcc asks [read]. A block with nothing but wires has bounds for the first time, and
  can be picked.
- **`byteSize`** adds the list: 0.75 MB for 4,208 wires, next to 115 MB for the block's own mesh [run].
- **`Failed`:** more than coredcc's 4,194,304 copies gives a sentence like the one for too many triangles. So does a wire whose
  coordinates don't fit into floats, because coredcc refuses such a list.
- **`materials`** lists the wires' names too. Without that, a script that makes a material for each name misses `wire` [run].
- **Materials:** a wire's name without a material gives forgedcc's usual sentence, "No material for 'wire'" [run].
- **A host that doesn't draw copies** sees what it sees today.
- **The mark for wires:** all copies of a block of the type `ubertopo.Generated` are wires, and forgedcc asks for the type
  (`generated_of`). coredcc has no place for such a mark, and a flag in the block would say the same as its type. If bodies
  become copies too (stage 5 of the [generated output](2026-12-24-generated-output.md)), each list or copy needs a mark.

## Costs

A line of 1,050 poles on uneven ground, 4,208 wires, 2,094 tubes. The program ran twice, and the two times differ.

| | Time [run] |
|---|---|
| The graph's first run, for comparison | 590 to 730 ms |
| The list with its hashes | 8 to 17 ms |
| All tubes made and checked by coredcc, once | 45 to 63 ms |

- **One moved pole:** the whole list again (8 to 17 ms) and at most 8 new tubes. The graph's own run
  took 470 to 510 ms and the block's mesh 120 ms [run], so the list isn't worth making piece by piece.
- **Triangles:** 854,000 drawn for the wires, 661,000 in the block's own mesh [run].
- **forgedcc**, whole requests at 1,024 pixels with 4,192 wires [run]: pictures take about as long as without wires. The first horizontal
  cut took 2.0 s, and 1.0 s without. The pressure test has the table.

## What stays the same

- Bodies, their hashes and draw keys (PD-017), and the graph's results.
- Every byte of the block's own mesh, and `kPlacedMeshVersion`.
- Saved documents and their version, and the kept texts. `test_dcc_proc_generated_kept` compares the mesh and the count, not the
  bounds [read].
- coredcc.

## Stages

1. **`shape/`, without coredcc:** `wire_tube.{h,cc}` (numbers in, triangles out) and `wire_list.{h,cc}` (placements in; tubes,
   copies, hashes and bounds out).
2. **`dcc/proc/`:** `RenderInstances` on the block, the new pick numbers, picking wires, `localBounds`, `byteSize`, `Failed`, and
   `docs/design/procedural-generated-block.md`.

Both go into one pull request, so that master never has the wrong keys described above.

### Tests

- **Tube against the catenary:** `ReferenceWire` in `shape_wires.h` finds the curve from its equations with libm, without our code.
  Points on the tube's axis have to be within 1.4 `e` of it, and corners a radius from the axis. Random spans, slopes and depths.
- **Tube as a mesh:** every edge has two triangles, the volume is positive and that of a 6-sided rod, both ends are at the wire's
  ends.
- **Sharing:** turned and shifted wires give one tube. Another radius, sag or height gives another.
- **List:** the same after another material on a pole; after a moved pole only that pole's tubes and places differ, and no key; one
  placement shown twice gives one copy, and the same id in two places gives two keys.
- **Rectangles:** in the air beside a wire they select nothing, and across a wire they select the object.
- **Picking:** rays through every triangle, the block's own and the tubes', against `pickScene`: face or wire, key and distance. The
  test already works so for faces. Also clicks at walls behind wires, with and without a pick radius.
- **A block with only wires:** bounds, picking, drawing. Also a list that becomes empty, and a failed graph that is repaired.
- **coredcc's checks:** `InstanceBuffers` and `GeometryBuffers` accept every list and tube, among them the kept documents'.

## forgedcc, in a pull request after this

It moves the pin, and has to do the rest together with it, since drawing starts at once.

- `source/forgedcc/host/generated.{h,cc}`: the sentence "has 32 wires, which can't be drawn yet" goes, with `wiresOf`.
- **The warning "Bounced light leaves copies out"** appears in every picture with bounced light, which `studio` has by default [run].
  - It also appears for a building without wires. `hasCopies` asks whether an object has a list, not whether the list has copies.
    It has to skip empty lists.
  - For wires it has to say nothing. The extractor marks the list of a generated block as wires (it knows the block by `generated_of`),
    and `hasCopies` skips marked lists. Other copies, such as trees, still give the warning.
- **Overlaps in a cut:** the kept line's earth wires start inside the poles, so a cut through a pole reports "Line, Line" [run]. The
  cut leaves out an overlap between a marked wire and its own object's mesh.
- `document.summary` says `instances: 0` for each generated object without wires [run]. It should leave the member out there.
- `source/forgedcc/ts/pick.ts`: comments only.
- `tests/render/generated/test_generated.cc`: the case `wires` expects no warning, and compares the picture with the tubes made as
  ordinary meshes.
- `tests/render/generated/test_cut.cc`: it allows only warnings about wires. A cut through wires adds their small sections to the
  object's area, which the test has to count [run].
- New cases: `studio` pictures of a line and of a building have no warning about copies, and a cut through a pole has no overlap.
- Tests that call `pickKey`: a face behind wires, and a wire.
- `docs/headless.md`, `docs/scripting-geometry.md`: wires are drawn; `pickKey` gives nothing on one.
- **Bounced light** doesn't know copies yet [read]. Wires get light from it but don't block or reflect any. They are too thin to
  matter, and poles stay in the block's own mesh.
- **Limit of a cut:** if a plane crosses more than 4,096 copies of an object, all its crossing copies are left out, with a warning
  [read]. A horizontal cut of a long line can reach that.
- **Limit of a scene:** 1,048,576 copies. An object that goes over it isn't drawn at all, so its poles are missing too [read].

## Risks

- **A script or tool reads `hit.instance` as a placement.** I found none in UberTopo or forgedcc outside the tests [read].
- **Different computers make different tubes.** The tube uses litestl's own `sinh`, no `libm`, and constant directions around the wire.
- **The tube code changes without a new version number.** Then a renderer keeps old tubes. A test compares the hash of a few tubes
  with a kept one, and says which number to raise.

## Not checked

- The mark for wires in forgedcc: the prototype changed nothing there.
- More than 4,192 wires in forgedcc, and both of its limits above.
