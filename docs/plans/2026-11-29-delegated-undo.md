# Delegated undo: `Editor<C>` transactions as coredcc commands

- **Status:** draft v4, after three fresh-context reviews (§9). S0–S2 are implemented and on
  master (§10). v4 applies review 3 to §3.3–§3.7, §5 and §8. The owner decided OQ-3
  and OQ-7 on 2026-11-29 (§8). S3 and S4 are implemented (§10).
- **Date:** 2026-11-29.
- **Owner decision (2026-11-29):** use delegation. coredcc's history owns the order of
  undo, and each UberTopo editor keeps its own journal. A coredcc command holds handles to
  the journal transactions it made.
- **Related:**
  - coredcc:
    - `source/coredcc/command/command.h`, `executor.h`, `executor.cc`;
    - `lib/` (block states, `HistoryBlock`, `Library::data`);
    - the "ubertopo spike" (task 11b in `docs/implementation-tasklist.md`, architecture §14 P6).
  - UberTopo: DEC-016 and DEC-017; `topo/edit/editor.h`, `journal.h`, `editor_impl_txn.h`,
    `editor_impl_face.h`, `editor_impl_curves.h`.

## 1. Goal and scope

**Goal:**
- An UberTopo edit runs as a coredcc command. It undoes and redoes through coredcc's
  history, interleaved with other commands such as object moves.
- Undo never quietly reverts the wrong transaction, and never quietly loses a write.
- When the two histories disagree, the user gets an error that names the command, or the
  complex's undo history is cleared. Never a wrong state.
- The journal never holds memory that coredcc's budget believes it has freed.

**Known limit, which is coredcc's behaviour:** a parent command whose sub-commands edit
several blocks can still be left partly undone. `CommandRecord::undo` runs every sub even
after one fails. Each `EditCommand` is atomic by itself (§3.3).

**In scope:**
- editor and journal changes in UberTopo (§3.2);
- an adapter in UberTopo, including interactive commands (§3.3, §3.4);
- one coredcc change, a commit slot for interactive commands (§3.5);
- the build prerequisite (§4).

**Not in scope:**
- folding several commands into one;
- a custom `UndoHistory`;
- what an UberTopo datablock is, beyond the minimum the adapter needs;
- files and saving;
- N-API and bindings.

## 2. How things work today

### coredcc (verified in code)

- **One history.** `LinearHistory` is one linear history per executor, with a cursor.
- **Pushing.** A push truncates the redo side, discarding each record it drops.
- **The memory budget** (256 MiB by default) is enforced at push, at fold, and at
  `setMemoryBudget`. It discards the oldest records first, while `cursor_ > 1`.
  - Docs: `executor.h:138-153`. Code: `executor.cc:274-339, 435-440`.
- **`byteSize`** is read and cached (`cachedSize_`) at push and fold, and re-read after each
  undo and redo.
- **Records are also discarded:**
  - by `cancel`, after it calls the command's `undo` slot (`executor.cc:997-1000`);
  - by `revertHead` and `rerunHead`;
  - by a failed `exec` and by a `canRun` refusal (`executor.cc:606-610`);
  - by redo of a command without a `redo` slot, which discards its subs and runs `exec`
    again (`executor.cc:181-189`);
  - by fold (`executor.cc:301`);
  - by `NoUndo` and `UndoBarrier` commands, and when there is no history, at once
    (`executor.cc:623-627`);
  - by `LinearHistory::clear()`, which sets the cursor to 0 and truncates newest-first
    (`executor.cc:426-433`), and by the history's destructor.
  - The executor's destructor only cancels an open interactive command
    (`executor.cc:473-490`).
- **Parents and sub-commands.**
  - `CommandRecord::discard` discards subs before the parent (`executor.cc:225-231`).
  - Undo runs the subs in reverse, then the parent, and keeps going after a sub fails
    (`executor.cc:158-165`).
  - Redo runs the subs in order, then the parent.
- **Failures.** `Command::undo` returns `void`; a failure is reported with
  `Runtime::setStickyError`. `LinearHistory::undo` then drops that record and its redo
  tail, and returns the error (`executor.cc:358-384`). The redo tail covers every block, not
  only the one that failed.
- **Interactive commands:**
  - `beginInteractive` runs `exec`, then the tool changes data live.
  - `CommandExecutor::commit` pushes the record, calling only `byteSize` and the fold slots.
    No slot finishes the live edit (`executor.cc:951-983`).
  - `cancel` calls `undo`, then `discard`.
  - Undo and redo during a drag cancel it (`executor.cc:755-757`), and so does a commit
    that finds a sticky error.
  - `refuseNested` takes any pending sticky error when `run`, `beginInteractive`,
    `rerunHead` or `revertHead` is called during the drag (`executor.cc:507-512`).
- **Calls from inside a slot.** `push`, `pushBarrier`, `clear` and `setMemoryBudget` abort
  (`CDCC_CHECK`, `executor.cc:246-249, 317-319`). `LinearHistory::undo`/`redo` return Busy
  (`executor.cc:361-363, 389-391`).
- **`Library::data(h)`** returns null unless the block is Live (`library.cc:340-348`). Its
  data still exists while the block is InHistory or Detached.

### UberTopo (verified in code)

- **No step ids.** `Editor<C>::undo()`/`redo()` act on the top of `done_`/`undone_`
  (`editor_impl_txn.h:327-440`).
  - `undo()` builds the redo entry as a new `Txn u` (`editor_impl_txn.h:367-373`).
- **Refusals:** `NothingToUndo`/`NothingToRedo`, `OpenTransaction`, `JournalStale`.
  `JournalStale` clears the whole journal.
- **Redo re-executes:** plain transactions through `begin_internal`/`commit_internal(true)`,
  barriers through `run_barrier`.
  - A mismatch with `post_hash` clears the whole journal (`editor_impl_txn.h:430-435`).
  - That check only runs with `verify_redo`, which is off under `NDEBUG`
    (`editor.h:79-83`).
- **Silent clears** after an outside write: in `begin_internal`
  (`editor_impl_txn.h:105-109`) and in `collect_geometry` (`editor_impl_curves.h:282-285`).
- **`rollback()` at depth 0 adopts the current version** (`editor_impl_txn.h:261`). So an
  outside write made while a transaction was open is absorbed, and a later `undo()` returns
  Ok over it. Review 2 reproduced this (§9).
- **Commits:**
  - Some commits push no `Txn`: an empty commit (`editor_impl_txn.h:177`), a nested commit,
    which only pops (`149-151`), a `compact` with nothing to do, and an editor without a
    journal.
  - A commit after undos drops the redo stack (`217-219`).
- **Barriers** refuse inside a transaction (`editor_impl_face.h:635-638`). They collect the
  geometry store after they commit, redo included (`editor_impl_face.h:697-701`).
- **A primitive outside `begin()`** commits its own transaction.
- **Barrier snapshots** are copy-on-write `Complex` copies (`editor_impl_face.h:647`). Each
  includes a copy of the `PoolStore` that undo never uses, because `restore_snapshot` keeps
  the live store (`editor_impl_curves.h:296-301`).
- **The pool rooting rule:** a `PoolRef` held outside a root must not be held across a
  collect (`pool_store.h:14-17`). Freed slots are reused LIFO.
- **`version()`** is the maximum of column stamps that are unique across the process
  (`complex.h:320-323`). Changes to `k.geom` alone (`intern_geom`, `PoolStore::collect`)
  don't move it.
- **No library code** outside `topo/edit/` drives an `Editor`.

## 3. Design

### 3.1 The contract

