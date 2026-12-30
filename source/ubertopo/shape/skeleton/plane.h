#pragma once

/* Points and directions in the plane, for the files of shape/skeleton/. Only + - * / and sqrt, so that every platform
 * gets the same bits. */

#include <cmath>

namespace ubertopo::shape {

struct PlaneVector {
  double x = 0, y = 0;
};

inline PlaneVector operator+(PlaneVector a, PlaneVector b)
{
  return {a.x + b.x, a.y + b.y};
}
inline PlaneVector operator-(PlaneVector a, PlaneVector b)
{
  return {a.x - b.x, a.y - b.y};
}
inline PlaneVector operator*(PlaneVector a, double s)
{
  return {a.x * s, a.y * s};
}
inline double dot(PlaneVector a, PlaneVector b)
{
  return a.x * b.x + a.y * b.y;
}
/** Above 0 if @p b points to the left of @p a. */
inline double cross(PlaneVector a, PlaneVector b)
{
  return a.x * b.y - a.y * b.x;
}
inline double length(PlaneVector a)
{
  return std::sqrt(dot(a, a));
}
/** A quarter turn to the left. */
inline PlaneVector left_of(PlaneVector a)
{
  return {-a.y, a.x};
}

} // namespace ubertopo::shape
