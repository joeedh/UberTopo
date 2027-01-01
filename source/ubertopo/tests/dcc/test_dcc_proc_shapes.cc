/* The ops of shape/ as node types, and those that the simple building added: the enum of `logic`, the literals of
 * `select`, the lists `corner`, `waypoint` and `section_corner` as parameters, and the types `profile`, `curve` and
 * `section` as sockets. The bridge has them with nothing of its own. What the ops do is in test_proc_column_choice.cc,
 * test_proc_layout.cc and the tests test_shape_*.cc, without coredcc. */

#include "proc_author.h"
#include "proc_spike_dcc.h"

#include "../support/shape_bench.h"
#include "../support/shape_paths.h"
#include "../support/shape_sweeps.h"
#include "../support/shape_wires.h"

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/shape/all_ops.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/join/realize.h"

#include "coredcc/graph/node_type.h"

namespace {

using ubertopo::test::cells_text, ubertopo::test::is_text;

/* What a host had before plan 5, and what a host has that takes everything. */
proc::OpTable host_table(bool building)
{
  proc::OpTable t;
  proc::string why;
  if (building) {
    UT_CHECK(ubertopo::shape::add_all_ops(t, why));
  }
  else {
    UT_CHECK(proc::add_number_ops(t, why) && proc::add_compare_op(t, why) && proc::add_collection_ops(t, why) &&
             proc::add_frame_ops(t, why) && proc::add_prototype_ops(t, why) && proc::add_placement_ops(t, why));
  }
  return t;
}

const struct {
  const char *name;
  int inputs, outputs, params;
} kOps[] = {{"logic", 2, 1, 1},
            {"select", 7, 1, 0},
            {"column.text", 2, 1, 0},
            {"layout.grid", 6, 1, 0},
            {"profile.make", 1, 1, 1},
            {"profile.pick", 3, 1, 1},
            {"profile.rect", 2, 1, 0},
            {"frame.fit", 1, 2, 0},
            {"profile.inset", 2, 1, 0},
            {"corner.add", 5, 1, 0},
            {"outline_corner.add", 7, 1, 0},
            {"extrude", 4, 1, 0},
            {"shape.faces", 1, 1, 0},
            {"shape.set_faces", 2, 1, 0},
            {"shape.empty", 0, 1, 0},
            {"body.finish", 2, 2, 1},
            {"switch.shape", 3, 1, 0},
            {"switch.body", 3, 1, 0},
            {"proto.make.body", 2, 1, 1},
            {"face.openings", 3, 1, 0},
            {"roof.pitched", 3, 1, 0},
            {"curve.polyline", 2, 1, 1},
            {"curve.stations", 3, 1, 1},
            {"waypoint.add", 5, 1, 0},
            {"curve.chords", 5, 1, 0},
            {"switch.curve", 3, 1, 0},
            {"section.make", 2, 1, 1},
            {"section_corner.add", 5, 1, 0},
            {"switch.section", 3, 1, 0},
            {"sweep", 3, 1, 0},
            {"revolve", 3, 1, 0},
            {"shape.mirror", 1, 1, 1},
            {"body.set_columns", 2, 1, 1},
            {"shape.twist", 5, 2, 0},
            {"shape.bend", 5, 2, 0},
            {"place.twist", 5, 2, 0},
            {"place.bend", 5, 2, 0},
            {"wire.span", 5, 1, 0},
            {"body.implicit", 3, 2, 2},
            {"assembly.add", 3, 1, 0},
            {"switch.assembly", 3, 1, 0},
            {"body.realize", 1, 2, 0},
            {"bend_point.add", 6, 1, 0},
            {"curve.alignment", 1, 1, 1},
            {"curve.profile", 4, 1, 0},
            {"curve.raise", 4, 1, 0},
            {"text_number.add", 3, 1, 0},
            {"column.by_text", 2, 1, 1},
            {"column.join_text", 3, 1, 0},
            {"field.noise", 4, 1, 0},
            {"random.value", 4, 1, 1},
            {"random.turn", 2, 1, 1},
            {"prune.spacing", 5, 2, 0},
            {"sample.lattice", 3, 1, 0},
            {"profile.area", 1, 1, 0},
            {"query.inside", 2, 1, 0},
            {"query.distance", 5, 1, 0},
            {"aggregate", 2, 1, 2},
            {"stand.measure", 2, 1, 0},
            {"stand.layers", 6, 1, 0},
            {"row.number", 1, 1, 1},
            {"row.text", 1, 1, 1},
            {"row.seed", 2, 1, 1},
            {"place_point.add", 5, 1, 0},
            {"place.points", 1, 1, 1},
            {"place.joint", 14, 1, 1},
            {"pose.add", 5, 1, 0},
            {"assembly.place", 3, 1, 1},
            {"assembly.table", 2, 1, 0},
            {"column_pair.add", 3, 1, 0},
            {"attr.join_equal", 4, 2, 3},
            {"merge", 3, 1, 0},
            {"assembly.merge", 3, 1, 0}};

void check_types(const cd::NodeTypeRegistry &types)
{
  for (const auto &op : kOps) {
    const cd::NodeType *type = types.find((std::string("proc.") + op.name).c_str());
    const bool good = type && int(type->inputs.size()) == op.inputs && int(type->outputs.size()) == op.outputs &&
                      int(type->params.size()) == op.params;
    if (!good) {
      fprintf(stderr, "proc.%s: %d inputs, %d outputs, %d parameters\n", op.name, type ? int(type->inputs.size()) : -1,
              type ? int(type->outputs.size()) : -1, type ? int(type->params.size()) : -1);
    }
    UT_CHECK(good);
  }
}

/* A host without the ops has none of them, and can get them later in the same Runtime. */
void test_hosts()
{
  Doc d(host_table(false));
  const cd::NodeTypeRegistry &types = d.rt.ext<cd::NodeTypeRegistry>();
  const cd::SocketTypeRegistry &sockets = d.rt.ext<cd::SocketTypeRegistry>();
  const int before = types.size();
  for (const auto &op : kOps) {
    UT_CHECK(!types.find((std::string("proc.") + op.name).c_str()));
  }
  constexpr const char *kSockets[] = {"proc.profile",   "proc.corner",         "proc.shape",    "proc.body",
                                      "proc.occupancy", "proc.roof_kind",      "proc.curve",    "proc.waypoint",
                                      "proc.section",   "proc.section_corner", "proc.assembly", "proc.bend_point",
                                      "proc.row",       "proc.place_point",    "proc.pose",
                                      "proc.column_pair", "proc.outline_corner"};
  for (const char *name : kSockets) {
    UT_CHECK(!sockets.find(name));
  }
  UT_CHECK(ok(dcc::register_proc_graphs(d.rt, host_table(true))));
  UT_CHECK(types.size() == before + int(std::size(kOps)));
  for (const char *name : kSockets) {
    UT_CHECK(sockets.find(name));
  }
  check_types(types);
  /* and the other way round */
  Doc all(host_table(true));
  UT_CHECK(all.rt.ext<cd::NodeTypeRegistry>().size() == types.size());
  UT_CHECK(ok(dcc::register_proc_graphs(all.rt, host_table(false))));
  check_types(all.rt.ext<cd::NodeTypeRegistry>());
}

cd::PropValue corner(const char *key, double x, double y, int ring = 0)
{
  litestl::util::Vector<cd::PropValue::Field> fields;
  fields.append(cd::PropValue::Field{"key", cd::PropValue::ofString(key)});
  fields.append(cd::PropValue::Field{"x", cd::PropValue::ofFloat(x)});
  fields.append(cd::PropValue::Field{"y", cd::PropValue::ofFloat(y)});
  fields.append(cd::PropValue::Field{"ring", cd::PropValue::ofInt(ring)});
  return cd::PropValue::ofStruct(std::move(fields));
}

/* A plan with a courtyard, of which one corner comes from corner.add; openings on two walls, some of them doors; and
 * two storeys on the plan, 3 and 4 m high, with windows, finished as a solid body. */
Recipe house()
{
  const auto name = [](const char *s) { return cd::PropValue::ofString(s); };
  Recipe r("house");
  RecipeDef &d = r.def("house");
  d.out(1, "plan", "profile");
  d.out(2, "frame", "frame");
  d.out(3, "openings", "coll");
  d.out(4, "kinds", "column");
  d.out(5, "wide", "column");
  litestl::util::Vector<cd::PropValue> corners;
  for (const cd::PropValue &c : {corner("b", 5, 14), corner("c", 1, 14), corner("d", 1, 4), corner("p", 2, 5, 1),
                                 corner("q", 3, 5, 1), corner("r", 3, 6, 1)})
  {
    corners.append(c);
  }
  d.node(10, "corner.add", {{"key", lit("a")}, {"x", lit(5.0)}, {"y", lit(4.0)}, {"ring", lit(0)}});
  d.node(11, "profile.make", {{"before", at(10, "items")}}, {{"corners", cd::PropValue::ofList(std::move(corners))}});
  d.node(12, "frame.fit", {{"profile", at(11, "profile")}});
  d.result(1, at(12, "profile"));
  d.result(2, at(12, "frame"));

  d.node(20, "series", {{"first", lit(8)}, {"count", lit(2)}});
  d.node(21, "attr.get", {{"items", at(20, "items")}}, {{"name", name("number")}});
  d.node(22, "attr.set", {{"items", at(20, "items")}, {"values", at(21, "values")}}, {{"name", name("length")}});
  d.node(23, "attr.set", {{"items", at(22, "items")}, {"values", at(21, "values")}}, {{"name", name("height")}});
  d.node(24, "layout.grid", {{"walls", at(23, "items")}, {"spacing", lit(2.5)}, {"margin", lit(0.5)}});
  d.result(3, at(24, "openings"));
  d.node(25, "attr.get", {{"items", at(24, "openings")}}, {{"name", name("number")}});
  d.node(26, "column.compare", {{"a", at(25, "values")}, {"number", lit(0.0)}}, {{"op", name("equal")}});
  d.node(27, "logic", {{"a", at(26, "flags")}}, {{"kind", name("not")}});
  d.node(28, "select", {{"choice", at(27, "flags")}, {"no_text", lit("door")}, {"yes_text", lit("window")}});
  d.result(4, at(28, "values"));
  d.node(29, "attr.get", {{"items", at(24, "openings")}}, {{"name", name("width")}});
  d.node(30, "select", {{"choice", at(27, "flags")}, {"no_number", lit(2.0)}, {"yes", at(29, "values")}});
  d.result(5, at(30, "values"));

  d.out(6, "body", "body");
  d.node(40, "series", {{"first", lit(3)}, {"count", lit(2)}});
  d.node(41, "attr.get", {{"items", at(40, "items")}}, {{"name", name("number")}});
  d.node(42, "attr.set", {{"items", at(40, "items")}, {"values", at(41, "values")}}, {{"name", name("height")}});
  d.node(43, "extrude", {{"profile", at(12, "profile")}, {"storeys", at(42, "items")}, {"parapet", lit(0.5)}});
  d.node(45, "shape.faces", {{"shape", at(43, "shape")}});
  d.node(46, "attr.get", {{"items", at(45, "faces")}}, {{"name", name("class")}});
  d.node(47, "column.is", {{"a", at(46, "values")}, {"text", lit("wall")}});
  d.node(48, "filter", {{"items", at(45, "faces")}, {"flags", at(47, "flags")}});
  d.node(49, "layout.grid", {{"walls", at(48, "match")}, {"spacing", lit(2.5)}, {"margin", lit(0.5)}});
  d.node(50, "face.openings", {{"shape", at(43, "shape")}, {"openings", at(49, "openings")}, {"depth", lit(0.2)}});
  d.node(44, "body.finish",
         {{"shape", at(50, "shape")}, {"inside", Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofEnum(1)}}},
         {{"check", name("full")}});
  d.result(6, at(44, "body"));
  return r;
}

