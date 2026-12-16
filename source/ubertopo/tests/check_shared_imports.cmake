# Post-build check of a test linked to the shared test library (UT_TESTS_SHARED):
# a test whose objects call litestl's allocator must import it from the DLL. One
# that calls it and doesn't import it carries its own copy of the allocator and
# leak tracker, which is wrong here. (A test that calls nothing in the library,
# such as test_ident, imports nothing from the DLL, and that is fine.) Run by a
# POST_BUILD step:
#   cmake -DDUMP=<llvm-readobj|dumpbin> -DNM=<llvm-nm or empty> -DOBJS=<objects, * separated: cmd.exe reads | as a pipe>
#         -DEXE=<test.exe> -DDLL=<dll file name> -P check_shared_imports.cmake

# ?alloc@0litestl@@YAPEAXPEBD_K@Z: litestl::alloc::alloc(const char *, size_t), the 0 a
# back reference to the name "alloc" (dumpbin prints the same decoration)
set(_alloc_re "alloc@0litestl@@|alloc@alloc@litestl@@")

get_filename_component(_dump_name "${DUMP}" NAME_WE)
if (_dump_name STREQUAL "dumpbin")
  set(_dump_args /nologo /imports)
else()
  set(_dump_args --coff-imports)
endif()
execute_process(COMMAND "${DUMP}" ${_dump_args} "${EXE}"
  OUTPUT_VARIABLE _out ERROR_VARIABLE _err RESULT_VARIABLE _rc)
if (NOT _rc EQUAL 0)
  message(FATAL_ERROR "${DUMP} failed on ${EXE}: ${_err}")
endif()

set(_calls_alloc FALSE)
if (NM)
  string(REPLACE "*" ";" _objs "${OBJS}")
  execute_process(COMMAND "${NM}" --undefined-only --extern-only ${_objs}
    OUTPUT_VARIABLE _nm_out ERROR_VARIABLE _err RESULT_VARIABLE _rc)
  if (NOT _rc EQUAL 0)
    message(FATAL_ERROR "${NM} failed on ${OBJS}: ${_err}")
  endif()
  if (_nm_out MATCHES "${_alloc_re}")
    set(_calls_alloc TRUE)
  endif()
endif()

if (_calls_alloc AND NOT _out MATCHES "${_alloc_re}")
  message(FATAL_ERROR "${EXE} calls litestl::alloc::alloc but doesn't import it from ${DLL}: it carries its own allocator")
endif()
