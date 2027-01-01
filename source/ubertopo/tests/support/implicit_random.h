#pragma once

/** \file
 * Random shapes, boxes, points and graphs for the tests of implicit/eval. */

#include <algorithm>
#include <cmath>

#include "litestl/tests/splitmix64.h"
#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/box.h"
#include "ubertopo/implicit/eval/formula.h"

namespace implicit_test {

using litestl::util::Vector;
using ubertopo::implicit::Box;
using ubertopo::implicit::Formula;
using ubertopo::implicit::Op;

struct Random : litestl::test::SplitMix64 {
  using SplitMix64::SplitMix64;

  double between(double a, double b)
  {
    return a + (b - a) * unit();
  }
  /** Any magnitude from 10^a to 10^b is as likely as the others. */
  double magnitude(double a, double b)
  {
    return std::pow(10.0, between(a, b));
  }
  bool one_in(int n)
  {
    return below(uint64_t(n)) == 0;
  }
};

struct Points {
  Vector<double> x, y, z;

  int count() const
  {
    return int(x.size());
  }
  void add(double a, double b, double c)
  {
    x.append(a);
    y.append(b);
    z.append(c);
  }
};

/** Constants for a shape about 2 across, with special cases among them. */
inline Vector<double> random_shape(Random &r, Op op)
{
  Vector<double> v;
  const auto size = [&] { return r.one_in(6) ? r.magnitude(-6, 0) : r.between(0.05, 2); };
  switch (op) {
    case Op::sphere:
      v = {size()};
      break;
    case Op::ellipsoid:
      v = {size(), size(), size()};
      if (r.one_in(4)) {
        v[int(r.below(3))] = v[0]; /* two equal axes, or all three */
      }
      break;
    case Op::box:
      v = {size(), size(), size(), 0, 0};
      if (r.coin()) {
        v[3 + int(r.below(2))] = 0.3 * std::min({v[0], v[1], v[2]});
      }
      break;
    case Op::cylinder:
      v = {size(), size(), 0, 0};
      if (r.coin()) {
        v[2 + int(r.below(2))] = 0.3 * std::min(v[0], v[1]);
      }
      break;
    case Op::cone:
    case Op::sweep: {
      const int points = op == Op::cone ? 2 : 2 + int(r.below(9));
      double p[3] = {r.between(-1, 1), r.between(-1, 1), r.between(-1, 1)};
      for (int i = 0; i < points; i++) {
        v.append(p[0]);
        v.append(p[1]);
        v.append(p[2]);
        v.append(r.one_in(8) ? 0 : r.between(0.01, 0.4));
        /* some steps are 0 or tiny, so one ball holds the next */
        const double step = r.one_in(8) ? 0 : r.one_in(6) ? r.magnitude(-9, -2) : 0.6;
        for (double &a : p) {
          a += step * r.between(-1, 1);
        }
      }
      if (points == 2 && r.one_in(6)) {
        v[5] = v[1];
        v[6] = v[2];
        v[7] = std::max(0.0, v[3] - std::fabs(v[4] - v[0]) * (1 - r.magnitude(-15, -3))); /* one ball nearly holds the other */
      }
      break;
    }
    case Op::extrude: {
      /* a star around the origin; some neighbours have the same x or y */
      v = {r.between(0.1, 2)};
      const int points = 3 + int(r.below(12));
      const double turn = r.between(0, 6.28);
      for (int i = 0; i < points; i++) {
        const double a = turn + 6.283185307179586 * i / points, d = r.between(0.2, 1.2);
        double x = d * std::cos(a), y = d * std::sin(a);
        if (i && r.one_in(4)) {
          y = v[int(v.size()) - 1];
          x += 0.001;
        }
        else if (i && r.one_in(4)) {
          x = v[int(v.size()) - 2];
          y += 0.001;
        }
        v.append(x);
        v.append(y);
      }
      break;
    }
    default:
      break;
  }
  return v;
}

/** Returns a random box around an interesting place: anywhere, at an axis, on the back side of the angle, or at a
 * number from @p special. The box size ranges from tiny to larger than the shapes, and some boxes are flat. */
inline Box random_box(Random &r, const Vector<double> &special)
{
  Box box;
  const double size = r.magnitude(-10, 0.5);
  const uint64_t kind = r.below(6);
  for (int i = 0; i < 3; i++) {
    double c = r.between(-2, 2);
    if ((kind == 0 && i != 2) || (kind == 1 && i == 1) || r.one_in(5)) {
      c = size * r.between(-1, 1); /* at the axis, or at y = 0 */
    }
    else if (kind >= 4 && special.size()) {
      c = special[int(r.below(special.size()))] + size * r.between(-1, 1);
    }
    if (kind == 1 && i == 0) {
      c = -std::fabs(c);
    }
    const double half = r.one_in(10) ? 0 : r.one_in(5) ? size * r.magnitude(-6, 0) : size;
    box.lo[i] = c - half;
    box.hi[i] = c + half;
    if (r.one_in(12)) {
      (r.coin() ? box.lo[i] : box.hi[i]) = 0; /* one side is exactly at 0 */
    }
    if (box.lo[i] > box.hi[i]) {
      std::swap(box.lo[i], box.hi[i]);
    }
  }
  return box;
}

/** A box inside @p outer, often at one of its corners. */
inline Box random_part(Random &r, const Box &outer)
{
  Box box;
  for (int i = 0; i < 3; i++) {
    const double a = outer.lo[i], b = outer.hi[i], share = r.one_in(4) ? r.magnitude(-3, 0) : 0.5;
    const double from = r.coin() ? 0 : r.between(0, 1 - share);
    box.lo[i] = std::clamp(a + (b - a) * from, a, b);
    box.hi[i] = r.one_in(3) ? b : std::clamp(a + (b - a) * (from + share), box.lo[i], b);
  }
  return box;
}

/** The corners of the box, its middle, places where one of @p special or 0 is a coordinate, and @p more others. */
inline void add_points(Random &r, const Box &box, const Vector<double> &special, int more, Points &points)
{
  for (int i = 0; i < 8; i++) {
    points.add(i & 1 ? box.hi[0] : box.lo[0], i & 2 ? box.hi[1] : box.lo[1], i & 4 ? box.hi[2] : box.lo[2]);
  }
  for (int n = 0; n < more; n++) {
    double p[3];
    for (int i = 0; i < 3; i++) {
      p[i] = r.one_in(4) ? (r.coin() ? box.lo[i] : box.hi[i])
                         : std::clamp(r.between(box.lo[i], box.hi[i]), box.lo[i], box.hi[i]);
      double s = 0;
      if (special.size() && r.coin()) {
        s = special[int(r.below(special.size()))];
      }
      else if (r.coin()) {
        s = -0.0;
      }
      if (r.one_in(4) && s >= box.lo[i] && s <= box.hi[i]) {
        p[i] = s;
      }
    }
    points.add(p[0], p[1], p[2]);
  }
}

/** A graph with every kind of node. Shapes also get coordinates that come from other shapes, so that coordinates can
 * have any interval. */
inline Formula random_formula(Random &r, int size)
{
  Formula f;
  Vector<int32_t> numbers, conditions; /* nodes that are values, and those that are conditions */
  numbers.append(f.add(Op::x));
  numbers.append(f.add(Op::y));
  numbers.append(f.add(Op::z));
  const auto pick = [&] {
    const int n = int(numbers.size());
    return numbers[r.one_in(3) ? int(r.below(3)) : n - 1 - int(r.below(uint64_t(std::min(n, 8))))];
  };
  const auto constant = [&](double a, double b) { return f.constant(r.between(a, b)); };
  while (int(f.nodes.size()) < size) {
    switch (r.below(24)) {
      case 0:
        numbers.append(f.add(Op::add, pick(), r.coin() ? pick() : constant(-1, 1)));
        break;
      case 1:
        numbers.append(f.add(Op::sub, pick(), pick()));
        break;
      case 2:
        numbers.append(f.add(Op::mul, pick(), r.coin() ? constant(-1, 1) : pick()));
        break;
      case 3: {
        const int32_t a = pick();
        numbers.append(f.add(Op::mul, a, a));
        break;
      }
      case 4:
        numbers.append(f.add(Op::div, pick(), f.add(Op::add, f.add(Op::abs, pick()), constant(0, 1))));
        break;
      case 5:
        numbers.append(r.coin() ? f.add(Op::norm2, pick(), pick()) : f.add(Op::norm3, pick(), pick(), pick()));
        break;
      case 6: {
        const Op ops[] = {Op::sin, Op::cos, Op::abs, Op::exp};
        const Op op = ops[r.below(4)];
        numbers.append(f.add(op, op == Op::exp ? f.add(Op::min, pick(), constant(0, 1)) : pick()));
        break;
      }
      case 7:
        numbers.append(f.add(Op::sqrt, r.one_in(4) ? pick() : f.add(Op::abs, pick())));
        break;
      case 8:
        numbers.append(f.add(Op::atan2, pick(), pick()));
        break;
      case 9:
        numbers.append(f.add(Op::mod, pick(), constant(0.2, 2)));
        break;
      case 10:
        conditions.append(f.add(r.coin() ? Op::less : Op::less_equal, pick(), r.coin() ? pick() : constant(-1, 1)));
        break;
      case 11:
        if (conditions.size() > 1) {
          conditions.append(f.add(r.coin() ? Op::both : Op::either, conditions[int(r.below(conditions.size()))],
                                  conditions.last()));
        }
        break;
      case 12:
        if (conditions.size()) {
          numbers.append(f.add(Op::where, conditions.last(), pick(), pick()));
        }
        break;
      case 13:
        numbers.append(f.add(Op::smooth_union, pick(), pick(), r.one_in(4) ? pick() : constant(0, 0.4)));
        break;
      case 14:
        numbers.append(f.add(Op::max, pick(), pick()));
        break;
      case 15:
        numbers.append(f.add(Op::min, pick(), pick()));
        break;
      case 16:
        numbers.append(f.mark(pick(), int32_t(r.below(5))));
        break;
      case 17:
        numbers.append(f.add(Op::floor, r.coin() ? f.add(Op::mul, pick(), constant(1, 4)) : pick()));
        break;
      case 18:
        /* without the constant, the logarithm of 0 is infinite */
        numbers.append(f.add(Op::log, r.one_in(6) ? f.add(Op::abs, pick())
                                                  : f.add(Op::add, f.add(Op::abs, pick()), constant(0, 1))));
        break;
      case 19:
        /* abs() gives intervals that begin at 0 */
        numbers.append(f.pow(r.one_in(6) ? pick() : f.add(Op::abs, pick()),
                             r.one_in(4) ? r.magnitude(-2, 1) : r.between(0.3, 4)));
        break;
      default: {
        const Op op = r.coin() ? (r.coin() ? Op::sweep : Op::extrude) : Op(int(Op::sphere) + int(r.below(7)));
        const Vector<double> v = random_shape(r, op);
        numbers.append(f.add(op, pick(), pick(), pick(), {v.data(), v.size()}));
        break;
      }
    }
  }
  /* Most of the last nodes have a part in the root. */
  int32_t root = numbers.last();
  for (int i = 2; i < 6 && i <= int(numbers.size()); i++) {
    const int32_t other = numbers[int(numbers.size()) - i];
    switch (r.below(3)) {
      case 0:
        root = f.add(Op::min, root, other);
        break;
      case 1:
        root = f.add(Op::max, root, other);
        break;
      default:
        root = f.add(Op::smooth_union, other, root, constant(0, 0.4));
        break;
    }
  }
  return f;
}

} // namespace implicit_test
