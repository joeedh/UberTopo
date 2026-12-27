/* frame.fit: turns and moves a profile so that its longest side lies along x, and gives the frame that puts it back. */

#include "ubertopo/shape/profile/profile_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* The corner where the side that decides starts. Among the sides that are nearly as long as the longest it is the one
 * whose first corner has the smallest key, so noise in the coordinates can't turn a rectangle by half a turn. */
static int first_corner(const Profile &p)
{
  Vector<double> lengths;
  double longest = 0;
  for (int i = 0; i < p.start(1); i++) {
    const double x = p.x(p.next(i)) - p.x(i), y = p.y(p.next(i)) - p.y(i);
    lengths.append(std::sqrt(x * x + y * y));
    longest = std::max(longest, lengths.last());
  }
  int best = -1;
  for (int i = 0; i < p.start(1); i++) {
    if (longest - lengths[i] < kNearly && (best < 0 || p.key(i) < p.key(best))) {
      best = i;
    }
  }
  return best;
}

/* Gives values that are nearly equal one value, on both sides of 0 from there outwards. Values that are nearly 0 become
 * 0, and any other becomes the first value of its group, which is less than kNearly closer to 0. So none moves by
 * kNearly or more, however many lie close together. A group always starts after a gap of kNearly. */
static void join_nearly_equal(Vector<double> &values)
{
  Vector<int> order;
  for (int i = 0; i < int(values.size()); i++) {
    order.append(i);
  }
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    const double x = std::fabs(values[a]), y = std::fabs(values[b]);
    return x != y ? x < y : a < b;
  });
  double last[2] = {0, 0}; /* below 0 and above */
  for (const int i : order) {
    const double size = std::fabs(values[i]);
    double &same = last[values[i] > 0 ? 1 : 0];
    if (size - same >= kNearly) {
      same = size;
    }
    values[i] = values[i] > 0 ? same : 0 - same;
  }
}

void frame_fit(OpCall &call)
{
  const Profile &p = call.object<Profile>(0);
  const int first = first_corner(p), second = p.next(first);
  const double at[3] = {p.x(first), p.y(first), 0};
  const double along[3] = {p.x(second) - at[0], p.y(second) - at[1], 0}, up[3] = {0, 0, 1};
  Frame frame;
  const DirectionFault fault = frame_from_directions(at, along, up, frame);
  if (fault != DirectionFault::None) {
    /* no side of a profile has the length 0 */
    return call.fail(op_says(call) + direction_fault_text(fault));
  }
  const FrameMatrix m = matrix_of(frame);
  Vector<double> xs, ys;
  for (int i = 0; i < p.size(); i++) {
    const double x = p.x(i) - at[0], y = p.y(i) - at[1];
    xs.append(m.m[0][0] * x + m.m[1][0] * y);
    ys.append(m.m[0][1] * x + m.m[1][1] * y);
  }
  join_nearly_equal(xs);
  join_nearly_equal(ys);
  Vector<Corner> corners;
  for (int i = 0; i < p.size(); i++) {
    corners.append(Corner{make_string(p.key(i)), p.id(i), xs[i], ys[i], p.ring(i)});
  }
  /* no corner moves by more than a step, so what profile.make checked still holds */
  call.give(0, make_object(Profile(corners)));
  call.give(1, make_object(FrameValue(frame)));
}

} // namespace ubertopo::shape
