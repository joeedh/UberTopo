#pragma once

/* clearance() (clearance.h): the search, the containment test and the
 * status. Included by clearance.cc only, which instantiates it.
 *
 * The search is a dual traversal of the two sides' trees, nearest box pairs
 * first (spatial/near_pairs.h). The cutoff is the best high so far (less the
 * error tolerance), max_distance or the threshold, whichever is least; a box
 * pair is skipped if even with the sets' largest gaps and place_eps it can't
 * come under it. Pairs are measured by tri_distance.h; one whose lower bound
 * is 0 is tested by tri_meet.h, and a meeting stops the search.
 *
 * Containment needs disjoint surfaces. The search proves them disjoint if it
 * ran out (every pair whose boxes meet was tested); after an early stop, a
 * second traversal with cutoff 0 tests the pairs whose boxes meet. Then each
 * connected component of one input (faces joined by edges; a finer
 * partition is as good, as each part is connected) lies wholly inside or
 * outside the other solid: one corner of it is located by SideWinding over
 * the solid's triangles in the work frame. */

#include <algorithm>
#include <cmath>

#include "litestl/util/map.h"
#include "litestl/util/set.h"
#include "litestl/util/vector.h"
#include "ubertopo/geom/tri_distance.h"
#include "ubertopo/geom/tri_meet.h"
#include "ubertopo/spatial/near_pairs.h"
#include "ubertopo/topo/query/clearance.h"
#include "ubertopo/topo/query/placed.h"
#include "ubertopo/topo/query/sides.h"
#include "ubertopo/topo/side_winding.h"

