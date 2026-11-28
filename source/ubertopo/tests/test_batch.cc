/* Batches and near-first blocking (plan 2026-11-24-bvh W9, §4.5, §4.11).
 *  - batch_order: a permutation, in Morton order, ties by index; points
 *    outside the tree's box and an empty tree.
 *  - Batches of locate, any_blocking, first_blocking and spans on a random
 *    city equal the single queries, field by field, with and without starts,
 *    on the default band count and on one band.
 *  - Near-first: a face without T(f) behind a blocking face doesn't make the
 *    answer Incomplete; in front of it, it does. A tie group longer than what
 *    near-first collects is done again in full, with the same result.
 *  - Order-independent statuses (plan 2026-11-26-bvh-stage-b W10a): a
 *    blocking sheet and a face without T(f) on one segment, either first along
 *    it and either first among the face rows (so in either block order). */

#include <algorithm>
#include <cmath>
#include <vector>

#include "gen/buildings.h"
#include "litestl/util/task.h"
#include "support/locate_oracle.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/face_query.h"
#include "ubertopo/topo/regions.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::grid_of;
using test::I3;

namespace {

FaceAction some_block(FaceRef f, int side)
{
  return (f.i + uint32_t(side)) % 3 == 0 ? FaceAction::Block : FaceAction::Pass;
}
FaceAction pass_all(FaceRef, int)
{
  return FaceAction::Pass;
}

bool same_hit(const Hit &a, const Hit &b)
{
  return a.face == b.face && a.side == b.side && a.tri == b.tri && a.t == b.t && a.before == b.before && a.after == b.after;
}
bool same(const SegmentResult &a, const SegmentResult &b)
{
  return a.status == b.status && a.start == b.start && a.index == b.index;
}

template <geom::CoordType C> struct Batch {
  std::vector<geom::Point<C>> p, q;
  std::vector<RegionRef> start;
};

/* every batch against the single queries */
template <geom::CoordType C> int check_batches(const FaceQuery<C> &fq, const Batch<C> &in, bool with_start)
{
  using P = geom::Point<C>;
  const size_t n = in.p.size();
  const std::span<const P> p(in.p.data(), n), q(in.q.data(), n);
  const std::span<const RegionRef> st = with_start ? std::span<const RegionRef>(in.start.data(), n) : std::span<const RegionRef>();
  int bad = 0;
  std::vector<Located> loc(n);
  fq.locate(p, std::span<Located>(loc.data(), n));
  std::vector<SegmentStatus> any(n);
  fq.any_blocking(p, q, some_block, std::span<SegmentStatus>(any.data(), n));
  std::vector<FirstBlocking> fb(n);
  fq.first_blocking(p, q, st, some_block, std::span<FirstBlocking>(fb.data(), n));
  std::vector<SegmentResult> sr(n);
  std::vector<litestl::util::Vector<Span, 8>> sp(n);
  fq.spans(p, q, st, some_block, std::span<SegmentResult>(sr.data(), n), std::span<litestl::util::Vector<Span, 8>>(sp.data(), n));
  for (size_t i = 0; i < n; i++) {
    const RegionRef s = with_start ? in.start[i] : RegionRef();
    const Located l = fq.locate(in.p[i]);
    bool ok = l.status == loc[i].status && l.region == loc[i].region && l.region_id == loc[i].region_id &&
              l.touching.size() == loc[i].touching.size();
    for (int j = 0; ok && j < int(l.touching.size()); j++) {
      ok = l.touching[j] == loc[i].touching[j];
    }
    ok = ok && fq.any_blocking(in.p[i], in.q[i], some_block) == any[i];
    const FirstBlocking f = fq.first_blocking(in.p[i], in.q[i], s, some_block);
    ok = ok && same(f.result, fb[i].result) && same_hit(f.hit, fb[i].hit) && f.regions.size() == fb[i].regions.size();
    for (int j = 0; ok && j < int(f.regions.size()); j++) {
      ok = f.regions[j] == fb[i].regions[j];
    }
    litestl::util::Vector<Span, 8> one;
    ok = ok && same(fq.spans(in.p[i], in.q[i], s, some_block, one), sr[i]) && one.size() == sp[i].size();
    for (int j = 0; ok && j < int(one.size()); j++) {
      const Span &a = one[j], &b = sp[i][j];
      ok = a.region == b.region && a.region_id == b.region_id && a.t0 == b.t0 && a.t1 == b.t1 && a.entry == b.entry &&
           a.entry_side == b.entry_side;
    }
    bad += !ok;
  }
  return bad;
}

template <geom::CoordType C> void test_batches()
{
  using P = geom::Point<C>;
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("batch")));
  test::gen::random_city(m, 29, 16);
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  const FaceQuery<C> fq(k, bvh);
  const I3 lo = grid_of<C>(bvh.lo()), hi = grid_of<C>(bvh.hi());
  SplitMix64 r(91);
  const auto any_point = [&] {
    I3 g;
    for (size_t j = 0; j < 3; j++) {
      g[j] = r.range(lo[j] - 20, hi[j] + 20); /* some outside the tree's box */
    }
    return test::pt<C>(g);
  };
  Batch<C> in;
  for (int i = 0; i < 2000; i++) {
    in.p.push_back(any_point());
    in.q.push_back(any_point());
  }
  /* starts: right for most, wrong for some */
  int blocked = 0, wrong = 0;
  for (size_t i = 0; i < in.p.size(); i++) {
    litestl::util::Vector<Hit, 16> hs;
    const SegmentResult sr = fq.ordered_hits(in.p[i], in.q[i], RegionRef(), hs);
    RegionRef s = sr.status == SegmentStatus::Ok ? sr.start : RegionRef();
    if (s && i % 7 == 0) {
      s = RegionRef(s.i == 0 ? 1 : 0);
      wrong++;
    }
    in.start.push_back(s);
    blocked += fq.any_blocking(in.p[i], in.q[i], some_block) == SegmentStatus::Blocked;
  }
  /* the order */
  litestl::util::Vector<uint32_t> order;
  fq.batch_order(std::span<const P>(in.p.data(), in.p.size()), order);
  std::vector<uint32_t> sorted(order.begin(), order.end());
  std::sort(sorted.begin(), sorted.end());
  bool perm = sorted.size() == in.p.size();
  for (size_t i = 0; perm && i < sorted.size(); i++) {
    perm = sorted[i] == uint32_t(i);
  }
  UT_CHECK(perm);
  /* neighbours in the order are closer than neighbours in the input */
  const auto dist = [&](uint32_t a, uint32_t b) {
    double d = 0;
    for (int j = 0; j < 3; j++) {
      d += std::abs(geom::CoordTraits<C>::to_double(in.p[a][j]) - geom::CoordTraits<C>::to_double(in.p[b][j]));
    }
    return d;
  };
  double d_in = 0, d_order = 0;
  for (uint32_t i = 0; i + 1 < uint32_t(in.p.size()); i++) {
    d_in += dist(i, i + 1);
    d_order += dist(order[int(i)], order[int(i) + 1]);
  }
  UT_CHECK(d_order < d_in / 4);
  /* the same point twice: ties by index */
  {
    const P same[3] = {in.p[5], in.p[5], in.p[5]};
    fq.batch_order(std::span<const P>(same, 3), order);
    UT_CHECK(order.size() == 3 && order[0] == 0 && order[1] == 1 && order[2] == 2);
  }
  /* batches against single queries */
  const int bad = check_batches(fq, in, false) + check_batches(fq, in, true);
  int bad1;
  {
    litestl::task::ScopedBandCount one(1);
    bad1 = check_batches(fq, in, true);
  }
  printf("  batches: %zu segments, %d blocked, %d wrong starts; %d differ, %d on one band\n", in.p.size(), blocked, wrong,
         bad, bad1);
  UT_CHECK(bad == 0 && bad1 == 0 && blocked > 100 && wrong > 100);
  /* an empty batch, and an empty tree */
  fq.locate(std::span<const P>(), std::span<Located>());
  Complex<C> empty;
  UT_CHECK(build_regions(empty, rr));
  FaceBvh<C> eb;
  eb.build(empty);
  const FaceQuery<C> eq(empty, eb);
  fq.batch_order(std::span<const P>(in.p.data(), 2), order);
  eq.batch_order(std::span<const P>(in.p.data(), 2), order);
  UT_CHECK(order.size() == 2 && order[0] == 0 && order[1] == 1);
  Located l2[2];
  eq.locate(std::span<const P>(in.p.data(), 2), std::span<Located>(l2, 2));
  UT_CHECK(l2[0].status == LocateStatus::InRegion && l2[0].region.i == 0 && l2[1].region.i == 0);
}

