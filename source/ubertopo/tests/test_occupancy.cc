/* The occupancy attribute (topo/occupancy.h, plan 2026-12-19-region-occupancy):
 *  - reading: region 0, no column, another type under the name, a dead region,
 *    dirty regions, a number that is no value;
 *  - writing, from outside an editor and through one (edit_occupancy.h): what
 *    is refused, and that a refusal changes nothing; undo steps;
 *  - a complex that nobody stated anything about keeps its hash; a stated one
 *    keeps its values through save, load and freeze;
 *  - state_occupancy: by winning hint, over the building generators. */

#include <vector>

#include "gen/buildings.h"
#include "support/edit_fixture.h"
#include "ubertopo/topo/edit/edit_occupancy.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/occupancy.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using geom::Lattice;
using ident::PersistentId;
using test::Fixture;
using O = Occupancy;
using Values = std::vector<std::pair<RegionRef, O>>;
using Hints = std::vector<std::pair<PersistentId, O>>;

namespace {

/* two boxes that share a wall: regions 1 and 2 */
template <geom::CoordType C> void two_boxes(Fixture<C> &f)
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.box({4, 0, 0}, {8, 4, 4});
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(f.k, br) && build_regions(f.k, rr) && f.k.regions.live_count() == 3);
}

template <geom::CoordType C> void test_read_write()
{
  Fixture<C> f;
  two_boxes(f);
  Complex<C> &k = f.k;
  const PersistentId h0 = content_hash(k);
  UT_CHECK(occupancy(k, RegionRef(0)) == O::Empty && occupancy(k, RegionRef(1)) == O::Unknown);
  UT_CHECK(occupancy(k, RegionRef(99)) == O::Unknown);
  /* refused: the outside, no such region, no such value, dirty regions */
  UT_CHECK(!set_occupancy(k, RegionRef(0), O::Solid) && !set_occupancy(k, RegionRef(99), O::Solid));
  UT_CHECK(!set_occupancy(k, RegionRef(1), O(3)));
  k.regions_dirty = true;
  UT_CHECK(!set_occupancy(k, RegionRef(1), O::Solid));
  k.regions_dirty = false;
  UT_CHECK(!occupancy_column(k) && content_hash(k) == h0);

  /* a rebuild doesn't add the column */
  RegionReport rr;
  UT_CHECK(build_regions(k, rr) && !occupancy_column(k) && content_hash(k) == h0);

  UT_CHECK(set_occupancy(k, RegionRef(1), O::Solid) && set_occupancy(k, RegionRef(2), O::Empty));
  UT_CHECK(occupancy(k, RegionRef(1)) == O::Solid && occupancy(k, RegionRef(2)) == O::Empty);
  UT_CHECK(content_hash(k) != h0);
  k.regions_dirty = true;
  UT_CHECK(occupancy(k, RegionRef(1)) == O::Unknown && occupancy(k, RegionRef(0)) == O::Empty);
  k.regions_dirty = false;

  /* what is stored for the outside, or is no value, doesn't show, and a
   * rebuild clears it */
  auto &c = *litestl::attr::find<RegionOccupancy>(k.regions.group());
  c.set(0, uint8_t(O::Solid));
  c.set(2, 200);
  UT_CHECK(occupancy(k, RegionRef(0)) == O::Empty && occupancy(k, RegionRef(2)) == O::Unknown);
  UT_CHECK(build_regions(k, rr));
  UT_CHECK((*occupancy_column(k))[0] == 0 && (*occupancy_column(k))[2] == 0);
  UT_CHECK(occupancy(k, RegionRef(1)) == O::Solid);

  /* frozen: read, not written */
  UT_CHECK(freeze(k) == FreezeResult::Ok);
  UT_CHECK(!set_occupancy(k, RegionRef(1), O::Empty));
}

/* a column of the name with another type is left alone */
void test_other_type()
{
  Fixture<double> f;
  two_boxes(f);
  auto *c = f.k.regions.group().ensure<litestl::attr::Column<float>>("medium.occupancy", 0.f);
  c->set(1, 1.f);
  const PersistentId h0 = content_hash(f.k);
  UT_CHECK(occupancy(f.k, RegionRef(1)) == O::Unknown && !set_occupancy(f.k, RegionRef(1), O::Solid));
  UT_CHECK(!state_occupancy(f.k, Hints{{test::pid(1), O::Solid}}));
  RegionReport rr;
  UT_CHECK(build_regions(f.k, rr));
  Editor<double> ed(f.k, &f.j);
  UT_CHECK(set_occupancy(ed, Values{{RegionRef(1), O::Solid}}) == EditCode::BadArgument);
  UT_CHECK(f.j.undo_count() == 0 && content_hash(f.k) == h0);
}

