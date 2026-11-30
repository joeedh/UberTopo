/* Editor::add_column (plan 2026-11-30-datapath-undo D8, §3.3.8): a column add
 * is a barrier transaction. Undo restores the snapshot; redo adds the column
 * again with the exact schema stamp the add produced, so the transactions
 * after it still undo and redo across it without a journal clear. */

#include "support/edit_fixture.h"
#include "ubertopo/topo/edit/editor.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using test::Fixture;
using F = litestl::attr::Column<float>;

namespace {

template <geom::CoordType C> uint64_t stamp(const Complex<C> &k)
{
  return k.verts.group().schema_version();
}

template <geom::CoordType C> EditCode add_vertex(Editor<C> &ed, int n)
{
  if (EditCode c = ed.begin("add"); c != EditCode::Ok) {
    return c;
  }
  if (EditCode c = ed.make_vertex(test::pt<C>({20 + n, 0, 0}), test::pid(uint64_t(5000 + n))); c != EditCode::Ok) {
    ed.rollback();
    return c;
  }
  return ed.commit();
}

template <geom::CoordType C> void test_undo_redo_across_add()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  UT_CHECK(add_vertex(ed, 1) == EditCode::Ok);
  const uint64_t s0 = stamp(fx.k);
  uint64_t id = 0;
  UT_CHECK(ed.template ensure_column<F>(Grp::Verts, "weight", 2.0f, {}, &id) == EditCode::Ok && id != 0);
  const uint64_t s1 = stamp(fx.k);
  UT_CHECK(s1 != s0 && fx.k.verts.group().find_any("weight") != nullptr);
  UT_CHECK(add_vertex(ed, 2) == EditCode::Ok);
  UT_CHECK(add_vertex(ed, 3) == EditCode::Ok);
  const uint64_t gen = fx.j.generation();
  const ident::PersistentId full = content_hash(fx.k);
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < 4; i++) {
      UT_CHECK(ed.undo() == EditCode::Ok);
    }
    UT_CHECK(stamp(fx.k) != s1 && fx.k.verts.group().find_any("weight") == nullptr);
    for (int i = 0; i < 4; i++) {
      UT_CHECK(ed.redo() == EditCode::Ok);
    }
    UT_CHECK(stamp(fx.k) == s1); /* the exact stamp */
    UT_CHECK(fx.j.generation() == gen && fx.j.undo_count() == 4);
    UT_CHECK(content_hash(fx.k) == full);
  }
  /* the same column again: no transaction */
  id = 7;
  UT_CHECK(ed.template ensure_column<F>(Grp::Verts, "weight", 2.0f, {}, &id) == EditCode::Ok && id == 0);
  UT_CHECK(fx.j.undo_count() == 4);
  /* a different column under the name, a bad default size, an open transaction */
  UT_CHECK(ed.template ensure_column<F>(Grp::Verts, "weight", 3.0f) == EditCode::BadArgument);
  const uint8_t one = 1;
  UT_CHECK(ed.add_column(Grp::Verts, "w2", F::static_type(), std::span<const uint8_t>(&one, 1)) ==
           EditCode::BadArgument);
  UT_CHECK(ed.begin("open") == EditCode::Ok);
  UT_CHECK(ed.template ensure_column<F>(Grp::Verts, "w3") == EditCode::OpenTransaction);
  UT_CHECK(ed.rollback() == EditCode::Ok);
  UT_CHECK(fx.j.generation() == gen && fx.j.undo_count() == 4);
}

} // namespace

int main()
{
  register_column_types();
  test_undo_redo_across_add<double>();
  test_undo_redo_across_add<geom::Lattice>();
  return ut_test_end();
}
