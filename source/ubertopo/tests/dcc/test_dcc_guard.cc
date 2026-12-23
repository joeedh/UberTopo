/* Stage D8 of plan 2026-11-30-datapath-undo (§3.3.8): writes to a held
 * complex from outside its editor are stopped where they happen.
 *
 * - Commands, drags, undo and redo write through the editor, which opens the
 *   block's write guard, so they work with the guard locked.
 * - Copies of a held complex (saving, duplicating) are unbound and free.
 * - In builds with LITESTL_WRITE_GUARD, a write past the access rules (a
 *   const_cast) aborts at the write, naming the guard; also between two drag
 *   updates, and after a barrier's undo or a compact replaced the stores. The
 *   death cases run in a child process (litestl/tests/death_test.h). */

#include "dcc_rig.h"

#include "litestl/tests/death_test.h"
#include "ubertopo/topo/io.h"

namespace {

constexpr const char *kGuard = "locked by 'ubertopo::dcc::ComplexBlock' outside any write scope";

Complex<C> &raw(Rig &r, cd::BlockHandle h)
{
  return const_cast<Complex<C> &>(r.data(h).complex());
}

/* ---- death cases ---- */
void die_column_set()
{
  Rig r;
  r.raw_write(r.a, 1);
}
void die_column_add()
{
  Rig r;
  raw(r, r.a).verts.group().ensure<litestl::attr::Column<float>>("extra");
}
void die_pool_add()
{
  Rig r;
  raw(r, r.a).geom.add_pool<litestl::attr::InternPool<uint64_t>>("test.extra");
}
void die_between_drag_updates()
{
  Rig r;
  DragPlan p;
  p.updates = 3;
  p.outside_at = 2;
  p.raw_outside = true;
  (void)r.drag(r.a, 10, p);
}
/* restore_snapshot moves the snapshot into the complex: the stores it brings
 * are bound to the block's guard */
void die_after_barrier_undo()
{
  Rig r;
  {
    auto ed = dcc::test_access::mutable_editor(r.data(r.a));
    uint64_t id = 0;
    UT_CHECK(ed->rebuild_regions(&id) == EditCode::Ok && id != 0);
    UT_CHECK(ed->undo() == EditCode::Ok);
  }
  r.raw_write(r.a, 1);
}
/* compact permutes every column, replacing its store by move assignment */
void die_after_compact()
{
  Rig r;
  {
    auto ed = dcc::test_access::mutable_editor(r.data(r.a));
    VertRef v;
    UT_CHECK(ed->begin("make") == EditCode::Ok);
    UT_CHECK(ed->make_vertex(test::pt<C>({40, 0, 0}), test::pid(9001), &v) == EditCode::Ok);
    UT_CHECK(ed->commit() == EditCode::Ok);
    UT_CHECK(ed->begin("kill") == EditCode::Ok);
    UT_CHECK(ed->kill_vertex(v) == EditCode::Ok);
    UT_CHECK(ed->commit() == EditCode::Ok);
    uint64_t id = 0;
    UT_CHECK(ed->compact(&id) == EditCode::Ok && id != 0);
  }
  r.raw_write(r.a, 1);
}

/* Commands, drags, undo and redo all run with the guard locked. */
void test_editor_writes_pass()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  UT_CHECK(r.run(r.two, r.a, 2).ok());
  DragPlan p;
  UT_CHECK(r.drag(r.a, 10, p).ok());
  p.end = DragPlan::Cancel;
  UT_CHECK(r.drag(r.a, 20, p).ok());
  /* a move by positions (forgedcc's script geometry plan §3.5): every vertex up a unit */
  {
    const Complex<C> &k = r.data(r.a).complex();
    std::vector<uint8_t> ids;
    std::vector<double> ps;
    k.verts.for_each_live([&](uint32_t v) {
      uint8_t b[16];
      dcc::views_detail::put_id(b, k.vert_id(VertRef(v)));
      ids.insert(ids.end(), b, b + 16);
      const auto q = k.pos(VertRef(v));
      ps.insert(ps.end(), {q[0], q[1], q[2] + 1.0 / 256});
    });
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetPositionsCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    UT_CHECK(in.set("ids", cd::PropValue::ofBytes(std::span<const uint8_t>(ids.data(), ids.size()))).ok());
    UT_CHECK(in.set("positions", cd::PropValue::ofBytes(std::span<const uint8_t>(
                                     reinterpret_cast<const uint8_t *>(ps.data()), ps.size() * sizeof(double))))
                 .ok());
    UT_CHECK(r.ex.run(r.ctx, *def, std::move(in)).ok());
  }
  UT_CHECK(r.undo().ok() && r.undo().ok() && r.undo().ok() && r.redo().ok() && r.redo().ok() && r.redo().ok());
  r.check();
#if LITESTL_WRITE_GUARD
  const Complex<C> &k = r.data(r.a).complex();
  UT_CHECK(k.verts.group().guard() != nullptr && k.verts.group().guard()->locked());
  UT_CHECK(k.geom.guard() == k.verts.group().guard());
  UT_CHECK(k.verts.group().guard()->open_depth() == 0);
#endif
}

/* Copies of a held complex are unbound: saving and duplicating work. */
void test_copies_unbound()
{
  Rig r;
  UT_CHECK(r.run(r.add, r.a, 1).ok());
  litestl::io::ByteWriter w;
  topo::write(r.data(r.a).complex(), w); /* copies and canonicalises the copy */
  UT_CHECK(w.bytes.size() > 0);
  Complex<C> copy(r.data(r.a).complex());
  UT_CHECK(copy.verts.group().guard() == nullptr && copy.geom.guard() == nullptr);
  copy.verts.group().ensure<litestl::attr::Column<float>>("extra");
  const cd::BlockHandle c = r.run_duplicate(r.a);
  UT_CHECK(r.live(c));
  UT_CHECK(content_hash(r.data(c).complex()) == content_hash(r.data(r.a).complex()));
  r.check();
}

void test_death_cases(const char *exe)
{
#if LITESTL_WRITE_GUARD
  const char *cases[][2] = {
      {"column_set", "a column write"},
      {"column_add", "a column add"},
      {"pool_add", "PoolStore::add_pool"},
      {"between_drag_updates", "a column write"},
      {"after_barrier_undo", "a column write"},
      {"after_compact", "a column write"},
  };
  for (const auto &c : cases) {
    UT_CHECK(litestl::test::dies(exe, c[0], c[1]));
    UT_CHECK(litestl::test::dies(exe, c[0], kGuard));
  }
#else
  /* compiled out: there is no guard to find */
  (void)exe;
  Rig r;
  UT_CHECK(r.data(r.a).complex().verts.group().guard() == nullptr);
#endif
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  LT_DEATH_CASES(argc,
                 argv,
                 {"column_set", die_column_set},
                 {"column_add", die_column_add},
                 {"pool_add", die_pool_add},
                 {"between_drag_updates", die_between_drag_updates},
                 {"after_barrier_undo", die_after_barrier_undo},
                 {"after_compact", die_after_compact});
  test_editor_writes_pass();
  test_copies_unbound();
  test_death_cases(argv[0]);
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
