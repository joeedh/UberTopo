# Building and testing

Every configuration is a CMake workflow preset in `CMakePresets.json`. A
workflow preset configures, builds and runs ctest in one command:

```
cmake --workflow --preset <name>
```

On Windows, run CMake inside litestl's build environment, which applies vcvars64
from the newest Visual Studio (`cl`, `clang-cl`, CMake and Ninja):

```
node source/litestl/configureEnv.mjs cmake --workflow --preset clang-cl-rel
```

Build trees go to `build/<preset>/`, which git ignores.

## Configurations

| Preset | Host | Compiler, type | What it is for |
|---|---|---|---|
| `clang-rel` | Linux | clang, Release | the baseline |
| `gcc-rel` | Linux | gcc, Release | a second compiler and standard library |
| `clang-v3` | Linux | clang, Release, `-march=x86-64-v3` | AVX2 codegen; FMA stays off (`-ffp-contract=off`) |
| `clang-noint128` | Linux | clang, Release, `LITESTL_NO_INT128` | litestl's portable wide integers |
| `gcc-asan` | Linux | gcc, Debug, ASan | memory errors, with assertions on |
| `gcc-ubsan` | Linux | gcc, Debug, UBSan | undefined behaviour; the first report fails the test |
| `gcc-tsan` | Linux | gcc, RelWithDebInfo, TSan, `LITESTL_ATTR_CHECKS` | data races; attribute access checks |
| `clang-cl-rel` | Windows | clang-cl, Release | the local baseline |
| `clang-cl-dbg` | Windows | clang-cl, Debug | Debug PDBs and the Debug code paths (`LITESTL_WRITE_GUARD`); excludes the label `long`, so not part of `tools/check.mjs` |
| `msvc-rel` | Windows | MSVC, Release | a third compiler; no `__int128`; `UT_TESTS_SHARED=OFF`, so the tests still link the static libraries as hosts do |
| `msvc-asan` | Windows | MSVC, RelWithDebInfo, ASan | memory errors locally |

- **Sanitizers** are set with the `UT_SANITIZE` cache variable (`address`,
  `undefined` or `thread`). It applies to every target, litestl included, because
  TSan needs every object instrumented. MSVC-style drivers support only `address`.
- **Test environment** comes from the test presets:
  - `LITESTL_TEST_NO_BREAK=1`: report every failure instead of trapping;
  - `LITESTL_TEST_SCALE_DIV=4` under the sanitizers: fewer randomized cases;
  - `UBSAN_OPTIONS=print_stacktrace=1` for UBSan.
  - the sanitizer presets (`gcc-asan`, `gcc-ubsan`, `gcc-tsan`, `msvc-asan`) exclude
    the ctest label `long`: under a sanitizer those tests outran the 90-minute CI job
    (UV plan W20, P7). The release presets run every test.
- **litestl's tests:** the Linux presets set `UT_LITESTL_TESTS=ON`, so litestl's
  own tests run in every Linux configuration too. The Windows presets leave it
  off. Its N-API conformance tests register only when the node-api headers have
  been fetched (`configureEnv.mjs --fetch-deps`), so they run in litestl's own CI.
- **Under MSVC-style drivers** (`cl`, `clang-cl`), the compile-fail and compile-ok
  tests are skipped (`tests/CMakeLists.txt`), so Windows runs 62 tests where
  Linux runs 67.

## Tests on a shared library (Windows)

Plan `plans/2026-12-16-tests-on-a-shared-library.md`. With `UT_TESTS_SHARED=ON` every test
executable links one DLL, `ubertopo_tests_shared`, instead of the static libraries, so the
libraries' debug info is written once and not into each test's PDB.

- **Default:** `ON` for MSVC-style drivers when UberTopo is the top-level project, `OFF`
  otherwise. `-DUT_TESTS_SHARED=OFF` is the build as it was: the same targets and link lines.
  Needs CMake 3.27 (`$<COMPILE_ONLY:...>`).
- **The DLL** is made from `$<TARGET_OBJECTS:...>` of UberTopo's static libraries, the test-support
  libraries and litestl's, with every symbol exported (`WINDOWS_EXPORT_ALL_SYMBOLS`). The static
  libraries are unchanged. It sits beside the tests, so they find it. It is `EXCLUDE_FROM_ALL`,
  built because the tests need it.
