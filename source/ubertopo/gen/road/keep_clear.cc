#include "ubertopo/gen/road/keep_clear.h"

#include "ubertopo/gen/road/clearance.h"
#include "ubertopo/gen/road/fit/road_frame.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/terrain/level_places.h"

namespace ubertopo::road {

using namespace proc;
using shape::LevelPoint;
using terrain::append_metres;
using terrain::kSteps;
using terrain::LevelPlace;
using terrain::LevelPlaces;
using terrain::Rectangle;

/* Lengths are in metres here, and only places along the road (s) are in steps. */

/* ---- The ground that the road takes ---- */

/* From each corner to the next, and from the last one to the first. The road is on the left.
 *
 * This is what corridor.place cuts out of the ground: the right foot from where it enters the tile to where it leaves,
 * along the edge of the tile to the left foot, and back. The gaps of the road are in it too, so nothing stands below a
 * bridge. */
static bool find_footprint(const Corridor &corridor, Vector<FootPoint> &out, string &why)
{
  const Border &right = corridor.borders[corridor.foot(kRight)], &left = corridor.borders[corridor.foot(kLeft)];
  const auto add_cut = [&](int end, int strip, int point) {
    const CutPoint &p = corridor.cuts[end][strip].points[point];
    out.append(FootPoint{p.s, {p.x / kSteps, p.y / kSteps}});
  };
  if (!follow_foot(corridor, kRight, right.enter, right.leave, out, why)) {
    return false;
  }
  for (int strip = 0; strip < corridor.strips(); strip++) {
    for (int i = 0; i < int(corridor.cuts[1][strip].points.size()); i++) {
      add_cut(1, strip, i);
    }
  }
  Vector<FootPoint> back;
  if (!follow_foot(corridor, kLeft, left.enter, left.leave, back, why)) {
    return false;
  }
  for (int i = int(back.size()) - 1; i >= 0; i--) {
    out.append(back[i]);
  }
  for (int strip = corridor.strips() - 1; strip >= 0; strip--) {
    for (int i = int(corridor.cuts[0][strip].points.size()) - 1; i >= 0; i--) {
      add_cut(0, strip, i);
    }
  }
  return true;
}

/* A part of a line, by a number that grows along it. Empty if `from` isn't less than `to`. */
struct Part {
  double from = 0, to = 0;

