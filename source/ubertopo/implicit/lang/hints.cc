#include "ubertopo/implicit/lang/hints.h"

#include "litestl/util/span.h"

namespace ubertopo::implicit::lang {

namespace {

struct Hint {
  std::string_view name, text;
};

constexpr Hint kNames[] = {
    {"round", "Write `np.floor(x + 0.5)`. A box and a cylinder have an argument `round`."},
    {"list", "Write `[x for x in values]`."},
    {"tuple", "Write `[x for x in values]`. Lists work wherever tuples do."},
    {"reversed", "Write `values[::-1]`."},
    {"sorted", "Write the values in the right order."},
    {"map", "Write `[f(x) for x in values]`."},
    {"filter", "Write `[x for x in values if ...]`."},
    {"any", "Use `max(...)` of the conditions. For conditions on p, combine them with `|`."},
    {"all", "Use `min(...)` of the conditions. For conditions on p, combine them with `&`."},
    {"pow", "Write `a**b`."},
    {"divmod", "Write `a // b` and `a % b`."},
    {"print", "Nothing can be printed."},
    {"str", "Texts can't be made from numbers."},
    {"bool", "Write a comparison, as in `x != 0`."},
    {"dict", "Use a list of tuples."},
    {"set", "Use a list."},
    {"isinstance", "Give each kind of value a function of its own."},
    {"type", "Give each kind of value a function of its own."},
    {"math", "Use `np`, which has `sin`, `cos`, `sqrt`, `pi` and more."},
    {"numpy", "It is called `np` here."},
    {"inf", "Use a large number, such as `1e9`."},
    {"sin", "Write `np.sin(x)`."},
    {"cos", "Write `np.cos(x)`."},
    {"tan", "Write `np.tan(x)`."},
    {"sqrt", "Write `np.sqrt(x)`."},
    {"exp", "Write `np.exp(x)`."},
    {"log", "Write `np.log(x)`."},
    {"hypot", "Write `np.hypot(x, y)`."},
    {"radians", "Write `np.radians(x)`."},
    {"atan2", "Write `np.arctan2(y, x)`."},
};

constexpr Hint kNp[] = {
    {"round", "Write `np.floor(x + 0.5)`."},
    {"rint", "Write `np.floor(x + 0.5)`."},
    {"zeros", "Write `[0 for i in range(n)]`, or `0*x` for one number for each point."},
    {"zeros_like", "Write `0*x`."},
    {"ones", "Write `[1 for i in range(n)]`, or `0*x + 1` for one number for each point."},
    {"ones_like", "Write `0*x + 1`."},
    {"full", "Write `[a for i in range(n)]`, or `0*x + a` for one number for each point."},
    {"full_like", "Write `0*x + a`."},
    {"eye", "Write the matrix out: `np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1]])`."},
    {"linspace", "Write `[a + (b - a)*i/(n - 1) for i in range(n)]`."},
    {"arange", "Write `[a*i for i in range(n)]`."},
    {"arctan", "Write `np.arctan2(y, x)` for the angle of `y/x`."},
    {"atan2", "Write `np.arctan2(y, x)`."},
    {"asin", "Write `np.arcsin(x)`."},
    {"acos", "Write `np.arccos(x)`."},
    {"atan", "Write `np.arctan2(y, x)` for the angle of `y/x`."},
    {"sinh", "Write `(np.exp(x) - np.exp(-x))/2`."},
    {"cosh", "Write `(np.exp(x) + np.exp(-x))/2`."},
    {"tanh", "Write `1 - 2/(1 + np.exp(2*x))`."},
    {"power", "Write `a**b`."},
    {"square", "Write `x*x`."},
    {"fabs", "Write `np.abs(x)`."},
    {"absolute", "Write `np.abs(x)`."},
    {"fmin", "Write `np.minimum(a, b)`."},
    {"fmax", "Write `np.maximum(a, b)`."},
    {"amin", "Write `np.min(values, axis=...)`."},
    {"amax", "Write `np.max(values, axis=...)`."},
    {"concatenate", "Join lists with `+`, or stack columns with `np.stack([...], axis=1)`."},
    {"hstack", "Write `np.stack([...], axis=1)`."},
    {"vstack", "Write `np.stack([...])`."},
    {"column_stack", "Write `np.stack([...], axis=1)`."},
    {"asarray", "Write `np.array(values)`."},
    {"inf", "Use a large number, such as `1e9`."},
    {"nan", "Every value has to be a finite number."},
    {"random", "Nothing is random here. For a rough surface, add sines."},
    {"logical_and", "Write `a & b`."},
    {"logical_or", "Write `a | b`."},
    {"logical_not", "Write `~a`."},
    {"deg2rad", "Write `np.radians(x)`."},
    {"rad2deg", "Write `np.degrees(x)`."},
    {"matmul", "Write `a @ b`."},
    {"einsum", "Write `np.sum(a*b, axis=1)` for the dot product at each point."},
    {"select", "Write one `np.where(condition, a, b)` inside another."},
    {"cbrt", "Write `np.sign(x)*np.abs(x)**(1/3)`."},
    {"log2", "Write `np.log(x)/np.log(2)`."},
    {"log10", "Write `np.log(x)/np.log(10)`."},
    {"trunc", "Write `np.sign(x)*np.floor(np.abs(x))`."},
    {"interp", "Write a comparison for each piece with `np.where(condition, a, b)`."},
    {"float64", "Write `float(x)`."},
};

std::string_view find(util::span<const Hint> hints, std::string_view name)
{
  for (const Hint &hint : hints) {
    if (hint.name == name) {
      return hint.text;
    }
  }
  return {};
}

} // namespace

std::string_view hint_for_name(std::string_view name)
{
  return find(kNames, name);
}

std::string_view hint_for_np(std::string_view name)
{
  return find(kNp, name);
}

void hint_for_attribute(std::string_view value, std::string_view name, util::string &out)
{
  const auto say = [&](std::initializer_list<Piece> pieces) {
    for (const Piece &piece : pieces) {
      piece.append_to(out);
    }
  };
  for (const std::string_view f : {"min", "max", "sum", "mean"}) {
    if (name == f) {
      say({"Write `np.", f, "(", value, ", axis=1)`."});
      return;
    }
  }
  for (const std::string_view f : {"clip", "dot"}) {
    if (name == f) {
      say({"Write `np.", f, "(", value, ", ...)`."});
      return;
    }
  }
  constexpr Hint hints[] = {
      {"T", "Write a turned matrix out, or turn points with `turn`."},
      {"shape", "The number of points isn't known, and a list has `len(...)`."},
      {"size", "The number of points isn't known, and a list has `len(...)`."},
      {"ndim", "Points have columns, and one number for each point has none."},
      {"copy", "It isn't needed: arrays never change. For a list, write `values[:]`."},
      {"astype", "It isn't needed: conditions become numbers where they have to be."},
      {"reshape", "For a column, write `x[:, None]`."},
      {"extend", "Write `values += [...]`."},
      {"insert", "Lists are joined with `+`, or grow with `.append(...)`."},
      {"pop", "Take a part of the list instead, as in `values[:-1]`."},
      {"all", "Combine conditions with `&`."},
      {"any", "Combine conditions with `|`."},
      {"x", "Write `p[:, 0]`."},
      {"y", "Write `p[:, 1]`."},
      {"z", "Write `p[:, 2]`."},
      {"format", "Texts can't be put together."},
      {"join", "Texts can't be put together."},
  };
  say({find(hints, name)});
}

} // namespace ubertopo::implicit::lang
