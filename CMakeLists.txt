cmake_minimum_required(VERSION 3.20)
# A compiler cache (ccache in CI, through CMAKE_<LANG>_COMPILER_LAUNCHER; docs/building.md) can't
# cache MSVC's /Zi, which writes one shared PDB from every compile. With a launcher, Debug and
# RelWithDebInfo embed debug info in each object (/Z7) instead. Set before project(), which reads it.
if (CMAKE_CXX_COMPILER_LAUNCHER OR DEFINED ENV{CMAKE_CXX_COMPILER_LAUNCHER})
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
endif()
project(UberTopo C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "Export compile commands")

# Determinism contract (docs/design/core-data-model/04 §8): no FMA contraction
# anywhere, never fast-math. clang-cl's /fp:precise allows contraction
# (-ffp-contract=on: with FMA enabled, /arch:AVX2 and up, a*b+c is fused), so
# clang-cl gets clang's flag instead. Its default model is precise anyway, and the
# two together warn on every file.
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(/clang:-ffp-contract=off)
  else()
    add_compile_options(/fp:precise)
  endif()
  # The CRT marks portable C functions (getenv, fopen) deprecated in favour of
  # its own _s variants.
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-ffp-contract=off -fno-fast-math)
endif()

# One sanitizer for every target, litestl included (TSan needs every object
# instrumented). See docs/building.md for the presets that set it.
set(UT_SANITIZE "" CACHE STRING "Sanitizer for every target: address, undefined or thread")
if (UT_SANITIZE)
  if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    if (NOT UT_SANITIZE STREQUAL "address")
      message(FATAL_ERROR "UT_SANITIZE=${UT_SANITIZE}: MSVC-style drivers support only address")
    endif()
    add_compile_options(/fsanitize=address)
  else()
    set(_ut_san -fsanitize=${UT_SANITIZE})
    if (UT_SANITIZE STREQUAL "address")
      list(APPEND _ut_san -fno-omit-frame-pointer)
    elseif (UT_SANITIZE STREQUAL "undefined")
      list(APPEND _ut_san -fno-sanitize-recover=undefined)
    endif()
    add_compile_options(${_ut_san})
    add_link_options(${_ut_san})
  endif()
endif()

include(CTest)
enable_testing()

# Tests on a shared library (plan 2026-12-16-tests-on-a-shared-library): with this
# on, every test executable links one DLL, ubertopo_tests_shared, made from the
# objects of UberTopo's and litestl's static libraries, instead of the libraries
# themselves. The libraries' debug info is then written once, not into each test's
# PDB. Windows (MSVC-style drivers) only, and by default only when UberTopo is the
# top-level project. OFF is the build as it was: same targets, same link lines.
if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" AND PROJECT_IS_TOP_LEVEL)
  set(_ut_tests_shared_default ON)
else()
  set(_ut_tests_shared_default OFF)
endif()
option(UT_TESTS_SHARED "Tests link one shared library of the libraries' objects, not the static libraries"
       ${_ut_tests_shared_default})
if (UT_TESTS_SHARED)
  if (NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR "UT_TESTS_SHARED needs an MSVC-style driver (cl or clang-cl); Linux can follow later")
  endif()
  if (CMAKE_VERSION VERSION_LESS 3.27)
    message(FATAL_ERROR "UT_TESTS_SHARED needs CMake 3.27 ($<COMPILE_ONLY:...>); this is ${CMAKE_VERSION}")
  endif()
endif()

# litestl (git submodule, DEC-003). Its own tests are built only on request
# (CI does, so litestl changes get the same configurations as UberTopo).
option(UT_LITESTL_TESTS "Also build and register litestl's own tests" OFF)
set(LITESTL_BUILD_TESTS ${UT_LITESTL_TESTS} CACHE BOOL "" FORCE)
# A host that builds UberTopo as a subproject may supply litestl itself.
if (NOT TARGET util)
  add_subdirectory(source/litestl)
endif()

