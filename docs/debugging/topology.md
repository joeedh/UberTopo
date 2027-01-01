# Debugging: Topology, attributes and editing

Part of [the debugging guide](../debugging.md): Builder, Editor, validation, regions, the journal, pool stores, Booleans.

## Builder rejects a hand-written hole as `HoleOrientation`
- **Symptom:** radial-order fixtures with a hole failed to build, reporting
  `HoleOrientation`.
- **Cause:** the fixture's hole loop was counter-clockwise, the same winding as the
  outer loop. The builder enforces opposite windings, because a hole wound like its
  outer loop makes the wall's half-plane at the hole edge point into the hole. That
  gives false coplanar ties and wrong regions (P2 plan review, finding 6).
- **Fix / technique:** wind holes clockwise when seen from the face's front, so the
  face interior is to the left of every coedge. To check a hand-written loop, compute
  its shoelace sum in the face's own (u, w) coordinates.

## Crash in `build_regions()` after freeing elements
- **Symptom:** a segfault in `build_regions()`, at the union-find `find`, on a complex from which a fence had been freed. Under ASan it showed up as a wild index into the face-side array.
- **Causes**, both in a test helper:
  1. It picked "sheets in region 0" to free, which also matched open-window walls. Those share edges with other walls, so freeing them left dangling radial links.
  2. It freed coedges while walking their loop. `Domain::free` resets every column but `.gen`, including `.c.next`, so the walk stopped after the first coedge. The remaining coedges stayed live on freed loops and faces, with `.l.f = NONE`.
- **Fix / technique:**
  - free only components that are closed under edge adjacency;
  - collect elements first, then free them;
  - `build_regions()` assumes a complex that passes the combinatorial validator. Run `validate()` first when a crash shows up there.

## Dynamic Temp columns vanish after an `AttrGroup` round trip
- **Symptom:** the pool model test failed after a write/read round trip, and later `remove("dyn")` failed, for a dynamic column created with `ColumnFlags::Temp`.
- **Cause:** `AttrGroup::write` skips dynamic Temp and Derived columns entirely, not just their data. Builtin Temp columns keep their slot and come back with default values.
- **Fix / technique:** after reading, treat a dynamic Temp or Derived column as absent, and `ensure` it again if needed.

## Editor journal empties itself after a failed primitive
- **Symptom:** after any failed primitive, the next `undo()` returned `JournalStale`, or the journal was empty.
- **Cause:** the journal detects writes made outside the editor by comparing the complex's version stamp with the stamp after the last journaled step. A rollback restores bytes but issues *new* column version stamps, so the restored complex looked externally modified.
- **Fix / technique:** re-sync the journal's expected version after a full rollback, and at `begin` when the journal is already consistent (`editor_impl_txn.h`).

## `validate_global` hangs and allocates without bound
- **Symptom:** a test sat at 100% CPU with memory growing past 800 MB inside `validate_global` (in `test_edit_random`, and later in `test_edit_primitives`).
- **Cause:** faces whose triangulation step returned early without reporting kept uninitialised `FaceMesh` bounding boxes. The uniform contact grid then iterated over astronomically many cells. The early return came from a refactor's text substitution that also matched a deeper-indented `continue`.
- **Fix / technique:** every live face that isn't fully built gets a bounding box from its vertices. When converting a loop body to a lambda, replace `continue` only at the loop's own nesting level, and re-run the full suite before trusting the refactor.

## Validator reports `NonPlanarFace` for a face that is planar
- **Symptom:** `split_face` failed validation with `NonPlanarFace` on a planar face.
- **Cause:** the chord ran between two vertices on one straight side (a midpoint inserted by `split_edge` lies between them), so one child's corners were all collinear. `face_is_planar` reports degenerate faces as non-planar.
- **Fix / technique:** `split_face` now checks both children for degeneracy first and returns `DegenerateLoop`.

