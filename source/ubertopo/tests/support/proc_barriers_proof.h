#pragma once

/* The three proof graphs of plan 6 (docs/plans/2026-12-24-barriers-and-power-lines/proof.md): a power line, a fence
 * with a noise wall, and a line whose poles are joined into one body each. Their texts are data/proc/power_line.*,
 * barriers.* and joined_pole.*. Here are the numbers of the sockets and nodes, for the test that makes the graphs in
 * coredcc and for those that run the texts without. The table of ops is product_table() (proc_building_proof.h). */

#include "proc_building_proof.h"

namespace ubertopo::test {

/** Nodes in the root of all three graphs. The group that the proof is about is the node kGroupNode. */
enum SiteNode {
  /** curve.polyline: the path of the line or of the fence. */
  kPathNode = 51,
  /** curve.stations: where the poles stand. */
  kStationsNode = 52,
  /** The group `hills`, which gives each station a height of the ground. */
  kHillsNode = 53,
  /** The path of the noise wall, one that goes straight, and the switch between the two. */
  kWallPathNode = 54,
  kStraightPathNode = 55,
  kWallSwitchNode = 56,
  /** The group `noise_wall`. The fence is kGroupNode. */
  kWallNode = 102,
};
/** The input `spacing` of curve.stations, by its place, and `rise` of the group `hills`, by its id. */
constexpr int kSpacingInput = 1, kRiseInput = 2;

/** The inputs of the group `power_line`. */
enum LineInput {
  kLineStations = 1,
  /** A column with the height of the ground at each station. It can be left out. */
  kLineGround,
  kPoleHeight,
  kPoleRadius,
  kPoleSegments,
  kPoleMaterial,
  /** What some poles are made of, and how many there are of them for each other pole. */
  kOtherMaterial,
  kOtherShare,
  kPoleSeed,
  kArmWidth,
  kArmMaterial,
  kInsulatorMaterial,
  kSag,
  /** The length of span for which both sags hold. */
  kOfSpan,
  kWireRadius,
  kEarthSag,
  kEarthRadius,
  kWireMaterial,
};
/** The outputs of the power line's root. All are tables: rows with frames, and then instances. */
enum LineOutput { kStationRows, kPoleRows, kArmRows, kInsulatorRows, kConductorRows, kEarthRows };

/** The inputs of the group `fence`. */
enum FenceInput {
  kFenceCurve = 1,
  kFenceHeight,
  kPostSpacing,
  kPostRadius,
  kPorosity,
  kFenceMaterial,
  kPostMaterial,
};
/** The inputs of the group `noise_wall`. */
enum WallInput {
  kWallCurve = 1,
  kWallHeight,
  kThickness,
  /** Whether there is a coping. */
  kCoping,
  kCopingWidth,
  kNoiseMaterial,
  kCopingMaterial,
  kMarkerSpacing,
};
/** The outputs of the root of `barriers`: tables of instances. The joined one is fence, posts and wall in one body. */
enum BarrierOutput { kFenceRows, kPostRows, kWallRows, kMarkerRows, kJoinedRows, kJoinedBent };

/** The inputs of the group `joined_line`. */
enum JoinedInput {
  kJoinedStations = 1,
  kJoinedGround,
  kJoinedHeight,
  kJoinedRadius,
  kJoinedSegments,
  kJoinedArmWidth,
  kJoinedPoleMaterial,
  kJoinedArmMaterial,
  kJoinedInsulatorMaterial,
  /** Whether a metal cap lies on the top of the pole. */
  kJoinedCap,
  kJoinedSag,
  kJoinedOfSpan,
  kJoinedWireRadius,
  kJoinedEarthSag,
  kJoinedEarthRadius,
  kJoinedWireMaterial,
};
/** The outputs of the root of `joined_pole`. */
enum JoinedOutput { kJoinedStationRows, kJoinedPoleRows, kJoinedConductorRows, kJoinedEarthRows, kJoinedPoleBent };

/** What the files have. */
constexpr double kLineHeight = 9, kFencePorosity = 0.6;

/** The hashes of all outputs, a line for each: the text of power_line.expected.txt and the others. */
inline std::string output_hashes(const RunResult &r)
{
  std::string out;
  for (size_t i = 0; i < r.outputs.size(); i++) {
    out += "output " + std::to_string(i + 1) + " " + hash_text(r.outputs[i].content_hash()) + "\n";
  }
  return out;
}

} // namespace ubertopo::test