# coredcc (plan 2026-11-29-delegated-undo §4): optional, for ubertopo_dcc only.
# UberTopo's flags above apply to coredcc too. COREDCC_LITESTL_SYSTEM must be OFF:
# litestl's targets export source/, and SYSTEM on them would hide warnings in every
# UberTopo header.
#
# Where coredcc comes from (OQ-4): UBERTOPO_COREDCC_DIR names a checkout to build
# against (a peer ../coredcc while developing both). Left empty, CMake clones
# UBERTOPO_COREDCC_REPO at UBERTOPO_COREDCC_TAG, the commit UberTopo is tested
# against; move the tag when UberTopo needs a newer coredcc. coredcc's own litestl
# submodule isn't cloned: UberTopo supplies litestl.
option(UBERTOPO_COREDCC "Build ubertopo_dcc and its tests against coredcc" OFF)
set(UBERTOPO_COREDCC_DIR "" CACHE PATH
    "A coredcc checkout to build against; empty clones UBERTOPO_COREDCC_REPO at UBERTOPO_COREDCC_TAG")
set(UBERTOPO_COREDCC_REPO "https://github.com/joeedh/coredcc.git" CACHE STRING "coredcc's git repository")
set(UBERTOPO_COREDCC_TAG "9359cccdc3493af22d7f379fffdd6910c5cfb7e2" CACHE STRING
    "The coredcc commit to clone when UBERTOPO_COREDCC_DIR is empty")
option(UBERTOPO_COREDCC_TESTS "Also build and register coredcc's own tests" OFF)
if (UBERTOPO_COREDCC)
  set(COREDCC_LITESTL_SYSTEM OFF CACHE BOOL "" FORCE)
  set(COREDCC_BUILD_TESTS ${UBERTOPO_COREDCC_TESTS} CACHE BOOL "" FORCE)
  if (UBERTOPO_COREDCC_DIR)
    # a relative path is from UberTopo's source directory
    get_filename_component(_coredcc_dir "${UBERTOPO_COREDCC_DIR}" ABSOLUTE BASE_DIR "${PROJECT_SOURCE_DIR}")
    if (NOT EXISTS "${_coredcc_dir}/CMakeLists.txt")
      message(FATAL_ERROR "UBERTOPO_COREDCC_DIR (${_coredcc_dir}) isn't a coredcc checkout")
    endif()
    message(STATUS "coredcc: the checkout at ${_coredcc_dir}")
    add_subdirectory(${_coredcc_dir} ${CMAKE_BINARY_DIR}/coredcc)
  else()
    include(FetchContent)
    message(STATUS "coredcc: cloning ${UBERTOPO_COREDCC_REPO} at ${UBERTOPO_COREDCC_TAG}")
    FetchContent_Declare(coredcc
      GIT_REPOSITORY ${UBERTOPO_COREDCC_REPO}
      GIT_TAG ${UBERTOPO_COREDCC_TAG}
      GIT_SUBMODULES "")
    FetchContent_MakeAvailable(coredcc)
  endif()
endif()

# The push tier's build (docs/building.md, "Test tiers"): push CI configures with
# UT_BUILD_FULL_TIER=OFF and skips the programs only the full tier runs (every one of their
# tests is labelled long) and the benchmarks, which no test runs. The default builds everything,
# so a local tree can run either tier. A non-long test added to one of these programs fails push
# CI with "Could not find executable": take the program off this list.
option(UT_BUILD_FULL_TIER "Build the programs only the full test tier runs, and the benchmarks" ON)

add_subdirectory(source/ubertopo)

if (NOT UT_BUILD_FULL_TIER)
  set(_ut_full_only
    test_daylit_road test_edit_random test_road_place_large test_road_terrain test_tess_cache_road test_topo_determinism
    test_uv_gate ut_uvlab
    test_dcc_random test_dcc_tess_refresh # UBERTOPO_COREDCC
    # litestl's long suites (UT_LITESTL_TESTS)
    test_attr_model.cc_out test_attr_pool_model.cc_out test_predicates.cc_out
    test_solve_core_large.cc_out test_solve_ldlt_large.cc_out test_wideint.cc_out)
  get_directory_property(_ut_test_targets DIRECTORY source/ubertopo/tests BUILDSYSTEM_TARGETS)
  if (UT_LITESTL_TESTS)
    get_directory_property(_ut_litestl_targets DIRECTORY source/litestl/tests BUILDSYSTEM_TARGETS)
    list(APPEND _ut_test_targets ${_ut_litestl_targets})
  endif()
  foreach(t IN LISTS _ut_test_targets)
    if (t MATCHES "^bench_")
      list(APPEND _ut_full_only ${t})
    endif()
  endforeach()
  foreach(t IN LISTS _ut_full_only)
    if (TARGET ${t})
      set_target_properties(${t} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
  endforeach()
endif()
