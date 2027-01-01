# Debugging: Spatial queries and derived caches

Part of [the debugging guide](../debugging.md): BVH and treelets, ray and nearest queries, TessCache, clearance and thickness.

## An index consistency check passes with stale cached keys
- **Symptom:** a row re-keyed by a barrier (or by its undo) passes `same_as` and `index_consistent()`, then a later edit erases a key that is not in the map, or fails to find one that is.
- **Cause:** `EditIndex::same_as` compares the ID arrays and the maps, not the stored key arrays (`fkeys_`, `vkeys_`, `ekeys_`). A key left stale looks right until that row is next flushed.
- **Fix / technique:** when a row's key changes in the maps, change its key array too. Test by editing the re-keyed rows after the barrier, not only by comparing right after it.

## An unrelated edit is refused for a fault far along a wire

- **Symptom:** an edit beside one end of a long wire is `Invalid` with `WireCrossesFace`, for a face at the wire's other end
  that the edit didn't touch.
- **Cause:** `validate_global_grid` checks each wire near an edited face along its whole length, and took every wire that
  `FaceGrid::query` reported. A query reports whole cells, and a long wire is in cells of a coarse level.
- **Fix / technique:** test an entry's own boxes before acting on it: the grid's answer means "in the same cell", not "near".
  `test_far_fault` in `test_face_grid.cc` covers it.

## Edits become slow after a box was cut into many small faces

- **Symptom:** every edit of a mesh takes many times as long as the same edit of an equal mesh that was built with all of
  its faces. Cutting a box into 20,400 faces took over two minutes, nearly all of it in `validate_global_grid`.
- **Cause:** the editor's grid of cells (`EditGrid`) chose its cell size from the faces that were there when it was built,
  and kept it. Cells as large as the uncut box held thousands of small faces, and each edited face was compared with all
  the faces in its cells.
- **Fix / technique:** `EditGrid::flush` chooses the size again once as many faces were updated as half of those the size
  was chosen for. `test_edit_grid` checks it.
  - To spot it, compare `Editor::grid_cell()` with the `cell()` of a new `FaceGrid` built from the same complex. If they
    differ by more than a factor of two or so, the cells don't fit the faces.
  - `bench_crossing_check` times cuts and moves on a cut box and on one built with its faces.
  - Long narrow faces side by side stay slow with any cell size: a cell as large as they are long holds many of them.
    An edit that moves at least half of the mesh uses a tree in place of the cells. Smaller ones are still slow.
    `bench_crossing_tree` times both ways, and `EditorOptions::crossing_work` counts what was looked at.

## A ray from a point offset off a face misses that face

- **Symptom:** in `test_spans`, a segment from a point `offset_to_side` had moved off a
  wall at y = 0 reported no crossing of that wall, and its end region disagreed with the
  oracle. Brute force over every triangle missed the crossing too.
- **Cause:** for a coordinate of exactly 0, the smallest step was the next `double`, so the
  offset point had y = −4.9·10⁻³²⁴, a subnormal. litestl's predicates are exact only for 0
  and |x| ≥ 2⁻¹⁵⁰ (`predicates.h`); outside that domain products underflow, the signs are
  wrong, and the crossing is lost. Debug builds check the domain; release builds don't.
- **Fix / technique:** points a query constructs must stay in the predicates' domain.
  `offset_to_side` steps by at least 2⁻¹⁴⁹. When a crossing goes missing near a
  coordinate of 0, print the coordinates with `%.17g` and look for subnormals.

## A maximum of column versions says "unchanged" after undoing a barrier

- **Symptom:** a cache stamped with the newest version of the columns it reads, and of
  `Complex::geom`, is accepted although the geometry differs.
- **Cause:** undoing a barrier puts the old columns, with their old versions, back under
  the live geometry store. If the store's version was the maximum, it stays so.
- **Fix / technique:** compare the versions one by one, and leave `geom.version()` out.

## Near-first `first_blocking` misses a block that `ordered_hits` shows

- **Symptom:** in `test_spans`'s octahedron, `first_blocking` returned `Ok` with every hit
  where `ordered_hits` put a blocking hit first. Only segments through a vertex near 2²⁵,
  where several crossings form one tie group.
- **Cause:** the group was reordered into an Eulerian trail, so the hit with the largest t
  was no longer last. The test for "this group holds the first block" read the last hit's
  t after reordering (`out[j - 1].t >= tb`); here the blocking hit, at t = 0.5, came first,
  and the last had t = 0.49999999999999983.
