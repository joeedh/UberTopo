# Plan: saving and loading complexes (`serialize` / `deserialize`)

- **Status:** v2, after one fresh-context review (§6). **S1 implemented** (§6, "Implementation of S1");
  **S2 implemented** ("Implementation of S2"; litestl PR #30 merged as `3e9bbb9`).
- **Why now:** coredcc's save refuses a block type that neither serializes nor says it is Transient
  (`docs/embedding.md`, "Files"), and `ubertopo.Complex` does neither. So no document with geometry can be
  saved, which blocks forgedcc's milestone 1 ("saves it"). The owner chose `serialize` over a Transient
  stopgap (2026-12-03).
- **Repos:** UberTopo (`dcc/complex_block.h`, `topo/io.h/.cc`, `topo/io_legacy.cc`, tests) and, in stage
  S2, litestl (`attr/`, a PR). coredcc's `BlockProvider` (`lib/provider.h:82-174`), `BlockWriter` /
  `BlockReader` (`lib/block_io.h`) and `saveLibrary` / `loadLibrary` are used as they are.
- **Stages:**
  - **S1** (UberTopo only): save and load work, refuse what is malformed or inconsistent, and are bounded
    per column. This unblocks forgedcc.
  - **S2** (litestl PR, then UberTopo): a memory budget across the whole read, charged to coredcc's
    `LoadLimits` as memory is allocated (§2.4). Until S2 lands, a crafted file can make a load allocate far
    more than the file's size; S1 says so in `docs/debugging.md` and the save notes.

## 1. Scope

- **In (S1):**
  - `ComplexProvider<C>::serialize` and `deserialize`; `BlockStorage::Payload`, with `payloadVersion` kept
    equal to `topo::kComplexFormat` (§2.1).
  - `topo::ReadOptions` for `topo::read` and `read_legacy`: `ReadLimits`, `PoolReadLimits`, a switch for all
    three hash layers (tests only), and `validate` (§2.2).
  - `topo::try_write`, which reports instead of aborting (§2.3).
  - Refusing a save while an edit is open on the block (§2.3).
  - Tests: round trip through `saveLibrary` / `loadLibrary`, damaged and crafted payloads with hashes on and
    off, a `LoadLimits` test, and timings on the daylit road.
- **In (S2):** litestl `ReadLimits` gains a budget that `PagedStore` charges for page tables and dense pages,
  and a cap on total cells; `topo::read` wires it to `BlockReader::charge`.
- **Out:**
  - `assign` (block snapshot undo): nothing outside coredcc's tests calls `BlockSnapshot::willChange`, and a
    snapshot of a complex is refused cleanly with Unsupported (`block_snapshot.cc:419`, `assign.cc:112`).
    See OQ-1.
  - `rekey` (`appendLibrary` of complexes). OQ-2.
  - Saving the journal. coredcc doesn't save its history; a loaded complex has an empty journal, as after
    `duplicate`.
  - Render geometry (B3).

## 2. Design

### 2.1 The payload

- **Bytes:** the complex's own stream (`topo::write`, format 5: magic, format, coordinate key, frame, flags,
  generation floors, the canonical geometry store, the nine groups with their dynamic columns, the content
  hash), as one `blob` in `BlockWriter::bytes()`. No refs: the complex holds no RefCells.
- **Version:** `payloadVersion = kComplexFormat` (5 today). A file from a newer build then gets coredcc's own
  "written by a newer version" error (`block_io.cc:544`) instead of our "malformed" (review 10). Each
  `kComplexFormat` bump moves it; `topo::read` reads every older format, so `deserialize` accepts any
  version from 1 up.
- **Size:** litestl's `ByteWriter` keeps `int` sizes, so a stream past 2 GiB overflows inside `topo::write`
  (review 8). `serialize` first checks `complex_bytes(k)` (the in-memory size, which the stream doesn't
  exceed: runs only shrink it) against `BytesWriter`'s limit (1 GiB; 256 MiB in a 32-bit process), and
  refuses with `OutOfRange`, naming the block and both sizes.
- **Peak memory on save:** the copy-on-write copy's rewritten PoolRef pages (canonicalize), the litestl
  stream, the payload's copy of it, and coredcc's packed blob (`save.cc:368`). Measured in the bench
  (review 12); OQ-3 if it matters.

### 2.2 `deserialize`