template <geom::CoordType C> void test_save()
{
  Fixture<C> f;
  two_boxes(f);
  set_occupancy(f.k, RegionRef(1), O::Solid);
  set_occupancy(f.k, RegionRef(2), O::Empty);
  auto same = [&](const Complex<C> &b) {
    for (uint32_t i = 1; i < 3; i++) {
      uint32_t found = 0;
      b.regions.for_each_live([&](uint32_t j) {
        if (b.regions.template get<".id">()[j] == f.k.regions.template get<".id">()[i]) {
          found++;
          UT_CHECK(occupancy(b, RegionRef(j)) == occupancy(f.k, RegionRef(i)));
        }
      });
      UT_CHECK(found == 1);
    }
  };
  auto copy = [](const Complex<C> &k, Complex<C> &b) {
    litestl::io::ByteWriter w;
    write(k, w);
    litestl::io::ByteReader r(w.data(), w.size());
    UT_CHECK(read(b, r) && content_hash(b) == content_hash(k));
  };
  Complex<C> b;
  copy(f.k, b);
  same(b);
  UT_CHECK(freeze(b) == FreezeResult::Ok);
  same(b);

  /* saved while dirty: unknown until the rebuild, which has what it needs */
  EditorOptions o;
  o.validate = ValidateMode::None;
  Editor<C> ed(f.k, &f.j, nullptr, o);
  const FaceRef wall = f.face_with({{4, 0, 0}, {4, 4, 0}, {4, 4, 4}, {4, 0, 4}});
  EXPECT_EDIT(ed, ed.flip_face(wall), EditCode::Ok);
  Complex<C> d;
  copy(f.k, d);
  UT_CHECK(d.regions_dirty && occupancy(d, RegionRef(1)) == O::Unknown);
  RegionReport rr;
  UT_CHECK(build_regions(d, rr));
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  same(d);
  UT_CHECK(occupancy(f.k, RegionRef(1)) == O::Solid && occupancy(f.k, RegionRef(2)) == O::Empty);
}

template <geom::CoordType C> void test_editor()
{
  Fixture<C> f;
  two_boxes(f);
  EditorOptions o;
  o.verify_redo = true;
  Editor<C> ed(f.k, &f.j, nullptr, o);
  const RegionRef r1(1), r2(2);
  const PersistentId h0 = content_hash(f.k);
  /* refused before the column is added, also after a good pair */
  EXPECT_EDIT(ed, set_occupancy(ed, Values{{r1, O::Solid}, {RegionRef(0), O::Solid}}), EditCode::BadArgument);
  EXPECT_EDIT(ed, set_occupancy(ed, Values{{r1, O::Solid}, {r2, O(3)}}), EditCode::BadArgument);
  EXPECT_EDIT(ed, set_occupancy(ed, Values{{r1, O::Solid}, {RegionRef(99), O::Solid}}), EditCode::DeadElement);
  EXPECT_EDIT(ed, set_occupancy(ed, Values{}), EditCode::Ok);
  EXPECT_EDIT(ed, ed.begin("t"), EditCode::Ok);
  EXPECT_EDIT(ed, set_occupancy(ed, Values{{r1, O::Solid}}), EditCode::OpenTransaction);
  EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
  UT_CHECK(f.j.undo_count() == 0 && !occupancy_column(f.k) && content_hash(f.k) == h0);

  /* the column, then the values: two steps; with the column one */
  EXPECT_EDIT(ed, set_occupancy(ed, Values{{r1, O::Solid}, {r2, O::Solid}, {r2, O::Empty}}), EditCode::Ok);
  UT_CHECK(f.j.undo_count() == 2 && occupancy(f.k, r1) == O::Solid && occupancy(f.k, r2) == O::Empty);
  const PersistentId h1 = content_hash(f.k);
  EXPECT_EDIT(ed, ed.begin("t"), EditCode::Ok);
  EXPECT_EDIT(ed, set_occupancy(ed, Values{{r1, O::Unknown}}), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
  UT_CHECK(f.j.undo_count() == 3 && occupancy(f.k, r1) == O::Unknown);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(f.k) == h1);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(content_hash(f.k) == h0 && !occupancy_column(f.k));
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(content_hash(f.k) == h1);

  /* dirty regions */
  EXPECT_EDIT(ed, ed.flip_face(f.face_with({{4, 0, 0}, {4, 4, 0}, {4, 4, 4}, {4, 0, 4}})), EditCode::Ok);
  EXPECT_EDIT(ed, set_occupancy(ed, Values{{r1, O::Solid}}), EditCode::RegionsDirty);
}

/* ---- generators ---- */

