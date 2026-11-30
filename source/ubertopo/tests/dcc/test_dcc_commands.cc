/* EditCommand and the ubertopo.Complex block (plan 2026-11-29-delegated-undo,
 * S3). Each case runs against the v4 oracle (plan §5):
 *  - a hash chain: every undo of an EditCommand gives the content hash it had
 *    before its exec, every redo the hash after;
 *  - an expected-clear check: each case says whether the journal's generation
 *    may move;
 *  - invariants after every step: the ids the journal holds (applied, undone
 *    and remembered as truncated) are exactly the handles of the live
 *    EditCommands, release_misses() == 0, LinearHistory::validate(),
 *    memoryUsed() >= the journal's txn_bytes, depth 0, no sticky error. */

#include "ubertopo/dcc/edit_command.h"

#include "coredcc/base/runtime.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"

#include "../support/edit_fixture.h"
#include "../ut_test.h"

#include <functional>
#include <map>
#include <set>

using namespace ubertopo;
using namespace ubertopo::topo;
namespace cd = coredcc;
using dcc::ComplexBlock;
using dcc::TxnHandle;

namespace {

using C = double;

/* ---- the live EditCommands, for the ownership invariant ---- */

struct Live {
  const std::vector<TxnHandle> *handles;
  std::function<std::shared_ptr<dcc::JournalCell<C>>()> cell;
};
std::map<const void *, Live> &live_commands()
{
  static std::map<const void *, Live> m;
  return m;
}

/* The hash chain: what an EditCommand's undo and redo must give. */
struct Probe {
  const Complex<C> *k = nullptr;
  ident::PersistentId pre{}, post{};
};

/* A test EditCommand: registers itself, and records its hashes around the body. */
template <class Self> struct TestEdit : dcc::EditCommand<C, Self>, Probe {
  TestEdit()
  {
    live_commands()[this] = Live{&this->handles(), [this] { return this->cell(); }};
  }
  ~TestEdit()
  {
    live_commands().erase(this);
  }
  TestEdit(const TestEdit &) = delete;
  TestEdit &operator=(const TestEdit &) = delete;

  cd::Result<cd::BlockHandle> target(cd::Context &ctx) const
  {
    return dcc::EditCommand<C, Self>::block_input(ctx);
  }
  cd::Status edit(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    k = &s.complex();
    pre = content_hash(s.complex());
    cd::Status st = static_cast<Self *>(this)->body(s, ctx);
    post = content_hash(s.complex());
    return st;
  }
};

int64_t input_int(cd::Context &ctx, const char *name)
{
  return ctx.inputs()->get(name)->asInt();
}

EditCode add_vertex(Editor<C> &ed, int64_t n)
{
  return ed.make_vertex(test::pt<C>({int(20 + n), 0, 0}), test::pid(uint64_t(7000 + n)));
}

/* One vertex, in one transaction. */
struct AddVertex : TestEdit<AddVertex> {
  static constexpr const char *kLabel = "ut.addVertex";
  cd::Status body(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    const int64_t n = input_int(ctx, "n");
    return s.txn("add", [&](Editor<C> &ed) { return add_vertex(ed, n); });
  }
  static cd::lbt::Struct<AddVertex> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<AddVertex>("ut::AddVertex", sizeof(AddVertex));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* Three transactions: a vertex, a barrier, a vertex; with fail = 1 it fails
 * after the second. */
struct AddTwo : TestEdit<AddTwo> {
  static constexpr const char *kLabel = "ut.addTwo";
  cd::Status body(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    const int64_t n = input_int(ctx, "n");
    CDCC_TRY(s.txn("first", [&](Editor<C> &ed) { return add_vertex(ed, n); }));
    CDCC_TRY(s.rebuild_regions());
    if (input_int(ctx, "fail") == 1) {
      return cd::Status::error(cd::StatusCode::Internal, "ut.addTwo: asked to fail");
    }
    return s.txn("second", [&](Editor<C> &ed) { return add_vertex(ed, n + 1); });
  }
  static cd::lbt::Struct<AddTwo> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<AddTwo>("ut::AddTwo", sizeof(AddTwo));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* Runs ut.addVertex on the same block from inside its body: refused. */
struct Nest : TestEdit<Nest> {
  static constexpr const char *kLabel = "ut.nest";
  cd::Status inner;
  cd::Status body(dcc::EditSession<C> &, cd::Context &ctx);
  static cd::lbt::Struct<Nest> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<Nest>("ut::Nest", sizeof(Nest));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* An object move: not an EditCommand, holds `mem` bytes. */
double g_object = 0;
struct MoveObject {
  double before = 0, after = 0;
  int64_t mem = 0;
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    before = g_object;
    g_object += double(input_int(ctx, "by"));
    after = g_object;
    mem = input_int(ctx, "mem");
    return cd::Status();
  }
  void undo(cd::Context &)
  {
    g_object = before;
  }
  cd::Status redo(cd::Context &)
  {
    g_object = after;
    return cd::Status();
  }
  uint64_t byteSize() const
  {
    return uint64_t(mem);
  }
  void discard() {}
  static cd::lbt::Struct<MoveObject> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<MoveObject>("ut::MoveObject", sizeof(MoveObject));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* A composite: runs ut.addVertex as a sub, then fails. */
struct FailAfterSub {
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx);
  void undo(cd::Context &) {}
  cd::Status redo(cd::Context &)
  {
    return cd::Status();
  }
  uint64_t byteSize() const
  {
    return 0;
  }
  void discard() {}
  static cd::lbt::Struct<FailAfterSub> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<FailAfterSub>("ut::FailAfterSub", sizeof(FailAfterSub));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* ---- the world ---- */

cd::PropValue block_ptr(cd::Library &lib, cd::BlockHandle h)
{
  cd::StableRef r;
  r.owner = cd::OwnerKey::ofBlock(lib.get(h)->id());
  return cd::PropValue::ofPointer(r);
}

struct Rig {
  cd::Runtime rt;
  cd::Library lib{&rt};
  cd::LinearHistory history;
  cd::CommandExecutor ex{&rt, &history};
  cd::Context ctx{&rt, &lib, cd::PointerRef()};
  const cd::CommandDef *add = nullptr, *add_noundo = nullptr, *two = nullptr, *nest = nullptr,
                       *move = nullptr, *fail_after_sub = nullptr;
  cd::BlockHandle a, b; /* two complex blocks */

