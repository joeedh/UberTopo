/* shape.mirror: a shape and its mirror image, joined in the plane between them
 * (docs/plans/2026-12-24-barriers-and-power-lines/ops.md). */

#include "ubertopo/shape/sweep/sweep_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/sweep/face_cross.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/map.h"
#include "litestl/util/set.h"

#include <algorithm>
#include <cstdlib>

namespace ubertopo::shape {

using namespace proc;

namespace {

/* A string: empty in the half that was there, and the plane's name in the new one. */
constexpr const char *kHalfColumn = "half";

struct Mirror {
  OpCall &call;
  const Shape &s;
  /* the axis across the plane */
  const int axis;
  const std::string_view plane;
  /* reads the shape */
  const ShapeMaker from;

  ShapeMaker maker;
  int towards = 0;                                         /* 1 or -1: on which side of the plane the shape is */
  Vector<int> kept;                                        /* the faces that aren't in the plane */
  litestl::util::Set<PersistentId> joined;                 /* the spaces that reach the plane */
  litestl::util::Map<PersistentId, PersistentId> mirrored; /* by face and by space */

  void fail(const string &message)
  {
    call.fail(op_says(call) + message, 0);
  }
  int32_t across(int point) const
  {
    const StepPoint &p = (*s.places())[point];
    return axis == 0 ? p.x : axis == 1 ? p.y : p.z;
  }
  bool in_plane(int face) const;
  int faces_towards(int face) const;
  bool find_side();
  bool sort_faces();
  bool touches_inside(int face, const FaceLoops &loops) const;
  PersistentId image_of(PersistentId id) const
  {
    const PersistentId *at = mirrored.lookup_ptr(id);
    return at ? *at : id;
  }
  void add_halves();
  bool add_columns(Collection &faces, string &why) const;
  void run();
};

} // namespace

/* ---- The plane ---- */

/* The plane has to be beside the shape and touch it. */
bool Mirror::find_side()
{
  const char *name = axis == 0 ? "x" : axis == 1 ? "y" : "z";
  const Loops &loops = *s.loops();
  int below = -1, above = -1; /* faces */
  int32_t low = 0, high = 0, nearest = INT32_MAX;
  for (int face = 0; face < loops.faces(); face++) {
    for (int loop = loops.first_loop(face); loop < loops.first_loop(face + 1); loop++) {
      for (int i = 0; i < loops.size(loop); i++) {
        const int32_t at = across(loops.points(loop)[i]);
        nearest = std::min(nearest, std::abs(at));
        if (at < low) {
          low = at;
          below = face;
        }
        if (at > high) {
          high = at;
          above = face;
        }
      }
    }
  }
  string message;
  if (loops.faces() == 0) {
    fail("the shape has no faces");
    return false;
  }
  if (below >= 0 && above >= 0) {
    append(message, "the shape is on both sides of the plane ");
    append(message, plane);
    for (const bool is_low : {true, false}) {
      append(message, is_low ? ": " : ", and ");
      append_face(message, s, is_low ? below : above);
      append(message, " reaches to ");
      append(message, name);
      append(message, " = ");
      append_float(message, (is_low ? low : high) * kStep);
    }
    fail(message);
    return false;
  }
  if (nearest > 0) {
    append(message, "the shape doesn't touch the plane ");
    append(message, plane);
    append(message, ": its nearest point is at ");
    append(message, name);
    append(message, " = ");
    append_float(message, (below >= 0 ? -nearest : nearest) * kStep);
    fail(message);
    return false;
  }
  if (below < 0 && above < 0) {
    append(message, "all faces of the shape lie in the plane ");
    append(message, plane);
    fail(message);
    return false;
  }
  towards = above >= 0 ? 1 : -1;
  return true;
}

bool Mirror::in_plane(int face) const
{
  const int outer = s.loops()->first_loop(face);
  for (int i = 0; i < s.loops()->size(outer); i++) {
    if (across(s.loops()->points(outer)[i]) != 0) {
      return false;
    }
  }
  return true;
}

/* Of a face in the plane: 1 if its front looks along the axis, and -1 if it looks the other way. The area is exact, and
 * sums on the way there may wrap around. */
int Mirror::faces_towards(int face) const
{
  const auto at = [&](int point) {
    const StepPoint &p = (*s.places())[point];
    return axis == 0   ? std::pair<int64_t, int64_t>(p.y, p.z)
           : axis == 1 ? std::pair<int64_t, int64_t>(p.z, p.x)
                       : std::pair<int64_t, int64_t>(p.x, p.y);
  };
  const int outer = s.loops()->first_loop(face), count = s.loops()->size(outer);
  const int *points = s.loops()->points(outer);
  const auto origin = at(points[0]);
  uint64_t area = 0;
  for (int i = 1; i + 1 < count; i++) {
    const auto p = at(points[i]), q = at(points[i + 1]);
    area += uint64_t((p.first - origin.first) * (q.second - origin.second)) -
            uint64_t((p.second - origin.second) * (q.first - origin.first));
  }
  return int64_t(area) > 0 ? 1 : -1;
}

/* A bent face can have two corners in the plane and, between them, an edge of its triangles. Its image would touch it
 * there, inside both faces. */
bool Mirror::touches_inside(int face, const FaceLoops &loops) const
{
  int touching = 0;
  for (const Vector<int> &loop : loops) {
    for (const int point : loop) {
      touching += across(point) == 0 ? 1 : 0;
    }
  }
  Vector<FaceTriangle> triangles;
  if (touching < 2 || !face_triangles(from, loops, triangles)) {
    return false;
  }
  const auto is_edge = [&](int a, int b) {
    for (const Vector<int> &loop : loops) {
      for (int i = 0; i < int(loop.size()); i++) {
        const int p = loop[i], q = loop[i + 1 < int(loop.size()) ? i + 1 : 0];
        if ((p == a && q == b) || (p == b && q == a)) {
          return true;
        }
      }
    }
    return false;
  };
  for (const FaceTriangle &t : triangles) {
    for (int i = 0; i < 3; i++) {
      const int a = t[i], b = t[(i + 1) % 3];
      if (across(a) == 0 && across(b) == 0 && !is_edge(a, b)) {
        return true;
      }
    }
  }
  return false;
}

/* Which faces stay, and which spaces go through the plane. */
bool Mirror::sort_faces()
{
  for (int face = 0; face < s.faces().size(); face++) {
    if (!in_plane(face)) {
      if (touches_inside(face, from.loops(face))) {
        string message;
        append_face(message, s, face);
        append(message, " is bent, and the fold inside it lies in the plane ");
        append(message, plane);
        append(message, ", where its mirror image would touch it");
        fail(message);
        return false;
      }
      kept.append(face);
      continue;
    }
    const int inner = faces_towards(face) == towards ? 0 : 1;
    if (!(s.side(face, 1 - inner) == ident::kNoId)) {
      string message;
      append_face(message, s, face);
      append(message, " lies in the plane ");
      append(message, plane);
      append(message, " and has a space on the side where the shape has nothing");
      fail(message);
      return false;
    }
    if (!(s.side(face, inner) == ident::kNoId)) {
      joined.add(s.side(face, inner));
    }
  }
  return true;
}

/* ---- Both halves ---- */

static Hash128 key_of(std::string_view plane, Hash128 original)
{
  return ident::derive(ident::tag::ProcDraw, "mirror", plane, original);
}

void Mirror::add_halves()
{
  const auto space_values = [&](int i) {
    SpaceValues v;
    v.name = make_string(s.space_cells(SpaceColumn::Class)->text(i));
    v.storey = (*s.space_cells(SpaceColumn::Storey)->refs())[i];
    v.number = s.space_cells(SpaceColumn::Number)->whole(i);
    return v;
  };
  const IdArray &spaces = *s.spaces().ids(), &space_keys = *s.spaces().draw_keys();
  for (int i = 0; i < spaces.size(); i++) {
    maker.add_space(spaces[i], space_keys[i], space_values(i));
  }
  for (int i = 0; i < spaces.size(); i++) {
    if (!joined.contains(spaces[i])) {
      const PersistentId id = call.make_id("mirror", spaces[i]);
      mirrored.add(spaces[i], id);
      maker.add_space(id, key_of(plane, space_keys[i]), space_values(i));
    }
  }
  Vector<int> points, images; /* by point */
  for (int i = 0; i < s.places()->size(); i++) {
    points.append(maker.point((*s.point_ids())[i], (*s.places())[i]));
  }
  for (int i = 0; i < s.places()->size(); i++) {
    if (across(i) == 0) {
      images.append(points[i]);
      continue;
    }
    StepPoint p = (*s.places())[i];
    int32_t &moved = axis == 0 ? p.x : axis == 1 ? p.y : p.z;
    moved = -moved;
    images.append(maker.point(call.make_id("mirror", (*s.point_ids())[i]), p));
  }
  const IdArray &faces = *s.faces().ids(), &face_keys = *s.faces().draw_keys();
  const auto loops_with = [&](int face, const Vector<int> &numbers) {
    FaceLoops loops = from.loops(face);
    for (Vector<int> &loop : loops) {
      for (int &point : loop) {
        point = numbers[point];
      }
    }
    return loops;
  };
  for (const int face : kept) {
    maker.add_face(faces[face], face_keys[face], from.values(face), loops_with(face, points));
    mirrored.add(faces[face], call.make_id("mirror", faces[face]));
  }
  for (const int face : kept) {
    FaceValues values = from.values(face);
    for (PersistentId &side : values.side) {
      side = image_of(side);
    }
    /* a mirror image runs the other way round, so turning the loops keeps the front in front */
    FaceLoops loops = loops_with(face, images);
    for (Vector<int> &loop : loops) {
      std::reverse(loop.begin() + 1, loop.end());
    }
    maker.add_face(mirrored.lookup(faces[face]), key_of(plane, face_keys[face]), std::move(values), std::move(loops));
  }
}

/* The columns that a graph has added, and the one that tells the halves apart. A ref to a face or space of the shape
 * becomes one to its image in the new half. */
bool Mirror::add_columns(Collection &faces, string &why) const
{
  const int half = int(kept.size());
  const auto row_of = [&](int row) { return kept[row < half ? row : row - half]; };
  for (const Collection::Column &column : s.faces().columns()) {
    if (faces.find(view(column.name)) || view(column.name) == kHalfColumn) {
      continue;
    }
    CellsPtr cells;
    if (column.cells->type() == CellType::Ref) {
      CellsBuilder refs(CellType::Ref, 2 * half);
      for (int row = 0; row < 2 * half; row++) {
        const PersistentId id = (*column.cells->refs())[row_of(row)];
        refs.add_ref(row < half ? id : image_of(id));
      }
      cells = refs.finish(why);
    }
    else {
      const auto source = [&](int row) { return CellSource{column.cells.get(), row_of(row)}; };
      cells = gather_cells(column.cells->type(), 2 * half, source, why);
    }
    if (!cells) {
      return false;
    }
    faces.set(view(column.name), std::move(cells));
  }
  const Cells *old = s.faces().find(kHalfColumn);
  CellsBuilder halves(CellType::String, 2 * half);
  for (int row = 0; row < 2 * half; row++) {
    string text = old ? make_string(old->text(row_of(row))) : string();
    if (row >= half) {
      append(text, text.size() > 0 ? " " : "");
      append(text, plane);
    }
    halves.add_text(view(text));
  }
  CellsPtr cells = halves.finish(why);
  if (!cells) {
    return false;
  }
  faces.set(kHalfColumn, std::move(cells));
  return true;
}

void Mirror::run()
{
  const Cells *old = s.faces().find(kHalfColumn);
  if (old && old->type() != CellType::String) {
    string message = "the faces have the column \"half\" with values of the type ";
    append(message, cell_type_name(old->type()));
    append(message, ", but this op writes strings there");
    return fail(message);
  }
  if (!find_side() || !sort_faces()) {
    return;
  }
  add_halves();
  string why;
  const ObjectPtr made = maker.finish(why);
  if (!made) {
    return fail(why);
  }
  const Shape &both = static_cast<const Shape &>(*made);
  Collection faces = both.faces();
  if (!add_columns(faces, why)) {
    return fail(why);
  }
  call.give(0, make_object(Shape(both.point_ids(), both.places(), both.loops(), std::move(faces), both.spaces())));
}

void shape_mirror(OpCall &call)
{
  const Shape &s = call.object<Shape>(0);
  if (!check_row_count(call, 2 * (int64_t(s.places()->size()) + s.faces().size() + s.spaces().size()))) {
    return;
  }
  const int plane = int(call.param(0).i);
  constexpr const char *kPlanes[] = {"yz", "zx", "xy"};
  Mirror m{call, s, plane, kPlanes[plane], ShapeMaker(s)};
  m.run();
}

} // namespace ubertopo::shape
