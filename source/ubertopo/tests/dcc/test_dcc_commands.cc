/* EditCommand and the ubertopo.Complex block (plan 2026-11-29-delegated-undo,
 * S3). Each case runs against the v4 oracle (plan §5):
 *  - a hash chain: every undo of an EditCommand gives the content hash it had
 *    before its exec, every redo the hash after;
 *  - an expected-clear check: each case says whether the journal's generation
 *    may move;
 *  - invariants after every step: the ids the journal holds (applied, undone
 *    and remembered as truncated) are exactly the handles of the live
 *    EditCommands, release_misses() == 0, LinearHistory::validate(),
 *    memoryUsed() >= the journal's txn_bytes, depth 0, no sticky error.
 * S4 adds the drags (§3.4) and duplicate; test_dcc_random.cc runs them all
 * at random. */

#include "dcc_rig.h"

#include <functional>

namespace {

/* An undo (redo) whose EditCommand's preflight answers HistoryLost
 * (datapath-undo D4): it returns ok and stops at a barrier with a notice;
 * nothing is undone (redone), and the preflight clears no journal. */
void expect_lost(Rig &r, bool redo)
{
  const ident::PersistentId ha = content_hash(r.data(r.a).complex());
  const ident::PersistentId hb = content_hash(r.data(r.b).complex());
  const uint64_t refused = r.data(r.a).journal_cell().clears.refused + r.data(r.b).journal_cell().clears.refused;
  UT_CHECK((redo ? r.ex.redo(r.ctx) : r.ex.undo(r.ctx)).ok());
  UT_CHECK(!r.history.lastNotice().empty());
  UT_CHECK(redo ? !r.history.canRedo() : !r.history.canUndo());
  UT_CHECK(content_hash(r.data(r.a).complex()) == ha && content_hash(r.data(r.b).complex()) == hb);
  UT_CHECK(r.data(r.a).journal_cell().clears.refused + r.data(r.b).journal_cell().clears.refused == refused);
}

/* ---- cases ---- */

/* object moves interleaved with edits on two complexes */
void test_interleaved()
{
  Rig r;
  const uint64_t ga = r.gen(r.a), gb = r.gen(r.b);
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  UT_CHECK(r.run_move(1).ok());
  UT_CHECK(r.run(r.add, r.b, 2).ok());
  UT_CHECK(r.run(r.two, r.a, 3).ok());
  UT_CHECK(r.run_move(1).ok());
  r.check();
  UT_CHECK(r.journal(r.a).undo_count() == 4 && r.journal(r.b).undo_count() == 1);
  for (int i = 0; i < 5; i++) {
    UT_CHECK(r.undo().ok());
    r.check();
  }
  UT_CHECK(g_object == 0 && r.journal(r.a).undo_count() == 0);
  for (int i = 0; i < 5; i++) {
    UT_CHECK(r.redo().ok());
    r.check();
  }
  UT_CHECK(g_object == 2 && r.journal(r.a).undo_count() == 4);
  UT_CHECK(r.gen(r.a) == ga && r.gen(r.b) == gb);
  /* a new edit truncates the redo side of both histories: skips, not misses */
  UT_CHECK(r.undo().ok() && r.undo().ok());
  UT_CHECK(r.run(r.add, r.a, 9).ok());
  r.check();
  UT_CHECK(r.gen(r.a) == ga && r.journal(r.a).truncated_ids().empty());
}

/* an uncommanded barrier: the next exec clears; undo stops at the older
 * handles (HistoryLost) */
void test_uncommanded()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const uint64_t g = r.gen(r.a);
  UT_CHECK(dcc::test_access::mutable_editor(r.data(r.a))->rebuild_regions() == EditCode::Ok);
  UT_CHECK(r.run(r.add, r.a, 2).ok());
  UT_CHECK(r.gen(r.a) != g && r.data(r.a).journal_cell().clears.uncommanded == 1);
  r.check();
  UT_CHECK(r.undo().ok());
  expect_lost(r, false);
  r.check();
}

/* a write from outside: the next undo of that complex stops at a barrier
 * (HistoryLost), clearing nothing; the write stays */
