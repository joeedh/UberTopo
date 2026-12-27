/* shape.faces, shape.set_faces and shape.empty (docs/plans/2026-12-24-simple-building/ops.md). */

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/faces/shape_ops.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* ---- shape.faces ---- */

namespace {

struct Measures {
  Frame frame;
  double length = 0, height = 0, area = 0;
};

struct Vec {
  double x = 0, y = 0, z = 0;
};

} // namespace

static double dot(Vec a, Vec b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

/* Twice the area of the face with its holes, in square steps, along each axis. The numbers are whole and exact: each
 * is below 2^56, and sums on the way there may wrap around. */
static Vec normal_of(const Shape &s, int face)
{
  const Loops &loops = *s.loops();
  const Places &places = *s.places();
  const StepPoint from = places[loops.points(loops.first_loop(face))[0]];
  uint64_t n[3] = {};
  for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
    const int count = loops.size(loop);
    for (int i = 0; i < count; i++) {
      const StepPoint &p = places[loops.points(loop)[i]], &q = places[loops.points(loop)[i + 1 < count ? i + 1 : 0]];
      const int64_t a[3] = {int64_t(p.x) - from.x, int64_t(p.y) - from.y, int64_t(p.z) - from.z};
      const int64_t b[3] = {int64_t(q.x) - from.x, int64_t(q.y) - from.y, int64_t(q.z) - from.z};
      for (int c = 0; c < 3; c++) {
        const int d = (c + 1) % 3, e = (c + 2) % 3;
        n[c] += uint64_t(a[d] * b[e]) - uint64_t(a[e] * b[d]);
      }
    }
  }
  return Vec{double(int64_t(n[0])), double(int64_t(n[1])), double(int64_t(n[2]))};
}

/* The frame has y against the face's normal. x and z lie in the face: x is level, and z goes up. On a face that is
 * level itself, x is the x of the shape. False if the face has no area. */
static bool measure_face(const Shape &s, int face, Measures &out)
{
  const Vec n = normal_of(s, face);
  const double size = std::sqrt(dot(n, n));
  if (size == 0) {
    return false;
  }
  Vec x{1, 0, 0}, z{0, n.z < 0 ? -1.0 : 1.0, 0};
  if (n.x != 0 || n.y != 0) {
    const double level = std::sqrt(n.x * n.x + n.y * n.y);
    x = Vec{-n.y / level, n.x / level, 0};
    /* the normal times x; upright faces get exactly up */
    z = n.z == 0 ? Vec{0, 0, 1} : Vec{-(n.z / size) * x.y, (n.z / size) * x.x, level / size};
  }
  const Loops &loops = *s.loops();
  const int outer = loops.first_loop(face);
  const StepPoint from = (*s.places())[loops.points(outer)[0]];
  double low[2] = {0, 0}, high[2] = {0, 0};
  for (int i = 1; i < loops.size(outer); i++) {
    const StepPoint &p = (*s.places())[loops.points(outer)[i]];
    const Vec v{double(p.x) - from.x, double(p.y) - from.y, double(p.z) - from.z};
    const double at[2] = {dot(v, x), dot(v, z)};
    for (int c = 0; c < 2; c++) {
      low[c] = std::min(low[c], at[c]);
      high[c] = std::max(high[c], at[c]);
    }
  }
  const double at[3] = {(from.x + (x.x * low[0] + z.x * low[1])) * kStep,
                        (from.y + (x.y * low[0] + z.y * low[1])) * kStep,
                        (from.z + (x.z * low[0] + z.z * low[1])) * kStep};
  const double along[3] = {x.x, x.y, x.z}, up[3] = {z.x, z.y, z.z};
  out.length = (high[0] - low[0]) * kStep;
  out.height = (high[1] - low[1]) * kStep;
  out.area = size / 2 * kStep * kStep;
  return frame_from_directions(at, along, up, out.frame) == DirectionFault::None;
}