void test_house()
{
  Doc d(host_table(true));
  const Recipe recipe = house();
  Author author(d, recipe);
  const Graph root = author.build();
  d.good(root.h);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  proc::Cache cache;
  proc::State state;
  proc::RunResult r;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  const auto run = [&]() {
    if (!bridge.translate(root.h)) {
      fprintf(stderr, "%s\n", bridge.error().describe().c_str());
      return false;
    }
    const dcc::ProcGraph &g = bridge.graph();
    return proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, r);
  };
  if (!run()) {
    fprintf(stderr, "%s\n", r.error.describe().c_str());
    UT_CHECK(false);
    return;
  }
  UT_CHECK(is_text(ubertopo::test::corners_text(static_cast<const ubertopo::shape::Profile &>(*r.outputs[0].object())),
                   "a 0,0 b 10,0 c 10,4 d 0,4 | p 1,3 r 2,2 q 1,2"));
  const proc::Frame &frame = static_cast<const proc::FrameValue &>(*r.outputs[1].object()).frame;
  UT_CHECK(frame.at[0] == 5 && frame.at[1] == 4 && frame.turn[0] == 1 && frame.turn[3] == 1);
  const proc::Collection &openings = static_cast<const proc::Collection &>(*r.outputs[2].object());
  UT_CHECK(is_text(cells_text(*openings.find("number")), "int 0 1 0 1 2"));
  const auto column = [&](int output) {
    return cells_text(static_cast<const proc::ColumnValues &>(*r.outputs[output].object()).cells());
  };
  UT_CHECK(is_text(column(3), "string door window door window window"));
  UT_CHECK(is_text(column(4), "float 2 1.2 2 1.2 1.2"));

  const auto &body = static_cast<const ubertopo::shape::Body &>(*r.outputs[5].object());
  /* in each storey, 3 windows in the long walls and 1 in the short ones: a pane and 4 reveals each */
  UT_CHECK(body.k.faces.live_count() == 2 * (1 + 7) + 1 + 7 + 2 * 8 * 5 && body.k.regions.live_count() == 3);
  UT_CHECK(ubertopo::topo::occupancy(body.k, ubertopo::topo::RegionRef(1)) == ubertopo::topo::Occupancy::Solid);

  /* another item of the enum, whose missing operand is the op's error at that node */
  UT_CHECK(ok(root.def->setParam(cd::NodeId{27}, "kind", cd::PropValue::ofString("and"))) && !run());
  UT_CHECK(r.error.node == 27 &&
           std::string(r.error.describe().c_str()).find("logic: and needs the operand b") != std::string::npos);
}

