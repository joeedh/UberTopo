# Datapath writes into complexes, undo groups, preflight and roll-forward

- **Status:** v3, after two fresh-context reviews (§9). **Implemented through D6** (§10):
  D8, D1, D4 and D6 in UberTopo (branch `delegated-undo`); D0, D2, D3, D5 and D5b on coredcc
  master (`82c9899`, which UberTopo pinned until 2026-12-03; then `c78209c`; since 2026-12-04 `0e5e51d`, which gives coredcc's hostile-layout tests more time in Debug and adds list, struct and bytes values). D7 is deferred (OQ-D8 waits on it). OQ-D10 is
  coredcc's plan `2026-12-02-rerun-determinism.md` (docs PR #13).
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
  - After review 2, the owner decided how each of its findings is fixed; v3 applies those
    decisions (§9).

## 1. Goal and scope

**Goal:**
- A complex's members can be written by path (`setValueUndo`), and every such write is undone
  and redone by the complex's journal, never by calling the setter again.
- No datapath write is an outside write or an uncommanded commit, so none clears a complex's
  journal.
- One UI action that writes several blocks can be one undo step (a group).
- An undo or redo either completes, or changes nothing and reports why. Reaching a lost
  history changes nothing either: undo stops there, as at a barrier, and leaves a notice
  (§3.2.6). The only exception is a failure while acting whose roll-forward also fails, and
  that is reported.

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
- `cancelGesture` acts through `revertHead`, so it follows `revertHead`'s rules for a
  rolled-forward undo and for `HistoryLost` (§3.2.6, "Other callers").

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
  - `endGroup` is Busy while an interactive command is open (next bullet), so the destructor
    can't end its level during a drag. It then asserts in debug builds and logs a warning in
    release builds, and the executor records a pending end for that level. The pending end
    runs when the drag commits or is cancelled, so the group never stays open silently.
  - Until the pending end runs, the group counts as open, so an undo is refused as for any
    open group (OQ-D2) and doesn't cancel the drag. The user cancels the drag first, which
    runs the pending end; the next undo then undoes the whole group as one step (owner,
    2026-11-30).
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
  - A `RolledForward` outcome, or a preflight answer of `HistoryLost`, returns the error and
    leaves the group open and unchanged (§3.2.6, "Other callers").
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
  (named per OQ-D5), bound with `BIND_OPTIONAL_METHOD` like `redo` (`command.h:104`). They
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
  answer that isn't Ok (a refusal or `HistoryLost`, §3.2.6) stops the pass and is returned with
  the command's name.
- **A check must not depend on state an earlier step of the same pass changes.** The main
  case is whether a block is Live. A group `[complex.set on X, delete X]` undone restores X
  before the set's undo runs. A record `[create or duplicate X, complex.set on X]` redone
  makes X before the set's redo. A check that reads X's Live state refuses both, and with
  OQ-D1 the refusal would be permanent. So slots check what they own (journal handles, stored
  values) and leave Live-ness and resolvability to the act. §3.3.6 does this for
  `EditCommand`.
- **`SetProperty` gets the slots.** Its undo and redo can fail on `sameLibrary`, on a path that
  no longer resolves, or on a member a dynamic hook made read-only (`resolve.cc:776-780`).
  Its slots check all three:
  - a `sameLibrary` mismatch answers `HistoryLost`: the record's Library is gone for good;
  - a path that fails with NotFound while the owner block is Live answers `HistoryLost`, for
    example after a `NoUndo` rename of a keyed item;
  - a member a dynamic hook made read-only answers an ordinary refusal, since the hook can
    change its answer;
  - when the owner block isn't Live, they answer Ok, for the reason above.
- **Who preflights:**
  - `LinearHistory::undo` and `redo`, before moving the cursor. A refusal returns the error
    and changes nothing: the cursor, the redo side and `headValid_` stay as they were.
  - `rerunHead`, before `popHead` (`executor.cc:850`). `revertHead`, before each pop.
    `rewindGroup`, over its span. What these do with each outcome is in §3.2.6, "Other
    callers".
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
- **The `HistoryLost` code.** A preflight answers `StatusCode::HistoryLost` when what it owns
  can never be undone (or redone) again. The code is internal between a preflight and the
  history: `LinearHistory::undo` and `redo` never return it, and the other callers return it
  as an ordinary error.
  - It is appended after `Internal` (`base/status.h:23-35`), so existing codes keep their
    numbers. `newErrorStatus` caps codes at `Internal` (`bind/facades.cc:162-167`); the cap is
    raised to the last code, so a script command's `checkUndo` can answer `HistoryLost`
    instead of having it turned into InvalidArgument. The TS enum is generated
    (`coredcc-gen/coredcc/StatusCode`) and gets the entry when the bindings are regenerated.
  - Who answers it: `EditCommand` for a cleared journal (a generation mismatch), an unowned
    transaction on top (the uncommanded-commit case), a stale journal, a `schema_ver`
    mismatch, or a missing journal cell (§3.3.6); `SetProperty` for a `sameLibrary` mismatch,
    or NotFound while the owner block is Live (§3.2.5). Each cause is permanent (claim 9).
  - Ordinary refusals (`Refused`) stay for causes that can pass: a transaction left open, a
    member a dynamic hook made read-only, and a block that isn't Live yet (the preflight
    answers Ok for that one, and a failure in the act rolls forward).
- **What `LinearHistory` does:**
  - `Done`: as today.
  - `Refused`: nothing changed, so move the cursor back to where it was, keep the record and
    the redo side, and return the error. This is the change from today, where the record and
    everything after it are dropped (`executor.cc:382-390`).
  - `RolledForward`: nothing changed either, so the cursor and the redo side stay and the error
    is returned. Whether the record stays undoable depends on whether its failure can pass:
    - when the command whose undo failed has no `checkUndo` slot, nothing predicts that its
      undo will ever succeed, so the history sets a barrier above the record (as for
      `HistoryLost`, below), sets the notice, and returns the error;
    - when that command has a `checkUndo` slot and the check passed, the record is kept,
      still applied, so a later undo can try again;
    - when the same record rolls forward again on the next undo attempt, with no other history
      change in between (no push, undo, redo or clear), the history sets the barrier then.
    - To decide this, the outcome also says whether the failing command had a check slot, and
      `LinearHistory` remembers the last rolled-forward record until any other history change.
  - **`HistoryLost` becomes a barrier (OQ-D1, decided 2026-11-30).** `LinearHistory::undo`
    then:
    - undoes nothing, and sets `floor_` to the cursor, as `pushBarrier` does
      (`executor.cc:323-330`), so this record and everything older can't be undone;
    - returns ok, because an ok `Status` is a null pointer with no message
      (`base/status.h:44-49`), and records the reason in a new `LinearHistory::lastNotice()`:
      "nothing more to undo: the history of <block> before this point was lost". The next
      undo, redo or push clears the notice;
    - `canUndo()` is false from then on;
    - keeps the redo side;
    - releases the records below the floor at once, oldest first as eviction does, so their
      pins and journal transactions don't wait for the budget.
    - In a group or composite, one lost sub puts the barrier above the whole record, so the
      record is never half undone.
  - **TS reads the notice** with `cdcc.historyNotice(ctx)`, which returns the message or null
    (always null for a history that isn't a `LinearHistory`). TS `cdcc.undo` returns nothing
    (`bind/ts/index.ts:180-182`), so this is its only way to see why undo stopped.
  - **Redo** of a record whose preflight answers `HistoryLost` (its journal was cleared after
    it was undone) can never succeed either: `LinearHistory::redo` drops that record and the
    redo side above it, returns ok, and sets the same kind of notice, instead of refusing
    forever.
  - `Partial`: as today. Drop the record and everything after it, because what is applied is
    unknown.
- **Other callers** (`rerunHead`, `revertHead` and through it `cancelGesture`, and
  `rewindGroup`):
  - On `RolledForward`, `rerunHead`, `revertHead` and `cancelGesture` push the popped record
    back and return the error. Today they discard the popped record when undo leaves a sticky
    error (`executor.cc:855-861`, `:910-913`). After a roll-forward the record is still
    applied, and discarding an applied `EditCommand` releases a done transaction that isn't the
    oldest, which clears the journal (`journal.h:164-188`). `rerunHead` already pushes the
    record back after a failed run (`:885-888`).
  - On `HistoryLost` from their preflight, they refuse with that error and change nothing.
    They set no barrier; the next plain undo sets it.
  - `rewindGroup` on `HistoryLost` or `RolledForward` returns the error and leaves the group
    open and unchanged (§3.2.4).
- **Redo** keeps its current roll-back (`executor.cc:208-212`). After a preflight refusal or a
  failure whose roll-back succeeded, the record and the redo side stay. When the roll-back
  fails (`Partial`), today's truncation applies.
- **Host adaptors** that call `rec->undo(ctx)` and treat any sticky error as a failure keep
  working: they expire the record where `LinearHistory` would keep it, which loses history but
  never state. They need nothing new to stay correct (unverified, §2).
  - A host adaptor whose `ctx` has no executor makes `CommandRecord::redo` fall back to a bare
    `exec` (`executor.cc:189-190`). A roll-forward that re-runs a sub then can't run that
    sub's own subs, and ends `Partial` (§4).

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
  - **Every other native built-in with a `redo` slot gets a recorded decision in D0,** each
    with a test. Today that is every native built-in except `core.block.purge`, which is
    `NoUndo` and runs no subs (`block_commands.cc:417-424`, `:450-452`). Review 2 named:
    delete, duplicate, append, attach, set parent, set transform type, set rotation mode,
    membership, `core.graph.edit`, the driver commands, and the tool commands (elements and
    stroke). D0 enumerates the registered built-ins and records a decision for each one it
    finds.
  - `core.block.delete` is a candidate for `RerunSafe`, since an undone discard only unpins.
    D0 confirms it.
- **Consequences:**
  - Roll-forward may redo a re-run sub by running `exec` again (OQ-D9): its subtree holds no
    journal-based command.
  - A TS command without `redo` can't set complex members; it gets the refusal, with a message
    saying to add a `redo` slot.
  - A TS command without `redo` that calls a built-in with a `redo` slot is refused until that
    built-in is marked `RerunSafe` (§7).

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
- An item's `PointerRef` carries the `ComplexBlock<C>*` and the element. A setter reaches the
  journal cell through it, and the editor only through the `EditSession` the cell holds during
  a write scope (§3.3.2). A getter reads through `const` access only (§3.3.8).
- **Collections are keyed by persistent ID** (OQ-D6, decided 2026-11-30), never by row.
  Canonical paths, `StableRef`s and fold keys then keep naming the same element after rows
  are freed and reused, and after undo and redo move them.
  - **No ID-to-row lookup exists today.** `EditIndex` keeps
    `std::map<PersistentId, uint32_t> ids_[3]` (`editor_index.h:369`) as counts only. Its only
    queries are `id_count` (`:127-132`) and `duplicates()`, used by `Editor::id_used`
    (`editor_impl_txn.h:1121-1125`) and the `IndexIds` validator oracle (`editor.h:577`).
  - **The lookup is a named D1 deliverable.** `ids_` maps an ID to `{count, row}`, updated
    where the counts are (`count_id`, `editor_index.h:225-240`, called at `:272` and `:283`).
    The lookup is a `const` query: the index becomes a `mutable` member, flushed lazily inside
    the query (`idx_.flush(k_)`, as the non-const `id_used` does today,
    `editor_impl_txn.h:1121-1125`). So getters and canonicalisation work through `const`
    access and never need the mutable editor that option 1 withholds (§3.3.8). The editor is
    single-threaded, so the lazy flush needs no lock. Its own test:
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
  - **One canonical spelling.** A key is exactly 32 lowercase hex digits. Other spellings
    (uppercase, a `0x` prefix, fewer digits) fail with InvalidArgument, so equal IDs always
    give equal `StableRef`s and fold keys.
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

- `JournalCell` gets a **write scope**: `write_open` (a counter), the `EditSession*` of the
  open transaction, and the owning record (the `CommandRecord` of the `EditCommand` that
  opened the transaction). All three are set together, only while an `EditCommand`'s own code
  is inside a transaction it opened, and cleared together:
  - in `EditSession::txn`, around the body;
  - in `EditCommand::update`, around the live savepoint's body.
- A setter checks `write_open > 0`. Otherwise it returns FailedPrecondition, "a complex is
  written only through an EditCommand: use setValueUndo", and writes nothing.
- A setter takes the editor from the cell's `EditSession` (`Editor::set_attr`,
  `Editor::set_position`), never from the block. So mutable access to the editor is tied to
  the open transaction, as option 1 of §3.3.8 requires.
