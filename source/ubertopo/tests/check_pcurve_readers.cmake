# A static check (plan P4c §5.3): pcurves are read as geometry only through
# coedge_pcurve (topo/coedge_pcurve.h), which knows that a heightfield face's
# pcurves are implicit. The files below name .c.pcurve directly because they
# only copy, compare or carry refs; any other source that does fails this test.
#
#   cmake -DROOT=<repo>/source/ubertopo -P check_pcurve_readers.cmake

set(allowed
  topo/coedge_pcurve.h                 # the helper itself
  topo/schema.h                        # the column's declaration
  topo/remap.h                         # its remap rule
  topo/io_detail.h                     # legacy schemas
  topo/io_legacy.cc                    # legacy reads
  topo/geom_store.cc                   # the accept rule
  topo/edit/editor_impl_curves.h       # the writers
  topo/edit/editor_impl_vertex_edge.h  # split copies the ref, join compares refs
  shape/body/body_curves.cc                 # a body's lines: writes and copies the refs, turns an entry around
)

file(GLOB_RECURSE files "${ROOT}/*.h" "${ROOT}/*.cc")
set(bad "")
foreach(f IN LISTS files)
  file(RELATIVE_PATH rel "${ROOT}" "${f}")
  if(rel MATCHES "^tests/")
    continue()
  endif()
  file(READ "${f}" text)
  string(FIND "${text}" ".c.pcurve\"" pos)
  if(pos GREATER -1)
    list(FIND allowed "${rel}" i)
    if(i EQUAL -1)
      list(APPEND bad "${rel}")
    endif()
  endif()
endforeach()
if(bad)
  message(FATAL_ERROR "these files read .c.pcurve directly; use coedge_pcurve: ${bad}")
endif()
message(STATUS "pcurve readers: ok")
