# Debugging: UV tests, uvlab and Blender

Part of [the UV debugging guide](../debugging-uv.md): test meshes and probes, uvlab, Blender as an oracle, the .blend meshes, test time, memory and benchmarks.

## A UvTestMesh test finds polygon p's chart at the wrong face row

- **Symptom:** `test_uv_chart_set`'s seam test, as first written, expected polygon 0 in
  chart 0 and polygon 2 in chart 1. Both checks failed, though the charts were right.
- **Cause:** the builder fills every domain in sorted-ID order (`builder.h`), so face row
  f isn't polygon f. Chart ids follow the smallest face row, and so does every other
  row-order rule (chart faces, corner numbering).
- **Fix / technique:** map polygons and positions through `UvBuildReport::face_of`,
  `vert_of` and `coedge_of` (or `Case::face()` / `vert()` in `uv_chart_check.h`), and
  assert relations between charts ("polygons 0 and 1 share a chart") rather than chart
  numbers.

## A UV metric changes under an axis permutation of the mesh

- **Symptom:** `test_uv_metrics_probe`'s invariance probe, as first written, failed for
  `permuted_axes` only: every singular-value metric matched, but `AngleError`'s mean went
  from 0.63 to 0.48. The quads were planar and the UV map affine.
- **Cause:** a quad's T(f) diagonal is the CDT's choice in the face's projection axis.
  Permuting the axes changes that axis, and a square grid's two diagonals tie, so the CDT
  can pick the other one. The singular values of an affine map are the same on every
  triangle, but corner angles, and so `AngleError`, depend on which triangles there are.
- **Fix / technique:** give invariance probes triangle faces (T(f) is then the face
  itself), or compare only the metrics that depend on J alone. A probe that must keep
  quads should compare per-face results, not per-triangle ones.

## A debug-render test finds no pixel of a line's colour

- **Symptom:** `test_uv_debug_views` drew a zero-UV triangle's black outline and counted
  the pixels that were exactly black. It found none, though the outline was clearly drawn.
- **Cause:** the lines use Wu's algorithm (`uv/debug/raster.h`). Unless a line runs
  through pixel centres, its coverage is split between the two pixels that straddle it,
  so no pixel gets the full colour. Here the triangle lay along v = 0, which fell between
  two rows of pixels.
- **Fix / technique:** don't count pixels of an exact line colour. Render with and without
  the overlay and compare. A black line only darkens pixels, so every changed pixel must be
  darker in each channel. Exact colours can be tested only on fills, or on lines placed
  through pixel centres, as in `test_uv_debug_raster`.

## A .blend mesh fails to build with InternalError, keyed by an edge

- **Symptom:** uvlab reported "the build failed; builder: InternalError" for three of
  the seven converted .blend meshes (Nami, MakeHuman, Toon). `build_blend_complex`
  couldn't drop the offending faces, because the key was an edge, not a polygon.
- **Cause:** a face with two corners at the same position, but different Blender
  points. The edge between them has zero length, so `coedge_half_plane` finds no point
  off the edge's axis and `radial_order` fails. The builder reports that as
  `InternalError` on the edge (`topo/builder.cc`, step 5), not as `DegenerateLoop` on the
  face. Nami has 8 such faces out of 46.