## `WireCrossesFace` for a wire that is meant to lie in a face
- **Symptom:** after P3b W8, tests that built a wire inside a face with `make_edge` followed by `embed_edge` started failing at the `make_edge` step with `Invalid`, and the report named `WireCrossesFace`.
- **Cause:** between the two calls the wire is a free wire lying in the face's plane. The validator treats a free wire as crossing any face it touches away from a shared endpoint, so the first primitive leaves the complex invalid.
- **Fix / technique:** create the wire already embedded, with the `in` argument: `make_edge(a, b, id, &e, EmbedTarget::face(f))`. Use the same pattern whenever an intermediate state would be invalid. Do it inside one primitive, or in a transaction validated on commit, never as two primitives each validated on its own.

## A "structure hash" that excludes columns still changes when columns are added
- **Symptom:** structure goldens pinned before P4a W5, meant to prove that only geometry
  columns changed, failed after the switch. They used
  `AttrGroup::hash_into(h, keep)` with the geometry columns filtered out.
- **Cause:** the filtered group hash still covers the group's size and its builtin
  column count (`h.u32(builtins_)`). Adding builtins (`.e.range`, `.e.geom_flags`,
  `.g.curve_tol`) changes that count, filtered or not.
- **Fix / technique:** a hash meant to survive schema changes must hash the kept
  columns itself (name plus `ColumnBase::hash_into`, in `canonical_order()`). Pin it
  with the old code, and check that the switch leaves it unchanged before trusting it
  as a proof.

## Fins on a curved edge intersect although they looked disjoint when straight
- **Symptom:** a test built three triangular faces on one edge, then put an arc on
  the edge to change its radial order. `set_edge_curve` came back `Invalid` with
  `FaceIntersection` between two of the faces.
- **Cause:** with a curved edge, each triangle becomes a fan from its apex to the
  arc's skeleton. When two apexes are at the same height, the cross-section of one
  fan at a given height is a translate of the other's. A translated copy of an arc
  crosses the original whenever the translation direction lies inside the arc's
  tangent range. That is the same condition that makes the order about the first
  skeleton segment differ from the order about the chord, so the order swap the test
  wanted came with an intersection.
- **Fix / technique:** give the apexes different heights, so the cross-sections are
  scaled by different factors as well as shifted. In `test_face_skeleton`, F2's
  section then lies strictly between F3's arc and its chord.
- **Note:** in a valid complex, the radial order about the first skeleton segment
  usually agrees with the order about the chord. A test that makes them differ
  needs faces that are close in angle near the edge and are separated by their
  heights.

## Carriers interned before `Builder::build` are "not live"
- **Symptom:** a test interned a road (`build_road`) into `k.geom` and then built
  the faces with `Builder::build(k, ...)`. Every following `set_edge_curve` failed
  with `BadArgument`: "the carrier is not live or not a 3D curve kind".
- **Cause:** `Builder::build` replaces the whole complex, and its geometry store
  with it. Refs interned earlier point into the store that was dropped.
- **Fix / technique:** intern into the complex only after `build`. If the
  geometry is also needed to place the vertices, build it twice: once in a
  scratch `PoolStore` (`register_pools` first) to compute positions, then again
  in `k.geom`. `build_road` is deterministic, so both copies agree bit for bit
  (`test_validate_surfaces`).

## A split meant to swap two faces' radial order is refused with `VertexLink`
- **Symptom:** a test for `split_edge_at` wanted the piece from the new vertex to
  sort its faces differently from the piece before it (OI-P4b-8). With projected
  faces the two orders always came out equal. With planar faces whose curved edge
  leaves their planes, the swap appeared, but the split was refused with
  `VertexLink` on the new vertex.
- **Cause:** sheets that meet only along a curve keep one cyclic order along it,
  so a correct sort can't swap them anywhere. The swap needs faces the curve
  doesn't lie in, and then the new vertex, which has degree 2, has a link that
  contradicts itself, so `VertexLink` refuses it. An accepted split therefore never
  shows whether the second piece was re-sorted. The re-sort shows only in how such
  a split is refused: `VertexLink`, or `RadialOrder` on the second piece when
  that piece keeps the edge's stale order.
