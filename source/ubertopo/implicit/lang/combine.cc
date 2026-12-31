#include "ubertopo/implicit/lang/arrays.h"

#include <algorithm>
#include <cmath>

#include "ubertopo/implicit/eval/shapes.h"
#include "ubertopo/implicit/lang/calculate.h"

namespace ubertopo::implicit::lang {

namespace {

/** Combines values with each other, each element by itself. There is at least one. */
bool combine_values(Context &context, Combine how, util::span<const Value> values, Value &out)
{
  const size_t count = values.size();
  if (how == Combine::norm && count <= 3) {
    return count == 1 ? apply(context, Fn::abs, values[0], out) :
           count == 2 ? apply(context, Fn::hypot, values[0], values[1], out) :
                        apply(context, Fn::length3, values, out);
  }
  const Fn fn = how == Combine::minimum ? Fn::minimum : how == Combine::maximum ? Fn::maximum : Fn::add;
  Value all;
  for (size_t i = 0; i < count; i++) {
    Value item = values[i];
    if (!context.step() || (how == Combine::norm && !apply(context, Fn::multiply, values[i], values[i], item))) {
      return false;
    }
    if (i == 0) {
      all = item;
      continue;
    }
    const Value before = all;
    if (!apply(context, fn, before, item, all)) {
      return false;
    }
  }
  if (how == Combine::norm) {
    return apply(context, Fn::sqrt, all, out);
  }
  if (how == Combine::mean) {
    return apply(context, Fn::divide, all, Value::of_whole(int64_t(count)), out);
  }
  out = all;
  return true;
}

/** Combines @p count known numbers that are @p stride apart. */
bool combine_numbers(Context &context, Combine how, const double *data, int32_t count, int32_t stride, double &out)
{
  if (count == 0) {
    out = 0;
    return how == Combine::sum || how == Combine::norm ||
           context.fail({"this list is empty, but at least one element is needed"});
  }
  double all = how == Combine::norm ? data[0] * data[0] : data[0];
  for (int32_t i = 1; i < count; i++) {
    const double item = data[i * stride];
    all = how == Combine::minimum ? smaller(all, item) :
          how == Combine::maximum ? larger(all, item) :
          how == Combine::norm    ? all + item * item :
                                    all + item;
  }
  out = how == Combine::norm ? (count == 1 ? std::fabs(data[0]) : std::sqrt(all)) :
        how == Combine::mean ? all / count :
                               all;
  return std::isfinite(out) || context.fail({"the result is too large"});
}

bool combine_array(Context &context, Combine how, const Array &array, bool has_axis, int64_t axis, Value &out)
{
  if (!context.step(array.count())) {
    return false;
  }
  double number = 0;
  if (!has_axis || array.dimensions == 1) {
    if (!combine_numbers(context, how, array.data, array.count(), 1, number)) {
      return false;
    }
    out = Value::of_number(number);
    return true;
  }
  const int32_t rows = array.size[0], columns = array.size[1], count = axis == 0 ? columns : rows;
  Array *made;
  if (!make_array(context, 1, count, 1, NumberType::number, made)) {
    return false;
  }
  for (int32_t i = 0; i < count; i++) {
    const bool done = axis == 0 ? combine_numbers(context, how, array.data + i, rows, columns, made->data[i]) :
                                  combine_numbers(context, how, array.data + i * columns, columns, 1, made->data[i]);
    if (!done) {
      return false;
    }
  }
  out = Value::of_array(made);
  return true;
}

bool mixes_points(Context &context, Combine how, const Value &value)
{
  if (value.is(Value::Kind::points) && value.points->columns) {
    return context.fail({"this would combine all points, but each point is calculated by itself. Write `axis=1` to "
                         "combine the columns."});
  }
  if (value.is(Value::Kind::points)) {
    const char *name = how == Combine::minimum ? "min" :
                       how == Combine::maximum ? "max" :
                       how == Combine::sum     ? "sum" :
                       how == Combine::mean    ? "mean" :
                                                 "linalg.norm";
    return context.fail({"this would combine all points, but each point is calculated by itself. There is only one "
                         "number for each point here, so there is nothing to combine. For several values, write a "
                         "list: `np.",
                         name, "([a, b], axis=0)`."});
  }
  return context.fail(
      {"this would combine all points, but each point is calculated by itself. Write `axis=0` for a list "
       "`[a, b, ...]` of values."});
}

/** Conditions count as numbers. */
bool combine_list(Context &context, Combine how, const List &list, Value &out)
{
  Value plain;
  if (!make_list(context, Value::Kind::list, list.count, plain)) {
    return false;
  }
  for (int32_t i = 0; i < list.count; i++) {
    if (!to_numbers(context, list.items[i], plain.list->items[i])) {
      return false;
    }
  }
  return combine_values(context, how, util::span<const Value>(plain.list->items, size_t(list.count)), out);
}

} // namespace

bool combine(Context &context, Combine how, const Value &value, const Value &axis, Value &out)
{
  const bool has_axis = !axis.is(Value::Kind::unset) && !axis.is(Value::Kind::none);
  int64_t along = 0;
  if ((how == Combine::minimum || how == Combine::maximum) &&
      (axis.is(Value::Kind::points) || axis.is(Value::Kind::rows)))
  {
    return context.fail({"the second argument is the axis, which can't depend on p. For the ",
                         how == Combine::minimum ? "smaller of two values, write `np.minimum(a, b)`." :
                                                   "larger of two values, write `np.maximum(a, b)`."});
  }
  if (has_axis && !to_whole(context, axis, "the axis", along)) {
    return false;
  }
  bool points = value.is(Value::Kind::points) || value.is(Value::Kind::rows);
  if (value.is_sequence() && !has_points(context, value, points)) {
    return false;
  }
  const auto check_axis = [&](int dimensions) {
    along += along < 0 ? dimensions : 0;
    return !has_axis || (along >= 0 && along < dimensions) ||
           context.fail({"this has only ", dimensions, dimensions == 1 ? " dimension, so `axis` can only be 0" :
                                                                         " dimensions, so `axis` can only be 0 or 1"});
  };

  if (!points) {
    if (value.is_scalar()) {
      Value plain;
      return check_axis(1) && to_numbers(context, value, plain) &&
             combine_values(context, how, util::span<const Value>(&plain, 1), out);
    }
    const Array *array;
    return to_array(context, value, array) && check_axis(array->dimensions) &&
           combine_array(context, how, *array, has_axis, along, out);
  }
  if (value.is(Value::Kind::points)) {
    const Points &columns = *value.points;
    if (columns.columns == 0) {
      return mixes_points(context, how, value);
    }
    if (!check_axis(2)) {
      return false;
    }
    if (!has_axis || along == 0) {
      return mixes_points(context, how, value);
    }
    Value list;
    if (!make_list(context, Value::Kind::list, columns.columns, list)) {
      return false;
    }
    for (int32_t i = 0; i < columns.columns; i++) {
      Points *column;
      if (!make_points(context, kOneNumber, columns.condition, column)) {
        return false;
      }
      column->node[0] = columns.node[i];
      list.list->items[i] = Value::of_points(column);
    }
    return combine_list(context, how, *list.list, out) && context.built();
  }
  /* A list of values for each point. What its other axes are, depends on the values. */
  if (!has_axis || along != 0) {
    return mixes_points(context, how, value);
  }
  return combine_list(context, how, *value.list, out) && context.built();
}

bool cross(Context &context, const Value &a, const Value &b, Value &out)
{
  Value x[3], y[3];
  const auto coordinates = [&](const Value &value, Value (&to)[3]) {
    const Array *array = nullptr;
    if (!value.is(Value::Kind::points) && !to_array(context, value, array)) {
      return false;
    }
    const int32_t columns = !array ? value.points->columns : array->dimensions == 1 ? array->size[0] : array->size[1];
    if (columns != 3) {
      const util::string what = describe(value);
      return context.fail({"`np.cross` needs vectors with 3 coordinates, not ", std::string_view(what)});
    }
    for (int32_t i = 0; i < 3; i++) {
      Index index[2];
      index[0].kind = Index::Kind::slice;
      index[1].value = Value::of_whole(i);
      const bool one = array && array->dimensions == 1;
      if (!subscript(context,
                     array ? Value::of_array(array) : value,
                     util::span<const Index>(index + one, one ? 1 : 2),
                     to[i]))
      {
        return false;
      }
    }
    return true;
  };
  if (!coordinates(a, x) || !coordinates(b, y)) {
    return false;
  }
  Value made;
  if (!make_list(context, Value::Kind::list, 3, made)) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    const int j = (i + 1) % 3, k = (i + 2) % 3;
    Value plus, minus;
    if (!apply(context, Fn::multiply, x[j], y[k], plus) || !apply(context, Fn::multiply, x[k], y[j], minus) ||
        !apply(context, Fn::subtract, plus, minus, made.list->items[i]))
    {
      return false;
    }
  }
  return stack(context, made, made.list->items[0].is_scalar() ? 0 : 1, out);
}

} // namespace ubertopo::implicit::lang
