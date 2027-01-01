/* gen/road/bridge: the op corridor.culvert (docs/design/procedural-culverts.md), without coredcc. */

#include "support/gap_roads.h"
#include "support/placed_road.h"

#include <algorithm>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

/** A culvert in the gap `key`, with its roof at a height. */
struct RoofAt {
  std::string key;
  double height;
};
using Roofs = std::vector<RoofAt>;

struct CulvertNumbers {
  double wall_height = 0.3, most_width = 12;
  /** The table has all its rows a second time. */
  bool twice = false;
};

/** The outputs: 0 the culverts, 1 their body with the full check, and 2 the corridor. */
struct CulvertBench : RoadBench {
  CulvertBench(const RoadCase &c, const Roofs &roofs, const CulvertNumbers &n = {})
  {
    DefMaker d(*table, "d1");
    const RoadNodes road = add_road(d, c);
    const auto rows = [&] { return add_keyed_rows<RoofAt>(d, roofs, {{"roof", &RoofAt::height}}); };
    std::string gaps = rows();
    if (n.twice) {
      gaps = d.add("merge", {{"first", gaps}, {"second", rows()}});
    }
    const std::string shape = d.add("corridor.culvert", {{"corridor", road.corridor},
                                                         {"gaps", gaps},
                                                         {"roofs", get_column(d, gaps, "roof")},
                                                         {"wall_height", number(n.wall_height)},
                                                         {"most_width", number(n.most_width)}});
    Value solid;
    solid.type = table->find_type("occupancy");
    solid.i = 1;
    d.out("shape", shape);
    d.out("body", d.add("body.finish", {{"shape", shape}, {"inside", solid}, {"check", check_value(true)}}));
    d.out("corridor", road.corridor);
    use_defs(*this, {&d});
  }
  const Shape &culverts() const
  {
    return shape(0);
  }
  const Corridor &corridor() const
  {
    return static_cast<const Corridor &>(*r.outputs[2].object());
  }
};

bool is_near(double value, double wanted, double tolerance = 2e-4)
{
  if (std::fabs(value - wanted) <= tolerance) {
    return true;
  }
  fprintf(stderr, "  got: %.6f, wanted: %.6f\n", value, wanted);
  return false;
}

/** If the shape has a point there, in metres. */
bool has_point(const Shape &s, double x, double y, double z)
{
  for (int i = 0; i < s.places()->size(); i++) {
    const shape::StepPoint &p = (*s.places())[i];
    if (std::fabs(p.x * kStepSize - x) < 2e-4 && std::fabs(p.y * kStepSize - y) < 2e-4 &&
        std::fabs(p.z * kStepSize - z) < 2e-4)
    {
      return true;
    }
  }
  fprintf(stderr, "  no point at %g %g %g\n", x, y, z);
  return false;
}

/** A road 3 m above level ground, with a river of 6 m and a path of 10 m. */
const GapsOf kNarrow = {{"river", 100, 106}, {"path", 180, 190}};
const Roofs kBoth = {{"river", 11.5}, {"path", 11}};

/* ---- The shape ---- */

/** The road is 13 m high, with its line at y = 20, and the distance is x + 150. The edges of the lanes are 5.5 m from the
 * line and 12.85 m high. From there the slopes go down to the ground, 2.85 m in hypot(1, 2 * 2.85) = 5.787 m. */
void test_straight()
{
  CulvertBench b(straight_with_gaps(kNarrow), kBoth);
  b.run_ok(); /* with the full check of the body */
  const Shape &s = b.culverts();
  /* three pieces along the road for each, as there is one more at each end inside the dam */
  UT_CHECK(is_text(counts_text(s.faces(), "class"), "4 end 12 head wall 2 roof 12 slope 24 top"));
  UT_CHECK(is_text(counts_text(s.faces(), "material"), "12 asphalt 18 concrete 12 grass 12 gravel"));
  UT_CHECK(s.places()->size() == 2 * (4 * 7 + 4 * 3));
  UT_CHECK(s.spaces().size() == 2);
  UT_CHECK(s.spaces().find("number")->whole(0) == 0 && s.spaces().find("number")->whole(1) == 1);
  UT_CHECK(b.body(1).k.regions.live_count() == 3);

  /* where the gap begins: the lanes, and the slopes as far as the backs of the walls, where they are 30 cm higher than the
   * roof */
  UT_CHECK(has_point(s, -50, 20, 13) && has_point(s, -50, 23.5, 12.93) && has_point(s, -50, 25.5, 12.85));
  UT_CHECK(has_point(s, -50, 27.6321, 11.8) && has_point(s, -50, 12.3679, 11.8));
  /* 5 cm inside the dam everything is there too, and the surface is 3.5 cm lower */
  UT_CHECK(has_point(s, -50.05, 20, 12.965) && has_point(s, -43.95, 27.6321, 11.765));
  /* the wall is 30 cm thick and goes from the roof to 10 cm above the slope */
  for (const double x : {-50.05, -43.95}) {
    for (const double side : {-1, 1}) {
      UT_CHECK(has_point(s, x, 20 + side * 7.9321, 11.5));
      UT_CHECK(has_point(s, x, 20 + side * 7.9321, 11.9) && has_point(s, x, 20 + side * 7.6321, 11.9));
    }
  }
  /* the other roof is lower, so its walls are farther from the road */
  UT_CHECK(has_point(s, 29.95, 28.9474, 11) && has_point(s, 40.05, 28.6473, 11.4));

  /* walls that are twice as high are closer to the road */
  CulvertNumbers n;
  n.wall_height = 0.6;
  CulvertBench higher(straight_with_gaps(kNarrow), {{"river", 11.5}}, n);
  higher.run_ok();
  UT_CHECK(has_point(higher.culverts(), -50, 20 + 5.5 + 0.75 / 2.85 * 5.787, 12.1));
}

