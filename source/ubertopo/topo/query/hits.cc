/* Ordered hits and offset_to_side (plan 2026-11-24-bvh W7, §4.8;
 * docs/design/spatial-queries.md §5).
 *
 * t comes from two values of vol3_value_ext of opposite sign, so it is
 * accurate to hit_t_rel, also for grazing crossings. Crossings at one exact
 * point (through an edge or a vertex) get t's within hit_group_rel t of each
 * other, in an order that may not chain; such a group is reordered into an
 * Eulerian trail of its regions, which exists on a valid complex because the
 * true order is one. */

#include <cmath>

#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/query/face_query.h"

namespace ubertopo::topo {

namespace {

using litestl::math::double3;
namespace util = litestl::util;

double3 sub(const double3 &a, const double3 &b)
{
  return double3(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}
double dot(const double3 &a, const double3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
double3 cross(const double3 &a, const double3 &b)
{
  return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
}
double3 axpy(const double3 &a, double s, const double3 &d)
{
  return double3(a[0] + s * d[0], a[1] + s * d[1], a[2] + s * d[2]);
}
double norm2(const double3 &a)
{
  return dot(a, a);
}

/* Squared distance from p to triangle (a, b, c), by the closest point's
 * Voronoi region (Ericson, Real-Time Collision Detection, 5.1.5). Rounded:
 * it only chooses a triangle. */
double dist2_point_tri(const double3 &p, const double3 &a, const double3 &b, const double3 &c)
{
  const double3 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) {
    return norm2(ap);
  }
  const double3 bp = sub(p, b);
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) {
    return norm2(bp);
  }
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) {
    return norm2(sub(p, axpy(a, d1 / (d1 - d3), ab)));
  }
  const double3 cp = sub(p, c);
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) {
    return norm2(cp);
  }
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) {
    return norm2(sub(p, axpy(a, d2 / (d2 - d6), ac)));
  }
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
    return norm2(sub(p, axpy(b, (d4 - d3) / ((d4 - d3) + (d5 - d6)), sub(c, b))));
  }
  const double den = va + vb + vc;
  if (!(den > 0)) {
    return std::min(norm2(ap), std::min(norm2(bp), norm2(cp)));
  }
  return norm2(sub(p, axpy(axpy(a, vb / den, ab), vc / den, ac)));
}

} // namespace

bool query_detail::hit_less(const Hit &a, const Hit &b)
{
  if (a.t != b.t) {
    return a.t < b.t;
  }
  if (a.face_id != b.face_id) {
    return a.face_id < b.face_id;
  }
  if (a.side != b.side) {
    return a.side < b.side;
  }
  return a.tri < b.tri; /* two triangles of one face side at one rounded t */
}

namespace {

using query_detail::hit_less;
bool edge_less(const Hit &a, const Hit &b)
{
  return a.face_id != b.face_id ? a.face_id < b.face_id : a.side < b.side;
}

/* Reorders g[0, n) into a trail from s along which the regions chain
 * (Hierholzer, edges taken by (face ID, side)); false if there is none. */
bool eulerian_trail(Hit *g, uint32_t n, RegionRef s)
{
  util::Vector<uint32_t, 16> order;
  for (uint32_t i = 0; i < n; i++) {
    order.append(i);
  }
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return edge_less(g[a], g[b]); });
  util::Vector<uint8_t, 16> used;
  used.resize(n);
  for (uint32_t i = 0; i < n; i++) {
    used[int(i)] = 0;
  }
  struct Step {
    RegionRef v;
    uint32_t via;
  };
  util::Vector<Step, 16> stack;
  util::Vector<uint32_t, 16> trail;
  stack.append(Step{s, NONE});
  while (stack.size()) {
    const RegionRef v = stack.last().v;
    uint32_t e = NONE;
    for (const uint32_t i : order) {
      if (!used[int(i)] && g[i].before == v) {
        e = i;
        break;
      }
    }
    if (e != NONE) {
      used[int(e)] = 1;
      stack.append(Step{g[e].after, e});
    }
    else {
      const uint32_t via = stack.last().via;
      stack.pop_back();
      if (via != NONE) {
        trail.append(via);
      }
    }
  }
  if (trail.size() != n) {
    return false;
  }
  trail.reverse();
  RegionRef c = s;
  for (const uint32_t e : trail) {
    if (g[e].before != c) {
      return false;
    }
    c = g[e].after;
  }
  util::Vector<Hit, 16> tmp;
  for (uint32_t i = 0; i < n; i++) {
    tmp.append(g[i]);
  }
  for (uint32_t i = 0; i < n; i++) {
    g[i] = tmp[int(trail[int(i)])];
  }
  return true;
}

