# Debugging: Build and toolchain

Part of [the debugging guide](../debugging.md): compile and link errors, CMake, compiler differences, the shared test library.

## Determinism digest differs between gcc and clang
- **Symptom:** `test_determinism_digest` (litestl) passed with clang but failed with gcc,
  while every other suite, including the pinned hash and RNG goldens, passed on both.
- **Cause:** the test drew several random values inside a single call expression, e.g.
  `int64_3(rng(), rng(), rng())`. C++ leaves function-argument evaluation order
  unspecified: clang evaluates left to right and gcc right to left, so the generated
  inputs differed. The same applies to the operands of `+` and similar operators.
- **Fix / technique:** sequence every draw into a named local before use. Any code
  whose *output* must be deterministic (procedural generators, test corpora, digests)
  must never pull more than one value from a stateful RNG within one expression.
  Stateless keyed streams (`litestl::rng::Stream`) avoid the problem by design. The
  digest test caught this on purpose: always run it under both compilers.

## Undefined `litestl::platform::cpu_core_count()` when linking UberTopo tests
- **Symptom:** a test that linked `ubertopo_topo` failed to link with an undefined
  reference to `cpu_core_count()` from `task.cc`, although `platform` was listed among
  the dependencies.
- **Cause:** litestl's `platform` is an **OBJECT** library. CMake adds its objects only
  to targets that link it directly. When a static library (`ubertopo_topo`) linked it,
  the objects ended up inside that archive, which appears *before* `libutil.a` on the
  link line, so the single-pass linker had already passed them when `util` needed
  them.
- **Fix / technique:** `ut_test()` links `platform` into every test executable. Library
  targets don't list it. To diagnose this kind of failure, read the
  `LINK_LIBRARIES` line in `build.ninja` for the failing target.

## "Redefinition of `UniquePtr`" when a header includes `util/memory.h` twice
- **Symptom:** clang reported redefinitions of `shared_ptr`, `weak_ptr`, `UniquePtr` and `make_unique` from `util/memory.h` as soon as a second header (`attr/pool.h`) included it.
- **Cause:** litestl's `util/memory.h` had no `#pragma once`. Earlier code happened to include it only once per translation unit.
- **Fix / technique:** add the guard (done in P1b). When a litestl header produces redefinition errors, check its first line before suspecting include paths.

## `function_ref` from a const lambda does not compile
- **Symptom:** `reinterpret_cast from 'const (lambda) *' to 'void *' casts away
  qualifiers` in `litestl/util/function.h`, when a `const auto keep = [](...) {...};`
  was passed as an `AttrGroup::ColumnFilter`.
- **Cause:** litestl's `function_ref` stores a `void *` to the callable and does not
  accept const callables.
- **Fix / technique:** declare the lambda without `const` (`auto keep = ...`), or pass
  it as a temporary.

## A random test gives other numbers under MSVC than under clang

- **Symptom:** the same seed gives another model, so counts differ between presets (bench and test
  numbers of `csg_buildings.h`: 1543 and 1535 faces). It looks like nondeterminism of the engine.
- **Cause:** function arguments are evaluated in any order, so `f(len(1), len(2))` draws random
  numbers in different orders. Elements of a braced list are evaluated in order.
- **Technique:** in generators, one random draw per statement or list element. Compare the printed
  counts of both presets.

## MSVC C4661 on an explicit class instantiation

- **Symptom:** the gate's `msvc-asan` build fails with C4661, "no suitable definition
  provided for explicit template instantiation request", naming member functions of a
  class template. clang-cl builds the same code without a word.
- **Cause:** `template class X<T>;` in one `.cc` file asks for every member, but some are
  defined in another `.cc` file. MSVC warns for each one it can't see, and the gate treats
  warnings as failures. It happened with `FaceQuery` (W7–W9) and with `Treelets`, whose
  updates are in `treelets_update.cc` (W11a).
