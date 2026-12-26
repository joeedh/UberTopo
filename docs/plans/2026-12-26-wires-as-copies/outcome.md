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
