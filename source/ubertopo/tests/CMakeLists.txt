# Tests on a shared library (UT_TESTS_SHARED, plan 2026-12-16-tests-on-a-shared-library).
# The DLL, ubertopo_tests_shared, is made from the objects of these targets (the
# static libraries stay as they are); a test links the DLL alone and takes its
# libraries' compile settings through $<COMPILE_ONLY:...>. Interface libraries have
# no objects: they only give usage requirements.
set(UT_SHARED_MEMBERS
  ubertopo_curves ubertopo_spatial ubertopo_topo ubertopo_ops ubertopo_csg ubertopo_uv ubertopo_uv_debug
  ubertopo_proc ubertopo_shape ubertopo_terrain ubertopo_road ubertopo_water ubertopo_generators ut_proc_ops
  ubertopo_implicit ubertopo_implicit_lang ubertopo_implicit_mesh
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

# The dcc/ tests link another DLL, which has coredcc in it too (test_dll.cmake). They were static before, with about
# 100 MB of the libraries' debug info each.
include(test_dll.cmake)
set(UT_DCC_TESTS_SHARED OFF)
if (UT_TESTS_SHARED AND UBERTOPO_COREDCC)
  if (UT_NODE)
    set(UT_DCC_TESTS_SHARED ON)
  else()
    message(WARNING "UT_TESTS_SHARED: no node, so the dcc/ tests link the static libraries")
  endif()
endif()

# ut_link_dcc(<executable> <libs>...): the libraries of a dcc/ test or benchmark.
function(ut_link_dcc name)
  if (UT_DCC_TESTS_SHARED)
    ut_link_test_dll(${name} ubertopo_dcc_tests_shared ${ARGN} platform)
  else()
    # platform is a litestl OBJECT library: its objects must be linked into the executable itself
    target_link_libraries(${name} PRIVATE ${ARGN} platform)
  endif()
endfunction()

# ut_test(<file.cc> <group> [libs...]): a test file, and the ctest of its name that runs it. The files of a group make
# one executable, ut_tests_<group> (litestl's build_files/test_group.cmake), which links what any of them needs:
#   ut_tests_proc test_proc_random --long
# A dcc/ test is in a group of its kind, "dcc" or "dcc_...": only those have coredcc.
#
# With UT_TESTS_SHARED the executable links the DLL in place of the libraries. The
# dcc/ tests have a DLL of their own: with coredcc's static libraries, which link
# litestl, they would have litestl twice on this one.
include(${PROJECT_SOURCE_DIR}/source/litestl/build_files/test_group.cmake)
function(ut_test file group)
  get_filename_component(test ${file} NAME_WE)
  set(name ut_tests_${group})
  set(new TRUE)
  if (TARGET ${name})
    set(new FALSE)
  endif()
  litestl_group_test(${name} ${test} ${file})
  if (group MATCHES "^dcc")
    if (NOT "ubertopo_dcc" IN_LIST ARGN)
      message(FATAL_ERROR "ut_test(${file}): the group ${group} is for tests of ubertopo_dcc")
    endif()
    ut_link_dcc(${name} ${ARGN})
  elseif (UT_TESTS_SHARED)
    foreach(lib IN LISTS ARGN)
      if (NOT lib IN_LIST UT_SHARED_MEMBERS AND NOT lib IN_LIST UT_SHARED_INTERFACES)
        message(FATAL_ERROR "ut_test(${file}): ${lib} isn't in the shared test library; add it to "
                            "UT_SHARED_MEMBERS or make this test static")
      endif()
      target_link_libraries(${name} PRIVATE $<COMPILE_ONLY:${lib}>)
    endforeach()
    if (new)
      # platform (an OBJECT library) is in the DLL; the test needs only its headers.
      target_link_libraries(${name} PRIVATE $<COMPILE_ONLY:platform> ubertopo_tests_shared)
      set_property(GLOBAL APPEND PROPERTY UT_SHARED_TESTS ${name})
      if (UT_COFF_DUMP)
        # A test that calls litestl's allocator must import it from the DLL (one
        # allocator and leak tracker per process), not carry its own.
        ut_check_imports(${name} ubertopo_tests_shared ${UT_COFF_DUMP})
      endif()
    endif()
  else()
    # platform is a litestl OBJECT library: its objects must be linked into the
    # executable itself (static archives listed before util can't supply them).
    target_link_libraries(${name} PRIVATE ${ARGN} platform)
  endif()
  if (new)
    # On Windows a failed CRT assert or abort() opens a modal dialog and the test hangs until
    # someone clicks it (docs/debugging.md); litestl's no_dialogs.cc sends them to stderr.
    # It is a source of the executable, not of a library, so it always runs.
    if (WIN32)
      target_sources(${name} PRIVATE ${PROJECT_SOURCE_DIR}/source/litestl/tests/no_dialogs.cc)
    endif()
    # "source/" is the include root: #include "litestl/..." and "ubertopo/..."
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/source)
    target_compile_definitions(${name} PRIVATE UT_PROC_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/proc"
                               UT_UV_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/uv")
    # A dcc test has more sections than cl's default object format holds (C1128), more so under
    # /fsanitize=address. Every one gets /bigobj, so a new test doesn't first fail on MSVC.
    if (MSVC AND group MATCHES "^dcc")
      target_compile_options(${name} PRIVATE /bigobj)
    endif()
  endif()
  set_property(GLOBAL PROPERTY UT_GROUP_OF_${test} ${name})
  if (UT_SAMPLE_OF_${test} AND NOT UT_WHOLE_SWEEPS)
    ut_test_again(${test} ${test} ${UT_SAMPLE_OF_${test}})
  elseif (NOT test IN_LIST UT_ONLY_WHOLE)
    ut_test_again(${test} ${test})
  endif ()
endfunction()

# The sweeps of small UV cases that take 10 seconds or more: ctest runs every fourth run of them (support/uv_sample.h).
foreach (_ut_method lscm tutte tutte_sd abf arap pack)
  set(UT_SAMPLE_OF_test_uv_expect_${_ut_method} --sample 4 1)
endforeach ()

# These have no ctest of their own but by ut_test_whole(), below: each builds the whole daylit road or a tile of 2 km, half
# a minute. test_daylit_road builds that road in every run, and smaller models have the same checks (test_tess_cache,
# test_dcc_spatial, test_road_place_random).
set(UT_ONLY_WHOLE test_tess_cache_road test_dcc_tess_refresh test_road_place_large)

# ut_test_again(<ctest name> <test> [arguments]): another ctest of a file that ut_test() added.
function(ut_test_again name test)
  get_property(exe GLOBAL PROPERTY UT_GROUP_OF_${test})
  add_test(NAME ${name} COMMAND ${exe} ${test} ${ARGN})
  # litestl's suppressions for intentional process-lifetime allocations (its
  # per-thread tracker list); litestl's own tracker remains the leak check.
  set_tests_properties(${name} PROPERTIES ENVIRONMENT
    "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/source/litestl/tests/lsan.supp")
endfunction()

# ut_test_sweep(<ctest name> <test> SAMPLE <arguments> WHOLE <arguments>): a random test or a sweep that takes minutes.
# ctest runs a part of it, chosen by hand and always the same; with UT_WHOLE_SWEEPS it runs all of it.
option(UT_WHOLE_SWEEPS "ctest runs the long sweeps whole (over an hour of one machine), not a part of each" OFF)
function(ut_test_sweep name test)
  cmake_parse_arguments(PARSE_ARGV 2 a "" "" "SAMPLE;WHOLE")
  if (UT_WHOLE_SWEEPS)
    ut_test_again(${name} ${test} ${a_WHOLE})
  else ()
    ut_test_again(${name} ${test} ${a_SAMPLE})
  endif ()
endfunction()

# ut_test_whole(<ctest name> <test> <arguments>): a long test that ctest has only with UT_WHOLE_SWEEPS.
function(ut_test_whole name test)
  if (UT_WHOLE_SWEEPS)
    ut_test_again(${name} ${test} ${ARGN})
    set_tests_properties(${name} PROPERTIES LABELS long)
  endif ()
endfunction()

# ut_test_definition(<test> <definition>...): compile definitions of a test's group. (Not of its source file: a host
# rewrites the paths in targets' definitions for its build cache.)
function(ut_test_definition test)
  get_property(exe GLOBAL PROPERTY UT_GROUP_OF_${test})
  target_compile_definitions(${exe} PRIVATE ${ARGN})
endfunction()

ut_test(test_smoke_litestl.cc geom predicates math util platform)
ut_test(test_smoke_attr.cc geom attr util math platform)
ut_test(test_smoke_pools.cc geom attr util math platform)
ut_test(test_geom_predicates.cc geom ubertopo_geom)
ut_test(test_segment_tri.cc geom ubertopo_geom)
ut_test(test_tri_distance.cc geom ubertopo_geom)
ut_test_sweep(test_tri_distance_long test_tri_distance SAMPLE --random 15000 WHOLE --long)
ut_test(test_tri_meet.cc geom ubertopo_geom)
ut_test(test_ident.cc geom ubertopo_ident)
include(proc_tests.cmake)
# The sentinel for the shared test library (UT_TESTS_SHARED): library-side probes
# and a test that fails when its own copy of a header static isn't the library's.
# It holds in a static build too.
add_library(ut_shared_probe STATIC support/shared_probe.cc)
target_link_libraries(ut_shared_probe PUBLIC ubertopo_topo)
target_include_directories(ut_shared_probe PUBLIC ${PROJECT_SOURCE_DIR}/source ${CMAKE_CURRENT_SOURCE_DIR})
ut_test(test_shared_sentinel.cc geom ut_shared_probe)

# implicit/eval: in a group of its own, since it needs nothing else of UberTopo
ut_test(test_implicit_eval.cc implicit ubertopo_implicit)
ut_test_definition(test_implicit_eval UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit")
ut_test(test_implicit_owner.cc implicit ubertopo_implicit)
ut_test(test_implicit_mesh.cc implicit_mesh ubertopo_implicit_mesh)
ut_test_definition(test_implicit_mesh UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit")
ut_test(test_implicit_repair.cc implicit_mesh ubertopo_implicit_mesh ubertopo_topo)
ut_test(test_implicit_edges.cc implicit_mesh ubertopo_implicit_mesh)
# implicit/lang: from a text to a graph
ut_test(test_implicit_lang.cc implicit_lang ubertopo_implicit_lang ubertopo_implicit)
ut_test_definition(test_implicit_lang UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit"
                   UT_IMPLICIT_LANG_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit_lang"
                   UT_IMPLICIT_MANUAL="${CMAKE_CURRENT_SOURCE_DIR}/../../../docs/implicit-language.md")
ut_test(test_implicit_lang_limits.cc implicit_lang ubertopo_implicit_lang ubertopo_implicit)
ut_test(test_implicit_lang_errors.cc implicit_lang ubertopo_implicit_lang ubertopo_implicit)
ut_test(test_implicit_lang_bad_value.cc implicit_lang ubertopo_implicit_lang ubertopo_implicit)
ut_test(test_implicit_lang_threads.cc implicit_lang ubertopo_implicit_lang ubertopo_implicit)
ut_test(test_implicit_lang_damage.cc implicit_lang ubertopo_implicit_lang ubertopo_implicit)
# 140 s in Release (2026-12-31). The short run has one of 199 of its texts.
ut_test_whole(test_implicit_lang_damage_long test_implicit_lang_damage --long)
ut_test(test_implicit_lang_additions.cc implicit_lang ubertopo_implicit_lang ubertopo_implicit)
# shape/implicit: from a model to a body
ut_test(test_implicit_body.cc implicit_body ubertopo_shape ubertopo_implicit_mesh)
ut_test(test_implicit_mesh_smoke.cc implicit_body ubertopo_shape ubertopo_implicit_mesh)
ut_test(test_implicit_lang_body.cc implicit_body ubertopo_shape ubertopo_implicit_mesh ubertopo_implicit_lang)
ut_test_definition(test_implicit_mesh_smoke UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit")
# the op body.implicit
ut_test(test_implicit_node.cc implicit_node ubertopo_shape ubertopo_implicit_mesh ubertopo_implicit_lang ut_proc_ops)
ut_test_definition(test_implicit_node UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit"
                   UT_IMPLICIT_LANG_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit_lang")
ut_test(test_implicit_partial.cc implicit_node ubertopo_shape ubertopo_implicit_mesh ubertopo_implicit_lang ut_proc_ops)
# every 4th program of the experiment; all 22 take 94 s in Release (2026-12-31)
ut_test_sweep(test_implicit_node_all test_implicit_node SAMPLE --all 4 WHOLE --all 1)
set_tests_properties(test_implicit_node_all PROPERTIES LABELS long)

set(UT_SAMPLE_OF_test_implicit_models --sample 5 0)
ut_test(test_implicit_models.cc long ubertopo_shape ubertopo_implicit_mesh)
ut_test_definition(test_implicit_models UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit")
set(UT_SAMPLE_OF_test_implicit_random --sample 10 0)
ut_test(test_implicit_random.cc long ubertopo_shape ubertopo_implicit_mesh)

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
ut_test(test_topo_domain.cc topo ubertopo_topo)
ut_test(test_topo_builder.cc topo ubertopo_topo)
ut_test(test_ops_arrays.cc ops ubertopo_ops)
ut_test(test_ops_primitives.cc ops ubertopo_ops)
ut_test(test_ops_extrude.cc ops ubertopo_ops)
ut_test(test_ops_hole.cc ops ubertopo_ops)
ut_test(test_ops_triangulate.cc ops ubertopo_ops)
ut_test(test_ops_triangulate_holes.cc ops ubertopo_ops)
ut_test(test_ops_bands.cc ops ubertopo_ops)
ut_test(test_ops_bands_bend.cc ops ubertopo_ops)
ut_test_whole(test_ops_bands_long test_ops_bands --long) # its first 30 prisms are test_ops_bands's own
ut_test(test_ops_chamfer_corner.cc ops ubertopo_ops)
ut_test(test_ops_chamfer.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_corners.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_lattice.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_refuse.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_options.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_values.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_patch_values.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_material.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_sweep.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_corner_rules.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_line.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_in_line.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_in_line_random.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_rim.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_fans.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_style.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_style_random.cc ops ubertopo_ops)
ut_test(test_ops_chamfer_style_jumps.cc ops ubertopo_ops)
# 173 s in Release (2026-12-30). The short run is about a twentieth of it, with the same seeds.
ut_test_whole(test_ops_chamfer_corner_long test_ops_chamfer_corner --long)
# Each part took 132 to 173 s in Release, with eight at a time (2026-12-31). The parts together are the whole sweep.
foreach (style point automatic flat square)
  foreach (part 1 2 3 4)
    ut_test_whole(test_ops_chamfer_sweep_${style}_${part}_long test_ops_chamfer_sweep --long --style ${style} --part ${part}/4)
  endforeach ()
endforeach ()
# 127 s and 15 s in Release (2026-12-30)
ut_test_whole(test_ops_chamfer_style_random_long test_ops_chamfer_style_random --long)
ut_test_whole(test_ops_chamfer_style_jumps_long test_ops_chamfer_style_jumps --long)
# 68 s in Release (2026-12-31)
ut_test_whole(test_ops_chamfer_lattice_long test_ops_chamfer_lattice --long)
# 77 s in Release on a busy machine, where other tests took two to five times as long as usual (2026-12-31)
ut_test_whole(test_ops_chamfer_in_line_random_long test_ops_chamfer_in_line_random --long)
# 93 s in Release on the same busy machine (2026-12-31)
ut_test_whole(test_ops_chamfer_rim_long test_ops_chamfer_rim --long)
# about 2 minutes in Release on a machine about three times as slow as usual (2026-12-31)
ut_test_whole(test_ops_chamfer_fans_long test_ops_chamfer_fans --long)
ut_test(test_ops_split_move.cc ops ubertopo_ops)
ut_test(test_edit_fractions.cc ops ubertopo_ops)
ut_test(test_edit_cut_cycles.cc ops ubertopo_ops)
ut_test(test_ops_add_face.cc ops ubertopo_ops)
ut_test(test_open_edges.cc ops ubertopo_ops)
ut_test(test_flat_enough.cc ops ubertopo_ops)
ut_test(test_flat_edits.cc ops ubertopo_ops)
ut_test(test_topo_radial.cc topo ubertopo_topo)
ut_test(test_topo_validate.cc topo ubertopo_topo)
ut_test(test_region_precheck.cc topo ubertopo_topo)
ut_test(test_geom_cdt.cc geom ubertopo_geom)
ut_test(test_topo_regions.cc topo ubertopo_topo)
ut_test(test_region_nesting.cc topo ubertopo_topo)
ut_test(test_region_fins.cc topo ubertopo_topo)
ut_test(test_topo_freeze.cc topo ubertopo_topo)
ut_test(test_topo_legacy.cc topo ubertopo_topo)
ut_test(test_geom_store.cc topo ubertopo_topo)
ut_test(test_edit_curves.cc edit ubertopo_topo)
ut_test(test_edit_txn_ids.cc edit ubertopo_topo)
ut_test(test_edit_add_column.cc edit ubertopo_topo)
ut_test(test_edit_columns.cc edit ubertopo_topo)
ut_test(test_edit_attr_bulk.cc edit ubertopo_topo)
ut_test(test_occupancy.cc spatial ubertopo_topo)
ut_test(test_occupancy_edit.cc spatial ubertopo_topo)
ut_test(test_occupancy_random.cc spatial ubertopo_topo)
ut_test(test_edit_find_id.cc edit ubertopo_topo)
ut_test(test_face_skeleton.cc topo ubertopo_topo)
ut_test(test_skeleton_warm.cc topo ubertopo_topo)
ut_test(test_face_tess.cc topo ubertopo_topo)
ut_test(test_side_winding.cc topo ubertopo_topo)
ut_test(test_containers.cc geom ubertopo_topo)
ut_test(test_bvh.cc spatial ubertopo_topo)
ut_test(test_locate.cc spatial ubertopo_topo)
ut_test(test_near.cc spatial ubertopo_topo)
ut_test(test_near_pairs.cc spatial ubertopo_spatial)
ut_test(test_clearance.cc spatial ubertopo_topo)
ut_test(test_thickness.cc spatial ubertopo_topo)
ut_test(test_overlap.cc spatial ubertopo_topo)
ut_test_sweep(test_clearance_long test_clearance SAMPLE --random 75 WHOLE --long)
ut_test_sweep(test_overlap_long test_overlap SAMPLE --random 100 WHOLE --long)
ut_test(test_spans.cc spatial ubertopo_topo)
ut_test(test_merge_spans.cc spatial ubertopo_topo)
ut_test(test_batch.cc spatial ubertopo_topo)
ut_test(test_treelets.cc spatial ubertopo_topo)
ut_test(test_bvh_update.cc spatial ubertopo_topo)
ut_test(test_edit_bvh.cc edit ubertopo_topo)
ut_test(test_tess_cache.cc topo ubertopo_topo)
ut_test(test_tess_cache_small.cc topo ubertopo_topo)
ut_test(test_tess_cache_road.cc long ubertopo_topo)
ut_test_whole(test_tess_cache_road test_tess_cache_road)
ut_test(test_tess_refresh.cc topo ubertopo_topo)
ut_test(test_topo_determinism.cc long ubertopo_topo)
ut_test(test_edit_primitives.cc edit ubertopo_topo)
ut_test(test_edit_primitives_b.cc edit ubertopo_topo)
ut_test(test_edit_set_positions.cc edit ubertopo_topo)
ut_test(test_edit_region_hints.cc edit ubertopo_topo)
ut_test(test_edit_side_regions.cc edit ubertopo_topo)
ut_test(test_csg_exact.cc csg ubertopo_csg)
ut_test(test_csg_arrangement.cc csg ubertopo_csg)
ut_test(test_csg_label.cc csg ubertopo_csg)
ut_test(test_csg_select.cc csg ubertopo_csg)
ut_test(test_csg_legal.cc csg ubertopo_csg)
ut_test(test_csg_output.cc csg ubertopo_csg)
ut_test(test_csg_tree.cc csg ubertopo_csg)
ut_test(test_csg_attributes.cc csg ubertopo_csg)
ut_test(test_csg_occupancy.cc csg ubertopo_csg)
ut_test(test_csg_names.cc csg ubertopo_csg)
ut_test(test_csg_names_oracle.cc csg ubertopo_csg)
ut_test(test_csg_repair.cc csg ubertopo_csg)
ut_test(test_csg_repair_parts.cc csg ubertopo_csg)
ut_test(test_edit_connect.cc edit ubertopo_topo)
ut_test(test_edit_connect_geom.cc edit ubertopo_topo)
ut_test(test_edit_connect_loops.cc edit ubertopo_topo)
ut_test(test_edit_connect_random.cc edit ubertopo_topo)
ut_test(test_face_grid.cc topo ubertopo_topo)
ut_test(test_edit_grid.cc edit ubertopo_topo)
ut_test(test_validate_local.cc topo ubertopo_topo)
ut_test(test_crossing_check.cc spatial ubertopo_topo)
ut_test(test_crossing_tree.cc spatial ubertopo_topo)
ut_test(test_crossing_search.cc spatial ubertopo_topo)
ut_test(test_first_crossings.cc spatial ubertopo_topo)
ut_test(test_may_cross.cc edit ubertopo_topo)
ut_test(test_may_cross_edit.cc edit ubertopo_topo)
ut_test(test_may_cross_ops.cc shape ubertopo_ops ubertopo_csg ubertopo_shape)
ut_test(test_ops_chamfer_csg.cc shape ubertopo_ops ubertopo_csg)
ut_test_whole(test_ops_chamfer_csg_long test_ops_chamfer_csg --long) # 13 s in Release (2026-12-31)
ut_test(test_may_cross_random.cc ops ubertopo_ops)
ut_test(test_curves_poly.cc curves ubertopo_curves)
ut_test(test_curves_cesaro.cc curves ubertopo_curves)
ut_test(test_curves_approx.cc curves ubertopo_curves)
ut_test(test_curves_kinds.cc curves ubertopo_curves)
ut_test(test_curves_pcurve.cc curves ubertopo_curves)
ut_test(test_curves_road.cc curves ubertopo_curves)
ut_test(test_curves_heightfield.cc curves ubertopo_curves)
ut_test(test_curves_drape.cc curves ubertopo_curves)
ut_test(test_curves_daylight.cc curves ubertopo_curves)
ut_test(test_curves_deviation.cc curves ubertopo_curves)
ut_test(test_curves_slope.cc curves ubertopo_curves)
ut_test(test_validate_surfaces.cc topo ubertopo_topo)
ut_test(test_validate_heightfield.cc topo ubertopo_topo)
ut_test(test_face_interior.cc topo ubertopo_topo)
ut_test(test_daylit_road.cc long ubertopo_topo)
# a static check: pcurves are read as geometry only through coedge_pcurve
add_test(NAME check_pcurve_readers
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}/source/ubertopo -P ${CMAKE_CURRENT_SOURCE_DIR}/check_pcurve_readers.cmake)
# a static check (DEC-027): only dcc/ and tests/dcc/ include coredcc
add_test(NAME check_coredcc_includes
  COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}/source/ubertopo -P ${CMAKE_CURRENT_SOURCE_DIR}/check_coredcc_includes.cmake)
ut_test(test_edit_surfaces.cc edit ubertopo_topo)
ut_test(test_road_terrain.cc long ubertopo_topo)
ut_test(test_edit_random.cc long ubertopo_topo)
ut_test(test_uv_layout.cc uv ubertopo_uv)
ut_test(test_uv_layout_edit.cc uv ubertopo_uv)
ut_test(test_uv_csg.cc uv ubertopo_uv ubertopo_csg)
ut_test(test_uv_chart_set.cc uv ubertopo_uv)
ut_test(test_uv_chart_islands.cc uv ubertopo_uv)
ut_test(test_uv_keep_islands.cc uv ubertopo_uv ubertopo_ops)
ut_test(test_uv_metrics_tri.cc uv ubertopo_uv)
ut_test(test_uv_metrics.cc uv ubertopo_uv)
ut_test(test_uv_metrics_probe.cc uv ubertopo_uv)
ut_test(test_uv_overlap.cc uv ubertopo_uv)
ut_test(test_uv_debug_raster.cc uv ubertopo_uv_debug)
ut_test(test_uv_debug_views.cc uv ubertopo_uv_debug)
# the pathological UV cases (plan 2026-12-02-uv-generation §7, W5): the
# generators, and the suite that builds every case; the heavy points run
# under the long label
add_library(ut_uv_cases STATIC gen/uv_cases/registry.cc gen/uv_cases/shapes.cc gen/uv_cases/cases_gn.cc
            gen/uv_cases/cases_t.cc gen/uv_cases/cases_f.cc gen/uv_cases/cases_sd.cc gen/uv_cases/cases_pc.cc
            gen/uv_cases/cases_kz.cc gen/uv_cases/expect.cc gen/uv_cases/expect_gn.cc gen/uv_cases/expect_t.cc
            gen/uv_cases/expect_f.cc gen/uv_cases/expect_sd.cc gen/uv_cases/expect_pc.cc gen/uv_cases/expect_kz.cc)
target_link_libraries(ut_uv_cases PUBLIC ubertopo_uv detmath)
target_include_directories(ut_uv_cases PUBLIC ${PROJECT_SOURCE_DIR}/source ${CMAKE_CURRENT_SOURCE_DIR})
ut_test(test_uv_cases.cc uv ut_uv_cases)
ut_test_sweep(test_uv_cases_long test_uv_cases SAMPLE --long --sample 4 0 WHOLE --long)
# W10a: the overlay and flips, frames and classes, the expectation evaluator
ut_test(test_tess_overlay.cc uv ut_uv_cases)
ut_test_sweep(test_tess_overlay_long test_tess_overlay SAMPLE --long --sample 8 0 WHOLE --long)
ut_test(test_uv_classes.cc uv ut_uv_cases)
# The expectation evaluator (W10a): test support for the method families' tests and uvlab.
add_library(ut_uv_eval STATIC support/uv_expect_eval.cc)
target_link_libraries(ut_uv_eval PUBLIC ut_uv_cases)
ut_test(test_uv_expect_eval.cc uv_methods ut_uv_eval)
# The UV gate (plan 2026-12-16-ci-gate-tests): a few seconds of every method on small cases.
# Its failure stops the long UV tests ("the gates" below).
ut_test(test_uv_gate.cc long ut_uv_eval)
# W10b: LSCM and Tutte against the table, and the pin rules
ut_test(test_uv_expect_lscm.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_expect_lscm_long test_uv_expect_lscm SAMPLE --long --sample 160 0 WHOLE --long)
ut_test(test_uv_expect_tutte.cc uv_methods ut_uv_eval)
ut_test(test_uv_pins.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_expect_tutte_long test_uv_expect_tutte SAMPLE --long --sample 40 2 WHOLE --long)
# W11: ABF++ against the table
ut_test(test_uv_expect_abf.cc uv_methods ut_uv_eval)
ut_test(test_uv_abf.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_expect_abf_long test_uv_expect_abf SAMPLE --long --sample 80 10 WHOLE --long)
ut_test(test_uv_expect.cc uvlab ut_uvlab_lib)
# W12: ARAP and Tutte+SD against the table, the flip guard and the nonlinear kinds
ut_test(test_uv_expect_arap.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_expect_arap_long test_uv_expect_arap SAMPLE --long --sample 48 10 WHOLE --long)
ut_test(test_uv_expect_tutte_sd.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_expect_tutte_sd_long test_uv_expect_tutte_sd SAMPLE --long --sample 80 12 WHOLE --long)
ut_test(test_uv_flip_guard.cc uv_methods ut_uv_eval)
# W9b step 6: the UV stages' linear solver, its scalar mode and the Ldlt oracle
ut_test(test_uv_linear.cc uv_methods ut_uv_eval)
# W13: the fallback chain and the report, on small meshes; the sweep records the step each case ends on
ut_test(test_uv_fallback.cc uv ut_uv_cases)
ut_test(test_uv_cuts.cc uv ut_uv_cases)
ut_test(test_uv_expect_unwrap.cc uv_methods ut_uv_eval)
ut_test(test_uv_auto.cc uv ut_uv_cases)
ut_test(test_uv_turned.cc uv ut_uv_cases ubertopo_ops)
ut_test(test_uv_expect_auto.cc uv_methods ut_uv_eval)
# W16: packing, on small inputs
ut_test(test_uv_pack.cc uv ut_uv_cases)
ut_test(test_uv_expect_pack.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_expect_pack_long test_uv_expect_pack SAMPLE --long --sample 32 1 WHOLE --long)
ut_test_sweep(test_uv_fallback_sweep test_uv_fallback SAMPLE --sweep --sample 6 1 WHOLE --sweep)
# W17: the unwrap API, both write paths, and C6 (the second unwrap after an edit)
ut_test(test_uv_api.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_api_long test_uv_api SAMPLE --all --sample 91 0 WHOLE --all)
ut_test(test_uv_expect_edit.cc uv_methods ut_uv_eval)
# W18: probes and determinism, measure only (no difference fails a test)
ut_test(test_uv_probes.cc uv_methods ut_uv_eval)
# test_uv_probes --all (every default case; measure only, so it can't fail on a
# difference) is a manual run, not a ctest (W20, P5)
ut_test(test_uv_determinism.cc uv_methods ut_uv_eval)
ut_test_sweep(test_uv_determinism_long test_uv_determinism SAMPLE --all --sample 91 5 WHOLE --all)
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
ut_test(test_uvlab_methods.cc uvlab ut_uv_cases)
ut_test(test_uvlab_output.cc uvlab ut_uvlab_lib)
# W7: the Blender import, the stored results (tests/data/uv/blender) and no
# data; Blender itself isn't needed
ut_test(test_uvlab_blender.cc uvlab ut_uvlab_lib)
ut_test(test_uv_json.cc uvlab util)
# The owner's converted .blend meshes are local only (OI-UV-1): the test reads
# UBERTOPO_BLEND_DIR and is skipped (exit 77) when it is unset.
ut_test(test_blend_mesh.cc uv ubertopo_uv)
set_tests_properties(test_blend_mesh PROPERTIES SKIP_RETURN_CODE 77)
# Compile checks built with the real flags, so they run under every compiler
# (the -fsyntax-only ones above are skipped for clang-cl and MSVC): each snippet
# is an object library left out of the default build, and its test builds it.
# The tests run a build in this tree, so one at a time, coredcc's too (its lock).
function(ut_build_check name regex)
  add_library(cf_${name} OBJECT EXCLUDE_FROM_ALL compile_fail/${name}.cc)
  target_link_libraries(cf_${name} PRIVATE ${ARGN})
  target_include_directories(cf_${name} PRIVATE ${PROJECT_SOURCE_DIR}/source)
  add_test(NAME compile_${name} COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target cf_${name})
  set_tests_properties(compile_${name} PROPERTIES RESOURCE_LOCK coredcc_build_tree)
  if (NOT regex STREQUAL "")
    set_tests_properties(compile_${name} PROPERTIES PASS_REGULAR_EXPRESSION "${regex}")
  endif()
endfunction()
ut_build_check(uv_role_control "" ubertopo_uv)
ut_build_check(uv_role_domain "this role lives on another domain" ubertopo_uv)
set_tests_properties(test_edit_random PROPERTIES LABELS long)
set_tests_properties(test_topo_determinism PROPERTIES LABELS long)
set_tests_properties(test_road_terrain PROPERTIES LABELS long)
set_tests_properties(test_uv_cases_long PROPERTIES LABELS long)
set_tests_properties(test_tri_distance_long PROPERTIES LABELS long)
set_tests_properties(test_clearance_long PROPERTIES LABELS long)
set_tests_properties(test_implicit_models PROPERTIES LABELS long)
set_tests_properties(test_implicit_random PROPERTIES LABELS long)
set_tests_properties(test_overlap_long PROPERTIES LABELS long)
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
ut_test_again(test_daylit_road_quick test_daylit_road --quick)
set_tests_properties(test_daylit_road_quick PROPERTIES FIXTURES_SETUP daylit_gate LABELS long TIMEOUT 600
  ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/source/litestl/tests/lsan.supp")
set_tests_properties(test_daylit_road PROPERTIES FIXTURES_REQUIRED daylit_gate)
if (UT_WHOLE_SWEEPS)
  set_tests_properties(test_tess_cache_road PROPERTIES FIXTURES_REQUIRED daylit_gate)
endif ()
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
  # 2.9 s and 3.4 s in RelWithDebInfo, where test_proc_run takes 2.1 s; not yet measured under a sanitizer
  test_proc_cache test_shape_openings_random
  # 2.4 s and 3.4 s in RelWithDebInfo
  test_shape_roof_random test_shape_sweep_random
  # 3.4 s, 3.4 s and 4.2 s in RelWithDebInfo
  test_shape_wire test_shape_realize test_shape_realize_random
  # 4.7 s and 6.5 s in RelWithDebInfo
  test_proc_barriers_proof test_skeleton_warm
  # 2.2 s in RelWithDebInfo
  test_curves_deviation
  # about 8 s in Release (5 s before 200 rounds of random moves)
  test_edit_grid
  # 3.5 s in RelWithDebInfo; not yet measured under a sanitizer
  test_crossing_check
  # 4.7 s each in RelWithDebInfo; not yet measured under a sanitizer
  test_may_cross test_may_cross_random
  # 7.5 s in RelWithDebInfo; not yet measured under a sanitizer
  test_ops_triangulate_holes
  # 2.5 s, 2.0 s, 4.3 s and 1.5 s in RelWithDebInfo; not yet measured under a sanitizer
  test_proc_scatter test_shape_lattice test_proc_stand_graphs test_proc_spacing
  # 5 s each in RelWithDebInfo; not yet measured under a sanitizer
  test_shape_queries test_proc_stand_masks
  # 2.7 s in RelWithDebInfo; not yet measured under a sanitizer
  test_proc_stand_proof test_crossing_search
  # 5.5 s in RelWithDebInfo; not yet measured under a sanitizer
  test_shape_move_bands
  # 7 s in Release, 33 s with gcc under ASan and UBSan without optimization (2026-12-30); nearly all of it is the exact check
  test_ops_chamfer_corner
  # 3.9 s and 2.2 s in Release, mostly the exact check. Under sanitizers in CI, 99 to 349 s and 57 to 253 s (2026-12-31)
  test_ops_chamfer_style_random test_ops_chamfer_style
  # 2 s in Release, 39 to 172 s under sanitizers in CI (2026-12-31)
  test_ops_chamfer_style_jumps
  # 2 s in Release, 74 to 172 s under sanitizers in CI (2026-12-31)
  test_ops_chamfer_lattice
  # 4.3 s and 2.4 s in Release on a busy machine, 87 to 153 s and 49 to 89 s under sanitizers in CI (2026-12-31)
  test_ops_chamfer_in_line test_ops_chamfer_in_line_random
  # 7 s in Release on the same machine, 158 to 293 s under sanitizers in CI (2026-12-31)
  test_ops_chamfer_rim
  # 11 s in Release while other tests took about three times as long as usual, 216 to 386 s under sanitizers in CI
  # (2026-12-31)
  test_ops_chamfer_fans
  # 7 s in Release (2026-12-31); not yet measured under a sanitizer
  test_ops_chamfer_options
  # 6 s each in Release. Under ASan and UBSan with gcc, without optimization, 6 s are about a minute (2026-12-30)
  test_ops_chamfer test_ops_chamfer_sweep
  # 4 s in Release, 255 to 328 s under sanitizers in CI (2026-12-31)
  test_ops_chamfer_corners
  # 5 s in Release, 217 to 300 s under sanitizers in CI (2026-12-31)
  test_ops_chamfer_patch_values
  # 4 s in Release, 45 s with gcc under ASan and UBSan without optimization (2026-12-30)
  test_ops_chamfer_material
  # 2.5 to 4 s in Release (2026-12-31); not yet measured under a sanitizer
  test_uv_keep_islands
  # 10 to 20 s in each sanitizer job of a push
  test_implicit_eval
  # 0.3 s in Release, 2 s with gcc under each of ASan and TSan (2026-12-31)
  test_implicit_mesh
  # 1.6 s in Release, 29 to 53 s under sanitizers in CI (2026-12-31)
  test_implicit_repair
  # 0.9 s in Release, 23 to 46 s under sanitizers in CI (2026-12-31)
  test_implicit_edges
  # 2.6 s in Release, 37 to 57 s with gcc under each sanitizer (2026-12-31)
  test_implicit_body
  # 1.3 s in Release (2026-12-31); not yet measured under a sanitizer
  test_implicit_node
  # 3.6 s in Release (2026-12-31); not yet measured under a sanitizer
  test_implicit_partial
  # 0.7 s in Release, 8 to 13 s under sanitizers in CI (2026-12-31)
  test_implicit_owner)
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

# Benchmarks: built, not run by ctest. One program holds all: ut_bench bench_edit [arguments]
function(ut_bench exe name)
  litestl_group_test(${exe} ${name} ${ARGN})
  target_include_directories(${exe} PRIVATE ${PROJECT_SOURCE_DIR}/source)
endfunction()
# bench_uv: the wall-time targets of the UV plan's §8.3 (W19). bench_uv_xl: the UV stages on Z1's large charts.
foreach(name bench_edit bench_curves bench_surfaces bench_daylight bench_terrain_tile bench_txn_bytes bench_regions
             bench_csg_rounding bench_uv_xl bench_uv bench_bvh bench_face_grid bench_crossing_check bench_crossing_tree
             bench_bvh_mem bench_bvh_update)
  ut_bench(ut_bench ${name} ${name}.cc)
endforeach()
target_link_libraries(ut_bench PRIVATE ut_uv_eval ubertopo_csg ubertopo_topo platform)

# The evaluations of a mesher for implicit surfaces. A program of its own, since it needs nothing else of UberTopo.
add_executable(ut_bench_implicit bench_implicit.cc)
target_link_libraries(ut_bench_implicit PRIVATE ubertopo_implicit platform)
target_compile_definitions(ut_bench_implicit PRIVATE UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit")

# The mesher and the body made of its mesh: times, memory, and meshes as files.
add_executable(ut_bench_implicit_mesh bench_implicit_mesh.cc)
target_link_libraries(ut_bench_implicit_mesh PRIVATE ubertopo_shape ubertopo_implicit_mesh ubertopo_implicit_lang platform)
target_compile_definitions(ut_bench_implicit_mesh PRIVATE
  UT_IMPLICIT_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/implicit")

# dcc/: built only with UBERTOPO_COREDCC.
if (UBERTOPO_COREDCC)
  if (UT_DCC_TESTS_SHARED)
    ut_add_test_dll(ubertopo_dcc_tests_shared OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
      LIBRARIES ubertopo_dcc_proc ut_proc_ops ubertopo_dcc platform binding_generators)
  endif()
  ut_test(dcc/test_dcc_build.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_commands.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_outside_writes.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_random.cc dcc_long ubertopo_dcc)
  ut_test(dcc/test_dcc_guard.cc dcc_guard ubertopo_dcc)
  ut_test(dcc/test_dcc_datapath.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_spatial.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_pick.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_region.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_face_rows.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_serialize.cc dcc ubertopo_dcc ubertopo_uv)
  ut_test(dcc/test_dcc_repeated_save.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_tess_refresh.cc dcc_long ubertopo_dcc)
  ut_test_whole(test_dcc_tess_refresh test_dcc_tess_refresh)
  ut_test(dcc/test_dcc_occupancy.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_occupancy_at.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_unwrap.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_layouts.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_clearance.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_thickness.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_overlaps.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_validate.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_render.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_members.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_views.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_make.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_positions.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_columns.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_ops.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_may_cross.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_crossing.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_make_crossing.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_triangulate.cc dcc ubertopo_dcc)
  ut_test(dcc/test_dcc_cut_bands.cc dcc ubertopo_dcc)
ut_test(dcc/test_dcc_chamfer.cc dcc ubertopo_dcc)
ut_test(dcc/test_dcc_chamfer_refuse.cc dcc ubertopo_dcc)
ut_test(dcc/test_dcc_chamfer_seams.cc dcc ubertopo_dcc)
ut_test(dcc/test_dcc_chamfer_corners.cc dcc ubertopo_dcc)
  include(dcc/proc_tests.cmake)
  # 10 s in Release (packing at the ends of the ranges), 58 s under msvc-asan
  set_property(TEST test_dcc_unwrap APPEND PROPERTY LABELS san_slow)
  # Compile-fail tests (plan 2026-11-30-datapath-undo D8): host code can't get a
  # mutable complex or editor from a ComplexBlock. Each snippet is an object
  # library left out of the default build; its test builds it and expects the
  # compiler's error, so the snippet is compiled with the real flags and
  # includes. control.cc must build, proving the setup. The tests run a build in
  # this tree, so one at a time, coredcc's too (its lock).
  function(ut_compile_check name regex)
    add_library(cf_dcc_${name} OBJECT EXCLUDE_FROM_ALL dcc/compile_fail/${name}.cc)
    target_link_libraries(cf_dcc_${name} PRIVATE ubertopo_dcc)
    target_include_directories(cf_dcc_${name} PRIVATE ${PROJECT_SOURCE_DIR}/source)
    add_test(NAME compile_dcc_${name}
      COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target cf_dcc_${name})
    set_tests_properties(compile_dcc_${name} PROPERTIES RESOURCE_LOCK coredcc_build_tree)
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
  set_property(TEST test_dcc_random APPEND PROPERTY LABELS long)
  # Every dcc test has the label dcc, and ut_dcc_tests builds their programs:
  # the gcc-dcc preset's tests and target (docs/building.md). The push tier
  # leaves out the programs that only long tests run.
  get_directory_property(_tests TESTS)
  list(FILTER _tests INCLUDE REGEX "^(test|compile)_dcc_")
  set_property(TEST ${_tests} APPEND PROPERTY LABELS dcc)
  set(_groups ut_tests_dcc ut_tests_dcc_guard ut_tests_dcc_proc ut_tests_dcc_generated)
  if (UT_BUILD_FULL_TIER)
    list(APPEND _groups ut_tests_dcc_long)
  endif()
  # test_proc_run, test_proc_facade and test_proc_placement_proof don't use coredcc, but the two sides of each
  # proof graph have to be compared in one build, and the gcc-dcc preset has no other tests.
  set_property(TEST test_proc_run test_proc_facade test_proc_placement_proof APPEND PROPERTY LABELS dcc)
  add_custom_target(ut_dcc_tests DEPENDS ${_groups} ut_tests_proc_run)
  add_subdirectory(dcc/plugin)
  # benchmarks: built, not run by ctest
  foreach(name bench_dcc_spatial bench_dcc_faces bench_dcc_render)
    ut_bench(ut_bench_dcc ${name} dcc/${name}.cc)
  endforeach()
  ut_link_dcc(ut_bench_dcc ubertopo_dcc)
  if (MSVC)
    target_compile_options(ut_bench_dcc PRIVATE /bigobj) # as the dcc tests (ut_test)
  endif()
  if (UT_DCC_TESTS_SHARED)
    ut_scan_test_dll(check_dcc_shared_symbols ubertopo_dcc_tests_shared)
  endif()
endif()
litestl_check_test_groups(check_test_groups)