/* A rectangle with one storey and a roof, whose kind is an input of the graph. */
void test_roof()
{
  Doc d(host_table(true));
  Recipe r("roofed");
  RecipeDef &def = r.def("roofed");
  def.in(1, "roof", "roof_kind", lit("gable"));
  def.out(2, "shape", "shape");
  def.out(3, "body", "body");
  const auto name = [](const char *s) { return cd::PropValue::ofString(s); };
  def.node(10, "profile.rect", {{"width", lit(10.0)}, {"depth", lit(6.0)}});
  def.node(11, "series", {{"first", lit(3)}, {"count", lit(1)}});
  def.node(12, "attr.get", {{"items", at(11, "items")}}, {{"name", name("number")}});
  def.node(13, "attr.set", {{"items", at(11, "items")}, {"values", at(12, "values")}}, {{"name", name("height")}});
  def.node(14, "extrude", {{"profile", at(10, "profile")}, {"storeys", at(13, "items")}});
  def.node(15, "roof.pitched", {{"shape", at(14, "shape")}, {"kind", from_in(1)}, {"pitch", lit(0.5)}});
  def.node(16, "body.finish", {{"shape", at(15, "shape")}}, {{"check", name("full")}});
  def.result(2, at(15, "shape"));
  def.result(3, at(16, "body"));
  Author author(d, r);
  const Graph root = author.build();
  d.good(root.h);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  const auto roofs = [&](const char *want) {
    proc::Cache cache;
    proc::State state;
    proc::RunResult result;
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    const bool translated = bridge.translate(root.h);
    const dcc::ProcGraph &g = bridge.graph();
    if (!translated || !proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, result)) {
      fprintf(stderr, "%s\n", (translated ? result.error.describe() : bridge.error().describe()).c_str());
      return false;
    }
    const auto &shape = static_cast<const ubertopo::shape::Shape &>(*result.outputs[0].object());
    const auto &body = static_cast<const ubertopo::shape::Body &>(*result.outputs[1].object());
    return is_text(cells_text(*shape.faces().find("class")), want) && body.k.regions.live_count() == 3;
  };
  const auto set_kind = [&](const cd::PropValue &v) {
    UT_CHECK(d.edit(root, "kind", [&](cd::GraphEdit &e) { return e.setInterfaceDefault(1, v); }));
  };
  constexpr const char *kGable = "string floor wall wall wall wall floor roof gable roof gable";
  UT_CHECK(roofs(kGable));
  set_kind(name("hip"));
  UT_CHECK(roofs("string floor wall wall wall wall floor roof roof roof roof"));
  set_kind(cd::PropValue::ofEnum(2));
  UT_CHECK(roofs("string floor wall wall wall wall floor roof gable gable gable"));
  UT_CHECK(d.undo() && d.undo() && roofs(kGable));
}

