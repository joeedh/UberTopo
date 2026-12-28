/* Frames (docs/plans/2026-12-24-placement-record/frames.md). All ops are exact: + - * /, std::sqrt, comparisons,
 * powers of two, and in turned_by() std::fmod and detmath. The order of the operations is part of the result, so a
 * change of it changes hashes. */

#include "ubertopo/proc/nodes/place/frame.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/value/bytes.h"

#include "litestl/io/bytes.h"
#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace ubertopo::proc {

/* ---- The arithmetic ---- */

/* 0 for -0, and otherwise v. */
static double no_minus(double v)
{
  return v + 0.0;
}

/* v * 2^n, where the result is below 2 and n is -1023 or more. A product is rounded alike on every machine, also if it
 * is denormal, which std::ldexp doesn't promise. 2^1074 isn't a double, so a large power takes two steps. */
static double times_power(double v, int n)
{
  constexpr int kStep = 1000;
  return n > kStep ? v * std::ldexp(1.0, kStep) * std::ldexp(1.0, n - kStep) : v * std::ldexp(1.0, n);
}

/* Scales the numbers by a power of two, so that the largest is from 1 up to 2. False if all are 0 or one isn't finite. */
static bool scale_to_one(double *v, int count)
{
  double largest = 0;
  for (int i = 0; i < count; i++) {
    if (!std::isfinite(v[i])) {
      return false;
    }
    largest = std::max(largest, std::fabs(v[i]));
  }
  if (largest == 0) {
    return false;
  }
  int power = 0;
  std::frexp(largest, &power); /* largest = m * 2^power, with m from 1/2 up to 1 */
  for (int i = 0; i < count; i++) {
    v[i] = times_power(v[i], 1 - power);
  }
  return true;
}

/* Gives a quaternion that isn't 0 its one form. */
static void set_turn(Frame &f, double w, double x, double y, double z)
{
  double q[4] = {w, x, y, z};
  scale_to_one(q, 4);
  int first = 0;
  while (first < 3 && q[first] == 0) {
    first++;
  }
  const double sign = q[first] < 0 ? -1 : 1;
  for (int i = 0; i < 4; i++) {
    f.turn[i] = no_minus(sign * q[i]);
  }
}

void FrameMatrix::point(const double v[3], double out[3]) const
{
  for (int r = 0; r < 3; r++) {
    out[r] = no_minus(m[r][3] + (m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2]));
  }
}

FrameMatrix matrix_of(const Frame &f)
{
  const double w = f.turn[0], x = f.turn[1], y = f.turn[2], z = f.turn[3];
  const double s = 2 / (w * w + x * x + y * y + z * z);
  FrameMatrix out = {{{1 - s * (y * y + z * z), s * (x * y - w * z), s * (x * z + w * y), f.at[0]},
                      {s * (x * y + w * z), 1 - s * (x * x + z * z), s * (y * z - w * x), f.at[1]},
                      {s * (x * z - w * y), s * (y * z + w * x), 1 - s * (x * x + y * y), f.at[2]}}};
  for (auto &row : out.m) {
    for (double &v : row) {
      v = no_minus(v);
    }
  }
  return out;
}

Frame compose(const Frame &a, const Frame &b)
{
  Frame out;
  matrix_of(a).point(b.at, out.at);
  const double *p = a.turn, *q = b.turn;
  set_turn(out, p[0] * q[0] - p[1] * q[1] - p[2] * q[2] - p[3] * q[3],
           p[0] * q[1] + p[1] * q[0] + p[2] * q[3] - p[3] * q[2],
           p[0] * q[2] - p[1] * q[3] + p[2] * q[0] + p[3] * q[1],
           p[0] * q[3] + p[1] * q[2] - p[2] * q[1] + p[3] * q[0]);
  return out;
}

Frame level_turn(double half_cos, double half_sin)
{
  Frame out;
  set_turn(out, half_cos, 0, 0, half_sin);
  return out;
}