void test_outside_write()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  UT_CHECK(r.run(r.add, r.b, 1).ok());
  const uint64_t gb = r.gen(r.b);
  dcc::test_access::mutable_complex(r.data(r.a))->verts.group().template find<litestl::attr::Column<int32_t>>("tag")->set(0, 7);
  UT_CHECK(r.data(r.a).editor().journal_stale());
  UT_CHECK(r.undo().ok() && r.gen(r.b) == gb); /* B's edit, on top, is unaffected */
  r.check();
  const uint64_t ga = r.gen(r.a);
  expect_lost(r, false);
  /* nothing cleared the journal: the barrier released A's record, and with
   * it its transaction, from the bottom */
  UT_CHECK(r.gen(r.a) == ga && r.journal(r.a).undo_count() == 0);
  UT_CHECK(r.tag(r.a) == 7);
  r.check();
}

/* clear(), NoUndo, and a tiny budget: releases at the bottom drop exactly those;
 * a release in the middle clears */
void test_releases()
{
  {
    Rig r;
    UT_CHECK(r.run(r.add, r.a, 1).ok() && r.run(r.add, r.a, 2).ok());
    r.history.clear(); /* newest first: the first release is in the middle */
    UT_CHECK(r.journal(r.a).undo_count() == 0);
    r.check();
  }
  {
    Rig r;
    const uint64_t g = r.gen(r.a);
    UT_CHECK(r.run(r.add_noundo, r.a, 1).ok()); /* alone: dropped */
    UT_CHECK(r.gen(r.a) == g && r.journal(r.a).undo_count() == 0);
    r.check();
    UT_CHECK(r.run(r.add, r.a, 2).ok());
    UT_CHECK(r.run(r.add_noundo, r.a, 3).ok()); /* above another: clears */
    UT_CHECK(r.gen(r.a) != g && r.journal(r.a).undo_count() == 0);
    r.check();
    expect_lost(r, false); /* the older edit, by generation */
    r.check();
  }
  {
    Rig r;
    r.history.setMemoryBudget(1);
    const uint64_t g = r.gen(r.a);
    UT_CHECK(r.run(r.two, r.a, 1).ok()); /* three transactions */
    UT_CHECK(r.run(r.add, r.a, 5).ok()); /* evicts the first: oldest first, no clear */
    UT_CHECK(r.gen(r.a) == g && r.journal(r.a).undo_count() == 1 && r.history.size() == 1);
    r.check();
    UT_CHECK(r.undo().ok());
    r.check();
    UT_CHECK(r.redo().ok());
    /* the last edit evicted by an object move, then an edit: no phantom clear */
    UT_CHECK(r.run_move(1, 64).ok());
    UT_CHECK(r.journal(r.a).undo_count() == 0);
    UT_CHECK(r.run(r.add, r.a, 6).ok());
    UT_CHECK(r.gen(r.a) == g && r.data(r.a).journal_cell().clears.uncommanded == 0);
    r.check();
  }
}

/* a record discarded while its block is deleted, then the block restored */
void test_deleted_block()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const uint64_t u1 = r.history.memoryUsed();
  UT_CHECK(r.run_delete(r.a).ok());
  UT_CHECK(r.lib.get(r.a)->state() == cd::BlockState::InHistory);
  UT_CHECK(!r.run(r.add, r.a, 2).ok()); /* not Live */
  /* a budget that keeps the delete and a move, but not the edit */
  const uint64_t del = r.history.memoryUsed() - u1;
  r.history.setMemoryBudget(del + 64);
  UT_CHECK(r.run_move(1, 64).ok());
  UT_CHECK(r.history.size() == 2 && r.lib.get(r.a)->state() == cd::BlockState::InHistory);
  UT_CHECK(r.journal(r.a).undo_count() == 0 && r.data(r.a).journal_cell().last_issued == 0);
  r.check();
  r.history.setMemoryBudget(uint64_t(256) << 20);
  UT_CHECK(r.undo().ok() && r.undo().ok());
  UT_CHECK(r.lib.get(r.a)->state() == cd::BlockState::Live);
  r.check();
  const uint64_t g = r.gen(r.a);
  UT_CHECK(r.run(r.add, r.a, 3).ok() && r.undo().ok() && r.redo().ok());
  UT_CHECK(r.gen(r.a) == g && r.data(r.a).journal_cell().clears.uncommanded == 0);
  r.check();
}