cd::PropValue waypoints(const ubertopo::test::PathPoints &points)
{
  litestl::util::Vector<cd::PropValue> out;
  for (const auto &p : points) {
    litestl::util::Vector<cd::PropValue::Field> fields;
    fields.append(cd::PropValue::Field{"key", cd::PropValue::ofString(p.key)});
    fields.append(cd::PropValue::Field{"x", cd::PropValue::ofFloat(p.x)});
    fields.append(cd::PropValue::Field{"y", cd::PropValue::ofFloat(p.y)});
    fields.append(cd::PropValue::Field{"z", cd::PropValue::ofFloat(p.z)});
    out.append(cd::PropValue::ofStruct(std::move(fields)));
  }
  return cd::PropValue::ofList(std::move(out));
}

/* An open path, whose first point comes from waypoint.add, or a closed one, by an input of the graph, with stations. */
void test_path()
{
  Doc d(host_table(true));
  Recipe r("line");
  RecipeDef &def = r.def("line");
  def.in(1, "around", "bool", lit(false));
  def.out(2, "path", "curve");
  def.out(3, "stations", "coll");
  const auto name = [](const char *s) { return cd::PropValue::ofString(s); };
  def.node(10, "waypoint.add", {{"key", lit("a")}, {"x", lit(0.0)}, {"y", lit(0.0)}, {"z", lit(0.0)}});
  def.node(11, "curve.polyline", {{"before", at(10, "items")}},
           {{"points", waypoints({{"b", 20, 0, 2}, {"c", 20, 10, 2}})}});
  def.node(12, "curve.polyline", {{"closed", lit(true)}},
           {{"points", waypoints({{"p", 0, 0}, {"q", 12, 0}, {"r", 12, 8}, {"s", 0, 8}})}});
  def.node(13, "switch.curve", {{"choice", from_in(1)}, {"no", at(11, "curve")}, {"yes", at(12, "curve")}});
  def.node(14, "curve.stations", {{"curve", at(13, "value")}, {"spacing", lit(10.0)}}, {{"spread", name("even")}});
  def.result(2, at(13, "value"));
  def.result(3, at(14, "items"));
  Author author(d, r);
  const Graph root = author.build();
  d.good(root.h);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  proc::Cache cache;
  const auto gives = [&](const char *path, const char *stations) {
    proc::State state;
    proc::RunResult result;
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    const bool translated = bridge.translate(root.h);
    const dcc::ProcGraph &g = bridge.graph();
    if (!translated || !proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, result)) {
      fprintf(stderr, "%s\n", (translated ? result.error.describe() : bridge.error().describe()).c_str());
      return false;
    }
    return is_text(ubertopo::test::path_text(static_cast<const ubertopo::shape::Path &>(*result.outputs[0].object())),
                   path) &&
           is_text(ubertopo::test::stations_text(static_cast<const proc::Collection &>(*result.outputs[1].object())),
                   stations);
  };
  constexpr const char *kOpen = "a 0,0,0 b 20,0,2 c 20,10,2 open";
  constexpr const char *kEven = "0 @0 0,0,0 +x a\n1 @10 10,0,1 +x\n2 @20 20,0,2 ~ b\n3 @30 20,10,2 +y c";
  UT_CHECK(gives(kOpen, kEven));
  UT_CHECK(
      d.edit(root, "around", [&](cd::GraphEdit &e) { return e.setInterfaceDefault(1, cd::PropValue::ofBool(true)); }));
  UT_CHECK(gives("p 0,0,0 q 12,0,0 r 12,8,0 s 0,8,0 closed",
                 "0 @0 0,0,0 ~ p\n1 @6 6,0,0 +x\n2 @12 12,0,0 ~ q\n3 @20 12,8,0 ~ r\n4 @26 6,8,0 -x\n5 @32 0,8,0 ~ s"));
  UT_CHECK(d.undo() && gives(kOpen, kEven));
  /* the list of points and the way of spreading are values of their nodes */
  UT_CHECK(d.edit(root, "points", [&](cd::GraphEdit &e) {
    return e.setParam(cd::NodeId{11}, "points", waypoints({{"b", 5, 0}, {"c", 5, 10}}));
  }));
  UT_CHECK(
      d.edit(root, "spread", [&](cd::GraphEdit &e) { return e.setParam(cd::NodeId{14}, "spread", name("exact")); }));
  UT_CHECK(gives("a 0,0,0 b 5,0,0 c 5,10,0 open", "0 @0 0,0,0 +x a\n1 @10 5,5,0 +y"));
  UT_CHECK(d.undo() && d.undo() && gives(kOpen, kEven));
}

