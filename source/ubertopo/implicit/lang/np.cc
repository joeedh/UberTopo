#include "ubertopo/implicit/lang/functions.h"

#include <algorithm>
#include <cmath>

#include "ubertopo/implicit/lang/arrays.h"
#include "ubertopo/implicit/lang/calculate.h"

namespace ubertopo::implicit::lang {

namespace {

/* ---- np ---- */

template <Fn fn> bool each(Context &context, const Arguments &a, Value &out)
{
  return apply(context, fn, util::span<const Value>(a.values, size_t(a.count)), out);
}

bool np_clip(Context &context, const Arguments &a, Value &out)
{
  out = a[0];
  for (int i = 1; i <= 2; i++) {
    const Value before = out;
    if (a.given(i) && !a[i].is(Value::Kind::none) &&
        !apply(context, i == 1 ? Fn::maximum : Fn::minimum, before, a[i], out))
    {
      return false;
    }
  }
  return true;
}

bool np_where(Context &context, const Arguments &a, Value &out)
{
  if (!a.given(1) || !a.given(2)) {
    return context.fail({"`np.where` needs three arguments: a condition, the value where it is true, and the value "
                         "where it is false"});
  }
  return apply(context, Fn::where, util::span<const Value>(a.values, 3), out);
}

bool np_array(Context &context, const Arguments &a, Value &out)
{
  if (a.given(1) && !(a[1].is(Value::Kind::library) && a[1].library->name == "float")) {
    return context.fail({"`dtype` can only be `float` here"});
  }
  return array_of(context, a[0], out);
}

bool np_stack(Context &context, const Arguments &a, Value &out)
{
  int64_t axis = 0;
  if (a.given(1) && !to_whole(context, a[1], "the axis", axis)) {
    return false;
  }
  if (axis < -2 || axis > 1) {
    return context.fail({"`axis` can only be 0 or 1 here"});
  }
  /* Numbers alone make one dimension, so -1 is their only axis. */
  if (axis == -1 && a[0].is_sequence() && a[0].list->count > 0 && a[0].list->items[0].is_scalar()) {
    bool points = false;
    if (!has_points(context, a[0], points)) {
      return false;
    }
    axis = points ? 1 : 0;
  }
  return stack(context, a[0], axis == 1 || axis == -1 ? 1 : 0, out);
}

bool np_dot(Context &context, const Arguments &a, Value &out)
{
  return a[0].is_scalar() || a[1].is_scalar() ? apply(context, Fn::multiply, a[0], a[1], out) :
                                                matrix_product(context, a[0], a[1], out);
}

bool np_cross(Context &context, const Arguments &a, Value &out)
{
  return cross(context, a[0], a[1], out);
}

template <Combine how> bool combined(Context &context, const Arguments &a, Value &out)
{
  return combine(context, how, a[0], a[1], out);
}

/* The second argument without a name is `ord` in NumPy, but looks like the axis. */
bool np_norm(Context &context, const Arguments &a, Value &out)
{
  if (a[1].is(Value::Kind::points)) {
    return context.fail({"the second argument of `np.linalg.norm` can't depend on p. For the length of two coordinates, "
                         "write `np.hypot(x, y)`."});
  }
  if (a.given(1) && !a[1].is(Value::Kind::none)) {
    return context.fail(
        {"write the axis of `np.linalg.norm` as `axis=1`. Other lengths than the usual one aren't available."});
  }
  return combine(context, Combine::norm, a[0], a[2], out);
}

constexpr LibraryFunction kNp[] = {
    {"abs", "x", each<Fn::abs>},
    {"arccos", "x", each<Fn::arccos>},
    {"arcsin", "x", each<Fn::arcsin>},
    {"arctan2", "y x", each<Fn::arctan2>},
    {"array", "values dtype?", np_array},
    {"ceil", "x", each<Fn::ceil>},
    {"clip", "x a_min a_max", np_clip},
    {"cos", "x", each<Fn::cos>},
    {"cross", "a b", np_cross},
    {"degrees", "x", each<Fn::degrees>},
    {"dot", "a b", np_dot},
    {"exp", "x", each<Fn::exp>},
    {"floor", "x", each<Fn::floor>},
    {"hypot", "x y", each<Fn::hypot>},
    {"log", "x", each<Fn::log>},
    {"max", "values axis?", combined<Combine::maximum>},
    {"maximum", "a b", each<Fn::maximum>},
    {"mean", "values axis?", combined<Combine::mean>},
    {"min", "values axis?", combined<Combine::minimum>},
    {"minimum", "a b", each<Fn::minimum>},
    {"mod", "a b", each<Fn::modulo>},
    {"norm", "x ord? axis?", np_norm},
    {"radians", "x", each<Fn::radians>},
    {"sign", "x", each<Fn::sign>},
    {"sin", "x", each<Fn::sin>},
    {"sqrt", "x", each<Fn::sqrt>},
    {"stack", "values axis?", np_stack},
    {"sum", "values axis?", combined<Combine::sum>},
    {"tan", "x", each<Fn::tan>},
    {"where", "condition a? b?", np_where},
};

/* ---- Python's own ---- */

bool one_number(Context &context, std::string_view name, const Value &value, Value &out)
{
  out = value;
  if (value.is(Value::Kind::array) && value.array->count() == 1) {
    out = Value::of(value.array->type, value.array->data[0]);
  }
  if (value.is(Value::Kind::points) || value.is(Value::Kind::rows)) {
    return context.fail({Piece::quoted(name), " needs a known number, not values that depend on p. ",
                         name == "int" ? "To round those down, write `np.floor(x)`." : "Those have decimals already."});
  }
  if (!out.is_scalar()) {
    const util::string what = describe(value);
    return context.fail({Piece::quoted(name), " needs a number, not ", std::string_view(what)});
  }
  return true;
}

bool python_float(Context &context, const Arguments &a, Value &out)
{
  Value number;
  if (!one_number(context, "float", a[0], number)) {
    return false;
  }
  out = Value::of_number(number.as_number());
  return true;
}

bool python_int(Context &context, const Arguments &a, Value &out)
{
  Value number;
  if (!one_number(context, "int", a[0], number)) {
    return false;
  }
  if (number.is(Value::Kind::whole)) {
    out = number;
    return true;
  }
  const double cut = std::trunc(number.as_number());
  out = Value::of(std::fabs(cut) < 0x1p63 ? NumberType::whole : NumberType::number, cut);
  return true;
}

bool python_len(Context &context, const Arguments &a, Value &out)
{
  if (a[0].is(Value::Kind::points)) {
    return context.fail({"the number of points isn't known, since each point is calculated by itself"});
  }
  int32_t count = 0;
  if (!length(context, a[0], count)) {
    return false;
  }
  out = Value::of_whole(count);
  return true;
}

bool python_range(Context &context, const Arguments &a, Value &out)
{
  if (a.count < 1 || a.count > 3) {
    return context.fail(
        {"`range` has 1 to 3 arguments: `range(end)`, `range(first, end)` or `range(first, end, step)`"});
  }
  int64_t number[3] = {0, 0, 1};
  for (int i = 0; i < a.count; i++) {
    if (!to_whole(context, a[i], "an argument of `range`", number[a.count == 1 ? 1 : i])) {
      return false;
    }
  }
  const int64_t first = number[0], end = number[1], step = number[2];
  if (step == 0) {
    return context.fail({"the step of `range` can't be 0"});
  }
  const int64_t distance = step > 0 ? end - first : first - end, stride = step > 0 ? step : -step;
  const int64_t count = distance > 0 ? (distance - 1) / stride + 1 : 0;
  if (!make_list(context, Value::Kind::range, count, out)) {
    return false;
  }
  for (int64_t i = 0; i < count; i++) {
    out.list->items[i] = Value::of_whole(first + i * step);
  }
  return true;
}

/** Tuples of the elements at the same place. @p first: null, or what the number at the front begins with. */
bool side_by_side(Context &context, util::span<const Value> values, const int64_t *first, Value &out)
{
  int32_t count = 0;
  for (size_t i = 0; i < values.size(); i++) {
    int32_t own = 0;
    if (!length(context, values[i], own)) {
      return false;
    }
    count = i == 0 ? own : std::min(count, own);
  }
  if (!make_list(context, Value::Kind::list, count, out)) {
    return false;
  }
  const int32_t offset = first ? 1 : 0;
  for (int32_t i = 0; i < count; i++) {
    Value &tuple = out.list->items[i];
    if (!make_list(context, Value::Kind::tuple, int64_t(values.size()) + offset, tuple)) {
      return false;
    }
    if (first) {
      tuple.list->items[0] = Value::of_whole(*first + i);
    }
    for (size_t j = 0; j < values.size(); j++) {
      if (!element(context, values[j], i, tuple.list->items[j + size_t(offset)])) {
        return false;
      }
    }
  }
  return true;
}

bool python_enumerate(Context &context, const Arguments &a, Value &out)
{
  int64_t first = 0;
  return (!a.given(1) || to_whole(context, a[1], "`start`", first)) &&
         side_by_side(context, util::span<const Value>(a.values, 1), &first, out);
}

bool python_zip(Context &context, const Arguments &a, Value &out)
{
  return side_by_side(context, util::span<const Value>(a.values, size_t(a.count)), nullptr, out);
}

bool python_sum(Context &context, const Arguments &a, Value &out)
{
  int32_t count = 0;
  if (!length(context, a[0], count)) {
    return false;
  }
  out = a.given(1) ? a[1] : Value::of_whole(0);
  for (int32_t i = 0; i < count; i++) {
    const Value before = out;
    Value item;
    if (!context.step() || !element(context, a[0], i, item) || !calculate(context, Symbol::plus, before, item, out)) {
      return false;
    }
  }
  return true;
}

/** The first one that no other is before. */
template <Symbol before> bool python_least(Context &context, const Arguments &a, Value &out)
{
  constexpr const char *name = before == Symbol::less ? "min" : "max";
  Value list = a.count > 0 ? a[0] : Value();
  if (a.count != 1) {
    if (!make_list(context, Value::Kind::list, a.count, list)) {
      return false;
    }
    std::copy_n(a.values, a.count, list.list->items);
  }
  const auto depends = [&] {
    return context.fail({Piece::quoted(name),
                         " can't compare values that depend on p. Write `np.",
                         name,
                         "imum(a, b)`, or `np.",
                         name,
                         "([a, b, ...], axis=0)` for several."});
  };
  if (list.is(Value::Kind::points)) {
    return depends();
  }
  int32_t count = 0;
  if (!length(context, list, count)) {
    return false;
  }
  if (count == 0) {
    return context.fail({Piece::quoted(name), " needs at least one value"});
  }
  for (int32_t i = 0; i < count; i++) {
    Value item, compared;
    if (!context.step() || !element(context, list, i, item)) {
      return false;
    }
    if (item.is(Value::Kind::points)) {
      return depends();
    }
    bool better = i == 0;
    if (i > 0 && (!compare(context, before, item, out, compared) || !truth(context, compared, better))) {
      return false;
    }
    if (better) {
      out = item;
    }
  }
  return true;
}

constexpr LibraryFunction kPython[] = {
    {"range", "*", python_range},
    {"len", "values", python_len},
    {"float", "x", python_float},
    {"int", "x", python_int},
    {"abs", "x", each<Fn::abs>},
    {"enumerate", "values start?", python_enumerate},
    {"zip", "*", python_zip},
    {"min", "*", python_least<Symbol::less>},
    {"max", "*", python_least<Symbol::greater>},
    {"sum", "values start?", python_sum},
};

} // namespace

util::span<const LibraryFunction> np_functions()
{
  return kNp;
}

util::span<const LibraryFunction> python_functions()
{
  return kPython;
}

} // namespace ubertopo::implicit::lang
