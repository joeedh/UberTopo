#include "ubertopo/implicit/lang/hints.h"

#include "litestl/util/span.h"
#include "ubertopo/implicit/lang/functions.h"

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
    {"print", "Leave it out."},
    {"str", "Texts can't be made from numbers. To number parts, write the number as the fourth argument, as in "
            "`part(d, 'limb', 'steel', i)`."},
    {"bool", "Write a comparison, as in `x != 0`."},
    {"dict", "Use a list of tuples."},
    {"set", "Use a list."},
    {"isinstance", "Give each kind of value a function of its own."},
    {"type", "Give each kind of value a function of its own."},
    {"math", "Use `np`, which has `sin`, `cos`, `sqrt`, `pi` and more."},
    {"numpy", "It is called `np` here."},
    {"inf", "Use a large number, such as `1e9`."},
    {"atan2", "Write `np.arctan2(y, x)`."},
    {"p", "The points are the argument of `sdf(p)`. Other functions that use them need an argument for them too."},
    {"x", "The x coordinates of the points are `p[:, 0]`. An axis is written as a text: `'x'`."},
    {"y", "The y coordinates of the points are `p[:, 1]`. An axis is written as a text: `'y'`."},
    {"z", "The z coordinates of the points are `p[:, 2]`. An axis is written as a text: `'z'`."},
    {"__name__", "Leave this block out. Only `sdf(p)` is called."},
    /* shapes and joints that other languages and libraries have */
    {"translate", "Write `move(p, (x, y, z))`."},
    {"rotate", "Write `turn(p, 'z', degrees)`."},
    {"rotate_x", "Write `turn(p, 'x', degrees)`."},
    {"rotate_y", "Write `turn(p, 'y', degrees)`."},
    {"rotate_z", "Write `turn(p, 'z', degrees)`."},
    {"scale", "Write the shape with other sizes."},
    {"difference", "Write `cut(d, tool)`."},
    {"subtract", "Write `cut(d, tool)`."},
    {"intersection", "Write `intersect(a, b)`."},
    {"smooth_min", "Write `smooth_union(a, b, k)`."},
    {"smin", "Write `smooth_union(a, b, k)`."},
    {"smooth_subtract", "Write `smooth_cut(d, tool, k)`."},
    {"smooth_difference", "Write `smooth_cut(d, tool, k)`."},
    {"smooth_intersection", "Write `smooth_intersect(a, b, k)`."},
    {"smooth_max", "Write `smooth_intersect(a, b, k)`."},
    {"smax", "Write `smooth_intersect(a, b, k)`."},
    {"torus", "Write `np.hypot(np.hypot(p[:, 0], p[:, 1]) - R, p[:, 2]) - r`."},
    {"capsule", "Write `cone(p, a, b, r, r)`."},
    {"plane", "The distance above the plane z = h is `p[:, 2] - h`."},
    {"polygon", "Write `extrude(p, outline, h)`."},
    {"prism", "Write `extrude(p, outline, h)`."},
};