- The check is on `write_open`, not on `editor.depth() != 0`. Between live updates an
  interactive command's outer transaction is open (`edit_command.h:175-186`), and a write
  there would land outside the live savepoint. A host that left a `begin()` open is also
  refused.
- **`write_open` is per block, not per command.** A command that isn't an `EditCommand`, run
  as a sub from inside an `EditCommand`'s transaction body, can write the block with a raw
  `setValue`, and the write joins that transaction. Its own undo then can't write the block (it
  runs outside any transaction) and fails. Such commands must not record their own undo of
  complex members. Through `setValueUndo` they are refused, because the handler checks the
  write scope's owner (§3.3.3, step 2).
- A setter's edit failure returns the `EditCode` as a `Status`. The enclosing `txn` rolls back.

#### 3.3.3 The handler and `ubertopo.complex.set`

- **The handler** (registered on the block type):
  1. Resolve the target block from `rp.canonical.owner`. Refuse if it isn't Live.
  2. If the block's `write_open > 0`, an `EditCommand` is inside a transaction on this block.
     If the executor's innermost running record is that `EditCommand`'s record (the write
     scope's owner), call `setValue` directly; the write joins that transaction. Otherwise
     refuse with FailedPrecondition, naming the running command.
     - Why: a sub without a `redo` slot, run from the `EditCommand`'s body, would otherwise
       write into the parent's transaction. On redo, subs are redone before the parent
       (`executor.cc:196-207`), so the sub's `exec` would run again with no write scope open,
       be refused, and the parent's redo would fail and truncate the redo side.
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
    inside its write scope (§3.3.2).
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
    the pass is still to restore the block (§3.2.5). It skips `held()`'s Live check and leaves
    it to the act. If the cell is gone (the block was destroyed), it answers `HistoryLost`.
  - When the block is Live, it checks the editor's depth: a transaction left open answers an
    ordinary refusal, since closing it lets the undo pass. No earlier step of a pass opens or
    closes a transaction, so this obeys §3.2.5's rule.
  - When the block is Live, it checks `journal_stale()`: a stale journal (an outside write)
    answers `HistoryLost`, because the act would clear the journal
    (`editor_impl_txn.h:399-407`). It skips the check when the block isn't Live, since the
    complex can't be read.
  - it reads `d = ctx.preflight()->counter(cell)`, the number of transactions on this journal
    that earlier checks in the pass have virtually undone, and checks handle `k` against
    `j.txn(undo_count - 1 - d - k)`, with `d + h_.size() <= undo_count`;
  - it checks each of those transactions' `schema_ver` against the complex's current group
    schema versions, when the block is Live. Undo clears the journal on a mismatch
    (`editor_impl_txn.h:399-407`), and pass 1 doesn't check it today. A mismatch answers
    `HistoryLost`: schema stamps never repeat (`group.cc`, `next_version`) except when the
    editor's own undo or redo of a column add restores them (§3.3.8), so a mismatch can't
    heal;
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
- **Classification.** These answer `HistoryLost`, which `LinearHistory` turns into a barrier
  (§3.2.6, OQ-D1): a generation mismatch, an unowned transaction on top, a stale journal, a
  `schema_ver` mismatch, and a missing cell. A transaction left open answers an ordinary
  refusal, because it can pass.

#### 3.3.7 Slider drags: the recommended standard

- **Recommended: an interactive command,** `ubertopo.complex.drag` (Interactive, input
  `block`).
  - The tool calls `beginInteractive` at drag start.
  - Each write goes through the `writeInteractive` slot (§3.2.3), from C++ or from TS's
    `writeInteractive`. The command keeps the latest value of every path written since the
    drag began. Each write rolls back the previous savepoint, opens a write scope (§3.3.2),
    and calls `setValue` for every kept path in a new savepoint. So a drag that writes two paths per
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
    `const topo::Complex<C> &complex() const`, plus `const` queries such as the persistent-ID
    lookup (§3.3.1). `complex_bytes(Complex&)` (`complex_block.h:79`) takes a
    `const Complex&` instead.
  - Mutable access to the editor goes only to `EditSession` (a `friend`, or a passkey type
    only `edit_command.h` can make). Setters get the editor from the `EditSession` their
    journal cell holds during a write scope (§3.3.2); nothing else hands it out.
  - `EditSession::complex()` returns `const Complex&`; bodies edit through `editor()`.
    `Editor::complex()` (`editor.h:127`) stays mutable, but nothing outside the adapter can
    reach a held complex's editor.
  - **Adding a column** is an editor barrier transaction (`Editor::ensure_column`), since a
    column added from outside is an outside write (`docs/debugging.md`, "Adding a column to a
    complex clears its undo history").
    - Its undo restores the snapshot, which restores `schema_version_` (`restore_snapshot`).
    - Its redo restores the exact schema stamp the add produced, not a new one. With a new
      stamp, every later transaction's recorded `schema_ver` would mismatch after an
      undo/redo cycle, and undoing them would clear the journal (`editor_impl_txn.h:399-407`).
      So the barrier records the stamp after the add, and redo sets it.
  - **`freeze` on a held complex is out of scope** (changed during D8). The editor refuses
    every primitive on a frozen complex (`EditCode::Frozen`, "thaw it first"), so a held
    complex, which is the editing form, stays thawed. Freezing for export or I/O works on a
    copy, which is unbound (option 2).
  - `create_complex_block` takes the complex by value, so a caller can't keep a mutable
    reference into it. This doesn't stop a mutable `page_write` span taken earlier, because
    spans survive a move. That is a documented limit; the version checks still catch its
    effect later.
  - Tests that simulate outside writes (`dcc_rig.h` `outside_write`, the S3/S4 cases) use a
    test-only backdoor, in a header only tests include:
    - `dcc::test_access::mutable_complex(ComplexBlock&)`;
    - `dcc::test_access::mutable_editor(ComplexBlock&)`, for tests that make uncommanded
      commits through the editor (`r.data(h).ed.rebuild_regions()`,
      `test_dcc_commands.cc:56`, `test_dcc_random.cc:380`).
    - Each returns a scope object that holds the write guard open while the test writes, so
      the version checks keep their coverage.
- **Option 2: a debug-build write guard in litestl.**
  - A `litestl::attr::WriteGuard` object: a locked flag and an open depth. The depth is a plain
    member, not `thread_local`: a thread-local counter would be shared by every complex on the
    thread, so one complex's open scope would open all of them.
  - **Binding belongs to the destination object.** An `AttrGroup` (and the `PoolStore`) can be
    bound to a guard, and passes it to its columns' stores.
    - Copy and move construction produce unbound objects. `io::write` copies the complex and
      canonicalises the copy (`topo/io.cc:141-146`), and `duplicate` copies it and runs
      `collect_geometry` (`complex_block.h:116-117`); both then run on an unbound copy without
      unlocking anything. The binding can't travel with copies anyway, because `AttrGroup`
      copies share columns (`group.cc:32-38`).
    - Copy and move assignment keep the destination's binding, bind the new columns to it,
      and are themselves checked mutations. This covers `restore_snapshot`'s
      `k_ = std::move(snapshot)` (`editor_impl_curves.h:345-349`, every barrier undo) and
      `Column::permute`'s `store = std::move(out)` (compact). `PagedStore`'s move assignment
      is defaulted today (`paged_store.h:266-267`) and calls no `touch()`, so it gets an
      explicit check.
    - `AttrGroup::read`, `migrate_from`, `ensure` and `remove` rebind the columns they create
      or replace.
  - **What is checked:** `PagedStore::touch()` (every column mutation goes through it), a
    schema change in `AttrGroup` (add or remove a column), and every `PoolStore` mutation:
    `intern`, `collect` (`pool_store.h:133`), `canonicalize`, `read`, `import`, `import_rows`
    (which also writes a column), `add_pool`, and assignment. When the guard is locked and not
    open, they report the write and abort, naming the guard's label and the kind of write, so a debugger or crash dump
    shows the writer's stack.
  - **Where the editor opens it.** Opening the guard in each write helper misses writes:
    `set_attr` calls `touch(g, row)` and then `col.set_bytes` (`editor_impl_face.h:611-613`);
    rollback's `restore` writes with `set_bytes`, undoes the domain and resizes the group
    (`editor_impl_txn.h:322-345`); `propagate` calls `gr.mix` (`:970`); `run_barrier` calls
    `topo::compact(k_)` (`editor_impl_face.h:661`); curve code interns through store helpers
    (`curves/approx.cc:444`, `offset.cc:346`). Opening it for a whole transaction doesn't work
    either: a drag keeps its outer transaction open between updates, and that is exactly the
    window in which outside writes must be caught. So the editor opens the guard (a scoped
    counter) in `Prim`, the RAII scope of each primitive (`editor.h:380-389`), and in `begin`,
    `commit`, `rollback`, undo, redo, barriers and collects. Each of these covers one bounded
    call.
  - `ComplexBlock` locks the guard when it takes the complex.
  - **Build switch:** a litestl option that sets `LITESTL_WRITE_GUARD` as a PUBLIC compile
    definition on the litestl target; debug presets turn it on. Not `#ifndef NDEBUG` in each
    translation unit: `LITESTL_ATTR_CHECKS` already changes the store's layout
    (`paged_store.h:43-49`), and a per-TU switch would let two translation units disagree on
    the layout. Release hot loops pay nothing; in release builds the version checks stay as
    the safety net.
  - It is a litestl change: committed in the submodule, pushed to a feature branch, and the
    submodule pointer bumped (CLAUDE.md).
  - **Limits:**
    - a mutable span or page pointer obtained while the guard was open and written after it
      closed isn't caught, because the write doesn't call `touch()` again. The version check
      still catches its effect later;
    - plain complex members that aren't stores (`regions_dirty`, `caches`, `frozen_stamp`)
      are invisible to the guard. Option 1 covers them at compile time.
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
| A sub's undo fails after preflight passed | The subs undone in this pass are redone and the error is reported. If the failing command's `checkUndo` passed, the record stays applied and in the history. If it rolls forward again on the next attempt, or the failing command has no `checkUndo`, the history also sets a barrier above it, with a notice (§3.2.6) |
| `rerunHead`, `revertHead` or `cancelGesture` whose undo rolls forward | The popped record is pushed back, still applied, and the error is returned |
| `rerunHead`, `revertHead`, `cancelGesture` or `rewindGroup` whose preflight answers `HistoryLost` | Refused with that error; nothing changes. The next plain undo sets the barrier |
| A host adaptor whose `ctx` has no executor rolls forward a sub without a `redo` slot | `CommandRecord::redo` falls back to a bare `exec` (`executor.cc:189-190`), which can't run subs, so the outcome is `Partial` |
| Roll-forward's redo fails | `Partial`: both errors are reported. `LinearHistory` drops the record and everything after it (today's rule) |
| Same-block subs, and the failing `EditCommand`'s refusal cleared its journal | Its siblings on that block can't be redone (generation), so the outcome is `Partial`. This needs a write the preflight didn't see, such as an outside write during the undo |
| A record whose history was lost (`HistoryLost`: a cleared or stale journal, an unowned transaction on top, a schema mismatch, a missing journal cell, or a `SetProperty` whose Library or path is gone) | Undo returns ok, undoes nothing, and stops there as at a barrier: this record and everything older can't be undone, on any block. The reason is in `lastNotice()` (TS: `cdcc.historyNotice(ctx)`). A redo of such a record drops it and the redo side above, with a notice (OQ-D1; §3.2.6) |
| An `UndoGroup` destroyed while a drag is open | Debug builds assert; release builds log a warning. The group's end is pending and runs when the drag commits or is cancelled (§3.2.4) |
| `setValueUndo` on a complex from a sub running inside an `EditCommand`'s transaction body | The handler refuses, because the innermost running record isn't the write scope's owner; the sub's exec fails (§3.3.3) |
| A persistent-ID key not spelled as 32 lowercase hex digits | InvalidArgument (§3.3.1) |
| Debug build: a held complex's store or schema is written outside an editor scope | The write guard aborts naming the guard's label and the kind of write (§3.3.8) |

## 5. Stages

coredcc stages are PRs to coredcc (to a feature branch, merged once its pre-commit gate
passes), then UberTopo uses them through `UBERTOPO_COREDCC_DIR` (DU §4).

| Stage | Repo | Work | Exit criteria |
|---|---|---|---|
| D0 | coredcc PR | Undo modes: member and block-type handlers; `runUndoable`; the re-run rule in `runSub` and `CommandFlags::RerunSafe` on `core.property.set` (§3.2.7), with a recorded decision and a test for every other native built-in with a `redo` slot; `CommandRecord::gesture()`; generalised `cancelGesture`; the `writeInteractive` slot and facade (§3.2.1–§3.2.3) | `tests/command/test_command_values.cc`: a handler on a member and on a block type each replace `core.property.set`; a member's `NoUndo` wins over a block-type handler; the handler gets the gesture id; `runSub` refuses a sub with `redo` and without `RerunSafe` under a parent, and under a grandparent, without `redo`, and allows a re-run sub, a `RerunSafe` sub (`core.property.set`), and any sub under a parent with `redo`; redo of a re-run parent with `cdcc.set` subs gives the same values; `cancelGesture` reverts a non-`SetProperty` record with the gesture, stops at one without, and fails on a group record holding the gesture. A table in the PR records the `RerunSafe` decision for every native built-in with a `redo` slot (§3.2.7), each with a test: a built-in marked `RerunSafe`, run under a redo-less parent, redoes to the same state; an unmarked one is refused by `runSub`. `tests/command/test_command_finish.cc` or a new file: `writeInteractive` reaches the slot when present and `setValue` when not. `tests/wasm/ui.test.ts`: the TS forwarder. Gate passes |
| D1 | UberTopo | §3.3.1–§3.3.4: the ID-to-row lookup in `EditIndex` as a `const` query (first, with its own test); the minimal struct keyed by persistent ID as 32-lowercase-hex-digit string keys; the `NoUndo` assertion, the write scope (`write_open`, the session, the owning record), setters that take the editor from the cell's `EditSession`, the handler with its owner check, `ubertopo.complex.set`, folding, ChangeBus notices | New `source/ubertopo/tests/dcc/test_dcc_datapath.cc`, against DU's oracle: `setValueUndo` on a face attribute (builtin, and a custom column made before the editor runs) and a vertex `co` undoes and redoes along the hash chain without calling the setter (a counting setter); a raw `setValue` refuses and leaves the version unchanged; a gesture of 20 ticks is one record, and cancel restores the hash; a gesture whose first tick changes nothing still folds; after each fold `byteSize` equals the sum of `txn_bytes`; a write inside an `EditCommand`'s `edit()` joins its transaction (one handle); a write inside its exec outside `txn` fails the exec; a `setValueUndo` from a sub without `redo` run inside an `EditCommand`'s transaction body is refused, and the parent's exec fails; a script-style command without `redo` that sets a complex is refused; no step clears a journal (`JournalCell::clears` all 0); a watcher sees exec, undo and redo; a path to a face keeps naming it after rows before it are freed and reused (a kill, a make, an undo), and the fold key with it; an unknown ID fails NotFound; a duplicated ID (under `ValidateMode::None`) fails as ambiguous; a full 128-bit ID round-trips through a canonical path; keys in uppercase, with a `0x` prefix or with fewer digits fail with InvalidArgument; getters and canonicalisation use only `const` access. The lookup's test: after random edits, undo, redo, `compact` and its undo, the lookup equals a fresh index's. A direct `foldFrom` unit test on two hand-made commands whose transactions aren't adjacent. Mutants: setter without the `write_open` check; handler step 2 without the owner check; `foldFrom` without the adjacency check (caught by the unit test); `foldFrom` without `measure` |
| D2 | coredcc PR | Groups without `rewindGroup` (§3.2.4); `clearHistory` | New `tests/command/test_command_groups.cc`: one undo step for three commands; redo in order; nesting; empty and one-sub groups; a one-sub group folds into the history's head and `rerunHead` works on it (OQ-D7); folding inside a group, and not below the innermost mark; `rerunHead` refused on a group; undo, redo and `rerunHead` refused while a group is open, while undo still cancels a drag inside one; `revertHead` inside a group clamps marks; an interactive command committed inside a group; an `UndoGroup` destroyed during a drag leaves a pending end that runs when the drag commits, and one that runs when it is cancelled (the debug assertion routed to a test hook); an `UndoBarrier` command refused while a group is open, with nothing changed (OQ-D3); `clearHistory` discards an open group; all three calls Busy while evaluating; budget counts the group at `endGroup`; `LinearHistory::validate()` after each case. Gate passes |
| D3 | coredcc PR | Preflight slots, `UndoPreflight`, `SetProperty`'s slots, preflight in `LinearHistory`/`rerunHead`/`revertHead` (§3.2.5); `StatusCode::HistoryLost` (with the raised `newErrorStatus` cap), the barrier, `LinearHistory::lastNotice()` and `cdcc.historyNotice` (§3.2.6) | New `tests/command/test_command_preflight.cc`: a refusing sub leaves every block, the cursor, the redo side and `historyState()` unchanged; the session's counter is shared across subs in undo and in redo order; a redo-less parent's subs aren't visited; a foreign slot's sticky error counts as a refusal; `SetProperty` refuses a dynamically read-only member and answers Ok for a deleted owner; `cancel` never preflights; commands without the slot behave as before (all existing tests pass). `StatusCode::HistoryLost` and the barrier: a test command whose check answers it makes undo return ok with `lastNotice()` set, nothing undone, `canUndo()` false, the redo side kept, and the records below the floor released; the next undo, redo or push clears the notice; inside a group, nothing in the group is undone; a redo answering it drops that record and the redo side above, and sets the notice; `SetProperty` answers `HistoryLost` for a `sameLibrary` mismatch and for NotFound while its owner is Live. `tests/bind/test_bind_foreign.cc` and `tests/wasm/ui.test.ts`: the optional slots through a script command; a script command's `checkUndo` answers `HistoryLost` through `newErrorStatus`; `cdcc.historyNotice(ctx)` returns the message after a barrier and null otherwise. Gate passes |
| D4 | UberTopo | `checkUndo`/`checkRedo` in `EditCommand` through the weak cell, with the depth offset and the schema check (§3.3.6) | `test_dcc_datapath.cc`: a group with two unfolded `complex.set` on one complex undoes and redoes; the same with the offset removed (mutant) refuses. A group `[complex.set on X, delete X]` undoes and redoes; a record `[duplicate X, complex.set on the copy]` undoes and redoes; the same with a Live check in the preflight (mutant) refuses. A group over two complexes where one has a transaction left open refuses as a whole: both hashes unchanged, neither journal cleared. Each `HistoryLost` cause answers `HistoryLost`: a generation mismatch, an unowned transaction on top (an uncommanded commit), a stale journal (an outside write), a `schema_ver` mismatch, and a missing cell. In each case undo stops at a barrier with a notice, every hash is unchanged, and the preflight clears no journal; in a group over two complexes, the other complex's work isn't undone either |
| D5 | coredcc PR | Roll-forward, `UndoOutcome` for undo and redo, roll-forward off for `cancel` and the destructor; `LinearHistory` keeps a rolled-forward record, or sets a barrier for an unchecked or repeated roll-forward; `rerunHead`, `revertHead` and `cancelGesture` push a rolled-forward record back (§3.2.6) | `tests/command/test_command_history.cc`: a parent with three subs (all with `redo` slots) whose second-oldest fails while acting ends with every sub applied, outcome `RolledForward` (not `Partial`: the undo's sticky error must not reach the redos), and the record still undoable after the fault clears; a failing parent rolls every sub forward; a roll-forward whose redo fails gives `Partial` and today's truncation; a redo whose roll-back fails reports `Partial`; nested subs roll forward recursively; a cancel whose undo fails doesn't redo. A rolled-forward record whose failing command has no `checkUndo` becomes a barrier at once, with a notice; one whose check passed is kept, becomes a barrier when it rolls forward again on the next attempt, and is kept when another history change came in between. `rerunHead`, `revertHead` and `cancelGesture` whose undo rolls forward push the record back, still applied, and return the error; the same three refuse with nothing changed when their preflight answers `HistoryLost`, and the next plain undo sets the barrier. A sub without `redo` that ran `cdcc.set` subs is rolled forward by running its `exec` again, with the same values (OQ-D9); a test history whose `ctx` has no executor gets `Partial` from that roll-forward. Gate passes |
| D5b | coredcc PR | `rewindGroup` (§3.2.4) | `test_command_groups.cc`: `rewindGroup` at depth 1 and inside a nested group undoes only that level's subs and leaves the group open and appendable; refuses as a whole when one sub's preflight refuses; rolls forward across top-level subs when one fails while acting, then returns the error with the group open and unchanged; does the same when a sub's preflight answers `HistoryLost`; is Busy during an interactive command. Gate passes |
| D6 | UberTopo | `ubertopo.complex.drag` with the `writeInteractive` slot (§3.3.7); `test_dcc_random.cc` gets datapath sets, gestures, gesture cancels, groups over one and two complexes, drags by path (one and two paths per tick), and injected undo faults. The faults come from a test command in `dcc_rig.h` whose undo fails on demand, optionally after an outside write to a complex, placed in groups beside `complex.set` records | 10,000 steps per seed against DU's oracle with D3's barrier (`canUndo` false after `HistoryLost`, and after an unchecked or repeated roll-forward) and D4's and D5's rules: no clear unless the step allows it; every refused undo leaves every hash unchanged; every rolled-forward undo leaves every hash as before the undo. A drag writing two paths per tick commits both |
| D7 (deferred) | UberTopo | `Journal::merge_top` and its use in `foldFrom` (§3.3.5) | `tests/test_edit_txn_ids.cc` (or a new `test_edit_merge.cc`), `double` and `Lattice`: for random pairs of adjacent plain transactions, undo of the merge equals undo of the two in sequence (content hash and allocator state), and redo equals redo of the two; barriers and schema changes refuse. A 100-tick gesture leaves one transaction, and the next exec doesn't clear (`last_issued`) |
| D8 | UberTopo + litestl | Outside writes stopped at the source (§3.3.8): `ComplexBlock` with private `k`/`ed`, const `complex()` and `complex_bytes`, editor access only through `EditSession`, column adds as an editor barrier (`Editor::add_column`; redo restores the exact schema stamp), a test backdoor for the complex and the editor; litestl `WriteGuard` bound per destination object, checked in `PagedStore::touch`, `AttrGroup` schema changes and every `PoolStore` mutation, opened by `Prim` and the editor's transaction-level calls, locked by `ComplexBlock`, switched by a PUBLIC `LITESTL_WRITE_GUARD` definition | A compile-fail test that host code can't get a mutable `Complex&` or `Editor&` from a `ComplexBlock`, using litestl's `compile_fail` macro with an expected-error regex (`litestl/tests/CMakeLists.txt:112-121`; a bare `try_compile` expected to fail would also pass on an unrelated error). A death-test harness (none exists yet: a child process expected to abort, with its message matched). Debug-build death tests: a column `set`, a column add, and a pool `intern` on a held complex outside any `EditCommand` abort naming the guard's label and the kind of write, and so does a write between two drag updates; the same writes through an `EditCommand` don't. Binding cases: `io::write`'s copy and `duplicate`'s copy are unbound and run without aborting; after `restore_snapshot`'s move assignment and after `Column::permute` (compact), an outside write still aborts. Undo, redo and undo again across a column added through the editor: no journal clear, and the schema stamp after redo equals the one after the add. The S3/S4 dcc tests, `test_dcc_random` included, pass in Debug with the guard on (their outside writes go through the backdoor, which opens the guard). The full Debug suite passes with the guard on (no editor write path misses opening it); litestl's own tests pass. Release builds compile the guard out (checked by `sizeof(PagedStore)` or a symbol check) |

Dependencies:
- D1 needs D0.
- D4 needs D2 and D3.
- D5b needs D2, D3 and D5.
- D6 needs D1, D3, D4 and D5.
- D7 needs D1 only, and waits for a decision to make gestures the drag standard.
- D8 needs nothing, and should come first: D1's setters and every later stage then run with
  the guard on in Debug, so a missed editor write path shows up as an abort, not a clear.
  D1's setters take the editor from the cell's `EditSession` and its getters use `const`
  queries, so D1 compiles against D8's access rules.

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
   **Unverified**: no adaptor is in the coredcc tree. An adaptor whose `ctx` has no executor
   gets a bare `exec` on redo (`executor.cc:189-190`), so its roll-forward of a re-run sub
   ends `Partial`.
8. **No record without a `redo` slot has a journal-based command below it.** `runSub` enforces
   this (§3.2.7), so a re-run, in a redo or in a roll-forward, never discards and recreates a
   journal's transactions. Review 2 checked that coredcc already follows it: the only native
   built-in without `redo` is `core.block.purge` (`NoUndo`, no subs), and every test that runs
   a sub from a redo-less parent runs a redo-less sub.
9. **Every `HistoryLost` cause is permanent**, so a barrier never hides history that could
   have been undone:
   - a cleared journal: generations never repeat;
   - an unowned transaction on top: only code with editor access could undo it off the top,
     and option 1 (§3.3.8) removes that access;
   - a stale journal or a `schema_ver` mismatch: the act would clear the journal, and schema
     stamps repeat only through the editor's own undo and redo of a column add (§3.3.8);
   - a missing cell: the block was destroyed;
   - a `sameLibrary` mismatch: the record's Library is gone.
   - NotFound while the owner is Live is treated as permanent. It could heal only through a
     `NoUndo` edit that restores the old key, and undo doesn't wait for that.

## 7. Risks

- **One journal clear ends older undo** (OQ-D1). When undo reaches the newest record holding
  a cleared complex's handles, the history gets a barrier there, so nothing older can be
  undone on any block. That is the price of never half-undoing a record, and with D8 a clear
  should come only from a bug, a `NoUndo`/`UndoBarrier` edit above others, or a
  `LinearHistory::clear()`. A foreign command whose undo keeps failing ends older undo the
  same way once it rolls forward without a `checkUndo`, or twice in a row (§3.2.6).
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
- **The write guard can't see everything** (§3.3.8): plain complex members that aren't stores
  (`regions_dirty`, `caches`, `frozen_stamp`), and `page_write` spans taken while it was open.
  Option 1 and the version checks cover these.
- **TS macros that call built-ins are refused** under the re-run rule (§3.2.7): a TS command
  without `redo` that calls any built-in with a `redo` slot is refused until that built-in is
  marked `RerunSafe`. Every native built-in except `core.block.purge` has `redo`, so until D0's
  decisions land, such macros need a `redo` slot of their own.
- **Five coredcc PRs** (D0, D2, D3, D5, D5b) before the UberTopo stages that need them.

## 8. Open questions

- **OQ-D1 (decided 2026-11-30: a lost history becomes a barrier):** a record whose
  preflight finds its history lost (`HistoryLost`: a cleared journal, an unowned transaction
  on top) puts an undo barrier at that record (§3.2.6). Undo stops there cleanly, returns ok
  with a notice (`lastNotice()`, review 2 B1), and never half-undoes it. The owner first chose "keep the refused record"; review 1
  (I1) showed that blocks all older undo with a repeating error, and a no-op would give up
  atomicity. Other refusals still keep the record. This also answers DU's OQ-2 (a barrier
  after a journal clear), lazily: the barrier goes where undo meets the lost history, not at
  the clear. Review 2 widened `HistoryLost` to every permanent cause (I4, claim 9) and added
  a barrier for a record whose roll-forward can't be expected to pass (I5).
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
  it can still fold into the head and `rerunHead` still works on it (tested in D2).
- **OQ-D8:** a merged gesture's operation records grow by one per tick. Collapse consecutive
  `SetAttr` records on the same cell at merge time? (Only relevant once D7 is taken up.)
- **OQ-D9 (decided 2026-11-30: allow re-running `exec`):** roll-forward redoes a re-run sub
  through `CommandRecord::redo`, as an ordinary redo does. The re-run rule (§3.2.7) makes
  that safe for journals; the remaining limits are those of every re-run command (OQ-D10).
- **OQ-D10 (for coredcc, outside this plan):** now coredcc's plan
  `docs/plans/2026-12-02-rerun-determinism.md` (docs PR #13, `bd7ad78`, v2 after one review;
  six open questions for the owner in its §8). It departs from the notes below: a sub's seed
  is PRF(parent seed, "sub", k), apart from the parent's direct draws; top-level seeds come
  from the unstreamed source; seeds are drawn at first exec, not at start; no recording
  resolver, but a drift check in every build that fails a re-run whose context hash
  differs; `secretKey()` is always OS randomness; `core.block.duplicate` is the candidate
  for `RerunSafe`. UberTopo's own clients' ids are out of its scope. Before it: re-run
  commands see whatever context exists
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
    subs. (The reset is superseded by OQ-D3: an `UndoBarrier` is refused inside a group, so
    groups are never split. The clamp stays.)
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

### Review 2 (2026-11-30, of v2; fresh-context agent; read the code, no experiments)

Scope: the sections added after review 1 (the §3.2.7 re-run rule and OQ-D9, the §3.3.8 write
guard and D8, the OQ-D1 `HistoryLost` barrier) and whether OQ-D2 to OQ-D7 are applied
consistently. Read against UberTopo `1c394d9` and coredcc `a888090`. The owner decided how
each finding is fixed, and v3 applies those decisions. No finding was rejected.

**Found sound:**
- The §3.2.7 re-run rule. Nothing in coredcc breaks it today: the only native built-in without
  `redo` is `core.block.purge` (`NoUndo`, no subs; `block_commands.cc:417-424`, `:450-452`),
  and every test that runs a sub from a redo-less parent runs a redo-less sub
  (`command_fixture.h:26-31`, `:106`; `test_command_prefix.cc`; `script_fixture.h:152`;
  `spike.test.ts:414-433`; `ui.test.ts:352-365`).
- `RerunSafe` on `core.property.set`. A redo-less parent is re-run only after it was fully
  undone (`executor.cc:159-166`), so the re-run reads the restored old value. Subs never fold
  (`:292-293`), so gesture folding is unaffected.
- OQ-D9. A roll-forward re-run takes the same path as an ordinary redo (`CommandRecord::redo`
  → `execFrame`, `:189-190`, `:613-622`), so `runSub` and `setValueUndo` work inside it. Taking
  the sticky error first is needed for one more reason: `start()` would collect a pending
  sticky error as the sub's `canRun` failure (`:605`).
- The barrier mechanics. `floor_ = cursor_` keeps `validate()`'s `floor_ <= cursor_`; eviction
  decrements `floor_` (`:344`); `head()` returns null below the floor, so `rerunHead` and
  `revertHead` refuse (`:417-420`); keeping the redo side is consistent.
- "Unowned on top" is permanent in practice: only code with editor access could undo it off
  the top, and option 1 removes that access. Setting the barrier lazily and never lifting it
  is conservative and acceptable.
- OQ-D2, OQ-D3, OQ-D4 and OQ-D7 are applied consistently in §3.2.4, §4, D2, D3 and §8, apart
  from the items below.

**Blocking:**
- **B1. "Ok with a warning" can't be expressed.** An ok `Status` is a null pointer with no
  message (`base/status.h:44-49`), and TS `cdcc.undo` returns nothing
  (`bind/ts/index.ts:180-182`). A new code must also pass `newErrorStatus`'s `<= Internal` cap
  (`bind/facades.cc:162-167`) and needs a TS enum entry. → v3: `HistoryLost` stays the
  preflight's answer, internal between the preflight and the history. `LinearHistory::undo`
  and `redo` return ok and record the reason in a new `lastNotice()`, which the next undo,
  redo or push clears; TS reads it with `cdcc.historyNotice(ctx)`. The code is appended after
  `Internal`, and the cap is raised to the last code (rather than placing the code below
  `Internal`, which would renumber existing codes); the TS enum is generated (§3.2.6). D3, D4
  and D5 check the notice; §1, §4 and §8 reworded.
- **B2. The write guard's binding under copy and move was undefined, and both obvious readings
  break.** If the binding travels with copies, Debug aborts in `io::write`
  (`topo/io.cc:141-146`) and in `duplicate` (`complex_block.h:116-117`). If it moves with
  stores, `restore_snapshot` (`editor_impl_curves.h:345-349`) and `Column::permute` strip it,
  and `PagedStore`'s defaulted move assignment (`paged_store.h:266-267`) calls no `touch()`. →
  v3: the binding belongs to the destination object. Copy and move construction give unbound
  objects; copy and move assignment keep the destination's binding, rebind the new columns
  and are checked mutations; `AttrGroup::read`, `migrate_from`, `ensure` and `remove` rebind
  (§3.3.8 option 2). The four paths the review named are D8 test cases.
- **B3. Option 1 shut out the D1 datapath.** Setters must call `Editor::set_attr` and
  `set_position`, and getters needed a mutable editor for the ID lookup (`id_used` flushes the
  index, `editor_impl_txn.h:1121-1125`), but option 1 gave editor access only to
  `EditCommand`/`EditSession`. With D8 first, D1 wouldn't compile. → v3: the journal cell holds
  the open transaction's `EditSession*` during a write scope, and setters take the editor from
  it; the ID lookup is a `const` query over a lazily flushed `mutable` index (§3.3.1, §3.3.2,
  §3.3.7, §3.3.8 option 1, D1, D8 dependencies).

**Important:**
- **I1. Opening the guard in each write helper misses editor writes**
  (`editor_impl_face.h:611-613`, `editor_impl_txn.h:322-345`, `:970`,
  `editor_impl_face.h:661`, `curves/approx.cc:444`, `offset.cc:346`), and opening it for a
  whole transaction leaves a drag's open window unguarded. → v3: the guard is opened in `Prim`
  (`editor.h:380-389`) and in begin, commit, rollback, undo, redo, barriers and collects, with
  the reason stated (§3.3.8). D8 tests a write between two drag updates.
- **I2. Handler step 2 let a redo-less sub of an `EditCommand` write into the parent's
  transaction.** On redo the sub re-runs first (`executor.cc:196-207`) with no write scope
  open and is refused, so the parent's redo fails and truncates the redo side. → v3: the
  write scope records its owning record, and step 2 applies only when the executor's
  innermost running record is that `EditCommand`; otherwise the handler refuses (§3.3.2,
  §3.3.3, §4). D1 test and mutant.
- **I3. `rerunHead`, `revertHead` and `cancelGesture` discarded a rolled-forward record**
  (`executor.cc:855-861`, `:910-913`), which releases an applied transaction and clears the
  journal (`journal.h:164-188`). What they and `rewindGroup` do with `HistoryLost` was not
  specified. → v3: on `RolledForward` they push the record back and return the error; on
  `HistoryLost` from their preflight they refuse and change nothing, and the next plain undo
  sets the barrier; `rewindGroup` returns the error with the group open and unchanged (§3.2.6
  "Other callers", §3.2.2, §3.2.4, §3.2.5, §4). D5 and D5b tests.
- **I4. Permanent failures were classed as ordinary refusals,** so they would repeat on every
  undo and block all older undo (review 1's I1 again): `journal_stale()`, a `schema_ver`
  mismatch (`editor_impl_txn.h:399-407`; stamps never repeat), a missing cell, `SetProperty`'s
  `sameLibrary` mismatch, and NotFound while the owner is Live. → v3: all of these answer
  `HistoryLost`; `Refused` stays for an open transaction, a dynamic read-only member, and a
  block not yet Live (§3.2.5, §3.2.6, §3.3.6, claim 9). D3 and D4 tests.
- **I5. A foreign command whose undo always fails, without a `checkUndo`, blocked older undo
  forever,** undoing and redoing its siblings on each press. → v3: a record whose failing
  command has no check slot becomes a barrier after rolling forward; one whose check passed
  is kept, and becomes a barrier if it rolls forward again on the next attempt with no other
  history change in between (§3.2.6, §4, §7, §8). D5 and D6.
- **I6. Columns added through the editor needed a design.** A snapshot barrier undoes the add,
  but a redo that mints a new stamp makes every later transaction's `schema_ver` mismatch,
  and undoing them clears the journal. → v3: adding a column is an editor barrier whose redo
  restores the exact stamp (§3.3.8 option 1, claim 9). D8 tests undo, redo and undo across a
  column add.
- **I7. D4's exit criteria contradicted each other.** An uncommanded commit is the
  unowned-on-top case, so it can't both refuse and answer `HistoryLost`. → v3: the case that
  refuses as a whole uses a transaction left open, and each `HistoryLost` cause is listed
  separately (D4).
- **I8. The re-run rule refuses TS macros that call built-ins,** since every native built-in
  except `core.block.purge` has `redo`. D0's audit had no exit criterion and §7 no risk. → v3:
  D0 records a `RerunSafe` decision with a test for every native built-in with `redo`, listed
  as the review listed them (§3.2.7, D0); `core.block.delete` is a candidate, to be confirmed
  in D0; new §7 risk.

**Minor** (all applied):
- §3.2.5 still said "names pending, OQ-D5". → removed.
- Review 1's I5(c) ("marks reset if a barrier splits a group") is superseded by OQ-D3. →
  marked in place.
- The guard's coverage lists were incomplete. → every `PoolStore` mutation (`canonicalize`,
  `read`, `import`, `import_rows`, `add_pool`, assignment) is checked, and members that
  aren't stores (`regions_dirty`, `caches`, `frozen_stamp`) are a stated limit of option 2
  (§3.3.8, §7).
- The test backdoor must hand out the editor too, for tests that make uncommanded commits
  through it (`test_dcc_commands.cc:56`, `test_dcc_random.cc:380`). → added (§3.3.8).
- `complex_bytes` (`complex_block.h:79`) must be const, and `freeze` (`freeze.h:32`) on a held
  complex had no route. → `complex_bytes` takes `const Complex&`; `freeze` is an editor
  barrier (§3.3.8, D8).
- The guard build switch. → a PUBLIC compile definition on the litestl target, not
  per-TU `NDEBUG` (`paged_store.h:43-49`); the counter isn't `thread_local` (§3.3.8).
- D8 test infrastructure. → D8 reuses litestl's `compile_fail` macro with an expected-error
  regex (`litestl/tests/CMakeLists.txt:112-121`) and adds a death-test harness.
- Taking the complex by value doesn't stop stale `page_write` spans. → documented as a limit
  (§3.3.8, §7).
- The RAII `UndoGroup` destructor's `endGroup` is Busy during a drag. → it asserts in debug
  builds, logs a warning in release builds, and leaves a pending end that runs when the drag
  finishes (§3.2.4, §4, D2).
- Missing tests. → D2: a one-sub group folds into the head and `rerunHead` works on it. D5:
  roll-forward of a re-run sub with `cdcc.set` subs.
- A host adaptor whose `ctx` has no executor makes a roll-forward re-run end `Partial`
  (`executor.cc:189-190`). → documented (§3.2.6, §4, claim 7) and tested (D5).
- Persistent-ID keys need one canonical form. → 32 lowercase hex digits; other spellings fail
  with InvalidArgument (§3.3.1, §4, D1).
- Records below the floor kept pins and journal transactions until eviction. → released when
  the barrier is set (§3.2.6, D3).

**Inconsistencies between sections** (all fixed):
- D4 against §3.2.6 and §3.3.6 (I7).
- §3.3.8 option 1 against the setters and getters of §3.3.1, §3.3.2 and §3.3.7 (B3).
- §3.2.5 against OQ-D5; review 1's I5(c) against OQ-D3 (minor items above).
- §3.2.6 covered only `LinearHistory`; it now covers every caller that preflights (I3).
- §6 gains claim 8 (the re-run rule) and claim 9 (`HistoryLost` is permanent); §7 gains the
  I8 risk.
- D6's oracle models the D3 barrier as well as D4's and D5's rules.

**Left to the owner:** nothing new. The owner's decisions above were made before v3 was
written.

## 10. Implementation record

### D8 (2026-11-30): outside writes stopped at the source

- **litestl** (submodule branch `ubertopo/write-guard`):
  - `attr/write_guard.h`: `WriteGuard`, `WriteScope`, and `GuardLink`, a store's link with
    the destination-owns-binding rules (unbound when copied or moved, checked when assigned
    to).
  - `PagedStore` checks in `touch()`. `AttrGroup` checks column adds, removals, migration
    and assignment, and binds the columns it brings. `PoolStore` checks every mutation.
  - New: `AttrGroup::ensure_any` (a type-erased `ensure`) and `restore_schema_version`.
  - CMake option `LITESTL_WRITE_GUARD`, a PUBLIC definition on `attr`, on by default in
    Debug.
  - `tests/death_test.h`: a portable death-test harness (the binary runs itself as a child
    with `--death=<name>`). `tests/test_attr_write_guard.cc`: scopes, binding, and 12
    death cases. Documented in `documentation/attributes.md`.
- **UberTopo:**
  - `ComplexBlock` is a class with a private complex, editor and journal cell, and public
    const views (`complex()`, `editor()`, `journal_cell()`). `EditCommand`, `EditSession`
    and `ComplexProvider` are friends. It binds and locks the guard in its constructors.
  - `Complex::bind_write_guard`. `Editor::set_write_guard`; the editor opens the guard in
    `Prim` and in begin, commit, rollback, undo, redo, barriers, interning, collects and
    its destructor.
  - `EditSession::complex()` is const. `complex_bytes` and `snapshot_bytes` take const.
    `create_complex_block` takes the complex by value.
  - `Editor::add_column` / `ensure_column`: a barrier (`OpKind::AddColumn`) whose redo
    restores the recorded schema stamp.
  - Tests: `tests/dcc/dcc_test_access.h` (the backdoor); `test_dcc_guard.cc` (editor writes
    pass with the guard locked; copies are unbound; six death cases: a column write, a
    column add, a pool add, a write between drag updates, after a barrier undo, after a
    compact); four compile checks (`ut_compile_check`: a control, `b.k`, `b.ed`, and binding
    `complex()` to a mutable reference); `test_edit_add_column.cc` (undo, redo, undo across
    a column add, twice, for both coordinate types).
- **Deviations from the stage text:**
  - `freeze` on a held complex is out of scope, not an editor barrier (§3.3.8): the editor
    refuses every primitive on a frozen complex.
  - litestl's `compile_fail` macro is skipped for MSVC-like frontends, clang-cl included, so
    UberTopo's compile checks build an `EXCLUDE_FROM_ALL` object library through
    `cmake --build` with an expected-error regex. Each failing check's error was confirmed
    by hand ("'k' is a private member", "drops 'const' qualifier").
  - The Release check is `guard()` returning null and the definition being 0 in the
    Release tree, not a `sizeof` comparison.
  - The guard's message names the guard and the kind of write, not the column.
- **Results:**
  - litestl Debug and Release: 42/42 (non-long).
  - UberTopo with coredcc, clang-cl Release (guard off): 249/249. clang-cl Debug (guard
    on): 80/80, including `test_dcc_random`.
  - Mutant: without the stamp restore, `test_edit_add_column` fails at the stamp check.
- **Found on the way:** no editor write path missed opening the guard; the only aborts in
  the first full Debug run were the two dcc tests' deliberate outside writes, which now go
  through the backdoor.

### D0 (2026-12-01): coredcc PR #3, by the coredcc-2 session

- **Where:** coredcc branch `ubertopo/datapath-undo-d0` (commits `9ff462c` code and tests,
  `2333569` docs, on master `70d2506`), https://github.com/joeedh/coredcc/pull/3. The
  pre-commit gate passed (178 tests); the full Debug suite passed (180).
- **Departures from the D0 text:**
  - **An exemption from the re-run rule (§3.2.7).** The rule isn't checked when nothing in
    the run can ever be redone: there is no history, or the top-level command is `NoUndo`
    or an `UndoBarrier`. Without it, faberforge's `faber.syncSelection` (`NoUndo`, no
    `redo`, runs `core.scene.select`) would be refused. A `NoUndo` sub doesn't exempt what
    runs under it. The rule is checked before `canRun`, and again at redo when a re-run's
    `exec` runs again.
  - **Signatures:**
    - `SetUndoFn = function<Status(Context&, const ResolvedPath&, const Path&, const
      PropValue&, uint64_t gestureId)>`, in `lib/registry.h` beside `BlockTypeInfo::setUndo`.
    - The member handler is `ApiMember::undoHandler(fn)`.
    - `runUndoable(ctx, def, Owned<Command> cmd, gestureId, PropertyBag inputs = {})` in
      `command/set_property.h`, returning `Result<PropertyBag>`. `CommandExecutor::runUndoable`
      does the same.
    - The slot is `Command::writeInteractive(Context&, const litestl::util::string &path,
      const PropValue &value) -> Status`, optional. `coredcc::writeInteractive(ctx,
      string_view path, value)` is in `set_property.h`; the TS facade calls it.
    - TS `cdcc.write` and `notifyChanged` are now allowed inside a script's
      `writeInteractive` slot (refused there before).
  - **`cancelGesture` and groups.** Until D2 adds groups, `cancelGesture` refuses with
    FailedPrecondition, changing nothing, when the head record's own gesture isn't the id
    but a sub at any depth has it. This stands in for the "group record holding the
    gesture" case.
  - **`RerunSafe` decisions.**
    - Marked: `core.property.set`, `core.block.delete`, `core.block.rename`,
      `core.scene.link`, `unlink`, `setActive` and `select`, and `core.object.setParent`,
      `setTransformType`, `setRotationMode`, `delete`, `applyDelta`, `setFlags`,
      `setLocks` and `setWorld`.
    - Unmarked because they make blocks or ids: duplicate, append, new, graph add, and
      `core.driver.add` (when it creates the driver list).
    - Unmarked for other reasons: `core.graph.edit` and `core.block.attachData` take their
      data from the caller; `core.block.attach` makes attachment data; `dragDelta` and
      `stroke` are Interactive.
    - Likely safe, unmarked until each has a test: `unlinkRef`, `detach`, `driver.remove`,
      the graph removes, interface move and `setType`, and `element.applyDelta`.
    - The table is checked against the registry in `tests/scene/test_scene_rerun.cc`: each
      marked command is redone twice to an identical document; each unmarked one is
      refused. The PR description has the table too.
  - **Test files.** The `runSub` rule cases are in a new `tests/command/test_command_rerun.cc`
    (in `test_command_values.cc` they would push it past 35 KB). Handler and gesture cases
    are in `test_command_values.cc`; `writeInteractive` is in `test_command_finish.cc` and
    `ui.test.ts`.
  - **Behaviour change.** Three bind tests had fake script commands without `redo` whose
    `exec` made blocks or nodes. The rule refuses those now, so the fakes got a no-op
    `redo`.

