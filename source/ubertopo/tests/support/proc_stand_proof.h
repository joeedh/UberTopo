#pragma once

/* The two proof graphs of plan 8 (docs/plans/2026-12-27-vegetation-stand/proof.md): a mixed stand of plants on a tile of
 * ground with a road, and a hedge along a curve with nest boxes. Their texts are data/proc/stand.* and hedge.*. The
 * stand has values for a tile of 600 m and for one of 2 km. Here are the numbers of the nodes and outputs. */

#include "proc_terrain_proof.h"

namespace ubertopo::test {

/** The root of `stand`. The ground and the road have the numbers of tile::Node. */
namespace stand {
enum Node {
  /** profile.make: the tile, the outline of the stand, the clearing. curve.polyline: the power line. */
  kTileArea = 51,
  kOutline,
  kClearing,
  kPowerLine,
  /** The group `species`, once for each of oak, pine and hazel. The last one has the table of all prototypes. */
  kOak = 91,
  kPine,
  kHazel,
  /** The groups `seedlings`, `placing`, `masks` and `record`. */
  kSeedlings = 101,
  kPlacing,
  kMasks,
  kRecord,
};
enum Output { kTile, kPlants, kStand, kSpecies, kLayers };
/** Of the table of prototypes. */
constexpr int kKinds = 9;
/** The side of the smaller tile, in samples. The larger one has kLargeSide. */
constexpr int kSide = 141;
} // namespace stand

/** The root of `hedge`. */
namespace hedge {
enum Node {
  kLine = 11,
  kStations,
  kSizes,
  kWithSizes,
  kFrames,
  kPlaces,
  kDirections,
  kTurned,
  kWithTurns,
  kOutline = 21,
  kNest,
  kPlant,
  kShrubs,
};
enum Output { kPlants, kBoxes };
} // namespace hedge

/** The hills of the tile of 2 km, from its south-west corner. */
inline Heights stand_heights()
{
  return Heights(stand::kSide, stand::kSide, [](int row, int column) { return large_height(row, column); });
}

} // namespace ubertopo::test