- **Fix / technique:** test the refusal code instead of a swap
  (`test_split_resorts_both` in `test_edit_curves`). To find configurations, model
  the half-planes in a few lines of Python and search, rather than building
  candidates in C++. A planar face's half-plane point is the first skeleton point
  off the axis, and the half-plane points away from it when that point lies outside
  the face (`HalfPlane::s = -1`). Every face whose projection shows the bend picks
  the same curve knot as that point, so such faces tie (`RadialTie`).

## One large face makes editing and validation slow
- **Symptom:** on the road-on-terrain case, `place_road` took about 750 ms and
  `validate(Global)` about 515 ms, against 48 ms for the terrain alone. The road
  adds only 63 faces.
- **Cause:** two costs, each multiplied by the size of the one large fill face
  (about 100 edges, 278 triangles):
  - `make_face` re-sorted each of the new face's edges with a fresh
    `HalfPlanes` cache. For a projected face, that cache's entry is the face's
    whole T(f), so the fill face was triangulated once per edge: about 500 ms.
  - The full Global pass listed a candidate face pair once per grid cell the
    two boxes share, and never removed duplicates. It then tested every
    segment against every triangle of the other face with exact predicates.
- **Fix / technique:**
  - `resort_radial` takes an optional shared cache. `make_face` and
    `resort_face_edges` pass one cache for all their edges, since only radial
    links change in between.
  - The Global pass removes duplicate pairs, and skips a triangle unless its
    closed box (in `to_double3`, which is monotone) meets the segment's.
  - To find costs like these, put temporary timers on each step behind an
    environment variable (`CLAUDENOTE`), and count the calls each step makes.
    Totals alone pointed at the wrong layer here.

## A hole edit fails on one face and works on another that looks the same

- **Symptom:** `unimprint` refuses an island (`NotJoinable`, "the outer loop of both
  faces"), or `remove_hole` gives `Invalid` with `LoopFace` and `DeadReference`.
- **Cause:** the face's loop chain starts with a hole. That is valid (the builder keeps the
  given order, and `join_faces` can produce it), but `unimprint` took the first loop for
  the outer one, and `drop_hole` left `.f.l` on the freed loop. Fixed 2026-11-24
  (`test_edit_connect`).
- **Technique:** find the outer loop with `outer_loop_proj`, never by position, and test
  with loops given hole first.

## `split_face(a, b)` is refused and `split_face(b, a)` works

- **Symptom:** `InclusionOnChord` in one direction of a cut, for a wire far from it.
- **Cause:** `split_core` placed a wire by the positions of its ends against the right
  child. An end on the right child's own loop is on that polygon's boundary, so it was
  refused; one on the left child's is outside, so it passed. Fixed 2026-11-24.
- **Technique:** classify an element that shares a vertex with the boundary by that vertex,
  not by its position. Test every cut in both directions.

## `TouchingShell` for a solid that is flush with a ring around it

- **Cause:** fans of faces with holes in the nesting test. Fixed by plan 2026-11-24-bvh, W4a: see
  "`TouchingShell` although the shells don't touch". `test_csg_output` checks the flush case.

## `classify_face` accepts a planar face whose loops cross

- **Symptom:** a planar bow-tie passes `classify_face`, and what is built from it is wrong later.
- **Cause:** for planar faces it doesn't look for loops that cross.
- **Technique:** where loops may cross (positions that were moved), require `geom::cdt_proj` to give `Ok`
  too, as `csg/repair.cc` does.

## Repair repeats the same polygons in every round

- **Symptom:** `polygons_hash` is that of an earlier round, or the face count swings between two values.
- **Cause:** the repair loop reached an exact fixed point of "arrange, then round". Usually a new point rounds to a vertex, the face
  bends there, and its triangulation has the old edge as a diagonal again.