- **Fix / technique:** instantiate member by member in each file, for the members defined
  there (a macro per scalar type keeps it short), instead of one class instantiation.

## Only one compiler reports an undefined reference to a template's member function

- **Symptom:** `gcc-tsan-full` fails to link with "undefined reference to
  `Planner<geom::Lattice>::corner_of`" (2026-12-31). All other presets link and pass.
- **Cause:** the function is defined in one `.cc` file and called from another, without an explicit
  instantiation. It links only if the compiler happens to keep a copy in the file that defines it. If
  all calls there are inlined, there is none. That depends on the compiler, its flags and the type: only
  `Lattice` was missing, not `float` or `double`.
- **Fix:** instantiate it explicitly in the file that defines it, for each coordinate type.
- **Technique:** clang's `-Wundefined-func-template` names every call to a template function whose
  definition isn't visible, whatever is inlined. Each of these needs an explicit instantiation.
  `-fsyntax-only` is enough, so checking all library files takes under a minute.

## A test exits with 0xC0000409 and prints nothing

- **Symptom:** a test binary died with exit code -1073740791 (0xC0000409; Git Bash
  reports 127 or 139). It printed no stdout, though earlier tests had printed.
- **Cause:** `std::frexp(x, nullptr)`. The MSVC CRT validates the exponent pointer, and
  its invalid-parameter handler fails fast. That loses buffered stdout, and no assertion
  message is printed.
- **Fix / technique:** pass a real `int *`. To find such a crash, print progress markers
  to stderr (unbuffered). Remember that 0xC0000409 also covers CRT parameter checks,
  not only stack-buffer overruns.

## `compile_dcc_*` tests fail under gcc with a correct error

- **Symptom:** `compile_dcc_mutable_complex` and `compile_dcc_mutable_editor` fail under gcc, though
  their snippets do fail to compile.
- **Cause:** each test expects the snippet to fail with a given message, and that regex matched
  only clang's and MSVC's wording of the access error. gcc says "is private within this context".
- **Fix / technique:** the regex accepts gcc's wording too. Check a compile-fail test's error once by
  hand, since a regex can also match an unrelated error.

## A quoted include in a support header fails under gcc

- **Symptom:** `test_daylit_road` and `test_road_terrain` didn't build with gcc
  (`support/legacy_fixture.h: No such file or directory`, from `support/shape_hash.h`); MSVC
  and clang-cl built them.
- **Cause:** `shape_hash.h`, in `tests/support/`, included `"support/legacy_fixture.h"`.
  MSVC searches the directories of every open includer, so the path resolved from the test's
  directory; gcc searches only the header's own directory, then the `-I` paths.
- **Fix / technique:** a header includes a sibling by its own name (`"legacy_fixture.h"`).
  Windows builds can't catch this; build the tests with gcc (the `gcc-*` presets, in WSL).

## clang-cl fuses a*b+c despite /fp:precise

