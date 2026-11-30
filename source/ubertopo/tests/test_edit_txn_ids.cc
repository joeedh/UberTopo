/* Journal ids for delegated undo (plan 2026-11-29-delegated-undo, S1): ids
 * through undo and redo, commits that push nothing, undo_expect/redo_expect,
 * release, the depth-0 rollback over an outside write, and txn_bytes. */

#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "ubertopo/curves/curve.h"
#include "ubertopo/topo/edit/editor.h"
#include "ut_test.h"

#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using ident::PersistentId;
using test::Fixture;
using test::h;
using test::pt;

namespace {

/* a user column for writes from outside the editor; added before the first
 * transaction, since the column set may not change under one */
template <geom::CoordType C> litestl::attr::Column<int32_t> *tag_column(Complex<C> &k)
{
  return k.verts.group().template ensure<litestl::attr::Column<int32_t>>("tag");
}
inline void outside_write(litestl::attr::Column<int32_t> *tag, int32_t n)
{
  tag->set(0, n);
}

/* one transaction: a new isolated vertex */
template <geom::CoordType C> uint64_t add_vertex(Editor<C> &ed, uint64_t n)
{
  uint64_t id = 0;
  EXPECT_EDIT(ed, ed.begin("v"), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({int(10 + n), 0, 0}), test::pid(5000 + n)), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(&id), EditCode::Ok);
  return id;
}

/* ---- ids survive undo/redo cycles, barriers included ---- */
template <geom::CoordType C> void test_ids_through_cycles()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const PersistentId h0 = h(fx.k);
  std::vector<uint64_t> ids;
  ids.push_back(add_vertex(ed, 1));

  /* a vertex to kill, so compact has a tombstone to drop */
  VertRef v;
  uint64_t id = 0;
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({20, 0, 0}), test::pid(6001), &v), EditCode::Ok);
  EXPECT_EDIT(ed, ed.kill_vertex(v), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(&id), EditCode::Ok);
  ids.push_back(id);
  EXPECT_EDIT(ed, ed.rebuild_regions(&id), EditCode::Ok);
  ids.push_back(id);
  EXPECT_EDIT(ed, ed.compact(&id), EditCode::Ok);
  ids.push_back(id);
  const PersistentId h1 = h(fx.k);

  UT_CHECK(fx.j.undo_count() == 4);
  std::vector<uint64_t> bytes;
  for (uint32_t i = 0; i < 4; i++) {
    UT_CHECK(ids[i] != 0 && (i == 0 || ids[i] > ids[i - 1]));
    UT_CHECK(fx.j.txn(i).id == ids[i]);
    bytes.push_back(fx.j.txn(i).bytes);
    UT_CHECK(bytes[i] > 0 && fx.j.txn_bytes(ids[i]) == bytes[i]);
  }
  UT_CHECK(fx.j.txn(2).snapshot && fx.j.txn(3).snapshot); /* both barriers */
  UT_CHECK(ed.top_id() == ids[3]);

  for (int cycle = 0; cycle < 3; cycle++) {
    for (int i = 3; i >= 0; i--) {
      UT_CHECK(ed.top_id() == ids[i]);
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
      UT_CHECK(fx.j.redo_top_id() == ids[i]);
      UT_CHECK(fx.j.txn_bytes(ids[i]) == bytes[i]); /* the Txn u path keeps it */
    }
    UT_CHECK(ed.top_id() == 0 && h(fx.k) == h0);
    for (int i = 0; i < 4; i++) {
      UT_CHECK(fx.j.redo_top_id() == ids[i]);
      EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
      UT_CHECK(ed.top_id() == ids[i]);
      UT_CHECK(fx.j.txn_bytes(ids[i]) >= bytes[i]);
    }
    UT_CHECK(h(fx.k) == h1);
  }
  for (uint32_t i = 0; i < 4; i++) {
    UT_CHECK(fx.j.txn(i).id == ids[i]);
  }
  UT_CHECK(fx.j.release_misses() == 0);
}

