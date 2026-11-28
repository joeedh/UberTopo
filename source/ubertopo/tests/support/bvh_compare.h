#pragma once

/* Every FaceQuery query on one tree against another over the same complex,
 * field by field: locate, ordered_hits, first_blocking, spans, any_blocking
 * (plan 2026-11-26-bvh-stage-b, test_treelets and test_bvh_update). Returns
 * the number of queries that differ. */

#include <cstdint>

#include "splitmix64.h"
#include "locate_oracle.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/face_query.h"

namespace ubertopo::test {

using namespace ubertopo::topo;

inline FaceAction some_block(FaceRef f, int side)
{
  return (f.i + uint32_t(side)) % 3 == 0 ? FaceAction::Block : FaceAction::Pass;
}
inline FaceAction pass_all(FaceRef, int)
{
  return FaceAction::Pass;
}

inline bool same_hits(const litestl::util::Vector<Hit, 16> &a, const litestl::util::Vector<Hit, 16> &b)
{
  bool ok = a.size() == b.size();
  for (int i = 0; ok && i < a.size(); i++) {
    ok = a[i].face == b[i].face && a[i].side == b[i].side && a[i].tri == b[i].tri && a[i].t == b[i].t &&
         a[i].before == b[i].before && a[i].after == b[i].after && a[i].pos == b[i].pos && a[i].normal == b[i].normal;
  }
  return ok;
}

/* every query on @p x against @p ref, over random points and segments */
template <geom::CoordType C>
int compare_queries(const Complex<C> &k, const FaceBvh<C> &ref, const FaceBvh<C> &x, uint64_t seed, int n)
{
  const FaceQuery<C> qr(k, ref), qx(k, x);
  const I3 lo = grid_of<C>(ref.lo()), hi = grid_of<C>(ref.hi());
  litestl::test::SplitMix64 r(seed);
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

} // namespace ubertopo::test