/* redo truncation discards undone records of a block, deleted and restored */
void test_redo_truncation()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  UT_CHECK(r.run_delete(r.a).ok());
  UT_CHECK(r.undo().ok() && r.lib.get(r.a)->state() == cd::BlockState::Live);
  r.check();
  UT_CHECK(r.undo().ok() && r.journal(r.a).undo_count() == 0);
  r.check();
  UT_CHECK(r.redo().ok() && r.redo().ok());
  UT_CHECK(r.lib.get(r.a)->state() == cd::BlockState::InHistory);
  UT_CHECK(r.undo().ok() && r.undo().ok());
  UT_CHECK(r.run_move(1).ok());
  r.check();
  UT_CHECK(r.journal(r.a).redo_count() == 0 && r.history.size() == 1);
}

/* a composite failing after its EditCommand sub committed: loud, then clear */
void test_composite_failure()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  UT_CHECK(r.undo().ok());
  const uint64_t g = r.gen(r.a);
  cd::PropertyBag in = r.fail_after_sub->newInputs();
  UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
  UT_CHECK(!r.ex.run(r.ctx, *r.fail_after_sub, std::move(in)).ok());
  r.check();
  /* the sub's commit dropped the journal's redo stack; coredcc kept its side */
  UT_CHECK(r.journal(r.a).redo_count() == 0 && r.history.cursor() < r.history.size());
  expect_lost(r, true); /* its handle isn't on the journal's redo stack */
  UT_CHECK(r.gen(r.a) == g);
  r.check();
}

/* an exec failing after its first commits takes them back */
void test_exec_failure()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const ident::PersistentId before = content_hash(r.data(r.a).complex());
  const uint64_t g = r.gen(r.a);
  UT_CHECK(!r.run(r.two, r.a, 3, 1).ok());
  UT_CHECK(content_hash(r.data(r.a).complex()) == before && r.gen(r.a) == g);
  UT_CHECK(r.journal(r.a).undo_count() == 1 && r.history.size() == 1);
  r.check();
  UT_CHECK(r.undo().ok());
  r.check();
}

/* no EditCommand inside another's exec on the same block */
void test_nesting()
{
  Rig r;
  UT_CHECK(r.run(r.nest, r.a).ok());
  const Nest *n = const_cast<cd::CommandRecord &>(r.history.at(0)).command().as<Nest>();
  UT_CHECK(n && !n->inner.ok());
  r.check();
}

/* ---- S4: drags and duplicate ---- */

/* a cancelled drag with live updates and no outside write doesn't clear */
void test_drag_cancel()
{
  for (DragPlan::End end : {DragPlan::Cancel, DragPlan::Undo}) {
    Rig r;
    UT_CHECK(r.run(r.add, r.a, 1).ok());
    const ident::PersistentId before = content_hash(r.data(r.a).complex());
    const uint64_t g = r.gen(r.a);
    DragPlan p;
    p.updates = 4;
    p.fail_odd = true;
    p.end = end;
    UT_CHECK(r.drag(r.a, 10, p).ok());
    UT_CHECK(!r.ex.interactiveOpen() && r.history.size() == 1);
    UT_CHECK(content_hash(r.data(r.a).complex()) == before);
    UT_CHECK(r.gen(r.a) == g && r.journal(r.a).undo_count() == 1 && r.data(r.a).journal_cell().clears.drag == 0);
    r.check();
    UT_CHECK(r.undo().ok()); /* the edit before the drag */
    r.check();
  }
}

