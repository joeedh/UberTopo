/* curve.chords: a path with bends and a profile as one of straight pieces, which ops that take no bends can follow
 * (docs/plans/2026-12-30-sweep-arcs.md).
 *
 * All lengths are measured in plan. `to` is a distance from the start, or from the end if it is negative, and 0 is the
 * end. The order of the operations is part of the result, so a change of it changes hashes. */

#include "ubertopo/shape/path/path_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/path/measured.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* Inputs. */
constexpr int kCurve = 0, kDeviation = 1, kAngle = 2, kFrom = 3, kTo = 4;

constexpr double kLeastDeviation = 0.001;
/* In degrees. With finer pieces `sweep` would refuse the inside of tight bends. */
constexpr double kLeastAngle = 1, kMostAngle = 30;
constexpr double kRadians = 3.14159265358979323846 / 180;

/* `from` and `to` mean a point of the path that is this near, in metres. Then noise in a number changes no names. Also,
 * no cut leaves a piece of a bend that is too short for `sweep`: a rail on the inside is shorter than the line. */
constexpr double kNearPoint = 0.02;

/* How much more than a whole number of pieces counts as that number, so that rounding never adds one. */
constexpr double kExcess = 1e-6;

/* What the ends that `from` and `to` cut are called. */
constexpr const char *kFromKey = "/from", *kToKey = "/to";

/* ---- The parts of the path ---- */

/* A run, or what `from` and `to` leave of it, with the short runs beside it that were joined to it. */
struct Stretch {
  /* The run that gives the new points their names. */
  int run = 0;
  /* All of its runs. */
  int first = 0, last = 0;
  /* Distances from the start of the path. */
  double from = 0, to = 0;
  /* The largest one in plan: 1 / radius. */
  double curvature = 0;

  double length() const
  {
    return to - from;
  }
};

class Chords {
public:
  Chords(OpCall &call, const Measured &along)
      : call_(call), along_(along), path_(along.path), deviation_(call.number(kDeviation)),
        turn_(call.number(kAngle) * kRadians)
  {
  }

  void run(double from, double to)
  {
    for (int run = 0; run < path_.runs(); run++) {
      const double a = std::max(from, along_.start(run)), b = std::min(to, along_.start(run + 1));
      if (a < b) {
        const Bend bend = path_.bend(run);
        stretches_.append(Stretch{run, run, run, a, b, bend ? 1 / bend.radius : 0});
      }
    }
    join_short_ones();
    Vector<int64_t> counts;
    int64_t rows = 1;
    for (const Stretch &s : stretches_) {
      counts.append(pieces(s));
      rows += counts.last();
    }
    if (!check_row_count(call_, rows)) {
      return;
    }
    for (int i = 0; i < int(stretches_.size()); i++) {
      add_pieces(stretches_[i], counts[i]);
    }
    add_end(stretches_.last());
    string why;
    ObjectPtr made = make_path(std::move(points_), false, why);
    if (!made) {
      return call_.fail(op_says(call_) + why);
    }
    call_.give(0, std::move(made));
  }

private:
  /* The largest second derivative of the heights between two distances. It is at an end of one of the cubic parts. */
  double height_bend(double from, double to) const
  {
    const HeightLine &heights = path_.heights();
    int low = 0, high = heights.size();
    while (high - low > 1) {
      const int middle = (low + high) / 2;
      (heights.row(middle).distance <= from ? low : high) = middle;
    }
    double most = 0;
    for (int i = low; i + 1 < heights.size() && heights.row(i).distance < to; i++) {
      const HeightRow a = heights.row(i), b = heights.row(i + 1);
      double c[4];
      cubic_between(a, b, c);
      for (const double at : {std::max(from, a.distance), std::min(to, b.distance)}) {
        most = std::max(most, std::fabs(2 * c[2] + 6 * c[3] * (at - a.distance)));
      }
    }
    return most;
  }

  /* How many equal pieces keep both limits. A chord of the length s leaves a curve by at most s^2 / 8 times the largest
   * second derivative, and the curve turns by at most s times the curvature. No piece gets shorter than 1 cm. */
  int64_t pieces(const Stretch &s) const
  {
    const double k = s.curvature, h = height_bend(s.from, s.to), length = s.length();
    const double by_turn = std::ceil(length * k / turn_ - kExcess);
    const double by_distance = std::ceil(length * std::sqrt(std::sqrt(k * k + h * h) / (8 * deviation_)) - kExcess);
    const double most = std::floor(length / kLeastLength);
    return int64_t(std::max(1.0, std::min(most, std::max(by_turn, by_distance))));
  }

  /* Whether @p s is so short beside a bend that `sweep` could find no room for the corners at its ends. A tighter bend
   * isn't joined to a wider one, as that would need far more pieces. */
  bool joins(const Stretch &s, const Stretch &bend) const
  {
    return bend.curvature > 0 && s.curvature <= bend.curvature &&
           s.length() < bend.length() / double(pieces(bend)) / 2;
  }

  /* Two straight runs can meet in a corner, which has to stay. Where a bend begins or ends there is none. */
  bool is_smooth(const Stretch &a, const Stretch &b) const
  {
    return path_.bend(a.last) || path_.bend(b.first);
  }