- **Fix / technique:** take a group's extent from the sorted order, before any reordering
  (`t_last` in `ordered_hits_until`). Print each hit's face, side and t with `%.17g`, both
  from `ordered_hits` and from `hits`, to see which group the two disagree on.

## A treelet's block area differs from the sum the checker takes

- **Symptom:** `check_invariants` reported a broken treelet on a model with curved edges,
  where every other invariant held.
- **Cause:** the writer added the blocks' half areas in the order its depth-first walk
  reached them, and the checker in the order of its own walk. Floating-point addition
  isn't associative, so the two sums differed in the last place.
- **Fix / technique:** both sum in block index order. Compare a float sum exactly only
  when both sides add the same terms in the same order.

## Treelet traversal reports too few nodes

- **Symptom:** the node count `Treelets::traverse` returned covered the top tree only.
- **Cause:** the count was initialised from the call whose callback added to it.
- **Fix / technique:** start the count at 0 and add to it with `+=`.

## A box tree depth bound that is only an assert

- **Symptom:** found in review: `BoxTree`'s depth bound was an `assert`, so a Release build
  did not check it, though the traversal stacks rely on it.
- **Cause:** `assert` is compiled out in release builds.
- **Fix / technique:** check the bound in every build and abort on a breach.

## A derived structure rebuilt on every transaction after an outside write

- **Symptom:** after a write from outside the editor, the editor's face BVH was built twice:
  once by the first `face_bvh()`, again at the next edit. The trees were right, but the
  full-build counter was one too high.
- **Cause:** `check_index_stamp()` invalidates what an outside write made stale, but leaves
  the stamps (`idx_stamp_`, `geom_stamp_`) at the old version, and only a successful operation syncs it. A rebuild
  outside an operation (`face_bvh()`) was followed by the next transaction's own check,
  which saw the same old stamp and invalidated the new tree.
- **Fix / technique:** after the check, sync the stamp (`Editor::adopt_outside_writes()`):
  everything stale is invalidated by then, so it rebuilds from the current state. Any new
  entry point that builds derived state outside a transaction should do the same. To find
  such repeats, count full builds in a test and step through the edits one at a time.

## Every lookup by key takes milliseconds on a complex that was just made

- **Symptom:** a script read one face's `weight` by its key in 22 ms on a grid of 6,400 faces that was
  just made, in 4 ms at 1,600 faces and 1 ms at 400. After any edit, even a refused one, reads were fast.
- **Cause:** `Editor::find_id` rebuilt the index when the complex's version wasn't `idx_stamp_`, and never
  recorded the version it had rebuilt it for. Only an operation of the editor moved the stamp, so until the
  first one every lookup rebuilt everything. A complex that was loaded, or written from outside, had the same.
- **Fix:** the index has a stamp of its own, which `find_id` moves. The stamp was shared with the grid, T(f)
  and the face BVH, which `find_id` doesn't rebuild. Moving that one would have hidden the write from them.
- **Technique:** a lazy cache that is rebuilt "when the stamp differs" must record the stamp in the same
  place. Test it by counting builds (`Editor::index_builds()`), not by time, and with several reads in a row
  before the first edit. Caches that are refreshed separately need separate stamps.

## A lookup misses an element after a write inside an open transaction

- **Symptom:** something wrote a vertex's id past the editor while a transaction was open. After the commit,
  `find_id` still found the old id and not the new one, and the face grid was stale too.
- **Cause:** the commit or rollback marks the caches as current for the complex's version, and that version
  includes the outside write, for which no row was marked. `check_index_stamp()` runs only at depth 0.
- **Fix:** `before_write()`, which notices such a write, drops all the caches. Test: `test_edit_find_id.cc`,
  `test_write_in_transaction`.

## printf arguments with side effects print in the wrong order

- **Symptom:** a debugging `printf("%d %u", ed.face_bvh_consistent(), ed.face_bvh_builds())`
  showed the build count from before the flush that `face_bvh_consistent()` performs.
- **Cause:** argument evaluation order is unspecified. clang-cl, like MSVC, evaluates
  right to left.
- **Fix / technique:** evaluate calls with side effects into locals before printing them.

## A cached span points at the wrong points on a cold cache

