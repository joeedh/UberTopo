#pragma once

/* The graph data/proc/lake_and_river.* (docs/plans/2026-12-30-water/stage-4-example.md): a tile of 400 m with a lake, an
 * island, a river, a road that crosses the river on a dam, and trees that keep away from water and road. The text of its
 * values names the heights by their hash only, so they are made here. Its copy in data/proc/kept/ is smaller, and has its
 * heights in the text. */

#include "tile_bench.h"

#include <cmath>

namespace ubertopo::test {

/** The numbers of the nodes and outputs. The ground and the road have those of tile::Node. */
namespace lake {
enum Node {
  /** profile.make and its frame: the outline of the lake's basin, with the island as a hole. */
  kOutline = 12,
  kMiddle,
  /** terrain.basin. */
  kBasin = 18,
  /** place.points: a place in the water. curve.alignment: the river, the road. */
  kPlace,
  kRiver,
  kRoad,
  kFollow,
  /** The group `water`, and the dam under the road. */
  kWater,
  kDam,
  /** The groups for the places of the trees, those on dry ground, and the trees. */
  kPlaces = 71,
  kDry,
  kTrees,
};
/** The inputs of the groups. */
enum WaterInput { kLevel = 4, kRiverWidth, kBankSlope };
enum PlacesInput { kCount = 1, kSeed, kFrom, kTo, kRadius };
enum DryInput { kFromWater = 5, kFromRoad };
enum Output { kTile, kWaterBody, kTreeRows, kLakes };
constexpr int kSide = 221;
constexpr double kSpacing = 2;
} // namespace lake

/** The ground at a place in metres: a valley that falls from the western edge to a low place at (70, -30), with a few
 * bumps. In whole centimetres, and without a function of libm except sqrt and floor, which give the same bits
 * everywhere. */
inline double lake_height(double x, double y)
{
  /* a hump of the height 1 in each period */
  const auto wave = [](double at, double period) {
    const double p = at / period, t = p - std::floor(p);
    return 16 * t * t * (1 - t) * (1 - t);
  };
  constexpr double ax = 70, ay = -30, dx = -330, dy = 90, squared = dx * dx + dy * dy;
  double t = ((x - ax) * dx + (y - ay) * dy) / squared;
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  const double px = x - ax - t * dx, py = y - ay - t * dy;
  const double aside = std::sqrt(px * px + py * py), up = t * std::sqrt(squared);
  const double z = 40 + 0.012 * up + 0.045 * (std::sqrt(aside * aside + 3600) - 60) +
                   0.8 * wave(x + 230, 130) * wave(y + 260, 170) + 0.25 * wave(x + y + 500, 97);
  return double(int64_t(z * 100 + 0.5)) / 100;
}
/** The samples of lake_and_river, with the margin of 10 on each side. */
inline Heights lake_heights()
{
  constexpr int middle = lake::kSide / 2;
  return Heights(lake::kSide, lake::kSide, [](int row, int column) {
    return lake_height((column - middle) * lake::kSpacing, (row - middle) * lake::kSpacing);
  });
}

} // namespace ubertopo::test
