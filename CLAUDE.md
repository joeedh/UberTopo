# CLAUDE.md

Project: UberTopo — a CAD kernel + procedural modeling core for modeling human and
natural environments at multiple levels of detail, used to develop and test drone
defense systems. See `docs/requirements.md`.

## Rules

* **Temporary comments** must be prefixed with `CLAUDENOTE:` so they can be stripped
  later (e.g. `// CLAUDENOTE: remove once the BVH refit lands`).
* **Debugging guide:** keep a running debugging guide in `docs/debugging/`. Whenever
  you diagnose a non-obvious problem, add the symptom, cause and fix/technique to the
  topic file that fits it, and list its title in the index, `docs/debugging.md`.
  UV generation's entries (`uv/`, uvlab, the UV tests) go in the `uv-*.md` topic files,
  listed in `docs/debugging-uv.md`.
* **Design docs** go in `docs/`.
* **Research docs** go in `docs/research/`. If a research doc grows large, split it
  into smaller, topic-focused files.
* **Plans** must be saved to the repo in `docs/plans/`. Before implementing a plan,
  pressure test it with an agent that has a fresh context (one that has not seen
  the discussion that produced the plan); record the review's findings and any plan
  changes in the plan file.
* **Source file size:** when a source file exceeds **40 KB**, split it, using an
  intelligent subdirectory layout as needed. This does not apply to auto-generated files.
* **Writing documents:** when writing documents, never copy the style from other documents.
* **Docs index:** maintain `docs/index.md`. Every time a doc is added, moved, renamed
  or removed under `docs/`, update the index in the same change.
* When a **documentation file grows past 35KB** split it into smaller files.  Try to create/use 
  an intelligent subdirectory tree.  When splitting plan files, create a master task list file that
  links to individual post-split files.  When spitting debugging.md create a docs/debugging/ folder
  and put split files there.

### Subagents
- Give each stage of work to a fresh subagent with a short written brief. Don't send the next stage to one that has
  already finished: its whole old context is written to the cache again.
- A subagent's prompt cache lasts 5 minutes. While waiting for a long build or test run, it must not end its turn and
  sleep until the command finishes: wait in steps of under 5 minutes (for example a check with a 4 minute timeout)
  until the command is done. Say so in the subagent's brief.

## Lint

* **`pnpm lint` must pass before work is done.** It runs `pnpm lint:comments`, which is
  `commentlint` over code comments and markdown. Run `pnpm install` once first.
* Check only the files you changed with `pnpm exec commentlint <files>`.
* `.commentlintrc.json` has the settings; it skips `source/litestl`, `third_party` and
  `docs/plans`.
* Fix a finding by rewriting the sentence in plain words and keeping every fact in it.

## Tests and CI tiers (`docs/building.md`, "Test tiers")

* **Push CI runs the push tier: at most 4 minutes per job, build included.** Tests labelled `long`
  (slow everywhere) or `san_slow` (slow under sanitizers) run only in the full tier: the
  `ci-full.yml` workflow, four times a day on master.
