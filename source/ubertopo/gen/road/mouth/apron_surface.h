#pragma once

/* The surface of the piece that closes the gap between the end of a drive's body and the edge of the widened lane
 * (docs/design/procedural-drive-joins-road.md). corridor.apron makes the piece, and terrain.level_mouth the ground
 * below it, both from this one function. Lengths are in metres.
 *
 * A place has the distance `u` from the end of the drive's body towards the road, and the offset `off` to the left.
 * Everything is made of + - * / and std::sqrt, so it has the same bits on every machine. */

#include "ubertopo/gen/road/mouth/mouth.h"
#include "ubertopo/shape/path/path.h"

namespace ubertopo::road {

class ApronSurface {
public:
  struct Point {
    double x = 0, y = 0;
  };

  /** @p drive is the line of the drive's body, on the ground. False, with a reason for the user, if it doesn't end
   * where the mouth needs it, or if the piece would be too steep. */
  static bool make(const Mouth &mouth, const shape::Path &drive, ApronSurface &out, string &why);

  double half_width() const
  {
    return half_width_;
  }
  /** The columns of the mouth. */
  int columns() const
  {
    return int(edge_.size()) - 1;
  }
  double offset(int column) const
  {
    return half_width_ * (2 * column - columns()) / columns();
  }
  /** How far the edge of the lane is from the end of the drive's body, at a column's side. */
  double edge(int column) const
  {
    return edge_[column].u;
  }
  /** The same at any offset. Beside the drive it is that of the nearest side. */
  double edge_at(double off) const
  {
    return at(off).u;
  }

  /** The height at a place. Behind the edge it goes on as the surface of the lane, and before the drive's end with the
   * drive's grade. Beside the drive it is that of the nearest side. */
  double height(double off, double u) const;
  /** The same for the ground. Beside the drive it goes on with the slope that the lane has there along the road, the
   * more the nearer the place is to the edge. */
  double ground_height(double off, double u) const;

  Point place(double off, double u) const
  {
    return {end_.x + toward_.x * u - toward_.y * off, end_.y + toward_.y * u + toward_.x * off};
  }
  void locate(double x, double y, double &off, double &u) const
  {
    const double dx = x - end_.x, dy = y - end_.y;
    u = dx * toward_.x + dy * toward_.y;
    off = dy * toward_.x - dx * toward_.y;
  }

private:
  /* A place on the edge: its distance, its height, and the slope of the lane in the direction of the drive. */
  struct Edge {
    double u = 0, z = 0, grade = 0;
  };
  Edge at(double off) const;
  bool check_steepness(string &why) const;

  Point end_, toward_;
  double half_width_ = 0, height_ = 0, grade_ = 0;
  /* The slope of the lane to the left, at the right side of the drive and at its left side. */
  double across_[2] = {0, 0};
  Vector<Edge> edge_;
};

} // namespace ubertopo::road
