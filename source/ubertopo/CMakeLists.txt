# UberTopo sources. Modules are added here as they land (docs/design/core-data-model/06).
# "source/" is the include root: #include "litestl/..." and "ubertopo/...".

# geom/: coordinate types, tile frames, derived exact predicates (header-only).
add_library(ubertopo_geom INTERFACE)
target_include_directories(ubertopo_geom INTERFACE ${PROJECT_SOURCE_DIR}/source)
target_link_libraries(ubertopo_geom INTERFACE predicates math util)

# ident/: persistent IDs, typed references (header-only).
add_library(ubertopo_ident INTERFACE)
target_include_directories(ubertopo_ident INTERFACE ${PROJECT_SOURCE_DIR}/source)
target_link_libraries(ubertopo_ident INTERFACE util)

# proc/: the procedural graph's IR, its text form and the op table (plan
# 2026-12-23-bridge-spike). A run part: no coredcc, and no geometry either (DEC-027).
add_library(ubertopo_proc STATIC
  proc/graph/check.cc proc/graph/op_table.cc proc/graph/partial_mesh.cc proc/graph/row_groups.cc proc/graph/script.cc
  proc/graph/values.cc
  proc/nodes/columns/collection.cc proc/nodes/columns/collection_form.cc proc/nodes/columns/collection_ops.cc
  proc/nodes/columns/column_call.cc proc/nodes/columns/column_choice.cc proc/nodes/columns/column_ops.cc
  proc/nodes/columns/compare.cc proc/nodes/columns/join_equal.cc proc/nodes/columns/number_ops.cc
  proc/nodes/columns/random_pick.cc proc/nodes/columns/text_ops.cc proc/nodes/columns/vector_ops.cc
  proc/nodes/place/assembly.cc proc/nodes/place/assembly_place.cc proc/nodes/place/assembly_pose.cc
  proc/nodes/place/frame.cc proc/nodes/place/joint.cc proc/nodes/place/layout.cc proc/nodes/place/merge.cc
  proc/nodes/place/place_mate.cc proc/nodes/place/place_move.cc proc/nodes/place/placement.cc
  proc/nodes/place/points.cc proc/nodes/place/prototype.cc proc/nodes/row/row.cc
  proc/nodes/scatter/aggregate.cc proc/nodes/scatter/noise.cc proc/nodes/scatter/prune_spacing.cc
  proc/nodes/scatter/random_rows.cc proc/nodes/scatter/spacing.cc
  proc/run/cache.cc proc/run/copy_row_keys.cc proc/run/ids.cc proc/run/pair_lists.cc proc/run/run.cc
  proc/run/run_rows.cc proc/run/sorted_ids.cc proc/run/state.cc
  proc/text/line_reader.cc proc/text/read_graph.cc proc/text/text.cc proc/text/write_graph.cc
  proc/value/data_source.cc proc/value/datum.cc proc/value/grid.cc proc/value/list.cc)
target_link_libraries(ubertopo_proc PUBLIC ubertopo_ident detmath util)

# curves/: exact curves with certified bounds (plan P4a); evaluated in double,
# not templated on the coordinate type. detmath: deterministic transcendentals.
add_library(ubertopo_curves STATIC
  curves/poly.cc
  curves/fn1d.cc
  curves/curve.cc
  curves/cesaro.cc
  curves/bspline.cc
  curves/offset.cc
  curves/alignment.cc
  curves/catenary.cc
  curves/pcurve.cc
  curves/polyline.cc
  curves/road.cc
  curves/heightfield.cc
  curves/daylight.cc
  curves/deviation.cc
  curves/drape.cc
  curves/slope.cc
  curves/approx.cc
)
target_include_directories(ubertopo_curves PUBLIC ${PROJECT_SOURCE_DIR}/source)
target_link_libraries(ubertopo_curves PUBLIC detmath attr math util)

