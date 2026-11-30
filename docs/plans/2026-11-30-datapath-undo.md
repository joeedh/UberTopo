# Datapath writes into complexes, undo groups, preflight and roll-forward

- **Status:** draft v2, after one fresh-context review (§9). Nothing is implemented. The
  owner has decided every open question that blocks implementation (§8); OQ-D8 waits on the
  deferred D7 stage, and OQ-D10 is for a separate coredcc plan. Sections added after
  review 1 (§3.2.7, §3.3.8 and the OQ-D1 barrier) haven't been reviewed.
- **Date:** 2026-11-30.
- **Builds on:** `2026-11-29-delegated-undo.md` (below "the delegated-undo plan", or "DU"). Its
  S0–S4 are on branch `delegated-undo`. This plan changes some of its rules (§3.1) and answers
  its OQ-6.
- **Verified against:** UberTopo `ea37a7d` (branch `delegated-undo`) and coredcc `a888090`
  (master). Line numbers below are from those commits.
- **Owner decisions (2026-11-30)**, which this plan follows:
  1. Datapath writes into a complex go through an `EditCommand`.
  2. coredcc datapath members get a settable undo behaviour, with a struct- or block-type-level
     default. (v2 keeps only the block-type level, per review 1; §3.2.1.)
  3. Datapath writes may fold into the `EditCommand` at the head of the history.
  4. coredcc gets undo groups (`beginGroup`/`endGroup`).
  5. coredcc gets a preflight slot (`checkUndo`/`checkRedo`, OQ-D5).
  6. A failed undo rolls forward.
  7. One standard for slider drags.
  8. Partial undo across blocks is the motivation for 5 and 6.
  - Later the same day: OQ-D2 (refuse undo in an open group; add `rewindGroup`) and OQ-D6
    (persistent-ID keys) were decided, and OQ-D1 was decided twice: first "keep a refused
    record", then, after review 1, "a lost history becomes an undo barrier" (§8, §3.2.6).

## 1. Goal and scope

**Goal:**
- A complex's members can be written by path (`setValueUndo`), and every such write is undone
  and redone by the complex's journal, never by calling the setter again.
- No datapath write is an outside write or an uncommanded commit, so none clears a complex's
  journal.
- One UI action that writes several blocks can be one undo step (a group).
- An undo or redo either completes, or changes nothing and reports why. The only exception
  is a failure while acting whose roll-forward also fails, and that is reported.

**In scope:**
- coredcc: undo modes for datapath members; the gesture id on records; an interactive write
  slot; undo groups; the preflight slots; roll-forward. Each is a coredcc PR through its
  pre-commit gate (`node tools/gate.mjs pre-commit`, coredcc `CLAUDE.md:39`).
- UberTopo: a minimal datapath struct for `ubertopo.Complex`; setters that write only into an
  open `EditCommand` transaction; a generic set command and a generic drag command; folding;
  preflight in `EditCommand`; ChangeBus notices.

**Not in scope:**
- The full list of complex members (which attributes, which element collections). This plan
  adds enough to test the machinery (§3.3.1).
- A custom `UndoHistory`, and host adaptors (Unreal, Maya).
- TS access to the preflight session (OQ-D4).
- Driven complex members. Drivers don't write through `setValue`: they override values
  through the Library's `OverrideProvider` (`drive/drive.h:44-62`). Whether a complex member
  can be driven is a separate question.
- The journal merge for folds (§3.3.5) is designed here but deferred (stage D7), because the
  recommended drag standard (§3.3.7) doesn't need it.

## 2. How things work today

### coredcc (verified in code)

- **The single write path** is `setValue(ctx, rp, value)` (`resolve.cc:768-803`):
  - Busy while a graph evaluates (`:770`);
  - refuses read-only members, including a per-instance read-only flag from a dynamic hook
    (`:776-780`);
  - widens component and enum-key writes to the whole member (`:785-791`), coerces, and calls
    the member's setter `m.value().set` (`:796`);
  - notifies the ChangeBus (`:798`) and runs the member's update hook (`:799-801`).
- **`setValueUndo`** (`set_property.cc:263-296`):
  - resolves the path for writing;
  - a member with `PropAccess::NoUndo` (`kind.h:97-98`) is set directly (`:270-272`);
  - otherwise it runs `core.property.set` (`SetProperty`). Inside a running command's exec
    that is `runSub`; otherwise `runInstance` (`:291-294`).
- **`SetProperty`** (`set_property.cc:24-234`):
  - stores the canonical `StableRef` and the whole member's old and new values;
  - undo and redo first check the Library (`sameLibrary`, `:64-67`), then write the values back
    through `writeStatus` (`:180-203`). That calls `setValue` (the setter again), or the
    member's `ValueAccessor::save`/`restore` (`struct.h:38-44`), or `Library::writeRef` for a
    block pointer with a cell. The last two bypass the setter;
  - an undo failure sets the sticky error (`:108-114`).
- **Gestures.** `beginGesture` hands out ids (`:298-301`). `SetProperty::foldKey` is the
  canonical ref's hash mixed with the gesture id, 0 without a gesture (`:135-142`).
  `foldFrom` takes the newer value when gesture and ref match (`:143-157`). `cancelGesture`
  calls `revertHead` with a predicate that matches only `SetProperty` records of that gesture
  (`:309-323`).
- **No undo setting per struct or block type.** Undo behaviour is the member def's `NoUndo`
  flag only. `ApiStruct` (`struct.h:205-258`) and `BlockTypeInfo` (`registry.h:75-84`) have no
  such field.
- **Folding** (`executor.cc:288-321`): the history folds a pushed record into its head only
  when `headFoldable_` (nothing undone, redone or popped since the head was pushed), the head
  is above the floor, neither record has subs, both have fold slots, the keys match and are not
  0, the prefixes match, and the head's `foldFrom` accepts. The fold happens at push, after the
  command's `exec` has finished. After a fold the history reads the head's `byteSize` again
  (`:303-305`).
- **Records and subs:**
  - `CommandRecord::undo` (`executor.cc:159-166`) undoes the subs newest first, then the
    parent. It does not look at the sticky error between them, so it carries on after a
    failure. It returns `void`.
  - `CommandRecord::redo` (`:180-214`): with a `redo` slot, it redoes the subs in order, then
    the parent, and on a failure undoes the subs it redid. Without one, it discards the subs
    and runs `exec` again.
  - `redo` passes each slot result through `withSticky` (`:170-178`, used at `:190` and
    `:206`), which takes any pending sticky error as that slot's failure.
- **LinearHistory failures** (`executor.cc:366-415`, documented at `executor.h:182-186`):
  - a failed undo (a new sticky error) drops that record and everything after it;
  - a failed redo drops that record and everything after it too.
- **`UndoHistory`** is an interface for host adaptors (`executor.h:140-170`). The coredcc tree
  has only `LinearHistory` and a test history (`tests/command/test_command_history.cc:246`).
  Host adaptors are described in architecture §6 (`docs/plans/2026-11-19-architecture.md:533-543`)
  but not in this tree, so how they call `CommandRecord::undo` is **unverified**.
- **Interactive commands:**
  - While one is open, `runInstance` is Busy (`executor.cc:676-678`), so `setValueUndo` from a
    widget is refused.
  - `updateInteractive` runs its callback under a slot scope (`:972`), so a `setValueUndo`
    inside it is refused by `refuseNested` (`:522-528`) before the Busy check.
  - `CommandExecutor::undo` and `redo` cancel an open interactive command before any other
    check (`:778-781`, `:799-802`).
- **TS writes.**
  - `writeInteractive` (`bind/ts/run.ts:138`; `bind/run_facades.cc:275-282`) calls a raw
    `setValue` inside `updateInteractive`.
  - The TS `set` and `setValueGesture` go through `setValueUndo` and are allowed only from
    `exec` (`bind/facades.cc:462`).
- **No grouping or checkpoint API** exists in the executor or the history.
- **`Context`** already carries per-call pointers, such as the command's bags
  (`context.h:144-158`). A preflight session can follow the same pattern.

### UberTopo (verified in code)

- **No datapath members.** `register_complex_type` sets no `dataStruct`
  (`complex_block.h:179-182`).
- **`EditSession::txn`** (`edit_command.h:79-96`) runs `begin`, the body, and `commit(&id)`, and
  records `{generation, id}`; `record` sets `last_issued` to the new id (`:125`).
- **`EditCommand::exec`** (`:151-226`) runs the top check (`:166`), and sets
  `JournalCell::in_exec` only around a non-interactive `edit()` (`:188-194`). An interactive
  exec opens the outer transaction and returns (`:175-186`). Between live updates the outer
  transaction stays open (depth 1).
- **Undo pass 1** (`:242-250`) checks every handle at the top of the journal: generation,
  then `j.txn(undo_count - 1 - k).id`. A failure calls `refuse`, which **clears the journal**
  (`refused`, `:535-544`). Redo is the same (`:270-276`).