/* A list of structs whose fields are texts or numbers. */
using Fields = std::vector<std::pair<const char *, cd::PropValue>>;
cd::PropValue entries(const std::vector<Fields> &all)
{
  litestl::util::Vector<cd::PropValue> out;
  for (const Fields &entry : all) {
    litestl::util::Vector<cd::PropValue::Field> fields;
    for (const auto &[name, value] : entry) {
      fields.append(cd::PropValue::Field{name, value});
    }
    out.append(cd::PropValue::ofStruct(std::move(fields)));
  }
  return cd::PropValue::ofList(std::move(out));
}
cd::PropValue section_corners(const ubertopo::test::SectionPoints &corners)
{
  std::vector<Fields> all;
  for (const auto &c : corners) {
    all.push_back({{"key", cd::PropValue::ofString(c.key)},
                   {"x", cd::PropValue::ofFloat(c.x)},
                   {"y", cd::PropValue::ofFloat(c.y)},
                   {"class", cd::PropValue::ofString(c.name)}});
  }
  return entries(all);
}

/* Half of a wall along a path, whose first corner comes from section_corner.add, or a pole, by an input of the graph.
 * The wall is mirrored at a plane, which is a parameter, and the body gets the faces' numbers. */
void test_sweep()
{
  Doc d(host_table(true));
  Recipe r("parts");
  RecipeDef &def = r.def("parts");
  def.in(1, "pole", "bool", lit(false));
  def.out(2, "shape", "shape");
  def.out(3, "body", "body");
  const auto name = [](const char *s) { return cd::PropValue::ofString(s); };
  def.node(10, "section_corner.add", {{"key", lit("a")}, {"x", lit(0.125)}, {"y", lit(0.0)}, {"class", lit("left")}});
  def.node(
      11, "section.make", {{"before", at(10, "items")}},
      {{"corners", section_corners({{"b", 0.125, 3, "top"}, {"c", -0.125, 3, "right"}, {"d", -0.125, 0, "low"}})}});
  def.node(12, "curve.polyline", {}, {{"points", waypoints({{"p", 0, 0}, {"q", 20, 0}, {"r", 20, 10}})}});
  def.node(13, "sweep", {{"section", at(11, "section")}, {"curve", at(12, "curve")}, {"material", lit("concrete")}});
  def.node(14, "shape.mirror", {{"shape", at(13, "shape")}}, {{"plane", name("yz")}});
  def.node(15, "section.make", {{"closed", lit(false)}},
           {{"corners",
             section_corners({{"a", 0, 0, "end"}, {"b", 0.15, 0, "pole"}, {"c", 0.09, 9, "end"}, {"d", 0, 9, ""}})}});
  def.node(16, "revolve", {{"section", at(15, "section")}, {"segments", lit(8)}});
  def.node(17, "switch.shape", {{"choice", from_in(1)}, {"no", at(14, "shape")}, {"yes", at(16, "shape")}});
  def.node(18, "body.finish", {{"shape", at(17, "value")}}, {{"check", name("full")}});
  def.node(19, "shape.faces", {{"shape", at(17, "value")}});
  def.node(20, "body.set_columns", {{"body", at(18, "body")}, {"faces", at(19, "faces")}},
           {{"columns", entries({{{"name", name("number")}}, {{"name", name("height")}}})}});
  def.result(2, at(17, "value"));
  def.result(3, at(20, "body"));
  Author author(d, r);
  const Graph root = author.build();
  d.good(root.h);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  proc::Cache cache;
  proc::RunResult result;
  const auto gives = [&](const char *want) {
    proc::State state;
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    const bool translated = bridge.translate(root.h);
    const dcc::ProcGraph &g = bridge.graph();
    if (!translated || !proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, result)) {
      fprintf(stderr, "%s\n", (translated ? result.error.describe() : bridge.error().describe()).c_str());
      return false;
    }
    const auto &body = static_cast<const ubertopo::shape::Body &>(*result.outputs[1].object());
    ubertopo::shape::BodyParts parts;
    UT_CHECK(ubertopo::shape::parts_of(body, parts) && parts.columns.size() == 2);
    return is_text(ubertopo::test::size_text(static_cast<const ubertopo::shape::Shape &>(*result.outputs[0].object())),
                   want);
  };
  constexpr const char *kWall = "2 cap 4 left 4 low 4 right 4 top, 20 points";
  UT_CHECK(gives(kWall));
  UT_CHECK(
      d.edit(root, "pole", [&](cd::GraphEdit &e) { return e.setInterfaceDefault(1, cd::PropValue::ofBool(true)); }));
  UT_CHECK(gives("2 end 8 pole, 16 points"));
  UT_CHECK(d.undo() && gives(kWall));
  /* at another plane, the wall is on both sides */
  UT_CHECK(d.edit(root, "plane", [&](cd::GraphEdit &e) { return e.setParam(cd::NodeId{14}, "plane", name("zx")); }));
  UT_CHECK(!gives(kWall) && result.error.node == 14);
  UT_CHECK(d.edit(root, "plane", [&](cd::GraphEdit &e) { return e.setParam(cd::NodeId{14}, "plane", name("xy")); }));
  UT_CHECK(gives("4 cap 4 left 4 right 4 top, 18 points"));
}

