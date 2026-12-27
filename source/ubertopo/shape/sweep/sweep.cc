/* sweep: a section moved along a path (docs/plans/2026-12-24-barriers-and-power-lines/ops.md).
 *
 * Every corner of the path has one offset, a vector in plan. A corner (x, y) of the section goes to the path's corner
 * plus x times the offset, y higher. The offset is the direction to the left where the path ends. Where it turns, it
 * lies on the line that halves the angle, and is so long that both runs keep the section's width. A run along an axis
 * then gets exactly 1 or -1 across, so its sides are exactly flat.
 *
 * The order of the operations is part of the result, so a change of it changes hashes. */

#include "ubertopo/shape/sweep/sweep_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/path/footprints.h"
#include "ubertopo/shape/path/measured.h"
#include "ubertopo/shape/profile/section.h"
#include "ubertopo/shape/sweep/face_cross.h"
#include "ubertopo/shape/units.h"

#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

constexpr int kSection = 0, kCurve = 1, kMaterial = 2; /* the inputs */

/* The cosine of the largest turn, 150 degrees. The rest is for turns that are meant to be 150. */
constexpr double kLargestTurn = -0.8660254037844386 - 1e-12;

/* In metres: the least gap between runs that aren't neighbours. Rounding moves a point by less than a step. */
constexpr double kGap = 8 * kStep;

/* A side bends by at most that many steps, or it becomes two triangles. Rounding alone makes less. */
constexpr double kMostBent = 1;

/* The side of the section between two corners, over a run: four points, two at each end. */
struct Side {
  int near[2], far[2];
};

/* How far the four points of a side are from one plane, and the height between its diagonals where they cross in plan.
 * Both in steps. */
struct Bent {
  double off_plane = 0, height = 0;
};

struct Sweep {
  OpCall &call;
  const Section &section;
  const Path &path;
  const Measured along;
  /* the smallest and the largest x of the section */
  double low = 0, high = 0;
  /* a closed section that runs clockwise: its faces are turned round */
  bool turned = false;

  ShapeMaker maker;
  Vector<Direction> offsets; /* by corner of the path, the end included */
  Vector<double> shortest;   /* by run: the shorter one of its two edges, in plan */
  Vector<int> points;        /* by corner of the path and then of the section */
  /* by face: the side it is from, or -1 for a cap, and its triangles, once somebody needs them */
  Vector<int> side_of;
  Vector<Vector<FaceTriangle>> triangles;
  Vector<int> first_face; /* by run, and then the number of all faces but the caps */
  /* by run, and then by side: the height that bending can move a point of the side by, in steps */
  Vector<double> heights;
  Vector<uint8_t> is_split; /* by run: it has two triangles somewhere */
  int caps[2] = {-1, -1};

  bool fail(string message, int input)
  {
    call.fail(op_says(call) + message, input);
    return false;
  }
  void append_run(string &out, int run) const;
  bool is_steep(int run) const
  {
    return std::fabs(path.z(path.end(run)) - path.z(run)) > shortest[run];
  }

  bool find_offsets();
  bool check_lengths();
  bool check_apart();
  bool add_points();
  int point(int corner, int section_corner) const
  {
    return points[along.point_of(corner) * section.size() + section_corner];
  }
  Bent bend(const Side &side) const;
  void add_side(int run, int side, PersistentId space);
  void add_cap(int end, PersistentId space);
  bool sides_apart(int run, int a, int b) const;
  bool do_cross(int a, int b);
  bool check_run(int run);
  bool check_corner(int corner);
  bool check_faces();
  void run();
};

} // namespace

/* False if it is beyond the grid. */
static bool on_grid(double metres, int32_t &out)
{
  constexpr double kMost = double(kMaxSteps) * kStep;
  if (!(metres >= -kMost && metres <= kMost)) {
    return false;
  }
  out = int32_t(to_steps(metres));
  return true;
}

