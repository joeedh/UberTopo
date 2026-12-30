#include "ubertopo/gen/road/mouth/road_mouth.h"

#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/gen/road/mouth/find_mouth.h"

namespace ubertopo::road {

using namespace proc;

void road_mouth(OpCall &call)
{
  constexpr int kLanes = 0, kRoad = 1, kDrive = 2, kWidth = 3, kRadius = 4, kRadiusAfter = 5, kDepth = 6,
                kApronLength = 7, kLane = 8;
  constexpr double kLeastRadius = 0.5, kMostRadius = 1000;
  if (!check_number(call, kWidth, "the width of the drive", kLeastDrive, kMostDrive, " m") ||
      !check_number(call, kRadius, "the radius", kLeastRadius, kMostRadius, " m") ||
      (call.number(kRadiusAfter) != 0 &&
       !check_number(call, kRadiusAfter, "the radius_after, if it isn't 0,", kLeastRadius, kMostRadius, " m")) ||
      !check_number(call, kDepth, "the depth", 0, kMostWidth, " m") ||
      !check_number(call, kApronLength, "the apron_length", kLeastApron, kMostApron, " m"))
  {
    return;
  }
  MouthSettings settings;
  settings.width = call.number(kWidth);
  settings.radius_before = call.number(kRadius);
  settings.radius_after = call.number(kRadiusAfter) != 0 ? call.number(kRadiusAfter) : settings.radius_before;
  settings.depth = call.number(kDepth);
  settings.apron_length = call.number(kApronLength);
  settings.lane = call.input(kLane).value().s;
  FoundMouth found;
  MouthFault fault;
  if (!find_mouth(call.object<Lanes>(kLanes), call.object<shape::Path>(kRoad), call.object<shape::Path>(kDrive),
                  settings, found, fault))
  {
    /* by MouthFault::About */
    constexpr int kInputs[] = {kLanes, kRoad, kDrive, kDepth, kApronLength, kLane};
    return call.fail(op_says(call) + fault.text, kInputs[int(fault.about)]);
  }
  if (string why; !check_mouth(found.mouth, why)) {
    return call.fail(op_says(call) + why, kDrive);
  }
  call.give(0, make_object(std::move(found.lanes)));
  call.give(1, make_object(std::move(found.mouth)));
  call.give(2, std::move(found.line));
  call.give(3, std::move(found.drive));
}

} // namespace ubertopo::road
