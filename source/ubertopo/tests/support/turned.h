#pragma once

/* Meshes turned by their corners, for the tests of faces that are flat except for rounding (topo/flat_enough.h). No coredcc. */

#include <cmath>
#include <random>
#include <vector>

#include "face_lists.h"

namespace ops_test {

/* a turn by @p degrees round the axis @p along, which goes through the origin, and then a move by @p shift */
struct Turn {
  double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  V3 shift{0, 0, 0};

  Turn() = default;
  Turn(const V3 &along, double degrees, const V3 &by = {0, 0, 0}) : shift(by)
  {
    const double l = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
    const double x = along[0] / l, y = along[1] / l, z = along[2] / l;
    const double a = degrees * 3.14159265358979323846 / 180, c = std::cos(a), s = std::sin(a), t = 1 - c;
    const double r[3][3] = {{t * x * x + c, t * x * y - s * z, t * x * z + s * y},
                            {t * x * y + s * z, t * y * y + c, t * y * z - s * x},
                            {t * x * z - s * y, t * y * z + s * x, t * z * z + c}};
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < 3; j++) {
        m[i][j] = r[i][j];
      }
    }
  }
  V3 operator()(const V3 &p) const
  {
    V3 out;
    for (int i = 0; i < 3; i++) {
      out[i] = m[i][0] * p[0] + m[i][1] * p[1] + m[i][2] * p[2] + shift[i];
    }
    return out;
  }
  Lists operator()(Lists l) const
  {
    for (V3 &p : l.points) {
      p = (*this)(p);
    }
    return l;
  }
};

inline double between(std::mt19937 &rng, double lo, double hi)
{
  return std::uniform_real_distribution<double>(lo, hi)(rng);
}

/* any axis and angle, and a move of up to @p far on each axis */
inline Turn random_turn(std::mt19937 &rng, double far = 0)
{
  const V3 along{between(rng, -1, 1), between(rng, -1, 1), between(rng, 0.1, 1)};
  const double degrees = between(rng, 1, 359);
  const V3 by{between(rng, -far, far), between(rng, -far, far), between(rng, -far, far)};
  return Turn(along, degrees, by);
}

inline topo::Editor<double>::Point point(const V3 &p)
{
  return {p[0], p[1], p[2]};
}

/* every vertex of @p m moved to where @p to puts it, as one edit */
template <typename Fn> topo::EditCode move_all(Made &m, topo::Editor<double> &ed, Fn &&to)
{
  std::vector<topo::VertRef> vs;
  std::vector<topo::Editor<double>::Point> ps;
  m.k.verts.for_each_live([&](uint32_t v) {
    const auto &p = m.k.pos(topo::VertRef(v));
    vs.push_back(topo::VertRef(v));
    ps.push_back(point(to(V3{p[0], p[1], p[2]})));
  });
  return ed.set_positions({vs.data(), vs.size()}, {ps.data(), ps.size()});
}

/* how many faces have a projection axis: the ones that aren't exactly planar */
inline uint32_t marked(const topo::Complex<double> &k)
{
  uint32_t n = 0;
  k.faces.for_each_live([&](uint32_t f) { n += k.face_proj_axis(topo::FaceRef(f)) >= 0; });
  return n;
}

} // namespace ops_test