- **Read:** the blob into a litestl `ByteReader`, then `topo::read(k, r, opts, &err)` with
  `ReadOptions{limits = {max_elements = 2^26, max_columns = 2^12}, pool = {max_slots = 2^26,
  max_entry_bytes = 2^28}, verify_hash = true, validate = true}`.
  - `topo::read` and `read_legacy` pass `opts.limits` to every `AttrGroup::read` and `opts.pool` to
    `PoolStore::read` (`io.cc:224, 235-239`, `io_legacy.cc:106-109`; today they pass `{}`; review 1).
  - `opts.verify_hash = false` turns off all three layers (the store's, each group's, the complex's at
    `io.cc:283`), so the fuzz reaches what lies behind them (review 4). Tests only.
- **Validate** (review 3): the content hash proves integrity, not that the file came from UberTopo; a
  crafted payload can recompute every hash. With `opts.validate`, `read` runs `validate(s, Combinatorial)`
  on the staged complex after `rebuild_allocators` and before `build_caches` (`io.cc:286-292`), and fails
  with the first issue's message. DuplicateId matters most: the datapath looks elements up by id.
  - Existing callers of `topo::read` keep `validate = false`, so nothing else slows down.
  - The frozen byte isn't in the content hash (`io.cc:160, 215`; review 11). With the complex validated
    first, a flipped frozen byte only builds caches for a valid complex, which is harmless. Hashing it waits
    for the next format bump.
  - Cost: timed on the road in the bench.