SegmentStatus from_locate(LocateStatus s)
{
  switch (s) {
    case LocateStatus::Incomplete: return SegmentStatus::Incomplete;
    case LocateStatus::RegionsDirty: return SegmentStatus::RegionsDirty;
    case LocateStatus::Stale: return SegmentStatus::Stale;
    case LocateStatus::OutOfRange: return SegmentStatus::OutOfRange;
    case LocateStatus::Inconsistent: return SegmentStatus::Inconsistent;
    default: return SegmentStatus::NoStart;
  }
}

} // namespace

const char *segment_status_name(SegmentStatus s)
{
  switch (s) {
    case SegmentStatus::Ok: return "Ok";
    case SegmentStatus::Blocked: return "Blocked";
    case SegmentStatus::Inconsistent: return "Inconsistent";
    case SegmentStatus::WrongStart: return "WrongStart";
    case SegmentStatus::NoStart: return "NoStart";
    case SegmentStatus::Incomplete: return "Incomplete";
    case SegmentStatus::RegionsDirty: return "RegionsDirty";
    case SegmentStatus::Stale: return "Stale";
    case SegmentStatus::OutOfRange: return "OutOfRange";
  }
  return "?";
}

template <geom::CoordType C>
SegmentStatus FaceQuery<C>::find_start(
    const Point &p, const Point &q, const Hit *g, uint32_t n, bool no_hits, RegionRef &out, uint32_t &index) const
{
  /* out-degree minus in-degree of each region in the group */
  util::Vector<std::pair<RegionRef, int>, 16> deg;
  const auto add = [&](RegionRef r, int d) {
    for (auto &x : deg) {
      if (x.first == r) {
        x.second += d;
        return;
      }
    }
    deg.append({r, d});
  };
  for (uint32_t i = 0; i < n; i++) {
    add(g[i].before, 1);
    add(g[i].after, -1);
  }
  RegionRef plus;
  int nplus = 0, nminus = 0;
  for (const auto &[r, d] : deg) {
    if (d == 1) {
      plus = r;
      nplus++;
    }
    else if (d == -1) {
      nminus++;
    }
    else if (d != 0) {
      index = 0;
      return SegmentStatus::Inconsistent;
    }
  }
  if (nplus != nminus || nplus > 1) {
    index = 0;
    return SegmentStatus::Inconsistent;
  }
  if (nplus == 1) {
    out = plus;
    return SegmentStatus::Ok;
  }
  if (n > 0 && deg.size() == 1) {
    out = deg[0].first; /* only sheets */
    return SegmentStatus::Ok;
  }
  /* no crossing, or a closed trail through several regions: ask p, then q */
  const Located lp = locate(p);
  if (lp.status == LocateStatus::InRegion) {
    out = lp.region;
    return SegmentStatus::Ok;
  }
  if (lp.status != LocateStatus::OnBoundary) {
    return from_locate(lp.status);
  }
  if (no_hits) {
    /* nothing between p and q, not even at q: q's region is the segment's */
    const Located lq = locate(q);
    if (lq.status == LocateStatus::InRegion) {
      out = lq.region;
      return SegmentStatus::Ok;
    }
    if (lq.status != LocateStatus::OnBoundary) {
      return from_locate(lq.status);
    }
  }
  return SegmentStatus::NoStart;
}

template <geom::CoordType C>
SegmentResult FaceQuery<C>::ordered_hits(const Point &p,
                                         const Point &q,
                                         RegionRef start,
                                         util::Vector<Hit, 16> &out) const
{
  return ordered_hits_until(p, q, start, nullptr, out);
}

