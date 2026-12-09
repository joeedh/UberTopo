# Debugging Guide

Running log of debugging techniques, known pitfalls and their fixes. Add an entry
whenever a non-obvious problem is diagnosed.

Entry format:

```
## <short symptom>
- **Symptom:** what was observed
- **Cause:** root cause
- **Fix / technique:** how it was found and fixed
```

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

## Predicate oracle mismatches only on subnormal inputs
- **Symptom:** rare `incircle` failures in `test_predicates` near-filter cases; every
  failing case contained a subnormal coordinate (`0x0.000...p-1022`).
- **Cause:** the generator perturbed a coordinate that was exactly 0 by "k ulps",
  producing subnormals. These lie outside the documented exact domain (0 or |x| in
  [2⁻¹⁵⁰, 2²⁰⁰]), where products underflow.
- **Fix / technique:** generators never perturb zero coordinates. Debug builds of the
  predicates abort on out-of-domain inputs; run the predicate tests in Debug once when
  changing generators.

## Leak tracker reports `insphereexact scratch` blocks
- **Symptom:** litestl's leak tracker listed many 180 KB "insphereexact scratch" blocks
  at the end of `test_predicates`.
- **Cause:** the predicate port generator inserts `alloc::release` before the return,
  but its regex didn't match the actual return-statement form, so nothing was
  inserted.
- **Fix / technique:** the generator now asserts that it rewrote exactly one return.
  `test_end()` returns failure on leaks, so leak regressions fail the suite.

## ASan stack-buffer-overflow inside `fast_expansion_sum_zeroelim`
- **Symptom:** gcc Debug + ASan reported a stack-buffer-overflow read in
  `litestl::math::pred::detail::fast_expansion_sum_zeroelim`, reached from
  `orient2dadapt`. The release builds and all oracle tests were fine.
- **Cause:** Shewchuk's original code does `enow = e[++eindex];` even when `eindex`
  reaches `elen`. The value is never used, because the loop conditions check the index,
  but the read is one element past the end of the array, which is undefined behaviour.
- **Fix / technique:** the port generator rewrites these reads as bounded reads
  (`(++i < elen) ? e[i] : 0.0`). Behaviour is unchanged, as the predicate and digest
  suites confirm. Run the ASan configuration whenever vendored or ported numeric code
  changes.

## litestl leak report lists objects at `test_end()`
- **Symptom:** a new attribute test printed "Vector data", "RcBuffer" and
  "attr::Column" blocks and exited 1, although nothing actually leaked.
- **Cause:** `test_end()` runs the litestl leak tracker. Objects declared in `main()`
  are still alive at that point.
- **Fix / technique:** put test bodies in functions or blocks, so every object is
  destroyed before `test_end()`. Threaded tests also compare `alloc::getMemorySize()`
  with a baseline, because the per-thread tracker lists can't see worker-thread
  allocations.

## gcc ASan fails on pre-existing litestl tests
- **Symptom:** under gcc Debug + ASan, `test_task` failed with LeakSanitizer reports,
  and `test_binding_system` with a `new-delete-type-mismatch`.
- **Cause:** LeakSanitizer flagged intentional process-lifetime allocations (the
  per-thread tracker list, and binding descriptors that are deliberately never freed).
  `BindingBase` lacked a virtual destructor while being deleted through base pointers,
  which is real undefined behaviour.
- **Fix / technique:** `tests/lsan.supp`, wired through ctest's `ENVIRONMENT`, and a
  virtual `~BindingBase()`. To reproduce outside ctest, set
  `LSAN_OPTIONS=suppressions=<litestl>/tests/lsan.supp`.

## `alloc::NewArray` constructed only its first element (fixed)
- **Symptom:** none observed in practice (no callers in litestl or Sculptcore). Found
  while reading `util/alloc.h` during P1.
- **Cause:** two bugs.
  - `new (elem) T(...)` never advanced the pointer, so slot 0 was constructed `size`
    times and slots 1 onwards were never constructed.
  - The by-value arguments were `std::forward`ed inside the loop, so movable arguments
    were moved from on the first iteration and later elements would have got
    moved-from values.
- **Fix / technique:** construct `elems + i` from lvalue copies of the arguments, with
  `size_t` indices (in `DeleteArray` too). The regression test `tests/test_alloc.cc`
  checks each slot's self-pointer and a heap-allocated string argument; it fails on the
  old code (23 asserts) and passes now. A placement-new loop must advance its target,
  and arguments must not be forwarded more than once.

## Attribute model suite diverges only in Release: NaN payloads
- **Symptom:** `test_attr_model` passed in Debug, under all sanitizers, and with gcc,
  but failed in clang Release. The only differing values were NaNs with different
  payloads (e.g. `0x7fc0000e` vs `0x7fc00001`).
- **Cause:** when arithmetic combines NaNs, IEEE 754 leaves the result's payload
  unspecified. On x86 the first operand's payload propagates, and an optimiser may
  legally swap the operands of commutative operations. The payload produced by
  Interpolate, WeightedMean or Sum therefore depends on the compiler and optimisation
  level.
- **Fix / technique:** arithmetic mix kernels canonicalise NaN results to the default
  quiet NaN (`0x7fc00000` / `0x7ff8000000000000`). Copy policies still preserve
  payloads. Any deterministic floating-point output must canonicalise NaNs produced by
  arithmetic. The model suite now prints the first differing index and the raw bytes
  on a content mismatch, which made this a one-run diagnosis.

## TSan heap-use-after-free in `AttrGroup::remove` (litestl `Vector::remove_at`)
- **Symptom:** gcc TSan reported a heap-use-after-free and double frees inside
  `util::Vector<AttrGroup::Slot>::remove_at`, reached from `AttrGroup::remove`. Other
  configurations passed silently.
- **Cause:** a pre-existing litestl bug. For non-trivially-copyable `T`, `remove_at`
  ran `data_[i].~T()` and then **move-assigned into the destroyed object**. For an
  owning type (a `UniquePtr` inside `Slot`), the assignment freed the dangling pointer a
  second time.
- **Fix / technique:**
  - Shift by move-assignment, which releases the removed value, and destroy only the
    vacated last slot.
  - The regression test `test_vector.cc` `test_remove_owning` uses an
    ownership-tracking element type; it fails on the old code (29 asserts) and passes
    now.
  - Lesson: run the sanitizer configurations on new container usage patterns. Owning
    element types exercise paths that trivially copyable ones skip.

## Line endings silently changed by edit scripts
- **Symptom:** a 72-line change to a litestl test showed as a 238-line diff.
- **Cause:** several litestl files use CRLF line endings. Python's text-mode
  read/write converted them to LF.
- **Fix / technique:** restore with a binary rewrite, and check
  `git diff --ignore-cr-at-eol --stat` against the original. When scripting edits to
  litestl files, open them in binary mode or preserve `newline=''`.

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

## Builder rejects a hand-written hole as `HoleOrientation`
- **Symptom:** radial-order fixtures with a hole failed to build, reporting
  `HoleOrientation`.
- **Cause:** the fixture's hole loop was counter-clockwise, the same winding as the
  outer loop. The builder enforces opposite windings, because a hole wound like its
  outer loop makes the wall's half-plane at the hole edge point into the hole. That
  gives false coplanar ties and wrong regions (P2 plan review, finding 6).
- **Fix / technique:** wind holes clockwise when seen from the face's front, so the
  face interior is to the left of every coedge. To check a hand-written loop, compute
  its shoelace sum in the face's own (u, w) coordinates.

## Crash in `build_regions()` after freeing elements
- **Symptom:** a segfault in `build_regions()`, at the union-find `find`, on a complex from which a fence had been freed. Under ASan it showed up as a wild index into the face-side array.
- **Causes**, both in a test helper:
  1. It picked "sheets in region 0" to free, which also matched open-window walls. Those share edges with other walls, so freeing them left dangling radial links.
  2. It freed coedges while walking their loop. `Domain::free` resets every column but `.gen`, including `.c.next`, so the walk stopped after the first coedge. The remaining coedges stayed live on freed loops and faces, with `.l.f = NONE`.
- **Fix / technique:**
  - free only components that are closed under edge adjacency;
  - collect elements first, then free them;
  - `build_regions()` assumes a complex that passes the combinatorial validator. Run `validate()` first when a crash shows up there.

## LeakSanitizer reports `getMemList` leaks in UberTopo tests
- **Symptom:** under gcc ASan, `test_topo_regions`, `test_topo_freeze` and `test_topo_determinism` failed with LeakSanitizer "direct leak" reports, each with `getMemList` (`litestl/util/alloc.cc`) on the stack. The P2a tests passed in the same configuration.
- **Cause:** litestl keeps one leak-tracker list per thread and deliberately never frees it. P2b is the first UberTopo code to allocate inside pool worker threads (`parallel_for_chunks` in `build_regions`), so those lists now exist. litestl's own ctests pass `tests/lsan.supp`, but UberTopo's didn't.
- **Fix / technique:** `ut_test()` sets `LSAN_OPTIONS=suppressions=<litestl>/tests/lsan.supp`. The real leak check is still each test's `alloc::getMemorySize() == baseline` assertion. Suppress only by the intentional-allocation function name, never by test.

## "Redefinition of `UniquePtr`" when a header includes `util/memory.h` twice
- **Symptom:** clang reported redefinitions of `shared_ptr`, `weak_ptr`, `UniquePtr` and `make_unique` from `util/memory.h` as soon as a second header (`attr/pool.h`) included it.
- **Cause:** litestl's `util/memory.h` had no `#pragma once`. Earlier code happened to include it only once per translation unit.
- **Fix / technique:** add the guard (done in P1b). When a litestl header produces redefinition errors, check its first line before suspecting include paths.

## A `function_ref` bound to a lambda temporary
- **Symptom:** in `test_attr_pool`, a `collect` with `Roots::accept` set failed on a column that held no offending refs; the same call had passed earlier in the test.
- **Cause:** `PoolStore::AcceptFn acc = [&](...) {...};` binds a `util::function_ref` to a lambda temporary that dies at the end of the statement, so later calls read a dangling object.
- **Fix / technique:** name the lambda first (`auto f = [&](...) {...}; AcceptFn acc = f;`). The same applies to `AttrGroup::PolicyFn` and `ColumnFilter`, which are also `function_ref`s.

## Dynamic Temp columns vanish after an `AttrGroup` round trip
- **Symptom:** the pool model test failed after a write/read round trip, and later `remove("dyn")` failed, for a dynamic column created with `ColumnFlags::Temp`.
- **Cause:** `AttrGroup::write` skips dynamic Temp and Derived columns entirely, not just their data. Builtin Temp columns keep their slot and come back with default values.
- **Fix / technique:** after reading, treat a dynamic Temp or Derived column as absent, and `ensure` it again if needed.

## Building the configuration matrix on the Windows workstation
- **Retired 2026-11-21:** the matrix now runs in GitHub Actions, and the local
  check builds natively on Windows (`docs/building.md`). This entry and the WSL
  entries below are kept as history.
- **Symptom:** the matrix needs Linux gcc and clang with ASan, UBSan and TSan, but the Windows host has only MSVC and clang-cl.
- **Fix / technique:**
  - Use WSL Debian, with `clang gcc g++ cmake ninja-build git` installed from apt.
  - Point the sources at `/mnt/c/dev/UberTopo` and put the build directories under the WSL home (`~/b/<proj>-<cfg>`); that is much faster than building on `/mnt/c`.
  - Working copies on Windows are CRLF (`core.autocrlf=true`), so scripts that patch files must preserve each file's line endings.

## TSan: "FATAL: ThreadSanitizer: unexpected memory mapping" under WSL
- **Symptom:** in the gcc TSan configuration every test failed within 0.01 s with `FATAL: ThreadSanitizer: unexpected memory mapping 0x...`. The other configurations passed.
- **Cause:** the WSL2 kernel (6.18) randomises mmap addresses with more bits than gcc 14's TSan runtime expects. Fixing that through `vm.mmap_rnd_bits` needs root.
- **Fix / technique:** run the TSan tests with ASLR disabled for the process, which needs no root: `setarch $(uname -m) -R ctest ...`, or the same prefix on a single test binary.

## Editor journal empties itself after a failed primitive
- **Symptom:** after any failed primitive, the next `undo()` returned `JournalStale`, or the journal was empty.
- **Cause:** the journal detects writes made outside the editor by comparing the complex's version stamp with the stamp after the last journaled step. A rollback restores bytes but issues *new* column version stamps, so the restored complex looked externally modified.
- **Fix / technique:** re-sync the journal's expected version after a full rollback, and at `begin` when the journal is already consistent (`editor_impl_txn.h`).

## Use-after-free on a dynamic column after undoing `rebuild_regions`
- **Symptom:** ASan heap-use-after-free in `Column<...>::operator[]` right after `Editor::undo()` (test_edit_primitives, the pool-roots test).
- **Cause:** undoing a barrier restores a whole-complex snapshot by move-assignment, which replaces every group's column objects. Pointers to dynamic columns taken earlier now dangle.
- **Fix / technique:** fetch column pointers again (`group.find<...>(name)`) after undoing a barrier. Builtin columns are reached through slots and are unaffected. The same holds for `io::read`.

## `validate_global` hangs and allocates without bound
- **Symptom:** a test sat at 100% CPU with memory growing past 800 MB inside `validate_global` (in `test_edit_random`, and later in `test_edit_primitives`).
- **Cause:** faces whose triangulation step returned early without reporting kept uninitialised `FaceMesh` bounding boxes. The uniform contact grid then iterated over astronomically many cells. The early return came from a refactor's text substitution that also matched a deeper-indented `continue`.
- **Fix / technique:** every live face that isn't fully built gets a bounding box from its vertices. When converting a loop body to a lambda, replace `continue` only at the loop's own nesting level, and re-run the full suite before trusting the refactor.

## Validator reports `NonPlanarFace` for a face that is planar
- **Symptom:** `split_face` failed validation with `NonPlanarFace` on a planar face.
- **Cause:** the chord ran between two vertices on one straight side (a midpoint inserted by `split_edge` lies between them), so one child's corners were all collinear. `face_is_planar` reports degenerate faces as non-planar.
- **Fix / technique:** `split_face` now checks both children for degeneracy first and returns `DegenerateLoop`.

## Bash heredocs with apostrophes fail in this environment
- **Symptom:** `python - <<'EOF' ... EOF` in the Bash tool failed with `unexpected EOF while looking for matching '` whenever the script contained an apostrophe (for example in a comment like "doesn't"), even though the heredoc delimiter was quoted.
- **Fix / technique:** write multi-line scripts to a file in the scratchpad with the Write tool and run them with `python <file>`. Keep heredocs for scripts without apostrophes.
- **Related: backslash escapes don't survive either.** A `\\n` written inside a heredoc'd Python string reached the C++ file as a real line break, splitting a string literal (`missing terminating '"' character`). Generated C++ that contains escape sequences must come from a script file written with the Write tool, or be fixed afterwards with the Edit tool.

## Sanitizer configurations fail only when mutation checks run at the same time
- **Symptom:** in a matrix run, gcc-ubsan segfaulted and gcc-tsan failed in `test_edit_primitives`. The release and ASan configurations had passed, and rerunning the two configurations alone passed.
- **Cause:** the mutation script edits the shared source files in place while it builds in `ut-clang-rel`. The sanitizer configurations, compiling in parallel, built the mutated sources.
- **Fix / technique:** never run mutation checks while any matrix configuration is still building. Run them before or after the matrix, or in a separate worktree.

## `WireCrossesFace` for a wire that is meant to lie in a face
- **Symptom:** after P3b W8, tests that built a wire inside a face with `make_edge` followed by `embed_edge` started failing at the `make_edge` step with `Invalid`, and the report named `WireCrossesFace`.
- **Cause:** between the two calls the wire is a free wire lying in the face's plane. The validator treats a free wire as crossing any face it touches away from a shared endpoint, so the first primitive leaves the complex invalid.
- **Fix / technique:** create the wire already embedded, with the `in` argument: `make_edge(a, b, id, &e, EmbedTarget::face(f))`. Use the same pattern whenever an intermediate state would be invalid. Do it inside one primitive, or in a transaction validated on commit, never as two primitives each validated on its own.

## A mutation "survives" because the test binary was never rebuilt
- **Symptom:** a planted bug in the grid's rollback path left `test_edit_random` passing, so the new grid check looked useless.
- **Cause:** an earlier edit had broken the test file. A heredoc turned a `\n` escape into a real line break, so the file no longer compiled. The command sent ninja's output to `/dev/null` and then ran the test anyway, which executed the previous binary: no grid check and no mutant.
- **Fix / technique:** make every build-then-run command stop when the build fails. For example, `(ninja t > /tmp/b.log 2>&1 || { echo BUILD FAILED; exit 1; }) && ./t`. Treat a mutation that survives as a reason to check the build first, before concluding anything about the test.