- **Technique:** print attempt, round, `RoundCode` and face count per round. More rounds don't help
  with a fixed point. Triangulate the exact face and move its corners, so the vertex stays a corner
  (`kExactFrom`), or start again with other rounding thresholds (`kBias`).

## Container checks of outdoor sensors take 1.6 ms each, with the grid built

- **Symptom:** `validate_embedding` on 10⁴ vertices embedded in region 0 of a
  1.1·10⁵-face city takes 16.7 s, although their rays meet no face at all.
- **Cause:** the far points are far away. `kRayDirs` components are about 2²⁰ and
  `far_point_box` only scales them up, so in a model 200 units wide the far point is 10⁶
  units off. `FaceGrid::query_segment` cuts the whole segment into pieces of a cell
  (5·10⁵ of them) and discards those outside the grid's bounds one at a time.
- **Fix / technique:** fixed in W1 of plans/2026-11-24-bvh.md:
  `query_segment` clips the segment to the grid's bounds before cutting it (4 ms), with a
  margin for the rounding of the clipped points. It returns the number of pieces, and
  `test_face_grid` checks that a far segment isn't walked. Since W4b container checks use
  `exit_point`, whose segments are short, and only tests and benches use far points.
- **How it was found:** the measured time didn't fit the first explanation (the ray's
  direction), as rays above the city can't meet any cell.

## `TouchingShell` for a sheet that touches a fin

- **Symptom:** a mesh with a curtain in a room, and a leaf with a corner on the curtain, has no regions. Every later edit that changes the topology fails at `rebuild_regions`. It depends on the IDs, which choose the test point.
- **Cause:** when testing nesting, the code checked the point against every face of the room's shell, including fins. A fin has both sides in that shell, so it can't change the winding, but a point on it counted as contact.
- **Fix:** `nest()` leaves fins out ([stage 1](../plans/2026-12-28-crossing-sheets/stage-1-regions.md)). If the error still comes, the sheet touches a wall, which is a real contact.

## `TouchingShell` although the shells don't touch

- **Symptom:** `build_regions` refuses a podium whose roof has a hole for a tower, with a
  horizontal sheet inside the tower at roof height. Moving the sheet by one unit makes it
  build, and `validate(Global)` finds nothing wrong.
- **Cause:** nesting tested planar faces by the fans of their loops. The signs cancel, so
  windings were right, but a hole's fan covers the hole. A test point in the face's plane
  inside the hole was on a fan triangle, which `ray_winding` reports as `Boundary`. A
  concave face's fan covers its notch in the same way, so a fence on the ground beside an
  L-shaped building could be refused too, depending on the loop head and on which of the
  fence's vertices was the test point.
- **Fix / technique:** fixed in W4a of plans/2026-11-24-bvh.md:
  `SideWinding` sums over T(f). `ContainerGeometry` had the same bug (a sensor in the plane
  of a concave floor, but beside it, was refused), fixed in W4b.
- **How to recognise it:** the result changes with a loop's first vertex, or when something
  leaves the plane of a concave or holed face. Vary the loop heads in tests. A fan is only
  good for sums (`topo/face_volume.h`).

## A sheet is put in the wrong region, depending on its loop's first vertex

- **Symptom:** a concave sheet in an L-shaped room, all its vertices on the walls, gets
  region 0 on both sides for one of its five loop heads and the room's for the others.
  Nothing reports an error, and `validate(Global)` passes.
- **Cause:** with every vertex on the outer shell, nesting's `test_point` used an interior
  point of the first triangle of the sheet's loop *fan*. The fan of a concave loop leaves
  the face, so the point could be outside the room.
- **Fix / technique:** fixed in W4a of plans/2026-11-24-bvh.md:
  the point is from T(f) (`face_interior_points`). `validate(Global)`
  compares with a fresh build, so it can't see errors that the build repeats.