- **Checks:** a configure-time error if a test would link a member library besides the DLL; a
  post-build step per test that it imports litestl's allocator from the DLL; the ctest
  `check_shared_symbols` (`tools/scan_shared_symbols.mjs`, allowlist
  `tools/shared_symbols_allow.txt`), which fails on a data symbol defined in both a test's objects
  and the DLL's; and `test_shared_sentinel`.
- **Stay static:** the `dcc/` tests (with all their libraries), the benchmarks, `ut_uvlab` and the
  compile-fail and compile-ok tests.
- **`msvc-rel` sets it `OFF`**, so the static link that hosts use stays tested; the other Windows
  presets use the DLL.
- **Debug:** every test executable compiles litestl's `tests/no_dialogs.cc`, so a CRT `abort()`
  or assert prints to stderr and fails the test instead of opening a modal box that hangs it
  (`debugging.md`).
- **litestl:** the DLL needs litestl's per-module statics made one per process (the type key by
  name, the task pool and its thread-locals, `attr::next_version`). That is a litestl change not
  yet on litestl's master; until it is, the submodule pointer is at coredcc's unpushed draft.

## coredcc (optional)

`ubertopo_dcc` (plan `plans/2026-11-29-delegated-undo.md`) builds against a coredcc
checkout. No preset turns it on: pass the cache variables to any configure.

```
node source/litestl/configureEnv.mjs cmake --preset clang-cl-rel -B build/dcc-clang-cl-rel ^
  -DUBERTOPO_COREDCC=ON -DUBERTOPO_COREDCC_TESTS=ON
```

- `UBERTOPO_COREDCC=ON` adds coredcc as a subproject, built with UberTopo's flags
  (`/fp:precise` or `-ffp-contract=off`, exceptions on), and adds `ubertopo_dcc` and the
  `tests/dcc/` tests.
- `UBERTOPO_COREDCC_DIR` names a coredcc checkout to build against. Set it to the sibling
  checkout when developing both repos (`-DUBERTOPO_COREDCC_DIR=../coredcc`, resolved from
  UberTopo's source directory).
- Left empty, CMake clones `UBERTOPO_COREDCC_REPO` at `UBERTOPO_COREDCC_TAG`, the coredcc
  commit UberTopo is tested against, into the build tree (`_deps/coredcc-src`). coredcc's
  own litestl submodule isn't cloned. Move the tag when UberTopo needs a newer coredcc.
- `UBERTOPO_COREDCC_TESTS=ON` also builds and registers coredcc's own tests.
- coredcc uses UberTopo's litestl. UberTopo sets `COREDCC_LITESTL_SYSTEM=OFF`, so that
  UberTopo's `source/` stays an ordinary `-I` and its warnings stay visible. As a result,
  coredcc's `/W4` translation units print about 90 distinct warnings from litestl's
  headers. None are in UberTopo's sources, which `tools/check.mjs` counts.

## The local check

```
node tools/check.mjs [--clean] [preset...]
```

- It runs workflow presets one after another, by default `clang-cl-rel` and
  `msvc-asan` on Windows.
- **Output:** one line per preset, giving the result, ctest's summary, the
  number of distinct warnings in UberTopo's own sources, and the time. The full
  output goes to `build/<preset>.log`.
- **Exit status:** non-zero if any preset fails or warns.
- **`--clean`** deletes each build directory first. Use it for a phase gate,
  because an incremental build only reports warnings for the files it
  recompiles.
- litestl's own warnings aren't counted. `cl` reports `C4068` (unknown
  `#pragma STDC`) from `predicates/expansion.h`.

## CI

`.github/workflows/ci.yml` runs every preset: the seven Linux ones on
`ubuntu-24.04` and the three Windows ones on `windows-latest`.

- **Triggers:** a push to any branch, pull requests to `master`, or by hand.
- A newer push to the same ref cancels the run in progress.
- On failure, a job uploads `LastTest.log`.
- **The litestl submodule:** CI fetches the pinned commit from
  github.com/joeedh/litestl, so a litestl commit must be pushed before an
  UberTopo commit that points to it.
- **TSan:** the job sets `vm.mmap_rnd_bits=28`. gcc's TSan runtime can't map its
  shadow memory with the runner kernel's 32 bits of mmap randomisation.
- **Compiler versions:** Ubuntu 24.04 has gcc 13 and clang 18. `g++-14` is also
  installed on the image, if a newer gcc is ever needed.

## When a phase is done

- `node tools/check.mjs --clean` passes locally.
- CI is green on the pushed branch, in all ten configurations.
- Branches are pushed by, or at the request of, the owner. Until CI has run,
  phase notes say "local check passed; CI pending".
