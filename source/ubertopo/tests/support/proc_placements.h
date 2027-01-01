#pragma once

/* For the tests of placements: a table with their ops, stations and parts with connectors for a graph, an assembly of
 * three levels (poles, arms and insulators), and functions that read a result. */

#include "proc_graph_maker.h"
#include "proc_prototypes.h"

#include "ubertopo/proc/nodes/place/assembly.h"

#include <cmath>

namespace ubertopo::test {

/** The list type of `station.rows`, whose key is `key`. */
struct Station {
  int64_t key = 0;
  double at[3] = {0, 0, 0}, x[3] = {1, 0, 0}, z[3] = {0, 0, 1};
  bool mirrored = false;
  const char *part = "";
  double gap = 0;
};

/** prototype_table() with the ops on placements, place.joint and `station.rows`. */
inline const OpTable &placement_table()
{
  static const OpTable table = [] {
    OpTable t = prototype_table();
    string why;
    ListDef station;
    station.name = "station";
    station.key = "key";
    const struct {
      const char *name;
      TypeId type;
    } fields[] = {{"key", kInt},       {"at", kVec3},     {"x", kVec3},   {"z", kVec3},
                  {"mirrored", kBool}, {"part", kString}, {"gap", kFloat}};
    for (const auto &f : fields) {
      station.fields.append(FieldDef{f.name, f.type, Value()});
    }
    const TypeId stations = t.add_list(station, why);
    UT_CHECK(stations >= 0 && add_list_rows(t, stations, why) >= 0 && add_placement_ops(t, why));
    UT_CHECK(add_place_joint(t, why));
    return t;
  }();
  return table;
}

inline Value vector_value(double x, double y, double z)
{
  Value v;
  v.type = kVec3;
  v.f[0] = x;
  v.f[1] = y;
  v.f[2] = z;
  return v;
}
inline Value flag_value(bool b)
{
  Value v;
  v.type = kBool;
  v.b = b;
  return v;
}

inline Value station_list(const std::vector<Station> &stations)
{
  const OpTable &t = placement_table();
  const TypeId type = t.find_type("station");
  ListBuilder b(t.type(type)->list);
  for (const Station &s : stations) {
    Value v[7];
    v[0] = whole(s.key);
    v[1] = vector_value(s.at[0], s.at[1], s.at[2]);
    v[2] = vector_value(s.x[0], s.x[1], s.x[2]);
    v[3] = vector_value(s.z[0], s.z[1], s.z[2]);
    v[4] = flag_value(s.mirrored);
    v[5] = text_value(s.part);
    v[6] = number(s.gap);
    b.append(v);
  }
  return list_value(type, b.finish());
}

/* ---- Pieces of a graph ---- */

inline std::string get_column(DefMaker &d, const std::string &items, const char *name)
{
  return d.add("attr.get", {{"items", items}, {"name", name}});
}
inline std::string set_column(DefMaker &d, const std::string &items, const char *name, const std::string &values)
{
  return d.add("attr.set", {{"items", items}, {"values", values}, {"name", name}});
}
/** The column @p from of @p items as the column @p to. */
inline std::string copy_column(DefMaker &d, const std::string &items, const char *from, const char *to)
{
  return set_column(d, items, to, get_column(d, items, from));
}
inline std::string remove_column(DefMaker &d, const std::string &items, const char *name)
{
  return d.add("attr.remove", {{"items", items}, {"names", name_list({name}, d.table())}});
}

/** A collection with a row for each station: `frame`, `mirrored`, `key`, `part`, `gap`, and `next`, which names the
 * station after it. The last one has none. */
inline std::string add_stations(DefMaker &d, const std::vector<Station> &stations)
{
  const std::string rows = d.add("station.rows", {{"items", station_list(stations)}});
  std::map<std::string, From> given;
  for (const char *name : {"at", "x", "z"}) {
    given.emplace(name, get_column(d, rows, name));
  }
  const std::string framed = set_column(d, rows, "frame", d.add("column.frame", given));
  const std::string kept = d.add("attr.remove", {{"items", framed}, {"names", name_list({"at", "x", "z"})}});
  return d.add("x.next", {{"items", kept}});
}

/** A prototype with these connectors, whose content is a body made from @p number. */
inline std::string add_part(DefMaker &d, double body, const std::vector<ConnectorEntry> &connectors)
{
  const std::string content = d.add("t.box", {{"a", number(body)}});
  return d.add("proto.make.body", {{"content", content}, {"connectors", connector_list(connectors)}});
}

/** The rows of @p items whose column @p name has @p text. */
inline std::string add_filter(DefMaker &d, const std::string &items, const char *name, const char *text)
{
  const std::string flags = d.add("column.is", {{"a", get_column(d, items, name)}, {"text", text_value(text)}});
  return d.add("filter", {{"items", items}, {"flags", flags}});
}
/** The rows of @p items whose column `next` names something. */
inline std::string add_linked(DefMaker &d, const std::string &items)
{
  const std::string flags = d.add("column.has_ref", {{"a", get_column(d, items, "next")}});
  return d.add("filter", {{"items", items}, {"flags", flags}});
}
/** An instance of @p prototype for each row of @p frames. */
inline std::string add_instances(DefMaker &d, const std::string &frames, const std::string &prototype)
{
  return d.add("place.at", {{"frames", frames}, {"prototype", prototype}});
}
/** The connector @p name of each instance, or all of them. */
inline std::string add_connectors(DefMaker &d, const std::string &items, const char *name = "")
{
  return d.add("place.connectors", {{"items", items}, {"name", text_value(name)}});
}
/** Four more columns, as place.mate writes them: each row is attached to itself. */
inline std::string add_attachment(DefMaker &d, const std::string &items)
{
  std::string out = d.add("x.self", {{"items", items}});
  const char *const columns[][2] = {{"self", kAttachedToColumn},
                                    {"part", kAttachedConnectorColumn},
                                    {"part", kMateConnectorColumn},
                                    {"gap", kMateOffsetColumn}};
  for (const auto &column : columns) {
    out = copy_column(d, out, column[0], column[1]);
  }
  return out;
}

/** The connectors of the three parts of the assembly. A pole's `seat` is at a height of 8 m, on its left side. An arm
 * lies along the z direction of its frame, and its insulators stand upright. */
inline const std::vector<ConnectorEntry> kPoleConnectors = {{"seat", "arm", {0, 0.125, 8}, {0, 0, 1}, {0, 1, 0}},
                                                            {"top", "light", {0, 0, 8.25}}};
inline const std::vector<ConnectorEntry> kArmConnectors = {
    {"base", "base", {0, 0, 0}, {1, 0, 0}, {0, 0, -1}},
    {"inner", "insulator", {0.25, 0, 1}, {0, 0, 1}, {1, 0, 0}},
    {"outer", "insulator", {0.25, 0, 2.5}, {0, 0, 1}, {1, 0, 0}}};
inline const std::vector<ConnectorEntry> kInsulatorConnectors = {{"foot", "base", {0, 0, 0}, {1, 0, 0}, {0, 0, -1}},
                                                                 {"wire", "wire", {0, 0, 0.5}}};

/** The collections of an assembly in which each part was placed on a connector and none is attached. */
struct Assembly {
  std::string poles, seats, arms, ends, insulators;
};
/** A pole on each of @p stations, an arm on each `seat`, and an insulator on each connector of that kind. */
inline Assembly add_assembly(DefMaker &d, const std::string &stations)
{
  Assembly a;
  a.poles = add_instances(d, stations, add_part(d, 1, kPoleConnectors));
  a.seats = add_connectors(d, a.poles, "seat");
  a.arms = add_instances(d, a.seats, add_part(d, 2, kArmConnectors));
  a.ends = add_filter(d, add_connectors(d, a.arms), kConnectorKindColumn, "insulator");
  a.insulators = add_instances(d, a.ends, add_part(d, 3, kInsulatorConnectors));
  return a;
}

/** @p items attached by their connector @p own, each to the connector of @p parents that its columns name. */
inline std::string add_mate(DefMaker &d, const std::string &items, const std::string &parents, const char *own,
                            std::map<std::string, From> more = {})
{
  more.emplace("items", items);
  more.emplace("parents", parents);
  more.emplace("connector", text_value(own));
  more.emplace("type", "fastened");
  return d.add("place.mate", more);
}

/** @p items attached by their connector @p own to a joint with the value @p value. */
inline std::string add_joint(DefMaker &d, const std::string &items, const std::string &parents, const char *own,
                             double value, std::map<std::string, From> more = {})
{
  more.emplace("items", items);
  more.emplace("parents", parents);
  more.emplace("connector", text_value(own));
  more.emplace("value", number(value));
  more.emplace("type", "revolute");
  return d.add("place.joint", more);
}

/** The same assembly with the arms attached to the poles and the insulators to the arms. The connectors are those of
 * @p pole, @p arm and @p insulator, with the names of the three lists above. */
inline Assembly add_mated_assembly(DefMaker &d, const std::string &stations,
                                   const std::vector<ConnectorEntry> &pole = kPoleConnectors,
                                   const std::vector<ConnectorEntry> &arm = kArmConnectors,
                                   const std::vector<ConnectorEntry> &insulator = kInsulatorConnectors)
{
  Assembly a;
  a.poles = add_instances(d, stations, add_part(d, 1, pole));
  a.seats = add_connectors(d, a.poles, "seat");
  a.arms = add_mate(d, add_instances(d, a.seats, add_part(d, 2, arm)), a.poles, "base");
  a.ends = add_filter(d, add_connectors(d, a.arms), kConnectorKindColumn, "insulator");
  a.insulators = add_mate(d, add_instances(d, a.ends, add_part(d, 3, insulator)), a.arms, "foot");
  return a;
}
/** Every row moved by @p by, and mirrored first if @p mirrored. */
inline std::string add_move(DefMaker &d, const std::string &items, const std::string &by, bool mirrored = false)
{
  return d.add("place.move", {{"items", items}, {"by", by}, {"mirrored", flag_value(mirrored)}});
}

/** A row for each connector `wire` that has a next one: `frame` is one end of the wire and `to_frame` the other. */
inline std::string add_wires(DefMaker &d, const std::string &insulators)
{
  const std::string all = add_connectors(d, insulators, "wire");
  return d.add("attr.join", {{"items", add_linked(d, all)}, {"from", all}, {"by", "next"}, {"prefix", "to_"}});
}

/** A line along x that turns left at the third station. The second station is mirrored. */
inline const std::vector<Station> kLine = {
    {1}, {2, {10, 0, 0}, {1, 0, 0}, {0, 0, 1}, true}, {3, {20, 0, 0}, {0, 1, 0}}, {4, {20, 10, 0}, {0, 1, 0}}};

/* ---- Reading a result ---- */

/** The agreed columns of @p items, which have to be right. The result points into @p items. */
inline Placements placements_of(const Collection &items, PlacementRows rows = PlacementRows::FramesOnly)
{
  Placements out;
  string why;
  if (!read_placements(items, "items", rows, out, why)) {
    fprintf(stderr, "%s\n", why.c_str());
    UT_CHECK(false);
    exit(1);
  }
  return out;
}

struct PlaceBench : ProtoBench {
  PlaceBench()
  {
    table = &placement_table();
  }
  /** The last definition is the root. */
  explicit PlaceBench(const std::vector<const DefMaker *> &defs) : PlaceBench()
  {
    use_defs(*this, defs);
  }
  Placements placements(int output) const
  {
    return placements_of(coll(output));
  }
};

/** `10,0,5 x 1,0,0 z 0,0,1`: the position, and where the directions x and z go. */
inline std::string frame_text(const Frame &f)
{
  const FrameMatrix m = matrix_of(f);
  string out;
  for (const int column : {3, 0, 2}) {
    append(out, column == 0 ? " x " : column == 2 ? " z " : "");
    for (int r = 0; r < 3; r++) {
      append(out, r > 0 ? "," : "");
      append_float(out, m.m[r][column]);
    }
  }
  return out.c_str();
}
/** The frames of all rows, a line for each. A mirrored row ends with ` mirrored`. */
inline std::string frames_text(const Placements &items)
{
  std::string out;
  for (int row = 0; row < items.size(); row++) {
    out += (row > 0 ? "\n" : "") + frame_text(items.frame(row)) + (items.is_mirrored(row) ? " mirrored" : "");
  }
  return out;
}

/** Writes to @p out the position of point @p number of a row's prototype. There are kPoints of them. */
inline constexpr int kPoints = 5;
inline void point_of(const Placements &items, int row, int number, double out[3])
{
  constexpr double kPlaces[kPoints][3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {0.5, -2, 4}};
  items.matrix(row).point(kPlaces[number], out);
}
inline bool is_near(const double a[3], const double b[3], double most)
{
  return std::fabs(a[0] - b[0]) <= most && std::fabs(a[1] - b[1]) <= most && std::fabs(a[2] - b[2]) <= most;
}
/** Whether the points of all rows are at the same places, and the same rows are mirrored. */
inline bool same_places(const Placements &a, const Placements &b, double most)
{
  bool same = a.size() == b.size();
  for (int row = 0; same && row < a.size(); row++) {
    same = a.is_mirrored(row) == b.is_mirrored(row);
    for (int i = 0; same && i < kPoints; i++) {
      double p[3], q[3];
      point_of(a, row, i, p);
      point_of(b, row, i, q);
      same = is_near(p, q, most);
    }
  }
  return same;
}

/** Stations that aren't turned along the axes. The second is mirrored. */
inline const std::vector<Station> kSkew = {{1, {1, 2, 3}, {3, 1, 0.5}, {0.1, -0.2, 1}},
                                           {2, {-40, 7, 0.1}, {-1, 2, 0.1}, {0.3, 0.3, -1}, true}};

/** The tables with the names `t0`, `t1` …, as read_assembly() takes them. At most 8: the gate's outputs. */
inline std::vector<AssemblyTable> tables_of(const std::vector<const Collection *> &items)
{
  constexpr const char *kNames[] = {"t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7"};
  std::vector<AssemblyTable> out;
  UT_CHECK(items.size() <= std::size(kNames));
  for (const Collection *c : items) {
    if (out.size() == std::size(kNames)) {
      break;
    }
    out.push_back({kNames[out.size()], c});
  }
  return out;
}
/** What read_assembly() reports, a line for each: the table, the fault and the rows, `1 apart: 0 1 3`. */
inline std::string reports_text(const std::vector<const Collection *> &items)
{
  constexpr const char *kFaults[] = {"no parent",     "no connector", "apart", "placed, no connector",
                                     "placed, apart", "limit",        "loop"};
  static_assert(std::size(kFaults) == kAssemblyFaults);
  AssemblyList list;
  string why;
  if (!read_assembly(tables_of(items), list, why)) {
    return std::string("error: ") + why.c_str();
  }
  std::string out;
  for (const AssemblyReport &r : list.reports) {
    out += (out.empty() ? "" : "\n") + std::to_string(r.table) + " " + kFaults[int(r.fault)] + ":";
    for (const int row : r.rows) {
      out += " " + std::to_string(row);
    }
  }
  return out;
}

/** The refs in the column @p name as places in @p rows: `ref 1 2 -`. */
inline std::string refs_text(const Collection &items, const char *name, const Collection &rows)
{
  const Cells *cells = items.find(name);
  return cells ? cells_text(*cells, rows.ids().get()) : "no column";
}

} // namespace ubertopo::test
