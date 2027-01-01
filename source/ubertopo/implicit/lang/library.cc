#include "ubertopo/implicit/lang/library.h"

#include <cmath>

#include "ubertopo/implicit/eval/rounding.h"
#include "ubertopo/implicit/lang/arrays.h"
#include "ubertopo/implicit/lang/calculate.h"

namespace ubertopo::implicit::lang {

bool points_of(Context &context, const Value &value, std::string_view function, const Points *&out)
{
  if (!value.is(Value::Kind::points) || value.points->columns != 3 || value.points->condition) {
    const util::string what = describe(value);
    return context.fail({"the first argument of ",
                         Piece::quoted(function),
                         " has to be p, or points made from it with x, y and z, not ",
                         std::string_view(what),
                         value.is(Value::Kind::rows) || (value.is_sequence() && value.list->count == 3) ?
                             ". Write `np.stack([x, y, z], axis=1)`." :
                         value.is(Value::Kind::points) && value.points->columns == 0 &&
                                 (function == "move" || function == "turn" || function == "mirror") ?
                             ". Change the points first, and make the shape from them: `sphere(move(p, (x, y, z)), "
                             "r)`." :
                             ""});
  }
  out = value.points;
  return true;
}

/** What to write for a size that changes from point to point. */
static std::string_view hint_for_changing(std::string_view name)
{
  return name == "r"       ? " Calculate such a distance yourself, as in `np.hypot(x, y) - r`." :
         name == "degrees" ? " For a twist, calculate the turned coordinates with `np.cos` and `np.sin`." :
         name == "by"      ? " To move each point differently, write `p - np.stack([a, b, c], axis=1)`." :
                             "";
}

bool number_of(Context &context, const Value &value, std::string_view name, double &out)
{
  if (value.is(Value::Kind::points) || value.is(Value::Kind::rows)) {
    return context.fail({Piece::quoted(name), " can't depend on p here. It has to be the same for all points.",
                         hint_for_changing(name)});
  }
  const bool one = value.is(Value::Kind::array) && value.array->count() == 1;
  if (!value.is_scalar() && !one) {
    const util::string what = describe(value);
    return context.fail({Piece::quoted(name), " has to be a number, not ", std::string_view(what),
                         name == "r" && value.is_sequence() ?
                             ". To place a shape, move the points: `move(p, (x, y, z))`." :
                             ""});
  }
  out = one ? value.array->data[0] : value.as_number();
  return std::fabs(out) <= kMostSize || context.fail({Piece::quoted(name), " is too large: ", out});
}

bool size_of(Context &context, const Value &value, std::string_view name, double &out)
{
  if (value.is(Value::Kind::unset)) {
    out = 0;
    return true;
  }
  return number_of(context, value, name, out) &&
         (out >= 0 || context.fail({Piece::quoted(name), " can't be negative, but is ", out}));
}

bool vector_of(Context &context, const Value &value, std::string_view name, int count, double *out,
               std::string_view two)
{
  const auto wrong = [&] {
    const util::string what = describe(value);
    return context.fail({name == "points" ? "each element of " : "",
                         Piece::quoted(name),
                         " has to be ",
                         count,
                         " numbers",
                         count == 3 ? " x, y, z" : count == 2 ? two : "",
                         ", not ",
                         std::string_view(what)});
  };
  bool points = value.is(Value::Kind::points) || value.is(Value::Kind::rows);
  if (value.is_sequence() && !has_points(context, value, points)) {
    return false;
  }
  if (points) {
    return context.fail({Piece::quoted(name), " can't depend on p here. It has to be the same for all points.",
                         hint_for_changing(name)});
  }
  if (!value.is_sequence() && !value.is(Value::Kind::array)) {
    return wrong();
  }
  const Array *array;
  if (!to_array(context, value, array)) {
    return false;
  }
  if (array->dimensions != 1 || array->count() != count) {
    return wrong();
  }
  for (int i = 0; i < count; i++) {
    out[i] = array->data[i];
    if (!(std::fabs(out[i]) <= kMostSize)) {
      return context.fail({Piece::quoted(name), " has a number that is too large: ", out[i]});
    }
  }
  return true;
}

bool count_of(Context &context, const Value &value, std::string_view name, int32_t &out)
{
  if (!value.is_sequence() && !value.is(Value::Kind::array)) {
    const util::string what = describe(value);
    return context.fail({Piece::quoted(name), " has to be a list, not ", std::string_view(what)});
  }
  return length(context, value, out);
}

bool same_vertex(const double *a, const double *b)
{
  const double dx = a[0] - b[0], dy = a[1] - b[1];
  return !(dx * dx + dy * dy >= kLeastSquare);
}

bool outline_of(Context &context, const Value &value, int32_t &count, double *out, std::string_view two)
{
  int32_t given;
  if (!count_of(context, value, "outline", given)) {
    return false;
  }
  count = 0;
  for (int32_t i = 0; i < given; i++) {
    Value vertex;
    if (!context.step(2) || !element(context, value, i, vertex) ||
        !vector_of(context, vertex, "outline", 2, out + 2 * count, two))
    {
      return false;
    }
    count += count == 0 || !same_vertex(out + 2 * count, out + 2 * count - 2);
  }
  while (count > 1 && same_vertex(out + 2 * count - 2, out)) {
    count--;
  }
  return true;
}

bool has_three_vertices(const double *v, int32_t count)
{
  for (int32_t i = 2; i < count; i++) {
    if (!same_vertex(v + 2 * i, v) && !same_vertex(v + 2 * i, v + 2)) {
      return true;
    }
  }
  return false;
}

bool distance(Context &context, const Value &value, std::string_view function)
{
  if (value.is_scalar() || (value.is(Value::Kind::points) && value.points->columns == 0 && !value.points->condition)) {
    return true;
  }
  const util::string what = describe(value);
  return context.fail({Piece::quoted(function),
                       " needs distances, one number for each point, not ",
                       std::string_view(what),
                       value.has_list() ?
                           function == "union" || function == "intersect" ?
                           ". For a list, write a star before it, as in `union(*parts)`." :
                           ". Join the shapes of a list first, with `union(*parts)`." :
                       value.is(Value::Kind::none) ? ". Does the function that made it end with `return`?" :
                                                     ""});
}

bool one_node(Context &context, int32_t node, Value &out)
{
  Points *made;
  if (!context.built() || !make_points(context, kOneNumber, false, made)) {
    return false;
  }
  made->node[0] = node;
  out = Value::of_points(made);
  return true;
}

namespace {

bool make_shape(Context &context, Op op, const Points &p, util::span<const double> numbers, Value &out)
{
  const int32_t at[3] = {p.node[0], p.node[1], p.node[2]};
  return one_node(context, context.builder.shape(op, at, numbers), out);
}

/* ---- shapes ---- */

bool sphere(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  double r;
  return points_of(context, a[0], "sphere", p) && size_of(context, a[1], "r", r) &&
         make_shape(context, Op::sphere, *p, util::span<const double>(&r, 1), out);
}

bool ellipsoid(Context &context, const Arguments &a, Value &out)
{
  constexpr std::string_view names[3] = {"a", "b", "c"};
  const Points *p;
  double axes[3];
  if (!points_of(context, a[0], "ellipsoid", p)) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    if (!number_of(context, a[i + 1], names[i], axes[i])) {
      return false;
    }
    if (!(axes[i] >= kLeastSquare)) {
      return context.fail({"the half axis ", Piece::quoted(names[i]), " has to be above 0, but is ", axes[i]});
    }
  }
  return make_shape(context, Op::ellipsoid, *p, axes, out);
}

bool box(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  double n[5];
  return points_of(context, a[0], "box", p) && size_of(context, a[1], "sx", n[0]) &&
         size_of(context, a[2], "sy", n[1]) && size_of(context, a[3], "sz", n[2]) &&
         size_of(context, a[4], "round", n[3]) && size_of(context, a[5], "chamfer", n[4]) &&
         make_shape(context, Op::box, *p, n, out);
}

bool cylinder(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  double n[4];
  return points_of(context, a[0], "cylinder", p) && size_of(context, a[1], "r", n[0]) &&
         size_of(context, a[2], "h", n[1]) && size_of(context, a[3], "round", n[2]) &&
         size_of(context, a[4], "chamfer", n[3]) && make_shape(context, Op::cylinder, *p, n, out);
}

bool cone(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  double n[8];
  return points_of(context, a[0], "cone", p) && vector_of(context, a[1], "a", 3, n) &&
         vector_of(context, a[2], "b", 3, n + 4) && size_of(context, a[3], "ra", n[3]) &&
         size_of(context, a[4], "rb", n[7]) && make_shape(context, Op::cone, *p, n, out);
}

bool sweep(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  int32_t count, radii;
  if (!points_of(context, a[0], "sweep", p) || !count_of(context, a[1], "points", count) ||
      !count_of(context, a[2], "radii", radii))
  {
    return false;
  }
  if (count != radii) {
    return context.fail({"`sweep` got ", count, count == 1 ? " point" : " points", " and ", radii,
                         radii == 1 ? " radius" : " radii", ". It needs one radius for each point."});
  }
  if (count < 2) {
    return context.fail({"`sweep` needs at least 2 points, but got ", count});
  }
  double *n = context.memory.array<double>(4 * size_t(count));
  for (int32_t i = 0; i < count; i++) {
    Value point, radius;
    if (!context.step(4) || !element(context, a[1], i, point) || !element(context, a[2], i, radius) ||
        !vector_of(context, point, "points", 3, n + 4 * i) || !size_of(context, radius, "radii", n[4 * i + 3]))
    {
      return false;
    }
  }
  return make_shape(context, Op::sweep, *p, util::span<const double>(n, 4 * size_t(count)), out);
}

bool extrude(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  int32_t given;
  double height;
  if (!points_of(context, a[0], "extrude", p) || !count_of(context, a[1], "outline", given) ||
      !size_of(context, a[2], "h", height))
  {
    return false;
  }
  double *numbers = context.memory.array<double>(1 + 2 * size_t(given));
  numbers[0] = height;
  int32_t count;
  if (!outline_of(context, a[1], count, numbers + 1)) {
    return false;
  }
  if (!has_three_vertices(numbers + 1, count)) {
    return context.fail({"the outline of `extrude` needs at least 3 different points"});
  }
  return make_shape(context, Op::extrude, *p, util::span<const double>(numbers, 1 + 2 * size_t(count)), out);
}

/* ---- position ---- */

bool move(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  double by[3];
  if (!points_of(context, a[0], "move", p)) {
    return false;
  }
  if (!(a[1].is(Value::Kind::points) && a[1].points->columns == 3) && !vector_of(context, a[1], "by", 3, by)) {
    return false;
  }
  return apply(context, Fn::subtract, a[0], a[1], out);
}

/** The index of the axis that a text names, or -1. */
int axis_index(const Value &value)
{
  const std::string_view text = value.is(Value::Kind::text) ? value.text() : std::string_view();
  return text == "x" ? 0 : text == "y" ? 1 : text == "z" ? 2 : -1;
}

bool turn(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  double axis[3] = {0, 0, 0}, degrees = 0;
  if (!points_of(context, a[0], "turn", p)) {
    return false;
  }
  if (const int i = axis_index(a[1]); i >= 0) {
    axis[i] = 1;
  }
  else if (a[1].is(Value::Kind::text)) {
    return context.fail({"the axis can be 'x', 'y', 'z' or a vector, not ", Piece::quoted(a[1].text())});
  }
  else if (a[1].is_scalar()) {
    return context.fail(
        {"the second argument of `turn` is the axis and the third the angle, as in `turn(p, 'z', 90)`"});
  }
  else if (!vector_of(context, a[1], "axis", 3, axis)) {
    return false;
  }
  if (!number_of(context, a[2], "degrees", degrees)) {
    return false;
  }
  const double length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
  if (!(length > 0) || !std::isfinite(length)) {
    return context.fail({length > 0 ? "the vector `axis` is too long" : "the vector `axis` has no length"});
  }
  Value angle, sine, cosine;
  if (!apply(context, Fn::radians, Value::of_number(degrees), angle) || !apply(context, Fn::sin, angle, sine) ||
      !apply(context, Fn::cos, angle, cosine))
  {
    return false;
  }
  const double x = axis[0] / length, y = axis[1] / length, z = axis[2] / length;
  const double k[3][3] = {{0, -z, y}, {z, 0, -x}, {-y, x, 0}};
  const double s = sine.number, rest = 1 - cosine.number;
  Array *matrix;
  if (!make_array(context, 2, 3, 3, NumberType::number, matrix)) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      const double square = rest * k[i][0] * k[0][j] + rest * k[i][1] * k[1][j] + rest * k[i][2] * k[2][j];
      matrix->data[3 * i + j] = (i == j ? 1 : 0) + s * k[i][j] + square;
    }
  }
  return matrix_product(context, a[0], Value::of_array(matrix), out);
}