/* Wires between the stations of a path, whose sag is an input of the graph. */
void test_wires()
{
  Doc d(host_table(true));
  Recipe r("wires");
  RecipeDef &def = r.def("wires");
  def.in(1, "sag", "float", lit(0.5));
  def.out(2, "wires", "coll");
  const auto name = [](const char *s) { return cd::PropValue::ofString(s); };
  def.node(10, "curve.polyline", {}, {{"points", waypoints({{"p", 0, 0, 9}, {"q", 80, 0, 9}, {"r", 80, 40, 9}})}});
  def.node(11, "curve.stations", {{"curve", at(10, "curve")}, {"spacing", lit(40.0)}});
  def.node(12, "attr.get", {{"items", at(11, "items")}}, {{"name", name("is_last")}});
  def.node(13, "filter", {{"items", at(11, "items")}, {"flags", at(12, "values")}});
  def.node(14, "attr.join", {{"items", at(13, "rest")}, {"from", at(11, "items")}},
           {{"by", name("next")}, {"prefix", name("to_")}});
  def.node(15, "wire.span",
           {{"pairs", at(14, "items")}, {"sag", from_in(1)}, {"radius", lit(0.01)}, {"material", lit("copper")}});
  def.result(2, at(15, "items"));
  Author author(d, r);
  const Graph root = author.build();
  d.good(root.h);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  proc::Cache cache;
  /* the sag of the one prototype that all wires have */
  const auto gives = [&](double sag) {
    proc::State state;
    proc::RunResult result;
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    const bool translated = bridge.translate(root.h);
    const dcc::ProcGraph &g = bridge.graph();
    if (!translated || !proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, result)) {
      fprintf(stderr, "%s\n", (translated ? result.error.describe() : bridge.error().describe()).c_str());
      return false;
    }
    const auto &wires = static_cast<const proc::Collection &>(*result.outputs[0].object());
    const ubertopo::test::WireShape wire(ubertopo::test::body_of(wires, 0));
    double middle[3];
    wire.at(0.5, middle);
    return ubertopo::test::prototypes_of(wires) == 1 && std::fabs(middle[2] + sag) < 1e-9 &&
           wire.material == "copper" &&
           is_text(ubertopo::test::frames_text(ubertopo::test::placements_of(wires)),
                   "0,0,9 x 1,0,0 z 0,0,1\n40,0,9 x 1,0,0 z 0,0,1\n80,0,9 x 0,1,0 z 0,0,1");
  };
  UT_CHECK(gives(0.5));
  UT_CHECK(d.edit(root, "sag", [&](cd::GraphEdit &e) { return e.setInterfaceDefault(1, cd::PropValue::ofFloat(2)); }));
  UT_CHECK(gives(2));
  UT_CHECK(d.undo() && gives(0.5));
}