constexpr Hint kNp[] = {
    {"round", "Write `np.floor(x + 0.5)`."},
    {"rint", "Write `np.floor(x + 0.5)`."},
    {"zeros", "Write `[0 for i in range(n)]` for a list. If all points have the same value, it is only a number: `0`."},
    {"zeros_like", "If all points have the same value, it is only a number: `0`."},
    {"ones", "Write `[1 for i in range(n)]` for a list. If all points have the same value, it is only a number: `1`."},
    {"ones_like", "If all points have the same value, it is only a number: `1`."},
    {"full", "Write `[a for i in range(n)]` for a list. If all points have the same value, it is only a number: `a`."},
    {"full_like", "If all points have the same value, it is only a number: `a`."},
    {"empty", "Write a list with all its values, as in `[f(i) for i in range(n)]`."},
    {"eye", "Write the matrix out: `np.array([[1, 0, 0], [0, 1, 0], [0, 0, 1]])`."},
    {"linspace", "Write `[a + (b - a)*i/(n - 1) for i in range(n)]`, or `/n` to leave out the end."},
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
    {"add", "Write `a + b`."},
    {"subtract", "Write `a - b`."},
    {"multiply", "Write `a*b`."},
    {"divide", "Write `a/b`."},
    {"negative", "Write `-x`."},
    {"fmod", "Write `np.mod(a, b)`. Its result has the sign of b."},
    {"remainder", "Write `np.mod(a, b)`."},
    {"prod", "Multiply the values one by one."},
    {"argmin", "To choose by the smaller value, write `np.where(a < b, c, d)`."},
    {"argmax", "To choose by the larger value, write `np.where(a > b, c, d)`."},
    {"append", "Write `values + [x]`."},
    {"newaxis", "Write `None`, as in `x[:, None]`."},
    {"transpose", "Write the array with its rows and columns exchanged. For points from coordinates, write "
                  "`np.stack([x, y, z], axis=1)`."},
    {"e", "Write `np.exp(1)`."},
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
    {"c_", "Write `np.stack([x, y, z], axis=1)`."},
    {"r_", "Join lists with `+`."},
    {"all", "Combine conditions with `&`."},
    {"any", "Combine conditions with `|`."},
    {"meshgrid", "Write one `for` inside another."},
    {"repeat", "Write `[a for i in range(n)]`."},
    {"tile", "Write `[a for i in range(n)]`."},
    {"heaviside", "Write `np.where(x < 0, 0, 1)`."},
    {"float64", "All numbers are of this type already. Leave it out."},
    {"float32", "All numbers are of the type `float`. Leave it out."},
};