  bool is_empty() const
  {
    return !(from < to);
  }
  /* Only where the number a + b * v is within half on both sides of 0. */
  void clip(double a, double b, double half)
  {
    if (b == 0) {
      to = std::fabs(a) < half ? to : from;
      return;
    }
    const double u = (0 - half - a) / b, v = (half - a) / b;
    from = std::max(from, std::min(u, v));
    to = std::min(to, std::max(u, v));
  }
};

/* The part of p + v * d, for v from `from` to `to`, that is inside the rectangle, made smaller by @p less all
 * around. */
static Part inside(const Rectangle &r, LevelPoint p, LevelPoint d, Part within, double less = 0)
{
  const double x = p.x - r.x, y = p.y - r.y;
  within.clip(x * r.ux + y * r.uy, d.x * r.ux + d.y * r.uy, r.half_length - std::min(less, r.half_length / 2));
  within.clip(y * r.ux - x * r.uy, d.y * r.ux - d.x * r.uy, r.half_width - std::min(less, r.half_width / 2));
  return within;
}

/* Whether the road covers more of the place than kBeside from its edge. Then @p s is a place along the road where it
 * does, or -1 if the whole place is inside the road. */
static bool covers(const Vector<FootPoint> &footprint, const Rectangle &place, double &s)
{
  const double reach_x = std::fabs(place.ux) * place.half_length + std::fabs(place.uy) * place.half_width,
               reach_y = std::fabs(place.uy) * place.half_length + std::fabs(place.ux) * place.half_width;
  double longest = 0;
  /* how often a line from the middle of the place along x crosses the outline */
  bool odd = false;
  for (int i = 0; i < int(footprint.size()); i++) {
    const FootPoint &a = footprint[i], &b = footprint[i + 1 < int(footprint.size()) ? i + 1 : 0];
    const double ax = a.at.x - place.x, ay = a.at.y - place.y, bx = b.at.x - place.x, by = b.at.y - place.y;
    if ((ay > 0) != (by > 0) && ax + (bx - ax) * (ay / (ay - by)) > 0) {
      odd = !odd;
    }
    if (std::min(ax, bx) >= reach_x || std::max(ax, bx) <= 0 - reach_x || std::min(ay, by) >= reach_y ||
        std::max(ay, by) <= 0 - reach_y)
    {
      continue;
    }
    const Part part = inside(place, a.at, {bx - ax, by - ay}, {0, 1}, kBeside);
    const double length = (part.to - part.from) * std::sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
    if (!part.is_empty() && length > longest) {
      longest = length;
      s = a.s + (b.s - a.s) * ((part.from + part.to) / 2);
    }
  }
  if (longest == 0) {
    s = -1;
  }
  return longest > 0 || odd;
}

/* ---- How far the road has to move ---- */

namespace {

/* How a road covers a place, where it reaches farthest into it. */
struct Covered {
  double s = 0;
  /* How far the road has to move to be beside the place, and to which side. This is right if every part of it moves at
   * right angles to the road, and its width stays the same. */
  double reach = 0;
  int side = 0;
  /* The road's height minus the place's, where they differ most straight across the road there. */
  double up = 0;
};

class CoverMeter {
public:
  explicit CoverMeter(const Corridor &corridor) : c_(corridor), frame_(corridor.line)
  {
    const Border &right = c_.borders[c_.foot(kRight)], &left = c_.borders[c_.foot(kLeft)];
    const double from = std::min(right.enter, left.enter), to = std::max(right.leave, left.leave);
    const int count = std::max(int(std::ceil((to - from) / kGap)), 1);
    for (int i = 0; i <= count; i++) {
      lines_.append(across(i == count ? to : from + i * kGap));
    }
  }

  /* @p found is a place along the road where covers() has found it, or -1. */
  Covered measure(const LevelPlace &place, double found) const
  {
    /* A small place can be between two of the lines. */
    Vector<Across> lines = lines_;
    lines.append(across(found >= 0 ? found : nearest(place.area)));
    std::sort(lines.begin(), lines.end(), [](const Across &a, const Across &b) { return a.s < b.s; });
    /* A road can come by twice. Each time it has to move to the side that is less far. */
    Covered worst{lines_[0].s, 0, kRight, 0};
    Best best[kSides];
    const auto end_visit = [&]() {
      const int side = best[kLeft].reach < best[kRight].reach ? kLeft : kRight;
      if (best[side].at >= 0) {
        const Covered now = refine(place, lines, best[side].at, side);
        worst = now.reach > worst.reach ? now : worst;
      }
      best[kLeft] = best[kRight] = Best();
    };
    for (int i = 0; i < int(lines.size()); i++) {
      const Part all = place_on(lines[i], place.area);
      if (shared(lines[i], all).is_empty()) {
        end_visit();
        continue;
      }
      for (const int side : {kRight, kLeft}) {
        const double reach = reach_of(lines[i], all, side);
        if (reach > best[side].reach) {
          best[side] = {reach, i};
        }
      }
    }
    end_visit();
    return worst;
  }

private:
  static constexpr double kGap = kSteps / 4;

  /* The road straight across: its part in the tile, as distances to the left of its line. */
  struct Across {
    double s = 0;
    LevelPoint at, left;
    Part road;
  };
  struct Best {
    double reach = 0;
    int at = -1;
  };
  /* Reaches that differ by less than this are the same for a reader, in metres. */
  static constexpr double kSame = 0.005;