- **Symptom:** none yet; found by reading flags (forgedcc's S3, 2026-12-01). A build that
  enables FMA (`/arch:AVX2` and up) under clang-cl would round `a*b+c` once instead of
  twice, and deterministic results would differ from other builds.
- **Cause:** clang-cl's `/fp:precise` means `-ffp-model=precise`, which allows contraction
  (`-ffp-contract=on`). MSVC's own `/fp:precise` doesn't contract. With `/arch:AVX2`, a test
  file `double f(double a, double b, double c) { return a * b + c; }` compiled to one
  `vfmadd`.
- **Fix / technique:** clang-cl gets `/clang:-ffp-contract=off` in place of `/fp:precise`
  (UberTopo's `CMakeLists.txt`, and litestl's `attr`, `math` and tests). Its default model
  is precise already. The two flags together still disable contraction, but clang warns
  on every file (`-Woverriding-option`). To check a flag set, compile the test file with
  `/FAs` and count `vfmadd` in the listing; run clang-cl from PowerShell, since Git Bash
  rewrites `/O2` and the like into paths.

## clang-cl dies with "LLVM ERROR: out of memory" building coredcc

- **Symptom:** a fresh `UBERTOPO_COREDCC=ON` build fails in coredcc's `scene/` sources with `clang frontend command failed due to signal`, `LLVM ERROR: out of memory`, while instantiating binding structs (`Struct<coredcc::TransformModel>`).
- **Cause:** ninja's default parallelism, while other sessions build at the same time. Those translation units are heavy; nothing is wrong with the code.
- **Fix / technique:** rebuild with `cmake --build <dir> -j 6`. Seen 2026-12-03 in `build/sp3-rel`.

## An existing build keeps the old coredcc after the tag moves

- **Symptom:** after pulling a commit that moves `UBERTOPO_COREDCC_TAG` in the root
  `CMakeLists.txt`, an existing build directory fails with a missing coredcc header
  (for example `'coredcc/scene/active_attributes.h' file not found`). A fresh build
  directory works.
- **Cause:** the tag is a `CACHE STRING`, so the build directory's `CMakeCache.txt`
  keeps the old value, and FetchContent checks out the old commit in
  `_deps/coredcc-src`. Re-running CMake alone doesn't change a cached value.
- **Fix / technique:** reconfigure with the new tag:
  `cmake -S . -B <dir> -DUBERTOPO_COREDCC_TAG=<new sha>`. Check with
  `git -C <dir>/_deps/coredcc-src log -1`. Seen 2026-12-04 when the tag moved to
  c78209c.

## clang-cl fails with "The paging file is too small"

- **Symptom:** a build at `-j2` fails on a few objects with `clang frontend command
  failed due to signal` and `Couldn't execute program ... clang-cl.exe: The paging file
  is too small for this operation to complete. (0x5AF)`. The same sources compile on a
  rerun.
- **Cause:** Windows ran out of commit charge (RAM plus page file), not a compiler or
  source problem. It happens when another worktree's build, a long test sweep or a
  language server is using memory at the same time.
- **Fix / technique:** rerun the build with `-j1`, or after the other job finishes. Don't
  change the sources.

## A host with exceptions off can't build uv/api.cc

- **Symptom:** forgedcc's build (clang-cl, `-D_HAS_EXCEPTIONS=0 /EHs-c- /GR-`) failed in
  `uv/api.cc` with `cannot use 'try' with exceptions disabled`. UberTopo's own builds
  passed.
- **Cause:** UberTopo's presets build with exceptions on (`/EHsc`), and the two `unwrap`
  entry points wrap their bodies in `try` / `catch (...)` to return `Internal` (W17 §4.8).
- **Fix / technique:** `api.cc`'s `UT_UNWRAP_TRY` / `UT_UNWRAP_CATCH_ALL` become a plain
  block when neither `__cpp_exceptions` nor `_CPPUNWIND` is defined. To check a file under a
  host's flags without a second build tree, take its command from
  `compile_commands.json`, swap the flags, and add `/Zs` (syntax only). Seen 2026-12-13.

## A test on the shared test library hangs instead of failing (Debug)

- **Symptom:** with `UT_TESTS_SHARED=ON` in clang-cl Debug, many tests start and never finish.
  They use no CPU; `ctest` waits for its timeout (1800 s in the presets), so a full run takes
  hours. Run directly, one printed `litestl::attr registry: a different column class already
  owns this type key (f64x3)` and then sat there.
- **Cause:** that message is `add_or_die` (`attr/registry.h`) calling `abort()`. The Debug C runtime
  shows a modal "Microsoft Visual C++ Runtime Library" message box for `abort()`, even in a
  console program in a non-interactive session; the process waits for a click. It had no
  window you could see: `Get-Process <test> | Select MainWindowTitle` shows it. The abort is
  the plan's `class_tag` problem: the DLL registered the builtin columns with its `class_tag`
  address, and the test's own copy of `class_tag<Col>()` differs.
- **Fix:** every `ut_test` executable now compiles litestl's `tests/no_dialogs.cc` (the same
  start-up code coredcc uses): `SetErrorMode`, `_set_abort_behavior(0, _CALL_REPORTFAULT)` and
  the CRT report modes to stderr, so an abort prints its message and the test exits non-zero.
