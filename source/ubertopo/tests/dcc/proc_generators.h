#pragma once

/* Generators G2 and G3 (docs/design/procedural-generators.md, section 4) made node by node, as an author
 * would, with the ops of tests/support/proc/generator_table.h. Also what coredcc needs for them: payload
 * types, and a block type with height samples. */

#include "proc_author.h"
#include "proc_spike_dcc.h"

#include "../support/proc/generator_table.h"

#include "coredcc/lib/block_io.h"

#include <array>

namespace ubertopo::proc_generators {

/* coredcc makes socket types from C++ types only, so each type of the table needs one, even here where no
 * value of it is ever made. */
template <int> struct Nothing {
};
inline constexpr int kPayloads = int(std::size(kOpaque)) + 1;
constexpr auto payload_name(int i)
{
  std::array<char, 24> out{'p', 'r', 'o', 'c', '.'};
  const std::string_view name = i + 1 == kPayloads ? kConnector : kOpaque[i];
  for (size_t c = 0; c < name.size(); c++) {
    out[5 + c] = name[c];
  }
  return out;
}
template <int I> inline constexpr auto kPayloadName = payload_name(I);

/* ---- height samples as a block ---- */

struct HeightGrid {
  int32_t rows = 0, columns = 0;
  std::vector<double> heights; /* row by row */
};
inline constexpr const char *kHeightGrid = "ut.HeightGrid";

struct HeightGridProvider {
  void *data(const coredcc::Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const coredcc::Datablock &, coredcc::RefVisitor &) const {}
  void destroy(const coredcc::Datablock &b)
  {
    litestl::alloc::Delete(static_cast<HeightGrid *>(b.clientData()));
  }
  coredcc::Status serialize(const coredcc::Datablock &b, coredcc::BlockWriter &out) const
  {
    const HeightGrid &g = *static_cast<const HeightGrid *>(b.clientData());
    out.bytes().i32(g.rows);
    out.bytes().i32(g.columns);
    for (double h : g.heights) {
      out.bytes().f64(h);
    }
    return coredcc::Status();
  }
  coredcc::Status deserialize(const coredcc::Datablock &, coredcc::BlockReader &in)
  {
    HeightGrid *g = litestl::alloc::New<HeightGrid>("ut HeightGrid");
    in.setData(g);
    g->rows = in.bytes().i32();
    g->columns = in.bytes().i32();
    for (int i = 0; i < 4096 && i < g->rows * g->columns; i++) {
      g->heights.push_back(in.bytes().f64());
    }
    return coredcc::Status();
  }
  static coredcc::lbt::Struct<HeightGridProvider> *defineBindings()
  {
    auto *st = new coredcc::lbt::Struct<HeightGridProvider>("ut::HeightGridProvider", sizeof(HeightGridProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    return st;
  }
};

/* The snapshot: a row for each sample. A snapshot has nothing but rows, so the size of the grid can only be
 * seen from them, and each sample needs an id that nobody asked for: its place in the grid. */
inline dcc::ProcSnapshots snapshots()
{
  dcc::ProcSnapshots kinds;
  dcc::ProcSnapshotKind path = *path_snapshots().find("curve");
  path.type = "path";
  kinds.add(path);
  dcc::ProcSnapshotKind samples;
  samples.type = "samples";
  samples.block = kHeightGrid;
  samples.content = [](const void *data) {
    const HeightGrid &g = *static_cast<const HeightGrid *>(data);
    proc::Hasher128 h(ident::tag::ProcSnapshot);
    h.str(kHeightGrid).i32(g.rows).i32(g.columns);
    for (double v : g.heights) {
      h.f64_bits(v);
    }
    return h.finish();
  };
  samples.read = [](const void *data, proc::Vector<proc::SnapshotRow, 1> &rows, proc::string &why) {
    const HeightGrid &g = *static_cast<const HeightGrid *>(data);
    if (g.rows < 2 || g.columns < 2 || g.heights.size() != size_t(g.rows) * size_t(g.columns)) {
      why = "the grid has no cell";
      return false;
    }
    for (int i = 0; i < g.rows * g.columns; i++) {
      proc::SnapshotRow row;
      row.id = ident::PersistentId{uint64_t(i) + 1, 0x9d1d};
      row.v[0] = i / g.columns;
      row.v[1] = i % g.columns;
      row.v[2] = g.heights[size_t(i)];
      rows.append(row);
    }
    return true;
  };
  kinds.add(samples);
  return kinds;
}

} // namespace ubertopo::proc_generators

template <int I> struct coredcc::PayloadTraits<ubertopo::proc_generators::Nothing<I>> {
  static constexpr const char *name = ubertopo::proc_generators::kPayloadName<I>.data();
  static bool equal(const ubertopo::proc_generators::Nothing<I> &, const ubertopo::proc_generators::Nothing<I> &)
  {
    return true;
  }
};

namespace {

namespace gen = ubertopo::proc_generators;

template <int... I> cd::Status add_payloads(cd::Runtime &rt, std::integer_sequence<int, I...>)
{
  cd::Status s;
  ((s = s.ok() ? rt.ext<cd::SocketTypeRegistry>().addPayloadType<gen::Nothing<I>>().status() : s), ...);
  return s;
}

inline cd::Status register_generators(cd::Runtime &rt)
{
  CDCC_TRY(add_payloads(rt, std::make_integer_sequence<int, gen::kPayloads>()));
  CDCC_TRY(dcc::register_complex_type<double>(rt));
  CDCC_TRY((cd::registerImpl<cd::BlockProvider, gen::HeightGridProvider>(rt, "ut.HeightGrid#provider")));
  cd::Result<cd::Owned<cd::BlockProvider>> provider = cd::own<cd::BlockProvider>(
      rt, "ut.HeightGrid#provider", litestl::alloc::New<gen::HeightGridProvider>("ut HeightGridProvider"));
  CDCC_TRY(provider.status());
  cd::BlockTypeInfo info;
  info.name = gen::kHeightGrid;
  info.client = cd::ClientId::of(dcc::kClientName);
  info.dataStruct = cd::StructId::of(gen::kHeightGrid);
  info.payloadVersion = 1;
  return rt.ext<cd::BlockTypeRegistry>().add(info, std::move(provider).value()).status();
}

/* ---- what both generators use ---- */

/* A list of corners: one node for each. The returned node has the whole list. */
inline Arg corner_chain(RecipeDef &d, int64_t first, const std::vector<Arg> &points)
{
  for (size_t i = 0; i < points.size(); i++) {
    std::vector<NamedArg> in = {{"at", points[i]}, {"key", lit(int(i) + 1)}};
    if (i > 0) {
      in.push_back({"before", at(first + int64_t(i) - 1, "corners")});
    }
    d.node(first + int64_t(i), "profile.corner", in);
  }
  return at(first + int64_t(points.size()) - 1, "corners");
}

struct Rule {
  const char *tag, *state;
};
inline Arg rule_chain(RecipeDef &d, int64_t first, const std::vector<Rule> &rules)
{
  for (size_t i = 0; i < rules.size(); i++) {
    std::vector<NamedArg> in = {{"tag", lit(rules[i].tag)}};
    if (i > 0) {
      in.push_back({"before", at(first + int64_t(i) - 1, "rules")});
    }
    d.node(first + int64_t(i), "occupancy.rule", in, {{"state", cd::PropValue::ofString(rules[i].state)}});
  }
  return at(first + int64_t(rules.size()) - 1, "rules");
}

/* ---- G2, barriers and power lines ---- */

inline Recipe g2_recipe()
{
  Recipe r("power_line");

  /* Two levels, 0 and height, for extrude. */
  RecipeDef &levels = r.def("two_levels");
  levels.in(1, "height", "float");
  levels.out(2, "levels", "coll");
  levels.node(10, "series", {{"first", lit(0)}, {"count", lit(2)}});
  levels.node(11, "attr.get", {{"items", at(10, "items")}}, {{"name", cd::PropValue::ofString("number")}});
  levels.node(12, "column.scale", {{"values", at(11, "values")}, {"factor", from_in(1)}, {"offset", lit(0.0)}});
  levels.node(13, "attr.set", {{"items", at(10, "items")}, {"values", at(12, "values")}},
              {{"name", cd::PropValue::ofString("level")}});
  levels.result(2, at(13, "items"));

  /* The design's array.linear: a group of series and math. */
  RecipeDef &array = r.def("array_linear");
  array.in(1, "first", "int");
  array.in(2, "count", "int");
  array.in(3, "step", "vec3");
  array.out(4, "frames", "coll");
  array.node(10, "series", {{"first", from_in(1)}, {"count", from_in(2)}});
  array.node(11, "attr.get", {{"items", at(10, "items")}}, {{"name", cd::PropValue::ofString("number")}});
  array.node(12, "vec.split3", {{"value", from_in(3)}});
  const char *const axes[] = {"x", "y", "z"};
  for (int i = 0; i < 3; i++) {
    array.node(13 + i, "column.scale", {{"values", at(11, "values")}, {"factor", at(12, axes[i])}, {"offset", lit(0.0)}});
  }
  array.node(16, "column.vec3", {{"x", at(13, "values")}, {"y", at(14, "values")}, {"z", at(15, "values")}});
  array.node(17, "attr.set", {{"items", at(10, "items")}, {"values", at(16, "values")}},
             {{"name", cd::PropValue::ofString("position")}});
  array.result(4, at(17, "items"));

  RecipeDef &pole = r.def("pole");
  pole.in(1, "height", "float", lit(9.0));
  pole.in(2, "radius", "float", lit(0.15));
  pole.in(3, "segments", "int", lit(12));
  pole.in(4, "material", "string", lit("wood"));
  pole.out(5, "proto", "proto");
  pole.node(10, "math.mul", {{"a", from_in(2)}, {"b", lit(0.6)}});
  pole.node(11, "vec.make2", {{"x", from_in(2)}, {"y", lit(0.0)}});
  pole.node(12, "vec.make2", {{"x", at(10, "value")}, {"y", from_in(1)}});
  pole.node(13, "vec.make2", {{"x", lit(0.0)}, {"y", from_in(1)}});
  const Arg outline = corner_chain(pole, 20, {lit(0.0, 0.0), at(11, "value"), at(12, "value"), at(13, "value")});
  pole.node(30, "profile.make", {{"corners", outline}, {"closed", lit(false)}});
  pole.node(31, "revolve", {{"profile", at(30, "profile")}, {"segments", from_in(3)}});
  pole.node(32, "proto.make", {{"body", at(31, "body")}, {"material", from_in(4)}});
  pole.node(33, "math.sub", {{"a", from_in(1)}, {"b", lit(0.3)}});
  pole.node(34, "vec.make3", {{"x", lit(0.0)}, {"y", lit(0.0)}, {"z", at(33, "value")}});
  pole.node(35, "connector.add",
            {{"proto", at(32, "proto")}, {"name", lit("arm")}, {"at", at(34, "value")}, {"turn", lit(0.0, 0.0, 0.0, 1.0)}});
  pole.result(5, at(35, "proto"));

  RecipeDef &arm = r.def("cross_arm");
  arm.in(1, "width", "float", lit(2.4));
  arm.out(2, "proto", "proto");
  arm.node(10, "math.mul", {{"a", from_in(1)}, {"b", lit(0.5)}});
  arm.node(11, "vec.make2", {{"x", at(10, "value")}, {"y", lit(-0.04)}});
  arm.node(12, "vec.make2", {{"x", at(10, "value")}, {"y", lit(0.04)}});
  const Arg half = corner_chain(arm, 20, {lit(0.0, -0.06), at(11, "value"), at(12, "value"), lit(0.0, 0.06)});
  arm.node(30, "profile.make", {{"corners", half}, {"closed", lit(true)}});
  arm.group(31, "two_levels", {{key(1), lit(0.12)}});
  arm.node(32, "extrude", {{"profile", at(30, "profile")}, {"levels", at(31, 2)}, {"cap_bottom", lit(true)}, {"cap_top", lit(true)}});
  arm.node(33, "body.mirror", {{"body", at(32, "body")}}, {{"plane", cd::PropValue::ofString("yz")}});
  arm.node(34, "proto.make", {{"body", at(33, "body")}, {"material", lit("wood")}});
  struct Connector {
    const char *name;
    double z, turn;
  };
  const Connector connectors[] = {{"pole", 0, 1}, {"top", 0.12, 0}, {"earth", 0, 0}};
  for (int i = 0; i < 3; i++) {
    const Connector &c = connectors[i];
    arm.node(35 + i, "connector.add", {{"proto", at(34 + i, "proto")},
                                       {"name", lit(c.name)},
                                       {"at", lit(0.0, 0.0, c.z)},
                                       {"turn", lit(c.turn, 0.0, 0.0, 1 - c.turn)}});
  }
  arm.result(2, at(37, "proto"));

  RecipeDef &insulator = r.def("insulator");
  insulator.out(1, "proto", "proto");
  const Arg sheds = corner_chain(insulator, 20,
                                 {lit(0.0, 0.0), lit(0.03, 0.0), lit(0.03, 0.05), lit(0.07, 0.06), lit(0.03, 0.09),
                                  lit(0.06, 0.1), lit(0.02, 0.14), lit(0.0, 0.14)});
  insulator.node(30, "profile.make", {{"corners", sheds}, {"closed", lit(false)}});
  insulator.node(31, "revolve", {{"profile", at(30, "profile")}, {"segments", lit(16)}});
  insulator.node(32, "proto.make", {{"body", at(31, "body")}, {"material", lit("porcelain")}});
  insulator.node(33, "connector.add", {{"proto", at(32, "proto")}, {"name", lit("foot")}, {"at", lit(0.0, 0.0, 0.0)}, {"turn", lit(1.0, 0.0, 0.0, 0.0)}});
  insulator.node(34, "connector.add", {{"proto", at(33, "proto")}, {"name", lit("wire")}, {"at", lit(0.0, 0.0, 0.12)}, {"turn", lit(0.0, 0.0, 0.0, 1.0)}});
  insulator.result(1, at(34, "proto"));

  /* Wires between the connectors of one name, from each station to the next. The stations carry their
   * successor in the column `next`, and `is_last`. */
  RecipeDef &wires = r.def("conductors");
  wires.in(1, "place", "place");
  wires.in(2, "connector", "string");
  wires.in(3, "sag", "float", lit(1.2));
  wires.in(4, "radius", "float", lit(0.01));
  wires.out(5, "body", "body");
  wires.node(10, "place.connectors", {{"place", from_in(1)}, {"name", from_in(2)}});
  wires.node(11, "attr.get", {{"items", at(10, "frames")}}, {{"name", cd::PropValue::ofString("is_last")}});
  wires.node(12, "column.compare", {{"a", at(11, "values")}, {"b", lit(0.5)}}, {{"op", cd::PropValue::ofString("less")}});
  wires.node(13, "filter", {{"items", at(10, "frames")}, {"flags", at(12, "flags")}});
  wires.node(14, "attr.join", {{"items", at(13, "match")}, {"from", at(10, "frames")}},
             {{"by", cd::PropValue::ofString("next")}, {"prefix", cd::PropValue::ofString("to_")}});
  wires.node(15, "wire.span", {{"pairs", at(14, "items")}, {"sag", from_in(3)}, {"radius", from_in(4)}});
  wires.result(5, at(15, "body"));

  RecipeDef &line = r.def("pole_line");
  line.in(1, "curve", "curve");
  line.in(2, "spacing", "float", lit(40.0));
  line.in(3, "height", "float", lit(9.0));
  line.in(4, "ground", "column"); /* heights of the ground at the poles, if there is a terrain */
  line.in(5, "material", "string", lit("wood"));
  line.out(6, "body", "body");
  line.node(10, "curve.stations", {{"curve", from_in(1)}, {"spacing", from_in(2)}, {"anchor", lit(0.0)}, {"corners", lit(true)}});
  line.group(11, "pole", {{key(1), from_in(3)}, {key(4), from_in(5)}});
  line.group(12, "cross_arm");
  line.group(13, "insulator");
  line.node(14, "place.at", {{"frames", at(10, "frames")}, {"proto", at(11, 5)}, {"heights", from_in(4)}});
  line.node(15, "place.at", {{"frames", at(10, "frames")}, {"proto", at(12, 2)}, {"parent", at(14, "place")}});
  line.node(16, "resolve", {{"proto", at(12, 2)}, {"name", lit("pole")}});
  line.node(17, "resolve", {{"proto", at(11, 5)}, {"name", lit("arm")}});
  line.node(18, "place.mate", {{"part", at(15, "place")}, {"connector", at(16, "connector")}, {"parent", at(14, "place")},
                               {"parent_connector", at(17, "connector")}, {"offset", lit(0.0)}},
            {{"type", cd::PropValue::ofString("fastened")}});
  line.group(19, "array_linear", {{key(1), lit(-1)}, {key(2), lit(3)}, {key(3), lit(1.1, 0.0, 0.0)}});
  line.node(20, "place.at", {{"frames", at(19, 4)}, {"proto", at(13, 1)}, {"parent", at(18, "place")}});
  line.node(21, "resolve", {{"proto", at(13, 1)}, {"name", lit("foot")}});
  line.node(22, "resolve", {{"proto", at(12, 2)}, {"name", lit("top")}});
  line.node(23, "place.mate", {{"part", at(20, "place")}, {"connector", at(21, "connector")}, {"parent", at(18, "place")},
                               {"parent_connector", at(22, "connector")}, {"offset", lit(0.02)}},
            {{"type", cd::PropValue::ofString("fastened")}});
  line.group(24, "conductors", {{key(1), at(23, "place")}, {key(2), lit("wire")}});
  line.group(25, "conductors", {{key(1), at(18, "place")}, {key(2), lit("earth")}, {key(3), lit(0.8)}, {key(4), lit(0.006)}});
  line.node(26, "body.realize", {{"place", at(14, "place")}});
  line.node(27, "body.realize", {{"place", at(18, "place")}});
  line.node(28, "body.realize", {{"place", at(23, "place")}});
  line.node(30, "body.merge", {{"a", at(26, "body")}, {"b", at(27, "body")}});
  line.node(31, "body.merge", {{"a", at(30, "body")}, {"b", at(28, "body")}});
  line.node(32, "body.merge", {{"a", at(31, "body")}, {"b", at(24, 5)}});
  line.node(33, "body.merge", {{"a", at(32, "body")}, {"b", at(25, 5)}});
  line.result(6, at(33, "body"));

  RecipeDef &fence = r.def("sheet_fence");
  fence.in(1, "curve", "curve");
  fence.in(2, "height", "float", lit(2.0));
  fence.in(3, "porosity", "float", lit(0.6));
  fence.out(4, "body", "body");
  fence.node(10, "profile.from_curve", {{"curve", from_in(1)}});
  fence.group(11, "two_levels", {{key(1), from_in(2)}});
  fence.node(12, "extrude", {{"profile", at(10, "profile")}, {"levels", at(11, 2)}, {"cap_bottom", lit(false)}, {"cap_top", lit(false)}});
  fence.node(13, "body.tag", {{"body", at(12, "body")}, {"name", lit("porosity")}, {"value", from_in(3)}});
  fence.result(4, at(13, "body"));

  RecipeDef &wall = r.def("noise_wall");
  wall.in(1, "curve", "curve");
  wall.in(2, "height", "float", lit(3.0));
  wall.in(3, "thickness", "float", lit(0.2));
  wall.out(4, "body", "body");
  wall.node(10, "math.mul", {{"a", from_in(3)}, {"b", lit(0.5)}});
  wall.node(11, "math.mul", {{"a", from_in(3)}, {"b", lit(-0.5)}});
  wall.node(12, "math.add", {{"a", from_in(2)}, {"b", lit(0.1)}});
  wall.node(13, "vec.make2", {{"x", at(11, "value")}, {"y", lit(0.0)}});
  wall.node(14, "vec.make2", {{"x", at(10, "value")}, {"y", lit(0.0)}});
  wall.node(15, "vec.make2", {{"x", at(10, "value")}, {"y", from_in(2)}});
  wall.node(16, "vec.make2", {{"x", lit(0.0)}, {"y", at(12, "value")}});
  wall.node(17, "vec.make2", {{"x", at(11, "value")}, {"y", from_in(2)}});
  const Arg gable = corner_chain(wall, 20, {at(13, "value"), at(14, "value"), at(15, "value"), at(16, "value"), at(17, "value")});
  wall.node(30, "profile.make", {{"corners", gable}, {"closed", lit(true)}});
  wall.node(31, "sweep", {{"profile", at(30, "profile")}, {"curve", from_in(1)}}, {{"corner", cd::PropValue::ofString("mitre")}});
  wall.result(4, at(31, "body"));

  RecipeDef &root = r.def("power_line");
  root.in(1, "spacing", "float", lit(40.0));
  root.in(2, "height", "float", lit(9.0));
  root.in(3, "with_wall", "bool", lit(true));
  root.in(4, "ground", "column");
  root.in(5, "material", "string", lit("wood \"treated\""));
  root.out(6, "body", "body");
  root.node(10, "doc.path");
  root.node(11, "curve.polyline", {{"points", at(10, "points")}, {"closed", lit(false)}});
  root.group(20, "pole_line", {{key(1), at(11, "curve")}, {key(2), from_in(1)}, {key(3), from_in(2)}, {key(4), from_in(4)}, {key(5), from_in(5)}});
  root.group(21, "sheet_fence", {{key(1), at(11, "curve")}});
  root.group(22, "noise_wall", {{key(1), at(11, "curve")}, {key(2), lit(3.5)}});
  root.node(23, "switch.body", {{"choice", from_in(3)}, {"yes", at(22, 4)}});
  root.node(30, "body.merge", {{"a", at(20, 6)}, {"b", at(21, 4)}});
  root.node(31, "body.merge", {{"a", at(30, "body")}, {"b", at(23, "body")}});
  const Arg rules = rule_chain(root, 40, {{"pole", "solid"}, {"arm", "solid"}, {"wall", "solid"}, {"outside", "empty"}});
  root.node(50, "body.finish", {{"body", at(31, "body")}, {"rules", rules}});
  root.result(6, at(50, "body"));
  return r;
}

/* ---- G3, terrain with a road ---- */

struct Width {
  double station;
  Arg width;
};
inline Arg width_chain(RecipeDef &d, int64_t first, const std::vector<Width> &widths)
{
  for (size_t i = 0; i < widths.size(); i++) {
    std::vector<NamedArg> in = {{"station", lit(widths[i].station)}, {"width", widths[i].width}};
    if (i > 0) {
      in.push_back({"before", at(first + int64_t(i) - 1, "widths")});
    }
    d.node(first + int64_t(i), "road.width", in);
  }
  return at(first + int64_t(widths.size()) - 1, "widths");
}

inline Recipe g3_recipe()
{
  Recipe r("road");

  /* One side of the road, from the middle out: a lane, a lane for turning in part of the length, and the
   * shoulder. The side is an enum by its meaning, but a group input can't be one: -1 left, 1 right. */
  RecipeDef &half = r.def("carriageway");
  half.in(1, "side", "int", lit(1));
  half.in(2, "lane_width", "float", lit(3.5));
  half.in(3, "crossfall", "float", lit(-0.025));
  half.out(4, "lanes", "lanes");
  const Arg main = width_chain(half, 10, {{0, from_in(2)}, {400, from_in(2)}});
  const Arg turning = width_chain(half, 20, {{120, lit(0.0)}, {160, from_in(2)}, {240, from_in(2)}, {280, lit(0.0)}});
  const Arg shoulder = width_chain(half, 30, {{0, lit(1.5)}, {120, lit(1.0)}, {280, lit(1.0)}, {400, lit(1.5)}});
  half.node(40, "math.mul", {{"a", from_in(3)}, {"b", lit(2.0)}});
  half.node(41, "road.lane", {{"key", lit("main")}, {"material", lit("asphalt")}, {"widths", main}, {"crossfall", from_in(3)}, {"side", from_in(1)}});
  half.node(42, "road.lane", {{"before", at(41, "lanes")}, {"key", lit("turning")}, {"material", lit("asphalt")}, {"widths", turning}, {"crossfall", from_in(3)}, {"side", from_in(1)}});
  half.node(43, "road.lane", {{"before", at(42, "lanes")}, {"key", lit("shoulder")}, {"material", lit("gravel")}, {"widths", shoulder}, {"crossfall", at(40, "value")}, {"side", from_in(1)}});
  half.result(4, at(43, "lanes"));

  RecipeDef &line = r.def("centre_line");
  line.in(1, "start", "vec2", lit(0.0, 40.0));
  line.in(2, "heading", "float", lit(0.0));
  line.out(3, "curve", "curve");
  struct Segment {
    const char *kind;
    double length, start_radius, end_radius; /* a radius of 0 is straight */
  };
  const Segment segments[] = {{"line", 120, 0, 0}, {"clothoid", 40, 0, 180}, {"arc", 80, 180, 180}, {"clothoid", 40, 180, 0}, {"line", 120, 0, 0}};
  for (int i = 0; i < 5; i++) {
    const Segment &s = segments[i];
    std::vector<NamedArg> in = {{"extent", lit(s.length)}, {"start_radius", lit(s.start_radius)}, {"end_radius", lit(s.end_radius)}, {"key", lit(i + 1)}};
    if (i > 0) {
      in.push_back({"before", at(9 + i, "segments")});
    }
    line.node(10 + i, "alignment.segment", in, {{"kind", cd::PropValue::ofString(s.kind)}});
  }
  const double grades[4][3] = {{0, 2.5, 0}, {130, 4, 60}, {270, 3, 80}, {400, 5.5, 0}};
  for (int i = 0; i < 4; i++) {
    std::vector<NamedArg> in = {{"station", lit(grades[i][0])}, {"height", lit(grades[i][1])}, {"curve", lit(grades[i][2])}};
    if (i > 0) {
      in.push_back({"before", at(19 + i, "grades")});
    }
    line.node(20 + i, "alignment.grade", in);
  }
  line.node(30, "curve.alignment", {{"segments", at(14, "segments")}, {"grades", at(23, "grades")}, {"start", from_in(1)}, {"heading", from_in(2)}});
  line.result(3, at(30, "curve"));

  RecipeDef &root = r.def("road");
  root.in(1, "spacing", "float", lit(10.0));
  root.in(2, "cut", "float", lit(0.67));
  root.in(3, "fill", "float", lit(0.5));
  root.in(4, "limit", "float"); /* how far a slope may go. Without a default: none */
  root.in(5, "start", "vec2", lit(0.0, 40.0));
  root.out(6, "body", "body");
  root.out(7, "stations", "coll");
  root.node(10, "terrain.grid", {{"origin", lit(0.0, 0.0, 100.0)}, {"spacing", lit(50.0)}, {"columns", lit(9)}});
  root.node(11, "terrain.body", {{"terrain", at(10, "terrain")}, {"block", lit(4)}});
  root.group(20, "centre_line", {{key(1), from_in(5)}, {key(2), lit(0.05)}});
  root.node(21, "curve.stations", {{"curve", at(20, 3)}, {"spacing", from_in(1)}, {"anchor", lit(0.0)}, {"corners", lit(false)}});
  root.group(30, "carriageway", {{key(1), lit(-1)}});
  root.group(31, "carriageway", {{key(1), lit(1)}, {key(2), lit(3.75)}});
  root.node(32, "lanes.merge", {{"a", at(30, 4)}, {"b", at(31, 4)}});
  root.node(33, "road.section", {{"lanes", at(32, "lanes")}});
  root.node(40, "corridor.fit", {{"alignment", at(20, 3)}, {"section", at(33, "section")}, {"terrain", at(10, "terrain")}, {"stations", at(21, "frames")}, {"cut", from_in(2)}, {"fill", from_in(3)}, {"limit", from_in(4)}});
  root.node(41, "corridor.place", {{"ground", at(11, "body")}, {"corridor", at(40, "corridor")}});
  const Arg rules = rule_chain(root, 50, {{"ground", "solid"}, {"road", "solid"}, {"air", "empty"}});
  root.node(60, "body.finish", {{"body", at(41, "body")}, {"rules", rules}});
  root.result(6, at(60, "body"));
  root.result(7, at(21, "frames"));
  return r;
}

/* ---- documents ---- */

/* Both generators' ops, a path and a height grid. */
struct GeneratorDoc : Doc {
  GeneratorDoc() : Doc(gen::make_table(), gen::snapshots(), register_generators) {}

