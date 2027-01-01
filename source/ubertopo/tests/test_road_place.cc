/* gen/road/place: the op corridor.place (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road"), without coredcc.
 * test_road_place_random.cc has many more roads. Also water.crossings, with roads that stop at rivers by themselves
 * (docs/plans/2026-12-31-bridges/stage-2-crossings.md).
 *
 *   test_road_place           all tests
 *   test_road_place --hashes  prints what kHashes has to be */

#include "support/gap_roads.h"
#include "support/placed_ids.h"
#include "support/roads_over_water.h"

#include "ubertopo/shape/draw/placed_mesh.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

PlaceCase with_ground(const RoadCase &road, int64_t block = 5)
{
  PlaceCase out;
  out.road = road;
  out.block = block;
  return out;
}

/* Runs it, and checks the body against the ground and with the full check. */
PlacedFacts good_road(PlacedBench &b)
{
  PlacedFacts facts;
  b.run_ok();
  UT_CHECK(is_text(check_placed(b.body(2), b.corridor(), b.body(), facts), ""));
  UT_CHECK(passes_body_check(b.body()));
  return facts;
}

/* ---- Values ---- */

void test_level()
{
  PlacedBench b(with_ground(straight(13)));
  const PlacedFacts facts = good_road(b);
  /* The feet are at y 8.1 and 31.9, so three rows of blocks of 25 m are closer than 10 m. */
  UT_CHECK(facts.removed == 24 && facts.blocks == 40 && facts.pieces == 24);
  UT_CHECK(is_text(classes_of(b.body()), "8 lane 8 shoulder 8 slope 42 terrain 1 terrain_bottom 4 terrain_side"));

  const Collection &faces = b.faces();
  UT_CHECK(faces.size() == 26);
  const auto row = [&](int i) {
    std::string out;
    for (const char *name : {"class", "material", "key"}) {
      out += std::string(faces.find(name)->text(i)) + ", ";
    }
    return out + std::to_string(faces.find("number")->whole(i));
  };
  UT_CHECK(is_text(row(0), "slope, grass, right, 0"));
  UT_CHECK(is_text(row(1), "shoulder, gravel, right edge, 0"));
  UT_CHECK(is_text(row(2), "lane, asphalt, right, 0"));
  UT_CHECK(is_text(row(3), "lane, asphalt, left, 0"));
  UT_CHECK(is_text(row(11), "slope, grass, left, 1"));
  UT_CHECK(is_text(row(24), "terrain, grass, right, -1"));
  UT_CHECK(is_text(row(25), "terrain, grass, left, -1"));

  /* the body has the numbers too */
  const BodyParts parts = parts_for(b.body());
  UT_CHECK(parts.columns.size() == 1 && view(parts.columns[0].name) == "number");
  std::map<PersistentId, int64_t> numbers;
  for (int i = 0; i < faces.size(); i++) {
    numbers[(*faces.ids())[i]] = faces.find("number")->whole(i);
  }
  for (int f = 0; f < int(parts.faces.size()); f++) {
    const auto at = numbers.find(parts.faces[f].id);
    UT_CHECK(parts.columns[0].cells->whole(f) == (at == numbers.end() ? -1 : at->second));
  }
}

void test_shapes()
{
  /* two bends over hills, with large blocks and with small ones */
  for (const int64_t block : {5, 2}) {
    PlacedBench b(with_ground(curved(), block));
    const PlacedFacts facts = good_road(b);
    UT_CHECK(facts.blocks > 0 && facts.removed > 0);
  }
  /* a corner of the tile in the road */
  PlacedBench corner(with_ground(through_corner()));
  good_road(corner);
  /* along the northern edge, where no block is left on that side */
  RoadCase edge = straight(10.4);
  edge.points = {{"a", -150, 82}, {"b", 150, 84}};
  edge.heights[1].distance = SecondLine(edge.points).length;
  PlacedBench along(with_ground(edge));
  UT_CHECK(good_road(along).removed == 16);
}

/* ---- Gaps ---- */