/* ---- commits that push no transaction report 0 ---- */
template <geom::CoordType C> void test_no_op_commits()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  uint64_t id = 7;

  /* empty */
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(&id), EditCode::Ok);
  UT_CHECK(id == 0 && fx.j.undo_count() == 0);

  /* nested: only the outer commit pushes */
  uint64_t inner = 7, outer = 0;
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({10, 0, 0}), test::pid(7001)), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(&inner), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(&outer), EditCode::Ok);
  UT_CHECK(inner == 0 && outer != 0 && ed.top_id() == outer);

  /* compact with no tombstones */
  id = 7;
  EXPECT_EDIT(ed, ed.compact(&id), EditCode::Ok);
  UT_CHECK(id == 0 && ed.top_id() == outer);

  /* commit without a transaction */
  id = 7;
  EXPECT_EDIT(ed, ed.commit(&id), EditCode::NoTransaction);
  UT_CHECK(id == 0);

  /* a primitive outside begin() commits a transaction of its own: top_id moves */
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({11, 0, 0}), test::pid(7002)), EditCode::Ok);
  UT_CHECK(ed.top_id() != 0 && ed.top_id() != outer);

  /* no journal */
  Fixture<C> fy;
  UT_CHECK(fy.box());
  Editor<C> bare(fy.k);
  id = 7;
  EXPECT_EDIT(bare, bare.begin(), EditCode::Ok);
  EXPECT_EDIT(bare, bare.make_vertex(pt<C>({10, 0, 0}), test::pid(7003)), EditCode::Ok);
  EXPECT_EDIT(bare, bare.commit(&id), EditCode::Ok);
  UT_CHECK(id == 0 && bare.top_id() == 0);
  id = 7;
  EXPECT_EDIT(bare, bare.rebuild_regions(&id), EditCode::Ok);
  UT_CHECK(id == 0);
}

/* ---- undo_expect / redo_expect ---- */
template <geom::CoordType C> void test_expect()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  auto *tag = tag_column(fx.k);
  Editor<C> ed(fx.k, &fx.j);
  EXPECT_EDIT(ed, ed.undo_expect(1), EditCode::NothingToUndo);
  const uint64_t a = add_vertex(ed, 1), b = add_vertex(ed, 2);
  const PersistentId hb = h(fx.k);

  EXPECT_EDIT(ed, ed.undo_expect(a), EditCode::NotOnTop);
  UT_CHECK(h(fx.k) == hb && fx.j.undo_count() == 2 && fx.j.redo_count() == 0 && ed.top_id() == b);
  EXPECT_EDIT(ed, ed.undo_expect(b), EditCode::Ok);
  const PersistentId ha = h(fx.k);
  EXPECT_EDIT(ed, ed.redo_expect(a), EditCode::NotOnTop);
  UT_CHECK(h(fx.k) == ha && fx.j.redo_top_id() == b && ed.top_id() == a);
  EXPECT_EDIT(ed, ed.redo_expect(b), EditCode::Ok);
  UT_CHECK(h(fx.k) == hb);
  EXPECT_EDIT(ed, ed.redo_expect(b), EditCode::NothingToRedo);

  /* the stale check comes first, and clears */
  outside_write(tag, 1);
  EXPECT_EDIT(ed, ed.undo_expect(a), EditCode::JournalStale);
  UT_CHECK(fx.j.undo_count() == 0);
}

