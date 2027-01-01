#pragma once

/* What the ops on bridges and culverts share: which gaps of a corridor they are asked for, where a deck or a culvert is
 * cut into straight pieces, and whether something beside the road folds over itself in a bend. */

#include "ubertopo/gen/road/cross_section.h"
#include "ubertopo/proc/run/op_call.h"

#include <functional>

namespace ubertopo::road {

/** A gap that gets a bridge. */
struct BridgeGap {
  Gap gap;
  /** Its place among all gaps of the corridor, from 0. */
  int number = 0;

  /** In steps. */
  double length() const
  {
    return gap.to - gap.from;
  }
};

/** The gap with the name that the input @p name has, or all gaps if it is empty. The call fails, and the result is
 * false, if the corridor has no gap with this name. */
bool find_bridge_gaps(proc::OpCall &call, int name, const Corridor &corridor, Vector<BridgeGap> &out);

/** The call fails for @p input, as the corridor has no gap with the name @p wanted. The message names those it has. */
void fail_no_gap(proc::OpCall &call, int input, const Vector<Gap> &gaps, std::string_view wanted);

/** Points on a cut across the road at a place along it, in steps. They are always as many, and the surface between two
 * of them is straight. */
using SectionAt = std::function<Vector<SectionPoint>(double s)>;

/** Where something that follows the road through a gap is cut across: equal pieces along the line, from one end of the
 * gap to the other. In steps. Straight pieces between the cuts are nowhere more than 5 mm from the surface that
 * @p section gives, unless they would be shorter than 0.25 m. Each piece is compared with it at three places, and at
 * more if they would be farther apart than @p most_apart. */
Vector<double> straight_cuts(const Gap &gap, const SectionAt &section, double most_apart);

/** Where the deck in a gap is cut across: straight_cuts() of the lanes. corridor.edge has its points at
 * the same places, so its line lies on the deck. */
Vector<double> deck_cuts(const Corridor &corridor, const RoadFrame &frame, const Gap &gap);

/** Whether a line that runs @p beside metres outside the lanes, on @p side, always goes forward in the gap. In a bend it
 * doesn't if it is beyond the middle of the bend. Then the call fails for @p input. @p what is the start of the
 * message, such as `the raised edge`. */
bool check_beside_lanes(proc::OpCall &call, int input, const char *what, const Corridor &corridor,
                        const RoadFrame &frame, const Gap &gap, int side, double beside);

} // namespace ubertopo::road
