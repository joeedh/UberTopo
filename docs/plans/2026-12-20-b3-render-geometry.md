# The complex as render geometry (B3, first half)

Status: **v2** (2026-12-20), after a pressure test (see "Pressure test"). Approved by the owner on 2026-12-20, with both
recommendations ("yes to all 3"; the third was a CI job for `dcc/`, a plan of its own). Stage 1 is built ("As built").

- **Asked by** forgedcc (its `docs/plans/2026-12-20-c4b-image-textures.md`, "For ubertopo-1"), after the
  [unwrap command](2026-12-20-uv-commands.md).
- **Read at:** UberTopo `b296ad7`, coredcc `d4f718a` (the pin; `docs/render-geometry.md`, `scene/render_geometry.h`).

## What it is

A complex block implements coredcc's `RenderGeometry`: a renderer asks any block for triangles and attributes, and
needs no code of its own for complexes.

- **What waits for it:** the active UV set on a complex, face numbers through coredcc, drawing a generated building
  in forgedcc, and removing forgedcc's temporary `render/extract/complex_source.cc`.
- **Not in it:** a finer tessellation of curved faces (the second half), and UVs for points inside a curved face
  (the patch-surface design).

## What a renderer gets

- **Triangles:** T(f) of every live face, in face row order, from the block's one `TessCache` (`ComplexBlock::tess`).
  Nothing is triangulated again.
- **Vertices:** each face has its own, in the order of its cache entry's corners. Faces share none, so a seam needs no
  extra split, and `face` may be given.
- **Positions:** the block's own space, as `float`. The object's matrix holds the frame origin.
- **Faces without triangles** give no vertices and count as skipped (`setSkipped`).
- **`Curved` and `Surfaced` faces** are drawn by T(f) and count as approximated (`setApproximated`). `Curved` is any face
  with a curved edge, also a flat one.
- **Too large:** past 2^26 vertices or 3 · 2^26 indices coredcc draws nothing of the block. The sizes are counted in 64
  bits first, and the error names them. A position past the range of a `float` fails the update too.

| Attribute | Value |
|---|---|
| `normal` | See below |
| `face` | The face's row. −1 past `kGeometryMaxFace` (16,777,215), which only a complex over that size reaches |
| `uv:<layout name>` | The layout's UV at the corner's coedge |
| `uv` | Not given: every layout has a name. coredcc turns the active set into `uv:<name>` |
| others | Left alone |

- **Normals are given,** from the `double` points. Left to coredcc, they would come from the `float` positions, and a
  thin triangle far from the origin would tilt or flip the shading of a flat wall.
  - A face without a surface has one normal: its cache entry's, the sum over its triangles.
  - A face with a surface (terrain) has one for each vertex, weighted by area, so it is smooth inside. At its border
    with the next face an edge still shows.
  - A face whose normal is zero or not finite is skipped and counted, as forgedcc does now.
- **A face gets one UV value, 0, 0, for all its vertices** if any corner has no UV, or any point isn't the start of a
  coedge (a curved edge's points, a surface's inner points). That is coredcc's mark for a face without usable UVs. A
  NaN would fail the whole update.
- **A layout name that holds a NUL** can't be asked for, and isn't.

## Beside it: what coredcc has no place for

forgedcc's extractor also gives these, so it can't be removed without them. All three are functions in `dcc/`.

- **From a number to a face:** `render_face_ref(lib, block, version, number)` gives the reference to `faces["<id>"]`.
  It is null if the version has moved, since a new face can take a deleted one's row.
- **The regions on a face's two sides,** for the cut view: `render_spaces(block)` has three answers.
  - *Nothing stated:* the complex has no occupancy column. Returned before any other work.
  - *Lost:* the regions are dirty and can't be rebuilt.
  - *Known:* each region's occupancy, and for each face number the region behind it, then the one in front. Dirty regions
    are rebuilt on a copy. A face without a number has none.
- **What was drawn,** for warnings: `render_report(block, layout)` counts the faces drawn and those without a number. For
  the layout, it says whether it exists, and how many faces lack UVs because of an unset corner, and how many because
  of a point that isn't a coedge's start. `uv::layouts` lists the names.

## Version and changes

- **`version()` is `Complex::version()`.** Any column write moves it, also one that changes nothing drawn.
- **Stage 1 has no `changes`,** so each new version is a full fill. forgedcc's extractor does the same today, with a
  triangulation on top.
- **Stage 2 adds `changes`** if stage 1's measurements ask for it. For the last few versions it gave, the block would
  keep:
  - the triangle cache of that version. A copy costs O(pages), and it gives both the changed faces and their old sizes.
  - each layout's name and its UV column's version, because a UV edit doesn't move the cache. A changed one lists its
    whole attribute; a layout that appears or goes means `all`.
  - An edit that keeps every face's corner count lists those faces only. One that changes a count lists from that face
    to the end. A compaction, or the undo of a barrier, means `all`.

## Where the code goes

