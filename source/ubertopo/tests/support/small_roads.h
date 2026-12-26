#pragma once

/* Roads on a tile of 200 m, for the tests of corridor.fit and corridor.place. */

#include "road_corridor.h"

namespace ubertopo::test {

/* All of these tiles are squares whose edges are 100 m from the middle, with 50 m of samples around them. */
inline constexpr double kHalf = 100;
inline Heights level(double z = 10)
{
  return Heights(61, 61, [z](int, int) { return z; });
}
/* Low hills, without a function of libm. */
inline Heights hills()
{
  return Heights(61, 61, [](int row, int column) {
    const auto wave = [](double t) { return 16 * t * t * (1 - t) * (1 - t); };
    return 100 + 5 * wave(double((column + 3) % 26) / 26) + 4 * wave(double((row + 9) % 31) / 31);
  });
}
/* Straight, 20 m north of the middle, at one height. The tile begins at the distance 50 m and ends at 250 m. */
inline RoadCase straight(double height, const Heights &ground = level())
{
  RoadCase c;
  c.ground = ground;
  c.points = {{"a", -150, 20}, {"b", 150, 20}};
  c.heights = {{0, height}, {300, height}};
  return c;
}
/* Two bends, over the hills. */
inline RoadCase curved()
{
  RoadCase c;
  c.ground = hills();
  c.points = {{"a", -160, -40}, {"b", -30, -30, 70, 20}, {"c", 50, 60, 60, 0}, {"d", 190, 50}};
  c.follow = 60;
  return c;
}
/* A corner of the tile lies in the road. */
inline RoadCase through_corner()
{
  RoadCase c = straight(10.4);
  c.points = {{"a", -160, -132}, {"b", 150, 60}};
  c.heights = {{0, 10.4}, {SecondLine(c.points).length, 10.4}};
  return c;
}

} // namespace ubertopo::test