## An evaluator returns garbage made of tiny doubles (`alloc::New` copies its arguments)
- **Symptom:** a curve evaluator built with `litestl::alloc::New<T>(tag, *this)` reported `eval_error()` values such as 5.4e-323, which are small integers read as doubles. Positions were wrong too.
- **Cause:** `alloc::New(const char *tag, Args... args)` takes its constructor arguments **by value**. The evaluator stores a `const Entry &` member, which bound to the by-value copy inside `New`, and that copy is destroyed when `New` returns.
- **Fix / technique:** pass a pointer (`New<T>(tag, this)` with a `const Entry *` constructor). Never pass an object that the constructed object will keep a reference to through `alloc::New` or `util::make_unique`.

## A curve's pieces bisect forever ("too many pieces")
- **Symptom:** `Cesaro2::make` refused simple curves (a 60 m cubic spiral, a 10 km chain) with "too many pieces", after bisecting to the depth limit.
- **Cause:** pieces were accepted only when their whole certified error was at most `kPieceTol·h`. Some terms are proportional to h, chiefly the heading uncertainty at the piece midpoint (δθ·h), so bisection cannot make them smaller relative to h. Once δθ is about 1e-14 rad, which a heading of 2.5 rad reaches through rounding alone, no piece can pass.
- **Fix / technique:** split an error budget into the terms bisection reduces faster than h (Taylor tail, coefficient uncertainty, recurrence rounding) and the terms proportional to h. Accept a piece on the first group, and keep both groups in the certified bound.

## A "structure hash" that excludes columns still changes when columns are added
- **Symptom:** structure goldens pinned before P4a W5, meant to prove that only geometry
  columns changed, failed after the switch. They used
  `AttrGroup::hash_into(h, keep)` with the geometry columns filtered out.
- **Cause:** the filtered group hash still covers the group's size and its builtin
  column count (`h.u32(builtins_)`). Adding builtins (`.e.range`, `.e.geom_flags`,
  `.g.curve_tol`) changes that count, filtered or not.
- **Fix / technique:** a hash meant to survive schema changes must hash the kept
  columns itself (name plus `ColumnBase::hash_into`, in `canonical_order()`). Pin it
  with the old code, and check that the switch leaves it unchanged before trusting it
  as a proof.

## `function_ref` from a const lambda does not compile
- **Symptom:** `reinterpret_cast from 'const (lambda) *' to 'void *' casts away
  qualifiers` in `litestl/util/function.h`, when a `const auto keep = [](...) {...};`
  was passed as an `AttrGroup::ColumnFilter`.
- **Cause:** litestl's `function_ref` stores a `void *` to the callable and does not
  accept const callables.
- **Fix / technique:** declare the lambda without `const` (`auto keep = ...`), or pass
  it as a temporary.

## A carrier fails `CurveEndpoint` at the end the test didn't build
- **Symptom:** a clothoid wire built as `make_vertex(a)`, `make_vertex(b)` at c(L),
  `make_edge(a, b)`, `set_edge_curve(e, ref, 0, L)` fails `CurveEndpoint` for some seeds,
  although b lies exactly on c(L).
- **Cause:** `make_edge` stores the ends in its own order, so `edge_verts(e)[0]` is not
  always `a`. The range (t0, t1) refers to `vs[0]` and `vs[1]`.
- **Fix / technique:** read `k.edge_verts(e)` and pass (L, 0) when `vs[0] != a`. To
  diagnose, print the carrier at both range ends next to both stored vertices: the end
  that matches exactly is not the failing one.

## Windows PowerShell's `Set-Content -Encoding utf8` writes a BOM
- **Symptom:** a header rewritten with
  `(Get-Content f -Raw) -replace ... | Set-Content -Encoding utf8 f` starts with
  `EF BB BF`.
- **Cause:** in PowerShell 5.1, `utf8` means UTF-8 with a BOM.
- **Fix / technique:** edit source files with the editor tools or a Python patch script,
  not PowerShell. Check with `head -c 3 f | od -c`.