- **End of stream:** `in.finished()` (coredcc's reader) and `r.at_end()` (the litestl reader over the blob),
  so bytes after the complex's stream inside the blob are malformed too (review 7).
- **Charge (S1):** `in.charge(blob size)` before the read, as a floor on what the complex takes. It can't
  bound the read itself; S2 does.
- **Errors:** malformed or invalid: `InvalidArgument` with `topo::read`'s message; a failed charge: the
  `OutOfRange` that `charge` already sets (review 5). On any failure nothing is given to `setData` and what
  was made is freed.
- **What a loaded block has:** the `ComplexBlock(Complex&&)` constructor gives the write guard binding, the
  editor, an empty journal, no datapath items and an empty spatial cache; the version is new (fresh
  stamps). Persistent ids are kept, so paths by id resolve. coredcc fills attachments (active attributes)
  after every block has its data (`load.cc:201-206`), and the object reaches the complex through its own
  ref.

### 2.3 `serialize`

- Guard: no `clientData` → `FailedPrecondition` (as `byteSize` guards). Save only serializes Live blocks
  (`save.cc:464`), but the guard costs nothing.
- **Not during an edit** (review 9): coredcc's save isn't refused during an interactive command, and a drag
  keeps one transaction open across ticks. With `cell->in_exec` set or the editor inside a transaction,
  `serialize` returns `Busy` ("ubertopo.Complex '<name>': an edit is open; save after it ends"), so a save
  never writes uncommitted drag state. The host retries after the drag.
- `topo::try_write(k, w, &err)`: the bytes of `topo::write`, but false where `write` aborts today
  (`io.cc:146-150, 164-169`). `write` calls it and aborts on false, so its callers don't change.
  `serialize` returns `Internal` with the message.
- It changes nothing: `topo::write` copies the complex (copy-on-write; copies are unbound from the write
  guard, `complex.h:320-331`) to canonicalize, and `frozen()` is const.

### 2.4 Hostile payloads: what S1 bounds and what waits for S2

- **S1 bounds:** per-column element counts (2^26), dynamic columns per group (2^12), pool slots (2^26) and
  entry bytes (2^28); malformed streams, unknown formats and keys, layout mismatches and hash mismatches
  are refused as today; inconsistent topology is refused by validation.
- **What S1 doesn't bound** (review 2): `AttrGroup::read` resizes every column to the group's size, a
  page table of `size >> 12` entries of 16-40 bytes each; a Constant run of one element in a page makes that
  page dense (4 096 elements); hashing walks every element even of uniform pages, twice. With S1's limits a
  file of a few MB can still ask for many GB and hours of hashing.
- **S2** (litestl PR, `ubertopo/read-budget`):
  - `ReadLimits` gains `uint64_t max_cells` (sum over columns of their sizes, per read) and a budget: a
    `util::function<bool(uint64_t bytes)> charge` called before `PagedStore::resize` grows its page table
    and before a page becomes dense, failing the read when it says no.
  - `PoolReadLimits` gains the same `charge`.
  - `topo::read` sums cells across all nine groups and passes one budget; `deserialize` wires `charge` to
    `BlockReader::charge`, which is "memory that is about to be allocated" (`block_io.h`), as coredcc means
    it. `max_cells` also bounds the hashing time.
  - Tests in litestl (`test_attr_*`) and, in UberTopo, the crafted payloads of §3 that S1 can only record
    as a known gap.

### 2.5 Registration

- **Bindings:** `BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"))` and
  `BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"))` in `ComplexProvider::defineBindings`.
- **Type:** `storage = BlockStorage::Payload`, `payloadVersion = topo::kComplexFormat` in
  `register_complex_type`. coredcc refuses a storage that contradicts the provider (`registry.h:133-135`).
- `complex_block.h` is 15.7 KB; the provider grows by about 4 KB.

## 3. Tests (`tests/dcc/test_dcc_serialize.cc`)

- **Round trip through coredcc:** a Library with a scene, an object made by `ubertopo.complex.newObject`
  (translated origin) and complexes with curved edges, a hole, regions built, the terrain sheet, a UV layout
  (set and unset corners, a seam, a pin), a custom dynamic column; one frozen, one not.
  - `saveLibrary` → `loadLibrary` into a fresh Library: no issues, the complex isn't `transient`; equal
    `content_hash` and `topology_hash`; every live element keeps its persistent id; frame, `regions_dirty`
    and `frozen()` match; the object still refers to the complex block.
- **Use after load:** `localBounds`, a pick and a region match the original's; an `EditCommand` edit
  commits, undoes and redoes; `byteSize` is non-zero.
- **Active attributes:** `activeAttributes.uvSet` on the complex survives the round trip.
- **Save changes nothing:** `version()` and `content_hash` are equal before and after `saveLibrary`, and
  the journal's undo still works.
- **Save during an edit:** with an `EditCommand` transaction open (a drag's first tick), `serialize` returns
  `Busy` and the save fails naming the block; after the drag ends the save succeeds.
- **Registration:** `storage == Payload`, `payloadVersion == kComplexFormat`. A payload marked
  `kComplexFormat + 1` loads as coredcc's newer-version placeholder, not as malformed.
- **Damaged and crafted payloads** (direct `BlockReader` over a `BlockPayload` from `serialize`):
  - every truncation of a small complex's payload, and bytes appended inside the blob: refused, no data set;
  - 2 000 seeded byte flips and 2 000 random spans, with hashes on: refused or, only for the unhashed frozen
    byte, loaded valid;
  - the same with `verify_hash = false` through every layer: refused or loaded, and every loaded complex
    passes `validate(Combinatorial)`; never crashes;
  - hash-valid crafted payloads (a link changed, a duplicate id, then hashes recomputed by writing the
    damaged complex with `try_write` into a stream directly): refused by validation;
  - a column claiming 2^27 elements: refused by the ReadLimits;
  - all of the above under the WSL gcc ASan preset as well as Release.
- **LoadLimits** (review 6): a `loadLibrary` whose `LoadLimits.maxBytes` lies below the blob's size fails
  the block's charge; the block loads as a placeholder that a later save writes back unchanged.
- **`try_write`:** an invalid geometry store (made through `test_access`) gives false and a message, and
  `serialize` returns `Internal`.
- **Bench** (`bench_dcc_io`, new): the daylit road's payload size, `serialize`, `deserialize` (with and
  without validation), and a whole `saveLibrary` / `loadLibrary`; peak memory if measurable.
- **Mutation check:** drop each of: the busy check, the `at_end` check, the `finished` check, validation,
  the ReadLimits, the charge; swap `try_write`'s result. Each must fail a test.

## 4. Risks

- **Until S2, a crafted file can exhaust memory or time on load** (§2.4). Recorded in `docs/debugging.md`;
  S2 follows S1 directly.
- **Format changes are file format changes now.** `topo::read` reads formats 1-5 and `test_topo_legacy`
  pins them; with `payloadVersion` tied to `kComplexFormat`, a bump also moves the payload version.
- **Validation time on large complexes.** Measured; if it is too slow, a cheaper id-and-link check is the
  fallback.

## 5. Open questions

- **OQ-1:** `assign` now? Recommendation: not until a command needs it; it would also have to clear the
  journal.
- **OQ-2:** `rekey`, for `appendLibrary`? Recommendation: a separate stage when forgedcc appends documents.
- **OQ-3:** write the stream straight into `BytesWriter` (fewer copies)? Recommendation: only if the bench
  shows the road's save peak matters.

## 6. Record

### Review 1 (fresh context, 2026-12-03, of v1)

Checked the plan against `complex_block.h`, `topo/io`, litestl `attr/` and `io/bytes.h`, and coredcc's
provider, block_io, registry, save, load and status code. Confirmed: `serialize` is const-safe (copies are
unbound from the write guard; save serializes only Live blocks); the constructor gives a loaded block its
guard, editor, empty spatial cache and fresh stamps; attachments load after block data; objects reach the
complex through their own ref; OQ-1 is safe (snapshots of a complex are refused cleanly). Findings, all
taken into v2:

- **High:**
  1. `topo::read` takes no limits; the ReadLimits reached nothing. Now `ReadOptions` (§2.2).
  2. Per-column limits don't bound the total (page tables, dense pages from tiny runs, hashing time), and
     charging after the read is the opposite of `charge`'s contract. Now stage S2 (§2.4), with the gap
     stated for S1.
  3. The content hash proves integrity, not authenticity; `read` never validates topology before freezing
     and handing it to the editor. Now `validate(Combinatorial)` before `build_caches` (§2.2).
- **Medium:**
  4. The fuzz couldn't get past the first hash; the "verify_hash" mutation was ill-defined. Now hashes off
     through every layer, plus hash-valid crafted payloads (§3).
  5. `ResourceExhausted` doesn't exist; `charge` sets `OutOfRange`.
  6. No test reached the charge (a direct BlockReader has no budget). Now a `loadLibrary` test.
  7. Trailing bytes inside the blob went unnoticed. Now `at_end()`.
  8. The size check couldn't come first (litestl's `ByteWriter` int sizes). Now checked from
     `complex_bytes` before writing.
  9. A save during a drag would write uncommitted state. Now `Busy`.
  10. Newer complex formats got "malformed". Now `payloadVersion = kComplexFormat`.
