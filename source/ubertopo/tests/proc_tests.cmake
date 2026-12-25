# proc/: the tests of procedural graphs without coredcc (test_proc_*). CMakeLists.txt includes this file after it has
# defined ut_test(). Paths are relative to tests/. The label san_slow is given in CMakeLists.txt.
# dcc/proc_tests.cmake has the tests with coredcc.

# proc/: the IR of procedural graphs and its text (plan 2026-12-23-bridge-spike)
ut_test(test_proc_ops.cc ubertopo_proc)
ut_test(test_proc_text.cc ubertopo_proc)
ut_test(test_proc_check.cc ubertopo_proc)
ut_test(test_proc_hostile.cc ubertopo_proc)
ut_test(test_proc_eval.cc ubertopo_proc)
ut_test(test_proc_script.cc ubertopo_proc)
ut_test(test_proc_lists.cc ubertopo_proc)
ut_test(test_proc_switch.cc ubertopo_proc)
# proc/nodes: collections, columns and their ops
ut_test(test_proc_columns.cc ubertopo_proc)
ut_test(test_proc_collections.cc ubertopo_proc)
ut_test(test_proc_coll_types.cc ubertopo_proc)
ut_test(test_proc_parts.cc ubertopo_proc)
ut_test(test_proc_frames.cc ubertopo_proc)
ut_test(test_proc_prototypes.cc ubertopo_proc)
ut_test(test_proc_proto_forms.cc ubertopo_proc)
ut_test(test_proc_placements.cc ubertopo_proc)
ut_test(test_proc_mate.cc ubertopo_proc)
ut_test(test_proc_turn.cc ubertopo_proc)
ut_test(test_proc_assembly.cc ubertopo_proc)
# proc/nodes: the ops that plan 2026-12-24-simple-building adds
ut_test(test_proc_column_choice.cc ubertopo_proc)
ut_test(test_proc_layout.cc ubertopo_proc)
target_compile_definitions(test_proc_layout PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# the proof graph of plan 2026-12-23-evaluator-core, without coredcc
ut_test(test_proc_facade.cc ubertopo_proc)
target_compile_definitions(test_proc_facade PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
ut_test(test_proc_grids.cc ubertopo_proc)
target_compile_definitions(test_proc_grids PRIVATE
                           UT_PROC_GRID_DIR="${CMAKE_CURRENT_BINARY_DIR}/test_proc_grids_files_$<CONFIG>")
ut_test(test_proc_random.cc ubertopo_proc)
add_test(NAME test_proc_random_long COMMAND test_proc_random --long)
set_tests_properties(test_proc_random_long PROPERTIES LABELS long)
# The spike's geometry ops: under tests/, as plan 5 writes the real ones. No coredcc.
add_library(ut_proc_ops STATIC support/proc/types.cc support/proc/body.cc support/proc/body_ops.cc
            support/proc/placement_ops.cc support/proc/points_ops.cc)
target_link_libraries(ut_proc_ops PUBLIC ubertopo_proc ubertopo_ops)
target_include_directories(ut_proc_ops PUBLIC ${PROJECT_SOURCE_DIR}/source)
ut_test(test_proc_body.cc ut_proc_ops ubertopo_proc)
ut_test(test_proc_run.cc ut_proc_ops ubertopo_proc)
target_compile_definitions(test_proc_run PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc"
                           UT_PROC_GRID_DIR="${CMAKE_CURRENT_BINARY_DIR}/test_proc_run_files_$<CONFIG>")
ut_test(test_proc_cache.cc ut_proc_ops ubertopo_proc)
target_compile_definitions(test_proc_cache PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# the proof graph of plan 2026-12-24-placement-record, without coredcc
ut_test(test_proc_placement_proof.cc ut_proc_ops ubertopo_proc)
target_compile_definitions(test_proc_placement_proof PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# Four runs at once. It has to run under gcc-tsan, so it may not get the label long or san_slow.
ut_test(test_proc_threads.cc ut_proc_ops ubertopo_proc)
target_compile_definitions(test_proc_threads PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# shape/: outlines (plan 2026-12-24-simple-building)
ut_test(test_shape_profile.cc ubertopo_shape ubertopo_proc)
target_compile_definitions(test_shape_profile PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
ut_test(test_shape_extrude.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_faces.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_openings.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_openings_random.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_roof.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_roof_random.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_path.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_path_random.cc ubertopo_shape ubertopo_proc)
ut_test(test_shape_body.cc ubertopo_shape ubertopo_proc)
target_compile_definitions(test_shape_body PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# the proof graphs of plan 2026-12-24-simple-building, without coredcc
ut_test(test_proc_building_proof.cc ubertopo_csg ubertopo_shape ubertopo_proc)
target_compile_definitions(test_proc_building_proof PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# texts that every later version has to read (PD-017)
ut_test(test_proc_kept_texts.cc ubertopo_shape ubertopo_proc)
target_compile_definitions(test_proc_kept_texts PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
