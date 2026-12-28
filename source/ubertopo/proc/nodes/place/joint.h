#pragma once

/* Joints: a part that is attached to a connector can turn about it or slide along it
 * (docs/plans/2026-12-28-small-site/ops.md, "place.joint"). Here are the kinds, the limits of a value, and the one
 * function that calculates where an attached part stands. The ops are in place_mate.cc. */

#include "ubertopo/proc/nodes/place/placement.h"

namespace ubertopo::proc {

/** What the column `mate` says. A part in a table without that column is fastened. */
enum class JointKind : uint8_t {
  /** The part can't move. The other columns of the joint mean nothing in such a row. */
  Fastened,
  /** It turns about the z direction of the parent's connector. The value is in degrees. */
  Revolute,
  /** It slides along that direction. The value is in metres. */
  Slider,
};
inline constexpr const char *kJointKinds[] = {"fastened", "revolute", "slider"};
/** The kind with that name. False if there is none. */
bool joint_kind(std::string_view text, JointKind &out);

/** The joint of a row. */
struct Joint {
  JointKind kind = JointKind::Fastened;
  double value = 0;
  /** The limits, which are allowed themselves. */
  double least = 0, most = 0;
};
/** The joint of a row of checked placements. It is fastened if they have no joints. */
Joint joint_in(const Placements &items, int row);

/** A value beyond a limit by at most this, in degrees or metres, becomes the limit: a calculated value can be rounded
 * that far. 100 * 1.1 is a little more than 110. */
inline constexpr double kJointSlack = 1e-9;

enum class JointFault : uint8_t {
  None,
  /** The least value is above the most. */
  NoRange,
  /** The value is beyond a limit, or isn't finite. */
  Beyond,
};
/** Whether the joint can have its value. If it is beyond a limit by at most kJointSlack, it becomes the limit. All
 * three numbers lose the sign of -0. A fastened part is never at fault. */
JointFault check_joint(Joint &joint);
/** For a message: `joint "left" has the value 120, but 0 to 110 degrees are allowed`. The name may be empty. */
void append_joint_fault(string &out, JointFault fault, const Joint &joint, std::string_view name);

/** What stands between a part and the frame of its parent. */
struct Attachment {
  /** The parent's connector and the part's own, both from Placements::own_connector(). */
  Frame there, own;
  /** Between the two connectors, in metres. */
  double gap = 0;
  /** Its value has to be finite. */
  Joint joint;
  bool parent_mirrored = false, mirrored = false;
};

/** The connector @p there with the gap and the joint: the part's connector is put there, turned round so that the two z
 * directions face each other. A positive angle turns the part counter-clockwise for someone who looks at the parent's
 * connector from outside. Whole quarter turns are exact, and a joint at 0 doesn't change a bit. */
Frame joint_connector(const Frame &there, double gap, const Joint &joint);
/** The frame of the part, if its parent has the frame @p parent. Everything that attaches parts uses this function, so
 * the results have the same bits. It may not be finite. */
Frame attached_frame(const Frame &parent, const Attachment &a);

} // namespace ubertopo::proc
