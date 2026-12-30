#pragma once

/* The graph data/proc/curved_parts.*: a tower with balconies, a curved terrace with lamps, and a curved garden wall with
 * posts (docs/plans/2026-12-29-graph-bending/stage-5-places.md). Its copy in data/proc/kept/ holds place.twist and
 * place.bend. It needs the ops of product_table(). */

#include "proc_curved_street.h"

namespace ubertopo::test {

namespace curved_parts {
/** The outputs, three assemblies. */
enum Output { kTower, kTerrace, kGarden, kOutputs };
constexpr int kLevels = 6, kHouses = 6;
constexpr double kHouse = 6, kTwist = 48, kLean = -9, kTerraceAngle = 40, kGardenAngle = -70;
/** The garden wall is bent from 3 m on, for 24 of its 30 m. */
constexpr double kGardenStart = 3, kGardenExtent = 24;
} // namespace curved_parts

/** A row of @p count frames: number n is at @p from + n * @p step, and its x direction is @p heading. */
inline std::string add_line(DefMaker &d, int count, const std::array<double, 3> &from, const std::array<double, 3> &step,
                            const std::array<double, 3> &heading)
{
  const std::string rows = d.add("series", {{"first", whole(0)}, {"count", whole(count)}});
  const std::string numbers = get_column(d, rows, "number");
  std::map<std::string, From> at;
  const char *const names[] = {"x", "y", "z"};
  for (size_t c = 0; c < 3; c++) {
    const std::string steps =
        d.add("column.math", {{"a", numbers}, {"op", "mul"}, {"number", number(step[c])}});
    at.emplace(names[c], d.add("column.math", {{"a", steps}, {"op", "add"}, {"number", number(from[c])}}));
  }
  const std::string places = d.add("column.vec3", at);
  return set_column(d, rows, "frame",
                    d.add("column.frame",
                          {{"at", places}, {"x_axis", vector_value(heading[0], heading[1], heading[2])}}));
}

/** The inputs of a twist or a bend besides the shape or the table. No axis: the origin with z up. */
struct Change {
  std::string axis;
  From angle;
  double extent = 0;
  int bands = 0;
};
inline std::string add_change(DefMaker &d, const char *op, const char *input, const std::string &changed, const Change &c)
{
  std::map<std::string, From> given = {
      {input, changed}, {"angle", c.angle}, {"extent", number(c.extent)}, {"bands", whole(c.bands)}};
  if (!c.axis.empty()) {
    given.emplace("axis", c.axis);
  }
  return d.add(op, given);
}

/** A tower that twists and leans. Two sides have a balcony at each floor, on a cut, and a lamp in each storey, between
 * two cuts. The parts of the second side are mirrored. */
inline DefMaker parts_tower()
{
  using namespace curved_parts;
  DefMaker d(product_table(), "d1");
  const Change twist = {"", d.in("float", "twist"), 3.0 * kLevels, kLevels};
  const Change lean = {"", d.in("float", "lean"), 3.0 * kLevels, kLevels};
  const std::string block = add_windows(d, add_block(d, -7, -6, 14, 12, kLevels, 3), 3);
  const std::string twisted = add_change(d, "shape.twist", "shape", block, twist);
  const std::string leaning = add_change(d, "shape.bend", "shape", twisted, lean);
  const std::string origin = d.add("frame.make", {});
  const std::string tower = add_placed(d, add_prototype(d, add_checked(d, leaning, false)), origin);

  const std::string around = add_axis(d, {0, 0, 0}, {-1, 0, 0}, {0, 0, 1});
  /* each side has its own rows, because a table can't have a row twice */
  const auto on_walls = [&](int count, const std::array<double, 3> &from, const std::string &prototype) {
    const std::string first = add_line(d, count, from, {0, 0, 3}, {1, 0, 0});
    const std::string one = add_instances(d, first, prototype);
    const std::string second = add_line(d, count, from, {0, 0, 3}, {1, 0, 0});
    const std::string other = add_move(d, add_instances(d, second, prototype), around, true);
    const std::string both = add_merged(d, one, other);
    return add_change(d, "place.bend", "items", add_change(d, "place.twist", "items", both, twist), lean);
  };
  const std::string balconies = on_walls(kLevels - 1, {7, -1.2, 3}, add_box_part(d, {1.2, 2.4, 0.15}, 0, {}));
  const std::string lamps = on_walls(kLevels, {7, 3, 2}, add_box_part(d, {0.15, 0.1, 0.3}, 0, {}));
  d.out("assembly", add_tables(d, {{"tower", tower}, {"balconies", balconies}, {"lamps", lamps}}), "parts");
  return d;
}

/** A curved terrace with a lamp in the middle of each house, a downpipe between the houses, on the cuts, and bollards
 * on the street, which begin before the terrace and end beyond it. */
inline DefMaker parts_terrace()
{
  using namespace curved_parts;
  DefMaker d(product_table(), "d2");
  const From angle = d.in("float", "angle");
  const Change bend = {add_axis(d, {0, 0, 0}, {0, 1, 0}, {1, 0, 0}), angle, kHouse * kHouses, kHouses};
  const std::string block = add_windows(d, add_block(d, 0, 0, kHouse * kHouses, 9, 2, 3), 3);
  const std::string bent = add_change(d, "shape.bend", "shape", block, bend);
  const std::string origin = d.add("frame.make", {});
  const std::string terrace = add_placed(d, add_prototype(d, add_checked(d, bent, false)), origin);

  const auto follow = [&](const std::string &places, const std::string &prototype) {
    return add_change(d, "place.bend", "items", add_instances(d, places, prototype), bend);
  };
  const std::string middles = add_line(d, kHouses, {kHouse / 2, 0, 2.4}, {kHouse, 0, 0}, {0, -1, 0});
  const std::string lamps = follow(middles, add_box_part(d, {0.2, 0.1, 0.3}, 0, {}));
  const std::string ends = add_line(d, kHouses + 1, {0, 0, 0}, {kHouse, 0, 0}, {0, -1, 0});
  const std::string pipes = follow(ends, add_box_part(d, {0.1, 0.1, 6}, 0, {}));
  const std::string street = add_line(d, 35, {-7.5, -2, 0}, {1.5, 0, 0}, {0, -1, 0});
  const std::string bollards = follow(street, add_box_part(d, {0.15, 0.15, 0.9}, 0, {}));
  d.out("assembly",
        add_tables(d, {{"terrace", terrace}, {"lamps", lamps}, {"downpipes", pipes}, {"bollards", bollards}}), "parts");
  return d;
}

/** A garden wall that is straight, curved and straight again, with posts on its top, and a lamp at the end of the curve.
 * The ops choose the number of bands. */
inline DefMaker parts_garden()
{
  using namespace curved_parts;
  DefMaker d(product_table(), "d3");
  const From angle = d.in("float", "angle");
  const Change bend = {add_axis(d, {kGardenStart, 0, 1.8}, {0, 1, 0}, {1, 0, 0}), angle, kGardenExtent, 0};
  const std::string bent = add_change(d, "shape.bend", "shape", add_block(d, 0, -0.15, 30, 0.3, 1, 1.8), bend);
  const std::string origin = d.add("frame.make", {});
  const std::string wall = add_placed(d, add_prototype(d, add_checked(d, bent, true)), origin);
  const std::string top = add_line(d, 60, {0.25, 0, 1.8}, {0.5, 0, 0}, {1, 0, 0});
  const std::string post = add_box_part(d, {0.06, 0.06, 0.8}, 0, {});
  const std::string posts = add_change(d, "place.bend", "items", add_instances(d, top, post), bend);
  const std::string lamp = add_placed(d, add_box_part(d, {0.2, 0.2, 0.2}, 0, {}), other_output(posts, "end"));
  d.out("assembly", add_tables(d, {{"wall", wall}, {"posts", posts}, {"lamp", lamp}}), "parts");
  return d;
}

/** The definitions of curved_parts: the three groups and the root. */
inline std::vector<DefMaker> curved_parts_defs()
{
  using namespace curved_parts;
  DefMaker d(product_table(), "d4");
  d.out("assembly", d.group("d1", 1, {number(kTwist), number(kLean)})[0], "tower");
  d.out("assembly", d.group("d2", 1, {number(kTerraceAngle)})[0], "terrace");
  d.out("assembly", d.group("d3", 1, {number(kGardenAngle)})[0], "garden");
  return {parts_tower(), parts_terrace(), parts_garden(), d};
}

} // namespace ubertopo::test