/* a committed drag undoes and redoes along the hash chain */
void test_drag_commit()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const uint64_t g = r.gen(r.a);
  DragPlan p;
  p.updates = 5;
  UT_CHECK(r.drag(r.a, 10, p).ok());
  UT_CHECK(r.history.size() == 2 && r.journal(r.a).undo_count() == 2 && r.gen(r.a) == g);
  r.check();
  UT_CHECK(r.undo().ok() && r.undo().ok());
  r.check();
  UT_CHECK(r.redo().ok() && r.redo().ok());
  r.check();
  /* a drag with no update commits nothing, isn't an error, and is no undo step: what was undone can still be redone */
  p.updates = 0;
  UT_CHECK(r.undo().ok());
  const cd::HistoryState s0 = r.history.state();
  UT_CHECK(r.drag(r.a, 20, p).ok());
  const cd::HistoryState s1 = r.history.state();
  UT_CHECK(s1.serial == s0.serial && s1.undoId == s0.undoId && s1.redoId == s0.redoId && s1.redoId != 0);
  UT_CHECK(r.gen(r.a) == g && r.journal(r.a).undo_count() == 1 && r.journal(r.a).redo_count() == 1);
  r.check();
  UT_CHECK(r.redo().ok() && r.history.size() == 2);
  UT_CHECK(r.undo().ok() && r.undo().ok());
  r.check();
}

/* validation refuses an update that breaks the complex, and the drag goes on
 * (plan 2026-12-21-dcc-edit-validation) */
void test_drag_refused_update()
{
  for (const int at : {1, 2}) { /* in the middle; as the last update */
    Rig r;
    UT_CHECK(r.run(r.add, r.a, 1).ok());
    DragPlan p;
    p.updates = 3;
    p.pierce_at = at;
    UT_CHECK(r.drag(r.a, 10, p).ok());
    UT_CHECK(!r.ex.interactiveOpen() && validate(r.data(r.a).complex()).ok());
    /* refused last: nothing is left to commit, so the drag is no undo step either */
    const int steps = at == 1 ? 2 : 1;
    UT_CHECK(int(r.journal(r.a).undo_count()) == steps && r.history.size() == steps);
    r.check();
    for (int i = 0; i < steps; i++) {
      UT_CHECK(r.undo().ok());
    }
    UT_CHECK(!r.history.canUndo());
    r.check();
  }
}

/* a new block's editor checks what each primitive touched, whichever way the
 * block was made; the helpers that take any handle check its type */
void test_block_access()
{
  Rig r;
  UT_CHECK(dcc::test_access::mutable_editor(r.data(r.a))->options().validate == ValidateMode::Local);
  ComplexBlock<C> bare;
  UT_CHECK(dcc::test_access::mutable_editor(bare)->options().validate == ValidateMode::Local);

  UT_CHECK(cd::registerSceneTypes(r.rt).ok());
  cd::Result<cd::BlockHandle> ob = cd::newObject(r.lib, "Ob", cd::kTrsTransform);
  UT_CHECK(ob.ok() && r.lib.data(*ob));
  UT_CHECK(!dcc::complex_block<C>(r.lib, *ob) && !dcc::complex_ref(r.lib, *ob).data);
  UT_CHECK(!dcc::complex_block<C>(r.lib, cd::BlockHandle()));
  UT_CHECK(dcc::complex_block<C>(r.lib, r.a) && dcc::complex_ref(r.lib, r.a).data);
}

/* an outside write during a drag poisons it: commit fails, and the journal
 * clears after the rollback; the write stays */
void test_drag_outside_write()
{
  for (int at : {0, 2, 3}) {
    for (DragPlan::End end : {DragPlan::Commit, DragPlan::Cancel}) {
      Rig r;
      UT_CHECK(r.run(r.add, r.a, 1).ok());
      UT_CHECK(r.run(r.add, r.b, 1).ok());
      const uint64_t ga = r.gen(r.a), gb = r.gen(r.b);
      DragPlan p;
      p.updates = 3;
      p.outside_at = at;
      p.end = end;
      /* a commit always fails; a cancel fails only if an update saw the
       * write (its sticky error); either way the journal clears */
      const bool ok = r.drag(r.a, 10, p).ok();
      UT_CHECK(!ok || (end == DragPlan::Cancel && at == p.updates));
      UT_CHECK(!r.ex.interactiveOpen() && r.history.size() == 2);
      UT_CHECK(r.gen(r.a) != ga && r.journal(r.a).undo_count() == 0 && r.data(r.a).journal_cell().clears.drag == 1);
      UT_CHECK(r.gen(r.b) == gb);
      UT_CHECK(r.tag(r.a) == 100 + at);
      r.check();
      UT_CHECK(r.undo().ok()); /* B's edit */
      expect_lost(r, false); /* A's, by generation */
      r.check();
    }
  }
}

