#include "ubertopo/implicit/lang/calculate.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "litestl/math/detmath.h"
#include "ubertopo/implicit/eval/rounding.h"
#include "ubertopo/implicit/lang/arrays.h"

namespace ubertopo::implicit::lang {

namespace detmath = litestl::math::detmath;

namespace {

constexpr double kPi = 0x1.921fb54442d18p+1;
constexpr double kNotANumber = std::numeric_limits<double>::quiet_NaN();
/* Whole exponents up to this are products. */
constexpr double kMostProducts = 1000;

bool is_whole(double a)
{
  return std::floor(a) == a;
}

/* ---- known numbers ---- */

/** Python's `%`: the result has the sign of b. fmod() is exact. */
double modulo(double a, double b)
{
  const double r = std::fmod(a, b);
  return r == 0 ? std::copysign(0.0, b) : (r < 0) != (b < 0) ? r + b : r;
}

/** Python's `//` */
double floor_divide(double a, double b)
{
  if (b == 0) {
    return kNotANumber;
  }
  const double quotient = (a - modulo(a, b)) / b; /* nearly whole */
  const double below = std::floor(quotient);
  return quotient - below > 0.5 ? below + 1 : below;
}

/** a^n by squares. Builder nodes are made in the same order, so both give the same bits. */
double product_power(double a, int n)
{
  if (n == 1) {
    return a;
  }
  if (n % 2) {
    return product_power(a, n - 1) * a;
  }
  const double half = product_power(a, n / 2);
  return half * half;
}

double known_power(double a, double e)
{
  if (e == 0) {
    return 1;
  }
  if (e < 0) {
    return 1 / known_power(a, -e);
  }
  if (is_whole(e) && e <= kMostProducts) {
    return product_power(a, int(e));
  }
  if (e == 0.5) {
    return std::sqrt(a);
  }
  if (a < 0) {
    const double size = is_whole(e) ? power(-a, e) : kNotANumber;
    return std::fmod(e, 2) != 0 ? -size : size;
  }
  return power(a, e);
}

double known(Fn fn, double a, double b, double c)
{
  switch (fn) {
    case Fn::add:
      return a + b;
    case Fn::subtract:
      return a - b;
    case Fn::multiply:
      return a * b;
    case Fn::divide:
      return a / b;
    case Fn::floor_divide:
      return floor_divide(a, b);
    case Fn::modulo:
      return modulo(a, b);
    case Fn::power:
      return known_power(a, b);
    case Fn::minimum:
      return smaller(a, b);
    case Fn::maximum:
      return larger(a, b);
    case Fn::hypot:
      return std::sqrt(a * a + b * b);
    case Fn::arctan2:
      return detmath::atan2(a, b);
    case Fn::less:
      return a < b;
    case Fn::less_equal:
      return a <= b;
    case Fn::greater:
      return a > b;
    case Fn::greater_equal:
      return a >= b;
    case Fn::equal:
      return a == b;
    case Fn::not_equal:
      return a != b;
    case Fn::logic_and:
      return a != 0 && b != 0;
    case Fn::logic_or:
      return a != 0 || b != 0;
    case Fn::bits_and:
      return double(int64_t(a) & int64_t(b));
    case Fn::bits_or:
      return double(int64_t(a) | int64_t(b));
    case Fn::negate:
      return -a;
    case Fn::logic_not:
      return a == 0;
    case Fn::bits_not:
      return -a - 1;
    case Fn::abs:
      return std::fabs(a);
    case Fn::sign:
      return a > 0 ? 1 : a < 0 ? -1 : 0;
    case Fn::floor:
      return std::floor(a);
    case Fn::ceil:
      return -std::floor(-a);
    case Fn::sqrt:
      return std::sqrt(a);
    case Fn::exp:
      return detmath::exp(a);
    case Fn::log:
      return detmath::log(a);
    case Fn::sin:
      return detmath::sin(a);
    case Fn::cos:
      return detmath::cos(a);
    case Fn::tan:
      return detmath::sin(a) / detmath::cos(a);
    case Fn::arcsin:
      return detmath::atan2(a, std::sqrt((1 - a) * (1 + a)));
    case Fn::arccos:
      return detmath::atan2(std::sqrt((1 - a) * (1 + a)), a);
    case Fn::radians:
      return a * (kPi / 180);
    case Fn::degrees:
      return a * (180 / kPi);
    case Fn::length3:
      return std::sqrt(a * a + b * b + c * c);
    case Fn::where:
      return a != 0 ? b : c;
  }
  return kNotANumber;
}

/* ---- whole numbers ---- */

constexpr int64_t kLargest = std::numeric_limits<int64_t>::max();

int64_t size_of(int64_t a)
{
  return a < 0 ? -a : a;
}

/** False if the result is too large. */
bool whole_product(int64_t a, int64_t b, int64_t &out)
{
  if (b != 0 && size_of(a) > kLargest / size_of(b)) {
    return false;
  }
  out = a * b;
  return true;
}

bool whole_power(int64_t a, int64_t e, int64_t &out)
{
  if (e < 0 || (e > 63 && size_of(a) > 1)) {
    return false;
  }
  out = 1;
  for (int64_t i = e > 63 ? e % 2 : e; i > 0; i--) { /* above 63, a is -1, 0 or 1 */
    if (!whole_product(out, a, out)) {
      return false;
    }
  }
  if (e > 0 && a == 0) {
    out = 0;
  }
  return true;
}

/** Exact, as in Python. False if the operation isn't one of whole numbers, or its result has no place in 63 bits. No
 * operand is -2^63. */
bool whole_result(Fn fn, int64_t a, int64_t b, int64_t c, Value &out)
{
  int64_t result = 0;
  switch (fn) {
    case Fn::less:
      out = Value::of_truth(a < b);
      return true;
    case Fn::less_equal:
      out = Value::of_truth(a <= b);
      return true;
    case Fn::greater:
      out = Value::of_truth(a > b);
      return true;
    case Fn::greater_equal:
      out = Value::of_truth(a >= b);
      return true;
    case Fn::equal:
      out = Value::of_truth(a == b);
      return true;
    case Fn::not_equal:
      out = Value::of_truth(a != b);
      return true;
    case Fn::subtract:
      b = -b;
      [[fallthrough]];
    case Fn::add:
      if (b > 0 ? a > kLargest - b : a < -kLargest - b) {
        return false;
      }
      result = a + b;
      break;
    case Fn::multiply:
      if (!whole_product(a, b, result)) {
        return false;
      }
      break;
    case Fn::power:
      if (!whole_power(a, b, result)) {
        return false;
      }
      break;
    case Fn::floor_divide:
      if (b == 0) {
        return false;
      }
      result = a / b - (a % b != 0 && (a < 0) != (b < 0));
      break;
    case Fn::modulo:
      if (b == 0) {
        return false;
      }
      result = a % b;
      result += result != 0 && (result < 0) != (b < 0) ? b : 0;
      break;
    case Fn::minimum:
      result = std::min(a, b);
      break;
    case Fn::maximum:
      result = std::max(a, b);
      break;
    case Fn::negate:
      result = -a;
      break;
    case Fn::abs:
      result = size_of(a);
      break;
    case Fn::sign:
      result = (a > 0) - (a < 0);
      break;
    case Fn::where:
      result = a != 0 ? b : c;
      break;
    case Fn::bits_and:
      result = a & b;
      break;
    case Fn::bits_or:
      result = a | b;
      break;
    case Fn::bits_not:
      result = ~a;
      break;
    default:
      return false;
  }
  if (result < -kLargest) {
    return false;
  }
  out = Value::of_whole(result);
  return true;
}

/** Of truth values and whole numbers. */
bool exact(const Value &value, int64_t &out)
{
  out = value.is(Value::Kind::truth) ? value.truth : value.is(Value::Kind::whole) ? value.whole : 0;
  return value.is(Value::Kind::truth) || value.is(Value::Kind::whole);
}

/** Below 0 if a is less, 0 if they are equal, above 0 otherwise. */
int order_of_numbers(const Value &a, const Value &b)
{
  int64_t i = 0, j = 0;
  if (exact(a, i) && exact(b, j)) {
    return (i > j) - (i < j);
  }
  const double x = a.as_number(), y = b.as_number();
  return (x > y) - (x < y);
}

/** Why known() gave no finite number. */
bool explain(Context &context, Fn fn, double a, double b)
{
  switch (fn) {
    case Fn::divide:
    case Fn::floor_divide:
    case Fn::modulo:
      if (b == 0) {
        return context.fail({"there is a division by zero here"});
      }
      break;
    case Fn::power:
      if (a == 0) {
        return context.fail({"there is a division by zero here: 0 to a negative power"});
      }
      if (a < 0 && !is_whole(b)) {
        return context.fail({"a negative number (", a, ") can't be raised to the power ", b, ", which isn't whole"});
      }
      break;
    case Fn::sqrt:
      return context.fail({"this is the square root of a negative number, ", a});
    case Fn::log:
      return context.fail({"this is the logarithm of ", a, ", which isn't above 0"});
    case Fn::sin:
    case Fn::cos:
    case Fn::tan:
      return context.fail({"the angle ", a, " is too large"});
    case Fn::arcsin:
    case Fn::arccos:
      return context.fail({a, " isn't a sine or cosine: those are from -1 to 1"});
    default:
      break;
  }
  return context.fail({"the result is too large"});
}

/* ---- nodes ---- */

int32_t power_node(Builder &b, int32_t a, double e)
{
  if (e == 0) {
    return b.constant(1);
  }
  if (e < 0) {
    const int32_t below = power_node(b, a, -e);
    const int32_t one = b.constant(1);
    return b.make(Op::div, one, below);
  }
  if (e == 1) {
    return a;
  }
  if (is_whole(e)) {
    const bool odd = std::fmod(e, 2) != 0;
    const int32_t part = power_node(b, a, odd ? e - 1 : e / 2);
    return b.make(Op::mul, part, odd ? a : part);
  }
  return e == 0.5 ? b.make(Op::sqrt, a) : b.pow(a, e);
}

/** sqrt((1 - a)(1 + a)) */
int32_t other_side(Builder &b, int32_t a)
{
  const int32_t one = b.constant(1);
  const int32_t less = b.make(Op::sub, one, a);
  const int32_t more = b.make(Op::add, one, a);
  const int32_t product = b.make(Op::mul, less, more);
  return b.make(Op::sqrt, product);
}

/** The operation as nodes; -1 with a fault if there is none. The order in which nodes are made mustn't depend on the
 * compiler, so no call has two others as arguments. */
int32_t node(Context &context, Fn fn, int32_t x, int32_t y, int32_t z)
{
  Builder &b = context.builder;
  switch (fn) {
    case Fn::add:
      return b.make(Op::add, x, y);
    case Fn::subtract:
      return b.make(Op::sub, x, y);
    case Fn::multiply:
      return b.make(Op::mul, x, y);
    case Fn::divide:
      return b.make(Op::div, x, y);
    case Fn::floor_divide: {
      const int32_t quotient = b.make(Op::div, x, y);
      return b.make(Op::floor, quotient);
    }
    case Fn::modulo: {
      if (!b.is_constant(y)) {
        context.fail({"the number after `%` or in `np.mod` can't depend on p. Write `a - b*np.floor(a/b)`."});
        return -1;
      }
      const double q = b.value(y);
      if (q == 0) {
        context.fail({"there is a division by zero here"});
        return -1;
      }
      if (q > 0) {
        return b.make(Op::mod, x, y);
      }
      const int32_t minus = b.negative(x);
      const int32_t by = b.constant(-q);
      const int32_t rest = b.make(Op::mod, minus, by);
      return b.negative(rest);
    }
    case Fn::power:
      if (!b.is_constant(y)) {
        context.fail(
            {"an exponent can't depend on p. If only the exponent does, write `np.exp(x*np.log(a))` for `a**x`."});
        return -1;
      }
      if (is_whole(b.value(y)) && std::fabs(b.value(y)) > kMostProducts) {
        context.fail({"a whole exponent can be at most ", kMostProducts, " here"});
        return -1;
      }
      return power_node(b, x, b.value(y));
    case Fn::minimum:
      return b.make(Op::min, x, y);
    case Fn::maximum:
      return b.make(Op::max, x, y);
    case Fn::hypot:
      return b.make(Op::norm2, x, y);
    case Fn::arctan2:
      return b.make(Op::atan2, x, y);
    case Fn::less:
      return b.make(Op::less, x, y);
    case Fn::less_equal:
      return b.make(Op::less_equal, x, y);
    case Fn::greater:
      return b.make(Op::less, y, x);
    case Fn::greater_equal:
      return b.make(Op::less_equal, y, x);
    case Fn::equal: {
      const int32_t below = b.make(Op::less_equal, x, y);
      const int32_t above = b.make(Op::less_equal, y, x);
      return b.make(Op::both, below, above);
    }
    case Fn::not_equal: {
      const int32_t below = b.make(Op::less, x, y);
      const int32_t above = b.make(Op::less, y, x);
      return b.make(Op::either, below, above);
    }
    case Fn::logic_and:
      return b.make(Op::both, x, y);
    case Fn::logic_or:
      return b.make(Op::either, x, y);
    case Fn::logic_not: {
      if (b.is_condition_node(x) || b.is_constant(x)) {
        const int32_t half = b.constant(0.5);
        return b.make(Op::less, x, half);
      }
      const int32_t zero = b.constant(0);
      return node(context, Fn::equal, x, zero, -1);
    }
    case Fn::negate:
      return b.negative(x);
    case Fn::abs:
      return b.make(Op::abs, x);
    case Fn::sign: {
      const int32_t zero = b.constant(0);
      const int32_t one = b.constant(1);
      const int32_t minus_one = b.constant(-1);
      const int32_t above = b.make(Op::less, zero, x);
      const int32_t below = b.make(Op::less, x, zero);
      const int32_t rest = b.make(Op::where, below, minus_one, zero);
      return b.make(Op::where, above, one, rest);
    }
    case Fn::floor:
      return b.make(Op::floor, x);
    case Fn::ceil: {
      const int32_t minus = b.negative(x);
      const int32_t below = b.make(Op::floor, minus);
      return b.negative(below);
    }
    case Fn::sqrt:
      return b.make(Op::sqrt, x);
    case Fn::exp:
      return b.make(Op::exp, x);
    case Fn::log:
      return b.make(Op::log, x);
    case Fn::sin:
      return b.make(Op::sin, x);
    case Fn::cos:
      return b.make(Op::cos, x);
    case Fn::tan: {
      const int32_t s = b.make(Op::sin, x);
      const int32_t c = b.make(Op::cos, x);
      return b.make(Op::div, s, c);
    }
    case Fn::arcsin: {
      const int32_t other = other_side(b, x);
      return b.make(Op::atan2, x, other);
    }
    case Fn::arccos: {
      const int32_t other = other_side(b, x);
      return b.make(Op::atan2, other, x);
    }
    case Fn::radians: {
      const int32_t factor = b.constant(kPi / 180);
      return b.make(Op::mul, x, factor);
    }
    case Fn::degrees: {
      const int32_t factor = b.constant(180 / kPi);
      return b.make(Op::mul, x, factor);
    }
    case Fn::length3:
      return b.make(Op::norm3, x, y, z);
    case Fn::where:
      return b.make(Op::where, x, y, z);
    case Fn::bits_and:
    case Fn::bits_or:
    case Fn::bits_not:
      break;
  }
  return -1;
}

/* ---- shapes ---- */

constexpr int32_t kAllPoints = -1; /* NumPy's n, which isn't known */

struct Operand {
  const Array *array = nullptr;
  const Points *points = nullptr;
  double scalar = 0;
  NumberType type = NumberType::number;
  int32_t dimensions = 0;
  int32_t size[2] = {1, 1}; /* aligned at the end: (k,) is {1, k}, and (n,) is {1, n} */

