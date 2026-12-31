#include "ubertopo/implicit/eval/formula.h"

#include <cmath>
#include <iterator>

namespace ubertopo::implicit {

namespace {

struct OpInfo {
  std::string_view name;
  int arguments;
};
constexpr OpInfo kOps[] = {
    {"x", 0},    {"y", 0},      {"z", 0},         {"const", 0}, {"add", 2},      {"sub", 2},   {"mul", 2},
    {"div", 2},  {"min", 2},    {"max", 2},       {"abs", 1},   {"floor", 1},    {"norm2", 2}, {"norm3", 3},
    {"sqrt", 1}, {"sin", 1},    {"cos", 1},       {"exp", 1},   {"log", 1},      {"pow", 1},   {"atan2", 2},
    {"mod", 2},  {"lt", 2},     {"le", 2},        {"and", 2},   {"or", 2},       {"where", 3}, {"smooth_union", 3},
    {"mark", 1}, {"sphere", 3}, {"ellipsoid", 3}, {"box", 3},   {"cylinder", 3}, {"cone", 3},  {"sweep", 3},
    {"extrude", 3},
};
static_assert(std::size(kOps) == size_t(kOpCount));

/* Squares and products of three of these are finite. */
constexpr double kMostNumber = 1e100;
constexpr double kLeastAxis = 1e-100;
constexpr double kMostPart = 2147483647;

const char *check_shape(Op op, util::span<const double> v)
{
  const size_t n = v.size();
  bool count_ok = false;
  switch (op) {
    case Op::sphere:
      count_ok = n == 1;
      break;
    case Op::ellipsoid:
      count_ok = n == 3;
      break;
    case Op::box:
      count_ok = n == 5;
      break;
    case Op::cylinder:
      count_ok = n == 4;
      break;
    case Op::cone:
      count_ok = n == 8;
      break;
    case Op::sweep:
      count_ok = n >= 8 && n % 4 == 0;
      break;
    case Op::extrude:
      count_ok = n >= 7 && n % 2 == 1;
      break;
    default:
      break;
  }
  if (!count_ok) {
    return "wrong number of constants for this shape";
  }
  for (const double a : v) {
    if (!(std::fabs(a) <= kMostNumber)) {
      return "a constant of a shape isn't finite or is too large";
    }
  }
  if (op == Op::ellipsoid) {
    for (const double a : v) {
      if (!(a >= kLeastAxis)) {
        return "an ellipsoid needs positive half axes";
      }
    }
  }
  if (op == Op::extrude) {
    const size_t count = (n - 1) / 2;
    for (size_t i = 0; i < count; i++) {
      const size_t j = i ? i - 1 : count - 1;
      const double dx = v[1 + 2 * i] - v[1 + 2 * j], dy = v[2 + 2 * i] - v[2 + 2 * j];
      if (!(dx * dx + dy * dy >= kLeastAxis)) {
        return "an outline has the same vertex twice in a row";
      }
    }
  }
  return nullptr;
}

} // namespace

int argument_count(Op op)
{
  return kOps[int(op)].arguments;
}

std::string_view op_name(Op op)
{
  return kOps[int(op)].name;
}

bool op_from_name(std::string_view name, Op &op)
{
  for (int i = 0; i < kOpCount; i++) {
    if (kOps[i].name == name) {
      op = Op(i);
      return true;
    }
  }
  return false;
}

int32_t Formula::add(Op op, int32_t a, int32_t b, int32_t c, util::span<const double> its_numbers)
{
  Node node;
  node.op = op;
  node.arg[0] = a;
  node.arg[1] = b;
  node.arg[2] = c;
  node.first_number = int32_t(numbers.size());
  node.number_count = int32_t(its_numbers.size());
  for (const double v : its_numbers) {
    numbers.append(v);
  }
  nodes.append(node);
  root = int32_t(nodes.size()) - 1;
  return root;
}

int32_t Formula::constant(double value)
{
  return add(Op::constant, -1, -1, -1, util::span<const double>(&value, 1));
}

int32_t Formula::pow(int32_t node, double exponent)
{
  return add(Op::pow, node, -1, -1, util::span<const double>(&exponent, 1));
}

int32_t Formula::mark(int32_t node, int32_t part)
{
  const double number = part;
  return add(Op::mark, node, -1, -1, util::span<const double>(&number, 1));
}

FormulaError check(const Formula &formula)
{
  const int32_t count = int32_t(formula.nodes.size());
  if (formula.root < 0 || formula.root >= count) {
    return {"the root isn't a node"};
  }
  for (int32_t i = 0; i < count; i++) {
    const Formula::Node &node = formula.nodes[i];
    if (int(node.op) >= kOpCount) {
      return {"unknown operation", i};
    }
    const int arguments = argument_count(node.op);
    for (int j = 0; j < 3; j++) {
      if (j < arguments && node.arg[j] < 0) {
        return {"an argument is missing", i};
      }
      if (j < arguments && node.arg[j] >= i) {
        return {"an argument doesn't come before its node", i};
      }
      if (j >= arguments && node.arg[j] != -1) {
        return {"too many arguments", i};
      }
    }
    if (node.first_number < 0 || node.number_count < 0 ||
        size_t(node.first_number) + size_t(node.number_count) > formula.numbers.size())
    {
      return {"the constants of this node are missing", i};
    }
    const util::span<const double> numbers(formula.numbers.data() + node.first_number, size_t(node.number_count));
    if (is_shape(node.op)) {
      if (const char *message = check_shape(node.op, numbers)) {
        return {message, i};
      }
    }
    else if (numbers.size() != (has_one_number(node.op) ? 1u : 0u)) {
      return {"wrong number of constants", i};
    }
    else if (node.op == Op::constant && !std::isfinite(numbers[0])) {
      return {"a constant isn't finite", i};
    }
    else if (node.op == Op::pow && !(numbers[0] > 0 && std::isfinite(numbers[0]))) {
      return {"the exponent of `pow` isn't a finite number above 0", i};
    }
    else if (node.op == Op::mark &&
             !(numbers[0] >= 0 && numbers[0] <= kMostPart && std::floor(numbers[0]) == numbers[0]))
    {
      return {"a part's number isn't a whole number from 0 to 2147483647", i};
    }

    const auto is_condition_node = [&](int j) { return is_condition(formula.nodes[node.arg[j]].op); };
    if (node.op == Op::where && !is_condition_node(0)) {
      return {"the condition of `where` isn't a comparison", i};
    }
    if ((node.op == Op::both || node.op == Op::either) && !(is_condition_node(0) && is_condition_node(1))) {
      return {"`and` and `or` need comparisons", i};
    }
    if (node.op == Op::mod) {
      const Formula::Node &by = formula.nodes[node.arg[1]];
      if (by.op != Op::constant || !(formula.numbers[by.first_number] > 0)) {
        return {"`mod` needs a positive constant", i};
      }
    }
  }
  return {};
}

} // namespace ubertopo::implicit
