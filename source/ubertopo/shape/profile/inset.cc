/* profile.inset: all sides of an outline moved inwards or outwards (docs/plans/2026-12-30-other-outlines.md). The
 * calculation is in shape/skeleton/, and the keys, ids and messages are here. */

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/profile/profile_ops.h"
#include "ubertopo/shape/skeleton/move_outline.h"
#include "ubertopo/shape/skeleton/skeleton.h"

#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* `profile.inset: the distance is 0.75 m, but ` */
static string distance_says(const OpCall &call, double distance)
{
  string out = op_says(call);
  append(out, "the distance is ");
  append_float(out, distance);
  append(out, " m, but ");
  return out;
}

static string fault_text(const OpCall &call, double distance, const MovedOutline &moved)
{
  string out = distance_says(call, distance);
  /* to a thousandth of a millimetre, as more digits would only show rounding */
  const double at = std::floor(moved.distance * 1e6 + 0.5) / 1e6;
  switch (moved.fault) {
  case MovedOutline::None:
    break;
  case MovedOutline::FallsApart:
    append(out, "at ");
    append_float(out, at);
    append(out, " m the outline falls apart, and a profile holds only one. Use a smaller distance");
    break;
  case MovedOutline::NothingLeft:
    append(out, "at ");
    append_float(out, at);
    append(out, " m nothing is left of the outline. Use a smaller distance");
    break;
  case MovedOutline::NoResult:
    append(out, "no result without faults was found. Use another distance, or an outline with fewer corners");
    break;
  }
  return out;
}

/* The corners with keys and ids. The first piece of a side has those of the side. The others get the key with a number
 * behind it, from 2 on, and leave out numbers that are in use. Their ids come from the side's id and that number. */
static Vector<Corner> named_corners(OpCall &call, const Profile &p, const MovedOutline &moved)
{
  const auto name = [](std::string_view key) { return ident::derive(ident::tag::ProcKey, key); };
  litestl::util::Set<PersistentId> used;
  for (int i = 0; i < p.size(); i++) {
    used.add(name(p.key(i)));
  }
  Vector<Corner> out;
  Vector<int> order;
  for (int ring = 0; ring + 1 < int(moved.starts.size()); ring++) {
    for (int i = moved.starts[ring]; i < moved.starts[ring + 1]; i++) {
      order.append(i);
      out.append(Corner{string(), PersistentId(), moved.corners[i].at[0], moved.corners[i].at[1], ring});
    }
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    const MovedCorner &c = moved.corners[a], &d = moved.corners[b];
    return c.side != d.side ? c.side < d.side : c.piece != d.piece ? c.piece < d.piece : a < b;
  });
  int side = -1;
  int64_t number = 1;
  for (const int i : order) {
    if (moved.corners[i].side != side) {
      side = moved.corners[i].side;
      number = 1;
      out[i].key = make_string(p.key(side));
      out[i].id = p.id(side);
      continue;
    }
    do {
      number++;
      out[i].key = make_string(p.key(side));
      append(out[i].key, ":");
      append_int(out[i].key, number);
    } while (!used.add(name(view(out[i].key))));
    out[i].id = call.make_id(p.id(side), number);
  }
  return out;
}

void profile_inset(OpCall &call)
{
  constexpr int kProfile = 0, kDistance = 1;
  const Profile &p = call.object<Profile>(kProfile);
  const double distance = call.number(kDistance);
  if (p.size() > kMaxSkeletonCorners) {
    string message = distance_says(call, distance);
    append(message, "the outline has ");
    append_int(message, p.size());
    append(message, " corners, and only ");
    append_int(message, kMaxSkeletonCorners);
    append(message, " are allowed");
    return call.fail(std::move(message), kProfile);
  }
  if (distance < -kMaxCoordinate) {
    return call.fail(distance_says(call, distance) + "outwards 67108864 m are the most", kDistance);
  }
  if (distance == 0) {
    return call.give(0, call.input(kProfile).shared_object());
  }
  Outline outline;
  for (int i = 0; i < p.size(); i++) {
    outline.points.append(OutlinePoint(p.x(i), p.y(i), 0));
  }
  for (int ring = 0; ring <= p.rings(); ring++) {
    outline.starts.append(p.start(ring));
  }
  const MovedOutline moved = move_outline(outline, distance);
  if (moved.fault != MovedOutline::None) {
    return call.fail(fault_text(call, distance, moved));
  }
  string why;
  ObjectPtr made = make_profile(named_corners(call, p, moved), why);
  if (!made) {
    return call.fail(distance_says(call, distance) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::shape