/** A gap in a bend over hills, with a left lane that gets wider. */
void test_bend()
{
  RoadCase c = curved();
  c.above = 2;
  c.lanes[0].widths = {{0, 3.5}, {200, 6}};
  c.fit.gaps = GapsOf{{"river", 126, 134}};
  CulvertBench b(c, {{"river", 102}});
  b.run_ok();
  const Shape &s = b.culverts();
  UT_CHECK(is_text(counts_text(s.faces(), "class"), "2 end 6 head wall 1 roof 68 slope 136 top"));
  UT_CHECK(is_text(hash_text(s.places()->hash()), "74ffa3fe3b1adfc998ca98717ad6393d"));

  /* the middle of each lane's piece, as the mean of its corners, is on the road */
  const Corridor &road = b.corridor();
  const RoadPlaces places(road);
  const double from = road.gaps()[0].from, to = road.gaps()[0].to;
  constexpr int kPieces = 32;
  double beside = 0, up = 0;
  int looked_at = 0, lane = 0;
  std::vector<int> walls;
  const auto corners = [&](int face) {
    const int loop = s.loops()->first_loop(face), *points = s.loops()->points(loop);
    std::vector<shape::StepPoint> out;
    for (int i = 0; i < s.loops()->size(loop); i++) {
      out.push_back((*s.places())[points[i]]);
    }
    return out;
  };
  for (int f = 0; f < s.faces().size(); f++) {
    if (s.face_class(f) == "head wall") {
      walls.push_back(f);
    }
    if (s.face_class(f) != "top") {
      continue;
    }
    const road::Border &right = road.borders[road.edge(kRight) + lane], &left = road.borders[road.edge(kRight) + lane + 1];
    lane = (lane + 1) % 4;
    const int row = int(s.faces().find("number")->whole(f));
    if (row == 0 || row > kPieces) {
      continue; /* inside the dam */
    }
    double x = 0, y = 0, z = 0;
    for (const shape::StepPoint &p : corners(f)) {
      x += p.x * kStepSize / 4;
      y += p.y * kStepSize / 4;
      z += p.z * kStepSize / 4;
    }
    const double at = from + (to - from) * (row - 0.5) / kPieces;
    const Spot on_road = places.at(at, (right.offset.eval(at) + left.offset.eval(at)) / 2);
    beside = std::max(beside, std::hypot(on_road.x - x, on_road.y - y));
    up = std::max(up, std::fabs((right.height.eval(at) + left.height.eval(at)) / 2 * kStepSize - z));
    looked_at++;
  }
  UT_CHECK(looked_at == 4 * kPieces);
  UT_CHECK(is_near(beside, 0, 0.005) && is_near(up, 0, 0.005));

  /* each wall has a front, a top and a back. The top is level, 10 cm above the highest place of the slope behind it. */
  UT_CHECK(walls.size() == 6);
  for (size_t side = 0; side + 2 < walls.size(); side += 3) {
    const auto top = corners(walls[side + 1]);
    double highest = -1e30;
    for (const shape::StepPoint &p : corners(walls[side + 2])) {
      highest = p.z < top[0].z ? std::max(highest, p.z * kStepSize) : highest;
    }
    for (const shape::StepPoint &p : top) {
      UT_CHECK(p.z == top[0].z);
    }
    UT_CHECK(is_near(top[0].z * kStepSize - highest, 0.1, 0.005));
  }
}