bool mirror(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  if (!points_of(context, a[0], "mirror", p)) {
    return false;
  }
  const int axis = axis_index(a[1]);
  if (axis < 0) {
    const util::string what = describe(a[1]);
    return context.fail({"the axis of `mirror` has to be 'x', 'y' or 'z', not ", std::string_view(what)});
  }
  Points *made;
  if (!make_points(context, 3, false, made)) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    made->node[i] = i == axis ? context.builder.negative(p->node[i]) : p->node[i];
  }
  out = Value::of_points(made);
  return context.built();
}

/* ---- joints ---- */

template <Fn fn> bool join(Context &context, const Arguments &a, Value &out)
{
  constexpr const char *name = fn == Fn::minimum ? "union" : "intersect";
  if (a.count == 0) {
    return context.fail({Piece::quoted(name), " needs at least one distance"});
  }
  for (int32_t i = 0; i < a.count; i++) {
    if (!context.step() || !distance(context, a[i], name)) {
      return false;
    }
    const Value before = out;
    if (i == 0) {
      out = a[i];
    }
    else if (!apply(context, fn, before, a[i], out)) {
      return false;
    }
  }
  return true;
}

/** Cutters grow by twice the overlap. */
double cutter_overlap(const Context &context)
{
  return 2 * context.overlap;
}