void Sweep::append_run(string &out, int run) const
{
  append(out, "the run from ");
  append_excerpt(out, path.key(run));
  append(out, " to ");
  append_excerpt(out, path.key(path.end(run)));
}

/* ---- In plan ---- */

bool Sweep::find_offsets()
{
  const auto left = [&](int run) {
    const Direction d = along.direction(run);
    return Direction{-d.y, d.x};
  };
  for (int corner = 0; corner <= along.runs(); corner++) {
    const int before = along.run_before(corner), after = along.run_after(corner);
    if (before < 0 || after < 0) {
      offsets.append(left(before < 0 ? after : before));
      continue;
    }
    const Direction a = along.direction(before), b = along.direction(after);
    const double cosine = a.x * b.x + a.y * b.y;
    if (cosine < kLargestTurn) {
      const double degrees = litestl::math::detmath::acos(std::max(cosine, -1.0)) * (180 / 3.141592653589793);
      string message = "the path turns by ";
      append_float(message, std::floor(degrees * 10 + 0.5) / 10);
      append(message, " degrees at the corner ");
      append_excerpt(message, path.key(along.point_of(corner)));
      append(message, ", but 150 is the most");
      return fail(std::move(message), kCurve);
    }
    const Direction p = left(before), q = left(after);
    offsets.append(Direction{(p.x + q.x) / (1 + cosine), (p.y + q.y) / (1 + cosine)});
  }
  return true;
}

/* What is left of a run between the mitres at its ends. It changes evenly from one edge of the section to the other, so
 * the two edges are enough. */
bool Sweep::check_lengths()
{
  for (int run = 0; run < along.runs(); run++) {
    const Direction d = along.direction(run), &a = offsets[run], &b = offsets[run + 1];
    const double grows = (b.x - a.x) * d.x + (b.y - a.y) * d.y;
    const double at_low = along.length(run) + low * grows, at_high = along.length(run) + high * grows;
    shortest.append(std::min(at_low, at_high));
    if (shortest[run] >= kLeastLength - kNearly) {
      continue;
    }
    const double x = at_low < at_high ? low : high;
    string message;
    append_run(message, run);
    append(message, " is too short for the turns at its ends: ");
    append_float(message, std::fabs(x));
    append(message, x < 0 ? " m to its right, where the section ends, " : " m to its left, where the section ends, ");
    if (shortest[run] < 0) {
      append(message, "the mitres cross");
    }
    else {
      append(message, "less than 1 cm of it is left");
    }
    return fail(std::move(message), kCurve);
  }
  return true;
}

/* Neighbours always stay apart: they are on two sides of the mitre between them. */
bool Sweep::check_apart()
{
  Vector<Footprint> all;
  for (int run = 0; run < along.runs(); run++) {
    Footprint f;
    const Direction d = along.direction(run);
    f.across[0] = Direction{-d.y, d.x};
    for (const int end : {0, 1}) {
      const Direction &offset = offsets[run + end];
      const int p = along.point_of(run + end);
      f.corners[2 * end] = PlanPoint{path.x(p) + low * offset.x, path.y(p) + low * offset.y};
      f.corners[2 * end + 1] = PlanPoint{path.x(p) + high * offset.x, path.y(p) + high * offset.y};
      const double length = std::sqrt(offset.x * offset.x + offset.y * offset.y);
      f.across[1 + end] = Direction{-offset.y / length, offset.x / length};
    }
    all.append(f);
  }
  int a = 0, b = 0;
  if (!find_close_footprints(all, path.closed(), kGap, a, b)) {
    return true;
  }
  string message;
  append_run(message, a);
  append(message, " and ");
  append_run(message, b);
  append(message, " meet, seen from above, or are less than 1 mm apart. The section reaches from ");
  append_float(message, low);
  append(message, " m to ");
  append_float(message, high);
  append(message, " m beside the path. A path that passes over itself needs two sweeps");
  return fail(std::move(message), kCurve);
}