- **`held()`** (`:517-531`), used by undo and redo, fails when the block isn't Live or a
  transaction is open.
- **`byteSize`** returns `bytes_` (`:389-392`), which `measure` sets in exec, redo and
  `finishInteractive`.
- **`foldKey`** is not bound (`UBERTOPO_BIND_EDIT_COMMAND`, `:580-586`), so `EditCommand`s never
  fold.
- **No ChangeBus notices.** Nothing under `source/ubertopo/` calls the ChangeBus, so datapath
  watchers would not see an `EditCommand`'s exec, undo or redo.
- **A primitive outside `begin()`** commits its own transaction (DU §2), which would be an
  uncommanded commit. `Editor::set_attr` is at `editor.h:241`.
- **Undo checks the top transaction's schema versions** and clears the journal on a mismatch
  (`editor_impl_txn.h:399-407`). Undo pass 1 doesn't check them.
- **A commit refuses a column added inside its transaction** (`SchemaChanged`,
  `editor_impl_txn.h:175-182`).
- **Commit keeps the oldest capture of each row** (`editor_impl_txn.h:198-216`), using a
  `seen` set over `log_.rows`. A merge of two transactions can use the same rule.
- **Releasing an undone transaction** drops it and every undone transaction that would be
  redone after it (`journal.h:190-199`).

## 3. Design

### 3.1 What changes in the delegated-undo plan

- **DU §3.1 and §3.7, "datapaths into a held complex are read-only"**, becomes "writable only
  through an `EditCommand`". `SetProperty` never runs for a complex member, because the block
  type's undo handler replaces it (§3.2.1).
- **DU §1, "Known limit"** (a parent with subs on several blocks can be left partly undone):
  preflight (§3.2.5) removes the common case. Roll-forward (§3.2.6) covers failures while
  acting. What remains is a roll-forward that fails.
- **DU §1, "Not in scope: folding"**: `ubertopo.complex.set` folds (§3.3.4).
- **DU §3.3, "`foldKey`: 0"**: still true for other `EditCommand`s.
- **DU §3.3, undo/redo pass 1** becomes the `checkUndo`/`checkRedo` slot, with a depth offset
  and without the Live check (§3.3.6).
- **DU §3.1, "no `EditCommand` subs under a parent without a `redo` slot"**, becomes a general
  coredcc rule enforced in `runSub` (§3.2.7): a re-run command runs only re-run commands, or
  commands marked safe to re-run.
- **DU OQ-6** is answered: yes, as §3.2.5.
- When this plan is implemented, DU's text is amended to match.

### 3.2 coredcc side

#### 3.2.1 Undo modes for datapath members