# spatial/: the box tree and its leaf blocks (plan 2026-11-24-bvh W5); no topo, no
# CoordTraits (D1).
add_library(ubertopo_spatial STATIC spatial/tree.cc spatial/treelets.cc spatial/treelets_update.cc)
target_include_directories(ubertopo_spatial PUBLIC ${PROJECT_SOURCE_DIR}/source)
target_link_libraries(ubertopo_spatial PUBLIC util)

# topo/: domains, schemas, Complex<C>, builder, regions, validator.
add_library(ubertopo_topo STATIC
  topo/schema.cc
  topo/builder.cc
  topo/validate.cc
  topo/validate_regions.cc
  topo/regions.cc
  topo/validate_geom.cc
  topo/face_grid.cc
  topo/face_bvh.cc
  topo/tess_cache.cc
  topo/tess_refresh.cc
  topo/tess_overlay.cc
  topo/query/batch.cc
  topo/query/hits.cc
  topo/query/locate.cc
  topo/query/near.cc
  topo/query/clearance.cc
  topo/query/overlap.cc
  topo/query/thickness.cc
  topo/first_crossings.cc
  topo/triangle_tree.cc
  topo/validate_grid.cc
  topo/validate_local.cc
  topo/compact.cc
  topo/freeze.cc
  topo/io.cc
  topo/io_legacy.cc
  topo/geom_store.cc
  topo/curve_geom.cc
  topo/validate_curves.cc
  topo/validate_surfaces.cc
  topo/edit/editor.cc
  topo/edit/journal.cc
)
target_link_libraries(ubertopo_topo PUBLIC ubertopo_spatial ubertopo_curves ubertopo_geom ubertopo_ident attr util)

# ops/: modeling operators as plain functions, and a complex from flat arrays (forgedcc's
# docs/plans/2026-12-22-script-geometry.md §3.7). A run part: no coredcc.
add_library(ubertopo_ops STATIC ops/mesh_arrays.cc ops/primitives.cc ops/extrude.cc ops/hole.cc ops/add_face.cc
  ops/triangulate.cc ops/bands.cc
  ops/chamfer/chamfer.cc ops/chamfer/chamfer_corners.cc ops/chamfer/chamfer_plan.cc ops/chamfer/chamfer_read.cc
  ops/chamfer/chamfer_follow.cc
  ops/chamfer/chamfer_line.cc ops/chamfer/chamfer_solve.cc ops/chamfer/chamfer_values.cc
  ops/chamfer/corner.cc ops/chamfer/corner_divide.cc ops/chamfer/corner_fill.cc ops/chamfer/corner_log.cc
  ops/chamfer/corner_join.cc ops/chamfer/corner_meet.cc ops/chamfer/corner_region.cc
  ops/chamfer/corner_ring.cc ops/chamfer/corner_search.cc
  ops/chamfer/corner_style.cc ops/chamfer/corner_way.cc)
target_link_libraries(ubertopo_ops PUBLIC ubertopo_topo)

