# CI test budget: four minutes per job on push, the rest on a schedule

Status: **v2, implemented.** Stage 1 (the test budget) and stage 2 (the whole job in 4 minutes, with a warm cache) are both run on CI. v1 was revised after a fresh-context pressure test; see
"Pressure test (v1 → v2)".

## Goal (owner, 2026-12-20)

- The tests a push runs must take **at most 4 minutes** (ctest wall time) per CI job.
- Tests pruned from push CI move to a **scheduled CI workflow** that runs about four times a day.
- Agents run the pruned tests by hand when they bear on their current work.

"4 minutes" here means the test phase of each job (ctest's `Total Test time (real)`). Each job's
build, which takes 10–20 minutes, is out of scope and is listed under "Follow-ups". This reading
still needs the owner's confirmation.

## Where the time goes today

Measured from the job logs of the two most recent green runs on `master`: 50575856655
(2026-12-20) and 50390311451 (2026-12-18). Each job runs `ctest -j8` on a 4-vCPU runner.

| Preset | Tests | ctest wall time (s) | Sum of test times (s) | Effective parallelism |
|---|---|---|---|---|
| clang-rel | 212 | 969 / 953 | 7160 | 7.4 |
| gcc-rel | 212 | 1007 / 926 | 7445 | 7.4 |
| clang-v3 | 212 | 853 / 1109 | 6278 | 7.4 |
| clang-noint128 | 212 | 1247 / 1061 | 9159 | 7.3 |
| msvc-rel | 134 | 1194 / 1190 | 8591 | 7.2 |
| clang-cl-rel | 135 | 1381 / 1329 | 9929 | 7.2 |
| gcc-asan | 188 | 866 / 943 | 5606 | 6.5 |
| gcc-ubsan | 188 | 701 / 1309 | 4605 | 6.6 |
| gcc-tsan | 188 | 976 / 949 | 6477 | 6.6 |
| msvc-asan | 117 | 993 / 988 | 6853 | 6.9 |

There are two separate problems:

1. **Release presets.** The `long` tests take 90% of the time:
   - `test_daylit_road` takes 790–1330 s.
   - The eight `test_uv_*_long` tests take 430–1120 s each.
   - `test_tess_cache_road` takes 180–340 s.

   Without the `long` tests, the remaining tests sum to 470–860 s, which is an estimated 65–120 s
   of wall time.
2. **Sanitizer presets.** These already exclude `long` and still take 12–22 minutes. Ordinary
   tests run 10–50× slower under a sanitizer; `test_csg_repair` alone takes 616–846 s. Removing
   the `long` label does nothing for these presets.

How the estimates are made: for each test, take the slower of the two runs. Sum the kept tests,
then divide by the preset's measured effective parallelism. Tests measured under today's
contention will run somewhat faster when fewer slow tests share the machine, so the estimate errs
high.

## Design

### Labels: two tiers

| Label | Push CI | Scheduled CI |
|---|---|---|
| (none) | every preset | every preset |
| `san_slow` (new) | release presets only | every preset |
| `long` (existing) | none | release presets (as today; sanitizers still skip it) |

- `long` keeps its meaning of "too slow for the sanitizers at all", and now also means "not run on
  push". The 29 tests already labelled `long` are unchanged, including the litestl ones (labelled
  in litestl's `tests/CMakeLists.txt` through `test_long`) and the two gates (`test_uv_gate`,
  `test_daylit_road_quick`), which carry `long` like the tests they guard.
- `san_slow` is new: the test is cheap in Release but takes too long for the sanitizers' push
  budget.

### Which tests get `san_slow`

The selection is greedy: repeatedly take the slowest remaining test on the preset whose estimate
is furthest over budget, until every sanitizer preset's estimate is at most **150 s**. The 150 s
target, rather than 240 s, leaves room for the 1.9× run-to-run noise measured on gcc-ubsan.

