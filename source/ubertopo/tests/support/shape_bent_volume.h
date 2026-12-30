#pragma once

/* What the volume of a bent shape should be, for the tests of shape.bend. */

#include "shape_deforms.h"

namespace ubertopo::test {

/** By space, and under the empty id the sum of all. */
using SpaceVolumes = std::map<PersistentId, double>;

/** Adds @p value of each face to the space behind it, and takes it from the one in front. */
inline SpaceVolumes by_space(const Shape &s, const std::function<double(int face)> &value)
{
  SpaceVolumes out;
  for (int face = 0; face < s.faces().size(); face++) {
    const double v = value(face);
    for (const int side : {0, 1}) {
      if (s.side(face, side) != PersistentId()) {
        out[s.side(face, side)] += side == 1 ? v : -v;
        out[PersistentId()] += side == 1 ? v : -v;
      }
    }
  }
  return out;
}
inline SpaceVolumes space_volumes(const Shape &s)
{
  return by_space(s, [&](int face) {
    const std::array<double, 3> n = face_area(s, face);
    const shape::StepPoint &p = (*s.places())[s.loops()->points(s.loops()->first_loop(face))[0]];
    return (p.x * n[0] + p.y * n[1] + p.z * n[2]) * shape::kStep / 3;
  });
}

/** The volumes after a bend of @p cut, which is the shape with the cuts of @p bands at an angle of 0.
 *
 * With a = the angle of one band and k = the whole angle / length, the straight lines between two cuts change every
 * volume at x by sin(a) / a * (1 - k x). So a space has the flux of a field along x, whose divergence is that factor in
 * the bands and 1 elsewhere. The cuts themselves are parallel to x and add nothing. */
inline SpaceVolumes bent_volumes(const Shape &cut, const shape::Bands &bands)
{
  const FrameMatrix m = matrix_of(bands.axis);
  const double angle = bands.degrees * 3.14159265358979323846 / 180, k = angle / bands.length;
  const double a = angle / bands.count, chord = a == 0 ? 1 : std::sin(a) / a;
  const shape::Loops &loops = *cut.loops();
  return by_space(cut, [&](int face) {
    const int64_t band = band_of(cut, face);
    const bool inside = band >= 0 && band < bands.count;
    double flux = 0;
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      const auto local = [&](int i) {
        const shape::StepPoint &p = (*cut.places())[loops.points(loop)[i]];
        const double from[3] = {p.x * shape::kStep - m.m[0][3], p.y * shape::kStep - m.m[1][3],
                                p.z * shape::kStep - m.m[2][3]};
        std::array<double, 3> out;
        for (int c = 0; c < 3; c++) {
          out[size_t(c)] = from[0] * m.m[0][c] + from[1] * m.m[1][c] + from[2] * m.m[2][c];
        }
        return out;
      };
      const auto o = local(0);
      for (int i = 1; i + 1 < loops.size(loop); i++) {
        const auto p = local(i), q = local(i + 1);
        const double area = ((p[1] - o[1]) * (q[2] - o[2]) - (p[2] - o[2]) * (q[1] - o[1])) / 2;
        const double x = (o[0] + p[0] + q[0]) / 3;
        const double squares = (o[0] * o[0] + p[0] * p[0] + q[0] * q[0] + o[0] * p[0] + p[0] * q[0] + q[0] * o[0]) / 6;
        flux += area * (inside ? chord * (x - k * squares / 2) : x);
      }
    }
    return flux;
  });
}

} // namespace ubertopo::test
