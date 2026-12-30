# Debugging: Memory, lifetimes and sanitizers

Part of [the debugging guide](../debugging.md): ASan, UBSan, TSan, leak reports, litestl containers and allocation.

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

## LeakSanitizer reports `getMemList` leaks in UberTopo tests
- **Symptom:** under gcc ASan, `test_topo_regions`, `test_topo_freeze` and `test_topo_determinism` failed with LeakSanitizer "direct leak" reports, each with `getMemList` (`litestl/util/alloc.cc`) on the stack. The P2a tests passed in the same configuration.
- **Cause:** litestl keeps one leak-tracker list per thread and deliberately never frees it. P2b is the first UberTopo code to allocate inside pool worker threads (`parallel_for_chunks` in `build_regions`), so those lists now exist. litestl's own ctests pass `tests/lsan.supp`, but UberTopo's didn't.
- **Fix / technique:** `ut_test()` sets `LSAN_OPTIONS=suppressions=<litestl>/tests/lsan.supp`. The real leak check is still each test's `alloc::getMemorySize() == baseline` assertion. Suppress only by the intentional-allocation function name, never by test.

## A `function_ref` bound to a lambda temporary
- **Symptom:** in `test_attr_pool`, a `collect` with `Roots::accept` set failed on a column that held no offending refs; the same call had passed earlier in the test.
- **Cause:** `PoolStore::AcceptFn acc = [&](...) {...};` binds a `util::function_ref` to a lambda temporary that dies at the end of the statement, so later calls read a dangling object.
- **Fix / technique:** name the lambda first (`auto f = [&](...) {...}; AcceptFn acc = f;`). The same applies to `AttrGroup::PolicyFn` and `ColumnFilter`, which are also `function_ref`s.

## Use-after-free on a dynamic column after undoing `rebuild_regions`
- **Symptom:** ASan heap-use-after-free in `Column<...>::operator[]` right after `Editor::undo()` (test_edit_primitives, the pool-roots test).
- **Cause:** undoing a barrier restores a whole-complex snapshot by move-assignment, which replaces every group's column objects. Pointers to dynamic columns taken earlier now dangle.
- **Fix / technique:** fetch column pointers again (`group.find<...>(name)`) after undoing a barrier. Builtin columns are reached through slots and are unaffected. The same holds for `io::read`.

## An evaluator returns garbage made of tiny doubles (`alloc::New` copies its arguments)
- **Symptom:** a curve evaluator built with `litestl::alloc::New<T>(tag, *this)` reported `eval_error()` values such as 5.4e-323, which are small integers read as doubles. Positions were wrong too.
- **Cause:** `alloc::New(const char *tag, Args... args)` takes its constructor arguments **by value**. The evaluator stores a `const Entry &` member, which bound to the by-value copy inside `New`, and that copy is destroyed when `New` returns.
- **Fix / technique:** pass a pointer (`New<T>(tag, this)` with a `const Entry *` constructor). Never pass an object that the constructed object will keep a reference to through `alloc::New` or `util::make_unique`.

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

## UBSan: "load of value 37, which is not a valid value for type 'bool'"

- **Symptom:** only the `gcc-ubsan` job fails, in a copy constructor. The gate on Windows is green.
- **Cause:** a struct with a `bool` without an initialiser is copied before the member is set.
- **Technique:** give plain members of structs that aren't aggregates defaults. Neither `msvc-asan` nor
  `clang-cl-rel` sees this, so a green gate doesn't replace CI.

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

## Unrelated pointers compared with `<` in `crossings`

- **Symptom:** found in review, not by a failing test: `crossings` sorted leaf pointers from
  different buffers with `<`.
- **Cause:** C++ leaves the order of unrelated pointers unspecified.
- **Fix / technique:** compare with `std::less`.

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

## A litestl Vector appended from itself reads freed memory

- **Symptom:** a test's small inflater crashed (segmentation fault, no output) while
  copying an LZ77 match with `out.append(out[from + i])`.
- **Cause:** `append` takes `const T &`. When the append has to grow the buffer, the
  reference into the old buffer dangles before the value is copied.
- **Fix / technique:** copy to a local first: `const uint8_t v = out[i]; out.append(v);`.
  The same goes for any `append` or `insert` whose argument refers into the same vector.

## A litestl Map with 64-bit keys gets very slow

- **Symptom:** `proc/`'s evaluator took 60 s for 200,000 steps. Its map had `uint64_t` keys, a frame's number in the
  upper 32 bits and a small number in the lower ones (2026-12-23).
- **Cause:** `hash::hash(int)` is the overload that a `uint64_t` gets, so the upper half of the key is cut off before
  `mixHash` sees it. All frames fell into the same few places, and each lookup went through the whole chain.
- **Fix / technique:** mix the key before it goes into the map (`Runner::key_of()` in `proc/run/run.cc`), or use a struct
  with `computeHash()`. litestl's hash is unchanged. Time a loop of growing length when a map's key has two parts.

## A test crashes at exit, in the destructor of its table of ops

- **Symptom:** `test_road_apron` ended with an access violation in one CI job, after all its checks (2026-12-30). The
  stack had `~Shared<const ListType>`, `~OpTable` and "dynamic atexit destructor for 'table'". Most runs passed.
- **Cause:** the test ran whole graphs in `for_each_pulled`, and all of them used the static table of `line_table()`.
  `Shared` (`proc/value/object.h`) counts its holders without atomics, so two threads can lose a count. The table's
  `ListType` was then freed while the table still held it.
- **Fix / technique:** no two threads may share an `OpTable`, a `Cache` or a value. `line_table()` is `thread_local` now.
  `llvm-symbolizer --relative-address` with a build of the same commit gave the names for the offsets in the CI log.
  To provoke it, 500 rounds of the parallel part were needed: three of four such runs crashed, and none with the fix.
