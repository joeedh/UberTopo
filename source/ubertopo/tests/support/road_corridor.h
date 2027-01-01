#pragma once

/* For the tests of gen/road: graphs with road.lane and corridor.fit, and a check of a corridor against the samples of
 * its terrain (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road"). */

#include "shape_lines.h"
#include "terrain_ground.h"

#include "ubertopo/gen/road/fit_corridor.h"
#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/place/points.h"

#include <optional>

namespace ubertopo::test {

using road::Corridor;
using road::Lanes;

struct WidthAt {
  double distance, width;
};
/** What road.lane gets. */
struct LaneOf {
  std::string key;
  int side = road::kLeft;
  std::vector<WidthAt> widths;
  double crossfall = -0.02;
  std::string lane_class = "lane", material = "asphalt";
};
using LanesOf = std::vector<LaneOf>;

/** A lane of 3.5 m and a shoulder of 2 m on each side. */
inline const LanesOf &plain_lanes()
{
  static const LanesOf lanes = {{"left", road::kLeft, {{0, 3.5}}},
                                {"left edge", road::kLeft, {{0, 2}}, -0.04, "shoulder", "gravel"},
                                {"right", road::kRight, {{0, 3.5}}},
                                {"right edge", road::kRight, {{0, 2}}, -0.04, "shoulder", "gravel"}};
  return lanes;
}

inline Value width_list(const std::vector<WidthAt> &widths, const OpTable &table = line_table())
{
  const TypeId type = table.find_type(road::kLaneWidthType);
  ListBuilder b(table.type(type)->list);
  for (size_t i = 0; i < widths.size(); i++) {
    const Value v[3] = {text_value(std::to_string(i).c_str()), number(widths[i].distance), number(widths[i].width)};
    b.append(v);
  }
  return list_value(type, b.finish());
}
inline Value side_value(int side)
{
  Value out;
  out.type = line_table().find_type(road::kSideType);
  out.i = side;
  return out;
}
/** One node for each lane. */
inline std::string add_lanes(DefMaker &d, const LanesOf &lanes)
{
  std::string last = "none";
  for (const LaneOf &lane : lanes) {
    last = d.add("road.lane", {{"before", last},
                               {"key", text_value(lane.key.c_str())},
                               {"side", side_value(lane.side)},
                               {"crossfall", number(lane.crossfall)},
                               {"class", text_value(lane.lane_class.c_str())},
                               {"material", text_value(lane.material.c_str())},
                               {"widths", width_list(lane.widths)}});
  }
  return last;
}

/** A stretch that corridor.fit leaves out, by distances along the curve. */
struct GapOf {
  std::string key;
  double from, to;
};
using GapsOf = std::vector<GapOf>;

/** The numbers of corridor.fit, and its gaps. Without a value nothing is linked to its input `gaps`. */
struct FitOptions {
  double cut = 1.5, fill = 2, verge = 1, limit = 40, step = 50;
  std::optional<GapsOf> gaps = {};
  std::string wall_material = "concrete";
};

/** Nodes that make a table with the columns `key`, `from` and `to`. */
inline std::string add_gaps(DefMaker &d, const GapsOf &gaps)
{
  const OpTable &table = line_table();
  const TypeId point = table.find_type(kPlacePointType), pair = table.find_type(kTextNumberType);
  ListBuilder points(table.type(point)->list);
  for (const GapOf &gap : gaps) {
    const Value v[4] = {text_value(gap.key.c_str()), number(0), number(0), number(0)};
    points.append(v);
  }
  const std::string rows = d.add("place.points", {{"points", list_value(point, points.finish())}});
  const std::string keys = get_column(d, rows, "key");
  const auto column = [&](double GapOf::*member) {
    ListBuilder b(table.type(pair)->list);
    for (const GapOf &gap : gaps) {
      const Value v[2] = {text_value(gap.key.c_str()), number(gap.*member)};
      b.append(v);
    }
    return d.add("column.by_text", {{"keys", keys}, {"numbers", list_value(pair, b.finish())}});
  };
  const std::string with_from = set_column(d, rows, "from", column(&GapOf::from));
  return set_column(d, with_from, "to", column(&GapOf::to));
}

/** What a road is made from. */
struct RoadCase {
  Heights ground = Heights(4, 4, [](int, int) { return 0.0; });
  double spacing = 5;
  int64_t margin = 10;
  Turns points;
  /** Of ground.follow. */
  double follow = 200, above = 0.3;
  /** If there are some, curve.profile makes the heights, and not ground.follow. */
  HeightsAt heights;
  LanesOf lanes = plain_lanes();
  FitOptions fit;
};

/** Of corridor.fit. @p gaps is a table that the graph has already. Without one the nodes for `o.gaps` are added. */
inline std::string add_fit(DefMaker &d, const std::string &terrain, const std::string &curve, const std::string &lanes,
                           const FitOptions &o, std::string gaps = "")
{
  if (gaps.empty() && o.gaps) {
    gaps = add_gaps(d, *o.gaps);
  }
  std::map<std::string, From> given = {{"terrain", terrain},
                                       {"curve", curve},
                                       {"lanes", lanes},
                                       {"cut", number(o.cut)},
                                       {"fill", number(o.fill)},
                                       {"verge", number(o.verge)},
                                       {"limit", number(o.limit)},
                                       {"step", number(o.step)}};
  if (!gaps.empty()) {
    given.emplace("gaps", gaps);
    given.emplace("wall_material", text_value(o.wall_material.c_str()));
  }
  return d.add("corridor.fit", given);
}

/** The first output of each node that later ones need. */
struct RoadNodes {
  std::string terrain, curve, lanes, corridor;
};
/** The whole road. In a new definition the nodes 1 and 2 are terrain.grid and curve.alignment. */
inline RoadNodes add_road(DefMaker &d, const RoadCase &c)
{
  RoadNodes out;
  const Value heights = heights_value(c.ground, line_table());
  out.terrain =
      d.add("terrain.grid", {{"heights", heights}, {"spacing", number(c.spacing)}, {"margin", whole(c.margin)}});
  const std::string flat = add_line(d, c.points);
  out.curve =
      c.heights.empty() ?
          d.add(
              "ground.follow",
              {{"terrain", out.terrain}, {"curve", flat}, {"spacing", number(c.follow)}, {"above", number(c.above)}}) :
          add_heights(d, flat, c.heights);
  out.lanes = add_lanes(d, c.lanes);
  out.corridor = add_fit(d, out.terrain, out.curve, out.lanes, c.fit);
  return out;
}

/** The outputs: 0 the corridor, 1 the deepest cut, 2 the highest fill, 3 the terrain, 4 the curve, 5 the lanes. */
struct CorridorBench : RoadBench {
  explicit CorridorBench(const RoadCase &c)
  {
    DefMaker d(*table, "d1");
    const RoadNodes road = add_road(d, c);
    d.out("corridor", road.corridor);
    d.out("float", other_output(road.corridor, "deepest_cut"));
    d.out("float", other_output(road.corridor, "highest_fill"));
    d.out("terrain", road.terrain);
    d.out("curve", road.curve);
    d.out("lanes", road.lanes);
    use_defs(*this, {&d});
  }
  const Corridor &corridor() const
  {
    return static_cast<const Corridor &>(*r.outputs[0].object());
  }
  const Lanes &lanes() const
  {
    return static_cast<const Lanes &>(*r.outputs[5].object());
  }
};

/** The name of a station: `start 1`, `after b 0`, or `gap river 0` where the gap with the key river begins. */
inline std::string station_name(const road::Station &station)
{
  using Kind = road::Station::Kind;
  const char *kind = station.kind == Kind::Start ? "start" : station.kind == Kind::Bend ? "after " : "gap ";
  return kind + std::string(station.key.c_str()) + " " + std::to_string(station.number);
}

/* ---- Against the samples ---- */

constexpr double kStepSize = 0x1p-13;

/** The corridor's line, evaluated in metres. */
struct RoadPlaces {
  const Corridor &c;
  litestl::util::UniquePtr<curves::Curve2> line;

