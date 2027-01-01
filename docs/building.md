# Building and testing

Every configuration is a CMake workflow preset in `CMakePresets.json`. A
workflow preset configures, builds and runs ctest in one command:

```
cmake --workflow --preset <name>
```

Each preset `<name>` runs the **push tier** of the tests. `<name>-full` runs the **full tier** in
the same build tree (see "Test tiers").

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
| `gcc-dcc` | Linux | gcc, Release, `UBERTOPO_COREDCC` | `dcc/` against the pinned coredcc: builds and runs only the tests labelled `dcc` |
| `clang-v3` | Linux | clang, Release, `-march=x86-64-v3` | AVX2 codegen; FMA stays off (`-ffp-contract=off`) |
| `clang-noint128` | Linux | clang, Release, `LITESTL_NO_INT128` | litestl's portable wide integers |
| `gcc-asan` | Linux | gcc, Debug, ASan | memory errors, with assertions on |
| `gcc-ubsan` | Linux | gcc, Debug, UBSan | undefined behaviour; the first report fails the test |
| `gcc-tsan` | Linux | gcc, RelWithDebInfo, TSan, `LITESTL_ATTR_CHECKS` | data races; attribute access checks |
| `clang-cl-rel` | Windows | clang-cl, Release | the local baseline |
| `clang-cl-dbg` | Windows | clang-cl, Debug | Debug PDBs and the Debug code paths (`LITESTL_WRITE_GUARD`); excludes the label `long` and has no `-full` preset, so not part of `tools/check.mjs` |
| `msvc-rel` | Windows | MSVC, Release | a third compiler; no `__int128`; `UT_TESTS_SHARED=OFF`, so the tests still link the static libraries as hosts do |
| `msvc-asan` | Windows | MSVC, RelWithDebInfo, ASan | memory errors locally |

- **Sanitizers** are set with the `UT_SANITIZE` cache variable (`address`,
  `undefined` or `thread`). It applies to every target, litestl included, because
  TSan needs every object instrumented. MSVC-style drivers support only `address`.
- **Test environment** comes from the test presets:
  - `LITESTL_TEST_NO_BREAK=1`: report every failure instead of trapping;
  - `LITESTL_TEST_SCALE_DIV=4` under the sanitizers: fewer randomized cases;
  - `UBSAN_OPTIONS=print_stacktrace=1` for UBSan.
  - the ctest label filters and the JUnit file (`build/<preset>/ctest-junit.xml`) are
    described in "Test tiers".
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
- **The `dcc/` tests and benchmarks** link a DLL of their own, `ubertopo_dcc_tests_shared`, which has coredcc in it too
  (`tests/test_dll.cmake`; a host can make such a DLL for its tests with the same functions).
  - With MSVC all symbols would be 93,000, over the 65,535 that a DLL can export. `tools/test_dll_exports.mjs` leaves out
    inline functions and most template instances, which each test compiles for itself.
  - An unresolved symbol in a test, though a library has it: the rules in that script leave it out.
  - Its symbol scan is the ctest `check_dcc_shared_symbols`.
- **Stay static:** the other benchmarks, `ut_uvlab` and the compile-fail and compile-ok tests.
- **`msvc-rel` sets it `OFF`**, so the static link that hosts use stays tested; the other Windows
  presets use the DLL.
- **Debug:** every test executable compiles litestl's `tests/no_dialogs.cc`, so a CRT `abort()`
  or assert prints to stderr and fails the test instead of opening a modal box that hangs it
  (`debugging.md`).
- **litestl:** the DLL needs litestl's per-module statics made one per process (the type key by
  name, the task pool and its thread-locals, `attr::next_version`). litestl's master does not have that change yet,
  so for now the submodule pointer refers to coredcc's unpushed draft.

## coredcc (optional)

`ubertopo_dcc` (plan `plans/2026-11-29-delegated-undo.md`) builds against a coredcc
checkout. The Linux preset `gcc-dcc` turns it on, and CI runs that. For another
configuration, pass the cache variables to its configure.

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
- `test_dcc_plugin` compiles and runs the example in [plugins.md](plugins.md). It exists only where coredcc can load
  plugins: on Windows, with clang-cl and `CMAKE_BUILD_TYPE=RelWithDebInfo`, which no CI preset has.
- `UBERTOPO_COREDCC_TESTS=ON` also builds and registers coredcc's own tests.
- coredcc uses UberTopo's litestl. UberTopo sets `COREDCC_LITESTL_SYSTEM=OFF`, so that
  UberTopo's `source/` stays an ordinary `-I` and its warnings stay visible. As a result,
  coredcc's `/W4` translation units print about 90 distinct warnings from litestl's
  headers. None are in UberTopo's sources, which `tools/check.mjs` counts.

