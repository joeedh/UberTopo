/* The type `curve`: its points as a collection, the checks, and the TypeFns. */

#include "ubertopo/shape/path.h"

#include "ubertopo/proc/bytes.h"
#include "ubertopo/shape/corner_checks.h"
#include "ubertopo/shape/measured.h"
#include "ubertopo/shape/units.h"

#include "litestl/io/bytes.h"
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
  CellsBuilder radius(CellType::Float, size), transition(CellType::Float, size), turn(CellType::Float, size);
  bool bends = false;
  for (int i = 0; i < size; i++) {
    const Waypoint &p = points[i];
    rows.add(p.id, waypoint_draw_key(view(p.key)));
    key.add_text(view(p.key));
    run.add_int(int64_t(p.bend ? RunKind::Bend : closed || i + 1 < size ? RunKind::Straight : RunKind::None));
    bends = bends || p.bend;
    radius.add_float(p.bend.radius);
    transition.add_float(p.bend.transition);
    turn.add_float(p.bend.turn);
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
  if (bends) {
    out.set("radius", radius.finish(why));
    out.set("transition", transition.finish(why));
    out.set("turn", turn.finish(why));
  }
  return out;
}

Path::Path(const Vector<Waypoint> &points, bool closed, HeightLine heights)
    : points_(point_table(points, closed)), key_(points_.find("key")), run_(points_.find("run")), x_(points_.find("x")),
      y_(points_.find("y")), z_(points_.find("z")), radius_(points_.find("radius")),
      transition_(points_.find("transition")), turn_(points_.find("turn")), heights_(std::move(heights))
{
}

int64_t Path::bytes() const
{
  /* the collection says what its own block would take, but it is part of this one */
  return points_.bytes() + int64_t(sizeof(Path) - sizeof(Collection));
}

Vector<Waypoint> waypoints_of(const Path &path)
{
  Vector<Waypoint> out;
  for (int i = 0; i < path.size(); i++) {
    out.append(Waypoint{make_string(path.key(i)), path.id(i), path.x(i), path.y(i), path.z(i), path.bend(i)});
  }
  return out;
}

/* ---- The checks ---- */

/* How far a bend may end from where it leads. A straight part of less than a step may be missing at both of its ends. */
constexpr double kBendSlack = 3 * kStep;

/* `the run from "a" to "b" `, or the same with another word. */
static void append_run(string &out, const char *what, const Waypoint &a, const Waypoint &b)
{
  append(out, what);
  append(out, " from ");
  append_excerpt(out, view(a.key));
  append(out, " to ");
  append_excerpt(out, view(b.key));
  append(out, " ");
}

/* A bend that starts in one point and ends in the next one, without its neighbours. */
static bool check_bend(const Waypoint &a, const Waypoint &b, string &why)
{
  const Bend &bend = a.bend;
  const auto refuse = [&](const char *what) {
    append_run(why, "the bend", a, b);
    append(why, what);
    return false;
  };
  if (!(bend.radius >= kLeastRadius && bend.radius < INFINITY)) {
    return refuse("has a radius below 10 m");
  }
  if (!(std::fabs(bend.turn) <= kMostTurn)) {
    return refuse("turns by more than 150 degrees");
  }
  if (!(bend.transition >= 0 && bend.transition <= std::fabs(bend.turn) * bend.radius)) {
    return refuse("has a transition that is longer than its turn allows");
  }
  if (bend.transition > 0 && bend.transition < kStep) {
    return refuse("has a transition that is less than a step of 2^-13 m long");
  }
  if (!(bend.length() >= kStep - kNearly)) {
    return refuse("is less than a step of 2^-13 m long");
  }
  const std::string_view out = view(b.key);
  if (out.size() <= kBendOut.size() || out.substr(out.size() - kBendOut.size()) != kBendOut) {
    return refuse("has no key, as that of its end isn't one with /out behind it");
  }
  const double x = b.x - a.x, y = b.y - a.y;
  if (!(bend.length() <= kMostDetour * std::sqrt(x * x + y * y) + kBendSlack) ||
      !(BendCurve(bend, a.x, a.y, b.x, b.y).gap() <= kBendSlack))
  {
    return refuse("doesn't end where its radius, its transition and its turn lead");
  }
  return true;
}