## A vertex far above a face is accepted as embedded in it

- **Symptom:** `embed_vertex` into a planar face bounded by an arc and a chord succeeds for
  points 100 and 1500 units off its plane, and `validate(Global)` passes.
- **Cause:** `ContainerGeometry` tests coplanarity with triples of *stored* vertices. Those
  of a D are collinear (or there are only two), so every point passes. The planarity rule
  of faces (`face_planar_rule`) falls back to the skeleton's points in this case; the
  container check doesn't.
- **Fix / technique:** fixed in W4b of plans/2026-11-24-bvh.md:
  `point_on_face` takes its plane from `face_plane_points`, which follows
  `face_planar_rule`. `test_d_face` has the fixture. A loop over triples is true for every
  point when the triples are collinear: pick one spanning triple first, and fail if there
  is none.

## An undo that succeeds over a write made outside the editor

- **Symptom:** a row written outside the editor while a transaction was open disappears,
  or comes back wrong, after a later `undo()` that returned Ok. Nothing reports
  `JournalStale`.
- **Cause:** `rollback()` at depth 0 set `expected_version_` to the complex's current
  version, so it adopted any outside write made while the transaction was open. The undo
  then restored pre-images over that write. A depth-0 `begin()` checks for outside writes,
  but a nested `begin()` doesn't. `commit()` at depth 0 adopted the version the same way.
  Found by the second review of `plans/2026-11-29-delegated-undo.md` (experiment E1).
- **Fix:** S1 of that plan. The editor records the version after each of its own writes
  (`after_write`) and compares it before the next one and at the final rollback or commit
  (`before_write`). If it differs, the final rollback or commit doesn't adopt the version:
  a commit pushes nothing, and the next `undo`, `redo` or `begin` finds the journal stale
  and clears it. Tests: `test_edit_txn_ids.cc`, `test_rollback_over_outside_write`.
- **Technique:** a test must compare more often than at the final rollback. An outside write
  followed by another editor write is hidden, because that write records the version
  again. A mutant that compared only at rollback and commit failed four of the test's
  cases.

## Adding a column to a complex clears its undo history

- **Symptom:** a test added a user column (`group.ensure<Column<int32_t>>("tag")`) to a
  complex that already had an editor. The next `undo()` returned `NothingToUndo`, and
  `txn_bytes` of earlier transactions read 0.
- **Cause:** adding a column changes the complex's version outside the editor. The editor
  counts that as an outside write (delegated-undo plan, S1), so its next `begin` cleared
  the journal.
- **Fix / technique:** add columns before the editor runs, or through the editor. When a
  journal empties unexpectedly, check `Editor::journal_stale()` right after each step to
  find the write that moved the version.

## Moving a vertex onto its neighbour reports NonPlanarFace or NotProjectable

- **Symptom:** before W8b, `Editor::set_position` moving a roof corner onto the next
  corner of its loop failed with `NonPlanarFace` (on a wall, index 5 in
  `test_projected`), and on a projected face alone it would fail with `NotProjectable`.
  Neither names the real problem: the move makes a zero-length edge.
- **Cause:** `set_position` checked planar faces' planarity first, then re-sorted the
  radial cycles. A zero-length edge has no half-plane, so `radial_order` fails and the
  editor reports `DegenerateLoop`, or `NotProjectable` when the failing face is
  projected. Which error came out depended on which face and check came first.
- **Fix / technique:** `classify_face` (`topo/face_geom.h`) now refuses two consecutive
  corners at one position as `DegenerateLoop` before its other rules
  (`loop_has_zero_length_edge`), and `set_position` runs the same check over every face
  at the vertex before anything else. The builder, `make_face` and moves agree (plan
  §15 item 5). To find such a case, print the face's loop positions: two neighbours
  are identical.