/* ---- Points and faces ---- */

bool Sweep::add_points()
{
  for (int corner = 0; corner < path.size(); corner++) {
    for (int i = 0; i < section.size(); i++) {
      StepPoint at;
      if (!on_grid(path.x(corner) + section.x(i) * offsets[corner].x, at.x) ||
          !on_grid(path.y(corner) + section.x(i) * offsets[corner].y, at.y) ||
          !on_grid(path.z(corner) + section.y(i), at.z))
      {
        string message = "at the path's corner ";
        append_excerpt(message, path.key(corner));
        append(message, ", the section's corner ");
        append_excerpt(message, section.key(i));
        append(message, " is more than 8192 m from the origin");
        return fail(std::move(message), kCurve);
      }
      points.append(maker.point(call.make_id("point", path.id(corner), section.id(i)), at));
    }
  }
  return true;
}

Bent Sweep::bend(const Side &side) const
{
  const auto minus = [&](int a, int b, double (&out)[3]) {
    const StepPoint p = maker.place(a), q = maker.place(b);
    out[0] = double(p.x) - q.x;
    out[1] = double(p.y) - q.y;
    out[2] = double(p.z) - q.z;
  };
  /* the diagonals, and a vector from one to the other */
  double u[3], v[3], w[3];
  minus(side.far[1], side.near[0], u);
  minus(side.far[0], side.near[1], v);
  minus(side.near[1], side.near[0], w);
  const double n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
  const double volume = std::fabs(n[0] * w[0] + n[1] * w[1] + n[2] * w[2]);
  Bent out;
  if (volume > 0) {
    out.off_plane = volume / std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) / 2;
    /* an upright side has no height between them, and rounding can leave anything */
    out.height = n[2] != 0 ? volume / std::fabs(n[2]) : 0;
  }
  return out;
}

void Sweep::add_side(int run, int side, PersistentId space)
{
  const int from = turned ? section.end(side) : side, to = turned ? side : section.end(side);
  Side s;
  for (const int i : {0, 1}) {
    s.near[i] = point(run, i == 0 ? from : to);
    s.far[i] = point(run + 1, i == 0 ? from : to);
  }
  FaceValues values;
  values.name = make_string(section.name(side));
  values.material = make_string(view(call.input(kMaterial).value().s));
  values.corner = make_string(path.key(run));
  values.number = side;
  values.side[1] = space;
  const Bent bent = bend(s);
  heights.append(section.x(from) == section.x(to) ? 0 : bent.height);
  side_of.append(side);
  if (bent.off_plane <= kMostBent) {
    maker.add_face(call.make_id("side", path.id(run), section.id(side)),
                   ident::derive(ident::tag::ProcDraw, "sweep", path.draw_key(run), section.draw_key(side)),
                   std::move(values), one_loop({s.near[0], s.near[1], s.far[1], s.far[0]}));
    return;
  }
  /* The diagonal starts at the beginning of the run, at the corner with the smaller x. So two sides with the same x at
   * their ends bend alike, and don't cross. The first half has the edge at the beginning. */
  is_split[run] = 1;
  side_of.append(side);
  const bool first = section.x(from) < section.x(to);
  const FaceLoops halves[2] = {one_loop({s.near[0], s.near[1], s.far[first ? 1 : 0]}),
                               one_loop({s.near[first ? 0 : 1], s.far[1], s.far[0]})};
  for (const int half : {0, 1}) {
    maker.add_face(call.make_id("half", path.id(run), section.id(side), half),
                   ident::derive(ident::tag::ProcDraw, "sweep", path.draw_key(run), section.draw_key(side), half),
                   values, halves[half]);
  }
}

