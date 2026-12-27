#pragma once

/* The value type `lanes`: the lanes and shoulders of a road, to the left and to the right of its line (docs/design/
 * procedural-terrain.md; plan 2026-12-25-terrain-and-road, stage 5). The op road.lane adds one. Lengths are in
 * metres. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::road {

using litestl::util::string;
using litestl::util::Vector;

inline constexpr const char *kLanesType = "lanes";
/** An enum: `left` or `right`. */
inline constexpr const char *kSideType = "road_side";
/** The list type of road.lane: a string `key`, and the floats `distance` and `width`. */
inline constexpr const char *kLaneWidthType = "lane_width";

/** Seen along the line. The numbers are part of the saved forms. */
enum RoadSide : int { kLeft = 0, kRight = 1 };
inline constexpr int kSides = 2;
inline constexpr const char *kSideNames[kSides] = {"left", "right"};
/** Offsets from the line are positive to the left. */
inline double sign_of(int side)
{
  return side == kLeft ? 1 : -1;
}

inline constexpr double kLeastWidth = 0.1, kMostWidth = 100;
/** Metres up for each metre outwards. */
inline constexpr double kMostCrossfall = 1;
/** On both sides together. */
inline constexpr int kMostLanes = 60;

struct LaneWidth {
  /** Along the line, from its first point. */
  double distance = 0, width = 0;
};

struct Lane {
  string key, lane_class, material;
  /** Metres up for each metre outwards: with -0.02 the water runs off to the side. */
  double crossfall = 0;
  /** At least one, with increasing distances. Between two of them the width changes smoothly from the one to the other
   * and is level at both. Before the first and behind the last it stays. */
  Vector<LaneWidth, 1> widths;
};

/** The value. It has at least one lane, and no ids. In which order lanes were added on the two sides makes no
 * difference. */
class Lanes : public proc::Object {
public:
  /** By RoadSide, each from the line outwards. */
  Vector<Lane> side[kSides];

  int size() const
  {
    return int(side[kLeft].size() + side[kRight].size());
  }
  const Lane *find(std::string_view key) const;
};

/** Whether a lane can be added to some others. If not, @p why has the reason. */
bool check_lane(const Lanes &others, const Lane &lane, string &why);

proc::TypeFns lanes_fns();

/** The function of the op road.lane. */
void road_lane(proc::OpCall &call);

} // namespace ubertopo::road