/* a face without T(f) behind or in front of a blocking one */
template <geom::CoordType C> void test_near_first()
{
  using P = geom::Point<C>;
  test::GridBuilder<C> g;
  g.face({{{59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}, {0, 100, 0}}}); /* a star: no T(f) */
  g.face({{{-150, -150, 5}, {150, -150, 5}, {150, 150, 5}, {-150, 150, 5}}});     /* a sheet above it */
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  const FaceQuery<C> fq(k, bvh);
  const uint32_t sheet = test::face_where<C>(k, +[](const I3 &v) { return v[2] == 5; });
  UT_CHECK(sheet != NONE);
  const auto block_sheet = [&](FaceRef f, int) { return f.i == sheet ? FaceAction::Block : FaceAction::Pass; };
  const P down_a = test::pt<C>({0, 0, 10}), down_b = test::pt<C>({0, 0, -10});
  /* down: the sheet first, so the star behind it doesn't matter */
  const FirstBlocking fb = fq.first_blocking(down_a, down_b, RegionRef(), block_sheet);
  UT_CHECK(fb.result.status == SegmentStatus::Blocked && fb.result.index == 0 && fb.hit.face.i == sheet &&
           fb.regions.size() == 1 && fb.regions[0].i == 0);
  litestl::util::Vector<Span, 8> sp;
  UT_CHECK(fq.spans(down_a, down_b, RegionRef(), block_sheet, sp).status == SegmentStatus::Blocked && sp.size() == 1 &&
           sp[0].t1 == fb.hit.t);
  UT_CHECK(fq.spans(down_a, down_b, RegionRef(), pass_all, sp).status == SegmentStatus::Incomplete && sp.size() == 0);
  litestl::util::Vector<Hit, 16> hs;
  UT_CHECK(fq.ordered_hits(down_a, down_b, RegionRef(), hs).status == SegmentStatus::Incomplete);
  /* up: the star first */
  UT_CHECK(fq.first_blocking(down_b, down_a, RegionRef(), block_sheet).result.status == SegmentStatus::Incomplete);
  /* up from between them: nothing unknown before the sheet */
  UT_CHECK(fq.first_blocking(test::pt<C>({0, 0, 2}), down_a, RegionRef(), block_sheet).result.status == SegmentStatus::Blocked);
  /* the star's box only: still Incomplete beyond it, as before */
  UT_CHECK(fq.first_blocking(test::pt<C>({140, 140, 10}), test::pt<C>({140, 140, -10}), RegionRef(), block_sheet).result.status ==
           SegmentStatus::Blocked);
}

