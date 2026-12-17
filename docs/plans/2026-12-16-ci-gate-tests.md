# Gate tests: cheap checks that decide whether the slow UV and daylit tests run

Status: **implemented** (2026-12-16; v2 after a fresh-context pressure test, see "Pressure test"). Verified on clang-cl-rel only; the CI presets are untried.

## Why

- CI run 49459395697 (master, 2026-12-15): `test_daylit_road` took 870-1320 s and the
  `test_uv_*_long` tests 650-1110 s on almost every job. Together they set each job's wall time
  (790-1725 s).
- When UV or road code is broken, those tests still run to completion and fail one by one, 15-25
  minutes into the job. A cheap test that fails first lets CTest skip them.
- A gate saves time **only when something is broken**. A green run pays the gate's few seconds and
  saves nothing. Shortening green runs is a separate job (shrinking the slow tests, or a nightly
  `long` job) and is out of scope here.

## Mechanism: CTest fixtures

- The gate is an ordinary test with `FIXTURES_SETUP <name>`.
- Each protected test has `FIXTURES_REQUIRED <name>`.
- CTest runs the gate first. If it fails, the protected tests are reported "Not Run" and `ctest`
  exits nonzero.
- Works with `-j`, `-R` and `-L`: selecting a protected test pulls its gate in.
- No change to `ci.yml` or the presets.

## Decisions (owner, 2026-12-16)

- UV gate: **a new smoke test**, not a reused fast test.
- Daylit gate: time `plan_daylit` first. Measured 0.74 s Release (`bench_daylight`, clang-cl-rel;
  both fits 292 ms). Almost all of the 1100 s is `build_terrain`, `place_daylit` and validation
  (14 s, 10-23 s, 14-19 s in f64, repeated for Lattice), after the plan.
- Golden snapshots, if needed, are **committed**, not CI artifacts. See "Goldens".

## UV gate: `test_uv_gate`

- New file `source/ubertopo/tests/test_uv_gate.cc`, linked against `ut_uv_eval` like the family tests.
- Runs the existing family sweep (`ue::run_family`) for each of the five methods over a fixed list of
  small case ids, with the same table entries and the same floor check the family tests use:
  - LSCM (`expect::kLscm`), Tutte mean-value (`kTutte`), ABF++ (`kAbf`), ARAP (`kArap`) and
    Tutte+SD (`kTutteSd`).
  - Cases: S1 (planar grid), S2 (cylinder strip), D1 (hemisphere), T8 (single triangle, n-gon, face
    with a hole).
- Measured through the existing family executables with `--case`: all 20 (method, case) runs take
  1.5 s together in Release, all pass.
- `run_family` reads its case filter from `FamilyArgs`. Its members are public, so the gate does
  `FamilyArgs a(0, nullptr); a.only = id;` and `uv_family_test.h` is not touched.
- Not copied from the family tests: ARAP's `lin.scalar > 0` check. It counts scalar factorizations
  over the whole sweep and fails on a subset (S1, S2 and T8 run none). The gate leaves it out.
- Known failures: the family tests pass `{}`, so the gate does too. A new known failure added to a
  family test must be mirrored here, or the gate would disagree with the family test. The gate's
  header comment says so.
- Goldens: none. The expectation table (`gen/uv_cases/expect_*.cc`) is already the committed oracle.
- Gate scope (v2): tests with the `long` label whose name matches `test_uv*` or `test_tess_overlay*`.
  One loop over the directory's `TESTS` property, placed after the last `set_tests_properties`
  in `source/ubertopo/tests/CMakeLists.txt`, so a new long UV test is covered without editing a
  list. Fast UV tests are not gated.

## Daylit gate: `test_daylit_road --quick`

- `test_daylit_road.cc` `main()` gets a `--quick` flag. It runs the plan section only and returns:
  - `plan_daylit` at 4 bands, the station, switch, fill, cut and `end_pieces` checks,
  - the 1-band plan and its bit-identity with the 4-band plan,
  - `plan_reprofile` and "the switches move".