- **Three modes:** `Default` (`core.property.set`), `None` (today's `PropAccess::NoUndo`), and
  `Custom` (a handler).
- **The handler:**
  `using SetUndoFn = function<Status(Context &ctx, const ResolvedPath &rp, const Path &path, const PropValue &value, uint64_t gestureId)>`.
  `setValueUndo` calls it after `resolveForWrite`, in place of building a `SetProperty`. It runs
  its own command. It may instead call `setValue` directly when it knows the write is already
  covered (UberTopo does this inside an open transaction, §3.3.3).
- **Where it is declared**, most specific first:
  1. the member: `ApiMember::undoHandler(fn)`, next to `update(fn)` (`struct.h:124-128`). A
     member's `NoUndo` flag also counts here, so an explicit member setting always wins;
  2. the block type of the path's canonical owner: a `setUndo` field in `BlockTypeInfo`
     (`registry.h:75-84`), found through `rp.canonical.owner`;
  3. otherwise `Default`.
- **No struct level** (cut in v2, review 1). Every member reached under an `ubertopo.Complex`
  block, through any nested struct, takes the block type's handler, so a complex doesn't need
  it. Inheritance through `ApiStruct::parent` versus nesting was ambiguous, and nothing else
  asked for it.
- **A shared helper**, `runUndoable(ctx, def, Owned<Command>, gestureId)`:
  - holds the choice `setValueUndo` makes today (`runSub` inside an exec, else
    `runInstance`);
  - sets the record's gesture (§3.2.2);
  - goes through `runSub` inside an exec, so the re-run rule (§3.2.7) applies: a
    `complex.set` under a re-run ancestor is refused.
  - Handlers use it.
- `setValue` is unchanged. A raw `setValue` still calls the setter; refusing it is the
  setter's job (§3.3.2).

#### 3.2.2 Gestures on records

- `CommandRecord` gets a `gesture()` field, set by `runUndoable`. `SetProperty` keeps its own
  copy for `foldKey`.
- `cancelGesture` matches any record whose `gesture()` is the id, not only `SetProperty`
  (`set_property.cc:319-322`).
- Inside an open group, `revertHead` (and so `cancelGesture`) works on the group's newest subs
  first (§3.2.4).
- **After `endGroup`**, a gesture's records may be subs of a group record whose own gesture is
  0. `cancelGesture` doesn't reach into it. It returns FailedPrecondition ("the gesture's
  records are inside a group") when the head record has a sub with that gesture, so it never
  silently does nothing.

#### 3.2.3 Writes during an interactive command

- An optional `Command` slot, `writeInteractive(ctx, path, value) -> Status`.
- The TS `writeInteractive` facade (`run_facades.cc:275-282`) calls it on the open command when
  the command has it, inside `updateInteractive` as now. Otherwise it calls `setValue` as
  today.
- Without it, a TS slider drag can't write a complex: the raw `setValue` runs with no
  `EditCommand` transaction open, and the setter refuses (§3.3.2). TS `set` is gated to `exec`
  (`facades.cc:462`).
- Bound with `BIND_OPTIONAL_METHOD`; the TS generator gets `writeInteractive?` and a forwarder,
  as for `finishInteractive` (DU §10, S2).

#### 3.2.4 Undo groups

- **API on `CommandExecutor`:** `beginGroup(ctx, label)`, `endGroup(ctx)`, `rewindGroup(ctx)`,
  and an RAII `UndoGroup` helper that calls `endGroup` in its destructor.
- **Common refusals.** All three are Busy while a graph evaluates (as every executor call is),
  refused from inside a slot (as `refuseNested` does), and Busy while an interactive command is
  open.
- **The group record.** `beginGroup` makes a `CommandRecord` for a built-in Private command
  `core.group`, from an instance (as `runInstance` does), so `fromFactory` is false and
  `rerunHead` refuses it (`executor.cc:837-842`). Its slots: `exec`, `undo` and `redo` do
  nothing, and `redo` exists so that `CommandRecord::redo` redoes the subs in order instead of
  discarding them (`executor.cc:180-195`). That satisfies DU's rule that `EditCommand` subs need
  a parent with a `redo` slot.
- **While a group is open**, `finish` (`executor.cc:638-666`) appends a top-level record to the
  group's subs instead of calling `history_->push`. `NoUndo` records are discarded as today.
- **`endGroup`** pushes the group record as one push, so `byteSize`, the budget and the
  `UndoHistory` interface are unchanged and host adaptors see one ordinary record.
  - An empty group is discarded and pushes nothing.
  - A group with one sub pushes that sub alone, so it can still fold into the history's head,
    and `rerunHead` still works on it (OQ-D7).
- **Nesting** is a depth counter. Each level records a mark: the group's sub count when it
  began. Only the outermost `endGroup` pushes; the outermost label is kept.
- **Folding inside a group.** The history never folds into a record with subs
  (`executor.cc:297`), so the executor folds inside the group itself: a new record folds into
  the group's newest sub under the same rules as `LinearHistory::push`. Move those rules into
  one helper both use.
  - Only a sub at or above the innermost level's mark can take a fold. Otherwise
    `rewindGroup` at the inner level would miss work folded into a sub below its mark.
  - Nothing can be undone inside an open group (next bullet), so the "nothing undone since"
    condition holds.
- **Undo, redo and `rerunHead` refuse while a group is open** (OQ-D2, decided 2026-11-30):
  FailedPrecondition, "a group is open", and nothing changes.
  - The check comes after `CommandExecutor::undo`/`redo` cancel an open interactive command
    (`executor.cc:778-781`), so Escape still cancels a drag inside a group.
  - A forgotten `endGroup` therefore blocks undo until it is called. The RAII `UndoGroup` is
    the guard in C++. If groups are exposed to TS, the binding offers only
    `withGroup(ctx, label, fn)`, which ends the group in a `finally`.
  - `revertHead` still works on the group's newest subs (§3.2.2). When it pops subs, each
    level's mark is clamped to the new sub count.
- **`rewindGroup(ctx)`** undoes the work of the innermost open level and leaves the group open,
  for tools that restart an operation mid-flight.
  - It undoes the subs added since the innermost mark, newest first, and discards them. At
    depth 1 that is the whole group. Later records are appended as before.
  - It treats those subs as one span: one preflight session over all of them, in undo order
    (§3.2.5), so a refusal changes nothing and returns the error with the group intact; then
    roll-forward across them (§3.2.6), so a failure while acting redoes the ones already
    undone. A `Partial` outcome discards the subs it was rewinding and returns the error, as
    `LinearHistory` drops a `Partial` record.
  - Nothing reaches the history, so rewound subs can't be redone.
  - It needs D3 and D5, so it ships in its own stage after them (D5b, §5). D2 ships groups
    without it.
- **`UndoBarrier` inside a group is refused** (OQ-D3, decided 2026-11-30): running an
  `UndoBarrier` command while a group is open fails with FailedPrecondition, "a group is
  open", before its `exec`, and nothing changes. Groups are never split, so the nesting marks
  `rewindGroup` uses never need resetting.
- **Interactive commands.** `beginInteractive` inside a group is allowed; its `commit` lands in
  the group.
- **Clearing the history.** `LinearHistory::clear()` can't see the executor's open group. A new
  `CommandExecutor::clearHistory(ctx)` discards an open group (its edits stay applied, its
  records leave without being undone), then clears the history. Hosts clear through it. A
  direct `LinearHistory::clear()` with a group open leaves the group to be pushed later. Its
  `EditCommand` subs then hold handles of journals the clear may have cleared, and they
  refuse on undo.
- **Memory.** The open group's subs are not counted by the history until `endGroup`. Groups are
  meant to last one UI action.
- **The executor's destructor** discards an open group, as `clearHistory` does.

#### 3.2.5 Preflight

- **Slots:** optional `checkUndo(ctx) -> Status` and `checkRedo(ctx) -> Status` on `Command`
  (names pending, OQ-D5), bound with `BIND_OPTIONAL_METHOD` like `redo` (`command.h:104`). They
  change nothing. A command without the slot counts as Ok. The TS generator gets
  `checkUndo?`/`checkRedo?` and forwarders, as S2 did for `finishInteractive` (DU §10).
- **Foreign slots report through the sticky error.** The pass takes the sticky error after
  each slot call and folds it into that call's result, as `withSticky` does.
- **The session.** `UndoPreflight` is a scratch object for one pass, reached through
  `ctx.preflight()`, which is null outside a pass. `CommandRecord::preflightUndo` and
  `preflightRedo` set it around the pass and clear it after, the way `BagScope` sets the bags,
  so every caller (`LinearHistory`, `rerunHead`, `revertHead`, `rewindGroup`) gets it the same
  way. It offers `int64_t &counter(const void *key)`: a per-key integer that starts at 0.
  Commands that share state across records use it; `EditCommand` keys it by its journal
  (§3.3.6).
- **The pass.** `CommandRecord::preflightUndo(ctx, session)` visits the record in undo order:
  the subs newest first, each recursively, then the parent. `preflightRedo` visits in redo
  order: the subs oldest first, each recursively, then the parent. A parent without a `redo`
  slot is visited alone, because its redo discards the subs and runs `exec` again. The first
  refusal stops the pass and is returned with the command's name.
- **A check must not depend on state an earlier step of the same pass changes.** The main
  case is whether a block is Live. A group `[complex.set on X, delete X]` undone restores X
  before the set's undo runs. A record `[create or duplicate X, complex.set on X]` redone
  makes X before the set's redo. A check that reads X's Live state refuses both, and with
  OQ-D1 the refusal would be permanent. So slots check what they own (journal handles, stored
  values) and leave Live-ness and resolvability to the act. §3.3.6 does this for
  `EditCommand`.
- **`SetProperty` gets the slots.** Its undo and redo can fail on `sameLibrary`, on a path that
  no longer resolves, or on a member a dynamic hook made read-only (`resolve.cc:776-780`).
  Its slots check all three, except when the owner block isn't Live: then they answer Ok,
  for the reason above.
- **Who preflights:**
  - `LinearHistory::undo` and `redo`, before moving the cursor. A refusal returns the error
    and changes nothing: the cursor, the redo side and `headValid_` stay as they were.
  - `rerunHead`, before `popHead` (`executor.cc:850`). `revertHead`, before each pop.
    `rewindGroup`, over its span.
  - Not `cancel`, the executor's destructor or `rollBackSubs`: those must always act.
- **What it can't catch:** failures that appear only while acting, such as a debug build's
  redo verification (`post_hash`, DU §2), a foreign command whose `undo` fails without a
  `checkUndo`, a block that is still not Live when the act reaches it, or a sub's undo that
  changes state another sub's check relied on in a way the session does not model.
  Roll-forward (§3.2.6) is the backstop.

#### 3.2.6 Roll-forward on a failed undo

- **In `CommandRecord::undo`:** after each sub's undo, look at the sticky error. When sub `i`
  fails, redo subs `i+1 … n-1` (the ones this pass undid) in order, and return. When the
  parent's own undo fails, redo every sub in order. This mirrors what `CommandRecord::redo`
  already does on failure (`executor.cc:208-212`), and it is recursive, because each sub's
  `undo` rolls its own subs forward first.
- **Take the sticky error before rolling forward**, and set it again afterwards, combined with
  any error from the roll-forward. Otherwise the first redo's `withSticky` (`executor.cc:206`)
  takes the undo's error as its own failure, and every roll-forward ends `Partial`.
- **Outcomes.** `undo` returns `enum class UndoOutcome { Done, Refused, RolledForward, Partial }`
  (`Refused` is a preflight refusal, when the caller asked for one). `redo` returns the same
  kind of outcome, because a failed redo's roll-back can itself fail, and that arrives only
  as a sticky error. Callers that ignore the outcome still compile. The error stays in the
  sticky error, as today.
- **Off for `cancel` and the executor's destructor.** Both call `undo` with roll-forward
  disabled: a cancelled drag must end undone, never redone.
- **It assumes the failing command left its own state as it was** (it is atomic) and that
  the redos are exact.
  - `EditCommand` is atomic (DU §3.3) and its redo is exact (journal replay, checked by
    `post_hash` in debug builds).
  - `SetProperty`'s redo writes the stored whole-member value, which is exact unless something
    else changed that member since.
  - A sub without a `redo` slot is redone by running `exec` again, through
    `CommandRecord::redo` as an ordinary redo does (OQ-D9, decided 2026-11-30). The re-run
    rule (§3.2.7) guarantees its whole subtree is re-run commands or commands marked
    `RerunSafe`, so no journal-based command is discarded and recreated inside the undo pass.
    Roll-forward is then no worse than an ordinary redo of that command: it has the same
    context-drift and new-identity limits (OQ-D10).
  - When a redo during roll-forward fails, the outcome is `Partial`, and the message names both
    failures.
- **What `LinearHistory` does:**
  - `Done`: as today.
  - `Refused` or `RolledForward`: nothing changed, so move the cursor back to where it was,
    keep the record and the redo side, and return the error. This is the change from today,
    where the record and everything after it are dropped (`executor.cc:382-390`). The record
    stays applied and in the history.
  - **`HistoryLost` becomes a barrier (OQ-D1, decided 2026-11-30).** A preflight answers with
    a distinct code, `StatusCode::HistoryLost`, when what it owns can never be undone again:
    for `EditCommand`, its journal was cleared (a generation mismatch) or holds a transaction
    no command owns on top (the uncommanded-commit case). `LinearHistory::undo` then:
    - undoes nothing, and sets `floor_` to the cursor, as `pushBarrier` does
      (`executor.cc:323-330`), so this record and everything older can't be undone;
    - returns an ok-with-warning status ("nothing more to undo: the history of <block>
      before this point was lost"), not an error, and `canUndo()` is false from then on;
    - keeps the redo side, and leaves the records below the floor for eviction to free.
    - In a group or composite, one lost sub puts the barrier above the whole record, so the
      record is never half undone.
    - Hard refusals (`Refused`) stay for causes that can pass: a transaction left open, an
      unresolvable `SetProperty` path.
  - **Redo** of a record whose preflight answers `HistoryLost` (its journal was cleared after
    it was undone) can never succeed either: `LinearHistory::redo` drops that record and the
    redo side above it, with the same warning, instead of refusing forever.
  - `Partial`: as today. Drop the record and everything after it, because what is applied is
    unknown.
- **Redo** keeps its current roll-back (`executor.cc:208-212`). After a preflight refusal or a
  failure whose roll-back succeeded, the record and the redo side stay. When the roll-back
  fails (`Partial`), today's truncation applies.
- **Host adaptors** that call `rec->undo(ctx)` and treat any sticky error as a failure keep
  working: they expire the record where `LinearHistory` would keep it, which loses history but
  never state. They need nothing new to stay correct (unverified, §2).

#### 3.2.7 Re-run commands and journal-based commands don't mix (owner, 2026-11-30)

A command without a `redo` slot (a **re-run command**) is redone by discarding its subs and
running `exec` again (`executor.cc:180-195`). A command with a `redo` slot is redone from saved
state. Mixing them puts saved-state commands inside a tree that is thrown away and recreated:
an `EditCommand` sub's undone transactions are released, dropping every undone transaction
above them in that journal (`journal.h:190-199`), and its fresh commit truncates the journal's
redo stack, so a later redo on that complex fails and clears the journal (DU §3.1, review 1 I3).

- **The rule:** a re-run command may run, as subs, only re-run commands, or commands whose
  def has a new flag, `CommandFlags::RerunSafe` ("safe to discard and run again").
  - `runSub` checks it: if any record on the executor's stack has no `redo` slot, and the new
    sub has a `redo` slot and isn't `RerunSafe`, it refuses with FailedPrecondition, naming
    the ancestor and the sub. Every ancestor counts, because redo of any of them runs `exec`
    again.
  - The rule is general: it replaces review 1's I3 refusal, which covered only datapath
    writes to complexes.
  - The other direction is free: a command with a `redo` slot (a group, a composite) may run
    re-run subs.
- **`RerunSafe`:**
  - `core.property.set` gets it. It holds only old and new values at a canonical path, with no
    journal and no identities, so discarding it and running it again gives the same result.
    Without it, the common script pattern (a TS command without `redo` calling `cdcc.set`)
    would break.
  - `EditCommand` defs never get it, and `ubertopo.complex.set` is an `EditCommand`.
  - Commands that create blocks (`core.block.duplicate`, `core.library.append`) don't get it:
    running them again makes a block with a new id, which breaks later references to the old
    one. They would become safe only with deterministic ids (OQ-D10).
  - Other built-in commands are audited in D0, one by one.
- **Consequences:**
  - Roll-forward may redo a re-run sub by running `exec` again (OQ-D9): its subtree holds no
    journal-based command.
  - A TS command without `redo` can't set complex members; it gets the refusal, with a message
    saying to add a `redo` slot.

### 3.3 UberTopo side

#### 3.3.1 A minimal complex struct

- `register_complex_type` sets `BlockTypeInfo::dataStruct` to an `ubertopo.Complex` struct and
  `BlockTypeInfo::setUndo` to UberTopo's handler (§3.3.3).
- **Registration asserts that no complex member has `NoUndo`**, which would win over the
  block-type handler (§3.2.1) and make every write an unrecorded one.
- Enough members to test the machinery:
  - a `faces` collection keyed by the face's persistent ID, whose items expose one builtin face
    attribute through `attr::TypedGroup` (`group.get<"name">()`, CLAUDE.md), and one custom
    attribute column through the column interface. The custom column is created before the
    editor runs: a column added inside a transaction fails its commit with `SchemaChanged`
    (`editor_impl_txn.h:175-182`), and one added outside counts as an outside write (DU §10,
    S3);
  - a `verts` collection whose items expose `co`, written with `Editor::set_position`.
- An item's `PointerRef` carries the `ComplexBlock<C>*` and the element, so a setter can reach
  the editor and the journal cell.
- **Collections are keyed by persistent ID** (OQ-D6, decided 2026-11-30), never by row.
  Canonical paths, `StableRef`s and fold keys then keep naming the same element after rows
  are freed and reused, and after undo and redo move them.
  - **No ID-to-row lookup exists today.** `EditIndex` keeps
    `std::map<PersistentId, uint32_t> ids_[3]` (`editor_index.h:369`) as counts only. Its only
    queries are `id_count` (`:127-132`) and `duplicates()`, used by `Editor::id_used`
    (`editor_impl_txn.h:1121-1125`) and the `IndexIds` validator oracle (`editor.h:577`).
  - **The lookup is a named D1 deliverable.** `ids_` maps an ID to `{count, row}`, updated
    where the counts are (`count_id`, `editor_index.h:225-240`, called at `:272` and `:283`). A
    datapath read flushes the index first (`idx_.flush(k_)`), as `id_used` does. Its own test:
    after random edits, undo, redo, `compact` and `compact`'s undo, the lookup matches a
    freshly built index (the `same_as` pattern, `editor.h:305`).
  - **Only verts, edges and faces have ID slots** (`id_slot`, `editor_impl_txn.h:63-66`), so
    only `verts`, `faces` and, if needed, `edges` are exposed by ID. A vertex and a face may
    share an ID; that is fine, since each collection looks up its own slot. Coedges, loops,
    sides, shells and regions can't be keyed by ID (regions may share a hint,
    `regions.h:55`).
  - **Key encoding.** coredcc's `KeySegment` (`props/ref.h:55-68`) is a member name, a string
    key or a non-negative `int64` handle. A `PersistentId` is a 128-bit `Hash128`
    (`ident/id.h:19`), so keys are string keys of 32 hex digits (`faces["9f3c…"]`), parsed on
    each resolve. Never truncate an ID to 63 bits for a handle: two elements could then share
    a key.
  - **Missing, duplicate and absent IDs.**
    - A key that names no live element fails with NotFound.
    - Duplicate IDs can exist: they are a validation error (`VC::DuplicateId`,
      `validate_local.cc:397-407`, `validate.cc:419`) that `ValidateMode::None` and
      `OnCommit` let through for a while, and the builder reports `DuplicateFaceId` and
      `DuplicateWireId` (`builder.h:68-69`). A lookup whose count is above 1 fails with
      "ambiguous persistent ID" and never picks a row.
    - An element with `kNoId` (`ident/id.h:25`) has no key: it is reachable by position, but
      canonicalising a path to it fails. Whether a live element can carry `kNoId` is not
      confirmed.
  - **Watchers across splits and merges.** A path held across a split or merge resolves to
    the element that kept the ID, or to NotFound. Never to a reused row: a watcher sees
    NotFound after a split that retired the ID, not a silent retarget.
- No `ValueAccessor::save` and no RefCell-backed pointers on complex members, since both bypass
  the setter in `SetProperty` (`set_property.cc:190-201`). With the block-type handler
  `SetProperty` never runs for them, but this rule keeps a misregistered member from bypassing
  the setter.

#### 3.3.2 Setters write only into an open `EditCommand` transaction

- `JournalCell` gets `write_open` (a counter). It is set only while an `EditCommand`'s own code
  is inside a transaction it opened:
  - in `EditSession::txn`, around the body;
  - in `EditCommand::update`, around the live savepoint's body.
- A setter checks `write_open > 0`. Otherwise it returns FailedPrecondition, "a complex is
  written only through an EditCommand: use setValueUndo", and writes nothing.
- The check is on `write_open`, not on `editor.depth() != 0`. Between live updates an
  interactive command's outer transaction is open (`edit_command.h:175-186`), and a write
  there would land outside the live savepoint. A host that left a `begin()` open is also
  refused.
- **`write_open` is per block, not per command.** A command that isn't an `EditCommand`, run
  as a sub from inside an `EditCommand`'s transaction body, can write the block, and the write
  joins that transaction. Its own undo then can't write the block (it runs outside any
  transaction) and fails. Such commands must not record their own undo of complex members;
  the handler (§3.3.3) never creates one.
