#include "ubertopo/shape/path/road_line.h"

#include "ubertopo/shape/path/measured.h"
#include "ubertopo/shape/units.h"

#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;
using curves::Cesaro2;
using curves::Fn1D;
using curves::Poly;
using litestl::math::detmath::atan2;
using Segments = Vector<curves::CesaroSegment, 4>;

/* In radians. curve.alignment leaves out points where the line turns by less than 1e-9. */
constexpr double kNoCorner = 2e-9;

static bool refuse_corner(const Path &path, int point, const char *what, string &why)
{
  why = "the line has a corner ";
  append(why, what);
  append(why, " at the point ");
  append_excerpt(why, path.key(point));
  return false;
}

/* The direction in which the path begins, from its longest straight run, as that knows its direction best. */
static bool find_start(const Measured &along, double &angle, string &why)
{
  const Path &path = along.path;
  double turned = 0, longest = 0;
  for (int run = 0; run < along.runs(); run++) {
    const BendCurve *curve = along.curve(run);
    if (!curve && along.length(run) > longest) {
      const int a = run, b = path.end(run);
      longest = along.length(run);
      angle = atan2(path.y(b) - path.y(a), path.x(b) - path.x(a)) - turned;
    }
    else if (curve && run == 0) {
      angle = curve->start_angle();
    }
    if (!curve && run > 0 && !along.curve(run - 1)) {
      const Direction a = along.direction(run - 1), b = along.direction(run);
      if (!(a.x * b.x + a.y * b.y > 0 && std::fabs(a.x * b.y - a.y * b.x) <= kNoCorner)) {
        return refuse_corner(path, run, "in plan, and not a bend,", why);
      }
    }
    turned += path.bend(run).turn;
  }
  return true;
}

/* The curvature where a path begins or ends: that of a bend without a transition. */
static double curvature_of(const Bend &bend)
{
  return bend && bend.transition == 0 ? (bend.turn < 0 ? -1 : 1) / bend.radius : 0;
}

static bool make_plan(const Measured &along, double beyond, double units, RoadLine &out, string &why)
{
  const Path &path = along.path;
  double angle = 0;
  if (!find_start(along, angle, why)) {
    return false;
  }
  const double fade = std::min(kFadeLength, beyond), straight = beyond - fade;
  /* backwards from the first point, as the line has to go through that */
  const double first = curvature_of(path.bend(0)) / units, last = curvature_of(path.bend(path.runs() - 1)) / units;
  double x = path.x(0) * units, y = path.y(0) * units;
  const auto fail = [&](const char *error) {
    why = error;
    return false;
  };
  Segments parts;
  if (beyond > 0) {
    const double part = fade * units;
    Segments back;
    back.append({part, Poly::exact({-first, first / part})});
    back.append({straight * units, Poly::exact({0.0})});
    Cesaro2 curve;
    if (const char *error = Cesaro2::make(x, y, angle + 3.14159265358979323846, back, curve)) {
      return fail(error);
    }
    curves::Vec<2> at;
    curve.evaluator()->eval(curve.length(), 0, &at);
    x = at[0];
    y = at[1];
    angle -= first * part / 2;
    parts.append({straight * units, Poly::exact({0.0})});
    parts.append({part, Poly::exact({0.0, first / part})});
  }
  for (int run = 0; run < along.runs(); run++) {
    if (const Bend bend = path.bend(run)) {
      append_bend(bend, units, parts);
      out.bends.append(
          RoadLine::Bend{make_string(path.bend_key(run)), (beyond + along.start(run) + along.length(run) / 2) * units});
    }
    else {
      parts.append({along.length(run) * units, Poly::exact({0.0})});
    }
  }
  if (beyond > 0) {
    const double part = fade * units;
    parts.append({part, Poly::exact({last, -last / part})});
    parts.append({straight * units, Poly::exact({0.0})});
  }
  if (const char *error = Cesaro2::make(x, y, angle, parts, out.plan)) {
    return fail(error);
  }
  out.begin = beyond * units;
  out.end = (beyond + along.length()) * units;
  /* where two bends touch, less than a step can be missing between them */
  curves::Vec<2> at;
  out.plan.evaluator()->eval(out.end, 0, &at);
  const int p = path.size() - 1;
  const double off_x = at[0] / units - path.x(p), off_y = at[1] / units - path.y(p);
  if (!(std::sqrt(off_x * off_x + off_y * off_y) <= (out.bends.size() + 2) * kStep)) {
    return fail("the bends of the path don't lead to its last point");
  }
  return true;
}

/* The rows of a path without a profile: one grade from end to end. */
static bool find_one_grade(const Measured &along, Vector<HeightRow> &rows, string &why)
{
  const Path &path = along.path;
  const int last = path.size() - 1;
  const double grade = (path.z(last) - path.z(0)) / along.length();
  for (int i = 1; i < last; i++) {
    if (!(std::fabs(path.z(0) + along.start(i) * grade - path.z(i)) <= kNearly)) {
      return refuse_corner(path, i, "in its heights, and no profile,", why);
    }
  }
  rows.append({0, path.z(0), grade});
  rows.append({along.length(), path.z(last), grade});
  return true;
}

bool height_rows(const Path &path, Vector<HeightRow> &out, string &why)
{
  const HeightLine &heights = path.heights();
  out.clear();
  for (int i = 0; i < heights.size(); i++) {
    out.append(heights.row(i));
  }
  return !heights.empty() || find_one_grade(Measured(path), out, why);
}

static bool make_heights(const Measured &along, double beyond, double units, RoadLine &out, string &why)
{
  Vector<HeightRow> rows;
  if (!height_rows(along.path, rows, why)) {
    return false;
  }
  Vector<double, 2> breaks;
  Vector<Poly, 1> pieces;
  const auto add = [&](double from, std::initializer_list<double> c) {
    breaks.append(from);
    pieces.append(Poly::exact(c));
  };
  const HeightRow first = rows[0], last = rows.last();
  if (beyond > 0) {
    add(0, {(first.height - first.grade * beyond) * units, first.grade});
  }
  /* each piece begins exactly where the one before it ends, as a line can't have even the smallest jump */
  const auto value_at_end = [&](double to) { return pieces.last().eval(to - breaks.last()); };
  for (int i = 0; i + 1 < int(rows.size()); i++) {
    double c[4];
    cubic_between(rows[i], rows[i + 1], c);
    const double from = (beyond + rows[i].distance) * units;
    const double height = pieces.size() == 0 ? c[0] * units : value_at_end(from);
    add(from, {height, c[1], c[2] / units, c[3] / (units * units)});
  }
  if (beyond > 0) {
    add(out.end, {value_at_end(out.end), last.grade});
  }
  breaks.append(out.plan.length());
  if (const char *error = Fn1D::make(breaks, pieces, out.heights)) {
    why = error;
    return false;
  }
  return true;
}

bool make_road_line(const Path &path, double beyond, double units, RoadLine &out, string &why)
{
  if (path.closed()) {
    why = "the line is closed, and has neither a beginning nor an end";
    return false;
  }
  out = RoadLine();
  const Measured along(path);
  return make_plan(along, beyond, units, out, why) && make_heights(along, beyond, units, out, why);
}

} // namespace ubertopo::shape
