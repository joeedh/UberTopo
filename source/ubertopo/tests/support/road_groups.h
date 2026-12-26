#pragma once

/* The 540 random roads of the experiment P5 (docs/plans/2026-12-25-terrain-and-road/proof.md), in groups. */

#include "random_roads.h"

namespace ubertopo::test {

struct RoadGroup {
  const char *name;
  RandomRoads roads;
  int count;
  /** The share that has to be fitted and placed, or 0. */
  double share;
  /** Every so many roads, one gets the full check once it is placed. */
  int checks = 5;
};
inline const RoadGroup kRoadGroups[] = {
    {"smooth 5%", {RoadKind::Smooth, GroundKind::Smooth, 0.05}, 60, 0.95},
    {"smooth 10%", {RoadKind::Smooth, GroundKind::Smooth, 0.1}, 100, 0.95},
    {"smooth 20%", {RoadKind::Smooth, GroundKind::Smooth, 0.2}, 60, 0.9},
    {"cuts a corner", {RoadKind::CutsCorner}, 30, 0},
    {"over a corner", {RoadKind::OverCorner}, 30, 0},
    {"along an edge", {RoadKind::AlongEdge}, 30, 0},
    {"both ends on one edge", {RoadKind::BothEnds}, 30, 0},
    {"touching bends", {RoadKind::Touching}, 40, 0.9},
    {"hairpins", {RoadKind::Hairpins, GroundKind::Smooth, 0.1, 15, 80}, 40, 0, 1},
    {"terraces", {RoadKind::Smooth, GroundKind::Terraces}, 40, 0.9},
    {"banks", {RoadKind::Smooth, GroundKind::Banks}, 40, 0.9},
    {"noise", {RoadKind::Smooth, GroundKind::Noise}, 40, 0.9, 14},
};

} // namespace ubertopo::test