The result is 40 tests. Their slower time in seconds is shown for each sanitizer preset (– means
the test isn't built there; litestl's tests don't run on Windows):

| Test | gcc-asan | gcc-ubsan | gcc-tsan | msvc-asan |
|---|---|---|---|---|
| `test_csg_repair` | 616 | 846 | 642 | 710 |
| `test_uv_metrics_probe` | 394 | 494 | 150 | 121 |
| `test_uv_expect_pack` | 297 | 437 | 344 | 295 |
| `test_edit_bvh` | 182 | 401 | 214 | 172 |
| `test_csg_attributes` | 213 | 279 | 207 | 305 |
| `test_csg_names_oracle` | 192 | 260 | 206 | 283 |
| `test_uv_cases` | 266 | 258 | 112 | 83 |
| `test_uv_expect_arap` | 184 | 240 | 286 | 212 |
| `test_containers` | 176 | 235 | 239 | 296 |
| `test_uv_expect_tutte_sd` | 165 | 230 | 274 | 216 |
| `test_csg_repair_parts` | 150 | 217 | 109 | 218 |
| `test_uv_expect_tutte` | 184 | 212 | 269 | 197 |
| `test_validate_heightfield` | 121 | 194 | 99 | 93 |
| `test_uv_expect_abf` | 164 | 193 | 221 | 186 |
| `test_edit_connect_random` | 148 | 188 | 194 | 177 |
| `test_csg_names` | 132 | 187 | 149 | 199 |
| `test_face_interior` | 114 | 183 | 96 | 92 |
| `test_uv_expect_lscm` | 137 | 166 | 192 | 148 |
| `test_curves_daylight` | 73 | 166 | 69 | 70 |
| `test_solve_nd.cc_out` | 80 | 163 | 89 | – |
| `test_solve_supernodal.cc_out` | 69 | 159 | 172 | – |
| `test_uv_linear` | 107 | 156 | 190 | 137 |
| `test_csg_output` | 126 | 155 | 139 | 183 |
| `test_csg_tree` | 115 | 143 | 113 | 158 |
| `test_uv_api` | 89 | 137 | 164 | 127 |
| `test_solve_ldlt.cc_out` | 105 | 127 | 184 | – |
| `test_edit_curves` | 163 | 117 | 21 | 376 |
| `test_edit_region_hints` | 30 | 91 | 8 | 9 |
| `test_tess_overlay` | 62 | 81 | 107 | 83 |
| `test_uv_probes` | 48 | 76 | 103 | 79 |
| `test_solve_sn_symbolic.cc_out` | 31 | 74 | 60 | – |
| `test_bvh` | 76 | 73 | 19 | 122 |
| `test_csg_arrangement` | 62 | 73 | 39 | 86 |
| `test_segment_tri` | 54 | 66 | 27 | 46 |
| `test_geom_cdt` | 43 | 53 | 53 | 106 |
| `test_uvlab_output` | 40 | 63 | 124 | 67 |
| `test_face_skeleton` | 52 | 61 | 40 | 82 |
| `test_tess_refresh` | 43 | 61 | 47 | 34 |
| `test_edit_surfaces` | 44 | 58 | 58 | 58 |
| `test_tess_cache` | 33 | 58 | 41 | 32 |

Estimates with these tests moved:

| Preset | Estimated ctest wall time (s) | Slowest kept test |
|---|---|---|
| gcc-asan | 112 | `test_treelets`, 56 s |
| gcc-ubsan | 146 | about 60 s |
| gcc-tsan | 116 | `test_uv_determinism`, 66 s |
| msvc-asan | 147 | `test_treelets`, 98 s |

The release presets, with `long` excluded, come to 65–120 s by sum ÷ parallelism.

That figure is only a lower bound: no run can finish before its slowest test does. msvc-rel
keeps `test_csg_repair`, at 150 s, and clang-cl-rel keeps `test_uv_expect_pack`, at 121 s. In a
fresh tree ctest starts tests in declaration order, and `test_uv_expect_pack` started 118th of
134. Hence the costs below (COST, cached cost data), which start the slow tests first. With
those, the expected wall time is the greater of the two figures: 150–160 s for msvc-rel and
clang-cl-rel, and under 120 s for the other release presets.

Four tests were added after the measured runs (`test_occupancy`, `test_occupancy_edit`,
`test_occupancy_random` and `test_csg_occupancy`), so they have no measurements. The first
push's budget report will show their cost.

**What this costs:** sanitizer coverage of CSG, the UV methods, the BVHs and the sparse solvers on
every push. The release presets still run these tests on every push, so only memory, UB and race
errors in them are caught later: up to about 6 hours later, by the scheduled run. See
"Follow-ups" for a way to bring them back.

**Where the labels are set:**
- **UberTopo's 36 tests:** in `source/ubertopo/tests/CMakeLists.txt`, in one list just before the
  gate loop (which reads labels).
  - `set_property(TEST ... APPEND PROPERTY LABELS san_slow)`, so the label never replaces
    `long`.
  - `COST 100`, so a tree with no cost data starts them first.
- **litestl's four tests** (`test_solve_*.cc_out`): skipped by name in the sanitized push
  presets (`filter.exclude.name`). ctest applies the name and label excludes together.
  - Their `add_test` lives in litestl's directory, and labelling them from UberTopo would need
    `set_property(TEST ... DIRECTORY ...)`, which needs CMake 3.28; the presets require 3.27.

### Presets

Every test preset and workflow preset keeps its name and becomes the **push tier**. A new `-full`
variant becomes the **scheduled tier**.

| Preset kind | Push (`<name>`) excludes | Scheduled (`<name>-full`) excludes |
|---|---|---|
| Release (clang-rel, gcc-rel, clang-v3, clang-noint128, clang-cl-rel, msvc-rel) | `long` | nothing |
| Sanitized (gcc-asan, gcc-ubsan, gcc-tsan, msvc-asan) | `long`, `san_slow` | `long` |
| clang-cl-dbg | `long` (as today) | no `-full` variant |

How the hidden test presets inherit from one another:

| Preset | Inherits | Adds |
|---|---|---|
| `test-full` | – | `jobs` 8, `timeout` 1800, the JUnit file `ctest-junit.xml`, no filter |
| `test-base` | `test-full` | excludes `long` |
| `test-sanitized-full` | `test-full` | `LITESTL_TEST_SCALE_DIV=4`, excludes `long` |
| `test-sanitized` | `test-sanitized-full` | excludes `long\|san_slow`, and litestl's `test_solve_*` by name |

- `gcc-ubsan` and `gcc-ubsan-full` each add `UBSAN_OPTIONS`. Environment maps merge through
  `inherits`, so that line is the only one repeated.
- A child preset's `filter` replaces its parent's whole filter. This was checked with ctest 3.28
  on a scratch project.
- `-full` workflow presets reuse the same configure and build presets, so a local `-full` run
  reuses the push build tree `build/<name>/`.

### Push CI (`ci.yml`)

- The test step is unchanged. Two steps are added around it:
  - **Before it**, `actions/cache/restore` brings back `Testing/Temporary/CTestCostData.txt`
    from an earlier run of the same preset, so ctest starts the slowest tests first. After the
    tests, `actions/cache/save` stores the new file, keyed by run.
  - **After it**, a **budget report**: `tools/ci_budget.mjs` reads the JUnit file that the test
    presets write (`build/<preset>/ctest-junit.xml`). Its suite `time` is ctest's wall time,
    truncated to whole seconds; this was checked locally.
    - It prints the wall time and the 10 slowest tests, to the log and to the job summary.
    - It adds a `::warning::` annotation over 240 s.
    - It never fails the job: noisy runners would make a hard limit flaky.
- No `tee` and no shell change.
- The 90-minute job timeout stays.

### Scheduled CI (`ci-full.yml`, new)

- **Triggers:**
  - `schedule: cron '23 1,7,13,19 * * *'` (UTC), four times a day, on `master` (GitHub runs
    schedules on the default branch). The minute is off the hour to avoid GitHub's top-of-hour
    delays.
  - **A push whose head commit message contains `[ci full]`**, on that branch. This is how an
    agent gets the full tier on CI without the Actions API, which this container's proxy partly
    refuses (`/actions/caches` answers 403).
    - Every push therefore also creates a `CI full` run whose jobs are skipped.
  - `workflow_dispatch`, with three optional inputs:
    - `linux_presets` and `windows_presets`: JSON lists of base preset names. Empty means all;
      `[]` skips that host.
    - `tests`: a ctest `-R` regex. Empty means the whole tier.
    - With `tests` set, a job runs configure, build and `ctest --preset <p>-full -R <tests>`.
- **No skip-when-unchanged:** the repository is public, so runner minutes are free. Dropping the
  skip avoids its failure modes, for example a cancelled run stopping the full tier for a SHA.
- **Jobs:** the same Linux and Windows matrices as `ci.yml`, running the `-full` workflow presets.
  They have their own ctest-cost cache keys (`ctest-cost-full-<preset>`), saved only from
  whole-tier runs.
- **Timeout:** 90 minutes per job, as today. Today's full runs take 35–48 minutes.
- **Concurrency:** group `ci-full-<ref>-<event>`, with `cancel-in-progress: false`.
- **Failure:** uploads `LastTest.log`, like `ci.yml`. GitHub emails failures of scheduled
  workflows only to the last person who edited the cron. The docs therefore give agents a
  `gh api` command for the latest runs, and CLAUDE.md tells them to check it.

### Agents running pruned tests

- **`CLAUDE.md`** gets a short "Tests" section:
  - Push CI runs the fast tier, and it must stay within 4 minutes per job.
  - Pruned tests carry the label `long` or `san_slow`.
  - Before finishing work in an area, run the pruned tests that bear on it: locally with
    `ctest --preset <name>-full -R <regex>` (first choice), or on CI with a `[ci full]` commit.
    A dispatch is for people or sessions whose API access allows it.
  - Check the latest scheduled `ci-full` run before trusting master.
  - A new test that pushes a job over budget gets one of the labels, with a measurement.
- **`docs/building.md`** gets:
  - the tier table above;
  - the `[ci full]` commit trigger, and the `gh api` command to dispatch `ci-full` with `tests`;
  - the command to see the latest scheduled run;
  - a table mapping source areas to their pruned tests (`uv/` → `test_uv_*`; `gen/daylit*`,
    `topo/` heightfield → `test_daylit_road`, `test_tess_cache_road`, `test_road_terrain`;
    `csg/` → `test_csg_*`; litestl `solve/` → `test_solve_*`; `edit/` → `test_edit_random`,
    `test_topo_determinism`).
- **`tools/check.mjs`** gets `--full`, which runs the `-full` workflow presets.
  - The build tree stays `build/<name>`, so `--clean` deletes the right one. The log goes to
    `build/<name>-full.log`.
  - A preset named `<name>-full` implies `--full`.
  - The docs' "phase gate" advice becomes `--clean --full`.

## Verification

1. Locally (Linux, this container):
   - Configure `clang-rel` and `gcc-asan`.
   - `ctest --preset <p> -N` and `ctest --preset <p>-full -N`: check the counts and that each
     tier's list is right.
   - Check that `test_daylit_road_quick` and `test_uv_gate` don't appear in the push tier.
   - Run the push tier of `clang-rel` and time it.
2. Push the branch. `ci.yml` runs the push tier on all 10 presets. Read each job's budget report.
3. Dispatch `ci-full` on the branch: once with `tests` empty for one Linux preset, once with a
   `tests` regex. Confirm that the skip-when-unchanged job does nothing for a dispatch.
4. Record the measured times in this plan.

### Results so far (2026-12-20)

- **Tier lists** (configured in this container, CMake 3.28):

  | Preset | Push tier | Full tier |
  |---|---|---|
  | clang-rel | 192 tests | 216 tests |
  | gcc-asan | 152 tests | 192 tests |

  - gcc-asan's push tier leaves out 36 `san_slow` tests and litestl's four `test_solve_*`.
  - `gcc-asan-full -R daylit` selects nothing, which is right: `long` stays out under the
    sanitizers.
- **clang-rel push tier, run locally:** 84 s of ctest wall time on 4 cores (CI took about 950 s
  for this preset before).
  - One test failed: `test_occupancy_random`. It fails in the same way on master (CI run
    50611997847, at 7d1fa3c, which this change doesn't touch).
- **Preset inheritance:** checked on a scratch project. A child's `filter` replaces its parent's,
  and `environment` merges key by key.
- **Workflows:** `actionlint` 1.7.7 reports nothing on either workflow.
- CI on the pushed branch: pending.

## Pressure test (v1 → v2)

A fresh-context agent reviewed v1 against the presets, the CMake files, the workflow and the raw
logs. Its findings, and what v2 does about each:

1. **Blocker:** `tee build/<preset>/ctest.log` would fail every job, because the directory doesn't
   exist until configure runs, and GitHub's bash runs with `pipefail`. → The reporter reads
   ctest's JUnit file instead; no `tee`.
2. The estimates were sum ÷ parallelism, a lower bound that ignores the slowest test.
   msvc-rel and clang-cl-rel keep 121–150 s tests, and a fresh tree starts them late. → `COST`
   on the `san_slow` tests, plus a cache of ctest's cost data. The estimates are restated
   above.
3. Skip-when-unchanged could stop the full tier for good after a cancelled run. → Dropped;
   minutes are free on a public repository.
4. One `presets` input can't feed two matrices, and schedule events have no inputs. → Separate
   `linux_presets` and `windows_presets` inputs, with defaults in the expressions.
5. Inheriting the `-full` sanitizer presets from the push presets' bases would lose
   `UBSAN_OPTIONS`. → The base hierarchy above; `gcc-ubsan-full` sets it.
6. `check.mjs` derives the build directory from the preset name, so `--full` would build in, or
   `--clean`, the wrong tree. → Mapped back to `build/<name>`.
7. Excluding litestl's four tests by name is simpler than `DIRECTORY` with CMake 3.28. → Adopted.
8. Agents may not be able to dispatch workflows from their containers. → The local run comes
   first, the `[ci full]` commit trigger is added, and dispatch is marked as optional.
9. Scheduled failures are nearly invisible. → The `gh api` check is in building.md, and a
   CLAUDE.md rule tells agents to use it.
10. Labels should be added with `APPEND` before the gate loop. → Done.
11. Stale docs. → building.md (the configurations notes, the `clang-cl-dbg` row, CI, the local
    check, phase gates) and docs/index.md are updated.
12. The estimates rest on two samples. → The 240 s warning and the per-job report stay as the
    safety net.
13. "4 minutes" might have meant the whole job. → The plan reads it as ctest time, pending the
    owner's confirmation.

The review confirmed that:
- fixtures behave: excluding `long` drops both gates and every test that requires them, and `-R`
  pulls a gate in;
- the label regex is valid;
- the workflow presets follow the one-configure-preset rule.

## Stage 2: the whole job in 4 minutes (owner, 2026-12-20)

The owner clarified that the 4 minutes cover **the whole job**: one build preset, build
included.

### Measurements

- **Push tier, CI run 50666846374** (stage 1, before the two occupancy tests were relabelled):

  | Preset | ctest time (s) | Job (min) |
  |---|---|---|
  | clang-rel | 73 | 13 |
  | clang-v3 | 78 | 15 |
  | gcc-rel | 102 | 20 |
  | msvc-rel | 107 | 18 |
  | clang-cl-rel | 117 | 14 |
  | clang-noint128 | 121 | 21 |
  | msvc-asan | 209 | 16 |
  | gcc-asan | 215 | 13 |
  | gcc-tsan | 260 | 23 |
  | gcc-ubsan | 313 | 21 |

  - Over 240 s: gcc-ubsan and gcc-tsan. The two new tests, `test_occupancy_random` (235–282 s)
    and `test_csg_occupancy` (118–217 s), caused it. They are now `san_slow`.
- **Full tier, CI run 50666653357** (set off by the stage-1 commit's message):
  - All ten configurations ran, with ctest times of 698–1829 s and jobs of 24–47 minutes.
  - The only failure is `test_occupancy_random`, the master failure noted above.
- **Local clang-rel build** (Ninja log, 4 cores): 651 s of wall time for 3,891 s of compile time
  over 713 steps.

  | What | Compile time (s) | Share |
  |---|---|---|
  | UberTopo test objects (138 at about 16 s each) | 2211 | 57% |
  | UberTopo libraries | 723 | 19% |
  | litestl tests | 338 | 9% |
  | Benchmarks | 212 | 5% |
  | litestl header checks | 143 | 4% |
  | litestl libraries | 128 | 3% |
  | uvlab | 99 | 3% |

  - The slowest single compile is `topo/edit/editor.cc`, at 61 s.

### Changes

1. **The occupancy tests are `san_slow`.**
2. **A compiler cache.** ccache comes from apt on Linux and from ccache's release zip on
   Windows, and is set as `CMAKE_<LANG>_COMPILER_LAUNCHER`.
   - Its directory is kept with `actions/cache` per preset, and `ci.yml` and `ci-full.yml`
     share it.
   - With a launcher, MSVC's Debug and RelWithDebInfo use `/Z7` (CMP0141), because `/Zi` can't
     be cached.
   - Size: 184 MB of objects uncompressed for clang-rel, with a 1 GB cap per preset, so ten
     presets fit in the repository's 10 GB cache.
3. **A smaller push build.** With `UT_BUILD_FULL_TIER=OFF` (push CI only), `all` leaves out the
   programs only `long` tests run, all benchmarks (UberTopo's and litestl's) and `ut_uvlab`.
   - That is 711 → 655 build commands, and 418 s (11%) of the compile time.
4. **Separate configure, build and test steps**, so GitHub reports each one's time.

### Stage 2 review

A fresh-context agent reviewed the stage-2 commit against ccache 4.10.2's source, CMake's
modules, a local configure and the CI logs. Its findings, and what changed:

1. **Blocker:** `check_shared_symbols` reads the objects of every shared test, including those
   the push build no longer builds. On clang-cl-rel and msvc-asan, llvm-nm would fail on the
   missing files. → `tools/scan_shared_symbols.mjs` skips tests whose objects don't exist, and
   names them.
2. Saving on every run churns the 10 GB cache. Saves are skipped on cancelled runs, so a cache
   could never warm under rapid pushes. Each save costs 15–40 s of the budget. → The cache is
   saved only when ccache missed; unused entries are evicted first; the save runs on
   cancellation too.
   - A local check (ccache 4.9.1) showed that a hit refreshes an entry's time, so an entry hit
     two hours after it was made survived `--evict-older-than 1h`, and an unused one didn't.
3. Even warm, 4 minutes isn't reachable for every preset. The reviewer's estimate:
   - Release presets: about 2.5–3.5 minutes.
   - gcc-asan and msvc-asan: about 6 minutes, with 209–215 s of tests.
   - A change to a widely included header misses on most test objects: about 9 minutes of
     compiling.
   - Options: shard the sanitizer jobs, move more tests out, a shared precompiled header for
     the tests (57% of compile time), fewer test executables. → The warm-run measurement will
     decide; these are listed under "What 4 minutes needs".
4. → `CCACHE_COMPILERCHECK=content`: runner-image updates change the compiler's mtime.
5. → `CCACHE_DEPEND=1`: misses no longer run the preprocessor separately.

The review confirmed:
- ccache handles MSVC under Ninja (`/showIncludes`, `/Fd`, `/FS`, response files; it refuses
  only `/Zi`).
- CMP0141 is read once, at `project()`, so litestl's targets get `/Z7` too.
- The launcher check before `project()` is reliable.
- `EXCLUDE_FROM_ALL` from the top directory works on litestl's targets.
- Every push-tier test's program is still built.
- The PowerShell steps are sound.

### What 4 minutes needs

A job is roughly:
- **Setup:** checkout with the submodule, apt or the ccache download, and two cache restores;
  about 30–60 s.
- **Configure:** about 10 s.
- **Build.**
- **Tests:** 73–215 s now.

A cold build cannot fit. Even all-hit builds still link about 200 executables. The measurement
below decides how much test time is left, and whether the sanitizer presets need more
`san_slow` tests.

### Results

**Cold run, CI run 50672678987** (`2c64a37`, empty caches):

| Preset | Job (s) | Build (s) | ctest (s) | Cache hits | Cache after (GB) |
|---|---|---|---|---|---|
| clang-cl-rel | 537 | 422 | 65 | 0% | 0.04 |
| gcc-ubsan | 654 | 535 | 72 | 0% | 0.29 |
| gcc-asan | 673 | 525 | 127 | 0% | 0.25 |
| clang-rel | 705 | 572 | 76 | 0% | 0.04 |
| clang-noint128 | 854 | 735 | 96 | 0% | 0.04 |
| msvc-asan | 883 | 744 | 97 | 25% | 0.28 |
| clang-v3 | 1014 | 881 | 106 | 0% | 0.04 |
| gcc-tsan | 1055 | 916 | 98 | 0% | 0.37 |
| gcc-rel | 1094 | 948 | 105 | 0% | 0.04 |
| msvc-rel | 1275 | 1095 | 134 | 26% | 0.08 |

- Setup (checkout, apt or the ccache download, cache restores) took 15–40 s, and configure
  1–15 s.
- Saving the cache took 1–12 s.
- **The test budget is met everywhere:** ctest took 65–134 s per job. The sanitizer presets
  went from 215–313 s to 72–128 s with the occupancy tests relabelled.
- `check_shared_symbols` passed on clang-cl-rel and msvc-asan, skipping the unbuilt tests.
- The clang release presets still fail `test_occupancy_random`, the failure already on master.

**Warm run, CI run 50675050296** (`932fd71`):

| Preset | Job (s) | Build (s) | ctest (s) | Cache hits |
|---|---|---|---|---|
| clang-rel | 116 | 11 | 84 | 100% |
| gcc-rel | 139 | 19 | 87 | 100% |
| clang-v3 | 155 | 15 | 105 | 100% |
| clang-noint128 | 157 | 15 | 113 | 100% |
| msvc-asan | 164 | 37 | 76 | 99.5% |
| gcc-tsan | 168 | 47 | 98 | 100% |
| clang-cl-rel | 170 | 23 | 84 | 99% |
| gcc-ubsan | 190 | 54 | 86 | 100% |
| msvc-rel | 217 | 28 | 138 | 99.5% |
| gcc-asan | **241** | 46 | 173 | 100% |

- **Every job is within 4 minutes except gcc-asan, 1 s over.**
- Its tests were 35% slower than on the cold run (1,319 s summed against 977 s). Runner speed
  varies that much between runs.
  - `test_treelets` took 107 s and `test_curves_heightfield` 86 s, against 56 s and 43 s
    before.
  - → Both are now `san_slow`.
  - **Confirmed in CI run 50675627346** (`20835aa`): every job took 137–211 s, gcc-asan 183 s;
    99–100% cache hits.
- A warm build takes 11–54 s, configure 1–23 s (Windows runs vcvars), and setup 15–40 s. That
  leaves about 150 s for the tests: the budget report now warns over 150 s.
- No cache was saved where every compile hit. The Windows jobs missed 2–4 compiles and saved in
  3–13 s.
- **What still breaks the budget:**
  - a change to a widely included header, which misses on most test objects (a cold build is
    9–18 minutes);
  - the first run after GitHub evicts a preset's cache;
  - a branch's first run before master has saved its caches.

  A shared precompiled header for the tests (57% of compile time) is the follow-up that would
  shrink those.

## Follow-ups (not in this plan)

- **Bring sanitizer coverage back:** make the heaviest `san_slow` tests honour
  `LITESTL_TEST_SCALE_DIV`, which the sanitizer presets already set to 4 but only six tests read.
  Start with `test_csg_repair`, `test_uv_metrics_probe`, `test_uv_expect_pack` and
  `test_edit_bvh`, which account for a third of the sanitizer time. Then drop their `san_slow`
  label.
- **Shorten the scheduled tier:** split `test_daylit_road` into `double` and `Lattice` tests and
  move its 1-band rebuild into its own test.
- **Build time:** 10–20 minutes per job, untouched here (ccache or sccache with `actions/cache`).
