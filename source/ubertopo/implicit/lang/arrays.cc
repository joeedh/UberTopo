#include "ubertopo/implicit/lang/arrays.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::implicit::lang {

namespace {

bool too_long(Context &context, const char *what, int64_t count)
{
  return context.fail({what, " with ", count, " elements is too long: at most ", kMostElements, " are possible"});
}
bool three_dimensions(Context &context)
{
  return context.fail({"arrays have at most 2 dimensions. Combine the elements one by one in a loop, for example with "
                       "`np.min([...], axis=0)`."});
}
bool no_elements(Context &context, const Value &value, bool in_loop)
{
  const util::string what = describe(value);
  const char *hint = value.is(Value::Kind::text) ? ". Write the texts in a list, as in `['x', 'y']`." :
                     value.is(Value::Kind::none) ? ". Does the function that made it end with `return`?" :
                     in_loop && value.is(Value::Kind::whole) ? ". To count, write `range(...)`." :
                                                    "";
  return context.fail({std::string_view(what), " has no elements", hint});
}
bool mixes_points(Context &context, const char *hint)
{
  return context.fail({"this would mix different points, but each point is calculated by itself. ", hint});
}

} // namespace

bool make_list(Context &context, Value::Kind kind, int64_t count, Value &out)
{
  if (count > kMostElements) {
    return too_long(context, kind == Value::Kind::range ? "a range" : "a list", count);
  }
  if (!context.step(count)) {
    return false;
  }
  List *list = context.memory.make<List>();
  list->items = context.memory.array<Value>(size_t(count));
  list->count = list->capacity = int32_t(count);
  out = Value::of_list(kind, list);
  return true;
}

bool make_array(Context &context, int dimensions, int64_t rows, int64_t columns, NumberType type, Array *&out)
{
  if (rows * columns > kMostElements) {
    return too_long(context, "an array", rows * columns);
  }
  if (!context.step(rows * columns)) {
    return false;
  }
  out = context.memory.make<Array>();
  out->dimensions = dimensions;
  out->size[0] = int32_t(rows);
  out->size[1] = int32_t(columns);
  out->type = type == NumberType::whole ? NumberType::number : type;
  out->data = context.memory.array<double>(size_t(rows * columns));
  return true;
}

bool make_points(Context &context, int64_t columns, bool condition, Points *&out)
{
  if (columns > kMostColumns) {
    return context.fail({"at most ", kMostColumns, " numbers for each point are possible, not ", columns});
  }
  if (columns == 0) {
    return context.fail({"nothing is left for each point here: there are no columns"});
  }
  const int32_t count = columns == kOneNumber ? 0 : int32_t(columns);
  if (!context.step(count)) {
    return false;
  }
  out = context.memory.make<Points>();
  out->columns = count;
  out->condition = condition;
  out->node = context.memory.array<int32_t>(size_t(out->node_count()));
  return true;
}

bool length(Context &context, const Value &value, int32_t &out)
{
  if (value.has_list()) {
    out = value.list->count;
    return true;
  }
  if (value.is(Value::Kind::array)) {
    out = value.array->size[0];
    return true;
  }
  if (value.is(Value::Kind::points) && value.points->columns == 0) {
    const util::string what = describe(value);
    return context.fail({"a list is needed here, not ", std::string_view(what)});
  }
  if (value.is(Value::Kind::points)) {
    return context.fail(
        {"the number of points isn't known, since each point is calculated by itself. The coordinates of p are "
         "`p[:, 0]`, `p[:, 1]` and `p[:, 2]`."});
  }
  return no_elements(context, value, true);
}

bool element(Context &context, const Value &value, int32_t i, Value &out)
{
  if (value.has_list()) {
    out = value.list->items[i];
    return true;
  }
  const Array &array = *value.array;
  if (array.dimensions == 1) {
    out = Value::of(array.type, array.data[i]);
    return true;
  }
  Array *row;
  if (!make_array(context, 1, array.size[1], 1, array.type, row)) {
    return false;
  }
  std::copy_n(array.data + i * array.size[1], array.size[1], row->data);
  out = Value::of_array(row);
  return true;
}

