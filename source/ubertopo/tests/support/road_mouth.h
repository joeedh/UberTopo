#pragma once

/* For the tests of road.mouth (docs/plans/2026-12-30-drive-joins-road.md): graphs with a road and drives, and a check of
 * a mouth in a second way. That takes the road's line from SecondLine and searches in samples of it. */

#include "road_corridor.h"
#include "splitmix64.h"

#include "ubertopo/gen/road/mouth/mouth.h"

namespace ubertopo::test {

using litestl::test::SplitMix64;
using road::Mouth;

/** A curve: corners with bends and a profile, or a line of straight pieces if there are `points`. */
struct CurveOf {
  Turns turns;
  HeightsAt heights;
  PathPoints points;
  bool closed = false;
};
inline std::string add_curve(DefMaker &d, const CurveOf &c)
{
  if (!c.points.empty()) {
    return d.add("curve.polyline", {{"points", waypoint_list(c.points, line_table())}, {"closed", flag_value(c.closed)}});
  }
  const std::string flat = add_line(d, c.turns);
  return c.heights.empty() ? flat : add_heights(d, flat, c.heights);
}

/** A drive, and the numbers of its road.mouth. */
struct DriveOf {
  CurveOf line;
  double width = 5, radius = 4, radius_after = 0, depth = 3, apron_length = 5;
  std::string lane;
};
struct MouthCase {
  CurveOf road;
  LanesOf lanes = plain_lanes();
  std::vector<DriveOf> drives;
};

/** The nodes of all drives, one after another. Each road.mouth gets the lanes of the one before. */
inline std::vector<std::string> add_mouths(DefMaker &d, const std::string &road, const std::string &lanes,
                                           const std::vector<DriveOf> &drives)
{
  std::vector<std::string> out;
  std::string before = lanes;
  for (const DriveOf &drive : drives) {
    const std::string line = add_curve(d, drive.line);
    before = d.add("road.mouth", {{"lanes", before},
                                  {"road", road},
                                  {"drive", line},
                                  {"width", number(drive.width)},
                                  {"radius", number(drive.radius)},
                                  {"radius_after", number(drive.radius_after)},
                                  {"depth", number(drive.depth)},
                                  {"apron_length", number(drive.apron_length)},
                                  {"lane", text_value(drive.lane.c_str())}});
    out.push_back(before);
  }
  return out;
}

/** The outputs: 0 the road's line, 1 its lanes, and for each drive its line, the wider lanes, the mouth, the line up to
 * the edge and the line of the body. */
struct MouthBench : RoadBench {
  explicit MouthBench(const MouthCase &c)
  {
    DefMaker d(*table, "d1");
    const std::string road = add_curve(d, c.road), lanes = add_lanes(d, c.lanes);
    d.out("curve", road);
    d.out("lanes", lanes);
    std::string before = lanes;
    for (const DriveOf &drive : c.drives) {
      const std::string mouth = add_mouths(d, road, before, {drive})[0];
      d.out("curve", other_output(mouth, "line"));
      d.out("lanes", mouth);
      d.out("mouth", other_output(mouth, "mouth"));
      d.out("curve", other_output(mouth, "drive"));
      before = mouth;
    }
    use_defs(*this, {&d});
  }
  /** Before the first drive, with `drive` -1. */
  const Lanes &lanes(int drive = 0) const
  {
    return static_cast<const Lanes &>(*r.outputs[drive < 0 ? 1 : 3 + 4 * drive].object());
  }
  const Mouth &mouth(int drive = 0) const
  {
    return static_cast<const Mouth &>(*r.outputs[4 + 4 * drive].object());
  }
  const Path &line(int drive = 0) const
  {
    return path(2 + 4 * drive);
  }
  const Path &body_line(int drive = 0) const
  {
    return path(5 + 4 * drive);
  }
};

/* ---- The second way ---- */

/** The width of a lane at a distance along the road. */
inline double width_at(const road::Lane &lane, double distance)
{
  const auto &rows = lane.widths;
  int next = 0;
  while (next < int(rows.size()) && rows[next].distance <= distance) {
    next++;
  }
  if (next == 0 || next == int(rows.size())) {
    return rows[std::max(next - 1, 0)].width;
  }
  const road::LaneWidth &a = rows[next - 1], &b = rows[next];
  const double part = (distance - a.distance) / (b.distance - a.distance);
  return a.width + (b.width - a.width) * (3 * part * part - 2 * part * part * part);
}

/** A road's line with samples, and its heights. */
class SecondRoadLine {
public:
  SecondRoadLine(const Turns &turns, const Path &path) : line(turns), path_(path)
  {
    const int count = int(line.length / 0.1) + 1;
    for (int i = 0; i <= count; i++) {
      samples_.push_back(line.at(line.length * i / count));
    }
  }