- A setter's edit failure returns the `EditCode` as a `Status`. The enclosing `txn` rolls back.

#### 3.3.3 The handler and `ubertopo.complex.set`

- **The handler** (registered on the block type):
  1. Resolve the target block from `rp.canonical.owner`. Refuse if it isn't Live.
  2. If the block's `write_open > 0`, an `EditCommand` is inside a transaction on this block:
     call `setValue` directly. The write joins that transaction.
     - In an `EditCommand`'s `edit()`, running `complex.set` as a sub would fail, because its
       exec refuses while `in_exec` is set (`edit_command.h:159-160`).
     - In an interactive `update()`, the executor itself would refuse `runSub` and
       `runInstance` (§2).
  3. Otherwise run `ubertopo.complex.set` through `runUndoable` with the gesture id. Inside
     another command's exec it becomes a sub (refused under a re-run ancestor, §3.2.7);
     inside an open group it joins the group.
- **`ubertopo.complex.set`** is an `EditCommand<C, Self>` made from an instance (as
  `SetProperty` is), holding the path, the value, the canonical `StableRef` and the gesture.
  - `target`: the canonical owner's block.
  - `edit`: one `session.txn("set <path>", …)` whose body calls `setValue(ctx, path, value)`
    with `write_open` set.
  - Undo and redo are the journal's (DU §3.3), never the setter's. That is the point of the
    command: `SetProperty` would call the setter again on undo (`set_property.cc:110, 197`),
    which would be an uncommanded commit.
  - Inside another `EditCommand`'s exec on the same block but outside its transaction,
    `write_open` is 0, so the handler runs `complex.set` as a sub. Its exec then refuses
    (`in_exec`), and the parent fails. That is the intended error.
- **ChangeBus.** Every `EditCommand` notifies `ChangeBus::notify(owner)` for its block after a
  successful exec, undo, redo, commit and cancel (`change_bus.h:82-87`). Without this,
  datapath watchers would not see undo. During `exec` the setter's `setValue` already notifies
  per member.

#### 3.3.4 Folding (simple version)