- **Low:** 11 the frozen byte is unhashed (noted, harmless after validation); 12 peak memory has more
  copies (measured); 13 citations fixed; 14 `PoolReadLimits` passed deliberately; 15 the worktree's
  submodule initialised.

### Implementation of S1 (2026-12-03)

- **Code:**
  - `topo/io.h`: `ReadOptions` (`limits`, `pool`, `verify_hash`, `validate`), `try_write`, and a `read`
    overload taking options. The old `read` is `read(k, r, ReadOptions{})`, so its callers don't change.
  - `topo/io.cc`, `io_legacy.cc`: the options reach every group read and the store read, and switch off the
    complex's hash check and the legacy one; `write` calls `try_write` and aborts as before.
  - `topo/io_detail.h`: `finish_read`, the shared end of every read. It runs the allocators, then (with
    `validate`) refuses a frozen complex with dirty regions and runs `validate(Combinatorial)`, then moves the
    complex in and builds the freeze caches.
  - `dcc/complex_block.h`: `serialize`, `deserialize`, `read_options()`, the bindings, `storage = Payload`,
    `payloadVersion = kComplexFormat`.
- **Departures from v2:**
  - **No `finished()` check.** The pinned coredcc (`UBERTOPO_COREDCC_TAG`) has no `BlockReader::finished`;
    its `readPayload` already refuses a provider that read past a failure or stopped short of the end. The
    `at_end()` check on the blob stays.
  - **A frozen complex with dirty regions is refused** (with `validate`). The fuzz found it: the validator
    checks shells only when regions are current, and `freeze()` never makes such a complex, so a stream that
    says both is crafted or damaged.
  - **Active attributes not tested:** the pinned coredcc predated them. Tested since the tag moved to coredcc
    `c78209c` (2026-12-03, `test_active_attributes`): the UV set round-trips with no code of UberTopo's.
  - **No `try_write` test with a broken store:** the mutation that swaps `try_write`'s result is caught by
    the round trip, and a store that fails to canonicalize can't be made through the editor.
  - **Bench in `bench_dcc_spatial`**, not a new `bench_dcc_io`: it already builds the road.