/* ---- release ---- */
template <geom::CoordType C> void test_release()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  Journal<C> &j = fx.j;
  j.track_releases(true);

  /* at the bottom: exactly that one */
  uint64_t g = j.generation();
  uint64_t a = add_vertex(ed, 1), b = add_vertex(ed, 2), c = add_vertex(ed, 3);
  UT_CHECK(j.release(g, a) == ReleaseResult::Dropped);
  UT_CHECK(j.undo_count() == 2 && j.txn(0).id == b && j.txn(1).id == c && j.txn_bytes(a) == 0);
  UT_CHECK(j.generation() == g);

  /* in the middle: clears, and the rest are skipped by generation */
  const uint64_t d = add_vertex(ed, 4);
  UT_CHECK(j.release(g, c) == ReleaseResult::Cleared);
  UT_CHECK(j.undo_count() == 0 && j.redo_count() == 0 && j.generation() != g);
  UT_CHECK(j.release(g, b) == ReleaseResult::Skipped);
  UT_CHECK(j.release(g, d) == ReleaseResult::Skipped);
  UT_CHECK(j.release_misses() == 0);

  /* undone ones, released farthest first (LinearHistory::clear, newest first) */
  g = j.generation();
  a = add_vertex(ed, 5);
  b = add_vertex(ed, 6);
  c = add_vertex(ed, 7);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(j.release(g, c) == ReleaseResult::Dropped && j.redo_count() == 1);
  UT_CHECK(j.release(g, b) == ReleaseResult::Dropped && j.redo_count() == 0);
  UT_CHECK(j.release(g, a) == ReleaseResult::Dropped && j.undo_count() == 0);
  UT_CHECK(j.release_misses() == 0);

  /* an undone one in the middle takes those redone after it */
  g = j.generation();
  a = add_vertex(ed, 8);
  b = add_vertex(ed, 9);
  c = add_vertex(ed, 10);
  for (int i = 0; i < 3; i++) {
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  }
  UT_CHECK(j.release(g, b) == ReleaseResult::Dropped && j.redo_count() == 1 && j.redo_top_id() == a);
  UT_CHECK(j.release(g, c) == ReleaseResult::Skipped);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(j.release_misses() == 0);

  /* a commit truncates the redo stack: those releases are skips, once */
  j.clear();
  g = j.generation();
  a = add_vertex(ed, 11);
  b = add_vertex(ed, 12);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  c = add_vertex(ed, 13);
  UT_CHECK(j.redo_count() == 0);
  UT_CHECK(j.release(g, b) == ReleaseResult::Skipped && j.release_misses() == 0);

  /* misses: released twice, never issued, a later generation, a generation
   * that doesn't match the id */
  UT_CHECK(j.release(g, b) == ReleaseResult::Miss && j.release_misses() == 1);
  UT_CHECK(j.release(g, next_journal_id()) == ReleaseResult::Miss && j.release_misses() == 2);
  UT_CHECK(j.release(next_journal_id(), 1) == ReleaseResult::Miss && j.release_misses() == 3);
  UT_CHECK(j.release(g - 1, a) == ReleaseResult::Dropped && j.release_misses() == 4);
  UT_CHECK(j.undo_count() == 1 && j.top_id() == c);
}

/* without track_releases (a journal outside coredcc) nothing is remembered,
 * and a release of a dropped id is a miss */
template <geom::CoordType C> void test_release_untracked()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  Journal<C> &j = fx.j;
  const uint64_t g = j.generation();
  for (int i = 0; i < 50; i++) {
    add_vertex(ed, uint64_t(100 + i));
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  }
  const uint64_t a = add_vertex(ed, 200), b = add_vertex(ed, 201), c = add_vertex(ed, 202);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(j.release(g, b) == ReleaseResult::Dropped && j.redo_count() == 0);
  UT_CHECK(j.truncated_ids().empty());
  UT_CHECK(j.release(g, c) == ReleaseResult::Miss && j.release_misses() == 1);

  /* turned on, then off: forgotten */
  j.track_releases(true);
  add_vertex(ed, 203);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  add_vertex(ed, 204);
  UT_CHECK(j.truncated_ids().size() == 1);
  j.track_releases(false);
  UT_CHECK(j.truncated_ids().empty() && j.undo_count() == 2 && j.txn(0).id == a);
}