- `complex.set` binds `foldKey` and `foldFrom`.
- `foldKey`: the canonical `StableRef` hash mixed with the gesture id, as `SetProperty` does
  (`set_property.cc:135-142`), and 0 without a gesture. The `StableRef` already contains the
  block, so the key is block + canonical path + gesture.
- `foldFrom(next)`: accept only when
  - `next` is a `complex.set` with the same ref and gesture, and
  - either side holds no handles (a tick that changed nothing commits no transaction), or
    both hold handles of the same journal generation and `next`'s transactions sit directly
    above the head's in the journal (the journal's transaction below `next`'s first handle is
    the head's last handle).

  Then move `next`'s handles onto the head, oldest first, and clear `next`'s list so its
  `discard` releases nothing.
- **After a fold, `foldFrom` calls `measure`.** The history re-reads `byteSize` after the fold
  (`executor.cc:303-305`), and `byteSize` returns `bytes_` (`edit_command.h:389-392`), which
  is stale until `measure` runs.
- The result: one undo step per gesture, and one journal transaction per tick.
- Folding never crosses an interleaved record: coredcc folds only into the history's head
  (§2) or, in a group, the newest sub (§3.2.4).

#### 3.3.5 Journal merge for folds (deferred optimisation)

Deferred (stage D7) while `complex.drag` is the drag standard (§3.3.7). The design is kept for
when gesture folding needs one transaction per gesture.

The owner's version reopens the top transaction in `exec` when the fold will apply. `exec`
can't know that: the history decides at push, after `exec` (`executor.cc:288-299`, called from
`finish`, `:651-652`), and a host adaptor may never fold. A transaction reopened for a fold
that doesn't happen would be shared by two records. So the merge happens in `foldFrom`, when
the fold is certain:

- **`Journal::merge_top(lower_id, upper_id)`** merges two adjacent plain transactions at the
  top of `done_` into one with the lower id:
  - row captures: the lower's, plus the upper's for rows the lower didn't capture. This is the
    commit rule (`editor_impl_txn.h:198-216`);
  - allocator events, operation records and lineage: concatenated, lower first;
  - `start_size` and `regions_dirty` from the lower; `schema_ver`, `ref_cols` and `post_hash`
    from the upper;
  - `bytes` recomputed with `txn_bytes_of`.
- **`foldFrom` then sets `last_issued` to the merged (lower) id.** `record` set it to the upper
  id (`edit_command.h:125`), which no longer exists, so the next tick's top check (`:166`)
  would clear the journal.
- **It refuses** (and `foldFrom` falls back to §3.3.4) when either is a barrier (has a
  snapshot), the schema versions differ, the two aren't adjacent at the top, the redo stack
  isn't empty, or the journal is stale.
- **The result:** a gesture is one transaction.
- **Cost:** operation records still grow by one per tick, and redo replays them all
  (OQ-D8).
- **Claim 6** (§6): undoing the merged transaction gives the same complex as undoing the two in
  sequence. A property test checks it.

#### 3.3.6 Preflight in `EditCommand`

- `checkUndo` is today's undo pass 1 (`edit_command.h:242-246`) with these changes:
  - **it reaches the journal through the weak `cell_`,** not `held()`. The journal cell
    outlives the block's Live state (DU OQ-7), so the check works while an earlier step of
    the pass is still to restore the block (§3.2.5). It skips `held()`'s Live and depth checks
    and leaves them to the act. If the cell is gone (the block was destroyed), it refuses.
  - It skips `journal_stale()` when the block isn't Live, since the complex can't be read.
  - it reads `d = ctx.preflight()->counter(cell)`, the number of transactions on this journal
    that earlier checks in the pass have virtually undone, and checks handle `k` against
    `j.txn(undo_count - 1 - d - k)`, with `d + h_.size() <= undo_count`;
  - it checks each of those transactions' `schema_ver` against the complex's current group
    schema versions, when the block is Live. Undo clears the journal on a mismatch
    (`editor_impl_txn.h:399-407`), and pass 1 doesn't check it today;
  - it then adds `h_.size()` to the counter;
  - on a mismatch it returns the error and **does not clear the journal**. Clearing changes
    state, and a preflight must not.
- `checkRedo` is the same against `undone_txn(redo_count - 1 - d - k)`.
- Without a session (a caller that doesn't preflight), `d` is 0.
- `undo`/`redo` keep pass 1 as a defensive check, including the Live and depth checks through
  `held()`. They still clear on a refusal there, which now happens only if state changed
  between the preflight and the act. That clear also defeats a roll-forward of subs on the
  same block (§4).
- Open and Poisoned interactive commands answer Ok: their undo is a cancel.
- Why the offset is needed: a group with two `complex.set` records on one complex (not
  folded) holds B's transactions above A's. Checked independently, A's handles are not on top
  and A would refuse.
- A generation mismatch, or an unowned transaction on top, answers `HistoryLost`, which
  `LinearHistory` turns into a barrier (§3.2.6, OQ-D1). The other mismatches answer an
  ordinary refusal.

#### 3.3.7 Slider drags: the recommended standard

- **Recommended: an interactive command,** `ubertopo.complex.drag` (Interactive, input
  `block`).
  - The tool calls `beginInteractive` at drag start.
  - Each write goes through the `writeInteractive` slot (§3.2.3), from C++ or from TS's
    `writeInteractive`. The command keeps the latest value of every path written since the
    drag began. Each write rolls back the previous savepoint, sets `write_open`, and calls
    `setValue` for every kept path in a new savepoint. So a drag that writes two paths per
    tick keeps both: rolling back only the previous savepoint and writing only the new path
    would lose the other.
  - `commit` at release; `cancel` on Escape.
  - One transaction per drag, without the merge. Undo during the drag cancels it (DU §3.4).
    DU's S4 already tests this machinery.
- **Gestures stay supported** for widgets that only call `setValueUndo(…, gestureId)`, such as
  path.ux sheets:
  - `complex.set` folds them into one step (§3.3.4), with one transaction per tick until D7;
  - `cancelGesture` reverts them (§3.2.2).
- **Both need the widget to report drag start and end.** path.ux doesn't
  (coredcc `docs/plans/2026-11-29-p6b-integration-spikes.md:570-571`). Without that, each tick
  is its own step.

#### 3.3.8 Stopping outside writes at the source (owner, 2026-11-30)

Today an outside write is found only afterwards. Every column mutation bumps the complex's
version stamp (`PagedStore::touch`, `litestl/attr/paged_store.h:165-168`; `version()` at
`:302-309`). A drag compares the version at its next update or at commit (DU §3.4,
`edit_command.h` `update`), and the editor compares it at its next `begin`, undo, redo or
collect (`journal_stale()`). The resulting error comes late and can't name the writer. Two
changes stop the write itself, so poisoned drags and outside-write clears become bugs caught
where they happen rather than user-visible events.

- **Option 1: no mutable access to a held complex (compile time).**
  - `ComplexBlock<C>` makes `k` and `ed` private. Public access is
    `const topo::Complex<C> &complex() const`. Mutable access to the editor goes only to
    `EditCommand`/`EditSession` (a `friend`, or a passkey type only `edit_command.h` can
    make).
  - `EditSession::complex()` returns `const Complex&`; bodies edit through `editor()`.
    `Editor::complex()` (`editor.h:127`) stays mutable, but nothing outside the adapter can
    reach a held complex's editor.
  - Adding a column goes through the editor too (an `Editor::ensure_column` barrier or an
    explicit "schema" transaction), since a column added from outside is an outside write
    (`docs/debugging.md`, "Adding a column to a complex clears its undo history").
  - `create_complex_block` takes the complex by value, so a caller can't keep a mutable
    reference into it.
  - Tests that simulate outside writes (`dcc_rig.h` `outside_write`, the S3/S4 cases) use a
    test-only backdoor (`dcc::test_access::mutable_complex(ComplexBlock&)`, in a header only
    tests include), so the version checks keep their coverage.
- **Option 2: a debug-build write guard in litestl.**
  - A `litestl::attr::WriteGuard` object: a locked flag and an open depth. An `AttrGroup`
    (and the `PoolStore`) can be given a guard, which it passes to its columns' stores, and
    to columns added later.
  - `PagedStore::touch()` (every mutation goes through it), a schema change in `AttrGroup`
    (add or remove a column), and `PoolStore`'s mutating calls (`intern`, `collect`, at
    `pool_store.h:133`) check the guard: when it is locked and not open, they report the
    write and abort, with the store's name, so a debugger or crash dump shows the writer's
    stack.
  - The editor opens the guard (a scoped counter) in its write helpers (`touch`, `alloc`,
    `free`, `put`, `editor.h` ~`:457-470`), in `restore`/`restore_snapshot`, and around
    barriers and collects. `ComplexBlock` locks the guard when it takes the complex, and
    unlocks it in `duplicate` while copying.
  - Debug builds only (`#ifndef NDEBUG`, or a litestl `LITESTL_WRITE_GUARD` option that
    debug presets turn on), so release hot loops pay nothing. In release builds the version
    checks stay as the safety net.
  - It is a litestl change: committed in the submodule, pushed to a feature branch, and the
    submodule pointer bumped (CLAUDE.md).
  - **Limit:** a mutable span or page pointer obtained while the guard was open and written
    after it closed isn't caught, because the write doesn't call `touch()` again. The
    version check still catches its effect later.
