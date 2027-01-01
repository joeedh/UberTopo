# Debugging: coredcc integration (dcc/)

Part of [the debugging guide](../debugging.md): commands, scripts, complex blocks, undo, serialisation, Spatial and Scene.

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

## Undo says it worked, but the command's change is still there

- **Symptom:** a C++ plugin's command wrote to the complex directly inside `EditSession::txn`. Its undo
  succeeded, without a notice, and changed nothing. The complex was invalid afterwards.
- **Cause:** a transaction with a write from outside the editor isn't put in the journal, and its commit gives
  id 0. `EditSession` took id 0 for "nothing changed", so the command held no transaction, and undoing
  a command without transactions does nothing. The same happened when only one of several transactions was
  affected, or when the write came before the first: with an empty journal, the next `begin` adopted the write.
- **Fix:** `EditCommand::exec` asks the editor whether it noticed an outside write during the run
  (`Editor::outside_writes()`, `journal_stale()`). If so, `checkUndo` and `checkRedo` answer HistoryLost, and
  `undo` and `redo` refuse. Writes from before the run are accepted at its start, so they don't count.
- **Why the command isn't refused:** a rollback restores the rows that the editor captured before it wrote
  them. An outside write to any other row would stay, under an error that suggests that nothing was done.
- **Technique:** `journal_stale()` after the last transaction isn't enough, because the next `begin` clears it.
  `tests/dcc/test_dcc_outside_writes.cc` runs lists of steps with the write in each place.

## A damaged complex stream crashes in build_caches when read without validation

- **Symptom:** a fuzz of `topo::read` with hashes off crashed (heap-buffer-overflow, then an access violation) in `build_caches` (`freeze.cc`), walking shells or counting edges per vertex.
- **Cause:** `topo::read` trusts its input past the hashes: a frozen stream builds the freeze caches over links nothing has checked. With hashes off, damaged links get that far. Separately, the validator checks shells only when regions are current, so a stream that is frozen with dirty regions (which `freeze()` never makes) reaches `build_caches` with unchecked shells even when validating.
- **Fix / technique:** read untrusted bytes with `ReadOptions::validate` (`deserialize` does), which validates before the caches and refuses frozen with dirty regions. Never read a damaged stream with validation off, not even in a test; count validation refusals from the error message instead. Locate such crashes with the MSVC ASan build (`-DUT_SANITIZE=address` with `cl`), run through `configureEnv.mjs` with a Windows path to the exe.

## loadLibrary fails with "the library already has records" in a dcc test

- **Symptom:** a test that saves a library and loads it into a fresh `Rig` gets `loadLibrary: the library already has records`.
- **Cause:** a load needs a library with no records, and the test `Rig` (`tests/dcc/dcc_rig.h`) makes two complex blocks in its constructor.
- **Fix / technique:** load into a second `cd::Library` on the same runtime (`Loaded` in `test_dcc_serialize.cc`).

## A tiny complex needs about 1 MB of load limits after the read budget

- **Symptom:** with `attr::ReadBudget` wired into `deserialize`, a document with a four-vertex complex needed a `LoadLimits::maxBytes` of about 1.1 MB instead of about 60 KB.
- **Cause:** the column writer emits runs shorter than `kRunMin` (8) as Dense runs, so nearly every column of a small group has one Dense run, and the reader charged each dense page at its full size (4 096 elements: 98 KB for a `double3` column) although the page holds only the group's few live elements.
- **Fix / technique:** charge a dense page by its live elements (`PagedStore::dense_page_bytes(p)`). To see what a read charges, log each `charge_dense` call with the run kind, position and count in `Column::read_data`.

## A vec3 input of NaN never reaches a command

- **Symptom:** a test that a command refuses a NaN point passed through the command's success
  path: the run used the point set before.
- **Cause:** coredcc's `PropertyBag::set` refuses NaN in a vec3 and keeps the old value; it lets
  infinity through.
- **Fix / technique:** check `set`'s status in tests. Refuse what isn't finite in the command anyway,
  for infinity and for values that overflow on their way through a transform.

## A random test fails on clang only, with RadialOrder after a split

- **Symptom:** `test_occupancy_random` failed validation (`RadialOrder` on four edges,
  `ContainerGeometry` on one) on every Linux clang CI job and passed with gcc, MSVC and clang-cl.
  The printed edit counts differed by compiler.
- **Cause:** two things.
  - `split()` called `r.below()` twice in one argument list. The order in which arguments are
    evaluated is up to the compiler (gcc right to left, clang left to right), so each compiler ran
    a different sequence of edits.
  - The test's editor runs with `ValidateMode::None`, and `split_face` leaves a chord that touches
    the face's own loop or leaves the face to validation (plan P3 §3.4). Clang's sequence asked for
    a chord through another vertex of the loop, which the editor accepted.
