#include "ubertopo/shape/bends.h"

#include "litestl/math/detmath.h"

namespace ubertopo::shape {

using curves::Cesaro2;
using curves::CesaroSegment;
using curves::Poly;
using Segments = litestl::util::Vector<CesaroSegment, 4>;

double bend_room(const Bend &bend)
{
  if (bend.length() > kMostLength) {
    /* the same bend in a smaller size */
    const int size = bend.length() < INFINITY ? std::ilogb(bend.length()) - 27 : 0;
    return size == 0 ?
               INFINITY :
               std::ldexp(bend_room({std::ldexp(bend.radius, -size), std::ldexp(bend.transition, -size), bend.turn}),
                          size);
  }
  /* the first half of a bend to the left, from the origin along x */
  const double turn = std::fabs(bend.turn), k = 1 / bend.radius;
  Segments half;
  if (bend.transition > 0) {
    half.append({bend.transition, Poly::exact({0.0, k / bend.transition})});
  }
  half.append({(turn * bend.radius - bend.transition) / 2, Poly::exact({k})});
  Cesaro2 curve;
  if (Cesaro2::make(0, 0, 0, half, curve)) {
    return INFINITY; /* it is too long to be a curve */
  }
  curves::Vec<2> middle;
  curve.evaluator()->eval(curve.length(), 0, &middle);
  double s, c;
  litestl::math::detmath::sincos(turn / 2, &s, &c);
  return middle[0] + middle[1] * (s / c);
}

void append_bend(const Bend &bend, double units, Segments &segments)
{
  const double k = (bend.turn < 0 ? -1 : 1) / (bend.radius * units), transition = bend.transition * units;
  if (transition > 0) {
    segments.append({transition, Poly::exact({0.0, k / transition})});
  }
  segments.append({(std::fabs(bend.turn) * bend.radius - bend.transition) * units, Poly::exact({k})});
  if (transition > 0) {
    segments.append({transition, Poly::exact({k, -k / transition})});
  }
}

static Direction direction_of(double angle)
{
  double s, c;
  litestl::math::detmath::sincos(angle, &s, &c);
  return plain(Direction{c, s});
}

BendCurve::BendCurve(const Bend &bend, double from_x, double from_y, double to_x, double to_y)
    : from_{from_x, from_y}, to_{to_x, to_y}
{
  const double across = litestl::math::detmath::atan2(to_y - from_y, to_x - from_x);
  start_angle_ = across - bend.turn / 2;
  start_ = direction_of(start_angle_);
  end_ = direction_of(across + bend.turn / 2);
  Segments segments;
  append_bend(bend, 1, segments);
  curve_ = litestl::util::make_unique<Cesaro2>("a bend");
  if (Cesaro2::make(0, 0, start_angle_, segments, *curve_)) {
    off_[0] = off_[1] = INFINITY;
    return;
  }
  eval_ = curve_->evaluator();
  curves::Vec<2> end;
  eval_->eval(curve_->length(), 0, &end);
  off_[0] = to_x - from_x - end[0];
  off_[1] = to_y - from_y - end[1];
}

void BendCurve::at(double part, double place[2], Direction &direction) const
{
  curves::Vec<2> at[2];
  eval_->eval(curve_->length() * part, 1, at);
  for (int c = 0; c < 2; c++) {
    place[c] = part == 0 ? from_[c] : part == 1 ? to_[c] : from_[c] + (at[0][c] + off_[c] * part) + 0.0;
  }
  direction = plain(Direction{at[1][0], at[1][1]});
}

} // namespace ubertopo::shape
