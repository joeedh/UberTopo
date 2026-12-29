# Tests on a DLL with coredcc in it (docs/building.md, "The shared test library"). Each test would otherwise have the debug
# info of all libraries in its own PDB, about 100 MB. A host that has UberTopo as a subproject, such as forgedcc, can
# use these functions for its own tests: they need only the targets they are given.
#
# ubertopo_tests_shared (CMakeLists.txt) is another DLL, without coredcc, which exports every symbol. With MSVC that is
# too many here (93,000 on 2026-12-29): tools/test_dll_exports.mjs leaves out most inline functions and templates.
set_property(GLOBAL PROPERTY UT_TEST_DLL_DIR "${CMAKE_CURRENT_LIST_DIR}")
find_program(UT_NODE node)

# ut_add_test_dll(<name> OUTPUT_DIRECTORY <dir> LIBRARIES <library>...)
# The DLL has the objects of the static and object libraries LIBRARIES and of all that they link. It links the rest (DLLs
# and system libraries) with the link options that they ask for. The static libraries stay as they are. Call it when the
# libraries have all that they link.
function(ut_add_test_dll name)
  cmake_parse_arguments(ARG "" "OUTPUT_DIRECTORY" "LIBRARIES" ${ARGN})
  get_property(_dir GLOBAL PROPERTY UT_TEST_DLL_DIR)
  set(_todo ${ARG_LIBRARIES})
  set(_seen)
  set(_members)
  set(_objects)
  set(_links)
  set(_options)
  while (_todo)
    list(POP_FRONT _todo _item)
    if (_item MATCHES "^\\$<LINK_ONLY:(.*)>$")
      set(_item "${CMAKE_MATCH_1}")
    endif()
    if (_item IN_LIST _seen)
      continue()
    endif()
    list(APPEND _seen "${_item}")
    if (NOT TARGET "${_item}")
      if (_item MATCHES "\\$<")
        message(FATAL_ERROR "ut_add_test_dll(${name}): can't follow the link item ${_item}")
      endif()
      list(APPEND _links "${_item}")
      continue()
    endif()
    get_target_property(_type ${_item} TYPE)
    if (_type MATCHES "^(STATIC|OBJECT)_LIBRARY$")
      list(APPEND _members ${_item})
      # coredcc can make a library of another target's objects.
      get_target_property(_compiled ${_item} COREDCC_OBJECTS)
      if (NOT _compiled)
        set(_compiled ${_item})
      endif()
      list(APPEND _objects "$<TARGET_OBJECTS:${_compiled}>")
    elseif (_type STREQUAL "INTERFACE_LIBRARY")
      list(APPEND _members ${_item})
    else()
      list(APPEND _links ${_item})
      continue()
    endif()
    # A static library's private dependencies are here too, as LINK_ONLY.
    get_target_property(_next ${_item} INTERFACE_LINK_LIBRARIES)
    if (_next)
      list(APPEND _todo ${_next})
    endif()
    get_target_property(_next ${_item} INTERFACE_LINK_OPTIONS)
    if (_next)
      list(APPEND _options ${_next})
    endif()
  endwhile()

  # EXCLUDE_FROM_ALL: built because the tests need it. It is beside them, so they find it.
  add_library(${name} SHARED EXCLUDE_FROM_ALL ${_objects})
  target_link_libraries(${name} PRIVATE ${_links})
  target_link_options(${name} PRIVATE ${_options})
  set_target_properties(${name} PROPERTIES LINKER_LANGUAGE CXX RUNTIME_OUTPUT_DIRECTORY "${ARG_OUTPUT_DIRECTORY}"
    UT_TEST_DLL_MEMBERS "${_members}")

  set(_list "${CMAKE_CURRENT_BINARY_DIR}/${name}_objects_$<CONFIG>.txt")
  set(_def "${CMAKE_CURRENT_BINARY_DIR}/${name}_$<CONFIG>.def")
  file(GENERATE OUTPUT "${_list}" CONTENT "$<JOIN:${_objects},\n>\n")
  set(_script "${_dir}/../../../tools/test_dll_exports.mjs")
  add_custom_command(TARGET ${name} PRE_LINK VERBATIM COMMAND "${UT_NODE}" "${_script}" "${_list}" "${_def}"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
  set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS "${_list}" "${_script}")
  target_link_options(${name} PRIVATE "LINKER:/DEF:${_def}")
