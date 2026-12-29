/* body.finish: a shape becomes a body, or an error that names its faces
 * (docs/plans/2026-12-24-simple-building/ops.md). */

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/faces/shape_ops.h"
#include "ubertopo/topo/validate.h"

#include "litestl/util/map.h"
#include "litestl/util/set.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;

/* ---- The parts ---- */

/* The sorted names of a column, each once, and the number of each row's. */
static void number_names(const Cells &names, Vector<string, 1> &list, Vector<uint32_t> &numbers)
{
  Vector<std::string_view> sorted;
  for (int i = 0; i < names.size(); i++) {
    if (i == 0 || names.text(i) != names.text(i - 1)) {
      sorted.append(names.text(i));
    }
  }
  std::sort(sorted.begin(), sorted.end());
  const auto end = std::unique(sorted.begin(), sorted.end());
  for (auto it = sorted.begin(); it != end; ++it) {
    list.append(make_string(*it));
  }
  for (int i = 0; i < names.size(); i++) {
    numbers.append(uint32_t(std::lower_bound(sorted.begin(), end, names.text(i)) - sorted.begin()));
  }
}

static BodyParts parts_of(const Shape &s, topo::Occupancy inside)
{
  BodyParts out;
  for (int i = 0; i < s.places()->size(); i++) {
    const StepPoint &p = (*s.places())[i];
    const geom::Lattice x(int64_t(p.x)), y(int64_t(p.y)), z(int64_t(p.z));
    out.vertices.append(BodyParts::Vertex{(*s.point_ids())[i], geom::Point<geom::Lattice>(x, y, z)});
  }
  Vector<uint32_t> names, materials;
  number_names(*s.face_cells(FaceColumn::Class), out.classes, names);
  number_names(*s.face_cells(FaceColumn::Material), out.materials, materials);
  const Loops &loops = *s.loops();
  for (int i = 0; i < loops.faces(); i++) {
    BodyParts::Face face;
    face.id = (*s.faces().ids())[i];
    face.side[0] = s.side(i, 0);
    face.side[1] = s.side(i, 1);
    face.loops = uint32_t(loops.loops_of(i));
    face.name = names[i];
    face.material = materials[i];
    face.thickness = s.thickness(i);
    face.draw_key = (*s.faces().draw_keys())[i];
    out.faces.append(face);
    for (int loop = loops.first_loop(i); loop < loops.first_loop(i + 1); loop++) {
      out.loop_sizes.append(uint32_t(loops.size(loop)));
      for (int c = 0; c < loops.size(loop); c++) {
        out.corners.append(uint32_t(loops.points(loop)[c]));
      }
    }
  }
  if (inside != topo::Occupancy::Unknown) {
    for (const PersistentId &space : s.spaces().ids()->all()) {
      out.inside.append({space, inside});
    }
  }
  return out;
}

/* ---- The messages ---- */

static void append_space_named(string &out, const Shape &s, PersistentId id)
{
  for (int i = 0; i < s.spaces().size(); i++) {
    if ((*s.spaces().ids())[i] == id) {
      return append_space(out, s, i);
    }
  }
}

static void append_side(string &out, const BodyFault &fault, const Shape &s, int i)
{
  append(out, fault.sides[i] == 0 ? "in front of " : "behind ");
  append_face(out, s, int(fault.faces[i]));
}

/* The names of the faces, with @p between them. */
static void append_faces(string &out, const BodyFault &fault, const Shape &s, std::string_view between)
{
  constexpr int kMost = 4;
  const int count = int(fault.faces.size());
  for (int i = 0; i < count && i < kMost; i++) {
    append(out, i > 0 ? between : std::string_view());
    append_face(out, s, int(fault.faces[i]));
  }
  if (count > kMost) {
    append(out, " and others");
  }
}