/* a sheet and a star (no T(f)) in the planes x = a and x = b, the star's face
 * row first or second */
template <geom::CoordType C> void test_status_order()
{
  using P = geom::Point<C>;
  int checked = 0;
  for (const bool star_near : {true, false}) {
    for (const bool star_row_first : {true, false}) {
      const int64_t xs = star_near ? 0 : 100, xw = star_near ? 100 : 0;
      test::GridBuilder<C> g;
      const auto star = [&] {
        g.face({{{xs, 59, -81}, {xs, -95, 31}, {xs, 95, 31}, {xs, -59, -81}, {xs, 0, 100}}});
      };
      const auto sheet = [&] { g.face({{{xw, -150, -150}, {xw, 150, -150}, {xw, 150, 150}, {xw, -150, 150}}}); };
      if (star_row_first) {
        star();
        sheet();
      }
      else {
        sheet();
        star();
      }
      Complex<C> k;
      BuildReport br;
      RegionReport rr;
      UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
      FaceBvh<C> bvh;
      bvh.build(k);
      UT_CHECK(bvh.bad_faces() == 1);
      const FaceQuery<C> fq(k, bvh);
      const uint32_t wall = test::face_where<C>(k, +[](const I3 &v) { return v[1] == 150 || v[1] == -150; });
      UT_CHECK(wall != NONE);
      const auto block_wall = [&](FaceRef f, int) { return f.i == wall ? FaceAction::Block : FaceAction::Pass; };
      const P a = test::pt<C>({-50, 0, 0}), b = test::pt<C>({150, 0, 0});
      /* unordered: a blocker anywhere is Blocked; without one, Incomplete */
      UT_CHECK(fq.any_blocking(a, b, block_wall) == SegmentStatus::Blocked);
      UT_CHECK(fq.any_blocking(b, a, block_wall) == SegmentStatus::Blocked);
      UT_CHECK(fq.any_blocking(a, b, pass_all) == SegmentStatus::Incomplete);
      int seen = 0;
      UT_CHECK(fq.crossings(a, b, [&](const Crossing<C> &) { seen++; }) == QueryStatus::Incomplete && seen == 1);
      /* ordered: the nearer one decides */
      const FirstBlocking fb = fq.first_blocking(a, b, RegionRef(), block_wall);
      UT_CHECK(fb.result.status == (star_near ? SegmentStatus::Incomplete : SegmentStatus::Blocked));
      litestl::util::Vector<Hit, 16> hs;
      UT_CHECK(fq.ordered_hits(a, b, RegionRef(), hs).status == SegmentStatus::Incomplete);
      checked++;
    }
  }
  UT_CHECK(checked == 4);
}

