/* Editor::find_id (plan 2026-11-30-datapath-undo §3.3.1, D1): the
 * ID-to-row lookup the datapath resolves element keys with. The random edit
 * test checks it against a scan after every step (undo, redo, compact and
 * its undo included); this test covers the cases a random run can't reach:
 * a row freed and reused by another ID, duplicates made by an outside write,
 * kNoId and groups without IDs, and use through a const editor. It also counts
 * how often lookups rebuild the index, and checks that a lookup after an
 * outside write doesn't hide that write from the editor's other caches. */

#include "support/edit_fixture.h"
#include "support/id_lookup_check.h"
#include "ubertopo/topo/edit/editor.h"
#include "ut_test.h"

#include <utility>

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

/* Moves the box's top up by one, from outside the editor: every cache that
 * holds geometry goes stale. */
template <geom::CoordType C> void raise_top(Fixture<C> &fx, int z)
{
  for (const auto &[x, y] : std::initializer_list<std::pair<int, int>>{{0, 0}, {4, 0}, {4, 4}, {0, 4}}) {
    const VertRef v = fx.vert_at({x, y, z});
    UT_CHECK(v.i != NONE);
    fx.k.verts.template get<"pos">().set(v.i, test::pt<C>({x, y, z + 1}));
  }
}

template <geom::CoordType C> bool caches_consistent(Editor<C> &ed)
{
  /* the grid's check adopts nothing, so it goes first */
  const bool grid = ed.grid_consistent();
  return grid && ed.index_consistent() && ed.tess_consistent() && ed.face_bvh_consistent() &&
         ed.face_bvh_stale_rebuilds() == 0;
}

/* Lookups build the index once for a complex that was just made, and once
 * after an outside write, whether or not an operation comes between them. */
template <geom::CoordType C> void test_rebuilds()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const Editor<C> &ced = ed;
  auto look = [&] {
    for (int i = 0; i < 5; i++) {
      UT_CHECK(test::id_lookup_matches(ced, fx.k));
    }
  };
  look();
  UT_CHECK(ced.index_builds() == 1);
  VertRef a;
  UT_CHECK(make(ed, 1, 7201, &a) == EditCode::Ok);
  look();
  UT_CHECK(ced.index_builds() == 1); /* the next operation keeps what the lookup built */

  fx.k.verts.template get<".id">().set(a.i, test::pid(7202)); /* outside write */
  look();
  UT_CHECK(ced.index_builds() == 2 && ced.find_id(Grp::Verts, test::pid(7202)).count == 1);
  UT_CHECK(make(ed, 2, 7203) == EditCode::Ok);
  look();
  UT_CHECK(ced.index_builds() == 2 && ed.index_consistent());
}

/* A lookup rebuilds only the index: the grid, T(f) and the face BVH must
 * still be dropped by what comes next, an operation or a query. */
template <geom::CoordType C> void test_other_caches()
{
  for (const bool operation : {true, false}) {
    Fixture<C> fx;
    UT_CHECK(fx.box());
    EditorOptions opt;
    opt.validate = ValidateMode::None;
    Editor<C> ed(fx.k, &fx.j, nullptr, opt);
    UT_CHECK(make(ed, 1, 7301) == EditCode::Ok);
    ed.face_bvh();
    UT_CHECK(caches_consistent(ed)); /* all built now */
    const uint32_t bvh = ed.face_bvh_builds(), tess = ed.tess_builds();

    raise_top(fx, 4);
    UT_CHECK(ed.find_id(Grp::Verts, test::pid(7301)).count == 1);
    if (operation) {
      UT_CHECK(make(ed, 2, 7302) == EditCode::Ok);
    }
    else {
      ed.face_bvh();
    }
    UT_CHECK(caches_consistent(ed));
    UT_CHECK(ed.face_bvh_builds() == bvh + 1 && ed.tess_builds() == tess + 1);
  }
}

/* An outside write while a transaction is open: the commit or rollback marks
 * the caches current, so they must have been dropped before it. */
template <geom::CoordType C> void test_write_in_transaction()
{
  for (const bool commit : {true, false}) {
    for (const bool edit_after : {true, false}) {
      Fixture<C> fx;
      UT_CHECK(fx.box());
      EditorOptions opt;
      opt.validate = ValidateMode::None;
      Editor<C> ed(fx.k, &fx.j, nullptr, opt);
      VertRef a;
      UT_CHECK(make(ed, 1, 7401, &a) == EditCode::Ok);
      ed.face_bvh();
      UT_CHECK(caches_consistent(ed));

      EXPECT_EDIT(ed, ed.begin("open"), EditCode::Ok);
      EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({30, 0, 0}), test::pid(7402)), EditCode::Ok);
      fx.k.verts.template get<".id">().set(a.i, test::pid(7403));
      raise_top(fx, 4);
      if (edit_after) {
        EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({31, 0, 0}), test::pid(7404)), EditCode::Ok);
      }
      EXPECT_EDIT(ed, commit ? ed.commit() : ed.rollback(), EditCode::Ok);
      UT_CHECK(ed.find_id(Grp::Verts, test::pid(7401)).count == 0);
      UT_CHECK(ed.find_id(Grp::Verts, test::pid(7403)).count == 1);
      UT_CHECK(test::id_lookup_matches(ed, fx.k) && caches_consistent(ed));
    }
  }
}

} // namespace

int main()
{
  register_column_types();
  test_reused_row<double>();
  test_reused_row<geom::Lattice>();
  test_duplicates<double>();
  test_duplicates<geom::Lattice>();
  test_rebuilds<double>();
  test_rebuilds<geom::Lattice>();
  test_other_caches<double>();
  test_other_caches<geom::Lattice>();
  test_write_in_transaction<double>();
  test_write_in_transaction<geom::Lattice>();
  return ut_test_end();
}
