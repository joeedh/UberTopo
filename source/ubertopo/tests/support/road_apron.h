#pragma once

/* For the tests of terrain.level_mouth and corridor.apron (docs/plans/2026-12-30-drive-joins-road.md, stage 2): a graph
 * with a road, its ground and drives that join it, and the results of both ops in a second way.
 * road_apron_lie.h measures how the drawn piece lies in the drawn ground. */

#include "ground_level.h"
#include "placed_road.h"
#include "road_mouth.h"

#include "ubertopo/shape/profile/section.h"

#include <functional>
#include <map>
#include <optional>
#include <set>

namespace ubertopo::test {

/** A road on some ground, with drives. ground.follow makes the heights of the road, so `road.heights` isn't used, and
 * the heights of the drives aren't either. */
struct ApronCase {
  MouthCase mouth;
  std::function<double(double, double)> ground = [](double, double) { return 100.0; };
  double spacing = 2;
  /** The samples go so far to each side. The outer 20 m are the margin of the tile. */
  double half = 120;
  /** The bed of the road, how far the road is above it, and how far the drive is above its own bed. */
  double bed = 8, road_above = 0.12, drive_above = 0.1;
  /** Of terrain.level_mouth. Without `shaped` there is no such node. */
  double below = 0.15;
  bool shaped = true;
  /** Of corridor.apron. */
  double thickness = 0.4;
  std::string material = "asphalt";
  /** Mistakes: another line for both ops, other lanes for corridor.fit, and a road that is higher there. */
  std::optional<CurveOf> other_line;
  std::optional<LanesOf> other_lanes;
  double other_height = 0;
  /** Of corridor.fit, if it gets any. */
  std::optional<GapsOf> gaps;
};

inline Value enum_of(const char *type, int item)
{
  Value out;
  out.type = line_table().find_type(type);
  out.i = item;
  return out;
}
/** The body of a drive: a slab of 0.4 m. */
inline std::string add_drive_body(DefMaker &d, const std::string &line, double width)
{
  const TypeId type = line_table().find_type(shape::kSectionCornerType);
  ListBuilder b(line_table().type(type)->list);
  const double half = width / 2, corners[4][2] = {{-half, -0.4}, {half, -0.4}, {half, 0}, {-half, 0}};
  for (int i = 0; i < 4; i++) {
    const char key[2] = {char('a' + i), 0};
    const Value v[4] = {text_value(key), number(corners[i][0]), number(corners[i][1]), text_value("side")};
    b.append(v);
  }
  const std::string section = d.add("section.make", {{"corners", list_value(type, b.finish())}});
  return d.add("sweep", {{"section", section}, {"curve", line}, {"material", text_value("asphalt")}});
}
inline std::string add_drape(DefMaker &d, const std::string &terrain, const std::string &line, double step,
                             double above)
{
  return d.add("ground.drape",
               {{"terrain", terrain}, {"curve", line}, {"step", number(step)}, {"above", number(above)}});
}
inline std::string add_bed(DefMaker &d, const std::string &terrain, const std::string &line, double width, double above)
{
  return d.add("terrain.level_along", {{"terrain", terrain},
                                       {"curve", line},
                                       {"width", number(width)},
                                       {"slope", number(0.5)},
                                       {"above", number(above)}});
}

/** The outputs: 0 the ground with the road, 1 the corridor, 2 the ground before the first terrain.level_mouth, and for
 * each drive its mouth, the line of its body, the ground after its terrain.level_mouth, the piece as a shape and as a
 * body, and the body of the drive. */
struct ApronBench : RoadBench {
  explicit ApronBench(const ApronCase &c)
  {
    DefMaker d(*table, "d1");
    const int count = int(2 * c.half / c.spacing) + 1;
    const Heights heights(count, count, [&](int row, int column) {
      return c.ground(column * c.spacing - c.half, row * c.spacing - c.half);
    });
    const std::string terrain = d.add("terrain.grid", {{"heights", heights_value(heights, *table)},
                                                       {"spacing", number(c.spacing)},
                                                       {"margin", whole(int64_t(20 / c.spacing))}});
    const std::string flat = add_line(d, c.mouth.road.turns);
    const auto follow = [&](double above) {
      return d.add("ground.follow",
                   {{"terrain", terrain}, {"curve", flat}, {"spacing", number(50)}, {"above", number(above)}});
    };
    const std::string road = follow(c.road_above);
    const std::string road_bed = add_bed(d, terrain, road, c.bed, c.road_above);
    std::string lanes = add_lanes(d, c.mouth.lanes), ground = road_bed;
    std::vector<std::string> mouths, lines;
    for (const DriveOf &drive : c.mouth.drives) {
      lanes = add_mouths(d, road, lanes, {drive})[0];
      mouths.push_back(other_output(lanes, "mouth"));
      const std::string line = add_drape(d, road_bed, other_output(lanes, "line"), 2, 0);
      lines.push_back(other_output(lanes, "drive"));
      ground = add_bed(d, ground, line, drive.width, 0);
    }
    const std::string beds = ground;
    std::vector<std::string> grounds;
    for (size_t i = 0; i < mouths.size(); i++) {
      lines[i] = c.other_line ? add_curve(d, *c.other_line) : add_drape(d, beds, lines[i], 1, c.drive_above);
      if (c.shaped) {
        ground = d.add("terrain.level_mouth",
                       {{"terrain", ground}, {"mouth", mouths[i]}, {"drive", lines[i]}, {"below", number(c.below)}});
      }
      grounds.push_back(ground);
    }
    const std::string fit_road = c.other_height == 0 ? road : follow(c.road_above + c.other_height);
    const std::string fit_lanes = c.other_lanes ? add_lanes(d, *c.other_lanes) : lanes;
    FitOptions fit;
    fit.gaps = c.gaps;
    const std::string corridor = add_fit(d, ground, fit_road, fit_lanes, fit);
    GroundOptions tile;
    tile.block = 5;
    const std::string body = add_ground(d, ground, tile);
    const std::string placed = add_place(d, body, corridor);
    d.out("body", placed);
    d.out("corridor", corridor);
    d.out("terrain", beds);
    for (size_t i = 0; i < mouths.size(); i++) {
      const std::string piece = d.add("corridor.apron", {{"corridor", corridor},
                                                         {"mouth", mouths[i]},
                                                         {"drive", lines[i]},
                                                         {"thickness", number(c.thickness)},
                                                         {"material", text_value(c.material.c_str())}});
      const std::string piece_body = add_solid(d, piece, true);
      const std::string drive = add_drive_body(d, lines[i], c.mouth.drives[i].width);
      const std::string drive_body = add_solid(d, drive, false);
      d.out("mouth", mouths[i]);
      d.out("curve", lines[i]);
      d.out("terrain", grounds[i]);
      d.out("shape", piece);
      d.out("body", piece_body);
      d.out("body", drive_body);
    }
    use_defs(*this, {&d});
  }