- **What stays.** The version comparisons, the Poisoned state and the journal clears remain
  as the last line of defence for release builds and for writes the guard can't see. With
  both options in place they should fire only on bugs, which also makes OQ-D1's cost (one
  clear blocks older undo) mostly theoretical.

## 4. Failures and what the user sees

| Event | What happens |
|---|---|
| Raw `setValue` on a complex member, or a script bypassing `setValueUndo` | The setter refuses with FailedPrecondition. Nothing is written, and the journal is untouched |
| A graph evaluation writes a complex member | `setValue` is Busy while evaluating (`resolve.cc:770`) |
| `setValueUndo` while an interactive command is open, outside its `update` | Busy (`executor.cc:676-678`), as for any command |
| `setValueUndo` inside an `EditCommand`'s exec on the same block, outside its transaction | `complex.set` runs as a sub and refuses (`in_exec`). The parent's exec fails and is rolled back |
| A command with a `redo` slot, not `RerunSafe`, run as a sub under a command (or ancestor) without one, such as `setValueUndo` on a complex inside a TS command without `redo` | `runSub` refuses (§3.2.7); the running command's exec fails |
| The setter's edit fails (bad value, dead element) | The transaction rolls back and `complex.set` fails. Nothing is recorded |
| A fold whose transactions aren't adjacent (an uncommanded commit or a clear in between) | `foldFrom` refuses, so the step is not folded |
| `cancelGesture` after `endGroup` put the gesture inside a group record | FailedPrecondition, "the gesture's records are inside a group" |
| `endGroup` never called | `undo`, `redo` and `rerunHead` refuse ("a group is open") until it is; `rewindGroup` and cancelling a drag still work |
| Undo or redo preflight refuses | Nothing changes. The error names the command and the reason; the cursor and the redo side stay |
| A sub's undo fails after preflight passed | The subs undone in this pass are redone. The error is reported; the record stays applied and in the history |
| Roll-forward's redo fails | `Partial`: both errors are reported. `LinearHistory` drops the record and everything after it (today's rule) |
| Same-block subs, and the failing `EditCommand`'s refusal cleared its journal | Its siblings on that block can't be redone (generation), so the outcome is `Partial`. This needs a write the preflight didn't see, such as an outside write during the undo |
| A record whose complex's history was lost (a cleared journal) | Undo stops there with a warning, as at a barrier: this record and everything older can't be undone, on any block. A redo of such a record drops it and the redo side above (OQ-D1; §3.2.6) |

## 5. Stages

coredcc stages are PRs to coredcc (to a feature branch, merged once its pre-commit gate
passes), then UberTopo uses them through `UBERTOPO_COREDCC_DIR` (DU §4).