template <geom::CoordType C> struct Built {
  test::gen::Model<C> m{test::pid(7)};
  Complex<C> k;

  void build()
  {
    BuildReport br;
    RegionReport rr;
    UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
  }
  Hints hints() const
  {
    Hints h;
    for (const PersistentId &l : m.truth.labels) {
      h.push_back({l, m.truth.solid.count(l) ? O::Solid : O::Empty});
    }
    return h;
  }
  /* every side's region has the value of the side's label */
  void check(uint32_t solid, uint32_t empty)
  {
    const PersistentId h0 = content_hash(k);
    uint32_t unmatched = 99;
    UT_CHECK(state_occupancy(k, hints(), &unmatched) && unmatched == 0);
    k.faces.for_each_live([&](uint32_t f) {
      for (uint32_t s = 0; s < 2; s++) {
        const PersistentId l = k.side_hint(FaceRef(f), s);
        UT_CHECK(occupancy(k, k.region(FaceRef(f), s)) == (m.truth.solid.count(l) ? O::Solid : O::Empty));
      }
    });
    uint32_t n[3] = {};
    for (uint32_t r = 1; r < k.regions.capacity(); r++) {
      n[int(occupancy(k, RegionRef(r)))]++;
    }
    UT_CHECK(n[0] == 0 && n[1] == solid && n[2] == empty);
    UT_CHECK(content_hash(k) != h0);
  }
};

template <geom::CoordType C> void test_generators()
{
  {
    Built<C> b;
    test::gen::GridOpts o;
    o.thick = true;
    room_grid(b.m, {0, 0, 0}, o);
    b.build();
    b.check(1, 4);
  }
  {
    Built<C> b;
    test::gen::GridOpts o;
    o.windows = 2;
    o.glazing = false; /* two rooms are open: part of the outside */
    room_grid(b.m, {0, 0, 0}, o);
    b.build();
    b.check(0, 2);
  }
  {
    Built<C> b;
    nested_solids(b.m, {0, 0, 0});
    sealed_cavity(b.m, {2000, 0, 0});
    pillar_room(b.m, {4000, 0, 0});
    b.build();
    b.check(3, 4);
  }
}

template <geom::CoordType C> void test_state_cases()
{
  Built<C> b;
  sealed_cavity(b.m, {0, 0, 0});
  b.build();
  const PersistentId solid = *b.m.truth.solid.begin(), none = test::pid(1234), h0 = content_hash(b.k);
  /* refused, with nothing written */
  UT_CHECK(!state_occupancy(b.k, Hints{{solid, O::Solid}, {ident::unbounded_region_id(), O::Empty}}));
  UT_CHECK(!state_occupancy(b.k, Hints{{solid, O::Solid}, {ident::kNoId, O::Empty}}));
  UT_CHECK(!state_occupancy(b.k, Hints{{solid, O(3)}}));
  b.k.regions_dirty = true;
  UT_CHECK(!state_occupancy(b.k, Hints{{solid, O::Solid}}));
  b.k.regions_dirty = false;
  UT_CHECK(state_occupancy(b.k, Hints{}) && content_hash(b.k) == h0 && !occupancy_column(b.k));
  /* a hint that no region has, the later of two values, the rest unstated */
  uint32_t unmatched = 0;
  UT_CHECK(state_occupancy(b.k, Hints{{none, O::Solid}, {solid, O::Empty}, {solid, O::Solid}}, &unmatched));
  UT_CHECK(unmatched == 1);
  uint32_t n[3] = {};
  for (uint32_t r = 1; r < b.k.regions.capacity(); r++) {
    n[int(occupancy(b.k, RegionRef(r)))]++;
  }
  UT_CHECK(n[0] == 1 && n[1] == 1 && n[2] == 0);

  /* by most sides, not by any: a box with one side hinted otherwise; and two
   * boxes with one hint both get its value */
  test::gen::Model<C> m(test::pid(8));
  const PersistentId out = m.outside(), a = m.label("a"), c = m.label("c");
  m.face({{{0, 0, 0}, {0, 10, 0}, {10, 10, 0}, {10, 0, 0}}}, out, c);
  m.box({0, 0, 0}, {10, 10, 10}, a, out); /* (its bottom is there already) */
  m.box({20, 0, 0}, {30, 10, 10}, a, out);
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(m.b.build(k, br));
  (void)build_regions(k, rr); /* (reports the conflict) */
  UT_CHECK(!k.regions_dirty && k.regions.live_count() == 3);
  UT_CHECK(state_occupancy(k, Hints{{a, O::Solid}, {c, O::Empty}}, &unmatched) && unmatched == 1);
  UT_CHECK(occupancy(k, RegionRef(1)) == O::Solid && occupancy(k, RegionRef(2)) == O::Solid);
}

template <geom::CoordType C> void all()
{
  test_read_write<C>();
  test_save<C>();
  test_editor<C>();
  test_generators<C>();
  test_state_cases<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  const size_t baseline = litestl::alloc::getMemorySize();
  all<double>();
  all<float>();
  all<Lattice>();
  test_other_type();
  UT_CHECK(litestl::alloc::getMemorySize() == baseline);
  return ut_test_end();
}