- **Symptom:** after the change above, `build_terrain` failed with `DegenerateLoop`. A
  planar block's T(f) wouldn't triangulate, and its "interior points" were edge
  flattening points on its boundary, every one a duplicate.
- **Cause:** `Skeleton::face_points` recorded `ids_.size()` as its span's start, then
  gathered the face's loops. On a skeleton that isn't warm, that gather appends the
  edges' flattening points to the same table, so the span covered them instead of the
  samples. `warm()` prepares edges before faces, and every caller so far had gathered
  first, which hid it.
- **Fix / technique:**
  - Take a span's start just before appending its own entries.
  - Test a lazy cache's first read on a cold cache against a warm one
    (`test_face_points_cold`).

## A Skeleton is slow to build on a terrain with roads

- **Symptom:** `Skeleton::warm()` (or the first full pass of anything that reads every
  face through a skeleton: FaceBvh::build, the complex block's Spatial refill) takes ~1.6 s
  on the daylit road, a complex of only 2,073 vertices and 1,897 faces.
- **Cause:** the time does not go into heightfield sampling, although the symptom suggests that. Flattening the 3,595 curved road
  edges takes 1.49 s (66k points); sampling the surfaced faces' interior points takes
  0.14 s (128k points); gathering every face's loops takes under 1 ms.
- **Fix / technique:** time the parts on a bare skeleton: `sk.interior(e)` over the curved
  edges, then `FacePoints::gather` over the faces, then `sk.face_points(f)`
  (`bench_dcc_spatial` prints these). A cache that must refill often should keep each
  edge's flattening keyed on what `flatten_edge` reads, its curve ref and `.e.range`, not
  the vertex positions, as the Spatial cache does (plan 2026-12-01-complex-spatial §2.3).
  The end vertex positions belong in that key too, because a rounded point equal to an
  end is dropped. `TessCache::refresh` keeps such a key per edge (W1b), and
  `flatten_edge_points` flattens an edge without a Skeleton, so a cache can flatten
  its edges in parallel and hand them to one with `Skeleton::set_interior`.

## A planar test face is skipped by the flip pass

- **Symptom:** a hand-made convex n-gon on a tilted plane got 0 flips and 0 interior
  edges from `TessOverlay::flip`, although its CDT plainly isn't 3-D Delaunay.
- **Cause:** the plane was z = 0.9·x, and 0.9·x rounds. The corners therefore aren't
  exactly coplanar, and the exact predicates call the face non-planar. Its T(f) is
  then projected (`face_proj_axis(f) ≥ 0`), and the flip pass skips projected faces by
  design.
- **Fix / technique:** build planar fixtures on planes whose equations are exact in
  double, such as z = x or z = x/2, or on a coordinate plane. If `FlipReport` shows
  `faces_projected` > 0 or `interior_edges` == 0, the face wasn't tested at all.

## Flattening a road's edges in parallel is barely faster than serially

- **Symptom:** `TessCache::build` on the daylit road, with its curved edges flattened
  through `parallel_for_chunks` (chunks of 4 edges) on 4 bands, flattened in 1.12 s
  against 1.84 s on one band: 1.6× instead of nearly 4×.
- **Cause:** `parallel_for` gives each band one contiguous run of chunks. A curved
  edge's flattening costs anything from microseconds (a short drape) to milliseconds (a
  long road edge), and the expensive edges sit together in row order, so one band got
  most of the work while the others sat idle.
- **Fix / technique:** when the work items' costs are this uneven and each item's result
  depends only on the item, let every band pull the next index from an atomic counter
  (`for_each_pulled` in `topo/tess_refresh.cc`). The result doesn't depend on the
  schedule, so determinism holds. Flattening then took 0.50 s on 4 bands (3.6×). To find
  such a case, time the serial phase at 1 band and at N: a speedup well below N with
  idle cores means unbalanced bands.

## A cache refreshed without row marks keeps a stale corner-to-coedge map

- **Symptom:** none in the tests; found by the plan's review (§14, finding 4) and
  confirmed by mutation in W1b. With the coedge rows left out of `TessCache::refresh`'s
  per-face key, a face deleted and made again over the same edges kept its old
  corner-to-coedge map, naming coedge rows that now belonged to other faces.
- **Cause:** a key built from what T(f)'s points and triangles depend on (positions,
  edges and senses, the edges' flattenings) misses what the entry also stores: the
  coedge rows. A remade face reuses its face row (the lowest free one), but its coedge
  rows can come from anywhere, for example after a `split_edge` took the freed ones.
  dcc's Spatial key has the same gap, which is harmless there because it stores no map.