  void join_short_ones()
  {
    for (size_t before = 0; before != stretches_.size();) {
      before = stretches_.size();
      Vector<Stretch> kept;
      for (int i = 0; i < int(before); i++) {
        const Stretch s = stretches_[i];
        Stretch *next = i + 1 < int(before) ? &stretches_[i + 1] : nullptr;
        if (next && is_smooth(s, *next) && joins(s, *next)) {
          next->from = s.from;
          next->first = s.first;
        }
        else if (kept.size() > 0 && is_smooth(kept.last(), s) && joins(s, kept.last())) {
          kept.last().to = s.to;
          kept.last().last = s.last;
        }
        else {
          kept.append(s);
        }
      }
      stretches_ = std::move(kept);
    }
  }

  /* ---- The points ---- */

  /* A path can't have two points that are less than 1 cm apart. The first and the last one stay. */
  void add(Waypoint p, bool is_last = false)
  {
    const auto is_near = [&p](const Waypoint &q) {
      const double x = p.x - q.x, y = p.y - q.y;
      return std::sqrt(x * x + y * y) < kLeastLength - kNearly;
    };
    while (is_last && points_.size() > 1 && is_near(points_.last())) {
      points_.pop_back();
    }
    if (is_last || points_.size() == 0 || !is_near(points_.last())) {
      points_.append(std::move(p));
    }
  }
  /* A point of the path as it is, and not calculated again. */
  void add_own(int point, bool is_last = false)
  {
    add(Waypoint{make_string(path_.key(point)), path_.id(point), path_.x(point), path_.y(point), path_.z(point)},
        is_last);
  }
  void add_at(string key, PersistentId id, int run, double distance, bool is_last = false)
  {
    const Frame f = along_.on_run(run, std::min((distance - along_.start(run)) / along_.length(run), 1.0));
    add(Waypoint{std::move(key), id, f.at[0], f.at[1], f.at[2]}, is_last);
  }

  void add_pieces(const Stretch &s, int64_t count)
  {
    if (s.from == along_.start(s.first)) {
      add_own(s.first);
    }
    else {
      add_at(make_string(kFromKey), call_.make_id("from"), s.first, s.from);
    }
    string name = make_string(path_.bend(s.run) ? path_.bend_key(s.run) : path_.key(s.run));
    append(name, "/");
    int run = s.first;
    for (int64_t i = 1; i < count; i++) {
      const double distance = s.from + s.length() * (double(i) / double(count));
      while (run < s.last && along_.start(run + 1) <= distance) {
        run++;
      }
      string key = name;
      append_int(key, i);
      add_at(std::move(key), call_.make_id("chord", path_.id(s.run), i), run, distance);
    }
  }
  void add_end(const Stretch &s)
  {
    if (s.to == along_.start(s.last + 1)) {
      add_own(path_.end(s.last), true);
    }
    else {
      add_at(make_string(kToKey), call_.make_id("to"), s.last, s.to, true);
    }
  }

  OpCall &call_;
  const Measured &along_;
  const Path &path_;
  double deviation_, turn_;
  Vector<Stretch> stretches_;
  Vector<Waypoint> points_;
};

/* ---- The op ---- */

/* The distance of the nearest point of the path if there is one within kNearPoint. */
static double at_own_point(const Measured &along, double distance)
{
  double nearest = along.start(0);
  for (int corner = 1; corner <= along.runs(); corner++) {
    if (std::fabs(along.start(corner) - distance) < std::fabs(nearest - distance)) {
      nearest = along.start(corner);
    }
  }
  return std::fabs(nearest - distance) <= kNearPoint ? nearest : distance;
}

static void refuse(OpCall &call, int input, const char *name, std::string_view what)
{
  string message = op_says(call) + name;
  append(message, " is ");
  append_float(message, call.number(input));
  append(message, what);
  call.fail(std::move(message), input);
}

void curve_chords(OpCall &call)
{
  if (!(call.number(kDeviation) >= kLeastDeviation)) {
    return refuse(call, kDeviation, "deviation", ", but has to be at least 0.001 m");
  }
  if (!(call.number(kAngle) >= kLeastAngle && call.number(kAngle) <= kMostAngle)) {
    return refuse(call, kAngle, "angle", ", but has to be from 1 to 30 degrees");
  }
  const Path &path = call.object<Path>(kCurve);
  const bool cut = call.number(kFrom) != 0 || call.number(kTo) != 0;
  if (path.closed() && cut) {
    return refuse(call, call.number(kFrom) != 0 ? kFrom : kTo, call.number(kFrom) != 0 ? "from" : "to",
                  ", but has to be 0, as the curve is closed");
  }
  if (!cut && !path.has_bends() && path.heights().empty()) {
    return call.give(0, call.input(kCurve).shared_object());
  }
  const Measured along(path);
  const double length = along.length();
  const double from = at_own_point(along, call.number(kFrom));
  /* 0 or less is measured from the end */
  const double wanted = call.number(kTo) > 0 ? call.number(kTo) : length + call.number(kTo);
  const double to = call.number(kTo) == 0 ? length : at_own_point(along, wanted);
  for (const int input : {kFrom, kTo}) {
    const double at = input == kFrom ? from : to;
    if (!(at >= 0 && at <= length)) {
      string what = ", but the curve goes from 0 to ";
      append_float(what, length);
      append(what, " m");
      return refuse(call, input, input == kFrom ? "from" : "to", view(what));
    }
  }
  if (!(to - from >= kLeastLength - kNearly)) {
    string what = ", but has to be at least 1 cm before the end, which is at ";
    append_float(what, to);
    append(what, " m");
    return refuse(call, kFrom, "from", view(what));
  }
  Chords(call, along).run(from, to);
}

} // namespace ubertopo::shape
