# Wires of generated power lines, drawn as copies

Status: **draft 1** (2026-12-26). Not pressure-tested, not approved.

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
- Clicks on wires work, and select the object. No document reference names a wire yet.
- For a line of 1,050 poles with 4,208 wires the list takes 8 to 17 ms. The graph's first run takes 590 to 730 ms [run].
- UberTopo gets one pull request in two stages, then forgedcc gets one.

## For the owner

1. **Is it enough that a click on a wire selects the object, without naming the wire?** A name needs a new list of wires in the
   document's paths, with its own rules for undo and lost wires. Nothing uses one yet. I recommend yes.
2. **May far wires look dotted in a quick picture?** A wire of 2 cm is thinner than a pixel beyond about 22 m (1,024 pixels high,
   50° view) [inferred]. Accumulated pictures average it correctly [read]. A least width in pixels would be the renderer's work, for
   all thin things. I recommend doing nothing now.

## The tube

- **Sides:** 6, with smooth normals around and along the wire. The width seen from the side is then between 87% and 100% of the
  real one.
- **Pieces:** equal steps in plan, `n = ceil(d / sqrt(8 a e))`, at least 1 and at most 256.
  - `d` is the span in plan, `a` the catenary's own parameter, `e` the allowed error.
  - A chord over a step `dx` is `dx² / (8 a)` away from the curve, at every slope. This holds while `dx` is small against `a`.
  - 200,000 random wires [run]: the error is at most 1.01 `e` while the sag is below a tenth of the span, and at most 1.36 `e`
    for the deepest wires. A test allows 1.4 `e`.
  - With a radius of 1 cm, only a sag of more than about 330 m needs more than 256 pieces [inferred]. Those get a larger error.
- **`e` is half of the radius,** so the drawn tube always overlaps the real wire. Triangles of the kept line's 32 wires [run]:

  | `e` | Most pieces in a wire | Triangles, all 32 |
  |---|---|---|
  | half of the radius (3 or 5 mm) | 16 | 6,112 |
  | 1 mm | 33 | 12,352 |
  | 10 mm | 11 | 4,288 |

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
  below 60° [inferred], and is left as it is.

## Tubes and copies

- **A prototype's key** is a hash of: a version number of the tube code, the vector between the ends in steps, `a`, and the radius.
  Material, ids and place aren't in it.
- Two wires that differ only by a turn about the vertical or a shift share a tube, since `wire.span` puts both in the same frame
  [read]. On flat ground a line needs about one tube for each kind of wire. On uneven ground nearly every pair of poles has its own:
  4,208 wires had 2,094 tubes [run].
- **A copy's key** is a hash of the placement's id, the wire's id in its body, and a count for placements that are shown twice.
  All 4,208 keys were different, and the same after a second run [run].
- **The list's version** comes from the process's counter, as the mesh's does.
  - If the new list has the same content as the block's last one, the block keeps the old list with its version.
  - With another seed for the poles' materials, the mesh changed and the list didn't [run].
  - A block without wires has an empty list with version 1.
- **A moved pole** changes the wires at that pole only: 8 of 4,208. The others keep keys and tubes. This is [inferred] from the ids
  and from `test_shape_wire`; the prototype didn't move a pole.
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

| Hit | `instance` | `element` | `instanceKey` |
|---|---|---|---|
| A face of the block's own mesh | -1 | its number in the picture | 0 |
| A wire | its place in the list | 0 | the copy's key |

- **How:** `InstanceIndex` writes the place into each hit. So the block picks its own mesh into a sink of its own, with one
  prototype for each placement, and adds that sink's result with instance -1. coredcc doesn't change.
- All 4,424 clicks that hit a face gave the same face as today, at the same distance and in about the same time [run].

### What changes with it

- `picture_face` becomes "the element, if the instance is -1". It gives no face for a wire. `picked_face` gives -1 and the number.
- `generated_hit_ref` gives no reference for a wire.
- forgedcc's `pickKey` keeps its parameters, since it passes both numbers on [read]. On a wire it gives `undefined`.
- Region picks of faces give the same numbers as now, never wires. Region picks of instances give wires.
- Saved selections and undo aren't affected: they hold ids, not a hit's numbers [read].
- Tests in `test_dcc_proc_generated`, `…_picking` and `…_faces` state the old numbers and have to change. That is the only reason
  for which an existing check may be edited.

### Clicks on wires

- Picking tests the tube's triangles, the same ones that the picture has.
- coredcc's shape for a rod would be faster to test, but a thin shape wins over the wall behind it, within the whole pick radius
  [read]. A click on a wall near a wire would then select the wire.