void test_level_gaps()
{
  PlacedBench b(with_ground(straight_with_gaps()));
  const PlacedFacts facts = good_road(b);
  /* the same blocks go as without gaps */
  UT_CHECK(facts.removed == 24 && facts.blocks == 40 && facts.pieces == 30 && facts.walls == 24);
  UT_CHECK(is_text(classes_of(b.body()), "24 abutment 10 lane 10 shoulder 10 slope 41 terrain 1 terrain_bottom 4 "
                                         "terrain_side"));
  /* the pieces, the walls from the right to the left at one end after the other, and the ground */
  const Collection &faces = b.faces();
  UT_CHECK(faces.size() == 55);
  const auto row = [&](int i) {
    std::string out;
    for (const char *name : {"class", "material", "key"}) {
      out += std::string(faces.find(name)->text(i)) + ", ";
    }
    return out + std::to_string(faces.find("number")->whole(i));
  };
  UT_CHECK(is_text(row(0), "slope, grass, right, 0"));
  UT_CHECK(is_text(row(6), "slope, grass, right, 2"));
  UT_CHECK(is_text(row(29), "slope, grass, left, 6"));
  UT_CHECK(is_text(row(30), "abutment, concrete, right, 1"));
  UT_CHECK(is_text(row(31), "abutment, concrete, right edge, 1"));
  UT_CHECK(is_text(row(35), "abutment, concrete, left, 1"));
  UT_CHECK(is_text(row(36), "abutment, concrete, right, 2"));
  UT_CHECK(is_text(row(53), "abutment, concrete, left, 5"));
  UT_CHECK(is_text(row(54), "terrain, grass, beside, -1"));

  /* All corners of the ground are at its height, 10 m. The walls of slopes have three corners. */
  const BodyParts parts = parts_for(b.body());
  int corner = 0, loop = 0, on_ground = 0, of_walls = 0;
  for (const BodyParts::Face &face : parts.faces) {
    const std::string_view name = view(parts.classes[int(face.name)]);
    for (int l = 0; l < int(face.loops); l++, loop++) {
      for (const int end = corner + int(parts.loop_sizes[loop]); corner < end; corner++) {
        const auto &at = parts.vertices[int(parts.corners[corner])].at;
        UT_CHECK(name != terrain::kBlockClass || int64_t(at[2].raw) == 10 * 8192);
        on_ground += name == terrain::kBlockClass;
        of_walls += name == road::kWallClass;
      }
    }
  }
  UT_CHECK(on_ground > 0 && of_walls == 4 * (4 * 4 + 2 * 3));
}

void test_gaps()
{
  /* two rivers in bends, with large blocks and with small ones, and in pieces of 12 m */
  for (const int64_t block : {5, 2}) {
    PlacedBench b(with_ground(over_rivers(), block));
    UT_CHECK(good_road(b).walls == 24);
  }
  RoadCase short_pieces = over_rivers();
  short_pieces.fit.step = 12;
  PlacedBench b(with_ground(short_pieces));
  UT_CHECK(good_road(b).pieces > 60);
  /* one gap, so the ground beside it has no hole, and many of them */
  PlacedBench one(with_ground(over_rivers(GapsOf{{"river", 118, 150}})));
  UT_CHECK(good_road(one).walls == 12);
  GapsOf many;
  for (int i = 0; i < 20; i++) {
    many.push_back({"g" + std::to_string(i), 55.0 + 9 * i, 55.0 + 9 * i + (i % 2 ? 0.5 : 8)});
  }
  PlacedBench twenty(with_ground(straight_with_gaps(many)));
  UT_CHECK(good_road(twenty).walls == 240);
}

/* ---- Roads that find the water ---- */

/* Valleys through ground at 10 m, 4 m deep and 40 m wide. With water at 8 m the shores are 10 m from the middle. */
Heights with_valleys(const std::function<double(double x, double y)> &off)
{
  return Heights(61, 61, [&](int row, int column) {
    return 10 - 4 * std::max(0.0, 1 - off(5.0 * (column - 30), 5.0 * (row - 30)) / 20);
  });
}
/* One from the south to the north, with its middle at @p x, and a level road over it. The tile begins at the distance
 * 50 m, and the middle of the valley is at 150 m + x. */
WaterRoad over_valley(double middle, double height)
{
  return {straight(height, with_valleys([middle](double x, double) { return std::fabs(x - middle); })),
          {{"tarn", middle, 0, 8}}};
}
/* Runs the whole chain, with the full check of the body. */
void good_crossings(WaterRoadBench &b, const char *keys)
{
  b.run_ok();
  UT_CHECK(is_text(b.keys(), keys) && is_dry(b));
  UT_CHECK(int(b.corridor().gaps().size()) == b.items().size() && passes_body_check(b.object<Body>(2)));
}
bool is_near(double value, double wanted, double tolerance)
{
  if (std::fabs(value - wanted) <= tolerance) {
    return true;
  }
  fprintf(stderr, "  got %g, wanted %g\n", value, wanted);
  return false;
}

