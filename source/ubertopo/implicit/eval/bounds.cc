/* The interval of every node in a box.
 *
 * The four basic operations, sqrt, min, max, abs and floor are rounded correctly, so a larger argument never gives a
 * smaller result. The ends of the arguments then give the ends of the result without any allowance. Only the functions
 * of detmath, pow, smooth_union and the shapes need one. */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "litestl/math/detmath.h"
#include "ubertopo/implicit/eval/evaluator.h"
#include "ubertopo/implicit/eval/rounding.h"

namespace ubertopo::implicit {

namespace detmath = litestl::math::detmath;

namespace {

constexpr double kPi = 0x1.921fb54442d18p+1;
/* Allowances, all far above the error bounds of detmath.h and of a few operations. */
constexpr double kFunctionError = 1e-14;
/* The exponent of exp() is at most 746 in size for a result that isn't 0 or infinite, and wrong by 3.5 units in the
 * last place. That makes the result wrong by 6e-13 of its size, and an end can be wrong the other way. */
constexpr double kPowerError = 4e-12;
constexpr double kBlendError = 1e-14;
constexpr double kShapeError = 1e-12;
constexpr double kLeastError = 1e-300;    /* for results so small that their error isn't relative */
constexpr double kMostCoordinate = 1e100; /* its square is finite */

Interval finite_or_everything(double lo, double hi)
{
  const Interval v{lo, hi};
  return v.bounded() ? v : Interval::everything(); /* so is not-a-number */
}

Interval corners(double a, double b, double c, double d)
{
  const double lo = smaller(smaller(a, b), smaller(c, d)), hi = larger(larger(a, b), larger(c, d));
  /* an infinite product hides behind a not-a-number otherwise */
  return std::isfinite(a) && std::isfinite(b) && std::isfinite(c) && std::isfinite(d) ? Interval{lo, hi}
                                                                                      : Interval::everything();
}

/** For results that are wrong by up to @p error of their size. */
Interval widened(double lo, double hi, double error)
{
  return {lo - std::fabs(lo) * error - kLeastError, hi + std::fabs(hi) * error + kLeastError};
}

/** The interval of |a|. */
Interval magnitude(const Interval &a)
{
  const double u = std::fabs(a.lo), v = std::fabs(a.hi);
  return {a.lo <= 0 && a.hi >= 0 ? 0 : smaller(u, v), larger(u, v)};
}

/** For sin and cos, which are largest at @p top and all full turns from there. */
template <typename F> Interval wave(const Interval &a, double top, F f)
{
  if (a.lo < -detmath::kMaxTrigArg || a.hi > detmath::kMaxTrigArg) {
    return Interval::everything();
  }
  if (a.hi - a.lo >= 2 * kPi) {
    return {-1 - kFunctionError, 1 + kFunctionError};
  }
  const auto has = [&](double place) {
    return std::floor((a.hi - place) / (2 * kPi)) > std::floor((a.lo - place) / (2 * kPi));
  };
  const double u = f(a.lo), v = f(a.hi);
  return {(has(top - kPi) ? -1 : smaller(u, v)) - kFunctionError, (has(top) ? 1 : larger(u, v)) + kFunctionError};
}

Interval angle(const Interval &y, const Interval &x)
{
  /* Where x < 0 the angle jumps from pi to -pi between y = 0 and y = -0. At the origin it can be anything. */
  if (x.lo <= 0 && y.lo <= 0 && y.hi >= 0) {
    return {-kPi - kFunctionError, kPi + kFunctionError};
  }
  const Interval v = corners(detmath::atan2(y.lo, x.lo), detmath::atan2(y.lo, x.hi), detmath::atan2(y.hi, x.lo),
                             detmath::atan2(y.hi, x.hi));
  return widened(v.lo, v.hi, kFunctionError);
}

Interval blend(const Interval &a, const Interval &b, const Interval &k)
{
  const double most = larger(k.hi, kLeastBlend);
  if (b.lo - a.hi >= most) {
    return a;
  }
  if (a.lo - b.hi >= most) {
    return b;
  }
  /* it grows with a and b, and falls as k grows */
  const double size = larger(larger(larger(std::fabs(a.lo), std::fabs(a.hi)), larger(std::fabs(b.lo), std::fabs(b.hi))),
                             larger(most, std::fabs(k.lo)));
  const double error = kBlendError * size;
  return finite_or_everything(smooth_union(a.lo, b.lo, k.hi) - error, smooth_union(a.hi, b.hi, k.lo) + error);
}

} // namespace

Interval Evaluator::shape_interval(const Graph &graph, const GraphNode &node)
{
  const Shape &shape = model_.shapes()[node.shape];
  Interval at[3];
  double middle[3], half[3], most = shape.size;
  bool bounded = true;
  for (int j = 0; j < 3; j++) {
    at[j] = intervals_[node.arg[j]];
    if (node.list >= 0) {
      const Interval &where = graph.lists[node.list].where[j];
      at[j] = {larger(at[j].lo, where.lo), smaller(at[j].hi, where.hi)};
    }
    bounded &= at[j].lo >= -kMostCoordinate && at[j].hi <= kMostCoordinate && at[j].lo <= at[j].hi;
    middle[j] = (at[j].lo + at[j].hi) / 2;
    half[j] = (at[j].hi - at[j].lo) / 2;
    most = larger(most, larger(std::fabs(at[j].lo), std::fabs(at[j].hi)));
  }
  ListBound *list_bound = node.list >= 0 ? &list_bounds_[node.list] : nullptr;
  if (list_bound) {
    list_bound->most_distance = std::numeric_limits<double>::infinity();
    std::copy(at, at + 3, list_bound->where);
  }
  if (!bounded) {
    return Interval::everything();
  }

  const double x = middle[0], y = middle[1], z = middle[2];
  const double radius2 = half[0] * half[0] + half[1] * half[1];
  const double radius = std::sqrt(radius2 + half[2] * half[2]);
  const double error = kShapeError * (most + radius);
  double distance = 0;
  switch (node.op) {
    case Op::sphere:
      distance = sphere_distance(shape.number[0], x, y, z);
      break;
    case Op::ellipsoid:
      ellipsoid_distances(shape.number, &x, &y, &z, &distance, 1);
      break;
    case Op::box:
      distance = box_distance(shape.number, x, y, z);
      break;
    case Op::cylinder:
      distance = cylinder_distance(shape.number, x, y, z);
      break;
    case Op::cone:
      distance = cone_distance(model_.cones()[shape.first_part], x, y, z);
      break;
    case Op::sweep: {
      const PartList &list = graph.lists[node.list];
      double least = std::numeric_limits<double>::infinity();
      for (int32_t i = list.first; i < list.first + list.count; i++) {
        const double d = cone_distance(model_.cones()[graph.parts[i]], x, y, z);
        part_distances_[i] = d;
        least = smaller(d, least);
      }
      list_bound->most_distance = least + 2 * (radius + error);
      distance = least;
      break;
    }
    case Op::extrude: {
      const PartList &list = graph.lists[node.list];
      double least = std::numeric_limits<double>::infinity();
      for (int32_t i = list.first; i < list.first + list.count; i++) {
        const double d = edge_distance2(model_.edges()[graph.parts[i]], x, y);
        part_distances_[i] = d;
        least = smaller(d, least);
      }
      double side = 1;
      for (int32_t i = list.inside_first; i < list.inside_first + list.inside_count; i++) {
        if (crosses(model_.edges()[graph.parts[i]], x, y)) {
          side = -side;
        }
      }
      for (int32_t i = list.first; i < list.first + list.count; i++) {
        part_distances_[i] = std::sqrt(part_distances_[i]);
      }
      list_bound->most_distance = std::sqrt(least) + 2 * (std::sqrt(radius2) + error);
      distance = extrude_distance(least, side, z, shape.number[0]);
      break;
    }
    default:
      break;
  }
  return finite_or_everything(distance - radius - error, distance + radius + error);
}

Interval Evaluator::node_interval(const Graph &graph, const GraphNode &node, const Box &box)
{
  if (is_shape(node.op)) {
    return shape_interval(graph, node);
  }
  const auto arg = [&](int j) -> const Interval & { return intervals_[node.arg[j]]; };
  switch (node.op) {
    case Op::x:
      return {box.lo[0], box.hi[0]};
    case Op::y:
      return {box.lo[1], box.hi[1]};
    case Op::z:
      return {box.lo[2], box.hi[2]};
    case Op::constant:
      return {node.value, node.value};
    case Op::mark:
      return arg(0);
    case Op::less:
    case Op::less_equal:
      return {arg(0).hi < arg(1).lo ? 1.0 : 0.0, arg(0).lo > arg(1).hi ? 0.0 : 1.0};
    case Op::both:
      return {smaller(arg(0).lo, arg(1).lo), smaller(arg(0).hi, arg(1).hi)};
    case Op::either:
      return {larger(arg(0).lo, arg(1).lo), larger(arg(0).hi, arg(1).hi)};
    case Op::where: {
      const Interval &condition = arg(0), &a = arg(1), &b = arg(2);
      if (condition.lo > 0.5) {
        return a;
      }
      if (condition.hi < 0.5) {
        return b;
      }
      return finite_or_everything(smaller(a.lo, b.lo), larger(a.hi, b.hi));
    }
    default:
      break;
  }

  /* From here on, an argument that could be infinite or not a number makes the result so. */
  const int arguments = argument_count(node.op);
  for (int j = 0; j < arguments; j++) {
    if (!arg(j).bounded()) {
      return Interval::everything();
    }
  }
  const Interval &a = arg(0);
  switch (node.op) {
    case Op::add:
      return finite_or_everything(a.lo + arg(1).lo, a.hi + arg(1).hi);
    case Op::sub:
      return finite_or_everything(a.lo - arg(1).hi, a.hi - arg(1).lo);
    case Op::mul: {
      const Interval &b = arg(1);
      if (node.arg[0] == node.arg[1]) {
        const Interval m = magnitude(a);
        return finite_or_everything(m.lo * m.lo, m.hi * m.hi);
      }
      return corners(a.lo * b.lo, a.lo * b.hi, a.hi * b.lo, a.hi * b.hi);
    }
    case Op::div: {
      const Interval &b = arg(1);
      if (b.lo <= 0 && b.hi >= 0) {
        return Interval::everything();
      }
      return corners(a.lo / b.lo, a.lo / b.hi, a.hi / b.lo, a.hi / b.hi);
    }
    case Op::min:
      return {smaller(a.lo, arg(1).lo), smaller(a.hi, arg(1).hi)};
    case Op::max:
      return {larger(a.lo, arg(1).lo), larger(a.hi, arg(1).hi)};
    case Op::abs:
      return magnitude(a);
    case Op::floor:
      return {std::floor(a.lo), std::floor(a.hi)};
    case Op::norm2:
    case Op::norm3: {
      double lo = 0, hi = 0;
      for (int j = 0; j < arguments; j++) {
        const Interval m = magnitude(arg(j));
        lo += m.lo * m.lo;
        hi += m.hi * m.hi;
      }
      return finite_or_everything(std::sqrt(lo), std::sqrt(hi));
    }
    case Op::sqrt:
      return a.lo >= 0 ? Interval{std::sqrt(a.lo), std::sqrt(a.hi)} : Interval::everything();
    case Op::sin:
      return wave(a, kPi / 2, [](double v) { return detmath::sin(v); });
    case Op::cos:
      return wave(a, 0, [](double v) { return detmath::cos(v); });
    case Op::exp:
      return finite_or_everything(larger(detmath::exp(a.lo) * (1 - kFunctionError) - kLeastError, 0),
                                  detmath::exp(a.hi) * (1 + kFunctionError) + kLeastError);
    case Op::log:
      return a.lo > 0 ? widened(detmath::log(a.lo), detmath::log(a.hi), kFunctionError) : Interval::everything();
    case Op::pow: {
      if (a.lo < 0) {
        return Interval::everything();
      }
      const Interval v = widened(power(a.lo, node.value), power(a.hi, node.value), kPowerError);
      return finite_or_everything(larger(v.lo, 0), v.hi);
    }
    case Op::atan2:
      return angle(a, arg(1));
    case Op::mod: {
      const double q = arg(1).lo;
      const double u = a.lo / q, v = a.hi / q;
      if (!(u > -kMostQuotient && v < kMostQuotient)) {
        return {0, q};
      }
      const double n = floor_small(u);
      if (n != floor_small(v)) {
        return {0, q};
      }
      return {mod_remainder(a.lo, n, q), mod_remainder(a.hi, n, q)};
    }
    case Op::smooth_union:
      return blend(a, arg(1), arg(2));
    default:
      return Interval::everything();
  }
}

Interval Evaluator::bound(const Graph &graph, const Box &box)
{
  if (!graph.box.contains(box)) {
    fprintf(stderr, "implicit::Evaluator::bound: the box isn't in the box that the graph was made for\n");
    abort();
  }
  const int32_t count = int32_t(graph.nodes.size());
  intervals_.resize<false>(size_t(count));
  list_bounds_.resize<false>(graph.lists.size());
  part_distances_.resize<false>(graph.parts.size());
  bounded_ = &graph;
  box_ = box;
  for (int32_t i = 0; i < count; i++) {
    intervals_[i] = node_interval(graph, graph.nodes[i], box);
  }
  return intervals_[count - 1];
}

} // namespace ubertopo::implicit
