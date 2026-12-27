#include "ubertopo/shape/sweep/face_cross.h"

#include "ubertopo/geom/tri_meet.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/face_skeleton.h"

#include <algorithm>

namespace ubertopo::shape {

using geom::Lattice;
using Point = geom::Point<Lattice>;

static Point point_at(const ShapeMaker &maker, int point)
{
  const StepPoint p = maker.place(point);
  return Point(Lattice(p.x), Lattice(p.y), Lattice(p.z));
}

bool face_triangles(const ShapeMaker &maker, const FaceLoops &loops, Vector<FaceTriangle> &out)
{
  out.clear();
  Vector<int> numbers;
  Vector<Point> points;
  Vector<uint32_t> starts;
  starts.append(0);
  for (const Vector<int> &loop : loops) {
    for (const int point : loop) {
      numbers.append(point);
      points.append(point_at(maker, point));
    }
    starts.append(uint32_t(points.size()));
  }
  const geom::PolyView<Lattice> view{std::span<const Point>(points.data(), points.size()),
                                     std::span<const uint32_t>(starts.data(), starts.size())};
  /* what topo/builder.cc does with a face, and then topo/face_tess.h */
  int8_t bent_axis = -1;
  Vector<geom::Triangle> triangles;
  if (topo::classify_face<Lattice>(view, true, bent_axis, triangles) != topo::FaceGeom::Ok) {
    return false;
  }
  const int axis = bent_axis >= 0 ? bent_axis : topo::planar_tess_axis<Lattice>(view);
  triangles.clear();
  if (axis < 0 || geom::triangulate_poly<Lattice>(view, axis, triangles) != geom::CdtStatus::Ok) {
    return false;
  }
  for (const geom::Triangle &t : triangles) {
    out.append(FaceTriangle{numbers[t[0]], numbers[t[1]], numbers[t[2]]});
  }
  return true;
}

/* Triangles that share points have those first, in the same order. */
static bool triangles_cross(const ShapeMaker &maker, FaceTriangle a, FaceTriangle b)
{
  int shared = 0;
  for (int i = 0; i < 3; i++) {
    for (int j = shared; j < 3; j++) {
      if (a[i] == b[j]) {
        std::swap(b[j], b[shared]);
        std::swap(a[i], a[shared]);
        shared++;
        break;
      }
    }
  }
  Point p[3], q[3];
  for (int i = 0; i < 3; i++) {
    p[i] = point_at(maker, a[i]);
    q[i] = point_at(maker, b[i]);
  }
  for (int c = 0; c < 3; c++) {
    const auto [low, high] = std::minmax({p[0][c], p[1][c], p[2][c]});
    const auto [other_low, other_high] = std::minmax({q[0][c], q[1][c], q[2][c]});
    if (high < other_low || other_high < low) {
      return false;
    }
  }
  switch (shared) {
  case 0:
    return geom::triangles_meet<Lattice>(p, q);
  case 1:
    /* if they meet anywhere else, they also do so on the edge of one that doesn't have the shared point */
    return geom::segment_triangle_meet<Lattice>(p[1], p[2], q[0], q[1], q[2]) ||
           geom::segment_triangle_meet<Lattice>(q[1], q[2], p[0], p[1], p[2]);
  case 2: {
    if (geom::vol3<Lattice>(p[0], p[1], p[2], q[2]) != 0) {
      return false;
    }
    /* in one plane: do they lie on the same side of the shared edge? */
    const int axis = geom::tri_meet_detail::plane_axis<Lattice>(p[0], p[1], p[2]);
    return axis < 0 ||
           geom::orient2d_proj<Lattice>(p[0], p[1], p[2], axis) == geom::orient2d_proj<Lattice>(q[0], q[1], q[2], axis);
  }
  default:
    return true;
  }
}

bool faces_cross(const ShapeMaker &maker, const Vector<FaceTriangle> &a, const Vector<FaceTriangle> &b)
{
  for (const FaceTriangle &p : a) {
    for (const FaceTriangle &q : b) {
      if (triangles_cross(maker, p, q)) {
        return true;
      }
    }
  }
  return false;
}

} // namespace ubertopo::shape