bool has_points(Context &context, const Value &list, bool &out)
{
  out = false;
  if (!context.step(list.list->count)) {
    return false;
  }
  for (int32_t i = 0; i < list.list->count && !out; i++) {
    const Value &item = list.list->items[i];
    out = item.is(Value::Kind::points) || item.is(Value::Kind::rows);
    if (item.is_sequence()) {
      if (!context.step(item.list->count)) {
        return false;
      }
      for (int32_t j = 0; j < item.list->count && !out; j++) {
        out = item.list->items[j].is(Value::Kind::points) || item.list->items[j].is(Value::Kind::rows);
      }
    }
  }
  return true;
}

bool to_array(Context &context, const Value &value, const Array *&out)
{
  if (value.is(Value::Kind::array)) {
    out = value.array;
    return true;
  }
  const auto only_numbers = [&](const Value &item) {
    const util::string what = describe(item);
    return context.fail({"an array can only have numbers, not ", std::string_view(what)});
  };
  if (!value.is_sequence()) {
    return only_numbers(value);
  }
  const List &list = *value.list;
  const auto size = [](const Value &item) {
    return item.is_sequence() ? item.list->count : item.is(Value::Kind::array) ? item.array->size[0] : -1;
  };
  const int32_t columns = list.count ? size(list.items[0]) : -1;
  Array *array;
  if (!make_array(context, columns < 0 ? 1 : 2, list.count, columns < 0 ? 1 : columns, NumberType::truth, array)) {
    return false;
  }
  NumberType type = NumberType::truth;
  double *to = array->data;
  for (int32_t i = 0; i < list.count; i++) {
    const Value &row = list.items[i];
    if (!row.is_scalar() && size(row) < 0) {
      return only_numbers(row);
    }
    if (size(row) != columns) {
      return context.fail({"the rows of this array have different lengths"});
    }
    if (row.is_scalar()) {
      type = std::max(type, row.type());
      *to++ = row.as_number();
      continue;
    }
    if (row.is(Value::Kind::array)) {
      if (row.array->dimensions > 1) {
        return three_dimensions(context);
      }
      type = std::max(type, row.array->type);
      to = std::copy_n(row.array->data, columns, to);
      continue;
    }
    for (int32_t j = 0; j < columns; j++) {
      const Value &item = row.list->items[j];
      if (!item.is_scalar()) {
        return size(item) >= 0 ? three_dimensions(context) : only_numbers(item);
      }
      type = std::max(type, item.type());
      *to++ = item.as_number();
    }
  }
  array->type = list.count && type == NumberType::truth ? type : NumberType::number;
  out = array;
  return true;
}

bool to_numbers(Context &context, const Value &value, Value &out)
{
  out = value;
  if (value.is(Value::Kind::truth)) {
    out = Value::of_whole(value.truth);
  }
  else if (value.is(Value::Kind::points) && value.points->condition) {
    Points *plain = context.memory.make<Points>(*value.points);
    plain->condition = false;
    out = Value::of_points(plain);
  }
  else if (value.is(Value::Kind::array) && value.array->type == NumberType::truth) {
    Array *plain = context.memory.make<Array>(*value.array);
    plain->type = NumberType::number;
    out = Value::of_array(plain);
  }
  return context.step();
}

bool to_whole(Context &context, const Value &value, std::string_view what, int64_t &out)
{
  if (value.is(Value::Kind::points) || value.is(Value::Kind::rows)) {
    return context.fail({what, " can't depend on p"});
  }
  if (value.is(Value::Kind::array) && value.array->dimensions == 1 && value.array->count() == 1) {
    return to_whole(context, Value::of(value.array->type, value.array->data[0]), what, out);
  }
  const util::string found = describe(value);
  if (!value.is_scalar()) {
    return context.fail({what, " has to be a whole number, not ", std::string_view(found)});
  }
  const double number = value.as_number();
  if (std::fabs(number) > kMostWhole) {
    return context.fail({what, " can't be as large as ", number});
  }
  if (!(std::fabs(number) <= kMostWhole) || std::floor(number) != number) {
    return context.fail({what, " has to be a whole number, not ", number, ". Write `int(...)` or `//`."});
  }
  out = int64_t(number);
  return true;
}

