#pragma once

/* Plan 7 has two proof graphs (docs/plans/2026-12-25-terrain-and-road/proof.md). One is a tile of ground with a road.
 * The other is the same tile with a power line, posts and a building beside the road. Their texts are
 * data/proc/terrain_road.* and road_side.*. The first one has two files of values, for a tile of 200 m and for one of 2
 * km. Here are the numbers of the nodes and outputs and the heights of the ground, for the test that makes the graphs
 * in coredcc and for those that run the texts without. The table of ops is product_table() (proc_building_proof.h). */

#include "proc_barriers_proof.h"
#include "terrain_ground.h"

namespace ubertopo::test {

/** What the root of both graphs has. An output and a node can't have the same number in a document. */
namespace tile {
enum Node {
  /** terrain.grid and terrain.body. */
  kGrid = 16,
  kGround,
  /** curve.alignment: the points of the road. */
  kLine = 21,
  /** ground.follow: the heights of the road from the ground. */
  kFollow,
  /** The rows of a table with heights, the group `grades` that calculates them, their distances, curve.profile. */
  kRows,
  kGrades,
  kDistances,
  kProfile,
  /** switch.curve. With `choice` the road follows the ground, and otherwise it has the heights of the table. */
  kCurve,
  /** road.lane, from the middle of the road outwards: the left lane, its shoulder, the right lane, its shoulder. */
  kLeft = 31,
  kLeftShoulder,
  kRight,
  kRightShoulder,
  /** corridor.fit and corridor.place. */
  kFit = 41,
  kPlaced,
  kPart,
  kFrame,
  kItems,
  /** Only in road_side: the path of the power line, its stations, ground.height for them, and the group. */
  kPolePath = 61,
  kPoleRows,
  kPoleGround,
  kPowerLine,
  /** The stations on the road's curve, and the posts on its two sides. */
  kPostRows = 71,
  kLeftPosts,
  kRightPosts,
  /** The corners of the building are the nodes 51 to 56. The group, its middle and the ground there, and where it
   * stands. */
  kBuilding = 81,
  kToMiddle,
  kMiddle,
  kMiddleGround,
  kStanding,
};
/** The inputs of the group `grades`: two grades that meet at a distance. */
enum Grades { kStations = 1, kStart, kFirstGrade, kChangeAt, kSecondGrade };
/** The inputs of the group `posts`. */
enum Posts { kPlaces = 1, kFrom, kTo, kSide, kUp, kHeight, kMaterial };
/** The outputs. The first four are those of terrain_road. */
enum Output {
  kTile,
  kFaces,
  kDeepestCut,
  kHighestFill,
  kPoles,
  kArms,
  kInsulators,
  kConductors,
  kEarthWires,
  kPostsLeft,
  kPostsRight,
  kHouse
};
} // namespace tile

/** Both tiles have a sample every 5 m, and 10 more on each side. */
constexpr double kTileSpacing = 5;
constexpr int kTileMargin = 10;
/** The sides of the tiles, in samples. */
constexpr int kSmallSide = 61, kLargeSide = 421;

/** From 0 up to 1 and back, without a function of libm, so that every compiler gives the same bits. */
inline double height_wave(int at, int period)
{
  const double t = double(at % period) / period;
  return 16 * t * t * (1 - t) * (1 - t);
}
/** Low hills for the tile of 200 m, rounded to 1 cm, which keeps the text of the values short. */
inline double small_height(int row, int column)
{
  const double z =
      100 + 5 * height_wave(column + 3, 26) + 4 * height_wave(row + 9, 31) + 1.5 * height_wave(2 * column + row, 37);
  return double(int64_t(z * 100 + 0.5)) / 100;
}
/** Smooth hills of 60 m for the tile of 2 km. Every sample gets one of 11 heights on top, so that two neighbours differ
 * by up to @p bump metres more. */
inline double large_height(int row, int column, double bump = 0)
{
  const double hills = 200 + 26 * height_wave(column + 60, 210) + 30 * height_wave(row + 100, 250) +
                       9 * height_wave(column + row, 113) + 4 * height_wave(2 * column + 900 - row, 97);
  return hills + bump * ((7 * column + 5 * row) % 11) / 7.0;
}
inline Heights small_heights()
{
  return Heights(kSmallSide, kSmallSide, small_height);
}
inline Heights large_heights(double bump = 0)
{
  return Heights(kLargeSide, kLargeSide, [bump](int row, int column) { return large_height(row, column, bump); });
}

} // namespace ubertopo::test