- It stops before `test_daylit<double>` and `<Lattice>`, which hold the 1100 s.
- Registered as `add_test(NAME test_daylit_road_quick COMMAND test_daylit_road --quick)` with
  `FIXTURES_SETUP daylit_gate`. The full `test_daylit_road` gets `FIXTURES_REQUIRED daylit_gate`.
- Expected cost: about 1-2 s Release (0.74 s plan plus the 1-band plan and the reprofile). To be
  measured when built.
- What it catches: breakage of the fitter and reprofiler. It does not catch breakage of terrain
  building, placement, validation or edits. Widening it (a small-tile `build_terrain` and
  `place_daylit`, 10-25 s) is deferred until a break gets past the plan-only gate.
- Protected: `test_daylit_road` and `test_tess_cache_road` (it calls `plan_daylit`). Not protected:
  `test_road_terrain` (doesn't call it) and `dcc/test_dcc_tess_refresh`.

## Goldens

- Nothing new is needed for either gate. The UV gate reads the committed expectation table, and the
  daylit quick mode reuses the test's own bounds and bit-identity checks.
- If one is added later: commit it under `source/ubertopo/tests/data/` (as `road_oracle.inc`,
  `curve_oracle.inc` and `utcx_*.inc` are), keep it under about 50 KB, and regenerate it with an
  explicit flag whose diff is reviewed. A CI artifact cannot be a test input: reruns, fork PRs and
  local runs would not have it, and it expires. Artifacts are for outputs (an actual-vs-expected
  dump on a gate failure, like the existing `LastTest.log` upload).

## Risks

- A flaky gate hides every protected test. Both gates must be deterministic. The UV gate runs the same
  code as the family tests; the daylit quick mode is a prefix of a test that already pins these.
- Gate coverage drift: the UV gate's case list and the family tests' known-failure lists can diverge.
  Mitigated by the comment above and by the gate running the same table entries.
- Windows shared-library mode (`UT_TESTS_SHARED`): `ut_test` already handles it. The gate uses
  `ut_test` and the same libraries as the family tests, so it needs no special case.
- Fixture dependents report "Not Run", not "Failed". CI already treats a nonzero `ctest` exit as a
  failure, and the gate's own failure is the first line of the log.

## Done criteria

- With a deliberately broken UV method, `ctest -j` fails `test_uv_gate` and reports every other UV
  test "Not Run".
- With a deliberately broken `plan_daylit`, it fails `test_daylit_road_quick` and reports
  `test_daylit_road` "Not Run".
- On a green tree both gates pass, and the protected tests run as before.
- Times of both gates recorded here.

## Pressure test

Reviewer: a fresh-context agent that had not seen the discussion. It built a scratch CMake project
to check the mechanism: a failing `FIXTURES_SETUP` gate plus dependents registered by a loop over
`get_directory_property(TESTS)`. Plain `ctest -j4` and `ctest -R <dependent>` both ran the gate
first, reported the dependent "Not Run", and exited nonzero (8). Nothing in `ci.yml` or the presets
(`-R`, `-L`, stop-on-failure) interacts with fixtures. CMake minimum is 3.20, enough for both.

Findings and what changed (v1 -> v2):

- **Wrong claim:** `test_tess_cache_road` does call `plan_daylit` (`test_tess_cache_road.cc:70`), as
  does `dcc/test_dcc_tess_refresh.cc:62`. `test_road_terrain` doesn't. v2: `daylit_gate` protects
  `test_daylit_road` and `test_tess_cache_road`. The dcc test sits in the coredcc block, is not
  long, and stays outside.
- **Scope too wide and too narrow:** the `test_uv_*`/`test_uvlab_*` name rule would gate seconds-long
  tests (`test_uv_json`, `test_uv_layout*`, `test_uv_metrics*`, the family tests) and so hide which
  method broke, and it missed `test_tess_overlay_long`. v2: the UV gate protects only tests that
  carry the `long` label and whose name matches `test_uv*` or `test_tess_overlay*`. Fast tests keep
  running, so a break still shows where it is. `test_edit_random`, `test_topo_determinism` and
  `test_road_terrain` are long but not UV, so they stay ungated.
- **Loop placement:** after the last `set_tests_properties` (the `test_daylit_road` line), because it
  reads each test's `LABELS`, and it must not set the requirement on the gate itself.
- **No header change:** `FamilyArgs` has public members, so the gate does
  `FamilyArgs a(0, nullptr); a.only = id;`. The fallback constructor is dropped.
- **`test_daylit_road.cc`:** `main()` takes no arguments today, so it becomes
  `main(int argc, char **argv)`, and `--quick` returns `ut_test_end()` right after the "the switches
  move" check, before `test_daylit<double>`. The prefix is self-contained (it uses only `plan` and
  `plan2`).