namespace ubertopo::topo {

namespace clearance_detail {

using litestl::math::double3;
inline constexpr double kU = 0x1p-53;

using sides::BvhSide;
using sides::FaceInfo;
using sides::PlacedSide;
using sides::Tri;

/** What the search found, in the common frame. */
struct Found {
  double best_high = INFINITY; /* the least pair high */
  Tri wa, wb;                  /* its triangles */
  geom::ClosestPair cp;        /* its witness, in the work frame */
  double low = INFINITY;       /* the least lower bound of every pair */
  double unknown_low = INFINITY; /* the same over pairs of a face with an unknown gap */
  bool meeting = false;
  bool cut_negative = false; /* the cutoff went below 0 */
  bool stopped = false;
  uint32_t pairs = 0, meet_tests = 0;
};

struct Ctx {
  double s_lo = 1, s_hi = 1; /* work-frame distances times these: the common frame's */
  ClearanceOptions opt;
  bool has_t = false;
};

/** The search over sides @p a and @p b (see the header comment). With
 * @p meet_only, only pairs whose boxes meet, and only for a meeting. */
template <typename SA, typename SB> void search(const SA &a, const SB &b, const Ctx &cx, bool meet_only, Found &f)
{
  /* gaps are in each set's own metres: stretched into the work frame */
  const double slack_max = (a.set->max_gap * a.stretch + b.set->max_gap * b.stretch + a.eps + b.eps) * (1 + 4 * kU);
  const auto cutoff_world = [&]() {
    if (meet_only) {
      return 0.0;
    }
    double c = std::min(cx.opt.max_distance, cx.has_t ? cx.opt.threshold : INFINITY);
    if (f.best_high < INFINITY) {
      const double tol = std::max(cx.opt.abs_err, cx.opt.rel_err * f.best_high);
      c = std::min(c, f.best_high - tol);
    }
    if (c < 0) {
      f.cut_negative = true;
    }
    return c;
  };
  /* in work-frame box units: a box pair at this distance, less every slack,
   * scaled, could still come under the cutoff */
  const auto cutoff_box = [&]() {
    if (meet_only) {
      return 0.0;
    }
    const double c = cutoff_world();
    if (!(c < INFINITY)) {
      return double(INFINITY);
    }
    return c / cx.s_lo * (1 + 4 * kU) + slack_max;
  };
  const auto to_world_low = [&](double work, double slack) { return cx.s_lo * (work - slack) * (1 - 4 * kU); };
  const auto gap = [](const auto &side, uint32_t face, bool &unknown) {
    const double g = side.set->gap[int(face)];
    if (g < 0) {
      unknown = true;
      return 0.0;
    }
    return g * side.stretch * (1 + 2 * kU);
  };
  double skipped_low = INFINITY;
  const auto leaf = [&](const spatial::NearItem &la, const spatial::NearItem &lb, double leaf_lower) {
    Tri ta[8], tb[8];
    int na = 0, nb = 0;
    a.tris(la, [&](const Tri &t) {
      if (na < 8) {
        ta[na++] = t;
      }
    });
    b.tris(lb, [&](const Tri &t) {
      if (nb < 8) {
        tb[nb++] = t;
      }
    });
    for (int i = 0; i < na; i++) {
      const spatial::Box ba = ta[i].box();
      for (int j = 0; j < nb; j++) {
        bool unknown = false;
        const double slack =
            (gap(a, ta[i].face(), unknown) + gap(b, tb[j].face(), unknown) + a.eps + b.eps) * (1 + 4 * kU);
        const double tbox = spatial::box_distance_below(ba, tb[j].box());
        if (!(tbox <= cutoff_box())) {
          skipped_low = std::min(skipped_low, to_world_low(tbox, slack));
          if (unknown) {
            f.unknown_low = std::min(f.unknown_low, to_world_low(tbox, slack));
          }
          continue;
        }
        const geom::ClosestPair cp = geom::triangle_triangle(ta[i].p, tb[j].p);
        f.pairs++;
        bool meets = false;
        if (cp.lo <= 0) {
          f.meet_tests++;
          meets = geom::triangles_meet<double>(ta[i].p, tb[j].p);
        }
        if (meet_only && !meets) {
          continue;
        }
        const double low = meets ? 0.0 : to_world_low(cp.lo, slack);
        const double high = cx.s_hi * ((meets ? 0.0 : cp.hi) + slack) * (1 + 4 * kU);
        f.low = std::min(f.low, low);
        if (unknown) {
          f.unknown_low = std::min(f.unknown_low, low);
        }
        /* the least high bounds d; a meeting pair is always the witness */
        if (meets || high < f.best_high) {
          f.wa = ta[i];
          f.wb = tb[j];
          f.cp = cp;
        }
        f.best_high = std::min(f.best_high, high);
        if (meets) {
          f.meeting = true;
          return false;
        }
        if (cx.has_t && high < cx.opt.threshold) {
          /* the rest of this leaf pair isn't measured: its box bound counts */
          skipped_low = std::min(skipped_low, to_world_low(leaf_lower, slack_max));
          return false;
        }
      }
    }
    return true;
  };
  const spatial::NearPairs np = spatial::near_pairs(a.src, b.src, cutoff_box, leaf);
  if (np.unvisited < INFINITY) {
    skipped_low = std::min(skipped_low, to_world_low(np.unvisited, slack_max));
  }
  if (!meet_only) {
    f.low = std::min(f.low, skipped_low);
    /* a face with an unknown gap may be anywhere that was skipped */
    if (!a.set->gaps_known || !b.set->gaps_known) {
      f.unknown_low = std::min(f.unknown_low, skipped_low);
    }
  }
  f.stopped = np.stopped;
}

/** Is a component of @p x inside the solid @p y? Components are of x's
 * faces joined by edges whose boxes all lie in y's box; one corner of each
 * is located. */
template <typename SX, typename SY> bool component_inside(const SX &x, const SY &y, uint32_t &located)
{
  using KX = std::remove_cvref_t<decltype(*x.set->k)>;
  const KX &k = *x.set->k;
  spatial::Box ybox;
  y.all_tris([&](const Tri &t) { ybox.add(t.box()); });
  if (ybox.empty()) {
    return false;
  }
  /* faces of x that may lie inside y's box: candidates if they do */
  litestl::util::Map<uint32_t, FaceInfo> cand;
  litestl::util::Vector<uint32_t> cand_order;
  x.faces_in(ybox, [&](uint32_t f, const FaceInfo &fi) {
    if (ybox.contains(fi.box)) {
      cand.add(f, fi);
      cand_order.append(f);
    }
  });
  if (cand_order.isEmpty()) {
    return false;
  }
  SideWinding<double> w;
  bool built = false;
  litestl::util::Set<uint32_t> seen;
  litestl::util::Vector<uint32_t> stack;
  for (const uint32_t root : cand_order) {
    if (seen.contains(root)) {
      continue;
    }
    /* the component through edges; inside y's box only if every face is */
    bool boxed = true;
    seen.add(root);
    stack.clear();
    stack.append(root);
    while (!stack.isEmpty()) {
      const uint32_t f = stack.pop_back();
      k.for_each_loop(FaceRef(f), [&](LoopRef l) {
        k.for_each_coedge(l, [&](CoedgeRef c) {
          k.for_each_radial(k.edge_of(c), [&](CoedgeRef rc) {
            const uint32_t g = k.face_of(rc).i;
            if (g == f || !x.set->has(g) || seen.contains(g)) {
              return;
            }
            if (!cand.contains(g)) {
              boxed = false;
              return;
            }
            seen.add(g);
            stack.append(g);
          });
        });
      });
    }
    if (!boxed) {
      continue;
    }
    if (!built) {
      y.all_tris([&](const Tri &t) {
        if (!geom::tri_meet_detail::collinear<double>(t.p[0], t.p[1], t.p[2])) {
          w.add_triangle(t.side, t.p[0], t.p[1], t.p[2]);
        }
      });
      w.finish();
      built = true;
    }
    located++;
    const WindingResult r = w.winding(cand.lookup(root).corner);
    if (r.status == WindingStatus::Ok && r.winding == 1) {
      return true;
    }
  }
  return false;
}

/** Search, meeting check and containment over sides @p a and @p b; fills
 * @p out but for the witness's frame and the status. */
template <typename SA, typename SB> Found run(const SA &a, const SB &b, const Ctx &cx, Clearance &out)
{
  Found f;
  search(a, b, cx, false, f);
  const bool closed = a.set->closed || b.set->closed;
  if (closed && !f.meeting && (f.stopped || f.cut_negative)) {
    Found m;
    search(a, b, cx, true, m);
    f.pairs += m.pairs;
    f.meet_tests += m.meet_tests;
    if (m.meeting) {
      f.meeting = true;
      f.best_high = std::min(f.best_high, m.best_high);
      f.wa = m.wa;
      f.wb = m.wb;
      f.cp = m.cp;
    }
  }
  bool inside = false;
  if (closed && !f.meeting) {
    inside = (b.set->closed && component_inside(a, b, out.located)) ||
             (a.set->closed && component_inside(b, a, out.located));
  }
  out.pairs = f.pairs;
  out.meet_tests = f.meet_tests;
  out.place_eps = std::max(a.eps, b.eps);
  out.status = inside ? ClearanceStatus::Inside : ClearanceStatus::Refused; /* the rest by the caller */
  return f;
}

inline ClearanceStatus status_of(bool inside, bool meeting, double low, double high, const Ctx &cx)
{
  if (inside) {
    return ClearanceStatus::Inside;
  }
  if (cx.opt.max_distance < INFINITY && low > cx.opt.max_distance) {
    return ClearanceStatus::Beyond;
  }
  if (cx.has_t) {
    if (high < cx.opt.threshold) {
      return ClearanceStatus::Under;
    }
    return low >= cx.opt.threshold ? ClearanceStatus::NotUnder : ClearanceStatus::Straddles;
  }
  if (meeting) {
    return ClearanceStatus::Meeting;
  }
  return low > 0 ? ClearanceStatus::Apart : ClearanceStatus::Contact;
}

/** A point where meeting triangles @p a and @p b meet, roughly (for
 * reporting): where an edge of one crosses the other's plane inside it, else
 * the nearer witness of @p cp. */
inline double3 meet_point(const Tri &a, const Tri &b, const geom::ClosestPair &cp)
{
  const Tri *t[2] = {&a, &b};
  for (int w = 0; w < 2; w++) {
    const Tri &s = *t[w], &o = *t[1 - w];
    for (int i = 0; i < 3; i++) {
      const double3 &s0 = s.p[i], &s1 = s.p[(i + 1) % 3];
      if (!geom::segment_triangle_meet<double>(s0, s1, o.p[0], o.p[1], o.p[2])) {
        continue;
      }
      const double3 n = (o.p[1] - o.p[0]).cross(o.p[2] - o.p[0]);
      const double d0 = n.dot(s0 - o.p[0]), d1 = n.dot(s1 - o.p[0]);
      if (d0 != d1) {
        const double u = std::clamp(d0 / (d0 - d1), 0.0, 1.0);
        return s0 + (s1 - s0) * u;
      }
    }
  }
  return cp.p;
}

/** The result from what run() found; @p to_common maps work-frame points
 * into the common frame. */
template <typename Map> void finish(const Found &f, const Ctx &cx, const Map &to_common, Clearance &out)
{
  const bool inside = out.status == ClearanceStatus::Inside;
  out.low = f.meeting ? 0.0 : std::max(0.0, f.low);
  out.high = f.best_high;
  out.gap_known = !(f.unknown_low <= f.best_high);
  if (f.best_high < INFINITY) {
    out.witness = true;
    if (f.meeting) {
      const double3 m = meet_point(f.wa, f.wb, f.cp);
      out.point_a = out.point_b = to_common(m);
      out.distance = 0;
    }
    else {
      out.point_a = to_common(f.cp.p);
      out.point_b = to_common(f.cp.q);
      const double3 d = out.point_a - out.point_b;
      out.distance = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    }
    out.face_a = FaceRef(f.wa.face());
    out.face_b = FaceRef(f.wb.face());
    out.tri_a = f.wa.tri;
    out.tri_b = f.wb.tri;
  }
  out.status = status_of(inside, f.meeting, out.low, out.high, cx);
}

/** The tree of @p set's complex: @p given if current, else @p own, built. */
template <geom::CoordType C> const FaceBvh<C> &tree_of(const SurfaceSet<C> &set, const FaceBvh<C> *given, FaceBvh<C> &own)
{
  if (given && given->current(*set.k)) {
    return *given;
  }
  own.build(*set.k, *set.tess);
  return own;
}

} // namespace clearance_detail

template <geom::CoordType CA, geom::CoordType CB>
Clearance clearance(const SurfaceSet<CA> &a, const Placement &pa, const SurfaceSet<CB> &b, const Placement &pb,
                    const ClearanceOptions &opt, const FaceBvh<CA> *bvh_a, const FaceBvh<CB> *bvh_b)
{
  namespace d = clearance_detail;
  Clearance out;
  if (!a.ok() || !b.ok()) {
    out.refused_a = a.status;
    out.refused_b = b.status;
    return out;
  }
  d::Ctx cx;
  cx.opt = opt;
  cx.has_t = !std::isnan(opt.threshold);
  if (std::isnan(cx.opt.max_distance)) {
    cx.opt.max_distance = INFINITY;
  }
  bool same = false;
  if constexpr (std::is_same_v<CA, CB>) {
    same = a.k == b.k && pa == pb;
  }
  /* one complex, one placement: a shared face meets */
  if (same) {
    for (const uint32_t side : a.sides) {
      if (b.has(side / 2)) {
        const TessFace<CA> e = a.tess->face(side / 2);
        const litestl::math::double3 p = pa.apply(to_metres<CA>(*a.k, e.pts[e.tris[0][0]]));
        out.shared_face = true;
        out.witness = true;
        out.point_a = out.point_b = p;
        out.face_a = out.face_b = FaceRef(side / 2);
        out.tri_a = out.tri_b = 0;
        out.distance = out.low = out.high = 0;
        out.status = d::status_of(false, true, 0, 0, cx);
        return out;
      }
    }
  }
  const bool a_big = a.triangles >= b.triangles;
  const Placement &p_big = a_big ? pa : pb;
  const PlacementScale sc = placement_scale(p_big);
  PlaceMap map;
  bool work_local = false;
  if (sc.similarity) {
    if (same) {
      map = PlaceMap::own();
      work_local = true;
    }
    else {
      work_local = PlaceMap::local(a_big ? pb : pa, p_big, map);
    }
  }
  if (work_local) {
    cx.s_lo = sc.lo;
    cx.s_hi = sc.hi;
    const auto to_common = [&](const litestl::math::double3 &x) { return p_big.apply(x); };
    PlacedTree pt;
    if (a_big) {
      FaceBvh<CA> own;
      const d::BvhSide<CA> sa(a, d::tree_of(a, bvh_a, own));
      placed_triangles<CB>(b, map, pt);
      const d::PlacedSide<CB> sb(b, pt);
      const d::Found f = d::run(sa, sb, cx, out);
      d::finish(f, cx, to_common, out);
    }
    else {
      FaceBvh<CB> own;
      const d::BvhSide<CB> sb(b, d::tree_of(b, bvh_b, own));
      placed_triangles<CA>(a, map, pt);
      const d::PlacedSide<CA> sa(a, pt);
      const d::Found f = d::run(sa, sb, cx, out);
      d::finish(f, cx, to_common, out);
    }
    return out;
  }
  /* both into the common frame */
  PlacedTree ta, tb;
  placed_triangles<CA>(a, PlaceMap::common(pa), ta);
  placed_triangles<CB>(b, PlaceMap::common(pb), tb);
  const d::PlacedSide<CA> sa(a, ta);
  const d::PlacedSide<CB> sb(b, tb);
  const d::Found f = d::run(sa, sb, cx, out);
  d::finish(f, cx, [](const litestl::math::double3 &x) { return x; }, out);
  return out;
}

} // namespace ubertopo::topo
