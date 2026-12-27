#pragma once

/** \file
 * The cuts of ops/bands.h as heights along their direction: which ones a call
 * asks for, and whether a corner lies on one. Included by bands.cc. */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "ubertopo/ops/bands.h"
#include "ubertopo/ops/bands_find.h"
#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/flat_enough.h"

namespace ubertopo::ops::bands_detail {

/** A number for a message. */
inline std::string number(double x)
{
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.6g", x == 0 ? 0.0 : x);
  return buf;
}

/** The direction, and the distance of a point along it. */
struct Along {
  double3 n{0, 0, 0}; /* a unit vector */
  int axis = -1;      /* the direction is this axis, up or down */

  /** False if @p d has no length. */
  bool set(const double d[3])
  {
    const double most = std::max({std::fabs(d[0]), std::fabs(d[1]), std::fabs(d[2])});
    if (!(most > 0) || !std::isfinite(most)) {
      return false;
    }
    int parts = 0;
    for (int i = 0; i < 3; i++) {
      n[i] = d[i] / most;
      parts += n[i] != 0;
      axis = n[i] != 0 ? i : axis;
    }
    axis = parts == 1 ? axis : -1;
    const double l = std::sqrt(dot(n, n));
    n = double3(n[0] / l, n[1] / l, n[2] / l);
    return true;
  }
  /** Exact if the direction is an axis. */
  double height(const double3 &p) const
  {
    return axis >= 0 ? n[axis] * p[axis] : dot(n, p);
  }
};

/** The cuts, from the lowest to the highest. */
class Planes {
public:
  std::vector<double> at;

  /** The cuts that @p cuts asks for on faces that reach from @p lo to @p hi and
   * whose coordinates are at most @p largest. Otherwise what is wrong. */
  template <geom::CoordType C>
  std::string set(const BandCuts &cuts, const Along &along, double lo, double hi, double largest)
  {
    const std::string reach = "along this direction the faces reach from " + number(lo) + " to " + number(hi);
    const double step = std::nextafter(largest, std::numeric_limits<double>::infinity()) - largest;
    if (!(hi - lo > kApart * step)) {
      return "these faces have no length along this direction";
    }
    double width = 0;
    if (cuts.count) {
      if (cuts.count > kMostCuts + 1) {
        return too_many();
      }
      const double from = cuts.from.value_or(lo), to = cuts.to.value_or(hi);
      if (cuts.from && cuts.to && !(from < to)) {
        return "`from` must be below `to`; for one cut use `at`";
      }
      width = (to - from) / cuts.count;
      const double near = std::fabs(width) / 1000;
      if (!(from >= lo - near) || !(from < hi)) {
        return "`from` is " + number(from) + ", but " + reach;
      }
      if (!(to <= hi + near) || !(to > lo)) {
        return "`to` is " + number(to) + ", but " + reach;
      }
      for (uint32_t i = 0; i <= cuts.count; i++) {
        const double p = i == cuts.count ? to : from + (to - from) * i / cuts.count;
        /* the ends of the faces need no cut */
        if ((i > 0 || p > lo + near) && (i < cuts.count || p < hi - near)) {
          at.push_back(p);
        }
      }
      if (at.empty()) {
        return "one band from end to end needs no cut; ask for more bands, or use `at` for one cut";
      }
    }
    else {
      at = cuts.at;
      std::sort(at.begin(), at.end());
      const double near = (hi - lo) / 1000;
      for (const double p : {at.front(), at.back()}) {
        if (!(p >= lo - near && p <= hi + near)) {
          return "a place in `at` is " + number(p) + ", but " + reach;
        }
      }
      width = hi - lo;
      for (size_t i = 1; i < at.size(); i++) {
        if (at[i] == at[i - 1]) {
          return "the place " + number(at[i]) + " is in `at` twice";
        }
        width = std::min(width, at[i] - at[i - 1]);
      }
    }
    if (at.size() > kMostCuts) {
      return too_many();
    }
    if constexpr (!topo::kFlatTolerance<C>) {
      hold<C>(along);
    }
    for (size_t i = 1; i < at.size(); i++) {
      if (!(at[i] - at[i - 1] > (topo::kFlatTolerance<C> ? kApart * step : 0))) {
        return "the cuts at " + number(at[i - 1]) + " and " + number(at[i]) +
               " are closer to each other than the coordinates' rounding allows";
      }
    }
    snap_ = topo::kFlatTolerance<C> ? std::max(kSnap * width, topo::kFlatSteps * step) : 0;
    return {};
  }

  /** 2 k + 1 on cut k, 2 k between the cuts k - 1 and k. */
  uint32_t level(double height) const
  {
    const size_t k = std::lower_bound(at.begin(), at.end(), height - snap_) - at.begin();
    return uint32_t(2 * k) + (k < at.size() && at[k] <= height + snap_ ? 1 : 0);
  }

private:
  /** A corner closer to a cut than this part of a band's width is on it. */
  static constexpr double kSnap = 1e-6;
  /** Cuts are at least this many rounding steps from each other. */
  static constexpr double kApart = 64;

  static std::string too_many()
  {
    return "more than " + std::to_string(kMostCuts) + " cuts in one call";
  }
  /** Moves the cuts, square to an axis, to where float or quantized coordinates can be. */
  template <geom::CoordType C> void hold(const Along &along)
  {
    for (double &p : at) {
      geom::Point<C> q;
      double3 x(0, 0, 0);
      x[along.axis] = p * along.n[along.axis];
      if (topo::round_point<C>(x, q)) {
        p = geom::to_double3<C>(q)[along.axis] * along.n[along.axis];
      }
    }
  }

  double snap_ = 0;
};

} // namespace ubertopo::ops::bands_detail
