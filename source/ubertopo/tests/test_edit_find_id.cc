/* Editor::find_id (plan 2026-11-30-datapath-undo §3.3.1, D1): the
 * ID-to-row lookup the datapath resolves element keys with. The random edit
 * test checks it against a scan after every step (undo, redo, compact and
 * its undo included); this test covers the cases a random run can't reach:
 * a row freed and reused by another ID, duplicates made by an outside write,
 * kNoId and groups without IDs, and use through a const editor. */

#include "support/edit_fixture.h"
#include "support/id_lookup_check.h"
#include "ubertopo/topo/edit/editor.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using test::Fixture;

namespace {

template <geom::CoordType C> EditCode make(Editor<C> &ed, int n, uint64_t id, VertRef *v = nullptr)
{
  if (EditCode c = ed.begin("make"); c != EditCode::Ok) {
    return c;
  }
  if (EditCode c = ed.make_vertex(test::pt<C>({20 + n, 0, 0}), test::pid(id), v); c != EditCode::Ok) {
    ed.rollback();
    return c;
  }
  return ed.commit();
}

template <geom::CoordType C> EditCode kill(Editor<C> &ed, VertRef v)
{
  if (EditCode c = ed.begin("kill"); c != EditCode::Ok) {
    return c;
  }
  if (EditCode c = ed.kill_vertex(v); c != EditCode::Ok) {
    ed.rollback();
    return c;
  }
  return ed.commit();
}

template <geom::CoordType C> void test_reused_row()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const Editor<C> &ced = ed;
  UT_CHECK(test::id_lookup_matches(ced, fx.k));

  VertRef a, b;
  UT_CHECK(make(ed, 1, 7001, &a) == EditCode::Ok);
  IdLookup l = ced.find_id(Grp::Verts, test::pid(7001));
  UT_CHECK(l.count == 1 && l.row == a.i);
  UT_CHECK(kill(ed, a) == EditCode::Ok);
  UT_CHECK(ced.find_id(Grp::Verts, test::pid(7001)).count == 0);
  UT_CHECK(make(ed, 2, 7002, &b) == EditCode::Ok);
  l = ced.find_id(Grp::Verts, test::pid(7002));
  UT_CHECK(l.count == 1 && l.row == b.i);
  UT_CHECK(ced.find_id(Grp::Verts, test::pid(7001)).count == 0);
  UT_CHECK(test::id_lookup_matches(ced, fx.k) && ed.index_consistent());

  /* undo the make and the kill: 7001 is back on its row, 7002 is gone */
  UT_CHECK(ed.undo() == EditCode::Ok && ed.undo() == EditCode::Ok);
  l = ced.find_id(Grp::Verts, test::pid(7001));
  UT_CHECK(l.count == 1 && l.row == a.i);
  UT_CHECK(ced.find_id(Grp::Verts, test::pid(7002)).count == 0);
  UT_CHECK(ed.redo() == EditCode::Ok && ed.redo() == EditCode::Ok);
  l = ced.find_id(Grp::Verts, test::pid(7002));
  UT_CHECK(l.count == 1 && l.row == b.i);

  /* compact renumbers rows; its undo puts them back. Freeing c below d
   * makes compact move d down a row. */
  VertRef c, d;
  UT_CHECK(make(ed, 3, 7003, &c) == EditCode::Ok && make(ed, 4, 7004, &d) == EditCode::Ok && c.i < d.i);
  UT_CHECK(kill(ed, c) == EditCode::Ok);
  uint64_t cid = 0;
  UT_CHECK(ed.compact(&cid) == EditCode::Ok && cid != 0);
  l = ced.find_id(Grp::Verts, test::pid(7004));
  UT_CHECK(l.count == 1 && l.row != d.i);
  UT_CHECK(test::id_lookup_matches(ced, fx.k) && ed.index_consistent());
  UT_CHECK(ed.undo() == EditCode::Ok);
  l = ced.find_id(Grp::Verts, test::pid(7004));
  UT_CHECK(l.count == 1 && l.row == d.i);
  UT_CHECK(test::id_lookup_matches(ced, fx.k) && ed.index_consistent());

  /* kNoId and groups without ID slots have no key */
  UT_CHECK(ced.find_id(Grp::Verts, ident::kNoId).count == 0);
  UT_CHECK(ced.find_id(Grp::Regions, test::pid(7002)).count == 0);
  /* a vertex and a face may share an ID: each group looks up its own */
  UT_CHECK(ced.find_id(Grp::Faces, test::pid(7002)).count == 0);
}

/* Duplicates come only from outside writes (the editor refuses a used ID,
 * and validation reports one, so the editor here runs ValidateMode::None).
 * The lookup sees the write and reports the ID as ambiguous. Once the index
 * is valid again, the editor kills one holder: the row-by-row update leaves
 * the other holder's row. */
template <geom::CoordType C> void test_duplicates()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  EditorOptions opt;
  opt.validate = ValidateMode::None;
  Editor<C> ed(fx.k, &fx.j, nullptr, opt);
  const Editor<C> &ced = ed;
  VertRef a, b;
  UT_CHECK(make(ed, 1, 7101, &a) == EditCode::Ok);
  UT_CHECK(make(ed, 2, 7102, &b) == EditCode::Ok);
  UT_CHECK(ced.find_id(Grp::Verts, test::pid(7101)).count == 1);

  fx.k.verts.template get<".id">().set(b.i, test::pid(7101)); /* outside write */
  IdLookup l = ced.find_id(Grp::Verts, test::pid(7101));
  UT_CHECK(l.count == 2 && l.row == 0);
  UT_CHECK(ced.find_id(Grp::Verts, test::pid(7102)).count == 0);
  UT_CHECK(test::id_lookup_matches(ced, fx.k));

  /* an editor operation adopts the write, so the index is valid again */
  UT_CHECK(make(ed, 3, 7103) == EditCode::Ok);
  UT_CHECK(ced.find_id(Grp::Verts, test::pid(7101)).count == 2);
  UT_CHECK(kill(ed, a) == EditCode::Ok);
  l = ced.find_id(Grp::Verts, test::pid(7101));
  UT_CHECK(l.count == 1 && l.row == b.i);
  UT_CHECK(test::id_lookup_matches(ced, fx.k) && ed.index_consistent());
  UT_CHECK(ed.undo() == EditCode::Ok);
  l = ced.find_id(Grp::Verts, test::pid(7101));
  UT_CHECK(l.count == 2 && l.row == 0);
  UT_CHECK(test::id_lookup_matches(ced, fx.k) && ed.index_consistent());
}

} // namespace

int main()
{
  register_column_types();
  test_reused_row<double>();
  test_reused_row<geom::Lattice>();
  test_duplicates<double>();
  test_duplicates<geom::Lattice>();
  return ut_test_end();
}