### D1, first part (2026-12-01): the ID-to-row lookup

D1's lookup needs nothing from coredcc, so it went in ahead of D0. The rest of D1 waits on
D0.

- **`EditIndex`:** `ids_` maps an ID to `{count, row_sum}`, updated in `count_id`. The sum
  of the holders' rows is kept rather than the rows: when duplicates drop back to one
  holder, the sum is that holder's row, with no scan. `id_lookup(slot, id)` returns
  `IdLookup{count, row}`, with `row` meaningful only at count 1.
- **`Editor::find_id(Grp, PersistentId) const`:** flushes the `mutable` index first. If the
  complex's version differs from the index stamp (an outside write), it invalidates the
  index and rebuilds it, leaving the other caches to the next operation's
  `check_index_stamp`. kNoId, and groups other than verts, edges and faces, give count 0.
- **Tests:**
  - `tests/support/id_lookup_check.h`: `find_id` against a scan of the complex.
    `test_edit_random` runs it after every step, next to `index_consistent()`, so undo,
    redo, `compact` and `compact`'s undo are covered along the random runs. Stale entries
    for IDs no element holds are caught by `index_consistent()`, which now compares row
    sums too.
  - `tests/test_edit_find_id.cc`, both coordinate types:
    - a row freed and reused by another ID;
    - undo and redo across that;
    - compact moving a row, and compact's undo;
    - kNoId and groups without IDs;
    - duplicates made by an outside write, then one holder killed through the editor.
