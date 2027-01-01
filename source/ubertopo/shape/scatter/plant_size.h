#pragma once

/* What the record of a stand needs of a plant's body: its height and its crown
 * (docs/plans/2026-12-27-vegetation-stand/ops.md, "Numbers of a stand").
 *
 * Heights are along the body's own z axis and count from its origin, which is where a placement puts it. Only flat faces
 * are measured. A face whose corners aren't quite in one plane counts as the triangles that it is drawn with. */

#include "ubertopo/shape/body/body.h"

#include <string_view>

namespace ubertopo::shape {

/** In metres. */
struct PlantSize {
  /** Of the highest point. Below 0 if the whole body is below its origin. */
  double height = 0;
  /** Of the lowest point of the crown's faces. Without a crown it is the height. */
  double crown_base = 0;
  /** The greatest level distance of a crown's face from the z axis. Without a crown it is 0. */
  double crown_radius = 0;
};

/** The crown are the faces with the class @p crown. The body may be open. False, with a reason, if a face is curved. */
bool measure_plant(const Body &body, std::string_view crown, PlantSize &out, string &why);

/** How much of a body's crown is below a height. The crown is everything that the body encloses above the lowest point of
 * the faces with the class @p crown, so the trunk inside it counts, and rooms inside the body too.
 *
 * Between two heights of corners the cross-section is a quadratic function of the height, so the volume is a cubic one.
 * Its numbers are found once, and then a height costs a search and a few multiplications. */
class CrownVolume {
public:
  struct Piece {
    /** Where it begins, in metres. */
    double from = 0;
    /** The volume below z is c[0] + c[1] t + c[2] t^2 + c[3] t^3 with t = z - from. */
    double c[4] = {0, 0, 0, 0};
  };

  /** False, with a reason, if a face is curved, or if there is a crown and the body isn't closed. */
  static bool measure(const Body &body, std::string_view crown, CrownVolume &out, string &why);

  /** All its numbers, to be kept and given to from_numbers(). */
  Vector<double, 1> numbers() const;
  static CrownVolume from_numbers(const Vector<double, 1> &numbers);

  /** PlantSize::height. */
  double height() const
  {
    return height_;
  }
  bool has_crown() const
  {
    return pieces_.size() > 0;
  }
  /** Where the crown begins and ends. Only if has_crown(). */
  double base() const
  {
    return pieces_[0].from;
  }
  double top() const
  {
    return pieces_[pieces_.size() - 1].from;
  }
  /** In m^3. */
  double volume() const
  {
    return has_crown() ? pieces_[pieces_.size() - 1].c[0] : 0;
  }
  /** Of the part below @p z. @p piece is where the search begins, 0 at first: give it again for a @p z that isn't
   * lower. */
  double below(double z, int &piece) const
  {
    if (!has_crown() || z <= base()) {
      return 0;
    }
    if (z >= top()) {
      return volume();
    }
    while (pieces_[piece + 1].from <= z) {
      piece++;
    }
    const Piece &p = pieces_[piece];
    const double t = z - p.from;
    return p.c[0] + t * (p.c[1] + t * (p.c[2] + t * p.c[3]));
  }

private:
  double height_ = 0;
  /* Ordered bottom to top. The last entry starts at the top and holds only the total volume. */
  Vector<Piece, 1> pieces_;
};

} // namespace ubertopo::shape
