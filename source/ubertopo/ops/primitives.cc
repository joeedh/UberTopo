#include "ubertopo/ops/primitives.h"

#include <cmath>

namespace ubertopo::ops {

MeshArrays box_arrays(double sx, double sy, double sz)
{
  MeshArrays a;
  for (uint32_t i = 0; i < 8; i++) {
    a.positions.append((i & 1) ? sx : 0.0);
    a.positions.append((i >> 1 & 1) ? sy : 0.0);
    a.positions.append((i >> 2 & 1) ? sz : 0.0);
  }
  /* bottom, top, y = 0, y = sy, x = 0, x = sx */
  const uint32_t quads[24] = {0, 2, 3, 1, 4, 5, 7, 6, 0, 1, 5, 4, 2, 6, 7, 3, 0, 4, 6, 2, 1, 3, 7, 5};
  for (const uint32_t v : quads) {
    a.loops.append(v);
  }
  for (int f = 0; f < 6; f++) {
    a.loop_sizes.append(4);
  }
  return a;
}

MeshArrays prism_arrays(int sides, double radius, double height)
{
  MeshArrays a;
  const uint32_t n = uint32_t(sides);
  constexpr double kTau = 6.283185307179586476925286766559;
  for (uint32_t ring = 0; ring < 2; ring++) {
    for (uint32_t i = 0; i < n; i++) {
      const double t = kTau * double(i) / double(n);
      a.positions.append(radius * std::cos(t));
      a.positions.append(radius * std::sin(t));
      a.positions.append(ring ? height : 0.0);
    }
  }
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t j = (i + 1) % n;
    for (const uint32_t v : {i, j, j + n, i + n}) {
      a.loops.append(v);
    }
    a.loop_sizes.append(4);
  }
  for (uint32_t i = 0; i < n; i++) {
    a.loops.append(n - 1 - i); /* the bottom, clockwise seen from above */
  }
  a.loop_sizes.append(n);
  for (uint32_t i = 0; i < n; i++) {
    a.loops.append(n + i);
  }
  a.loop_sizes.append(n);
  return a;
}

} // namespace ubertopo::ops