- **Mutant:** with no row subtraction on removal, only the duplicate case fails. A
  removal that leaves holders behind happens only for duplicates updated row by row. The
  editor never makes a duplicate, and an outside write rebuilds the index. So the test has
  the editor adopt the write first, then kill one holder.

### D1, second part (2026-12-01): the datapath, built against D0

Built against coredcc's D0 branch (`ubertopo/datapath-undo-d0`, `2333569`, PR #3), in a
detached worktree `C:\dev\coredcc-ut-d1`. Two pieces wait on coredcc changes asked of the
coredcc session (see "Waiting on coredcc" below).

- **`dcc/complex_api.h` (new):**
  - Structs `ubertopo.Complex`, `ubertopo.Face` and `ubertopo.Vertex`. `faces` and `verts`
    are collections keyed by `id_key(id)`, 32 lowercase hex digits with the hi word first;
    `parse_id_key` accepts only that spelling.
  - Items are `ElementItem<C>` (block, group, ID), kept by the block (`ComplexBlock::item`)
    so a PointerRef stays valid. The row is looked up again on every access through
    `Editor::find_id`, so getters use const access only.
  - `Face.weight` writes the custom float column `weight` with `Editor::set_attr`;
    `Vertex.co` writes with `Editor::set_position`. Setters take the editor from the write
    scope's `EditSession` and refuse outside one ("use setValueUndo").
  - `ubertopo.complex.set` (`ComplexSet`): an EditCommand made from an instance by the
    handler; `edit` is one `txn_status` around `setValue`; `foldKey` and `foldFrom` as in
    §3.3.4.
  - The handler `complex_set_undo`: the Live check, the write-scope join (without the
    owner check, below), else `runUndoable`.
  - `register_complex(rt)` registers the structs (each checked for `NoUndo`), the command,
    and the block type with `dataStruct` and `setUndo`. `register_complex_type` takes both
    as optional arguments.
