# Tests on a shared library (UT_TESTS_SHARED, plan 2026-12-16-tests-on-a-shared-library).
# The DLL, ubertopo_tests_shared, is made from the objects of these targets (the
# static libraries stay as they are); a test links the DLL alone and takes its
# libraries' compile settings through $<COMPILE_ONLY:...>. Interface libraries have
# no objects: they only give usage requirements.
set(UT_SHARED_MEMBERS
  ubertopo_curves ubertopo_spatial ubertopo_topo ubertopo_ops ubertopo_csg ubertopo_uv ubertopo_uv_debug
  ubertopo_proc ut_proc_ops
  ut_uv_cases ut_uv_eval ut_uvlab_lib ut_shared_probe
  platform util math attr predicates detmath solve)
set(UT_SHARED_INTERFACES ubertopo_geom ubertopo_ident)
set_property(GLOBAL PROPERTY UT_SHARED_TESTS "")
if (UT_TESTS_SHARED)
  # llvm-readobj and llvm-nm ship with the Visual Studio LLVM component; dumpbin
  # (next to link.exe) is the fallback for the import check.
  get_filename_component(_ut_cxx_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  get_filename_component(_ut_link_dir "${CMAKE_LINKER}" DIRECTORY)
  find_program(UT_LLVM_NM llvm-nm HINTS "${_ut_cxx_dir}")
  find_program(UT_LLVM_READOBJ llvm-readobj HINTS "${_ut_cxx_dir}")
  find_program(UT_DUMPBIN dumpbin HINTS "${_ut_link_dir}")
  if (UT_LLVM_READOBJ)
    set(UT_COFF_DUMP ${UT_LLVM_READOBJ})
  elseif (UT_DUMPBIN)
    set(UT_COFF_DUMP ${UT_DUMPBIN})
  else()
    message(WARNING "UT_TESTS_SHARED: no llvm-readobj or dumpbin, so the post-build import check is off")
  endif()
endif()

# ut_test(<file.cc> [libs...]): one executable per test file, registered with ctest.
#
# With UT_TESTS_SHARED the executable links the DLL in place of the libraries. The
# dcc/ tests stay static, with all their libraries: they link coredcc's static
# libraries, which link litestl, so on the DLL they would have litestl twice.
function(ut_test file)
  get_filename_component(name ${file} NAME_WE)
  add_executable(${name} ${file})
  # On Windows a failed CRT assert or abort() opens a modal dialog and the test hangs until
  # someone clicks it (docs/debugging.md); litestl's no_dialogs.cc sends them to stderr.
  # It is a source of the executable, not of a library, so it always runs.
  if (WIN32)
    target_sources(${name} PRIVATE ${PROJECT_SOURCE_DIR}/source/litestl/tests/no_dialogs.cc)
  endif()
  if (UT_TESTS_SHARED AND NOT "ubertopo_dcc" IN_LIST ARGN)
    foreach(lib IN LISTS ARGN)
      if (NOT lib IN_LIST UT_SHARED_MEMBERS AND NOT lib IN_LIST UT_SHARED_INTERFACES)
        message(FATAL_ERROR "ut_test(${file}): ${lib} isn't in the shared test library; add it to "
                            "UT_SHARED_MEMBERS or make this test static")
      endif()
      target_link_libraries(${name} PRIVATE $<COMPILE_ONLY:${lib}>)
    endforeach()
    # platform (an OBJECT library) is in the DLL; the test needs only its headers.
    target_link_libraries(${name} PRIVATE $<COMPILE_ONLY:platform> ubertopo_tests_shared)
    set_property(GLOBAL APPEND PROPERTY UT_SHARED_TESTS ${name})
    if (UT_COFF_DUMP)
      # A test that calls litestl's allocator must import it from the DLL (one
      # allocator and leak tracker per process), not carry its own.
      add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -DDUMP=${UT_COFF_DUMP} -DNM=${UT_LLVM_NM}
                "-DOBJS=$<JOIN:$<TARGET_OBJECTS:${name}>,*>" -DEXE=$<TARGET_FILE:${name}>
                -DDLL=$<TARGET_FILE_NAME:ubertopo_tests_shared> -P ${CMAKE_CURRENT_SOURCE_DIR}/check_shared_imports.cmake
        VERBATIM)
    endif()
  else()
    # platform is a litestl OBJECT library: its objects must be linked into the
    # executable itself (static archives listed before util can't supply them).
    target_link_libraries(${name} PRIVATE ${ARGN} platform)
  endif()
  # "source/" is the include root: #include "litestl/..." and "ubertopo/..."
  target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/source)
  add_test(NAME ${name} COMMAND ${name})
  # litestl's suppressions for intentional process-lifetime allocations (its
  # per-thread tracker list); litestl's own tracker remains the leak check.
  set_tests_properties(${name} PROPERTIES ENVIRONMENT
    "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/source/litestl/tests/lsan.supp")
endfunction()