  Rig()
  {
    ctx.setExecutor(&ex);
    UT_CHECK(dcc::register_complex_type<C>(rt).ok());
    auto edit_def = [](const char *id) {
      return cd::CommandDef(id)
          .input(cd::PropertyDef::pointerProp("block", cd::StructId()))
          .input(cd::PropertyDef::intProp("n"))
          .input(cd::PropertyDef::intProp("fail"));
    };
    add = *cd::addNativeCommand<AddVertex>(rt, edit_def("ut.addVertex"));
    add_noundo = *rt.ext<cd::CommandRegistry>().add(
        edit_def("ut.addVertexNoUndo").flags(cd::CommandFlags::NoUndo).impl("ut.addVertex#impl", [](cd::Runtime &r) {
          return cd::own<cd::Command>(r, "ut.addVertex#impl", litestl::alloc::New<AddVertex>("ut::AddVertex"));
        }));
    two = *cd::addNativeCommand<AddTwo>(rt, edit_def("ut.addTwo"));
    nest = *cd::addNativeCommand<Nest>(rt, edit_def("ut.nest"));
    move = *cd::addNativeCommand<MoveObject>(
        rt, cd::CommandDef("ut.move").input(cd::PropertyDef::intProp("by")).input(cd::PropertyDef::intProp("mem")));
    fail_after_sub = *cd::addNativeCommand<FailAfterSub>(
        rt, cd::CommandDef("ut.failAfterSub").input(cd::PropertyDef::pointerProp("block", cd::StructId())));
    UT_CHECK(cd::registerBlockCommands(rt).ok());
    a = make_block("A");
    b = make_block("B");
    g_object = 0;
  }