/* ---- indices ---- */

namespace {

/** Which elements of an axis are taken. */
struct Pick {
  int32_t *places = nullptr;
  int32_t count = 0;
  bool single = false; /* a number as the index: the axis goes away */
};

bool pick_slice(Context &context, const Index &index, int32_t size, Pick &out)
{
  int64_t bound[3];
  bool given[3];
  constexpr std::string_view names[3] = {"the first index of a slice", "the end of a slice", "the step of a slice"};
  for (int i = 0; i < 3; i++) {
    given[i] = !index.bound[i].is(Value::Kind::unset) && !index.bound[i].is(Value::Kind::none);
    if (given[i] && !to_whole(context, index.bound[i], names[i], bound[i])) {
      return false;
    }
  }
  const int64_t step = given[2] ? bound[2] : 1;
  if (step == 0) {
    return context.fail({"the step of a slice can't be 0"});
  }
  /* The places from which a slice can start, and at which it can end. */
  const int64_t least = step > 0 ? 0 : -1, most = step > 0 ? size : size - 1;
  const auto place = [&](int i, int64_t standard) {
    return given[i] ? std::clamp(bound[i] < 0 ? bound[i] + size : bound[i], least, most) : standard;
  };
  const int64_t first = place(0, step > 0 ? least : most), end = place(1, step > 0 ? most : least);
  const int64_t distance = step > 0 ? end - first : first - end, stride = step > 0 ? step : -step;
  out.count = distance > 0 ? int32_t((distance - 1) / stride + 1) : 0;
  if (!context.step(out.count)) {
    return false;
  }
  out.places = context.memory.array<int32_t>(size_t(out.count));
  for (int32_t i = 0; i < out.count; i++) {
    out.places[i] = int32_t(first + i * step);
  }
  return true;
}

bool pick_place(Context &context, double number, int32_t size, int32_t &out)
{
  if (std::floor(number) != number) {
    return context.fail({"an index has to be a whole number, not ", number, ". Write `int(...)` or `//`."});
  }
  if (!(number >= -size && number < size)) {
    return context.fail({"the index ", number, " is out of range: there ", size == 1 ? "is " : "are ", size,
                         size == 1 ? " element" : " elements", size > 0 ? ", and the first has the index 0" : ""});
  }
  out = int32_t(number) + (number < 0 ? size : 0);
  return true;
}

/** Element @p i, or those of a list of numbers, or where a list of conditions is true. */
bool pick_value(Context &context, const Value &value, int32_t size, Pick &out)
{
  if (value.is_scalar()) {
    out.single = true;
    out.count = 1;
    out.places = context.memory.array<int32_t>(1);
    return pick_place(context, value.as_number(), size, out.places[0]);
  }
  if (value.is(Value::Kind::points) || value.is(Value::Kind::rows)) {
    return context.fail({"an index can't depend on p. To choose for each point, use `np.where(condition, a, b)`."});
  }
  if (!value.is_sequence() && !value.is(Value::Kind::array)) {
    const util::string what = describe(value);
    return context.fail({std::string_view(what), " can't be an index"});
  }
  const Array *array;
  if (!to_array(context, value, array)) {
    return false;
  }
  if (array->dimensions > 1) {
    return context.fail({"a list of indices can't have 2 dimensions"});
  }
  const bool mask = array->type == NumberType::truth && array->count() > 0;
  if (mask && array->count() != size) {
    return context.fail({"there are ", array->count(), " conditions for ", size, " elements"});
  }
  if (!context.step(array->count())) {
    return false;
  }
  out.places = context.memory.array<int32_t>(size_t(array->count()));
  for (int32_t i = 0; i < array->count(); i++) {
    if (mask) {
      if (array->data[i] != 0) {
        out.places[out.count++] = i;
      }
    }
    else if (!pick_place(context, array->data[i], size, out.places[out.count++])) {
      return false;
    }
  }
  return true;
}

bool pick(Context &context, const Index &index, int32_t size, Pick &out)
{
  return index.kind == Index::Kind::slice ? pick_slice(context, index, size, out) :
                                            pick_value(context, index.value, size, out);
}

bool is_new_axis(const Index &index)
{
  return index.kind == Index::Kind::value && index.value.is(Value::Kind::none);
}

bool too_many_indices(Context &context, int32_t dimensions)
{
  return context.fail({"there are too many indices for an array with ", dimensions, dimensions == 1 ? " dimension" :
                                                                                                      " dimensions"});
}

bool subscript_list(Context &context, const Value &value, util::span<const Index> indices, Value &out)
{
  if (indices.size() > 1 || is_new_axis(indices[0])) {
    return context.fail({"a list has one index at a time, as in `a[i][j]`. For `a[i, j]`, make an array with "
                         "`np.array(...)`."});
  }
  if (indices[0].kind == Index::Kind::value && !indices[0].value.is_scalar() &&
      !indices[0].value.is(Value::Kind::points))
  {
    return context.fail({"the index of a list has to be a whole number"});
  }
  Pick places;
  if (!pick(context, indices[0], value.list->count, places)) {
    return false;
  }
  if (places.single) {
    out = value.list->items[places.places[0]];
    return true;
  }
  if (!make_list(context, value.kind, places.count, out)) {
    return false;
  }
  for (int32_t i = 0; i < places.count; i++) {
    out.list->items[i] = value.list->items[places.places[i]];
  }
  return true;
}

bool subscript_array(Context &context, const Array &array, util::span<const Index> indices, Value &out)
{
  /* Conditions for all elements: the result has one dimension. */
  if (indices.size() == 1 && indices[0].value.is(Value::Kind::array) && array.dimensions == 2) {
    const Array &mask = *indices[0].value.array;
    if (mask.type == NumberType::truth && mask.dimensions == 2) {
      Array flat, flat_mask = mask;
      flat.size[0] = flat_mask.size[0] = array.count();
      flat_mask.size[1] = flat_mask.dimensions = 1;
      flat.type = array.type;
      flat.data = array.data;
      if (mask.size[0] != array.size[0] || mask.size[1] != array.size[1]) {
        return context.fail({"the conditions between the brackets have another shape than the array"});
      }
      Index index;
      index.value = Value::of_array(&flat_mask);
      return subscript_array(context, flat, util::span<const Index>(&index, 1), out);
    }
  }

  Pick picks[2];
  int32_t shape[2] = {1, 1};
  int axis = 0, dimensions = 0;
  bool list = false, new_axis = false;
  const auto add_dimension = [&](int32_t size) {
    if (dimensions == 2) {
      return three_dimensions(context);
    }
    shape[dimensions++] = size;
    return true;
  };
  const auto take = [&](const Index &index) {
    if (axis == array.dimensions) {
      return too_many_indices(context, array.dimensions);
    }
    return pick(context, index, array.size[axis], picks[axis]) &&
           (picks[axis].single || add_dimension(picks[axis].count)) && ++axis;
  };
  for (const Index &index : indices) {
    if (is_new_axis(index)) {
      new_axis = true;
      if (!add_dimension(1)) {
        return false;
      }
      continue;
    }
    if (!take(index)) {
      return false;
    }
    if (index.kind == Index::Kind::value && !index.value.is_scalar()) {
      if (list) {
        return context.fail({"only one of the indices can be a list"});
      }
      list = true;
    }
  }
  if (list && new_axis) {
    return context.fail({"`None` can't be used together with a list of indices"});
  }
  const Index all = {Index::Kind::slice, {}, {}};
  while (axis < array.dimensions) {
    if (!take(all)) {
      return false;
    }
  }

  const int32_t columns = array.dimensions == 2 ? picks[1].count : 1;
  if (dimensions == 0) {
    const int32_t j = array.dimensions == 2 ? picks[1].places[0] : 0;
    out = Value::of(array.type, array.data[picks[0].places[0] * array.size[1] + j]);
    return true;
  }
  Array *made;
  if (!make_array(context, dimensions, shape[0], dimensions == 2 ? shape[1] : 1, array.type, made)) {
    return false;
  }
  double *to = made->data;
  for (int32_t i = 0; i < picks[0].count; i++) {
    for (int32_t j = 0; j < columns; j++) {
      const int32_t from = array.dimensions == 2 ? picks[1].places[j] : 0;
      *to++ = array.data[picks[0].places[i] * array.size[1] + from];
    }
  }
  out = Value::of_array(made);
  return true;
}

bool subscript_points(Context &context, const Points &points, util::span<const Index> indices, Value &out)
{
  const Index &first = indices[0];
  const auto left_out = [](const Value &v) { return v.is(Value::Kind::unset) || v.is(Value::Kind::none); };
  const bool one = first.bound[2].is_scalar() && first.bound[2].as_number() == 1;
  const bool all = first.kind == Index::Kind::slice &&
                   (left_out(first.bound[0]) || (first.bound[0].is_scalar() && first.bound[0].as_number() == 0)) &&
                   left_out(first.bound[1]) && (left_out(first.bound[2]) || one);
  if (!all) {
    if (first.value.is(Value::Kind::points)) {
      return context.fail({"points can't be picked by a condition, since each point needs a result. Use "
                           "`np.where(condition, a, b)`."});
    }
    if (is_new_axis(first)) {
      return points.columns ? three_dimensions(context) : mixes_points(context, "For a column, write `x[:, None]`.");
    }
    return context.fail({"single points can't be picked, since each point is calculated by itself. x, y and z are "
                         "`p[:, 0]`, `p[:, 1]` and `p[:, 2]`."});
  }
  const auto copy = [&](const int32_t *places, int32_t columns, bool single) {
    Points *made;
    if (!make_points(context, single ? kOneNumber : columns, points.condition, made)) {
      return false;
    }
    for (int32_t i = 0; i < columns; i++) {
      made->node[i] = points.node[places ? places[i] : i];
    }
    out = Value::of_points(made);
    return true;
  };
  if (indices.size() == 1) {
    out = Value::of_points(&points);
    return true;
  }
  if (is_new_axis(indices[1])) {
    if (points.columns || indices.size() > 2) {
      return three_dimensions(context);
    }
    Points *made;
    if (!make_points(context, 1, points.condition, made)) {
      return false;
    }
    made->node[0] = points.node[0];
    out = Value::of_points(made);
    return true;
  }
  if (points.columns == 0) {
    return context.fail({"there is only one number for each point here, so there are no columns to pick"});
  }
  if (indices.size() > 2) {
    return is_new_axis(indices[2]) ? three_dimensions(context) : too_many_indices(context, 2);
  }
  Pick columns;
  if (!pick(context, indices[1], points.columns, columns)) {
    return false;
  }
  if (columns.count == 0) {
    return context.fail({"this picks no column: there are ", points.columns});
  }
  return copy(columns.places, columns.count, columns.single);
}

} // namespace