- **A command owns the transactions it commits.** It holds a handle for each, and undoes
  them in reverse and redoes them in order.
- **Only `EditCommand`s write a held complex.**
  - Datapaths into its columns are read-only.
  - A `SetProperty` write would be an outside write, which makes all older history of the
    complex un-undoable.
- **No nesting on one block.**
  - An `EditCommand` refuses to run while another `EditCommand`'s `exec` is in progress on
    the same block. A per-block marker in the adapter state, held for the whole `exec`,
    enforces this and covers sub-commands at any depth.
  - Work that needs several transactions on one block goes in one command.
- **No `EditCommand` subs under a parent without a `redo` slot.**
  - coredcc redoes such a parent by discarding its subs and running `exec` again
    (`executor.cc:181-189`). The fresh commit drops the journal's redo stack, and a later
    redo fails spuriously.
  - The adapter can't see the parent, so this is a documented rule with a test.

### 3.2 Editor and journal changes (UberTopo)

- **Ids and generations.**
  - Every committed `Txn` gets a `uint64_t id`.
  - A journal has a `generation`, set when the journal is created and moved on every
    `clear()`.
  - Both come from one process-wide atomic counter, like litestl's `next_version()`
    (`paged_store.h:111-117`). Unique ids are what make stale handles safe.
  - The counter touches no content hash.
- **Ids are kept through undo and redo.** They are threaded through `undo()`'s `Txn u`,
  `commit_internal(true)` and `run_barrier`.
- **Commits report what they pushed.**
  - `commit(uint64_t *id)`, `rebuild_regions(uint64_t *id)` and `compact(uint64_t *id)` set
    `*id` to the new id, or 0 when no `Txn` was pushed.
  - There is no `last_txn_id()`.
- **`top_id()`:** the id on top of `done_`, or 0. On `Editor` and `Journal`; the journal also
  has `redo_top_id()` and `generation()` (S1).
- **`undo_expect(id)` / `redo_expect(id)`** refuse with a new `EditCode::NotOnTop` unless
  the top of `done_`/`undone_` has that id. A refusal changes nothing, and the stale check
  comes first.
- **`release(gen, id)`** (on `Journal`; S1 added the generation, see §10):
  - **at the bottom of `done_`:** drop it.
  - **in `undone_`:** drop it, with every undone transaction that would be redone after it
    (S1). coredcc releases undone records farthest first, so this is normally just the one.
  - **anywhere else in `done_`:** clear the journal.
    - This happens with `LinearHistory::clear()` (newest first), with `NoUndo`/`UndoBarrier`
      commands, and with anything that discards a record that still has unreleased
      records below it.
    - In each case the records below can never be undone again, because their undo would
      have to cross the released transaction.
    - So the journal never holds released transactions in its middle.
  - **ids from an older generation, or ids already dropped:** skipped. "Already dropped"
    means the redo stack a commit truncated: the journal keeps those ids (8 bytes each) until
    they are released or the journal clears (S1).
  - `release_misses()` counts ids that the current generation never issued, ids released
    twice, and handles whose generation doesn't match their id. Tests require it to be 0.
- **`rollback()` at depth 0 no longer absorbs outside writes.**
  - The editor records the version after each of its own writes, in its write helpers.
  - It also compares the version with that record before each write (S1). Comparing only
    at the final rollback misses an outside write that a later editor write follows,
    because that write records the version again.
  - On the final rollback, if a write from outside was seen, the editor doesn't adopt the
    version. The next `undo`, `redo` or `begin` then finds the journal stale and clears it,
    and `undo` reports `JournalStale` (S1; v3 said "clears the journal", which would make
    `undo` report `NothingToUndo` instead of the `JournalStale` that S1's exit criterion asks
    for).
  - `commit()` at depth 0 had the same bug. It now does the same, and pushes nothing, so
    `commit(&id)` reports 0 although the complex changed (S1).
  - This fixes a latent editor bug, independent of coredcc.
- **`txn_bytes(id)`:** a stable upper bound, computed once at commit, with no scan of the
  live complex. It is the sum of:
  - the log's `rows`, `bytes` and `alloc`;
  - the operation records and their payloads;
  - every pool entry the transaction roots, at full size, and the entries those reach;
  - a barrier's snapshot at its full, unshared size: every page of every column.
  - S1: the commit contracts the transaction's litestl vectors, which have no capacity
    getter, so their sizes are their heap. Undo keeps the value; redo keeps the larger of
    the old and the new.
  - S1: a pool entry's size is an estimate, `KindOps::entry_bytes`. litestl's pools don't
    account heap per entry, so it is the node plus twice the serialized payload.
- **Barrier snapshots drop their `geom` store copy**, since undo never uses it. S1 moves the
  live store out while it copies the complex, so the store is never copied.

### 3.3 Adapter (UberTopo, new `source/ubertopo/dcc/`)

- **Implementation.** `EditCommand<C>` implements coredcc's `Command` slots directly. It
  doesn't use `DelegatedUndo`.
- **Block data.** The `ubertopo.Complex` block's data is a heap object holding:
  - the `Complex<C>`;
  - its `Editor<C>`, whose `Complex&` points into the same object;
  - a refcounted **journal cell** (OQ-7): the journal and the adapter state
    (`last_issued`, the exec marker, a "collect next exec" flag). The block data holds the
    strong reference; each `EditCommand` holds a weak one.

  It is a coredcc-owned block type, not a host block, so its data object never moves. Keep
  the type non-movable (review 3, claim 4).
- **Handles.** A handle is a `HistoryBlock` plus `{gen, id}`. Every slot resolves the data
  again.
  - Read `gen` when `commit(&id)` (or the barrier) returns, not at the start of `exec`.
    `LinearHistory::clear()` and `setMemoryBudget` may clear the journal during a drag
    (review 3, finding 5).
- **`exec`:**
  1. Refuse if the exec marker is set, or if `editor.depth() != 0`.
  2. (v3 drained pending releases here. With the journal cell, `discard` releases at once,
     so there is nothing to drain.)
  3. **Top check:** if `top_id() != last_issued`, something committed without a command, so
     clear the journal. Report this in the command's report; it isn't an error.
  4. Run the edit inside `begin()`/`commit(&id)`. Barriers call `rebuild_regions(&id)` or
     `compact(&id)` without `begin()`. A command may make several transactions (anything
     that needs current regions runs a barrier first).
  5. For each `id != 0`, record `{gen, id}` and set `last_issued`. A command with no id
     does nothing on undo and redo.
  6. **Failure.** A failed edit rolls back. If the command had already committed
     transactions, undo them (`undo_expect`, newest first) before returning: coredcc's
     failed-exec path only discards, and never calls `undo` (`executor.cc:602-613`). Return
     a `Status` from the `EditCode` and the `EditReport`. The first commit already dropped
     the journal's redo stack, so the next redo of coredcc's redo side gets
     `NothingToRedo` and clears, as for composites in §3.6. Then set `last_issued` to
     `top_id()` (S4: leaving it at the undone commit made the next exec clear).
  7. **Collect.** After a successful commit, at the end of `exec`, run `collect_geometry`
     if `taken_since_collect()` is past its threshold, or if the "collect next exec" flag
     is set (below). This is the same point where barriers collect, and it keeps to the
     rooting rule. A collect failure after a commit goes in the report; it doesn't fail
     the command.