/* ---- an outside write while a transaction is open (review 2's E1, reversed) ---- */
template <geom::CoordType C> void test_rollback_over_outside_write()
{
  enum class Order { WriteThenEdit, EditThenWrite, Nested, NoEdit };
  for (Order o : {Order::WriteThenEdit, Order::EditThenWrite, Order::Nested, Order::NoEdit}) {
    Fixture<C> fx;
    UT_CHECK(fx.box());
    auto *tag = tag_column(fx.k);
    Editor<C> ed(fx.k, &fx.j);
    add_vertex(ed, 1);
    EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
    if (o == Order::Nested) {
      EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
    }
    if (o == Order::EditThenWrite) {
      EXPECT_EDIT(ed, ed.make_vertex(pt<C>({30, 0, 0}), test::pid(8001)), EditCode::Ok);
    }
    outside_write(tag, 1);
    if (o != Order::EditThenWrite && o != Order::NoEdit) {
      EXPECT_EDIT(ed, ed.make_vertex(pt<C>({30, 0, 0}), test::pid(8001)), EditCode::Ok);
    }
    while (ed.depth() != 0) {
      EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
    }
    EXPECT_EDIT(ed, ed.undo(), EditCode::JournalStale);
    UT_CHECK(fx.j.undo_count() == 0);
  }

  /* commit: the transaction isn't pushed either */
  {
    Fixture<C> fx;
    UT_CHECK(fx.box());
    auto *tag = tag_column(fx.k);
    Editor<C> ed(fx.k, &fx.j);
    add_vertex(ed, 1);
    uint64_t id = 7;
    EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
    outside_write(tag, 1);
    EXPECT_EDIT(ed, ed.make_vertex(pt<C>({30, 0, 0}), test::pid(8001)), EditCode::Ok);
    EXPECT_EDIT(ed, ed.commit(&id), EditCode::Ok);
    UT_CHECK(id == 0 && fx.j.undo_count() == 1);
    EXPECT_EDIT(ed, ed.undo(), EditCode::JournalStale);
    UT_CHECK(fx.j.undo_count() == 0);
  }

  /* no outside write: the journal stays */
  {
    Fixture<C> fx;
    UT_CHECK(fx.box());
    Editor<C> ed(fx.k, &fx.j);
    add_vertex(ed, 1);
    const PersistentId h1 = h(fx.k);
    EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_vertex(pt<C>({30, 0, 0}), test::pid(8001)), EditCode::Ok);
    EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_vertex(pt<C>({31, 0, 0}), test::pid(8002)), EditCode::Ok);
    EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
    UT_CHECK(h(fx.k) == h1 && fx.j.undo_count() == 1);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  }
}

/* ---- txn_bytes is at least what its containers hold ---- */
template <geom::CoordType C> uint64_t container_bytes(const Txn<C> &t)
{
  uint64_t n = uint64_t(t.log.rows.size()) * sizeof(RowCapture) + uint64_t(t.log.bytes.size()) +
               uint64_t(t.log.alloc.size()) * sizeof(AllocEvent) + uint64_t(t.ops.capacity()) * sizeof(OpRecord<C>) +
               uint64_t(t.lineage.capacity()) * sizeof(Lineage);
  for (const OpRecord<C> &op : t.ops) {
    n += uint64_t(op.u.size()) * 4 + uint64_t(op.ids.size()) * sizeof(PersistentId) +
         uint64_t(op.pts.size()) * sizeof(geom::Point<C>) + uint64_t(op.bytes.capacity());
  }
  if (t.snapshot) {
    for (uint32_t g = 0; g < kGroupCount; g++) {
      const litestl::attr::AttrGroup &gr = group_of(*t.snapshot, Grp(g));
      uint64_t row = 0;
      for (uint32_t c = 0; c < gr.column_count(); c++) {
        row += gr.column(c).elem_size();
      }
      n += uint64_t(gr.size()) * row;
    }
  }
  return n;
}

