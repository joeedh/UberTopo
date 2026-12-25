#pragma once

/* overlap()'s ball (plan 2026-12-24-overlap, "Method", 4): from a point inside two solids, a centre that moves away
 * from what is nearest while the ball round it grows. Only overlap.cc includes this. */

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ubertopo/topo/query/nearest.h"
#include "ubertopo/topo/query/overlap.h"
#include "ubertopo/topo/query/overlap_section.h"

namespace ubertopo::topo::overlap_detail {

/** A PlacedSolid as nearest_in() reads it. */
struct BallSide {
  const PlacedSolid *s = nullptr;
  double eps = 0; /* the tolerance covers the placement's rounding */
  spatial::BoxTreeSource src;

  explicit BallSide(const PlacedSolid &x) : s(&x)
  {
    src.tree = &x.tree;
  }
  template <typename Fn> void tris(const spatial::NearItem &leaf, Fn &&fn) const
  {
    const auto order = s->tree.order();
    for (uint32_t i = leaf.ref; i < leaf.ref + leaf.count; i++) {
      const PlacedSolid::Tri &t = s->tris[int(order[i])];
      sides::Tri x;
      x.p[0] = t.p[0];
      x.p[1] = t.p[1];
      x.p[2] = t.p[2];
      x.tri = order[i];
      fn(x);
    }
  }
};

struct Ball {
  double3 centre;
  double radius = 0; /* certified: no triangle of either solid is nearer, and the centre is in both */
  double reach = 0;  /* the radius as computed, which rounding can leave uncertified; 0 if the centre isn't in both */
};

class Grower {
public:
  Grower(const PlacedSolid &a, const PlacedSolid &b) : a_(a), b_(b)
  {
  }

  /** The ball grown from @p at until its radius is over @p enough, or it is unlikely to reach @p need. The steps go by the distances as computed; only
   * the last ball is certified. */
  Ball grow(const double3 &at, double enough, double need = 0)
  {
    contacts_ = 0;
    high_[0] = high_[1] = INFINITY;
    Ball best;
    best.centre = at;
    best.reach = measure(at, 0, best.radius);
    double high[2] = {high_[0], high_[1]}; /* at best.centre */
    double step = best.reach;
    for (int i = 0; i < kSteps && best.reach > 0 && !(best.radius > enough); i++) {
      /* the last: the ball gains at most a step's length each time, so this one won't get wide enough soon */
      if (step < best.reach * 1e-3 || best.reach + 4 * step < need) {
        break;
      }
      double3 dir;
      if (!away(best.centre, best.reach + step, dir)) {
        step /= 2;
        continue;
      }
      const double3 c = best.centre + dir * step;
      double low = 0, r = 0;
      /* a step within the ball passes no surface; between shallow faces it has to be longer */
      if (step < best.reach * 0.999 || inside(c)) {
        r = measure(c, step, low);
      }
      if (r > best.reach) {
        best.centre = c;
        best.reach = r;
        best.radius = low;
        high[0] = high_[0], high[1] = high_[1];
        step *= 2;
      }
      else {
        high_[0] = high[0], high_[1] = high[1];
        step /= 2;
      }
    }
    if (best.reach > 0 && !inside(best.centre)) {
      best.radius = best.reach = 0;
    }
    best.radius = std::max(best.radius, 0.0);
    return best;
  }

  /** What the balls cost so far, in the unit of OverlapOptions::max_work. */
  uint64_t work() const
  {
    return work_;
  }

private:
  static constexpr int kContacts = 8;
  static constexpr int kSteps = 128;
  /** What a search of one tree costs besides the triangles it measures. */
  static constexpr uint64_t kSearch = 16;

  bool inside(const double3 &c)
  {
    work_ += 2 * kSearch;
    return a_.s->winding(c) > 0 && b_.s->winding(c) > 0;
  }

  /** The distance from @p c to both boundaries, and in @p low its lower bound; remembers the nearest triangles. high_
   * holds upper bounds at a point @p moved away, which bound the search, and then those at c. */
  double measure(const double3 &c, double moved, double &low)
  {
    low = INFINITY;
    double distance = INFINITY;
    for (int i = 0; i < 2; i++) {
      const double most = (high_[i] + moved) * (1 + 0x1p-40);
      const NearestPoint p = nearest_in(i ? b_ : a_, c, std::min(most, i ? high_[0] : INFINITY),
                                        [](const sides::Tri &) { return true; });
      work_ += p.triangles + kSearch;
      high_[i] = p.found ? p.high : most;
      low = std::min(low, p.low);
      distance = std::min(distance, p.found ? p.distance : most);
      if (p.found) {
        remember({i, p.tri});
      }
    }
    return distance;
  }

  struct Contact {
    int solid;
    uint32_t tri;
  };
  void remember(const Contact &x)
  {
    for (int i = 0; i < std::min(contacts_, kContacts); i++) {
      if (contact_[i].solid == x.solid && contact_[i].tri == x.tri) {
        return;
      }
    }
    contact_[contacts_++ % kContacts] = x;
  }

  /** The direction away from every remembered triangle within @p reach of @p c: the point nearest to 0 of the hull of
   * the unit vectors from them (Frank and Wolfe). Measured again from c, as between shallow faces a direction a little
   * off is a wrong one. False if they hold the centre from all sides. */
  bool away(const double3 &c, double reach, double3 &dir)
  {
    double3 g[kContacts];
    int n = 0;
    for (int i = 0; i < std::min(contacts_, kContacts); i++) {
      const PlacedSolid::Tri &t = (contact_[i].solid ? b_ : a_).s->tris[int(contact_[i].tri)];
      const geom::ClosestPair p = geom::point_triangle(c, t.p[0], t.p[1], t.p[2]);
      if (p.d > 0 && p.d <= reach) {
        g[n++] = (c - p.q) * (1 / p.d);
      }
    }
    work_ += 1;
    if (n == 0) {
      return false;
    }
    double3 x = g[0];
    for (int it = 0; it < 24; it++) {
      int least = 0;
      for (int i = 1; i < n; i++) {
        if (g[i].dot(x) < g[least].dot(x)) {
          least = i;
        }
      }
      const double3 d = g[least] - x;
      const double dd = d.dot(d), gap = -x.dot(d);
      if (!(gap > 1e-6 * x.dot(x)) || !(dd > 0)) {
        break;
      }
      x = x + d * std::min(1.0, gap / dd);
    }
    const double l = length(x);
    if (!(l > 1e-4)) {
      return false;
    }
    dir = x * (1 / l);
    return true;
  }

  BallSide a_, b_;
  Contact contact_[kContacts];
  int contacts_ = 0; /* ever remembered */
  double high_[2] = {};
  uint64_t work_ = 0;
};

} // namespace ubertopo::topo::overlap_detail