- **Technique (before the fix, or for a hang that isn't a CRT dialog):** run with
  `ctest --preset clang-cl-dbg --timeout 75`, so a test
  that opens the box fails in 75 s; a test that is slow and not hung (in Debug,
  `test_csg_repair` about 180 s and `test_uv_expect_pack` about 150 s) fails the same way, so rerun
  the timeouts one at a time. Seen 2026-12-16.

## A header-only test doesn't import the shared test library

- **Symptom:** the post-build import check failed `test_ident` ("doesn't import
  ubertopo_tests_shared.dll"), and the same check on `test_shared_sentinel` failed for want of
  litestl's allocator.
- **Cause:** a test whose code calls nothing in the library gets no import of the DLL from
  `lld-link` (`test_ident` includes only header-only `ident/`). One that calls the library
  but doesn't allocate doesn't import the allocator either.
- **Fix / technique:** `check_shared_imports.cmake` asks `llvm-nm` whether the test's own
  objects reference `litestl::alloc::alloc` and requires the import only then. The decorated
  name is `?alloc@0litestl@@YAPEAXPEBD_K@Z`: the `0` is a back reference to the name
  `alloc`, so searching for `alloc@alloc@litestl` finds nothing.

## ctest's compile_* tests rerun CMake

- **Symptom (avoided):** a baseline measured with `ctest` while CMakeLists.txt files were edited
  would have reconfigured the baseline tree with the new options half-way through.
- **Cause:** `compile_uv_role_*` run `cmake --build` on the tree, and ninja checks whether
  CMake's inputs changed first.
- **Technique:** don't edit CMake files while a ctest run on the tree you are measuring is in
  progress, or revert them first.

## A POST_BUILD command with | in an argument fails with "'C:' is not recognized"

- **Symptom:** every test link failed with `'C:' is not recognized as an internal or external
  command` and exit code 255 once each test had two objects (adding `no_dialogs.cc`). The link
  itself had succeeded; the failing part was the POST_BUILD import check.
- **Cause:** `-DOBJS=$<JOIN:$<TARGET_OBJECTS:t>,|>` put `|` in a command that ninja hands to
  `cmd.exe`, which reads it as a pipe. With one object there was no `|`.
- **Fix / technique:** join with `*`, which is neither a path character nor special to cmd.exe
  (`check_shared_imports.cmake` splits on it). Avoid `| & < > ^ %` in any argument built from a
  generator expression.

## UT_TESTS_SHARED fails to generate under Ninja Multi-Config

- **Symptom:** a host using a multi-config generator (forgedcc, Ninja Multi-Config) configured
  with `UT_TESTS_SHARED=ON` stopped at generate: "Evaluation file to be written multiple times
  with different content" for `ut_shared_manifest.json`. Our presets are single-config Ninja, so
  they never showed it.
- **Cause:** the symbol scan's manifest is written with `file(GENERATE)` and holds
  `$<TARGET_OBJECTS:...>`, whose paths differ per config. A multi-config generator evaluates it
  once per config, into the same file name.
- **Fix / technique:** put `$<CONFIG>` in the output name (`ut_shared_manifest_$<CONFIG>.json`)
  and in the `add_test` command, which `ctest -C <config>` resolves. Any `file(GENERATE)` whose
  content has a per-config generator expression needs a per-config name. To check, configure
  with `-G "Ninja Multi-Config"`.

## fatal error C1128 in a dcc test under MSVC ASan

- **Symptom:** "number of sections exceeded object file format limit" for `test_dcc_spatial.cc`,
  with `cl` and `/fsanitize=address` only. Since then it has also happened without ASan, in forgedcc's
  MSVC RelWithDebInfo build: `test_dcc_region.cc` and `test_dcc_serialize.cc` grew past the limit
  (forgedcc run 51741618669, UberTopo at 8045356).
- **Fix / technique:** `ut_test` gives `/bigobj` to every test that links `ubertopo_dcc`
  (`tests/CMakeLists.txt`). Before that each test was added to a list by hand after it first failed.
  The benchmarks `bench_dcc_*` are made without `ut_test` and need it too: they passed the limit at
  `1deab9a` (forgedcc run 51773492947).
- **How to spot it:** only MSVC (`cl`) builds fail; clang-cl and gcc have no such limit. UberTopo's
  own CI doesn't build the dcc tests with `cl`, so forgedcc's MSVC job is where it shows.

## check_shared_symbols fails after a library joins the shared test library

- **Symptom:** the Windows jobs with the shared test library fail with "1 data symbols defined in both a test and the
  shared library: `?digits@?1??hex@Hash128@...`", and name a test that nobody touched (`test_proc_text`, 2026-12-23).
- **Cause:** an inline function in a header with a `static` table (litestl's `Hash128::hex()`). Each program that calls
  it gets its own copy of the table. It showed only when an object of the shared library began to define it too.
- **Fix / technique:** let the test call a function of the library instead (here `proc::append_hash`). Locally, build
  all tests and run `ctest -R check_shared_symbols`; it needs every test's objects.
- **Quick check:** `grep -rn "\.hex()" source/ubertopo/tests` should find nothing outside `tests/dcc/`. It came back with
  `test_proc_grids` (2026-12-24).
- **When the symbol belongs to the standard library** (`_Isort_max`, 2026-12-28): it is a read-only constant of MSVC's
  `<algorithm>`, which a `std::sort` or `std::stable_sort` in one of our headers brings into every program. Add its name
  to the standard library's lines in `tools/shared_symbols_allow.txt`. Only the unoptimized `msvc-asan` jobs show it, so
  the same check passes locally with clang-cl.

## std::find over ids fails to compile with "static assertion failed: unexpected size"

- **Symptom:** clang-cl stops in MSVC's `<xutility>` with `static_assert(false, "unexpected size")`, from
  `std::_Find_vectorized<litestl::hash::Hash128, ...>`. The source line is an ordinary `std::find` over a
  `std::vector<ident::PersistentId>` (`tests/dcc/test_dcc_make.cc`, 2026-12-23).
- **Cause:** MSVC's STL sends `std::find` over trivially comparable elements to its vectorized search, which knows
  elements of 1, 2, 4 and 8 bytes only. A `PersistentId` (`Hash128`) is 16 bytes.
- **Fix / technique:** compare ids in a plain loop, or search a sorted container. The error names neither your file
  nor your line at first: look for the "in instantiation of" note below it.

## A hand-made clang-cl ASan program prints nothing and exits with 0xC0000139

- **Symptom:** a test compiled by hand with `clang-cl -fsanitize=address` (2026-12-23, `proc/`) prints nothing. In a
  batch file `if errorlevel 1` reports no failure, so it looks as if it had passed.
- **Cause:** Windows loads MSVC's `clang_rt.asan_dynamic-x86_64.dll`, which lacks functions that clang's code imports.
  The program never starts. Its exit code is negative as a signed number, which `if errorlevel 1` doesn't catch.
- **Fix / technique:** copy the DLL of the same name from `VC\Tools\Llvm\x64\lib\clang\<version>\lib\windows` next to the
  program; putting that folder first in `PATH` was not enough. Print `%errorlevel%`, and check that the output is there.
  To link a `util.lib` built without ASan, also define `_DISABLE_VECTOR_ANNOTATION`, `_DISABLE_STRING_ANNOTATION` and
  `_DISABLE_OPTIONAL_ANNOTATION`.