template <geom::CoordType C> void test_txn_bytes()
{
  Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {256, 256, 256}));
  /* before the editor runs: adding a column is a write from outside */
  fx.k.edges.group().template ensure<litestl::attr::Column<int32_t>>("tag");
  Editor<C> ed(fx.k, &fx.j);

  /* a log transaction */
  const uint64_t a = add_vertex(ed, 1);
  UT_CHECK(fx.j.txn_bytes(a) >= container_bytes(fx.j.txn(0)) && container_bytes(fx.j.txn(0)) > 0);

  /* a split: captured rows, allocations, lineage */
  VertRef mid;
  uint64_t id = 0;
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.split_edge(fx.edge_between({0, 0, 0}, {256, 0, 0}), pt<C>({128, 0, 0}), &mid), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(&id), EditCode::Ok);
  const Txn<C> &ts = fx.j.txn(1);
  UT_CHECK(ts.id == id && ts.log.rows.size() > 0 && ts.log.alloc.size() > 0);
  UT_CHECK(fx.j.txn_bytes(id) >= container_bytes(ts));

  /* a barrier: its snapshot at full size, without a geometry store */
  EXPECT_EDIT(ed, ed.rebuild_regions(&id), EditCode::Ok);
  const Txn<C> &tb = fx.j.txn(2);
  UT_CHECK(tb.id == id && tb.snapshot);
  UT_CHECK(tb.snapshot->geom.pool_count() == 0 && fx.k.geom.pool_count() > 0);
  UT_CHECK(fx.j.txn_bytes(id) >= container_bytes(tb));
  UT_CHECK(container_bytes(tb) > fx.k.verts.group().size() * sizeof(geom::Point<C>));

  /* the pool entries a transaction roots */
  const double A[3] = {600, 0, 300}, B[3] = {900, 120, 340};
  VertRef va, vb;
  EdgeRef e;
  EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(A[0], A[1], A[2]), test::pid(9001), &va), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(B[0], B[1], B[2]), test::pid(9002), &vb), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_edge(va, vb, ident::kNoId, &e, EmbedTarget::region(RegionRef(0))), EditCode::Ok);
  litestl::attr::PoolRef arc;
  double s = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, va, vb, 0.3, &arc, &s), EditCode::Ok);
  EXPECT_EDIT(ed, ed.begin(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(e, arc, 0, s), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(&id), EditCode::Ok);
  const uint64_t arc_bytes = curves::entry_bytes(fx.k.geom, arc);
  UT_CHECK(arc_bytes > 0);
  const Txn<C> &tc = fx.j.txn(fx.j.undo_count() - 1);
  UT_CHECK(tc.id == id && fx.j.txn_bytes(id) >= container_bytes(tc) + arc_bytes);

  /* an edit that captures the edge's row but keeps its curve doesn't charge
   * the curve: the same as the edit on an edge without one */
  {
    const uint32_t ci = uint32_t(fx.k.edges.group().index_of("tag"));
    const int32_t one = 1;
    uint8_t b4[sizeof(int32_t)];
    memcpy(b4, &one, sizeof(one));
    const EdgeRef plain = fx.edge_between({0, 0, 0}, {0, 256, 0});
    uint64_t on_curved = 0, on_plain = 0;
    EXPECT_EDIT(ed, ed.begin("t"), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_attr(Grp::Edges, e.i, ci, b4), EditCode::Ok);
    EXPECT_EDIT(ed, ed.commit(&on_curved), EditCode::Ok);
    EXPECT_EDIT(ed, ed.begin("t"), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_attr(Grp::Edges, plain.i, ci, b4), EditCode::Ok);
    EXPECT_EDIT(ed, ed.commit(&on_plain), EditCode::Ok);
    UT_CHECK(on_curved != 0 && on_plain != 0);
    UT_CHECK(fx.j.txn_bytes(on_curved) == fx.j.txn_bytes(on_plain));
    for (int i = 0; i < 2; i++) {
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    }
  }

  /* undone, then redone: the bound stays */
  const uint64_t before = fx.j.txn_bytes(id);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(fx.j.txn_bytes(id) == before);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(fx.j.txn_bytes(id) >= before);
}

} // namespace

int main()
{
  topo::register_column_types();
  const size_t baseline = litestl::alloc::getMemorySize();
  test_ids_through_cycles<double>();
  test_ids_through_cycles<geom::Lattice>();
  test_no_op_commits<double>();
  test_no_op_commits<geom::Lattice>();
  test_expect<double>();
  test_expect<geom::Lattice>();
  test_release<double>();
  test_release<geom::Lattice>();
  test_release_untracked<double>();
  test_rollback_over_outside_write<double>();
  test_rollback_over_outside_write<geom::Lattice>();
  test_txn_bytes<double>();
  test_txn_bytes<geom::Lattice>();
  UT_CHECK(litestl::alloc::getMemorySize() == baseline);
  return ut_test_end();
}