- **Fix / technique:** draw random values in separate statements. A test that edits without
  validation must check what the editor leaves to validation: `split()` now validates the two
  children with `validate_local` in a transaction and rolls back a bad split. To find the first
  bad edit, validate globally after every step and print the seed and step; reproduce a Linux
  clang failure in WSL with `cmake --preset clang-rel`.

## One small edit takes seconds on a large complex

- **Symptom:** through a coredcc block, setting one face's `weight` on a cylinder with 1,000 sides took 0.4 s, and
  35 s with 10,000. Triangulating the same complex took 0.2 s.
- **Cause:** the block's `Editor` ran with `EditorOptions`' default, `ValidateMode::Full`: the whole complex is validated
  after every primitive. The self-intersection check of a face tests every pair of its sides, so it is quadratic.
- **Fix / technique:** `ComplexBlock` now uses `ValidateMode::Local`. Anything that makes its own `Editor` outside a test
  must choose a mode. To see where an edit's time goes, repeat it with `ValidateMode::None`: the difference is
  validation. Debug builds also hash the whole complex at every commit (`verify_redo`), so time a release build.
- **Why `Local` and not `OnCommit` for a block:** an interactive drag keeps one outer transaction open
  for its whole length. `OnCommit` would check nothing until the drag ends, then fail its commit and lose
  the whole drag. `Local` refuses the bad update and leaves the drag open.
- Suppose **a complex is already invalid somewhere.** Users can now edit other parts of that complex. Reading a file checks
  its topology, not its geometry, so call `validate(k, ValidateLevel::Global)` where that matters.

## A command with an optional pointer input or output is refused before it runs

- **Symptom:** `'ubertopo.complex.clearance' needs input 'faceA'` when no face was given, or `left its output
  'faceA' unset, and it isn't Optional and has no default` after `exec` returned ok.
- **Cause:** coredcc requires every command input and output that has no explicit default. A pointer can't
  take a null default, so "no face" has to be declared.
- **Fix / technique:** add `.access(PropAccess::Optional)` (it ORs into the flags, so it can follow
  `NotRemembered`). In `exec`, test `isUndefined()` before `tryPointer()`; a test reading the output does the
  same.

## A script's command gets an input from the call before