- **Fix / technique:** a per-face key must cover everything the cached entry stores, not
  only what its geometry depends on. `test_tess_refresh`'s `test_remade` builds the case:
  kill the face, split an edge elsewhere, make the face again, and check that the
  positions match but the coedge rows don't.

## A Boolean fails with BadOperand in Debug but passes in Release

- **Symptom:** in a Debug build, `test_csg_attributes` and `test_csg_repair` fail. CSG
  evaluation returns code 6 (`BadOperand`) partway through a run, and the repair golden
  changes. Release passes. forgedcc's Debug build found it after W17b (70d8e72). The
  attribute copy's `mix_from` reported "mix: source index out of range" for coedge
  slot 6: a corner whose operand is leaf 1 (12 coedges) named coedges 23 and 20.
- **Cause:** `csg/provenance.cc`'s `find_corners` built its per-polygon group with
  `group.append(same ? group[s - 1] : s)`. litestl's `Vector::append(const T &)` grows
  first, freeing the old buffer, and then copies from the reference, so an argument
  that points into the vector itself reads freed memory. Release happened to read the
  old value. Debug's heap fills freed memory with 0xDD, so the group became
  0xDDDDDDDD, the corner lookup missed, and a corner took another face's source.
- **Fix / technique:** size the vector first and assign by index. To find it, print
  the corner sources from a Debug and a Release build and diff them. Then dump the
  inputs of the first call that differs. A value of 0xDDDDDDDD (or 0xCDCDCDCD,
  0xCCCCCCCC) in a Debug dump points to freed or uninitialized memory. Never pass a
  litestl container an element of itself (`v.append(v[i])`) until `append` copies the
  value before it grows.

## A drag got slower when Spatial moved onto the editor's TessCache

- **Symptom:** after W1c, a vertex drag on the daylit road refilled dcc's Spatial in
  3.1–4.6 ms (middle vertex, 2 faces changed) and 5.4–7.0 ms (terrain vertex, 4 faces),
  against 1.8 ms and 3.2 ms before. `TessCache::refresh` on the same edits took about
  1 ms.
- **Cause:** three costs, found by timing the editor's flush apart from the refill and
  printing the flush's marks:
  - the marks named 6 and 12 faces, not 2 and 4. `set_position` also writes columns of
    nearby edges and coedges (ranges, pcurves) that T(f) doesn't read, and
    `rows_to_faces` maps each of those rows to its faces;
  - `TessCache::update` flattened every curved edge of every face it was given, so each
    tick re-flattened the long road edges next to the vertex;
  - the refill added every face's interior points to the bounds, O(points) per tick.
- **Fix / technique:** `update` keeps `refresh`'s per-edge keys and flattenings for the
  edges of the rows it is given, plus a per-face key for each row it writes. A row given
  again whose key is unchanged is skipped before triangulating (`TessUpdate::triangulated`
  counts the rest). The refill adds each face's entry box instead of its points. The drag
  then took 1.6 ms and 2.2 ms. When a marked update costs more than a keyed refresh, count
  the rows the marks give against the rows that change.

## A kept per-row key must be forgotten by every other writer of that row

- **Symptom:** none in the tests; found while adding `update`'s per-face keys (W1c) and
  confirmed by mutation. Without the fix, a row written by `refresh` and then given to
  `update` with the complex back in the state of `update`'s key was skipped, so the entry
  kept `refresh`'s triangulation of a state that no longer held.
- **Cause:** a key says "this entry was made from this state". `refresh` writes entries
  too, so after it does, `update`'s key for that row describes an older entry. Comparing
  the current state against that key is wrong once the state returns to it, as an undo
  does.
- **Fix / technique:** every path that writes an entry either refreshes its key or erases
  it. `refresh` erases `update`'s keys for the rows it writes; `build` and `drop` reset all
  keys. `test_tess_refresh`'s `test_keyed` builds the return-to-old-state case.

## Spatial's first fill flattened every edge twice

- **Symptom:** after W1c, the first refill of dcc's Spatial on the daylit road took
  2.4–3.0 s, of which the editor's cache build was 0.75–0.83 s.
- **Cause:** Spatial keeps its own per-edge flattenings for its edge chains, and made them
  one edge at a time through a Skeleton. The cache had just flattened the same edges in
  parallel.