## Test executables

Tests are linked into one executable for each group (`ut_tests_<group>`, 21 in all), not one each, because linking and the
debug files of 300 programs took more time and disk than running them.
- A test is still a file with its own `main` and its own ctest name; `ut_test(<file.cc> <group> [libraries…])` puts it in a group.
  ctest runs `<executable> <test> [arguments]`, so each test has its own process.
- Without arguments an executable lists its tests. To build what one ctest needs, build its group.
- Tests under `tests/dcc/` are in groups of their own (`ut_tests_dcc_*`), the only ones that link coredcc.
- `test_dcc_guard` is alone in `ut_tests_dcc_guard`, because it is built in Debug.

## Test tiers

Plan `plans/2026-12-20-ci-test-budget.md`. **Each push CI job must take at most 4 minutes**,
build included. Tests too slow for that carry a ctest label and run in the
**full tier**, which a scheduled workflow runs four times a day.

| Label | Push tier (`<name>`, `ci.yml`) | Full tier (`<name>-full`, `ci-full.yml`) |
|---|---|---|
| none | every preset | every preset |
| `san_slow` | release presets only | every preset |
| `long` | none | release presets only (under a sanitizer these outran the 90-minute job; UV plan W20, P7) |

- **`long`:** the UV `_long` tests, `test_daylit_road` and its gate,
  `test_road_terrain`, `test_edit_random`, `test_topo_determinism`, `test_uv_fallback_sweep`,
  `test_uv_gate`, the `dcc` random tests, and litestl's heavy randomized suites (litestl's
  `test_long`).
- **`san_slow`:** tests that are cheap in Release but take 30–850 s each under a sanitizer. They
  are set in one list in `source/ubertopo/tests/CMakeLists.txt`. litestl's `test_solve_*` belong
  here too, but their `add_test` is in litestl's directory, so the sanitized push presets skip
  them by name instead.
- **Samples (since 2026-12-29):** the random and swept `long` tests run a sample by default: every Nth case, or fewer
  rounds, always the same ones. The full tier is meant to take a few minutes, not hours. `ut_test_sweep` in
  `tests/CMakeLists.txt` names both forms, `SAMPLE` and `WHOLE`.
  - **`-DUT_WHOLE_SWEEPS=ON` registers the whole sweeps instead,** and ten tests that exist only there
    (`ut_test_whole`: the large terrain proof, stand masks, stand record and stand document, `test_road_place_large`,
    `test_tess_cache_road`, `test_dcc_tess_refresh`, and `test_road_apron_whole`, `test_small_site_checks_whole` and
    `test_small_site_roads_whole`, which have all cases of the tests that every push runs with a few). The short sweeps of six UV methods (`test_uv_expect_lscm` and
    others) run every fourth case otherwise (`UT_SAMPLE_OF_<test>`). No workflow sets it. Run them so after
    a change to the code they cover (the table below), as a sample can miss what a sweep finds.
  - By hand, one test of a group: `<executable> <test> [arguments]`, for example `ut_tests_long test_daylit_road --whole`,
    `ut_tests_uv test_uv_expect_pack --times`. The options are in each test's opening comment.
  - `test_daylit_road` checks the plan and the coarse mesh in `Lattice` against its pinned hashes; `--whole` adds
    `double`, the ray checks and the coarsest mesh. `test_edit_random --whole` runs every validation mode on every seed.
- **Budget report:** both workflows run `tools/ci_budget.mjs` on ctest's JUnit file after the
  tests. It prints the wall time and the 10 slowest tests to the log and the job summary. In
  push CI it adds a warning annotation over 150 s, the tests' share of a 4-minute job (setup
  and a warm build take 30–90 s). It never fails a job.
- **Test order:** CI caches ctest's measured costs (`Testing/Temporary/CTestCostData.txt`) per
  preset and tier, so the slowest tests start first. The `san_slow` tests also have `COST 100`
  for a tree without that file.
- **Gates:** `test_uv_gate` and `test_daylit_road_quick` are ctest fixtures. When a gate fails,
  the tests that require it (the `long` UV tests, `test_daylit_road`, `test_tess_cache_road`)
  report "Not Run" and ctest exits non-zero, so the first failure in the log is the gate.
  - Both gates carry `long`, so a preset that excludes `long` excludes them with the tests they guard.
  - They save time only on a broken tree: a green run pays a few seconds for them.
  - A new known failure in a UV family test must also go into `test_uv_gate.cc`, or the two disagree.
  - `test_daylit_road_quick` covers only the fitter and reprofiler. Widen it if a break gets past it.
