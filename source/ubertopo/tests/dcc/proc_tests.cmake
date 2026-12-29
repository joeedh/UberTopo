# dcc/proc/: the tests of procedural graphs in documents (test_dcc_proc_*). ../CMakeLists.txt includes this file if
# UBERTOPO_COREDCC is on. Paths are relative to tests/. The label dcc is given there.

ut_test(dcc/test_dcc_proc.cc ubertopo_dcc_proc ubertopo_dcc)
ut_test(dcc/test_dcc_proc_pairs.cc ubertopo_dcc_proc ubertopo_dcc)
ut_test(dcc/test_dcc_proc_bridge.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_lists.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_enums.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_random.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
add_test(NAME test_dcc_proc_random_long COMMAND test_dcc_proc_random --long)
set_property(TEST test_dcc_proc_random_long APPEND PROPERTY LABELS long)
ut_test(dcc/test_dcc_proc_fence.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_runs.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generators.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# 4.6 s in RelWithDebInfo: both graphs are made in 12 orders
set_property(TEST test_dcc_proc_generators APPEND PROPERTY LABELS san_slow)
add_test(NAME test_dcc_proc_generators_large COMMAND test_dcc_proc_generators --large)
set_tests_properties(test_dcc_proc_generators_large PROPERTIES LABELS long)
ut_test(dcc/test_dcc_proc_switch.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_collections.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_facade.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_grids.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_placement.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_shapes.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_building.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_kit.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_documents.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_picking.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_wires.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_copies.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_copy_picks.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
add_test(NAME test_dcc_proc_generated_copy_picks_long COMMAND test_dcc_proc_generated_copy_picks --long)
set_property(TEST test_dcc_proc_generated_copy_picks_long APPEND PROPERTY LABELS long)
ut_test(dcc/test_dcc_proc_generated_sizes.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_faces.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_spaces.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_row_keys.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# its cases take 3.5 s in Release: every part of the fenced site is asked for its keys, over and over
set_property(TEST test_dcc_proc_generated_row_keys APPEND PROPERTY LABELS san_slow)
ut_test(dcc/test_dcc_proc_generated_tables.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_overlaps.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# about 4 s in Release: the fenced site is compared three times, and a crowd of boxes up to the limit
set_property(TEST test_dcc_proc_generated_overlaps APPEND PROPERTY LABELS san_slow)
ut_test(dcc/test_dcc_proc_generated_kept.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_generated_random.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# 1.9 s in RelWithDebInfo, the long run 91 s: each update is compared with a fresh document, which runs the whole
# building
set_property(TEST test_dcc_proc_generated_random APPEND PROPERTY LABELS san_slow)
add_test(NAME test_dcc_proc_generated_random_long COMMAND test_dcc_proc_generated_random --long)
set_property(TEST test_dcc_proc_generated_random_long APPEND PROPERTY LABELS long)
ut_test(dcc/test_dcc_proc_heights.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_lines.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_roads.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_barriers.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# 5.6 s in RelWithDebInfo: three graphs with joined bodies, each run several times
set_property(TEST test_dcc_proc_barriers APPEND PROPERTY LABELS san_slow)
ut_test(dcc/test_dcc_proc_generated_ground.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# 13 s in RelWithDebInfo
set_property(TEST test_dcc_proc_generated_ground APPEND PROPERTY LABELS san_slow)
ut_test(dcc/test_dcc_proc_rows.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_ground.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_joint.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_poses.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_stand.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# 3.8 s in RelWithDebInfo
set_property(TEST test_dcc_proc_stand APPEND PROPERTY LABELS san_slow)
ut_test(dcc/test_dcc_proc_site.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# 3.8 s in RelWithDebInfo
set_property(TEST test_dcc_proc_site APPEND PROPERTY LABELS san_slow)
ut_test(dcc/test_dcc_proc_failed_outputs.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
ut_test(dcc/test_dcc_proc_site_errors.cc ubertopo_dcc_proc ubertopo_shape ut_proc_ops ubertopo_dcc)
# 1.8 s in RelWithDebInfo: 80 updates of the whole site
set_property(TEST test_dcc_proc_site_errors APPEND PROPERTY LABELS san_slow)
add_test(NAME test_dcc_proc_stand_large COMMAND test_dcc_proc_stand --large)
set_property(TEST test_dcc_proc_stand_large APPEND PROPERTY LABELS long)
target_compile_definitions(test_dcc_proc_grids PRIVATE
                           UT_PROC_GRID_DIR="${CMAKE_CURRENT_BINARY_DIR}/test_dcc_proc_grids_files_$<CONFIG>")
foreach(name test_dcc_proc_fence test_dcc_proc_runs test_dcc_proc_generators test_dcc_proc_grids
             test_dcc_proc_facade test_dcc_proc_placement test_dcc_proc_building test_dcc_proc_barriers
             test_dcc_proc_kit test_dcc_proc_generated test_dcc_proc_generated_documents
             test_dcc_proc_generated_picking test_dcc_proc_generated_wires test_dcc_proc_generated_faces
             test_dcc_proc_generated_copies test_dcc_proc_generated_copy_picks test_dcc_proc_generated_sizes
             test_dcc_proc_generated_spaces test_dcc_proc_generated_row_keys test_dcc_proc_generated_tables
             test_dcc_proc_generated_overlaps
             test_dcc_proc_generated_kept test_dcc_proc_generated_random test_dcc_proc_heights test_dcc_proc_lines
             test_dcc_proc_ground test_dcc_proc_joint test_dcc_proc_poses test_dcc_proc_roads test_dcc_proc_rows
             test_dcc_proc_stand test_dcc_proc_site test_dcc_proc_failed_outputs test_dcc_proc_site_errors
             test_dcc_proc_generated_ground)
  target_compile_definitions(${name} PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
endforeach()