- **Fix / technique:** Spatial flattens the edges whose key changed with
  `flatten_edge_points` in parallel (`topo/for_each_pulled.h`, shared with the cache). The
  first fill then took 1.2 s, against 1.8–1.9 s before W1c. Taking the flattenings from
  the cache's entries would remove the second pass, but wires aren't in any face's entry.

## A full TessCache update after an attribute-only write
- **Symptom (predicted by W17's plan review, avoided):** marking every coedge row an
  unwrap writes would make the editor's next `tess()` re-triangulate every face.
- **Cause:** `TessCache::build` drops the per-row keys, and `update` triangulates every
  given row that has no key (W1c keeps at most 2^16 keys), so an attribute-only write
  over all rows costs a full build, §2's `update` lesson.
- **Fix / technique:** `set_attr_bulk` writes only dynamic columns and captures rows for
  undo without marking them for the index, grid or `EditTess` (`Editor::capture`).
  `test_edit_attr_bulk` checks `face_bvh_marks() == 0` and that `tess_builds` doesn't move.

## A nearest query with an infinite radius tests every face

- **Symptom:** `closest_elements` through the face BVH was slower than a scan when the query's
  radius was infinite (25 ms against 6 on 10^5 faces), and fast for any finite radius.
- **Cause:** coredcc's `NearSink::radius()` takes `inf - inf` for its rounding room, so it stays
  infinite even when the sink is full, and no box is ever too far.
- **Fix / technique:** fixed in coredcc `d4f718a`; UberTopo pins it or later. Until the pin moved,
  `for_each_near_face_row` (`dcc/face_rows.h`) scanned while `radius()` was infinite. When a
  search through a tree is slow, print the radius it prunes by before looking at the tree.

## clearance() reports Contact for boxes that look flush

- **Symptom:** two boxes with a common face, placed by one rotation that doesn't round exactly, give
  `Contact` with `low == 0` and a small `high`, not `Meeting`.
- **Cause:** that is the definition: placing rounds the corners differently, so the triangles' exact test can
  find them apart by about 2⁻⁵² of their magnitude, while d_low, lowered by `place_eps`, is 0.
- **Fix / technique:** you don't need to change anything. A result of `Apart` for this case would indicate a bug. To see where an interval came from, compare
  `place_eps`, the faces' gaps (`SurfaceSet::gap`) and `tri_distance`'s `hi − lo`; the widest is the cause.

## thickness() takes many more samples than target_samples

- **Symptom:** `Thickness::sample_count` is several times `target_samples` (59 000 for 10⁴), or refinement
  runs to `max_samples` on a model whose thickness changes smoothly (190 000 on a V-notch plate).
- **Cause:** two causes, now fixed.
  - A grid of spacing h on each triangle gives a long thin triangle samples along its length at the
    spacing of its width.
  - Comparing every sample of a triangle and its neighbours compares a region that doesn't shrink as the
    spacing falls, so a slope always looks like a jump.
- **Fix / technique:** samples come from one world-anchored lattice (`sites_of`). A split compares only
  wall samples within 1.5 times their spacing (`split_score`). To find the cause, print `sample_count`
  and `rounds` per round. Many samples in round 0 means sampling; growth over the rounds means the split
  test. A model made of many thin triangles still gets about one sample per triangle, by design.

## thickness_at gives a bracket from 0 to the box on a flat face

- **Symptom:** a sample on a flat face has `low` near the true radius but `high` at the start radius and the
  class from a far contact. This happens near a large coplanar face, or where the tangent-plane rule was
  disabled.
- **Cause:** fit tests near the true radius fail but not certifiably (the contact lies within the sphere's
  error), so high never moves. Separately, a large triangle that is coplanar or nearly so has a
  point-triangle bound with an error of about 12u of its size. That error can exceed a small triangle's
  slack and fail every ball.
- **Fix / technique:**
  - `ball()` probes 1 + `rel_width`/4 above an uncertain failure.
  - `fit()` also bounds every triangle by its plane's distance from c, through orient3d's value, whose
    error is relative to the distance. An exemption for exactly coplanar triangles wasn't enough: a turn
    rounds the corners off the plane.
  - To debug, print each fit test's r, `fits`, `fails`, `contact.d` and `contact.hi`. A run of "fails 0" at
    one radius is the first cause; failures at every radius from a flat neighbour are the second.