## A corner's attribute after a Boolean isn't what its rounded position says
- **Symptom:** in `test_csg_attributes`' `test_corners`, a corner sat exactly on a
  source vertex's position but held an interpolated value, about a quarter of a quantum
  off that vertex. A test that matched corners to source corners by position called it
  a wrong copy.
- **Cause:** the test assumed that the corner came from that vertex, and the assumption was false. It was a cut point on the vertex's edge,
  0.27 quanta away, and it rounded onto the vertex's position. The vertex itself was not
  in the result. CSG interpolates a corner on a source edge at the exact cut point
  (`t` from `floor_at` 2⁻²⁰ lengths, `csg/provenance.cc`), not at the rounded vertex.
  So a corner's UV, or any coedge value, can be up to half a quantum per axis from what
  its rounded position would give. The same holds through repair rounds: a rounded
  polygon's corners keep their exact-cut records.
- **Fix / technique:** CSG needs no change, because CSG rounds corners this way on purpose. An oracle that works by position
  must classify a corner by its value and allow √3/2 quanta (rounding) on corners
  between two source corners. Classifying by position alone is wrong where a cut point
  rounds onto a vertex. A wrong copy is still caught, because it is at least one quantum
  off. `test_uv_csg`'s repaired case allows one quantum along the edge for the same
  reason.

## A Boolean's result has a face between two touching solids
- **Symptom:** the union of two boxes that sat side by side had 11 faces, and the test expected 10.
- **Cause:** each leaf's solid gets its own label, so the shared face separates two
  different solids and stays, as a wall between regions (`test_csg_attributes`'
  `test_edges` expects it). Its edges are on three faces, and on an edge of each box, so
  they are merged edges (W17b: the seam OR applies to them).
- **Fix / technique:** expected; count it in. `test_uv_csg`'s merge test does.

## An editor primitive's commit pushes nothing to the journal
- **Symptom:** `Editor::set_attr_bulk` (W17) wrote its rows, `commit(&id)` returned Ok,
  but `id` was 0, the journal was empty, and undo said `NothingToUndo`.
- **Cause:** the editor detects writes from outside an open transaction by comparing
  `k.version()` before each write with the version it recorded after its own last write
  (`before_write` / `after_write`). The bulk loop wrote every row and called
  `after_write()` once at the end, so the second row's `before_write` saw the first row's
  version bump as a foreign write; a transaction with a foreign write is not journaled.
- **Fix / technique:** call `after_write()` after every column write, as the other write
  helpers do. Check `fx.j.undo_count()` after a new primitive commits.

## Journal pool roots keyed on schema versions break after a barrier
- **Symptom:** the journal's pool roots misread captured bytes once a barrier had run, because the captured bytes were matched by the group's schema version.
- **Cause:** a barrier replaces the shell and region group objects, so their schema versions change legitimately, although the captured columns keep their layout.
- **Fix / technique:** each committed transaction records its ref-holding columns (name, type and byte offset), and `JournalRoots` finds them again by name and type.

## A pool ref reads a different value after a collect, with no error
- **Symptom:** a ref in a column resolves to another entry after `collect`. `audit` may still pass.
- **Cause:** the owner did not list the column's group in `Roots`, or an extra `RefRoot` (such as the
  journal) was not registered. `collect` freed the slot, and a later intern reused it. A forgotten
  root is detected only before the slot is reused.
- **Fix / technique:** pass every ref-holding group and extra root to each collect. In tests, call
  `set_reuse_freed(false)` so dangling refs stay detectable. Do not call `canonicalize` in a
  quarantine test, because it compacts the quarantined slots away.

## `write` returns false after an intern hit following `canonicalize`
- **Symptom:** `PoolStore::write` or `hash_into` refuses (or aborts) after `canonicalize`, even though
  the store was not edited directly. An intern hit on a slot numbered past the hashed closure, assigned
  into a hashed column, caused it.
- **Cause:** the canonical state must cover the root groups, not only the store. A group changed after
  `canonicalize`, so its ref numbering may be stale.
