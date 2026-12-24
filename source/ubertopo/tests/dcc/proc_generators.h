#pragma once

/* Generators G2 and G3 (docs/design/procedural-generators/nodes.md, section 4) made node by node, as an author
 * would, with the ops of tests/support/proc/generator_table.h. Also what coredcc needs for them: payload
 * types, and a block type with height samples. */

#include "proc_author.h"
#include "proc_spike_dcc.h"

#include "../support/proc/generator_table.h"

#include "ubertopo/dcc/proc/payload.h"

#include "coredcc/lib/block_io.h"

namespace ubertopo::proc_generators {

/* ---- height samples as a block ---- */

struct HeightGrid {
  int32_t rows = 0, columns = 0;
  std::vector<double> heights; /* row by row */
  /* A new one for each new grid, also for one that is loaded. */
  proc::Hash128 stamp = dcc::next_stamp();

  /* To be called after every change. */
  void changed()
  {
    stamp = dcc::next_stamp();
  }
};
/* What the block has: a grid that can be replaced by another one. */
struct HeightBlock {
  std::unique_ptr<HeightGrid> grid = std::make_unique<HeightGrid>();
};
inline HeightBlock *new_height_block()
{
  return litestl::alloc::New<HeightBlock>("ut HeightBlock");
}
inline HeightBlock &height_block(const coredcc::Datablock &b)
{
  return *static_cast<HeightBlock *>(b.clientData());
}
inline constexpr const char *kHeightGrid = "ut.HeightGrid";

struct HeightGridProvider {
  void *data(const coredcc::Datablock &b) const
  {
    return height_block(b).grid.get();
  }
  void forEachRef(const coredcc::Datablock &, coredcc::RefVisitor &) const {}
  void destroy(const coredcc::Datablock &b)
  {
    litestl::alloc::Delete(&height_block(b));
  }
  coredcc::Status serialize(const coredcc::Datablock &b, coredcc::BlockWriter &out) const
  {
    const HeightGrid &g = *height_block(b).grid;
    out.bytes().i32(g.rows);
    out.bytes().i32(g.columns);
    out.bytes().values(std::span<const double>(g.heights));
    return coredcc::Status();
  }
  coredcc::Status deserialize(const coredcc::Datablock &, coredcc::BlockReader &in)
  {
    HeightBlock *block = new_height_block();
    in.setData(block);
    HeightGrid &g = *block->grid;
    g.rows = in.bytes().i32();
    g.columns = in.bytes().i32();
    /* the size first, so that a damaged file can't ask for more memory than it has bytes */
    if (proc::check_grid_size(g.rows, g.columns) != proc::ValueFault::Ok ||
        in.bytes().remaining() / sizeof(double) < size_t(int64_t(g.rows) * g.columns))
    {
      return coredcc::Status::error(coredcc::StatusCode::InvalidArgument, "the height grid's size is wrong");
    }
    g.heights.resize(size_t(g.rows) * size_t(g.columns));
    in.bytes().values(std::span<double>(g.heights));
    return in.bytes().status();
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

inline proc::Hash128 height_content(const void *data)
{
  const HeightGrid &g = *static_cast<const HeightGrid *>(data);
  proc::Hasher128 h(ident::tag::ProcSnapshot);
  h.str(kHeightGrid).i32(g.rows).i32(g.columns);
  h.raw_bytes(g.heights.data(), g.heights.size() * sizeof(double));
  return h.finish();
}
inline proc::GridPtr read_heights(const void *data, proc::string &why)
{
  const HeightGrid &g = *static_cast<const HeightGrid *>(data);
  proc::Vector<double, 1> samples;
  samples.resize(g.heights.size());
  std::copy(g.heights.begin(), g.heights.end(), samples.data());
  return proc::Grid::make(g.rows, g.columns, std::move(samples), why);
}
/* A height grid as a value of the grid type @p type. */
inline dcc::ProcSnapshotKind height_kind(const char *type)
{
  dcc::ProcSnapshotKind kind;
  kind.type = type;
  kind.block = kHeightGrid;
  kind.content = height_content;
  kind.read_grid = read_heights;
  kind.stamp = [](const void *data) { return static_cast<const HeightGrid *>(data)->stamp; };
  return kind;
}

inline dcc::ProcSnapshots snapshots()
{
  dcc::ProcSnapshots kinds;
  dcc::ProcSnapshotKind path = *path_snapshots().find("curve");
  path.type = "path";
  kinds.add(path);
  kinds.add(height_kind("samples"));
  return kinds;
}

} // namespace ubertopo::proc_generators

namespace {

namespace gen = ubertopo::proc_generators;

/* The block type of a height grid. */
inline cd::Status register_height_grid(cd::Runtime &rt)
{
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

inline cd::Status register_generators(cd::Runtime &rt)
{
  /* those of proc/, kOpaque and kLists */
  CDCC_TRY((dcc::add_proc_payloads<"coll", "column", "frame", "proto", "connector", "choice", "column_name">(rt)));
  CDCC_TRY((dcc::add_proc_payloads<"profile", "curve", "body", "terrain", "section", "corridor", "lanes">(rt)));
  CDCC_TRY((dcc::add_proc_payloads<"corner", "rule", "segment", "grade", "width">(rt)));
  CDCC_TRY(dcc::register_complex_type<double>(rt));
  return register_height_grid(rt);
}

/* ---- what both generators use ---- */

/* An entry of a list, by field. An enum's literal is the name of its item. */
using Entry = std::vector<NamedArg>;

/* A list as an author gives it to a node: the entries up to the last one with a link are nodes in a
 * chain, and the others are the parameter. */
struct EntryList {
  std::vector<NamedArg> before; /* the input for the chain, or nothing */
  NamedValue rest;
};
/* @p first is the id of the first entry's node. The fields of enums must be parameters of `NAME.add`:
 * none of these lists has one in an entry with a link. */
inline EntryList entry_list(RecipeDef &d, int64_t first, const std::string &type, const char *param,
                            const std::vector<Entry> &entries, const char *input = "before")
{
  auto linked = [](const NamedArg &field) { return field.arg.kind != Arg::Kind::Literal; };
  size_t nodes = entries.size();
  while (nodes > 0 && std::none_of(entries[nodes - 1].begin(), entries[nodes - 1].end(), linked)) {
    nodes--;
  }
  EntryList out;
  for (size_t i = 0; i < nodes; i++) {
    std::vector<NamedArg> in = entries[i];
    if (i > 0) {
      in.push_back({"before", at(first + int64_t(i) - 1, "items")});
    }
    d.node(first + int64_t(i), (type + ".add").c_str(), in);
    out.before = {{input, at(first + int64_t(i), "items")}};
  }
  litestl::util::Vector<cd::PropValue> rest;
  for (size_t i = nodes; i < entries.size(); i++) {
    litestl::util::Vector<cd::PropValue::Field> fields;
    for (const NamedArg &f : entries[i]) {
      fields.append(cd::PropValue::Field{f.name.c_str(), f.arg.value});
    }
    rest.append(cd::PropValue::ofStruct(std::move(fields)));
  }
  out.rest = {param, cd::PropValue::ofList(std::move(rest))};
  return out;
}

inline std::vector<NamedArg> joined(std::vector<NamedArg> inputs, const std::vector<NamedArg> &more)
{
  inputs.insert(inputs.end(), more.begin(), more.end());
  return inputs;
}

/* profile.make with its corners, whose keys count from 1. */
inline void make_profile(RecipeDef &d, int64_t node, int64_t first, const std::vector<Arg> &points, bool closed)
{
  std::vector<Entry> entries;
  for (const Arg &point : points) {
    entries.push_back({{"at", point}, {"key", lit(int(entries.size()) + 1)}});
  }
  const EntryList corners = entry_list(d, first, "corner", "corners", entries);
  d.node(node, "profile.make", joined({{"closed", lit(closed)}}, corners.before), {corners.rest});
}

struct Rule {
  const char *tag, *state;
};
inline void finish_body(RecipeDef &d, int64_t node, const Arg &body, const std::vector<Rule> &rules)
{
  std::vector<Entry> entries;
  for (const Rule &r : rules) {
    entries.push_back({{"tag", lit(r.tag)}, {"state", lit(r.state)}});
  }
  d.node(node, "body.finish", {{"body", body}}, {entry_list(d, 0, "rule", "rules", entries).rest});
}

/* ---- G2, barriers and power lines ---- */

/* An entry of proto.make's list of connectors. */
inline Entry connector(const char *name, const char *kind, const Arg &at, const Arg &x, const Arg &z)
{
  return {{"name", lit(name)}, {"kind", lit(kind)}, {"at", at}, {"x", x}, {"z", z}};
}
/* proto.make.body with its connectors. Those that have a link become nodes from @p first on. */
inline void make_part(RecipeDef &d, int64_t node, int64_t first, const Arg &body, const std::vector<Entry> &connectors)
{
  const EntryList list = entry_list(d, first, "connector", "connectors", connectors);
  d.node(node, "proto.make.body", joined({{"content", body}}, list.before), {list.rest});
}

inline Recipe g2_recipe()
{
  Recipe r("power_line");

  /* Two levels, 0 and height, for extrude. */
  RecipeDef &levels = r.def("two_levels");
  levels.in(1, "height", "float");
  levels.out(2, "levels", "coll");
  levels.node(10, "series", {{"first", lit(0)}, {"count", lit(2)}});
  levels.node(11, "attr.get", {{"items", at(10, "items")}}, {{"name", cd::PropValue::ofString("number")}});
  levels.node(12, "column.math", {{"a", at(11, "values")}, {"number", from_in(1)}}, {{"op", cd::PropValue::ofString("mul")}});
  levels.node(13, "attr.set", {{"items", at(10, "items")}, {"values", at(12, "values")}},
              {{"name", cd::PropValue::ofString("level")}});
  levels.result(2, at(13, "items"));

  /* The instances with one material in the column `material`: a pick from a list with one choice. */
  RecipeDef &with = r.def("with_material");
  with.in(1, "items", "coll");
  with.in(2, "material", "string");
  with.out(3, "items", "coll");
  with.node(10, "choice.add", {{"item", from_in(2)}, {"weight", lit(1.0)}});
  with.node(11, "random.pick", {{"items", from_in(1)}, {"seed", lit(0)}, {"before", at(10, "items")}},
            {{"name", cd::PropValue::ofString("material")}});
  with.node(12, "attr.set", {{"items", from_in(1)}, {"values", at(11, "values")}},
            {{"name", cd::PropValue::ofString("material")}});
  with.result(3, at(12, "items"));

  const Arg along = lit(1.0, 0.0, 0.0), left = lit(0.0, 1.0, 0.0), up = lit(0.0, 0.0, 1.0), down = lit(0.0, 0.0, -1.0);
  RecipeDef &pole = r.def("pole");
  pole.in(1, "height", "float", lit(9.0));
  pole.in(2, "radius", "float", lit(0.15));
  pole.in(3, "segments", "int", lit(12));
  pole.out(4, "prototype", "proto");
  pole.node(10, "math.mul", {{"a", from_in(2)}, {"b", lit(0.6)}});
  pole.node(11, "vec.make2", {{"x", from_in(2)}, {"y", lit(0.0)}});
  pole.node(12, "vec.make2", {{"x", at(10, "value")}, {"y", from_in(1)}});
  pole.node(13, "vec.make2", {{"x", lit(0.0)}, {"y", from_in(1)}});
  make_profile(pole, 30, 20, {lit(0.0, 0.0), at(11, "value"), at(12, "value"), at(13, "value")}, false);
  pole.node(31, "revolve", {{"profile", at(30, "profile")}, {"segments", from_in(3)}});
  pole.node(32, "math.sub", {{"a", from_in(1)}, {"b", lit(0.3)}});
  pole.node(33, "vec.make3", {{"x", lit(0.0)}, {"y", lit(0.0)}, {"z", at(32, "value")}});
  make_part(pole, 35, 34, at(31, "body"), {connector("arm", "", at(33, "value"), along, up)});
  pole.result(4, at(35, "prototype"));

  /* It is wide along x, and its connectors look along y. So it lies across the line. */
  RecipeDef &arm = r.def("cross_arm");
  arm.in(1, "width", "float", lit(2.4));
  arm.out(2, "prototype", "proto");
  arm.node(10, "math.mul", {{"a", from_in(1)}, {"b", lit(0.5)}});
  arm.node(11, "vec.make2", {{"x", at(10, "value")}, {"y", lit(-0.04)}});
  arm.node(12, "vec.make2", {{"x", at(10, "value")}, {"y", lit(0.04)}});
  make_profile(arm, 30, 20, {lit(0.0, -0.06), at(11, "value"), at(12, "value"), lit(0.0, 0.06)}, true);
  arm.group(31, "two_levels", {{key(1), lit(0.12)}});
  arm.node(32, "extrude", {{"profile", at(30, "profile")}, {"levels", at(31, 2)}, {"cap_bottom", lit(true)}, {"cap_top", lit(true)}});
  arm.node(33, "body.mirror", {{"body", at(32, "body")}}, {{"plane", cd::PropValue::ofString("yz")}});
  make_part(arm, 34, 0, at(33, "body"),
            {connector("pole", "", lit(0.0, 0.0, 0.0), left, down),
             connector("earth", "", lit(0.0, 0.0, 0.0), left, down),
             connector("left", "insulator", lit(-1.1, 0.0, 0.12), left, up),
             connector("middle", "insulator", lit(0.0, 0.0, 0.12), left, up),
             connector("right", "insulator", lit(1.1, 0.0, 0.12), left, up)});
  arm.result(2, at(34, "prototype"));

  RecipeDef &insulator = r.def("insulator");
  insulator.out(1, "prototype", "proto");
  make_profile(insulator, 30, 20,
               {lit(0.0, 0.0), lit(0.03, 0.0), lit(0.03, 0.05), lit(0.07, 0.06), lit(0.03, 0.09), lit(0.06, 0.1),
                lit(0.02, 0.14), lit(0.0, 0.14)},
               false);
  insulator.node(31, "revolve", {{"profile", at(30, "profile")}, {"segments", lit(16)}});
  make_part(insulator, 32, 0, at(31, "body"),
            {connector("foot", "", lit(0.0, 0.0, 0.0), along, down),
             connector("wire", "", lit(0.0, 0.0, 0.12), along, up)});
  insulator.result(1, at(32, "prototype"));

  /* Wires between the connectors of one name, from each station to the next. The stations carry their
   * successor in the column `next`, and the flag `is_last`: the wires are for the rest. */
  RecipeDef &wires = r.def("conductors");
  wires.in(1, "items", "coll");
  wires.in(2, "connector", "string");
  wires.in(3, "sag", "float", lit(1.2));
  wires.in(4, "radius", "float", lit(0.01));
  wires.out(5, "body", "body");
  wires.node(10, "place.connectors", {{"items", from_in(1)}, {"name", from_in(2)}});
  wires.node(11, "attr.get", {{"items", at(10, "items")}}, {{"name", cd::PropValue::ofString("is_last")}});
  wires.node(13, "filter", {{"items", at(10, "items")}, {"flags", at(11, "values")}});
  wires.node(14, "attr.join", {{"items", at(13, "rest")}, {"from", at(10, "items")}},
             {{"by", cd::PropValue::ofString("next")}, {"prefix", cd::PropValue::ofString("to_")}});
  wires.node(15, "wire.span", {{"pairs", at(14, "items")}, {"sag", from_in(3)}, {"radius", from_in(4)}});
  wires.result(5, at(15, "body"));

  /* The stations come from outside, because the column `ground` has to be made from them: a column belongs to its
   * rows by their ids. */
  RecipeDef &line = r.def("pole_line");
  line.in(1, "stations", "coll");
  line.in(2, "height", "float", lit(9.0));
  line.in(3, "ground", "column"); /* heights of the ground at the stations, if there is a terrain */
  line.in(4, "material", "string", lit("wood"));
  line.out(5, "body", "body");
  line.group(10, "pole", {{key(1), from_in(2)}});
  line.group(11, "cross_arm");
  line.group(12, "insulator");
  line.node(13, "place.offset", {{"items", from_in(1)}, {"heights", from_in(3)}});
  line.node(14, "place.at", {{"frames", at(13, "items")}, {"prototype", at(10, 4)}});
  line.group(15, "with_material", {{key(1), at(14, "items")}, {key(2), from_in(4)}});
  line.node(16, "place.connectors", {{"items", at(15, 3)}, {"name", lit("arm")}});
  line.node(17, "place.at", {{"frames", at(16, "items")}, {"prototype", at(11, 2)}});
  line.node(18, "place.mate", {{"items", at(17, "items")}, {"parents", at(15, 3)}, {"connector", lit("pole")}},
            {{"type", cd::PropValue::ofString("fastened")}});
  line.group(19, "with_material", {{key(1), at(18, "items")}, {key(2), lit("wood")}});
  /* an insulator on each connector of that kind */
  line.node(20, "place.connectors", {{"items", at(19, 3)}});
  line.node(21, "attr.get", {{"items", at(20, "items")}}, {{"name", cd::PropValue::ofString("connector_kind")}});
  line.node(22, "column.is", {{"a", at(21, "values")}, {"text", lit("insulator")}});
  line.node(23, "filter", {{"items", at(20, "items")}, {"flags", at(22, "flags")}});
  line.node(24, "place.at", {{"frames", at(23, "match")}, {"prototype", at(12, 1)}});
  line.node(25, "place.mate",
            {{"items", at(24, "items")}, {"parents", at(19, 3)}, {"connector", lit("foot")}, {"offset", lit(0.02)}},
            {{"type", cd::PropValue::ofString("fastened")}});
  line.group(29, "with_material", {{key(1), at(25, "items")}, {key(2), lit("porcelain")}});
  line.group(40, "conductors", {{key(1), at(29, 3)}, {key(2), lit("wire")}});
  line.group(41, "conductors", {{key(1), at(19, 3)}, {key(2), lit("earth")}, {key(3), lit(0.8)}, {key(4), lit(0.006)}});
  line.node(26, "body.realize", {{"items", at(15, 3)}});
  line.node(27, "body.realize", {{"items", at(19, 3)}});
  line.node(28, "body.realize", {{"items", at(29, 3)}});
  line.node(30, "body.merge", {{"a", at(26, "body")}, {"b", at(27, "body")}});
  line.node(31, "body.merge", {{"a", at(30, "body")}, {"b", at(28, "body")}});
  line.node(32, "body.merge", {{"a", at(31, "body")}, {"b", at(40, 5)}});
  line.node(33, "body.merge", {{"a", at(32, "body")}, {"b", at(41, 5)}});
  line.result(5, at(33, "body"));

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
  make_profile(wall, 30, 20, {at(13, "value"), at(14, "value"), at(15, "value"), at(16, "value"), at(17, "value")}, true);
  wall.node(31, "sweep", {{"profile", at(30, "profile")}, {"curve", from_in(1)}}, {{"corner", cd::PropValue::ofString("mitre")}});
  wall.result(4, at(31, "body"));

  RecipeDef &root = r.def("power_line");
  root.in(1, "spacing", "float", lit(40.0));
  root.in(2, "height", "float", lit(9.0));
  root.in(3, "with_wall", "bool", lit(true));
  root.in(4, "material", "string", lit("wood \"treated\""));
  root.out(5, "body", "body");
  root.node(10, "doc.path");
  root.node(11, "curve.polyline", {{"points", at(10, "points")}, {"closed", lit(false)}});
  root.node(12, "curve.stations",
            {{"curve", at(11, "curve")}, {"spacing", from_in(1)}, {"anchor", lit(0.0)}, {"corners", lit(true)}});
  root.group(20, "pole_line", {{key(1), at(12, "frames")}, {key(2), from_in(2)}, {key(4), from_in(4)}});
  root.group(21, "sheet_fence", {{key(1), at(11, "curve")}});
  root.group(22, "noise_wall", {{key(1), at(11, "curve")}, {key(2), lit(3.5)}});
  root.node(24, "body.empty");
  root.node(23, "switch.body", {{"choice", from_in(3)}, {"no", at(24, "body")}, {"yes", at(22, 4)}});
  root.node(30, "body.merge", {{"a", at(20, 5)}, {"b", at(21, 4)}});
  root.node(31, "body.merge", {{"a", at(30, "body")}, {"b", at(23, "value")}});
  finish_body(root, 50, at(31, "body"), {{"pole", "solid"}, {"arm", "solid"}, {"wall", "solid"}, {"outside", "empty"}});
  root.result(5, at(50, "body"));
  return r;
}
/* G2 on ground that isn't flat. No op reads a height from a terrain yet, so each station's number gives it. */
inline Recipe g2_recipe_on_ground()
{
  Recipe r = g2_recipe();
  RecipeDef &root = r.def("power_line");
  root.node(13, "attr.get", {{"items", at(12, "frames")}}, {{"name", cd::PropValue::ofString("number")}});
  root.node(14, "column.math", {{"a", at(13, "values")}, {"number", lit(0.75)}},
            {{"op", cd::PropValue::ofString("mul")}});
  for (RecipeDef::Node &n : root.nodes) {
    if (n.id == 20) {
      n.inputs.push_back({key(3), at(14, "values")});
    }
  }
  return r;
}

/* ---- G3, terrain with a road ---- */

struct Width {
  double station;
  Arg width;
};
/* A lane, with its widths by station. */
inline void add_lane(RecipeDef &d, int64_t node, std::vector<NamedArg> inputs, int64_t first, const std::vector<Width> &widths)
{
  std::vector<Entry> entries;
  for (const Width &w : widths) {
    entries.push_back({{"station", lit(w.station)}, {"width", w.width}});
  }
  const EntryList list = entry_list(d, first, "width", "widths", entries, "widths_before");
  d.node(node, "road.lane", joined(std::move(inputs), list.before), {list.rest});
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
  half.node(40, "math.mul", {{"a", from_in(3)}, {"b", lit(2.0)}});
  add_lane(half, 41, {{"key", lit("main")}, {"material", lit("asphalt")}, {"crossfall", from_in(3)}, {"side", from_in(1)}},
           10, {{0, from_in(2)}, {400, from_in(2)}});
  add_lane(half, 42, {{"before", at(41, "lanes")}, {"key", lit("turning")}, {"material", lit("asphalt")}, {"crossfall", from_in(3)}, {"side", from_in(1)}},
           20, {{120, lit(0.0)}, {160, from_in(2)}, {240, from_in(2)}, {280, lit(0.0)}});
  add_lane(half, 43, {{"before", at(42, "lanes")}, {"key", lit("shoulder")}, {"material", lit("gravel")}, {"crossfall", at(40, "value")}, {"side", from_in(1)}},
           30, {{0, lit(1.5)}, {120, lit(1.0)}, {280, lit(1.0)}, {400, lit(1.5)}});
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
  std::vector<Entry> course, profile;
  for (const Segment &s : segments) {
    course.push_back({{"kind", lit(s.kind)}, {"extent", lit(s.length)}, {"start_radius", lit(s.start_radius)}, {"end_radius", lit(s.end_radius)}, {"key", lit(int(course.size()) + 1)}});
  }
  const double grades[4][3] = {{0, 2.5, 0}, {130, 4, 60}, {270, 3, 80}, {400, 5.5, 0}};
  for (const double *g : grades) {
    profile.push_back({{"station", lit(g[0])}, {"height", lit(g[1])}, {"curve", lit(g[2])}});
  }
  line.node(30, "curve.alignment", {{"start", from_in(1)}, {"heading", from_in(2)}},
            {entry_list(line, 0, "segment", "segments", course).rest, entry_list(line, 0, "grade", "grades", profile).rest});
  line.result(3, at(30, "curve"));

  RecipeDef &root = r.def("road");
  root.in(1, "spacing", "float", lit(10.0));
  root.in(2, "cut", "float", lit(0.67));
  root.in(3, "fill", "float", lit(0.5));
  root.in(4, "limit", "float"); /* how far a slope may go. Without a default: none */
  root.in(5, "start", "vec2", lit(0.0, 40.0));
  root.out(6, "body", "body");
  root.out(7, "stations", "coll");
  root.node(10, "terrain.grid", {{"origin", lit(0.0, 0.0, 100.0)}, {"spacing", lit(50.0)}});
  root.node(11, "terrain.body", {{"terrain", at(10, "terrain")}, {"block", lit(4)}});
  root.group(20, "centre_line", {{key(1), from_in(5)}, {key(2), lit(0.05)}});
  root.node(21, "curve.stations", {{"curve", at(20, 3)}, {"spacing", from_in(1)}, {"anchor", lit(0.0)}, {"corners", lit(false)}});
  root.group(30, "carriageway", {{key(1), lit(-1)}});
  root.group(31, "carriageway", {{key(1), lit(1)}, {key(2), lit(3.75)}});
  root.node(32, "lanes.merge", {{"a", at(30, 4)}, {"b", at(31, 4)}});
  root.node(33, "road.section", {{"lanes", at(32, "lanes")}});
  root.node(40, "corridor.fit", {{"alignment", at(20, 3)}, {"section", at(33, "section")}, {"terrain", at(10, "terrain")}, {"stations", at(21, "frames")}, {"cut", from_in(2)}, {"fill", from_in(3)}, {"limit", from_in(4)}});
  root.node(41, "corridor.place", {{"ground", at(11, "body")}, {"corridor", at(40, "corridor")}});
  finish_body(root, 60, at(41, "body"), {{"ground", "solid"}, {"road", "solid"}, {"air", "empty"}});
  root.result(6, at(60, "body"));
  root.result(7, at(21, "frames"));
  return r;
}

/* ---- documents ---- */

inline void fill_heights(gen::HeightGrid &grid, int rows, int columns)
{
  grid.rows = rows;
  grid.columns = columns;
  grid.heights.resize(size_t(rows) * size_t(columns));
  for (size_t i = 0; i < grid.heights.size(); i++) {
    grid.heights[i] = gen::terrain_height(int64_t(i) / columns, int64_t(i) % columns);
  }
  grid.changed();
}
/* A new block with G3's terrain at that size. */
inline cd::BlockHandle add_heights(Doc &d, int rows, int columns)
{
  gen::HeightBlock *block = gen::new_height_block();
  fill_heights(*block->grid, rows, columns);
  cd::Result<cd::BlockHandle> h = d.lib.create(cd::TypeId::of(gen::kHeightGrid), "samples", block);
  UT_CHECK(ok(h.status()));
  return *h;
}
inline gen::HeightGrid &heights_of(Doc &d, cd::BlockHandle h)
{
  return *gen::height_block(*d.lib.get(h)).grid;
}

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
  cd::BlockHandle give_samples(const Graph &g, int64_t node, int rows = 5, int columns = 9)
  {
    const cd::BlockHandle h = add_heights(*this, rows, columns);
    UT_CHECK(ok(g.def->setParam(cd::NodeId{node}, "samples", pointer(lib.get(h)->id(), gen::kHeightGrid))));
    return h;
  }
};

} // namespace
