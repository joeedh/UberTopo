#pragma once

/* The graph data/proc/curved_street.*: a road with a curve, a curved terrace beside it, a tower that twists and leans,
 * and lamps with bent arms (docs/plans/2026-12-29-graph-bending/stage-3-bend.md). Its copy in data/proc/kept/ holds
 * shape.twist and shape.bend, and older ops that no kept text had. It needs the ops of product_table(). */

#include "proc_mast_line.h"
#include "terrain_ground.h"

#include "ubertopo/gen/road/lanes.h"

namespace ubertopo::test {

namespace curved_street {
/** The outputs. `kMastPlace` is the place of the tower's mast on the tower's plan, a vec2, and `kGarden` has the faces of
 * the garden wall, which is switched off. */
enum Output { kTile, kTower, kTerrace, kLamps, kStands, kMastPlace, kGarden, kOutputs };
constexpr int kTowerStoreys = 6, kHouses = 6;
} // namespace curved_street

/** From 0 up to 1 and back, without a function of libm, so that every compiler gives the same bits. */
inline double height_step(int at, int period)
{
  const double t = double(at % period) / period;
  return 16 * t * t * (1 - t) * (1 - t);
}
/** A list of the type @p name of product_table(). */
inline Value product_list(const char *name, const std::vector<std::vector<Value>> &rows)
{
  const TypeId type = product_table().find_type(name);
  ListBuilder b(product_table().type(type)->list);
  for (const std::vector<Value> &row : rows) {
    b.append(row.data());
  }
  return list_value(type, b.finish());
}
/** A block of equal storeys on a box. The corner `a` is at (@p x, @p y). */
inline std::string add_block(DefMaker &d, double x, double y, double width, double depth, int storeys, double height)
{
  const auto corner = [](const char *key, double at_x, double at_y) {
    return std::vector<Value>{text_value(key), number(at_x), number(at_y), whole(0)};
  };
  const std::string plan =
      d.add("profile.make",
            {{"corners", product_list("corner", {corner("a", x, y), corner("b", x + width, y),
                                                 corner("c", x + width, y + depth), corner("d", x, y + depth)})}});
  const std::string rows = d.add("series", {{"first", whole(0)}, {"count", whole(storeys)}});
  const std::string none =
      d.add("column.math", {{"a", get_column(d, rows, "number")}, {"op", "mul"}, {"number", number(0)}});
  const std::string heights = d.add("column.math", {{"a", none}, {"op", "add"}, {"number", number(height)}});
  return d.add("extrude", {{"profile", plan}, {"storeys", set_column(d, rows, "height", heights)}});
}
inline std::string add_windows(DefMaker &d, const std::string &shape, double spacing)
{
  const std::string walls = add_filter(d, d.add("shape.faces", {{"shape", shape}}), "class", "wall");
  return d.add("face.openings", {{"shape", shape},
                                 {"openings", d.add("layout.grid", {{"walls", walls}, {"spacing", number(spacing)}})}});
}
inline std::string add_axis(DefMaker &d, const std::array<double, 3> &at, const std::array<double, 3> &x,
                            const std::array<double, 3> &z)
{
  return d.add("frame.make", {{"at", vector_value(at[0], at[1], at[2])},
                              {"x", vector_value(x[0], x[1], x[2])},
                              {"z", vector_value(z[0], z[1], z[2])}});
}
inline std::string add_checked(DefMaker &d, const std::string &shape, bool solid)
{
  Value inside, full;
  inside.i = solid;
  full.i = 1;
  return d.add("body.finish", {{"shape", shape}, {"inside", inside}, {"check", full}});
}
inline std::string add_prototype(DefMaker &d, const std::string &body)
{
  return d.add("proto.make.body", {{"content", body}});
}
inline std::string add_placed(DefMaker &d, const std::string &prototype, const std::string &frame)
{
  return d.add("place.set",
               {{"prototype", prototype}, {"frame", frame}, {"mirrored", flag_value(false)}, {"key", whole(0)}});
}

/** A lamp, an assembly of a pole whose arm is bent beyond the horizontal, and a head at the end of the arm. */
inline DefMaker street_lamp()
{
  DefMaker d(product_table(), "d3");
  const std::string bar = add_block(d, -0.06, -0.06, 0.12, 0.12, 1, 6.5);
  /* 4.3 m stay straight, 1.2 m are bent, and the last metre moves along */
  const std::string bent = d.add("shape.bend", {{"shape", bar},
                                                {"axis", add_axis(d, {0, 0, 4.3}, {0, 1, 0}, {0, 0, 1})},
                                                {"angle", number(100)},
                                                {"extent", number(1.2)}});
  /* In a variable, because compilers evaluate the arguments of a call in different orders. The nodes in the text would
   * have another order then. */
  const std::string origin = d.add("frame.make", {});
  const std::string pole = add_placed(d, add_prototype(d, add_checked(d, bent, true)), origin);
  const std::string head = add_placed(d, add_box_part(d, {0.2, 0.3, 0.1}, 1, {}), other_output(bent, "end"));
  d.out("assembly", add_tables(d, {{"poles", pole}, {"heads", head}}), "parts");
  return d;
}

/** A tower that twists with a band for each storey and then leans, and a mast that stands upright on its roof. */
inline DefMaker street_tower()
{
  using namespace curved_street;
  DefMaker d(product_table(), "d1");
  const std::string by = d.in("frame", "place");
  const std::string block = add_windows(d, add_block(d, -7, -6, 14, 12, kTowerStoreys, 3), 3);
  const std::string twisted =
      d.add("shape.twist", {{"shape", block}, {"angle", number(48)}, {"bands", whole(kTowerStoreys)}});
  const std::string bent =
      d.add("shape.bend", {{"shape", twisted}, {"angle", number(-9)}, {"bands", whole(kTowerStoreys)}});
  const std::string origin = d.add("frame.make", {});
  const std::string tower = add_placed(d, add_prototype(d, add_checked(d, bent, false)), origin);

  const std::string top = d.add("frame.split", {{"frame", other_output(bent, "end")}});
  const std::string x = d.add("vec.split3", {{"value", top}}), y = other_output(x, "y"), z = other_output(x, "z");
  const std::string stand = d.add("frame.make", {{"at", d.add("vec.make3", {{"x", x}, {"y", y}, {"z", z}})}});
  /* the middle 3 m of the mast are twisted the other way */
  const std::string bar = d.add("shape.twist", {{"shape", add_block(d, -0.1, -0.1, 0.2, 0.2, 1, 5)},
                                                {"axis", add_axis(d, {0, 0, 1}, {1, 0, 0}, {0, 0, 1})},
                                                {"angle", number(-180)},
                                                {"extent", number(3)}});
  const std::string mast = add_placed(d, add_prototype(d, add_checked(d, bar, true)), stand);
  const auto moved = [&](const std::string &items) {
    return d.add("place.move", {{"items", items}, {"by", by}, {"mirrored", flag_value(false)}});
  };
  d.out("assembly", add_tables(d, {{"tower", moved(tower)}, {"mast", moved(mast)}}), "parts");
  d.out("vec2", d.add("vec.make2", {{"x", x}, {"y", y}}), "place of the mast");
  return d;
}

/** A terrace of 6 houses that bends to the left, with or without windows, and a garden wall that bends the same way. */
inline DefMaker street_terrace()
{
  using namespace curved_street;
  DefMaker d(product_table(), "d2");
  const std::string angle = d.in("float", "angle"), windows = d.in("bool", "windows"), garden = d.in("bool", "garden");
  const std::string axis = add_axis(d, {0, 0, 0}, {0, 1, 0}, {1, 0, 0});
  const auto bent = [&](const std::string &shape) {
    return d.add("shape.bend", {{"shape", shape},
                                {"axis", axis},
                                {"angle", angle},
                                {"extent", number(6 * kHouses)},
                                {"bands", whole(kHouses)}});
  };
  const std::string block = add_block(d, 0, 0, 6 * kHouses, 9, 3, 3);
  const std::string body = d.add("switch.body", {{"choice", windows},
                                                 {"no", add_checked(d, bent(block), false)},
                                                 {"yes", add_checked(d, bent(add_windows(d, block, 3)), false)}});
  const std::string wall = bent(d.add(
      "switch.shape",
      {{"choice", garden}, {"no", d.add("shape.empty", {})}, {"yes", add_block(d, 0, 20, 6 * kHouses, 0.3, 1, 1.8)}}));
  d.out("proto", add_prototype(d, body), "terrace");
  d.out("coll", d.add("shape.faces", {{"shape", wall}}), "faces of the garden wall");
  return d;
}

/** The definitions of curved_street: the three groups and the root. */
inline std::vector<DefMaker> curved_street_defs()
{
  using namespace curved_street;
  const OpTable &t = product_table();
  DefMaker d(t, "d4");
  /* a tile of 240 m */
  const Heights heights(25, 25, [](int row, int column) {
    return double(int64_t((20 + 3 * height_step(column + 2, 31) + 2 * height_step(row + 7, 27)) * 100 + 0.5)) / 100;
  });
  const std::string ground =
      d.add("terrain.grid", {{"heights", heights_value(heights, t)}, {"spacing", number(10)}, {"margin", whole(2)}});

  /* the road: its points and the widths of a lane with a bay for parking come from nodes */
  std::string points = "none", widths = "none";
  const struct {
    const char *key;
    double x, y, radius, transition;
  } turns[] = {{"a", -105, -40, 0, 0}, {"b", 20, -40, 55, 12}, {"c", 84, 105, 0, 0}};
  for (const auto &p : turns) {
    points = d.add("bend_point.add", {{"before", points},
                                      {"key", text_value(p.key)},
                                      {"x", number(p.x)},
                                      {"y", number(p.y)},
                                      {"radius", number(p.radius)},
                                      {"transition", number(p.transition)}});
  }
  const double bay[][2] = {{50, 3.5}, {58, 5.5}, {100, 5.5}, {108, 3.5}};
  for (const auto &w : bay) {
    widths = d.add("lane_width.add", {{"before", widths},
                                      {"key", text_value(std::to_string(int(w[0])).c_str())},
                                      {"distance", number(w[0])},
                                      {"width", number(w[1])}});
  }
  const std::string curve =
      d.add("ground.follow", {{"terrain", ground}, {"curve", d.add("curve.alignment", {{"before", points}})}});
  const auto side = [&t](int which) {
    Value v;
    v.type = t.find_type(road::kSideType);
    v.i = which;
    return v;
  };
  const std::string left =
      d.add("road.lane", {{"key", text_value("left")}, {"side", side(road::kLeft)}, {"widths_before", widths}});
  const std::string lanes =
      d.add("road.lane", {{"before", left},
                          {"key", text_value("right")},
                          {"side", side(road::kRight)},
                          {"widths", product_list(road::kLaneWidthType, {{text_value("0"), number(0), number(3.5)}})}});
  const std::string corridor = d.add("corridor.fit", {{"terrain", ground}, {"curve", curve}, {"lanes", lanes}});
  const std::string body = d.add(
      "corridor.place", {{"ground", d.add("terrain.body", {{"terrain", ground}, {"material", text_value("grass")}})},
                         {"corridor", corridor}});
  const std::string origin = d.add("frame.make", {});
  d.out("coll", add_placed(d, add_prototype(d, body), origin), "tile");

  const std::vector<std::string> tower = d.group("d1", 2, {add_axis(d, {-60, 30, 22.4}, {3, 1, 0}, {0, 0, 1})});
  d.out("assembly", tower[0], "tower");

  const std::vector<std::string> terrace = d.group("d2", 2, {number(38), flag_value(true), flag_value(false)});
  d.out("coll", add_placed(d, terrace[0], add_axis(d, {-20, -20, 24.2}, {1, 0, 0}, {0, 0, 1})), "terrace");

  /* lamps beside the road */
  Value even;
  even.type = t.find_type(shape::kSpreadType);
  even.i = 1;
  const std::string stations = d.add("curve.stations", {{"curve", curve}, {"spacing", number(12)}, {"spread", even}});
  const std::string beside =
      d.add("place.turn", {{"items", stations}, {"by", add_axis(d, {0, -5, 0}, {1, 0, 0}, {0, 0, 1})}});
  const std::string lamp = d.group("d3", 1)[0];
  d.out("assembly", add_copies(d, lamp, beside, {}, t), "lamps");

  /* 5 to 8 stands for bicycles behind each lamp. They stand upright, and the lamps lean with the slope of the road. */
  const std::string split = d.add("column.split_frame", {{"values", get_column(d, beside, "frame")}});
  const std::string upright =
      set_column(d, beside, "frame", d.add("column.frame", {{"at", split}, {"x", other_output(split, "x")}}));
  const std::string counts = d.add(
      "column.floor",
      {{"a",
        d.add(
            "random.value",
            {{"items", beside}, {"seed", whole(7)}, {"from", number(5)}, {"to", number(8.99)}, {"name", "stands"}})}});
  const std::string each = d.add("series.each", {{"parents", beside}, {"first", whole(0)}, {"counts", counts}});
  const std::string seats =
      d.add("attr.join", {{"items", each}, {"from", upright}, {"by", "parent"}, {"prefix", "lamp_"}});
  const auto times = [&](double by) {
    return d.add("column.math", {{"a", get_column(d, seats, "number")}, {"op", "mul"}, {"number", number(by)}});
  };
  const std::string shifts =
      d.add("column.frame", {{"at", d.add("column.vec3", {{"x", times(0.8)}, {"y", times(0)}, {"z", times(0)}})}});
  const std::string kind = d.add("switch.proto", {{"choice", flag_value(true)},
                                                  {"no", add_box_part(d, {0.1, 0.1, 0.9}, 0, {})},
                                                  {"yes", add_box_part(d, {0.05, 0.7, 0.8}, 0, {})}});
  const std::string places = add_without(d, copy_column(d, seats, "lamp_frame", "frame"), "lamp_frame");
  d.out("coll", add_instances(d, d.add("place.turn", {{"items", places}, {"each", shifts}}), kind), "stands");
  d.out("vec2", tower[1], "place of the mast");
  d.out("coll", terrace[1], "faces of the garden wall");
  /* a text has the groups in the order in which the root uses them */
  return {street_tower(), street_terrace(), street_lamp(), d};
}

} // namespace ubertopo::test