/* 128 sheets 2^-46 apart: their crossings form one tie group, longer than what
 * near-first collects after the first block */
void test_long_group()
{
  using P = geom::Point<double>;
  Builder<double> b;
  const ident::PersistentId root = ident::derive(ident::tag::TestOnly, std::string_view("long group"));
  constexpr int kSheets = 128;
  for (int s = 0; s < kSheets; s++) {
    const double z = 1 + s * 0x1.0p-46;
    uint32_t v[4];
    const double c[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 4; i++) {
      v[i] = b.vertex(ident::derive_generator(root, "v", s, i), P(c[i][0], c[i][1], z));
    }
    const uint32_t sizes[1] = {4};
    b.face(ident::derive_generator(root, "f", s), std::span<const uint32_t>(v, 4), std::span<const uint32_t>(sizes, 1), {}, {}, 0);
  }
  Complex<double> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(b.build(k, br) && build_regions(k, rr));
  FaceBvh<double> bvh;
  bvh.build(k);
  const FaceQuery<double> fq(k, bvh);
  const P p(0.1, 0.2, 0), q(0.1, 0.2, 2);
  litestl::util::Vector<Hit, 16> all;
  UT_CHECK(fq.ordered_hits(p, q, RegionRef(), all).status == SegmentStatus::Ok && all.size() == kSheets);
  /* one group: every gap below the threshold, and longer than near-first keeps */
  bool one = true;
  for (int i = 1; i < int(all.size()); i++) {
    one = one && all[i].t - all[i - 1].t <= hit_group_rel * all[i].t;
  }
  UT_CHECK(one && all[int(all.size()) - 1].t - all[0].t > 8 * hit_group_rel * all[0].t);
  int bad = 0;
  for (int blk = 0; blk < kSheets; blk += 5) {
    const FaceRef target = all[blk].face;
    const FirstBlocking fb = fq.first_blocking(p, q, RegionRef(), [&](FaceRef f, int) {
      return f == target ? FaceAction::Block : FaceAction::Pass;
    });
    bad += !(fb.result.status == SegmentStatus::Blocked && fb.result.index == uint32_t(blk) && same_hit(fb.hit, all[blk]) &&
             fb.regions.size() == size_t(blk) + 1);
  }
  UT_CHECK(bad == 0);
}

} // namespace

/* ---- hit_less totally orders distinct crossings (W10a) ----
 * Two hits of one face side at one rounded t, on two triangles, need two
 * triangles of a face crossed within a rounding of each other: too
 * degenerate to build into a model, so the order is tested directly. */
void test_hit_order()
{
  using query_detail::hit_less;
  std::vector<Hit> hs;
  for (int t = 0; t < 2; t++) {
    for (uint64_t id = 1; id <= 2; id++) {
      for (uint8_t side = 0; side < 2; side++) {
        for (uint32_t tri = 0; tri < 3; tri++) {
          Hit h;
          h.t = 0.25 + 0.5 * t;
          h.face_id = test::pid(id);
          h.side = side;
          h.tri = tri;
          hs.push_back(h);
        }
      }
    }
  }
  int bad = 0;
  for (size_t i = 0; i < hs.size(); i++) {
    bad += hit_less(hs[i], hs[i]);
    for (size_t j = 0; j < hs.size(); j++) {
      if (i != j) {
        bad += hit_less(hs[i], hs[j]) == hit_less(hs[j], hs[i]); /* exactly one */
      }
    }
  }
  /* and sorting any order gives one result */
  std::vector<Hit> a = hs, b(hs.rbegin(), hs.rend());
  SplitMix64 r(9);
  for (size_t i = b.size(); i > 1; i--) {
    std::swap(b[i - 1], b[size_t(r.below(i))]);
  }
  std::sort(a.begin(), a.end(), hit_less);
  std::sort(b.begin(), b.end(), hit_less);
  for (size_t i = 0; i < a.size(); i++) {
    bad += a[i].tri != b[i].tri || a[i].side != b[i].side || a[i].face_id != b[i].face_id || a[i].t != b[i].t;
  }
  UT_CHECK(bad == 0);
}

int main()
{
  topo::register_column_types();
  test_hit_order();
  test_batches<double>();
  test_batches<float>();
  test_batches<geom::Lattice>();
  test_near_first<double>();
  test_near_first<geom::Lattice>();
  test_status_order<double>();
  test_status_order<geom::Lattice>();
  test_long_group();
  return ut_test_end();
}
