/* Booleans state whether the regions of their result are solid or empty (plan
 * 2026-12-19-region-occupancy, "Booleans"): solids, air leaves, gaps, a house
 * whose room is stated Empty with and without occupancy_rules, thin walls, the
 * order of an intersection, repaired results, and a column of the name that is
 * another. */

#include <cmath>
#include <vector>

#include "ut_test.h"

#include "support/csg_world.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/occupancy.h"

using namespace ubertopo;
using csg::CsgCode;
using csg::CsgLeaf;
using csg::LabelKind;
using csg::LabelRule;
using csg::Op;
using ident::PersistentId;
using test::I3;
using test::LComplex;
using test::Out;
using test::World;
using topo::FaceRef;
using topo::RegionRef;
using O = topo::Occupancy;

namespace {

struct Tally {
  int unknown = 0, solid = 0, empty = 0;
  bool operator==(const Tally &) const = default;
};

Tally tally(const LComplex &k)
{
  Tally t;
  k.regions.for_each_live([&](uint32_t r) {
    if (r != 0) {
      const O v = topo::occupancy(k, RegionRef(r));
      (v == O::Solid ? t.solid : v == O::Empty ? t.empty : t.unknown)++;
    }
  });
  return t;
}

void expect(const char *what, const LComplex &k, const Tally &want)
{
  const Tally t = tally(k);
  UT_CHECK(t == want);
  if (!(t == want)) {
    printf("  %s: %d unknown, %d solid, %d empty\n", what, t.unknown, t.solid, t.empty);
  }
}

/* a block with a room in it, both stated */
struct House {
  World w;
  PersistentId operand;
  CsgLeaf leaf;
  PersistentId room, wall; /* region IDs */

