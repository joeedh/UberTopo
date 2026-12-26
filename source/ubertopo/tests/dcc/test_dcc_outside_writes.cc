/* Commands that write their complex past its editor (dcc/edit_command.h,
 * EditCommand::outside_). No transaction holds such a write, so undo must
 * answer HistoryLost rather than succeed and leave the write in place.
 *
 * ut.steps runs a list of steps, one letter each:
 *   c  a transaction that adds a vertex
 *   n  a transaction that changes nothing
 *   x  a refused transaction, whose refusal the command ignores
 *   o  c, with an outside write after its edit
 *   w  a transaction with an outside write and no edit
 *   r  x, with an outside write after its edit
 *   b  an outside write with no transaction open
 *   F  the command fails */

#include "dcc_rig.h"

#include <string>

namespace {

std::string g_steps;
int32_t g_tag = 0; /* what the last outside write wrote */

struct Steps : TestEdit<Steps> {
  static constexpr const char *kLabel = "ut.steps";

  void write_outside(cd::Context &ctx)
  {
    ComplexBlock<C> *b = dcc::complex_block<C>(*ctx.library(), *target(ctx));
    auto k = dcc::test_access::mutable_complex(*b);
    k->verts.group().template find<litestl::attr::Column<int32_t>>("tag")->set(0, ++g_tag);
  }
  cd::Status body(dcc::EditSession<C> &s, cd::Context &ctx)
  {
    int64_t n = input_int(ctx, "n");
    for (const char step : g_steps) {
      if (step == 'F') {
        return cd::Status::error(cd::StatusCode::Internal, "ut.steps: asked to fail");
      }
      if (step == 'b') {
        write_outside(ctx);
        continue;
      }
      const bool refused = step == 'x' || step == 'r';
      const cd::Status st = s.txn("step", [&](Editor<C> &ed) {
        EditCode c = step == 'n' || step == 'w' ? EditCode::Ok : add_vertex(ed, n++);
        if (step == 'o' || step == 'w' || step == 'r') {
          write_outside(ctx);
        }
        return c == EditCode::Ok && refused ? EditCode::BadArgument : c;
      });
      UT_CHECK(st.ok() == !refused);
    }
    return cd::Status();
  }
  bool fold(Steps &next)
  {
    return fold_handles_from(next);
  }
  static cd::lbt::Struct<Steps> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<Steps>("ut::Steps", sizeof(Steps));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

struct World {
  Rig r;
  const cd::CommandDef *steps = nullptr;
  World()
  {
    steps = *cd::addNativeCommand<Steps>(
        r.rt, cd::CommandDef("ut.steps")
                  .input(cd::PropertyDef::pointerProp("block", cd::StructId()))
                  .input(cd::PropertyDef::intProp("n").defaultValue(cd::PropValue::ofInt(0)))
                  .input(cd::PropertyDef::intProp("fail").defaultValue(cd::PropValue::ofInt(0))));
  }
  cd::Status run(const char *what, int64_t n, cd::BlockHandle h)
  {
    g_steps = what;
    return r.run(steps, h, n);
  }
  cd::Status run(const char *what, int64_t n = 10)
  {
    return run(what, n, r.a);
  }
  Steps *command(int i)
  {
    return const_cast<cd::CommandRecord &>(r.history.at(i)).command().as<Steps>();
  }
  ident::PersistentId hash(cd::BlockHandle h)
  {
    return content_hash(r.data(h).complex());
  }
  ident::PersistentId hash()
  {
    return hash(r.a);
  }
  /* undo stops at a barrier, with a notice, and changes nothing */
  void undo_lost(const char *what)
  {
    const ident::PersistentId ha = hash(r.a), hb = hash(r.b);
    UT_CHECK(r.ex.undo(r.ctx).ok());
    const bool stopped = !r.history.lastNotice().empty() && !r.history.canUndo();
    UT_CHECK(stopped && hash(r.a) == ha && hash(r.b) == hb);
    if (!stopped) {
      fprintf(stderr, "  steps \"%s\": undo didn't stop\n", what);
    }
  }
};

/* with nothing in the journal before the command, where the editor has
 * nothing to clear, and above another edit */
void test_lost()
{
  for (const char *what : {"o", "w", "r", "b", "co", "oc", "coc", "cw", "wc", "crc", "rc", "bc", "cb", "cbc", "no", "on"}) {
    for (const bool above : {false, true}) {
      World w;
      if (above) {
        UT_CHECK(w.r.run(w.r.add, w.r.a, 1).ok());
      }
      UT_CHECK(w.run(what).ok());
      UT_CHECK(w.r.tag(w.r.a) == g_tag);
      w.r.check();

      /* the checks, and the acts without them: neither says it worked */
      Steps *c = w.command(above ? 1 : 0);
      UT_CHECK(c && c->checkUndo(w.r.ctx).code() == cd::StatusCode::HistoryLost);
      UT_CHECK(c && c->checkRedo(w.r.ctx).code() == cd::StatusCode::HistoryLost);
      w.undo_lost(what);
      UT_CHECK(w.r.tag(w.r.a) == g_tag);
      UT_CHECK(w.r.ex.redo(w.r.ctx).code() != cd::StatusCode::Ok || !w.r.history.canRedo());
      w.r.check();

      /* what follows undoes and redoes, back to the same barrier */
      const ident::PersistentId h0 = w.hash();
      UT_CHECK(w.r.run(w.r.add, w.r.a, 30).ok());
      const ident::PersistentId h1 = w.hash();
      UT_CHECK(w.r.undo().ok() && w.r.history.lastNotice().empty() && w.hash() == h0);
      UT_CHECK(w.r.redo().ok() && w.r.history.lastNotice().empty() && w.hash() == h1);
      w.r.check();
    }
  }
}

/* undo and redo called without their checks */
void test_acts()
{
  for (const char *what : {"o", "oc", "co", "b"}) {
    for (const bool redo : {false, true}) {
      World w;
      UT_CHECK(w.run(what).ok());
      const ident::PersistentId h = w.hash();
      Steps *c = w.command(0);
      if (redo) {
        UT_CHECK(!c->redo(w.r.ctx).ok());
      }
      else {
        c->undo(w.r.ctx);
        UT_CHECK(w.r.rt.hasStickyError() && !w.r.rt.takeStickyError().ok());
      }
      UT_CHECK(w.hash() == h && w.r.tag(w.r.a) == g_tag);
    }
  }
}

/* no outside write: undo and redo work, also for a command that changed
 * nothing, and also after an outside write that came before it */
void test_kept()
{
  for (const char *what : {"", "n", "x", "c", "cnc", "xc", "nx"}) {
    for (const bool stale : {false, true}) {
      World w;
      UT_CHECK(w.r.run(w.r.add, w.r.a, 1).ok());
      if (stale) {
        w.r.outside_write(w.r.a, 77);
      }
      const ident::PersistentId h0 = w.hash();
      UT_CHECK(w.run(what).ok());
      const ident::PersistentId h1 = w.hash();
      for (int i = 0; i < 2; i++) {
        UT_CHECK(w.r.undo().ok() && w.r.history.lastNotice().empty() && w.hash() == h0);
        UT_CHECK(w.r.redo().ok() && w.r.history.lastNotice().empty() && w.hash() == h1);
      }
      w.r.check();
      UT_CHECK(w.r.undo().ok() && w.hash() == h0);
      if (stale) {
        w.undo_lost(what); /* the edit before the outside write */
      }
      else {
        UT_CHECK(w.r.undo().ok() && w.r.history.lastNotice().empty());
      }
    }
  }
}

/* one step of a group is lost: neither complex's work is undone */
void test_group()
{
  World w;
  UT_CHECK(w.r.ex.beginGroup(w.r.ctx, "ut.group").ok());
  UT_CHECK(w.run("co", 10, w.r.a).ok() && w.run("c", 20, w.r.b).ok());
  UT_CHECK(w.r.ex.endGroup(w.r.ctx).ok());
  w.undo_lost("group");
  w.r.check();
}

/* Why such a command isn't refused instead: a rollback, and the undo of the
 * command's other transactions, restore only the rows the editor captured
 * before it wrote them. The outside write to another row stays, and the edits
 * before it are lost all the same. */
void test_failure_keeps_the_write()
{
  for (const char *what : {"oF", "coF", "rF", "bF"}) {
    World w;
    UT_CHECK(w.r.run(w.r.add, w.r.a, 1).ok());
    UT_CHECK(!w.run(what).ok());
    UT_CHECK(w.r.history.size() == 1 && w.r.tag(w.r.a) == g_tag);
    w.undo_lost(what);
  }
}

/* a command that can't be undone doesn't fold with one that can */
void test_fold()
{
  const struct {
    const char *first, *second;
    bool folds;
  } cases[] = {{"c", "c", true}, {"c", "n", true}, {"c", "o", false}, {"o", "c", false}, {"n", "w", false}};
  for (const auto &[first, second, folds] : cases) {
    World w;
    UT_CHECK(w.run(first, 10).ok() && w.run(second, 20).ok());
    Steps *a = w.command(0), *b = w.command(1);
    const size_t na = a->handles().size(), nb = b->handles().size();
    UT_CHECK(a->fold(*b) == folds);
    UT_CHECK(folds ? a->handles().size() == na + nb && b->handles().empty() :
                     a->handles().size() == na && b->handles().size() == nb);
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_lost();
  test_acts();
  test_kept();
  test_group();
  test_failure_keeps_the_write();
  test_fold();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