bool cut(Context &context, const Arguments &a, Value &out)
{
  Value outside;
  return distance(context, a[0], "cut") && distance(context, a[1], "cut") &&
         apply(context, Fn::subtract, Value::of_number(cutter_overlap(context)), a[1], outside) &&
         apply(context, Fn::maximum, a[0], outside, out);
}

bool blend(Context &context, const Value &a, const Value &b, const Value &k, Value &out)
{
  if (k.is_scalar() && k.as_number() < 0) {
    return context.fail({"`k` can't be negative, but is ", k.as_number()});
  }
  if (a.is_scalar() && b.is_scalar() && k.is_scalar()) {
    out = Value::of_number(smooth_union(a.as_number(), b.as_number(), k.as_number()));
    return std::isfinite(out.number) || context.fail({"the result is too large"});
  }
  Builder &builder = context.builder;
  const auto node = [&](const Value &v) {
    return v.is(Value::Kind::points) ? v.points->node[0] : builder.constant(v.as_number());
  };
  const int32_t first = node(a), second = node(b), size = node(k);
  return one_node(context, builder.make(Op::smooth_union, first, second, size), out);
}

bool smooth_union_of(Context &context, const Arguments &a, Value &out)
{
  constexpr std::string_view name = "smooth_union";
  return distance(context, a[0], name) && distance(context, a[1], name) && distance(context, a[2], name) &&
         blend(context, a[0], a[1], a[2], out);
}

