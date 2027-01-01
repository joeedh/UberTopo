#pragma once

/* For the tests of water.crossings: roads that find the water themselves, from the ground to the finished body. */

#include "placed_road.h"

#include "ubertopo/gen/water/shore.h"

namespace ubertopo::test {

/** A place with water, and its level. */
struct LakeAt {
  std::string key;
  double x, y, level;
};
using LakesAt = std::vector<LakeAt>;

/** The numbers of water.crossings that the tests change. Those of the slopes come from the road. */
struct CrossingNumbers {
  double room = 2, margin = 3, ramp = 60;
};
struct WaterRoad {
  /** Without gaps, as those come from water.crossings. */
  RoadCase road;
  LakesAt lakes;
  /** The middle of a river's surface. It comes after the lakes. */
  PathPoints river = {};
  CrossingNumbers numbers = {};
  /** The water is that of another ground. */
  bool other_ground = false;
};

/** The outputs: 0 the table of water.crossings, 1 the corridor, 2 the body, 3 the terrain, 4 the water, 5 the raised
 * line, and 6 the line before. */
struct WaterRoadBench : RoadBench {
  explicit WaterRoadBench(const WaterRoad &c)
  {
    DefMaker d(*table, "d1");
    const auto add_grid = [&](const Heights &heights) {
      return d.add("terrain.grid", {{"heights", heights_value(heights, line_table())},
                                    {"spacing", number(c.road.spacing)},
                                    {"margin", whole(c.road.margin)}});
    };
    const std::string terrain = add_grid(c.road.ground);
    Heights changed = c.road.ground;
    changed.at(0, 0) += 0.5;
    const std::string water = add_water(d, c.other_ground ? add_grid(changed) : terrain, c);
    const std::string line = add_heights(d, add_line(d, c.road.points), c.road.heights);
    const std::string lanes = add_lanes(d, c.road.lanes);
    const std::string items = d.add("water.crossings", {{"terrain", terrain},
                                                        {"water", water},
                                                        {"curve", line},
                                                        {"lanes", lanes},
                                                        {"room", number(c.numbers.room)},
                                                        {"margin", number(c.numbers.margin)},
                                                        {"ramp", number(c.numbers.ramp)},
                                                        {"cut", number(c.road.fit.cut)},
                                                        {"fill", number(c.road.fit.fill)},
                                                        {"verge", number(c.road.fit.verge)},
                                                        {"limit", number(c.road.fit.limit)}});
    const std::string raised = add_raise(d, line, items, c.numbers.ramp);
    const std::string corridor = add_fit(d, terrain, raised, lanes, c.road.fit, items);
    PlaceCase ground;
    d.out("coll", items);
    d.out("corridor", corridor);
    d.out("body", add_place(d, add_ground_for(d, terrain, ground), corridor, true));
    d.out("terrain", terrain);
    d.out("water", water);
    d.out("curve", raised);
    d.out("curve", line);
    use_defs(*this, {&d});
  }

  template <typename T> const T &object(int output) const
  {
    return static_cast<const T &>(*r.outputs[output].object());
  }
  const Collection &items() const
  {
    return coll(0);
  }
  const Corridor &corridor() const
  {
    return object<Corridor>(1);
  }
  double number_at(const char *column, int row) const
  {
    return items().find(column)->number(row);
  }
  /** `river, river 2` */
  std::string keys() const
  {
    std::string out;
    for (int row = 0; row < items().size(); row++) {
      out += (row > 0 ? ", " : "") + std::string(items().find("key")->text(row));
    }
    return out;
  }

private:
  static std::string add_water(DefMaker &d, const std::string &terrain, const WaterRoad &c)
  {
    const OpTable &table = line_table();
    const TypeId point = table.find_type(kPlacePointType), pair = table.find_type(kTextNumberType);
    ListBuilder points(table.type(point)->list), levels(table.type(pair)->list);
    for (const LakeAt &lake : c.lakes) {
      const Value at[4] = {text_value(lake.key.c_str()), number(lake.x), number(lake.y), number(0)};
      const Value level[2] = {text_value(lake.key.c_str()), number(lake.level)};
      points.append(at);
      levels.append(level);
    }
    const std::string places = d.add("place.points", {{"points", list_value(point, points.finish())}});
    const std::string column = d.add(
        "column.by_text", {{"keys", get_column(d, places, "key")}, {"numbers", list_value(pair, levels.finish())}});
    const std::string lakes = d.add("water.lake", {{"terrain", terrain},
                                                   {"before", "none"},
                                                   {"places", places},
                                                   {"levels", column},
                                                   {"closed", flag_value(false)}});
    if (c.river.empty()) {
      return lakes;
    }
    const std::string line = d.add("curve.polyline", {{"points", waypoint_list(c.river, table)}});
    return d.add("water.river", {{"terrain", terrain}, {"before", lakes}, {"curve", line}});
  }
};

/** The highest water from foot to foot in a gap, at places 0.25 m apart, in metres. */
inline double highest_water(const WaterRoadBench &b, int gap)
{
  const Corridor &c = b.corridor();
  const water::Shore shore(b.object<Terrain>(3), b.object<water::Water>(4));
  const RoadPlaces places(c);
  const road::Gap open = c.gaps()[gap];
  double out = -HUGE_VAL;
  for (double s = open.from; s <= open.to; s += 0.25 * 8192) {
    const double left = c.borders[c.strips()].offset.eval(s);
    for (double t = c.borders[0].offset.eval(s); t <= left; t += 0.25 * 8192) {
      const Spot at = places.at(s, t);
      if (const water::WaterPlace here = shore.at(at.x * 8192, at.y * 8192); here.source != 0) {
        out = std::max(out, here.surface);
      }
    }
  }
  return out;
}

/** Whether no lane, slope or wall is over water: at places 0.5 m apart along the road and 0.2 m across it, but for the
 * gaps, and at both ends of each gap. */
inline bool is_dry(const WaterRoadBench &b)
{
  const Corridor &c = b.corridor();
  const water::Shore shore(b.object<Terrain>(3), b.object<water::Water>(4));
  const RoadPlaces places(c);
  const double half = kHalf * 8192;
  std::vector<double> looks;
  for (double s = c.borders[0].enter; s <= c.borders[0].leave; s += 0.5 * 8192) {
    looks.push_back(s);
  }
  for (const road::Gap &gap : c.gaps()) {
    looks.push_back(gap.from);
    looks.push_back(gap.to);
  }
  for (const double s : looks) {
    bool open = false;
    for (const road::Gap &gap : c.gaps()) {
      open = open || (s > gap.from && s < gap.to);
    }
    const double left = c.borders[c.strips()].offset.eval(s);
    for (double t = c.borders[0].offset.eval(s); !open && t <= left; t += 0.2 * 8192) {
      const Spot at = places.at(s, t);
      const double x = at.x * 8192, y = at.y * 8192;
      if (std::fabs(x) <= half && std::fabs(y) <= half && shore.at(x, y).source != 0) {
        fprintf(stderr, "water at x %g and y %g m\n", at.x, at.y);
        return false;
      }
    }
  }
  return true;
}

} // namespace ubertopo::test