- **`dcc/complex_render.h`** has the capability and the three functions, for the double complex only.
- **Registration is shared.** coredcc keeps the first binding made under a type's name, so one function has to bind the
  slots of `Spatial`, `Invalidation` and `RenderGeometry` together. That changes `complex_spatial.h`.
- **Run parts (DEC-027),** usable without coredcc:
  - in `topo/`, each drawn face's first vertex and index, over a `TessCache`. `TessCache::numbering` doesn't do: it
    counts the points of faces without triangles, in 32 bits;
  - in `uv/`, the rule for a face's UVs.

## Stages

| Stage | What |
|---|---|
| 1 | The capability, the three functions; a benchmark of the fill |
| 2 | `changes`, if the benchmark asks for it |

After stage 1, `core.attribute.setActive` works on a complex, so the commands that delete and rename a layout can run
it.

## Tests

- **Against a reference:** the buffers equal a direct walk of `FaceTess` over each face, for planar faces, holes,
  curved edges, a road, a heightfield, and a face without triangles. `GeometryBuffers::validate()` passes.
- **Normals:** every vertex of a flat face has the same one, also with a thin triangle 1.4 km from the origin.
- **`face`:** a triangle's three vertices agree, and each number leads back to its face. With a version that has moved,
  `render_face_ref` gives null.
- **UVs:** two layouts; an unset corner; a curved edge; a name with a colon; a layout that doesn't exist. The report's
  counts for each.
- **Version:** equal versions mean equal buffers, also against buffers kept from before an edit (added to
  `test_dcc_random`). One case is an unwrap that adds columns, its undo and its redo, with no renderer asking between.
- **No slot changes anything:** the content hash and the journal are the same after a fill.
- **The active set:** `core.attribute.setActive` works on a complex.
- **Regions:** nothing stated, clean, dirty, and ones that can't be rebuilt.
- **Too large:** the error, from the counting function alone.

## For the owner

Answered on 2026-12-20: yes to both.

1. **The regions query and the report are extra.** forgedcc didn't ask for them, but reads the same from its extractor.
   Recommended.
2. **Terrain gets smooth normals inside a face,** where forgedcc shades each face with one normal today. Its reference
   pictures of terrain would change. Recommended.

## Pressure test (2026-12-20)

A fresh-context agent read v1 against the code, without building anything. No blockers. `Complex::version()` holds up as
the version, through undo, redo, barriers, load and duplicate.

| # | Severity | Finding | Change |
|---|---|---|---|
| 1 | Major | Normals computed from `float` positions are wrong at thin triangles: 19° off in one calculated case, a wall 1.4 km out | Normals are given |
| 2 | Major | Stage 2's outline would miss UV edits, and couldn't tell which faces changed size | The outline keeps the cache and the layouts' versions |
| 3 | Major | forgedcc would lose its UV warnings | `render_report` |
| 4 | Major | The regions query didn't say what it answers when nothing is stated, nor the order of the sides | Three answers; behind, then in front |
| 5 | Major | A registration of its own would fail, and an optional slot left out would be missing without an error | One shared binding |
| 6–11 | Minor | Size limits, `numbering()`, stale numbers, the version test, `Curved` on flat faces, positions past `float` | Taken |

**Not verified:** the time of a fill, and of rebuilding regions after each edit; that every way coredcc replaces a
block's data makes a new `ComplexBlock`.

## As built (stage 1, 2026-12-20)

- **Files:** `topo/face_mesh.h`, `uv/face_uvs.h`, `dcc/complex_render.h`; the shared registration is
  `register_complex_capabilities` in `dcc/complex_api.h`.
- **`render_face_ref`** takes the number as the `float` that `face` holds.
- **`render_spaces`** stops at the last face that has a number.
- **Tests:** `test_dcc_render`, which triangulates each face again to compare; and `test_dcc_random`, where each block
  keeps buffers that are updated only now and then. Eight rules broken on purpose were all caught.
- **Not tested:** a complex too large to draw is tested only through the function that checks the sizes, and faces
  past the largest number only through the function that makes the number.

Times in Release (clang-cl, `bench_dcc_render`), with `normal`, `face` and one layout. The fill is on one thread. It
excludes triangulating, and the renderer's own upload.

| Model | Faces | Triangles | First triangulation | Each fill | Version unchanged |
|---|---|---|---|---|---|
| City 12 | 1,056 | 2,112 | 0.75 ms | 0.28 ms | 0.001 ms |
| City 38 | 10,260 | 20,520 | 5.9 ms | 3.0 ms | 0.006 ms |
| Sheet 316 | 99,856 | 199,712 | 102 ms | 52 ms | 0.011 ms |
| Daylit road | 1,897 | 383,431 | 2,248 ms | 21 ms | 0.010 ms |

- **What that says about stage 2:** buildings of 10,000 faces don't need it. A drag on the daylit road spends 21 ms of
  each step on the fill, more than a frame at 60 Hz.
