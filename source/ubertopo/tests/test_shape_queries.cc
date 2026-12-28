/* shape/scatter: query.inside and query.distance (docs/plans/2026-12-27-vegetation-stand/ops.md, "Queries").
 *
 *   test_shape_queries --hashes   prints the hashes that every compiler has to give, after a change
 *   test_shape_queries --times    measures the two ops with 58,000 points */

#include "support/query_points.h"

#include "ubertopo/shape/scatter/level_distance.h"
#include "ubertopo/shape/scatter/nearest_line.h"
#include "ubertopo/shape/scatter/query_ops.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using shape::LevelLine;
using shape::LevelPoint;
using shape::NearestLine;

namespace {

using Random = litestl::test::SplitMix64;

/* What query.distance measures from. Empty things aren't given. */
struct From {
  Turns road;
  PathPoints path;
  bool closed = false;
  Corners area;
  Places places;
  bool has_places = false;
  double farthest = 1000;
};

std::string add_distance(DefMaker &d, const std::string &points, const From &f)
{
  std::map<std::string, test::From> given = {{"points", points}, {"farthest", number(f.farthest)}};
  const auto give = [&](const char *name, bool is_given, const std::function<std::string()> &add) {
    given.emplace(name, is_given ? add() : "none");
  };
  give("curve", !f.road.empty() || !f.path.empty(), [&] {
    return !f.road.empty() ? add_line(d, f.road) :
                             d.add("curve.polyline",
                                   {{"points", waypoint_list(f.path, query_table())}, {"closed", flag_value(f.closed)}});
  });
  give("area", !f.area.empty(), [&] { return add_area(d, f.area); });
  give("places", !f.places.empty() || f.has_places, [&] { return add_places(d, f.places, -7); });
  return d.add("query.distance", given);
}
QueryBench distance_bench(const Places &points, const From &f, const std::vector<int> &order = {})
{
  return QueryBench([&](DefMaker &d) { return add_distance(d, add_places(d, points, 3, order), f); });
}
std::vector<double> distances(const Places &points, const From &f, const std::vector<int> &order = {})
{
  return distance_bench(points, f, order).numbers();
}
std::vector<bool> inside(const Places &points, const Corners &area, const std::vector<int> &order = {})
{
  return QueryBench([&](DefMaker &d) {
           return d.add("query.inside", {{"points", add_places(d, points, 3, order)}, {"area", add_area(d, area)}});
         })
      .flags();
}

/* ---- In an area ---- */

/* sample.lattice gives the same points for a large area and for one in it, which are the ones that lie in that. */
void test_like_lattice()
{
  Random random(11);
  for (const double far : {0.0, 4096.0, 500000.0, 60000000.0}) {
    for (int round = 0; round < 6; round++) {
      const double x = far + random.unit() * 40 - 20, y = -far + random.unit() * 40 - 20;
      const int corners = int(6 + 2 * random.below(150));
      const Corners area = star(x, y, 15 + 60 * random.unit(), corners, 7 * random.unit(), round % 3 != 0);
      RoadBench b;
      b.table = &query_table();
      DefMaker d(*b.table, "d1");
      const std::string profile = add_area(d, area);
      const auto lattice = [&](const std::string &of) {
        return d.add("sample.lattice", {{"area", of}, {"spacing", number(2)}, {"seed", whole(round)}});
      };
      const std::string all = lattice(add_area(d, box(far - 100, -far - 100, far + 100, -far + 100)));
      const std::string some = lattice(profile);
      const auto flags = [&](const std::string &points) {
        return d.add("query.inside", {{"points", points}, {"area", profile}});
      };
      d.out("coll", all);
      d.out("coll", some);
      d.out("column", flags(all));
      d.out("column", flags(some));
      use_defs(b, {&d});
      b.run_ok();
      const auto &of_all = static_cast<const ColumnValues &>(*b.r.outputs[2].object()).cells();
      const auto &of_some = static_cast<const ColumnValues &>(*b.r.outputs[3].object()).cells();
      int next = 0, wrong = 0;
      for (int row = 0; row < b.coll(0).size(); row++) {
        const bool is_there = next < b.coll(1).size() && (*b.coll(1).draw_keys())[next] == (*b.coll(0).draw_keys())[row];
        next += is_there;
        wrong += of_all.boolean(row) != is_there;
      }
      for (int row = 0; row < b.coll(1).size(); row++) {
        wrong += !of_some.boolean(row);
      }
      UT_CHECK(wrong == 0 && next == b.coll(1).size() && next > 0 && next < b.coll(0).size());
    }
  }
}

/* Whole numbers, so that many points are on sides and corners, and a test with whole numbers knows the truth. */
bool is_inside(const Corners &area, int64_t x, int64_t y)
{
  bool in = false;
  for (size_t i = 0, start = 0; i < area.size(); i++) {
    const bool last = i + 1 == area.size() || area[i + 1].ring != area[i].ring;
    const CornerEntry &a = area[i], &b = area[last ? start : i + 1];
    start = last ? i + 1 : start;
    const int64_t ax = int64_t(a.x) - x, ay = int64_t(a.y) - y, bx = int64_t(b.x) - x, by = int64_t(b.y) - y;
    const int64_t cross = ax * by - ay * bx;
    if (cross == 0 && ax * bx + ay * by <= 0) {
      return true;
    }
    if ((ay > 0) != (by > 0)) {
      in ^= (cross > 0) == (by > ay);
    }
  }
  return in;
}

void test_on_sides()
{
  Random random(12);
  int on_side = 0;
  for (int round = 0; round < 30; round++) {
    /* a star with whole corners, some of which are level with others */
    Corners area = star(0, 0, 25, int(6 + 2 * random.below(5)), 7 * random.unit(), round % 2 != 0);
    if (round % 5 == 0) {
      area = with({{"a", -20, -20}, {"b", 0, -20}, {"c", 0, 0}, {"d", 20, 0}, {"e", 20, 20}, {"f", 7, 0}, {"g", -20, 20}},
                  box(-15, -15, -5, -5, 1));
      area[5].y = 8;
    }
    for (CornerEntry &c : area) {
      c.x = std::round(c.x);
      c.y = std::round(c.y);
    }
    Places points;
    for (int y = -28; y <= 28; y++) {
      for (int x = -28; x <= 28; x++) {
        points.push_back({double(x), double(y)});
      }
    }
    const std::vector<bool> got = inside(points, area);
    /* the distance is 0 in the area and on its sides, and nowhere else */
    From from;
    from.area = area;
    const std::vector<double> d = distances(points, from);
    int wrong = 0;
    for (size_t i = 0; i < points.size(); i++) {
      const bool want = is_inside(area, int64_t(points[i].x), int64_t(points[i].y));
      wrong += got[i] != want || (d[i] == 0) != want;
      on_side += want && !(is_inside(area, int64_t(points[i].x) + 1, int64_t(points[i].y)) &&
                           is_inside(area, int64_t(points[i].x) - 1, int64_t(points[i].y)));
    }
    UT_CHECK(wrong == 0);
  }
  UT_CHECK(on_side > 1000);
}

/* An outline that lies over itself has no hole there: roads that go on beyond the tile can do that. */
void test_over_itself()
{
  const Vector<LevelLine> sides = {{{0, 0}, {10, 0}},  {{10, 0}, {10, 10}}, {{10, 10}, {3, 10}}, {{3, 10}, {3, 3}},
                                   {{3, 3}, {20, 3}},  {{20, 3}, {20, 7}},  {{20, 7}, {6, 7}},   {{6, 7}, {6, 8}},
                                   {{6, 8}, {0, 8}},   {{0, 8}, {0, 0}}};
  const Vector<LevelPoint, 1> points = {{8, 5}, {15, 5}, {1, 5}, {12, 9}, {8, 9}, {15, 1}, {4, 7.5}, {-1, 5}};
  const Vector<uint8_t, 1> got = shape::points_in_area(points, sides);
  const int want[] = {1, 1, 1, 0, 1, 0, 1, 0};
  for (int i = 0; i < 8; i++) {
    UT_CHECK(got[i] == want[i]);
  }
  UT_CHECK(shape::points_in_area(points, {})[0] == 0);
  /* with many points most cells have no side near them, and with one point there is a single cell */
  Vector<LevelPoint, 1> many;
  for (int i = 0; i < 90 * 60; i++) {
    many.append(LevelPoint{-1 + 0.25 * (i % 90), -1 + 0.2 * (i / 90)});
  }
  const Vector<uint8_t, 1> all = shape::points_in_area(many, sides);
  int wrong = 0, twice = 0;
  for (size_t i = 0; i < many.size(); i++) {
    const LevelPoint p = many[i];
    wrong += all[i] != shape::points_in_area({p}, sides)[0];
    twice += all[i] && p.x > 3 && p.x < 10 && p.y > 3 && p.y < 7;
  }
  UT_CHECK(wrong == 0 && twice > 400);
}

/* ---- Distances ---- */

/* The tree gives exactly the least of what it gives for each line alone. */
void test_tree()
{
  Random random(13);
  for (int round = 0; round < 60; round++) {
    const double far = round % 4 == 0 ? 6e7 : round % 4 == 1 ? 1e4 : 0, size = std::pow(10.0, double(round % 7) - 1);
    const auto place = [&] {
      LevelPoint p{far + size * (random.unit() - 0.5), size * (random.unit() - 0.5) - far};
      if (round % 3 == 0) { /* many at one height, and equal ones */
        p.x = far + std::round(8 * random.unit()) * size / 8;
        p.y = -far;
      }
      return p;
    };
    Vector<LevelLine> lines;
    Vector<NearestLine> alone;
    const int count = int(1 + random.below(round % 2 ? 9 : 400));
    LevelPoint last = place();
    for (int i = 0; i < count; i++) {
      const LevelPoint next = random.below(4) == 0 ? last : place();
      lines.append(LevelLine{last, next});
      last = random.below(3) == 0 ? place() : next;
      alone.append(NearestLine(Vector<LevelLine>{lines.last()}));
    }
    const NearestLine tree(lines);
    int wrong = 0;
    for (int i = 0; i < 300; i++) {
      LevelPoint p = place();
      p.x += (random.unit() - 0.5) * size * double(random.below(3));
      p.y += (random.unit() - 0.5) * size * double(random.below(3));
      const double most = i % 3 == 0 ? size * size * 0.001 : 1e300;
      double want = most;
      for (const NearestLine &one : alone) {
        want = std::min(want, one.square(p, 1e300));
      }
      wrong += tree.square(p, most) != want;
    }
    UT_CHECK(wrong == 0);
  }
  UT_CHECK(NearestLine({}).square({1, 2}, 9) == 9);
}

/* Bends against a second way: the line from an integration of its curvature, looked at every 4 cm. */
void test_bends()
{
  Random random(14);
  double most = 0;
  int near = 0;
  const auto compare = [&](const Turns &turns, double around) {
    const SecondLine line(turns);
    UT_CHECK(line.refused.empty());
    const auto at = [&](double s) {
      const Spot p = line.at(s);
      return Place2{p.x, p.y};
    };
    const DenseLine dense(at, 0, line.length, std::max(0.04, line.length / 20000));
    Places points;
    for (int i = 0; i < 300; i++) {
      const Spot p = line.at(line.length * random.unit());
      const double off = around * std::pow(random.unit(), 3) * (random.coin() ? 1 : -1);
      points.push_back({p.x - off * std::sin(p.angle), p.y + off * std::cos(p.angle)});
    }
    /* the centers of the arcs, and the points of the line itself */
    for (const SecondLine::Piece &piece : line.pieces) {
      points.push_back({piece.start.x, piece.start.y});
      if (piece.k0 != 0 && piece.k0 == piece.k1) {
        points.push_back({piece.start.x - std::sin(piece.start.angle) / piece.k0,
                          piece.start.y + std::cos(piece.start.angle) / piece.k0});
      }
    }
    From from;
    from.road = turns;
    const std::vector<double> got = distances(points, from);
    for (size_t i = 0; i < points.size(); i++) {
      const double want = dense.distance(points[i]);
      if (want < from.farthest) {
        most = std::max(most, std::fabs(got[i] - want));
        near++;
      }
    }
  };
  /* the tightest bend, without and with transitions; a wide one; bends that touch */
  compare({{"a", 0, 0}, {"b", 60, 0, 10, 0}, {"c", 20, 60}}, 15);
  compare({{"a", 0, 0}, {"b", 80, 0, 10, 9}, {"c", 20, 60}}, 15);
  compare({{"a", 0, 0}, {"b", 8000, 0, 9000, 500}, {"c", 15000, 5000}}, 500);
  compare({{"a", 0, 0}, {"b", 100, 0, 40, 20}, {"c", 160, 80, 40, 20}, {"d", 260, 80}}, 60);
  for (int i = 0; i < 20; i++) {
    const double r = 10 * std::pow(30.0, random.unit()), far = i % 3 == 0 ? 3e5 : 0;
    Turns turns;
    double x = far, y = -far, angle = 7 * random.unit();
    turns.push_back({"p0", x, y});
    for (int j = 1; j < 5; j++) {
      const double leg = 7 * r;
      x += leg * std::cos(angle);
      y += leg * std::sin(angle);
      turns.push_back({"p" + std::to_string(j), x, y, r, i % 2 ? 0.4 * r * random.unit() + 0.01 : 0});
      angle += (random.coin() ? 1 : -1) * (0.7 + 1.1 * random.unit());
    }
    turns.back().radius = turns.back().transition = 0;
    compare(turns, 4 * r);
  }
  UT_CHECK(near > 6000);
  printf("  bends: %d distances, at most %.3f mm from the second way\n", near, most * 1000);
  UT_CHECK(most < 0.0005);
}

/* Straight lines, open and closed, an area with a hole, and places, each alone and all together. */
void test_together()
{
  Random random(15);
  for (int round = 0; round < 12; round++) {
    From parts[4], all;
    for (int i = 0; i < 9; i++) {
      parts[0].path.push_back({"w" + std::to_string(i), 300 * random.unit() - 150, 300 * random.unit() - 150, 9.0 * i});
    }
    parts[0].closed = round % 2 != 0;
    parts[1].area = star(100 * random.unit() - 50, 100 * random.unit() - 50, 40, 12, random.unit(), true);
    for (int i = 0; i < 40; i++) {
      parts[2].places.push_back({300 * random.unit() - 150, 300 * random.unit() - 150});
    }
    all.path = parts[0].path;
    all.closed = parts[0].closed;
    all.area = parts[1].area;
    all.places = parts[2].places;
    Places points;
    for (int i = 0; i < 500; i++) {
      points.push_back({400 * random.unit() - 200, 400 * random.unit() - 200});
    }
    /* the second way: each straight line as a formula of its own */
    const auto to_line = [](Place2 p, double ax, double ay, double bx, double by) {
      const double x = bx - ax, y = by - ay;
      const double t = std::clamp(((p.x - ax) * x + (p.y - ay) * y) / (x * x + y * y), 0.0, 1.0);
      return std::hypot(ax + t * x - p.x, ay + t * y - p.y);
    };
    std::vector<double> got[3];
    for (int part = 0; part < 3; part++) {
      got[part] = distances(points, parts[part]);
    }
    const std::vector<double> together = distances(points, all);
    const std::vector<bool> in = inside(points, all.area);
    for (size_t i = 0; i < points.size(); i++) {
      double want[3] = {INFINITY, INFINITY, INFINITY};
      const PathPoints &path = all.path;
      for (size_t j = 0; j + (all.closed ? 0 : 1) < path.size(); j++) {
        const PathPoint &a = path[j], &b = path[(j + 1) % path.size()];
        want[0] = std::min(want[0], to_line(points[i], a.x, a.y, b.x, b.y));
      }
      for (size_t j = 0; j < 17; j++) {
        const CornerEntry &a = all.area[j], &b = all.area[j == 11 ? 0 : j == 16 ? 12 : j + 1];
        want[1] = std::min(want[1], in[i] ? 0 : to_line(points[i], a.x, a.y, b.x, b.y));
      }
      for (const Place2 &p : all.places) {
        want[2] = std::min(want[2], std::hypot(p.x - points[i].x, p.y - points[i].y));
      }
      for (int part = 0; part < 3; part++) {
        UT_CHECK(std::fabs(got[part][i] - want[part]) < 1e-9);
      }
      UT_CHECK(together[i] == std::min({got[0][i], got[1][i], got[2][i]}));
    }
  }
}

/* ---- The limit ---- */

void test_farthest()
{
  From from;
  from.path = {{"a", 0, 0}, {"b", 100, 0}};
  Places points;
  for (const double y : {0.0, 1.0, 2.9999999999, 3.0, 3.0000000001, 7.0, 49.0, 1e6, 1e300}) {
    points.push_back({50, y});
  }
  for (const double farthest : {3.0, 4.0, 50.0, 1e5, 268435456.0, 0.1}) {
    from.farthest = farthest;
    const std::vector<double> got = distances(points, from);
    for (size_t i = 0; i < points.size(); i++) {
      const double y = points[i].y;
      UT_CHECK(got[i] == (y <= farthest ? y : std::nextafter(farthest, INFINITY)));
      /* a comparison with each limit up to farthest */
      UT_CHECK(farthest < 3 || (got[i] > 3) == (y > 3));
      UT_CHECK((got[i] > farthest) == (y > farthest));
    }
  }
  /* what a graph asks with column.compare */
  from.farthest = 3;
  QueryBench b([&](DefMaker &d) {
    const std::string values = add_distance(d, add_places(d, points), from);
    return d.add("column.compare", {{"op", "greater"}, {"a", values}, {"b", "none"}, {"number", number(3)}});
  });
  const std::vector<bool> flags = b.flags();
  for (size_t i = 0; i < points.size(); i++) {
    UT_CHECK(flags[i] == (points[i].y > 3));
  }
}

/* ---- Odd inputs ---- */

void test_odd()
{
  From line;
  line.path = {{"a", 0, 0}, {"b", 100, 0}};
  /* no points, and one */
  UT_CHECK(distances({}, line).empty() && inside({}, box(0, 0, 1, 1)).empty());
  UT_CHECK(distances({{-3, -4}}, line) == std::vector<double>{5});
  UT_CHECK(inside({{0.5, 1}}, box(0, 0, 1, 1)) == std::vector<bool>{true});
  /* on the line and behind its ends; both zeros */
  UT_CHECK(distances({{0, 0}, {-0.0, -0.0}, {100, 0}, {101, 0}, {-2, 0}}, line) == (std::vector<double>{0, 0, 0, 1, 2}));
  /* far away: coordinates whose squares are infinite */
  const double beyond = std::nextafter(1000, INFINITY);
  const Places far = {{1e308, -1e308}, {-1.7e308, 1.7e308}, {0, 1e200}, {50, 1e160}};
  UT_CHECK(distances(far, line) == std::vector<double>(4, beyond));
  UT_CHECK(inside(far, box(-6e7, -6e7, 6e7, 6e7)) == std::vector<bool>(4, false));
  /* places there, also the same ones */
  From places;
  places.places = far;
  UT_CHECK(distances(far, places) == std::vector<double>(4, 0));
  UT_CHECK(distances({{0, 0}}, places) == std::vector<double>{beyond});
  /* a table without places: nothing is near */
  places.places = {};
  places.has_places = true;
  UT_CHECK(distances({{0, 0}, {5, 5}}, places) == std::vector<double>(2, beyond));
  line.has_places = true;
  UT_CHECK(distances({{0, 2}}, line) == std::vector<double>{2});
  /* a line at the edge of what a path can have keeps its millimetres */
  From edge;
  edge.path = {{"a", -67108864, 67108864}, {"b", 67108864, 67108864}};
  edge.farthest = 268435456;
  UT_CHECK(distances({{5, 67108864.0 - 0.0009765625}, {0, -67108864}}, edge) ==
           (std::vector<double>{0.0009765625, 134217728}));
  /* thousands of points, there and back again, closed */
  From many;
  many.closed = true;
  for (int i = 0; i < 6000; i++) {
    many.path.push_back({"p" + std::to_string(i), i < 3000 ? i * 0.5 : (5999 - i) * 0.5, i < 3000 ? (i % 2) * 0.5 : 10});
  }
  const std::vector<double> got = distances({{700, 9}, {700, 5.25}, {-1, 10}, {-1, 5}}, many);
  UT_CHECK(got[0] == 1 && std::fabs(got[1] - 4.75) < 1e-12 && got[2] == 1 && got[3] == 1);
}

void test_refusals()
{
  const Places points = {{0, 0}, {1, 1}};
  From nothing;
  UT_CHECK(distance_bench(points, nothing)
               .fails(ErrorCode::OpFailed, "query.distance: there is nothing to measure from: it needs a curve, an area or "
                                           "places"));
  From line;
  line.path = {{"a", 0, 0}, {"b", 100, 0}};
  for (const double farthest : {0.0, -0.0, -3.0, 1e-9, 268435457.0, 1e300}) {
    line.farthest = farthest;
    UT_CHECK(distance_bench(points, line).fails(ErrorCode::OpFailed, "query.distance: farthest is "));
  }
  UT_CHECK(distance_bench(points, line).fails(ErrorCode::OpFailed, "and only 0.000001 to 268435456 m are possible"));
  for (const double farthest : {double(NAN), double(INFINITY)}) {
    line.farthest = farthest;
    QueryBench b = distance_bench(points, line);
    UT_CHECK(!b.attempt());
    UT_CHECK(b.r.outputs.size() == 0);
  }
  /* rows without a frame */
  for (const char *op : {"query.inside", "query.distance"}) {
    QueryBench b([&](DefMaker &d) {
      const std::string rows = d.add("series", {{"count", whole(3)}});
      return d.add(op, {{"points", rows}, {"area", add_area(d, box(0, 0, 1, 1))}});
    });
    UT_CHECK(b.fails(ErrorCode::OpFailed, "\"frame\""));
  }
  /* a bend that goes round for 17,000 km is no problem */
  From large;
  large.road = {{"a", -6e7, 0}, {"b", 0, 0, 1e7, 0}, {"c", 0, 6e7}};
  large.farthest = 1e8;
  const std::vector<double> got = distances({{-1e7, 1e7}, {0, 0}}, large);
  UT_CHECK(std::fabs(got[0] - 1e7) < 0.001 && std::fabs(got[1] - 1e7 * (std::sqrt(2.0) - 1)) < 0.001);

  OpTable bare;
  string why;
  UT_CHECK(!shape::add_query_ops(bare, why));
  UT_CHECK(is_text(why.c_str(), "the queries need the types coll, column, profile and curve in the table first"));
}

/* ---- Orders ---- */

/* What the hashes are made of: points round a road, an area and places. */
void mixed_case(Random &random, int round, From &from, Places &points)
{
  const double far = round % 2 ? 1000.7 * round : 0;
  from.farthest = 40;
  from.road = {{"a", far - 200.3, 10.1},
               {"b", far - 20.7, -30.9, 60, 25},
               {"c", far + 70.2, 80.4, 50.5, 0},
               {"d", far + 300, 60}};
  from.area = star(far + 40, -70, 50, 14, 0.37 * round, true);
  for (int i = 0; i < 60; i++) {
    from.places.push_back({far + 400 * random.unit() - 200, 300 * random.unit() - 150});
  }
  for (int i = 0; i < 1500; i++) {
    points.push_back({far + 500 * random.unit() - 250, 400 * random.unit() - 200});
  }
}

void test_orders()
{
  Random random(16);
  From from;
  Places points;
  mixed_case(random, 3, from, points);
  const std::vector<double> want = distances(points, from);
  const std::vector<bool> want_inside = inside(points, from.area);
  for (int round = 0; round < 4; round++) {
    const std::vector<int> order = mixed_order(int(points.size()), random);
    From other = from;
    for (size_t i = 0; i < other.places.size(); i++) {
      std::swap(other.places[i], other.places[size_t(random.below(other.places.size()))]);
    }
    const std::vector<double> got = distances(points, other, order);
    const std::vector<bool> got_inside = inside(points, from.area, order);
    int wrong = 0;
    for (size_t i = 0; i < order.size(); i++) {
      wrong += got[i] != want[size_t(order[i])] || got_inside[i] != want_inside[size_t(order[i])];
    }
    UT_CHECK(wrong == 0);
  }
  /* fewer points: each keeps what it had */
  const std::vector<double> few = distances(Places(points.begin(), points.begin() + 7), from);
  UT_CHECK(std::equal(few.begin(), few.end(), want.begin()));
}

/* The columns name the rows that they are for, at each depth. */
void test_depths()
{
  RoadBench b;
  b.table = &query_table();
  DefMaker d(*b.table, "d1");
  const std::string points = add_places(d, {{0, 0}, {5, 5}, {20, 1}});
  const std::string area = add_area(d, box(0, 0, 10, 10));
  const std::string flags = d.add("query.inside", {{"points", points}, {"area", area}});
  const std::string values = 
      d.add("query.distance", {{"points", points}, {"area", area}, {"curve", "none"}, {"places", "none"}});
  d.out("coll", set_column(d, set_column(d, points, "in", flags), "from", values));
  use_two_depths(b, d, {"coll"});
  b.run_ok();
  UT_CHECK(same_but_ids(b.coll(0), b.coll(1)));
  UT_CHECK(b.coll(0).find("in")->boolean(1) && !b.coll(1).find("in")->boolean(2) && b.coll(1).find("from")->number(2) == 10);
}

/* ---- Hashes ---- */

const char *const kHashes[] = {
    "ef2626edc52ec5b2e86967a01248772d",
};

std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  Random random(17);
  for (int round = 0; round < 8; round++) {
    From from;
    Places points;
    mixed_case(random, round, from, points);
    for (const double v : distances(points, from)) {
      h.f64_bits(v);
    }
    for (const bool v : inside(points, from.area)) {
      h.u8(v ? 1 : 0);
    }
  }
  string text;
  append_hash(text, h.finish());
  return {text.c_str()};
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  for (size_t i = 0; i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

/* ---- Times ---- */

void print_times()
{
  Random random(18);
  Vector<LevelPoint, 1> points;
  for (int i = 0; i < 58000; i++) {
    points.append(LevelPoint{2000 * random.unit() - 1000, 2000 * random.unit() - 1000});
  }
  using Clock = std::chrono::steady_clock;
  const auto time = [&](const char *what, const Vector<LevelLine> &lines, const Vector<LevelLine> &area, double farthest) {
    std::vector<double> times;
    for (int i = 0; i < 9; i++) {
      const auto start = Clock::now();
      const Vector<double, 1> got = shape::level_distances(points, lines, area, farthest);
      times.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count() + 0 * got[0]);
    }
    std::sort(times.begin(), times.end());
    printf("  %-34s %7d lines %8.2f ms\n", what, int(lines.size()), times[4]);
  };
  Vector<LevelLine> line, outline, wide, spots;
  for (int i = 0; i < 6000; i++) {
    const auto at = [](int j) { return LevelPoint{j / 3.0 - 1000, 200 * std::sin(j / 900.0)}; };
    line.append(LevelLine{at(i), at(i + 1)});
  }
  for (int i = 0; i < 4000; i++) {
    const auto at = [](int j) {
      const double a = j * 6.283185307179586 / 4000, r = 900 + 80 * std::sin(a * 60);
      return LevelPoint{r * std::cos(a), r * std::sin(a)};
    };
    outline.append(LevelLine{at(i), at(i + 1)});
  }
  for (int i = 0; i < 50000; i++) {
    const LevelPoint p{2000 * random.unit() - 1000, 2000 * random.unit() - 1000};
    spots.append(LevelLine{p, p});
  }
  time("a line, up to 50 m", line, {}, 50);
  time("a line, any distance", line, {}, 1e8);
  time("an area", outline, outline, 50);
  time("50,000 places", spots, {}, 50);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_like_lattice();
  test_on_sides();
  test_over_itself();
  test_tree();
  test_bends();
  test_together();
  test_farthest();
  test_odd();
  test_refusals();
  test_orders();
  test_depths();
  test_hashes();
  return ut_test_end();
}
