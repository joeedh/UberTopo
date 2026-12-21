/* Editor::set_attr_bulk (plan 2026-12-02-uv-generation P5; W17, plan
 * docs/plans/2026-12-08-uv-w17-api.md), for double and float:
 *  - refusals before any write: Global group, a builtin column, a column
 *    holding pool refs, a wrong size, a dead row, a frozen complex;
 *  - a write is one undo step, undo and redo restore the hashes (redo
 *    checked with verify_redo), a later duplicate row wins, and float2,
 *    bool (edges) and uint32 (face sides) columns all work;
 *  - a rollback inside a transaction restores the hash;
 *  - every validation mode accepts it, and it leaves the editor's caches
 *    alone: no TessCache marks, no build, no BVH work. */

#include <cstring>
#include <vector>

#include "litestl/attr/bool_column.h"
#include "litestl/attr/pool_ref.h"
#include "litestl/math/vector.h"
#include "support/edit_fixture.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/schema.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::math::float2;
using test::Fixture;
using F2 = litestl::attr::Column<float2>;
using U32 = litestl::attr::Column<uint32_t>;

namespace {

template <typename T> std::vector<uint8_t> bytes_of(const std::vector<T> &v)
{
  std::vector<uint8_t> b(v.size() * sizeof(T));
  if (!v.empty()) {
    memcpy(b.data(), v.data(), b.size());
  }
  return b;
}

template <typename T> std::span<const uint8_t> sp(const std::vector<T> &v)
{
  return std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(T));
}

std::span<const uint32_t> rows_of(const std::vector<uint32_t> &v)
{
  return std::span<const uint32_t>(v.data(), v.size());
}

template <geom::CoordType C> std::vector<uint32_t> live_rows(const Complex<C> &k, Grp g)
{
  std::vector<uint32_t> out;
  if (g == Grp::Coedges) {
    k.coedges.for_each_live([&](uint32_t i) { out.push_back(i); });
  }
  else if (g == Grp::Edges) {
    k.edges.for_each_live([&](uint32_t i) { out.push_back(i); });
  }
  else if (g == Grp::Sides) {
    k.faces.for_each_live([&](uint32_t f) {
      out.push_back(2 * f);
      out.push_back(2 * f + 1);
    });
  }
  return out;
}

template <geom::CoordType C> void test_refusals()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  auto *uv = fx.k.coedges.group().template ensure<F2>("uv.main.coord");
  auto *ref = fx.k.faces.group().template ensure<litestl::attr::Column<litestl::attr::PoolRef>>("name");
  UT_CHECK(uv && ref);
  const uint32_t ci = uint32_t(fx.k.coedges.group().index_of("uv.main.coord"));
  const uint32_t ri = uint32_t(fx.k.faces.group().index_of("name"));
  Editor<C> ed(fx.k, &fx.j);
  const std::vector<uint32_t> rows = live_rows(fx.k, Grp::Coedges);
  std::vector<float2> vals(rows.size(), float2(1.0f, 2.0f));
  const ident::PersistentId h0 = content_hash(fx.k);
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Global, 0, rows_of(rows), sp(vals)), EditCode::BadArgument);
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, 0, rows_of(rows), sp(vals)), EditCode::BadArgument); /* builtin */
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, 9999, rows_of(rows), sp(vals)), EditCode::BadArgument);
  {
    std::vector<uint32_t> one = {0};
    std::vector<litestl::attr::PoolRef> r(1);
    EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Faces, ri, rows_of(one), sp(r)), EditCode::BadArgument); /* refs */
  }
  std::vector<float2> short_vals(vals.begin(), vals.end() - 1);
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, ci, rows_of(rows), sp(short_vals)), EditCode::BadArgument);
  std::vector<uint32_t> dead = rows;
  dead.back() = fx.k.coedges.capacity() + 5;
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, ci, rows_of(dead), sp(vals)), EditCode::DeadElement);
  UT_CHECK(content_hash(fx.k) == h0);
  UT_CHECK(fx.j.undo_count() == 0);
  /* empty: Ok, nothing written */
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, ci, {}, {}), EditCode::Ok);
  UT_CHECK(content_hash(fx.k) == h0);
  /* frozen */
  UT_CHECK(freeze(fx.k) == FreezeResult::Ok);
  const ident::PersistentId hf = content_hash(fx.k);
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, ci, rows_of(rows), sp(vals)), EditCode::Frozen);
  UT_CHECK(content_hash(fx.k) == hf);
}

/* one value of a custom column: no validation and no marks, as in bulk, and
 * undo, redo and rollback restore it */
template <geom::CoordType C> void test_single(ValidateMode mode)
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  const auto *weight = fx.k.faces.group().template ensure<litestl::attr::Column<float>>("weight", 1.0f);
  const uint32_t ci = uint32_t(fx.k.faces.group().index_of("weight"));
  EditorOptions eo;
  eo.validate = mode;
  eo.verify_redo = true;
  Editor<C> ed(fx.k, &fx.j, nullptr, eo);
  const auto put = [&](float x) {
    return ed.set_attr(Grp::Faces, 2, ci, std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(&x), sizeof(x)));
  };
  const auto got = [&] { return (*weight)[2]; };
  const ident::PersistentId h0 = content_hash(fx.k);
  EXPECT_EDIT(ed, put(2.0f), EditCode::Ok);
  UT_CHECK(ed.tess_builds() == 0); /* nothing was validated, so nothing was built */
  (void)ed.tess();
  (void)ed.face_bvh();
  EXPECT_EDIT(ed, put(3.0f), EditCode::Ok);
  UT_CHECK(ed.face_bvh_marks() == 0 && got() == 3.0f);
  EXPECT_EDIT(ed, ed.begin("rolled back"), EditCode::Ok);
  EXPECT_EDIT(ed, put(4.0f), EditCode::Ok);
  ed.rollback();
  UT_CHECK(got() == 3.0f);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(fx.k) == h0 && got() == 1.0f);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(got() == 3.0f && fx.valid());
}

