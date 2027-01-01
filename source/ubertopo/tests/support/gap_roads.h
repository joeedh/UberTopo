#pragma once

/* Roads with gaps on a tile of 200 m, for the tests of corridor.fit, corridor.place and the ops that look at a
 * corridor. */

#include "small_roads.h"

namespace ubertopo::test {

/** The road of straight(), 3 m above level ground, with two gaps. Its cross section is the same everywhere. */
inline RoadCase straight_with_gaps(const GapsOf &gaps = {{"river", 100, 124}, {"path", 180, 190}})
{
  RoadCase c = straight(13);
  c.fit.gaps = gaps;
  return c;
}

/* Two rivers, 3 m and 2.5 m deep, that flow from the north to the south. */
inline Heights two_rivers()
{
  return Heights(61, 61, [](int row, int column) {
    const double x = 5.0 * (column - 30), y = 5.0 * (row - 30);
    const auto bed = [](double t) { return std::fabs(t) < 1 ? 1 - t * t : 0; };
    return 100 + 0.01 * y - 3 * bed((x + 20 - 0.2 * (y + 30)) / 20) - 2.5 * bed((x - 75) / 18);
  });
}
/** A road over both of them, whose bends have gaps. The first gap has the middle of its bend in it. */
inline RoadCase over_rivers(const std::optional<GapsOf> &gaps = GapsOf{{"river", 118, 150}, {"brook", 235, 262}})
{
  RoadCase c;
  c.ground = two_rivers();
  c.points = {{"a", -160, -30}, {"b", -20, -30, 80, 0}, {"c", 60, 50, 70, 0}, {"d", 170, 50}};
  c.heights = {{0, 101.5}, {150, 102.2}, {SecondLine(c.points).length, 101.4}};
  c.fit.gaps = gaps;
  return c;
}

} // namespace ubertopo::test
