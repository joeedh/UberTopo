#include "ubertopo/implicit/lang/builder.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "litestl/math/detmath.h"
#include "litestl/util/hash.h"
#include "ubertopo/implicit/eval/rounding.h"

namespace ubertopo::implicit::lang {

namespace detmath = litestl::math::detmath;

Builder::Builder()
{
  buckets_.resize(1024);
  add(Op::x, -1, -1, -1, {});
  add(Op::y, -1, -1, -1, {});
  add(Op::z, -1, -1, -1, {});
}

size_t Builder::bucket(Op op, const int32_t (&arg)[3], util::span<const double> numbers) const
{
  uint64_t hash = uint64_t(op);
  for (const int32_t a : arg) {
    hash = litestl::hash::mixHash(hash ^ uint32_t(a));
  }
  for (const double v : numbers) {
    hash = litestl::hash::mixHash(hash ^ std::bit_cast<uint64_t>(v));
  }
  const auto same = [&](const Formula::Node &node) {
    if (node.op != op || !std::equal(arg, arg + 3, node.arg) || size_t(node.number_count) != numbers.size()) {
      return false;
    }
    for (size_t i = 0; i < numbers.size(); i++) {
      const double other = made_.numbers[node.first_number + int32_t(i)];
      if (std::bit_cast<uint64_t>(numbers[i]) != std::bit_cast<uint64_t>(other)) { /* 0 and -0 are different */
        return false;
      }
    }
    return true;
  };
  const size_t mask = buckets_.size() - 1;
  size_t i = size_t(hash) & mask;
  while (buckets_[i] != 0 && !same(made_.nodes[buckets_[i] - 1])) {
    i = (i + 1) & mask;
  }
  return i;
}

void Builder::grow()
{
  const size_t size = 2 * buckets_.size();
  buckets_.clear();
  buckets_.resize(size);
  for (int32_t i = 0; i < int32_t(made_.nodes.size()); i++) {
    const Formula::Node &node = made_.nodes[i];
    buckets_[bucket(node.op, node.arg, {made_.numbers.data() + node.first_number, size_t(node.number_count)})] = i + 1;
  }
}

int32_t Builder::add(Op op, int32_t a, int32_t b, int32_t c, util::span<const double> numbers)
{
  if (problem_ != Problem::none) {
    return 0;
  }
  const int32_t arg[3] = {a, b, c};
  size_t place = bucket(op, arg, numbers);
  if (buckets_[place] != 0) {
    return buckets_[place] - 1;
  }
  if (made_.nodes.size() >= size_t(kMostNodes)) {
    problem_ = Problem::too_many_nodes;
    return 0;
  }
  if (made_.numbers.size() + numbers.size() > size_t(kMostNumbers)) {
    problem_ = Problem::too_many_numbers;
    return 0;
  }
  if (2 * (made_.nodes.size() + 1) > buckets_.size()) {
    grow();
    place = bucket(op, arg, numbers);
  }
  lines_.append(line_);
  const int32_t made = made_.add(op, a, b, c, numbers);
  buckets_[place] = made + 1;
  return made;
}

int32_t Builder::constant(double value)
{
  if (!std::isfinite(value)) {
    problem_ = problem_ == Problem::none ? Problem::not_finite : problem_;
    return 0;
  }
  return add(Op::constant, -1, -1, -1, util::span<const double>(&value, 1));
}

double Builder::calculate(Op op, double a, double b, double c)
{
  switch (op) {
    case Op::add:
      return a + b;
    case Op::sub:
      return a - b;
    case Op::mul:
      return a * b;
    case Op::div:
      return a / b;
    case Op::min:
    case Op::both:
      return smaller(a, b);
    case Op::max:
    case Op::either:
      return larger(a, b);
    case Op::abs:
      return std::fabs(a);
    case Op::floor:
      return std::floor(a);
    case Op::norm2:
      return std::sqrt(a * a + b * b);
    case Op::norm3:
      return std::sqrt(a * a + b * b + c * c);
    case Op::sqrt:
      return std::sqrt(a);
    case Op::sin:
      return detmath::sin(a);
    case Op::cos:
      return detmath::cos(a);
    case Op::exp:
      return detmath::exp(a);
    case Op::log:
      return detmath::log(a);
    case Op::pow:
      return power(a, b);
    case Op::atan2:
      return detmath::atan2(a, b);
    case Op::mod:
      return std::fabs(a / b) < kMostQuotient ? mod_remainder(a, floor_small(a / b), b) : mod_large(a, b);
    case Op::less:
      return a < b ? 1 : 0;
    case Op::less_equal:
      return a <= b ? 1 : 0;
    case Op::where:
      return a != 0 ? b : c;
    case Op::smooth_union:
      return smooth_union(a, b, c);
    default:
      return 0;
  }
}

int32_t Builder::condition(int32_t a)
{
  if (problem_ != Problem::none) {
    return 0;
  }
  if (is_constant(a)) {
    return constant(value(a) != 0 ? 1 : 0);
  }
  if (is_condition(made_.nodes[a].op)) {
    return a;
  }
  const int32_t zero = constant(0);
  const int32_t below = make(Op::less, a, zero);
  const int32_t above = make(Op::less, zero, a);
  return make(Op::either, below, above);
}

int32_t Builder::simpler(Op op, int32_t a, int32_t b, int32_t c)
{
  switch (op) {
    case Op::add:
      return is(a, 0) ? b : is(b, 0) ? a : -1;
    case Op::sub:
      return is(b, 0) ? a : -1;
    case Op::mul:
      if (is(a, 0) || is(b, 0)) {
        return constant(0);
      }
      if (is(a, -1) || is(b, -1)) {
        /* -(-a) */
        const Formula::Node &other = made_.nodes[is(a, -1) ? b : a];
        if (other.op == Op::mul && (is(other.arg[0], -1) || is(other.arg[1], -1))) {
          return other.arg[is(other.arg[0], -1) ? 1 : 0];
        }
      }
      return is(a, 1) ? b : is(b, 1) ? a : -1;
    case Op::div:
      return is(b, 1) ? a : -1;
    case Op::min:
    case Op::max:
      return a == b ? a : -1;
    case Op::both:
      return a == b || is(b, 1) ? a : is(a, 1) ? b : is(a, 0) || is(b, 0) ? constant(0) : -1;
    case Op::either:
      return a == b || is(b, 0) ? a : is(a, 0) ? b : is(a, 1) || is(b, 1) ? constant(1) : -1;
    case Op::where:
      return b == c ? b : is_constant(a) ? (value(a) != 0 ? b : c) : -1;
    default:
      return -1;
  }
}

int32_t Builder::make(Op op, int32_t a, int32_t b, int32_t c)
{
  if (op == Op::both || op == Op::either) {
    a = condition(a);
    b = condition(b);
  }
  if (op == Op::where) {
    a = condition(a);
  }
  if (problem_ != Problem::none) {
    return 0;
  }
  if (op == Op::div && is(b, 0)) {
    problem_ = Problem::division_by_zero;
    return 0;
  }
  const int arguments = argument_count(op);
  if (is_constant(a) && (arguments < 2 || is_constant(b)) && (arguments < 3 || is_constant(c))) {
    return constant(calculate(op, value(a), arguments > 1 ? value(b) : 0, arguments > 2 ? value(c) : 0));
  }
  const int32_t found = simpler(op, a, b, c);
  return found >= 0 ? found : add(op, a, b, c, {});
}

int32_t Builder::negative(int32_t a)
{
  const int32_t minus = constant(-1);
  return make(Op::mul, minus, a);
}

int32_t Builder::pow(int32_t a, double exponent)
{
  if (problem_ != Problem::none || exponent == 1) {
    return a;
  }
  if (is_constant(a)) {
    return constant(calculate(Op::pow, value(a), exponent, 0));
  }
  return add(Op::pow, a, -1, -1, util::span<const double>(&exponent, 1));
}

int32_t Builder::mark(int32_t a, int32_t part)
{
  const double number = part;
  return add(Op::mark, a, -1, -1, util::span<const double>(&number, 1));
}

int32_t Builder::shape(Op op, const int32_t (&point)[3], util::span<const double> numbers)
{
  return add(op, point[0], point[1], point[2], numbers);
}

bool Builder::finish(int32_t root, Formula &out, util::Vector<int32_t> &lines) const
{
  util::Vector<int32_t> index;
  index.resize(size_t(root) + 1); /* first 1 for a needed node, then its new index */
  index[root] = 1;
  for (int32_t i = root; i >= 0; i--) {
    for (const int32_t a : made_.nodes[i].arg) {
      if (index[i] && a >= 0) {
        index[a] = 1;
      }
    }
  }
  if (!index[0] && (root < 1 || !index[1]) && (root < 2 || !index[2])) {
    return false;
  }
  for (int32_t i = 0; i <= root; i++) {
    if (!index[i]) {
      continue;
    }
    const Formula::Node &node = made_.nodes[i];
    const auto moved = [&](int32_t a) { return a >= 0 ? index[a] : -1; };
    lines.append(lines_[i]);
    index[i] = out.add(node.op, moved(node.arg[0]), moved(node.arg[1]), moved(node.arg[2]),
                       {made_.numbers.data() + node.first_number, size_t(node.number_count)});
  }
  return true;
}

} // namespace ubertopo::implicit::lang