# shape/: outlines, shapes and the bodies made of them, as values and ops of procedural graphs (plan
# 2026-12-24-simple-building). body.realize joins bodies with csg/. A run part: no coredcc.
add_library(ubertopo_shape STATIC
  shape/all_ops.cc
  shape/body/body.cc shape/body/body_columns.cc shape/body/body_curves.cc shape/body/body_finish.cc
  shape/deform/band_cuts.cc shape/deform/band_inputs.cc shape/deform/deform_ops.cc shape/deform/move_bands.cc
  shape/deform/place_ops.cc shape/deform/volume_check.cc
  shape/draw/body_copies.cc shape/draw/body_kinds.cc shape/draw/body_search.cc shape/draw/drawn_faces.cc
  shape/draw/kept_triangles.cc shape/draw/partial_faces.cc shape/draw/placed_faces.cc shape/draw/placed_mesh.cc
  shape/draw/surface_normals.cc shape/draw/tessellated_body.cc
  shape/faces/extrude.cc shape/faces/openings.cc shape/faces/openings_check.cc shape/faces/roof.cc
  shape/faces/roof_slopes.cc shape/faces/shape.cc shape/faces/shape_faces.cc shape/faces/shape_maker.cc shape/faces/shape_ops.cc
  shape/implicit/implicit_body.cc shape/implicit/implicit_ops.cc shape/implicit/implicit_partial.cc
  shape/implicit/implicit_report.cc
  shape/join/join_parts.cc shape/join/placed_part.cc shape/join/realize.cc
  shape/overlap/part_overlaps.cc shape/overlap/part_solid.cc
  shape/path/alignment_ops.cc shape/path/bends.cc shape/path/chords.cc shape/path/footprints.cc
  shape/path/heights.cc shape/path/path.cc shape/path/path_ops.cc shape/path/raise.cc shape/path/raise_op.cc
  shape/path/road_line.cc shape/path/stations.cc
  shape/profile/corner_checks.cc shape/profile/frame_fit.cc shape/profile/inset.cc shape/profile/outline.cc
  shape/profile/profile.cc shape/profile/profile_ops.cc shape/profile/section.cc
  shape/scatter/area_rows.cc shape/scatter/level_distance.cc shape/scatter/nearest_line.cc
  shape/scatter/plant_size.cc shape/scatter/query_ops.cc shape/scatter/scatter_ops.cc shape/scatter/stand_ops.cc
  shape/skeleton/join.cc shape/skeleton/move_outline.cc shape/skeleton/regular_outline.cc shape/skeleton/skeleton.cc
  shape/skeleton/wavefront.cc
  shape/sweep/face_cross.cc shape/sweep/mirror.cc shape/sweep/revolve.cc shape/sweep/sweep.cc shape/sweep/sweep_ops.cc
  shape/wire/wire.cc shape/wire/wire_list.cc shape/wire/wire_tube.cc)
target_link_libraries(ubertopo_shape PUBLIC ubertopo_proc ubertopo_topo ubertopo_curves ubertopo_csg
                      ubertopo_implicit_mesh ubertopo_implicit_lang)

# gen/: what makes one kind of thing for the ops of graphs, each in a target of its own and without coredcc (DEC-027).
# ubertopo_generators has the table with all ops of the product.
add_library(ubertopo_terrain STATIC gen/terrain/terrain.cc gen/terrain/ground_body.cc gen/terrain/follow.cc
            gen/terrain/basin.cc gen/terrain/descend.cc gen/terrain/drape.cc gen/terrain/level.cc gen/terrain/level_ops.cc gen/terrain/level_places.cc
            gen/terrain/terrain_ops.cc)
target_link_libraries(ubertopo_terrain PUBLIC ubertopo_shape ubertopo_curves ubertopo_proc)
add_library(ubertopo_road STATIC gen/road/clearance.cc gen/road/lanes.cc gen/road/corridor.cc
            gen/road/cross_section.cc gen/road/fit_corridor.cc gen/road/gap_rows.cc
            gen/road/keep_clear.cc gen/road/road_ops.cc
            gen/road/bridge/bridge_gaps.cc gen/road/bridge/bridge_ops.cc gen/road/bridge/deck_op.cc
            gen/road/bridge/culvert_op.cc gen/road/bridge/edge_op.cc gen/road/bridge/head_wall.cc
            gen/road/bridge/supports_op.cc
            gen/road/fit/abutments.cc gen/road/fit/crossings.cc gen/road/fit/cuts.cc gen/road/fit/foot.cc
            gen/road/fit/lane_lines.cc
            gen/road/fit/near_itself.cc gen/road/fit/road_samples.cc gen/road/fit/slope_fit.cc
            gen/road/fit/stations.cc
            gen/road/mouth/apron_surface.cc gen/road/mouth/corridor_apron.cc gen/road/mouth/find_mouth.cc
            gen/road/mouth/lane_change.cc gen/road/mouth/level_mouth.cc gen/road/mouth/mouth.cc
            gen/road/mouth/road_mouth.cc
            gen/road/place/ground.cc gen/road/place/ground_beside.cc gen/road/place/place_corridor.cc
            gen/road/place/place_ops.cc gen/road/place/placed_body.cc gen/road/place/road_net.cc
            gen/road/place/walls.cc)