Frame turned_by(double degrees)
{
  /* The quarter turns are taken out of the angle first, which is exact, and put back as whole numbers. So 90 degrees
   * are a quarter turn, and 45 and 135 degrees differ by one. */
  constexpr double kHalfDegree = 3.141592653589793 / 360;
  const double angle = std::fmod(degrees, 360);
  const int quarters = int(std::floor(angle / 90 + 0.5));
  double s, c;
  litestl::math::detmath::sincos((angle - quarters * 90) * kHalfDegree, &s, &c);
  /* a multiple of cosine and sine of half of 0, 1, 2 and 3 quarter turns */
  constexpr int kTurns[4][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}};
  const int *q = kTurns[(quarters + 8) % 4];
  return level_turn(q[0] * c - q[1] * s, q[0] * s + q[1] * c);
}

Frame inverse(const Frame &f)
{
  Frame out;
  set_turn(out, f.turn[0], -f.turn[1], -f.turn[2], -f.turn[3]);
  double back[3];
  matrix_of(out).point(f.at, back);
  for (int c = 0; c < 3; c++) {
    out.at[c] = no_minus(-back[c]);
  }
  return out;
}

Frame mirror_image(const Frame &f)
{
  Frame out;
  set_turn(out, f.turn[0], -f.turn[1], f.turn[2], -f.turn[3]);
  out.at[0] = f.at[0];
  out.at[1] = no_minus(-f.at[1]);
  out.at[2] = f.at[2];
  return out;
}

bool is_finite(const Frame &f)
{
  const auto finite = [](double v) { return std::isfinite(v); };
  return std::all_of(f.at, f.at + 3, finite) && std::all_of(f.turn, f.turn + 4, finite);
}

bool has_one_form(const Frame &f)
{
  const auto minus_zero = [](double v) { return v == 0 && std::signbit(v); };
  if (!is_finite(f) || std::any_of(f.at, f.at + 3, minus_zero) || std::any_of(f.turn, f.turn + 4, minus_zero)) {
    return false;
  }
  double largest = 0, first = 0;
  for (const double v : f.turn) {
    largest = std::max(largest, std::fabs(v));
    first = first == 0 ? v : first;
  }
  return largest >= 1 && largest < 2 && first > 0;
}

/* ---- From directions ---- */

const char *direction_fault_text(DirectionFault fault)
{
  switch (fault) {
  case DirectionFault::None:
    break;
  case DirectionFault::X:
    return "the direction x is 0 or isn't finite";
  case DirectionFault::Z:
    return "the direction z is 0 or isn't finite";
  case DirectionFault::Parallel:
    return "the directions x and z are parallel";
  }
  return "";
}

static double dot(const double a[3], const double b[3])
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void set_length_one(double v[3])
{
  const double length = std::sqrt(dot(v, v));
  for (int c = 0; c < 3; c++) {
    v[c] /= length;
  }
}

/* The quaternion of a matrix with the columns x, y and z. Each of the four numbers can be the one that the others are
 * divided by; here nothing is divided, as the length doesn't matter. The largest one loses the least by rounding. */
static void set_turn_from_axes(Frame &f, const double x[3], const double y[3], const double z[3])
{
  const double w2 = 1 + x[0] + y[1] + z[2], x2 = 1 + x[0] - y[1] - z[2];
  const double y2 = 1 - x[0] + y[1] - z[2], z2 = 1 - x[0] - y[1] + z[2];
  const double largest = std::max(std::max(w2, x2), std::max(y2, z2));
  if (w2 == largest) {
    set_turn(f, w2, y[2] - z[1], z[0] - x[2], x[1] - y[0]);
  }
  else if (x2 == largest) {
    set_turn(f, y[2] - z[1], x2, x[1] + y[0], z[0] + x[2]);
  }
  else if (y2 == largest) {
    set_turn(f, z[0] - x[2], x[1] + y[0], y2, y[2] + z[1]);
  }
  else {
    set_turn(f, x[1] - y[0], z[0] + x[2], y[2] + z[1], z2);
  }
}