  Across across(double s) const
  {
    const LineSample line = frame_.at(s);
    Across out{s, {line.at.x / kSteps, line.at.y / kSteps}, {0 - line.ty, line.tx}, {HUGE_VAL, 0 - HUGE_VAL}};
    const auto add = [&](double t) {
      out.road.from = std::min(out.road.from, t / kSteps);
      out.road.to = std::max(out.road.to, t / kSteps);
    };
    for (const Border &border : c_.borders) {
      if (s >= border.enter && s <= border.leave) {
        add(border.offset.eval(s));
      }
    }
    /* and where the edge of the tile cuts it */
    for (const Vector<Cut> &end : c_.cuts) {
      for (const Cut &cut : end) {
        for (int i = 0; i + 1 < int(cut.points.size()); i++) {
          const CutPoint &a = cut.points[i], &b = cut.points[i + 1];
          if ((a.s <= s) != (b.s <= s)) {
            add(a.t + (b.t - a.t) * ((s - a.s) / (b.s - a.s)));
          }
        }
      }
    }
    return out;
  }
  static Part place_on(const Across &line, const Rectangle &place)
  {
    return inside(place, line.at, line.left, {0 - HUGE_VAL, HUGE_VAL});
  }
  static Part shared(const Across &line, const Part &place)
  {
    return {std::max(line.road.from, place.from), std::min(line.road.to, place.to)};
  }
  /* How far the road has to move to this side to be beside the place there. */
  static double reach_of(const Across &line, const Part &place, int side)
  {
    return side == kLeft ? place.to - line.road.from : line.road.to - place.from;
  }

  double nearest(const Rectangle &place) const
  {
    double best = HUGE_VAL, s = 0;
    for (const Across &line : lines_) {
      const double x = line.at.x - place.x, y = line.at.y - place.y;
      if (x * x + y * y < best) {
        best = x * x + y * y;
        s = line.s;
      }
    }
    return s;
  }

  /* The largest reach is at a corner of the place or in a bend, and so between two of the lines. */
  Covered refine(const LevelPlace &place, const Vector<Across> &lines, int at, int side) const
  {
    Across best = lines[at];
    double most = reach_of(best, place_on(best, place.area), side);
    double lo = lines[std::max(at - 1, 0)].s, hi = lines[std::min(at + 1, int(lines.size()) - 1)].s;
    for (int i = 0; i < 40; i++) {
      double reach[2];
      const double third = (hi - lo) / 3;
      for (int k = 0; k < 2; k++) {
        const Across line = across(k == 0 ? lo + third : hi - third);
        const Part all = place_on(line, place.area);
        reach[k] = shared(line, all).is_empty() ? 0 : reach_of(line, all, side);
        if (reach[k] > most) {
          most = reach[k];
          best = line;
        }
      }
      /* where both are empty, towards the best so far */
      const bool left = reach[0] != reach[1] ? reach[0] > reach[1] : best.s < (lo + hi) / 2;
      (left ? hi : lo) = left ? hi - third : lo + third;
    }
    /* a road beside a wall reaches equally far for a while: the middle of that */
    int first = at, last = at;
    const auto is_same = [&](int i) {
      if (i < 0 || i >= int(lines.size())) {
        return false;
      }
      const Part all = place_on(lines[i], place.area);
      return !shared(lines[i], all).is_empty() && reach_of(lines[i], all, side) > most - kSame;
    };
    while (is_same(first - 1)) {
      first--;
    }
    while (is_same(last + 1)) {
      last++;
    }
    if (last - first > 1) {
      best = across((lines[first].s + lines[last].s) / 2);
    }
    return {best.s, most, side, height_above(best, place)};
  }

  /* The surfaces are straight between two borders. */
  double height_above(const Across &line, const LevelPlace &place) const
  {
    const Part part = shared(line, place_on(line, place.area));
    double most = 0;
    for (int strip = 0; strip < c_.strips(); strip++) {
      const Border &a = c_.borders[strip], &b = c_.borders[strip + 1];
      const double t0 = a.offset.eval(line.s) / kSteps, t1 = b.offset.eval(line.s) / kSteps;
      const double z0 = a.height.eval(line.s) / kSteps, z1 = b.height.eval(line.s) / kSteps;
      const double from = std::max(t0, part.from), to = std::min(t1, part.to);
      if (!(from <= to) || !(t0 < t1)) {
        continue;
      }
      for (const double t : {from, to}) {
        const double up = z0 + (z1 - z0) * ((t - t0) / (t1 - t0)) - place.height;
        most = std::fabs(up) > std::fabs(most) ? up : most;
      }
    }
    return most;
  }