## Code with `\n` written through a shell heredoc arrives broken
- **Symptom:** a patch applied through `python - <<'EOF' ... EOF` from Git Bash turns
  a C++ string literal's `\n` into a real line break (`missing terminating '"'
  character`), or a generated Python file gets an unterminated string. Inline
  `wsl -- bash -lc '...'` from Git Bash also lost `$variables`.
- **Cause:** the text passes through more than one layer of quoting and escape
  processing (Git Bash, the heredoc, the Python literal, WSL's command line), and one
  of them interprets the escape.
- **Fix / technique:**
  - Write patch scripts and shell scripts to files with the editor tools, then run
    them by path (`python script.py <root>`, `wsl -d Debian -- bash /mnt/c/.../x.sh`).
  - Never pass code containing backslash escapes through a heredoc or an inline
    command.

## Root clusters just inside a segment end make sliver pieces
- **Symptom:** the approximation of a curve gave pieces a few ulps long next to a
  segment join.
- **Cause:** the root partition cut at every root of the derivative polynomials,
  including clusters of roots within rounding of the segment end, where nothing
  changes.
- **Fix / technique:** cut only at the curve's breaks (continuity < `kSmooth`).
  Features (C∞ special parameters) are places, not cuts (plan P4a §11, W3).

## Staging a whole directory picks up other people's files
- **Symptom:** `git add docs` or `git add source/...` staged research documents and
  scratch output (`Testing/`) that belonged to someone else's work in the same
  checkout.
- **Fix / technique:**
  - Stage explicit paths only.
  - When a file holds both your change and someone else's unstaged edit, stage a blob
    built from `HEAD` plus your change:
    `git hash-object -w --no-filters <file>`, then
    `git update-index --cacheinfo 100644,<sha>,<path>`.
    This leaves the other edit in the working tree, unstaged.

## `content_hash` crashes under ASan on refs into another store
- **Symptom:** `test_edit_primitives` (`test_pool_roots`) passed in release builds but
  failed under gcc-asan (SEGV in `PoolStore::CanonicalMap::map`) and gcc-ubsan.
- **Cause:**
  - The test keeps a dynamic `Column<PoolRef>` whose refs point into its own
    `PoolStore`, not the complex's.
  - Since P4a, `content_hash` maps every ref column through `k.geom`'s canonical map.
    Those refs dangle there, so `canonical_map` failed.
  - The hash then mapped them through the empty map it left, and `CanonicalMap::map`
    indexed `old_to_new` out of range. Release builds read garbage silently.
- **Fix / technique:**
  - `CanonicalMap::map` is now total: out-of-range refs give an unset slot (litestl).
  - `content_hash` hashes the groups with raw ref values after a marker when
    `canonical_map` fails, as plan P4a §4.3 specified.
  - Lesson: run the sanitizer configurations before declaring a wave done. The
    release matrix can't see an out-of-range read that happens to return stable
    garbage.

## A certified bound that is secretly NaN
- **Symptom:** `test_piece_terms` (the white-box test of `cesaro2`'s error terms)
  found `tail` and `local_err` NaN on long pieces: `slow_spiral`'s 5 km piece, and a
  1.5 km clothoid. The oracle test had passed on the same fixtures for weeks.
- **Cause:**
  - The majorant series multiplied a coefficient c_k (underflowing to 0) by rr^k
    (overflowing to ∞), and 0·∞ = NaN.
  - The NaN then hid twice:
    1. `std::max(max_piece, p.err)` keeps the left operand when the right is NaN, so
       the curve's `eval_error` came out finite;
    2. `err > bound` is false when the bound is NaN.
- **Fix / technique:**
  - Carry such series scaled (`c_k rr^k`, bounded by e^bend).
  - Refuse non-finite bounds where they are assembled.
  - In tests, check `std::isfinite` before any comparison with a bound. Every
    comparison against NaN passes vacuously.

## WSL builds crawl when the sources live on /mnt/c
- **Retired 2026-11-21** with the WSL matrix (`docs/building.md`).
- **Symptom:** the full matrix took far longer than its CPU work suggested. Windows
  showed WSL at ~6.5 % CPU. Inside WSL, every compiler process sat in state `D`
  (waiting on I/O) at ~1.5 % CPU, with a load average of ~2.6 on 16 cores, although
  `nproc` was 16 and `ninja -j 16` was running.
- **Cause:** the build trees compiled straight from `/mnt/c/dev/UberTopo`. WSL reaches
  the Windows drive through a slow file-sharing bridge, and every translation unit
  opens hundreds of headers (Eigen, litestl), once per configuration.
- **Fix:** mirror the checkout into the Linux filesystem with
  `rsync -a --delete --exclude=.git /mnt/c/dev/UberTopo/ ~/src/UberTopo/` before
  each build, and configure the build trees against the mirror. Touch every file
  rsync rewrites (next entry). With the mirror,
  the compilers run at 75–97 % CPU each, and the full 13-configuration matrix runs in
  about 25 minutes from clean build trees.
- **Notes:**
  - Edits are made in the Windows checkout. A build only sees them after a sync, so
    every build script syncs first.
  - A mutation runner should edit the mirror, not the checkout.
  - Adding cores through `.wslconfig` doesn't help an I/O-bound build.

## Builds from the WSL mirror link stale objects
- **Retired 2026-11-21** with the WSL matrix (`docs/building.md`).
- **Symptom:** after a sync, gcc-ubsan and gcc-tsan failed to link with undefined
  references to new editor functions, although the mirror's headers declared and
  defined them. In clang-rel, a test failed exactly as it had under a mutant that
  had since been reverted. `ninja -n -d explain` reported no work to do.
- **Cause:** `rsync -a` copies the Windows modification times into the mirror. When
  an object has been built from different content (a mutant written straight into
  the mirror, or a build run without syncing first), the next sync can write the
  correct content with a time older than that object. ninja compares times only, so
  it keeps the stale object.
- **Fix:** after rsync, touch every file it wrote (`--out-format='%i %n'`, lines
  starting `>f`), so a changed file is always newer than any earlier object. Then
  touch the whole mirror once to clear objects that are already stale. A mutation
  runner that restores a file should also push its time forward and rebuild.

## Fins on a curved edge intersect although they looked disjoint when straight
- **Symptom:** a test built three triangular faces on one edge, then put an arc on
  the edge to change its radial order. `set_edge_curve` came back `Invalid` with
  `FaceIntersection` between two of the faces.
- **Cause:** with a curved edge, each triangle becomes a fan from its apex to the
  arc's skeleton. When two apexes are at the same height, the cross-section of one
  fan at a given height is a translate of the other's. A translated copy of an arc
  crosses the original whenever the translation direction lies inside the arc's
  tangent range. That is the same condition that makes the order about the first
  skeleton segment differ from the order about the chord, so the order swap the test
  wanted came with an intersection.
- **Fix / technique:** give the apexes different heights, so the cross-sections are
  scaled by different factors as well as shifted. In `test_face_skeleton`, F2's
  section then lies strictly between F3's arc and its chord.
- **Note:** in a valid complex, the radial order about the first skeleton segment
  usually agrees with the order about the chord. A test that makes them differ
  needs faces that are close in angle near the edge and are separated by their
  heights.

## Carriers interned before `Builder::build` are "not live"
- **Symptom:** a test interned a road (`build_road`) into `k.geom` and then built
  the faces with `Builder::build(k, ...)`. Every following `set_edge_curve` failed
  with `BadArgument`: "the carrier is not live or not a 3D curve kind".
- **Cause:** `Builder::build` replaces the whole complex, and its geometry store
  with it. Refs interned earlier point into the store that was dropped.
- **Fix / technique:** intern into the complex only after `build`. If the
  geometry is also needed to place the vertices, build it twice: once in a
  scratch `PoolStore` (`register_pools` first) to compute positions, then again
  in `k.geom`. `build_road` is deterministic, so both copies agree bit for bit
  (`test_validate_surfaces`).

## A split meant to swap two faces' radial order is refused with `VertexLink`
- **Symptom:** a test for `split_edge_at` wanted the piece from the new vertex to
  sort its faces differently from the piece before it (OI-P4b-8). With projected
  faces the two orders always came out equal. With planar faces whose curved edge
  leaves their planes, the swap appeared, but the split was refused with
  `VertexLink` on the new vertex.
- **Cause:** sheets that meet only along a curve keep one cyclic order along it,
  so a correct sort can't swap them anywhere. The swap needs faces the curve
  doesn't lie in, and then the new vertex, which has degree 2, has a link that
  contradicts itself, so `VertexLink` refuses it. An accepted split therefore never
  shows whether the second piece was re-sorted. The re-sort shows only in how such
  a split is refused: `VertexLink`, or `RadialOrder` on the second piece when
  that piece keeps the edge's stale order.
- **Fix / technique:** test the refusal code instead of a swap
  (`test_split_resorts_both` in `test_edit_curves`). To find configurations, model
  the half-planes in a few lines of Python and search, rather than building
  candidates in C++. A planar face's half-plane point is the first skeleton point
  off the axis, and the half-plane points away from it when that point lies outside
  the face (`HalfPlane::s = -1`). Every face whose projection shows the bend picks
  the same curve knot as that point, so such faces tie (`RadialTie`).

## A mutant that removes a bounds check survives on another refusal's code
- **Symptom:** the mutant that dropped `set_face_surface`'s "not a coedge of the
  face" check survived. The test expected `BadArgument` for a foreign coedge and
  still got it.
- **Cause:** without the check, the search index equals the coedge count, so
  `listed[j]` reads one past the end of a `util::Vector` (inside its inline
  buffer, so nothing crashes in release). The stale byte there was nonzero, and the
  call failed as "a coedge is listed twice", which is also `BadArgument`.
- **Fix / technique:** when several refusals share an `EditCode`, check the
  report's detail text too (`detail_has` in `test_edit_surfaces`). To see why a
  mutant survives, apply it by hand and print `ed.report().detail` after the call.

## A test takes minutes under MSVC's ASan but seconds in Release
- **Symptom:** `test_geom_cdt` took 808 s in `msvc-asan`, against 113 s in
  gcc-asan and 9 s in Release. Every other test took under 50 s.
- **Cause:** its exact oracle (`tests/support/bigint_oracle.h`) copied
  `std::vector` limbs on every determinant expansion. Heap churn is what MSVC's
  ASan allocator handles worst. litestl had already fixed its own copy of the
  oracle (`9a2cd92`), but UberTopo's hand-kept copy was older.
- **Fix / technique:** sync the copy from litestl. To find the slow test, sort
  ctest's per-test times from the log, then compare the same test across the
  configurations.

## UBSan: "downcast of address ... which does not point to an object of type 'Array'"
- **Symptom:** under gcc-ubsan, litestl's `test_binding_functions` failed in
  `BindingManager::add`. A fix to the cast UBSan named led to the same report
  from another file on the next run.
- **Cause:** binding code handled any array or struct binding by casting it to
  one fixed specialisation (`Array<void>`, `Array<BindingBase>`, `Struct<void>`,
  even `reinterpret_cast` to `Array<char>`). The object is some other `Array<T>`,
  so the cast is undefined behaviour even when the layouts agree. UBSan stops at
  the first report per test (`-fno-sanitize-recover`), so each run shows one site.
- **Fix / technique:** cast to a non-template base that holds the fields
  (`types::ArrayBase`, `types::_StructBase`). To find every site, search for
  every spelling, not the one UBSan printed:
  `(static|reinterpret)_cast<(const )?(types::)?(Array|Struct)<`.

## A vertex on a break fails `PcurveVertex` although S matches it bit for bit
- **Symptom:** in the road-on-terrain case, road faces failed `PcurveVertex` at
  vertices on a profile or width break (s = 200, 350, 820 m). S at the pcurve's
  end, the carrier and the vertex agreed to the last bit.
- **Cause:** two faults combined.
  - `Fn1D::range(s, s)` at a break returned the empty range [inf, -inf]. A
    padding of a few ulps around the break rounded back to the break itself, and
    the pieces at `Side::Above` and `Side::Below` came out in the wrong order.
  - `road3`'s `deriv_bound_piece` built from that empty range came out +inf or
    NaN, and the validator's tolerance multiplied it by the pcurve's error. When
    that error is 0 (a constant border), inf * 0 is NaN, and a NaN tolerance
    fails every comparison.
- **Fix / technique:**
  - A point range at a break now covers both one-sided pieces.
  - The validator's bound-times-error terms skip a zero weight (`weighted`).
  - To find it, print the distance and each input of the tolerance at one
    failing vertex. Matching values with a failing check point at the
    tolerance.
  - Test fixtures whose stations avoid every break never reach this.

## PowerShell 5.1 edits garble UTF-8 files and add a BOM
- **Symptom:** after a `(Get-Content f -Raw).Replace(...) | Set-Content -Encoding
  utf8 f` edit, `§` read as `Â§` and the file started with a byte-order mark.
- **Cause:** Windows PowerShell 5.1's `Get-Content` reads a BOM-less file in the
  ANSI code page, and `-Encoding utf8` writes a BOM.
- **Fix / technique:** edit with the editor tools or Python (`open(p, 'rb')`),
  not PowerShell string replacement. To repair a file, strip the BOM and
  reverse the mis-decoding: `s.encode('cp1252').decode('utf-8')`.

## A mutant killed on Linux survives on Windows: `long double` oracles
- **Symptom:** setting `segment2`'s `eval_error` to 0 was killed by
  `test_curves_pcurve` under gcc, but survived the native clang-cl mutation run.
- **Cause:** the test recomputed the point in `long double` and measured the
  error against that. Under MSVC's ABI, which clang-cl follows, `long double` is
  `double`. The "oracle" then rounds exactly like the evaluator, measures an
  error of 0, and a zero bound passes.
- **Fix / technique:**
  - For a short expression, compute the exact residual with error-free
    transformations: `std::fma(a, b, -p)` is the product's rounding error, and
    TwoSum gives a sum's. `test_curves_pcurve`'s `segment2` check does this.
  - For anything longer, use the quad or BigInt oracles.
  - Other tests that use `long double` (`using LD`) only test their bounds on
    Linux. A mutant they alone kill must be confirmed there (CI), not by the
    native run.

## One large face makes editing and validation slow
- **Symptom:** on the road-on-terrain case, `place_road` took about 750 ms and
  `validate(Global)` about 515 ms, against 48 ms for the terrain alone. The road
  adds only 63 faces.
- **Cause:** two costs, each multiplied by the size of the one large fill face
  (about 100 edges, 278 triangles):
  - `make_face` re-sorted each of the new face's edges with a fresh
    `HalfPlanes` cache. For a projected face, that cache's entry is the face's
    whole T(f), so the fill face was triangulated once per edge: about 500 ms.
  - The full Global pass listed a candidate face pair once per grid cell the
    two boxes share, and never removed duplicates. It then tested every
    segment against every triangle of the other face with exact predicates.
- **Fix / technique:**
  - `resort_radial` takes an optional shared cache. `make_face` and
    `resort_face_edges` pass one cache for all their edges, since only radial
    links change in between.
  - The Global pass removes duplicate pairs, and skips a triangle unless its
    closed box (in `to_double3`, which is monotone) meets the segment's.
  - To find costs like these, put temporary timers on each step behind an
    environment variable (`CLAUDENOTE`), and count the calls each step makes.
    Totals alone pointed at the wrong layer here.

## A failed scripted edit empties the file it was editing
- **Symptom:** `docs/index.md` was suddenly 0 bytes after a Python edit script
  stopped with an `AssertionError`. Uncommitted lines in the file were lost from
  the working copy.
- **Cause:** `open(p, 'w').write(edit(text))` opens, and so truncates, the file
  before `edit()` runs. When `edit()` raises, nothing is written.
- **Fix / technique:**
  - Compute the new text first, then open the file: `out = edit(text);
    open(p, 'w').write(out)`.
  - Copy a file holding someone else's uncommitted work aside before
    scripting edits to it.
  - Recovery: HEAD plus the lost lines. The session transcript (the `.jsonl`
    under `~/.claude/projects/`) holds earlier diffs and reads that show their
    exact text and position.

## A restored source file isn't rebuilt (copy keeps the old timestamp)
- **Symptom:** "old" and "new" benchmark binaries, built after swapping a source
  file out and back, were byte-identical. Both held the swapped-in old code, and so
  did the build tree.
- **Cause:** PowerShell's `Copy-Item` (like `cp -p`) keeps the source file's
  modification time. The restored file was older than the object built from the
  temporary version, so ninja saw nothing to rebuild.
- **Fix / technique:**
  - After restoring a file by copying, touch it:
    `(Get-Item f).LastWriteTime = Get-Date`, or `touch f`.
  - Compare the binaries' hashes before trusting an A/B timing.

## A test of the editor index across a barrier passes whatever the code does

- **Symptom:** a test writes a column directly (to make a state the editor can't), then
  runs `rebuild_regions()` and checks `index_consistent()`. It passes even with the
  index's refresh deleted.
- **Cause:** the direct write bumps `version()`. The barrier's `begin_internal` sees that
  the index stamp is stale and invalidates the index, so it is rebuilt from scratch and
  the refresh never runs. A new `Editor` starts in the same state.
- **Fix:** after the write, run an editor primitive that flushes the index (for example
  `make_vertex`, whose ID check does), then the barrier. `test_edit_region_hints`
  (`test_face_container_hint`) does this.

## `node configureEnv.mjs cmd /c ...` hangs under Git Bash

- **Symptom:** the command prints the Windows banner and never returns.
- **Cause:** MSYS rewrites the argument `/c` as a path (`C:/`), so `cmd` starts an
  interactive shell.
- **Fix:** set `MSYS_NO_PATHCONV=1` for the command, and redirect stdin from `/dev/null`
  so that a mistake can't wait for input. PowerShell has no such rewriting.

## A hole edit fails on one face and works on another that looks the same

- **Symptom:** `unimprint` refuses an island (`NotJoinable`, "the outer loop of both
  faces"), or `remove_hole` gives `Invalid` with `LoopFace` and `DeadReference`.
- **Cause:** the face's loop chain starts with a hole. That is valid (the builder keeps the
  given order, and `join_faces` can produce it), but `unimprint` took the first loop for
  the outer one, and `drop_hole` left `.f.l` on the freed loop. Fixed 2026-11-24
  (`test_edit_connect`).
- **Technique:** find the outer loop with `outer_loop_proj`, never by position, and test
  with loops given hole first.

## `split_face(a, b)` is refused and `split_face(b, a)` works

- **Symptom:** `InclusionOnChord` in one direction of a cut, for a wire far from it.
- **Cause:** `split_core` placed a wire by the positions of its ends against the right
  child. An end on the right child's own loop is on that polygon's boundary, so it was
  refused; one on the left child's is outside, so it passed. Fixed 2026-11-24.
- **Technique:** classify an element that shares a vertex with the boundary by that vertex,
  not by its position. Test every cut in both directions.

## A random test gives other numbers under MSVC than under clang

- **Symptom:** the same seed gives another model, so counts differ between presets (bench and test
  numbers of `csg_buildings.h`: 1543 and 1535 faces). It looks like nondeterminism of the engine.
- **Cause:** function arguments are evaluated in any order, so `f(len(1), len(2))` draws random
  numbers in different orders. Elements of a braced list are evaluated in order.
- **Technique:** in generators, one random draw per statement or list element. Compare the printed
  counts of both presets.

## UBSan: "load of value 37, which is not a valid value for type 'bool'"

- **Symptom:** only the `gcc-ubsan` job fails, in a copy constructor. The gate on Windows is green.
- **Cause:** a struct with a `bool` without an initialiser is copied before the member is set.
- **Technique:** give plain members of structs that aren't aggregates defaults. Neither `msvc-asan` nor
  `clang-cl-rel` sees this, so a green gate doesn't replace CI.

## Every mutant is killed, all at once

- **Cause:** the test fails without any mutant too, so each one counts as killed.
- **Technique:** run the test on unchanged sources right before the mutants, and don't believe a
  perfect score after an edit of the test until that run is green.

## `TouchingShell` for a solid that is flush with a ring around it

- **Cause:** fans of faces with holes in the nesting test. Fixed by plan 2026-11-24-bvh, W4a: see
  "`TouchingShell` although the shells don't touch". `test_csg_output` checks the flush case.

## `classify_face` accepts a planar face whose loops cross

- **Symptom:** a planar bow-tie passes `classify_face`, and what is built from it is wrong later.
- **Cause:** for planar faces it doesn't look for loops that cross.
- **Technique:** where loops may cross (positions that were moved), require `geom::cdt_proj` to give `Ok`
  too, as `csg/repair.cc` does.

## Repair repeats the same polygons in every round

- **Symptom:** `polygons_hash` is that of an earlier round, or the face count swings between two values.
- **Cause:** an exact fixed point of "arrange, then round". Usually a new point rounds to a vertex, the face
  bends there, and its triangulation has the old edge as a diagonal again.
- **Technique:** print attempt, round, `RoundCode` and face count per round. More rounds don't help
  with a fixed point. Triangulate the exact face and move its corners, so the vertex stays a corner
  (`kExactFrom`), or start again with other rounding thresholds (`kBias`).

## Container checks of outdoor sensors take 1.6 ms each, with the grid built

- **Symptom:** `validate_embedding` on 10⁴ vertices embedded in region 0 of a
  1.1·10⁵-face city takes 16.7 s, although their rays meet no face at all.
- **Cause:** the far points are far away. `kRayDirs` components are about 2²⁰ and
  `far_point_box` only scales them up, so in a model 200 units wide the far point is 10⁶
  units off. `FaceGrid::query_segment` cuts the whole segment into pieces of a cell
  (5·10⁵ of them) and discards those outside the grid's bounds one at a time.
- **Fix / technique:** fixed in W1 of [plans/2026-11-24-bvh.md](plans/2026-11-24-bvh.md):
  `query_segment` clips the segment to the grid's bounds before cutting it (4 ms), with a
  margin for the rounding of the clipped points. It returns the number of pieces, and
  `test_face_grid` checks that a far segment isn't walked. Since W4b container checks use
  `exit_point`, whose segments are short, and only tests and benches use far points.
- **How it was found:** the measured time didn't fit the first explanation (the ray's
  direction), as rays above the city can't meet any cell.

## `TouchingShell` although the shells don't touch

- **Symptom:** `build_regions` refuses a podium whose roof has a hole for a tower, with a
  horizontal sheet inside the tower at roof height. Moving the sheet by one unit makes it
  build, and `validate(Global)` finds nothing wrong.
- **Cause:** nesting tested planar faces by the fans of their loops. The signs cancel, so
  windings were right, but a hole's fan covers the hole. A test point in the face's plane
  inside the hole was on a fan triangle, which `ray_winding` reports as `Boundary`. A
  concave face's fan covers its notch in the same way, so a fence on the ground beside an
  L-shaped building could be refused too, depending on the loop head and on which of the
  fence's vertices was the test point.
- **Fix / technique:** fixed in W4a of [plans/2026-11-24-bvh.md](plans/2026-11-24-bvh.md):
  `SideWinding` sums over T(f). `ContainerGeometry` had the same bug (a sensor in the plane
  of a concave floor, but beside it, was refused), fixed in W4b.
- **How to recognise it:** the result changes with a loop's first vertex, or when something
  leaves the plane of a concave or holed face. Vary the loop heads in tests. A fan is only
  good for sums (`topo/face_volume.h`).

## A sheet is put in the wrong region, depending on its loop's first vertex

- **Symptom:** a concave sheet in an L-shaped room, all its vertices on the walls, gets
  region 0 on both sides for one of its five loop heads and the room's for the others.
  Nothing reports an error, and `validate(Global)` passes.
- **Cause:** with every vertex on the outer shell, nesting's `test_point` used an interior
  point of the first triangle of the sheet's loop *fan*. The fan of a concave loop leaves
  the face, so the point could be outside the room.
- **Fix / technique:** fixed in W4a of [plans/2026-11-24-bvh.md](plans/2026-11-24-bvh.md):
  the point is from T(f) (`face_interior_points`). `validate(Global)`
  compares with a fresh build, so it can't see errors that the build repeats.

## A vertex far above a face is accepted as embedded in it

- **Symptom:** `embed_vertex` into a planar face bounded by an arc and a chord succeeds for
  points 100 and 1500 units off its plane, and `validate(Global)` passes.
- **Cause:** `ContainerGeometry` tests coplanarity with triples of *stored* vertices. Those
  of a D are collinear (or there are only two), so every point passes. The planarity rule
  of faces (`face_planar_rule`) falls back to the skeleton's points in this case; the
  container check doesn't.
- **Fix / technique:** fixed in W4b of [plans/2026-11-24-bvh.md](plans/2026-11-24-bvh.md):
  `point_on_face` takes its plane from `face_plane_points`, which follows
  `face_planar_rule`. `test_d_face` has the fixture. A loop over triples is true for every
  point when the triples are collinear: pick one spanning triple first, and fail if there
  is none.

## A box tree crashes once it has more than a few hundred nodes

- **Symptom:** `test_bvh` crashed with a segmentation fault building a tree over 5000
  boxes. 300 boxes worked.
- **Cause:** the node type was declared `alignas(64)` and built in a `util::Vector`. A
  vector's inline storage honours the type's alignment, but its heap storage comes from
  `alloc::alloc`, which aligns only to the allocator's boundary. Code compiled for the
  declared alignment then accessed misaligned nodes. The crash came only once the vector
  left its inline storage.
- **Fix / technique:** don't over-align types that ordinary containers hold. Where a shared
  array must be on cache lines, store `spatial::Aligned<T, A>` in the `RcBuffer`, which
  aligns to max(alignof(T), 16), and read it as `T` (sizeof(T) a multiple of A).

## A ray from a point offset off a face misses that face

- **Symptom:** in `test_spans`, a segment from a point `offset_to_side` had moved off a
  wall at y = 0 reported no crossing of that wall, and its end region disagreed with the
  oracle. Brute force over every triangle missed the crossing too.
- **Cause:** for a coordinate of exactly 0, the smallest step was the next `double`, so the
  offset point had y = −4.9·10⁻³²⁴, a subnormal. litestl's predicates are exact only for 0
  and |x| ≥ 2⁻¹⁵⁰ (`predicates.h`); outside that domain products underflow, the signs are
  wrong, and the crossing is lost. Debug builds check the domain; release builds don't.
- **Fix / technique:** points a query constructs must stay in the predicates' domain.
  `offset_to_side` steps by at least 2⁻¹⁴⁹. When a crossing goes missing near a
  coordinate of 0, print the coordinates with `%.17g` and look for subnormals.

## A maximum of column versions says "unchanged" after undoing a barrier

- **Symptom:** a cache stamped with the newest version of the columns it reads, and of
  `Complex::geom`, is accepted although the geometry differs.
- **Cause:** undoing a barrier puts the old columns, with their old versions, back under
  the live geometry store. If the store's version was the maximum, it stays so.
- **Fix / technique:** compare the versions one by one, and leave `geom.version()` out.

## Near-first `first_blocking` misses a block that `ordered_hits` shows

- **Symptom:** in `test_spans`'s octahedron, `first_blocking` returned `Ok` with every hit
  where `ordered_hits` put a blocking hit first. Only segments through a vertex near 2²⁵,
  where several crossings form one tie group.
- **Cause:** the group was reordered into an Eulerian trail, so the hit with the largest t
  was no longer last. The test for "this group holds the first block" read the last hit's
  t after reordering (`out[j - 1].t >= tb`); here the blocking hit, at t = 0.5, came first,
  and the last had t = 0.49999999999999983.
- **Fix / technique:** take a group's extent from the sorted order, before any reordering
  (`t_last` in `ordered_hits_until`). Print each hit's face, side and t with `%.17g`, both
  from `ordered_hits` and from `hits`, to see which group the two disagree on.

## Two equal points compare unequal

- **Symptom:** in `test_treelets`, `b.lo() != all.lo()` was true for every tree, though
  every query on the two trees agreed and the bounds were equal coordinate by coordinate.
- **Cause:** litestl's `math::Vec` has no `==` or `!=`, but it converts implicitly to
  `T *` (`operator T *()`, `math/vector.h`). The comparison compiles and compares the
  addresses of two temporaries, which always differ.
- **Fix / technique:** litestl PR #20 (merged 2026-11-28) gave `Vec` an exact
  component-wise `==` and `!=`, which win over the pointer conversion, so such comparisons
  now mean what they say; `vec == 0` and `vec == ptr` no longer compile. An audit (both
  operators deleted, everything built) found no other comparison of two `Vec`s. With an
  older litestl, compare by coordinate. The same trap remains for any type with an
  implicit pointer conversion and no `==`.

## A treelet's block area differs from the sum the checker takes

- **Symptom:** `check_invariants` reported a broken treelet on a model with curved edges,
  where every other invariant held.
- **Cause:** the writer added the blocks' half areas in the order its depth-first walk
  reached them, and the checker in the order of its own walk. Floating-point addition
  isn't associative, so the two sums differed in the last place.
- **Fix / technique:** both sum in block index order. Compare a float sum exactly only
  when both sides add the same terms in the same order.

## Test edits that the editor refuses without saying so

- **Symptom:** in `test_bvh_update`, scrambling faces left the tree's quality exactly
  unchanged, and no face changed.
- **Cause:** `Editor::set_position` refuses a move that makes a face non-planar
  (`NonPlanarFace`), even with `ValidateMode::None`, and the test discarded the code. Every
  vertex of a city building is on walls that it would bend.
- **Fix / technique:** move the corners of loose triangles, which stay planar, and check
  edit codes (`EXPECT_EDIT`) wherever an edit is meant to happen. When a random test's
  coverage counters stay at zero, print the edit codes first.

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

## A derived structure rebuilt on every transaction after an outside write

- **Symptom:** after a write from outside the editor, the editor's face BVH was built twice:
  once by the first `face_bvh()`, again at the next edit. The trees were right, but the
  full-build counter was one too high.
- **Cause:** `check_index_stamp()` invalidates what an outside write made stale, but leaves
  `idx_stamp_` at the old version, and only a successful operation syncs it. A rebuild
  outside an operation (`face_bvh()`) was followed by the next transaction's own check,
  which saw the same old stamp and invalidated the new tree.
- **Fix / technique:** after the check, sync the stamp (`Editor::adopt_outside_writes()`):
  everything stale is invalidated by then, so it rebuilds from the current state. Any new
  entry point that builds derived state outside a transaction should do the same. To find
  such repeats, count full builds in a test and step through the edits one at a time.

## printf arguments with side effects print in the wrong order

- **Symptom:** a debugging `printf("%d %u", ed.face_bvh_consistent(), ed.face_bvh_builds())`
  showed the build count from before the flush that `face_bvh_consistent()` performs.
- **Cause:** argument evaluation order is unspecified. clang-cl, like MSVC, evaluates
  right to left.
- **Fix / technique:** evaluate calls with side effects into locals before printing them.

## A missed precomputation that only shows as a race

- **Symptom:** none in the tests. A mutation that skipped flattening one face's edges
  before the parallel T(f) phase of `FaceBvh::update` survived every test, ASan included.
- **Cause:** `Skeleton::interior()` flattens a missing edge on demand, inserting into an
  `unordered_map`. Called from several threads, that is a data race; ASan doesn't detect
  races, and small updates run in one chunk on one thread, so the results were always
  right.
- **Fix / technique:** make "everything needed was precomputed" checkable. After the
  serial phase, `Skeleton::freeze()`: a later miss aborts with the edge's row instead of
  inserting. Use the same pattern for any lazily filled cache that threads are meant
  only to read.

## An undo that succeeds over a write made outside the editor

- **Symptom:** a row written outside the editor while a transaction was open disappears,
  or comes back wrong, after a later `undo()` that returned Ok. Nothing reports
  `JournalStale`.
- **Cause:** `rollback()` at depth 0 set `expected_version_` to the complex's current
  version, so it adopted any outside write made while the transaction was open. The undo
  then restored pre-images over that write. A depth-0 `begin()` checks for outside writes,
  but a nested `begin()` doesn't. `commit()` at depth 0 adopted the version the same way.
  Found by the second review of `plans/2026-11-29-delegated-undo.md` (experiment E1).
- **Fix:** S1 of that plan. The editor records the version after each of its own writes
  (`after_write`) and compares it before the next one and at the final rollback or commit
  (`before_write`). If it differs, the final rollback or commit doesn't adopt the version:
  a commit pushes nothing, and the next `undo`, `redo` or `begin` finds the journal stale
  and clears it. Tests: `test_edit_txn_ids.cc`, `test_rollback_over_outside_write`.
- **Technique:** comparing only at the final rollback is not enough. An outside write
  followed by another editor write is hidden, because that write records the version
  again. A mutant that compared only at rollback and commit failed four of the test's
  cases.

## test_edit_bvh fails "rounds > 0" on a loaded machine

- **Symptom:** `test_edit_bvh` fails at `tbad == 0 && rounds > 0 && ...` in `test_copies`,
  printing "copies: 0 rounds on another thread". It passes when run again.
- **Cause:** the check needs the query thread to finish at least one round while the main
  thread makes 60 edits. When every core is busy (a parallel build, say), the thread may
  not be scheduled in time. On an idle machine it gets 170 to 450 rounds.
- **Technique:** rerun the test alone on an idle machine before suspecting the BVH or the
  editor. Seen 2026-11-29 while a Debug build ran alongside the tests.
- **Fixed (P4c, merged after this entry was written):** the test now waits for the
  worker's first round before stopping it. See the next entry.
## A test that needs another thread to have run fails only under load

- **Symptom:** `test_edit_bvh` failed at its "queried on another thread" check under
  `ctest -j8` while another preset was building, and passed when run alone.
- **Cause:** the check asserted `rounds > 0`, the number of query rounds a worker thread
  completed while the main thread made 60 edits. On a loaded machine the edits finished
  before the worker was scheduled, so `stop` was set before its first round.
- **Fix / technique:** don't assert that a concurrent thread made progress within a
  fixed amount of work on another thread. Wait for the progress the check needs (here,
  one round) before stopping it.
- `test_bvh_update`'s "copies on another thread" check had the same pattern and
  failed the same way under `ctest -j8` (P4c W6); it waits for one round too.

## A certified approximation misses by the size of a derivative jump

- **Symptom:** `approximate` on a `drape3` succeeded at tolerance 10⁻⁶, but the spline
  was off by up to 2·10⁻³ at some parameters. Every one of the curve's own bounds
  (`eval_error`, `deriv_eval_error`, `deriv_bound`) held against the oracle.
- **Cause:** the crossing a drape reports is the largest double at or below the true one,
  so at that parameter the exact point still lies in the cell before the crossing. `eval`
  with `Side::Above` returned that cell's derivatives. The Hermite fit on the piece
  starting there then took its end data from the wrong cell, giving an error of about the
  second-derivative jump times h².
- **Fix / technique:** at a reported special parameter, `Side` must pick the piece that
  the range on that side uses, even when the exact break lies just past the reported
  value. Bound the small difference this makes in `eval_error`, as `drape.h` does. To
  find this class of bug, check an approximation against an oracle, not only the curve's
  bounds: each bound can hold on its own while the pieces' end data disagree.

## An edge on a domain's boundary is reported outside it

- **Symptom:** the first heightfield sheet reported `PcurveRange` on every coedge of
  its boundary blocks. Those edges are `drape3` segments lying exactly on the grid's
  boundary lines.
- **Cause:** `curves::bounds(c, t0, t1)` pads its box in every coordinate by the curve's
  second-derivative bound, which is a norm. A drape along x = 0 has a constant x, but
  its z'' is large, so its certified x range reached about 0.1 m below 0.
- **Fix / technique:** don't test a certified box against a closed domain whose boundary
  the curve may lie on. The validator checks the vertices exactly against the grid, and
  checks an implicit pcurve's box against the domain plus the surface's `margin()`,
  where `eval` and the bounds still hold (one cell for a heightfield).

## A certified bound is far looser than the quantity it bounds

- **Symptom:** `face_surface_gap` on the terrain sheet came out at 30 m for 5 m
  triangles, while the vertical gap seen at random points was under 0.1 m. Every bound
  held; it was just useless.
- **Cause:** three separate losses multiplied.
  - `partial_bounds` summed the absolute values of each cell's power-basis coefficients.
    Catmull–Rom coefficients are large and cancel, so the sum ran about 40 times the
    true second derivative.
  - Boxes lying exactly on the grid's outer lines took the margin path, because the
    cell test padded q by 2⁻⁴⁰ and so placed the box's end just outside its cell.
  - The Taylor term used ½·M·ℓ², with M = |H_uu| + 2|H_uv| + |H_vv|.
- **Fix / technique:**
  - Bound each cell by the largest Bernstein coefficient of the derivative, wherever
    the box stays within the cell's lines. Those weights are exact small dyadics.
  - Decide "within the cell's lines" exactly (`detail::side_of_line`), not with a
    padded quotient.
  - Use the identity Σwᵢ|cᵢ − p|² = R² − |p − o|², so the Taylor term is at most
    ½·M·ℓ²/3, with M = max(|H_uu|, |H_vv|) + |H_uv|.
  - Together these brought the bound to 0.39 m, five times the gap seen.
  - To find this class of problem, print each term of a bound on the worst case. A
    test that only checks that a bound holds will never flag one that is too loose.

## A root finder reports every simple root as a grazing contact

- **Symptom:** `daylight_root` returned `Tangent` on planar terrain, where every root is
  simple and |f′| is about 0.43.
- **Cause:** root isolation excludes an interval when |f(a)| + |f(b)| > L·(b − a), with L
  a Lipschitz bound. For an interval that ends just before a simple root, the sum is
  about |f′|·(b − a), and L is only a little larger than |f′|. So no interval next to the
  root can be excluded, and bisection reaches a leaf with no sign change. The first
  version reported that leaf as a tangent.
- **Fix / technique:** an unresolved leaf counts as a grazing contact only if no
  bracketed root follows within a few leaf widths. Leaves next to a simple root lie
  within about (L/|f′|)·leaf of it. Keep the `|f′| ≥ min_slope_gap` test at the root for
  near-tangents that do change sign.

## A pinned end makes the fit fail however finely it is refined

- **Symptom:** `build_daylight` at tol 2⁻¹⁴ could not certify the edge ending at a
  cut/fill switch. Each round halved every fit piece under that edge, and after 8 rounds
  the ground side still returned +inf.
- **Cause:** to make d exactly 0 at the switch, the last Hermite piece was made to end
  at 0 at s* − λ, and a power-of-two piece of length λ followed. With λ ≈ 2⁻¹⁰ m, the
  true d at s* − λ is |d′|·λ ≈ 10⁻⁴, so the fit was off by more than tol there. No amount
  of halving moves that point.
- **Fix / technique:**
  - Take λ a few ulps of the station (2⁻⁴⁸ of its magnitude), with s* − λ checked to be
    exact. The error |d′|·λ is then negligible.
  - That fix in turn caused `SkeletonDegenerate`; see "A kink a few ulps long" below.
    The micro-piece is now only a fallback.
  - When refinement doesn't converge, print each round's failing edges and their
    bounds. A failure that never moves comes from a construction step, not from the
    fit's resolution.

## A test exits with 0xC0000409 and prints nothing

- **Symptom:** a test binary died with exit code -1073740791 (0xC0000409; Git Bash
  reports 127 or 139). It printed no stdout, though earlier tests had printed.
- **Cause:** `std::frexp(x, nullptr)`. The MSVC CRT validates the exponent pointer, and
  its invalid-parameter handler fails fast. That loses buffered stdout, and no assertion
  message is printed.
- **Fix / technique:** pass a real `int *`. To find such a crash, print progress markers
  to stderr (unbuffered). Remember that 0xC0000409 also covers CRT parameter checks,
  not only stack-buffer overruns.

## An edge never certifies, but only next to a surface break

- **Symptom:** `build_daylight` gave up after 8 rounds on one edge, whose ends were at
  the road's breaks. The certifier's subrange cap was hit on subranges a few ulps
  wide at the break, with `Mss` = +inf.
- **Cause:** `deviation_bound` cuts the edge at the surface's breaks in u, so no
  subrange should straddle one. But `PcurveGeom::components` padded the pcurve's box by
  the pcurve's error in both u and v. For a graph2, u is λ exactly. The padded box
  reached across the slope3's reference break, where `deriv_bound` is +inf. Halving
  can't help, because the padding doesn't shrink with the subrange.
- **Fix / technique:**
  - Don't pad a coordinate that is exact. For a graph2, pad only v.
  - When a certifier fails, print the box and every derivative bound of the subrange
    it gave up on. An infinite bound at a cut point means the box reaches past the cut.

## A kink a few ulps long makes a face degenerate

- **Symptom:** `place_daylit` failed with `SkeletonDegenerate` on the slope faces next
  to each cut/fill switch.
- **Cause:** to end exactly at 0 at the switch, the fit's last piece ended a few ulps
  early, and a short linear piece followed. The daylight edge then had a curvature
  break a few ulps from its end. The face skeleton puts a point at every break, so it
  had a segment of near-zero length.
- **Fix / technique:**
  - Get the exact 0 without a break. Make the last interval a power of two long. Then
    move the piece's c1 by a few ulps until the Horner value at the end is exactly 0
    (`zero_end` in `curves/daylight.cc`).
  - An exactness trick that adds a break moves the problem to whatever samples breaks.
    Count how often a fallback is used (`DaylightWork::end_pieces`), and assert that it
    isn't.

## A heightfield face's gap bound is metres, not centimetres

- **Symptom:** in the daylit-road test, `face_surface_gap` was about 14 m on some
  terrain blocks and 0.4 m on others. The test skipped every oblique segment, because
  each one came within twice the largest bound of the terrain.
- **Cause:** interior samples went only to faces projected along z. A block whose four
  corners are coplanar is planar and has no projection axis. Its T(f) is built along z
  anyway (`planar_tess_axis`), but with no interior points, so the gap bound covered
  the whole 50 m block.
- **Fix / technique:**
  - Decide "T(f) is along z" the way the tessellator does: the projection axis, or
    `planar_tess_axis` for a planar face. Use it in `Skeleton::face_points` and in the
    editor's dirtying.
  - Print the gap bound per face, not just the maximum. Outliers point to a class of
    face that took a different path.

## A pcurve fails at every vertex of one side

- **Symptom:** `place_daylit` failed with about a hundred `PcurveVertex` issues, on
  coedges of the cross edges on one side of the road only.
- **Cause:** `build_daylight` interns each cross pcurve as a segment2 from the hinge
  to the daylight. On the side where the cross edge was made from the daylight vertex to
  the hinge, the pcurve ran backwards along it.
- **Fix / technique:** reverse the segment2 when the edge's first vertex isn't the
  hinge. A pcurve failure on only one side of a symmetric construction is usually a
  direction mismatch.

## A query bench reports no hits in a few nanoseconds

- **Symptom:** `bench_daylight` timed 10⁴ vertical rays at 0.01 µs each, with 0 hits.
  The same rays in `test_daylit_road` each hit one face.
- **Cause:** the bench queried before `rebuild_regions`. On dirty regions,
  `FaceQuery::ordered_hits` returns at once with a status other than `Ok`, and no hits.
  The bench ignored the status.
- **Fix / technique:** rebuild regions before querying. A query bench should count the
  statuses that aren't `Ok` and print them next to the time. A time that looks too good
  usually means the work wasn't done.

## A mutant survives because the check and the code share a rule

- **Symptom:** the mutation run's *`set_face_surface` not re-sorting* survived, even on
  a wall-on-terrain model built so that the surface changes the face's T(f) at an edge
  of radial degree 3.
- **Cause:** the radial sort used the planar half-plane rule for every face without a
  projection axis. A planar heightfield face has interior points, so its T(f) leaves its
  plane, but it was still sorted by the plane. The editor and the validator share
  `radial_order` and its half-plane rule, so they agreed with each other. The sort
  result never changed, so skipping the re-sort changed nothing either.
- **Fix / technique:**
  - Sort a planar face by its T(f) once that has interior points
    (`half_planes_from_tess` in `topo/radial.h`).
  - When a check and the code it checks share a helper, a test must also assert the
    geometric fact independently. Here that is "the radial order changed".

## A cached span points at the wrong points on a cold cache

- **Symptom:** after the change above, `build_terrain` failed with `DegenerateLoop`. A
  planar block's T(f) wouldn't triangulate, and its "interior points" were edge
  flattening points on its boundary, every one a duplicate.
- **Cause:** `Skeleton::face_points` recorded `ids_.size()` as its span's start, then
  gathered the face's loops. On a skeleton that isn't warm, that gather appends the
  edges' flattening points to the same table, so the span covered them instead of the
  samples. `warm()` prepares edges before faces, and every caller so far had gathered
  first, which hid it.
- **Fix / technique:**
  - Take a span's start just before appending its own entries.
  - Test a lazy cache's first read on a cold cache against a warm one
    (`test_face_points_cold`).

## A scratch program segfaults before its first printf

- **Symptom:** a one-off test program, linked by hand against the libraries in an existing
  build tree (`build/dcc-clang-cl-rel`), crashed before printing anything.
- **Cause:** that tree was older than the checkout. Its libraries were built from older
  headers than the ones the program compiled against, so struct layouts didn't match.
  Nothing rebuilds a tree that a hand link reads from.
- **Fix / technique:** build the tree at the current commit first, or configure a fresh one,
  before linking anything against it. A crash before the first line of output, in code that
  hasn't run yet, points to a layout mismatch rather than a logic bug.

## Adding a column to a complex clears its undo history

- **Symptom:** a test added a user column (`group.ensure<Column<int32_t>>("tag")`) to a
  complex that already had an editor. The next `undo()` returned `NothingToUndo`, and
  `txn_bytes` of earlier transactions read 0.
- **Cause:** adding a column changes the complex's version outside the editor. The editor
  counts that as an outside write (delegated-undo plan, S1), so its next `begin` cleared
  the journal.
- **Fix / technique:** add columns before the editor runs, or through the editor. When a
  journal empties unexpectedly, check `Editor::journal_stale()` right after each step to
  find the write that moved the version.

## A coredcc edit clears its complex's undo history for no visible reason

- **Symptom:** in the delegated-undo random test (`test_dcc_random`), an ordinary
  `EditCommand` exec cleared its journal, counted as an uncommanded commit
  (`JournalCell::clears.uncommanded`), though nothing had committed outside a command.
- **Cause:** the adapter's `last_issued` named a transaction that was no longer on top of
  the journal. Two paths left it stale:
  - an exec that failed after committing undid its own transactions but kept
    `last_issued` at the last one it had committed;
  - an exec that committed nothing still ran `collect_geometry` at its end, and the
    collect, the editor's first look since an outside write, cleared the stale journal.
    `last_issued` was resynced only before the collect.
- **Fix / technique:** set `last_issued` from `top_id()` after every adapter path that can
  move the top or clear the journal, as the last step. To find such a path, trace
  `last_issued` and `top_id()` per step (`UT_DCC_TRACE=1 test_dcc_random`): the step after
  which they differ, with no uncommanded commit in it, is the culprit.

## A random undo test's oracle reports failures the adapter is right about

- **Symptom:** while writing `test_dcc_random`, most early failures were in the oracle:
  hash-chain mismatches after outside writes, ownership mismatches after uncommanded
  commits, and stale state on a new block.
- **Cause:** each was a case the oracle hadn't modelled:
  - a command with no transactions undoes nothing, so after an outside write or a NoUndo
    edit on its complex it can't give back its old hash;
  - an uncommanded commit leaves a transaction in the journal that no command owns, until
    the next clear;
  - coredcc's NoUndo discards only itself and keeps the history's redo side, while its
    commit has dropped the journal's;
  - an UndoBarrier makes `canUndo()` false below it;
  - a new journal cell can reuse a destroyed one's address, so state keyed by the cell's
    address must be reset when a block is created.
- **Fix / technique:** before blaming the adapter, check what the oracle assumed against
  coredcc's code (`executor.cc` `finish`, `LinearHistory::pushBarrier`). Keep
  per-complex counters of writes no command owns, and per-command snapshots of them, rather
  than one "suspect" flag that a clear resets.

## A Debug run aborts with "on a store locked by 'ubertopo::dcc::ComplexBlock'"

- **Symptom:** a Debug test (or host) aborts with `litestl::attr: <what> on a store locked
  by 'ubertopo::dcc::ComplexBlock' outside any write scope`.
- **Cause:** something wrote to a complex held by a coredcc block without going through its
  editor (plan 2026-11-30-datapath-undo D8). In builds with `LITESTL_WRITE_GUARD` (on by
  default in Debug) the block binds its complex's stores to a `WriteGuard` and locks it; the
  editor opens it around each primitive and each transaction-level call. The write itself
  aborts, so the writer is on the stack. Release builds compile the guard out and catch the
  same write later, as a journal clear.
- **Fix / technique:** run under a debugger, or read the crash dump's stack: the frame
  above `PagedStore::touch` (or `AttrGroup`/`PoolStore`) is the writer. Route the write
  through an `EditCommand` (or `Editor::add_column` for a new column). Tests that simulate
  outside writes on purpose use `tests/dcc/dcc_test_access.h`, which holds the guard open.
  A write between two drag updates aborts too: an open transaction alone doesn't open the
  guard.

## Death tests and compile-fail tests on Windows (clang-cl)

- **Symptom:** a death test hangs on an "abort() has been called" dialog; litestl's
  `compile_fail` tests never run in the clang-cl builds.
- **Cause:** the debug CRT shows a dialog on `abort()`; litestl's `compile_fail` macro is
  skipped when the compiler frontend is MSVC-like, which clang-cl is.
- **Fix / technique:** `litestl/tests/death_test.h` runs each case in a child of the test
  binary (`--death=<name>`) and turns off the abort dialog and crash reporting there
  (`_set_abort_behavior`, `_CrtSetReportMode`). For compile-fail checks with the real flags,
  UberTopo builds each snippet as an `EXCLUDE_FROM_ALL` object library and the test runs
  `cmake --build --target` on it with `PASS_REGULAR_EXPRESSION`
  (`tests/CMakeLists.txt`, `ut_compile_check`). Those tests are `RUN_SERIAL`, since two ninja
  runs in one build tree at once can corrupt its logs. Check a compile-fail test's error
  once by hand: a regex can also match an unrelated error.

## A complex taken out of a held one aborts on its first column write

- **Symptom:** in a Debug build, an `AttrGroup` (or a `Complex`) move-constructed out of a
  held complex aborts on a column write with "locked by 'ubertopo::dcc::ComplexBlock'",
  though `guard()` on the new group returns null.
- **Cause:** before litestl `aa041c9`, `AttrGroup`'s move constructor moved the column
  pointers without rebinding them, so each column's store still pointed at the source's
  guard. The group-level link said "unbound"; the store-level links didn't. Found in review
  of litestl PR #22.
- **Fix / technique:** the move constructor rebinds every column to its own (null) guard.
  When a guard abort disagrees with `guard()`, compare the group's link with each column's
  `store.guard()`: a binding lives on every store, not only on the group, and any
  constructor or assignment that moves columns must rebind each one.

## test_daylit_road times out in Debug

- **Symptom:** in the clang-cl Debug tree, `test_daylit_road` hits ctest's 1500 s timeout,
  run alone or with `-j8`; the rest of the suite passes.
- **Cause:** load, not a regression. Unloaded it takes about 1420 s in Debug, near the
  limit, so other work on the machine pushes it over. On 2026-12-01 the Release binary took
  461 s without that day's changes and 436 s and 420 s with them, against 237 s on a quieter
  machine.
- **Fix / technique:** before blaming a change, time the Release binary with and without it
  back to back (`git stash push -u`, build the one target, time it, `git stash pop`, build,
  time it). Compare the two runs with each other, never with an earlier day's numbers.
- **Tracked down (2026-12-02, master `4cae17c`):** the test is big, not broken.
  - Unloaded, the Debug binary passes in 1346 s. The test's own `seconds:` line, Debug /
    Release, for f64: terrain 70.9 / 13.3, validate 37.4 / 7.7, place 101.8 / 27.3, validate
    74.6 / 14.4, regions 9.4 / 2.8, queries 83.6 / 14.0, edits 194.1 / 43.2, io 20.7 / 3.8.
    Lattice is the same within 2%. Every phase is 3.5-6x slower in Debug: no phase has a
    Debug-only cost (the D8 write guard included). It builds, places, validates, queries and
    edits the road once per coordinate type, then rebuilds it at one band.
  - UBSan and ASan (`gcc-ubsan`, `gcc-asan` in WSL) ran it for 10 minutes each, through the
    f64 build, placement, both validations and regions, with no report.
  - → `TIMEOUT 3600` on this test (`tests/CMakeLists.txt`); ctest's `--timeout` and the
    presets' 1800 s apply only to tests without the property.
- **Run it under a sanitizer in WSL:** pipe stdout through `stdbuf -oL`, or nothing shows
  until exit (a pipe is fully buffered). Under ASan add `verify_asan_link_order=0` to
  `ASAN_OPTIONS`: stdbuf preloads a library, and ASan refuses to start when its runtime isn't
  first.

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

## A Skeleton is slow to build on a terrain with roads

- **Symptom:** `Skeleton::warm()` (or the first full pass of anything that reads every
  face through a skeleton: FaceBvh::build, the complex block's Spatial refill) takes ~1.6 s
  on the daylit road, a complex of only 2,073 vertices and 1,897 faces.
- **Cause:** not the heightfield sampling it looks like. Flattening the 3,595 curved road
  edges takes 1.49 s (66k points); sampling the surfaced faces' interior points takes
  0.14 s (128k points); gathering every face's loops takes under 1 ms.
- **Fix / technique:** time the parts on a bare skeleton: `sk.interior(e)` over the curved
  edges, then `FacePoints::gather` over the faces, then `sk.face_points(f)`
  (`bench_dcc_spatial` prints these). A cache that must refill often should keep each
  edge's flattening keyed on what `flatten_edge` reads, its curve ref and `.e.range`, not
  the vertex positions, as the Spatial cache does (plan 2026-12-01-complex-spatial §2.3).
  The end vertex positions belong in that key too, because a rounded point equal to an
  end is dropped. `TessCache::refresh` keeps such a key per edge (W1b), and
  `flatten_edge_points` flattens an edge without a Skeleton, so a cache can flatten
  its edges in parallel and hand them to one with `Skeleton::set_interior`.

## A Spatial query on a block returns a null interface

- **Symptom:** `lib.query<cd::Spatial>(h)` is null for some blocks in a test that made
  them all with `create_complex_block`, and calling a slot on it crashes.
- **Cause:** the blocks were deleted (an undoable delete leaves the handle in the test's
  list). A deleted block answers no interfaces.
- **Fix / technique:** check `live(h)` before querying, as `test_dcc_random` does.

## An undo or redo returns ok but nothing changed

- **Symptom:** after the coredcc pin moved past D3 (`b2b1d84`), a test's hash-chain check
  after `ex.redo(ctx).ok()` failed: the content hash wasn't the command's post hash. Tests
  that expected an undo to fail ("fails by generation") saw ok instead.
- **Cause:** since D3 and UberTopo's D4 preflight, an undo or redo whose preflight answers
  HistoryLost returns **ok** with nothing undone or redone. The history sets a barrier
  (undo) or drops the redo side (redo), and `history.lastNotice()` holds the reason.
- **Fix / technique:** treat "ok with a non-empty `lastNotice()`" as its own outcome.
  `Rig::undo` / `redo` skip the hash chain then; `test_dcc_commands`'s `expect_lost`
  checks the barrier, the notice, unchanged hashes and no journal clear.

## A UvTestMesh test finds polygon p's chart at the wrong face row

- **Symptom:** `test_uv_chart_set`'s seam test, as first written, expected polygon 0 in
  chart 0 and polygon 2 in chart 1. Both checks failed, though the charts were right.
- **Cause:** the builder fills every domain in sorted-ID order (`builder.h`), so face row
  f isn't polygon f. Chart ids follow the smallest face row, and so does every other
  row-order rule (chart faces, corner numbering).
- **Fix / technique:** map polygons and positions through `UvBuildReport::face_of`,
  `vert_of` and `coedge_of` (or `Case::face()` / `vert()` in `uv_chart_check.h`), and
  assert relations between charts ("polygons 0 and 1 share a chart") rather than chart
  numbers.

## A UV metric changes under an axis permutation of the mesh

- **Symptom:** `test_uv_metrics_probe`'s invariance probe, as first written, failed for
  `permuted_axes` only: every singular-value metric matched, but `AngleError`'s mean went
  from 0.63 to 0.48. The quads were planar and the UV map affine.
- **Cause:** a quad's T(f) diagonal is the CDT's choice in the face's projection axis.
  Permuting the axes changes that axis, and a square grid's two diagonals tie, so the CDT
  can pick the other one. The singular values of an affine map are the same on every
  triangle, but corner angles, and so `AngleError`, depend on which triangles there are.
- **Fix / technique:** give invariance probes triangle faces (T(f) is then the face
  itself), or compare only the metrics that depend on J alone. A probe that must keep
  quads should compare per-face results, not per-triangle ones.

## A debug-render test finds no pixel of a line's colour

- **Symptom:** `test_uv_debug_views` drew a zero-UV triangle's black outline and counted
  the pixels that were exactly black. It found none, though the outline was clearly drawn.
- **Cause:** the lines use Wu's algorithm (`uv/debug/raster.h`). Unless a line runs
  through pixel centres, its coverage is split between the two pixels that straddle it,
  so no pixel gets the full colour. Here the triangle lay along v = 0, which fell between
  two rows of pixels.
- **Fix / technique:** don't count pixels of an exact line colour. Render with and without
  the overlay and compare. A black line only darkens pixels, so every changed pixel must be
  darker in each channel. Exact colours can be tested only on fills, or on lines placed
  through pixel centres, as in `test_uv_debug_raster`.

## A litestl Vector sorted with a bool comparator stays unsorted

- **Symptom:** `test_uv_cases`, as first written, reported excluded faces in the wrong order
  ("Virtual (4, 6)", then "Aperture (6, 4)"): the expected list, sorted by face row, came out
  in insertion order.
- **Cause:** `util::Vector::sort(cb)` takes a three-way comparator (negative, zero,
  positive), and tests `cb(a, b) < 0`. A `bool` lambda such as `a.face < b.face` satisfies
  the `VectorSortComparator` concept, because `bool` converts to `int32_t`, but it never
  returns a negative value. So every element compares equal to every other, and the order
  that comes out is unspecified (here it was the order given).
- **Fix / technique:** return `a < b ? -1 : a > b ? 1 : 0` (or `a - b` where it can't
  overflow). `litestl/documentation/containers.md` says so; the compiler doesn't.

## A .blend mesh fails to build with InternalError, keyed by an edge

- **Symptom:** uvlab reported "the build failed; builder: InternalError" for three of
  the seven converted .blend meshes (Nami, MakeHuman, Toon). `build_blend_complex`
  couldn't drop the offending faces, because the key was an edge, not a polygon.
- **Cause:** a face with two corners at the same position, but different Blender
  points. The edge between them has zero length, so `coedge_half_plane` finds no point
  off the edge's axis and `radial_order` fails. The builder reports that as
  `InternalError` on the edge (`topo/builder.cc`, step 5), not as `DegenerateLoop` on the
  face. Nami has 8 such faces out of 46.
- **Fix / technique:**
  - First (W6): the reader (`tests/support/blend_mesh.h`) dropped faces with two corners at
    one position.
  - Now (owner decision, 2026-12-03): the builder checks each loop for two consecutive
    corners at one position (distinct vertices, exactly equal coordinates) and reports
    the face as `DegenerateLoop`, keyed by the face. Since W8b the check is
    `classify_face`'s first rule, shared with the editor. The
    reader keeps such faces, and `build_blend_complex` drops them through the builder's
    report. It drops only on codes for which `build_code_keys_face` is true; any other
    error ends the build, so an edge row is never read as a polygon index.
  - Nami now reads 46 faces with none dropped by the reader. The builder drops 12 (8
    `DegenerateLoop`, 4 `NotProjectable`), and 34 faces are built, as before.
  - Equal positions that aren't consecutive (a loop touching itself, W5's F2 kind 5) are
    still accepted; FaceTess gives them no T(f). Close but unequal positions (W5's G2)
    are accepted too: the builder has no tolerance.
  - To find such a case, print the face's positions and the coedge's axis where the
    half-plane fails: the two axis points come out identical.

## The UV overlap test runs out of memory on stacked charts

- **Symptom:** uvlab aborted with "allocation error of size 3521751180 (Vector data)"
  while measuring Ace's `ArmSymbolMap` layout.
- **Cause:** that layout maps about 10 600 faces onto the same 0.1 × 0.1 square, so
  every pair of their boundary segments touches. The hits grow quadratically (about
  2 × 10⁸ in one grid cell), and `find_overlaps` stored all of them.
- **Fix / technique:** `OverlapOptions::max_hits_per_chunk` (8192) caps the hits per
  chunk of grid cells. A chunk that reaches the cap stops testing, and
  `OverlapReport::truncated_chunks` counts such chunks. The counts are then lower bounds,
  and containment isn't tested. The cap is per chunk, so the report still doesn't depend
  on the thread count. uvlab shows "+" after a truncated overlap count. To locate the
  dense cell, print the cell and its segment count when a chunk's hits pass a
  threshold.

## A litestl Vector appended from itself reads freed memory

- **Symptom:** a test's small inflater crashed (segmentation fault, no output) while
  copying an LZ77 match with `out.append(out[from + i])`.
- **Cause:** `append` takes `const T &`. When the append has to grow the buffer, the
  reference into the old buffer dangles before the value is copied.
- **Fix / technique:** copy to a local first: `const uint8_t v = out[i]; out.append(v);`.
  The same goes for any `append` or `insert` whose argument refers into the same vector.

## A test fails right after a mutation run, with no change to its source

- **Symptom:** after a mutation script finishes and restores the sources, the test binary fails once; rebuilt, it passes.
- **Cause:** the script restores each source after its run but doesn't rebuild, so the binary on disk is the last mutant's.
- **Fix / technique:** end a mutation script with a rebuild of the restored sources, or rebuild before trusting the next run. Seen in SP3 (2026-12-03), where the last mutant removed the plane slack.

## clang-cl dies with "LLVM ERROR: out of memory" building coredcc

- **Symptom:** a fresh `UBERTOPO_COREDCC=ON` build fails in coredcc's `scene/` sources with `clang frontend command failed due to signal`, `LLVM ERROR: out of memory`, while instantiating binding structs (`Struct<coredcc::TransformModel>`).
- **Cause:** ninja's default parallelism, while other sessions build at the same time. Those translation units are heavy; nothing is wrong with the code.
- **Fix / technique:** rebuild with `cmake --build <dir> -j 6`. Seen 2026-12-03 in `build/sp3-rel`.

## A UV debug golden changes after adding an overlay

- **Symptom:** after adding a field to `uv::debug::Overlays`, the golden
  `warped-charts-bare` changed and `test_reserved` found black pixels in a render that
  should have none.
- **Cause:** the tests build `Overlays` positionally (`Overlays{false, false, ...}`). A
  field inserted in the middle shifted every later value by one, and the last field
  (`pins`) fell back to its default, `true`. The pins' black borders were the black
  pixels.
- **Fix / technique:** add new `Overlays` fields at the end, and extend the positional
  initializers in `test_uv_debug_views.cc` to name every field. When a golden changes
  unexpectedly, write the views with `UBERTOPO_UV_DEBUG_DIR` and look before printing new
  goldens.

## Blender's unwrap warnings don't reach the Python script

- **Symptom:** `bpy.ops.uv.unwrap` returns `{'FINISHED'}` on a closed mesh, but the
  console shows "Warning: Unwrap failed to solve 1 of 1 island(s)". Python sees no
  report, and the island's UVs are left as they were before the call.
- **Cause:** in background mode Blender prints operator reports with C `printf` to the
  process's stdout. They never pass through Python's `sys.stdout`, and the C runtime
  buffers them when stdout is a pipe.
- **Fix / technique:** `tools/uv/blender_compare.py` redirects file descriptor 1 to a
  temporary file around the call (`os.dup2`), and flushes the C runtime's stdout before
  and after (`ctypes.CDLL("ucrtbase").fflush(None)` on Windows). The captured text goes
  into the results as the method's `warnings`, and uvlab shows it in the case note.

## A Blender pin doesn't keep its UV bit for bit

- **Symptom:** in W7's stored results, `pins_kept` is below `pins` for some layouts,
  even with Angle Based, where pins are hard constraints.
- **Cause:** Blender solves an island with a single pin without it and then translates
  the island onto the pin, which can round the pinned UV by an ulp (P7, S5 k=5, most
  .blend layouts). Minimum Stretch also moves every pin of an island it fails to solve
  (P1 kind=2, P6 targets=4).
- **Fix / technique:** none needed; it is Blender's behaviour. `test_uvlab_blender`
  checks that Angle Based and Conformal keep every pin within 10⁻⁶, and that the count
  of bit-exact pins, taken in our corner order, equals the script's count in Blender's
  loop order. The second check is what catches a corner-order mismatch.

## Other Blender API surprises (W7)

Found while writing `tools/uv/blender_compare.py`, against Blender 5.3:

- `Mesh.validate()` deletes faces it doesn't like (it is not a check). The script
  never calls it on the mesh it unwraps; it validates a copy only to report
  `validate_would_change`.
- The per-corner pin attribute `.pn.<map>` disappears after an edit-mode round trip
  when no corner is pinned. Call `MeshUVLoopLayer.pin_ensure()` before every write.
- Writing `loop_start` with `foreach_set` is enough to define the faces in Blender 5.x
  (faces are offsets); `Mesh.update(calc_edges=True)` builds the edges without merging
  vertices, so Blender's loop i is the export's corner i.
- `--factory-startup` still loads the default scene, whose cube is selected. Edit mode
  takes every selected mesh (multi-object editing), so the script removes every object
  before it builds a case.
- Minimum Stretch (SLIM) runs `iterations` steps (10 by default) and is not exact on
  planar charts: an angle p95 of about 10⁻³ on S1, where Angle Based and Conformal
  reach 10⁻⁶.

## blender-* runs are refused as "stale Blender data"

- **Symptom:** uvlab refuses `blender-abf` and the others on a generated case with
  "stale Blender data: the mesh changed since it was stored".
- **Cause:** the case's generator changed, so its `mesh_hash` (or its counts) no longer
  match `source/ubertopo/tests/data/uv/blender/manifest.json`. The stored UVs are per
  corner, so they can't be applied to a different mesh.
- **Fix / technique:** regenerate with `node tools/uv/blender_compare.mjs --generated`
  and commit the data with the generator change. `test_uvlab_blender` fails on the same
  mismatch, naming the case.
- **The .blend meshes go stale too,** when a change to the builder or the reader changes
  which faces are built. W6's `DegenerateLoop` change did it to Nami, MakeHuman and Toon
  (18 refused runs in the blend report). Their data is local, so no test catches it:
  regenerate with `UBERTOPO_BLEND_DIR=... node tools/uv/blender_compare.mjs --blend` after
  any such change.

## Blender's unwrap of an n-gon measures far from exact on a face that should be

- **Symptom:** a `blender-*` run on one large or non-planar n-gon shows distortion or
  flips that theory rules out: F5's planar 1000-gon flips 132 triangles under Angle Based
  and Conformal, and the wavy 64-gon flips 2 where the planar baseline flips none.
- **Cause:** Blender triangulates an n-gon itself before it solves, and its triangles
  differ from T(f)'s. The UVs come back per corner, and uvlab measures them on T(f)'s
  triangles. A map that is exact or injective on Blender's triangles need not be on ours:
  a non-planar face has a different shape on each triangulation. On the planar 1000-gon
  Blender's own solve isn't exact (angle p95 6.5·10⁻⁴), and that small error is enough to
  flip some of T(f)'s thin triangles.
- **Fix / technique:** don't use Blender's numbers as evidence on such faces (W8's table
  uses theory for F5). To compare like with like, triangulate the face before export.

## A translation probe isn't bit-identical although the translation is exact

- **Symptom:** translating a case by a representable power of two (N1, by 2²⁴) changes
  the normalized UVs in the last bits, in `double` and `float`, though every input
  coordinate moved exactly. `Lattice` keeps them identical.
- **Cause:** the chart's frame is centred on the mean of its positions
  (`chart_set.cc`). The sum of the translated positions rounds differently from the sum
  of the originals, so the centre moves by the translation plus a rounding error (N1's
  mean z, 57.375/81, translated by 2²⁴ rounds at 2⁻²⁸).
- **Fix / technique:** centre on a point that moves exactly with the chart: the box
  midpoint (min and max are exact), rounded to a coarse power-of-two grid. Phase 3's
  W10a does this. Any statistic that sums positions breaks bit-identity under
  translation.

## A solver reports "converged" on a stalled line search, or never converges on an exact chart

- **Symptom:** (found in review, before the solver exists) a relative-decrease test
  |ΔE| ≤ τ·E declares convergence after an iteration that made no progress, so the stall
  escalation never fires; and on a chart whose exact map has energy 0, the test becomes
  0/0.
- **Cause:** a line search that finds no decrease returns ΔE = 0, which passes any
  relative-decrease test. An exact chart's energy reaches 0 or a denormal.
- **Fix / technique:** check in order: non-finite values; an energy floor relative to
  the first iterate (2⁻⁸⁰); a small gradient; then a small but positive decrease together
  with a small gradient. An iteration without a decrease is a stall, never convergence
  (`uv/param/defaults.h`).

## Preconditioned CG is far slower than a direct solve on LSCM

- **Symptom:** Eigen's CG on LSCM's normal equations at 10⁵ triangles takes 7 000–12 000
  iterations and 19–78 s, against 0.5 s for a simplicial LDLᵀ. At a loose tolerance
  (2⁻²⁰) its solution is still up to 4.6 % off.
- **Cause:** LSCM's system with two pins is badly conditioned (κ grows with the mesh
  size), and IC(0) doesn't help on it: it took about as many iterations as Jacobi (more
  at the tighter tolerances), each about twice as expensive. The residual tolerance bounds the residual, not the error, which is up
  to κ times larger.
- **Fix / technique:** use a factorization; for very large charts, a better ordering
  and a supernodal factor (plan OI-UV-10). Measure a solution against a direct one, not
  only by its residual.

## A damaged complex stream crashes in build_caches when read without validation

- **Symptom:** a fuzz of `topo::read` with hashes off crashed (heap-buffer-overflow, then an access violation) in `build_caches` (`freeze.cc`), walking shells or counting edges per vertex.
- **Cause:** `topo::read` trusts its input past the hashes: a frozen stream builds the freeze caches over links nothing has checked. With hashes off, damaged links get that far. Separately, the validator checks shells only when regions are current, so a stream that is frozen with dirty regions (which `freeze()` never makes) reaches `build_caches` with unchecked shells even when validating.
- **Fix / technique:** read untrusted bytes with `ReadOptions::validate` (`deserialize` does), which validates before the caches and refuses frozen with dirty regions. Never read a damaged stream with validation off, not even in a test; count validation refusals from the error message instead. Locate such crashes with the MSVC ASan build (`-DUT_SANITIZE=address` with `cl`), run through `configureEnv.mjs` with a Windows path to the exe.

## loadLibrary fails with "the library already has records" in a dcc test

- **Symptom:** a test that saves a library and loads it into a fresh `Rig` gets `loadLibrary: the library already has records`.
- **Cause:** a load needs a library with no records, and the test `Rig` (`tests/dcc/dcc_rig.h`) makes two complex blocks in its constructor.
- **Fix / technique:** load into a second `cd::Library` on the same runtime (`Loaded` in `test_dcc_serialize.cc`).

## Moving a vertex onto its neighbour reports NonPlanarFace or NotProjectable

- **Symptom:** before W8b, `Editor::set_position` moving a roof corner onto the next
  corner of its loop failed with `NonPlanarFace` (on a wall, index 5 in
  `test_projected`), and on a projected face alone it would fail with `NotProjectable`.
  Neither names the real problem: the move makes a zero-length edge.
- **Cause:** `set_position` checked planar faces' planarity first, then re-sorted the
  radial cycles. A zero-length edge has no half-plane, so `radial_order` fails and the
  editor reports `DegenerateLoop`, or `NotProjectable` when the failing face is
  projected. Which error came out depended on which face and check came first.
- **Fix / technique:** `classify_face` (`topo/face_geom.h`) now refuses two consecutive
  corners at one position as `DegenerateLoop` before its other rules
  (`loop_has_zero_length_edge`), and `set_position` runs the same check over every face
  at the vertex before anything else. The builder, `make_face` and moves agree (plan
  §15 item 5). To find such a case, print the face's loop positions: two neighbours
  are identical.

## A planar test face is skipped by the flip pass

- **Symptom:** a hand-made convex n-gon on a tilted plane got 0 flips and 0 interior
  edges from `TessOverlay::flip`, although its CDT plainly isn't 3-D Delaunay.
- **Cause:** the plane was z = 0.9·x, and 0.9·x rounds. The corners therefore aren't
  exactly coplanar, and the exact predicates call the face non-planar. Its T(f) is
  then projected (`face_proj_axis(f) ≥ 0`), and the flip pass skips projected faces by
  design.
- **Fix / technique:** build planar fixtures on planes whose equations are exact in
  double, such as z = x or z = x/2, or on a coordinate plane. If `FlipReport` shows
  `faces_projected` > 0 or `interior_edges` == 0, the face wasn't tested at all.

## A chart's centred positions change when the mesh is translated

- **Symptom:** under W3a's rule, a chart translated by a representable amount (N1
  against N2) could get different centred positions in the last bits, and so different
  frames and solver input.
- **Cause:** the mean of the vertices rounds differently after a translation, and so
  does p − centre.
- **Fix / technique:** centre on the box midpoint rounded to a power-of-two grid
  between E/16 and E/8 (`uv/param/frame.h`). A translation by a multiple of the step
  then moves the centre exactly, and p − centre is exact for both. `test_uv_classes`
  checks this bit for bit.

## A tiny complex needs about 1 MB of load limits after the read budget

- **Symptom:** with `attr::ReadBudget` wired into `deserialize`, a document with a four-vertex complex needed a `LoadLimits::maxBytes` of about 1.1 MB instead of about 60 KB.
- **Cause:** the column writer emits runs shorter than `kRunMin` (8) as Dense runs, so nearly every column of a small group has one Dense run, and the reader charged each dense page at its full size (4 096 elements: 98 KB for a `double3` column) although the page holds only the group's few live elements.
- **Fix / technique:** charge a dense page by its live elements (`PagedStore::dense_page_bytes(p)`). To see what a read charges, log each `charge_dense` call with the run kind, position and count in `Column::read_data`.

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

## A corner's attribute after a Boolean isn't what its rounded position says
- **Symptom:** in `test_csg_attributes`' `test_corners`, a corner sat exactly on a
  source vertex's position but held an interpolated value, about a quarter of a quantum
  off that vertex. A test that matched corners to source corners by position called it
  a wrong copy.
- **Cause:** the corner was not that vertex. It was a cut point on the vertex's edge,
  0.27 quanta away, and it rounded onto the vertex's position. The vertex itself was not
  in the result. CSG interpolates a corner on a source edge at the exact cut point
  (`t` from `floor_at` 2⁻²⁰ lengths, `csg/provenance.cc`), not at the rounded vertex.
  So a corner's UV, or any coedge value, can be up to half a quantum per axis from what
  its rounded position would give. The same holds through repair rounds: a rounded
  polygon's corners keep their exact-cut records.
- **Fix / technique:** none in CSG; this is intended. An oracle that works by position
  must classify a corner by its value and allow √3/2 quanta (rounding) on corners
  between two source corners. Classifying by position alone is wrong where a cut point
  rounds onto a vertex. A wrong copy is still caught, because it is at least one quantum
  off. `test_uv_csg`'s repaired case allows one quantum along the edge for the same
  reason.

## A Boolean's result has a face between two touching solids
- **Symptom:** the union of two boxes side by side gave 11 faces, not 10.
- **Cause:** each leaf's solid gets its own label, so the shared face separates two
  different solids and stays, as a wall between regions (`test_csg_attributes`'
  `test_edges` expects it). Its edges are on three faces, and on an edge of each box, so
  they are merged edges (W17b: the seam OR applies to them).
- **Fix / technique:** expected; count it in. `test_uv_csg`'s merge test does.

## Flattening a road's edges in parallel is barely faster than serially

- **Symptom:** `TessCache::build` on the daylit road, with its curved edges flattened
  through `parallel_for_chunks` (chunks of 4 edges) on 4 bands, flattened in 1.12 s
  against 1.84 s on one band: 1.6× instead of nearly 4×.
- **Cause:** `parallel_for` gives each band one contiguous run of chunks. A curved
  edge's flattening costs anything from microseconds (a short drape) to milliseconds (a
  long road edge), and the expensive edges sit together in row order, so one band got
  most of the work while the others sat idle.
- **Fix / technique:** when the work items' costs are this uneven and each item's result
  depends only on the item, let every band pull the next index from an atomic counter
  (`for_each_pulled` in `topo/tess_refresh.cc`). The result doesn't depend on the
  schedule, so determinism holds. Flattening then took 0.50 s on 4 bands (3.6×). To find
  such a case, time the serial phase at 1 band and at N: a speedup well below N with
  idle cores means unbalanced bands.

## A cache refreshed without row marks keeps a stale corner-to-coedge map

- **Symptom:** none in the tests; found by the plan's review (§14, finding 4) and
  confirmed by mutation in W1b. With the coedge rows left out of `TessCache::refresh`'s
  per-face key, a face deleted and made again over the same edges kept its old
  corner-to-coedge map, naming coedge rows that now belonged to other faces.
- **Cause:** a key built from what T(f)'s points and triangles depend on (positions,
  edges and senses, the edges' flattenings) misses what the entry also stores: the
  coedge rows. A remade face reuses its face row (the lowest free one), but its coedge
  rows can come from anywhere, for example after a `split_edge` took the freed ones.
  dcc's Spatial key has the same gap, which is harmless there because it stores no map.
- **Fix / technique:** a per-face key must cover everything the cached entry stores, not
  only what its geometry depends on. `test_tess_refresh`'s `test_remade` builds the case:
  kill the face, split an edge elsewhere, make the face again, and check that the
  positions match but the coedge rows don't.

## A Boolean fails with BadOperand in Debug but passes in Release

- **Symptom:** in a Debug build, `test_csg_attributes` and `test_csg_repair` fail. CSG
  evaluation returns code 6 (`BadOperand`) partway through a run, and the repair golden
  changes. Release passes. forgedcc's Debug build found it after W17b (70d8e72). The
  attribute copy's `mix_from` reported "mix: source index out of range" for coedge
  slot 6: a corner whose operand is leaf 1 (12 coedges) named coedges 23 and 20.
- **Cause:** `csg/provenance.cc`'s `find_corners` built its per-polygon group with
  `group.append(same ? group[s - 1] : s)`. litestl's `Vector::append(const T &)` grows
  first, freeing the old buffer, and then copies from the reference, so an argument
  that points into the vector itself reads freed memory. Release happened to read the
  old value. Debug's heap fills freed memory with 0xDD, so the group became
  0xDDDDDDDD, the corner lookup missed, and a corner took another face's source.
- **Fix / technique:** size the vector first and assign by index. To find it, print
  the corner sources from a Debug and a Release build and diff them. Then dump the
  inputs of the first call that differs. A value of 0xDDDDDDDD (or 0xCDCDCDCD,
  0xCCCCCCCC) in a Debug dump points to freed or uninitialized memory. Never pass a
  litestl container an element of itself (`v.append(v[i])`) until `append` copies the
  value before it grows.

## A drag got slower when Spatial moved onto the editor's TessCache

- **Symptom:** after W1c, a vertex drag on the daylit road refilled dcc's Spatial in
  3.1–4.6 ms (middle vertex, 2 faces changed) and 5.4–7.0 ms (terrain vertex, 4 faces),
  against 1.8 ms and 3.2 ms before. `TessCache::refresh` on the same edits took about
  1 ms.
- **Cause:** three costs, found by timing the editor's flush apart from the refill and
  printing the flush's marks:
  - the marks named 6 and 12 faces, not 2 and 4. `set_position` also writes columns of
    nearby edges and coedges (ranges, pcurves) that T(f) doesn't read, and
    `rows_to_faces` maps each of those rows to its faces;
  - `TessCache::update` flattened every curved edge of every face it was given, so each
    tick re-flattened the long road edges next to the vertex;
  - the refill added every face's interior points to the bounds, O(points) per tick.
- **Fix / technique:** `update` keeps `refresh`'s per-edge keys and flattenings for the
  edges of the rows it is given, plus a per-face key for each row it writes. A row given
  again whose key is unchanged is skipped before triangulating (`TessUpdate::triangulated`
  counts the rest). The refill adds each face's entry box instead of its points. The drag
  then took 1.6 ms and 2.2 ms. When a marked update costs more than a keyed refresh, count
  the rows the marks give against the rows that change.

## A kept per-row key must be forgotten by every other writer of that row

- **Symptom:** none in the tests; found while adding `update`'s per-face keys (W1c) and
  confirmed by mutation. Without the fix, a row written by `refresh` and then given to
  `update` with the complex back in the state of `update`'s key was skipped, so the entry
  kept `refresh`'s triangulation of a state that no longer held.
- **Cause:** a key says "this entry was made from this state". `refresh` writes entries
  too, so after it does, `update`'s key for that row describes an older entry. Comparing
  the current state against that key is wrong once the state returns to it, as an undo
  does.
- **Fix / technique:** every path that writes an entry either refreshes its key or erases
  it. `refresh` erases `update`'s keys for the rows it writes; `build` and `drop` reset all
  keys. `test_tess_refresh`'s `test_keyed` builds the return-to-old-state case.

## Spatial's first fill flattened every edge twice

- **Symptom:** after W1c, the first refill of dcc's Spatial on the daylit road took
  2.4–3.0 s, of which the editor's cache build was 0.75–0.83 s.
- **Cause:** Spatial keeps its own per-edge flattenings for its edge chains, and made them
  one edge at a time through a Skeleton. The cache had just flattened the same edges in
  parallel.
- **Fix / technique:** Spatial flattens the edges whose key changed with
  `flatten_edge_points` in parallel (`topo/for_each_pulled.h`, shared with the cache). The
  first fill then took 1.2 s, against 1.8–1.9 s before W1c. Taking the flattenings from
  the cache's entries would remove the second pass, but wires aren't in any face's entry.

## A UV stage hangs on a case with thousands of charts

- **Symptom:** `test_uv_expect_lscm` ran for minutes on K1 at n = 100 (10,000 charts of
  two triangles) and grew to 1.6 GB. n = 10 took milliseconds.
- **Cause:** single stages (LSCM, Tutte) leave every chart centred at the origin,
  because packing comes later. The self-overlap test (`uv/metrics/overlap.cc`) bins
  boundary segments into one grid over the whole layout. With every chart on top of
  the others, all 30,000 segments fell into the same cells. With
  `between_charts = false` the inner loop still visited every pair in a cell and only
  then skipped the pairs from different charts: O(n²).
- **Fix / technique:** a cell's entries are in segment order, and segments are in
  chart order, so the inner loop stops at the first segment of another chart. K1 at
  n = 100 now takes about 8 s per coordinate type, most of it the evaluator's own
  overlap test across charts. To find a hang like this, put timing prints between a
  run's stages (build, chart set, solve, acceptance, evaluation). The step that grows
  with the chart count, not the triangle count, is the culprit.

## GMRES on Tutte's mean-value system stalls short of its tolerance

- **Symptom:** Tutte rejected G6 (seed 2, double) as NotConverged after 70 Krylov
  iterations. The residual relative to |b| fell to 4e-9 and stayed there, against a
  tolerance of 2^-40.
- **Cause:** the system's rows differ in scale by orders of magnitude, because
  mean-value weights go as 1 / edge length and G6 has very short edges. The residual
  relative to |b| has a rounding floor near eps |A| |x| / |b|. Two more effects made it
  worse:
  - stopping a restart on the Arnoldi estimate ended restarts early, because on an
    ill-conditioned system the estimate drifts from the true residual;
  - a normwise backward error with |A|_F was far too loose: it stopped at a relative
    residual of 1e-3, because the large rows dominate |A|.
- **Fix / technique:** stop on the componentwise backward error,
  max_i |r_i| / ((|A| |x|)_i + |b_i|), which reached 3e-12 here. Set the tolerance to
  2^-32, which is 2^8 below float's resolution, the precision the UVs are stored in.
  Drive the Arnoldi estimate 2^8 below the target within a restart. When an iterative
  solve stalls, print the true residual and the componentwise backward error at every
  restart. A stall in the first with progress in the second is a scaling problem, not
  a solver bug.

## A Python edit run through the Bash tool writes a newline into a C string

- **Symptom:** after a scripted edit, the compiler reports "expected expression" on a
  `printf` whose format string now ends at a line break.
- **Cause:** the Bash tool collapses a doubled backslash (`\\`) to one (`\`) in the
  command it runs, even inside a quoted heredoc. Python then sees `"\n"` and writes a real newline into the C source.
- **Fix / technique:** for edits whose text contains backslashes, write the Python
  script to a file with the Write tool and run the file, or use the Edit tool.

## ABF++ drives an angle toward 0 and stops short of its constraints

- **Symptom:** on T11's open boxes, D2's sphere with a hole of radius 0.01 and D6's cusp,
  ABF++'s angle stage used its whole budget (or stalled). Every step was cut by the
  angle guard, the smallest angle fell by a factor of 5 per iteration down to 1e-17,
  the constraint violation stayed at 0.046 (T11), and the reconstruction's LDLT then
  reported its system singular ("the LSCM solve failed").
- **Cause:** ABF's energy has no barrier at 0, and on these charts its constrained
  minimum lies at an angle of 0. Each Newton step asks for a negative angle; the guard
  (`max_step`, which keeps angles in (0, pi)) allows 80 % of the way, so the angle
  decays geometrically while the step's other components barely move. Adding the
  constraints' projected curvature to the Hessian (an experiment) brought the violation
  down to 4e-8 on T11, but the angle still went to 0, so it is the problem, not the
  solver. A law-of-sines frame from such angles is near-degenerate, and its conformal
  coefficients grow as 1/sqrt of its sines, so the reconstruction's matrix looked
  singular to the pivot test.
- **Fix / technique:** the reconstruction keeps a triangle's 3-D frame when its solved
  angles would make a near-degenerate frame, so the chart gets finite UVs and is
  rejected NotConverged, for W13's chain. To see where an SQP solve goes, print per
  step the multipliers' max norm, the stationarity, |p|, the smallest variable and
  |C|: a variable shrinking by a constant factor while |C| stays put is a guard-bound
  iteration chasing a minimum on the boundary.
- **Since W11b:** the angle stage stops as soon as a triangle's angles would make a
  near-degenerate frame (NotConverged, "an ABF++ angle collapsed ..."), after 6–19
  iterations instead of 25–30, before the reduced matrix needs regularizing. To see
  the old run, set `AbfOptions::stop_on_collapse` to false.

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

## A UV test or uvlab exits with code 127 and "allocation error"

- **Symptom:** `test_uv_expect_tutte`, its `--long` variant or `ut_uvlab` stops
  partway with `allocation error of size 2424060008 (Vector data)` (or a smaller
  size) and exit code 127. The same binary passed minutes earlier.
- **Cause:** the machine's commit charge, not the code. The run makes one 2.4 GB
  allocation, and other worktrees' builds and UV tests running at the same time had
  left about 2 GB of commit free. A binary from before the change failed the same
  way at that moment, which ruled out the change.
- **Fix / technique:** check free commit, not free RAM:
  `(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory` (in KB). Rerun when
  it is several GB above the failing size. To separate pressure from a real bug,
  run a known-good binary under the same load.
- **Under ctest** the same failure can show as `Exit code 0xc0000409` (`abort()`,
  fast-fail code 7 in the Application event log), with the allocation message only in
  `Testing/Temporary/LastTest.log` or with `--output-on-failure`. At `-j4` the short
  suite's family tests run together, and the 2.4 GB allocation fails when 9 GB of
  commit is free (seen 2026-12-06); at `-j2`, or alone, they pass.

## A flip-guarded ARAP line search flips a good triangle

- **Symptom:** `test_uv_flip_guard`'s guarded ARAP solves (Newton, L-BFGS and gradient
  descent under litestl's `FlipGuard2d`) flipped 6 good triangles in 15 solves, even
  though `max_step` matched the exact root of det J(x + t·dx) on every built triangle.
  The final dets were clearly negative (down to -0.15), so it wasn't rounding at the
  end. Guarded symmetric Dirichlet never flipped.
- **Cause:** ARAP has no barrier at zero area. When the energy keeps pulling a
  triangle toward a flip, each line search stops at 0.8 of the guard's limit, so det
  shrinks geometrically until it rounds to 0 or below. `FlipGuard2d` then counts the
  row as already invalid and sets no limit for it, and the next step carries the
  triangle well past zero. Symmetric Dirichlet's energy is infinite at zero area, so
  its line searches back off long before det gets that small.
- **Fix / technique:** a margin per guard row. W12 built it as UberTopo's own guard
  kind, `UvFlipGuard`; it has since moved into litestl's `FlipGuard2d` (litestl PR #35,
  `uv/param/guard.h`). Each row has a margin (`kGuardMargin` times its rest 2A), and the limit is the root
  of det − margin. A row already at its margin blocks any step that shrinks det
  (limit 0), and only a row with det ≤ 0 counts as invalid. The test also runs the
  same guard with every margin 0 on the same solves and prints its flips. To find which rows a guard lets
  through, put a witness guard kind in the problem: one that records any row with
  det ≤ 0 at any point the solver evaluates. Then print each hit row's class and its
  det at the start and at the end.

## ARAP's pin similarity, fitted to a reflected layout, gives the wrong scale

- **Symptom:** P4 (pins that demand a reflection) failed ARAP's Exact entry with a max
  log2 sigma of 1.08. LSCM solved the same chart exactly.
- **Cause:** ARAP fits the pins' similarity to an LSCM layout to choose its target
  scale. The fit used the layout with v already negated for the mirrored solve. An
  orientation-keeping similarity can't map a reflected layout onto the pins, so the
  least-squares fit shrank the scale.
- **Fix / technique:** fit the similarity in the chart's own orientation, the way
  LSCM's reflection test does, and negate v only for the solve. When a mirrored chart
  is wrong by a constant factor, check which steps see v negated.

## A rebased branch quietly reverts the litestl gitlink

- **Symptom:** after rebasing a worktree branch onto a master that bumped litestl, the
  build fails on a header the new litestl added (`'litestl/solve/gmres.h' file not
  found`), and `git ls-tree HEAD source/litestl` names the old commit. One of the
  branch's commits shows a `source/litestl` change it never made.
- **Cause:** the worktree's submodule checkout was still at the old commit, and
  resolving the rebase's conflicts with `git add -A source` staged that checkout as a
  gitlink change. A worktree has its own submodule clone, so it may not even have the
  new commit.
- **Fix / technique:** while resolving conflicts, `git add` only the conflicted files,
  never a directory that holds the submodule. Before building, run
  `git submodule update` (fetch in the submodule first if it lacks the commit), and
  check `git diff-tree -r <commit> -- source/litestl` on every rebased commit. To
  repair it, check out the right commit in the submodule, `git commit --fixup` the
  commit that changed it, then `GIT_SEQUENCE_EDITOR=true git rebase -i --autosquash`.

## A per-function CPU profile from the command line, without admin rights

- **Symptom:** WPR and xperf can't start a kernel sampling session, because the shell
  isn't elevated. A per-function breakdown is still needed.
- **Cause:** kernel ETW sessions need administrator rights. Visual Studio's collector
  service doesn't: it runs elevated on the caller's behalf.
- **Fix / technique:**
  - Build Release with symbols in a separate build directory: configure with
    `-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /Z7` and
    `-DCMAKE_EXE_LINKER_FLAGS_RELEASE=/DEBUG /OPT:REF /OPT:ICF`. Run that configure
    from PowerShell, because Git Bash rewrites `/O2` inside a `-D` value into
    `C:/Program Files/Git/O2`. `/Z7` doesn't change the generated code.
  - Collect:
    `VSDiagnostics.exe start <id> /launch:<exe> "/launchArgs:<args>" "/loadConfig:<VS>\Team Tools\DiagnosticsHub\Collector\AgentConfigs\CpuUsageHigh.json"`.
    When the target exits, run `VSDiagnostics.exe stop <id> /output:<file>.diagsession`.
  - Decode: the `.diagsession` is a zip. Extract it, set `_NT_SYMBOL_PATH` to the
    directory that holds the PDB, and run
    `xperf -i <dir>\sc.user_aux.etl -symbols -a profile -detail -o profile.txt`.
    Then `grep` the process's lines and sort them by weight. xperf ships with the
    Windows Performance Toolkit, and decoding needs no elevation.
  - If a start fails ("Failed to enable provider ..."), the target is left suspended
    with no CPU time. Kill it and start again with a new session id.
  - The trace grows with the run's length. A 25 s run gave 60 MB. A 3-minute run at
    10⁶ triangles filled the last 3 GB of C:, and `stop` then failed with 0x80070070.
    Check the free space first, profile a size that runs in under a minute, and time
    the large size with timers instead.

## Tutte+SD takes half an hour on a chart of 10⁶ triangles

- **Symptom:** `test_uv_expect_tutte_sd --long` takes about two hours. Z1 takes 6–22 s
  a run at 10⁵ triangles but 461–2,344 s at 10⁶.
- **Cause:** Newton's numeric LDLᵀ factorization, once per iteration, takes 97–99 % of
  the solve. litestl's LDLᵀ is simplicial (a scalar scatter loop). At 10⁶ it does
  Σ (column count)² ≈ 1.4·10¹¹ multiply-subtracts a factorization, which takes 52–69 s.
  The symbolic analysis is not redone: `Solver` runs AMD and the elimination tree
  once per solve. The iteration count multiplies that cost. From Tutte's circle, a
  square chart's compressed triangles sit on SD's σ⁻² wall, where a full Newton step
  only moves σ to 4σ/3. The energy then falls by about half per iteration, for 17 of
  21 iterations at 10⁵.
- **Fix / technique:** print each `StrategyReport` (seconds, factorizations,
  backtracks, steps_capped, energy_trace). Time the kernels again at the final
  iterate through `Solver::assembler()`. Factor `assembler().matrix()` with a
  separate `Ldlt`, and read `nnz_l()` and Σ (column count)² from `l_col_ptr()`. An
  energy trace that halves with no backtracks and no caps means the start, not the
  line search or the guard, sets the iteration count. Starting from LSCM's layout,
  when it has no flips, took the grid from 21 Newton iterations to 1, but that
  changes results. See "Tutte+SD performance" in
  `plans/2026-12-02-uv-generation-built.md`. The owner approved the LSCM start
  on 2026-12-05 (built log, "Tutte+SD LSCM start").

## A benchmark linked against sculptcore's SuiteSparse fails to start, or OpenMP aborts

- **Symptom:** an offline benchmark built with clang-cl against the SuiteSparse 7.12
  and OpenBLAS static libraries in `sculptcore-deps/windows/clang-22-x64/relwithdebinfo`
  links, then fails to start from Git Bash with "error while loading shared libraries:
  libomp.dll". Pinned to one core (process affinity set after the start), it aborts
  with "OMP: Error #135: Cannot set thread affinity mask".
- **Cause:** CHOLMOD and OpenBLAS are built with OpenMP (`USE_OPENMP=ON`), so the
  executable needs LLVM's `libomp.lib` at link time and `libomp.dll` at run time.
  Neither is on the default paths. libomp also pins its own threads, and that fails
  once the process's affinity mask has been changed under it.
- **Fix / technique:**
  - Link `cholmod_static.lib`, `amd_static.lib`, `camd_static.lib`,
    `ccolamd_static.lib`, `colamd_static.lib`, `suitesparseconfig_static.lib`,
    `openblas.lib` and `<VS>\VC\Tools\Llvm\x64\lib\libomp.lib`, with `/MD`. Include
    `suitesparse/include/suitesparse`. No defines are needed.
  - Copy `<VS>\VC\Tools\Llvm\x64\bin\libomp.dll` next to the executable.
  - Set `KMP_AFFINITY=disabled` before running a pinned process.
  - Thread counts: call `openblas_set_num_threads(T)` and `omp_set_num_threads(T)`,
    and set `cholmod_common::nthreads_max`.
  - These libraries are for offline measurement only (W9b). Never add them to a
    CMakeLists in the repo.

## Single-threaded timings vary by 1.5× between runs

- **Symptom:** the same factorization, single-threaded, took 0.36–0.57 s from run to
  run on the development machine.
- **Cause:** the Core Ultra 9 386H is hybrid. Pinned runs measured logical processors
  0–3 fastest (P-cores), 4–9 about 20 % slower and 10–15 about 35 % slower. An
  unpinned single-threaded run lands on any of them, and can move.
- **Fix / technique:** pin single-threaded benchmarks to a P-core and take the best of
  several runs. From PowerShell: start the process with `Start-Process -PassThru`,
  then set `$p.ProcessorAffinity = [IntPtr]8` (logical processor 3). Multithreaded runs
  stay unpinned.

## ARAP's global step costs as much to factor as LSCM

- **Symptom:** on Z1 at 10⁵ triangles, the matrix of ARAP's local/global step had the
  same n, nnz and nnz(L) as LSCM's (101 248 unknowns, 9.1 M entries in L with AMD), not
  those of a scalar Laplacian (49 729 unknowns, 2.2 M).
- **Cause:** the solver core assembles every problem with d × d blocks per vertex pair
  (`Problem(n, 2)`), so ARAP's matrix is L ⊗ I₂ stored with its u–v couplings as
  explicit zeros (all 352 572 of them). The symbolic analysis sees the zeros as
  entries, which multiplies the factorization's work by about 8. LSCM's matrix is the
  same apart from its boundary: its interior u–v couplings cancel exactly on a flat
  chart and to below 2⁻⁴⁰ of the largest entry on a curved one.
- **Fix / technique:** count a matrix's explicit zeros, and its u–v entries by the
  parity of row and column (fixed variables are whole blocks, so parity holds). Fixed
  in W9b step 6: `UvLinearSolver`'s scalar mode (`uv/param/linear.h`) factors L alone
  and solves u and v as two right-hand sides. `ArapTrail::local_global_scalar` and
  `LinearStats::scalar_fallbacks` say whether it was used. See
  `research/uv-xl-factorization.md`.

## `Ldlt` reports `Singular` on a healthy SD Hessian under another ordering

- **Symptom:** Tutte+SD's first Newton Hessian on Z1's grid at 10⁶ factors with AMD
  and METIS orderings, but `Ldlt` (and a supernodal prototype) report `Singular` at the
  same step under a nested-dissection ordering. `LdltInfo` names a pivot of 1.57.
- **Cause:** the pivot test is relative to the largest diagonal entry
  (`pivot_rel · max |a_ii|`, 2⁻⁴⁰). At Tutte's start the squashed triangles near the
  square's corners give a few hundred diagonal entries up to 1.8·10¹² (median 23), so
  the threshold is 1.64. The rejected pivot's row has a_kk = 8.95: nothing singular
  about it. Under AMD the smallest pivot is 1.92, which passes by 17 %.
- **Fix / technique:** print `LdltInfo` (step, row, value, threshold, max_diag) and
  compare the pivot with its own row's diagonal, not with the threshold. Check the
  diagonal's range (min, median, max) before trusting a `Singular` on a barrier-like
  energy. Not fixed: a per-column test is proposed in
  `research/uv-xl-factorization.md` §7.2.

## A nonlinear solve from an almost exact start stalls at its minimum

- **Symptom:** with Tutte+SD starting from LSCM's layout, S3 (a developable cone) in
  float is rejected NotConverged. Its energy goes from 4.9·10⁻¹⁵ to 3.4·10⁻¹⁵, the same
  final energy the solve from Tutte's start reaches and accepts. Newton, L-BFGS and
  gradient descent all end Stalled.
- **Cause:** float input makes the cone only nearly developable, so SD's minimum is
  about 3·10⁻¹⁵, not 0, and lies above the absolute energy floor (`kNlEnergyFloor`
  times the weighted area). LSCM's layout is already at that minimum up to rounding,
  so the first gradient is tiny, and the relative test (`kGradRel`, 2⁻³⁰ of the first
  gradient) asks for a gradient below the rounding noise of its own evaluation. From
  Tutte's start the first gradient is large, and the same test passes.
- **Fix / technique:** print the trail (`test_uv_expect_tutte_sd --trail --case S3`)
  and compare the start and final energies with `--start tutte`. A start energy within
  a small factor of the final one, with every strategy stalled, means the relative
  tests can't pass, not that the solve failed. Tutte+SD solves such a chart again from
  Tutte's start. An absolute gradient floor (`ConvergenceOptions::grad_floor_abs`)
  would also fix it, but needs a scale for SD's gradient, which W12 never chose.

## A chart flips between accepted and rejected when the solve changes by rounding

- **Symptom:** after a change that moves a layout only by rounding (another
  elimination order, 1.5·10⁻¹⁵ of the layout's size), T4 kind=0 is rejected as "the
  chart overlaps itself" by LSCM and ARAP, where it was accepted before.
- **Cause:** the case sits on acceptance's boundary by construction. T4 kind=0 is a
  bow-tie pinched at a vertex, and the pinch is two UV vertices that the exact layout
  puts at the same point. In float they land about 10⁻¹⁵ apart, and acceptance's exact
  touch test (`uv/metrics/overlap.h`) fires when one lies on a boundary segment through
  the other. Which side of the segment it lands on is decided by the last bits of the
  solve.
- **Fix / technique:** list pairs of UV vertices closer than about 10⁻⁴ and print
  their float bits (`%a`) under both solves. Two vertices meant to coincide, sitting a
  few 10⁻¹⁵ apart, mean the verdict is rounding, not a regression. Such cases can't be
  oracle cases for a test that asserts the same acceptance. W14's cuts are what should
  resolve T4.

## `drop_zeros` makes the sphere's LSCM factor bigger

- **Symptom:** with `SupernodalOptions::drop_zeros` on, LSCM on Z1's grid at 10⁶ stores
  42 % fewer entries in L (1.10·10⁸ to 6.4·10⁷) and runs in 5.7 s in place of 8.3 s
  (one thread). On the sphere it stores 7 % more (9.9·10⁷ to 1.06·10⁸), the analysis
  takes 8.1 s in place of 3.3 s, and the stage 13.2 s in place of 7.7 s.
- **Cause (likely):** the orderings compress rows with identical patterns into
  supervariables. Without dropping, every vertex's u and v rows share a pattern (full
  2 × 2 blocks). On the sphere only about a third of the u–v couplings are exact zeros,
  so dropping them leaves u and v with different patterns: the compression is lost,
  and the ordering works on twice the rows and finds a worse one. On the grid every
  interior coupling drops, which keeps the pairs alike and removes a third of A.
- **Fix / technique:** compare `LinearStats::nnz_l` and the analysis time with and
  without the option (`bench_uv_xl --drop-zeros`). W9b step 6 leaves it off for LSCM.

## The UV stages see a random vertex numbering, whatever the mesh's order

- **Symptom:** relabelling a test mesh's vertices and reordering its polygons at random
  doesn't change the factor's size under AMD (9.560·10⁶ against 9.557·10⁶ entries for
  LSCM on Z1's grid at 10⁵), although AMD depends strongly on the numbering.
- **Cause:** the builder fills every domain in sorted persistent-ID order
  (`topo/builder.h`), and the test meshes derive IDs by hashing indices
  (`tests/support/uv_mesh.h`). A chart's UV vertices are numbered by first appearance
  over its faces in row order (`uv/chart/chart_set.h`), so the numbering is
  effectively random from the start.
- **Fix / technique:** when choosing between orderings for UV systems, use litestl's
  shuffled measurements, not its row-major ones: UberTopo never hands a solver a
  structured numbering.

## One chart's truncated overlap test rejects every chart of a stage

- **Symptom:** a chart whose own boundary is clean is rejected "the chart overlaps
  itself" by a stage, but accepted when the stage runs on it alone.
- **Cause:** acceptance (`uv/param/accept.cc`) runs one overlap test over the whole
  chart set and reads its `overlap_truncated` once. If any chart's test hits the
  per-chunk hit cap, every solved chart of that run is rejected Overlaps.
- **Fix / technique:** test the chart with `find_chart_overlaps` on its own UVs. The
  fallback chain (`uv/param/chain.h`) does this for every Overlaps rejection and re-runs
  a leaked chart alone (`ParamReport::leak_reruns`), so one chart can't push another
  down the chain. `accept.cc` itself is unchanged, so the single stages still behave
  this way.

## A fallback-chain test reports fewer attempts than steps it stubbed

- **Symptom:** with the same stub method at steps 1, 2 and 3, a chart has two attempts,
  not four, before step 4.
- **Cause:** the chain skips a step whose method is the same object as an earlier
  step's (so requesting LSCM doesn't run LSCM twice).
- **Fix / technique:** give each stubbed step its own instance.

## A composed `UvTestMesh` won't build (`build_complex` returns false)

- **Symptom:** a test mesh made by copying one mesh and appending another's polygons
  fails to build, with no other message; the pipeline under test reports nothing.
- **Cause:** `UvTestMesh::layout()` stores one UV per corner that exists when it is
  called. Copying a mesh copies its layout; the appended polygons' corners have no UV
  slot, and `build_complex` rejects the size mismatch.
- **Fix / technique:** clear the copied `layouts` and call `layout()` again after the
  last polygon (`both()` in `tests/test_uv_cuts.cc`).

## Cutting a closed chart along one edge leaves it closed

- **Symptom:** a cut pass adds a seam to a closed chart (a tetrahedron, or any chart
  whose two farthest vertices are adjacent), but the rebuilt chart is still `Closed`,
  and the next pass picks the same edge.
- **Cause:** a one-edge slit's two sides share their UV vertices at both ends, so the
  chart set's topology (χ, boundary loops) doesn't change.
- **Fix / technique:** `plan_cut` extends a one-edge path by one more edge from its far
  end; a cut pass counts as progress only if it adds a new edge
  (`uv/chart/cut.cc`, `uv/seam_pipeline.cc`).

## The seam pipeline's long sweep spends 50 s on one case

- **Symptom:** `test_uv_expect_unwrap --all` takes about a minute, 52 s of it on K1 n=100.
- **Cause:** K1 n=100 has 10⁴ one-face charts, and ABF++ (step 1) is slow on that many
  tiny charts: `test_uv_expect_abf --case K1` takes 20–27 s per coordinate type on its
  own. This predates W14; the pipeline adds little on top.
- **Fix / technique:** none in W14. The full sweep runs under the `long` label; the short
  test runs a list of small cases (`kShortCases`).

## Automatic charting gives different chart counts in double, float and Lattice

- **Symptom:** `test_uv_expect_auto` reports 7 charts for C4's cylinder in double and 6
  in float and Lattice (the sphere and torus differ likewise).
- **Cause:** on a symmetric mesh many growth costs tie exactly in double. Ties break by
  persistent-ID rank, but in float or Lattice the positions round differently, so costs
  that tied now differ in the last bits and the heap takes faces in another order.
- **Fix / technique:** none needed: each run is deterministic for its coordinate type.
  Compare counts per type, not across types; `test_uv_expect_auto` prints each.

## A pin in a test mesh has no effect

- **Symptom:** a test sets `UvTestLayout::pin[c] = 1` on a mesh whose layout came from
  `UvTestMesh::layout()`, but the chart set reports no pinned UV vertex (W15b's pinned
  merge test saw `MergeReport::excluded` 0).
- **Cause:** `layout()` fills every corner's UV with `uv::unset_uv()`, and a pin whose
  target is unset is ignored (`ChartInfo::pins_ignored`), not applied.
- **Fix / technique:** give the pinned corner a UV as well (`l.uv[c] = float2(...)`).

## Packed charts take one texel more than their size
- **Symptom:** K1's 10⁴ unit squares packed at 4096 with padding 4 wasted 0.275 of the
  page, where 36-texel squares on a 40-texel pitch should waste 0.23; the density was
  34.9 texels a metre, not 35.9.
- **Cause:** each chart was rasterized with its box minimum at 0. With a coverage margin
  e > 0, pixel −1 (the square [−1, 0)) grown by e then meets the chart, so every mask was
  ⌈s + e⌉ + 1 texels wide instead of ⌈s + 2e⌉.
- **Fix / technique:** move each chart so its box minimum sits at (e, e) before
  rasterizing (`chart_mask` in `uv/pack/pack.cc`); integer offsets then move the mask
  exactly. Found by comparing the measured density with the pitch arithmetic.

## The packing scan spends seconds on a few large charts
- **Symptom:** K5's 11 charts at 4096 texels took 14 s a run to pack.
- **Cause:** `find_first` tested a candidate's mask rows from the bottom; for large charts
  the collision is often near the top, so each skip cost hundreds of row tests.
- **Fix / technique:** test the row that collided last first (`hot` in
  `uv/pack/place.cc`); the order of the tests doesn't change the answer. 0.8 s a run.

## An editor primitive's commit pushes nothing to the journal
- **Symptom:** `Editor::set_attr_bulk` (W17) wrote its rows, `commit(&id)` returned Ok,
  but `id` was 0, the journal was empty, and undo said `NothingToUndo`.
- **Cause:** the editor detects writes from outside an open transaction by comparing
  `k.version()` before each write with the version it recorded after its own last write
  (`before_write` / `after_write`). The bulk loop wrote every row and called
  `after_write()` once at the end, so the second row's `before_write` saw the first row's
  version bump as a foreign write; a transaction with a foreign write is not journaled.
- **Fix / technique:** call `after_write()` after every column write, as the other write
  helpers do. Check `fx.j.undo_count()` after a new primitive commits.

## A full TessCache update after an attribute-only write
- **Symptom (predicted by W17's plan review, avoided):** marking every coedge row an
  unwrap writes would make the editor's next `tess()` re-triangulate every face.
- **Cause:** `TessCache::build` drops the per-row keys, and `update` triangulates every
  given row that has no key (W1c keeps at most 2^16 keys), so an attribute-only write
  over all rows costs a full build, §2's `update` lesson.
- **Fix / technique:** `set_attr_bulk` writes only dynamic columns and captures rows for
  undo without marking them for the index, grid or `EditTess` (`Editor::capture`).
  `test_edit_attr_bulk` checks `face_bvh_marks() == 0` and that `tess_builds` doesn't move.

## A loop-head rotation changes the cut on a closed chart (W18)
- **Symptom:** `test_uv_probes`, C2 kind=2 (the holed torus): rotating each loop's first
  corner (`uvprobe::rotated_loop_heads`, IDs kept) gave the same chart count and steps
  but a different set of cut edges and UVs 0.76 of the chart's diameter apart.
- **Cause:** `ChartSet` numbers UV vertices in order of first appearance over the
  corners, and a loop's corner order follows its head. `uv/chart/cut.cc` keyed and
  sorted the chart graph's edges by those indices, so the cotree's BFS and the
  adjacency order followed the loop heads, not the persistent IDs (§4.4).
- **Fix / technique:** key the edges by their ends' ranks (persistent ID, then index).
  In general, treat chart-local UV vertex indices as order-dependent: any tie-break or
  traversal order over them must go through `uv_id`. The probe matrix's "E" (added
  seams differ) finds this class of bug; "T" (T(f) triangles changed) separates it
  from a change of triangulation.

## A 180-degree rotation changes T(f) on planar rectangles (W18, not fixed)
- **Symptom:** `test_uv_probes`, C2 kind=1 (an open cylinder of planar rectangles): the
  probe (−x, −y, z) changes every face's T(f) diagonal (64 triangles), and the pipeline
  then ends with 2 charts at step 1 instead of 1 at step 3.
- **Cause (likely):** T(f) comes from `geom::triangulate_poly` in the face's projection
  axis (`FaceTess`), whose 2-D picture an exact rotation mirrors or turns, so it can
  pick the other diagonal. A rectangle's two diagonals tie in the 3-D Delaunay test
  (its corners are cocircular), so the overlay's flips (`tess_overlay.h`, strict test)
  leave either one; only the operator could change, and T(f), the judge set, never
  does.
- **Technique:** an axis map is exact, but T(f) of cocircular faces is not invariant
  under it, so a different chart outcome there is a tessellation tie, not rounding.
  Reported to the owner (W18's built log), not fixed.

## Feedback splits still follow the loop heads after W18b (accepted as a tie effect)
- **Symptom:** `test_uv_probes_long`, the loop-head probe: 22 runs (T2, D2, D4, D6, C4,
  Z1) keep their chart counts and steps but split along different edges ("E" in the
  matrix, UVs 0.5–1 of the chart's diameter apart); D6 h=4 double goes from 55 to 36
  charts.
- **What W18b ruled out:** `plan_split` now sums each face's corners in vertex-ID order
  and adds the face graph's edges in edge-row order, so its centroids, weights and
  adjacency no longer depend on the loop heads. That removed 2 of W18's 24 runs (D5),
  not the rest.
- **Likely remaining sources (not verified, not fixed; the owner allowed one attempt):**
  - the pinch pass in `plan_split` walks the chart's UV vertices in chart-local order
    (first appearance over the corners, so by the loop heads) and relabels faces as it
    goes, so the walk order can change the result;
  - the worst-area seed and the overlap faces come from the solver's UVs and metrics,
    which differ by rounding under the loop heads, and a grid has many exact ties for
    the worst score.
- **Technique:** to find which, rerun one case (`test_uv_probes --all --case D4 -v`)
  with the split's seeds and labels printed on both sides; the first differing stage
  is the source.

## A benchmark runs 2–2.5 times slower than the same code did days before (W19)

- **Symptom:** `bench_uv_xl --stage lscm --kind sphere --threads 1 --kernel sse2` took
  18.4 s on 2026-12-08, against 7.7 s for the same stage, binary options and litestl
  solver on 2026-12-06 (built log, W9b step 6). The threaded run was slower by the same
  factor (8.2 s against 3.5 s). The machine was idle (no other process above 1 % CPU),
  on AC power, and High priority changed nothing.
- **Cause:** not found. The code is the same (no change under litestl `solve/` since),
  so it is the machine's state (the hybrid CPU's clocks or core placement, the power
  plan). The reported clock was the 2.1 GHz base.
- **Technique:** before comparing a benchmark with an older figure, rerun the older
  figure's own command as a calibration in the same session, and record both. Compare
  figures only within one session; across days, compare ratios to the calibration run.

## uvlab's `timing.json` gave 0 ns for the `unwrap` and `auto` runs (W19)

- **Symptom:** the phase timers summed to a fraction of the lab's total on the .blend
  meshes; the missing time was in the pipeline runs, whose `ns` was 0.
- **Cause:** `run_pipeline` hands `run_one` a precomputed `MethodOutput`, and only
  `run_method` sets `MethodOutput::ns`.
- **Fix:** `run_pipeline` times `unwrap_auto` and sets `mo.ns` itself.