- **Fix / technique:** call `canonical(roots)` to confirm, then run `canonicalize` again before writing.
  This is the B1 regression case (litestl `test_attr_pool`).

## Two regions of a Boolean's result have the same hint
- **Symptom:** a body made from the parts of a union's result was refused with "the faces enclose other spaces than they should", in about one of 100 random scenes with joined parts. The union's own result passed the full check.
- **Cause:** `csg::name_regions` gives the first region with a label the label's name, and each other one a name from its smallest face. One face can be the smallest around two of these regions, for example a sheet that divides a room. Then both get one hint. The complex keeps them apart by number, but code that calls regions by their ids takes them for one.
- **Fix / technique:** don't take region hints of a Boolean as unique. `name_spaces` in `shape/join/join_parts.cc` gives such a region an id from its smallest face and the side of that face, which belongs to one region only. `test_divided` in `test_shape_realize.cc` has rooms and gaps that sheets divide, and checks that the case occurs.

## A binary search for an id in a body misses some faces
- **Symptom:** a search by `face_id()` over the rows of a body found some of its faces and not others, although `Builder::build` sorts the faces by their ids.
- **Cause:** `build_body()` ends with `topo::freeze()`, which puts the rows in an order by place. They are in the order of their ids only between `build` and `freeze`.
- **Fix / technique:** never rely on the order of the rows of a frozen complex. Sort a list of rows by id, as `shape::PlacedFaces` does.

## A body with a road takes seconds to load, although its complex is built fast
- **Symptom:** `build_body()` took 1.4 s for a tile of 2 km. `build_regions` and the other steps took 0.4 s of that.
- **Cause:** `curves::surface_kind_of()` looks like a lookup, but it also checks that the surface is valid. For a `road3` it makes the evaluator with all curves of the road, which takes about 4 ms. It was called for each face: 1.07 s for the 288 faces of the road, and 4 ms for all 1,517 faces of ground.
- **Fix / technique:** ask once for each surface and keep the answer in a map by its ref, as `set_faces` in `shape/body/body_curves.cc` does. To find such a place, time the steps of a function by hand, and compare a sheet of ground alone with one that has a road.
- **The same in a mesh:** `TessCache` and `build_placed_mesh` asked for each face too, which was 1 s of the triangles of such a tile. Both now ask once for each surface.

## Building or drawing rough ground takes three times as long as smooth ground
- **Symptom:** with bumps of 0.6 m between neighbouring samples, a tile of 2 km took 8.1 s from the heights to the triangles, and 2.7 s over smooth hills. The number of faces was the same.
- **Cause:** there are two.
  - `Drape3` flattens an edge by halving it until a bound is small enough. Each step computed the bounds of all cells of the heightfield below it again. Rough ground needs many more steps.
  - Parallel loops gave each thread a fixed share of the faces. One face with 10,000 corners held up all the others.
- **Fix / technique:** the drape keeps the bounds of its cells (`HeightfieldView::known_cells`), and `topo::for_each_pulled` lets each thread take the next small piece of work. To find such places, compare the profiles of smooth and rough ground, not the times alone.

## The full check refuses a steep face on a heightfield, or finds no skeleton for it
- **Symptom:** a block of ground built fast and without a message, and `check_body` then reported `HeightfieldFace` for it. The ground was steeper than 45° in most of the block. With other heights the report was `SkeletonDegenerate`.
- **Cause:** there are two.
  - A face is flattened along the largest component of its normal. A face with a heightfield has to be flattened along z, since its surface is a height over x and y. Above 45° another axis is larger.
  - The surface between two samples can go beyond both of them. At samples near 8,192 m a point of the face then lies outside the range of coordinates.
- **Fix / technique:** `Builder::prefer_axis(face, 2)` for faces with a heightfield, as `shape/body/body.cc` does. `terrain.body` refuses ground that leaves the range between samples. To find such faults, run the full check on ground with large random steps, not only on hills.