bool smooth_intersect(Context &context, const Arguments &a, Value &out)
{
  constexpr std::string_view name = "smooth_intersect";
  Value first, second, blended;
  return distance(context, a[0], name) && distance(context, a[1], name) && distance(context, a[2], name) &&
         apply(context, Fn::negate, a[0], first) && apply(context, Fn::negate, a[1], second) &&
         blend(context, first, second, a[2], blended) && apply(context, Fn::negate, blended, out);
}

bool smooth_cut(Context &context, const Arguments &a, Value &out)
{
  constexpr std::string_view name = "smooth_cut";
  Value inside, tool, blended;
  return distance(context, a[0], name) && distance(context, a[1], name) && distance(context, a[2], name) &&
         apply(context, Fn::negate, a[0], inside) &&
         apply(context, Fn::subtract, a[1], Value::of_number(cutter_overlap(context)), tool) &&
         blend(context, inside, tool, a[2], blended) && apply(context, Fn::negate, blended, out);
}

bool fade(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  double at[3], k, radius;
  if (!points_of(context, a[0], "fade", p) || !vector_of(context, a[1], "point", 3, at) ||
      !number_of(context, a[2], "k", k) || !size_of(context, a[3], "radius", radius))
  {
    return false;
  }
  if (!(k > 0)) {
    return context.fail({"`k` has to be above 0, but is ", k});
  }
  Builder &b = context.builder;
  int32_t from[3];
  for (int i = 0; i < 3; i++) {
    const int32_t by = b.constant(at[i]);
    from[i] = b.make(Op::sub, p->node[i], by);
  }
  const int32_t zero = b.constant(0), one = b.constant(1), size = b.constant(k);
  const int32_t beyond = b.make(Op::max, b.shape(Op::sphere, from, util::span<const double>(&radius, 1)), zero);
  const int32_t share = b.make(Op::sub, one, b.make(Op::div, beyond, size));
  const int32_t clipped = b.make(Op::min, b.make(Op::max, share, zero), one);
  return one_node(context, b.make(Op::mul, size, clipped), out);
}

constexpr LibraryFunction kShapes[] = {
    {"move", "p by", move},
    {"turn", "p axis degrees", turn},
    {"mirror", "p axis", mirror},
    {"sphere", "p r", sphere},
    {"ellipsoid", "p a b c", ellipsoid},
    {"box", "p sx sy sz round? chamfer?", box},
    {"cylinder", "p r h round? chamfer?", cylinder},
    {"cone", "p a b ra rb", cone},
    {"sweep", "p points radii", sweep},
    {"extrude", "p outline h", extrude},
    {"union", "*", join<Fn::minimum>},
    {"intersect", "*", join<Fn::maximum>},
    {"cut", "d tool", cut},
    {"smooth_union", "a b k", smooth_union_of},
    {"smooth_intersect", "a b k", smooth_intersect},
    {"smooth_cut", "d tool k", smooth_cut},
    {"fade", "p point k radius", fade},
    {"part", "d name material i?", part},
    {"curve", "points n", curve},
    {"revolve", "p outline", revolve},
    {"around", "p count", around},
};

} // namespace

util::span<const LibraryFunction> shape_functions()
{
  return kShapes;
}

} // namespace ubertopo::implicit::lang