- **`edit_command.h`:**
  - `JournalCell` has the write scope (`write_open`, `session`, `owner`).
    `WriteScopeOpen` opens it around `EditSession::txn_status`'s body (`txn` now goes
    through it) and around an interactive update's body.
  - `EditCommand::fold_handles_from` is the adjacency check, the handle move and the
    re-measure.
  - ChangeBus notices after exec, undo, redo, `finishInteractive` and a drag's cancel.
- **Tests:** `tests/dcc/test_dcc_datapath.cc`:
  - set, undo and redo of `weight` and `co` along DU's oracle, with no setter calls on undo
    or redo;
  - a raw `setValue` refused, with the version unchanged;
  - a 21-tick gesture as one record, `byteSize` equal to the transactions' bytes after
    every fold, and `cancelGesture` restoring the hash;
  - a write inside an EditCommand's transaction joining it (one handle);
  - one in its exec outside a transaction failing the exec;
  - a command without `redo` that sets a complex, refused by D0's re-run rule;
  - a ChangeBus listener seeing exec, undo and redo;
  - a full 128-bit key round-tripping through a canonical path;
  - a vertex path still naming its vertex after a row is added and undone;
  - the `foldFrom` unit test on hand-made commands;
  - no journal clears.
  - The rig's oracle also finds handles of `complex.set` records in the history.