  const Corridor &corridor() const
  {
    return of<Corridor>(1);
  }
  const Terrain &beds() const
  {
    return of<Terrain>(2);
  }
  const Mouth &mouth(int drive = 0) const
  {
    return of<Mouth>(3 + 6 * drive);
  }
  const Path &line(int drive = 0) const
  {
    return of<Path>(4 + 6 * drive);
  }
  const Terrain &ground(int drive = 0) const
  {
    return of<Terrain>(5 + 6 * drive);
  }
  const Shape &piece(int drive = 0) const
  {
    return of<Shape>(6 + 6 * drive);
  }
  ObjectPtr piece_body(int drive = 0) const
  {
    return r.outputs[7 + 6 * drive].shared_object();
  }
  ObjectPtr drive_body(int drive = 0) const
  {
    return r.outputs[8 + 6 * drive].shared_object();
  }
  ObjectPtr tile() const
  {
    return r.outputs[0].shared_object();
  }

private:
  template <typename T> const T &of(int output) const
  {
    return static_cast<const T &>(*r.outputs[output].object());
  }
  static std::string add_solid(DefMaker &d, const std::string &shape, bool full)
  {
    return d.add("body.finish",
                 {{"shape", shape}, {"inside", enum_of("occupancy", 1)}, {"check", check_value(full)}});
  }
};

/* ---- The surface in a second way ---- */

/** The closing piece from a mouth and the line of the drive's body. `u` goes from the end of the body towards the road,
 * and `off` to the left. */
class SecondSurface {
public:
  SecondSurface(const Mouth &mouth, const Path &line) : mouth_(mouth), line_(line), end_(line.size() - 1) {}