/* Where a bend begins or ends, the line has to go on in the same direction. */
static bool check_joins(const Vector<Waypoint> &points, string &why)
{
  struct Run {
    double length = 0;
    Direction start, end;
  } last;
  for (int i = 0; i + 1 < int(points.size()); i++) {
    const Waypoint &a = points[i], &b = points[i + 1];
    Run run;
    if (a.bend) {
      const BendCurve curve(a.bend, a.x, a.y, b.x, b.y);
      run = {a.bend.length(), curve.start(), curve.end()};
    }
    else {
      const double x = b.x - a.x, y = b.y - a.y, length = std::sqrt(x * x + y * y);
      run = {length, {x / length, y / length}, {x / length, y / length}};
    }
    if (i > 0 && (a.bend || points[i - 1].bend)) {
      /* how far the shorter run would leave the line that the other one leads on in */
      const double off = last.end.x * run.start.y - last.end.y * run.start.x;
      const double along = last.end.x * run.start.x + last.end.y * run.start.y;
      if (!(along > 0 && std::fabs(off) * std::min(last.length, run.length) <= kBendSlack)) {
        why = "the line has a corner at the point ";
        append_excerpt(why, view(a.key));
        append(why, ", where a bend begins or ends");
        return false;
      }
    }
    last = run;
  }
  return true;
}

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
  const bool bends = std::any_of(points.begin(), points.end(), [](const Waypoint &p) { return bool(p.bend); });
  if (bends && (closed || points[size - 1].bend)) {
    why = "a closed path can't have bends";
    return false;
  }
  for (int i = 0; i < (closed ? size : size - 1); i++) {
    const Waypoint &a = points[i], &b = points[i + 1 < size ? i + 1 : 0];
    if (a.bend) {
      if (!check_bend(a, b, why)) {
        return false;
      }
      continue;
    }
    const bool beside = b.bend || (i > 0 && points[i - 1].bend);
    const double x = b.x - a.x, y = b.y - a.y, length = std::sqrt(x * x + y * y);
    /* 5.01 - 5.0 is a little less than 0.01, and is meant to be 1 cm */
    if (length < (beside ? kStep : kLeastLength) - kNearly) {
      append_run(why, "the run", a, b);
      append(why, "is ");
      append_float(why, length);
      append(why, beside ? " m long in plan, which is less than a step of 2^-13 m" :
                           " m long in plan, which is less than 1 cm");
      return false;
    }
  }
  return !bends || check_joins(points, why);
}

ObjectPtr make_path(Vector<Waypoint> points, bool closed, string &why, HeightLine heights)
{
  for (Waypoint &p : points) {
    /* no -0 */
    p.x += 0.0;
    p.y += 0.0;
    p.z += 0.0;
    p.bend.turn += 0.0;
    p.bend.transition += 0.0;
  }
  if (!check_points(points, closed, why)) {
    return ObjectPtr();
  }
  if (heights.empty()) {
    return make_object(Path(points, closed));
  }
  if (closed) {
    why = "a closed path can't have a profile";
    return ObjectPtr();
  }
  const Path flat(points, closed);
  const Measured along(flat);
  if (!check_heights(heights, along.length(), why)) {
    return ObjectPtr();
  }
  for (int i = 0; i < int(points.size()); i++) {
    points[i].z = heights.at(along.start(i));
  }
  return make_object(Path(points, closed, std::move(heights)));
}

/* ---- The functions ---- */

static const Path &as_path(const Object &v)
{
  return static_cast<const Path &>(v);
}

/* Whether a number is in the form that a path has it in. */
static bool is_minus_zero(double v)
{
  return v == 0 && std::signbit(v);
}

/* What a path with a profile has before the bytes of its points: a number of rows that no table can have. */
constexpr uint64_t kWithHeights = ~uint64_t(0);

