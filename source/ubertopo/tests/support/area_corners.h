#pragma once

/* Outlines of areas for the tests of the ops that scatter things in one or ask what is in one. */

#include "shape_bench.h"

#include <cmath>

namespace ubertopo::test {

using Corners = std::vector<CornerEntry>;

inline Corners box(double x0, double y0, double x1, double y1, int ring = 0)
{
  const std::string r = std::to_string(ring);
  return {{"a" + r, x0, y0, ring}, {"b" + r, x1, y0, ring}, {"c" + r, x1, y1, ring}, {"d" + r, x0, y1, ring}};
}
inline Corners with(Corners a, const Corners &hole)
{
  a.insert(a.end(), hole.begin(), hole.end());
  return a;
}
/** A star around (x, y), turned by @p turn, with or without a hole in its middle. */
inline Corners star(double x, double y, double radius, int corners, double turn, bool hole)
{
  Corners out;
  for (int i = 0; i < corners; i++) {
    const double a = turn + i * 6.283185307179586 / corners, r = i % 2 ? radius * 0.6 : radius;
    out.push_back({"s" + std::to_string(i), x + r * std::cos(a), y + r * std::sin(a)});
  }
  for (int i = 0; hole && i < 5; i++) {
    const double a = turn * 2 + i * 6.283185307179586 / 5;
    out.push_back({"h" + std::to_string(i), x + radius * 0.4 * std::cos(a), y + radius * 0.4 * std::sin(a), 1});
  }
  return out;
}

} // namespace ubertopo::test
