/* The arithmetic of attached parts. It is exact, as that of frame.h is. */

#include "ubertopo/proc/nodes/place/joint.h"

#include <cmath>
#include <iterator>

namespace ubertopo::proc {

bool joint_kind(std::string_view text, JointKind &out)
{
  for (int i = 0; i < int(std::size(kJointKinds)); i++) {
    if (text == kJointKinds[i]) {
      out = JointKind(i);
      return true;
    }
  }
  return false;
}

Joint joint_in(const Placements &items, int row)
{
  Joint out;
  if (items.mate) {
    joint_kind(items.mate->text(row), out.kind); /* read_placements() checked it */
    out.value = items.mate_value->number(row);
    out.least = items.mate_min->number(row);
    out.most = items.mate_max->number(row);
  }
  return out;
}

JointFault check_joint(Joint &joint)
{
  if (joint.kind == JointKind::Fastened) {
    return JointFault::None;
  }
  for (double *v : {&joint.value, &joint.least, &joint.most}) {
    *v += 0.0;
  }
  /* The comparisons are written so that a NaN is a fault. */
  if (!(joint.least <= joint.most)) {
    return JointFault::NoRange;
  }
  if (joint.value > joint.most && joint.value - joint.most <= kJointSlack) {
    joint.value = joint.most;
  }
  if (joint.value < joint.least && joint.least - joint.value <= kJointSlack) {
    joint.value = joint.least;
  }
  const bool is_allowed = joint.value >= joint.least && joint.value <= joint.most && std::isfinite(joint.value);
  return is_allowed ? JointFault::None : JointFault::Beyond;
}

void append_joint_fault(string &out, JointFault fault, const Joint &joint, std::string_view name)
{
  append(out, "joint ");
  if (!name.empty()) {
    append_excerpt(out, name);
    append(out, " ");
  }
  if (fault == JointFault::NoRange) {
    append(out, "has the least value ");
    append_float(out, joint.least);
    append(out, " and the most value ");
    append_float(out, joint.most);
    append(out, ", but the least can't be above the most");
    return;
  }
  append(out, "has the value ");
  append_float(out, joint.value);
  append(out, ", but ");
  append_float(out, joint.least);
  append(out, " to ");
  append_float(out, joint.most);
  append(out, joint.kind == JointKind::Revolute ? " degrees are allowed" : " m are allowed");
}

Frame joint_connector(const Frame &there, double gap, const Joint &joint)
{
  const Frame from = with_gap(there, gap);
  switch (joint.kind) {
  case JointKind::Fastened:
    break;
  case JointKind::Revolute:
    return compose(from, turned_by(joint.value));
  case JointKind::Slider:
    /* a second step, so that the value 0 leaves the bits as they are, whatever the gap is */
    return with_gap(from, joint.value);
  }
  return from;
}

Frame attached_frame(const Frame &parent, const Attachment &a)
{
  /* The half turn about x makes the z directions of the two connectors face each other. */
  Frame half_turn;
  half_turn.turn[0] = 0;
  half_turn.turn[1] = 1;
  const Frame there = compose(joint_connector(a.there, a.gap, a.joint), half_turn);
  const Frame target = compose(parent, a.parent_mirrored ? mirror_image(there) : there);
  return compose(target, inverse(a.mirrored ? mirror_image(a.own) : a.own));
}

} // namespace ubertopo::proc