void test_crossing()
{
  /* A road that is high enough. The lowest lane is 15 cm below the line. */
  WaterRoadBench high(over_valley(0, 12));
  good_crossings(high, "tarn");
  UT_CHECK(is_near(high.number_at("from", 0), 136.75, 0.5) && is_near(high.number_at("to", 0), 163.25, 0.5));
  UT_CHECK(high.number_at("level", 0) == 8 && is_near(high.number_at("height", 0), 10.15, 1e-3));
  const Frame frame = station_frame(high.items(), 0);
  UT_CHECK(is_near(frame.at[0], 0, 0.3) && is_near(frame.at[1], 20, 1e-3) && is_near(frame.at[2], 12, 1e-6));
  UT_CHECK(high.r.outputs[5].content_hash() == high.r.outputs[6].content_hash());

  /* a road that is too low for the water */
  WaterRoadBench low(over_valley(0, 8.5));
  good_crossings(low, "tarn");
  UT_CHECK(is_near(low.number_at("height", 0), 10.15, 1e-3) && is_near(low.path(5).heights().at(150), 10.15, 1e-3));

  /* one that is high enough for the water, but too low for walls at the ends, where the ground is at 9.7 m */
  WaterRoad deep = over_valley(0, 8.5);
  deep.numbers.room = 0;
  deep.numbers.margin = 8;
  WaterRoadBench walls(deep);
  good_crossings(walls, "tarn");
  UT_CHECK(is_near(walls.number_at("height", 0), 10.15, 0.15));

  /* A small move of the valley moves the ends, and the row stays the same one. */
  WaterRoadBench moved(over_valley(0.4, 12));
  good_crossings(moved, "tarn");
  UT_CHECK((*moved.items().ids())[0] == (*high.items().ids())[0]);

  /* The slopes reach farther than the lanes. */
  WaterRoad slanted = {
      straight(12.5, with_valleys([](double x, double y) { return std::fabs(x - 0.6 * (y - 20)); })),
      {{"tarn", 0, 20, 8}}};
  WaterRoadBench slopes(slanted);
  good_crossings(slopes, "tarn");
  const double length = slopes.number_at("to", 0) - slopes.number_at("from", 0);
  UT_CHECK(length > 35 && length < 70);
  /* without a margin the walls stand right beside the water */
  slanted.numbers.margin = 0;
  WaterRoadBench beside(slanted);
  good_crossings(beside, "tarn");
  UT_CHECK(beside.number_at("from", 0) > slopes.number_at("from", 0));
}

void test_crossings()
{
  /* a brook, and a lake with two arms that are joined south of the road */
  const auto arms = [](double x, double y) {
    const double between = x > 10 && x < 60 ? std::fabs(y + 70) : 1000;
    return std::min({std::fabs(x + 60), std::fabs(x - 10), std::fabs(x - 60), between});
  };
  WaterRoadBench twice({straight(12, with_valleys(arms)), {{"tarn", 10, 0, 8}, {"brook", -60, 0, 8}}});
  good_crossings(twice, "brook, tarn, tarn 2");

  /* a river, which has no key of its own */
  const auto two = [](double x, double) { return std::min(std::fabs(x + 60), std::fabs(x - 30)); };
  WaterRoadBench river({straight(12, with_valleys(two)),
                        {{"brook", -60, 0, 8}},
                        {{"a", 30, -160, 8.05}, {"b", 30, 160, 7.95}}});
  good_crossings(river, "brook, river");
  UT_CHECK(is_near(river.number_at("level", 1), 7.998, 0.0015));

  /* two rivers in bends */
  WaterRoadBench bends({over_rivers(std::nullopt), {{"brook", 75, 0, 98.4}, {"river", -20, -30, 98.4}}});
  good_crossings(bends, "river, brook");

  /* No water: the line stays the same one, and the road has no gaps. */
  WaterRoad dry = over_valley(0, 12);
  dry.lakes = {};
  WaterRoadBench none(dry);
  good_crossings(none, "");
  UT_CHECK(none.r.outputs[5].content_hash() == none.r.outputs[6].content_hash());
}

/* A river that falls by 4%, like the ground. The road has to go up for it, so its slopes get wider and reach water
 * farther up the river, which is higher. */