void shape_faces(OpCall &call)
{
  const Shape &s = call.object<Shape>(0);
  const int count = s.faces().size();
  CellsBuilder frame(CellType::Frame, count), length(CellType::Float, count), height(CellType::Float, count),
      area(CellType::Float, count);
  for (int face = 0; face < count; face++) {
    Measures m;
    if (!measure_face(s, face, m)) {
      string message = op_says(call);
      append_face(message, s, face);
      append(message, " has no area");
      return call.fail(std::move(message), 0);
    }
    add_frame(frame, m.frame);
    length.add_float(m.length);
    height.add_float(m.height);
    area.add_float(m.area);
  }
  Collection out = s.faces();
  string why;
  out.set("frame", frame.finish(why));
  out.set("length", length.finish(why));
  out.set("height", height.finish(why));
  out.set("area", area.finish(why));
  call.give(0, make_object(std::move(out)));
}

/* ---- shape.set_faces ---- */

static bool is_measure(std::string_view name)
{
  return name == "frame" || name == "length" || name == "height" || name == "area";
}

/* The columns that shape.set_faces has to leave alone. */
static const char *fixed_column(std::string_view name)
{
  for (const FaceColumn c : {FaceColumn::Front, FaceColumn::Back, FaceColumn::Fills}) {
    if (name == kFaceColumns[int(c)].name) {
      return kFaceColumns[int(c)].name;
    }
  }
  return nullptr;
}

static bool equal_cells(const Cells &a, int row_a, const Cells &b, int row_b)
{
  return a.type() == CellType::Bool ? a.boolean(row_a) == b.boolean(row_b)
                                    : (*a.refs())[row_a] == (*b.refs())[row_b];
}

/* The column's name, for the start of a message. */
static string column_says(const OpCall &call, std::string_view name)
{
  string out = op_says(call) + "the column ";
  append_excerpt(out, name);
  return out;
}

void shape_set_faces(OpCall &call)
{
  constexpr int kShape = 0, kFaces = 1;
  const Shape &s = call.object<Shape>(kShape);
  const Collection &table = call.object<Collection>(kFaces);
  const RowMap at = match_rows(*table.ids(), *s.faces().ids());
  if (at.missing >= 0) {
    return fail_row(call, *table.ids(), at.missing, "isn't a face of the shape", kFaces);
  }
  const int count = s.faces().size();
  Vector<int, 1> row_of; /* by face, or -1 */
  row_of.resize(size_t(count));
  std::fill(row_of.begin(), row_of.end(), -1);
  for (int row = 0; row < table.size(); row++) {
    row_of[at[row]] = row;
  }
  Collection faces = s.faces();
  for (const Collection::Column &column : table.columns()) {
    const std::string_view name = view(column.name);
    if (is_measure(name)) {
      continue;
    }
    const Cells *old = s.faces().find(name);
    const CellType type = column.cells->type();
    if (old && old->type() != type) {
      string message = column_says(call, name);
      append(message, " has values of the type ");
      append(message, cell_type_name(type));
      append(message, ", but the shape has ");
      append(message, cell_type_name(old->type()));
      append(message, " there");
      return call.fail(std::move(message), kFaces);
    }
    if (fixed_column(name)) {
      for (int row = 0; row < table.size(); row++) {
        if (!equal_cells(*column.cells, row, *old, at[row])) {
          string message = column_says(call, name);
          append(message, " differs from the shape's for ");
          append_face(message, s, at[row]);
          append(message, "; front, back and fills can't be changed");
          return call.fail(std::move(message), kFaces);
        }
      }
      continue;
    }
    string why;
    const auto source = [&](int face) {
      return row_of[face] >= 0 ? CellSource{column.cells.get(), row_of[face]} : CellSource{old, face};
    };
    CellsPtr cells = gather_cells(type, count, source, why);
    if (!cells) {
      string message = column_says(call, name);
      append(message, " is new, and the table doesn't have all faces: ");
      append(message, view(why));
      return call.fail(std::move(message), kFaces);
    }
    if (!old || !(old->hash() == cells->hash())) {
      faces.set(name, std::move(cells));
    }
  }
  call.give(0, make_object(Shape(s.point_ids(), s.places(), s.loops(), std::move(faces), s.spaces())));
}

/* ---- shape.empty ---- */

void shape_empty(OpCall &call)
{
  string why;
  ObjectPtr made = ShapeMaker().finish(why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::shape