- **Symptom:** a script's `ubertopo.complex.make` without ids gave a complex the keys of the one made before it
  (`addBox` passes explicit ids), or was refused with "vertIds has 8 ids for 12 vertices"; a make without a
  `location` put its object where the last one went (forgedcc's script geometry plan, stage 4).
- **Cause:** coredcc's TS `run` (and `invoke`) fills every input a call doesn't give from the command's last
  successful run (`LastUsedStore`), and remembers every input but Pointers, Collections and NotRemembered ones.
  Optional inputs are remembered too.
- **Fix / technique:** mark a command's inputs `PropAccess::NotRemembered`, except for inputs that the command
  should remember (a tool's settings in a UI). To check, run the command once and ask `rt.ext<LastUsedStore>().get(def, name)` for each
  input (`test_dcc_make`, `test_dcc_positions`). A native test that runs through `CommandExecutor::run` doesn't
  apply the store, so it never shows the symptom.

## The dcc rig reports "commands hold 0 ids, the journal N"

- **Symptom:** `Rig::check` fails with `held == in_j` after a new EditCommand ran successfully.
- **Cause:** the rig finds a command's journal handles by trying each command type it knows
  (`tests/dcc/dcc_rig.h`), and the new one isn't listed, so its transactions look unowned. Its probe lookup for
  undo and redo hashes is a second such list.
- **Fix / technique:** add the type to both lists (`take(cmd.as<...>())` and the `occ` chain), and to
  `random/world.h`'s `expect_rec` if the random test runs it.

## Ids read back from a command's Bytes name nothing

- **Symptom:** a test reads `vertIds` from a command's output and `find_id` finds none of them, though the
  command's own checks pass and the complex holds the new elements. Printed side by side, each id has its two
  halves swapped.
- **Cause:** `PersistentId` is `litestl::util::Hash128`, which declares `lo` before `hi`. Aggregate
  initialization, `PersistentId{a, b}`, sets `lo = a`, so `{get_u64_be(d), get_u64_be(d + 8)}` puts the
  high word into `lo`. Ids cross the binding high word first (forgedcc's script geometry plan §3.2).
- **Fix / technique:** set `id.hi` and `id.lo` by name when reading ids from bytes. Check an output's ids
  with `find_id`, not only by comparing two runs' bytes: both runs read them wrong in the same way.

## Complex's Spatial bounds are offset by the tile origin

- **Symptom:** a complex made with `core.object.new` shows in the scene off by its tile origin;
  its bounds, picks and nearest hits do not line up with the viewport or with forgedcc's meshes.
- **Cause:** complex positions are tile-local and UberTopo never adds the frame origin. Only the
  object's transform carries it, and `core.object.new` leaves `location` at zero.
- **Fix / technique:** make the object with `ubertopo.complex.newObject`, which sets `location` to
  the origin, or set `location` by hand. `test_new_object` (`test_dcc_spatial`) uses an origin of
  (1000, -2000, 30); a mutant that drops the origin fails 7 checks.

## A kept Spatial face is stale after only an edge's range changes

- **Symptom:** after an arc's `.e.range` was halved with no vertex moving, the samples and T(f) of its
  faces were the old ones.
- **Cause:** the face key left out the flattening of its loop edges, so the key did not change.
- **Fix / technique:** the face key includes each loop edge's entry `gen`, which a new flattening
  bumps. Test: halve an arc's range, then undo it, and check every kept entry against a fresh skeleton
  (`entries_fresh` in `spatial_check.h`).

## Scene does not follow a complex after a live update or a refused undo or redo

- **Symptom:** an object's bounds in coredcc's scene stayed at the old place during a live drag, or after
  an undo or redo that was refused partway. Incremental evaluation never re-read the complex.
- **Cause:** EditCommand changed the complex without a ChangeBus notice on four exits: `update()`,
  exec's failure after a partial take-back, undo's refusal in pass 2, and redo's refusal after a
  partial redo. The evaluator drops its kept box only on a notice.
- **Fix / technique:** notify the block on every exit of exec, undo, redo and `update()` once the
  block is resolved. Mutant to check: `update()` without its notice. Found by a fresh-context review
  of the plan, not by a failing test.

## A Spatial refill costs about 1.5 s after a curve is made

- **Symptom:** a vertex drag on the daylit road is fast, but an edit that makes a new curve or surface
  (a curve edit, splitting a curved edge) costs a full refill of about 1.6 s on the next query.
- **Cause:** interning a new curve or surface moves `k.geom`'s pool version, which drops every kept
  entry of the Spatial cache. The pool version also moves on any intern miss.
- **Fix / technique:** not built. The planned fix is a collect counter on litestl's `PoolStore`, so
  that only a collect that frees something drops the kept entries. Tracked in todos.md under Complex
  Spatial.

## No node type of the procedural graphs is registered after an op is added

- **Symptom:** `test_dcc_proc_shapes` prints "-1 inputs, -1 outputs, -1 parameters" for every op, then "no graph kind 'ubertopo.procedural'".
  The first line that matters is further down: `node type 'proc.shape.twist': the name 'length' is reserved`.
- **Cause:** coredcc refuses a node type with a socket or parameter called `length` or `active`, and one refused type stops all of them.
  UberTopo's op table takes these names, so tests without coredcc passed.
- **Fix / technique:** give the input another name, such as `extent`. `test_shape_all_ops` checks the names of all ops now, without coredcc.

## A test with many small documents ends without a word on Windows

- **Symptom:** `test_dcc_proc_generated_row_keys` printed nothing. Its exit code was 127 in Git Bash and 0xC00000FD (stack overflow) in
  PowerShell, after `ProcOps` and the output of a block had grown by a few bytes.
- **Cause:** the compiler had put the test's functions into its `main`, so all of their documents were on the stack at once. Each `Doc` had an
  empty `ProcOps` of 15 kB, since the vectors in an op table keep their first four ops and types in place. The test was a few kB below the 1 MB that
  a Windows program gets.
- **Fix / technique:** `Doc` keeps its own `ProcOps` on the heap. To tell such a limit from an endless recursion, copy the program and
  give the copy a slightly larger stack with `editbin /STACK:1100000`.

## rerunHead says that there is no command to run again, or loses inputs of the last run

- **Symptom:** `rerunHead: no command to re-run (or one was undone since)` right after a command that worked. Or the run succeeds, but with other inputs than before.
- **Cause:** after an undo or a redo, coredcc has no last command, also if the redo brought the command back. And `rerunHead()` takes the whole set of inputs.
  Only `rerunLast()` in TypeScript adds those of the last run to the ones that are given.
- **Fix / technique:** run the command anew after an undo or a redo. In C++ give `rerunHead()` all inputs again.
