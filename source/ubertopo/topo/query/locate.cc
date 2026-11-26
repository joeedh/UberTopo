/* locate (plan 2026-11-24-bvh W6, §4.6).
 *
 * The segment runs from p to a point just outside the tree's box
 * (geom::exit_point), which is in region 0. Crossing face f from its near
 * side to its far side adds +1 to the near side's region and -1 to the far
 * side's. Along a valid complex the sums telescope: +1 for p's region and -1
 * for region 0 if p is in a bounded region, all zero if p is in region 0.
 * Sheets add +1 and -1 to the same region. */

#include "ubertopo/topo/query/face_query.h"

namespace ubertopo::topo {

const char *locate_status_name(LocateStatus s)
{
  switch (s) {
    case LocateStatus::InRegion: return "InRegion";
    case LocateStatus::OnBoundary: return "OnBoundary";
    case LocateStatus::Inconsistent: return "Inconsistent";
    case LocateStatus::Incomplete: return "Incomplete";
    case LocateStatus::RegionsDirty: return "RegionsDirty";
    case LocateStatus::Stale: return "Stale";
    case LocateStatus::OutOfRange: return "OutOfRange";
  }
  return "?";
}

template <geom::CoordType C> Located FaceQuery<C>::locate(const Point &p) const
{
  using T = geom::CoordTraits<C>;
  Located out;
  if (stale_) {
    out.status = LocateStatus::Stale;
    return out;
  }
  if (dirty_) {
    out.status = LocateStatus::RegionsDirty;
    return out;
  }
  const auto in = [&](RegionRef r) {
    out.status = LocateStatus::InRegion;
    out.region = r;
    out.region_id = k_.regions.template get<".id">()[r.i];
    return out;
  };
  if (!T::ext_ok(p)) {
    out.status = LocateStatus::OutOfRange;
    return out;
  }
  const Point lo = bvh_.lo(), hi = bvh_.hi();
  if (bvh_.tree().empty()) {
    return in(RegionRef(0));
  }
  for (int i = 0; i < 3; i++) {
    if (T::compare(p, lo, i) < 0 || T::compare(p, hi, i) > 0) {
      return in(RegionRef(0)); /* beside every face */
    }
  }
  Point q;
  if (!geom::exit_point<C>(p, lo, hi, q)) {
    out.status = LocateStatus::OutOfRange;
    return out;
  }
  /* (region, sum), few */
  litestl::util::Vector<std::pair<uint32_t, int>, 16> sums;
  const auto add = [&](uint32_t r, int d) {
    for (auto &s : sums) {
      if (s.first == r) {
        s.second += d;
        return;
      }
    }
    sums.append({r, d});
  };
  const auto &fr = k_.faces.template get<".f.region">();
  const QueryStatus st = crossings(p, q, [&](const Crossing<C> &c) {
    if (c.x.kind == geom::SegTriKind::Boundary) {
      for (const FaceRef f : out.touching) {
        if (f == c.face) {
          return;
        }
      }
      out.touching.append(c.face);
      return;
    }
    /* sign +1: the segment ends in front, so it came from behind (side 1) */
    const auto rs = fr[c.face.i];
    const uint32_t near = c.x.sign > 0 ? rs[1] : rs[0], far = c.x.sign > 0 ? rs[0] : rs[1];
    add(near, 1);
    add(far, -1);
  });
  if (st == QueryStatus::Incomplete) {
    out.status = LocateStatus::Incomplete;
    out.touching.clear();
    return out;
  }
  if (out.touching.size()) {
    std::sort(out.touching.begin(), out.touching.end(),
              [&](FaceRef a, FaceRef b) { return k_.face_id(a) < k_.face_id(b); });
    out.status = LocateStatus::OnBoundary;
    return out;
  }
  uint32_t r = 0;
  int plus = 0, minus = 0;
  for (const auto &[reg, s] : sums) {
    if (s == 0) {
      continue;
    }
    if (s == 1 && reg != 0) {
      r = reg;
      plus++;
    }
    else if (s == -1 && reg == 0) {
      minus++;
    }
    else {
      plus = 2; /* anything else; minus is at most 1 */
    }
  }
  if (plus != minus) {
    out.status = LocateStatus::Inconsistent;
    return out;
  }
  return in(RegionRef(r));
}

template Located FaceQuery<double>::locate(const geom::Point<double> &) const;
template Located FaceQuery<float>::locate(const geom::Point<float> &) const;
template Located FaceQuery<geom::Lattice>::locate(const geom::Point<geom::Lattice> &) const;

} // namespace ubertopo::topo