- **Fix / technique:**
  - First (W6): the reader (`tests/support/blend_mesh.h`) dropped faces with two corners at
    one position.
  - Now (owner decision, 2026-12-03): the builder checks each loop for two consecutive
    corners at one position (distinct vertices, exactly equal coordinates) and reports
    the face as `DegenerateLoop`, keyed by the face. Since W8b the check is
    `classify_face`'s first rule, shared with the editor. The
    reader keeps such faces, and `build_blend_complex` drops them through the builder's
    report. It drops only on codes for which `build_code_keys_face` is true; any other
    error ends the build, so an edge row is never read as a polygon index.
  - Nami now reads 46 faces with none dropped by the reader. The builder drops 12 (8
    `DegenerateLoop`, 4 `NotProjectable`), and 34 faces are built, as before.
  - Equal positions that aren't consecutive (a loop touching itself, W5's F2 kind 5) are
    still accepted; FaceTess gives them no T(f). Close but unequal positions (W5's G2)
    are accepted too: the builder has no tolerance.
  - To find such a case, print the face's positions and the coedge's axis where the
    half-plane fails: the two axis points come out identical.

## A UV debug golden changes after adding an overlay

- **Symptom:** after adding a field to `uv::debug::Overlays`, the golden
  `warped-charts-bare` changed and `test_reserved` found black pixels in a render that
  should have none.
- **Cause:** the tests build `Overlays` positionally (`Overlays{false, false, ...}`). A
  field inserted in the middle shifted every later value by one, and the last field
  (`pins`) fell back to its default, `true`. The pins' black borders were the black
  pixels.
- **Fix / technique:** add new `Overlays` fields at the end, and extend the positional
  initializers in `test_uv_debug_views.cc` to name every field. When a golden changes
  unexpectedly, write the views with `UBERTOPO_UV_DEBUG_DIR` and look before printing new
  goldens.

## Blender's unwrap warnings don't reach the Python script

- **Symptom:** `bpy.ops.uv.unwrap` returns `{'FINISHED'}` on a closed mesh, but the
  console shows "Warning: Unwrap failed to solve 1 of 1 island(s)". Python sees no
  report, and the island's UVs are left as they were before the call.
- **Cause:** in background mode Blender prints operator reports with C `printf` to the
  process's stdout. They never pass through Python's `sys.stdout`, and the C runtime
  buffers them when stdout is a pipe.
- **Fix / technique:** `tools/uv/blender_compare.py` redirects file descriptor 1 to a
  temporary file around the call (`os.dup2`), and flushes the C runtime's stdout before
  and after (`ctypes.CDLL("ucrtbase").fflush(None)` on Windows). The captured text goes
  into the results as the method's `warnings`, and uvlab shows it in the case note.

## A Blender pin doesn't keep its UV bit for bit

- **Symptom:** in W7's stored results, `pins_kept` is below `pins` for some layouts,
  even with Angle Based, where pins are hard constraints.
- **Cause:** Blender solves an island with a single pin without it and then translates
  the island onto the pin, which can round the pinned UV by an ulp (P7, S5 k=5, most
  .blend layouts). Minimum Stretch also moves every pin of an island it fails to solve
  (P1 kind=2, P6 targets=4).
- **Fix / technique:** none needed; it is Blender's behaviour. `test_uvlab_blender`
  checks that Angle Based and Conformal keep every pin within 10⁻⁶, and that the count
  of bit-exact pins, taken in our corner order, equals the script's count in Blender's
  loop order. The second check is what catches a corner-order mismatch.

## Other Blender API surprises (W7)

Found while writing `tools/uv/blender_compare.py`, against Blender 5.3:

- `Mesh.validate()` deletes faces it doesn't like (it is not a check). The script
  never calls it on the mesh it unwraps; it validates a copy only to report
  `validate_would_change`.
- The per-corner pin attribute `.pn.<map>` disappears after an edit-mode round trip
  when no corner is pinned. Call `MeshUVLoopLayer.pin_ensure()` before every write.
- Writing `loop_start` with `foreach_set` is enough to define the faces in Blender 5.x
  (faces are offsets); `Mesh.update(calc_edges=True)` builds the edges without merging
  vertices, so Blender's loop i is the export's corner i.
- `--factory-startup` still loads the default scene, whose cube is selected. Edit mode
  takes every selected mesh (multi-object editing), so the script removes every object
  before it builds a case.
- Minimum Stretch (SLIM) runs `iterations` steps (10 by default) and is not exact on
  planar charts: an angle p95 of about 10⁻³ on S1, where Angle Based and Conformal
  reach 10⁻⁶.

## blender-* runs are refused as "stale Blender data"

- **Symptom:** uvlab refuses `blender-abf` and the others on a generated case with
  "stale Blender data: the mesh changed since it was stored".
- **Cause:** the case's generator changed, so its `mesh_hash` (or its counts) no longer
  match `source/ubertopo/tests/data/uv/blender/manifest.json`. The stored UVs are per
  corner, so they can't be applied to a different mesh.
- **Fix / technique:** regenerate with `node tools/uv/blender_compare.mjs --generated`
  and commit the data with the generator change. `test_uvlab_blender` fails on the same
  mismatch, naming the case.
- **The .blend meshes go stale too,** when a change to the builder or the reader changes
  which faces are built. W6's `DegenerateLoop` change did it to Nami, MakeHuman and Toon
  (18 refused runs in the blend report). Their data is local, so no test catches it:
  regenerate with `UBERTOPO_BLEND_DIR=... node tools/uv/blender_compare.mjs --blend` after
  any such change.

## Blender's unwrap of an n-gon measures far from exact on a face that should be

- **Symptom:** a `blender-*` run on one large or non-planar n-gon shows distortion or
  flips that theory rules out: F5's planar 1000-gon flips 132 triangles under Angle Based
  and Conformal, and the wavy 64-gon flips 2 where the planar baseline flips none.
- **Cause:** Blender triangulates an n-gon itself before it solves, and its triangles
  differ from T(f)'s. The UVs come back per corner, and uvlab measures them on T(f)'s
  triangles. A map that is exact or injective on Blender's triangles need not be on ours:
  a non-planar face has a different shape on each triangulation. On the planar 1000-gon
  Blender's own solve isn't exact (angle p95 6.5·10⁻⁴), and that small error is enough to
  flip some of T(f)'s thin triangles.
- **Fix / technique:** don't use Blender's numbers as evidence on such faces (W8's table
  uses theory for F5). To compare like with like, triangulate the face before export.

## A translation probe isn't bit-identical although the translation is exact

- **Symptom:** translating a case by a representable power of two (N1, by 2²⁴) changes
  the normalized UVs in the last bits, in `double` and `float`, though every input
  coordinate moved exactly. `Lattice` keeps them identical.
- **Cause:** the chart's frame is centred on the mean of its positions
  (`chart_set.cc`). The sum of the translated positions rounds differently from the sum
  of the originals, so the centre moves by the translation plus a rounding error (N1's
  mean z, 57.375/81, translated by 2²⁴ rounds at 2⁻²⁸).
- **Fix / technique:** compute the chart's centre so that translating the chart translates the centre exactly. Take the box
  midpoint (min and max are exact), rounded to a coarse power-of-two grid. Phase 3's
  W10a does this. Any statistic that sums positions breaks bit-identity under
  translation.

## A UV test or uvlab exits with code 127 and "allocation error"

- **Symptom:** `test_uv_expect_tutte`, its `--long` variant or `ut_uvlab` stops
  partway with `allocation error of size 2424060008 (Vector data)` (or a smaller
  size) and exit code 127. The same binary passed minutes earlier.
- **Cause:** the machine's commit charge, not the code. The run makes one 2.4 GB
  allocation, and other worktrees' builds and UV tests running at the same time had
  left about 2 GB of commit free. A binary from before the change failed the same
  way at that moment, which ruled out the change.
- **Fix / technique:** check free commit, not free RAM:
  `(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory` (in KB). Rerun when
  it is several GB above the failing size. To separate pressure from a real bug,
  run a known-good binary under the same load.
- **Under ctest** the same failure can show as `Exit code 0xc0000409` (`abort()`,
  fast-fail code 7 in the Application event log), with the allocation message only in
  `Testing/Temporary/LastTest.log` or with `--output-on-failure`. At `-j4` the short
  suite's family tests run together, and the 2.4 GB allocation fails when 9 GB of
  commit is free (seen 2026-12-06); at `-j2`, or alone, they pass.

## A composed `UvTestMesh` won't build (`build_complex` returns false)

- **Symptom:** a test mesh made by copying one mesh and appending another's polygons
  fails to build, with no other message; the pipeline under test reports nothing.
- **Cause:** `UvTestMesh::layout()` stores one UV per corner that exists when it is
  called. Copying a mesh copies its layout; the appended polygons' corners have no UV
  slot, and `build_complex` rejects the size mismatch.
- **Fix / technique:** clear the copied `layouts` and call `layout()` again after the
  last polygon (`both()` in `tests/test_uv_cuts.cc`).

## A pin in a test mesh has no effect

- **Symptom:** a test sets `UvTestLayout::pin[c] = 1` on a mesh whose layout came from
  `UvTestMesh::layout()`, but the chart set reports no pinned UV vertex (W15b's pinned
  merge test saw `MergeReport::excluded` 0).
- **Cause:** `layout()` fills every corner's UV with `uv::unset_uv()`, and a pin whose
  target is unset is ignored (`ChartInfo::pins_ignored`), not applied.
- **Fix / technique:** the caller must also assign a UV to the pinned corner (`l.uv[c] = float2(...)`).

## A benchmark runs 2–2.5 times slower than the same code did days before (W19)

- **Symptom:** `bench_uv_xl --stage lscm --kind sphere --threads 1 --kernel sse2` took
  18.4 s on 2026-12-08, against 7.7 s for the same stage, binary options and litestl
  solver on 2026-12-06 (built log, W9b step 6). The threaded run was slower by the same
  factor (8.2 s against 3.5 s). The machine was idle (no other process above 1 % CPU),
  on AC power, and High priority changed nothing.
- **Cause:** not found. The code is the same (no change under litestl `solve/` since),
  so it is the machine's state (the hybrid CPU's clocks or core placement, the power
  plan). The reported clock was the 2.1 GHz base.
