/* corridor.edge: a line of straight pieces along one side of a deck, for a railing. */

#include "ubertopo/gen/road/bridge/bridge_gaps.h"
#include "ubertopo/gen/road/bridge/bridge_ops.h"
#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/shape/path/path.h"

namespace ubertopo::road {

using namespace proc;

void corridor_edge(OpCall &call)
{
  constexpr int kCorridor = 0, kGap = 1, kBeside = 2, kHeight = 3, kSide = 0 /* the parameter */;
  constexpr double kMost = 10;
  if (!check_number(call, kBeside, "the distance beside the lanes", -kMost, kMost, " m") ||
      !check_number(call, kHeight, "the height above the lanes", -kMost, kMost, " m"))
  {
    return;
  }
  if (view(call.input(kGap).value().s).empty()) {
    return call.fail(op_says(call) + "the name of the gap is empty", kGap);
  }
  const Corridor &corridor = call.object<Corridor>(kCorridor);
  Vector<BridgeGap> gaps;
  if (!find_bridge_gaps(call, kGap, corridor, gaps)) {
    return;
  }
  const Gap &gap = gaps[0].gap;
  const RoadFrame frame(corridor.line);
  const int side = int(call.param(kSide).i);
  const double beside = call.number(kBeside), height = call.number(kHeight);
  if (!check_beside_lanes(call, kBeside, "the line beside the lanes", corridor, frame, gap, side, beside)) {
    return;
  }
  const Border &edge = corridor.borders[corridor.edge(side)];
  Vector<shape::Waypoint> points;
  for (const double s : deck_cuts(corridor, frame, gap)) {
    constexpr double kMetre = terrain::kSteps;
    const Place at = frame.at(s).beside(edge.offset.eval(s) + sign_of(side) * beside * kMetre);
    shape::Waypoint point;
    append_int(point.key, int64_t(points.size()));
    point.id = call.make_id("point", view(point.key));
    point.x = at.x / kMetre;
    point.y = at.y / kMetre;
    point.z = edge.height.eval(s) / kMetre + height;
    points.append(std::move(point));
  }
  string why;
  ObjectPtr made = shape::make_path(std::move(points), false, why);
  if (!made) {
    return call.fail(op_says(call) + why, kCorridor);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::road
