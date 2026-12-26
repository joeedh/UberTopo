# Wires as copies: outcome

Part of [the plan](../2026-12-26-wires-as-copies.md).

## Stage 1: tubes and the list of wires, without coredcc (2026-12-26)

### What is built

- **`shape/wire_tube.h`:** `make_tube` gives the triangles and normals of a tube from its few numbers (`TubeShape`), `tube_box` its exact
  box, and `tube_key` its key. `kWireTubeVersion` goes into the key.
- **`shape/wire_list.h`:** `build_wire_list` takes `PlacedMesh::placements` and gives a `WireList`: tubes, materials, an origin, and for each
  copy a transform, a tube, a key and a material. It also has the box of all copies, a hash of the content, and `bytes()`.

### For stage 2

- **Call it with the placements of the block's mesh.** Then there are exactly `PlacedMesh::wires` copies.
- **The arrays are laid out as in coredcc's `InstanceList`,** so `transforms`, `tube` and `material` can be copied as they are. Keys have to be
  turned into coredcc's `Hash128`. Each prototype has one material, -1.
- **Keep the old list** if `content` is the same.
- **Mirrored placements** give a transform with a negative determinant, which coredcc expects. The tube itself isn't turned round.
- **The list has no version.** That belongs to the block.
- **It fails with a reason** if there are more than `most` wires (`kMostWires` is coredcc's limit), or if a wire doesn't fit into floats.

### What differs from the plan

- The plan said that a placement shown twice gives two keys. `build_placed_mesh` drops such a placement, so there is one copy. Two keys come
  only from one id in two places. The plan is corrected.
- A wire that is too thick or too far away for floats is an error. The plan didn't mention it.

### Tests

- **`test_shape_wire_tube`:** six wires with numbers found by hand, and 1,000 random ones, against `ReferenceWire`. The largest error was 1.003 of
  the allowed one, where `a` is at least 4 radii. A test keeps the hashes of four tubes and says which version to raise.
- **`test_shape_wire_list`:** every copy against the parts of its body: ends, radius, material, volume, box. Also sharing, a moved pole, mirrored
  and flat placements, a line 2,000 km away, and the power line of plan 6 as tables and as an assembly.
- **18 faults were put into the code on purpose,** one at a time. One wasn't found at first: a content hash without the materials. A test
  for that was added, and now each fault makes a test fail.

### Times

4,200 wires with 2,050 tubes, on a busy machine, in three runs:

| | Time |
|---|---|
| The list with its boxes and hashes | 18 to 21 ms |
| The triangles of all tubes | 9 ms |

- The prototype took 8 to 17 ms for a list of about this size.
- The list keeps 0.5 MB.

### Not tested

- Other compilers, until CI has run. The kept hashes show whether they make the same tubes.
- Tubes that fold over themselves in very sharp bends. They are drawn as they are.
- `content` compared with `kMostWires` copies, and the memory of such a list.

## Stage 2: the block lists its wires and picks them (2026-12-26)

### What is built

- **`dcc/proc/generated_wires.h`:** `GeneratedWires` has the list of one block's wires. It answers coredcc's `RenderInstances`, and clicks and
  rectangles on wires.
- **The block `ubertopo.Generated`** implements `RenderInstances`. Its bounds, `byteSize`, `materials` and `wires` cover the wires. The list has a
  version of its own, which stays while no wire changes.
- **The new numbers of a pick:** a face has the instance -1 and its number in the picture. An instance of 0 or more is a wire.
- **`Failed`** with a reason, if a wire doesn't fit into floats or there are too many.
- **The mark for forgedcc is the block's type.** `dcc::generated_of(library, block) != nullptr` means that all copies of the block are wires.
  forgedcc's extractor asks this already. Nothing new was needed.
- The guide for hosts is up to date: [procedural-generated-block.md](../../design/procedural-generated-block.md#wires).

### What differs from the plan

- **A rectangle around a whole line was too slow, but because of the faces.** It took 54 ms for 283,000 faces and 2 ms for 4,192 wires. Faces of a
  placed body whose box is wholly inside the rectangle are now taken without testing their triangles. That takes 10 ms.
- **`GeneratedPicking` has one prototype for each placement,** not for each different body, because coredcc's sink has to give the number in the
  picture. That costs a little memory for each placement: a test's bound for two more of them went from 400 to 700 bytes.
- **`localBounds` uses coredcc's box of the list.** `WireList::box` is rounded another way, and coredcc asks that the bounds contain its own.
- **A wire without a material of its own** has the one of the placed part that it is in, as the plan says. So the empty name is listed only if
  that part has none either.

### Existing checks that changed

All state the old numbers of a pick, except the last.

| Test | Before | Now |
|---|---|---|
| `test_dcc_proc_generated`, `picked` | The hit's instance is 0 | -1 |
| `test_dcc_proc_generated_picking`, `check` | Instance and element are the placement and the row in its body | -1 and the number in the picture, or a wire's place, 0 and key. Rays, rectangles and object selections count wires too |
| The same, `test_sharing` | The second hit's instance is 0 | -1 |
| `test_dcc_proc_generated_faces`, `test_functions` | Hits without a face are numbered by placement | -1 with a number past the end, and any instance of 0 or more. The other checks use the instance -1 |
| `test_dcc_proc_generated_picking`, memory | Two more placements cost less than 400 bytes | Less than 700, for the prototypes |

The helpers of the picking test moved to `proc_generated_picks.h`, which the new test uses too. `test_dcc_proc_generated_kept` now also gives
the lists and tubes of the kept documents to coredcc's `InstanceBuffers` and `GeometryBuffers`.

### Tests

- **`test_dcc_proc_generated_wires`** (3 s):
  - The list and all tubes against stage 1's code, through coredcc's own checks. Bounds, keys, materials and size.
  - When the list keeps its version and when not: another material on a pole, a moved pole, undo, an output without wires, a failed run and its
    repair.
  - 40 random edits, among them of the sag, two blocks with one graph, a wire too large for floats, and a block with only wires, also stretched and mirrored.
  - Rectangles in the air beside each wire, on it, and narrower than it. Clicks beside wires, with a wall behind and with nothing behind.
- **`test_dcc_proc_generated_picking`:** rays and rectangles on the power line against all triangles. 427 rays hit, 286 of them a wire.
- **16 faults were put into the code on purpose,** one at a time, and each made at least one test fail: a version that always changes or never does, a
  failed run that keeps its search, bounds, size and materials without the wires, faces with instance 0, a face's row in place of its number, a wire
  taken for a face, a body or a wire taken whole because its box is touched, the wrong tube in use, wrong face numbers or materials of a tube, a wrong
  `element`, and a missing key.
- Run here: `test_dcc_proc_generated*` and `test_dcc_proc_generators` (9 tests, 14 s) and `check_*` (3 tests, 15 s). All pass.

### Times

A line on uneven ground with 1,050 poles, 4,192 wires and 2,084 tubes, on a busy machine (`test_dcc_proc_generated_wires --times`):

| | Time |
|---|---|
| The list, in each `update` that changes the block | 22 ms |
| coredcc's copy of the list | 0.3 ms |
| The triangles of all tubes, through coredcc | 11 to 15 ms |
| The first pick | 13 ms |
| A rectangle around everything: 283,230 faces | 10 ms (54 ms before) |
| The same: 4,192 wires | 1.8 ms |
| The same, selecting objects | 11 ms (56 ms before) |
| Half of the line: faces, wires | 5.5 ms, 0.9 ms |
| Along the line, narrow: faces, wires | 2.8 ms, 0.4 ms |
| A click on a wire from 10 m away | 0.01 to 0.02 ms |
| A click along the whole line | 9 to 10 ms |
| A moved pole: the whole update | 640 ms, of which the graph takes 535 ms, and the mesh with the list 116 ms |

- The list keeps 0.5 MB.

### Seen in forgedcc

- The kept power line through the headless mode, from near and in three cuts. The wires hang from the insulators, meet at the poles, and are filled
  where the plane cuts them.
- forgedcc still gives the sentence about wires that can't be drawn, the one about bounced light, and the overlap of the earth wires with a pole. Its
  own pull request changes that ([list](../2026-12-26-wires-as-copies.md#forgedcc-in-a-pull-request-after-this)).
- `pickKey` gives `undefined` on a wire.

### Not tested

- Too many wires, through the block. Only stage 1's test does it, with a small limit.
- Mirrored placements in a graph, through the block. Stage 1's list test has them, and here the whole object is mirrored.
- Other compilers, until CI has run. `test_dcc_proc_generated_random_long` and `test_dcc_proc_generators_large` weren't run here.
- What forgedcc has to change.