template <geom::CoordType C> void test_write_undo_redo(ValidateMode mode)
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  fx.k.coedges.group().template ensure<F2>("uv.main.coord", float2(0.0f, 0.0f));
  fx.k.edges.group().template ensure<litestl::attr::BoolColumn>("uv.main.seam");
  fx.k.faces.sides().group().template ensure<U32>("side.tag", 7u);
  const uint32_t ci = uint32_t(fx.k.coedges.group().index_of("uv.main.coord"));
  const uint32_t si = uint32_t(fx.k.edges.group().index_of("uv.main.seam"));
  const uint32_t ti = uint32_t(fx.k.faces.sides().group().index_of("side.tag"));
  EditorOptions eo;
  eo.validate = mode;
  eo.verify_redo = true;
  Editor<C> ed(fx.k, &fx.j, nullptr, eo);
  /* warm the caches */
  (void)ed.tess();
  (void)ed.face_bvh();
  const uint32_t builds = ed.tess_builds(), bvh_builds = ed.face_bvh_builds();
  const ident::PersistentId h0 = content_hash(fx.k);

  std::vector<uint32_t> rows = live_rows(fx.k, Grp::Coedges);
  std::vector<float2> vals;
  for (size_t i = 0; i < rows.size(); i++) {
    vals.push_back(float2(float(i), float(2 * i) + 0.5f));
  }
  /* a duplicate of the first row, later: it wins */
  rows.push_back(rows[0]);
  vals.push_back(float2(-3.0f, -4.0f));
  uint64_t id = 0;
  EXPECT_EDIT(ed, ed.begin("bulk"), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, ci, rows_of(rows), sp(vals)), EditCode::Ok);
  const std::vector<uint32_t> erows = live_rows(fx.k, Grp::Edges);
  std::vector<uint8_t> evals(erows.size());
  for (size_t i = 0; i < erows.size(); i++) {
    evals[i] = uint8_t(i % 2);
  }
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Edges, si, rows_of(erows), sp(evals)), EditCode::Ok);
  const std::vector<uint32_t> srows = live_rows(fx.k, Grp::Sides);
  std::vector<uint32_t> svals(srows.size(), 11u);
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Sides, ti, rows_of(srows), sp(svals)), EditCode::Ok);
  UT_CHECK(ed.face_bvh_marks() == 0); /* no EditTess marks */
  EXPECT_EDIT(ed, ed.commit(&id), EditCode::Ok);
  UT_CHECK(id != 0 && fx.j.undo_count() == 1);

  const auto *uv = fx.k.coedges.group().template find<F2>("uv.main.coord");
  const auto *seam = fx.k.edges.group().template find<litestl::attr::BoolColumn>("uv.main.seam");
  const auto *tag = fx.k.faces.sides().group().template find<U32>("side.tag");
  for (size_t i = 0; i + 1 < rows.size(); i++) {
    const float2 want = i == 0 ? float2(-3.0f, -4.0f) : vals[i];
    UT_CHECK(memcmp(&(*uv)[rows[i]], &want, sizeof(float2)) == 0);
  }
  for (size_t i = 0; i < erows.size(); i++) {
    UT_CHECK(litestl::attr::get_bool(*seam, erows[i]) == (evals[i] != 0));
  }
  for (const uint32_t r : srows) {
    UT_CHECK((*tag)[r] == 11u);
  }
  const ident::PersistentId h1 = content_hash(fx.k);
  UT_CHECK(h1 != h0);
  /* the caches weren't touched */
  (void)ed.tess();
  (void)ed.face_bvh();
  UT_CHECK(ed.tess_builds() == builds && ed.face_bvh_builds() == bvh_builds);
  UT_CHECK(ed.tess_consistent());

  for (int round = 0; round < 2; round++) {
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    UT_CHECK(content_hash(fx.k) == h0);
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    UT_CHECK(content_hash(fx.k) == h1);
  }
  UT_CHECK(ed.tess_builds() == builds);
  UT_CHECK(ed.tess_consistent());

  /* a rollback inside a transaction */
  EXPECT_EDIT(ed, ed.begin("rolled back"), EditCode::Ok);
  std::vector<float2> zero(rows.size(), float2(0.0f, 0.0f));
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, ci, rows_of(rows), sp(zero)), EditCode::Ok);
  UT_CHECK(content_hash(fx.k) != h1);
  EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
  UT_CHECK(content_hash(fx.k) == h1);
  UT_CHECK(fx.j.undo_count() == 1);

  /* outside a transaction: its own undo step */
  EXPECT_EDIT(ed, ed.set_attr_bulk(Grp::Coedges, ci, rows_of(rows), sp(zero)), EditCode::Ok);
  UT_CHECK(fx.j.undo_count() == 2);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(fx.k) == h1);
}

} // namespace

int main()
{
  register_column_types();
  test_refusals<double>();
  test_refusals<float>();
  for (const ValidateMode m : {ValidateMode::Full, ValidateMode::Local, ValidateMode::None, ValidateMode::OnCommit}) {
    test_single<double>(m);
    test_single<geom::Lattice>(m);
    test_write_undo_redo<double>(m);
    test_write_undo_redo<float>(m);
  }
  return ut_test_end();
}