- **`undo` / `redo`.** Each runs in two passes, so the command's own work is atomic.
  1. **Check every handle** (generation, then `top_id`/`undone_` top) before touching any.
     If one fails, set the sticky error and change nothing.
  2. **Then act.** Undo the handles in reverse, or redo them in order. If a redo fails part
     way, undo the handles already redone, as coredcc's contract requires
     (`executor.h:148`).
  - **Refusals.** `NotOnTop`, `NothingToUndo` and `NothingToRedo` from `*_expect` all clear
    the journal, because nothing older on that complex can be undone any more. The other
    handles then fail by generation.
  - Keep `last_issued` equal to `top_id()` after every undo and redo.
  - Refuse with `FailedPrecondition` if `editor.depth() != 0` in the Committed or Undone
    state (a host left a `begin()` open). The Open/Poisoned exits of §3.4 are the
    exception.
- **`discard`.**
  - Release the handles in the `done_` direction **oldest first**. Newest first finds the
    newest not at the bottom, which clears the journal on ordinary eviction of a
    two-transaction record (`journal.h:178-188`). Undone handles are order-free.
  - **Keep `last_issued` in step:** after a release, `Cleared` sets it to 0, and `Dropped`
    of the id equal to `last_issued` sets it to 0. Otherwise eviction of the last edit
    leaves `last_issued` naming a dropped transaction, and the next `exec` reports a
    phantom uncommanded commit (review 3, finding 7). Don't set it to `top_id()`, which
    would hide a real one.
  - A release that drops a transaction which rooted pool entries sets the "collect next
    exec" flag, so the entries go (goal 4).
  - Release through the command's weak reference to the journal cell, in any block state:
    a release edits only the journal, never the complex, so it doesn't need
    `Library::data`. If the cell is gone (the block was destroyed), there is nothing to
    release. There is no pending-release list (OQ-7, decided 2026-11-29).
- **`byteSize`.** The sum of `txn_bytes` over the handles, saved in the command, so it can
  still answer when the block isn't Live.
- **`foldKey`.** 0.

### 3.4 Interactive commands

The command has four states: Open, Committed, Undone, and Poisoned.

- **`Editor::journal_stale()`** (new, S3): `k.version() != expected_version_`. The editor
  latches `foreign_` across the drag, and a depth-0 rollback over an outside write doesn't
  adopt the version (§10, S1), so this is exact. It replaces the adapter's own version
  comparison at the exits (review 3, findings 1–2): every rollback writes rows back, which
  gives the store a new version even when the content is restored.
- **`exec` (enters Open):** run the checks of §3.3, `begin()` the outer transaction, and
  record the version.
- **Each live update:**
  1. Compare the version with the recorded one. If it differs, something wrote outside
     the editor during the drag. Go to Poisoned, set the sticky error, and stop. A
     Poisoned command never records the version again.
  2. Otherwise run one savepoint: `begin()`, apply the edit from the drag's start, and
     `rollback()` that savepoint on the next update.
  3. Record the version.
  - A failed update rolls back its own savepoint and returns its `Status`. The command
    stays Open with no live savepoint; coredcc doesn't cancel (`executor.cc:932-949`).
- **Every exit from Open or Poisoned that isn't a commit** (`cancel`, and undo or redo
  during the drag, which coredcc turns into `cancel`):
  1. `rollback()` until `depth() == 0`. A single rollback leaves the outer transaction open.
  2. Then, if the command is Poisoned or `journal_stale()`, call `Journal::clear()`, because
     the rollback can't undo an outside write. Don't compare versions: after any live
     update the version differs while content and journal are fine, so that would wipe the
     history on every Esc (review 3, E1).
- **`finishInteractive` (Open → Committed):**
  1. Poisoned, or a version other than the one the last update recorded, fails the slot,
     and coredcc then cancels. (S4: not `journal_stale()`. Inside the open transaction the
     drag's own writes have moved the version from the journal's, so it is always true
     there. It is the right check only at depth 0, as in step 4.)
  2. Commit the live savepoint if there is one (there may be none: no update yet, or the
     last update failed), then the outer transaction with `commit(&id)`.
  3. Assert `depth() == 0`.
  4. Fail only if `id == 0` and (Poisoned or `journal_stale()`). An `id` of 0 with neither
     is a drag that changed nothing (review 3, E2).
- **Sticky errors don't last.** `refuseNested` can take the sticky error during the drag,
  so the adapter relies on its own Poisoned state, not on the sticky error.
- **Committed and Undone** behave as in §3.3.

### 3.5 coredcc change

- An optional `Command` slot, `finishInteractive(ctx) -> Status`, called by
  `CommandExecutor::commit` before the record is pushed. If it fails, the executor cancels
  the command, as it does for a sticky error.
- Optional slots are null in foreign tables and are resolved by name (`iface.h:208-210`,
  architecture §2a). The TS generator needs a `name?` for it, plus a forwarder test.
- It is a coredcc PR through its pre-commit gate, with tests in `tests/command/`.
- S2: a command may declare it whatever its flags, but only `commit` calls it, so in
  practice only for Interactive commands. Whether to refuse it elsewhere is OQ-5.

### 3.6 Failures and what the user sees

| Event | What happens |
|---|---|
| A transaction committed without a command | The next `exec` sees `top_id() != last_issued` and clears. If an undo or redo comes first, its refusal clears. Old handles fail by generation |
| A host calls `editor.undo()`/`redo()` directly | Caught by the top check, or the next refusal, as above |
| A write from outside the editor between commands | The editor notices at its next `begin`, `undo`, `redo` or `collect_geometry` and clears the journal. Until then pass 1 passes, and `undo_expect` returns `JournalStale`, which clears. Either way the handles fail |
| A write from outside during a drag | Poisoned. The command is cancelled, and the journal is cleared after the rollback |
| `LinearHistory::clear()` | The first release of a transaction in the middle clears the journal. The rest are skipped by generation |
| A `NoUndo` or `UndoBarrier` `EditCommand` | coredcc discards the command itself (`executor.cc` `finish`); releasing its transaction above others clears the journal. `NoUndo` keeps the history's redo side, which the commit already dropped from the journal, so a later redo there refuses, as for composites. `UndoBarrier` truncates the redo side and stops undo below it (S4; v4 assumed both purged the history) |
| Budget eviction | Releases at the bottom of `done_` drop exactly those transactions |
| Redo truncation | The journal's redo stack was already dropped at the new commit. The releases are skipped |
| A record discarded while its block is deleted or detached | Released at once through the journal cell (OQ-7) |
| An exec that fails after committing | The command undoes its own transactions before returning. The journal's redo stack is already gone, so a later redo clears |
| A redo mismatch (debug builds) | The editor clears the whole journal. The command fails, and the other handles fail by generation |
| A composite command that fails after an `EditCommand` sub committed | The sub's commit dropped the journal's redo stack, but coredcc kept its redo side. The next redo gets `NothingToRedo` and clears. It is loud, not silent. The same is true of `rerunHead` |
| A block destroyed for good | Slots fail with `FailedPrecondition`; coredcc drops the records |

### 3.7 Rules for hosts

- Only `EditCommand`s write a held complex. Datapaths into it are read-only.
- Collect its geometry store only through `Editor::collect_geometry`.
- A tool that interns a curve or surface before running a command must intern it inside the
  command, or pass its holder as an `extra` root.
- Never run a second `Editor` on a held complex or its journal.
- A provider's `duplicate` gives the copy an empty journal, and runs `collect_geometry` on
  the copy: its store copy holds entries rooted only by the source's journal.
- No `PoolRef` in a command's input or output bag. One reused by `rerunHead` or a later
  command would be held across a collect (review 3, finding 12).
- On load or revert, clear the coredcc history as well as the journal.

## 4. Prerequisite: building UberTopo against coredcc (S0)