target_link_libraries(ubertopo_road PUBLIC ubertopo_terrain ubertopo_shape ubertopo_curves ubertopo_proc)
add_library(ubertopo_water STATIC gen/water/at_op.cc gen/water/body_cells.cc gen/water/body_op.cc
            gen/water/cover_op.cc gen/water/fill.cc gen/water/fine_grid.cc gen/water/joined.cc gen/water/lake_op.cc gen/water/river_fill.cc
            gen/water/channel_op.cc gen/water/river_gaps.cc gen/water/river_line.cc gen/water/river_op.cc gen/water/shore.cc gen/water/water.cc
            gen/water/water_body.cc gen/water/water_ops.cc
            gen/water/crossings/crossing_keys.cc gen/water/crossings/crossings_op.cc
            gen/water/crossings/near_water.cc gen/water/crossings/road_over_water.cc)
target_link_libraries(ubertopo_water PUBLIC ubertopo_road ubertopo_terrain ubertopo_shape ubertopo_curves ubertopo_proc)
add_library(ubertopo_generators STATIC gen/all_ops.cc)
target_link_libraries(ubertopo_generators PUBLIC ubertopo_shape ubertopo_terrain ubertopo_road ubertopo_water)

# csg/: exact Booleans from a CSG tree.
add_library(ubertopo_csg STATIC
  csg/arrangement.cc
  csg/attributes.cc
  csg/diff.cc
  csg/evaluate.cc
  csg/input.cc
  csg/label.cc
  csg/legal.cc
  csg/merge.cc
  csg/names.cc
  csg/output.cc
  csg/pairs.cc
  csg/planar.cc
  csg/provenance.cc
  csg/relabel.cc
  csg/repair.cc
  csg/select.cc
  csg/subdivide.cc
  csg/tree.cc
  csg/triangulate.cc
)
target_link_libraries(ubertopo_csg PUBLIC ubertopo_topo)

# uv/: UV layouts, charts, parameterization and packing (plan 2026-12-02-uv-generation).
add_library(ubertopo_uv STATIC uv/layout.cc uv/chart/chart_set.cc uv/metrics/tri_metrics.cc uv/metrics/overlap.cc
            uv/metrics/metrics.cc uv/param/method.cc uv/param/baseline.cc uv/param/frame.cc uv/param/classes.cc
            uv/param/pins.cc uv/param/lscm.cc uv/param/tutte.cc uv/param/accept.cc uv/param/methods.cc
            uv/param/abf.cc uv/param/nonlinear.cc uv/param/guard.cc uv/param/arap.cc uv/param/tutte_sd.cc
            uv/param/linear.cc uv/param/chain.cc uv/report.cc uv/chart/cut.cc uv/chart/feedback.cc uv/chart/auto.cc
            uv/chart/merge.cc uv/seam_pipeline.cc uv/pack/raster.cc uv/pack/place.cc uv/pack/pack.cc
            uv/pack/report.cc uv/api.cc uv/keep_islands.cc)
target_link_libraries(ubertopo_uv PUBLIC ubertopo_topo solve detmath predicates)

# uv/debug/: the debug renders (§6): rasterizer, colour maps, views. Kept out of
# ubertopo_uv so the core doesn't carry them; uvlab and the tests link it.
add_library(ubertopo_uv_debug STATIC uv/debug/image.cc uv/debug/raster.cc uv/debug/colormap.cc uv/debug/views.cc)
target_link_libraries(ubertopo_uv_debug PUBLIC ubertopo_uv)

# implicit/eval/: values and intervals of graphs of implicit surfaces (plan 2026-12-30-implicit-evaluator). Only litestl.
add_library(ubertopo_implicit STATIC implicit/eval/bounds.cc implicit/eval/formula.cc implicit/eval/model.cc
            implicit/eval/owner.cc implicit/eval/shapes.cc implicit/eval/shorten.cc implicit/eval/values.cc)