/* Near-first (bk given): tb is the smallest t of a blocking crossing so far,
 * and the tree is cut off at tb (1 + kNear). Every crossing whose computed t
 * is at most tb (1 + kKept) has a true t below the cutoff, so it is found:
 * the leaf and block entries are lower bounds. The blocking group is then
 * complete if its last t is below tb (1 + kKept) (1 - hit_group_rel), as a
 * missing crossing is too far from it to join; otherwise the whole segment
 * is done again. A face without T(f) entered at t_bad matters only if it
 * could come before the block or join its group. */
constexpr double kNear = 8 * hit_group_rel, kKept = 4 * hit_group_rel;

template <geom::CoordType C>
SegmentResult FaceQuery<C>::ordered_hits_until(const Point &p,
                                               const Point &q,
                                               RegionRef start,
                                               const Blocker *bk,
                                               util::Vector<Hit, 16> &out) const
{
  SegmentResult res;
  out.clear();
  if (stale_) {
    res.status = SegmentStatus::Stale;
    return res;
  }
  if (dirty_) {
    res.status = SegmentStatus::RegionsDirty;
    return res;
  }
  const auto &fr = k_.faces.template get<".f.region">();
  const double3 pd = geom::to_double3<C>(p), qd = geom::to_double3<C>(q), dir = sub(qd, pd);
  util::Vector<Hit, 16> ends; /* at q */
  double tb = INFINITY, cutoff = 2.0, t_bad = INFINITY;
  const auto blocks = [&](const Hit &h) { return bk->fn(bk->action, h.face, int(h.side)) == FaceAction::Block; };
  const auto on_crossing = [&](const Crossing<C> &c) {
    if (c.x.kind != geom::SegTriKind::Cross) {
      return;
    }
    Hit h;
    h.face = c.face;
    h.face_id = k_.face_id(c.face);
    h.side = c.x.sign > 0 ? 1 : 0;
    h.tri = c.tri;
    const auto rs = fr[c.face.i];
    h.before = RegionRef(rs[h.side]);
    h.after = RegionRef(rs[1 - h.side]);
    /* vp and vq have opposite signs, so the difference doesn't cancel */
    const double vp = geom::vol3_value_ext<C>(c.corner[0], c.corner[1], c.corner[2], p);
    const double vq = c.x.at_end ? 0.0 : geom::vol3_value_ext<C>(c.corner[0], c.corner[1], c.corner[2], q);
    h.t = std::min(1.0, vp / (vp - vq));
    h.pos = axpy(pd, h.t, dir);
    const double3 a = geom::to_double3<C>(c.corner[0]);
    const double3 n = cross(sub(geom::to_double3<C>(c.corner[1]), a), sub(geom::to_double3<C>(c.corner[2]), a));
    const double len = std::sqrt(norm2(n));
    h.normal = len > 0 ? double3(n[0] / len, n[1] / len, n[2] / len) : n;
    if (bk && !c.x.at_end && h.t < tb && blocks(h)) {
      tb = h.t;
      cutoff = std::min(cutoff, tb * (1 + kNear));
    }
    (c.x.at_end ? ends : out).append(h);
  };
  QueryStatus st;
  if (bk) {
    st = crossings_near(p, q, cutoff, on_crossing, [&](double t) {
      t_bad = std::min(t_bad, t);
      cutoff = std::min(cutoff, t);
    });
    if (st == QueryStatus::Ok && t_bad < INFINITY && !(tb * (1 + kNear) < t_bad)) {
      st = QueryStatus::Incomplete;
    }
  }
  else {
    st = crossings(p, q, on_crossing);
  }
  if (st != QueryStatus::Ok) {
    out.clear();
    res.status = st == QueryStatus::Incomplete ? SegmentStatus::Incomplete : SegmentStatus::OutOfRange;
    return res;
  }
  std::sort(out.begin(), out.end(), hit_less);
  const uint32_t n = uint32_t(out.size());
  const auto group_end = [&](uint32_t i) {
    uint32_t j = i + 1;
    while (j < n && out[int(j)].t - out[int(j - 1)].t <= hit_group_rel * out[int(j)].t) {
      j++;
    }
    return j;
  };

  /* the start */
  RegionRef s;
  {
    const uint32_t j = n ? group_end(0) : 0;
    const Hit *g = n ? out.data() : ends.data();
    const uint32_t gn = n ? j : uint32_t(ends.size());
    res.status = find_start(p, q, g, gn, n == 0 && ends.size() == 0, s, res.index);
    if (res.status == SegmentStatus::NoStart && start) {
      s = start; /* nothing to check it against */
      res.status = SegmentStatus::Ok;
    }
    if (res.status != SegmentStatus::Ok) {
      out.clear();
      return res;
    }
    res.start = s;
    if (start && start != s) {
      out.clear();
      res.status = SegmentStatus::WrongStart;
      return res;
    }
  }

  /* the chain, group by group */
  RegionRef cur = s;
  for (uint32_t i = 0; i < n;) {
    const uint32_t j = group_end(i);
    const double t_last = out[int(j - 1)].t; /* the group's largest, before any reordering */
    RegionRef c = cur;
    uint32_t bad = NONE;
    for (uint32_t m = i; m < j; m++) {
      if (out[int(m)].before != c) {
        bad = m;
        break;
      }
      c = out[int(m)].after;
    }
    if (bad != NONE) {
      if (!eulerian_trail(out.data() + i, j - i, cur)) {
        out.clear();
        res.status = SegmentStatus::Inconsistent;
        res.index = bad;
        return res;
      }
      c = out[int(j - 1)].after;
    }
    if (bk && t_last >= tb) { /* the group with the first block */
      uint32_t m = i;
      while (!blocks(out[int(m)])) {
        m++;
      }
      if (!(t_last < tb * (1 + kKept) * (1 - hit_group_rel))) {
        /* the group may go on beyond what was collected */
        res = ordered_hits_until(p, q, start, nullptr, out);
        for (uint32_t b = 0; res.status == SegmentStatus::Ok && b < uint32_t(out.size()); b++) {
          if (blocks(out[int(b)])) {
            out.resize(b + 1);
            res.status = SegmentStatus::Blocked;
            res.index = b;
          }
        }
        return res;
      }
      out.resize(m + 1);
      res.status = SegmentStatus::Blocked;
      res.index = m;
      return res;
    }
    cur = c;
    i = j;
  }
  res.status = SegmentStatus::Ok;
  return res;
}