- **Optional target.** `ubertopo_dcc` is built only with `UBERTOPO_COREDCC=ON`. As a
  subproject, coredcc needs `COREDCC_BUILD_TESTS=ON` for its tests, which
  `UBERTOPO_COREDCC_TESTS=ON` sets.
- **Where coredcc comes from (OQ-4, decided 2026-11-30).** `UBERTOPO_COREDCC_DIR` names a
  checkout to build against; our local caches set it to the peer `../coredcc`. Left empty,
  CMake clones `UBERTOPO_COREDCC_REPO` at `UBERTOPO_COREDCC_TAG` with FetchContent, without
  coredcc's own litestl submodule. The tag is the coredcc commit UberTopo is tested
  against; move it when UberTopo needs a newer coredcc. (S0 defaulted the directory to
  `../coredcc`.)
- **Include roots (required).**
  - When a host supplies litestl, coredcc sets `SYSTEM ON` on the litestl targets
    (`coredcc/CMakeLists.txt:72-77`).
  - UberTopo's litestl targets export `../..`, which is UberTopo's `source/`, so this would
    hide warnings in every UberTopo target.
  - S0 adds `COREDCC_LITESTL_SYSTEM` to coredcc, and UberTopo sets it `OFF`. This is a
    coredcc PR.
  - With it `OFF`, coredcc's `/W4` translation units print litestl's header warnings: about
    90 distinct sites, none in UberTopo's sources (S0, §10).
- **Target names (found in S0).** Both repos define `bench_bvh`, and CMake refuses the
  duplicate. The same coredcc PR configures coredcc's benchmarks only when coredcc is the
  top-level project.
- **MSVC (found in S0).** coredcc's public headers use `__VA_OPT__`, which MSVC accepts only
  with `/Zc:preprocessor`. coredcc sets that flag `PRIVATE`, so `ubertopo_dcc` adds it to its
  own interface for MSVC.
- **Flags.** coredcc leaves exceptions, RTTI and FP flags to the host
  (`coredcc/CMakeLists.txt:29-33`). UberTopo sets `/fp:precise` and `-ffp-contract=off`, and
  leaves exceptions on. S0 runs coredcc's tests under UberTopo's flags.
- **Versions.** Both repos pin litestl `c88ed58`. coredcc needs CMake 3.25, which UberTopo's
  presets already require.

## 5. Stages