/* The front of a cap points away from the path. */
void Sweep::add_cap(int end, PersistentId space)
{
  const int corner = end == 0 ? 0 : along.runs(), count = section.size();
  Vector<int> loop;
  for (int i = 0; i < count; i++) {
    loop.append(point(corner, (end == 0) == turned ? i : count - 1 - i));
  }
  FaceValues values;
  values.name = "cap";
  values.material = make_string(view(call.input(kMaterial).value().s));
  values.corner = make_string(path.key(corner));
  values.number = end;
  values.side[1] = space;
  caps[end] = maker.add_face(call.make_id("cap", path.id(corner)),
                             ident::derive(ident::tag::ProcDraw, "sweep cap", path.draw_key(corner)), std::move(values),
                             one_loop(std::move(loop)));
  side_of.append(-1);
}

/* ---- Faces that cross ----
 *
 * The section's sides don't cross, so before they are rounded and bent, those of a run don't either. A side that
 * becomes two triangles can move by the height between its diagonals, and that can be more than the space to the next
 * side. In a steep run, rounding can do it: there the sides are much closer to each other than in the section, and
 * nearly parallel to the mitres. Everywhere else a step is too little: the sides are at least 80 steps apart. */

/* Whether two sides can't meet in a run that isn't steep. Seen from above, a side covers what lies between the x of its
 * ends. */
bool Sweep::sides_apart(int run, int a, int b) const
{
  constexpr double kSlack = 4; /* steps, for rounding */
  double x[2][2], y[2][2];
  for (const int i : {0, 1}) {
    int from = i == 0 ? a : b, to = section.end(from);
    if (section.x(from) > section.x(to)) {
      std::swap(from, to);
    }
    x[i][0] = section.x(from);
    x[i][1] = section.x(to);
    y[i][0] = section.y(from);
    y[i][1] = section.y(to);
  }
  const double from = std::max(x[0][0], x[1][0]), to = std::min(x[0][1], x[1][1]);
  if (from - to > kSlack * kStep) {
    return true;
  }
  if (from > to || x[0][0] == x[0][1] || x[1][0] == x[1][1]) {
    return false;
  }
  const auto gap = [&](double at) {
    const auto height = [&](int i) { return y[i][0] + (y[i][1] - y[i][0]) * ((at - x[i][0]) / (x[i][1] - x[i][0])); };
    return height(1) - height(0);
  };
  const double bent = heights[run * section.sides() + a] + heights[run * section.sides() + b];
  const double least = (bent + kSlack) * kStep;
  return (gap(from) > least && gap(to) > least) || (gap(from) < -least && gap(to) < -least);
}

bool Sweep::do_cross(int a, int b)
{
  for (const int face : {a, b}) {
    if (triangles[face].size() == 0 && !face_triangles(maker, maker.loops(face), triangles[face])) {
      return true;
    }
  }
  return faces_cross(maker, triangles[a], triangles[b]);
}

/* The sides of a run with each other and with a cap at its end. */
bool Sweep::check_run(int run)
{
  const bool steep = is_steep(run);
  const auto says = [&](int a, int b) {
    string message = "in ";
    append_run(message, run);
    append(message, ", the slope and the turns at its ends bend the sides of the section so that ");
    if (side_of[b] < 0) {
      append(message, "the one from ");
      append_excerpt(message, section.key(side_of[a]));
      append(message, " crosses the end");
    }
    else {
      append(message, "those from ");
      append_excerpt(message, section.key(side_of[a]));
      append(message, " and from ");
      append_excerpt(message, section.key(side_of[b]));
      append(message, " cross");
    }
    append(message, "; a smaller slope helps, or a smaller turn, or more space between these sides");
    return fail(std::move(message), kCurve);
  };
  for (int a = first_face[run]; a < first_face[run + 1]; a++) {
    for (int b = a + 1; b < first_face[run + 1]; b++) {
      if (side_of[a] != side_of[b] && (steep || !sides_apart(run, side_of[a], side_of[b])) && do_cross(a, b)) {
        return says(a, b);
      }
    }
    for (const int end : {0, 1}) {
      if (steep && caps[end] >= 0 && run == (end == 0 ? 0 : along.runs() - 1) && do_cross(a, caps[end])) {
        return says(a, caps[end]);
      }
    }
  }
  return true;
}