- **Mutants**, all caught:
  - the handler's step 2 without the owner check (after PR #5);
  - the setter writing without the write-scope check;
  - `foldFrom` without the adjacency check (by the unit test);
  - `foldFrom` without `measure`.
- **Deviations from the stage text:**
  - **No builtin face attribute.** Every builtin face column is Topo, and `set_attr`
    refuses Topo columns, so `ubertopo.Face` exposes the custom column only.
  - **"A tick that changes nothing" commits a transaction anyway:** the editor commits a
    `set_attr` of the value already there. The test's first tick writes the current value
    and folds like the others (21 handles for 21 ticks). The fold path for a side without
    handles is in `fold_handles_from` but has no test of its own.
  - **The row-reuse case uses a vertex added by a command** (and its undo and redo) rather
    than a face killed and made: the datapath has no face-making command yet.
  - **The setter mutant is a write through the block's editor.** Dropping only the
    `write_open` test is equivalent, since `write_open` and `session` are set together.
- **`UBERTOPO_COREDCC_TAG`** moved to D0's commit `2333569` (PR #3's branch), then to
  `860deee` (PR #5, stacked on #3), and finally to coredcc master `61c573e`: PR #3 merged
  as `350cc62`, and PR #5's commit was rebased onto master and merged as PR #6. The
  dcc tests pass against it (coredcc's source there equals `860deee`'s).
- **Results:** clang-cl Debug (guard on) against D0, 81/81 (`test_daylit_road` left out,
  see `docs/debugging.md`).
- **Two coredcc additions D1 needed** (coredcc PR #5, `ubertopo/collection-find`,
  `860deee`, stacked on PR #3), asked of the coredcc session on 2026-12-01:
  - **`CollectionAccessor::find`**, used in place of `lookup` and returning a
    `Result<PointerRef>`. Before it, a collection could only return null, which resolve
    turns into NotFound. The complex's collections use it: a badly spelled key is
    InvalidArgument, a duplicated ID fails as "ambiguous persistent ID" (FailedPrecondition)
    and never picks one, and an ID no live element holds is NotFound.
  - **`CommandExecutor::innermost()`**, the record whose exec runs now. The handler's step 2
    compares its command's object with the write scope's owner, and refuses with a message
    naming the running command.
  - Tests added with them: the three bad spellings (InvalidArgument) and an unknown ID
    (NotFound), through both `getValue` and `setValueUndo`; a duplicated ID made by an
    outside write (ambiguous); a sub without `redo`, run by `runSub` from inside an
    EditCommand's transaction, refused, so the parent's exec fails with nothing changed.
  - Mutant: the handler without the owner check, caught by the sub case.

### D2 (2026-12-02): coredcc PR #8, by the coredcc-2 session

- **Where:** coredcc branch `ubertopo/datapath-undo-d2`, head `478f3cf`, on master `2f98aab`,
  https://github.com/joeedh/coredcc/pull/8. Merged 2026-12-02 as coredcc master `bc62ca1`
  (`eb7a96e` the executor split, `bc62ca1` the groups). D3 follows.
- **Split first:** `executor.cc` (33.5 KB) is now `command/executor/{record,history,executor,
  invoke,groups}.cc`. `executor.h` stays where it was, so includes don't change.
- **Additions beyond the stage text:**
  - `CommandExecutor::openGroup()`: the open group's record.
  - `revertTarget()`: what `revertHead` undoes next (the open group's newest command, else
    the history head).
  - `groupDepth()` and `CommandRecord::isGroup()`.
  - The fold rule is `CommandRecord::tryFold`, used by both `LinearHistory::push` and groups.
- **The group record** is `core.group` (`kGroupCommand`): Private, with a no-op `redo`, and
  its label is its `label` input.
- **Behaviour:**
  - `clearHistory` is also Busy while an interactive command is open.
  - While an `UndoGroup`'s end is pending (it was destroyed during a drag), undo and redo
    refuse without cancelling the drag, as §3.2.4's owner note says. Without a pending end,
    undo still cancels a drag inside a group. The debug assertion goes through
    `CommandExecutor::setGroupMisuseHook`.
  - After `endGroup`, `cancelGesture` refuses with "the gesture's records are inside a
    group". This replaces D0's stand-in for that case.
  - The script `clearHistory` facade and the test app's teardown go through
    `CommandExecutor::clearHistory`.
- **For D4:** when the pin moves past `2f98aab` (coredcc kits, A1), forge-planner asked
  for `ubertopo_kit()`, a `coredcc::KitDef` with id `ubertopo` whose registration function
  wraps `register_complex`. The host registers it with `rt.kits().add(...)`.

### D3 (2026-12-02): coredcc PR #9, by the coredcc-2 session

- **Where:** https://github.com/joeedh/coredcc/pull/9, on master `bc62ca1`. Merged
  2026-12-02 as coredcc master `b2b1d84` (`2d49736` the feature, `b2b1d84` an MSVC C4458
  fix in a test). D5 (roll-forward and `UndoOutcome`) starts from that master.
- **UberTopo side:** `UBERTOPO_COREDCC_TAG` moves from `61c573e` to `b2b1d84`, which is
  past `2f98aab` (kits). `ubertopo_kit()` (`dcc/complex_api.h`): a `coredcc::KitDef` with
  id `ubertopo`, version 1, uiName "UberTopo", whose registration function is
  `register_complex`. `test_kit` (`test_dcc_datapath`) loads it into a fresh Runtime and
  checks what it registered, that `validateAll` passes, and that a second add is refused.
- **Departures from the stage text:**
  - **The sameLibrary check is split.** A record whose Library is gone is HistoryLost. A
    Context of another, live Library is a plain refusal that changes nothing. Making every
    mismatch HistoryLost would let an undo through the wrong document's Context wipe the
    right document's history (covered by coredcc's `test_command_documents`).
  - **`lastNotice()`** is a virtual on `UndoHistory` with an empty default, so a host's own
    history needn't implement it. LinearHistory clears it on push, pushBarrier, clear, undo
    and redo (the plan listed push, undo and redo). The script facade is
    `historyNotice(ctx)`: a string, or null in TS.
  - **The check slots are const:** `Status checkUndo(Context&) const`, and `checkRedo`.
  - **`CommandRecord::preflightUndo` / `preflightRedo`** each have `(ctx)`, which opens its
    own `UndoPreflight`, and `(ctx, UndoPreflight&)`, which shares one across records.
    D5b's `rewindGroup` uses the second to preflight a span in one pass.
  - **`kLastStatusCode`** (= HistoryLost) bounds the binding loops and the
    `newErrorStatus` cap, so a new status code needs one edit.
  - **Messages:** a refusal is "'<command>' can't be undone: <reason>" (or "redone"); the
    notice is "nothing more to undo: <reason>" (or "redo"). `rerunHead` and `revertHead`
    prefix their refusals with "rerunHead: " and "revertHead: " and keep the code.
  - **TS checks** answer as `canRun` does: undefined or true passes; a string or false
    refuses (FailedPrecondition); a thrown `ScriptError` keeps its code, which is how a
    script reports HistoryLost. A check given as a field, not a method, is refused at the
    first run.
  - **The redo pass asks sub-commands only when the parent has a `redo` slot.** Without
    one, redo runs exec again and drops the old sub-commands, so asking them would be wrong.
    §3.2.5 didn't say.

### D5 (2026-12-02): coredcc PR #10, by the coredcc-2 session

- **Where:** https://github.com/joeedh/coredcc/pull/10, on master `b2b1d84`. Merged
  2026-12-02 as coredcc master `26a6f59`; `UBERTOPO_COREDCC_TAG` moves there. coredcc-2's local gate passed (native-clang-release 182 tests, MSVC debug
  command and bind tests, wasm-st-debug 179), and the tests caught all 16 mutants of the
  new logic. D5b (`rewindGroup`) follows; it will probably split `executor.h` (~32 KB) in
  its own commit.