  explicit House(bool rules)
  {
    test::GridBuilder<test::L> g;
    g.box({0, 0, 0}, {100, 100, 100});
    g.box({10, 10, 10}, {90, 90, 90});
    LComplex k = test::build(g);
    for (uint32_t r = 1; r < 3; r++) {
      bool outer = false;
      k.faces.for_each_live([&](uint32_t f) {
        for (uint32_t s = 0; s < 2; s++) {
          outer = outer || (k.region(FaceRef(f), s).i == r && k.region(FaceRef(f), 1 - s).i == 0);
        }
      });
      UT_CHECK(topo::set_occupancy(k, RegionRef(r), outer ? O::Solid : O::Empty));
      (outer ? wall : room) = k.regions.get<".id">()[r];
    }
    operand = w.store.add(std::move(k));
    leaf = w.leaf(operand);
    if (rules) {
      leaf.rules = csg::occupancy_rules(*w.store.find(operand));
      UT_CHECK(leaf.rules.size() == 1 && leaf.rules[0].region == room && leaf.rules[0].kind == LabelKind::Air);
    }
  }
};

/* nobody stated anything about the operands */
void test_unstated()
{
  { /* a wall with a door */
    World w;
    w.op(1, 0, Op::Difference);
    w.put(2, 1, w.leaf(w.box({0, 0, 0}, {100, 10, 50})));
    w.put(3, 1, w.leaf(w.box({40, -5, -5}, {60, 15, 30})));
    UT_CHECK(csg::occupancy_rules(*w.store.find(w.t.leaf(test::id(2))->operand)).size() == 0);
    expect("wall with a door", w.run().k, {0, 1, 0});
  }
  { /* six slabs round a gap that no leaf has a region for */
    World w;
    uint64_t n = 2;
    w.op(1, 0, Op::Union);
    auto slab = [&](const I3 &a, const I3 &b) {
      w.put(n++, 1, w.leaf(w.box(a, b), {0, 0, 0}, test::id(900)));
    };
    slab({0, 0, 0}, {50, 50, 5});
    slab({0, 0, 45}, {50, 50, 50});
    slab({0, 0, 0}, {5, 50, 50});
    slab({45, 0, 0}, {50, 50, 50});
    slab({0, 0, 0}, {50, 5, 50});
    slab({0, 45, 0}, {50, 50, 50});
    expect("enclosed gap", w.run().k, {0, 1, 1});
  }
  { /* two thin-walled rooms as an air leaf */
    World w;
    test::GridBuilder<test::L> g;
    g.box({0, 0, 0}, {100, 100, 100});
    g.box({100, 0, 0}, {200, 100, 100});
    CsgLeaf l;
    l.operand = w.add(g);
    l.kind = LabelKind::Air;
    l.thin = true;
    w.op(1, 0, Op::Union);
    w.put(2, 1, l);
    expect("thin air leaf", w.run().k, {0, 0, 2});
  }
}

void test_house()
{
  const Tally kept{0, 1, 1}, doubt{1, 1, 0};
  for (const bool rules : {false, true}) {
    for (int cut = 0; cut < 3; cut++) {
      House h(rules);
      h.w.op(1, 0, Op::Difference);
      h.w.put(2, 1, h.leaf);
      /* a notch in an edge; a hole from outside into the room; far away */
      h.w.put(3, 1,
              cut == 0   ? h.w.leaf(h.w.box({-15, -15, -5}, {5, 5, 35}))
              : cut == 1 ? h.w.leaf(h.w.box({-15, 40, 12}, {15, 60, 32}))
                         : h.w.leaf(h.w.box({300, 0, 0}, {320, 20, 40})));
      const Out o = h.w.run();
      /* with the rules the door lets the room out */
      expect(rules ? "house with rules" : "house without", o.k,
             !rules ? doubt : cut == 1 ? Tally{0, 1, 0} : kept);
    }
  }
  { /* a rule that only names the room doesn't say it is solid */
    House h(false);
    LabelRule x;
    x.region = h.room;
    x.name = test::id(500);
    h.leaf.rules.append(x);
    h.w.op(1, 0, Op::Union);
    h.w.put(2, 1, h.leaf);
    expect("named room", h.w.run().k, doubt);
  }
  for (const bool room_first : {false, true}) { /* two regions with one label, one of them stated Empty */
    House h(false);
    const PersistentId label = test::id(501);
    h.leaf.rules.append({room_first ? h.room : h.wall, LabelKind::Solid, label});
    h.leaf.rules.append({room_first ? h.wall : h.room, LabelKind::Solid, label});
    h.w.op(1, 0, Op::Union);
    h.w.put(2, 1, h.leaf);
    const Tally t = tally(h.w.run().k);
    UT_CHECK(t.solid == 0 && t.empty == 0 && t.unknown > 0);
  }
}

/* one-face walls: the rooms need thin as well as the rules */
void test_thin()
{
  for (const bool thin : {false, true}) {
    for (const bool rules : {false, true}) {
      World w;
      test::GridBuilder<test::L> g;
      g.box({0, 0, 0}, {100, 100, 100});
      g.box({100, 0, 0}, {200, 100, 100});
      LComplex k = test::build(g);
      UT_CHECK(topo::set_occupancy(k, RegionRef(1), O::Empty) && topo::set_occupancy(k, RegionRef(2), O::Empty));
      const PersistentId operand = w.store.add(std::move(k));
      CsgLeaf l = w.leaf(operand);
      l.thin = thin;
      if (rules) {
        l.rules = csg::occupancy_rules(*w.store.find(operand));
      }
      w.op(1, 0, Op::Union);
      w.put(2, 1, l);
      const Out o = w.run();
      expect("thin rooms", o.k, !rules ? Tally{2, 0, 0} : thin ? Tally{0, 0, 2} : Tally{});
      UT_CHECK((o.k.faces.live_count() == 0) == (rules && !thin));
    }
  }
}

/* a block in the Empty room. Without rules the first child's label wins an
 * intersection, so the order matters: the plan's stated limit */
void test_order()
{
  for (const bool house_first : {false, true}) {
    for (const bool rules : {false, true}) {
      for (const Op op : {Op::Intersection, Op::Union}) {
        House h(rules);
        const CsgLeaf block = h.w.leaf(h.w.box({30, 30, 30}, {60, 60, 60}));
        h.w.op(1, 0, op);
        h.w.put(2, 1, house_first ? h.leaf : block);
        h.w.put(3, 1, house_first ? block : h.leaf);
        const Out o = h.w.run();
        if (op == Op::Intersection) {
          expect("intersection", o.k, rules ? Tally{} : house_first ? Tally{1, 0, 0} : Tally{0, 1, 0});
        }
        else if (rules) {
          expect("union", o.k, {0, 2, 1});
        }
        else {
          UT_CHECK(tally(o.k).empty == 0 && tally(o.k).unknown == 1);
        }
      }
    }
  }
}

/* a column of the name with another type, alone and against a right one */
void test_clash()
{
  for (const bool two : {false, true}) {
    World w;
    w.op(1, 0, Op::Union);
    if (two) {
      LComplex k = test::box_complex({50, 0, 0}, {60, 10, 10});
      UT_CHECK(topo::set_occupancy(k, RegionRef(1), O::Solid));
      w.put(2, 1, w.leaf(w.store.add(std::move(k))));
    }
    LComplex k = test::box_complex({0, 0, 0}, {10, 10, 10});
    UT_CHECK(k.regions.group().ensure<litestl::attr::Column<float>>("medium.occupancy", 0.f) != nullptr);
    w.put(3, 1, w.leaf(w.store.add(std::move(k))));
    LComplex out;
    csg::BoolReport rep;
    UT_CHECK(csg::evaluate(w.t, w.store, {}, out, rep) == CsgCode::BadOperand);
    UT_CHECK(rep.node == test::id(3));
  }
}

/* piles of tetrahedra, turned, so that rounding has to be repaired: each
 * region's value is that of its label */
LComplex tetrahedron(litestl::test::SplitMix64 &r, int64_t range)
{
  I3 p[4];
  int64_t volume = 0;
  while (volume == 0) {
    for (I3 &x : p) {
      for (int64_t &c : x) {
        c = int64_t(r.below(uint64_t(range)));
      }
    }
    int64_t d[3][3];
    for (size_t a = 0; a < 3; a++) {
      for (size_t b = 0; b < 3; b++) {
        d[a][b] = p[a + 1][b] - p[0][b];
      }
    }
    volume = d[0][0] * (d[1][1] * d[2][2] - d[1][2] * d[2][1]) - d[0][1] * (d[1][0] * d[2][2] - d[1][2] * d[2][0]) +
             d[0][2] * (d[1][0] * d[2][1] - d[1][1] * d[2][0]);
  }
  if (volume < 0) {
    std::swap(p[1], p[2]);
  }
  test::GridBuilder<test::L> g;
  g.face({{p[0], p[2], p[1]}});
  g.face({{p[0], p[1], p[3]}});
  g.face({{p[0], p[3], p[2]}});
  g.face({{p[1], p[2], p[3]}});
  return test::build(g);
}

void test_repaired()
{
  litestl::test::SplitMix64 r(5);
  int repaired = 0, seen[3] = {};
  for (int s = 0; s < 40; s++) {
    World w;
    w.op(1, 0, Op::Union);
    for (uint64_t i = 0; i < 8; i++) {
      LComplex k = tetrahedron(r, 40);
      UT_CHECK(topo::set_occupancy(k, RegionRef(1), O(r.below(3))));
      w.put(10 + i, 1, w.leaf(w.store.add(std::move(k))));
    }
    csg::BoolOptions opt;
    const double a = 0.3 + 0.1 * s;
    opt.placement.r[0][0] = opt.placement.r[1][1] = std::cos(a);
    opt.placement.r[0][1] = -std::sin(a);
    opt.placement.r[1][0] = std::sin(a);
    LComplex k;
    csg::BoolReport rep;
    if (csg::evaluate(w.t, w.store, opt, k, rep) != CsgCode::Ok) {
      continue;
    }
    repaired += rep.output.repair.rounds > 0;
    for (uint32_t q = 1; q < k.regions.capacity(); q++) {
      const uint32_t label = rep.output.regions[int(q)].solid;
      O want = O::Empty;
      if (label != csg::kVoid) {
        const csg::LabelSource src = rep.label_source[int(label)];
        const LComplex &operand = *w.store.find(w.t.leaf(rep.leaf_ids[int(src.leaf)])->operand);
        want = topo::occupancy(operand, RegionRef(src.region)) == O::Empty ? O::Unknown : O::Solid;
      }
      UT_CHECK(topo::occupancy(k, RegionRef(q)) == want);
      seen[int(want)]++;
    }
  }
  printf("%d repaired results; %d unknown, %d solid, %d empty regions\n", repaired, seen[0], seen[1], seen[2]);
  UT_CHECK(repaired > 10 && seen[0] > 10 && seen[1] > 10);
}

} // namespace

int main()
{
  test_unstated();
  test_house();
  test_thin();
  test_order();
  test_clash();
  test_repaired();
  return ut_test_end();
}