DirectionFault frame_from_directions(const double at[3], const double x_in[3], const double z_in[3], Frame &out)
{
  constexpr double kParallel = 1e-12; /* the square of a length */
  double x[3] = {x_in[0], x_in[1], x_in[2]}, z[3] = {z_in[0], z_in[1], z_in[2]};
  /* without this step the squares of very long or very short directions overflow or become 0 */
  if (!scale_to_one(x, 3)) {
    return DirectionFault::X;
  }
  if (!scale_to_one(z, 3)) {
    return DirectionFault::Z;
  }
  set_length_one(x);
  set_length_one(z);
  const double along = dot(x, z);
  for (int c = 0; c < 3; c++) {
    x[c] -= along * z[c];
  }
  if (dot(x, x) < kParallel) {
    return DirectionFault::Parallel;
  }
  set_length_one(x);
  const double y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
  set_turn_from_axes(out, x, y, z);
  for (int c = 0; c < 3; c++) {
    out.at[c] = no_minus(at[c]);
  }
  return DirectionFault::None;
}

/* ---- The type, and cells ---- */

static const Frame &as_frame(const Object &v)
{
  return static_cast<const FrameValue &>(v).frame;
}

TypeFns frame_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    for (const double n : as_frame(v).at) {
      h.f64_bits(n);
    }
    for (const double n : as_frame(v).turn) {
      h.f64_bits(n);
    }
  };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &v, const IdMap &, string &) { return make_object(FrameValue(as_frame(v))); };
  f.write = [](const Object &v, string &out) {
    litestl::io::ByteWriter w;
    w.put(as_frame(v).at, sizeof(Frame::at));
    w.put(as_frame(v).turn, sizeof(Frame::turn));
    append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
  };
  f.read = [](const ReadContext &, std::string_view bytes, string &why) {
    if (bytes.size() != sizeof(Frame::at) + sizeof(Frame::turn)) {
      why = "a frame has 56 bytes";
      return ObjectPtr();
    }
    litestl::io::ByteReader r(bytes.data(), bytes.size());
    Frame frame;
    r.get(frame.at, sizeof(frame.at));
    r.get(frame.turn, sizeof(frame.turn));
    if (!has_one_form(frame)) {
      why = "a frame isn't in its one form";
      return ObjectPtr();
    }
    return make_object(FrameValue(frame));
  };
  f.bytes = [](const Object &) { return kBlockBytes + int64_t(sizeof(FrameValue)); };
  return f;
}

void add_frame(CellsBuilder &cells, const Frame &f)
{
  const double v[] = {f.at[0], f.at[1], f.at[2], f.turn[0], f.turn[1], f.turn[2], f.turn[3]};
  static_assert(std::size(v) == kMaxCellNumbers);
  cells.add_vector(v);
}

Frame frame_in(const Cells &cells, int row)
{
  Frame out;
  for (int c = 0; c < 3; c++) {
    out.at[c] = cells.number(row, c);
  }
  for (int c = 0; c < 4; c++) {
    out.turn[c] = cells.number(row, 3 + c);
  }
  return out;
}

/* ---- The ops ---- */

/* Where a frame puts x and z, both of length 1. */
static void split(const Frame &f, double x[3], double z[3])
{
  const FrameMatrix matrix = matrix_of(f);
  for (int r = 0; r < 3; r++) {
    x[r] = matrix.m[r][0];
    z[r] = matrix.m[r][2];
  }
}

static void frame_make(OpCall &call)
{
  constexpr int kAt = 0, kX = 1, kZ = 2;
  Frame out;
  const DirectionFault fault = frame_from_directions(call.input(kAt).value().f, call.input(kX).value().f,
                                                     call.input(kZ).value().f, out);
  if (fault != DirectionFault::None) {
    return call.fail(op_says(call) + direction_fault_text(fault), fault == DirectionFault::Z ? kZ : kX);
  }
  call.give(0, make_object(FrameValue(out)));
}

static void frame_split(OpCall &call)
{
  const Frame &f = call.object<FrameValue>(0).frame;
  double x[3], z[3];
  split(f, x, z);
  const double *const outputs[] = {f.at, x, z};
  for (int i = 0; i < 3; i++) {
    Value v;
    v.type = kVec3;
    std::copy(outputs[i], outputs[i] + 3, v.f);
    call.give(i, std::move(v));
  }
}