void test_falling_river()
{
  constexpr double kFall = 0.04;
  Heights ground = with_valleys([](double x, double) { return std::fabs(x); });
  for (int row = 0; row < ground.rows; row++) {
    for (int column = 0; column < ground.columns; column++) {
      ground.at(row, column) -= kFall * 5 * (row - 30);
    }
  }
  const PathPoints river = {{"a", 0, -160, 8 + 160 * kFall}, {"b", 0, 160, 8 - 160 * kFall}};
  WaterRoadBench b({straight(11.2, ground), {}, river, {6, 0.5}});
  good_crossings(b, "river");
  /* With the least slopes the foot is at y = 13.25 m, where the water is at 7.47 m. */
  const double level = b.number_at("level", 0), highest = highest_water(b, 0);
  UT_CHECK(level > 7.8 && level > highest - 0.002 && level < highest + 0.03);
  UT_CHECK(is_near(b.number_at("height", 0), level + 6.15, 2e-3));
}

void test_crossings_at_the_edge()
{
  /* The shore is 4 m from the edge, so there isn't room for the whole margin. */
  WaterRoadBench close(over_valley(-86, 12));
  good_crossings(close, "tarn");
  UT_CHECK(is_near(close.number_at("from", 0), 51.3, 0.35));
  const auto refuses = [](const WaterRoad &c, const char *part) {
    return WaterRoadBench(c).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses(over_valley(-92, 12), "too close to where the road enters the tile. The edge of the tile cuts the "));
  UT_CHECK(refuses(over_valley(92, 12), "too close to where the road leaves the tile. The edge of the tile cuts the "));

  /* other things that are refused */
  WaterRoad wrong = over_valley(0, 12);
  wrong.numbers.room = -1;
  UT_CHECK(refuses(wrong, "water.crossings: the room above the water is -1 m, and only 0 to 1000 m are possible"));
  wrong.numbers = {2, 1001};
  UT_CHECK(refuses(wrong, "water.crossings: the margin is 1001 m, and only 0 to 1000 m are possible"));
  wrong.numbers = {2, 3, 0.5};
  UT_CHECK(refuses(wrong, "water.crossings: the length of a ramp is 0.5 m, and only 1 to 10000 m are possible"));
  wrong.numbers = {};
  wrong.other_ground = true;
  UT_CHECK(refuses(wrong, "water.crossings: the water was made for another terrain."));
}

/* A piece that is so long and bent that a straight line between its ends goes through blocks that stay. It gets
 * corners between its ends, and no more faces. */
void test_bend()
{
  RoadCase road = straight(10.2);
  road.points = {{"a", -150, -45}, {"b", 45, -45, 90, 0}, {"c", 45, 150}};
  road.heights[1].distance = SecondLine(road.points).length;
  road.fit.step = 400;
  PlacedBench b(with_ground(road, 2));
  good_road(b);
  const Corridor &c = b.corridor();
  UT_CHECK(is_text(station_name(c.stations[0]), "after b 0") && c.stations.size() == 1);
  const RoadPlaces places(c);
  const road::Border &foot = c.borders[c.foot(kRight)];
  const auto at = [&](double s) { return places.at(s, foot.offset.eval(s)); };
  const Spot from = at(foot.enter), to = at(c.stations[0].at);
  double most = 0;
  for (double s = foot.enter; s < c.stations[0].at; s += 8192) {
    const Spot p = at(s);
    most = std::max(most, std::fabs((p.x - from.x) * (to.y - from.y) - (p.y - from.y) * (to.x - from.x)) /
                              std::hypot(to.x - from.x, to.y - from.y));
  }
  UT_CHECK(most > 10);
  /* the first lane piece, whose loop has more than its four ends */
  const BodyParts parts = parts_for(b.body());
  for (int f = 0; f < int(parts.faces.size()); f++) {
    UT_CHECK(!(parts.faces[f].id == (*b.faces().ids())[2]) || parts.loop_sizes[f] == 12);
  }
}

/* No line shows where two pieces of a lane or a slope meet, as both have the normals of the surface there. */
void test_normals()
{
  for (const RoadCase &road : {curved(), through_corner()}) {
    PlacedBench b(with_ground(road));
    b.run_ok();
    shape::PlacedBody placed;
    placed.body = b.r.outputs[0].shared_object();
    shape::PlacedMesh m;
    string why;
    UT_CHECK(shape::build_placed_mesh({&placed, 1}, shape::MeshLimits(), m, why));
    std::map<PersistentId, std::string> strips; /* the name of the lane or slope, by the id of a piece */
    for (int i = 0; i < b.faces().size(); i++) {
      if (b.faces().find("number")->whole(i) >= 0) {
        strips[(*b.faces().ids())[i]] =
            std::string(b.faces().find("class")->text(i)) + " " + std::string(b.faces().find("key")->text(i));
      }
    }
    std::map<std::pair<std::string, std::array<float, 3>>, std::array<float, 3>> met;
    int shared = 0;
    double most = 0;
    for (size_t p = 0; p < m.parts.size(); p++) {
      const auto strip = strips.find(m.face(m.parts[int(p)].face).face_id);
      if (strip == strips.end()) {
        continue;
      }
      for (uint32_t v = m.parts[int(p)].first_vertex; v < m.vertex_end(p); v++) {
        const float *at = m.positions.data() + 3 * size_t(v), *n = m.normals.data() + 3 * size_t(v);
        const auto [it, first] =
            met.try_emplace({strip->second, {at[0], at[1], at[2]}}, std::array<float, 3>{n[0], n[1], n[2]});
        shared += !first;
        most = std::max(
            most, std::hypot(double(it->second[0] - n[0]), double(it->second[1] - n[1]), double(it->second[2] - n[2])));
      }
    }
    UT_CHECK(shared > 20 && most < 1e-4);
  }
}