- With triangles the wall wins, because it covers the pixel. Over the sky, a wire within the pick radius is found.
- 6,000 clicks with a radius of 8 pixels and 6,000 with none, on or near a wire and on faces: no click that covered a face gave a
  wire that only was near, and none gave another face than it does without wires [run].
- A click takes 0.06 to 0.18 ms with wires and 0.01 to 0.09 ms without [run]. No search structure for the tubes is needed.

## The block's members, and hosts

- **`wires`** stays the count. Its description becomes "How many wires are shown".
- **`localBounds`** includes the tubes, as coredcc asks [read]. A block with nothing but wires has bounds for the first time, and
  can be picked.
- **`byteSize`** adds the list: 0.75 MB for 4,208 wires, next to 115 MB for the block's own mesh [run].
- **`Failed`:** more than coredcc's 4,194,304 copies gives a sentence like the one for too many triangles.
- **Materials:** a wire's name without a material gives forgedcc's usual sentence, "No material for 'wire'" [read].
- **A host that doesn't draw copies** sees what it sees today, and `wires` still tells it the count. No setting is needed.

## Costs

A line of 1,050 poles on uneven ground, 4,208 wires, 2,094 tubes. The program ran twice, and the two times differ.

| | Time [run] |
|---|---|
| The graph's first run, for comparison | 590 to 730 ms |
| The list with its hashes | 8 to 17 ms |
| coredcc reads and checks the list | 0.3 ms |
| All 2,094 tubes made | 24 to 38 ms |
| All tubes made and checked by coredcc, once | 45 to 63 ms |

- **One moved pole:** the whole list again (8 to 17 ms) and 8 new tubes, about 0.2 ms [inferred]. The graph's own run was measured
  at 484 ms before [read], so the list isn't worth making piece by piece.
- **Triangles:** 854,000 drawn for the wires, 661,000 in the block's own mesh [run]. The tubes themselves have 431,000.
- **forgedcc** drew 8,996 copies of about 3,000 meshes in its own test line: 74.5 ms for the first picture, 22.4 ms after a moved
  pole [read]. For this block's wires it is **not checked**.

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
- **List:** the same after another material on a pole; after a moved pole only that pole's keys and tubes differ; one placement
  shown twice gives two keys.
- **Picking:** rays through every triangle, the block's own and the tubes', against `pickScene`: face or wire, key and distance. The
  test already works so for faces. Also clicks at walls behind wires, with and without a pick radius.
- **A block with only wires:** bounds, picking, drawing.
- **coredcc's checks:** `InstanceBuffers` and `GeometryBuffers` accept every list and tube, among them the kept documents'.

## forgedcc, in a pull request after this

It moves the pin, and has to do the rest together with it, since drawing starts at once.

- `source/forgedcc/host/generated.{h,cc}`: the sentence "has 32 wires, which can't be drawn yet" goes, with `wiresOf`.
- `source/forgedcc/ts/pick.ts`: comments only.
- `tests/render/generated/test_generated.cc`: the case `wires` expects no warning, and compares the picture with the tubes made as
  ordinary meshes.
- `tests/render/generated/test_cut.cc`: it allows only warnings about wires. A cut through wires adds their small sections to the
  object's area, which the test has to count [inferred].
- Tests that call `pickKey`: a face behind wires, and a wire.
- `docs/headless.md`, `docs/scripting-geometry.md`: wires are drawn; `pickKey` gives nothing on one.
- **Bounced light** doesn't know copies yet [read]. Wires get light from it but don't block or reflect any. They are too thin to
  matter, and poles stay in the block's own mesh.
- **Cut view:** no change. It cuts at most 4,096 copies in one plane, leaves out the others and says so [read]. A horizontal cut
  through more than 4,096 wires can reach that.
- **Limit:** forgedcc draws 1,048,576 copies in a scene [read].

## Risks

- **A script or tool reads `hit.instance` as a placement.** I found none in UberTopo or forgedcc outside the tests [read].
- **Different computers make different tubes.** The tube uses litestl's own `sinh` and no `libm`; the six directions around the wire
  are constants in the code. Keys are hashes of the inputs, not of the triangles.
- **The tube code changes without a new version number.** Then a renderer keeps old tubes. A test compares the hash of a few tubes
  with a kept one, and says which number to raise.

## Not checked

- A picture. The prototype had no renderer.
- A pole moved through the graph, and forgedcc's times for this block.
- Whether forgedcc's shadow maps show wires well. A wire is thinner than a texel in a large scene [inferred].
