/* The type `curve`: its points as a collection, the checks, and the TypeFns. */

#include "ubertopo/shape/path.h"

#include "ubertopo/proc/bytes.h"
#include "ubertopo/shape/corner_checks.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/set.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

Hash128 waypoint_draw_key(std::string_view key)
{
  return ident::derive(ident::tag::ProcDraw, "waypoint", key);
}

/* ---- The value ---- */

static Collection point_table(const Vector<Waypoint> &points, bool closed)
{
  const int size = int(points.size());
  Rows rows(size);
  CellsBuilder key(CellType::String, size), run(CellType::Int, size);
  CellsBuilder x(CellType::Float, size), y(CellType::Float, size), z(CellType::Float, size);
  for (int i = 0; i < size; i++) {
    const Waypoint &p = points[i];
    rows.add(p.id, waypoint_draw_key(view(p.key)));
    key.add_text(view(p.key));
    run.add_int(int64_t(closed || i + 1 < size ? RunKind::Straight : RunKind::None));
    x.add_float(p.x);
    y.add_float(p.y);
    z.add_float(p.z);
  }
  string why;
  Collection out(std::move(rows));
  out.set("key", key.finish(why));
  out.set("run", run.finish(why));
  out.set("x", x.finish(why));
  out.set("y", y.finish(why));
  out.set("z", z.finish(why));
  return out;
}

Path::Path(const Vector<Waypoint> &points, bool closed)
    : points_(point_table(points, closed)), key_(points_.find("key")), run_(points_.find("run")), x_(points_.find("x")),
      y_(points_.find("y")), z_(points_.find("z"))
{
}

int64_t Path::bytes() const
{
  /* the collection says what its own block would take, but it is part of this one */
  return points_.bytes() + int64_t(sizeof(Path) - sizeof(Collection));
}

/* ---- The checks ---- */

static bool check_points(const Vector<Waypoint> &points, bool closed, string &why)
{
  const int size = int(points.size());
  if (size < (closed ? 3 : 2)) {
    why = closed ? "a closed path needs at least three points" : "a path needs at least two points";
    return false;
  }
  litestl::util::Set<Hash128> keys;
  for (const Waypoint &p : points) {
    if (p.key.size() == 0) {
      why = "a point has an empty key";
      return false;
    }
    if (!keys.add(waypoint_draw_key(view(p.key)))) {
      why = "two points have the key ";
      append_excerpt(why, view(p.key));
      return false;
    }
    const double v[3] = {p.x, p.y, p.z};
    if (!std::all_of(v, v + 3, [](double c) { return std::fabs(c) <= kMaxCoordinate; })) {
      why = "the point ";
      append_excerpt(why, view(p.key));
      append(why, " is more than 67108864 m from the origin");
      return false;
    }
  }
  for (int i = 0; i < (closed ? size : size - 1); i++) {
    const Waypoint &a = points[i], &b = points[i + 1 < size ? i + 1 : 0];
    const double x = b.x - a.x, y = b.y - a.y, length = std::sqrt(x * x + y * y);
    /* 5.01 - 5.0 is a little less than 0.01, and is meant to be 1 cm */
    if (length < kLeastLength - kNearly) {
      why = "the run from ";
      append_excerpt(why, view(a.key));
      append(why, " to ");
      append_excerpt(why, view(b.key));
      append(why, " is ");
      append_float(why, length);
      append(why, " m long in plan, which is less than 1 cm");
      return false;
    }
  }
  return true;
}

ObjectPtr make_path(Vector<Waypoint> points, bool closed, string &why)
{
  for (Waypoint &p : points) {
    /* no -0 */
    p.x += 0.0;
    p.y += 0.0;
    p.z += 0.0;
  }
  return check_points(points, closed, why) ? make_object(Path(points, closed)) : ObjectPtr();
}

/* ---- The functions ---- */

static const Path &as_path(const Object &v)
{
  return static_cast<const Path &>(v);
}

/* The points of a table that has the form of point_table(). */
static bool read_points(const Collection &table, Vector<Waypoint> &out, bool &closed, string &why)
{
  const Cells *key = table.find("key"), *run = table.find("run");
  const Cells *at[3] = {table.find("x"), table.find("y"), table.find("z")};
  if (table.columns().size() != 5 || !key || key->type() != CellType::String || !run || run->type() != CellType::Int ||
      !std::all_of(at, at + 3, [](const Cells *c) { return c && c->type() == CellType::Float; }))
  {
    why = "a path has other columns than key, run, x, y and z";
    return false;
  }
  const int size = table.size();
  for (int i = 0; i < size; i++) {
    Waypoint p{make_string(key->text(i)), (*table.ids())[i], at[0]->number(i), at[1]->number(i), at[2]->number(i)};
    const int64_t kind = run->whole(i);
    if (kind != int64_t(RunKind::Straight) && kind != int64_t(RunKind::None)) {
      why = "the run from ";
      append_excerpt(why, view(p.key));
      append(why, " is of the kind ");
      append_int(why, kind);
      append(why, ", which this version doesn't know");
      return false;
    }
    if (kind == int64_t(RunKind::None) && i + 1 < size) {
      why = "a path has no run after the point ";
      append_excerpt(why, view(p.key));
      append(why, ", which isn't its last one");
      return false;
    }
    if (!((*table.draw_keys())[i] == waypoint_draw_key(view(p.key)))) {
      why = "the draw key of a point doesn't follow from its key";
      return false;
    }
    const double v[3] = {p.x, p.y, p.z};
    if (std::any_of(v, v + 3, [](double c) { return c == 0 && std::signbit(c); })) {
      why = "a coordinate isn't in its one form";
      return false;
    }
    closed = kind != int64_t(RunKind::None);
    out.append(std::move(p));
  }
  return true;
}

static ObjectPtr read_path(const ReadContext &from, std::string_view bytes, string &why)
{
  const ObjectPtr table = coll_fns().read(from, bytes, why);
  Vector<Waypoint> points;
  bool closed = false;
  if (!table || !read_points(static_cast<const Collection &>(*table), points, closed, why)) {
    return ObjectPtr();
  }
  return make_path(std::move(points), closed, why);
}

static ObjectPtr rename_path(const Object &v, const IdMap &map, string &)
{
  const Path &p = as_path(v);
  Vector<Waypoint> points;
  for (int i = 0; i < p.size(); i++) {
    points.append(Waypoint{make_string(p.key(i)), map(p.id(i)), p.x(i), p.y(i), p.z(i)});
  }
  return make_object(Path(points, p.closed()));
}

/* Everything in a path is in its table of points. */
TypeFns path_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) { coll_fns().hash(as_path(v).points(), h); };
  f.ids = [](const Object &v, IdList &out) { coll_fns().ids(as_path(v).points(), out); };
  f.rename = rename_path;
  f.write = [](const Object &v, string &out) { coll_fns().write(as_path(v).points(), out); };
  f.read = read_path;
  f.bytes = [](const Object &v) { return as_path(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) { coll_fns().parts(as_path(v).points(), out); };
  return f;
}

} // namespace ubertopo::shape