template <geom::CoordType C>
OffsetStatus FaceQuery<C>::offset_to_side(FaceRef f, int side, const Point &p, double max_distance, Point &out) const
{
  using T = geom::CoordTraits<C>;
  out = p;
  if (stale_) {
    return OffsetStatus::Stale;
  }
  if (dirty_) {
    return OffsetStatus::RegionsDirty;
  }
  if (!T::ext_ok(p)) {
    return OffsetStatus::OutOfRange;
  }
  Skeleton<C> sk(k_);
  FaceTess<C> tess;
  if (tess.build(k_, f, sk) != TessStatus::Ok) {
    return OffsetStatus::Incomplete;
  }
  const double3 pd = geom::to_double3<C>(p);
  const geom::Triangle *best = nullptr;
  double best_d2 = INFINITY;
  for (const geom::Triangle &t : tess.triangles()) {
    const double d2 = dist2_point_tri(pd, geom::to_double3<C>(tess.corner(t, 0)), geom::to_double3<C>(tess.corner(t, 1)),
                                      geom::to_double3<C>(tess.corner(t, 2)));
    if (d2 < best_d2) {
      best_d2 = d2;
      best = &t;
    }
  }
  if (!best || !(std::sqrt(best_d2) <= max_distance)) {
    return OffsetStatus::BadStart;
  }
  const Point &a = tess.corner(*best, 0), &b = tess.corner(*best, 1), &c = tess.corner(*best, 2);
  const double3 ad = geom::to_double3<C>(a);
  const double3 n = cross(sub(geom::to_double3<C>(b), ad), sub(geom::to_double3<C>(c), ad));
  int axis = 0;
  for (int i = 1; i < 3; i++) {
    if (std::abs(n[i]) > std::abs(n[axis])) {
      axis = i;
    }
  }
  /* side 0 is where n points */
  const int dir = (side == 0 ? 1 : -1) * (n[axis] > 0 ? 1 : -1);
  const int want_sign = side == 0 ? 1 : -1;
  const RegionRef want = k_.region(f, uint32_t(side));
  const double p0 = T::to_double(p[axis]);
  Point cand = p;
  for (int step = 0; step < 2200; step++) {
    if (step > 0) {
      if constexpr (std::is_same_v<C, geom::Lattice>) {
        if (step > 62) {
          return OffsetStatus::BadStart;
        }
        cand[axis] = geom::Lattice(p[axis].raw + dir * (int64_t(1) << (step - 1)));
      }
      else {
        /* at least 2^-149, so that a coordinate of 0 doesn't become subnormal:
         * the predicates are exact only for 0 and |x| >= 2^-150 */
        const double base = std::max(double(std::abs(std::nextafter(p[axis], C(dir * INFINITY)) - p[axis])), 0x1.0p-149);
        const C moved = C(double(p[axis]) + dir * std::ldexp(base, step - 1));
        if (moved == cand[axis]) {
          continue;
        }
        cand[axis] = moved;
      }
    }
    if (!(std::abs(T::to_double(cand[axis]) - p0) <= max_distance) || !T::ext_ok(cand)) {
      return OffsetStatus::BadStart;
    }
    if (geom::vol3_ext<C>(a, b, c, cand) != want_sign) {
      continue;
    }
    const Located l = locate(cand);
    switch (l.status) {
      case LocateStatus::InRegion:
        if (l.region == want) {
          out = cand;
          return OffsetStatus::Ok;
        }
        break;
      case LocateStatus::Incomplete: return OffsetStatus::Incomplete;
      case LocateStatus::RegionsDirty: return OffsetStatus::RegionsDirty;
      case LocateStatus::Stale: return OffsetStatus::Stale;
      case LocateStatus::OutOfRange: return OffsetStatus::OutOfRange;
      default: break;
    }
  }
  return OffsetStatus::BadStart;
}