| Stage | Work | Exit criteria |
|---|---|---|
| S0 | `COREDCC_LITESTL_SYSTEM` in coredcc; optional `ubertopo_dcc`; flags (§4) | In `compile_commands.json`, UberTopo's `source/` appears only as `-I`, never as `/external:I` or `-imsvc`; coredcc's tests pass under UberTopo's flags |
| S1 | §3.2: ids and generations, `commit(&id)`, `top_id`, `*_expect`, `release`, the rollback fix, `txn_bytes`, slimmer snapshots | Tests: an id survives undo/redo cycles, barriers included (the `Txn u` path); a no-op commit reports 0; `NotOnTop` leaves the content hash unchanged; releasing in the middle clears, and releasing at the bottom drops exactly one; an outside write followed by a depth-0 rollback, then undo, gives `JournalStale` (review 2's E1 reversed); `txn_bytes` ≥ the bytes of the containers it sums, read from their sizes and capacities, for logs and for barriers |
| S2 | coredcc: `finishInteractive` (§3.5) | coredcc tests, a TS forwarder test, and its gate pass; a PR to coredcc |
| S3 | `EditCommand<C>`, the `ubertopo.Complex` block (OQ-3), the journal cell and its releases (OQ-7), the top check, two-pass undo/redo, collect after commit (§3.3) | Tests in `source/ubertopo/tests/dcc/` against the **oracle** below. Cases: object moves interleaved with complex edits; an uncommanded `rebuild_regions`; an outside write; `clear()`, `NoUndo` and a tiny budget; eviction of a two-transaction record; eviction of the last edit, then an edit (no phantom clear); a record discarded while its block is deleted, then the block restored; a composite command failing after a sub; an exec failing after its first commit |
| S4 | Interactive commands (§3.4); a randomised test | 10,000 random steps against the oracle. A cancelled drag with live updates and no outside write must not clear. Steps include: edits on two complexes and object moves, sub-commands, `NoUndo`/`UndoBarrier`, `revertHead`/`rerunHead`, undo, redo, `clear()`, eviction, block delete/restore/duplicate, drags with cancel and commit, and outside writes during drags. No step leaves an Open command pushed, and `release_misses() == 0` |

**The oracle (v4, review 3 finding 3).** v3's "replay the applied list from the last clear"
accepted any clear, and was wrong after eviction, after a `Dropped` NoUndo, and when a clear
happens inside the step that then commits. v4 uses, per complex:

- **A hash chain.** Each `EditCommand` keeps the content hash before and after it. An undo
  must give its "before", a redo its "after". Replay from a base stays as a periodic
  cross-check, with the base absorbing every command released from the bottom.
- **An expected-clear check.** Each step predicts whether a clear is allowed: an outside
  write, an uncommanded commit, a middle release (`clear()`, `NoUndo`, `UndoBarrier`), a
  refusal, a redo mismatch. Otherwise the generation must not move, and every undo and redo
  that coredcc expects to succeed does.
- **Invariants after every step:**
  - for each journal, the ids in `done_` ∪ `undone_` ∪ `truncated_` equal the handles held
    by live records for that block (catches leaks, claim 5, `truncated_` growth);
  - `release_misses() == 0`;
  - `LinearHistory::validate()` (`executor.cc:447-464`);
  - `memoryUsed()` ≥ the sum of `txn_bytes` over every journal;
  - `editor.depth() == 0` whenever no drag is open.
- A deleted block's hash is read through `clientData()`, since `Library::data` is null.
- Complex blocks in tests carry the Root flag, so the NoUndo Purge's `collect()` doesn't
  sweep them.

## 6. Claims this plan depends on

The v1 and v2 claims, with their results, are in §9. v3 relies on these:

1. Every release of a transaction in the middle of `done_` means nothing below it can be
   undone again, so clearing loses nothing. (The cases listed in §3.2 are all the ways
   coredcc can release out of order. Review 2 enumerated the discard paths.)
2. The editor can tell its own writes from outside writes by recording the version after
   each write helper. Every write the editor makes goes through those helpers. (S1: with the
   check on, all 228 tests pass, `test_edit_random` included, so no editor write is
   missed in what they cover. A missed one would clear the journal at the next commit.)
3. `collect_geometry` at the end of a successful `exec` is safe under the rooting rule, given
   the §3.7 host rule for refs held by tools.
4. A coredcc-owned block's data object never moves while the block exists, so the
   `Editor`'s `Complex&` stays valid.
5. ~~Pending releases are always drained or dropped.~~ Withdrawn in v4: review 3 showed it
   held only eventually, and OQ-7's journal cell removes pending releases. What remains is
   that a weak reference to a destroyed cell means there is nothing left to release.

## 7. Risks

- **A failed undo truncates the redo side of the whole history.** This is coredcc's
  behaviour.
- **Clearing is the fallback for every disagreement,** so a user may lose the undo history
  of one complex more often than they expect. The command report says when it happens.
- **Big barriers count at full size**, so the budget may evict many small records after one
  `rebuild_regions`.
- **S0 and S2 each need a coredcc PR** before S3 can start.

## 8. Open questions

- **OQ-2 (answered 2026-11-30 by `2026-11-30-datapath-undo.md`, OQ-D1):** after a journal
  clear, should coredcc's history also put up a barrier? Yes, lazily: when undo reaches the
  newest record holding the cleared complex's handles, its preflight answers `HistoryLost`
  and `LinearHistory` puts a barrier there.
- **OQ-3 (decided 2026-11-29: review 3's recommendation):** the minimal `ubertopo.Complex`
  block type: its `BlockProvider` slots, and whether it implements `Spatial` (DEC-023) in
  the spike. The decision:
  - required `data` (`clientData()`), `forEachRef` (reports nothing: a complex has no
    RefCells), `destroy` (deletes the data object, and with it the strong reference to the
    journal cell);
  - optional `byteSize` (columns and geom store, not the journal, which commands count;
    without it a deleted complex costs nothing in DeleteBlock accounting,
    `block_commands.cc:232-242`) and `duplicate` (needed by S4's duplicate step,
    `duplicate.cc:117-148`; copy-on-write `Complex`, fresh journal and adapter state, then
    collect);
  - no `serialize`, `queryInterface`, `onWeakTargetLost` or `rekey`;
  - **no `Spatial` in the spike.** No S3/S4 test needs it; it would bring in BVH refit, a
    ChangeBus notice after every exec, undo and redo (`library.h:238-246`), and
    `face_bvh()` flushes editor caches while `Spatial` slots may not change anything
    (`capabilities.h:131`). Its own stage after S4.
- **OQ-4 (decided 2026-11-30):** where coredcc lives. Projects combine coredcc and UberTopo
  themselves, but UberTopo needs coredcc for its own development and tests. So UberTopo
  takes a configured checkout (`UBERTOPO_COREDCC_DIR`), or else clones a pinned commit
  (§4).
- **OQ-5:** whether `finishInteractive` should also exist for non-interactive commands, as a
  general "about to be pushed" hook.
- **OQ-7 (decided 2026-11-29: the journal cell):** releases for a block that isn't Live
  (§3.3 `discard`). The choice was v3's pending list or a refcounted journal cell owned by
  the block data, with a weak reference in each command. The owner chose the cell: it
  releases at once in any block state and removes claim 5.
- **OQ-6:** should coredcc offer a preflight slot, so that a parent with subs on several
  blocks can check them all before undoing any? That would remove the known limit in §1.

## 9. Pressure test record

### Review 1 (2026-11-29, of v1; fresh-context agent; read the code, built nothing)

**v1 claims:**

| # | Claim | Result |
|---|---|---|
| 1 | No library code commits a transaction unless asked | **Survived.** A primitive outside `begin()` commits its own transaction. Silent clears happen in `begin_internal` and `collect_geometry` |
| 2 | Redo can keep the id | **Survived.** It has to be threaded through `run_barrier` too |
| 3 | Dropping the oldest `Txn` is safe | **Survived.** Only lineage queries, which only tests use, lose history |
| 4 | A barrier snapshot is self-contained | **Survived** |
| 5 | Eviction hits each editor's oldest entry | **Broke.** Transactions that no record owns make oldest-only releases miss forever |
| 6 | Undone records are discarded only by whole-redo truncation | **Broke.** Many other paths discard one at a time, and `clear()` goes newest first |
| 7 | coredcc and the editor agree during a drag | **Broke.** `cancel` calls `undo` while the transaction is open, and `commit` has no finishing slot |
| 8 | A deleted, restored block keeps its data | **Survived**, with `HistoryBlock` handles resolved on each call |
| 9 | `txn_bytes` is cheap for barriers | **Broke.** Copy-on-write sharing makes the unique size near 0 at push. Pool entries were uncounted and never collected |

**Unlisted claims that broke:**
- `exec` = `begin`, edit, `commit`: barriers refuse inside a transaction.
- Every commit yields an id: empty, nested and no-op commits don't.
- A refusal leaves things consistent.
- Each command's ids are independent of the others: a parent and its subs on one editor
  can't work.
- The `DelegatedUndo` change is small.
- Ids are unique per journal.

**Changes made in v2:**
- interactive state machine and `finishInteractive`;
- `exec` refuses at depth > 0;
- `commit(&id)`;
- tombstone release;
- the top check;
- process-wide ids;
- `HistoryBlock` handles;
- the no-nesting rule;
- dropped the `DelegatedUndo` change;
- `txn_bytes` as an upper bound, with collect scheduling;
- host rules;
- `COREDCC_LITESTL_SYSTEM=OFF` required.

### Review 2 (2026-11-29, of v2; fresh-context agent; read the code and ran experiments on a fresh build of master)

**Experiments** (scratch program `exp_absorb.cc`, outside the repo):
- **E1:** an outside write during an open transaction is absorbed by the depth-0 `rollback()`. The later `undo()` returns Ok over it.
- **E2:** a commit at depth 2 pushes no `Txn`.
- **E3:** one `rollback()` at depth 2 leaves the outer transaction open.

**v2 mechanisms:**

| Mechanism | Result |
|---|---|
| Tombstone release | **Broke** for `NoUndo`/`UndoBarrier`: released entries on top of unreleased ones are never dropped, so memory is uncounted and unbounded. It also breaks for releases while a block isn't Live (`Library::data` is null) |
| Top check | **Survived** |
| Clear on `NotOnTop` | **Survived, under-specified:** `NothingToUndo`/`NothingToRedo` need the same treatment |
| Process-wide ids and generations | **Survived.** Ids must also be threaded through `undo()`'s `Txn u` |
| `commit(&id)` returning 0 | **Survived**, but a single commit at `finishInteractive` returns 0 at depth 2 (E2). That was a silent no-op undo, and left the complex stuck |
| Interactive state machine | **Broke.** One rollback leaves depth 1 (E3). Exits absorb outside writes (E1). A Poisoned state is needed, because `refuseNested` can take the sticky error |
| Version check during a drag | **Survived as detection.** The response to a detected write was wrong. It doesn't see `k.geom` writes |
| Collect at the next `exec` | **Broke.** It frees refs that a tool holds unrooted, against the rooting rule. LIFO reuse can then make a later edit use the wrong curve. A collect can also unfreeze a frozen complex |
| `txn_bytes` upper bound | **Broke.** Entries rooted by two transactions were counted in neither. The snapshot's `geom` copy wasn't counted. It needs a live scan |
| `HistoryBlock` handles | **Survived for delete/restore.** It broke for `discard` and `byteSize` on blocks that aren't Live. Where the `Editor` lives was unspecified |
| No-nesting rule | **Survived as a rule.** The assertion was unspecified. A parent without a `redo` slot breaks redo. A composite that fails after a sub committed loses redo |

**Other failures:**
- partial undo across complexes, and inside one command with several handles;
- `SetProperty` writes to complex columns act as outside writes;
- `verify_redo` is off in release builds.

**v2 §6 claims:**
1. **Process-wide counter:** survived.
2. **No releases while a drag is open:** the premise is false (`clear()` and
   `setMemoryBudget` are ungated), though the conclusion holds because `run` is Busy.
3. **Middle tombstones cost only memory:** broke; the memory is uncounted and unbounded.
4. **`finishInteractive` fits coredcc's interface rules:** survived.

**Incorrect statements in v2 §2:**
- what `HistoryCall` aborts on;
- that `commit` calls no slot (it calls `byteSize` and the fold slots);
- what the executor's destructor does;
- a discard list that was missing several paths;
- when the budget is enforced.

**Exit criteria that couldn't be measured:**
- S0's warning count (UberTopo has no high warning level);
- S1's `txn_bytes` check and its trivially-true miss count;
- S3's `NoUndo` case;
- S4's undefined oracle.

**Changes made in v3:**
- **Releases:** releasing in the middle of `done_` clears the journal, and there are no
  tombstones; pending releases for blocks that aren't Live.
- **Interactive commands:** exits roll back to depth 0, then compare the version and clear;
  a Poisoned state; `finishInteractive` commits both levels and asserts depth 0.
- **Collect** after a successful commit, plus a host rule for refs held by tools.
- **The editor's `rollback()` fix,** a separate latent bug.
- **Two-pass undo and redo,** with partial redo undone.
- **Refusals:** `NothingTo*` refusals clear.
- **Ids** threaded through `Txn u`; generations drawn from the counter.
- **`txn_bytes`** counts every rooted entry, and is computed once at commit. Snapshots drop
  their `geom` copy.
- **The no-nesting rule** gets a per-block exec marker; a new rule for parents without a
  `redo` slot.
- **Documentation:** where the `Editor` lives; datapaths are read-only; §2 corrected; the
  `verify_redo` note.
- **Exit criteria:** S0 checks `compile_commands.json`; S3 and S4 use a model oracle; S4's
  random steps are extended.

**Reviewer's verdict on v2:** not ready. After its changes 1–6, and specifications for 7–8, it
would be ready for S0–S2, with S3–S4 to start once their exit criteria and oracle are
rewritten. v3 makes all of those changes.

The main author spot-checked these in code:
- the depth-0 rollback adopting the version (`editor_impl_txn.h:261`);
- `NoUndo`/`UndoBarrier` discarding at once (`executor.cc:623-627`);
- `Library::data` returning null for blocks that aren't Live (`library.cc:340-348`);
- barriers collecting after commit (`editor_impl_face.h:697-701`);
- `verify_redo` off under `NDEBUG` (`editor.h:79-83`);
- the rooting rule (`pool_store.h:14-17`);
- redo without a `redo` slot running `exec` again (`executor.cc:181-189`).

### Review 3 (2026-11-29, of v3 §3.3–§3.7 and S3–S4; fresh-context agent; read the code and ran experiments)

Against UberTopo `c541e05` and coredcc `f7c4176` (`bd28734` plus docs). A scratch program
linked against a fresh build; no tracked file touched.

- **Experiments:**
  - **E1:** one live update, then a cancel to depth 0. The version differs from the
    recorded one, the content hash is restored, and `undo_expect` of the previous edit is
    still Ok.
  - **E2:** the last live update fails (`DeadElement`), then the outer commit: id 0, hash
    unchanged, version different.
  - **E3:** the journal is cleared during a drag. A handle with the generation read at
    `exec` gets `Dropped` but counts a miss.
- **Findings and what v4 does:**
  1. *Blocking for S4.* §3.4's exit compared versions, so every cancelled drag cleared the
     journal (E1): rollbacks write rows back and versions are never reused
     (`paged_store.h:110-117`). → `Editor::journal_stale()`.
  2. *Blocking for S4.* "`id` 0 but the complex changed" can't be judged by version (E2).
     → fail only with Poisoned or `journal_stale()`; absent savepoints and failed updates
     specified.
  3. The oracle accepted any clear, and was wrong after eviction, a `Dropped` NoUndo and a
     clear inside a committing step. → hash chain, expected-clear check, ownership and
     history invariants (§5).
  4. A failed exec after a commit left the transaction applied: coredcc's failed-exec path
     never calls `undo` (`executor.cc:602-613`). → exec undoes its own commits.
  5. The handle's generation was read at `exec`; `clear()`/`setMemoryBudget` can clear
     during a drag (`executor.cc:426-440`, E3). → read it at commit.
  6. Releasing a command's handles newest first clears on ordinary eviction. → oldest
     first.
  7. `last_issued` named evicted transactions, giving phantom uncommanded commits. → reset
     on `Cleared` and on `Dropped` of it.
  8. Pending releases can stay forever for a restored, never-edited block; `get()` is null
     for Doomed blocks too. → fixes listed; the journal cell is OQ-7.
  9. Collecting only on the intern threshold can keep released entries forever. → a
     "collect next exec" flag.
  10. §3.6's "fail by generation, with no editor call" was inaccurate. → reworded.
  11. Undo/redo at depth ≠ 0 outside a drag was unspecified. → `FailedPrecondition`.
  12. *Question:* `PoolRef`s in bags are held across a collect. → §3.7 forbids them.
- **Found sound:** claim 1 for LinearHistory (every release path checked); claim 3 under
  §3.7; claim 4; §3.4's Poisoned rationale (`refuseNested` takes the sticky error first);
  every exit reaches `undo`; `byteSize` re-measured after undo and redo.
- **§11 points:** the stale-but-not-cleared journal is real for S4 (fixed by finding 1's
  exit clear); estimated `entry_bytes` is not a correctness issue, but over-counts (below);
  `truncated_` is harmless under coredcc but grows without bound outside it; OQ-3 must be
  decided before S3.
- **Verdict:** S3 can start after findings 4–7 and 9, decisions on OQ-3 and OQ-7, and the
  new oracle. S4 could not start as v3 wrote it; v4's §3.4 is the fix.

## 10. Implementation record

### S0 (2026-11-29)

- **coredcc** (PR #1, merged to coredcc master as `3726e96`):
  - `COREDCC_LITESTL_SYSTEM`, default `ON`, around the loop that marks litestl's targets
    `SYSTEM`;
  - `tests/bench` only when coredcc is the top-level project;
  - `docs/embedding.md`: both, and the `/Zc:preprocessor` requirement for MSVC hosts.
- **UberTopo:** `UBERTOPO_COREDCC`, `UBERTOPO_COREDCC_DIR` and `UBERTOPO_COREDCC_TESTS` in the
  root `CMakeLists.txt`; an `INTERFACE` target `ubertopo_dcc`; a build check,
  `tests/dcc/test_dcc_build.cc`; `docs/building.md`.
- **Exit criteria:**
  - `compile_commands.json`, clang-cl and MSVC: UberTopo's `source/` appears 2,995 times as
    `-I` and never as `-imsvc` or `/external:I`. The only system include directory is
    coredcc's own `tests/support`.
  - The check can fail: configured with `COREDCC_LITESTL_SYSTEM=ON`, `source/` appears 1,221
    times as `-imsvc`.
  - Every coredcc translation unit has `/fp:precise` and `/EHsc`, and none has
    `_HAS_EXCEPTIONS=0`.
  - Tests: 228 of 228 pass with clang-cl and with MSVC, both Release. That is UberTopo's 62,
    the new build check, and coredcc's tests.

### S1 (2026-11-29)

- **Code:**
  - `journal.h`: `Txn::id` and `Txn::bytes`; `next_journal_id()`; the journal's
    generation, `top_id`, `redo_top_id`, `txn_bytes`, `release`, `release_misses`;
    `for_each_txn_ref`, which `JournalRoots` and `txn_bytes_of` share.
  - `editor.h`, `editor_impl_txn.h`, `editor_impl_face.h`: `commit(&id)`,
    `rebuild_regions(&id)`, `compact(&id)`; `undo_expect` and `redo_expect`; ids threaded
    through `Txn u`, `commit_internal(true)` and `run_barrier`; the outside-write check;
    `txn_bytes_of`; the slimmer snapshot.
  - `EditCode::NotOnTop`.
  - `curves/`: `KindOps::entry_bytes` for all nine kinds, `curves::entry_bytes`.
- **Where the code differs from v3** (all marked "S1" in §3.2):
  - `release` takes the generation as well as the id. Without it the journal can't tell an
    id of an older generation from one it never issued.
  - An undone release takes the undone transactions that would be redone after it.
  - The rollback fix compares before each write, not only at the final rollback.
  - It doesn't adopt the version, instead of clearing at once, and it covers `commit` too.
  - Pool entry sizes are estimates.
- **Exit criteria:** `tests/test_edit_txn_ids.cc`, for `double` and `Lattice`:
  - ids survive three undo/redo cycles of two transactions and two barriers;
  - an empty commit, a nested commit, a compact with nothing to do, a commit without a
    transaction and an editor without a journal all report 0;
  - `NotOnTop` leaves the content hash, the counts and the top unchanged, for undo and redo;
    the stale check comes first;
  - releasing at the bottom drops exactly one; releasing in the middle clears; undone
    releases; truncated ids; each kind of miss;
  - an outside write and then a depth-0 rollback, then `undo`, gives `JournalStale`. This
    holds in four orders: the write before the edit, after it, under a nested savepoint, and
    with no edit. Through `commit` it holds too, and `commit(&id)` reports 0;
  - `txn_bytes` ≥ the containers' bytes for a vertex, a split, a barrier (whose snapshot has
    no pools) and a curve assignment, whose arc entry is counted as well.
- **The tests can fail:** each mutant was caught.
  - No outside-write detection: the rollback and commit cases fail.
  - Detection only at rollback and commit: the "write, then edit" and nested cases fail.
  - `Txn u` without its id: the cycle and release cases fail.
- **Results:**
  - clang-cl Release with coredcc: 229 of 229 pass (UberTopo, the dcc build check, the new
    test, coredcc).
  - clang-cl Debug, where `verify_redo` and assertions are on: 63 of 63 UberTopo tests pass.
  - One run had `test_edit_bvh` fail its `rounds > 0` check while a Debug build used every
    core. It passed in ten runs alone (docs/debugging.md).
- **For S3:**
  - After a depth-0 rollback or commit over an outside write, the journal is stale but not
    yet cleared, so its generation hasn't moved. §3.4's exits, which "clear the journal",
    should call `Journal::clear()` themselves rather than rely on the editor.
  - `finishInteractive`'s "id 0 but the complex changed" case now also covers a commit that
    saw an outside write.

### S2 (2026-11-29)

- **coredcc** (PR #2, merged to coredcc master as `bd28734`):
  - `command.h`: the optional slot `finishInteractive(ctx) -> Status`, with
    `hasFinishInteractive()`.
  - `executor.cc`: `commit` calls it, after the live-phase sticky-error check and before the
    record is pushed, under a slot scope and with the command's bags. A failure, or a
    sticky error it leaves, cancels the command and returns the error, with the slot's
    message in it.
  - TS (`bind/ts/index.ts`): `ScriptCommand.finishInteractive?`, the adapter's forwarder,
    and the slot listed only when the class has the method; a field is refused, as for
    `redo`. The C++ foreign path needed no change: optional slots resolve by name.
  - Docs: the architecture's interactive-commands section.
- **Tests:**
  - `tests/command/test_command_finish.cc`: called once, before the push, with the bags;
    `byteSize` comes after it; undo and redo don't call it. A returned error and a sticky
    error each cancel (`finish;undo;discard;`), push nothing, and leave the executor
    usable. Cancel, undo during the drag and a live-phase sticky error don't call it.
    `run` from inside it is refused. A command without the slot commits as before.
  - `tests/bind/test_bind_foreign.cc`: a script command with the slot, through the fake
    host; one without it.
  - `tests/wasm/ui.test.ts` (the TS forwarder): called at commit before the push; a
    `ScriptError` cancels with its code; cancel doesn't call it; a field is refused.
  - A mutant whose `commit` skips the slot fails 20 checks of `test_command_finish`.
- **Gates:** coredcc's pre-commit gate passes on both branches, 173 tests on this one
  (`spike_napi` runs the TS suites) and 172 on `litestl-system-option`.
- **Found while testing:** inside a TS slot, the `ctx` argument is the slot's, not the
  session's, so the test app's `hostOf(ctx)` fails there. The test uses the session's.

### S3 (2026-11-29)

- **Prerequisites (§11), first commit:**
  - `Journal::track_releases(bool)`, off by default; `truncated_ids()` for the ownership
    invariant. The adapter's journal cell turns it on.
  - `txn_bytes_of` skips a pool entry whose ref is the same in a captured element and in
    that element's live row, and, for a barrier, one the live complex holds. Old and new
    refs of a changed element both still count. Test: an attribute edit on an edge with a
    curve costs the same as one on an edge without; a mutant without the skip fails it.
  - The large-surface bench is not written yet. It belongs with S4's budget tests.
- **New code, `source/ubertopo/dcc/`:**
  - `complex_block.h`: `JournalCell<C>`, `ComplexBlock<C>` (the complex, the strong
    reference to its cell, and the editor; non-copyable and non-movable),
    `ComplexProvider<C>` (`data`, `forEachRef`, `destroy`, `byteSize`),
    `register_complex_type<C>` (registers the `ubertopo` client too, which
    `BlockTypeRegistry::add` requires), `create_complex_block`, `complex_bytes`.
  - `edit_command.h`: `EditSession<C>` (`txn(label, fn)`, `rebuild_regions()`,
    `compact()`, each recording `{generation now, id}`) and the CRTP base
    `EditCommand<C, Self>`, with the slots bound by `UBERTOPO_BIND_EDIT_COMMAND`. A
    concrete command supplies `kLabel`, `target(ctx)` (usually `block_input`, the
    `block` pointer input as coredcc's block commands read it) and `edit(session, ctx)`.
  - `Editor::journal_stale()`.
- **Where the code differs from §3.3:**
  - **`collect_next` is set on every `Dropped` or `Cleared` release,** not only on one
    that dropped a transaction rooting pool entries. The journal doesn't expose a
    transaction's refs by id, and an extra collect costs only time.
  - **The collect threshold** is `JournalCell::collect_threshold`, 256 slots of
    `PoolStore::taken_since_collect()`.
  - **A `journal_stale()` found by undo or redo pass 1** counts as a refusal: the
    adapter clears the journal at once, rather than leaving it to the editor.
  - **`duplicate` is not written yet.** OQ-3 includes it, but only S4's duplicate step
    uses it, so it comes with S4.
  - **Reading the generation at commit** (finding 5) is in the code, but no S3 test can
    clear the journal between exec and commit: that needs a drag (S4).
- **Tests:** `source/ubertopo/tests/dcc/test_dcc_commands.cc`, nine cases against the v4
  oracle: object moves interleaved with edits on two complexes; an uncommanded
  `rebuild_regions`; an outside write; `clear()`, `NoUndo` alone and above an edit, and
  a tiny budget evicting a three-transaction record; eviction of the last edit by a
  move, then an edit; a record evicted while its block is deleted, then the block
  restored; redo truncation of a deleted and restored block's records; a composite
  failing after its EditCommand sub; an exec failing after two commits; nesting.
- **Mutants, each caught:** releases newest first (4 failed checks); no `last_issued`
  reset (3); a failed exec keeping its commits (3); no top check (3).
- **Found while testing:** adding a column to a complex counts as an outside write, so a
  test must add its columns before the editor runs (`docs/debugging.md`).

### S4 (2026-11-30)

- **New code:**
  - `EditCommand` takes `static constexpr bool kInteractive` and binds with
    `UBERTOPO_BIND_INTERACTIVE_EDIT_COMMAND`. Its exec opens the outer transaction. The tool
    calls `update(ctx, fn)` on the command through `CommandExecutor::updateInteractive`
    for each live update. `finishInteractive` commits. coredcc's cancel (undo, then
    discard) goes through `cancel_drag`, which rolls back to depth 0 and clears the
    journal only if the drag was poisoned or the journal is stale. States: New, Open,
    Poisoned, Done, Undone, Cancelled. `JournalCell::clears.drag` counts poisoned cancels.
  - `ComplexProvider::duplicate`: a copy of the complex with an empty journal, its
    geometry store collected (§3.7).
  - `bench_txn_bytes` (not in ctest), the large-surface bench of §11. Results below.
- **Bugs the random test found in S3's code** (each fixed, each with a mutant):
  - an exec that failed after committing left `last_issued` at its undone commit, so the
    next exec saw a phantom uncommanded commit and cleared;
  - an exec that committed nothing ran the collect after its resync, and the collect
    cleared a journal an outside write had made stale, again leaving `last_issued` stale;
  - undo and redo of a command with no transactions refused on a stale journal. §3.3 says
    such a command does nothing, so pass 1 now checks nothing for it.
- **Where the code differs from §3.4:** `finishInteractive` step 1 checks the drag's
  recorded version, not `journal_stale()` (amended above).
- **Where coredcc differs from §3.6:** NoUndo and UndoBarrier don't purge the history
  (amended above).
- **Tests:**
  - `test_dcc_commands.cc` adds five cases: a cancelled drag (by cancel, and by undo) with
    live updates, some failing, doesn't clear; a committed drag undoes and redoes along the
    hash chain, and a drag with no update commits nothing; an outside write before the
    first, a middle or after the last update poisons the drag, which then fails to commit
    and clears only its own complex; `LinearHistory::clear()` mid-drag, where the handle
    takes the generation at commit (review 3, finding 5); duplicate.
  - `test_dcc_random.cc` (label `long`): four seeds of 10,000 steps over 19 kinds of step:
    edits, three-transaction edits that may fail, object moves, a two-block composite that
    may fail, NoUndo, UndoBarrier, undo, redo, `revertHead`, `rerunHead`,
    `LinearHistory::clear()`, eviction, delete, duplicate, drags (committed, cancelled or
    undone; with failing updates, outside writes and mid-drag clears), outside writes,
    uncommanded commits, nesting, and a composite failing after its sub. About 1,400 undos
    and redos per seed are required to succeed. Each seed takes under a second.
  - The oracle (§5) as written, with what the test taught it:
    - a clear is allowed only in a step that allows it, on the complex it names: a failed
      undo or redo clears its own commands' complexes; NoUndo and UndoBarrier clear their
      own; a poisoned drag must clear its own; `LinearHistory::clear()`, a mid-drag
      clear, and a failed `revertHead`/`rerunHead` allow any;
    - an outside write or an uncommanded commit, or a NoUndo or UndoBarrier edit, breaks
      the hash chain of older commands with no transactions on that complex, which undo
      nothing. The oracle counts these writes per complex, and each command records the
      count at exec;
    - an uncommanded commit's transaction stays in the journal, unowned, until it clears;
    - the periodic replay cross-check of §5 is not written: the hash chain and the
      ownership invariant caught every bug above.
- **Mutants:** each is caught by at least one of the two programs (failed checks:
  commands / random; the random test stops a seed after 20):
  - S3's four: releases newest first 4 / 84; no `last_issued` reset on release 3 / 84; a
    failed exec keeping its commits 3 / 84; no top check 3 / 0;
  - the three S4 fixes reverted: `last_issued` stale after a failed exec 0 / 84; no
    resync after the collect 0 / 2; a command with no transactions checking staleness
    0 / 12;
  - §3.4: every cancel clears 4 / 84; a poisoned cancel keeps the journal 6 / 84; a cancel
    that rolls back once 8 / 92; an update that ignores outside writes 2 / 0.
  - The random test misses two, for known reasons. Its oracle allows a clear on a complex
    with an uncommanded commit, so a missing top check only clears later. And
    `finishInteractive`'s version check catches what a blind update misses.
- **The large-surface bench** (`bench_txn_bytes`, the 4 x 4 terrain sheet with every face
  on one heightfield of n x n samples, clang-cl Release):

  | n | surface | attribute edit on a surfaced face | clearing a face's surface | barrier |
  |---|---|---|---|---|
  | 21 | 0.01 MB | 1,162 B | 1.29x the surface | 1.62 MB |
  | 129 | 0.27 MB | 1,162 B | 1.01x | 1.62 MB |
  | 513 | 4.21 MB | 1,162 B | 1.00x | 1.62 MB |
  | 1025 | 16.81 MB | 1,162 B | 1.00x | 1.62 MB |

  - The S3 prep fix holds: an edit that keeps a face's surface charges nothing for it, and
    one that changes the ref charges the surface once. A barrier doesn't charge the
    surface the live complex holds.
  - Commit time doesn't grow with the surface: about 9.5 ms per attribute edit with
    `ValidateMode::Local`, about 23 ms with `Full`, at every n. That rules out review 3's
    worry about serialising the payload per commit.
  - **Found:** `ComplexBlock`'s editor uses the default `EditorOptions`, so
    `ValidateMode::Full`, a global validate after every primitive. A host block should
    probably take `Local` or `OnCommit`. The fixed 9.5 ms under `Local` on a 16-face
    complex is also worth a profile. Neither is an undo question; both are left for the
    `Spatial` stage or a host integration.

## 11. What's next (was: what blocks S4)

- S0–S4 are done. Still open: OQ-5 (refuse
  `finishInteractive` outside Interactive commands), and the `Spatial` stage (OQ-3). OQ-4
  is decided (§4). OQ-2 and OQ-6 are answered by `2026-11-30-datapath-undo.md`.
- The earlier records, kept below:

- **For S4, from S3:** ~~`duplicate` on the provider (OQ-3), the large-surface bench before
  the budget tests, and a test that reads the generation at commit (a clear during a
  drag)~~: done in S4.
- The S3 record, kept below:

- ~~The two coredcc branches~~: done. Both are merged (coredcc PRs #1 and #2, master
  `bd28734`). With `UBERTOPO_COREDCC_DIR` at the default `../coredcc` on that commit, the
  clang-cl Release dcc build passes 230/230, `test_command_finish` included.
- ~~The third review~~: done (§9, review 3); v4 applies it. Still open before S3:
  - ~~Owner decisions~~: done 2026-11-29. OQ-3 takes review 3's minimal block type, with
    `Spatial` in its own stage after S4; OQ-7 takes the journal cell (§8).
  - **`entry_bytes` over-counts** (review 3): every capture of a row roots every ref in it
    (`editor_impl_txn.h:830-840`), a shared entry counts in every transaction that roots
    it, and `pool_entry_bytes` serialises the whole payload per commit (`curve.h:107-117`).
    Each face edit on a large heightfield or drape surface charges about twice its size.
    Before S4's budget tests: charge only entries whose ref differs between the capture and
    the live row at commit, and add a bench with a large surface.
  - **`truncated_`:** make tracking opt-in (`Journal::track_releases(true)`, set by the
    adapter), so a journal outside coredcc doesn't grow by 8 bytes per truncated
    transaction. Its `std::find` is O(n).
- The S0–S2 points that review 3 assessed:
  - After a depth-0 rollback or commit over an outside write, the journal is stale but
    not yet cleared, so its generation hasn't moved (§10, S1). §3.4's exits should call
    `Journal::clear()` themselves.
  - Pool entry sizes are estimates. If the budget must be exact, litestl's pools need
    per-entry heap accounting.
  - `truncated_` keeps 8 bytes per truncated redo transaction until it is released, which
    a journal outside coredcc never does.
  - OQ-3 (the minimal `ubertopo.Complex` block type) is still open, and S3 needs it.
