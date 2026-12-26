#pragma once

/* The two proof graphs of docs/plans/2026-12-25-terrain-and-road/proof.md made in a document, node by node and without
 * reading any file. docs/design/procedural-terrain.md explains the order of the nodes. */

#include "proc_barriers_proof.h"
#include "proc_building_proof.h"
#include "proc_proof_doc.h"

#include "../support/proc_terrain_proof.h"

#include "ubertopo/dcc/proc/height_commands.h"

namespace {

namespace tile = ubertopo::test::tile;

/* ---- The tile ---- */

struct RoadPoint {
  const char *key;
  double x, y, radius, transition;
};
/* What the two tiles have in different ways. */
struct TileNumbers {
  int block;
  std::vector<RoadPoint> points;
  /* Whether the road follows the ground. Otherwise it has the heights of the group `grades`. */
  bool follow;
};
/* 200 m x 200 m. The heights of the road are calculated. */
inline TileNumbers small_tile()
{
  return {5, {{"a", -160, -40, 0, 0}, {"b", -30, -30, 70, 20}, {"c", 50, 60, 60, 15}, {"d", 190, 50, 0, 0}}, false};
}
/* 2 km x 2 km. The road follows the ground. */
inline TileNumbers large_tile()
{
  return {10,
          {{"a", -1060, -400, 0, 0}, {"b", -350, -150, 350, 80}, {"c", 300, 350, 300, 80}, {"d", 1060, 250, 0, 0}},
          true};
}

/* The heights of a road that has one grade up to a distance and another one behind it, for each station. */
void add_grades(Recipe &r)
{
  RecipeDef &d = r.def("grades");
  declare(d, {{"stations", "coll"},
              {"start", "float"},
              {"first_grade", "float"},
              {"change_at", "float"},
              {"second_grade", "float"}});
  Steps s{d};
  const auto math = [&](const char *op, const Arg &a, const NamedArg &b) {
    return s.add("column.math", "values", {{"a", a}, b}, {Steps::text("op", op)});
  };
  const Arg distance = s.get(from_in(tile::kStations), "distance");
  const Arg first = math("mul", distance, {"number", from_in(tile::kFirstGrade)});
  const Arg behind = math("max", math("sub", distance, {"number", from_in(tile::kChangeAt)}), {"number", lit(0.0)});
  const Arg change =
      s.add("math.sub", "value", {{"a", from_in(tile::kSecondGrade)}, {"b", from_in(tile::kFirstGrade)}});
  const Arg grown = math("add", first, {"b", math("mul", behind, {"number", change})});
  give(d, "heights", "column", math("add", grown, {"number", from_in(tile::kStart)}));
}

struct Tile {
  Arg terrain, curve;
};
/* The ground, the road and their outputs. */
Tile add_tile(Recipe &r, RecipeDef &root, const TileNumbers &n)
{
  using test::kTileMargin;
  using test::kTileSpacing;
  add_grades(r);
  root.node(tile::kGrid, "terrain.grid", {{"spacing", lit(kTileSpacing)}, {"margin", lit(kTileMargin)}});
  const Arg terrain = at(tile::kGrid, "terrain");
  root.node(tile::kGround, "terrain.body",
            {{"terrain", terrain},
             {"block", lit(n.block)},
             {"material", lit("grass")},
             {"depth", lit(20.0)},
             {"earth", lit("earth")}});

  std::vector<Entry> points;
  for (const RoadPoint &p : n.points) {
    points.push_back({{"key", lit(p.key)},
                      {"x", lit(p.x)},
                      {"y", lit(p.y)},
                      {"radius", lit(p.radius)},
                      {"transition", lit(p.transition)}});
  }
  root.node(tile::kLine, "curve.alignment", {}, {entry_list(root, 0, "bend_point", "points", points).rest});
  const Arg line = at(tile::kLine, "curve");
  root.node(tile::kFollow, "ground.follow",
            {{"terrain", terrain}, {"curve", line}, {"spacing", lit(200.0)}, {"above", lit(0.3)}});
  root.node(tile::kRows, "curve.stations", {{"curve", line}, {"spacing", lit(60.0)}, {"anchor", lit(0.0)}},
            {Steps::text("spread", "even")});
  const Arg rows = at(tile::kRows, "items");
  root.group(tile::kGrades, "grades",
             {{key(tile::kStations), rows},
              {key(tile::kStart), lit(103.0)},
              {key(tile::kFirstGrade), lit(0.02)},
              {key(tile::kChangeAt), lit(200.0)},
              {key(tile::kSecondGrade), lit(-0.03)}});
  root.node(tile::kDistances, "attr.get", {{"items", rows}}, {Steps::text("name", "distance")});
  root.node(
      tile::kProfile, "curve.profile",
      {{"curve", line}, {"at", rows}, {"distance", at(tile::kDistances, "values")}, {"height", at(tile::kGrades, 41)}});
  root.node(tile::kCurve, "switch.curve",
            {{"choice", lit(n.follow)}, {"no", at(tile::kProfile, "curve")}, {"yes", at(tile::kFollow, "curve")}});
  const Arg curve = at(tile::kCurve, "value");

  const struct {
    int node;
    const char *key, *side, *name, *material;
    double width, crossfall;
  } lanes[] = {{tile::kLeft, "left", "left", "lane", "asphalt", 3.5, -0.02},
               {tile::kLeftShoulder, "left shoulder", "left", "shoulder", "gravel", 1.5, -0.04},
               {tile::kRight, "right", "right", "lane", "asphalt", 3.5, -0.02},
               {tile::kRightShoulder, "right shoulder", "right", "shoulder", "gravel", 1.5, -0.04}};
  Arg last;
  for (const auto &lane : lanes) {
    std::vector<NamedArg> in = {{"key", lit(lane.key)},
                                {"crossfall", lit(lane.crossfall)},
                                {"class", lit(lane.name)},
                                {"material", lit(lane.material)}};
    if (lane.node != tile::kLeft) {
      in.push_back({"before", last});
    }
    const std::vector<Entry> widths = {{{"key", lit("0")}, {"distance", lit(0.0)}, {"width", lit(lane.width)}}};
    root.node(lane.node, "road.lane", in,
              {Steps::text("side", lane.side), entry_list(root, 0, "lane_width", "widths", widths).rest});
    last = at(lane.node, "lanes");
  }
  root.node(tile::kFit, "corridor.fit",
            {{"terrain", terrain},
             {"curve", curve},
             {"lanes", last},
             {"cut", lit(1.5)},
             {"fill", lit(2.0)},
             {"verge", lit(1.0)},
             {"limit", lit(40.0)},
             {"step", lit(50.0)},
             {"material", lit("bank")}});
  root.node(tile::kPlaced, "corridor.place",
            {{"ground", at(tile::kGround, "body")}, {"corridor", at(tile::kFit, "corridor")}},
            {Steps::text("check", "quick")});
  root.node(tile::kPart, "proto.make.body", {{"content", at(tile::kPlaced, "body")}});
  root.node(tile::kFrame, "frame.make", {{"at", lit(0.0, 0.0, 0.0)}});
  root.node(tile::kItems, "place.set",
            {{"prototype", at(tile::kPart, "prototype")}, {"frame", at(tile::kFrame, "frame")}});

  root.out(tile::kTile + 1, "tile", "coll");
  root.out(tile::kFaces + 1, "faces", "coll");
  root.out(tile::kDeepestCut + 1, "deepest_cut", "float");
  root.out(tile::kHighestFill + 1, "highest_fill", "float");
  root.result(tile::kTile + 1, at(tile::kItems, "items"));
  root.result(tile::kFaces + 1, at(tile::kPlaced, "faces"));
  root.result(tile::kDeepestCut + 1, at(tile::kFit, "deepest_cut"));
  root.result(tile::kHighestFill + 1, at(tile::kFit, "highest_fill"));
  return {terrain, curve};
}

inline Recipe tile_recipe(const TileNumbers &n)
{
  Recipe r("tile");
  add_tile(r, r.def("tile"), n);
  return r;
}

/* ---- Beside the road ---- */

/* A post for each station between two distances. `side` is how far to the left of the road's line they stand, and `up`
 * how much higher than it. */
void add_posts(Recipe &r)
{
  RecipeDef &d = r.def("posts");
  declare(d, {{"stations", "coll"},
              {"from", "float"},
              {"to", "float"},
              {"side", "float"},
              {"up", "float"},
              {"height", "float"},
              {"material", "string"}});
  Steps s{d};
  const Arg distance = s.get(from_in(tile::kPlaces), "distance");
  const auto compare = [&](const char *op, int input) {
    return s.add("column.compare", "flags", {{"a", distance}, {"number", from_in(input)}}, {Steps::text("op", op)});
  };
  const Arg inside = s.logic("and", compare("greater", tile::kFrom), compare("less", tile::kTo));
  const Arg places = s.add("filter", "match", {{"items", from_in(tile::kPlaces)}, {"flags", inside}});
  const Arg shift =
      s.add("frame.make", "frame", {{"at", place(s, lit(0.0), from_in(tile::kSide), from_in(tile::kUp))}});
  const Arg beside = s.add("place.turn", "items", {{"items", places}, {"by", shift}});
  const Arg height = from_in(tile::kHeight);
  const Arg side = section(s, 201, false,
                           {{"foot", lit(0.0), lit(0.0), "foot"},
                            {"edge", lit(0.05), lit(0.0), "post"},
                            {"top", lit(0.05), height, "top"},
                            {"end", lit(0.0), height, ""}});
  const Arg post = part(s, turned(s, side, lit(8), from_in(tile::kMaterial)), 0, {});
  give(d, "posts", "coll", s.add("place.at", "items", {{"frames", beside}, {"prototype", post}}));
}

inline Recipe road_side_recipe()
{
  Recipe r("site");
  RecipeDef &root = r.def("site");
  const Tile ground = add_tile(r, root, small_tile());

  /* the power line of plan 6, on this ground */
  add_pole(r);
  add_equipment(r);
  add_conductors(r);
  const Arg line = path(root, tile::kPolePath, {{"a", -92, -84, 0}, {"b", 5, -70, 0}, {"c", 92, -4, 0}}, false);
  root.node(tile::kPoleRows, "curve.stations", {{"curve", line}, {"spacing", lit(40.0)}, {"anchor", lit(0.0)}},
            {Steps::text("spread", "even")});
  const Arg poles = at(tile::kPoleRows, "items");
  root.node(tile::kPoleGround, "ground.height", {{"terrain", ground.terrain}, {"at", poles}});
  RecipeDef &power_line = r.def("power_line");
  add_group(root, tile::kPowerLine, power_line, line_inputs(poles, at(tile::kPoleGround, "height")));
  fill_line(power_line);

  add_posts(r);
  root.node(tile::kPostRows, "curve.stations", {{"curve", ground.curve}, {"spacing", lit(12.5)}, {"anchor", lit(0.0)}},
            {Steps::text("spread", "exact")});
  for (const int side : {1, -1}) {
    /* 1 m from the edge between lane and shoulder, which is 0.07 m below the middle of the road */
    root.group(side > 0 ? tile::kLeftPosts : tile::kRightPosts, "posts",
               {{key(tile::kPlaces), at(tile::kPostRows, "items")},
                {key(tile::kFrom), lit(64.0)},
                {key(tile::kTo), lit(290.0)},
                {key(tile::kSide), lit(4.5 * side)},
                {key(tile::kUp), lit(-0.11)},
                {key(tile::kHeight), lit(1.0)},
                {key(tile::kMaterial), lit("plastic")}});
  }

  /* the building of plan 5: its middle is found from its own frame, and it moves up to the ground there */
  RecipeDef &building = r.def("building");
  add_group(root, tile::kBuilding, building, building_inputs(add_ell(root, -25, 38)));
  fill_building(building);
  const Arg house = at(tile::kBuilding, 31);
  root.node(tile::kToMiddle, "frame.make", {{"at", lit(6.0, 5.5, 0.0)}});
  root.node(tile::kMiddle, "place.turn", {{"items", house}, {"by", at(tile::kToMiddle, "frame")}});
  root.node(tile::kMiddleGround, "ground.height", {{"terrain", ground.terrain}, {"at", at(tile::kMiddle, "items")}});
  root.node(tile::kStanding, "place.offset", {{"items", house}, {"heights", at(tile::kMiddleGround, "height")}});

  const std::pair<const char *, Arg> outputs[] = {
      {"poles", at(tile::kPowerLine, 41)},        {"arms", at(tile::kPowerLine, 42)},
      {"insulators", at(tile::kPowerLine, 43)},   {"conductors", at(tile::kPowerLine, 44)},
      {"earth_wires", at(tile::kPowerLine, 45)},  {"posts_left", at(tile::kLeftPosts, 41)},
      {"posts_right", at(tile::kRightPosts, 41)}, {"building", at(tile::kStanding, "items")}};
  int64_t id = tile::kPoles + 1;
  for (const auto &[name, value] : outputs) {
    root.out(id, name, "coll");
    root.result(id++, value);
  }
  return r;
}

/* ---- Documents ---- */

/* A new block with these heights. */
inline cd::PropValue add_heights_block(Doc &d, const test::Heights &h)
{
  const auto bytes = std::span(reinterpret_cast<const uint8_t *>(h.z.data()), h.z.size() * sizeof(double));
  const cd::Result<cd::PropertyBag> out = d.run(dcc::kNewHeightsCommand, {{"rows", cd::PropValue::ofInt(h.rows)},
                                                                          {"columns", cd::PropValue::ofInt(h.columns)},
                                                                          {"values", cd::PropValue::ofBytes(bytes)}});
  UT_CHECK(out.ok() && out->get("block"));
  return *out->get("block");
}
/* Another block for the ground. One undo step. */
inline bool use_heights(Doc &d, const Graph &root, const cd::PropValue &block)
{
  return d.edit(root, "Heights",
                [=](cd::GraphEdit &g) { return g.setParam(cd::NodeId{tile::kGrid}, "heights", block); });
}

/* A document with one of the graphs and its ground. */
struct TileDoc : ProofDoc {
  cd::PropValue heights;

  TileDoc(Recipe made, const test::Heights &h, uint64_t seed = 0, bool undoable = false)
      : ProofDoc(std::move(made), test::output_hashes, seed, undoable), heights(add_heights_block(*this, h))
  {
    UT_CHECK(use_heights(*this, root, heights));
  }
  /* Another literal in the root. One undo step. */
  bool give(int64_t node, const char *input, const cd::PropValue &v)
  {
    return edit(root, "Change", [=](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{node}, input, v); });
  }
};

} // namespace