- **Quick test properties:** `test_daylit_road_quick` carries `FIXTURES_SETUP daylit_gate`. `add_test`
  does not copy `test_daylit_road`'s properties, so they are set explicitly. *(v2 said "no `long`
  label", accepted because the gate would then run uselessly in the presets that exclude `long`.
  Superseded in v3, below.)*
- **Missing family setup:** the gate also runs `test_default_start()` (Tutte+SD, cheap, 4x2 strip)
  and the Tutte uniform-weights pass (family 0, floor only), as the family mains do.
- **Thin cells:** on S2 and D1, Tutte and Tutte+SD have no table entries, so the gate checks only
  the floor there. Accepted: S1 and T8 carry entries.
- Known-failure lists: none exist in the five gated family mains, so the drift risk is nil today.
  The comment in the gate stays.
- `test_uv_pins.cc` has an uncommitted change in the working tree. The gate doesn't touch it.

## Implementation results (clang-cl-rel, Release)

- `test_uv_gate` passes in 0.7-0.9 s; `test_daylit_road_quick` in 1.5-1.7 s.
- Fixtures attach as designed: `ctest --show-only=json-v1` shows `FIXTURES_REQUIRED uv_gate` on the long UV
  tests (`test_uv_expect_tutte_long`, `test_tess_overlay_long`, ...) and `daylit_gate` on `test_daylit_road`
  and `test_tess_cache_road`. `test_uv_json`, `test_tess_overlay` and the other fast tests carry none.
- Broken-gate check (temporary `UT_CHECK(false)` in each gate, reverted): `test_uv_gate` and
  `test_daylit_road_quick` Failed; `test_uv_expect_tutte_long`, `test_uv_api_long`, `test_daylit_road`
  and `test_tess_cache_road` reported Not Run; `test_uv_json` still ran and passed; `ctest` exited nonzero.
- Left out of the gate, as planned: Tutte+SD's `test_default_start` (a local function of that test's file, so
  not callable from the gate), ARAP's scalar-factorization count, and the trail printers.
- Not verified: the sanitizer, MSVC, gcc and `UT_TESTS_SHARED` builds. CI is the check for those.

## v3: both gates carry the `long` label (after CI run 49868785591)

- The review's point (a gate without `long` runs in the presets that exclude `long` and guards
  nothing there) was accepted as harmless on an estimate of "a few times the Release time". CI
  measured it: `test_uv_gate` 25-53 s and `test_daylit_road_quick` 37-60 s in each of the four sanitizer
  jobs (gcc-asan, gcc-tsan, gcc-ubsan, msvc-asan), where `test-sanitized` excludes `long`, so none
  of the guarded tests run (no `test_daylit_road` or `*_long` test appears in those logs).
- Both gates now carry `LABELS long`, so a preset that excludes `long` excludes the gates with the
  tests they guard. `-L long` selects both. Release jobs are unchanged.