bool subscript(Context &context, const Value &value, util::span<const Index> indices, Value &out)
{
  if (value.has_list()) {
    return subscript_list(context, value, indices, out);
  }
  /* A tuple that isn't written between the brackets itself means the same. */
  if (indices.size() == 1 && indices[0].kind == Index::Kind::value && indices[0].value.is(Value::Kind::tuple) &&
      indices[0].value.list->count > 0 && (value.is(Value::Kind::array) || value.is(Value::Kind::points)))
  {
    const List &tuple = *indices[0].value.list;
    if (tuple.count > 3) {
      return three_dimensions(context);
    }
    Index own[3];
    for (int32_t i = 0; i < tuple.count; i++) {
      own[i].value = tuple.items[i];
      if (own[i].value.is(Value::Kind::tuple)) {
        return context.fail({"an index can't be a tuple of tuples"});
      }
    }
    return subscript(context, value, util::span<const Index>(own, size_t(tuple.count)), out);
  }
  if (value.is(Value::Kind::array)) {
    return subscript_array(context, *value.array, indices, out);
  }
  if (value.is(Value::Kind::points)) {
    return subscript_points(context, *value.points, indices, out);
  }
  return no_elements(context, value, false);
}

/* ---- stacking ---- */

bool stack(Context &context, const Value &values, int axis, Value &out)
{
  int32_t count = 0;
  if (values.is(Value::Kind::points)) {
    return context.fail({"this needs a list of values, as in `np.stack([x, y, z], axis=1)`"});
  }
  if (!length(context, values, count)) {
    return false;
  }
  if (count == 0) {
    return context.fail({"there is nothing to stack in an empty list"});
  }
  bool points = values.is(Value::Kind::rows);
  if (values.is_sequence()) {
    for (int32_t i = 0; i < count; i++) {
      points |= values.list->items[i].is(Value::Kind::points);
    }
    if (!context.step(count)) {
      return false;
    }
  }
  if (!points) {
    /* Numbers count as rows of the length of the others. */
    int32_t size = -1;
    Value items;
    if (!make_list(context, Value::Kind::list, count, items)) {
      return false;
    }
    for (int32_t i = 0; i < count; i++) {
      Value &item = items.list->items[i];
      if (!element(context, values, i, item)) {
        return false;
      }
      if (!item.is_scalar()) {
        const Array *array;
        if (item.is(Value::Kind::rows)) {
          return three_dimensions(context);
        }
        if (!to_array(context, item, array)) {
          return false;
        }
        if (array->dimensions > 1) {
          return three_dimensions(context);
        }
        item = Value::of_array(array);
        const int32_t own = array->count();
        if (size >= 0 && own != size && own != 1 && size != 1) {
          return context.fail({"arrays with ", size, " and ", own, " elements can't be stacked"});
        }
        size = size < 0 || size == 1 ? own : size;
      }
    }
    if (size < 0 && axis == 1) {
      return context.fail({"numbers can only be stacked along axis 0"});
    }
    const int32_t rows = axis == 1 ? size : count, columns = size < 0 ? 1 : axis == 1 ? count : size;
    Array *made;
    if (!make_array(context, size < 0 ? 1 : 2, rows, columns, NumberType::number, made)) {
      return false;
    }
    for (int32_t i = 0; i < count; i++) {
      const Value &item = items.list->items[i];
      for (int32_t j = 0; j < std::max(size, size < 0 ? 1 : 0); j++) {
        const double number = item.is_scalar() ? item.as_number() : item.array->data[item.array->count() == 1 ? 0 : j];
        made->data[axis == 1 ? j * columns + i : i * columns + j] = number;
      }
    }
    out = Value::of_array(made);
    return true;
  }

  if (axis == 0) {
    if (!make_list(context, Value::Kind::rows, count, out)) {
      return false;
    }
    for (int32_t i = 0; i < count; i++) {
      const Value &item = values.list->items[i];
      if (item.is(Value::Kind::rows)) {
        return three_dimensions(context);
      }
      if (!to_numbers(context, item, out.list->items[i])) {
        return false;
      }
    }
    return true;
  }
  Points *made;
  if (!make_points(context, count, false, made)) {
    return false;
  }
  for (int32_t i = 0; i < count; i++) {
    const Value &item = values.list->items[i];
    const bool single = item.is(Value::Kind::array) && item.array->count() == 1;
    if (item.is(Value::Kind::points) && item.points->columns) {
      return context.fail(
          {"with `axis=1`, each value has to be one number for each point. List the columns one by one, as in "
           "`np.stack([p[:, 0], p[:, 1], h], axis=1)`."});
    }
    if (!item.is(Value::Kind::points) && !item.is_scalar() && !single) {
      const util::string what = describe(item);
      return context.fail(
          {"each value has to be one number for each point, or a number, not ", std::string_view(what)});
    }
    made->node[i] = item.is(Value::Kind::points)
                        ? item.points->node[0]
                        : context.builder.constant(single ? item.array->data[0] : item.as_number());
  }
  out = Value::of_points(made);
  return context.built();
}

bool array_of(Context &context, const Value &value, Value &out)
{
  if (value.is(Value::Kind::points) || value.is(Value::Kind::rows) || value.is_scalar()) {
    return to_numbers(context, value, out);
  }
  if (value.is_sequence()) {
    bool points = false;
    if (!has_points(context, value, points)) {
      return false;
    }
    if (points) {
      return stack(context, value, 0, out);
    }
  }
  const Array *array;
  if (!to_array(context, value, array)) {
    return false;
  }
  return to_numbers(context, Value::of_array(array), out);
}

} // namespace ubertopo::implicit::lang