/* Arguments that writers expect. An empty name: too many arguments. An empty function: any. */
struct ArgumentHint {
  std::string_view function, argument, text;
};
constexpr ArgumentHint kArguments[] = {
    {"minimum", "", "For more values, write `np.min([a, b, c], axis=0)`."},
    {"maximum", "", "For more values, write `np.max([a, b, c], axis=0)`."},
    {"min", "", "Write the values as a list: `np.min([a, b, c], axis=0)`."},
    {"max", "", "Write the values as a list: `np.max([a, b, c], axis=0)`."},
    {"hypot", "", "For three coordinates, write `np.linalg.norm(p, axis=1)`."},
    {"stack", "", "Write the values as a list: `np.stack([x, y, z], axis=1)`."},
    {"array", "", "Write the values as a list: `np.array([x, y, z])`."},
    {"move", "", "Write the vector in parentheses: `move(p, (x, y, z))`."},
    {"move", "x", "Write the vector in parentheses: `move(p, (x, y, z))`."},
    {"move", "y", "Write the vector in parentheses: `move(p, (x, y, z))`."},
    {"move", "z", "Write the vector in parentheses: `move(p, (x, y, z))`."},
    {"sqrt", "", "For a length, write `np.hypot(x, y)` or `np.linalg.norm(p, axis=1)`."},
    {"cut", "", "For several tools, write `cut(d, union(a, b))`."},
    {"smooth_union", "", "For more shapes, write one `smooth_union` inside another."},
    {"smooth_intersect", "", "For more shapes, write one `smooth_intersect` inside another."},
    {"intersect", "k", "For a rounded edge, write `smooth_intersect(a, b, k)`."},
    {"interp", "left", "Below the first number of `xp`, the first value of `fp` counts."},
    {"interp", "right", "Above the last number of `xp`, the last value of `fp` counts."},
    {"interp", "period", "Write `np.mod(x, period)` as the first argument."},
    {"union", "k", "For a rounded joint, write `smooth_union(a, b, k)`."},
    {"cut", "k", "For a rounded joint, write `smooth_cut(d, tool, k)`."},
    {"sphere", "", "To place a shape, move the points: `move(p, (x, y, z))`."},
    {"cylinder", "axis", "A cylinder stands along z. To lay it down, turn the points: `turn(p, 'x', 90)`."},
    {"cylinder", "", "To place a shape, move the points: `move(p, (x, y, z))`."},
    {"", "keepdims", "To make a column of the result, write `x[:, None]`."},
    {"", "dtype", "Leave it out."},
    {"", "center", "To place a shape, move the points: `move(p, (x, y, z))`."},
    {"", "centre", "To place a shape, move the points: `move(p, (x, y, z))`."},
    {"", "pos", "To place a shape, move the points: `move(p, (x, y, z))`."},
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

std::string_view hint_for_argument(std::string_view function, std::string_view argument)
{
  for (const ArgumentHint &hint : kArguments) {
    if (hint.argument == argument && (hint.function == function || hint.function.empty())) {
      return hint.text;
    }
  }
  return {};
}

void hint_for_attribute(const Value &value, std::string_view written, std::string_view name, util::string &out)
{
  const auto say = [&](std::initializer_list<Piece> pieces) {
    for (const Piece &piece : pieces) {
      piece.append_to(out);
    }
  };
  const bool points = value.is(Value::Kind::points);
  const bool columns = points && value.points->columns > 0;
  if (written.empty()) {
    written = columns ? "p" : "x";
  }
  for (const std::string_view f : {"min", "max", "sum", "mean"}) {
    if (name != f) {
      continue;
    }
    if (points && !columns) {
      say({"Each point is calculated by itself, so its values can't be combined with those of other points."});
      return;
    }
    say({"Write `np.", f, "(", written, columns ? ", axis=1)`." : ")`."});
    return;
  }
  for (const std::string_view f : {"clip", "dot"}) {
    if (name == f) {
      say({"Write `np.", f, "(", written, ", ...)`."});
      return;
    }
  }
  for (int i = 0; i < 3; i++) {
    if (name == std::string_view("xyz").substr(size_t(i), 1)) {
      say({"Write `", written, columns ? "[:, " : "[", i, "]`."});
      return;
    }
  }
  if (name == "T") {
    if (value.is(Value::Kind::rows)) {
      say({"Write `np.stack([x, y, z], axis=1)`, which has the coordinates of each point side by side."});
    }
    else if (columns) {
      say({"The columns are `", written, "[:, 0]`, `", written, "[:, 1]` and so on. To turn points, use `turn`."});
    }
    else {
      say({"Write the array with its rows and columns exchanged."});
    }
    return;
  }
  if (name == "reduce" && value.is(Value::Kind::library)) {
    const bool least = value.library->name == "minimum";
    if (least || value.library->name == "maximum") {
      say({"Write `np.", least ? "min" : "max", "([a, b, c], axis=0)`."});
    }
    return;
  }
  constexpr Hint hints[] = {
      {"copy", "It isn't needed, because arrays never change. For a list, write `values[:]`."},
      {"astype", "It isn't needed, because conditions become numbers where they have to be."},
      {"reshape", "For a column, write `x[:, None]`."},
      {"round", "Write `np.floor(x + 0.5)`."},
      {"extend", "Write `values += [...]`."},
      {"sort", "Write the values in the right order."},
      {"reverse", "Write `values[::-1]`."},
      {"remove", "Write `[v for v in values if ...]`."},
      {"flatten", "Write the values as one list."},
      {"tolist", "It isn't needed, because arrays work like lists in loops."},
      {"insert", "Lists are joined with `+`, or grow with `.append(...)`."},
      {"pop", "Take a part of the list instead, as in `values[:-1]`."},
      {"all", "Combine conditions with `&`."},
      {"any", "Combine conditions with `|`."},
      {"format", "Texts can't be put together. To number parts, write the number as the fourth argument, as in "
                 "`part(d, 'limb', 'steel', i)`."},
      {"join", "Texts can't be put together."},
  };
  if (name == "shape" || name == "size" || name == "ndim") {
    say({points ? "The number of points isn't known. If all points have the same value, it is only a number, such as "
                  "`0`." :
                  "The number of elements is `len(values)`."});
    return;
  }
  say({find(hints, name)});
}

} // namespace ubertopo::implicit::lang