  /** At row i and column j of the result. */
  double known(int32_t i, int32_t j) const
  {
    return array ? array->data[(size[0] == 1 ? 0 : i) * size[1] + (size[1] == 1 ? 0 : j)] : scalar;
  }
  int32_t node(Builder &builder, int32_t j) const
  {
    return points ? points->node[points->columns > 1 ? j : 0] : builder.constant(known(0, j));
  }
};

bool operand(Context &context, const Value &value, Operand &out)
{
  switch (value.kind) {
    case Value::Kind::truth:
    case Value::Kind::whole:
    case Value::Kind::number:
      out.scalar = value.as_number();
      out.type = value.type();
      return true;
    case Value::Kind::list:
    case Value::Kind::tuple:
    case Value::Kind::range: {
      bool points = false;
      if (!has_points(context, value, points)) {
        return false;
      }
      if (points) {
        return context.fail({"a list of values for each point can't be calculated with. Calculate with each element by "
                             "itself, or write `np.stack([x, y, z], axis=1)` for points."});
      }
      if (!to_array(context, value, out.array)) {
        return false;
      }
      break;
    }
    case Value::Kind::array:
      out.array = value.array;
      break;
    case Value::Kind::points:
      out.points = value.points;
      out.type = value.points->condition ? NumberType::truth : NumberType::number;
      out.dimensions = value.points->columns ? 2 : 1;
      out.size[0] = value.points->columns ? kAllPoints : 1;
      out.size[1] = value.points->columns ? value.points->columns : kAllPoints;
      return true;
    case Value::Kind::rows:
      return context.fail(
          {"values that are stacked with `axis=0` can only be combined, as in `np.min(..., axis=0)`. To "
           "calculate with them, stack them with `axis=1`."});
    case Value::Kind::none:
      return context.fail({"`None` can't be used in a calculation. Does the function that made it end with `return`?"});
    case Value::Kind::text:
      return context.fail(
          {"texts can't be calculated with or joined. To number parts, write the number as the fourth argument, as in "
           "`part(d, 'limb', 'steel', i)`."});
    default: {
      const util::string what = describe(value);
      return context.fail(
          {std::string_view(what), " can't be used in a calculation. Are its arguments in parentheses missing?"});
    }
  }
  out.type = out.array->type;
  out.dimensions = out.array->dimensions;
  out.size[0] = out.dimensions == 1 ? 1 : out.array->size[0];
  out.size[1] = out.dimensions == 1 ? out.array->size[0] : out.array->size[1];
  return true;
}

bool shapes_dont_fit(Context &context, util::span<const Value> values, const Operand *operands)
{
  bool one_for_each = false;
  util::string all;
  for (size_t i = 0; i < values.size(); i++) {
    const util::string what = describe(values[i]);
    Piece(i == 0 ? "" : i + 1 == values.size() ? " and " : ", ").append_to(all);
    Piece(std::string_view(what)).append_to(all);
    one_for_each |= operands[i].size[1] == kAllPoints;
  }
  if (one_for_each) {
    return context.fail({std::string_view(all),
                         " can't be combined. Write `x[:, None]` for the one with one number for each "
                         "point, or calculate with single columns such as `p[:, 0]`."});
  }
  return context.fail({std::string_view(all), " can't be combined: their shapes don't fit together"});
}

/** The type of the result, for known numbers and conditions. */
NumberType result_type(Fn fn, const Operand *operands, size_t count, bool scalars)
{
  if (fn >= Fn::less && fn <= Fn::logic_or) {
    return NumberType::truth;
  }
  NumberType type = NumberType::truth; /* the most general one of the operands */
  for (size_t i = fn == Fn::where ? 1 : 0; i < count; i++) {
    type = std::max(type, operands[i].type);
  }
  const NumberType at_least_whole = std::max(type, NumberType::whole);
  switch (fn) {
    case Fn::logic_not:
      return NumberType::truth;
    case Fn::add:
    case Fn::multiply: /* of conditions: "or", "and", but True + True is 2 */
      return scalars ? at_least_whole : type;
    case Fn::minimum:
    case Fn::maximum:
    case Fn::abs:
    case Fn::where:
    case Fn::subtract:
    case Fn::floor_divide:
    case Fn::modulo:
    case Fn::power:
    case Fn::negate:
    case Fn::sign:
    case Fn::bits_and:
    case Fn::bits_or:
    case Fn::bits_not:
      return at_least_whole;
    default:
      return NumberType::number;
  }
}

} // namespace

bool apply(Context &context, Fn fn, util::span<const Value> values, Value &out)
{
  Operand operands[3];
  const size_t count = values.size();
  int64_t whole[3] = {0, 0, 0};
  bool all_whole = true;
  for (size_t i = 0; i < count; i++) {
    all_whole = exact(values[i], whole[i]) && all_whole;
  }
  if (all_whole && whole_result(fn, whole[0], whole[1], whole[2], out)) {
    return true;
  }
  int32_t dimensions = 0, size[2] = {1, 1};
  bool any_points = false;
  for (size_t i = 0; i < count; i++) {
    if (!operand(context, values[i], operands[i])) {
      return false;
    }
    dimensions = std::max(dimensions, operands[i].dimensions);
    any_points |= operands[i].points != nullptr;
  }
  for (size_t i = 0; i < count; i++) {
    for (int axis = 0; axis < 2; axis++) {
      const int32_t s = operands[i].size[axis];
      if (s != 1 && size[axis] != 1 && s != size[axis]) {
        return shapes_dont_fit(context, values, operands);
      }
      size[axis] = s != 1 ? s : size[axis];
    }
  }
  if (any_points && (size[1] == kAllPoints ? dimensions != 1 : size[0] != kAllPoints)) {
    return shapes_dont_fit(context, values, operands); /* (n,) with (k, 1) */
  }
  NumberType type = result_type(fn, operands, count, dimensions == 0);
  if (type == NumberType::truth && dimensions > 0) {
    fn = fn == Fn::add ? Fn::logic_or : fn == Fn::multiply ? Fn::logic_and : fn;
  }

  if (any_points) {
    Points *points;
    if (!make_points(context, size[1] == kAllPoints ? kOneNumber : size[1], type == NumberType::truth, points)) {
      return false;
    }
    for (int32_t j = 0; j < points->node_count(); j++) {
      int32_t x[3] = {-1, -1, -1};
      for (size_t i = 0; i < count; i++) {
        x[i] = operands[i].node(context.builder, j);
      }
      points->node[j] = node(context, fn, x[0], x[1], x[2]);
      if (points->node[j] < 0 || !context.built()) {
        return false;
      }
    }
    out = Value::of_points(points);
    return true;
  }

  Array *array = nullptr;
  double single = 0;
  if (dimensions > 0 &&
      !make_array(context, dimensions, size[dimensions == 1 ? 1 : 0], dimensions == 1 ? 1 : size[1], type, array))
  {
    return false;
  }
  double *to = array ? array->data : &single;
  for (int32_t i = 0; i < size[0]; i++) {
    for (int32_t j = 0; j < size[1]; j++) {
      const double a = operands[0].known(i, j), b = operands[1].known(i, j);
      if ((fn == Fn::modulo || fn == Fn::floor_divide) && std::fabs(a) > 0x1p53) {
        return context.fail({"the left side of ", fn == Fn::modulo ? "`%`" : "`//`", " is ", a,
                             ". The last digits of so large a number are lost, so the result would be wrong. Whole "
                             "numbers are exact up to 2**63 - 1."});
      }
      const double result = known(fn, a, b, operands[2].known(i, j));
      if (!std::isfinite(result)) {
        return explain(context, fn, a, b);
      }
      if (std::fabs(result) > kMostWhole || (fn == Fn::power && b < 0)) {
        type = NumberType::number;
      }
      *to++ = result;
    }
  }
  if (array) {
    out = Value::of_array(array);
  }
  else {
    out = Value::of(type, single);
  }
  return true;
}

bool apply(Context &context, Fn fn, const Value &a, const Value &b, Value &out)
{
  const Value both[2] = {a, b};
  return apply(context, fn, util::span<const Value>(both, 2), out);
}

/* ---- operators ---- */

namespace {

bool join(Context &context, const Value &a, const Value &b, Value &out)
{
  const bool tuples = a.is(Value::Kind::tuple) && b.is(Value::Kind::tuple);
  if (!make_list(context, tuples ? Value::Kind::tuple : Value::Kind::list, int64_t(a.list->count) + b.list->count, out))
  {
    return false;
  }
  Value *end = std::copy_n(a.list->items, a.list->count, out.list->items);
  std::copy_n(b.list->items, b.list->count, end);
  return true;
}

bool list_in_calculation(Context &context)
{
  return context.fail(
      {"a list or tuple can't be calculated with. Write `np.array(...)` for a vector. To repeat a value, "
       "write `[0 for i in range(n)]`."});
}

bool is_condition_value(const Value &a)
{
  return a.is(Value::Kind::truth) || (a.is(Value::Kind::points) && a.points->condition) ||
         (a.is(Value::Kind::array) && a.array->type == NumberType::truth);
}

/** Conditions and whole numbers have `&` and `|`, but not a condition with a number. */
bool calculate_bits(Context &context, Symbol symbol, const Value &a, const Value &b, Value &out)
{
  const bool is_and = symbol == Symbol::ampersand;
  if (is_condition_value(a) && is_condition_value(b)) {
    return apply(context, is_and ? Fn::logic_and : Fn::logic_or, a, b, out);
  }
  if (a.is(Value::Kind::whole) && b.is(Value::Kind::whole)) {
    return apply(context, is_and ? Fn::bits_and : Fn::bits_or, a, b, out);
  }
  return context.fail({is_and ? "both sides of `&`" : "both sides of `|`",
                       " have to be comparisons, in parentheses: `(x > 0) ",
                       is_and ? "&" : "|",
                       " (y > 0)`"});
}

} // namespace

bool calculate(Context &context, Symbol symbol, const Value &a, const Value &b, Value &out)
{
  if (a.is_sequence() || b.is_sequence()) {
    if (symbol == Symbol::plus && a.is_sequence() && b.is_sequence()) {
      return join(context, a, b, out);
    }
    const Value &other = a.is_sequence() ? b : a;
    if (other.is_sequence() || other.is_scalar()) {
      return list_in_calculation(context);
    }
  }
  switch (symbol) {
    case Symbol::plus:
      return apply(context, Fn::add, a, b, out);
    case Symbol::minus:
      return apply(context, Fn::subtract, a, b, out);
    case Symbol::star:
      return apply(context, Fn::multiply, a, b, out);
    case Symbol::slash:
      return apply(context, Fn::divide, a, b, out);
    case Symbol::slash_slash:
      return apply(context, Fn::floor_divide, a, b, out);
    case Symbol::percent:
      return apply(context, Fn::modulo, a, b, out);
    case Symbol::star_star:
      return apply(context, Fn::power, a, b, out);
    case Symbol::at:
      return matrix_product(context, a, b, out);
    case Symbol::ampersand:
    case Symbol::bar:
      return calculate_bits(context, symbol, a, b, out);
    default:
      return context.fail({"this operator isn't available"});
  }
}

bool calculate_sign(Context &context, Symbol symbol, const Value &a, Value &out)
{
  if (a.is_sequence()) {
    return list_in_calculation(context);
  }
  if (symbol == Symbol::minus) {
    return apply(context, Fn::negate, a, out);
  }
  if (symbol == Symbol::plus) {
    Operand checked;
    return operand(context, a, checked) && to_numbers(context, a, out);
  }
  if (a.is(Value::Kind::whole)) {
    return apply(context, Fn::bits_not, a, out);
  }
  if (!is_condition_value(a) && !a.is(Value::Kind::points)) { /* in values for each point, 0 is false */
    return context.fail({"`~` turns a condition around, as in `~(x > 0)`. For a number, write `-`."});
  }
  return apply(context, Fn::logic_not, a, out);
}

bool matrix_product(Context &context, const Value &a, const Value &b, Value &out)
{
  Operand x, y;
  if (!operand(context, a, x) || !operand(context, b, y)) {
    return false;
  }
  if (x.dimensions == 0 || y.dimensions == 0) {
    return context.fail({"`@` needs vectors or matrices. To multiply with a number, write `*`."});
  }
  if (y.points) {
    return context.fail({x.points
                             ? "`@` and `np.dot` can't combine two values for each point. Write `np.sum(a*b, axis=1)`."
                             : "values for each point have to be on the left side of `@`: `p @ matrix`, with the rows and "
                               "columns of the matrix exchanged"});
  }
  if (x.points && x.points->columns == 0) {
    return context.fail({"`@` would add up all points here. For a sum in each point, write `np.sum(..., axis=1)`."});
  }
  /* (rows, inner) times (inner, columns) */
  const bool vector = y.dimensions == 1;
  const int32_t inner = x.size[1], rows = x.size[0], columns = vector ? 1 : y.size[1];
  if (inner != (vector ? y.size[1] : y.size[0])) {
    const util::string left = describe(a), right = describe(b);
    return context.fail({"the sizes of the two sides of `@` don't fit: ", std::string_view(left), " and ",
                         std::string_view(right)});
  }
  const auto right = [&](int32_t k, int32_t j) { return y.array->data[vector ? k : k * columns + j]; };
  if (!context.step(int64_t(x.points ? 1 : rows) * columns * inner)) {
    return false;
  }
  if (x.points) {
    Points *points;
    if (!make_points(context, vector ? kOneNumber : columns, false, points)) {
      return false;
    }
    Builder &builder = context.builder;
    for (int32_t j = 0; j < columns; j++) {
      int32_t sum = -1;
      for (int32_t k = 0; k < inner; k++) {
        const int32_t factor = builder.constant(right(k, j));
        const int32_t term = builder.make(Op::mul, x.points->node[k], factor);
        sum = k == 0 ? term : builder.make(Op::add, sum, term);
      }
      points->node[j] = sum;
    }
    out = Value::of_points(points);
    return context.built();
  }

  NumberType type = std::max(std::max(x.type, y.type), NumberType::whole);
  double single = 0;
  Array *array = nullptr;
  if ((x.dimensions == 2 || !vector) && !make_array(context, x.dimensions == 2 && !vector ? 2 : 1,
                                                    x.dimensions == 2 ? rows : columns,
                                                    x.dimensions == 2 ? columns : 1, type, array))
  {
    return false;
  }
  double *to = array ? array->data : &single;
  for (int32_t i = 0; i < rows; i++) {
    for (int32_t j = 0; j < columns; j++) {
      double sum = 0;
      for (int32_t k = 0; k < inner; k++) {
        const double term = x.array->data[i * inner + k] * right(k, j);
        sum = k == 0 ? term : sum + term;
      }
      if (!std::isfinite(sum)) {
        return context.fail({"the result is too large"});
      }
      if (std::fabs(sum) > kMostWhole) {
        type = NumberType::number;
      }
      *to++ = sum;
    }
  }
  out = array ? Value::of_array(array) : Value::of(type, single);
  return true;
}

/* ---- comparisons and truth ---- */

namespace {

/** Whether both are the same thing in memory, which Python looks at first. */
bool identical(const Value &a, const Value &b)
{
  return a.kind == b.kind && ((a.has_list() && a.list == b.list) || (a.is(Value::Kind::array) && a.array == b.array) ||
                              (a.is(Value::Kind::points) && a.points == b.points));
}

/** The first place where two lists differ, or -1. */
bool first_difference(Context &context, const List &a, const List &b, int32_t &place);

/** Python's `==` for anything but arrays. */
bool same(Context &context, const Value &a, const Value &b, bool &out)
{
  out = false;
  if (identical(a, b)) {
    out = true;
    return true;
  }
  if (a.is(Value::Kind::array) || b.is(Value::Kind::array) || a.is(Value::Kind::points) || b.is(Value::Kind::points) ||
      a.is(Value::Kind::rows) || b.is(Value::Kind::rows))
  {
    return context.fail({"lists that contain arrays can't be compared"});
  }
  if (a.is_scalar() && b.is_scalar()) {
    out = order_of_numbers(a, b) == 0;
    return true;
  }
  if (a.kind != b.kind) {
    return true;
  }
  if (a.is_sequence()) {
    int32_t place = -1;
    if (a.list->count != b.list->count) {
      return true;
    }
    if (!first_difference(context, *a.list, *b.list, place)) {
      return false;
    }
    out = place < 0;
    return true;
  }
  out = a.is(Value::Kind::none) || (a.is(Value::Kind::text) && a.text() == b.text()) ||
        (a.is(Value::Kind::function) && a.function == b.function) ||
        (a.is(Value::Kind::library) && a.library == b.library);
  return !a.is(Value::Kind::text) || context.step(a.text_size / 64);
}

bool first_difference(Context &context, const List &a, const List &b, int32_t &place)
{
  if (!context.enter()) { /* lists can contain each other */
    return false;
  }
  place = -1;
  const int32_t both = std::min(a.count, b.count);
  for (int32_t i = 0; i < both; i++) {
    bool equal = false;
    if (!context.step() || !same(context, a.items[i], b.items[i], equal)) {
      return false;
    }
    if (!equal) {
      place = i;
      break;
    }
  }
  context.leave();
  return true;
}

/** Orders numbers and lists as Python does. @p out: below 0 if a is less, 0 if they are equal, above 0 otherwise. */
bool order(Context &context, const Value &first, const Value &second, int &out)
{
  Value a = first, b = second;
  while (true) {
    if (a.is_scalar() && b.is_scalar()) {
      out = order_of_numbers(a, b);
      return true;
    }
    if (!a.is_sequence() || a.kind != b.kind || a.is(Value::Kind::range)) {
      const util::string left = describe(a), right = describe(b);
      return context.fail({std::string_view(left), " can't be ordered with ", std::string_view(right)});
    }
    int32_t place = -1;
    if (!context.step() || !first_difference(context, *a.list, *b.list, place)) {
      return false;
    }
    if (place < 0) {
      out = a.list->count < b.list->count ? -1 : a.list->count > b.list->count ? 1 : 0;
      return true;
    }
    const Value left = a.list->items[place], right = b.list->items[place];
    a = left;
    b = right;
  }
}

} // namespace

bool compare(Context &context, Symbol symbol, const Value &a, const Value &b, Value &out)
{
  const auto has_array = [](const Value &v) {
    return v.is(Value::Kind::array) || v.is(Value::Kind::points) || v.is(Value::Kind::rows);
  };
  const bool equality = symbol == Symbol::equal || symbol == Symbol::not_equal;
  const bool numbers =
      (a.is_scalar() || has_array(a) || a.is_sequence()) && (b.is_scalar() || has_array(b) || b.is_sequence());
  if (numbers && (has_array(a) || has_array(b) || (a.is_scalar() && b.is_scalar()))) {
    const Fn fn = symbol == Symbol::less          ? Fn::less :
                  symbol == Symbol::less_equal    ? Fn::less_equal :
                  symbol == Symbol::greater       ? Fn::greater :
                  symbol == Symbol::greater_equal ? Fn::greater_equal :
                  symbol == Symbol::equal         ? Fn::equal :
                                                    Fn::not_equal;
    return apply(context, fn, a, b, out);
  }
  if (equality) {
    bool equal = false;
    if (!(has_array(a) || has_array(b)) && !same(context, a, b, equal)) {
      return false;
    }
    out = Value::of_truth(equal == (symbol == Symbol::equal));
    return true;
  }
  int sign = 0;
  if (!order(context, a, b, sign)) {
    return false;
  }
  out = Value::of_truth(symbol == Symbol::less          ? sign < 0 :
                        symbol == Symbol::less_equal    ? sign <= 0 :
                        symbol == Symbol::greater       ? sign > 0 :
                                                          sign >= 0);
  return true;
}

bool truth(Context &context, const Value &a, bool &out)
{
  switch (a.kind) {
    case Value::Kind::unset:
    case Value::Kind::none:
      out = false;
      return true;
    case Value::Kind::truth:
    case Value::Kind::whole:
    case Value::Kind::number:
      out = a.as_number() != 0;
      return true;
    case Value::Kind::text:
      out = a.text_size > 0;
      return true;
    case Value::Kind::function:
    case Value::Kind::library:
      out = true;
      return true;
    case Value::Kind::list:
    case Value::Kind::tuple:
    case Value::Kind::range:
      out = a.list->count > 0;
      return true;
    case Value::Kind::array:
      if (a.array->count() == 1) {
        out = a.array->data[0] != 0;
        return true;
      }
      return context.fail({"an array has several elements, so it isn't true or false. Compare a single element."});
    case Value::Kind::rows:
    case Value::Kind::points:
      return context.fail(
          {"this depends on p, so it isn't the same for all points. Use `np.where(condition, a, b)` instead "
           "of `if`, `&`, `|` and `~` instead of `and`, `or` and `not`, and `np.minimum` and "
           "`np.maximum` instead of `min` and `max`."});
  }
  return false;
}

} // namespace ubertopo::implicit::lang