target_include_directories(ubertopo_implicit PUBLIC ${PROJECT_SOURCE_DIR}/source)
target_link_libraries(ubertopo_implicit PUBLIC detmath util)
# Without errno, a loop with sqrt can use SIMD. No result changes.
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(ubertopo_implicit PRIVATE /clang:-fno-math-errno)
elseif (NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(ubertopo_implicit PRIVATE -fno-math-errno -fno-trapping-math)
endif()

# implicit/lang/: from a program's text to such a graph (plan 2026-12-31-implicit-reader). A run part: no coredcc.
add_library(ubertopo_implicit_lang STATIC implicit/lang/additions.cc implicit/lang/arrays.cc
            implicit/lang/bad_value.cc implicit/lang/builder.cc implicit/lang/calculate.cc implicit/lang/combine.cc
            implicit/lang/context.cc implicit/lang/functions.cc implicit/lang/hints.cc
            implicit/lang/library.cc implicit/lang/message.cc implicit/lang/names.cc implicit/lang/np.cc
            implicit/lang/parse.cc implicit/lang/read.cc implicit/lang/run.cc implicit/lang/tokens.cc
            implicit/lang/value.cc)
target_link_libraries(ubertopo_implicit_lang PUBLIC ubertopo_implicit detmath util)

# implicit/mesh/: closed triangle meshes of implicit surfaces (plan 2026-12-30-implicit-mesher). A run part: no coredcc.
add_library(ubertopo_implicit_mesh STATIC implicit/mesh/bad_pairs.cc implicit/mesh/clean.cc implicit/mesh/contour.cc
            implicit/mesh/cycles.cc implicit/mesh/divide.cc implicit/mesh/mesher.cc implicit/mesh/pieces.cc
            implicit/mesh/repair.cc implicit/mesh/small_places.cc)
target_link_libraries(ubertopo_implicit_mesh PUBLIC ubertopo_implicit ubertopo_topo)

# dcc/: Editor transactions as coredcc commands (plan 2026-11-29-delegated-undo).
if (UBERTOPO_COREDCC)
  add_library(ubertopo_dcc INTERFACE)
  target_link_libraries(ubertopo_dcc INTERFACE ubertopo_topo ubertopo_ops ubertopo_uv coredcc_command coredcc_scene)
  # coredcc's headers use __VA_OPT__, which MSVC accepts only with /Zc:preprocessor.
  # coredcc sets it PRIVATE on its own targets; clang-cl rejects it.
  target_compile_options(ubertopo_dcc INTERFACE $<$<CXX_COMPILER_ID:MSVC>:/Zc:preprocessor>)

  # dcc/proc/: a coredcc graph as the IR of proc/ (plan 2026-12-23-bridge-spike), and the kit
  # ubertopo.procedural (kit.h). A host without generators links neither this nor shape/.
  add_library(ubertopo_dcc_proc STATIC
    dcc/proc/kind.cc dcc/proc/read_definition.cc dcc/proc/bridge.cc dcc/proc/generated_block.cc
    dcc/proc/generated_commands.cc dcc/proc/generated_picking.cc dcc/proc/generated_faces.cc
    dcc/proc/generated_wires.cc dcc/proc/generated_copies.cc dcc/proc/generated_row_keys.cc
    dcc/proc/generated_tables.cc dcc/proc/generated_overlaps.cc dcc/proc/generators.cc
    dcc/proc/height_block.cc dcc/proc/height_commands.cc dcc/proc/implicit_commands.cc
    dcc/proc/kit.cc
    dcc/proc/migrations.cc dcc/proc/migrate.cc dcc/proc/migrate_names.cc dcc/proc/migrate_node.cc
    dcc/proc/node_types.cc dcc/proc/plugin_ops.cc dcc/proc/unused_values.cc
    dcc/plugin_nodes.cc)
  target_link_libraries(ubertopo_dcc_proc PUBLIC ubertopo_proc ubertopo_shape ubertopo_generators ubertopo_dcc
                        coredcc_graph coredcc_plugin)
endif()

if (BUILD_TESTING)
  add_subdirectory(tests)
endif()
