# test_dcc_plugin: the plugin in docs/plugins.md is compiled with UberTopo's build handler
# (dcc/ts/plugin_build.ts), loaded, and run on a box. Plugins need a host that is a DLL, built
# with clang-cl in RelWithDebInfo, so elsewhere there is no such test. A host that has UberTopo
# as a subproject, such as forgedcc, tests plugins with its own image.
if (NOT PROJECT_IS_TOP_LEVEL OR NOT WIN32 OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
    OR NOT CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo" OR UT_SANITIZE OR CMAKE_VERSION VERSION_LESS 3.27)
  return()
endif()

# The image: ubertopo_dcc and coredcc_plugin with all they need, as objects, since only a DLL's
# own objects are exported (as ubertopo_tests_shared's).
set(_objs)
foreach(lib ubertopo_curves ubertopo_spatial ubertopo_topo ubertopo_ops ubertopo_uv
            platform util math attr predicates detmath solve binding binding_generators io lz4
            coredcc_base coredcc_props coredcc_lib coredcc_parse coredcc_api coredcc_command coredcc_plugin
            coredcc_bvh coredcc_draw coredcc_scene coredcc_mikktspace)
  list(APPEND _objs $<TARGET_OBJECTS:${lib}>)
endforeach()
add_library(ut_plugin_image SHARED image.cc ${_objs})
target_link_libraries(ut_plugin_image PRIVATE $<COMPILE_ONLY:ubertopo_dcc> $<COMPILE_ONLY:coredcc_plugin>)
set_target_properties(ut_plugin_image PROPERTIES
  WINDOWS_EXPORT_ALL_SYMBOLS ON
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
coredcc_plugin_host(ut_plugin_image FLAGS_FROM ut_plugin_image image.cc)
get_property(_description TARGET ut_plugin_image PROPERTY COREDCC_PLUGIN_HOST_DESCRIPTION)
if (NOT _description)
  return()
endif()

add_executable(test_dcc_plugin_host main.cc ${PROJECT_SOURCE_DIR}/source/litestl/tests/no_dialogs.cc)
target_link_libraries(test_dcc_plugin_host PRIVATE ut_plugin_image)
target_include_directories(test_dcc_plugin_host PRIVATE ${PROJECT_SOURCE_DIR}/source)
add_dependencies(ut_dcc_tests test_dcc_plugin_host)

add_test(NAME test_dcc_plugin COMMAND ${COREDCC_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/plugin.test.ts)
set_tests_properties(test_dcc_plugin PROPERTIES LABELS dcc TIMEOUT 300 PROCESSORS 2 ENVIRONMENT
  "PLUGIN_BUILD=${coredcc_SOURCE_DIR}/source/coredcc/bind/ts/plugin_build/index.ts;PLUGIN_DESCRIPTION=${_description};PLUGIN_HOST=$<TARGET_FILE:test_dcc_plugin_host>;PLUGIN_OUT=${CMAKE_CURRENT_BINARY_DIR}/out")