  cd::BlockHandle make_block(const char *name)
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box());
    /* the column the outside-write cases write; made before the editor runs */
    fx.k.verts.group().template ensure<litestl::attr::Column<int32_t>>("tag");
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(lib, name, std::move(fx.k));
    UT_CHECK(h.ok());
    return h.ok() ? *h : cd::BlockHandle();
  }
  ComplexBlock<C> &data(cd::BlockHandle h)
  {
    return *static_cast<ComplexBlock<C> *>(lib.get(h)->clientData());
  }
  Journal<C> &journal(cd::BlockHandle h)
  {
    return data(h).cell->journal;
  }
  uint64_t gen(cd::BlockHandle h)
  {
    return journal(h).generation();
  }

  cd::Status run(const cd::CommandDef *def, cd::BlockHandle h, int64_t n = 0, int64_t fail = 0)
  {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(lib, h)).ok());
    UT_CHECK(in.set("n", cd::PropValue::ofInt(n)).ok());
    UT_CHECK(in.set("fail", cd::PropValue::ofInt(fail)).ok());
    return ex.run(ctx, *def, std::move(in)).status();
  }
  cd::Status run_move(int64_t by, int64_t mem = 0)
  {
    cd::PropertyBag in = move->newInputs();
    UT_CHECK(in.set("by", cd::PropValue::ofInt(by)).ok());
    UT_CHECK(in.set("mem", cd::PropValue::ofInt(mem)).ok());
    return ex.run(ctx, *move, std::move(in)).status();
  }
  cd::Status run_delete(cd::BlockHandle h)
  {
    cd::PropertyBag in = rt.ext<cd::CommandRegistry>().find(cd::kDeleteBlockCommand)->newInputs();
    UT_CHECK(in.set("block", block_ptr(lib, h)).ok());
    return ex.run(ctx, cd::kDeleteBlockCommand, std::move(in)).status();
  }

  /* The Probe of the record at @p i, or null for a command that isn't a TestEdit. */
  Probe *probe_at(int i)
  {
    if (i < 0 || i >= history.size()) {
      return nullptr;
    }
    cd::Command &c = const_cast<cd::CommandRecord &>(history.at(i)).command();
    if (AddVertex *p = c.as<AddVertex>()) {
      return p;
    }
    if (AddTwo *p = c.as<AddTwo>()) {
      return p;
    }
    return nullptr;
  }
  /* undo and redo, checking the hash chain when they succeed */
  cd::Status undo()
  {
    Probe *p = probe_at(history.cursor() - 1);
    cd::Status s = ex.undo(ctx);
    if (s.ok() && p) {
      UT_CHECK(content_hash(*p->k) == p->pre);
    }
    return s;
  }
  cd::Status redo()
  {
    Probe *p = probe_at(history.cursor());
    cd::Status s = ex.redo(ctx);
    if (s.ok() && p) {
      UT_CHECK(content_hash(*p->k) == p->post);
    }
    return s;
  }

  /* the invariants, for one block */
  void check(cd::BlockHandle h)
  {
    UT_CHECK(history.validate().ok());
    UT_CHECK(!rt.hasStickyError());
    ComplexBlock<C> &cb = data(h);
    Journal<C> &j = cb.cell->journal;
    UT_CHECK(j.release_misses() == 0);
    UT_CHECK(cb.ed.depth() == 0);
    std::multiset<uint64_t> held, in_j;
    for (auto &[ptr, l] : live_commands()) {
      if (l.cell() != cb.cell) {
        continue;
      }
      for (const TxnHandle &t : *l.handles) {
        if (t.gen == j.generation()) {
          held.insert(t.id);
        }
      }
    }
    uint64_t bytes = 0;
    for (uint32_t i = 0; i < j.undo_count(); i++) {
      in_j.insert(j.txn(i).id);
      bytes += j.txn(i).bytes;
    }
    for (uint32_t i = 0; i < j.redo_count(); i++) {
      in_j.insert(j.undone_txn(i).id);
      bytes += j.undone_txn(i).bytes;
    }
    for (uint64_t id : j.truncated_ids()) {
      in_j.insert(id);
    }
    UT_CHECK(held == in_j);
    if (held != in_j) {
      fprintf(stderr, "  -> commands hold %zu ids, the journal %zu\n", held.size(), in_j.size());
    }
    UT_CHECK(history.memoryUsed() >= bytes);
  }
  void check()
  {
    check(a);
    check(b);
  }
};

