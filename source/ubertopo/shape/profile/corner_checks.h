#pragma once

/* What the types `profile` and `section` share: the checks of corners that have keys, and the messages, which name the
 * corners by them. */

#include "ubertopo/proc/text/text.h"
#include "ubertopo/shape/profile/outline.h"

namespace ubertopo::shape {

/** The size of a coordinate, in metres. At this distance a double still has a thousandth of a step. */
inline constexpr double kMaxCoordinate = 0x1p26;

/** A corner as the checks see it. */
struct KeyedCorner {
  /** It points into the corner that it is made from. */
  std::string_view key;
  double x = 0, y = 0;
};

/** A coordinate in the one form that corners have: a size that the predicates take, and no -0. */
double plain_coordinate(double v);
/** Whether it is in that form. */
bool is_plain_coordinate(double v);

/** Whether there are at most @p most corners, each has its own key, which isn't empty, and no coordinate is beyond
 * kMaxCoordinate. If not, @p why says what is wrong. */
bool check_keys(const Vector<KeyedCorner> &corners, int most, proc::string &why);

/** `the side from "a" to "b" is 0.005 m long, which is less than 1 cm`. @p corners are those of @p outline, which has
 * the fault. */
proc::string outline_fault_text(const OutlineFault &fault, const Vector<KeyedCorner> &corners, const Outline &outline);

} // namespace ubertopo::shape