  SecondLine line;

  int size() const
  {
    return int(samples_.size());
  }
  const Spot &sample(int i) const
  {
    return samples_[size_t(i)];
  }
  double distance(int i) const
  {
    return line.length * i / (size() - 1);
  }
  /** The nearest place on the line, at most 25 m from `near`: its distance, and the offset to the left of the line. */
  void locate(double x, double y, double near, double &s, double &t) const
  {
    int best = -1;
    double least = 1e30;
    for (int i = 0; i < size(); i++) {
      const double off = std::hypot(samples_[size_t(i)].x - x, samples_[size_t(i)].y - y);
      if (std::fabs(distance(i) - near) <= 25 && off < least) {
        least = off;
        best = i;
      }
    }
    double lo = std::max(distance(best) - 0.15, 0.0), hi = std::min(distance(best) + 0.15, line.length);
    const auto ahead = [&](double at) {
      const Spot p = line.at(at);
      return (x - p.x) * std::cos(p.angle) + (y - p.y) * std::sin(p.angle);
    };
    for (int i = 0; i < 45; i++) {
      const double middle = (lo + hi) / 2;
      (ahead(middle) > 0 ? lo : hi) = middle;
    }
    s = (lo + hi) / 2;
    const Spot p = line.at(s);
    t = (y - p.y) * std::cos(p.angle) - (x - p.x) * std::sin(p.angle);
  }
  /** Without a profile, this goes evenly from the first point to the last one. */
  double height(double s) const
  {
    const double from = path_.z(0), to = path_.z(path_.size() - 1);
    return path_.heights().empty() ? from + (to - from) * s / line.length : path_.heights().at(s);
  }

private:
  std::vector<Spot> samples_;
  const Path &path_;
};

/** Compares the result of one road.mouth with the lanes before it. Returns what is wrong, or nothing. */
inline std::string check_mouth_of(const SecondRoadLine &road, const Lanes &before, const DriveOf &drive, const Lanes &after,
                                  const Mouth &mouth, const Path &line, const Path &body)
{
  char text[200];
  const auto wrong = [&](const char *what, double value) {
    snprintf(text, sizeof text, "%s: %.9g", what, value);
    return std::string(text);
  };
  const PathPoints &points = drive.line.points;
  const PathPoint &a = points[points.size() - 2], &b = points.back();
  const double length = std::hypot(b.x - a.x, b.y - a.y), dx = (b.x - a.x) / length, dy = (b.y - a.y) / length;
  const auto along = [&](double x, double y) { return (x - a.x) * dx + (y - a.y) * dy; };
  const auto beside = [&](double x, double y) { return (y - a.y) * dx - (x - a.x) * dy; };

  /* where the road's line crosses the drive's, nearest to its end */
  double crossing = 1e30, near = 0;
  for (int i = 0; i + 1 < road.size(); i++) {
    const Spot &p = road.sample(i), &q = road.sample(i + 1);
    const double u = along(p.x, p.y);
    if ((beside(p.x, p.y) > 0) != (beside(q.x, q.y) > 0) && u > 0 && std::fabs(u - length) < std::fabs(crossing - length))
    {
      crossing = u;
      near = road.distance(i);
    }
  }
  const Spot met = road.line.at(near);
  const int side = std::cos(met.angle) * dy - std::sin(met.angle) * dx < 0 ? road::kLeft : road::kRight;
  if (mouth.side != side) {
    return "it is on the other side";
  }
  const double sign = road::sign_of(side);
  const auto &old = before.side[side], &now = after.side[side];
  int lane = -1;
  for (int i = 0; i < int(old.size()); i++) {
    if (drive.lane.empty() ? view(old[i].lane_class) == "lane" : drive.lane == view(old[i].key)) {
      lane = i;
    }
  }
  if (lane < 0 || view(mouth.lane) != view(old[lane].key)) {
    return "it is at another lane";
  }
  const auto edge_at = [&](double s) {
    double sum = 0;
    for (int i = 0; i <= lane; i++) {
      sum += width_at(now[i], s);
    }
    return sum;
  };
  /* the height of the lane's surface at a place */
  const auto surface = [&](double x, double y) {
    double s = 0, t = 0;
    road.locate(x, y, near, s, t);
    double z = road.height(s) + (sign * t - edge_at(s)) * now[lane].crossfall;
    for (int i = 0; i <= lane; i++) {
      z += width_at(now[i], s) * now[i].crossfall;
    }
    return z;
  };

  /* the points */
  if (mouth.width != drive.width || mouth.apron_length != drive.apron_length ||
      std::hypot(mouth.toward_x - dx, mouth.toward_y - dy) > 1e-12)
  {
    return "it has other numbers";
  }
  const int columns = int(mouth.edge.size()) - 1;
  double lo = 1e30, hi = -1e30, nearest = 1e30;
  for (int i = 0; i <= columns; i++) {
    const road::MouthPoint &p = mouth.edge[i];
    const double u = along(p.x, p.y), off = drive.width * (i * 2 - columns) / (2 * columns);
    if (std::fabs(beside(p.x, p.y) - off) > 1e-9) {
      return wrong("a point isn't at its place across the drive", beside(p.x, p.y) - off);
    }
    double s = 0, t = 0;
    road.locate(p.x, p.y, near, s, t);
    lo = std::min(lo, s);
    hi = std::max(hi, s);
    nearest = std::min(nearest, u);
    if (std::fabs(sign * t - edge_at(s)) > 1e-6) {
      return wrong("a point isn't on the edge", sign * t - edge_at(s));
    }
    if (std::fabs(width_at(now[lane], s) - width_at(old[lane], s) - drive.depth) > 1e-6) {
      return wrong("the lane isn't at its full width", s);
    }
    if (std::fabs(surface(p.x, p.y) - p.z) > 1e-6) {
      return wrong("a point has another height", surface(p.x, p.y) - p.z);
    }
    constexpr double kReach = 1e-3;
    const double rise_x = (surface(p.x + kReach, p.y) - surface(p.x - kReach, p.y)) / (2 * kReach),
                 rise_y = (surface(p.x, p.y + kReach) - surface(p.x, p.y - kReach)) / (2 * kReach);
    if (std::hypot(rise_x - p.rise_x, rise_y - p.rise_y) > 1e-4) {
      return wrong("a point has another slope", std::hypot(rise_x - p.rise_x, rise_y - p.rise_y));
    }
    if (i > 0 && std::hypot(p.x - mouth.edge[i - 1].x, p.y - mouth.edge[i - 1].y) > 0.5 + 1e-9) {
      return "two points are too far apart";
    }
    /* the drive doesn't meet the edge earlier */
    for (double back = 0.05; back < 3; back += 0.25) {
      road.locate(p.x - dx * back, p.y - dy * back, near, s, t);
      if (sign * t < edge_at(s)) {
        return wrong("the drive meets the edge earlier", back);
      }
    }
  }

  /* the widths of all lanes */
  const double radius_after = drive.radius_after > 0 ? drive.radius_after : drive.radius;
  for (int s = 0; s < road::kSides; s++) {
    if (before.side[s].size() != after.side[s].size()) {
      return "it has another number of lanes";
    }
    for (int i = 0; i < int(before.side[s].size()); i++) {
      const road::Lane &was = before.side[s][i], &is = after.side[s][i];
      const double full = i == lane ? width_at(was, lo) + drive.depth : 0.1;
      for (double at = -10; at < road.line.length + 10; at += 0.17) {
        double want = width_at(was, at);
        if (s == side && i >= lane) {
          const double out = at < lo ? (lo - at) / drive.radius : at > hi ? (at - hi) / radius_after : 0;
          const double part = std::min(out, 1.0);
          want = full + (want - full) * part * part * (3 - 2 * part);
        }
        /* a change can begin at a row up to 1 cm away */
        if (std::fabs(width_at(is, at) - want) > 0.03 + full * 0.03) {
          return wrong(("the lane " + std::string(view(is.key)) + " has another width").c_str(), at);
        }
      }
    }
  }

  /* the two lines */
  const double middle = along(mouth.middle().x, mouth.middle().y);
  if (middle - nearest + 0.5 > drive.apron_length + 1e-5 || middle - drive.apron_length < 0.01 - 1e-5) {
    return "the drive's body ends at a wrong place";
  }
  const int last = int(points.size()) - 1;
  for (const Path *p : {&line, &body}) {
    if (p->size() != last + 1 || p->key(last) != points.back().key || p->closed() || !p->heights().empty()) {
      return "a line has other points";
    }
    const double end = p == &line ? middle : middle - drive.apron_length, z = a.z + (b.z - a.z) * end / length;
    if (std::hypot(p->x(last) - a.x - dx * end, p->y(last) - a.y - dy * end) > 1e-9 || std::fabs(p->z(last) - z) > 1e-9) {
      return "a line ends at a wrong place";
    }
    for (int i = 0; i < last; i++) {
      if (p->x(i) != points[size_t(i)].x || p->y(i) != points[size_t(i)].y || p->z(i) != points[size_t(i)].z) {
        return "a line has another corner";
      }
    }
  }
  return "";
}
/** The same for all drives of a case that has run. */
inline std::string check_mouths(const MouthBench &b, const MouthCase &c)
{
  const SecondRoadLine road(c.road.turns, b.path(0));
  for (int i = 0; i < int(c.drives.size()); i++) {
    const std::string wrong =
        check_mouth_of(road, b.lanes(i - 1), c.drives[size_t(i)], b.lanes(i), b.mouth(i), b.line(i), b.body_line(i));
    if (!wrong.empty()) {
      return "drive " + std::to_string(i) + ": " + wrong;
    }
  }
  return "";
}

/* ---- Roads and drives ---- */

/** 300 m to the east along y = 0. It climbs by 10%, from 100 m on. */
inline CurveOf climbing_road()
{
  CurveOf road;
  road.turns = {{"a", -150, 0}, {"b", 150, 0}};
  road.heights = {{0, 100}, {300, 130}};
  return road;
}
/** A drive of straight pieces. */
inline DriveOf drive_of(const PathPoints &points)
{
  DriveOf drive;
  drive.line.points = points;
  return drive;
}
/** From the left at a right angle, to x = 12. */
inline MouthCase plain_mouth()
{
  MouthCase c;
  c.road = climbing_road();
  c.drives = {drive_of({{"gate", 12, 40, 118}, {"road", 12, 0, 114}})};
  return c;
}
/** A turn of 90 degrees to the left with a radius, and a drive to its middle. `lean` turns the drive's last piece, in
 * degrees. */
inline MouthCase mouth_in_bend(double radius, bool inside, double lean = 0)
{
  MouthCase c;
  c.road.turns = {{"a", -100, 0}, {"b", 0, 0, radius}, {"c", 0, 100}};
  const double length = SecondLine(c.road.turns).length;
  c.road.heights = {{0, 100}, {length / 2, 104}, {length, 101}};
  constexpr double kDegree = 3.14159265358979323846 / 180;
  /* the middle of the arc */
  const double at = radius * (std::sqrt(0.5) - 1), turn = (135 + (inside ? 0 : 180) + lean) * kDegree;
  const double x = at, y = 0 - at;
  c.drives = {drive_of({{"gate", x + 40 * std::cos(turn), y + 40 * std::sin(turn), 103}, {"road", x, y, 102}})};
  return c;
}

/** A number between two others, in 1000 steps. */
inline double random_between(SplitMix64 &random, double from, double to)
{
  return from + (to - from) * double(random.below(1001)) / 1000;
}
/** A road with one bend, and a drive to any place of it, from any side. Not all of them can be joined. */
inline MouthCase random_mouth(SplitMix64 &random)
{
  /* a number of its own for each value, as compilers evaluate the parts of an expression in different orders */
  const auto pick = [&random](double from, double to) { return random_between(random, from, to); };
  MouthCase c;
  const double sign = random.coin() ? 1 : -1;
  const double turn = sign * pick(0.3, 1.6), radius = random.coin() ? pick(10, 20) : pick(20, 70);
  const double transition = random.coin() ? radius * std::fabs(turn) * 0.4 : 0;
  c.road.turns = {{"a", -110, 0}, {"b", 0, 0, radius, transition}, {"c", 110 * std::cos(turn), 110 * std::sin(turn)}};
  const SecondLine line(c.road.turns);
  const double middle = pick(90, 110), last = pick(90, 110);
  if (random.coin()) {
    c.road.heights = {{0, 100}, {line.length / 2, middle}, {line.length, last}};
  }
  const double crossfall = pick(-0.06, 0.06), lane = pick(2, 4), shoulder = pick(0.2, 2);
  c.lanes = {{"l", road::kLeft, {{0, lane}}, crossfall},
             {"le", road::kLeft, {{0, shoulder}}, -0.04, "shoulder", "gravel"},
             {"r inner", road::kRight, {{0, 3}}, -0.01},
             {"r", road::kRight, {{0, lane}}, crossfall}};
  const Spot at = line.at(pick(15, line.length - 15));
  const double lean = random.coin() ? pick(-0.7, 0.7) : 0, away = pick(18, 45), end = pick(-3, 6);
  const double way = at.angle + (random.coin() ? 1 : -1) * std::acos(0.0) + lean, x = std::cos(way), y = std::sin(way);
  const double from = pick(97, 103), to = pick(97, 103);
  DriveOf drive = drive_of({{"far", at.x + x * away + 5, at.y + y * away + 30, 99},
                            {"gate", at.x + x * away, at.y + y * away, from},
                            {"road", at.x + x * end, at.y + y * end, to}});
  drive.width = pick(0.5, 8);
  drive.radius = pick(0.5, 6);
  drive.radius_after = random.coin() ? pick(0.5, 6) : 0;
  drive.depth = pick(0, 4);
  drive.apron_length = pick(2, 7);
  c.drives = {drive};
  return c;
}

} // namespace ubertopo::test