  const Corridor &c_;
  const RoadFrame frame_;
  Vector<Across> lines_;
};

} // namespace

/* ---- The op ---- */

static string describe(const Corridor &corridor, const LevelPlaces &places, const Vector<int> &order,
                       const Covered &worst, double distance)
{
  constexpr int kMostNames = 8;
  string out = "the road with its slopes covers a part of the level place ";
  places.append_name(out, order[0]);
  if (distance > 0) {
    append(out, ", or of the ");
    append_float(out, distance);
    append(out, " m around it that have to stay free");
  }
  append(out, ". At the distance ");
  append_metres(out, corridor.distance(worst.s));
  if (std::fabs(worst.up) < 0.005) {
    append(out, " it is as high as the place, but a road isn't level ground");
  }
  else {
    append(out, " it is up to ");
    append_metres(out, std::fabs(worst.up));
    append(out, worst.up < 0 ? " lower than the place" : " higher than the place");
  }
  append(out, ". If its slopes stay as wide as they are, it has to move ");
  /* rounded up, so that the road is beside the place after it */
  append_metres(out, std::max(std::ceil((worst.reach - kBeside) * 100), 1.0) / 100);
  append(out, " to the ");
  append(out, kSideNames[worst.side]);
  append(out, " there, seen along the road");
  const int others = int(order.size()) - 1;
  if (others > 0) {
    append(out, ". The same goes for ");
    const int named = std::min(others, kMostNames);
    for (int i = 1; i <= named; i++) {
      append(out, i == 1 ? "" : i == others ? " and " : ", ");
      places.append_name(out, order[i]);
    }
    if (others > named) {
      append(out, " and ");
      append_int(out, others - named);
      append(out, " more");
    }
  }
  return out;
}

void corridor_keep_clear(OpCall &call)
{
  constexpr int kCorridor = 0, kPlaces = 1, kDistance = 4;
  const Corridor &corridor = call.object<Corridor>(kCorridor);
  const double distance = call.number(kDistance);
  if (!(distance >= 0 && distance <= kMostDistance)) {
    string message = op_says(call) + "the distance is ";
    append_float(message, distance);
    append(message, " m, and only 0 to ");
    append_float(message, kMostDistance);
    append(message, " m can be kept free");
    return call.fail(std::move(message), kDistance);
  }
  LevelPlaces places;
  if (!read_places(call, kPlaces, nullptr, places)) {
    return;
  }
  for (LevelPlace &place : places.all) {
    place.area.half_length += distance;
    place.area.half_width += distance;
  }
  Vector<FootPoint> footprint;
  string why;
  if (places.all.size() > 0 && !find_footprint(corridor, footprint, why)) {
    return call.fail(op_says(call) + why, kCorridor);
  }
  Vector<int> covered;
  Vector<double> at;
  for (int i = 0; i < int(places.all.size()); i++) {
    double s = 0;
    if (covers(footprint, places.all[i].area, s)) {
      covered.append(i);
      at.append(s);
    }
  }
  if (covered.size() == 0) {
    return call.give(0, call.input(kCorridor).shared_object());
  }
  const CoverMeter meter(corridor);
  Vector<Covered> how;
  Vector<int> sorted;
  for (int i = 0; i < int(covered.size()); i++) {
    how.append(meter.measure(places.all[covered[i]], at[i]));
    sorted.append(i);
  }
  /* the worst first, and of equal ones the first by its id */
  std::sort(sorted.begin(), sorted.end(), [&](int a, int b) {
    return how[a].reach != how[b].reach ? how[a].reach > how[b].reach : places.comes_first(covered[a], covered[b]);
  });
  Vector<int> order;
  for (const int i : sorted) {
    order.append(covered[i]);
  }
  call.fail(op_says(call) + describe(corridor, places, order, how[sorted[0]], distance), kCorridor);
}

} // namespace ubertopo::road
