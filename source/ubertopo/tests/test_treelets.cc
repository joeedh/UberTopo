/* Treelets (plan 2026-11-26-bvh-stage-b W10, §3.1).
 *  - The cut over random integer boxes (spread, flat, coincident, points,
 *    exponentially spaced, so deep) at treelet sizes from a leaf to all:
 *    check_invariants; segments and boxes against an exact test, which every
 *    block met must pass; near-first with a cutoff finds every block entered
 *    before it; the same treelets at 1 and 12 bands and from a serial
 *    build; copies share. BoxTree leaves of 1 to 3 boxes.
 *  - Queries on models (a random city, eight rooms meeting at a vertex, a
 *    grid of rooms with windows and projectable faces) at treelet sizes 4,
 *    32, 96 and 224 against one treelet holding
 *    everything: locate, ordered_hits, first_blocking, spans and
 *    any_blocking, field by field, for double, float and Lattice. */

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include "gen/buildings.h"
#include "litestl/util/task.h"
#include "support/exact_box.h"
#include "support/locate_oracle.h"
#include "support/splitmix64.h"
#include "ubertopo/spatial/treelets.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/face_query.h"
#include "ubertopo/topo/regions.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using spatial::Box;
using spatial::BoxTree;
using test::grid_of;
using test::I3;