cd::Status Nest::body(dcc::EditSession<C> &, cd::Context &ctx)
{
  const cd::CommandDef *add = ctx.runtime().ext<cd::CommandRegistry>().find("ut.addVertex");
  cd::PropertyBag in = add->newInputs();
  UT_CHECK(in.set("block", *ctx.inputs()->get("block")).ok());
  inner = ctx.executor()->runSub(ctx, *add, std::move(in)).status();
  return cd::Status();
}

cd::Status FailAfterSub::exec(cd::Context &ctx)
{
  const cd::CommandDef *add = ctx.runtime().ext<cd::CommandRegistry>().find("ut.addVertex");
  cd::PropertyBag in = add->newInputs();
  UT_CHECK(in.set("block", *ctx.inputs()->get("block")).ok());
  UT_CHECK(in.set("n", cd::PropValue::ofInt(50)).ok());
  CDCC_TRY(ctx.executor()->runSub(ctx, *add, std::move(in)).status());
  return cd::Status::error(cd::StatusCode::Internal, "ut.failAfterSub: asked to fail");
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

/* an uncommanded barrier: the next exec clears, older handles fail loudly */
void test_uncommanded()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const uint64_t g = r.gen(r.a);
  UT_CHECK(r.data(r.a).ed.rebuild_regions() == EditCode::Ok);
  UT_CHECK(r.run(r.add, r.a, 2).ok());
  UT_CHECK(r.gen(r.a) != g && r.data(r.a).cell->clears.uncommanded == 1);
  r.check();
  UT_CHECK(r.undo().ok());
  cd::Status s = r.ex.undo(r.ctx);
  UT_CHECK(!s.ok());
  r.check();
}

/* a write from outside: the next undo refuses and clears */
void test_outside_write()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  UT_CHECK(r.run(r.add, r.b, 1).ok());
  const uint64_t gb = r.gen(r.b);
  r.data(r.a).k.verts.group().template find<litestl::attr::Column<int32_t>>("tag")->set(0, 7);
  UT_CHECK(r.data(r.a).ed.journal_stale());
  UT_CHECK(r.undo().ok() && r.gen(r.b) == gb); /* B's edit, on top, is unaffected */
  r.check();
  /* A's undo refuses, and clears A's journal; the write stays */
  cd::Status s = r.ex.undo(r.ctx);
  UT_CHECK(!s.ok() && r.journal(r.a).undo_count() == 0);
  UT_CHECK(r.data(r.a).cell->clears.refused == 1);
  UT_CHECK(r.data(r.a).k.verts.group().template find<litestl::attr::Column<int32_t>>("tag")->get(0) == 7);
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
    UT_CHECK(!r.ex.undo(r.ctx).ok()); /* the older edit fails by generation */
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
    UT_CHECK(r.gen(r.a) == g && r.data(r.a).cell->clears.uncommanded == 0);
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
  UT_CHECK(r.journal(r.a).undo_count() == 0 && r.data(r.a).cell->last_issued == 0);
  r.check();
  r.history.setMemoryBudget(uint64_t(256) << 20);
  UT_CHECK(r.undo().ok() && r.undo().ok());
  UT_CHECK(r.lib.get(r.a)->state() == cd::BlockState::Live);
  r.check();
  const uint64_t g = r.gen(r.a);
  UT_CHECK(r.run(r.add, r.a, 3).ok() && r.undo().ok() && r.redo().ok());
  UT_CHECK(r.gen(r.a) == g && r.data(r.a).cell->clears.uncommanded == 0);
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
  UT_CHECK(!r.ex.redo(r.ctx).ok());
  UT_CHECK(r.gen(r.a) != g && r.data(r.a).cell->clears.refused == 1);
  r.check();
}

/* an exec failing after its first commits takes them back */
void test_exec_failure()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  const ident::PersistentId before = content_hash(r.data(r.a).k);
  const uint64_t g = r.gen(r.a);
  UT_CHECK(!r.run(r.two, r.a, 3, 1).ok());
  UT_CHECK(content_hash(r.data(r.a).k) == before && r.gen(r.a) == g);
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
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