/* ---- Which blocks go ---- */

/* The ground of a tile of 200 m with 8 by 8 blocks, and which of them stay beside an outline in metres. A row of
 * blocks is a line of the text, the northern one first. */
struct BlockBench {
  GroundBench bench = GroundBench(level(), {5, 10, 5});
  road::Ground ground;
  road::OpenGround open;
  string why;

  BlockBench()
  {
    bench.run_ok();
    UT_CHECK(road::read_ground(bench.body(), ground, why));
    UT_CHECK(ground.half_x == 100 * 8192 && ground.half_y == 100 * 8192 && ground.faces.blocks.size() == 64);
  }
  std::string stay(const std::vector<std::array<double, 4>> &pieces)
  {
    Vector<road::OutlinePiece> outline;
    for (const std::array<double, 4> &p : pieces) {
      outline.append({{p[0] * 8192, p[1] * 8192}, {p[2] * 8192, p[3] * 8192}});
    }
    open = road::OpenGround();
    if (!road::open_ground(ground, outline, open, why)) {
      return why.c_str();
    }
    std::string rows[8];
    for (std::string &row : rows) {
      row = "........";
    }
    for (int b = 0; b < 64; b++) {
      const uint32_t first = ground.first[int(ground.faces.blocks[b])];
      double x = 0, y = 0;
      for (uint32_t i = 0; i < 4; i++) {
        const road::Place p = ground.place(ground.parts.corners[int(first + i)]);
        x += p.x / 4 / 8192;
        y += p.y / 4 / 8192;
      }
      rows[7 - int((y + 100) / 25)][size_t((x + 100) / 25)] = open.stays[b] ? '#' : '.';
    }
    std::string out;
    for (const std::string &row : rows) {
      out += row + "\n";
    }
    return out;
  }
};
void test_blocks()
{
  BlockBench b;
  /* 10 m from the outline, and a little more */
  UT_CHECK(is_text(b.stay({{12.5, 12.5, 12.5, 12.5}}),
                   "########\n########\n########\n####.###\n########\n########\n########\n########\n"));
  UT_CHECK(b.open.ring.size() == 4 && !b.open.ring[0].at_edge);
  UT_CHECK(is_text(b.stay({{9.9, 12.5, 14, 12.5}}),
                   "########\n########\n########\n###..###\n########\n########\n########\n########\n"));
  /* round four blocks, which are cut off */
  const std::vector<std::array<double, 4>> round = {
      {-37.5, -37.5, 37.5, -37.5}, {37.5, -37.5, 37.5, 37.5}, {37.5, 37.5, -37.5, 37.5}, {-37.5, 37.5, -37.5, -37.5}};
  UT_CHECK(is_text(b.stay(round), "########\n########\n##....##\n##....##\n##....##\n##....##\n########\n########\n"));
  UT_CHECK(b.open.ring.size() == 16);
  /* The blocks beside these two would only touch at a corner. The southern one goes. */
  UT_CHECK(is_text(b.stay({{-12.5, -12.5, -12.5, -12.5}, {12.5, 12.5, 12.5, 12.5}}),
                   "########\n########\n########\n####.###\n###..###\n########\n########\n########\n"));
  UT_CHECK(is_text(b.stay({{12.5, -12.5, 12.5, -12.5}, {-12.5, 12.5, -12.5, 12.5}}),
                   "########\n########\n########\n###.####\n###..###\n########\n########\n########\n"));
  /* from edge to edge */
  UT_CHECK(is_text(b.stay({{-100, 12.5, 100, 12.5}}),
                   "########\n########\n########\n........\n########\n########\n########\n########\n"));
  int at_edge = 0;
  for (const road::OpenGround::Corner &corner : b.open.ring) {
    at_edge += corner.at_edge;
  }
  UT_CHECK(b.open.ring.size() == 18 && at_edge == 2);
  /* two holes */
  UT_CHECK(!b.stay({{-87.5, 0, -87.5, 0}, {87.5, 0, 87.5, 0}}).empty() && b.why.size() > 0);
}

