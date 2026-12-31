/* Parts on the walls of random buildings, which place.twist and place.bend move with the same values as shape.twist and
 * shape.bend move the building (docs/plans/2026-12-29-graph-bending/stage-5-places.md, "Measured"): how far each part
 * is from its wall then, and how many degrees it is turned out of it.
 *
 *   test_shape_place_walls              all tests, with 60 buildings of each kind
 *   test_shape_place_walls --measure N  prints the largest and mean values for N buildings of each kind
 *
 * Also a house whose blank walls are divided into flush panels, which bring parts nearer to them
 * (docs/design/procedural-buildings.md, "Parts on twisted walls"). */

#include "support/shape_followers.h"
#include "support/shape_roofs.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::kStep;

namespace {

Vec operator-(const Vec &a, const Vec &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
Vec along(const Vec &a, const Vec &b, double t)
{
  return {a[0] + t * b[0], a[1] + t * b[1], a[2] + t * b[2]};
}
double dot(const Vec &a, const Vec &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Vec cross(const Vec &a, const Vec &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double size_of(const Vec &a)
{
  return std::sqrt(dot(a, a));
}
Vec unit(const Vec &a)
{
  return along({0, 0, 0}, a, 1 / size_of(a));
}
Vec place_of(const Shape &s, int point)
{
  const shape::StepPoint &p = (*s.places())[point];
  return {p.x * kStep, p.y * kStep, p.z * kStep};
}
Vec column_of(const Frame &f, int column)
{
  const FrameMatrix m = matrix_of(f);
  return {m.m[0][column], m.m[1][column], m.m[2][column]};
}

double distance_to_triangle(const Vec &p, const Vec &a, const Vec &b, const Vec &c, const Vec &normal)
{
  const std::pair<Vec, Vec> edges[] = {{a, b}, {b, c}, {c, a}};
  double nearest = 1e9;
  bool inside = true;
  for (const auto &[from, to] : edges) {
    const Vec edge = to - from;
    const double t = std::clamp(dot(p - from, edge) / dot(edge, edge), 0.0, 1.0);
    nearest = std::min(nearest, size_of(p - along(from, edge, t)));
    inside = inside && dot(cross(edge, p - from), normal) >= 0;
  }
  return inside ? std::fabs(dot(p - a, normal)) : nearest;
}

/* What was measured of some parts. */
struct Worst {
  double distance = 0, angle = 0, distances = 0, angles = 0;
  /* of the limit width * angle of a band / 4 */
  double of_limit = 0;
  int count = 0;

  void add(double d, double degrees, double limit)
  {
    distance = std::max(distance, d);
    angle = std::max(angle, degrees);
    of_limit = std::max(of_limit, d / limit);
    distances += d;
    angles += degrees;
    count++;
  }
};
/* By what kind of wall and where on it. */
using Report = std::map<std::string, Worst>;

enum class Kind { TwistedTower, BentTower, BentTerrace };

/* A building and what is done to it. The bend stays clear of its centre. */
Deform random_deform(ShapeRandom &r, Kind kind, double height)
{
  Deform t;
  t.bands = 1 + r.below(8);
  const double most = r.chance(0.3) ? 40 : 10, degrees = r.in(0.1, 1) * most * double(t.bands);
  if (kind == Kind::BentTerrace) {
    t.at = {-30, 0, 0};
    t.x = {0, 1, 0};
    t.z = {1, 0, 0};
    t.extent = 60;
  }
  else {
    t.z = {0, 0, 1};
    t.extent = height;
  }
  t.degrees = kind == Kind::TwistedTower ? degrees : std::min(degrees, 0.8 * t.extent / 16 / shape::kRadians);
  t.degrees *= r.chance(0.5) ? 1 : -1;
  return t;
}

void measure(Kind kind, uint64_t seed, Report &report)
{
  ShapeRandom r(seed);
  const int storeys = 1 + r.below(5);
  const double height = r.in(2.6, 4), width = r.in(4, 20), depth = r.in(4, 14);
  const double heading = r.chance(0.5) ? r.in(0, 6) : 0;
  const Outline outline = turned(r.chance(0.3) ? kEll : plan(width, depth), heading);
  const Deform t = random_deform(r, kind, height * storeys);
  const bool bends = kind != Kind::TwistedTower;
  DeformBench b(bends ? "shape.bend" : "shape.twist", building(outline, equal_storeys(storeys, height)), t);
  b.run_ok();
  const Shape &old = b.shape(0), &now = b.made();
  const shape::Bands bands = bands_of(t);
  const Vec x = column_of(bands.axis, 0), y = column_of(bands.axis, 1), z = column_of(bands.axis, 2);
  const double band = bands.length / bands.count;

  std::vector<Station> stations;
  std::vector<int> faces;
  std::vector<std::string> kinds;
  std::vector<double> widths; /* square to the axis in a twist, and along its x direction in a bend */
  for (int face = 0; face < old.faces().size(); face++) {
    const int loop = old.loops()->first_loop(face);
    if (old.face_class(face) != "wall" || old.loops()->size(loop) != 4) {
      continue;
    }
    const int *corners = old.loops()->points(loop);
    const Vec a = place_of(old, corners[0]), u = place_of(old, corners[1]) - a, v = place_of(old, corners[3]) - a;
    const Vec normal = unit(cross(u, v));
    /* walls that hold the direction of the axis stay flat in a bend */
    const double tilt = std::fabs(dot(normal, z));
    const std::string wall = tilt < 1e-3 ? "along the axis" : tilt > 0.999 ? "across the axis" : "at a slant";
    const double wide = bends ? std::fabs(dot(u, x)) + std::fabs(dot(v, x)) :
                                std::max(size_of(u - Vec{0, 0, u[2]}), size_of(v - Vec{0, 0, v[2]}));
    for (int i = 0; i < 6; i++) {
      const double pu = r.in(0.03, 0.97), pv = r.in(0.03, 0.97);
      Vec p = along(along(a, u, pu), v, pv);
      const double at = dot(p - t.at, z), cut = std::round(at / band) * band;
      bool on_cut = false;
      if (i < 3 && tilt < 0.999) {
        /* slide it in the wall to the nearest cut, if that is on the wall */
        const Vec up = std::fabs(dot(u, z)) > std::fabs(dot(v, z)) ? u : v;
        const Vec there = along(p, up, (cut - at) / dot(up, z));
        const double part = dot(there - a, up) / dot(up, up);
        on_cut = part > 0.001 && part < 0.999;
        p = on_cut ? there : p;
      }
      if (!on_cut && std::fabs(at - cut) < 0.002) {
        continue;
      }
      stations.push_back({int64_t(stations.size() + 1), {p[0], p[1], p[2]}, {normal[0], normal[1], normal[2]}});
      std::copy_n(unit(u).data(), 3, stations.back().z);
      faces.push_back(face);
      kinds.push_back(wall + (on_cut ? ", on a cut" : ", between"));
      widths.push_back(wide);
    }
  }
  FollowBench parts(bends, stations, t);
  parts.run_ok();
  const Placements moved = parts.placements(1);
  for (int row = 0; row < moved.size(); row++) {
    const Frame f = moved.frame(row);
    const Vec p = {f.at[0], f.at[1], f.at[2]};
    double nearest = 1e9, angle = 0, thinnest = 1;
    for (int face = 0; face < now.faces().size(); face++) {
      if ((*now.faces().draw_keys())[face] != (*old.faces().draw_keys())[faces[size_t(row)]]) {
        continue;
      }
      const int loop = now.loops()->first_loop(face);
      const int *corners = now.loops()->points(loop);
      for (int i = 1; i + 1 < now.loops()->size(loop); i++) {
        const Vec a = place_of(now, corners[0]), c = place_of(now, corners[i]), d = place_of(now, corners[i + 1]);
        const Vec normal = unit(cross(c - a, d - a));
        const double distance = distance_to_triangle(p, a, c, d, normal);
        if (distance < nearest) {
          nearest = distance;
          thinnest = size_of(cross(c - a, d - a)) / std::max({size_of(c - a), size_of(d - a), size_of(d - c)});
          angle = std::acos(std::clamp(dot(normal, column_of(f, 0)), -1.0, 1.0)) / shape::kRadians;
        }
      }
    }
    const double turn = std::fabs(t.degrees) / bands.count, limit = widths[size_t(row)] * turn * shape::kRadians / 4;
    /* a wall that runs askew to the bend's x and y also gets a little narrower along x: by the cosine of half a band */
    const double narrow = std::cos(turn * shape::kRadians / 2);
    const double shrunk = std::atan((1 - narrow) / (2 * std::sqrt(narrow))) / shape::kRadians + 1e-5;
    const std::string &where = kinds[size_t(row)];
    report[where].add(nearest, angle, limit + 0.0002);
    /* a corner is rounded by up to 0.1 mm, which turns a low piece of a wall more than a high one */
    const double rounded = 0.0002 / thinnest / shape::kRadians;
    const bool is_exact = where.ends_with("on a cut") || (bends && where == "along the axis, between");
    UT_CHECK(nearest < (is_exact ? 0.0002 : limit + 0.0002));
    if (bends && where == "along the axis, between") {
      UT_CHECK(angle < rounded + shrunk);
    }
    if (bends && where == "along the axis, on a cut") {
      UT_CHECK(angle < turn / 2 + rounded + shrunk);
    }
  }
}

void test_walls(int count, bool print)
{
  constexpr const char *kNames[] = {"twisted tower", "bent tower", "bent terrace"};
  for (const Kind kind : {Kind::TwistedTower, Kind::BentTower, Kind::BentTerrace}) {
    Report report;
    for (int i = 0; i < count; i++) {
      measure(kind, uint64_t(1000 * int(kind) + i), report);
    }
    UT_CHECK(report.size() >= 2);
    for (const auto &[where, w] : report) {
      if (print) {
        printf("%-14s %-26s %6d parts  %.4f m at most, %.4f in the mean, %.2f of the limit; %.2f and %.2f degrees\n",
               kNames[int(kind)], where.c_str(), w.count, w.distance, w.distances / w.count, w.of_limit, w.angle,
               w.angles / w.count);
      }
    }
  }
}

/* A leaning tower and a twisted one with a balcony at each floor, and a band for each storey: every balcony lies as its
 * floor does, and its door is in the wall. */
void test_balconies()
{
  constexpr int kStoreys = 8;
  const Make tower = building(plan(14, 10), equal_storeys(kStoreys, 3));
  for (const bool bends : {false, true}) {
    const Deform t = {bends ? 40.0 : 64.0, 24, kStoreys};
    std::vector<Station> stations;
    for (int floor = 0; floor < kStoreys; floor++) {
      stations.push_back({2 * floor + 1, {7, 1, 3.0 * floor}});
      stations.push_back({2 * floor + 2, {-2, 5, 3.0 * floor}, {0, 1, 0}});
    }
    DeformBench b(bends ? "shape.bend" : "shape.twist", tower, t);
    b.run_ok();
    FollowBench parts(bends, stations, t);
    parts.run_ok();
    const Placements moved = parts.placements(1);
    const Shape &made = b.made();
    int found = 0;
    for (int row = 0; row < moved.size(); row++) {
      const Frame f = moved.frame(row);
      for (int face = 0; face < made.faces().size(); face++) {
        const int loop = made.loops()->first_loop(face);
        const int *corners = made.loops()->points(loop);
        if (made.face_class(face) != "floor") {
          continue;
        }
        const Vec a = place_of(made, corners[0]), c = place_of(made, corners[1]), d = place_of(made, corners[2]);
        const Vec p = {f.at[0], f.at[1], f.at[2]}, up = column_of(f, 2);
        if (std::fabs(dot(p - a, up)) < 0.0002 && std::fabs(dot(c - a, up)) < 0.0002 &&
            std::fabs(dot(d - a, up)) < 0.0002)
        {
          found++;
          /* its x direction is square to one side of the floor, and the part stands on that side */
          bool on_side = false;
          const Vec out = column_of(f, 0);
          for (int i = 0; i < made.loops()->size(loop); i++) {
            const Vec from = place_of(made, corners[i]);
            const Vec to = place_of(made, corners[(i + 1) % made.loops()->size(loop)]);
            on_side = on_side || (std::fabs(dot(p - from, out)) < 0.0002 && std::fabs(dot(p - to, out)) < 0.0002);
          }
          UT_CHECK(on_side);
        }
      }
    }
    UT_CHECK(found >= 2 * (kStoreys - 1));
  }
}

/* One size of openings, and their class. */
struct Grid {
  double spacing, margin, width, height, sill, depth;
  const char *name;
};
constexpr Grid kWindows = {2.5, 0.5, 1.2, 1.4, 0.9, 0.15, "window"};
/* as the guide has them, for storeys of 3 m */
constexpr Grid kPanels = {3, 0, 1.5, 2.9, 0.05, 0, "wall"};

/* Cuts them into the walls that start at a corner of the outline, in all storeys. */
std::string cut_side(DefMaker &d, const std::string &shape, const char *corner, const Grid &g)
{
  const std::string walls = add_filter(d, d.add("shape.faces", {{"shape", shape}}), "class", "wall");
  std::string rows = d.add("layout.grid", {{"walls", add_filter(d, walls, "corner", corner)},
                                           {"spacing", number(g.spacing)},
                                           {"margin", number(g.margin)},
                                           {"width", number(g.width)},
                                           {"height", number(g.height)},
                                           {"sill", number(g.sill)}});
  rows = set_column(d, rows, "class", d.add("column.text", {{"rows", rows}, {"text", text_value(g.name)}}));
  return d.add("face.openings", {{"shape", shape}, {"openings", rows}, {"depth", number(g.depth)}});
}

/* How many faces of a class the shape had before it was cut into bands: their pieces have the same draw key. */
int count_whole(const Shape &s, std::string_view name)
{
  std::set<Hash128> keys;
  for (int face = 0; face < s.faces().size(); face++) {
    if (s.face_class(face) == name) {
      keys.insert((*s.faces().draw_keys())[face]);
    }
  }
  return int(keys.size());
}

/* How far a part is from the walls, along its own x direction. */
double gap_to_walls(const Shape &s, const Frame &part)
{
  const Vec p = {part.at[0], part.at[1], part.at[2]}, out = column_of(part, 0);
  double gap = 1e9;
  for (int face = 0; face < s.faces().size(); face++) {
    const int loop = s.loops()->first_loop(face);
    const int *corners = s.loops()->points(loop);
    for (int i = 1; s.face_class(face) == "wall" && i + 1 < s.loops()->size(loop); i++) {
      const Vec a = place_of(s, corners[0]), b = place_of(s, corners[i]), c = place_of(s, corners[i + 1]);
      const Vec normal = unit(cross(b - a, c - a));
      if (dot(normal, out) < 0.5) {
        continue;
      }
      const double ahead = dot(a - p, normal) / dot(out, normal);
      if (distance_to_triangle(along(p, out, ahead), a, b, c, normal) < 0.0005) {
        gap = std::min(gap, std::fabs(ahead));
      }
    }
  }
  return gap;
}

/* The greatest gap at the blank walls, 8 m wide, of a house with two gables above them and windows in the other two
 * walls. It has 2 storeys and turns by 10 degrees in each. */
double gap_at_blank_walls(bool panels)
{
  const Make house = [=](DefMaker &d) {
    std::string shape = add_building(d, {plan(12, 8), equal_storeys(2, 3)});
    for (const char *corner : {"a", "c"}) {
      shape = cut_side(d, shape, corner, kWindows);
    }
    for (const char *corner : {"b", "d"}) {
      shape = panels ? cut_side(d, shape, corner, kPanels) : shape;
    }
    return add_roof(d, shape, kGable, 0.75);
  };
  const Deform t = {20, 6, 2};
  DeformBench b("shape.twist", house, t, true); /* with the full check */
  b.run_ok();
  UT_CHECK(count_whole(b.made(), "gable") == 2);
  UT_CHECK(count_whole(b.made(), "window") == 16);

  std::vector<Station> stations;
  for (const double side : {-1.0, 1.0}) {
    for (int across = 0; across <= 40; across++) {
      for (int up = 1; up < 40; up++) {
        const Vec at = {6 * side, 3.96 * (across / 20.0 - 1), 6 * up / 40.0};
        stations.push_back({int64_t(stations.size() + 1), {at[0], at[1], at[2]}, {side, 0, 0}});
      }
    }
  }
  FollowBench parts(false, stations, t);
  parts.run_ok();
  const Placements moved = parts.placements(1);
  double most = 0;
  for (int row = 0; row < moved.size(); row++) {
    most = std::max(most, gap_to_walls(b.made(), moved.frame(row)));
  }
  return most;
}

void test_panels(bool print)
{
  const double plain = gap_at_blank_walls(false), panels = gap_at_blank_walls(true);
  if (print) {
    printf("blank walls of 8 m: %.4f m at most, %.4f with flush panels\n", plain, panels);
  }
  UT_CHECK(panels < 0.12);
  UT_CHECK(plain > 0.3); /* so the panels are what helps */
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--measure")) {
    test_walls(atoi(argv[2]), true);
    test_panels(true);
    return ut_test_end();
  }
  test_walls(60, false);
  test_balconies();
  test_panels(false);
  return ut_test_end();
}
