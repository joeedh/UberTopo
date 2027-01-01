#pragma once

/* Frames: where a part stands and how it is turned (docs/plans/2026-12-24-placement-record/frames.md). The
 * arithmetic, the value type `frame`, and the ops that make frames and take them apart.
 *
 * Everything here is made of + - * /, std::sqrt and, for turned_by(), std::fmod and detmath, in an order that is
 * written down, so the bits are the same on every machine. The 24 quarter turns, their products and their mirror images
 * are exact. */

#include "ubertopo/proc/nodes/columns/collection.h"

namespace ubertopo::proc {

inline constexpr const char *kFrameType = "frame";

/** Moves a point v to at + R(turn) v. The x direction is forward, y is left and z is up. */
struct Frame {
  /** In metres. */
  double at[3] = {0, 0, 0};
  /** A quaternion w, x, y, z whose length isn't 1: a quarter turn about x is (1, 1, 0, 0). Each is stored in one form:
   * the largest absolute value of the four is at least 1 and below 2, and the first nonzero one is positive. There is
   * no -0, in `at` either. So a quarter turn has the same bits however it was reached. Any other turn can have
   * quaternions of different lengths, whose hashes differ. */
  double turn[4] = {1, 0, 0, 0};
};

/** Three rows of four numbers. The columns are where the frame puts the x, y and z directions, and its position. */
struct FrameMatrix {
  double m[3][4];

  /** Where the point @p v goes. */
  void point(const double v[3], double out[3]) const;
};
/** Without a -0. */
FrameMatrix matrix_of(const Frame &f);

/** First @p b, then @p a. The position overflows if it is beyond the largest double: see is_finite(). */
Frame compose(const Frame &a, const Frame &b);
Frame inverse(const Frame &f);
/** The frame that does to the mirror image of a part what @p f does to the part. Left and right (y) are swapped. */
Frame mirror_image(const Frame &f);
/** An op has to check this for every frame it calculates. */
bool is_finite(const Frame &f);
/** Whether it is finite and written as Frame says. The functions here give no other finite frame. */
bool has_one_form(const Frame &f);

/** What is wrong with two directions. */
enum class DirectionFault : uint8_t {
  None,
  /** x is 0, infinite or NaN. */
  X,
  Z,
  /** Or so close to it that the turn would depend on rounding. */
  Parallel,
};
/** For a message: `the direction x is 0 or isn't finite`. */
const char *direction_fault_text(DirectionFault fault);
/** The frame whose z direction is @p z, and whose x direction is @p x without its part along z. The directions may have
 * any length. @p out is only set if nothing is wrong. */
DirectionFault frame_from_directions(const double at[3], const double x[3], const double z[3], Frame &out);
/** At the origin, with z up, and x turned to the left by twice the angle whose cosine and sine these are. They need not
 * have been scaled, but both may not be 0. */
Frame level_turn(double half_cos, double half_sin);
/** The same for an angle in degrees, which has to be finite. Multiples of 90 are exact, and any whole turns that are
 * added don't change the result. Sine and cosine come from detmath. */
Frame turned_by(double degrees);

/** The value of the type `frame`. */
class FrameValue : public Object {
public:
  explicit FrameValue(const Frame &f) : frame(f) {}
  const Frame frame;
};
/** It has no ids. */
TypeFns frame_fns();

/** To and from a column of frames. A cell has the numbers of `at`, then those of `turn`. */
void add_frame(CellsBuilder &cells, const Frame &f);
Frame frame_in(const Cells &cells, int row);

/** Adds the type `frame` and the ops frame.make, frame.split, column.frame and column.split_frame. The table needs the
 * type `column` first (add_collection_ops()). */
bool add_frame_ops(OpTable &table, string &why);

} // namespace ubertopo::proc