/* ---- Ids ---- */

void test_ids()
{
  const PlaceCase c = with_ground(curved());
  PlacedBench b(c);
  b.run_ok();
  const PlacedNames before(b);
  for (const PlacedChange &change : placed_changes(c)) {
    bool made = false;
    const std::string wrong = check_change(c, before, change, 0, made);
    if (!made || !wrong.empty()) {
      fprintf(stderr, "%s: %s\n", change.name, made ? wrong.c_str() : "refused");
    }
    UT_CHECK(made && wrong.empty());
  }
}

/* The name of a gap is its key, so the faces keep their ids when it moves, and those of other gaps do too. */
void test_gap_ids()
{
  const PlaceCase c = with_ground(over_rivers());
  PlacedBench b(c);
  b.run_ok();
  const PlacedNames before(b);
  const auto with = [](const GapsOf &gaps) { return [gaps](PlaceCase &other) { other.road.fit.gaps = gaps; }; };
  const GapOf brook = {"brook", 235, 262}, river = {"river", 118, 150};
  const PlacedChange changes[] = {
      {"a gap moved by 1 m", with({{"river", 119, 151}, brook}), {}},
      {"a gap moved by 6 m", with({{"river", 112, 144}, brook}), {}},
      {"a longer gap", with({{"river", 118, 156}, brook}), {}},
      {"the rows in another order", with({brook, river}), {}},
      {"walls of another material", [](PlaceCase &other) { other.road.fit.wall_material = "brick"; }, {}},
      {"30 cm higher",
       [](PlaceCase &other) {
         for (HeightAt &at : other.road.heights) {
           at.height += 0.3;
         }
       },
       {}},
      {"one more gap", with({river, {"new", 190, 200}, brook}), {"gap new "}},
      {"another key", with({{"stream", 118, 150}, brook}), {"gap river ", "gap stream "}},
      /* the middle of the second bend was in the gap that goes away */
      {"one gap less", with({river}), {"gap brook ", "after c "}},
  };
  for (const PlacedChange &change : changes) {
    bool made = false;
    const std::string wrong = check_change(c, before, change, 0, made);
    if (!made || !wrong.empty()) {
      fprintf(stderr, "%s: %s\n", change.name, made ? wrong.c_str() : "refused");
    }
    UT_CHECK(made && wrong.empty());
  }
}

/* The same road in a group, in a group of that one, and without one. Each has ids of its own, and everything else is
 * the same, also what random numbers are drawn from. */
void test_groups()
{
  const OpTable &table = line_table();
  const PlaceCase c = with_ground(straight(11));
  DefMaker inner(table, "d1"), outer(table, "d2"), root(table, "d3");
  const auto add_all = [&](DefMaker &d) {
    const RoadNodes road = add_road(d, c.road);
    const std::string placed = add_place(d, add_ground_for(d, road.terrain, c), road.corridor);
    d.out("body", placed);
    d.out("coll", other_output(placed, "faces"));
  };
  const auto pass = [](DefMaker &d, const std::vector<std::string> &from) {
    d.out("body", from[0]);
    d.out("coll", from[1]);
  };
  add_all(inner);
  pass(outer, outer.group("d1", 2));
  pass(root, root.group("d1", 2));
  pass(root, root.group("d2", 2));
  add_all(root);
  RoadBench b({&inner, &outer, &root});
  b.run_ok();
  std::set<PersistentId> all;
  size_t count = 0;
  std::string keys[3];
  for (int i = 0; i < 3; i++) {
    const std::set<PersistentId> ids = ids_of(*b.r.outputs[2 * i].object());
    all.insert(ids.begin(), ids.end());
    count += ids.size();
    const Collection &faces = b.coll(2 * i + 1);
    Hasher128 h(ident::tag::TestOnly);
    for (int row = 0; row < faces.size(); row++) {
      h.h128((*faces.draw_keys())[row]).str(faces.find("key")->text(row));
    }
    keys[i] = hash_text(h.finish());
  }
  UT_CHECK(all.size() == count && keys[0] == keys[1] && keys[0] == keys[2]);
}

/* ---- Saving ---- */