## A check that asks `face_proj_axis` treats a flat face as a bent one
- **Symptom:** after a box was turned by its corners, `unwrap` gave it 2 charts instead of 6. In the same way, points and wires on such a face were refused, and two faces in one plane could not be joined.
- **Cause:** rounding leaves the corners of a turned face about 1e-16 off a plane, so in a `double` mesh the face carries the projection mark (DEC-031). The mark only records that the face deviates from exact flatness. The code read it as "this face is bent".
- **Fix / technique:** ask `face_is_bent` (`topo/face_tess.h`). Use `face_proj_axis` only to find the axis along which the face is triangulated. To test new code for this, run it on a mesh that `tests/support/turned.h` has turned, and compare with the same mesh before the turn.

## Splitting a face with many holes ends the process
- **Symptom:** `ubertopo.complex.triangulate` on a flat sheet with 10 × 10 round holes ended the process without a message. The exit code was 0xC00000FD, a stack overflow. With fewer holes, or with a larger stack, the result was right.
- **Cause:** the operator called itself for both parts after each cut, and every level kept its maps and lists on the stack. It also took the first possible cut, not one near the middle, so the depth grew with the number of corners: 488 levels for 100 round holes, and 1,750 for 400. Windows gives a program's main thread 1 MB.
- **Fix / technique:** the open pieces wait in a list (`ops/face_cutter.h`), and each cut divides the triangles as evenly as it can (`ops/cut_search.h`).
- **How to spot it next time:** look for the exit code 0xC00000FD, or 127 in Git Bash, with no output. Link the program with `/stack:268435456`: if it works then, recursion is the cause. Random tests with a dozen holes didn't show it, so test an operator that divides its input with thousands of corners and hundreds of holes too, and in a long row as well as in a square.

## Cutting a turned mesh takes far longer than the same mesh before the turn
- **Symptom:** 200 parallel cuts through a turned box took 16.9 s, and 100 cuts 2.5 s, so twice as many cuts took almost seven times as long.
- **Cause:** rounding moves the corners of a turned mesh, so its faces are only nearly flat. After each `split_face`, all edges of both halves are sorted round again, and that triangulates the whole faces beside them (`face_tess.h`). One face was cut to the end before the next was begun, so each of its cuts looked at neighbors that still had all their new corners.
- **Fix / technique:** divide all faces once before any of them twice, as `BandCutter::split_faces` in `ops/bands.cc` does: 200 cuts then took 1.0 s. An operator that makes many cuts should be timed on a turned mesh too (`tests/support/turned.h`), with two or three sizes, to see how the time grows.
  - That wasn't enough: with many corners in one face it was still up to 90 times slower than before the turn. Finding the triangle beside each corner was quadratic in the face's size, and is now one pass over the triangles (`topo/radial.h`).
  - An operator that makes many cuts now sorts the cycles once at its end, with `EditorOptions::cycles_at_commit` through `cut_sorting_once` (`ops/op_support.h`; plan [2026-12-27-turned-cuts.md](../plans/2026-12-27-turned-cuts.md)).
  - To check the work without a clock, compare `Editor::cycle_faces()` before and after, as `tests/test_edit_cut_cycles.cc` does.

## A chamfer has its two distances swapped in a box inside an open box

- **Symptom:** a test fails with the message "a chamfer isn't in its plane". The body is an open box with a closed one inside, and the two distances are different.
- **Cause:** the test made a wrong assumption, and the operator behaved correctly. Side A is on the left seen from outside, and outside is where the body isn't solid. The outer box is open, so only the inside of the inner box is a region of its own, and the test body marks it as solid. The
  test assumed that outside is always in front of the face with the smaller ID.
- **Fix / technique:** look at the occupancy of the regions on both sides of the face (`FaceShape::solid_in_front` in `tests/support/chamfer_picture.h`).