* **Local tests: at most 10 minutes of running the permanent unit tests per session in any hour**
  (the owner's rule, changed 2026-12-25).
  - Builds, experiments, throwaway prototypes and measurements don't count.
  - At the limit, carry on with other work and never wait for the hour to end. Say which tests
    didn't run.
  - Run narrow selections locally, e.g. `ctest --preset clang-rel-full -R <regex>`.
* **Before calling work done, get the full-tier tests that bear on it run.** building.md has a
  table of areas and their tests. The long random tests and sweeps run a sample by default;
  configure with `-DUT_WHOLE_SWEEPS=ON` for all of it after a change to the code they cover.
* **Don't wait on CI.** Push and carry on with other work; don't sit on a CI watch.
  forgedcc-ci-monitor watches CI, including UberTopo's scheduled `CI full` runs, and fixes
  failing tests.
* **Check the latest scheduled `CI full` run** before trusting master. Look at the run once;
  don't watch it.
* **Keep the push tier within budget.** If a new or grown test pushes a job's tests over their
  share (the budget report in each job's summary warns), label it `long` or `san_slow`, giving
  its measured time. A program whose tests are all `long` goes on `UT_BUILD_FULL_TIER`'s list
  in the top-level `CMakeLists.txt`.

## Notes

* **Changing columns is its own undo step.** The editor can't add, remove or rename an
  attribute column inside a transaction. `Editor::edit_columns` makes a list of such
  changes as one barrier transaction, so an operation that adds columns (for example a
  layout's first UV `unwrap`) takes one undo step for all of them, plus one for its
  values. A refusal after the barrier undoes it. Accepted by the owner (2026-12-21,
  `docs/design/uv.md`, "Layouts, commands and undo"; `uv/api.h`).

## Technology (see `docs/decisions.md`)

* **C++20 on [litestl](https://github.com/joeedh/litestl)** (DEC-001), included as a git
  submodule at `source/litestl` (DEC-003); `source/` is the include root. Follow
  litestl's conventions: its containers (`util::Vector/Map/Set/...`) over the STL in hot
  paths, allocate via `litestl::alloc`, hash via `litestl::hash`, `.h`/`.cc` files, its
  test harness, and `path` instead of `std::filesystem`.
* **We own litestl and may change it.** Put general-purpose additions (RNG, hashing, wide
  ints, predicates, containers, N-API runtime) in litestl.
  - Commit the change in the submodule and push it to a feature branch there. Push to
    `master` only if told to.
  - Then bump the submodule pointer.
  - Keep B-splines in UberTopo.
* **TypeScript/Python glue goes through litestl's binding system** (`defineBindings()`).
  The UX runs in an NW.js shell (DEC-006; N-API migration and Python deferred) and loads UberTopo as a **native
  N-API addon**, not WASM (DEC-005). Use raw C N-API (`node_api.h`), never
  node-addon-api.
* **Avoid third-party libraries in the core** (DEC-002). Allowed: litestl and what it
  vendors (Eigen, lz4); protobuf, compression/decompression libraries, a LAZ library,
  and third-party format converters (DEC-004); OpenSubdiv (DEC-033). Simulation features may run external
  solvers and meshers as separate programs that the user installs, never linked (DEC-030).
  Manifold is a candidate exception that needs an explicit decision before linking. GPL or other third-party code (CGAL,
  Clothoids) may be used only as an offline test oracle, never linked. For geometry, we
  re-implement published algorithms by default.
* **B-rep storage is struct-of-arrays modelled on Sculptcore's mesh** (DEC-006). Use
  `docs/research/sculptcore-brep-reference.md` and Sculptcore's `source/mesh/` (MIT,
  same author) as reference.
* **Use C++20 concepts** to constrain templates (DEC-007). The coordinate numeric type
  is a template parameter of the geometry core (constrained by a coord/predicate
  concept); attributes, IDs and topology columns are not templated on it.
* **Named attributes are compile-time schemas** (DEC-012). Declare builtin attributes
  with `attr::AttrDef` / `attr::Schema` / `attr::TypedGroup` (litestl `attr/schema.h`)
  and access them as `group.get<"name">()`. Never index builtin slots by hand. Optional
  attributes use `attr::ensure<Def>` / `attr::find<Def>`, so a name is never spelled
  apart from its type.
* **The attribute system is open:** custom attribute column classes register through a
  polymorphic column interface. Don't add central `switch`/trampoline dispatch over all
  attribute types; per-column virtual dispatch is fine, but keep per-element hot loops
  on typed columns.

## UberTopo and coredcc (DEC-027)

UberTopo must run without coredcc: generators run on worker threads, in batches, in
simulations and in games, where there is no document. Only authoring needs coredcc.

* **Nothing outside `dcc/` and its tests (`tests/dcc/`) includes or links coredcc.** The
  test `check_coredcc_includes` enforces this for includes.
* **Each procedural system has a run part and, if it needs one, an author part,** in
  separate targets. Only the author part links coredcc. Build the run part first, with
  tests that don't build coredcc. The graph evaluator is a run part in its own target,
  depending on litestl and `ident/` only.
* **A modeling operator** (extrude, make a box, cut an opening) **is a plain function.** One
  that changes a body works over `Editor<C>`; one that makes a new body may use the bulk
  `Builder<C>` (PD-005, `docs/procedural-decisions.md`). Its coredcc command only checks the
  inputs and calls it.
* **Generators name materials by meaning** ("brick", "asphalt"). They never refer to
  `render.Material`. The kit `render` lives in forgedcc, so using it would make UberTopo and
  forgedcc depend on each other.