- **Tests:** `test_dcc_serialize`, 8 tests; Release and MSVC ASan (`build/ser-asan`) both clean. All 100
  non-long tests pass.
  - Damaged payloads with hashes on: every truncation and the grown blob refused; of 4 000 flips and spans,
    1 loaded, valid.
  - Hashes off through every layer: of 4 000 damaged streams, 820 loaded (all valid: damage in values the
    validator can't judge), 257 were refused by validation alone, the rest by the readers.
  - Crafted, hash-valid: a duplicate id, an edge to a vertex row past every row, a frozen complex with dirty
    regions: all refused; a column over the element limit refused.
  - LoadLimits: the least `maxBytes` that loads a small document is 58 600 against coredcc's estimate of
    38 455 and a 6 299-byte blob, so the charge counts.
- **Mutation check:** 8 mutants, all caught: the busy check, the `at_end` check, validation off, the charge,
  limits not threaded through `topo::read`, the complex hash ignoring the switch, the frozen+dirty check, and
  `try_write`'s result. The charge and the frozen+dirty check survived at first; the load-limits test now
  searches for the least limit that loads, and a crafted frozen+dirty stream was added.
- **Bench** (daylit road, Release): payload 2.25 MB (the complex 5.37 MB in memory); `serialize` 9.5 ms;
  `deserialize` 28.7 ms; `topo::read` 23.3 ms, 29.4 ms with validation; `saveLibrary` 134 ms for a 0.69 MB
  file; `loadLibrary` 37 ms.

### Implementation of S2 (2026-12-03)

- **litestl** (PR joeedh/litestl#30, branch `ubertopo/read-budget`):
  - `attr::ReadBudget` (`attr/read_budget.h`): `max_cells`, a `charge(bytes)` callback, counters, and a
    `refused` flag, shared through `ReadLimits::budget` and `PoolReadLimits::budget`.
  - Charged before allocating: each column's cells and page table (`AttrGroup::read`, through a new
    `ColumnBase::resize_bytes`), each page a run makes dense (`Column::read_data`, charged by its live
    elements), each pool entry (`InternPool::read_entries`).
- **UberTopo:** `deserialize` makes one budget per load (`kMaxCells` = 2^30, `charge` = `BlockReader::charge`)
  and wires it into both limits; a refusal is `OutOfRange`. It replaces S1's flat charge of the blob size.
- **Departure from v2:** a budget object shared by pointer, not a `charge` function and `max_cells` in each
  `ReadLimits`, since the cells must add up across the nine groups.
- **Tests** (`test_dcc_serialize`):
  - `amplified`: a hash-valid 7 KB file asking for 4 MB of dense pages (2^20 dead vertex slots, one custom
    value per page) is refused with `OutOfRange` under limits of coredcc's estimate plus 16 times the file,
    and loads under ample limits.
  - `max cells`: the cell cap refuses that stream read directly, and `kMaxCells` admits it.
  - The small document's least `maxBytes` that loads is now 63 964 (S1's flat charge: 58 600).
- **Mutation check:**
  - litestl, 6 mutants (each charge site, the `refused` flag): all caught.
  - UberTopo, 6 mutants: the group budget unwired, the pool budget unwired, the charge ignored, the
    `at_end` check, a refusal reported as `InvalidArgument`: caught. `deserialize` without `max_cells`
    survives: catching it takes a stream of more than 2^30 cells, minutes of hashing. `test_max_cells`
    tests the cap itself through `read_blob`.
- **`read_blob`:** `deserialize`'s read moved into a static `ComplexProvider::read_blob(blob, budget, k, err)`,
  so tests can see which reader refused (the pool-budget test needs the error, which `loadLibrary` hides).
- **litestl gitlink:** `3e9bbb9`, #30 as rebase-merged onto litestl master (the same tree as the tested PR
  commit `755640e`).

### Repeated saves (2026-12-23)

From forgedcc's plan `docs/plans/2026-12-23-large-scene-speed.md`, stage 2. Headless forgedcc saves the document to memory after
every change, and writing each complex again took most of that.

- **A repeated save** (coredcc's `SaveOptions::repeated`) keeps each block's stream (`KeptStream` in `dcc/complex_block.h`), and the
  next one writes it again while the complex's `topo::stream_stamp` is the same. Other saves neither keep streams nor use them.
- **The stamp** (`topo/stream_stamp.h`) has everything `topo::write` reads: each group's `version()` and `schema_version()`, the
  geometry store's version, and the frame, the flags and the generation floors by value. A new field in the stream must go
  into it too.
- **`version()` alone isn't enough:** a redo puts back a column list's old schema stamp, so the group's version, the newest of
  all stamps, can be the same for two names of a layout. `test_dcc_repeated_save` fails without `schema_version()`.
- **Memory:** the kept bytes count in `byteSize`. A complex that an undo step holds therefore counts them against the
  history's budget too, and undo steps may be dropped somewhat earlier.