/* The sides of the two runs at a corner with each other. */
bool Sweep::check_corner(int corner)
{
  const int before = along.run_before(corner), after = along.run_after(corner);
  for (int a = first_face[before]; a < first_face[before + 1]; a++) {
    for (int b = first_face[after]; b < first_face[after + 1]; b++) {
      if (do_cross(a, b)) {
        string message = "at the path's corner ";
        append_excerpt(message, path.key(along.point_of(corner)));
        append(message, ", the slope is so large that the sides from ");
        append_excerpt(message, section.key(side_of[a]));
        append(message, " and from ");
        append_excerpt(message, section.key(side_of[b]));
        append(message, " cross; a smaller slope helps, or a smaller turn");
        return fail(std::move(message), kCurve);
      }
    }
  }
  return true;
}

bool Sweep::check_faces()
{
  triangles.resize(size_t(maker.faces()));
  for (int run = 0; run < along.runs(); run++) {
    if ((is_split[run] || is_steep(run)) && !check_run(run)) {
      return false;
    }
  }
  for (int corner = path.closed() ? 0 : 1; corner < along.runs(); corner++) {
    if ((is_steep(along.run_before(corner)) || is_steep(corner)) && !check_corner(corner)) {
      return false;
    }
  }
  return true;
}

/* ---- The op ---- */

void Sweep::run()
{
  PersistentId space;
  if (section.closed()) {
    turned = !runs_left(section);
    space = call.make_id("space");
    SpaceValues values;
    values.name = "solid";
    maker.add_space(space, ident::derive(ident::tag::ProcDraw, "sweep space"), std::move(values));
  }
  is_split.resize(size_t(along.runs()));
  std::fill(is_split.begin(), is_split.end(), uint8_t(0));
  for (int run = 0; run < along.runs(); run++) {
    first_face.append(maker.faces());
    for (int side = 0; side < section.sides(); side++) {
      add_side(run, side, space);
    }
  }
  first_face.append(maker.faces());
  if (section.closed() && !path.closed()) {
    add_cap(0, space);
    add_cap(1, space);
  }
  if (!check_faces()) {
    return;
  }
  string why;
  CellsBuilder sides(CellType::String, int(side_of.size()));
  for (const int side : side_of) {
    sides.add_text(side < 0 ? std::string_view() : section.key(side));
  }
  CellsPtr keys = sides.finish(why);
  const ObjectPtr made = keys ? maker.finish(why) : ObjectPtr();
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, make_object(with_column(static_cast<const Shape &>(*made), kSideColumn, std::move(keys))));
}

void sweep(OpCall &call)
{
  const Section &section = call.object<Section>(kSection);
  const Path &path = call.object<Path>(kCurve);
  for (int run = 0; path.has_bends() && run < path.runs(); run++) {
    if (path.bend(run)) {
      string message = op_says(call) + "the path has a bend, ";
      append_excerpt(message, path.bend_key(run));
      append(message, ", and only a path of straight runs can have a shape along it");
      return call.fail(std::move(message), kCurve);
    }
  }
  if (!path.heights().empty()) {
    return call.fail(op_says(call) + "the path has a profile, and only a path without one can have a shape along it",
                     kCurve);
  }
  /* the points, the faces, each of which can become two, and the ends */
  if (!check_row_count(call, int64_t(path.size()) * 3 * section.size() + 3)) {
    return;
  }
  Sweep s{call, section, path, Measured(path)};
  s.low = s.high = section.x(0);
  for (int i = 1; i < section.size(); i++) {
    s.low = std::min(s.low, section.x(i));
    s.high = std::max(s.high, section.x(i));
  }
  if (s.find_offsets() && s.check_lengths() && s.check_apart() && s.add_points()) {
    s.run();
  }
}

} // namespace ubertopo::shape