- **A new or grown test that pushes a job over budget** gets `long` (slow everywhere) or
  `san_slow` (slow only under a sanitizer), with its measured time in the comment or the commit.
  Read the budget report to find it.

- **The push build** configures with `-DUT_BUILD_FULL_TIER=OFF`. That leaves out of `all`:
  - the programs that only `long` tests run (`test_daylit_road`, `test_uv_gate`, litestl's
    long suites and the rest);
  - the benchmarks, which no test runs;
  - `ut_uvlab`.

  Together these are about 11% of the compile time. The list is in the top-level
  `CMakeLists.txt`. The option defaults to `ON`, so a local tree builds everything and can run
  either tier.

### Compiler cache

Both workflows compile through **ccache** (`CMAKE_<LANG>_COMPILER_LAUNCHER`):
- Linux installs it from apt; Windows downloads ccache's release zip.
- Its directory, `.ccache` in the workspace (at most 1 GB), is kept with `actions/cache` under
  `ccache-<preset>-<run>`, and restored from the newest entry for that preset.
- `ci.yml` and `ci-full.yml` share it: same flags, and the full build is a superset.
- **Saving:** after the build, a job evicts the entries it didn't use (a hit refreshes an entry's
  time; checked with ccache 4.9), and it saves the cache only when something missed. The save
  also runs on a cancelled job, so an interrupted cold build keeps what it compiled. Feature
  branches can restore master's caches, but master can't restore theirs.
