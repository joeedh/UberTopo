#include "spike_ops.h"

#include "ubertopo/ops/extrude.h"
#include "ubertopo/ops/primitives.h"

#include <cmath>
#include <span>

namespace ubertopo::proc_spike {

using litestl::util::Map;
using proc::OpCall;
using topo::CoedgeRef;
using topo::FaceRef;
using topo::LoopRef;
using topo::VertRef;

namespace {

void give_body(OpCall &call, int output, const BodyArrays &a)
{
  Body body;
  string why;
  if (!build_body(a, body.k, why)) {
    call.fail(std::move(why));
    return;
  }
  call.give(output, proc::make_object(std::move(body)));
}

void give_face(OpCall &call, int output, PersistentId id)
{
  FaceName face;
  face.id = id;
  call.give(output, proc::make_object(std::move(face)));
}

/* A box around the z axis, standing on z = 0. */
void box(OpCall &call)
{
  const double size[3] = {call.number(0), call.number(1), call.number(2)};
  for (int c = 0; c < 3; c++) {
    if (!(size[c] > 0)) {
      return call.fail("a box needs sizes above 0", c);
    }
  }
  BodyArrays a;
  a.mesh = ops::box_arrays(size[0], size[1], size[2]);
  for (int i = 0; i < 8; i++) {
    a.mesh.positions[3 * i] = (i & 1 ? 0.5 : -0.5) * size[0];
    a.mesh.positions[3 * i + 1] = (i >> 1 & 1 ? 0.5 : -0.5) * size[1];
    a.vert_ids.append(call.make_id("corner", i));
  }
  for (int i = 0; i < 6; i++) {
    a.face_ids.append(call.make_id("face", i));
  }
  give_body(call, 0, a);
  give_face(call, 1, a.face_ids[1]); /* box_arrays: bottom, top, sides */
}

FaceRef find_face(const topo::Complex<double> &k, PersistentId id)
{
  FaceRef found;
  k.faces.for_each_live([&](uint32_t i) {
    if (k.face_id(FaceRef(i)) == id) {
      found = FaceRef(i);
    }
  });
  return found;
}

/* The corners of a face, loop by loop; for each its vertex and the one after it. */
struct Corner {
  VertRef v, next;
};
Vector<Corner> corners_of(const topo::Complex<double> &k, FaceRef f)
{
  Vector<Corner> out;
  k.for_each_loop(f, [&](LoopRef l) {
    k.for_each_coedge(l, [&](CoedgeRef c) { out.append(Corner{k.start_vert(c), k.end_vert(c)}); });
  });
  return out;
}

/* ops::extrude() along the face's normal. It gives new elements ids of its own, which only it could
 * tell from ids that came from nowhere. So the body is built again with ids from make_id(): a
 * vertex is named by the face and the vertex it is a copy of, a side by the face and the ends of its
 * edge in the face's direction. */
void extrude(OpCall &call)
{
  const Body &in = call.object<Body>(0);
  const PersistentId face = call.object<FaceName>(1).id;
  const FaceRef f = find_face(in.k, face);
  if (!f) {
    return call.fail("the body has no face of that id", 1);
  }
  const Vector<Corner> corners = corners_of(in.k, f);
  double n[3] = {0, 0, 0}; /* Newell's normal; holes run the other way and count as such */
  for (const Corner &c : corners) {
    const double3 a = in.k.pos(c.v), b = in.k.pos(c.next);
    n[0] += (a[1] - b[1]) * (a[2] + b[2]);
    n[1] += (a[2] - b[2]) * (a[0] + b[0]);
    n[2] += (a[0] - b[0]) * (a[1] + b[1]);
  }
  const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  if (!(length > 0)) {
    return call.fail("the face has no normal", 1);
  }
  const double distance = call.number(2);
  const double3 offset(n[0] / length * distance, n[1] / length * distance, n[2] / length * distance);

  topo::Complex<double> k = in.k;
  ops::ExtrudeResult made;
  topo::EditCode code;
  {
    topo::Editor<double> ed(k);
    code = ops::extrude<double>(ed, std::span<const FaceRef>(&f, 1), offset,
                                ops::extrude_root({}, std::span<const PersistentId>(&face, 1)), made);
  }
  if (code != topo::EditCode::Ok) {
    string message = string("the face can't be extruded: ") + topo::edit_code_name(code);
    if (made.issue.detail) {
      message = message + ", " + made.issue.detail;
    }
    return call.fail(std::move(message));
  }

  proc::IdMap names;
  for (size_t i = 0; i < made.vert_ids.size(); i++) {
    names.set(made.vert_ids[i], call.make_id("vertex", face, made.vert_sources[i]));
  }
  Map<PersistentId, PersistentId> sides; /* by the edge that each stands on */
  for (size_t i = 0; i < made.side_ids.size(); i++) {
    sides.insert(made.side_edges[i], made.side_ids[i]);
  }
  for (const Corner &c : corners) {
    const PersistentId a = in.k.vert_id(c.v), b = in.k.vert_id(c.next);
    if (const PersistentId *side = sides.lookup_ptr(ident::edge_id(a, b))) {
      names.set(*side, call.make_id("side", face, a, b));
    }
  }
  Body body;
  string why;
  if (!rename_body(k, names, body.k, why)) {
    return call.fail(std::move(why), 0);
  }
  call.give(0, proc::make_object(std::move(body)));
  call.give(1, call.input(1).shared_object());
}

/* Adds @p b's elements to @p a. */
void append_arrays(BodyArrays &a, const BodyArrays &b)
{
  const uint32_t first = uint32_t(a.vert_ids.size());
  a.vert_ids.concat(b.vert_ids);
  a.face_ids.concat(b.face_ids);
  a.mesh.positions.concat(b.mesh.positions);
  a.mesh.loop_sizes.concat(b.mesh.loop_sizes);
  a.mesh.face_loops.concat(b.mesh.face_loops);
  for (const uint32_t &v : b.mesh.loops) {
    a.mesh.loops.append(first + v);
  }
}

void place(OpCall &call)
{
  BodyArrays one;
  string why;
  if (!read_body(call.object<Body>(0).k, one, why)) {
    return call.fail(std::move(why), 0);
  }
  const Vector<PathPoint> &points = call.object<Points>(1).items;
  const int64_t ids = int64_t(one.vert_ids.size() + one.face_ids.size()) * int64_t(points.size());
  if (ids == 0 || ids > call.max_ids()) {
    return call.fail(ids == 0 ? "there are no points to place the body at" : "too many copies of the body", 1);
  }
  BodyArrays all;
  for (const PathPoint &at : points) {
    BodyArrays copy = one;
    for (PersistentId &id : copy.vert_ids) {
      id = call.make_id(at.id, id);
    }
    for (PersistentId &id : copy.face_ids) {
      id = call.make_id(at.id, id);
    }
    for (size_t i = 0; i < copy.mesh.positions.size(); i++) {
      copy.mesh.positions[i] += at.pos[int(i % 3)];
    }
    append_arrays(all, copy);
  }
  give_body(call, 0, all);
}

void merge(OpCall &call)
{
  BodyArrays all, b;
  string why;
  if (!read_body(call.object<Body>(0).k, all, why)) {
    return call.fail(std::move(why), 0);
  }
  if (!read_body(call.object<Body>(1).k, b, why)) {
    return call.fail(std::move(why), 1);
  }
  Map<PersistentId, bool> known;
  for (const Vector<PersistentId> *ids : {&all.vert_ids, &all.face_ids}) {
    for (const PersistentId &id : *ids) {
      known.insert(id, true);
    }
  }
  for (const Vector<PersistentId> *ids : {&b.vert_ids, &b.face_ids}) {
    for (const PersistentId &id : *ids) {
      if (known.contains(id)) {
        why = "both bodies have the element ";
        proc::append_hash(why, id);
        return call.fail(std::move(why), 1);
      }
    }
  }
  append_arrays(all, b);
  give_body(call, 0, all);
}

} // namespace

bool add_body_ops(proc::OpTable &table, const SpikeTypes &t, string &why)
{
  using proc::kFloat;
  return add_op(table, "body.box", {{"size_x", kFloat}, {"size_y", kFloat}, {"size_z", kFloat}},
                {{"body", t.body}, {"top", t.face}}, box, why) &&
         add_op(table, "body.extrude", {{"body", t.body}, {"face", t.face}, {"distance", kFloat}},
                {{"body", t.body}, {"top", t.face}}, extrude, why) &&
         add_op(table, "body.place", {{"body", t.body}, {"points", t.points}}, {{"body", t.body}}, place, why) &&
         add_op(table, "body.merge", {{"a", t.body}, {"b", t.body}}, {{"body", t.body}}, merge, why);
}

} // namespace ubertopo::proc_spike