/* The points of a table that has the form of point_table(). */
static bool read_points(const Collection &table, Vector<Waypoint> &out, bool &closed, string &why)
{
  const Cells *key = table.find("key"), *run = table.find("run");
  const Cells *at[3] = {table.find("x"), table.find("y"), table.find("z")};
  const Cells *form[3] = {table.find("radius"), table.find("transition"), table.find("turn")};
  const bool bends = table.columns().size() == 8;
  const auto numbers = [](const Cells *c) { return c && c->type() == CellType::Float; };
  if ((!bends && table.columns().size() != 5) || !key || key->type() != CellType::String || !run ||
      run->type() != CellType::Int || !std::all_of(at, at + 3, numbers) ||
      (bends && !std::all_of(form, form + 3, numbers)))
  {
    why = "a path has other columns than key, run, x, y and z, and with bends radius, transition and turn";
    return false;
  }
  const int size = table.size();
  bool bent = false;
  for (int i = 0; i < size; i++) {
    Waypoint p{make_string(key->text(i)), (*table.ids())[i], at[0]->number(i), at[1]->number(i), at[2]->number(i)};
    const int64_t kind = run->whole(i);
    if (bends) {
      p.bend = {form[0]->number(i), form[1]->number(i), form[2]->number(i)};
      bent = bent || p.bend;
    }
    if (p.bend.radius < 0 || bool(p.bend) != (kind == int64_t(RunKind::Bend)) ||
        (!p.bend && (p.bend.transition != 0 || p.bend.turn != 0)))
    {
      why = "the radius, the transition and the turn of the run from ";
      append_excerpt(why, view(p.key));
      append(why, " don't go with its kind, which is ");
      append_int(why, kind);
      return false;
    }
    if (kind < int64_t(RunKind::None) || kind > int64_t(RunKind::Bend)) {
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
    const double v[6] = {p.x, p.y, p.z, p.bend.radius, p.bend.transition, p.bend.turn};
    if (std::any_of(v, v + 6, is_minus_zero)) {
      why = "a coordinate isn't in its one form";
      return false;
    }
    closed = kind != int64_t(RunKind::None);
    out.append(std::move(p));
  }
  if (bent != bends) {
    why = "a path without bends has the columns for them";
    return false;
  }
  return true;
}

/* A profile, and before it the bytes of the points: @p bytes becomes those. */
static bool read_heights(std::string_view &bytes, HeightLine &out, string &why)
{
  litestl::io::ByteReader r(bytes.data(), bytes.size());
  r.u64();
  bytes = r.str();
  const uint64_t count = r.u64();
  if (r.failed() || r.remaining() / 24 != count || r.remaining() % 24 != 0 || count > uint64_t(kMaxRows)) {
    why = "the profile of a path has fewer or more bytes than its rows need";
    return false;
  }
  Vector<HeightRow> rows;
  for (uint64_t i = 0; i < count; i++) {
    double v[3];
    r.get(v, sizeof(v));
    if (std::any_of(v, v + 3, is_minus_zero)) {
      why = "a number of a profile isn't in its one form";
      return false;
    }
    rows.append({v[0], v[1], v[2]});
  }
  out = HeightLine(rows);
  if (out.size() == 0) {
    why = "the profile of a path has no rows, or a number that isn't finite";
    return false;
  }
  return true;
}

static ObjectPtr read_path(const ReadContext &from, std::string_view bytes, string &why)
{
  HeightLine heights;
  uint64_t first = 0;
  if (bytes.size() >= sizeof(first)) {
    litestl::io::ByteReader(bytes.data(), bytes.size()).get(&first, sizeof(first));
  }
  if (first == kWithHeights && !read_heights(bytes, heights, why)) {
    return ObjectPtr();
  }
  const ObjectPtr table = coll_fns().read(from, bytes, why);
  Vector<Waypoint> points;
  bool closed = false;
  if (!table || !read_points(static_cast<const Collection &>(*table), points, closed, why)) {
    return ObjectPtr();
  }
  const bool given = !heights.empty();
  ObjectPtr made = make_path(std::move(points), closed, why, std::move(heights));
  if (made && given) {
    /* the points have the heights of the profile */
    const Path &path = as_path(*made);
    const Cells &z = *static_cast<const Collection &>(*table).find("z");
    if (!(z.hash() == path.points().find("z")->hash())) {
      why = "the heights of the points aren't those of the profile";
      return ObjectPtr();
    }
  }
  return made;
}

static void write_path(const Object &v, string &out)
{
  const Path &path = as_path(v);
  if (path.heights().empty()) {
    return coll_fns().write(path.points(), out);
  }
  string points;
  coll_fns().write(path.points(), points);
  litestl::io::ByteWriter w;
  w.u64(kWithHeights);
  w.str(view(points));
  w.u64(uint64_t(path.heights().size()));
  for (int i = 0; i < path.heights().size(); i++) {
    const HeightRow row = path.heights().row(i);
    const double v[3] = {row.distance, row.height, row.grade};
    w.put(v, sizeof(v));
  }
  append(out, std::string_view(reinterpret_cast<const char *>(w.data()), w.size()));
}

static ObjectPtr rename_path(const Object &v, const IdMap &map, string &)
{
  const Path &p = as_path(v);
  Vector<Waypoint> points = waypoints_of(p);
  for (Waypoint &point : points) {
    point.id = map(point.id);
  }
  return make_object(Path(points, p.closed(), p.heights()));
}

/* Everything in a path is in its table of points, and in the rows of its profile. */
TypeFns path_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    coll_fns().hash(as_path(v).points(), h);
    if (!as_path(v).heights().empty()) {
      h.str("heights").h128(as_path(v).heights().cells()->hash());
    }
  };
  f.ids = [](const Object &v, IdList &out) { coll_fns().ids(as_path(v).points(), out); };
  f.rename = rename_path;
  f.write = write_path;
  f.read = read_path;
  f.bytes = [](const Object &v) { return as_path(v).bytes(); };
  f.parts = [](const Object &v, Vector<Part> &out) {
    coll_fns().parts(as_path(v).points(), out);
    if (const CellsPtr &rows = as_path(v).heights().cells()) {
      out.append(Part{rows.get(), [](const Object &c) { return static_cast<const Cells &>(c).bytes(); }});
    }
  };
  return f;
}

} // namespace ubertopo::shape
