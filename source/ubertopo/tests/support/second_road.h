#pragma once

/* How far points are from a road with its slopes, by looking at many places of the corridor. The tests of
 * corridor.clearance compare it with the op. */

#include "query_points.h"

namespace ubertopo::test {

/** The road in a second way: its line, the feet beside it and its two ends, looked at in places that are `gap` metres
 * apart. Everything it takes and gives is in metres. The corridor has to stay where it is. */
struct SecondRoad {
  const Corridor &c;
  RoadPlaces places;
  double lo, hi;
  std::vector<DenseLine> outline;
  /** A place of the line, and the direction there. */
  struct Look {
    Place2 at, along;
  };
  std::vector<Look> line;
  double gap = 0;

  explicit SecondRoad(const Corridor &corridor, double gap_wanted = 0.04)
      : c(corridor), places(corridor), lo(corridor.borders[0].offset.lo()), hi(corridor.borders[0].offset.hi())
  {
    for (const int side : {road::kRight, road::kLeft}) {
      const curves::Fn1D &foot = c.borders[c.foot(side)].offset;
      outline.emplace_back([this, &foot](double s) { return at(s, foot.eval(s)); }, lo, hi, gap_wanted / kStepSize);
    }
    for (const double end : {lo, hi}) {
      outline.emplace_back([this, end](double t) { return at(end, t); }, offset(road::kRight, end),
                           offset(road::kLeft, end), gap_wanted / kStepSize);
    }
    const int count = int((hi - lo) * kStepSize / gap_wanted);
    gap = (hi - lo) / count;
    for (int i = 0; i <= count; i++) {
      line.push_back(look(lo + gap * i));
    }
  }
  Place2 at(double s, double t) const
  {
    const Spot p = places.at(s, t);
    return {p.x, p.y};
  }
  double offset(int side, double s) const
  {
    return c.borders[c.foot(side)].offset.eval(s);
  }
  Look look(double s) const
  {
    const Place2 a = at(s, 0), b = at(s, -1 / kStepSize);
    /* a metre to the right, turned to the left */
    return {a, {-(b.y - a.y), b.x - a.x}};
  }
  static double ahead(const Look &l, Place2 p)
  {
    return (p.x - l.at.x) * l.along.x + (p.y - l.at.y) * l.along.y;
  }
  /** Calls f(s, t) for each place of the line that the point is straight beside. */
  template <typename F> void beside(Place2 p, F &&f) const
  {
    double before = ahead(line[0], p);
    for (size_t i = 1; i < line.size(); i++) {
      const double after = ahead(line[i], p);
      if (before >= 0 && after <= 0 && (before > 0 || after < 0)) {
        double from = lo + gap * double(i - 1), to = from + gap;
        for (int round = 0; round < 40; round++) {
          const double middle = (from + to) / 2;
          (ahead(look(middle), p) >= 0 ? from : to) = middle;
        }
        const Look l = look(from);
        f(from, ((p.y - l.at.y) * l.along.x - (p.x - l.at.x) * l.along.y) / kStepSize);
      }
      before = after;
    }
  }
  bool has(Place2 p) const
  {
    bool found = false;
    beside(p, [&](double s, double t) {
      found = found || (t >= offset(road::kRight, s) && t <= offset(road::kLeft, s));
    });
    return found;
  }
  double distance(Place2 p) const
  {
    if (has(p)) {
      return 0;
    }
    double least = INFINITY;
    for (const DenseLine &l : outline) {
      least = std::min(least, l.distance(p, 3 * kStepSize));
    }
    return least;
  }
  /** Straight across the road, from the foot. Returns infinity if the road never passes beside the point. */
  double across(Place2 p) const
  {
    double least = INFINITY;
    beside(p, [&](double s, double t) {
      least = std::min(least, std::max({t - offset(road::kLeft, s), offset(road::kRight, s) - t, 0.0}) * kStepSize);
    });
    return least;
  }
};

} // namespace ubertopo::test