  void locate(double x, double y, double &off, double &u) const
  {
    const double dx = x - line_.x(end_), dy = y - line_.y(end_);
    u = dx * mouth_.toward_x + dy * mouth_.toward_y;
    off = dy * mouth_.toward_x - dx * mouth_.toward_y;
  }
  std::array<double, 2> place(double off, double u) const
  {
    return {line_.x(end_) + mouth_.toward_x * u - mouth_.toward_y * off,
            line_.y(end_) + mouth_.toward_y * u + mouth_.toward_x * off};
  }
  double half_width() const
  {
    return mouth_.width / 2;
  }
  double edge(double off) const
  {
    return on_edge(off)[0];
  }
  double height(double off, double u) const
  {
    const auto [length, z, grade] = on_edge(off);
    if (u > length) {
      return z + grade * (u - length);
    }
    const double start = line_.z(end_), first = drive_grade();
    if (u < 0) {
      return start + first * u;
    }
    /* the four polynomials of Hermite */
    const double t = u / length, r = 1 - t;
    return start * (1 + 2 * t) * r * r + first * length * t * r * r + z * t * t * (3 - 2 * t) -
           grade * length * t * t * r;
  }
  /** The upper side of the piece. It is up to 8 mm higher than the surface, and goes under the lane behind the edge. */
  double top(double off, double u) const
  {
    const double t = u / edge(off);
    return u > edge(off) ? height(off, u) + std::lerp(0.008, -0.02, (u - edge(off)) / 0.05) :
                           height(off, u) + 0.008 * (3 * t * t - 2 * t * t * t);
  }
  /** The surface that the ground has to follow. It is wider than the piece. */
  double around(double x, double y) const
  {
    double off = 0, u = 0;
    locate(x, y, off, u);
    if (u < 0) {
      return beside_line(x, y);
    }
    const double inner = std::clamp(off, -half_width(), half_width());
    const road::MouthPoint &p = mouth_.edge[off > 0 ? int(mouth_.edge.size()) - 1 : 0];
    const double across = p.rise_y * mouth_.toward_x - p.rise_x * mouth_.toward_y;
    const double t = std::min(u / edge(inner), 1.0);
    return height(inner, u) + (off - inner) * across * (3 * t * t - 2 * t * t * t);
  }

private:
  double drive_grade() const
  {
    const double length = std::hypot(line_.x(end_) - line_.x(end_ - 1), line_.y(end_) - line_.y(end_ - 1));
    return (line_.z(end_) - line_.z(end_ - 1)) / length;
  }
  /* distance, height and grade */
  std::array<double, 3> on_edge(double off) const
  {
    const auto at = [&](int i) {
      const road::MouthPoint &p = mouth_.edge[i];
      double o = 0, u = 0;
      locate(p.x, p.y, o, u);
      return std::array<double, 4>{o, u, p.z, p.rise_x * mouth_.toward_x + p.rise_y * mouth_.toward_y};
    };
    int i = 1;
    while (i + 1 < int(mouth_.edge.size()) && at(i)[0] < off) {
      i++;
    }
    const auto a = at(i - 1), b = at(i);
    const double part = std::clamp((off - a[0]) / (b[0] - a[0]), 0.0, 1.0);
    return {std::lerp(a[1], b[1], part), std::lerp(a[2], b[2], part), std::lerp(a[3], b[3], part)};
  }
  /* the height of the nearest place of the line */
  double beside_line(double x, double y) const
  {
    double least = 1e30, z = 0;
    for (int i = 0; i < end_; i++) {
      const double dx = line_.x(i + 1) - line_.x(i), dy = line_.y(i + 1) - line_.y(i);
      const double part =
          std::clamp(((x - line_.x(i)) * dx + (y - line_.y(i)) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
      const double away = std::hypot(line_.x(i) + dx * part - x, line_.y(i) + dy * part - y);
      if (away < least) {
        least = away;
        z = std::lerp(line_.z(i), line_.z(i + 1), part);
      }
    }
    return z;
  }

  const Mouth &mouth_;
  const Path &line_;
  const int end_;
};

/* ---- Both ops against that surface ---- */

/** What is wrong with the net of a piece of @p rows visible rows, or "". */
inline std::string wrong_net(const ApronBench &b, int rows, double thickness, int drive = 0)
{
  const SecondSurface s(b.mouth(drive), b.line(drive));
  const Shape &piece = b.piece(drive);
  const int columns = int(b.mouth(drive).edge.size()) - 1;
  const double half = s.half_width();
  std::string wrong;
  /* where every point has to be: the top first, then the bottom, row by row */
  std::vector<shape::StepPoint> wanted;
  for (const double lower : {0.0, thickness}) {
    for (int row = 0; row <= rows + 1; row++) {
      for (int column = 0; column <= columns; column++) {
        const double off = -half + 2 * half * column / columns;
        const double u = row > rows ? s.edge(off) + 0.05 : s.edge(off) * row / rows;
        const double z = s.top(off, u) - lower;
        const auto p = s.place(off, u);
        const auto steps = [](double v) { return int32_t(std::lround(v / shape::kStep)); };
        wanted.push_back({steps(p[0]), steps(p[1]), steps(z)});
      }
    }
  }
  const auto near_to = [](int32_t a, int32_t b) { return std::abs(a - b) <= 1; };
  std::vector<int> number; /* of the wanted one, for each point */
  for (int i = 0; i < piece.places()->size(); i++) {
    const shape::StepPoint &p = (*piece.places())[i];
    int found = -1;
    for (int k = 0; k < int(wanted.size()) && found < 0; k++) {
      const shape::StepPoint &w = wanted[size_t(k)];
      found = near_to(p.x, w.x) && near_to(p.y, w.y) && near_to(p.z, w.z) ? k : -1;
    }
    if (found < 0) {
      return "point " + std::to_string(i) + " isn't where it has to be";
    }
    number.push_back(found);
  }
  if (std::set<int>(number.begin(), number.end()).size() != wanted.size() || number.size() != wanted.size()) {
    return "wrong number of points: " + std::to_string(number.size());
  }
  /* each face by its corners: whether it is on the top, its class and its number */
  const int layer = (rows + 2) * (columns + 1);
  std::map<std::string, int> count;
  for (int f = 0; f < piece.faces().size(); f++) {
    const int loop = piece.loops()->first_loop(f);
    if (piece.loops()->loops_of(f) != 1 || piece.loops()->size(loop) != 4) {
      return "face " + std::to_string(f) + " hasn't four corners";
    }
    int tops = 0, least_row = rows + 1;
    for (int k = 0; k < 4; k++) {
      const int at = number[size_t(piece.loops()->points(loop)[k])];
      tops += at < layer;
      least_row = std::min(least_row, at % layer / (columns + 1));
    }
    const std::string kind = tops == 4 ? "top" : tops == 0 ? "bottom" : "side";
    if (piece.face_class(f) != kind || piece.number(f) != least_row || piece.material(f) != piece.material(0)) {
      wrong = "face " + std::to_string(f) + " has a wrong class, number or material";
    }
    count[kind]++;
  }
  const int faces = (rows + 1) * columns;
  if (count["top"] != faces || count["bottom"] != faces || count["side"] != 2 * (rows + 1) + 2 * columns) {
    wrong = "wrong number of faces";
  }
  return wrong;
}

/** What is wrong with the ground that terrain.level_mouth made of @p before, or "". Every sample is compared with every
 * one that the piece touches, and those come from cutting one polygon with another. Not for a piece whose side is exactly
 * two samples from a sample (12 m wide, with samples 2 m apart): there rounding decides whether that sample counts. */
inline std::string wrong_ground(const ApronBench &b, const Terrain &before, double below, int drive = 0)
{
  constexpr double kNear = 2e-4; /* more than a step */
  const SecondSurface s(b.mouth(drive), b.line(drive));
  const Terrain &after = b.ground(drive);
  const double spacing = before.spacing();
  const auto x = [&](int i) { return (i % before.columns() - (before.columns() - 1) / 2.0) * spacing; };
  const auto y = [&](int i) { return (i / before.columns() - (before.rows() - 1) / 2.0) * spacing; };
  const auto height = [](const Terrain &t, int i) { return t.field().z[i] / terrain::kSteps; };
  struct Fixed {
    double x, y, z;
  };
  std::vector<Fixed> fixed;
  std::vector<bool> is_fixed, unclear;
  const int columns = int(b.mouth(drive).edge.size()) - 1, count = before.rows() * before.columns();
  const double width = 2 * s.half_width() / columns;
  for (int i = 0; i < count; i++) {
    double most = 0;
    for (int c = 0; c < columns; c++) {
      const double off = -s.half_width() + (c + 0.5) * width;
      const double length = std::max(s.edge(off - width / 2), s.edge(off + width / 2));
      const auto middle = s.place(off, length / 2);
      LevelPlace column;
      column.x = middle[0];
      column.y = middle[1];
      column.width = length;
      column.depth = width;
      column.direction = std::atan2(b.mouth(drive).toward_y, b.mouth(drive).toward_x) * 180 / 3.14159265358979323846;
      if (std::hypot(column.x - x(i), column.y - y(i)) < 3 * spacing + length) {
        most = std::max(most, overlap_of(column, x(i), y(i), 2 * spacing));
      }
    }
    is_fixed.push_back(most > 1e-9);
    unclear.push_back(most > 0 && most < 1e-6);
    if (is_fixed.back()) {
      fixed.push_back({x(i), y(i), s.around(x(i), y(i)) - below});
    }
  }
  double slope = 0.5;
  for (const Fixed &p : fixed) {
    for (const Fixed &q : fixed) {
      const double away = std::hypot(p.x - q.x, p.y - q.y);
      slope = away > 0 ? std::max(slope, std::fabs(p.z - q.z) / away) : slope;
    }
  }
  int moved = 0;
  for (int i = 0; i < count; i++) {
    double low = -HUGE_VAL, high = HUGE_VAL;
    for (const Fixed &p : fixed) {
      const double way = slope * std::hypot(p.x - x(i), p.y - y(i));
      low = std::max(low, p.z - way);
      high = std::min(high, p.z + way);
    }
    const double old = height(before, i), wanted = std::min(std::max(old, low), high), got = height(after, i);
    if (!unclear[size_t(i)] && !(std::fabs(got - wanted) <= kNear)) {
      return "the sample at " + std::to_string(x(i)) + ", " + std::to_string(y(i)) + " is at " + std::to_string(got) +
             " and not at " + std::to_string(wanted);
    }
    moved += after.field().z[i] != before.field().z[i];
  }
  return fixed.empty() || moved == 0 || moved == count ? "nothing or everything moved" : "";
}

/* ---- Roads and drives ---- */

/** A road of 400 m to the east along y = 0 that climbs with `grade`. The drive comes from the left, or the right, at an
 * angle to it in degrees. */
inline ApronCase straight_apron(double grade, double angle = 90, bool left = true)
{
  ApronCase c;
  c.ground = [=](double x, double) { return 100 + grade * x; };
  c.mouth.road.turns = {{"a", -200, 0}, {"b", 200, 0}};
  const double turn = angle * 3.14159265358979323846 / 180, side = left ? 1 : -1;
  c.mouth.drives = {drive_of({{"gate", 42 * std::cos(turn), side * 42 * std::sin(turn)}, {"road", 0, 0}})};
  return c;
}
/** A turn of 60 degrees to the left with a radius, and a drive to its middle at a right angle. */
inline ApronCase bent_apron(double radius, bool inside, double grade)
{
  ApronCase c;
  const double half = 3.14159265358979323846 / 6, x = std::cos(half), y = std::sin(half);
  c.mouth.road.turns = {{"a", -200, 0}, {"b", 0, 0, radius}, {"c", 200 * std::cos(2 * half), 200 * std::sin(2 * half)}};
  c.ground = [=](double px, double py) { return 100 + grade * (px * x + py * y); };
  /* the middle of the bend is at (-y, x) times this */
  const double middle = radius * (1 / x - 1), from = middle + (inside ? 38 : -38);
  c.mouth.drives = {drive_of({{"gate", -y * from, x * from}, {"road", -y * middle, x * middle}})};
  return c;
}

/** Two cases for hashes. No number of them comes from libm. The first has a drive on each side. */
inline std::vector<ApronCase> exact_aprons()
{
  std::vector<ApronCase> out(2);
  out[0].ground = [](double x, double y) { return 100 + 0.1 * x + 0.03 * y; };
  out[0].mouth.road.turns = {{"a", -200, 0}, {"b", 200, 0}};
  out[0].mouth.drives = {drive_of({{"gate", 0, 40}, {"road", 0, 0}}), drive_of({{"gate", 50, -40}, {"road", 30, 0}})};
  out[1].ground = [](double x, double y) { return 100 - 0.05 * x + 0.05 * y; };
  out[1].mouth.road.turns = {{"a", -200, 0}, {"b", 0, 0, 30, 10}, {"c", 200, 200}};
  out[1].mouth.drives = {drive_of({{"gate", -35, 40}, {"road", -25, 0}})};
  return out;
}

} // namespace ubertopo::test