ut_test(test_smoke_litestl.cc predicates math util platform)
ut_test(test_smoke_attr.cc attr util math platform)
ut_test(test_smoke_pools.cc attr util math platform)
ut_test(test_geom_predicates.cc ubertopo_geom)
ut_test(test_segment_tri.cc ubertopo_geom)
ut_test(test_tri_distance.cc ubertopo_geom)
add_test(NAME test_tri_distance_long COMMAND test_tri_distance --long)
ut_test(test_tri_meet.cc ubertopo_geom)
ut_test(test_ident.cc ubertopo_ident)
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
# the proof graph of plan 2026-12-23-evaluator-core, without coredcc
ut_test(test_proc_facade.cc ubertopo_proc)
target_compile_definitions(test_proc_facade PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
ut_test(test_proc_grids.cc ubertopo_proc)
target_compile_definitions(test_proc_grids PRIVATE UT_PROC_GRID_DIR="${CMAKE_CURRENT_BINARY_DIR}/test_proc_grids_files_$<CONFIG>")
ut_test(test_proc_random.cc ubertopo_proc)
add_test(NAME test_proc_random_long COMMAND test_proc_random --long)
# The spike's geometry ops: under tests/, as plan 5 writes the real ones. No coredcc.
add_library(ut_proc_ops STATIC support/proc/types.cc support/proc/body.cc support/proc/body_ops.cc
            support/proc/points_ops.cc)
target_link_libraries(ut_proc_ops PUBLIC ubertopo_proc ubertopo_ops)
target_include_directories(ut_proc_ops PUBLIC ${PROJECT_SOURCE_DIR}/source)
ut_test(test_proc_body.cc ut_proc_ops ubertopo_proc)
ut_test(test_proc_run.cc ut_proc_ops ubertopo_proc)
target_compile_definitions(test_proc_run PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc"
                           UT_PROC_GRID_DIR="${CMAKE_CURRENT_BINARY_DIR}/test_proc_run_files_$<CONFIG>")
ut_test(test_proc_cache.cc ut_proc_ops ubertopo_proc)
target_compile_definitions(test_proc_cache PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# Four runs at once. It has to run under gcc-tsan, so it may not get the label long or san_slow.
ut_test(test_proc_threads.cc ut_proc_ops ubertopo_proc)
target_compile_definitions(test_proc_threads PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
# The sentinel for the shared test library (UT_TESTS_SHARED): library-side probes
# and a test that fails when its own copy of a header static isn't the library's.
# It holds in a static build too.
add_library(ut_shared_probe STATIC support/shared_probe.cc)
target_link_libraries(ut_shared_probe PUBLIC ubertopo_topo)
target_include_directories(ut_shared_probe PUBLIC ${PROJECT_SOURCE_DIR}/source ${CMAKE_CURRENT_SOURCE_DIR})
ut_test(test_shared_sentinel.cc ut_shared_probe)

# Compile-fail tests (litestl's pattern): each snippet must be rejected with
# the expected diagnostic; the control snippets must compile.
if (NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  set(UT_CF_FLAGS -std=c++20 -fsyntax-only -I${PROJECT_SOURCE_DIR}/source
    -I${PROJECT_SOURCE_DIR}/source/litestl -I${PROJECT_SOURCE_DIR}/source/litestl/..)
  function(ut_compile_ok name)
    add_test(NAME compile_ok_${name}
      COMMAND ${CMAKE_CXX_COMPILER} ${UT_CF_FLAGS} ${CMAKE_CURRENT_SOURCE_DIR}/compile_fail/${name}.cc)
  endfunction()
  function(ut_compile_fail name regex)
    add_test(NAME compile_fail_${name}
      COMMAND ${CMAKE_CXX_COMPILER} ${UT_CF_FLAGS} ${CMAKE_CURRENT_SOURCE_DIR}/compile_fail/${name}.cc)
    set_tests_properties(compile_fail_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
  endfunction()
  ut_compile_ok(ident_control)
  ut_compile_ok(remap_control)
  ut_compile_fail(remap_uncovered "a column has no RemapRule")
  ut_compile_fail(ref_cross_kind "no matching function|could not convert|cannot convert|no viable conversion")
  ut_compile_fail(ref_implicit_index "conversion from|no viable conversion|cannot convert|copy-initialization")
endif()
ut_test(test_topo_domain.cc ubertopo_topo)
ut_test(test_topo_builder.cc ubertopo_topo)
ut_test(test_ops_arrays.cc ubertopo_ops)
ut_test(test_ops_primitives.cc ubertopo_ops)
ut_test(test_ops_extrude.cc ubertopo_ops)
ut_test(test_ops_hole.cc ubertopo_ops)
ut_test(test_topo_radial.cc ubertopo_topo)
ut_test(test_topo_validate.cc ubertopo_topo)
ut_test(test_region_precheck.cc ubertopo_topo)
ut_test(test_geom_cdt.cc ubertopo_geom)
ut_test(test_topo_regions.cc ubertopo_topo)
ut_test(test_region_nesting.cc ubertopo_topo)
ut_test(test_topo_freeze.cc ubertopo_topo)
ut_test(test_topo_legacy.cc ubertopo_topo)
ut_test(test_geom_store.cc ubertopo_topo)
ut_test(test_edit_curves.cc ubertopo_topo)
ut_test(test_edit_txn_ids.cc ubertopo_topo)
ut_test(test_edit_add_column.cc ubertopo_topo)
ut_test(test_edit_columns.cc ubertopo_topo)
ut_test(test_edit_attr_bulk.cc ubertopo_topo)
ut_test(test_occupancy.cc ubertopo_topo)
ut_test(test_occupancy_edit.cc ubertopo_topo)
ut_test(test_occupancy_random.cc ubertopo_topo)
ut_test(test_edit_find_id.cc ubertopo_topo)
ut_test(test_face_skeleton.cc ubertopo_topo)
ut_test(test_face_tess.cc ubertopo_topo)
ut_test(test_side_winding.cc ubertopo_topo)
ut_test(test_containers.cc ubertopo_topo)
ut_test(test_bvh.cc ubertopo_topo)
ut_test(test_locate.cc ubertopo_topo)
ut_test(test_near.cc ubertopo_topo)
ut_test(test_near_pairs.cc ubertopo_spatial)
ut_test(test_clearance.cc ubertopo_topo)
ut_test(test_thickness.cc ubertopo_topo)
add_test(NAME test_clearance_long COMMAND test_clearance --long)
ut_test(test_spans.cc ubertopo_topo)
ut_test(test_merge_spans.cc ubertopo_topo)
ut_test(test_batch.cc ubertopo_topo)
ut_test(test_treelets.cc ubertopo_topo)
ut_test(test_bvh_update.cc ubertopo_topo)
ut_test(test_edit_bvh.cc ubertopo_topo)
ut_test(test_tess_cache.cc ubertopo_topo)
ut_test(test_tess_cache_small.cc ubertopo_topo)
ut_test(test_tess_cache_road.cc ubertopo_topo)
ut_test(test_tess_refresh.cc ubertopo_topo)
ut_test(test_topo_determinism.cc ubertopo_topo)
ut_test(test_edit_primitives.cc ubertopo_topo)
ut_test(test_edit_primitives_b.cc ubertopo_topo)
ut_test(test_edit_set_positions.cc ubertopo_topo)
ut_test(test_edit_region_hints.cc ubertopo_topo)
ut_test(test_csg_exact.cc ubertopo_csg)
ut_test(test_csg_arrangement.cc ubertopo_csg)
ut_test(test_csg_label.cc ubertopo_csg)
ut_test(test_csg_select.cc ubertopo_csg)
ut_test(test_csg_legal.cc ubertopo_csg)
ut_test(test_csg_output.cc ubertopo_csg)
ut_test(test_csg_tree.cc ubertopo_csg)
ut_test(test_csg_attributes.cc ubertopo_csg)
ut_test(test_csg_occupancy.cc ubertopo_csg)
ut_test(test_csg_names.cc ubertopo_csg)
ut_test(test_csg_names_oracle.cc ubertopo_csg)
ut_test(test_csg_repair.cc ubertopo_csg)
ut_test(test_csg_repair_parts.cc ubertopo_csg)
ut_test(test_edit_connect.cc ubertopo_topo)
ut_test(test_edit_connect_geom.cc ubertopo_topo)
ut_test(test_edit_connect_loops.cc ubertopo_topo)
ut_test(test_edit_connect_random.cc ubertopo_topo)
ut_test(test_face_grid.cc ubertopo_topo)
ut_test(test_validate_local.cc ubertopo_topo)
ut_test(test_curves_poly.cc ubertopo_curves)
ut_test(test_curves_cesaro.cc ubertopo_curves)
ut_test(test_curves_approx.cc ubertopo_curves)
ut_test(test_curves_kinds.cc ubertopo_curves)
ut_test(test_curves_pcurve.cc ubertopo_curves)
ut_test(test_curves_road.cc ubertopo_curves)
ut_test(test_curves_heightfield.cc ubertopo_curves)
ut_test(test_curves_drape.cc ubertopo_curves)
ut_test(test_curves_daylight.cc ubertopo_curves)
ut_test(test_curves_slope.cc ubertopo_curves)
ut_test(test_validate_surfaces.cc ubertopo_topo)
ut_test(test_validate_heightfield.cc ubertopo_topo)
ut_test(test_face_interior.cc ubertopo_topo)
ut_test(test_daylit_road.cc ubertopo_topo)
# a static check: pcurves are read as geometry only through coedge_pcurve
add_test(NAME check_pcurve_readers
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}/source/ubertopo -P ${CMAKE_CURRENT_SOURCE_DIR}/check_pcurve_readers.cmake)
# a static check (DEC-027): only dcc/ and tests/dcc/ include coredcc
add_test(NAME check_coredcc_includes
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}/source/ubertopo -P ${CMAKE_CURRENT_SOURCE_DIR}/check_coredcc_includes.cmake)
ut_test(test_edit_surfaces.cc ubertopo_topo)
ut_test(test_road_terrain.cc ubertopo_topo)
ut_test(test_edit_random.cc ubertopo_topo)
ut_test(test_uv_layout.cc ubertopo_uv)
ut_test(test_uv_layout_edit.cc ubertopo_uv)
ut_test(test_uv_csg.cc ubertopo_uv ubertopo_csg)
ut_test(test_uv_chart_set.cc ubertopo_uv)
ut_test(test_uv_chart_islands.cc ubertopo_uv)
ut_test(test_uv_metrics_tri.cc ubertopo_uv)
ut_test(test_uv_metrics.cc ubertopo_uv)
ut_test(test_uv_metrics_probe.cc ubertopo_uv)
ut_test(test_uv_overlap.cc ubertopo_uv)
ut_test(test_uv_debug_raster.cc ubertopo_uv_debug)
ut_test(test_uv_debug_views.cc ubertopo_uv_debug)
# the pathological UV cases (plan 2026-12-02-uv-generation §7, W5): the
# generators, and the suite that builds every case; the heavy points run
# under the long label
add_library(ut_uv_cases STATIC gen/uv_cases/registry.cc gen/uv_cases/shapes.cc gen/uv_cases/cases_gn.cc
            gen/uv_cases/cases_t.cc gen/uv_cases/cases_f.cc gen/uv_cases/cases_sd.cc gen/uv_cases/cases_pc.cc
            gen/uv_cases/cases_kz.cc gen/uv_cases/expect.cc gen/uv_cases/expect_gn.cc gen/uv_cases/expect_t.cc
            gen/uv_cases/expect_f.cc gen/uv_cases/expect_sd.cc gen/uv_cases/expect_pc.cc gen/uv_cases/expect_kz.cc)
target_link_libraries(ut_uv_cases PUBLIC ubertopo_uv detmath)
target_include_directories(ut_uv_cases PUBLIC ${PROJECT_SOURCE_DIR}/source ${CMAKE_CURRENT_SOURCE_DIR})
ut_test(test_uv_cases.cc ut_uv_cases)
add_test(NAME test_uv_cases_long COMMAND test_uv_cases --long)
# W10a: the overlay and flips, frames and classes, the expectation evaluator
ut_test(test_tess_overlay.cc ut_uv_cases)
add_test(NAME test_tess_overlay_long COMMAND test_tess_overlay --long)
ut_test(test_uv_classes.cc ut_uv_cases)
# The expectation evaluator (W10a): test support for the method families' tests and uvlab.
add_library(ut_uv_eval STATIC support/uv_expect_eval.cc)
target_link_libraries(ut_uv_eval PUBLIC ut_uv_cases)
ut_test(test_uv_expect_eval.cc ut_uv_eval)
# The UV gate (plan 2026-12-16-ci-gate-tests): a few seconds of every method on small cases.
# Its failure stops the long UV tests ("the gates" below).
ut_test(test_uv_gate.cc ut_uv_eval)
# W10b: LSCM and Tutte against the table, and the pin rules
ut_test(test_uv_expect_lscm.cc ut_uv_eval)
add_test(NAME test_uv_expect_lscm_long COMMAND test_uv_expect_lscm --long)
ut_test(test_uv_expect_tutte.cc ut_uv_eval)
ut_test(test_uv_pins.cc ut_uv_eval)
add_test(NAME test_uv_expect_tutte_long COMMAND test_uv_expect_tutte --long)
# W11: ABF++ against the table
ut_test(test_uv_expect_abf.cc ut_uv_eval)
ut_test(test_uv_abf.cc ut_uv_eval)
add_test(NAME test_uv_expect_abf_long COMMAND test_uv_expect_abf --long)
ut_test(test_uv_expect.cc ut_uvlab_lib)
# W12: ARAP and Tutte+SD against the table, the flip guard and the nonlinear kinds
ut_test(test_uv_expect_arap.cc ut_uv_eval)
add_test(NAME test_uv_expect_arap_long COMMAND test_uv_expect_arap --long)
ut_test(test_uv_expect_tutte_sd.cc ut_uv_eval)
add_test(NAME test_uv_expect_tutte_sd_long COMMAND test_uv_expect_tutte_sd --long)
ut_test(test_uv_flip_guard.cc ut_uv_eval)
# W9b step 6: the UV stages' linear solver, its scalar mode and the Ldlt oracle
ut_test(test_uv_linear.cc ut_uv_eval)
# W13: the fallback chain and the report, on small meshes; the sweep records the step each case ends on
ut_test(test_uv_fallback.cc ut_uv_cases)
ut_test(test_uv_cuts.cc ut_uv_cases)
ut_test(test_uv_expect_unwrap.cc ut_uv_eval)
ut_test(test_uv_auto.cc ut_uv_cases)
ut_test(test_uv_expect_auto.cc ut_uv_eval)
# W16: packing, on small inputs
ut_test(test_uv_pack.cc ut_uv_cases)
ut_test(test_uv_expect_pack.cc ut_uv_eval)
add_test(NAME test_uv_expect_pack_long COMMAND test_uv_expect_pack --long)
add_test(NAME test_uv_fallback_sweep COMMAND test_uv_fallback --sweep)
# W17: the unwrap API, both write paths, and C6 (the second unwrap after an edit)
ut_test(test_uv_api.cc ut_uv_eval)
add_test(NAME test_uv_api_long COMMAND test_uv_api --all)
ut_test(test_uv_expect_edit.cc ut_uv_eval)
# W18: probes and determinism, measure only (no difference fails a test)
ut_test(test_uv_probes.cc ut_uv_eval)
# test_uv_probes --all (every default case; measure only, so it can't fail on a
# difference) is a manual run, not a ctest (W20, P5)
ut_test(test_uv_determinism.cc ut_uv_eval)
target_compile_definitions(test_uv_determinism PRIVATE UT_UV_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/uv")
add_test(NAME test_uv_determinism_long COMMAND test_uv_determinism --all)
# uvlab (§6.4, W6): the UV runner, a tool for people rather than a ctest. Its
# code is a library so that tests can run it; ut_uvlab is the command line.
add_library(ut_uvlab_lib STATIC uvlab/lab.cc uvlab/run.cc uvlab/report_json.cc uvlab/html.cc uvlab/blender.cc
            uvlab/pipeline.cc)
target_link_libraries(ut_uvlab_lib PUBLIC ut_uv_cases ut_uv_eval ubertopo_uv_debug)
target_include_directories(ut_uvlab_lib PUBLIC ${PROJECT_SOURCE_DIR}/source ${CMAKE_CURRENT_SOURCE_DIR})
# Blender's stored results for the generated cases (W7; tools/uv/blender_compare.mjs)
target_compile_definitions(ut_uvlab_lib PUBLIC UT_UV_BLENDER_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/uv/blender")
add_executable(ut_uvlab uvlab/main.cc)
target_link_libraries(ut_uvlab PRIVATE ut_uvlab_lib platform)
ut_test(test_uvlab_methods.cc ut_uv_cases)
ut_test(test_uvlab_output.cc ut_uvlab_lib)
# W7: the Blender import, the stored results (tests/data/uv/blender) and no
# data; Blender itself isn't needed
ut_test(test_uvlab_blender.cc ut_uvlab_lib)
ut_test(test_uv_json.cc util)
# The owner's converted .blend meshes are local only (OI-UV-1): the test reads
# UBERTOPO_BLEND_DIR and is skipped (exit 77) when it is unset.
ut_test(test_blend_mesh.cc ubertopo_uv)
set_tests_properties(test_blend_mesh PROPERTIES SKIP_RETURN_CODE 77)
# Compile checks built with the real flags, so they run under every compiler
# (the -fsyntax-only ones above are skipped for clang-cl and MSVC): each snippet
# is an object library left out of the default build, and its test builds it.
# The tests run a build in this tree, so they run alone.
function(ut_build_check name regex)
  add_library(cf_${name} OBJECT EXCLUDE_FROM_ALL compile_fail/${name}.cc)
  target_link_libraries(cf_${name} PRIVATE ${ARGN})
  target_include_directories(cf_${name} PRIVATE ${PROJECT_SOURCE_DIR}/source)
  add_test(NAME compile_${name} COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target cf_${name})
  set_tests_properties(compile_${name} PROPERTIES RUN_SERIAL TRUE)
  if (NOT regex STREQUAL "")
    set_tests_properties(compile_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
  endif()
endfunction()
ut_build_check(uv_role_control "" ubertopo_uv)
ut_build_check(uv_role_domain "this role lives on another domain" ubertopo_uv)
set_tests_properties(test_edit_random PROPERTIES LABELS long)
set_tests_properties(test_topo_determinism PROPERTIES LABELS long)
set_tests_properties(test_road_terrain PROPERTIES LABELS long)
set_tests_properties(test_tess_cache_road PROPERTIES LABELS long)
set_tests_properties(test_uv_cases_long PROPERTIES LABELS long)
set_tests_properties(test_tri_distance_long PROPERTIES LABELS long)
set_tests_properties(test_proc_random_long PROPERTIES LABELS long)
set_tests_properties(test_clearance_long PROPERTIES LABELS long)
set_tests_properties(test_uv_expect_lscm_long PROPERTIES LABELS long)
set_tests_properties(test_uv_expect_tutte_long PROPERTIES LABELS long)
set_tests_properties(test_uv_expect_abf_long PROPERTIES LABELS long)
set_tests_properties(test_uv_expect_arap_long PROPERTIES LABELS long)
set_tests_properties(test_uv_expect_tutte_sd_long PROPERTIES LABELS long TIMEOUT 1500) # 146-166 s in Release with the supernodal LDLT (2026-12-06); Debug is 3.5-6x
set_tests_properties(test_tess_overlay_long PROPERTIES LABELS long)
set_tests_properties(test_uv_fallback_sweep PROPERTIES LABELS long TIMEOUT 3600)
set_tests_properties(test_uv_expect_pack_long PROPERTIES LABELS long TIMEOUT 1800)
set_tests_properties(test_uv_api_long PROPERTIES LABELS long TIMEOUT 3600)
set_tests_properties(test_uv_determinism_long PROPERTIES LABELS long TIMEOUT 3600)
# About 1350 s unloaded in Debug (every phase 3.5-6x Release), so ctest's
# default 1500 s fails it under any load (docs/debugging.md)
set_tests_properties(test_daylit_road PROPERTIES LABELS long TIMEOUT 3600)

# The gates (plan 2026-12-16-ci-gate-tests): a cheap test whose failure makes ctest report the slow
# tests it guards "Not Run" instead of running them. They save time only on a broken tree.
# - uv_gate: test_uv_gate guards every long UV test (a name test_uv* or test_tess_overlay* with the
#   long label, so the fast UV tests still run and show which method broke).
# - daylit_gate: test_daylit_road --quick (the plan alone, about a second) guards the tests that
#   build the daylit road.
# Both gates carry the long label, like the tests they guard: the presets that exclude long (the
# sanitizers, clang-cl-dbg) skip the gates too, which would otherwise cost 1-2 minutes there and
# guard nothing (CI run 49868785591).
set_tests_properties(test_uv_gate PROPERTIES FIXTURES_SETUP uv_gate LABELS long)
add_test(NAME test_daylit_road_quick COMMAND test_daylit_road --quick)
set_tests_properties(test_daylit_road_quick PROPERTIES FIXTURES_SETUP daylit_gate LABELS long TIMEOUT 600
  ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/source/litestl/tests/lsan.supp")
set_tests_properties(test_daylit_road test_tess_cache_road PROPERTIES FIXTURES_REQUIRED daylit_gate)
# The CI test budget (plans/2026-12-20-ci-test-budget.md, docs/building.md "Test tiers"): push CI
# gives each job 4 minutes of ctest time. "long" tests run only in the scheduled ci-full workflow.
# "san_slow" tests are cheap in Release but too slow under a sanitizer for that budget, so the
# sanitized push presets skip them and ci-full runs them. Chosen from CI runs 50575856655 and
# 50390311451 (each one's slower time; 33-846 s each under a sanitizer). litestl's test_solve_*
# are skipped by name in the sanitized push presets (their add_test is in litestl's directory).
# APPEND, so a label never replaces "long". COST makes a fresh tree start them first.
set(ut_san_slow
  test_csg_repair test_uv_metrics_probe test_uv_expect_pack test_edit_bvh test_csg_attributes
  test_csg_names_oracle test_uv_cases test_uv_expect_arap test_containers test_uv_expect_tutte_sd
  test_csg_repair_parts test_uv_expect_tutte test_validate_heightfield test_uv_expect_abf
  test_edit_connect_random test_csg_names test_face_interior test_uv_expect_lscm test_curves_daylight
  test_uv_linear test_csg_output test_csg_tree test_uv_api test_edit_curves test_edit_region_hints
  test_tess_overlay test_uv_probes test_bvh test_csg_arrangement test_segment_tri test_geom_cdt
  test_uvlab_output test_face_skeleton test_tess_refresh test_edit_surfaces test_tess_cache
  # CI run 50666846374: 235-282 s and 118-217 s under gcc-tsan and gcc-ubsan
  test_occupancy_random test_csg_occupancy
  # CI run 50675050296: 107 s and 86 s under gcc-asan, on a slow runner
  test_treelets test_curves_heightfield
  # CI run 51467535719: 41-57 s under gcc-asan and gcc-ubsan
  test_proc_random test_proc_run test_proc_hostile
  # 2.9 s in RelWithDebInfo, where test_proc_run takes 2.1 s; not yet measured under a sanitizer
  test_proc_cache)
set_property(TEST ${ut_san_slow} APPEND PROPERTY LABELS san_slow)
set_tests_properties(${ut_san_slow} PROPERTIES COST 100)
# This loop must stay after the last label assignment above (long or san_slow): it reads the labels.
get_directory_property(ut_all_tests TESTS)
foreach(t IN LISTS ut_all_tests)
  if (t MATCHES "^test_(uv|tess_overlay)" AND NOT t STREQUAL "test_uv_gate")
    get_test_property(${t} LABELS t_labels)
    if ("long" IN_LIST t_labels)
      set_property(TEST ${t} APPEND PROPERTY FIXTURES_REQUIRED uv_gate)
    endif()
  endif()
endforeach()

# The shared test library (UT_TESTS_SHARED).
if (UT_TESTS_SHARED)
  set(_ut_objs)
  foreach(m IN LISTS UT_SHARED_MEMBERS)
    list(APPEND _ut_objs $<TARGET_OBJECTS:${m}>)
  endforeach()
  # EXCLUDE_FROM_ALL: built because the tests need it. Every symbol of these
  # objects is exported (no annotations in the sources); it exports only the
  # DLL's own objects, which is why they come from $<TARGET_OBJECTS:...> and not
  # from linking the static libraries. The DLL sits beside the tests so they find it.
  add_library(ubertopo_tests_shared SHARED EXCLUDE_FROM_ALL ${_ut_objs})
  set_target_properties(ubertopo_tests_shared PROPERTIES
    LINKER_LANGUAGE CXX
    WINDOWS_EXPORT_ALL_SYMBOLS ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

  # The link check, at configure time: no test may have a member static library
  # on its link line, directly or through an interface library (two allocators,
  # two leak trackers and two of every registry otherwise). It follows
  # INTERFACE_LINK_LIBRARIES, and skips what $<COMPILE_ONLY:...> wraps.
  get_property(_ut_shared_tests GLOBAL PROPERTY UT_SHARED_TESTS)
  foreach(t IN LISTS _ut_shared_tests)
    set(_todo ${t})
    set(_seen)
    while (_todo)
      list(POP_FRONT _todo cur)
      if (cur IN_LIST _seen)
        continue()
      endif()
      list(APPEND _seen ${cur})
      if (cur STREQUAL t)
        get_target_property(_items ${cur} LINK_LIBRARIES)
      else()
        get_target_property(_items ${cur} INTERFACE_LINK_LIBRARIES)
      endif()
      if (NOT _items)
        continue()
      endif()
      string(REGEX REPLACE "\\$<COMPILE_ONLY:[^>]*>" "" _items "${_items}")
      string(REGEX REPLACE "[\\$<>:,]" ";" _items "${_items}")
      foreach(item IN LISTS _items)
        if (TARGET ${item})
          list(APPEND _todo ${item})
        endif()
      endforeach()
    endwhile()
    foreach(m IN LISTS UT_SHARED_MEMBERS UT_SHARED_INTERFACES)
      if (m IN_LIST _seen)
        message(SEND_ERROR "${t} links ${m} besides ubertopo_tests_shared: it would have its own copy of the library")
      endif()
    endforeach()
  endforeach()

  # The symbol scan: data defined in both a test's objects and the DLL's
  # (tools/scan_shared_symbols.mjs). The manifest lists the objects. There is one
  # per config, because the object paths differ by config under a multi-config
  # generator (Ninja Multi-Config, as forgedcc uses); the test reads the one for
  # the config ctest runs (ctest -C).
  set(_ut_dll_objs)
  foreach(m IN LISTS UT_SHARED_MEMBERS)
    list(APPEND _ut_dll_objs "$<JOIN:$<TARGET_OBJECTS:${m}>,\"$<COMMA>\">")
  endforeach()
  list(JOIN _ut_dll_objs "\"$<COMMA>\"" _ut_dll_json)
  set(_ut_tests_json)
  foreach(t IN LISTS _ut_shared_tests)
    list(APPEND _ut_tests_json "\"${t}\":[\"$<JOIN:$<TARGET_OBJECTS:${t}>,\"$<COMMA>\">\"]")
  endforeach()
  list(JOIN _ut_tests_json "," _ut_tests_json)
  file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ut_shared_manifest_$<CONFIG>.json
       CONTENT "{\"dll\":[\"${_ut_dll_json}\"],\"tests\":{${_ut_tests_json}}}\n")
  find_program(UT_NODE node)
  if (UT_NODE AND UT_LLVM_NM)
    add_test(NAME check_shared_symbols
      COMMAND ${UT_NODE} ${PROJECT_SOURCE_DIR}/tools/scan_shared_symbols.mjs
              ${CMAKE_CURRENT_BINARY_DIR}/ut_shared_manifest_$<CONFIG>.json ${UT_LLVM_NM})
  else()
    message(WARNING "UT_TESTS_SHARED: no node or llvm-nm, so the symbol scan isn't a test")
  endif()
endif()

# benchmarks: built, not run by ctest
add_executable(bench_edit bench_edit.cc)
target_link_libraries(bench_edit PRIVATE ubertopo_topo platform)
target_include_directories(bench_edit PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_curves bench_curves.cc)
target_link_libraries(bench_curves PRIVATE ubertopo_topo platform)
target_include_directories(bench_curves PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_surfaces bench_surfaces.cc)
target_link_libraries(bench_surfaces PRIVATE ubertopo_topo platform)
target_include_directories(bench_surfaces PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_daylight bench_daylight.cc)
target_link_libraries(bench_daylight PRIVATE ubertopo_topo platform)
target_include_directories(bench_daylight PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_txn_bytes bench_txn_bytes.cc)
target_link_libraries(bench_txn_bytes PRIVATE ubertopo_topo platform)
target_include_directories(bench_txn_bytes PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_regions bench_regions.cc)
target_link_libraries(bench_regions PRIVATE ubertopo_topo platform)
target_include_directories(bench_regions PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_csg_rounding bench_csg_rounding.cc)
target_link_libraries(bench_csg_rounding PRIVATE ubertopo_csg platform)
target_include_directories(bench_csg_rounding PRIVATE ${PROJECT_SOURCE_DIR}/source)
# W9b step 6: the UV stages on Z1's large charts (not a ctest)
add_executable(bench_uv_xl bench_uv_xl.cc)
target_link_libraries(bench_uv_xl PRIVATE ut_uv_eval platform)
add_executable(bench_uv bench_uv.cc) # W19: the §8.3 wall-time targets; manual, not a ctest
target_link_libraries(bench_uv PRIVATE ut_uv_eval platform)
add_executable(bench_bvh bench_bvh.cc)
target_link_libraries(bench_bvh PRIVATE ubertopo_topo platform)
target_include_directories(bench_bvh PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_face_grid bench_face_grid.cc)
target_link_libraries(bench_face_grid PRIVATE ubertopo_topo platform)
target_include_directories(bench_face_grid PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_bvh_mem bench_bvh_mem.cc)
target_link_libraries(bench_bvh_mem PRIVATE ubertopo_topo platform)
target_include_directories(bench_bvh_mem PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_executable(bench_bvh_update bench_bvh_update.cc)
target_link_libraries(bench_bvh_update PRIVATE ubertopo_topo platform)
target_include_directories(bench_bvh_update PRIVATE ${PROJECT_SOURCE_DIR}/source)

# dcc/: built only with UBERTOPO_COREDCC.
if (UBERTOPO_COREDCC)
  ut_test(dcc/test_dcc_build.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_commands.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_random.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_guard.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_datapath.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_spatial.cc ubertopo_dcc)
  if (MSVC)
    # more sections than cl's default object format holds, under /fsanitize=address
    target_compile_options(test_dcc_spatial PRIVATE /bigobj)
  endif()
  ut_test(dcc/test_dcc_pick.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_region.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_face_rows.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_serialize.cc ubertopo_dcc ubertopo_uv)
  ut_test(dcc/test_dcc_repeated_save.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_tess_refresh.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_occupancy.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_occupancy_at.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_unwrap.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_layouts.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_clearance.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_thickness.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_validate.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_render.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_members.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_views.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_make.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_positions.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_columns.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_ops.cc ubertopo_dcc)
  ut_test(dcc/test_dcc_proc.cc ubertopo_dcc_proc ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_pairs.cc ubertopo_dcc_proc ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_bridge.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_lists.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_random.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  add_test(NAME test_dcc_proc_random_long COMMAND test_dcc_proc_random --long)
  ut_test(dcc/test_dcc_proc_fence.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_runs.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_generators.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_switch.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_collections.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_facade.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  ut_test(dcc/test_dcc_proc_grids.cc ubertopo_dcc_proc ut_proc_ops ubertopo_dcc)
  target_compile_definitions(test_dcc_proc_grids PRIVATE UT_PROC_GRID_DIR="${CMAKE_CURRENT_BINARY_DIR}/test_dcc_proc_grids_files_$<CONFIG>")
  foreach(name test_dcc_proc_fence test_dcc_proc_runs test_dcc_proc_generators test_dcc_proc_grids
               test_dcc_proc_facade)
    target_compile_definitions(${name} PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc")
  endforeach()
  if (MSVC)
    target_compile_options(test_dcc_proc PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_pairs PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_bridge PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_lists PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_fence PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_runs PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_generators PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_switch PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_collections PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_random PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_grids PRIVATE /bigobj)
    target_compile_options(test_dcc_proc_facade PRIVATE /bigobj)
    target_compile_options(test_dcc_render PRIVATE /bigobj) # as test_dcc_spatial
    target_compile_options(test_dcc_members PRIVATE /bigobj)
    target_compile_options(test_dcc_views PRIVATE /bigobj)
    target_compile_options(test_dcc_make PRIVATE /bigobj)
    target_compile_options(test_dcc_positions PRIVATE /bigobj)
    target_compile_options(test_dcc_columns PRIVATE /bigobj)
    target_compile_options(test_dcc_ops PRIVATE /bigobj)
    target_compile_options(test_dcc_layouts PRIVATE /bigobj)
    target_compile_options(test_dcc_commands PRIVATE /bigobj)
    target_compile_options(test_dcc_datapath PRIVATE /bigobj)
    target_compile_options(test_dcc_random PRIVATE /bigobj)
    target_compile_options(test_dcc_clearance PRIVATE /bigobj)
    target_compile_options(test_dcc_thickness PRIVATE /bigobj)
    target_compile_options(test_dcc_validate PRIVATE /bigobj)
  endif()
  # 10 s in Release (packing at the ends of the ranges), 58 s under msvc-asan
  set_property(TEST test_dcc_unwrap APPEND PROPERTY LABELS san_slow)
  # Compile-fail tests (plan 2026-11-30-datapath-undo D8): host code can't get a
  # mutable complex or editor from a ComplexBlock. Each snippet is an object
  # library left out of the default build; its test builds it and expects the
  # compiler's error, so the snippet is compiled with the real flags and
  # includes. control.cc must build, proving the setup. The tests run a build in
  # this tree, so they run alone.
  function(ut_compile_check name regex)
    add_library(cf_dcc_${name} OBJECT EXCLUDE_FROM_ALL dcc/compile_fail/${name}.cc)
    target_link_libraries(cf_dcc_${name} PRIVATE ubertopo_dcc)
    target_include_directories(cf_dcc_${name} PRIVATE ${PROJECT_SOURCE_DIR}/source)
    add_test(NAME compile_dcc_${name}
      COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target cf_dcc_${name})
    set_tests_properties(compile_dcc_${name} PROPERTIES RUN_SERIAL TRUE)
    if (NOT regex STREQUAL "")
      set_tests_properties(compile_dcc_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
    endif()
  endfunction()
  ut_compile_check(control "")
  # clang's and MSVC's wording, then gcc's
  set(_private "private member|is private within this context")
  ut_compile_check(mutable_complex "${_private}")
  ut_compile_check(mutable_editor "${_private}")
  ut_compile_check(const_view "drops 'const' qualifier|cannot convert|discards qualifiers")
  set_property(TEST test_dcc_random test_dcc_tess_refresh test_dcc_proc_random_long APPEND PROPERTY LABELS long)
  # Every dcc test has the label dcc, and ut_dcc_tests builds their programs:
  # the gcc-dcc preset's tests and target (docs/building.md). The push tier
  # leaves out the programs that only long tests run.
  get_directory_property(_tests TESTS)
  list(FILTER _tests INCLUDE REGEX "^(test|compile)_dcc_")
  set_property(TEST ${_tests} APPEND PROPERTY LABELS dcc)
  list(FILTER _tests INCLUDE REGEX "^test_dcc_")
  list(REMOVE_ITEM _tests test_dcc_proc_random_long) # not a program: test_dcc_proc_random with an option
  if (NOT UT_BUILD_FULL_TIER)
    list(REMOVE_ITEM _tests test_dcc_random test_dcc_tess_refresh)
  endif()
  # test_proc_run and test_proc_facade don't use coredcc, but the two sides of each proof graph have to be
  # compared in one build, and the gcc-dcc preset has no other tests.
  set_property(TEST test_proc_run test_proc_facade APPEND PROPERTY LABELS dcc)
  add_custom_target(ut_dcc_tests DEPENDS ${_tests} test_proc_run test_proc_facade)
  # benchmarks: built, not run by ctest
  foreach(name bench_dcc_spatial bench_dcc_faces bench_dcc_render)
    add_executable(${name} dcc/${name}.cc)
    target_link_libraries(${name} PRIVATE ubertopo_dcc platform)
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/source)
  endforeach()
endif()
