#pragma once

/* For the tests of paths and stations: a table with their ops, and a bench with a path and the stations on it. The test
 * tables of proc_rig.h and generator_table.h have types `curve` of their own, so they can't be mixed with this one. */

#include "proc_building.h"
#include "shape_build.h"

#include "ubertopo/shape/path.h"

#include <algorithm>

namespace ubertopo::test {

/** build_table() with the ops on paths, and feedback for the type. */
inline const OpTable &path_table()
{
  static const OpTable table = [] {
    OpTable t = build_table();
    string why;
    UT_CHECK(shape::add_path_ops(t, why) && t.add_feedback(t.find_type(shape::kCurveType), why) >= 0);
    UT_CHECK(why.size() == 0);
    return t;
  }();
  return table;
}

struct PathPoint {
  std::string key;
  double x, y, z = 0;
};
using PathPoints = std::vector<PathPoint>;

inline Value waypoint_list(const PathPoints &points, const OpTable &table = path_table())
{
  const TypeId type = table.find_type(shape::kWaypointType);
  ListBuilder b(table.type(type)->list);
  for (const PathPoint &p : points) {
    const Value v[4] = {text_value(p.key.c_str()), number(p.x), number(p.y), number(p.z)};
    b.append(v);
  }
  return list_value(type, b.finish());
}
/** The parameter `spread`. */
inline Value spread_value(bool even)
{
  Value v;
  v.type = path_table().find_type(shape::kSpreadType);
  v.i = even ? 1 : 0;
  return v;
}

/** What curve.stations is asked for. */
struct Asked {
  PathPoints points;
  double spacing = 10;
  bool even = false, closed = false;
  double anchor = 0;
};
/** Nodes that make its stations. */
inline std::string add_path(DefMaker &d, const PathPoints &points, bool closed = false)
{
  return d.add("curve.polyline", {{"points", waypoint_list(points)}, {"closed", flag_value(closed)}});
}
inline std::string add_path_stations(DefMaker &d, const std::string &curve, const Asked &a)
{
  return d.add("curve.stations", {{"curve", curve},
                                  {"spacing", number(a.spacing)},
                                  {"anchor", number(a.anchor)},
                                  {"spread", spread_value(a.even)}});
}

/** One path (the output 0) with its stations (1). */
struct PathBench : BuildingBench {
  PathBench()
  {
    table = &path_table();
    DefMaker d(*table, "d1");
    const std::string curve = add_path(d, {});
    d.out("curve", curve);
    d.out("coll", add_path_stations(d, curve, {}));
    use_defs(*this, {&d});
  }
  explicit PathBench(const std::vector<const DefMaker *> &defs)
  {
    table = &path_table();
    use_defs(*this, defs);
  }
  void give(const Asked &a)
  {
    set("d1", 1, waypoint_list(a.points));
    set("d1", 1, flag_value(a.closed), Kind::Input, 1);
    set("d1", 2, spread_value(a.even));
    set("d1", 2, number(a.spacing), Kind::Input, 1);
    set("d1", 2, number(a.anchor), Kind::Input, 2);
  }
  /** The stations. */
  const Collection &of(const Asked &a)
  {
    give(a);
    run_ok();
    return coll(1);
  }
  bool refuses(const Asked &a, const char *part)
  {
    give(a);
    return fails(ErrorCode::OpFailed, part);
  }
  const shape::Path &path(int output) const
  {
    return value<shape::Path>(output, shape::kCurveType);
  }
};

/** `a 0,0,0 b 10,0,0 open`. */
inline std::string path_text(const shape::Path &p)
{
  string out;
  for (int i = 0; i < p.size(); i++) {
    append(out, p.key(i));
    append(out, " ");
    append_float(out, p.x(i));
    append(out, ",");
    append_float(out, p.y(i));
    append(out, ",");
    append_float(out, p.z(i));
    append(out, " ");
  }
  append(out, p.closed() ? "closed" : "open");
  return out.c_str();
}

inline Frame station_frame(const Collection &stations, int row)
{
  return frame_in(*stations.find("frame"), row);
}

/** `+x`, `-y` …, if the frame stands upright and is turned by exact quarter turns, and otherwise `~`. */
inline std::string heading_text(const Frame &f)
{
  const struct {
    const char *name;
    double turn[4];
  } quarters[] = {{"+x", {1, 0, 0, 0}}, {"+y", {1, 0, 0, 1}}, {"-x", {0, 0, 0, 1}}, {"-y", {1, 0, 0, -1}}};
  for (const auto &q : quarters) {
    if (std::equal(q.turn, q.turn + 4, f.turn)) {
      return q.name;
    }
  }
  return "~";
}
/** A line for each station: its number and distance, the place, the heading, and the corner: `2 @20 20,0,1 ~ b`. */
inline std::string stations_text(const Collection &stations)
{
  string out;
  for (int row = 0; row < stations.size(); row++) {
    const Frame f = station_frame(stations, row);
    append(out, row > 0 ? "\n" : "");
    append_int(out, stations.find("number")->whole(row));
    append(out, " @");
    append_float(out, stations.find("distance")->number(row));
    for (int c = 0; c < 3; c++) {
      append(out, c > 0 ? "," : " ");
      append_float(out, f.at[c]);
    }
    append(out, " ");
    append(out, heading_text(f));
    append(out, stations.find("corner")->text(row).empty() ? "" : " ");
    append(out, stations.find("corner")->text(row));
  }
  return out.c_str();
}

/** The points turned about the origin and then moved. */
inline PathPoints turned_path(PathPoints points, double c, double s, double x = 0, double y = 0)
{
  for (PathPoint &p : points) {
    const double px = p.x, py = p.y;
    p.x = c * px - s * py + x;
    p.y = s * px + c * py + y;
  }
  return points;
}

} // namespace ubertopo::test
