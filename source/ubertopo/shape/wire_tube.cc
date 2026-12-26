#include "ubertopo/shape/wire_tube.h"

#include "ubertopo/curves/catenary.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using litestl::math::double3;

ident::PersistentId tube_key(const TubeShape &s)
{
  return ident::derive(ident::tag::ProcValue, "wire tube", kWireTubeVersion, s.to[0], s.to[1], s.to[2], s.a, s.radius);
}

namespace {

/* The six corners around one point of the middle line. */
struct Ring {
  float corners[kTubeSides][3], normals[kTubeSides][3];
  /* the direction of the middle line, of length 1 */
  float ahead[3];
};

/* Gives the rings of a tube, one at each end of a piece. */
class Rings {
public:
  explicit Rings(const TubeShape &s) : radius_(s.radius)
  {
    const double from[3] = {0, 0, 0};
    if (!(s.radius > 0) || !std::isfinite(s.radius) || curves::Catenary3::make(from, s.to, s.a, curve_)) {
      return;
    }
    middle_ = curve_.evaluator();
    /* a straight piece over dx in plan is dx^2 / (8 a) away from the curve */
    const double allowed = s.radius / 2 / kStep;
    const double wanted = std::ceil(curve_.d / std::sqrt(8 * s.a * allowed));
    pieces_ = int(std::clamp(wanted, 1.0, double(kMostTubePieces)));
  }
  /* 0 if there is no such tube. */
  int pieces() const
  {
    return pieces_;
  }
  /* The ring at the start of the piece @p i, or at the end of the last one. False if it doesn't fit into floats. */
  bool at(int i, Ring &out) const
  {
    /* 60 degrees apart. The numbers are written out, so that every machine has the same ones */
    constexpr double kHalfRoot3 = 0.86602540378443865;
    constexpr double kAside[kTubeSides] = {1, 0.5, -0.5, -1, -0.5, 0.5};
    constexpr double kAbove[kTubeSides] = {0, kHalfRoot3, kHalfRoot3, 0, -kHalfRoot3, -kHalfRoot3};
    double3 at[2]; /* the point, and its derivative: a unit vector in plan, and the slope */
    middle_->eval(i == pieces_ ? curve_.d : curve_.d * i / pieces_, 1, at, curves::Side());
    const double x = curve_.ux, y = curve_.uy, slope = at[1][2], length = std::sqrt(1 + slope * slope);
    const double ahead[3] = {x / length, y / length, slope / length};
    /* level, to the left of the wire; and square to both, upwards */
    const double aside[3] = {-y, x, 0}, above[3] = {-slope * x / length, -slope * y / length, 1 / length};
    bool finite = true;
    for (int c = 0; c < 3; c++) {
      out.ahead[c] = float(ahead[c]);
      for (int side = 0; side < kTubeSides; side++) {
        const double normal = kAside[side] * aside[c] + kAbove[side] * above[c];
        out.normals[side][c] = float(normal);
        out.corners[side][c] = float(at[0][c] * kStep + radius_ * normal);
        finite = finite && std::isfinite(out.corners[side][c]);
      }
    }
    return finite;
  }

private:
  double radius_;
  curves::Catenary3 curve_;
  litestl::util::UniquePtr<curves::Curve3> middle_; /* points into curve_ */
  int pieces_ = 0;
};

void clear(TubeMesh &m)
{
  m.positions.clear();
  m.normals.clear();
  m.indices.clear();
}

void add_vertex(TubeMesh &m, const float at[3], const float normal[3], float sign)
{
  for (int c = 0; c < 3; c++) {
    m.positions.append(at[c]);
    m.normals.append(sign * normal[c]);
  }
}
void add_triangle(TubeMesh &m, uint32_t a, uint32_t b, uint32_t c)
{
  m.indices.append(a);
  m.indices.append(b);
  m.indices.append(c);
}

/* A flat end. Its front is towards @p sign times the direction of the wire. */
void add_end(TubeMesh &m, const Ring &ring, float sign)
{
  const uint32_t first = m.vertex_count();
  for (int side = 0; side < kTubeSides; side++) {
    add_vertex(m, ring.corners[side], ring.ahead, sign);
  }
  for (uint32_t k = 1; k + 1 < kTubeSides; k++) {
    sign > 0 ? add_triangle(m, first, first + k, first + k + 1) : add_triangle(m, first, first + k + 1, first + k);
  }
}

} // namespace

bool make_tube(const TubeShape &shape, TubeMesh &out)
{
  clear(out);
  const Rings rings(shape);
  const int pieces = rings.pieces();
  if (pieces == 0) {
    return false;
  }
  const size_t vertices = size_t(kTubeSides) * (pieces + 3), triangles = 2 * kTubeSides * pieces + 2 * (kTubeSides - 2);
  out.positions.reserve_exact(3 * vertices);
  out.normals.reserve_exact(3 * vertices);
  out.indices.reserve_exact(3 * triangles);
  Ring first, ring;
  for (int i = 0; i <= pieces; i++) {
    if (!rings.at(i, ring)) {
      clear(out);
      return false;
    }
    if (i == 0) {
      first = ring;
    }
    for (int side = 0; side < kTubeSides; side++) {
      add_vertex(out, ring.corners[side], ring.normals[side], 1);
    }
  }
  for (uint32_t i = 0; i < uint32_t(pieces); i++) {
    for (uint32_t side = 0; side < kTubeSides; side++) {
      const uint32_t p = kTubeSides * i + side, q = kTubeSides * i + (side + 1) % kTubeSides;
      add_triangle(out, p, q, q + kTubeSides);
      add_triangle(out, p, q + kTubeSides, p + kTubeSides);
    }
  }
  add_end(out, first, -1);
  add_end(out, ring, 1);
  return true;
}

bool tube_box(const TubeShape &shape, spatial::Box &out)
{
  out = spatial::Box();
  const Rings rings(shape);
  Ring ring;
  for (int i = 0; i <= rings.pieces() && rings.pieces() > 0; i++) {
    if (!rings.at(i, ring)) {
      out = spatial::Box();
      return false;
    }
    for (const auto &corner : ring.corners) {
      const double at[3] = {corner[0], corner[1], corner[2]};
      out.add(at);
    }
  }
  return !out.empty();
}

} // namespace ubertopo::shape