- **Technique:** before comparing a benchmark with an older figure, rerun the older
  figure's own command as a calibration in the same session, and record both. Compare
  figures only within one session; across days, compare ratios to the calibration run.

## uvlab's `timing.json` gave 0 ns for the `unwrap` and `auto` runs (W19)

- **Symptom:** the phase timers summed to a fraction of the lab's total on the .blend
  meshes; the missing time was in the pipeline runs, whose `ns` was 0.
- **Cause:** `run_pipeline` hands `run_one` a precomputed `MethodOutput`, and only
  `run_method` sets `MethodOutput::ns`.
- **Fix:** `run_pipeline` now measures the time of `unwrap_auto` and stores the result in `mo.ns` on its own.

## A probe that permutes a test mesh changes its IDs too (W18)

- **Symptom:** a probe that moves a test mesh's positions or polygons also changed the persistent IDs, so its UVs differed for a reason the probe did not intend.
- **Cause:** `build_complex` derives each element's ID from its index (`derive_generator(root, "v", i)`), and the pipeline breaks ties by ID.
- **Fix / technique:** `UvTestMesh` takes optional `vert_key` and `face_key` vectors. `permuted_positions` and `permuted_polygons` fill them, so IDs follow the elements (`tests/support/uv_probe.h`). The `renumber_ids` flag is only for the probe that deliberately changes IDs.

## The UV family tests take minutes, and ASan jobs time out

- **Symptom:** under `gcc-asan`, five family `_long` tests and the short `test_uv_expect_tutte` hit the 1,800 s timeout. The other family short tests took 1,000–1,600 s.
- **Cause:** K1 at n = 100 (10⁴ charts of two triangles) was 88–93 % of each family short test. The cost is about 2.5 ms per chart, in every family and type, and was not profiled to find the stage.
- **Fix / technique:** the family short tests leave K1 n = 100 to their `_long` twins (`family_long_point` in `uv_family_test.h`), and the sanitized presets exclude label `long`. To find a heavy point, run the test with `-v`, which prints each run's time.

## A leak report under LSan in the long overlay and UV case tests (open)

- **Symptom:** `gcc-asan` reports 224 bytes in 4 allocations in `test_tess_overlay_long` and `test_uv_cases_long`.
- **Cause (suspected, not confirmed):** `TessCache::build_from`'s per-band staging vector (`topo/tess_cache.cc`, `stage<double>`), allocated on a pool worker, looks like a thread-local buffer that is never freed at exit. It is not a UV bug.
- **Fix / technique:** none yet. Listed as open in [todos.md](../../todos.md).
