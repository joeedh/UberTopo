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
add_library(ubertopo_proc STATIC proc/cache.cc proc/check.cc proc/data_source.cc proc/datum.cc proc/grid.cc proc/ids.cc
            proc/line_reader.cc proc/list.cc proc/nodes/assembly.cc proc/nodes/collection.cc
            proc/nodes/collection_form.cc proc/nodes/collection_ops.cc proc/nodes/column_call.cc
            proc/nodes/column_choice.cc proc/nodes/column_ops.cc proc/nodes/compare.cc proc/nodes/frame.cc
            proc/nodes/layout.cc proc/nodes/place_mate.cc
            proc/nodes/place_move.cc proc/nodes/placement.cc proc/nodes/prototype.cc proc/nodes/random_pick.cc
            proc/nodes/vector_ops.cc proc/number_ops.cc
            proc/op_table.cc proc/read_graph.cc proc/run.cc proc/script.cc proc/state.cc proc/text.cc proc/values.cc
            proc/write_graph.cc)
target_link_libraries(ubertopo_proc PUBLIC ubertopo_ident util)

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
  ops/triangulate.cc ops/bands.cc)
target_link_libraries(ubertopo_ops PUBLIC ubertopo_topo)

# shape/: outlines, shapes and the bodies made of them, as values and ops of procedural graphs (plan
# 2026-12-24-simple-building). body.realize joins bodies with csg/. A run part: no coredcc.
add_library(ubertopo_shape STATIC shape/frame_fit.cc shape/outline.cc shape/profile.cc shape/profile_ops.cc
            shape/shape.cc shape/shape_maker.cc shape/shape_ops.cc shape/extrude.cc shape/shape_faces.cc shape/body.cc
            shape/body_curves.cc
            shape/body_finish.cc shape/openings.cc shape/openings_check.cc shape/roof.cc shape/path.cc
            shape/path_ops.cc shape/stations.cc shape/bends.cc shape/heights.cc shape/alignment_ops.cc
            shape/road_line.cc shape/corner_checks.cc shape/section.cc shape/sweep_ops.cc
            shape/sweep.cc shape/footprints.cc shape/face_cross.cc shape/revolve.cc shape/mirror.cc
            shape/body_columns.cc shape/wire.cc shape/placed_part.cc shape/join_parts.cc shape/realize.cc
            shape/drawn_faces.cc shape/tessellated_body.cc shape/body_kinds.cc shape/body_copies.cc
            shape/placed_mesh.cc shape/wire_tube.cc shape/wire_list.cc shape/surface_normals.cc shape/placed_faces.cc shape/body_search.cc shape/all_ops.cc)
target_link_libraries(ubertopo_shape PUBLIC ubertopo_proc ubertopo_topo ubertopo_curves ubertopo_csg)

# gen/: what makes one kind of thing for the ops of graphs, each in a target of its own and without coredcc (DEC-027).
# ubertopo_generators has the table with all ops of the product.
add_library(ubertopo_terrain STATIC gen/terrain/terrain.cc gen/terrain/ground_body.cc gen/terrain/follow.cc
            gen/terrain/terrain_ops.cc)
target_link_libraries(ubertopo_terrain PUBLIC ubertopo_shape ubertopo_curves ubertopo_proc)
add_library(ubertopo_road STATIC gen/road/lanes.cc gen/road/corridor.cc gen/road/fit_corridor.cc gen/road/road_ops.cc
            gen/road/fit/crossings.cc gen/road/fit/cuts.cc gen/road/fit/foot.cc gen/road/fit/lane_lines.cc
            gen/road/fit/near_itself.cc gen/road/fit/slope_fit.cc gen/road/fit/stations.cc
            gen/road/place/ground.cc gen/road/place/place_corridor.cc gen/road/place/place_ops.cc
            gen/road/place/placed_body.cc gen/road/place/road_net.cc)
target_link_libraries(ubertopo_road PUBLIC ubertopo_terrain ubertopo_shape ubertopo_curves ubertopo_proc)
add_library(ubertopo_generators STATIC gen/all_ops.cc)
target_link_libraries(ubertopo_generators PUBLIC ubertopo_shape ubertopo_terrain ubertopo_road)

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
            uv/pack/report.cc uv/api.cc)
target_link_libraries(ubertopo_uv PUBLIC ubertopo_topo solve detmath predicates)

# uv/debug/: the debug renders (§6): rasterizer, colour maps, views. Kept out of
# ubertopo_uv so the core doesn't carry them; uvlab and the tests link it.
add_library(ubertopo_uv_debug STATIC uv/debug/image.cc uv/debug/raster.cc uv/debug/colormap.cc uv/debug/views.cc)
target_link_libraries(ubertopo_uv_debug PUBLIC ubertopo_uv)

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
    dcc/proc/generated_wires.cc dcc/proc/generated_copies.cc dcc/proc/generators.cc dcc/proc/height_block.cc
    dcc/proc/height_commands.cc dcc/proc/kit.cc)
  target_link_libraries(ubertopo_dcc_proc PUBLIC ubertopo_proc ubertopo_shape ubertopo_generators ubertopo_dcc
                        coredcc_graph)
endif()

if (BUILD_TESTING)
  add_subdirectory(tests)
endif()