endfunction()

# ut_link_test_dll(<executable> <dll> <library>...): links the DLL, and takes from the libraries, which must be in it,
# only what compiling needs. With one of them on its link line the test would have a second allocator and registry.
function(ut_link_test_dll exe dll)
  get_target_property(_members ${dll} UT_TEST_DLL_MEMBERS)
  foreach(_lib IN LISTS ARGN)
    if (NOT _lib IN_LIST _members)
      message(FATAL_ERROR "${exe} links ${_lib}, which isn't in ${dll}")
    endif()
    target_link_libraries(${exe} PRIVATE $<COMPILE_ONLY:${_lib}>)
  endforeach()
  # A group's executable comes here once for each of its test files.
  get_target_property(_tests ${dll} UT_TEST_DLL_TESTS)
  if (exe IN_LIST _tests)
    return()
  endif()
  target_link_libraries(${exe} PRIVATE ${dll})
  set_property(TARGET ${dll} APPEND PROPERTY UT_TEST_DLL_TESTS ${exe})
  if (UT_LLVM_READOBJ)
    set(_dump "${UT_LLVM_READOBJ}")
  elseif (UT_DUMPBIN)
    set(_dump "${UT_DUMPBIN}")
  else()
    return()
  endif()
  ut_check_imports(${exe} ${dll} "${_dump}")
endfunction()

# ut_check_imports(<executable> <dll> <llvm-readobj or dumpbin>): after each link, looks whether the executable takes
# litestl's allocator from the DLL. The objects are listed in a file: a group of tests has too many for a command line.
function(ut_check_imports exe dll dump)
  get_property(_dir GLOBAL PROPERTY UT_TEST_DLL_DIR)
  set(_list "${CMAKE_CURRENT_BINARY_DIR}/test_groups/${exe}_objects_$<CONFIG>.txt")
  file(GENERATE OUTPUT "${_list}" CONTENT "$<JOIN:$<TARGET_OBJECTS:${exe}>,\n>\n")
  add_custom_command(TARGET ${exe} POST_BUILD VERBATIM
    COMMAND ${CMAKE_COMMAND} "-DDUMP=${dump}" "-DNM=${UT_LLVM_NM}" "-DOBJS=${_list}"
            "-DEXE=$<TARGET_FILE:${exe}>" "-DDLL=$<TARGET_FILE_NAME:${dll}>" -P "${_dir}/check_shared_imports.cmake")
endfunction()

# ut_scan_test_dll(<test name> <dll>): adds the symbol scan (tools/scan_shared_symbols.mjs) of the DLL and the tests that
# link it. Call it after the last of them. It needs llvm-nm.
function(ut_scan_test_dll test dll)
  if (NOT UT_LLVM_NM)
    message(WARNING "${test}: no llvm-nm, so the symbol scan of ${dll} isn't a test")
    return()
  endif()
  get_property(_dir GLOBAL PROPERTY UT_TEST_DLL_DIR)
  get_target_property(_tests ${dll} UT_TEST_DLL_TESTS)
  set(_json)
  foreach(_t IN LISTS _tests)
    list(APPEND _json "\"${_t}\":[\"$<JOIN:$<TARGET_OBJECTS:${_t}>,\"$<COMMA>\">\"]")
  endforeach()
  list(JOIN _json "," _json)
  get_target_property(_objects ${dll} SOURCES)
  set(_manifest "${CMAKE_CURRENT_BINARY_DIR}/${dll}_manifest_$<CONFIG>.json")
  file(GENERATE OUTPUT "${_manifest}"
    CONTENT "{\"dll\":[\"$<JOIN:${_objects},\"$<COMMA>\">\"],\"tests\":{${_json}}}\n")
  add_test(NAME ${test} COMMAND "${UT_NODE}" "${_dir}/../../../tools/scan_shared_symbols.mjs" "${_manifest}" "${UT_LLVM_NM}")
endfunction()
