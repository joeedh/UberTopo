/* The functions that the experiment's language didn't have: names of parts, curves, turned outlines, and repeated
 * shapes. */

#include <algorithm>
#include <cmath>

#include "ubertopo/implicit/lang/arrays.h"
#include "ubertopo/implicit/lang/library.h"

namespace ubertopo::implicit::lang {

namespace {

constexpr double kPi = 0x1.921fb54442d18p+1;

/* ---- names of parts ---- */

/** A name or a material. @p argument: which of them. */
bool label_of(Context &context, const Value &value, std::string_view argument, std::string_view &out)
{
  constexpr int kMostLetters = 60;
  if (!value.is(Value::Kind::text)) {
    const util::string what = describe(value);
    return context.fail({Piece::quoted(argument), " has to be a text, as in `'steel'`, not ", std::string_view(what)});
  }
  out = value.text();
  if (out.empty()) {
    return context.fail({Piece::quoted(argument), " is empty"});
  }
  if (out.size() > size_t(kMostLetters)) {
    return context.fail({Piece::quoted(argument), " has ", int64_t(out.size()), " characters, but at most ",
                         kMostLetters, " are possible"});
  }
  const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
  const auto allowed = [&](char c) {
    return letter(c) || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
  };
  if (!letter(out[0]) || !std::all_of(out.begin(), out.end(), allowed)) {
    return context.fail({Piece::quoted(argument),
                         " has to begin with a letter, and can only have letters, digits, `_`, `-` and `.`, but is ",
                         Piece::quoted(out)});
  }
  return true;
}

/** The number of a part, which it gets if it has none. */
bool part_number(Context &context, std::string_view name, std::string_view material, int32_t &out)
{
  Parts &parts = context.parts;
  out = parts.names.find(name);
  if (out < 0) {
    char *own = context.memory.array<char>(name.size());
    std::copy(name.begin(), name.end(), own);
    out = parts.names.add({own, name.size()});
    PartText text;
    Piece(name).append_to(text.name);
    Piece(material).append_to(text.material);
    parts.texts.append(text);
    parts.lines.append(context.at().line);
    return true;
  }
  const std::string_view before = parts.texts[out].material;
  return before == material ||
         context.fail({"the part ", Piece::quoted(name), " already has the material ", Piece::quoted(before),
                       " in line ", parts.lines[out], ", so it can't have ", Piece::quoted(material), " here"});
}

/* ---- curves ---- */

/** What the points of a curve are: 0 for plain numbers, otherwise how many coordinates they have. */
bool coordinates_of(Context &context, const Value &point, int32_t &out)
{
  if (point.is_scalar()) {
    out = 0;
    return true;
  }
  if (!point.is_sequence() && !point.is(Value::Kind::array)) {
    const util::string what = describe(point);
    return context.fail({"the points of `curve` have to be known numbers, or lists of 2 to 4 known numbers, not ",
                         std::string_view(what)});
  }
  if (!length(context, point, out)) {
    return false;
  }
  return (out >= 2 && out <= 4) ||
         context.fail({"the points of `curve` have 2 to 4 coordinates, or are plain numbers, but one has ", out});
}

/** Between b and c, with a before b and d after c. @p t from 0 to 1. At t = 0 it is exactly b. */
double catmull_rom(double a, double b, double c, double d, double t)
{
  const double t1 = c - a, t2 = 2 * a - 5 * b + 4 * c - d, t3 = 3 * (b - c) + d - a;
  return 0.5 * (2 * b + t * (t1 + t * (t2 + t * t3)));
}

/* ---- turned outlines ---- */

/** Leaves only the first and the last of several vertices in a row on the axis, or one if they are equal. At least one
 * vertex isn't on the axis. */
int32_t join_on_axis(const double *v, int32_t count, double *out)
{
  int32_t first = 0;
  while (v[2 * first] == 0) {
    first++;
  }
  /* It begins beside the axis, so no run goes over the end of the list. */
  const auto at = [&](int32_t i) { return v + 2 * ((first + i) % count); };
  int32_t made = 0;
  const auto keep = [&](const double *vertex) { std::copy_n(vertex, 2, out + 2 * made++); };
  for (int32_t i = 0; i < count;) {
    const double *vertex = at(i++), *last = vertex;
    while (vertex[0] == 0 && i < count && at(i)[0] == 0) {
      last = at(i++);
    }
    keep(vertex);
    if (!same_vertex(vertex, last)) {
      keep(last);
    }
  }
  return made;
}

} // namespace

bool part(Context &context, const Arguments &a, Value &out)
{
  std::string_view name, material;
  if (!distance(context, a[0], "part")) {
    return false;
  }
  if (a[0].is_scalar()) {
    const util::string what = describe(a[0]);
    return context.fail({"`part` needs a distance that depends on p, not ", std::string_view(what)});
  }
  if (!label_of(context, a[1], "name", name) || !label_of(context, a[2], "material", material)) {
    return false;
  }
  util::string numbered;
  if (a.given(3) && !a[3].is(Value::Kind::none)) {
    int64_t i;
    if (!to_whole(context, a[3], "`i`", i)) {
      return false;
    }
    Piece(name).append_to(numbered);
    Piece("[").append_to(numbered);
    Piece(i).append_to(numbered);
    Piece("]").append_to(numbered);
    name = numbered;
  }
  int32_t number;
  return part_number(context, name, material, number) &&
         one_node(context, context.builder.mark(a[0].points->node[0], number), out);
}

bool curve(Context &context, const Arguments &a, Value &out)
{
  int32_t count, coordinates = 0;
  int64_t n;
  if (!count_of(context, a[0], "points", count) || !to_whole(context, a[1], "`n`", n)) {
    return false;
  }
  if (count < 2) {
    return context.fail({"`curve` needs at least 2 points, but got ", count});
  }
  if (n < 1) {
    return context.fail({"`n` has to be at least 1, but is ", n});
  }
  double *numbers = nullptr;
  int32_t columns = 1;
  for (int32_t i = 0; i < count; i++) {
    Value point;
    int32_t its;
    if (!context.step(4) || !element(context, a[0], i, point) || !coordinates_of(context, point, its)) {
      return false;
    }
    if (i == 0) {
      coordinates = its;
      columns = std::max(its, 1);
      numbers = context.memory.array<double>(size_t(columns) * size_t(count));
    }
    if (its != coordinates) {
      return context.fail({"the points of `curve` have to be of one kind, but some have ",
                           std::max(coordinates, 1), " and some ", std::max(its, 1), " numbers"});
    }
    double *to = numbers + columns * i;
    const bool ok = coordinates ? vector_of(context, point, "points", columns, to, "") :
                                  number_of(context, point, "points", *to);
    if (!ok) {
      return false;
    }
  }

  if (!make_list(context, Value::Kind::list, (count - 1) * n + 1, out)) {
    return false;
  }
  for (int32_t i = 0; i < out.list->count; i++) {
    /* The last one is the end of the last piece. */
    const int32_t piece = std::min(int32_t(i / n), count - 2);
    const double t = double(i - piece * n) / double(n);
    const double *b = numbers + columns * piece, *c = b + columns;
    const double *before = piece > 0 ? b - columns : b, *after = piece < count - 2 ? c + columns : c;
    double at[4];
    for (int32_t j = 0; j < columns; j++) {
      at[j] = t == 1 ? c[j] : catmull_rom(before[j], b[j], c[j], after[j], t);
    }
    if (!coordinates) {
      out.list->items[i] = Value::of_number(std::clamp(at[0], std::min(*b, *c), std::max(*b, *c)));
      continue;
    }
    Array *point;
    if (!make_array(context, 1, columns, 1, NumberType::number, point)) {
      return false;
    }
    std::copy_n(at, columns, point->data);
    out.list->items[i] = Value::of_array(point);
  }
  return true;
}

bool revolve(Context &context, const Arguments &a, Value &out)
{
  /* An r below this part of the outline's size counts as 0. A half circle from sines ends at 6e-16 and not at 0, which
   * would leave a hole along the axis. */
  constexpr double kOnAxis = 1e-9;

  const Points *p;
  int32_t count;
  if (!points_of(context, a[0], "revolve", p) || !count_of(context, a[1], "outline", count)) {
    return false;
  }
  double *v = context.memory.array<double>(2 * size_t(count));
  if (!outline_of(context, a[1], count, v, " r, z")) {
    return false;
  }
  double size = 0;
  for (int32_t i = 0; i < 2 * count; i++) {
    size = std::max(size, std::fabs(v[i]));
  }
  bool on_axis = true;
  for (int32_t i = 0; i < count; i++) {
    double &r = v[2 * i];
    if (r < -kOnAxis * size) {
      return context.fail({"the outline of `revolve` has the point (", r, ", ", v[2 * i + 1],
                           "), but its first number is the distance from the axis and can't be negative"});
    }
    r = r <= kOnAxis * size ? 0 : r;
    on_axis = on_axis && r == 0;
  }
  if (count > 0 && on_axis) {
    return context.fail({"all points of the outline of `revolve` are on the axis. It needs points (r, z) with r > 0."});
  }
  double *joined = context.memory.array<double>(2 * size_t(count));
  count = count ? join_on_axis(v, count, joined) : 0;
  if (!has_three_vertices(joined, count)) {
    return context.fail({"the outline of `revolve` needs at least 3 different points"});
  }
  const double height = 4 * size;
  if (!(height <= kMostSize)) {
    return context.fail({"the outline of `revolve` is too large: ", size});
  }

  /* An edge on the axis would be a surface inside of the solid. A detour through negative r takes its place, which is
   * nowhere the nearest one for r >= 0. */
  double *numbers = context.memory.array<double>(1 + 4 * size_t(count));
  int32_t used = 0;
  numbers[used++] = height;
  const auto add = [&](double r, double z) {
    numbers[used++] = r;
    numbers[used++] = z;
  };
  for (int32_t i = 0; i < count; i++) {
    const double *vertex = joined + 2 * i, *next = joined + 2 * ((i + 1) % count);
    add(vertex[0], vertex[1]);
    if (vertex[0] == 0 && next[0] == 0) {
      add(-size, vertex[1]);
      add(-size, next[1]);
    }
  }
  /* In the middle of the height, the end faces are too far away to matter. */
  Builder &b = context.builder;
  const int32_t radius = b.make(Op::norm2, p->node[0], p->node[1]);
  const int32_t middle = b.constant(height / 2);
  const int32_t at[3] = {radius, p->node[2], middle};
  return one_node(context, b.shape(Op::extrude, at, util::span<const double>(numbers, size_t(used))), out);
}

bool around(Context &context, const Arguments &a, Value &out)
{
  const Points *p;
  int64_t count;
  if (!points_of(context, a[0], "around", p) || !to_whole(context, a[1], "`count`", count)) {
    return false;
  }
  if (count < 1) {
    return context.fail({"`count` has to be at least 1, but is ", count});
  }
  Points *made;
  if (!make_points(context, 3, false, made)) {
    return false;
  }
  /* The angle is brought into the sector of the copy that stands in the direction +x. */
  Builder &b = context.builder;
  const int32_t sector = b.constant(2 * kPi / double(count)), half = b.constant(kPi / double(count));
  const int32_t angle = b.make(Op::atan2, p->node[1], p->node[0]);
  const int32_t from_edge = b.make(Op::mod, b.make(Op::add, angle, half), sector);
  const int32_t in_sector = b.make(Op::sub, from_edge, half);
  const int32_t radius = b.make(Op::norm2, p->node[0], p->node[1]);
  made->node[0] = b.make(Op::mul, radius, b.make(Op::cos, in_sector));
  made->node[1] = b.make(Op::mul, radius, b.make(Op::sin, in_sector));
  made->node[2] = p->node[2];
  out = Value::of_points(made);
  return context.built();
}

} // namespace ubertopo::implicit::lang
