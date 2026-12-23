# A static check (DEC-027): UberTopo runs without coredcc, so only dcc/ and its
# tests (tests/dcc/) include coredcc headers. It reads #include lines, so a
# comment that mentions coredcc is fine.
#
#   cmake -DROOT=<repo>/source/ubertopo -P check_coredcc_includes.cmake

file(GLOB_RECURSE files "${ROOT}/*.h" "${ROOT}/*.hpp" "${ROOT}/*.inl" "${ROOT}/*.cc" "${ROOT}/*.cpp")
list(LENGTH files count)
if(count EQUAL 0)
  message(FATAL_ERROR "no sources under '${ROOT}'")
endif()
set(bad "")
foreach(f IN LISTS files)
  file(RELATIVE_PATH rel "${ROOT}" "${f}")
  if(rel MATCHES "^(tests/)?dcc/")
    continue()
  endif()
  file(STRINGS "${f}" lines REGEX "^[ \t]*#[ \t]*include[ \t]*[<\"]([^>\"]*/)?coredcc/")
  if(lines)
    list(APPEND bad "${rel}: ${lines}")
  endif()
endforeach()
if(bad)
  list(JOIN bad "\n  " bad)
  message(FATAL_ERROR "only dcc/ and tests/dcc/ may include coredcc (DEC-027):\n  ${bad}")
endif()
