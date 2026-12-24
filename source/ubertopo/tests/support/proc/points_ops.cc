#include "spike_ops.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::proc_spike {

using proc::OpCall;

namespace {

void give_points(OpCall &call, Points points)
{
  call.give(0, proc::make_object(std::move(points)));
}

/* The one op through which ids of the document come in (DEC-025). */
void document_curve(OpCall &call)
{
  Points out;
  for (const proc::SnapshotRow &row : call.param(0).rows) {
    out.items.append(PathPoint{row.id, double3(row.v[0], row.v[1], row.v[2])});
  }
  give_points(call, std::move(out));
}

/* A point at each vertex of the path, and between two of them as many as make steps of the spacing
 * or a little more, all equal. A point is named by the vertex before it and its number from there,
 * so it keeps its id when the path moves. */
void stations(OpCall &call)
{
  const Vector<PathPoint> &path = call.object<Points>(0).items;
  const double spacing = call.number(1);
  if (path.size() < 2) {
    return call.fail("a path needs two vertices", 0);
  }
  if (!(spacing > 0)) {
    return call.fail("the spacing has to be above 0", 1);
  }
  Points out;
  for (size_t i = 0; i + 1 < path.size(); i++) {
    const double3 a = path[i].pos, b = path[i + 1].pos;
    const double d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!(length > 0)) {
      return call.fail("two vertices of the path are at one place", 0);
    }
    const double steps = std::max(1.0, std::floor(length / spacing));
    if (!(steps + double(out.items.size()) < double(call.max_ids()))) {
      return call.fail("the path has too many stations", 1);
    }
    for (int s = 0; s < int(steps); s++) {
      const double t = double(s) / steps;
      out.items.append(PathPoint{call.make_id(path[i].id, s), double3(a[0] + d[0] * t, a[1] + d[1] * t, a[2] + d[2] * t)});
    }
  }
  const PathPoint &last = path[path.size() - 1];
  out.items.append(PathPoint{call.make_id(last.id, 0), last.pos});
  give_points(call, std::move(out));
}

/* A row at a distance to the left, as seen from above; the height stays. At a corner the point is on
 * both parallel lines. */
void offset(OpCall &call)
{
  const Vector<PathPoint> &in = call.object<Points>(0).items;
  const double distance = call.number(1);
  if (in.size() < 2) {
    return call.fail("a row needs two points to have a direction", 0);
  }
  Vector<double3> normals;
  for (size_t i = 0; i + 1 < in.size(); i++) {
    const double x = in[i + 1].pos[0] - in[i].pos[0], y = in[i + 1].pos[1] - in[i].pos[1];
    const double length = std::sqrt(x * x + y * y);
    if (!(length > 0)) {
      return call.fail("two points in a row are above each other", 0);
    }
    normals.append(double3(-y / length, x / length, 0));
  }
  Points out;
  for (size_t i = 0; i < in.size(); i++) {
    const double3 n = normals[i > 0 ? i - 1 : 0], m = normals[i + 1 < in.size() ? i : i - 1];
    const double k = 1 + n[0] * m[0] + n[1] * m[1];
    if (k < 0.125) {
      return call.fail("the row turns back too sharply", 0);
    }
    const double3 &p = in[i].pos;
    out.items.append(PathPoint{call.make_id(in[i].id), double3(p[0] + distance * ((n[0] + m[0]) / k),
                                                               p[1] + distance * ((n[1] + m[1]) / k), p[2])});
  }
  give_points(call, std::move(out));
}

/* Each point goes half way from where `last` has it. A point that wasn't there starts at its target. */
void follow(OpCall &call)
{
  litestl::util::Map<PersistentId, double3> last;
  for (const PathPoint &p : call.object<Points>(0).items) {
    last.insert(p.id, p.pos);
  }
  Points out = call.object<Points>(1);
  for (PathPoint &p : out.items) {
    if (const double3 *from = last.lookup_ptr(p.id)) {
      for (int c = 0; c < 3; c++) {
        p.pos[c] = ((*from)[c] + p.pos[c]) * 0.5;
      }
    }
  }
  give_points(call, std::move(out));
}

} // namespace

bool add_points_ops(proc::OpTable &table, const SpikeTypes &t, string &why)
{
  using proc::kFloat;
  proc::OpDef curve;
  curve.name = "doc.curve";
  curve.params.append(proc::ParamDef{"block", t.curve, false, proc::Value()});
  curve.outputs.append(proc::OutputDef{"path", t.points});
  curve.fn = document_curve;
  curve.tier = proc::OpTier::Exact;
  return table.add_op(std::move(curve), why) >= 0 &&
         add_op(table, "curve.stations", {{"path", t.points}, {"spacing", kFloat}}, {{"points", t.points}}, stations,
                why) &&
         add_op(table, "points.offset", {{"points", t.points}, {"distance", kFloat}}, {{"points", t.points}}, offset,
                why) &&
         add_op(table, "points.follow", {{"last", t.points}, {"target", t.points}}, {{"points", t.points}}, follow, why);
}

} // namespace ubertopo::proc_spike
