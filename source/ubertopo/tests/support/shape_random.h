#pragma once

/* Random numbers and random openings, for the tests that make thousands of buildings. */

#include "shape_openings.h"
#include "splitmix64.h"

namespace ubertopo::test {

class ShapeRandom {
public:
  explicit ShapeRandom(uint64_t seed) : rng_(seed)
  {
  }
  double unit()
  {
    return double(rng_.next() >> 11) * 0x1p-53;
  }
  double in(double low, double high)
  {
    return low + (high - low) * unit();
  }
  int below(int n)
  {
    return int(unit() * n);
  }
  bool chance(double p)
  {
    return unit() < p;
  }

private:
  litestl::test::SplitMix64 rng_;
};

/** Openings in some of the walls of the shape `s`. Most are in order, and some are too close to something. */
inline OpeningTable random_openings(ShapeRandom &r, const Shape &s, double wrong)
{
  OpeningTable out;
  out.kinds = r.chance(0.8);
  for (int face = 0; face < s.faces().size(); face++) {
    shape::WallFrame wall;
    /* rarely in a wall that has holes, and in the panes and reveals of a first call */
    const bool is_new = s.loops()->loops_of(face) == 1 && s.thickness(face) == 0 && s.face_class(face) != "reveal";
    const double chance = !is_new ? 0.03 : s.face_class(face) == "wall" ? 0.6 : 0.2;
    if (!r.chance(chance) || !shape::find_wall(s, face, wall)) {
      continue;
    }
    const double length = wall.length * shape::kStep, height = (wall.high - wall.low) * shape::kStep;
    const int bays = 1 + r.below(length > 6 ? 5 : 2);
    for (int bay = 0; bay < bays; bay++) {
      const double from = length * bay / bays + 0.0201, to = length * (bay + 1) / bays - 0.0201;
      if (to - from < 0.05 || height < 0.1) {
        continue;
      }
      double left = r.in(from, to - 0.02), right = r.in(left + 0.015, to);
      double low = r.chance(0.2) ? 0.02 : r.in(0.02, height * 0.6), high = r.in(low + 0.015, height - 0.02);
      if (r.chance(wrong)) {
        /* about 2 cm away from an edge, or anywhere */
        switch (r.below(4)) {
        case 0:
          left = r.in(-0.02, 0.05);
          break;
        case 1:
          high = height - r.in(-0.02, 0.05);
          break;
        case 2:
          low = r.in(-0.02, 0.05);
          break;
        default:
          left = r.in(0, length);
          right = left + r.in(0.02, length / 2);
        }
      }
      if (!(right - left > 0.011 && high - low > 0.011)) {
        continue;
      }
      out.rows.push_back({"", (left + right) / 2, low, right - left, high - low, r.chance(0.2) ? "door" : "",
                          r.chance(0.1), "", face});
    }
  }
  return out;
}

inline double random_depth(ShapeRandom &r)
{
  const double p = r.unit();
  return p < 0.2 ? 0 : p < 0.7 ? r.in(0.01, 0.3) : p < 0.95 ? r.in(0.3, 1.5) : r.in(1.5, 15);
}

} // namespace ubertopo::test