static void column_frame(OpCall &call)
{
  constexpr int kAt = 0;
  /* a direction's column, and the one for all rows, which is used if there is no column */
  struct Direction {
    int column, axis;
    const Cells *cells = nullptr;
    RowMap map = {};
  } x{1, 3}, z{2, 4};
  if (!needs_type(call, kAt, CellType::Vec3)) {
    return;
  }
  const ColumnValues &at = call.object<ColumnValues>(kAt);
  for (Direction *d : {&x, &z}) {
    if (call.given(d->column)) {
      if (!needs_type(call, d->column, CellType::Vec3) || !match_column(call, *at.rows(), kAt, d->column, true, d->map)) {
        return;
      }
      d->cells = &call.object<ColumnValues>(d->column).cells();
    }
  }
  const auto read = [&](const Cells *cells, int row, int axis, double out[3]) {
    for (int c = 0; c < 3; c++) {
      out[c] = cells ? cells->number(row, c) : call.input(axis).value().f[c];
    }
  };
  CellsBuilder values(CellType::Frame, at.cells().size());
  for (int row = 0; row < at.cells().size(); row++) {
    double p[3], forward[3], up[3];
    read(&at.cells(), row, kAt, p);
    read(x.cells, x.cells ? x.map[row] : row, x.axis, forward);
    read(z.cells, z.cells ? z.map[row] : row, z.axis, up);
    Frame f;
    const DirectionFault fault = frame_from_directions(p, forward, up, f);
    if (fault != DirectionFault::None) {
      string message = op_says(call);
      append_row(message, *at.rows(), row);
      append(message, ": ");
      append(message, direction_fault_text(fault));
      const Direction &blamed = fault == DirectionFault::Z ? z : x;
      return call.fail(std::move(message), blamed.cells ? blamed.column : blamed.axis);
    }
    add_frame(values, f);
  }
  string why;
  give_column(call, 0, at.rows(), values.finish(why));
}

static void column_split_frame(OpCall &call)
{
  if (!needs_type(call, 0, CellType::Frame)) {
    return;
  }
  const ColumnValues &frames = call.object<ColumnValues>(0);
  const int rows = frames.cells().size();
  CellsBuilder at(CellType::Vec3, rows), x(CellType::Vec3, rows), z(CellType::Vec3, rows);
  for (int row = 0; row < rows; row++) {
    const Frame f = frame_in(frames.cells(), row);
    double forward[3], up[3];
    split(f, forward, up);
    at.add_vector(f.at);
    x.add_vector(forward);
    z.add_vector(up);
  }
  string why;
  give_column(call, 0, frames.rows(), at.finish(why));
  give_column(call, 1, frames.rows(), x.finish(why));
  give_column(call, 2, frames.rows(), z.finish(why));
}

bool add_frame_ops(OpTable &table, string &why)
{
  const TypeId column = table.find_type(kColumnType);
  if (column == kNoType) {
    why = "column.frame needs the type column in the table first";
    return false;
  }
  TypeDef type;
  type.name = kFrameType;
  type.fns = frame_fns();
  const TypeId frame = table.add_type(std::move(type), why);
  if (frame < 0) {
    return false;
  }
  Value forward, up;
  forward.type = up.type = kVec3;
  forward.f[0] = up.f[2] = 1;
  const auto in = [](const char *name, TypeId input, bool optional = false) { return InputDef{name, input, optional, Value()}; };
  const auto add = [&](const char *name, Vector<InputDef> inputs, Vector<OutputDef> outputs, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs = std::move(outputs);
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  return add("frame.make", {in("at", kVec3), {"x", kVec3, false, forward}, {"z", kVec3, false, up}}, {{"frame", frame}},
             frame_make) &&
         add("frame.split", {in("frame", frame)}, {{"at", kVec3}, {"x", kVec3}, {"z", kVec3}}, frame_split) &&
         add("column.frame",
             {in("at", column), in("x", column, true), in("z", column, true), {"x_axis", kVec3, false, forward},
              {"z_axis", kVec3, false, up}},
             {{"values", column}}, column_frame) &&
         add("column.split_frame", {in("values", column)}, {{"at", column}, {"x", column}, {"z", column}},
             column_split_frame);
}

} // namespace ubertopo::proc