/* Two poles in one body, and by an input of the graph a cap on each, which is joined to it. */
void test_joined()
{
  Doc d(host_table(true));
  Recipe r("poles");
  RecipeDef &def = r.def("poles");
  def.in(1, "caps", "bool", lit(false));
  def.out(2, "parts", "assembly");
  def.out(3, "body", "body");
  const auto name = [](const char *s) { return cd::PropValue::ofString(s); };
  def.node(10, "curve.polyline", {}, {{"points", waypoints({{"p", 0, 0}, {"q", 40, 0}})}});
  def.node(11, "curve.stations", {{"curve", at(10, "curve")}, {"spacing", lit(40.0)}});
  const auto part = [&](int node, const ubertopo::test::SectionPoints &corners, const char *material) {
    def.node(node, "section.make", {{"closed", lit(false)}}, {{"corners", section_corners(corners)}});
    def.node(node + 1, "revolve",
             {{"section", at(node, "section")}, {"segments", lit(8)}, {"material", lit(material)}});
    def.node(node + 2, "body.finish",
             {{"shape", at(node + 1, "shape")}, {"inside", Arg{Arg::Kind::Literal, 0, {}, cd::PropValue::ofEnum(1)}}},
             {{"check", name("full")}});
    def.node(node + 3, "proto.make.body", {{"content", at(node + 2, "body")}});
    def.node(node + 4, "place.at", {{"frames", at(11, "items")}, {"prototype", at(node + 3, "prototype")}});
  };
  part(20, {{"a", 0, 0, "end"}, {"b", 0.15, 0, "side"}, {"c", 0.09, 9, "end"}, {"d", 0, 9, ""}}, "wood");
  part(30, {{"a", 0, 9, "end"}, {"b", 0.2, 9, "side"}, {"c", 0.2, 9.1, "end"}, {"d", 0, 9.1, ""}}, "zinc");
  def.node(40, "assembly.add", {{"name", lit("poles")}, {"items", at(24, "items")}});
  def.node(41, "assembly.add", {{"before", at(40, "parts")}, {"name", lit("caps")}, {"items", at(34, "items")}});
  def.node(42, "switch.assembly", {{"choice", from_in(1)}, {"no", at(40, "parts")}, {"yes", at(41, "parts")}});
  def.node(43, "body.realize", {{"parts", at(42, "value")}});
  def.result(2, at(42, "value"));
  def.result(3, at(43, "body"));
  Author author(d, r);
  const Graph root = author.build();
  d.good(root.h);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  proc::Cache cache;
  const auto gives = [&](int tables, int faces, int regions, int materials) {
    proc::State state;
    proc::RunResult result;
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    const bool translated = bridge.translate(root.h);
    const dcc::ProcGraph &g = bridge.graph();
    if (!translated || !proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, result)) {
      fprintf(stderr, "%s\n", (translated ? result.error.describe() : bridge.error().describe()).c_str());
      return false;
    }
    const auto &parts = static_cast<const proc::AssemblyTables &>(*result.outputs[0].object());
    const auto &body = static_cast<const ubertopo::shape::Body &>(*result.outputs[1].object());
    const int got[] = {parts.size(), int(body.k.faces.live_count()), int(body.k.regions.live_count()),
                       int(body.materials.size())};
    const int wanted[] = {tables, faces, regions, materials};
    const bool same = std::equal(std::begin(got), std::end(got), wanted);
    if (!same) {
      fprintf(stderr, "%d tables, %d faces, %d regions, %d materials\n", got[0], got[1], got[2], got[3]);
    }
    return same;
  };
  /* the outside is a region too */
  UT_CHECK(gives(1, 2 * 10, 1 + 2, 1));
  UT_CHECK(
      d.edit(root, "caps", [&](cd::GraphEdit &e) { return e.setInterfaceDefault(1, cd::PropValue::ofBool(true)); }));
  UT_CHECK(gives(2, 2 * 20, 1 + 4, 2));
  UT_CHECK(d.undo() && gives(1, 2 * 10, 1 + 2, 1));
}

} // namespace

int main()
{
  test_hosts();
  test_house();
  test_roof();
  test_path();
  test_sweep();
  test_wires();
  test_joined();
  return ut_test_end();
}