/* LinearHistory::clear() during a drag: the handle takes the generation at
 * commit (review 3, finding 5) */
void test_drag_clear_mid()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok() && r.run(r.add, r.a, 2).ok());
  const uint64_t g = r.gen(r.a);
  DragPlan p;
  p.updates = 4;
  p.clear_at = 2;
  UT_CHECK(r.drag(r.a, 10, p).ok());
  UT_CHECK(r.gen(r.a) != g && r.history.size() == 1 && r.journal(r.a).undo_count() == 1);
  const Drag *d = const_cast<cd::CommandRecord &>(r.history.at(0)).command().as<Drag>();
  UT_CHECK(d && d->handles().size() == 1 && d->handles()[0].gen == r.gen(r.a));
  r.check();
  UT_CHECK(r.undo().ok() && r.redo().ok());
  r.check();
}

/* duplicate: the copy has the content and an empty journal; both undo apart */
void test_duplicate()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const ident::PersistentId h = content_hash(r.data(r.a).complex());
  const cd::BlockHandle c = r.run_duplicate(r.a);
  UT_CHECK(bool(c));
  UT_CHECK(content_hash(r.data(c).complex()) == h);
  UT_CHECK(r.journal(c).undo_count() == 0 && &r.data(c).journal_cell() != &r.data(r.a).journal_cell());
  UT_CHECK(r.run(r.add, c, 2).ok());
  UT_CHECK(content_hash(r.data(r.a).complex()) == h);
  r.check({r.a, r.b, c});
  UT_CHECK(r.undo().ok() && r.undo().ok()); /* the copy's edit, the duplicate */
  UT_CHECK(!r.live(c));
  UT_CHECK(r.undo().ok() && r.redo().ok() && r.redo().ok() && r.redo().ok());
  UT_CHECK(r.live(c) && r.journal(c).undo_count() == 1);
  r.check({r.a, r.b, c});
}

/* EditSession::changed_nothing: false after a journaled transaction, a barrier, a rolled back write, and a write that
 * the journal doesn't hold */
void test_changed_nothing()
{
  using Session = dcc::EditSession<C>;
  const auto after = [](const std::function<void(Rig &, Session &)> &body) {
    Rig r;
    std::vector<TxnHandle> made;
    Session s(r.data(r.a), made, "ut");
    UT_CHECK(s.changed_nothing());
    body(r, s);
    return s.changed_nothing();
  };
  UT_CHECK(after([](Rig &, Session &) {}));
  UT_CHECK(after([](Rig &, Session &s) {
    s.on_commit();
    UT_CHECK(s.txn("empty", [](Editor<C> &) { return EditCode::Ok; }).ok());
  }));
  UT_CHECK(!after([](Rig &, Session &s) {
    UT_CHECK(s.txn("add", [](Editor<C> &ed) { return add_vertex(ed, 1); }).ok());
  }));
  UT_CHECK(!after([](Rig &, Session &s) { UT_CHECK(s.rebuild_regions().ok()); }));
  UT_CHECK(!after([](Rig &, Session &s) {
    UT_CHECK(!s.txn("fail", [](Editor<C> &ed) {
                 const EditCode c = add_vertex(ed, 1);
                 return c == EditCode::Ok ? EditCode::BadArgument : c;
               }).ok());
  }));
  UT_CHECK(!after([](Rig &r, Session &s) {
    UT_CHECK(s.txn("outside", [&](Editor<C> &) {
                r.outside_write(r.a, 5);
                return EditCode::Ok;
              }).ok());
    UT_CHECK(r.journal(r.a).undo_count() == 0);
  }));
}

} // namespace

int main()
{
  topo::register_column_types();
  test_interleaved();
  test_uncommanded();
  test_outside_write();
  test_releases();
  test_deleted_block();
  test_redo_truncation();
  test_composite_failure();
  test_exec_failure();
  test_nesting();
  test_drag_cancel();
  test_drag_commit();
  test_drag_refused_update();
  test_block_access();
  test_drag_outside_write();
  test_drag_clear_mid();
  test_duplicate();
  test_changed_nothing();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