namespace {

using Blk = spatial::Block<double>;

/* a bad block is a box [p0, p1]: input index i as its face */
Blk box_block(uint32_t i, const int64_t lo[3], const int64_t hi[3])
{
  Blk b;
  std::memset(static_cast<void *>(&b), 0, sizeof(b));
  b.x[0] = double(lo[0]), b.y[0] = double(lo[1]), b.z[0] = double(lo[2]);
  b.x[1] = double(hi[0]), b.y[1] = double(hi[1]), b.z[1] = double(hi[2]);
  b.face = i;
  b.count = 0;
  return b;
}

void test_cut()
{
  SplitMix64 r(17);
  int bad = 0, found = 0, near_found = 0, sets = 0;
  for (const uint32_t n : {1u, 4u, 5u, 17u, 300u, 5000u}) {
    for (int kind = 0; kind < 5; kind++) {
      std::vector<std::array<int64_t, 6>> ib;
      std::vector<Blk> blocks;
      std::vector<Box> boxes;
      for (uint32_t j = 0; j < n; j++) {
        std::array<int64_t, 6> a;
        for (int i = 0; i < 3; i++) {
          const int64_t lo = r.range(-1000, 1000), e = kind == 1 && i == 2 ? 0 : r.range(0, 60);
          a[size_t(i)] = lo;
          a[size_t(i + 3)] = kind == 3 ? lo : lo + e;
        }
        if (kind == 2) {
          a = {3, 4, 5, 9, 9, 9};
        }
        if (kind == 4) { /* deep in the SAH */
          const int64_t x = int64_t(std::ldexp(1.0, int(j % 40)));
          a = {x, 0, 0, x + 1, 1, 1};
        }
        ib.push_back(a);
        blocks.push_back(box_block(j, a.data(), a.data() + 3));
        boxes.push_back(blocks.back().box());
      }
      BoxTree t, ts;
      t.build(boxes);
      ts.build_serial(boxes);
      /* smaller leaves: every box in one leaf no longer than asked */
      for (const uint32_t leaf : {1u, 2u, 3u}) {
        BoxTree tl;
        tl.build(boxes, leaf);
        std::vector<int> seen(n, 0);
        Box all;
        for (const Box &b : boxes) {
          all.add(b);
        }
        tl.for_each_leaf(all, [&](uint32_t first, uint32_t count) {
          bad += count > leaf;
          for (uint32_t p = first; p < first + count; p++) {
            seen[tl.order()[p]]++;
          }
        });
        for (const int x : seen) {
          bad += x != 1;
        }
      }
      for (const uint32_t size : {4u, 8u, 32u, 96u, 224u, 1u << 30}) {
        spatial::Treelets<Blk> tl;
        tl.build(t, std::span<const Blk>(blocks.data(), blocks.size()), size);
        sets++;
        bad += tl.check_invariants(size);
        bad += tl.block_count() != n;
        bad += size == (1u << 30) && tl.treelet_count() != 1;
        {
          litestl::task::ScopedBandCount one(1);
          spatial::Treelets<Blk> t1;
          t1.build(t, std::span<const Blk>(blocks.data(), blocks.size()), size);
          bad += !t1.same_as(tl);
        }
        {
          /* a serial build numbers nodes differently; the treelets, copied
           * depth first, are the same */
          spatial::Treelets<Blk> t2;
          t2.build(ts, std::span<const Blk>(blocks.data(), blocks.size()), size);
          bad += !t2.same_as(tl);
        }
        const spatial::Treelets<Blk> copy = tl;
        bad += copy.top().id() != tl.top().id() || !copy.same_as(tl);
        for (int s = 0; s < 60; s++) {
          int64_t p[3], q[3];
          for (int i = 0; i < 3; i++) {
            p[i] = r.range(-1200, 1200);
            q[i] = r.below(4) ? r.range(-1200, 1200) : p[i];
          }
          if (kind == 4) {
            p[0] = r.range(0, int64_t(1) << 41);
            p[1] = q[1] = 0;
            p[2] = q[2] = r.range(0, 1);
          }
          const double pd[3] = {double(p[0]), double(p[1]), double(p[2])},
                       qd[3] = {double(q[0]), double(q[1]), double(q[2])};
          const spatial::SegmentTest st(pd, qd);
          std::set<uint32_t> got, near;
          tl.for_each_leaf(st, [&](const Blk *f, uint32_t c) {
            for (uint32_t i = 0; i < c; i++) {
              got.insert(f[i].face);
            }
          });
          const double cutoff = double(r.below(5)) / 4;
          tl.for_each_leaf_near(st, cutoff, [&](const Blk *f, uint32_t c) {
            for (uint32_t i = 0; i < c; i++) {
              near.insert(f[i].face);
            }
          });
          for (uint32_t j = 0; j < n; j++) {
            const bool m = test::segment_meets_box(p, q, ib[j].data(), ib[j].data() + 3);
            bad += m && !got.count(j);
            found += m;
            /* entered no later than the cutoff: then near-first must find it */
            double t0;
            if (m && st.meets_at(boxes[j].lo, boxes[j].hi, t0) && t0 < cutoff * (1 - 1e-12)) {
              near_found++;
              bad += !near.count(j);
            }
            bad += near.count(j) && !got.count(j);
          }
          /* boxes */
          Box qb;
          for (int i = 0; i < 3; i++) {
            qb.lo[i] = double(std::min(p[i], q[i]) / 4);
            qb.hi[i] = double(std::max(p[i], q[i]) / 4);
          }
          std::set<uint32_t> in;
          tl.for_each_leaf(qb, [&](const Blk *f, uint32_t c) {
            for (uint32_t i = 0; i < c; i++) {
              in.insert(f[i].face);
            }
          });
          for (uint32_t j = 0; j < n; j++) {
            bad += boxes[j].overlaps(qb) && !in.count(j);
          }
        }
      }
    }
  }
  printf("  cut: %d treelet sets, %d blocks met, %d entered before the cutoff; %d broken\n", sets, found, near_found, bad);
  UT_CHECK(bad == 0 && found > 10000 && near_found > 2000);
}

FaceAction some_block(FaceRef f, int side)
{
  return (f.i + uint32_t(side)) % 3 == 0 ? FaceAction::Block : FaceAction::Pass;
}
FaceAction pass_all(FaceRef, int)
{
  return FaceAction::Pass;
}

bool same_hits(const litestl::util::Vector<Hit, 16> &a, const litestl::util::Vector<Hit, 16> &b)
{
  bool ok = a.size() == b.size();
  for (int i = 0; ok && i < a.size(); i++) {
    ok = a[i].face == b[i].face && a[i].side == b[i].side && a[i].tri == b[i].tri && a[i].t == b[i].t &&
         a[i].before == b[i].before && a[i].after == b[i].after && a[i].pos == b[i].pos && a[i].normal == b[i].normal;
  }
  return ok;
}

/* every query on @p x against @p ref, over random points and segments */
template <geom::CoordType C> int compare(const Complex<C> &k, const FaceBvh<C> &ref, const FaceBvh<C> &x, uint64_t seed, int n)
{
  const FaceQuery<C> qr(k, ref), qx(k, x);
  const I3 lo = grid_of<C>(ref.lo()), hi = grid_of<C>(ref.hi());
  SplitMix64 r(seed);
  const auto point = [&] {
    I3 g;
    for (size_t j = 0; j < 3; j++) {
      g[j] = r.range(lo[j] - 4, hi[j] + 4);
    }
    return test::pt<C>(g);
  };
  int bad = 0;
  for (int i = 0; i < n; i++) {
    const geom::Point<C> p = point(), q = point();
    const Located a = qr.locate(p), b = qx.locate(p);
    bad += !(a.status == b.status && a.region == b.region && a.region_id == b.region_id && a.touching.size() == b.touching.size());
    litestl::util::Vector<Hit, 16> ha, hb;
    const SegmentResult ra = qr.ordered_hits(p, q, RegionRef(), ha), rb = qx.ordered_hits(p, q, RegionRef(), hb);
    bad += !(ra.status == rb.status && ra.start == rb.start && ra.index == rb.index && same_hits(ha, hb));
    const FirstBlocking fa = qr.first_blocking(p, q, RegionRef(), some_block), fb = qx.first_blocking(p, q, RegionRef(), some_block);
    bad += !(fa.result.status == fb.result.status && fa.result.index == fb.result.index && fa.hit.face == fb.hit.face &&
             fa.hit.t == fb.hit.t && fa.regions.size() == fb.regions.size());
    litestl::util::Vector<Span, 8> sa, sb;
    bad += qr.spans(p, q, RegionRef(), pass_all, sa).status != qx.spans(p, q, RegionRef(), pass_all, sb).status;
    bad += sa.size() != sb.size();
    for (int j = 0; j < sa.size() && j < sb.size(); j++) {
      bad += !(sa[j].region == sb[j].region && sa[j].t0 == sb[j].t0 && sa[j].t1 == sb[j].t1 && sa[j].entry == sb[j].entry);
    }
    bad += qr.any_blocking(p, q, some_block) != qx.any_blocking(p, q, some_block);
  }
  return bad;
}

template <geom::CoordType C> void test_models()
{
  for (int model = 0; model < 3; model++) {
    test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("treelets")));
    if (model == 0) {
      test::gen::random_city(m, 31, 16);
    }
    else if (model == 1) {
      test::gen::GridOpts g;
      g.nx = 2;
      g.ny = 2;
      g.floors = 2;
      test::gen::room_grid(m, {0, 0, 0}, g);
    }
    else {
      m.policy.allow_projectable_faces = true;
      test::gen::GridOpts g;
      g.nx = 8;
      g.ny = 6;
      g.windows = 1;
      test::gen::room_grid(m, {0, 0, 0}, g);
    }
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
    FaceBvh<C> all;
    all.build(k, 1u << 30);
    UT_CHECK(all.treelets().treelet_count() == 1);
    int bad = 0;
    uint32_t most = 0;
    for (const uint32_t size : {4u, 32u, 96u, 224u}) {
      FaceBvh<C> b;
      b.build(k, size);
      bad += b.treelets().check_invariants(size);
      bad += b.lo() != all.lo() || b.hi() != all.hi() || b.bad_faces() != all.bad_faces() || b.block_count() != all.block_count();
      bad += compare<C>(k, all, b, 41 + size, 400);
      most = std::max(most, b.treelets().treelet_count());
    }
    printf("  model %d: %u blocks, up to %u treelets; %d differ\n", model, all.block_count(), most, bad);
    UT_CHECK(bad == 0 && most > 1);
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_cut();
  test_models<double>();
  test_models<float>();
  test_models<geom::Lattice>();
  return ut_test_end();
}
