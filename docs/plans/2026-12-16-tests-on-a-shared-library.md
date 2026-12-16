# Tests on a shared library

- **Date:** 2026-12-16.
- **Status:** v2 after a fresh-context pressure test (§"Pressure test" records it). Nothing is
  built.
- **Owner's request** (relayed by forge-planner, coredcc's Track A session, and confirmed by the
  owner in this session on 2026-12-16): UberTopo and coredcc each try a shared library for their
  tests, each repository with its own Sonnet agent in its own worktree.
  1. Try a shared library with every symbol exported. Tests link it instead of the static
     libraries, so the libraries' debug info is written once instead of into each test's PDB.
  2. If that works, remove tests until the test executables and their PDBs are 20% smaller,
     measured after step 1.
  3. If step 1 doesn't work, or the library is close to the limit of 65,535 exports per DLL:
     change the tests so they reach the internals they need another way (build settings,
     wrapper libraries and so on).
  - After steps 1 and 2, UberTopo recommends to the owner: go on to step 3, or finish with the
    trim.
- **coredcc's plan,** for reference: `C:\dev\coredcc\docs\plans\2026-12-16-tests-on-a-shared-library.md`.
  This plan follows it where the two repositories are alike and says where they differ.
- **Step 1 needs litestl changes.** Export-all does not work on litestl as it is (§"litestl
  changes"). They are shared with coredcc, which makes them on one draft branch; one litestl PR
  serves both repositories, and it waits on the owner's decision after the recommendation.

## Why

- Each test executable links the static libraries (`ubertopo_topo`, `ubertopo_uv`, litestl's
  `util`, `attr`, `math` and others). With debug info on, the linker copies the libraries' debug
  info into every test's PDB.
- UberTopo registers 117 `ut_test` executables, 10 more under `UBERTOPO_COREDCC`, plus 12
  benchmarks and `ut_uvlab`.
- One Debug example: `test_csg_attributes`'s own object is 8.3 MB and its PDB 41 MB.
- No build tree has Debug PDBs for every test, so step 1 starts by measuring a baseline.
  `build/clang-cl-rel` is stale (8 Dec): don't use it as a baseline.

## What is known before starting

- **Libraries.** UberTopo's are all `STATIC`: `ubertopo_curves`, `ubertopo_spatial`,
  `ubertopo_topo`, `ubertopo_csg`, `ubertopo_uv`, `ubertopo_uv_debug`
  (`source/ubertopo/CMakeLists.txt`). `ubertopo_geom` and `ubertopo_ident` are `INTERFACE`
  libraries that link the static `predicates`, `math` and `util`. Test-support libraries, also
  `STATIC`: `ut_uv_cases`, `ut_uv_eval`, `ut_uvlab_lib` (`source/ubertopo/tests/CMakeLists.txt`).
- **litestl's libraries** are `STATIC`, except `platform`, an `OBJECT` library that `ut_test`
  links into every executable. `test_smoke_*` and `test_uv_json` name `util` and `platform`
  directly.
- **No export annotations** anywhere in UberTopo. Tests call internals freely, so only
  export-all can work without annotating the sources.
- **`Complex<C>` isn't explicitly instantiated** (there is no `template class Complex<`): it is
  compiled into every test that uses it. The DLL saves the libraries' own code, not the header
  templates, so the saving may be smaller than coredcc's.
- **What CMake's export-all does** (coredcc's pressure test, and a small clang-cl project in this
  one's):
  - It exports only the DLL target's own objects, not those of a linked static library, even
    with `/WHOLEARCHIVE`. `add_library(d SHARED $<TARGET_OBJECTS:a>)` on a `STATIC` library `a`
    works, and leaves `a` as it is.
  - Functions are exported and imported. Data is exported but can't be imported without
    `dllimport`, so a library global named from a header fails to link. Read-only data (for
    example a `static const char` used for its address) isn't exported at all.
  - `thread_local` data can't be `dllimport`ed (MSVC error C2492): only an accessor function
    shares it.
- **Export counts** (CMake's own `.def` generator, `cmake -E __create_def`, on existing objects of
  UberTopo's libraries and litestl's):
  - clang-cl Release (`build/dcc-pin`, 154 objects): 7,968, 193 of them data.
  - clang-cl Debug: about 31,500 (estimated from 81 objects of `build/clang-cl-dbg`, ×3.96 on
    Release). 48% of the limit.
  - MSVC Release: about 33,700 (estimated from `build/msvc-rel`, ×4.23 on clang-cl).
  - `msvc-asan` and MSVC Debug aren't measured. coredcc measured 43,175 for MSVC RelWithDebInfo
    on its own code.
- **Statics with one copy per module.** On Windows a static in a header gets one copy in the DLL
  and one in each executable that compiles the function. Found by intersecting the data symbols
  defined in the test objects with those defined in the libraries' objects (Release); grep alone
  missed most:
  - **UberTopo:** `topo::next_journal_id()` (`topo/edit/journal.h`): an `inline` function with a
    `static std::atomic<uint64_t>` counter whose ids are promised "unique across the process".
    Called from `editor.cc` and from `test_edit_txn_ids.cc`.
  - **litestl,** each with its effect:
    - `attr::ColumnTypeRegistry::class_tag<Col>()` (`attr/registry.h:67`): compared by address
      in `add_impl` (`registry.cc:53`). The DLL registers the builtin columns with its tag; a
      test's first `Column<T>::static_type()` registers again with its own and **aborts**
      (`add_or_die`). 91 of 117 test objects have their own copy.
    - `InternPool<T>::static_tag()` (`attr/pool.h:298`): compared at `pool_store.h:158`, `:266`
      and `pool_store.cc:706`. The curve pools are registered in the DLL. 33 test objects.
    - `attr::next_version()` (`attr/paged_store.h:114`): a process-wide version-stamp counter.
      A test's writes would take stamps from a second counter that can repeat the DLL's values:
      **passes while testing the wrong thing.** 99 test objects.
    - `task::detail::pool` (`util/task.h:312`, `extern TaskPool pool`), reached from `run`,
      `parallel_for`, `parallel_for_chunks` and `pool_worker_count`: **fails to link** in
      `test_batch`, `test_locate`, `test_side_winding`, `test_spans` and `test_uv_determinism`
      (Release; Debug likely adds more).
    - `inline thread_local tl_band_override` and `tl_in_pool_worker` (`util/task.h:36,39`): a
      test's `ScopedBandCount` sets its own copy and the DLL's `parallel_for` reads the other.
      25 test files use it, among them `test_topo_determinism` and `test_uv_determinism`: their
      comparisons across band counts **pass while testing nothing.**
    - `path/path.h` defines non-inline functions in a header (coredcc's pressure test). UberTopo
      doesn't include it outside the tests' own code; check.
  - **Harmless second copies,** to allowlist: `curves/daylight_build.h:198`'s message buffer,
    `AttrDef::name`, `StrLiteral` objects, `Column<T>::static_type()`'s cached pointer once
    `class_tag` is fixed, the CRT's `_Fenv1`, and `ut_test.h`'s `failures()` (the support sources
    that go into the DLL don't use `UT_CHECK`).
  - litestl's `TypeKeyHolder<T>::key` (`binding/binding_struct.h`), coredcc's case, doesn't touch
    UberTopo: no target outside `dcc/` uses `binding` or `io`.
- **Compile definitions that change layouts.** `attr` sets a public
  `LITESTL_WRITE_GUARD=$<CONFIG:Debug>` (`attr/CMakeLists.txt:17-24`), which changes
  `PagedStore`'s layout. The DLL must be compiled from the same objects as the static libraries,
  never from a recompile with other settings.
- **coredcc.** The `dcc/` tests link `ubertopo_dcc`, which links coredcc's static libraries, which
  link litestl. On the DLL they would have litestl twice. They stay static, with all of their
  libraries: `test_dcc_serialize` also links `ubertopo_uv`. coredcc's own switch is off when
  coredcc is a subproject, so UberTopo's build of coredcc's tests stays static.
- **Linux.** ELF shared libraries unify inline statics, so the identity problems are
  Windows-only, as is the PDB problem. CI runs the Linux presets.
- **No UberTopo test replaces `operator new`** (coredcc found that such a test must stay static).
- **Disk.** C: had 23 GB free on 2026-12-16; UberTopo's build folders take about 2.5 GB. A static
  Debug build of every test is about 5.7 GB.

## litestl changes

- Made once, on coredcc's draft branch `coredcc/shared-test-lib` (submodule checkout
  `C:\dev\coredcc-shared-test-lib\extern\litestl`), which UberTopo's worktree fetches from and
  never writes to. forge-planner says when it passes coredcc's tests; until then it may be
  rewritten. The PR comes from coredcc's side, after the owner's decision.
- coredcc's planned contents: the type key by name through one function in `util`; the task pool
  and the two thread-local flags behind functions in `task.cc`; `path.h`'s functions `inline`.
- UberTopo asked forge-planner (2026-12-16) to add `class_tag`, `InternPool::static_tag` and
  `next_version` to the same branch. For the tags, one fix is to let `add_impl` accept the same
  key, `value_size` and `typeid(Col).raw_name()` as the same class; the counter moves out of
  line into `attr`.
- If coredcc's branch doesn't take them, UberTopo's worktree patches them on a branch of its own
  submodule and says so to forge-planner, so that there is still one PR.

## Step 1: the shared library

- **Order of work:**
  1. Count exports: `cmake -E __create_def` on the objects, for clang-cl Debug and `msvc-asan`,
     before linking any DLL. More than 45,000 (about 70% of 65,535) in either: stop and report.
     A fallback before step 3 is two DLLs, litestl and UberTopo.
  2. The baseline (below), then delete its build tree.
  3. UberTopo's own change (`next_journal_id`), the DLL and `ut_test`, on litestl as it is, to
     find what fails.
  4. Move the worktree's litestl to coredcc's branch once forge-planner says it is ready, and
     finish.
- **Option.** `UT_TESTS_SHARED`, `ON` by default on Windows (MSVC-style drivers) only when
  UberTopo is the top-level project, `OFF` elsewhere. With it `OFF` the build is exactly what it
  is today: same targets, same link lines. Linux can follow in a later change.
- **Target.** One DLL, `ubertopo_tests_shared`, `EXCLUDE_FROM_ALL` (built because tests need it),
  made with `WINDOWS_EXPORT_ALL_SYMBOLS` from `$<TARGET_OBJECTS:...>` of UberTopo's static
  libraries, the three test-support libraries, and the litestl libraries they use, `platform`
  included. The static libraries don't change kind.
- **Tests link the DLL alone.** With the option on, `ut_test` gives a test its libraries' compile
  settings through `$<COMPILE_ONLY:...>` (CMake 3.27; raise the presets' minimum from 3.25, 4.3.1
  is installed) and links the DLL's import library in place of the libraries.
  - A test with a static UberTopo or litestl library on its link line has two allocators, two
    leak trackers and two of every registry. The build fails when that happens: a configure-time
    check that follows `INTERFACE_LINK_LIBRARIES` transitively, through `ubertopo_geom`,
    `ubertopo_ident` and generator expressions.
  - A post-build check: `llvm-readobj --coff-imports` shows each test importing litestl's
    allocator from the DLL.
- **Tests that stay static:** the compile-fail and compile-ok tests (no executable), the `dcc/`
  tests with all their libraries, `check_pcurve_readers` (a CMake script), and anything under
  `UT_SANITIZE` if MSVC's ASan can't run with the DLL (record it if so).
- **Finding the DLL.** Tests and the DLL share an output directory, or ctest puts the DLL's
  directory on `PATH`.
- **`next_journal_id()`** moves its counter into a `.cc` in `ubertopo_topo` behind an
  out-of-line function. It holds for static builds too.
- **The static link stays tested.** With the option on by default on Windows, `tools/check.mjs`
  would stop testing the static link hosts use. Keep one Windows configuration with it off (for
  example `msvc-rel`), and say which in `docs/building.md`.
- **A hang at exit.** `TaskPool`'s destructor joins its workers (`task.h:167-181`). In a DLL it
  runs at process detach, after the workers were terminated; a worker killed holding the mutex
  hangs the exit. If a test hangs only at exit, look there and record it in `docs/debugging.md`.

### "It works" means

- **Every test that passes on master passes:**
  - `node tools/check.mjs --clean` (`clang-cl-rel` and `msvc-asan`), with no new warnings in
    UberTopo's sources;
  - clang-cl Debug, all tests but the label `long`. Add a `clang-cl-dbg` preset with a test
    preset that excludes `long`. The baseline runs it too, so "passes on master" is defined for
    Debug.
  - a build with `UBERTOPO_COREDCC=ON` configures, builds and passes its `dcc/` tests.
- **No test passes on the wrong copy:**
  - the symbol scan (data symbols defined both in a test's objects and in the DLL's) is empty
    apart from the allowlist, in clang-cl Debug and `msvc-asan`;
  - a sentinel test asserts that a `ScopedBandCount(1)` set in the test reaches the DLL's
    `parallel_for`, and that version stamps and journal ids from the test and from the DLL come
    from one sequence.
- With `UT_TESTS_SHARED=OFF` the build is unchanged.
- The DLL's export count is recorded for clang-cl Debug, clang-cl Release, MSVC Release and
  `msvc-asan`.
- No source under `source/ubertopo/` changes except `next_journal_id` and what data symbols
  need; each change is listed in this plan.

### Measured, before and after, on one commit with clean build folders

- **Configuration:** clang-cl Debug. It is where the PDBs are, and the 20% of step 2 applies to
  it. There is no RelWithDebInfo preset; it isn't measured.
- **Disk:** one tree at a time. Measure the static baseline, keep its numbers, delete the tree,
  then build the DLL tree.
- Size by kind (`.exe`, `.pdb`, `.ilk`, `.dll`, `.lib`, `.obj`); Debug links with
  `/INCREMENTAL`, hence `.ilk`.
- Each test's `.exe` plus `.pdb`, as a table (step 2's input).
- Wall time of a clean build and of the test run. A call through the DLL may be slower, and the
  long tests have time limits.

## Step 2: 20% smaller by removing tests

- **Input:** the per-test table from step 1, clang-cl Debug, measured after the refactor.
- **Goal:** the sum of the tests' `.exe` and `.pdb` falls by 20%.
- **A candidate is a whole test executable.** For each, record its size, what it asserts, which
  remaining test covers the same code, and the evidence (for example `llvm-cov` on the two
  tests). Mark a test that nothing else covers. Removing an executable also removes its `_long`
  and `_sweep` ctest entries: record those.
- **Order of removal:** tests fully covered by another first, largest first. If those don't
  reach 20%, stop, and report how far they got and what the rest would cost in coverage. Don't
  delete an uncovered test to make the number.
- **Never removed:**
  - a module's only test;
  - the compile-fail and compile-ok tests;
  - tests against an oracle (28 test files use one; list them from the sources, not by name);
  - tests that pin hashes or bytes: `test_csg_names`, `test_csg_repair`, `test_topo_freeze`,
    `test_geom_store`, `test_ident`, `test_topo_legacy`, `test_uv_api`, `test_uv_cases`,
    `test_uv_debug_views`, and any other found by reading;
  - determinism tests: `test_topo_determinism`, `test_uv_determinism`;
  - tests backed by stored data: `test_uvlab_blender`, `test_uv_determinism`, and
    `test_blend_mesh` (skipped without `UBERTOPO_BLEND_DIR`, but the only consumer of the owner's
    `.blend` meshes);
  - the tests W20's review kept as the home of others' long runs: `test_uv_api` (its `_long`
    replaced `test_uv_expect_unwrap_long` and `test_uv_probes_long`, W20 P2 and P5),
    `test_uv_probes`.
- **Merging two tests into one executable** also cuts size without losing coverage. Record it as
  an alternative in the recommendation, with its size; don't do it in step 2.
- The removal is its own commit in the worktree, so it can be dropped or merged apart from
  step 1.

## Step 3 (only if step 1 fails or is close to the limit)

- Not designed here. The recommendation after steps 1 and 2 says which internals the tests
  reach, by module, and what each way of exposing them would cost.

## How the work runs

- A Sonnet agent in a sibling worktree, `../UberTopo-shared-tests`, on branch `shared-tests`,
  never inside the repository (the global rule on worktrees). Its submodule is initialised
  there; litestl changes come from coredcc's branch (§"litestl changes").
- Steps 1 and 2 are separate commits on the branch. Nothing is merged to master, pushed, or sent
  to litestl without the owner.
- The agent reports what it measured and its recommendation; this session records them below
  and puts them to the owner.

## Claims to falsify

- C1: The DLL stays under 45,000 exports in a Debug build and in `msvc-asan`.
- C2: Export-all from `$<TARGET_OBJECTS:...>` exports what the tests call, with clang-cl and with
  MSVC, once the data symbols have accessors.
- C3: After the litestl changes and `next_journal_id`, the symbol scan is empty apart from the
  allowlist, in Debug as well as Release.
- C4: No test reads or writes a library global directly, through its own code or a header
  template.
- C5: Nothing a test does needs the library's state in the executable: the leak tracker's report
  at exit, the test harness's start-up, `platform`'s objects.
- C6: A test's PDB gets much smaller, despite header templates landing in each test.
- C7: The CRT is the DLL one (`/MD`, `/MDd`) in every Windows configuration.
- C8: `msvc-asan` works with the DLL.
- C9: The `dcc/` tests keep every library static, and no target links both the DLL and a static
  UberTopo or litestl library.

## Pressure test

- **Run:** 2026-12-16, a fresh-context agent that hadn't seen the discussion behind v1. It read
  the CMake files and headers, ran `cmake -E __create_def` on existing objects, scanned test
  objects with `llvm-nm`, and built a small CMake + clang-cl + lld-link project to confirm the
  mechanisms. coredcc's pressure test, relayed by forge-planner the same day, is folded in too.
- **Verdict on v1:** it couldn't work as written. Its statics list missed four litestl cases, one
  of which aborts most tests, and a fifth litestl problem stops five tests linking. Several
  tests would pass while testing nothing.
- **Findings and what v2 does about them:**
  1. *Must-fix:* `class_tag<Col>()` aborts tests. → litestl changes; known facts.
  2. *Must-fix:* `InternPool::static_tag()`, same pattern. → litestl changes.
  3. *Must-fix:* `attr::next_version()`, a second counter. → litestl changes.
  4. *Must-fix:* `task::detail::pool` fails to link. → litestl changes (coredcc's list).
  5. *Must-fix:* the task thread-locals make `ScopedBandCount` tests vacuous. → litestl changes.
  6. *Should-fix:* `TypeKeyHolder` doesn't apply to UberTopo. → noted; the litestl list replaces
     it.
  7. *Should-fix:* find statics by a symbol scan, not grep. → known facts; "it works".
  8. *Must-fix:* the criteria can't catch a test passing on the wrong copy. → the scan and a
     sentinel test in "it works".
  9. *Should-fix:* `$<TARGET_OBJECTS>` of the static libraries works; no `OBJECT` conversion and no
     recompile of litestl (which would also miss `LITESTL_WRITE_GUARD`). → step 1's target; v1's
     methods A and B are gone.
  10. *Should-fix:* `$<COMPILE_ONLY>` for compile settings; the link check must follow interface
      libraries; a post-build import check. → step 1.
  11. *Should-fix:* a `dcc/` test keeps all its libraries static. → known facts; step 1.
  12. *Should-fix:* default on only as the top-level project; DLL `EXCLUDE_FROM_ALL`. → step 1.
  13. *Should-fix:* export counts measured and estimated; count first, two DLLs as a fallback. →
      known facts; step 1's order of work.
  14. *Should-fix:* 117 tests, not 128; `Complex<C>` isn't explicitly instantiated;
      `build/clang-cl-rel` is stale. → corrected.
  15. *Should-fix:* no RelWithDebInfo preset, count `.ilk`, disk, which configuration the 20% is
      of, run the Debug baseline's tests. → measurement section.
  16. *Should-fix:* step 2's never-removed list was incomplete and named a W20 list that doesn't
      exist. → rewritten.
  17. *Note:* a possible hang at exit in `TaskPool`'s destructor. → step 1.
  18. *Note:* tell the owner step 1 needs litestl changes. → status line; reported to the owner.
  19. *Note:* the test harness is safe today. → allowlist.
  20. *Note:* Windows would stop testing the static link. → step 1 keeps one configuration off.
- **From coredcc's pressure test:** export-all exports only the target's own objects; data isn't
  imported; `typeKeyOf`, `task.h`'s pool and flags, and `path.h`; a test that replaces
  `operator new` must stay static (UberTopo has none); disk space. All folded in above.

## Results

### Export counts (2026-12-16, `cmake -E __create_def` on every library object, before any DLL)

- **clang-cl Debug:** 31,820 exports (193 of them data), from 155 objects. 49% of the limit, and
  the estimate (about 31,500) was right.
- **`msvc-asan`:** 34,714 exports, from 157 objects. 53% of the limit.
- Both are under the 45,000 stop line (C1 holds so far). The count is of the static libraries'
  objects; the DLL adds only `ut_shared_probe`'s three functions.
- The count objects are the ones every library target builds: `ubertopo_curves`, `spatial`,
  `topo`, `csg`, `uv`, `uv_debug`, `ut_uv_cases`, `ut_uv_eval`, `ut_uvlab_lib`, and litestl's
  `platform`, `util`, `math`, `attr`, `predicates`, `detmath`, `solve`.

### Static baseline (clang-cl Debug, preset `clang-cl-dbg`, `UT_TESTS_SHARED` not yet in the tree)

- **Build:** the libraries first (1 m 22 s, for the export count), then everything else
  (2 m 29 s): about 3 m 51 s in all on this machine. It is not one `cmake --build` from empty,
  and the first part's link steps ran without the tests contending for cores.
- **Tests:** `ctest --preset clang-cl-dbg` (excludes the label `long`): 115 tests, 100% passed,
  `test_blend_mesh` skipped (no `UBERTOPO_BLEND_DIR`); 316 s of test time, 5 m 19 s wall with
  start-up. The slowest: `test_csg_repair` 180 s, `test_uv_expect_pack` 150 s.
  The Debug build passes everything on master, so "passes on master" is defined.
- **Size by kind, whole build tree:**

  | Kind | Files | Size |
  |---|---|---|
  | `.exe` | 132 (130 built, 2 are CMake's compiler checks) | 627 MB |
  | `.pdb` | 130 | 3,332 MB |
  | `.ilk` | 0 | 0 (the plan expected them with `/INCREMENTAL`; none were written) |
  | `.dll` | 0 | 0 |
  | `.lib` | 21 | 256 MB |
  | `.obj` | 303 | 932 MB |

- **Per executable** (`docs/plans/2026-12-16-tests-on-a-shared-library-sizes.csv`, sorted by
  `.exe` plus `.pdb`):

  | Group | Count | `.exe` | `.pdb` | Sum |
  |---|---|---|---|---|
  | tests (`test_*`) | 117 | 551 MB | 2,924 MB | 3,476 MB |
  | benchmarks | 12 | 70 MB | 380 MB | 450 MB |
  | `ut_uvlab` | 1 | 6 MB | 28 MB | 33 MB |

  The largest: `test_uv_expect_edit` 53.8 MB, `test_uv_api` 53.6 MB, `test_uv_determinism`
  53.3 MB, `test_csg_attributes` 48.4 MB; the smallest `test_ident` 0.9 MB. **Step 2's 20% of the
  tests' `.exe` plus `.pdb` is 695 MB of the 3,476 MB.**
- The benchmarks and `ut_uvlab` stay static under the option (they aren't tests; their
  executables aren't in step 2's sum).
- The baseline tree was deleted after measuring (disk).