/* The members defined here (locate.cc has locate). */
template SegmentStatus FaceQuery<double>::find_start(
    const geom::Point<double> &, const geom::Point<double> &, const Hit *, uint32_t, bool, RegionRef &, uint32_t &) const;
template SegmentStatus FaceQuery<float>::find_start(
    const geom::Point<float> &, const geom::Point<float> &, const Hit *, uint32_t, bool, RegionRef &, uint32_t &) const;
template SegmentStatus FaceQuery<geom::Lattice>::find_start(const geom::Point<geom::Lattice> &,
                                                            const geom::Point<geom::Lattice> &,
                                                            const Hit *,
                                                            uint32_t,
                                                            bool,
                                                            RegionRef &,
                                                            uint32_t &) const;
template SegmentResult FaceQuery<double>::ordered_hits_until(
    const geom::Point<double> &, const geom::Point<double> &, RegionRef, const Blocker *, util::Vector<Hit, 16> &) const;
template SegmentResult FaceQuery<float>::ordered_hits_until(
    const geom::Point<float> &, const geom::Point<float> &, RegionRef, const Blocker *, util::Vector<Hit, 16> &) const;
template SegmentResult FaceQuery<geom::Lattice>::ordered_hits_until(const geom::Point<geom::Lattice> &,
                                                                    const geom::Point<geom::Lattice> &,
                                                                    RegionRef,
                                                                    const Blocker *,
                                                                    util::Vector<Hit, 16> &) const;
template SegmentResult FaceQuery<double>::ordered_hits(const geom::Point<double> &,
                                                       const geom::Point<double> &,
                                                       RegionRef,
                                                       util::Vector<Hit, 16> &) const;
template SegmentResult FaceQuery<float>::ordered_hits(const geom::Point<float> &,
                                                      const geom::Point<float> &,
                                                      RegionRef,
                                                      util::Vector<Hit, 16> &) const;
template SegmentResult FaceQuery<geom::Lattice>::ordered_hits(const geom::Point<geom::Lattice> &,
                                                              const geom::Point<geom::Lattice> &,
                                                              RegionRef,
                                                              util::Vector<Hit, 16> &) const;
template OffsetStatus FaceQuery<double>::offset_to_side(
    FaceRef, int, const geom::Point<double> &, double, geom::Point<double> &) const;
template OffsetStatus FaceQuery<float>::offset_to_side(
    FaceRef, int, const geom::Point<float> &, double, geom::Point<float> &) const;
template OffsetStatus FaceQuery<geom::Lattice>::offset_to_side(
    FaceRef, int, const geom::Point<geom::Lattice> &, double, geom::Point<geom::Lattice> &) const;

} // namespace ubertopo::topo