- `compiler_check=content` (so a runner-image update doesn't miss everything) and depend mode
  (no separate preprocessor run on a miss).
- **`check_shared_symbols`** (Windows, `UT_TESTS_SHARED`) skips the tests the push build leaves
  out, and prints them.
- **MSVC:** with a launcher, Debug and RelWithDebInfo embed debug info in each object (`/Z7`,
  policy CMP0141 in the top-level `CMakeLists.txt`). `/Zi`'s shared PDB can't be cached. Local
  builds without a launcher are unchanged.
- To read the cache's performance, open the "Compiler cache statistics" step, which prints the hit rate. A job whose cache
  was evicted, or a change to a widely included header, compiles from scratch: 10–20 minutes,
  over budget.

### Running the full tier

Run the full-tier tests that bear on your change before you call the work done. Use one of
these:

- **Locally**, on an already-built tree. `-R` picks tests by name, `-L` by label:
  ```
  ctest --preset clang-rel-full -R "test_uv_expect_(lscm|abf)_long"
  ctest --preset clang-rel-full -L long
  ```
  Or run the whole tier with `node tools/check.mjs --full` (see "The local check").
- **On CI, by commit message:** push a commit whose message contains `[ci full]`. `ci-full.yml`
  then runs the whole full tier on that branch, in every configuration. This needs no Actions
  API access. The marker counts anywhere in the message, body included, so don't quote it in a
  commit that shouldn't trigger the full tier.
- **On CI, by dispatch**, where the GitHub API allows it (agent sessions may be refused):
  ```
  gh api -X POST repos/joeedh/ubertopo/actions/workflows/ci-full.yml/dispatches \
    -f ref=<branch> -f 'inputs[tests]=daylit' -f 'inputs[windows_presets]=[]'
  ```
  The inputs are `linux_presets` and `windows_presets` (JSON lists of preset names without
  `-full`; empty means all and `[]` means none) and `tests` (a ctest `-R` regex; empty runs the
  whole tier). A regex that matches nothing in a configuration passes there; litestl's tests,
  for example, aren't built on Windows.

With `UT_WHOLE_SWEEPS=ON`, in Release on a CI runner, `test_daylit_road --whole` and the eight
`test_uv_*_long` tests take 10–20 minutes each. As samples each takes under a minute or so.

| If you changed | Run at least |
|---|---|
| `uv/`, `solve/` (litestl), UV tests or data | `-R "^test_uv_.*_long$\|test_uv_fallback_sweep\|test_tess_overlay_long"`, and `-L san_slow -R uv` under `gcc-asan-full` |
| `gen/daylit*`, `curves/` daylighting, heightfields, `topo/` validation | `-R "daylit\|tess_cache_road\|road_terrain"` |
| `gen/road/mouth/`, `gen/road/keep_clear.cc`, `terrain.level_along`, or the `small_site` graph | `-R "road_apron\|small_site"`, with `UT_WHOLE_SWEEPS` |
| `edit/`, undo, IDs, determinism | `-R "test_edit_random\|test_topo_determinism"` |
| `geom/tri_distance.h`, `geom/tri_meet.h`, `topo/query/` clearance | `-R "test_tri_distance_long\|test_clearance_long"` |
| `topo/query/` thickness, `nearest.h` | `-R "test_thickness\|test_clearance"` (all push tier so far) |
| `topo/query/` overlap, `filled.h`, `nearest.h` | `-R "test_overlap"` |
| `ops/chamfer/`, `Editor::set_side_regions` | `-R "test_ops_chamfer\|test_edit_side_regions"` with `-DUT_WHOLE_SWEEPS=ON` (about 20 minutes in Release one after the other, estimated; the long sweep has 16 parts that can run at the same time), and `-R test_dcc_chamfer` in a tree with coredcc on |
| `csg/` | `-R test_csg_` under `gcc-asan-full` (the CSG tests are `san_slow`) |
| `implicit/`, `shape/implicit/` | `-R test_implicit_` with `-DUT_WHOLE_SWEEPS=ON` (about 11 minutes in Release) |
| `dcc/`, the coredcc pin | `ctest --preset gcc-dcc-full`, or `-L dcc` in a local tree with coredcc on |
| `spatial/`, `topo/face_bvh*`, `topo/query/` face queries, `topo/edit/editor_bvh.h` | `-R "test_treelets\|test_bvh\|test_batch\|test_spans\|test_locate\|test_edit_bvh"` |
| litestl containers, hashing, wide integers, predicates | `-L long -R "\.cc_out$"` |

### Is master green on the full tier?

The scheduled runs show only in the Actions tab, and GitHub emails a failure only to whoever
last edited the cron. Check the latest runs before relying on master:

```
gh api "repos/joeedh/ubertopo/actions/workflows/ci-full.yml/runs?branch=master&per_page=5" \
  --jq '.workflow_runs[] | "\(.event) \(.head_sha[0:7]) \(.status) \(.conclusion) \(.html_url)"'
```

Every push also creates a `CI full` run that is skipped unless the commit message contains
`[ci full]`. Read the `event` column: `schedule` rows are the scheduled runs.

## The local check

```
node tools/check.mjs [--clean] [--full] [preset...]
```

- It runs workflow presets one after another, by default `clang-cl-rel` and
  `msvc-asan` on Windows.
- **Output:** one line per preset, giving the result, ctest's summary, the
  number of distinct warnings in UberTopo's own sources, and the time. The full
  output goes to `build/<preset>.log`.
- **Exit status:** non-zero if any preset fails or warns.
- **`--full`** runs each preset's full test tier (`<name>-full`) in the same build tree,
  logging to `build/<name>-full.log`. A preset named `<name>-full` implies it.
- **`--clean`** deletes each build directory first. Use it for a phase gate,
  because an incremental build only reports warnings for the files it
  recompiles.
- litestl's own warnings aren't counted. `cl` reports `C4068` (unknown
  `#pragma STDC`) from `predicates/expansion.h`.

## CI

Two workflows run the same eleven configurations, the eight Linux ones on `ubuntu-24.04` and the
three Windows ones on `windows-latest`:

- **`.github/workflows/ci.yml`** runs the push tier: it configures `<name>` with
  `UT_BUILD_FULL_TIER=OFF`, then builds and runs `ctest --preset <name>`, as separate steps.
  - **Triggers:** a push to any branch, pull requests to `master`, or by hand.
  - A newer push to the same ref cancels the run in progress.
- **`.github/workflows/ci-full.yml`** runs the full tier: it builds everything and runs
  `ctest --preset <name>-full` ("Test tiers").
  - **Triggers:**
    - a schedule, at 01:23, 07:23, 13:23 and 19:23 UTC, on `master`;
    - a push whose head commit message contains `[ci full]`;
    - by hand, with the inputs described under "Running the full tier".
  - Runs are never cancelled by newer ones.

Both:

- On failure, a job uploads `LastTest.log`.
- **The litestl submodule:** CI fetches the pinned commit from
  github.com/joeedh/litestl, so a litestl commit must be pushed before an
  UberTopo commit that points to it.
- **TSan:** the job sets `vm.mmap_rnd_bits=28`. gcc's TSan runtime can't map its
  shadow memory with the runner kernel's 32 bits of mmap randomisation.
- **Compiler versions:** Ubuntu 24.04 has gcc 13 and clang 18. `g++-14` is also
  installed on the image, if a newer gcc is ever needed.

## When a phase is done

- `node tools/check.mjs --clean --full` passes locally.
- The latest `CI full` run on the branch is green: push a commit marked `[ci full]`, or dispatch it.
- CI is green on the pushed branch, in all eleven configurations.
- Branches are pushed by, or at the request of, the owner. Until CI has run,
  phase notes say "local check passed; CI pending".
