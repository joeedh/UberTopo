# Plan 8, stage 4: a size in what is shown

## Result

- Instances of any allowed size are drawn, picked and joined, in the mesh and as copies. Check S11 holds for bodies, clicks and `body.realize`. The cut view is forgedcc's and wasn't tried.
- No committed hash, id, draw key or kept text changed, and no line of an op. Nothing in coredcc, litestl or the graph text's grammar changed.
- A size costs nothing measurable when drawing. `body.realize` takes longer, as it does for turned parts.
- How it behaves: [Size](../../design/procedural-placements.md#size) in the guide.

## What is built

| File, in `source/ubertopo/` | What changed |
|---|---|
| `shape/draw/placed_mesh.*` | `PlacedBody::scale` and `Placement::scale`, the size beside the matrix |
| `shape/draw/placed_faces.*` | Areas, normals and thicknesses of faces |
| `shape/join/realize.cc` | The thickness of joined and copied faces |
| `proc/nodes/place/placement.*` | `has_no_sizes` is gone, with its uses and the checks marked `CLAUDENOTE` |
| `tests/test_shape_scale.cc`, `tests/dcc/test_dcc_proc_generated_sizes.cc` | New tests, about 1 s each |

## The limits

| Limit | What it is for | With a size |
|---|---|---|
| 2 km for exact copies (`body_kinds.cc`) | The prototype's points have to fit into floats without rounding | Doesn't depend on the size, as all copies share one mesh in the prototype's own space |
| 2 km for a copy's reach (`body_copies.cc`) | Whether the box of a copy fits into a float | The body reaches up to 200 km at size 100, which still fits. Only the comment was wrong |
| 8,192 m in `body.realize` | The grid's range | Counts in the final size. It was right already |

- **At 190 km** a float is 1.6 cm from the next one, so points are that far off, as in any mesh there.

## Keys

- **Nothing that is kept misses the size.** The hash of the list of copies has every matrix in it, and a table's hash has the column.
- **The key of a prototype's mesh leaves the size out on purpose,** so an edit of a size keeps the triangles. The same holds for tubes and for the search trees of picking.

## Curved faces

- **How the tolerance is chosen:** each body has its own, `.g.skeleton_tol`, 1.6 cm for ground and roads. It says how far the pieces of a curved edge may be off, in the size 1.
- **At size 20** they can be 31 cm off, and at 100 it is 1.6 m. A hill at size 20 has 2,694 triangles, and one that was made that large has 10,816.
- **Left as it is.** The copies of a prototype share one mesh, and one for each size would undo that. The plants of this plan have sizes near 1. For a large hill, make the prototype larger. No op sets the tolerance.
- **Wires** don't have this problem. The number of pieces of a tube depends only on sag, span and thickness in proportion to each other.

## Picking

- **coredcc needs no change.** `PickQuery::placed` calculates distances in the world. `RegionQuery::placed` gives planes that aren't 1 long, and only their signs are used.
- The inverse of a matrix scales its rows first, so a size of 0.01 isn't taken for a singular matrix [read].

## What differs from the plan

| Difference | Why |
|---|---|
| The limits of 2 km don't know the size | See above: neither has to |
| Two tests instead of cases in the old ones | The comparison with bodies that were made in the size needs its own bench |

## Tests

- **Compared with bodies that were made in the size,** for 0.5, 1, 2 and 1.37, mirrored or not: volume, areas, normals, boxes, triangles, joined bodies, and 663 clicks. Curved ground uses 1.375, because its samples have to lie on the grid.
- **Also:** 0.01 and 100, bodies on both sides of the 2 km limit, overlapping parts, wires, 300 rectangles, an object that is mirrored and stretched, and a document with an edit of a size, undo, an error, saving and loading.
- **A column of ones** gives the same bytes in the mesh, the same list of copies and the same joined body as no column.
- **Tolerance:** two points that belong together are at most e = √3 · (s + 1) / 2 steps apart. The one that was made is off by half a step along each axis, and the resized one by half a step times s.
  - An area may differ by its outline times e, and a volume by its surface times e. The largest differences were 37 to 76% of that.
- **Ran and passed,** Release with clang-cl, under 2 minutes together: `test_shape_` `scale`, `wire_list`, `placed_mesh`, `body_kinds`, `curved`, `curved_mesh`, `realize`, `realize_random`, `wire`, `wire_kept`, `flat_kept`, `all_ops`; `test_proc_` `scale`, `placements`, `mate`, `assembly`, `kept_texts`, `stand_graphs`, `barriers_proof`; `test_dcc_proc_placement`; `test_dcc_proc_generated` and its `_sizes`, `_copies`, `_copy_picks`, `_picking`, `_faces`, `_documents`, `_kept`, `_wires`, `_spaces`, `_random`.

## Times

Release, clang-cl. Medians of 7 runs, or of 9 for the block. The ranges are from two or three starts.

| What | No column | Sizes |
|---|---|---|
| 84,000 copies: reading the rows | 29 to 34 ms | 31 to 33 ms |
| The mesh with its copies | 114 to 124 ms | 117 to 124 ms |
| The list of copies | 37 to 39 ms | 38 to 39 ms |
| Update of the whole block after an edit | 374 to 384 ms | 389 to 391 ms |
| `body.realize`, 400 parts apart from each other | 77 to 79 ms | 332 to 336 ms |

- **Why joining takes longer:** a part whose points were rounded is checked by itself, while parts that are only shifted share one check. 400 parts that are turned by odd angles take 400 ms without any size.
- The update with sizes has two more ops and a column in the graph, which is part of the difference.

## Faults put in on purpose

Each made at least one test fail, and was taken out again.

| Fault | Found by |
|---|---|
| The area of a flat face grows with s instead of s² | Both new tests |
| The area of a curved copy ignores the size | `test_shape_scale` |
| The normal has the size as its length | Both |
| The thickness of a face ignores the size | Both |
| `body.realize` copies the thickness without the size | `test_shape_scale` |
| `PlacedBody::scale` is always 1 | `test_dcc_proc_generated_sizes`, `test_shape_wire_list` |
| A resized part isn't checked if its body was valid before | `test_shape_scale`, after a case was added. Nothing found it at first |
| The 2 km limit counts the size | `test_shape_scale` |
| The list of copies ignores the size | Both |
| Wires ignore the size | `test_shape_wire_list` |
| The hash of the list has no matrices | Both |
| Picking ignores the size | `test_dcc_proc_generated_sizes` |

## What wasn't checked

- forgedcc: pictures and the cut view with sizes. Its shader makes the normals of copies 1 long [read].
- Clicks at the sizes 0.01 and 100. The shapes were tested there.
- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those.
- The rest of UberTopo's tests wasn't built.