  /* What the graph's parameters point to. */
  void give_path(const Graph &g, int64_t node)
  {
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<double>(
        lib, "path", make_path({{0, 0, 0}, {120, 10, 0}, {200, 80, 2}, {320, 90, 3}}, {{1, 2}, {2, 3}, {3, 4}}));
    UT_CHECK(ok(h.status()) &&
             ok(g.def->setParam(cd::NodeId{node}, "block", pointer(lib.get(*h)->id(), dcc::complex_type_name<double>()))));
  }
  cd::BlockHandle give_samples(const Graph &g, int64_t node)
  {
    gen::HeightGrid *grid = litestl::alloc::New<gen::HeightGrid>("ut HeightGrid");
    grid->rows = 5;
    grid->columns = 9;
    for (int i = 0; i < grid->rows * grid->columns; i++) {
      const int row = i / grid->columns, column = i % grid->columns;
      grid->heights.push_back(100 + 0.25 * ((row * 7 + column * column) % 23));
    }
    cd::Result<cd::BlockHandle> h = lib.create(cd::TypeId::of(gen::kHeightGrid), "samples", grid);
    UT_CHECK(ok(h.status()) &&
             ok(g.def->setParam(cd::NodeId{node}, "samples", pointer(lib.get(*h)->id(), gen::kHeightGrid))));
    return *h;
  }
};

} // namespace