- **Departures from the stage text:**
  - **`UndoOutcome`** is {Done, RolledForward, RolledBack, Partial}. No `Refused`: the
    preflight stays D3's Status-returning call. `RolledBack` is new: a failed redo that
    undid what it had redone.
  - **`CommandRecord::undo(ctx, RollForward rf = On)`** returns `UndoReport{outcome,
    checked}`; `checked` says whether the failing command has a `checkUndo`, which
    LinearHistory needs for the barrier rule. `CommandRecord::redo` still returns Status,
    with an optional `UndoOutcome*`.
  - **`RollForward::Off`** is also used by `rollBackSubs` (a failed exec) and by a failed
    redo's roll-back, not only by cancel and the executor's destructor.
  - **`rerunHead` and `revertHead`** (so `cancelGesture`) undo the record in place instead
    of popping and pushing it. A rolled-forward record never leaves the history: no serial
    change and no new historyId.
  - **"Rolled forward again"** is `rolledForward_`, a historyId. Push, pushBarrier, clear,
    popHead, loseBelowCursor, a successful undo and any redo that runs clear it; a preflight
    refusal doesn't.
  - **A roll-forward that becomes a barrier returns the error**, not ok. The notice is
    "nothing more to undo: undo of 'X' failed[ again]: <msg>". The error ends "...failed and
    was redone; nothing before it can be undone"; a kept roll-forward ends "...undo can try
    again".
  - **A stray sticky error** pending before the undo is kept apart (`StrayScope`,
    `record.cc`) and put back as "<stray>; also: <undo's error>". Before D5 a stray error
    could make a successful undo look failed and hide a real failure.
  - **Tests** are in a new file, `tests/command/test_command_roll_forward.cc`.
  - **Messages:** a roll-forward whose redo fails: "<undo error>; rolling forward, a redo
    failed too: <msg>" (Partial). A redo whose roll-back fails: "<redo error>; undoing what
    it had redone failed too: <msg>". rerunHead: "rerunHead: undoing the previous run
    failed, so it was redone and kept: <msg>" (or "...and it was dropped"). revertHead:
    "revertHead: undoing 'X' failed, so it was redone and kept: <msg>".
  - **After a kept roll-forward** the cursor moves back up, `headValid_` gets its old value
    back, and `headFoldable_` stays false: nothing folds into a rolled-forward record.
  - **cancelGesture's HistoryLost case** is tested through revertHead.