static void append_fault(string &out, const BodyFault &fault, const Shape &s)
{
  switch (fault.kind) {
  case BodyFault::Kind::None:
    break;
  case BodyFault::Kind::Face:
    append_faces(out, fault, s, "");
    append(out, " ");
    append(out, view(fault.text));
    if (fault.others > 0) {
      append(out, "; other faces with a fault: ");
      append_int(out, fault.others);
    }
    break;
  case BodyFault::Kind::Overlap:
    append(out, "of these faces, which meet at an edge, some lie on each other: ");
    append_faces(out, fault, s, ", ");
    break;
  case BodyFault::Kind::Touching:
    if (fault.faces.size() > 0) {
      append_faces(out, fault, s, " touches or crosses ");
      append(out, " where they share no edge");
    }
    else {
      append(out, "the rooms can't be found, as some faces touch or cross where they share no edge (");
      append(out, view(fault.text));
      append(out, ")");
    }
    break;
  case BodyFault::Kind::Open:
    append_space_named(out, s, fault.spaces[0]);
    append(out, " isn't closed: it should be ");
    append_side(out, fault, s, 0);
    append(out, ", but there is the outside");
    break;
  case BodyFault::Kind::NoSpace:
    append_side(out, fault, s, 0);
    append(out, " should be the outside, but there is ");
    if (fault.spaces[0] == ident::kNoId) {
      append(out, "a closed room, which needs a space");
    }
    else {
      append_space_named(out, s, fault.spaces[0]);
    }
    break;
  case BodyFault::Kind::OneRoom:
    append_space_named(out, s, fault.spaces[0]);
    append(out, " and ");
    append_space_named(out, s, fault.spaces[1]);
    append(out, " are one room, with nothing between them: the one is ");
    append_side(out, fault, s, 0);
    append(out, ", and the other ");
    append_side(out, fault, s, 1);
    break;
  case BodyFault::Kind::TwoRooms:
    append_space_named(out, s, fault.spaces[0]);
    append(out, " is two rooms: one is ");
    append_side(out, fault, s, 0);
    append(out, ", and the other ");
    append_side(out, fault, s, 1);
    break;
  case BodyFault::Kind::Other:
    append(out, view(fault.text));
    break;
  }
}

/* ---- The checks that build_body() doesn't make ---- */

/* The number of a space that no face has on a side, or -1. */
static int unused_space(const Shape &s)
{
  litestl::util::Set<PersistentId> used;
  for (int face = 0; face < s.faces().size(); face++) {
    used.add(s.side(face, 0));
    used.add(s.side(face, 1));
  }
  for (int i = 0; i < s.spaces().size(); i++) {
    if (!used.contains((*s.spaces().ids())[i])) {
      return i;
    }
  }
  return -1;
}

/* The faces must not cross, and everything else that topo/validate.h knows. False, with the first fault. */
static bool check_all(const Body &body, const Shape &s, string &message)
{
  const topo::ValidationReport report = topo::validate(body.k, topo::ValidateLevel::Global, topo::CrossingRule::Never);
  if (report.ok()) {
    return true;
  }
  litestl::util::Map<PersistentId, int> row_of;
  for (int i = 0; i < s.faces().size(); i++) {
    row_of.add((*s.faces().ids())[i], i);
  }
  const auto name = [&](uint32_t face) {
    append_face(message, s, row_of.lookup(body.k.face_id(topo::FaceRef(face))));
  };
  const topo::ValidationIssue &issue = report.issues[0];
  if (issue.kind == ident::ElemKind::Face) {
    name(issue.index);
    if (issue.other_face != ident::NONE) {
      append(message, " and ");
      name(issue.other_face);
    }
    append(message, ": ");
  }
  const std::string_view text = topo::validate_code_text(issue.code);
  append(message, text.size() > 0 ? text : std::string_view(topo::validate_code_name(issue.code)));
  if (report.total > 1) {
    append(message, " (");
    append_int(message, int64_t(report.total) - 1);
    append(message, " more faults)");
  }
  return false;
}

void body_finish(OpCall &call)
{
  constexpr int kShape = 0, kInside = 1;
  constexpr int kFull = 1; /* the item of the parameter `check` */
  constexpr topo::Occupancy kItems[] = {topo::Occupancy::Empty, topo::Occupancy::Solid, topo::Occupancy::Unknown};
  const Shape &s = call.object<Shape>(kShape);
  string message = op_says(call);
  const int unused = unused_space(s);
  if (unused >= 0) {
    append(message, "no face borders on ");
    append_space(message, s, unused);
    return call.fail(std::move(message), kShape);
  }
  Body body;
  uint32_t bent = 0;
  BodyFault fault;
  if (!build_body(parts_of(s, kItems[call.input(kInside).value().i]), body, bent, fault)) {
    append_fault(message, fault, s);
    return call.fail(std::move(message), kShape);
  }
  if (call.param(0).i == kFull && !check_all(body, s, message)) {
    return call.fail(std::move(message), kShape);
  }
  Value count;
  count.type = kInt;
  count.i = bent;
  call.give(0, make_object(std::move(body)));
  call.give(1, std::move(count));
}

} // namespace ubertopo::shape