void test_which_gaps()
{
  /* the number of the gap in the corridor, also if the other one has no culvert */
  CulvertBench path(straight_with_gaps(kNarrow), {{"path", 11}});
  path.run_ok();
  UT_CHECK(path.culverts().spaces().size() == 1 && path.culverts().spaces().find("number")->whole(0) == 1);

  for (const Roofs &roofs : {Roofs(), Roofs{{"path", 11}}}) {
    RoadCase c = straight_with_gaps(kNarrow);
    if (!roofs.empty()) {
      c.fit.gaps = GapsOf{{"path", 180, 190}};
    }
    CulvertBench b(c, roofs);
    b.run_ok();
    UT_CHECK(b.culverts().spaces().size() == int(roofs.size()));
    UT_CHECK((b.culverts().faces().size() == 0) == roofs.empty());
  }
}

/* ---- Ids ---- */

using Ids = std::set<PersistentId>;
Ids ids_of(const Shape &s)
{
  Ids out(s.faces().ids()->all().begin(), s.faces().ids()->all().end());
  out.insert(s.point_ids()->all().begin(), s.point_ids()->all().end());
  return out;
}

void test_ids()
{
  CulvertBench b(straight_with_gaps(kNarrow), kBoth);
  b.run_ok();
  const Ids both = ids_of(b.culverts());
  UT_CHECK(both.size() == 54 + 80);

  /* the order of the rows is that of the faces, and isn't part of the ids */
  CulvertBench turned(straight_with_gaps(kNarrow), {{"path", 11}, {"river", 11.5}});
  turned.run_ok();
  UT_CHECK(ids_of(turned.culverts()) == both);
  UT_CHECK(turned.culverts().spaces().find("number")->whole(0) == 1);

  /* without the other culvert, and with a wider gap */
  for (const double to : {106, 109}) {
    CulvertBench river(straight_with_gaps({{"river", 100, to}, {"path", 180, 190}}), {{"river", 11.5}});
    river.run_ok();
    const Ids one = ids_of(river.culverts());
    UT_CHECK(one.size() == 27 + 40);
    UT_CHECK(std::includes(both.begin(), both.end(), one.begin(), one.end()));
  }
}

/* ---- Errors ---- */

bool refuses(const RoadCase &c, const Roofs &roofs, const char *message, const CulvertNumbers &n = {})
{
  return CulvertBench(c, roofs, n).fails(ErrorCode::OpFailed, message);
}

void test_errors()
{
  const RoadCase two = straight_with_gaps(kNarrow);
  /* 24 m wide */
  UT_CHECK(refuses(straight_with_gaps(), {{"river", 11.5}},
                   "corridor.culvert: the culvert \"river\" is 24 m wide, and `most_width` allows 12 m. Use a bridge "
                   "there, or lead the river under the road at a right angle, where it needs less room"));
  CulvertNumbers n;
  n.most_width = 24;
  CulvertBench wide(straight_with_gaps(), {{"river", 11.5}}, n);
  wide.run_ok();

  /* the edges of the lanes, 12.85 m high, have to be 35 cm above the roof */
  UT_CHECK(refuses(two, {{"river", 12.705}},
                   "corridor.culvert: the culvert \"river\": the road is too low for a roof at 12.71 m. It has to be "
                   "0.21 m higher at 100 m along the road"));
  CulvertBench lowest(two, {{"river", 12.49}});
  lowest.run_ok();

  /* straight walls in a bend to the left */
  RoadCase tight = straight_with_gaps({{"river", 126, 146}});
  tight.points = {{"a", -150, 20}, {"b", 0, 20, 14}, {"c", 0, 150}};
  tight.heights = {{0, 13}, {SecondLine(tight.points).length, 13}};
  n.most_width = 60;
  UT_CHECK(refuses(tight, {{"river", 11.5}},
                   "It has to be 0.08 m higher at 146 m along the road, or the head wall on its right side has no room "
                   "beside the lanes",
                   n));
  tight.fit.gaps = GapsOf{{"river", 120, 175}};
  UT_CHECK(refuses(tight, {{"river", 11.5}},
                   "corridor.culvert: the culvert \"river\": the road bends too much for a straight head wall on its "
                   "left side at 136",
                   n));

  UT_CHECK(refuses(two, {{"sea", 11}}, "corridor.culvert: the corridor has no gap \"sea\"; it has \"river\", \"path\""));
  UT_CHECK(refuses(two, {{"river", 9000}}, "has a roof that isn't within 8192 m of the height 0"));
  n = {};
  n.twice = true;
  UT_CHECK(refuses(two, {{"river", 11.5}}, "is another culvert in the gap \"river\"", n));
  n = {};
  n.wall_height = 0.01;
  UT_CHECK(refuses(two, kBoth,
                   "corridor.culvert: the height of the head walls is 0.01 m, and only 0.05 to 10 m are possible", n));
  n = {};
  n.most_width = 0.2;
  UT_CHECK(refuses(two, kBoth, "corridor.culvert: the greatest width is 0.2 m, and only 0.5 to 1000 m are possible", n));
}

} // namespace

int main()
{
  test_straight();
  test_bend();
  test_which_gaps();
  test_ids();
  test_errors();
  return ut_test_end();
}