  explicit RoadPlaces(const Corridor &corridor) : c(corridor), line(corridor.line.evaluator()) {}
  Spot at(double s, double t) const
  {
    curves::Vec<2> q[2];
    line->eval(s, 1, q, curves::Side::Above);
    return {(q[0][0] - t * q[1][1]) * kStepSize, (q[0][1] + t * q[1][0]) * kStepSize, 0};
  }
};

/** What check_corridor() measured, in metres. */
struct CorridorFacts {
  /** The feet from the ground, and by how much a foot is closer to the road or farther from it than the rule asks. */
  double off_ground = 0, too_close = 0, further = 0;
  int cut_points = 0, corners = 0;
};

/** Compares a corridor with a plain search in the surface through the samples, which is calculated in a second way.
 * Every place of a foot has to be within its tolerance of the ground, and at least where the rule puts it: the first
 * place, from the road's edge outwards, whose distance w from that edge has w^2 >= verge^2 + (run * height)^2. In a gap
 * there is no foot on the ground, and its tolerance is 0. Returns what is wrong, or nothing. */
inline std::string check_corridor(const Corridor &c, const RoadCase &road, double gap, CorridorFacts &facts)
{
  const RoadPlaces places(c);
  const double half_x = (road.ground.columns - 1 - 2 * double(road.margin)) * road.spacing / 2;
  const double half_y = (road.ground.rows - 1 - 2 * double(road.margin)) * road.spacing / 2;
  const auto ground = [&](const Spot &p) { return surface_at(road.ground, road.spacing, p.x, p.y).height; };
  const auto inside = [&](const Spot &p, double by) {
    return std::fabs(p.x) < half_x + by && std::fabs(p.y) < half_y + by;
  };
  char text[200];
  for (int side = 0; side < road::kSides; side++) {
    const road::Border &foot = c.borders[c.foot(side)], &edge = c.borders[c.edge(side)];
    const double sign = road::sign_of(side);
    if (int(c.foot_tolerances[side].size()) != int(c.stations.size()) + 1) {
      return "a wrong number of tolerances";
    }
    const int count = std::max(int((foot.leave - foot.enter) * kStepSize / gap), 1);
    for (int i = 0; i <= count; i++) {
      const double s = foot.enter + (foot.leave - foot.enter) * i / count;
      int piece = 0;
      while (piece < int(c.stations.size()) && c.stations[piece].at < s) {
        piece++;
      }
      if (c.is_open(piece)) {
        if (c.foot_tolerances[side][piece] != 0) {
          return "a foot in a gap has a tolerance";
        }
        continue;
      }
      const double t = edge.offset.eval(s), height = edge.height.eval(s) * kStepSize;
      const double width = (foot.offset.eval(s) - t) * sign * kStepSize;
      const Spot at = places.at(s, foot.offset.eval(s));
      const double off = std::fabs(foot.height.eval(s) * kStepSize - ground(at));
      facts.off_ground = std::max(facts.off_ground, off);
      if (!(off <= c.foot_tolerances[side][piece] * kStepSize + 1e-6 && off <= 0.0157)) {
        snprintf(text, sizeof text, "the foot of side %d is %g m off the ground at %.2f m", side, off, c.distance(s));
        return text;
      }
      if (!inside(at, 1e-3)) {
        return "a foot is outside the tile between its crossings";
      }
      /* the plain search, 2 cm by 2 cm */
      double wanted = road.fit.verge;
      for (; wanted < road.fit.limit; wanted += 0.02) {
        const double up = height - ground(places.at(s, t + sign * wanted / kStepSize));
        const double run = (up > 0 ? road.fit.fill : road.fit.cut) * up;
        if (wanted * wanted >= road.fit.verge * road.fit.verge + run * run) {
          break;
        }
      }
      facts.too_close = std::max(facts.too_close, wanted - width);
      facts.further = std::max(facts.further, width - wanted);
    }
  }
  if (facts.too_close > 0.15) {
    snprintf(text, sizeof text, "a foot is %g m too close to the road", facts.too_close);
    return text;
  }
  /* the cuts: on the edge, from foot to foot without a gap, and on the surfaces, whose heights lie between the borders'
   * ones on a straight line */
  const double x = half_x * 8192, y = half_y * 8192;
  for (const Vector<road::Cut> &end : c.cuts) {
    if (int(end.size()) != c.strips()) {
      return "a strip has no cut";
    }
    for (int strip = 0; strip < c.strips(); strip++) {
      const road::Cut &cut = end[strip];
      const road::Border &a = c.borders[strip], &b = c.borders[strip + 1];
      for (int i = 0; i < int(cut.points.size()); i++) {
        const road::CutPoint &p = cut.points[i];
        const bool on_x = std::fabs(p.x) == x && std::fabs(p.y) <= y, on_y = std::fabs(p.y) == y && std::fabs(p.x) <= x;
        const Spot q = places.at(p.s, p.t);
        const double from = a.offset.eval(p.s), to = b.offset.eval(p.s), part = (p.t - from) / (to - from);
        const double z = a.height.eval(p.s) + (b.height.eval(p.s) - a.height.eval(p.s)) * part;
        if (!(on_x || on_y) || std::hypot(q.x * 8192 - p.x, q.y * 8192 - p.y) > 1 || std::fabs(z - p.z) > 1 ||
            part < -1e-6 || part > 1 + 1e-6)
        {
          return "a point of a cut isn't on the edge and on the road";
        }
        facts.cut_points++;
        facts.corners += on_x && on_y;
        if (i > 0) {
          const road::CutPoint &o = cut.points[i - 1];
          if (o.x != p.x && o.y != p.y) {
            return "a cut leaves the edge of the tile";
          }
          if ((o.x == p.x && o.y == p.y) || !(cut.tolerances[i - 1] <= road::kMostTolerance)) {
            return "a piece of a cut has no length, or a wrong tolerance";
          }
        }
      }
    }
  }
  return "";
}

} // namespace ubertopo::test