| Stage | Repo | Work | Exit criteria |
|---|---|---|---|
| D0 | coredcc PR | Undo modes: member and block-type handlers; `runUndoable`; the re-run rule in `runSub` and `CommandFlags::RerunSafe` on `core.property.set` (§3.2.7), with an audit of the other built-in commands; `CommandRecord::gesture()`; generalised `cancelGesture`; the `writeInteractive` slot and facade (§3.2.1–§3.2.3) | `tests/command/test_command_values.cc`: a handler on a member and on a block type each replace `core.property.set`; a member's `NoUndo` wins over a block-type handler; the handler gets the gesture id; `runSub` refuses a sub with `redo` and without `RerunSafe` under a parent, and under a grandparent, without `redo`, and allows a re-run sub, a `RerunSafe` sub (`core.property.set`), and any sub under a parent with `redo`; redo of a re-run parent with `cdcc.set` subs gives the same values; `cancelGesture` reverts a non-`SetProperty` record with the gesture, stops at one without, and fails on a group record holding the gesture. `tests/command/test_command_finish.cc` or a new file: `writeInteractive` reaches the slot when present and `setValue` when not. `tests/wasm/ui.test.ts`: the TS forwarder. Gate passes |
| D1 | UberTopo | §3.3.1–§3.3.4: the ID-to-row lookup in `EditIndex` (first, with its own test); the minimal struct keyed by persistent ID as 32-hex-digit string keys; the `NoUndo` assertion, `write_open`, the handler, `ubertopo.complex.set`, folding, ChangeBus notices | New `source/ubertopo/tests/dcc/test_dcc_datapath.cc`, against DU's oracle: `setValueUndo` on a face attribute (builtin, and a custom column made before the editor runs) and a vertex `co` undoes and redoes along the hash chain without calling the setter (a counting setter); a raw `setValue` refuses and leaves the version unchanged; a gesture of 20 ticks is one record, and cancel restores the hash; a gesture whose first tick changes nothing still folds; after each fold `byteSize` equals the sum of `txn_bytes`; a write inside an `EditCommand`'s `edit()` joins its transaction (one handle); a write inside its exec outside `txn` fails the exec; a script-style command without `redo` that sets a complex is refused; no step clears a journal (`JournalCell::clears` all 0); a watcher sees exec, undo and redo; a path to a face keeps naming it after rows before it are freed and reused (a kill, a make, an undo), and the fold key with it; an unknown ID fails NotFound; a duplicated ID (under `ValidateMode::None`) fails as ambiguous; a full 128-bit ID round-trips through a canonical path. The lookup's test: after random edits, undo, redo, `compact` and its undo, the lookup equals a fresh index's. A direct `foldFrom` unit test on two hand-made commands whose transactions aren't adjacent. Mutants: setter without the `write_open` check; `foldFrom` without the adjacency check (caught by the unit test); `foldFrom` without `measure` |
| D2 | coredcc PR | Groups without `rewindGroup` (§3.2.4); `clearHistory` | New `tests/command/test_command_groups.cc`: one undo step for three commands; redo in order; nesting; empty and one-sub groups; folding inside a group, and not below the innermost mark; `rerunHead` refused on a group; undo, redo and `rerunHead` refused while a group is open, while undo still cancels a drag inside one; `revertHead` inside a group clamps marks; an interactive command committed inside a group; an `UndoBarrier` command refused while a group is open, with nothing changed (OQ-D3); `clearHistory` discards an open group; all three calls Busy while evaluating; budget counts the group at `endGroup`; `LinearHistory::validate()` after each case. Gate passes |
| D3 | coredcc PR | Preflight slots, `UndoPreflight`, `SetProperty`'s slots, preflight in `LinearHistory`/`rerunHead`/`revertHead` (§3.2.5) | New `tests/command/test_command_preflight.cc`: a refusing sub leaves every block, the cursor, the redo side and `historyState()` unchanged; the session's counter is shared across subs in undo and in redo order; a redo-less parent's subs aren't visited; a foreign slot's sticky error counts as a refusal; `SetProperty` refuses a dynamically read-only member and answers Ok for a deleted owner; `cancel` never preflights; commands without the slot behave as before (all existing tests pass). `tests/bind/test_bind_foreign.cc` and `tests/wasm/ui.test.ts`: the optional slots through a script command. Gate passes; `StatusCode::HistoryLost` and the barrier: a test command whose check answers it makes undo stop with a warning, `canUndo()` false, nothing undone and the redo side kept; inside a group, nothing in the group is undone; a redo answering it drops that record and the redo side above |
| D4 | UberTopo | `checkUndo`/`checkRedo` in `EditCommand` through the weak cell, with the depth offset and the schema check (§3.3.6) | `test_dcc_datapath.cc`: a group with two unfolded `complex.set` on one complex undoes and redoes; the same with the offset removed (mutant) refuses. A group `[complex.set on X, delete X]` undoes and redoes; a record `[duplicate X, complex.set on the copy]` undoes and redoes; the same with a Live check in the preflight (mutant) refuses. A group over two complexes where one has an uncommanded commit refuses as a whole: both hashes unchanged, neither journal cleared by the preflight; a generation mismatch and an unowned transaction on top answer `HistoryLost` (undo stops at a barrier, every hash unchanged, the journal not cleared by the preflight), while a transaction left open answers an ordinary refusal |
| D5 | coredcc PR | Roll-forward, `UndoOutcome` for undo and redo, roll-forward off for `cancel` and the destructor; `LinearHistory` keeps a rolled-forward record (§3.2.6) | `tests/command/test_command_history.cc`: a parent with three subs (all with `redo` slots) whose second-oldest fails while acting ends with every sub applied, outcome `RolledForward` (not `Partial`: the undo's sticky error must not reach the redos), and the record still undoable after the fault clears; a failing parent rolls every sub forward; a roll-forward whose redo fails gives `Partial` and today's truncation; a redo whose roll-back fails reports `Partial`; nested subs roll forward recursively; a cancel whose undo fails doesn't redo. Gate passes |
| D5b | coredcc PR | `rewindGroup` (§3.2.4) | `test_command_groups.cc`: `rewindGroup` at depth 1 and inside a nested group undoes only that level's subs and leaves the group open and appendable; refuses as a whole when one sub's preflight refuses; rolls forward across top-level subs when one fails while acting; is Busy during an interactive command. Gate passes |
| D6 | UberTopo | `ubertopo.complex.drag` with the `writeInteractive` slot (§3.3.7); `test_dcc_random.cc` gets datapath sets, gestures, gesture cancels, groups over one and two complexes, drags by path (one and two paths per tick), and injected undo faults. The faults come from a test command in `dcc_rig.h` whose undo fails on demand, optionally after an outside write to a complex, placed in groups beside `complex.set` records | 10,000 steps per seed against DU's oracle with D4's and D5's rules: no clear unless the step allows it; every refused undo leaves every hash unchanged; every rolled-forward undo leaves every hash as before the undo. A drag writing two paths per tick commits both |
| D7 (deferred) | UberTopo | `Journal::merge_top` and its use in `foldFrom` (§3.3.5) | `tests/test_edit_txn_ids.cc` (or a new `test_edit_merge.cc`), `double` and `Lattice`: for random pairs of adjacent plain transactions, undo of the merge equals undo of the two in sequence (content hash and allocator state), and redo equals redo of the two; barriers and schema changes refuse. A 100-tick gesture leaves one transaction, and the next exec doesn't clear (`last_issued`) |
| D8 | UberTopo + litestl | Outside writes stopped at the source (§3.3.8): `ComplexBlock` with private `k`/`ed`, const `complex()`, editor access for `EditCommand` only, columns added through the editor, a test backdoor; litestl `WriteGuard` checked in `PagedStore::touch`, `AttrGroup` schema changes and `PoolStore` mutations, opened by the editor's write helpers, locked by `ComplexBlock` | A compile-fail test (a CMake `try_compile`, expected to fail) that host code can't get a mutable `Complex&` or `Editor&` from a `ComplexBlock`. Debug-build death tests (a child process expected to abort): a column `set`, a column add, and a pool `intern` on a held complex outside any `EditCommand` abort with the store's name; the same writes through an `EditCommand` don't. The S3/S4 dcc tests, `test_dcc_random` included, pass in Debug with the guard on (their outside writes go through the backdoor, which opens the guard). The full Debug suite passes with the guard on (no editor write path misses opening it); litestl's own tests pass. Release builds compile the guard out (checked by `sizeof(PagedStore)` or a symbol check) |

Dependencies:
- D1 needs D0.
- D4 needs D2 and D3.
- D5b needs D2, D3 and D5.
- D6 needs D1, D3, D4 and D5.
- D7 needs D1 only, and waits for a decision to make gestures the drag standard.
- D8 needs nothing, and should come first: D1's setters and every later stage then run with
  the guard on in Debug, so a missed editor write path shows up as an abort, not a clear.

## 6. Claims this plan depends on

1. **Every write to a complex member reaches the complex through its setter.** `setValue` is
   the single path (`resolve.cc:768-803`). `SetProperty`'s `restore` and `writeRef` paths
   bypass the setter (`set_property.cc:190-201`), so complex members must have neither
   (§3.3.1), and the block-type handler keeps `SetProperty` away from them anyway.
2. **Within one record, the transactions of an `EditCommand` sub sit directly above those of
   the previous `EditCommand` sub on the same journal.** Each exec runs the top check (DU §3.3)
   and commits on top, and nothing else commits inside one record without the top check
   clearing. This is what the depth offset assumes.
3. **coredcc folds only into the head, at the cursor, with nothing undone since**
   (`executor.cc:292-299`), so a folded command's transactions are directly above the head's.
   `foldFrom` checks it anyway.
4. **`EditCommand` undo is atomic and its redo exact.** Atomic is DU §3.3's two passes. Exact
   redo is checked only in debug builds (`verify_redo`, DU §2).
5. **A preflight that passes predicts the act** for records made only of `EditCommand`s and
   `SetProperty`s, provided their checks read only state no earlier step of the same pass
   changes. v1 said "on Live blocks"; review 1 showed Live-ness is exactly the state earlier
   steps change (block delete, create, duplicate). v2 has both commands check what they own
   and leave Live-ness to the act (§3.2.5, §3.3.6). The act can still fail on a block that is
   not Live when it is reached; roll-forward covers that.
6. **Merging two adjacent plain transactions** (lower captures kept, the rest concatenated)
   undoes to the same state as undoing them in sequence. Not yet shown; D7's property test
   checks it.
7. **Host adaptors** call `CommandRecord::undo`/`redo` and treat a sticky error as failure.
   **Unverified**: no adaptor is in the coredcc tree.

## 7. Risks

- **One journal clear ends older undo** (OQ-D1). When undo reaches the newest record holding
  a cleared complex's handles, the history gets a barrier there, so nothing older can be
  undone on any block. That is the price of never half-undoing a record, and with D8 a clear
  should come only from a bug, a `NoUndo`/`UndoBarrier` edit above others, or a
  `LinearHistory::clear()`.
- **Open groups aren't budgeted** until `endGroup`.
- **Foreign commands' redo may not be exact,** so roll-forward over them can leave state that
  differs from before the undo without detecting it. Only `Partial` is reported, and only when
  a redo fails.
- **Datapath surface.** Each complex member is a setter that must go through the editor. A
  member that writes columns directly would be an outside write; D1's random steps should
  cover every member kind. With D8 in place such a member aborts in Debug at its first write.
- **The write guard can miss an editor write path** (D8): any editor code that mutates
  without going through the write helpers aborts under the guard. That is the point, but D8's
  full Debug run must find them all before the guard is on by default.
- **Five coredcc PRs** (D0, D2, D3, D5, D5b) before the UberTopo stages that need them.

## 8. Open questions

- **OQ-D1 (decided 2026-11-30: a lost history becomes a barrier):** a record whose
  preflight finds its history lost (`HistoryLost`: a cleared journal, an unowned transaction
  on top) puts an undo barrier at that record (§3.2.6). Undo stops there cleanly, with a
  warning, and never half-undoes it. The owner first chose "keep the refused record"; review 1
  (I1) showed that blocks all older undo with a repeating error, and a no-op would give up
  atomicity. Other refusals still keep the record. This also answers DU's OQ-2 (a barrier
  after a journal clear), lazily: the barrier goes where undo meets the lost history, not at
  the clear.
- **OQ-D2 (decided 2026-11-30: refuse, and add `rewindGroup`):** undo, redo and `rerunHead`
  refuse while a group is open. `rewindGroup` undoes the open group's work and leaves it
  open (§3.2.4).
- **OQ-D3 (decided 2026-11-30: refuse):** an `UndoBarrier` command is refused while a group
  is open (§3.2.4).
- **OQ-D4 (decided 2026-11-30: C++ only for now):** TS commands get the `checkUndo`/`checkRedo`
  slots, but not `UndoPreflight`. Bind the session when a script command needs ordered checks
  (its own order-dependent state, more than once in a group); adding it later breaks nothing.
- **OQ-D5 (decided 2026-11-30: `checkUndo`/`checkRedo`):** the preflight slots are named
  `checkUndo`/`checkRedo`, since `UndoHistory::canUndo()` and the TS `cdcc.canUndo(ctx)`
  (`index.ts:186`) already mean "is there anything to undo".
- **OQ-D6 (decided 2026-11-30: persistent IDs):** element collections are keyed by
  persistent ID, not row, so a fold key or canonical path never names another element after
  a row is reused (§3.3.1).
- **OQ-D7 (decided 2026-11-30: push it alone):** a group with one sub pushes that sub alone, so
  it can still fold into the head and `rerunHead` still works on it.
- **OQ-D8:** a merged gesture's operation records grow by one per tick. Collapse consecutive
  `SetAttr` records on the same cell at merge time? (Only relevant once D7 is taken up.)
- **OQ-D9 (decided 2026-11-30: allow re-running `exec`):** roll-forward redoes a re-run sub
  through `CommandRecord::redo`, as an ordinary redo does. The re-run rule (§3.2.7) makes
  that safe for journals; the remaining limits are those of every re-run command (OQ-D10).