void test_saved()
{
  const SavedForm form(shape::kBodyType, line_table());
  PlacedBench b(with_ground(curved()));
  b.run_ok();
  UT_CHECK(form.check(b.body(), 4999) >= 0);
  form.check_rename(b.body());
  /* nothing of the blocks and edges that are gone is saved */
  string why;
  const ObjectPtr again = form.read(form.bytes(b.body()), why);
  UT_CHECK(again && b.body().k.geom.live_count() == static_cast<const Body &>(*again).k.geom.live_count());

  /* one with gaps, whose ground beside the road has a hole */
  PlacedBench gaps(with_ground(over_rivers()));
  gaps.run_ok();
  UT_CHECK(form.check(gaps.body(), 4999) >= 0);
  form.check_rename(gaps.body());
}

/* ---- What is refused ---- */

void test_refused()
{
  const PlaceCase plain = with_ground(straight(10));
  /* too close to the bottom, which is at -10 m */
  PlaceCase low = with_ground(straight(-9.05, hills()));
  low.road.ground = level(3);
  low.road.heights = {{0, 3}, {90, 3}, {150, -5}, {210, 3}, {300, 3}};
  low.depth = 8;
  UT_CHECK(PlacedBench(low).fails(ErrorCode::OpFailed, "corridor.place: the road goes down to -"));
  UT_CHECK(PlacedBench(low).fails(ErrorCode::OpFailed,
                                  "and the bottom of the ground is at -5 m. There has to be at least 1 "
                                  "m between them, so terrain.body needs a larger `depth`"));
  low.depth = 12;
  PlacedBench deep(low);
  good_road(deep);

  /* other bodies: ground with a road, ground of another terrain, and a box */
  const auto fails = [&](const std::function<std::string(DefMaker &, const RoadNodes &)> &ground, const char *part) {
    RoadBench b;
    DefMaker d(*b.table, "d1");
    const RoadNodes road = add_road(d, plain.road);
    d.out("body", add_place(d, ground(d, road), road.corridor));
    use_defs(b, {&d});
    return b.fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(
      fails([&](DefMaker &d,
                const RoadNodes &road) { return add_place(d, add_ground_for(d, road.terrain, plain), road.corridor); },
            "corridor.place: `ground` has a road already"));
  const auto other = [&](const std::function<void(RoadCase &)> &change) {
    return [&plain, change](DefMaker &d, const RoadNodes &) {
      RoadCase road = plain.road;
      change(road);
      const std::string terrain = d.add("terrain.grid", {{"heights", heights_value(road.ground, line_table())},
                                                         {"spacing", number(road.spacing)},
                                                         {"margin", whole(road.margin)}});
      return add_ground_for(d, terrain, plain);
    };
  };
  const char *another = "corridor.place: `ground` belongs to another terrain than `corridor`";
  UT_CHECK(fails(other([](RoadCase &c) { c.ground.at(0, 0) += 0.001; }), another));
  UT_CHECK(fails(other([](RoadCase &c) { c.spacing = 4; }), another));
  UT_CHECK(fails(other([](RoadCase &c) { c.margin = 5; }), another));
  UT_CHECK(fails(
      [](DefMaker &d, const RoadNodes &) {
        const std::string rows = d.add("height.rows", {{"items", height_list({{0, 3}})}});
        const std::string storeys = copy_column(d, rows, "key", "number");
        return add_finish(d, d.add("extrude", {{"profile", d.add("profile.rect", {})}, {"storeys", storeys}}));
      },
      "corridor.place: `ground` "));
}

/* A road and a ground of one terrain always make a body, so here the parts are changed before it is built. */
struct TestIds final : road::PlaceIds {
  PersistentId make(const road::PlaceName &name) override
  {
    const std::string station = name.station ? station_name(*name.station) : "";
    return test_id(name.what, station, name.key, name.number, name.of);
  }
};
void test_faults()
{
  PlacedBench b(with_ground(straight(11)));
  b.run_ok();
  const auto fault = [&](bool full, const std::function<void(BodyParts &, const road::PlacedRoad &)> &change) {
    string why;
    road::Ground ground;
    road::PlacedRoad road;
    TestIds ids;
    Body body;
    UT_CHECK(road::read_ground(b.body(2), ground, why));
    UT_CHECK(road::place_corridor(std::move(ground), b.corridor(), ids, road, why));
    change(road.parts, road);
    const bool good = road::build_placed(road, full, body, why);
    UT_CHECK(good == (why.size() == 0));
    return std::string(why.c_str());
  };
  const auto has = [](const std::string &text, const char *part) {
    const bool good = text.find(part) != std::string::npos;
    if (!good) {
      fprintf(stderr, "  got: %s\n  wanted: %s\n", text.c_str(), part);
    }
    return good;
  };
  UT_CHECK(is_text(fault(true, [](BodyParts &, const road::PlacedRoad &) {}), ""));
  /* the first corner of a face */
  const auto first_corner = [](const BodyParts &parts, int face) {
    int corner = 0;
    for (int f = 0; f < face; f++) {
      corner += int(parts.loop_sizes[f]);
    }
    return corner;
  };
  /* a lane without a line for an edge */
  UT_CHECK(has(fault(false,
                     [&](BodyParts &parts, const road::PlacedRoad &road) {
                       parts.lines[first_corner(parts, road.first_face + 8)] = litestl::attr::PoolRef();
                     }),
               "the road and the ground don't make a body: the lane \"right\" from 100 m on: "));
  /* the bottom above the ground beside the road */
  const auto lift = [](BodyParts &parts, const road::PlacedRoad &) {
    int64_t low = INT64_MAX;
    for (const BodyParts::Vertex &v : parts.vertices) {
      low = std::min(low, int64_t(v.at[2].raw));
    }
    for (BodyParts::Vertex &v : parts.vertices) {
      if (int64_t(v.at[2].raw) == low) {
        v.at[2].raw = 10 * 8192 + 4000;
      }
    }
  };
  const std::string quick = fault(false, lift), all = fault(true, lift);
  UT_CHECK(has(quick, "the faces don't enclose one space. With `check` = `full` the message says which faces"));
  UT_CHECK(has(quick, "the block of the ground with a corner at x "));
  UT_CHECK(has(all, "the faces don't enclose one space. "));
  UT_CHECK(has(all, " of the ground with a corner at x 100 and y -100 m: "));

  /* What a graph has added to the ground stays with the blocks. A column with our name doesn't. */
  string why;
  road::Ground ground;
  road::PlacedRoad road;
  TestIds ids;
  Body body;
  UT_CHECK(road::read_ground(b.body(2), ground, why));
  const int count = int(ground.parts.faces.size());
  CellsBuilder heights(CellType::Float, count), flags(CellType::Bool, count), numbers(CellType::Float, count);
  for (int i = 0; i < count; i++) {
    heights.add_float(i + 0.5);
    flags.add_bool(true);
    numbers.add_float(7);
  }
  ground.parts.columns.append({"flag", flags.finish(why)});
  ground.parts.columns.append({"height", heights.finish(why)});
  ground.parts.columns.append({"number", numbers.finish(why)});
  std::map<PersistentId, int> old;
  for (int i = 0; i < count; i++) {
    old[ground.parts.faces[i].id] = i;
  }
  UT_CHECK(road::place_corridor(std::move(ground), b.corridor(), ids, road, why));
  UT_CHECK(road::build_placed(road, false, body, why));
  const BodyParts parts = parts_for(body);
  UT_CHECK(parts.columns.size() == 3 && view(parts.columns[2].name) == "number");
  for (int f = 0; f < int(parts.faces.size()); f++) {
    const auto at = old.find(parts.faces[f].id);
    const bool stays = at != old.end();
    UT_CHECK(parts.columns[0].cells->boolean(f) == stays);
    UT_CHECK(parts.columns[1].cells->number(f) == (stays ? at->second + 0.5 : 0));
    UT_CHECK(!stays || parts.columns[2].cells->whole(f) == -1);
  }
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "7b32ebcae8275a149876e71f0a93b0b6",
    "e8504181e96dfccaa5c3e77a9b55b247",
    "7cca6b12fe33fae6c417f3a5e1accdd3",
};
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  for (const RoadCase &road : {curved(), through_corner(), straight(104, hills())}) {
    PlacedBench b(with_ground(road));
    b.run_ok();
    Hasher128 h(ident::tag::TestOnly);
    h.str(SavedForm(shape::kBodyType, line_table()).bytes(b.body()));
    h.h128(b.r.outputs[0].content_hash()).h128(b.r.outputs[1].content_hash());
    out.push_back(hash_text(h.finish()));
  }
  return out;
}

} // namespace

int main(int argc, char **argv)
{
  const std::vector<std::string> got = all_hashes();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &hash : got) {
      printf("    \"%s\",\n", hash.c_str());
    }
    return 0;
  }
  test_level();
  test_shapes();
  test_level_gaps();
  test_gaps();
  test_crossing();
  test_crossings();
  test_falling_river();
  test_crossings_at_the_edge();
  test_bend();
  test_normals();
  test_blocks();
  test_ids();
  test_gap_ids();
  test_groups();
  test_saved();
  test_refused();
  test_faults();
  for (size_t i = 0; i < got.size(); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
  return ut_test_end();
}