- **Behaviour change hosts see:** a failed undo or redo no longer drops records. coredcc's
  own tests that expected the drop were changed (test_command_values, _review, _rerun,
  _snapshot, _many, _history, test_bind_review B2, wasm spike.test.ts). UberTopo's six dcc
  tests pass unchanged against the PR head `084cc12` (Release, a separate build tree,
  before the merge); none of them expected the drop.

### D5b (2026-12-02): coredcc PR #11, by the coredcc-2 session

- **Where:** https://github.com/joeedh/coredcc/pull/11, head `f35859a`, on master
  `26a6f59`. Merged 2026-12-02 as coredcc master `82c9899`, on top of `e083f4a` (PR #12, a
  test-app-only change); `UBERTOPO_COREDCC_TAG` moves to `82c9899`. coredcc-2's local gate passed (native-clang-release, 182
  tests), and the tests caught all 12 mutants of the new code. After it, coredcc-2 writes
  the OQ-D10 plan (locked contexts and deterministic ids) as a coredcc plan.
- **Departures from the stage text:**
  - **No split of `executor.h`:** it is 33.1 KB, under coredcc's 35 KB limit.
  - **Tests** use their own command, `Picky` (`test_command_groups.cc`), whose undo and
    redo can be made to fail and whose `checkUndo` can refuse or answer HistoryLost. D5's
    `Flaky` and `Checked` are file-static, so they couldn't be shared.
  - **`CommandRecord::undo` calls a new private `undoFrom(ctx, from, rf, self)`.**
    `rewindGroup` calls it on the group record from the innermost mark and skips the
    group's own undo, so the roll-forward is D5's code, not a copy.
  - **`rewindGroup` refuses more than the plan said:** FailedPrecondition "rewindGroup: no
    group is open"; Busy while a graph evaluates and during a drag (refusing, not
    cancelling the drag, unlike undo and redo); and refused from inside a command's slots.
  - **Messages:** a preflight refusal or HistoryLost: "rewindGroup: 'X' can't be undone:
    <reason>", with its code. A roll-forward: "rewindGroup: an undo failed, so what it had
    undone was redone: <msg>". Partial: "rewindGroup: an undo failed and couldn't be rolled
    forward, so the commands it was rewinding were dropped: <msg>".
  - **After a rewind** the group's newest command takes no fold (`groupFoldable_` is
    cleared). No outer mark needs clamping: each is at or below the innermost one.
  - **Docs:** coredcc's `docs/modules.md` lists `rewindGroup`; `docs/script-hosts.md`'s
    history table has a `rewindGroup` row (the history doesn't change).
- **UberTopo against it:** the six dcc tests pass unchanged against the PR head `f35859a`
  (Release, a separate build tree, before the merge).

### D4 (2026-12-02): the preflight in EditCommand

- **Code:** `EditCommand::checkUndo` / `checkRedo` (`dcc/edit_command.h`), bound by
  `UBERTOPO_BIND_EDIT_COMMAND`, so every EditCommand (`ubertopo.complex.set` included) has
  them. Order of checks:
  - no handles: Ok; Open or Poisoned (undo only): Ok, since undo is a cancel;
  - the weak cell gone, or a Live block holding another cell: HistoryLost;
  - with the block Live: a transaction open is a plain refusal; `journal_stale()` is
    HistoryLost;
  - any handle's generation not the journal's: HistoryLost ("was cleared"), checked before
    the length so a cleared journal says so;
  - the pass's counter for this cell (`ctx.preflight()->counter(cell)`, 0 without a pass)
    plus the handle count past the journal's undo (redo) count: HistoryLost;
  - each handle against the transaction below the counter: another id there is HistoryLost
    ("in the way");
  - undo only, the first transaction of the pass on this journal (counter 0, newest
    handle), with the block Live: its `schema_ver` against the complex's columns;
  - then the counter grows by the handle count.
- **Departures from §3.3.6:**
  - **`schema_ver` is checked for one transaction, not each.** The editor's undo compares
    only the top transaction with the complex's columns; each undo restores the columns the
    next one was committed with, so comparing deeper ones with today's columns would refuse
    a group above a column add.
  - **`checkRedo` doesn't check `schema_ver`:** redo doesn't (`editor_impl_txn.h`, redo
    checks only the version), so the check would refuse a redo that passes.
  - **The column-set check can't be reached from outside today:** a column added outside
    the editor moves the complex's version, so `journal_stale()` answers first. Kept as a
    guard that mirrors the editor; its mutant survives, as equivalent.
  - **A missing cell can't be reached either:** a record's `HistoryBlock` pins the block,
    and the block holds the cell. Kept as a guard; not tested.
- **Behaviour change:** a refusal that used to come from the act (and clear the journal,
  `clears.refused`) now comes from the preflight as HistoryLost: undo returns ok, stops at a
  barrier with a notice, and nothing is cleared. The barrier releases the record, which
  drops its transactions from the bottom of the journal. `test_dcc_commands`'s uncommanded,
  outside-write, NoUndo-release, composite-failure and drag-outside-write cases now expect
  that (`expect_lost`). `Rig::undo` / `redo` skip the hash chain on an ok with a notice;
  `test_dcc_random` counts those as "lost" and requires an expected undo or redo to pass
  without one.
- **Tests** (`test_dcc_datapath`): two unfolded sets on one complex in a group undo and redo
  (twice); `[set on X, delete X]` and `[duplicate X, set on the copy]` undo and redo; a group
  over two complexes with a transaction open on one is refused by the preflight (the message
  says "can't be undone", not "redone"), with both hashes and journals unchanged, and undoes
  once it is closed; each reachable HistoryLost cause on A in a group `[set A, set B]` (a
  cleared journal, an uncommanded commit, an outside write, an outside column add) stops at a
  barrier with a notice naming it, with both hashes, generations and refusal counts
  unchanged.
- **Mutants** (`test_dcc_datapath`, `_commands`, `_random`): caught: the offset ignored
  (the plan's), a Live check in the preflight (the plan's), the counter not advanced, no
  generation check, no id check, no stale check, stale as a plain refusal, `checkUndo`
  unbound, and no depth check (caught by the message check added for it). Survived: no
  column-set check (equivalent, above).

### D6 (2026-12-02): drags by path, and the random test over everything

- **Code:** `ubertopo.complex.drag` (`dcc/complex_drag.h`, registered by
  `register_complex`): Interactive, input `block`, an `EditCommand` with a `writeInteractive`
  slot.
  - Each write resolves the path and requires its canonical owner to be the dragged block
    (else InvalidArgument), then keeps its value under the canonical address, in the order
    paths were first written.
  - It then calls `update`, which rolls back the previous tick's savepoint and opens the write
    scope, and sets every kept path again with a plain `setValue`.
  - A write that fails after its path was kept (a value of the wrong kind) puts the kept values
    back and applies them again, so the drag stays at the last good tick.
  - Commit is one transaction, one record; cancel, and undo during the drag, roll it all back.
- **Fixed on the way:** `edit_command.h` now includes `coredcc/command/executor.h` for
  `UndoPreflight`; D4 compiled only because of include order.
- **Tests:**
  - `test_dcc_datapath`: two paths per tick for five ticks keep both, one path written
    alone keeps the other's latest value, the drag is one record and one transaction, and
    undo and redo follow the hash chain; cancel and undo-during-drag restore the hash; a path
    into another complex is refused and the drag commits its last good tick; an unknown ID
    and a value of the wrong kind leave the kept values and the complex as they were; an
    outside write poisons the drag and its commit cancels it.
  - `dcc_rig.h`: `ut.fault` and `ut.faultChecked` (`FaultT<Checked>`): while `g_fault_arm`
    is set, undo fails once, after an outside write to its block when `outside` is 1; redo
    always passes; the checked one has a `checkUndo` that passes. `Rig::check_block` finds
    `ComplexDrag` handles in the history, as it does `ComplexSet`'s.
  - `test_dcc_random` (four seeds, 10,000 steps): new steps for a datapath set, a gesture of
    2-5 ticks (one record; a third cancelled with `cancelGesture`), a group of 2-4 sets, edits
    and faults over one or two complexes, a drag by path of 1-4 ticks writing one or two paths
    (commit, cancel or undo), and arming a fault. The expectation walks a record's sub-commands
    (groups, composites). An undo stopped by HistoryLost or refused leaves every hash
    unchanged. An undo whose fault fired rolls forward with every hash as before (but the
    complex the fault wrote), and an unchecked fault's record becomes a barrier. A failed undo
    or redo clears no journal, except the one the fault wrote and, on Partial, any (below). A
    committed drag by path holds every path at its last value. Each seed must reach every new
    step kind, two-complex groups, two-path drags, roll-forwards, barriers and Partials; a seed
    has about 1,200 sets, 230 gestures, 400 groups, 200 drags by path, 25 roll-forwards and
    1-3 Partials.
- **Departure:** on a Partial undo the oracle allows any journal to clear. A Partial undo
  (a fault's outside write made redoing a sub on that complex refuse) makes LinearHistory
  drop the record and every one after it (plan §4, today's rule), and releasing their
  transactions from the middle of another complex's journal clears it. Found by the run:
  two such clears, on complexes the fault hadn't written.
- **Mutants** (`test_dcc_datapath`, `test_dcc_random`): caught: only the newest path set
  each tick (both tests), a failed write keeping its value (caught after the wrong-kind case
  was added), no owner check, a new value appended instead of replacing the kept one, and
  D4's offset ignored and stale check removed (the random test catches the offset too).