- **OQ-D10 (for coredcc, outside this plan):** re-run commands see whatever context exists
  when they run again, and make new ids. path.ux solves this with locked contexts
  (`path.ux/scripts/path-controller/controller/context.ts`, `LockedContext`: every context
  property saved by reference at exec and resolved back on redo) and deterministic id
  generators rewound on undo. coredcc has no fixed context property list (a host-defined
  root and datapaths), host roots keep their own active and selection state, and its block ids
  come from an entropy source by design (architecture "Ids and identity"). Possible shapes:
  context-bound command inputs resolved once and stored canonically; a recording resolver
  that replays the canonical result of every `active` or position step; a per-document salted
  id counter saved in each record. Worth a coredcc plan of its own; it would also let
  block-creating commands be `RerunSafe`.
  - Handed to the coredcc session (coredcc-2) on 2026-11-30; it will write the plan after D0, D3
    and D5 land. Its notes:
    - a seed per record: drawn from the entropy stream at first exec, saved in the
      `CommandRecord`, and pushed around exec; a re-run pushes the same seed. Since the seed is
      random, no per-document salt is needed;
    - discard must free the first run's ids before the re-run, or `create`'s collision retry
      takes the next id and the run diverges;
    - a seed alone isn't enough: identical ids also need identical calls in the same order,
      which only a locked context gives, so deterministic ids alone don't earn `RerunSafe`;
    - the executor checks the seed stack's depth around exec and unwinds a leaked push;
    - separately, Library's SipHash key (`lib/library.cc:58`, `lib/block_io.cc:395`) comes from
      `newLocalId()`, and would become predictable under a pushed seed; it needs a
      `Runtime::secretSeed()` that always reads OS entropy.

## 9. Pressure test record

### Review 1 (2026-11-30, of v1; fresh-context agent; read the code, no experiments)

The main author checked each finding against the code before applying it. All were confirmed;
none was rejected. One was applied more broadly than stated (I3).

**Blocking:**
- **B1. Preflight refused when an earlier step of the same pass would restore the block.**
  `canUndo` reached the block through `held()` (`edit_command.h:517-531`), which fails when the
  block isn't Live. Examples: a group `[complex.set on X, delete X]` undone, and a record
  `[create or duplicate X, complex.set on X]` redone. With OQ-D1 such refusals are permanent.
  → v2: preflight reaches the journal through the weak `cell_` and leaves Live and depth
  checks to the act (§3.3.6); the general rule is in §3.2.5; `SetProperty`'s slots answer Ok
  for an owner that isn't Live; claim 5 revised; both cases added to D4.
- **B2. Roll-forward's redos took the undo's sticky error as their own.** `CommandRecord::redo`
  passes slot results through `withSticky` (`executor.cc:170-178`, used at `:190`, `:206`), so
  every roll-forward would end `Partial`. → v2: take the sticky error before rolling forward
  and set it again, combined, after (§3.2.6); D5 tests a failing sub that isn't the newest,
  with `redo` slots above it.

**Important:**
- **I1. With OQ-D1 "keep", one journal clear blocks all older undo.** → v2: the consequence is
  stated in §7 and §4; the revisit is pending with the owner (§8).
- **I2. TS slider drags couldn't use `complex.drag`.** TS `writeInteractive` calls a raw
  `setValue` inside `updateInteractive` (`run.ts:138`, `run_facades.cc:275-282`), so
  `write_open` is 0 and the setter refuses; TS `set` is gated to `exec` (`facades.cc:462`).
  Also, `update_path` rolled back the previous tick on each call, so a drag writing two paths
  per tick lost the first. → v2: an optional `writeInteractive` command slot that the facade
  calls (§3.2.3, D0); the drag command keeps every path written and re-applies them all in
  each new savepoint (§3.3.7), tested in D6.
- **I3. A command without a `redo` slot that sets a complex recreates DU's redo-less-parent
  problem.** Its redo runs `exec` again; releasing the old sub's undone transaction drops the
  undone ones above it (`journal.h:190-199`), and a later redo clears the journal. → v2:
  `runUndoable` refuses when any record on the executor's stack lacks `redo`. The review named
  only the immediate parent (`stack_.last()`); a redo-less grandparent re-runs `exec` too, so
  v2 checks every ancestor (§3.2.1, D0, D1).
- **I4. Fold bookkeeping.** `byteSize` was stale after a fold (`edit_command.h:389-392`; the
  history re-measures at `executor.cc:303-305`). After a merge, `last_issued` named the vanished
  upper id (`:125`), so the next tick's top check (`:166`) would clear. A head with no handles
  (a tick that changed nothing) couldn't fold. → v2: `foldFrom` calls `measure` (§3.3.4), sets
  `last_issued` after a merge (§3.3.5), and accepts a side without handles; D1 and D7 tests.
- **I5. Groups and `rewindGroup`.** → v2 (§3.2.4):
  - (a) `rewindGroup` needs D3 and D5: moved to its own stage D5b; D2 ships without it;
  - (b) folds only into subs at or above the innermost mark;
  - (c) marks reset if a barrier splits a group, and are clamped when `revertHead` pops group
    subs;
  - (d) the open-group refusal comes after undo's interactive cancel (`executor.cc:778`), so
    Escape still cancels a drag in a group;
  - (e) `rewindGroup` runs one preflight session and roll-forward across its whole span;
  - (f) a TS `withGroup` helper with `finally`, if groups are exposed to TS;
  - (g) `clearHistory` discards an open group; a direct `LinearHistory::clear()` is
    described;
  - (h) all three calls are Busy while a graph evaluates.
- **I6. Claim 5 was also false for `SetProperty`, and pass 1 missed the schema check.**
  `SetProperty`'s undo can fail on resolution, on a dynamic read-only hook
  (`resolve.cc:776-780`) or on `sameLibrary`. `undo_internal` clears on a schema-version
  mismatch (`editor_impl_txn.h:399-407`) that pass 1 doesn't check. → v2: `SetProperty` gets
  `canUndo`/`canRedo` (§3.2.5); `EditCommand`'s preflight checks each transaction's
  `schema_ver` (§3.3.6).
- **I7. Redo outcomes and exceptions.** Redo's roll-back failures arrive only as sticky errors;
  roll-forward must not run for `cancel` and the destructor; `preflightRedo` must not visit
  the subs of a parent without `redo`. → v2: `redo` returns an outcome too, roll-forward is off
  for both, and redo-less parents are visited alone (§3.2.5, §3.2.6); D3 and D5 tests.

**Minor** (all applied):
- Drivers override through `OverrideProvider` (`drive/drive.h:44-62`), not `setValue`: §1 and
  §4 reworded.
- Registration asserts that complex members never have `NoUndo` (§3.3.1).
- The custom column in D1 is created before the editor runs (`SchemaChanged`,
  `editor_impl_txn.h:175-182`).
- `write_open` is per block, not per command: the case of a sub that isn't an `EditCommand` is
  documented (§3.3.2).
- §3.3.3: inside `edit()` it is `in_exec` that refuses the sub, not the executor.
- Foreign preflight slots report through the sticky error, which is collected after each call
  (§3.2.5).
- `ctx.preflight()` is set by `CommandRecord::preflightUndo`/`preflightRedo`, not "the
  executor" (§3.2.5).
- `cancelGesture` on a gesture inside a group record now fails instead of silently doing
  nothing (§3.2.2).
- Struct-level handler inheritance was ambiguous: the level is cut (below).

**Addendum on OQ-D6 (persistent-ID keys):**
- *Important.* No ID-to-row lookup exists: `EditIndex::ids_` holds counts only
  (`editor_index.h:369`), queried by `id_count` and `duplicates()`. → v2: the lookup is a named
  D1 deliverable with its own test, updated in `count_id`, flushed before datapath reads
  (§3.3.1). (The review placed the updates in `add_row`/`remove_row` around `:227-238`; in
  the code they are in `count_id`, `:225-240`, called at `:272` and `:283`.)
- *Important.* Key encoding: `KeySegment` handles are `int64`, `PersistentId` is 128-bit. →
  v2: 32-hex-digit string keys, never truncated (§3.3.1); D1 tests a round trip.
- *Minor.* Duplicate IDs are possible (validation error, `ValidateMode::None`/`OnCommit`,
  builder codes) and `kNoId` elements have no key. → v2: ambiguous lookups fail; `kNoId`
  canonicalisation fails, with the open point that live elements may never carry it.
- *Minor.* Only verts, edges and faces have ID slots (`editor_impl_txn.h:63-66`). → v2: only
  those are exposed; watchers see NotFound after a split, not a retarget.

**Stages:**
- D4 needs D2; D6 needs D3 and D4.
- D6's injected undo faults now come from a test command in `dcc_rig.h`.
- D1's adjacency mutant would survive through the executor, since coredcc only folds adjacent
  records. → v2: a direct `foldFrom` unit test.

**Cuts** (applied as recommended):
- D7 (`merge_top`) is deferred while `complex.drag` is the drag standard. The design, claim 6
  and OQ-D8 are kept.
- The struct-level handler is cut: member and block-type levels only (§3.2.1).

**Left to the owner** (§8): OQ-D1 revisit, OQ-D3, OQ-D5, OQ-D9. (Since decided: OQ-D1, a lost history becomes a barrier; OQ-D3, refuse; OQ-D5, `checkUndo`/`checkRedo`; OQ-D9, allow re-running `exec`, with the re-run rule of §3.2.7 replacing I3's refusal.)

## 10. Implementation record

Nothing is implemented yet.
