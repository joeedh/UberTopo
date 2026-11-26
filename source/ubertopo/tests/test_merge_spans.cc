/* merge_spans (plan 2026-11-24-bvh W8, §4.8, §4.9).
 *  - Cases by hand: one list, ranks, ties, nesting, touching and nearly
 *    touching boundaries, gaps, zero-length spans, unordered lists.
 *  - Random lists against brute force: every stretch between boundaries won
 *    by the right span, nothing more, maximal stretches, entries.
 *  - Complexes: a host's spans and a body's spans, merged with the body
 *    ranked over its region 0 and the host, equal the spans of one complex
 *    holding both, region by region, t by t and entry face by entry face. */

#include <algorithm>
#include <vector>

#include "gen/buildings.h"
#include "support/splitmix64.h"
#include "support/topo_fixtures.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/query/face_query.h"
#include "ubertopo/topo/query/merge_spans.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::I3;

namespace {

using Merged = litestl::util::Vector<MergedSpan, 8>;
constexpr uint32_t kNo = MergedSpan::kNoList;

Span sp(uint32_t region, double t0, double t1, uint32_t entry = NONE, int side = -1)
{
  Span s;
  s.region = RegionRef(region);
  s.region_id = test::pid(1000 + region);
  s.t0 = t0;
  s.t1 = t1;
  s.entry = FaceRef(entry);
  s.entry_side = int8_t(side);
  return s;
}

MergeResult merge(const std::vector<std::vector<Span>> &lists, const std::vector<std::vector<int>> &ranks, Merged &out)
{
  std::vector<std::span<const Span>> views;
  for (const auto &l : lists) {
    views.emplace_back(l.data(), l.size());
  }
  return merge_spans(std::span<const std::span<const Span>>(views.data(), views.size()),
                     [&](uint32_t l, RegionRef r) { return ranks[l][r.i]; }, out);
}

bool is(const MergedSpan &m, uint32_t list, uint32_t region, double t0, double t1, uint32_t entry_list = kNo,
        uint32_t entry = NONE)
{
  return m.list == list && m.region.i == region && m.region_id == test::pid(1000 + region) && m.t0 == t0 && m.t1 == t1 &&
         m.entry_list == entry_list && (entry_list == kNo ? m.entry_side == -1 : m.entry.i == entry);
}

void test_cases()
{
  Merged out;
  /* one list: itself, without its zero-length span */
  UT_CHECK(merge({{sp(1, 0, 0.5), sp(2, 0.5, 0.5, 7, 0), sp(3, 0.5, 1, 8, 1)}}, {{0, 0, 0, 0}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 2 && is(out[0], 0, 1, 0, 0.5) && is(out[1], 0, 3, 0.5, 1, 0, 8) && out[1].entry_side == 1);
  /* a body in a host room: inside it wins, its region 0 doesn't */
  const std::vector<Span> host = {sp(1, 0, 0.2), sp(2, 0.2, 1, 5, 0)};
  const std::vector<Span> body = {sp(0, 0, 0.3), sp(4, 0.3, 0.6, 10, 1), sp(0, 0.6, 1, 11, 0)};
  UT_CHECK(merge({host, body}, {{1, 1, 1, 1, 1}, {0, 0, 0, 0, 2}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 4 && is(out[0], 0, 1, 0, 0.2) && is(out[1], 0, 2, 0.2, 0.3, 0, 5) && is(out[2], 1, 4, 0.3, 0.6, 1, 10) &&
           is(out[3], 0, 2, 0.6, 1, 1, 11));
  UT_CHECK(out[3].span == 1 && out[2].span == 1);
  /* ties: the smaller list index; the same lists the other way round */
  UT_CHECK(merge({host, body}, {{2, 2, 2, 2, 2}, {2, 2, 2, 2, 2}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 2 && is(out[0], 0, 1, 0, 0.2) && is(out[1], 0, 2, 0.2, 1, 0, 5));
  UT_CHECK(merge({body, host}, {{2, 2, 2, 2, 2}, {2, 2, 2, 2, 2}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 3 && is(out[0], 0, 0, 0, 0.3) && is(out[1], 0, 4, 0.3, 0.6, 0, 10) && is(out[2], 0, 0, 0.6, 1, 0, 11));
  /* nesting: a body inside a body inside the host */
  const std::vector<Span> inner = {sp(0, 0, 0.4), sp(3, 0.4, 0.5, 20, 1), sp(0, 0.5, 1, 21, 0)};
  UT_CHECK(merge({host, body, inner}, {{1, 1, 1, 1, 1}, {0, 0, 0, 0, 2}, {0, 0, 0, 3, 0}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 6 && is(out[2], 1, 4, 0.3, 0.4, 1, 10) && is(out[3], 2, 3, 0.4, 0.5, 2, 20) &&
           is(out[4], 1, 4, 0.5, 0.6, 2, 21) && is(out[5], 0, 2, 0.6, 1, 1, 11));
  /* touching: a body face on a host face gives no sliver; nearly on it, a short one */
  const std::vector<Span> touch = {sp(0, 0, 0.2), sp(4, 0.2, 0.6, 10, 1), sp(0, 0.6, 1, 11, 0)};
  UT_CHECK(merge({host, touch}, {{1, 1, 1, 1, 1}, {0, 0, 0, 0, 2}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 3 && is(out[0], 0, 1, 0, 0.2) && is(out[1], 1, 4, 0.2, 0.6, 1, 10) && is(out[2], 0, 2, 0.6, 1, 1, 11));
  const double near = std::nextafter(0.2, 1.0);
  const std::vector<Span> almost = {sp(0, 0, near), sp(4, near, 0.6, 10, 1), sp(0, 0.6, 1, 11, 0)};
  UT_CHECK(merge({host, almost}, {{1, 1, 1, 1, 1}, {0, 0, 0, 0, 2}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 4 && is(out[1], 0, 2, 0.2, near, 0, 5) && is(out[2], 1, 4, near, 0.6, 1, 10));
  /* gaps: what no list covers is left out, and the stretch after has no entry */
  const std::vector<Span> early = {sp(1, 0, 0.4)}, late = {sp(2, 0.6, 0.8, 9, 0), sp(3, 0.8, 1, 12, 1)};
  UT_CHECK(merge({early, late}, {{0, 0, 0, 0}, {0, 0, 0, 0}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 3 && is(out[0], 0, 1, 0, 0.4) && is(out[1], 1, 2, 0.6, 0.8, 1, 9) && is(out[2], 1, 3, 0.8, 1, 1, 12));
  /* a late list taking over without an entry of its own */
  const std::vector<Span> mid = {sp(2, 0.3, 0.7)};
  UT_CHECK(merge({early, mid}, {{1, 1, 1, 1}, {0, 0, 5, 0}}, out).status == MergeStatus::Ok);
  UT_CHECK(out.size() == 2 && is(out[0], 0, 1, 0, 0.3) && is(out[1], 1, 2, 0.3, 0.7));
  /* nothing, and lists that aren't ordered */
  UT_CHECK(merge({}, {}, out).status == MergeStatus::Ok && out.size() == 0);
  UT_CHECK(merge({{}, {}}, {{0}, {0}}, out).status == MergeStatus::Ok && out.size() == 0);
  const MergeResult bad = merge({host, {sp(0, 0.5, 0.4)}}, {{0, 0, 0}, {0}}, out);
  UT_CHECK(bad.status == MergeStatus::BadList && bad.list == 1 && out.size() == 0);
  UT_CHECK(merge({{sp(0, 0, 0.6), sp(1, 0.5, 1)}}, {{0, 0}}, out).status == MergeStatus::BadList);
  UT_CHECK(merge({{sp(0, 0, NAN)}}, {{0}}, out).status == MergeStatus::BadList);
}

/* random lists against brute force */
void test_random()
{
  SplitMix64 r(81);
  int pieces = 0, gaps = 0, takeovers = 0;
  for (int it = 0; it < 3000; it++) {
    const int nl = 1 + int(r.below(4));
    std::vector<std::vector<Span>> lists{size_t(nl)};
    std::vector<std::vector<int>> ranks(size_t(nl), std::vector<int>(6));
    for (int l = 0; l < nl; l++) {
      for (int &x : ranks[size_t(l)]) {
        x = int(r.below(4));
      }
      /* cuts on a coarse grid so that lists share boundaries */
      std::vector<double> cut;
      const int nc = int(r.below(7));
      for (int i = 0; i < nc + 2; i++) {
        cut.push_back(double(r.below(17)) / 16);
      }
      std::sort(cut.begin(), cut.end());
      const size_t first = r.below(2), last = cut.size() - r.below(2);
      for (size_t i = first; i + 1 < last; i++) {
        lists[size_t(l)].push_back(sp(uint32_t(r.below(6)), cut[i], cut[i + 1], i > first ? uint32_t(100 * l + int(i)) : NONE,
                                      i > first ? int(r.below(2)) : -1));
      }
    }
    Merged out;
    UT_CHECK(merge(lists, ranks, out).status == MergeStatus::Ok);
    /* every boundary; the winner of each stretch between them */
    std::vector<double> cuts;
    for (const auto &l : lists) {
      for (const Span &s : l) {
        cuts.push_back(s.t0);
        cuts.push_back(s.t1);
      }
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    size_t o = 0;
    bool ok = true;
    uint32_t prev = kNo;
    for (size_t c = 0; ok && c + 1 < cuts.size(); c++) {
      const double a = cuts[c], b = cuts[c + 1];
      uint32_t wl = kNo, ws = 0;
      for (uint32_t l = 0; l < uint32_t(nl); l++) {
        for (uint32_t s = 0; s < lists[l].size(); s++) {
          const Span &x = lists[l][s];
          if (x.t0 <= a && x.t1 >= b && (wl == kNo || ranks[l][x.region.i] > ranks[wl][lists[wl][ws].region.i])) {
            wl = l;
            ws = s;
          }
        }
      }
      if (wl == kNo) {
        gaps++;
        ok = o >= out.size() || out[int(o)].t0 >= b;
        prev = kNo;
        continue;
      }
      pieces++;
      ok = o < out.size() && out[int(o)].list == wl && out[int(o)].span == ws && out[int(o)].t0 <= a && out[int(o)].t1 >= b;
      if (ok && out[int(o)].t0 == a) {
        /* a new stretch: it differs from the one before, and its entry */
        const MergedSpan &m = out[int(o)];
        ok = !(o > 0 && out[int(o) - 1].t1 == a && out[int(o) - 1].list == wl && out[int(o) - 1].span == ws);
        const Span &w = lists[wl][ws];
        uint32_t el = kNo, ef = NONE;
        if (w.t0 == a) {
          el = w.entry_side >= 0 ? wl : kNo;
          ef = w.entry.i;
        }
        else if (prev != kNo) {
          takeovers++;
          for (const Span &x : lists[prev]) {
            if (x.t0 == a && x.t1 > a && x.entry_side >= 0) {
              el = prev;
              ef = x.entry.i;
            }
          }
        }
        ok = ok && m.entry_list == el && (el == kNo || m.entry.i == ef);
      }
      if (ok && out[int(o)].t1 == b) {
        o++;
      }
      prev = wl;
    }
    UT_CHECK(ok && o == out.size());
  }
  printf("  random: %d stretches, %d gaps, %d takeovers\n", pieces, gaps, takeovers);
  UT_CHECK(pieces > 5000 && gaps > 100 && takeovers > 300);
}

/* each region's hint, from its face sides: region IDs also depend on the
 * smallest face side ID, so they differ between the complexes */
template <geom::CoordType C> std::vector<ident::PersistentId> labels(const Complex<C> &k)
{
  std::vector<ident::PersistentId> out(k.regions.capacity());
  k.faces.for_each_live([&](uint32_t f) {
    for (uint32_t s = 0; s < 2; s++) {
      out[k.region(FaceRef(f), s).i] = k.side_hint(FaceRef(f), s);
    }
  });
  return out;
}

/* a host and a body as two complexes, merged, against one complex with both */
template <geom::CoordType C> void test_complexes()
{
  const ident::PersistentId root = ident::derive(ident::tag::TestOnly, std::string_view("merge"));
  test::gen::GridOpts g;
  g.nx = 2;
  g.ny = 1;
  const I3 lo = {100, 100, 50}, hi = {300, 300, 250}; /* inside room (0, 0, 0) */
  test::gen::Model<C> mh(root), mb(root), mc(root);
  test::gen::room_grid(mh, {0, 0, 0}, g);
  test::gen::room_grid(mc, {0, 0, 0}, g);
  const ident::PersistentId body = mb.label("body"), room = mc.label("room", 0, 0, 0);
  mb.box(lo, hi, body, mb.outside());
  mc.box(lo, hi, mc.label("body"), room);
  Complex<C> kh, kb, kc;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(mh.b.build(kh, br, mh.policy) && build_regions(kh, rr));
  UT_CHECK(mb.b.build(kb, br, mb.policy) && build_regions(kb, rr));
  UT_CHECK(mc.b.build(kc, br, mc.policy) && build_regions(kc, rr));
  FaceBvh<C> bh, bb, bc;
  bh.build(kh);
  bb.build(kb);
  bc.build(kc);
  const FaceQuery<C> qh(kh, bh), qb(kb, bb), qc(kc, bc);
  const Complex<C> *ks[2] = {&kh, &kb};
  const std::vector<ident::PersistentId> lab[2] = {labels(kh), labels(kb)}, labc = labels(kc);
  const auto pass = [](FaceRef, int) { return FaceAction::Pass; };
  SplitMix64 r(83);
  int compared = 0, through = 0, bad = 0;
  for (int it = 0; it < 1500; it++) {
    I3 a, b;
    for (size_t j = 0; j < 3; j++) {
      a[j] = r.range(-100, 900);
      b[j] = r.range(-100, 900);
    }
    a[1] = std::min<int64_t>(a[1], 500);
    b[1] = std::min<int64_t>(b[1], 500);
    if (r.coin()) { /* through the body */
      const I3 m = {r.range(lo[0] + 1, hi[0] - 1), r.range(lo[1] + 1, hi[1] - 1), r.range(lo[2] + 1, hi[2] - 1)};
      for (size_t j = 0; j < 3; j++) {
        b[j] = 2 * m[j] - a[j];
      }
    }
    const geom::Point<C> p = test::pt<C>(a), q = test::pt<C>(b);
    litestl::util::Vector<Span, 8> sh, sb, sc;
    if (qh.spans(p, q, RegionRef(), pass, sh).status != SegmentStatus::Ok ||
        qb.spans(p, q, RegionRef(), pass, sb).status != SegmentStatus::Ok ||
        qc.spans(p, q, RegionRef(), pass, sc).status != SegmentStatus::Ok) {
      continue;
    }
    const std::span<const Span> lists[2] = {std::span<const Span>(sh.data(), sh.size()), std::span<const Span>(sb.data(), sb.size())};
    Merged out;
    UT_CHECK(merge_spans(std::span<const std::span<const Span>>(lists, 2),
                         [&](uint32_t l, RegionRef reg) {
                           return l == 0 ? 1 : lab[1][reg.i] == body ? 2 : 0;
                         },
                         out)
                 .status == MergeStatus::Ok);
    /* the combined spans, without zero-length ones */
    std::vector<Span> want;
    for (const Span &s : sc) {
      if (s.t0 < s.t1) {
        want.push_back(s);
      }
    }
    compared++;
    bool ok = want.size() == out.size();
    for (size_t i = 0; ok && i < want.size(); i++) {
      const MergedSpan &m = out[int(i)];
      ok = lab[m.list][m.region.i] == labc[want[i].region.i] && m.t0 == want[i].t0 && m.t1 == want[i].t1;
      through += ok && m.list == 1;
      const bool has = want[i].entry_side >= 0;
      ok = ok && (m.entry_list != kNo) == has;
      if (ok && has) {
        ok = ks[m.entry_list]->face_id(m.entry) == kc.face_id(want[i].entry) && m.entry_side == want[i].entry_side;
      }
    }
    if (!ok) {
      bad++;
      fprintf(stderr, "  (%lld %lld %lld) -> (%lld %lld %lld): %d merged, %zu combined\n", (long long)a[0], (long long)a[1],
              (long long)a[2], (long long)b[0], (long long)b[1], (long long)b[2], int(out.size()), want.size());
    }
  }
  printf("  complexes: %d segments compared, %d stretches in the body\n", compared, through);
  UT_CHECK(bad == 0 && compared > 1200 && through > 500);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_cases();
  test_random();
  test_complexes<double>();
  test_complexes<geom::Lattice>();
  return ut_test_end();
}
