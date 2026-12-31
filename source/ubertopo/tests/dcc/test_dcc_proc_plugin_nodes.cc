/* dcc/plugin_nodes.h: the nodes that a C++ plugin adds to procedural graphs. The plugins are linked into the test and
 * go through coredcc's registry of plugins, as one from a file does. test_dcc_proc_plugin_ops.cc tests what is below
 * that. */

#include "ubertopo/dcc/plugin_nodes.h"

/* ---- The plugin of the header's comment ---- */

/* The same text, with the header's two other includes. */
#include "ubertopo/shape/faces/shape_maker.h"
#include "ubertopo/shape/units.h"

namespace coredcc_plugin_mytools {

using namespace ubertopo;

// Numbers of the inputs, the parameters and the outputs, each in the order in which setup() adds them.
enum Input { kSpan, kHeight, kWidth };
enum Param { kMaterial };
enum Output { kShape };

// An upright fin: a triangle in the plane x, z that is kWidth thick.
void fin(proc::OpCall &call)
{
  const double span = call.number(kSpan), height = call.number(kHeight), width = call.number(kWidth);
  for (const int i : {kSpan, kHeight, kWidth}) {
    if (!(call.number(i) >= 0.01 && call.number(i) <= 1000)) {
      return call.fail("the sizes of a fin have to be from 0.01 to 1000 m", i);
    }
  }
  shape::ShapeMaker maker;
  const proc::PersistentId inside = call.make_id("inside");
  maker.add_space(inside, {}, {.name = "fin"});

  // two triangles: points 0 to 2 at y = 0, and 3 to 5 at y = width
  const double corners[3][2] = {{0, 0}, {span, 0}, {0, height}};
  for (int i = 0; i < 6; i++) {
    const auto steps = [](double metres) { return int32_t(shape::to_steps(metres)); };
    maker.point(call.make_id("point", i),
                {steps(corners[i % 3][0]), steps(i < 3 ? 0 : width), steps(corners[i % 3][1])});
  }
  // counter-clockwise when seen from outside
  const litestl::util::Vector<int> faces[] = {{0, 1, 2}, {3, 5, 4}, {0, 3, 4, 1}, {1, 4, 5, 2}, {2, 5, 3, 0}};
  const char *const names[] = {"side", "side", "bottom", "slope", "back"};
  for (int i = 0; i < 5; i++) {
    shape::FaceValues values;
    values.name = names[i];
    values.material = call.param(kMaterial).s;
    values.side[1] = inside; // side[0], the front, stays outside
    maker.add_face(call.make_id("face", i), {}, values, shape::one_loop(faces[i]));
  }
  proc::string why;
  proc::ObjectPtr made = maker.finish(why);
  if (!made) {
    return call.fail(why);
  }
  call.give(kShape, std::move(made));
}

coredcc::Status setup(coredcc::PluginSetup &p)
{
  return dcc::plugin_node(p, dcc::PluginNode("mytools.fin", fin)
                                 .input("span", "float", 4)
                                 .input("height", "float", 2.5)
                                 .input("width", "float", 0.3)
                                 .param("material", "string", "concrete")
                                 .output("shape", "shape"));
}

} // namespace coredcc_plugin_mytools

/* ---- The test ---- */

#include "proc_generated_rig.h"

#include "ubertopo/dcc/proc/generated_faces.h"
#include "ubertopo/dcc/proc/height_block.h"
#include "ubertopo/dcc/proc/height_commands.h"
#include "ubertopo/dcc/proc/migrate.h"
#include "ubertopo/shape/body/body.h"

#include "coredcc/bind/plugin_facades.h"
#include "coredcc/plugin/registry.h"

#include <deque>
#include <functional>
#include <limits>
#include <set>

/* A plugin's command has to be in a namespace of this sort. */
namespace coredcc_plugin_test {
struct Nothing {
  coredcc::Status canRun(coredcc::Context &) const
  {
    return coredcc::Status();
  }
  coredcc::Status exec(coredcc::Context &)
  {
    return coredcc::Status();
  }
  void undo(coredcc::Context &) {}
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard() {}
  static litestl::binding::types::Struct<Nothing> *defineBindings()
  {
    auto *st = new litestl::binding::types::Struct<Nothing>("test::nodes::Nothing", sizeof(Nothing));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};
} // namespace coredcc_plugin_test

namespace {

using dcc::PluginNode;
using proc::OpCall;
using Setup = std::function<cd::Status(cd::PluginSetup &)>;
/* The node of the graph that is the plugin's. */
constexpr int64_t kFin = 20;
constexpr const char *kFinType = "proc.plugin.mytools.fin";

/* ---- Loading ---- */

/* An entry stays as long as the process, as in a plugin's file. */
Setup g_setup;
cd::Status load_entry(cd::Runtime &rt, const char *id, cd::Status (*setup)(cd::PluginSetup &))
{
  static std::deque<cd::PluginEntry> entries;
  cd::PluginEntry entry;
  entry.host = cd::pluginHostKey();
  entry.id = id;
  entry.setup = setup;
  entries.push_back(entry);
  return rt.ext<cd::PluginRegistry>().add(entries.back(), "linked in").status();
}
cd::Status load(cd::Runtime &rt, Setup setup, const char *id = "mytools")
{
  g_setup = std::move(setup);
  return load_entry(rt, id, [](cd::PluginSetup &p) { return g_setup(p); });
}
cd::Status load(cd::Runtime &rt, const PluginNode &node, const char *id = "mytools")
{
  return load(rt, [&](cd::PluginSetup &p) { return dcc::plugin_node(p, node); }, id);
}
cd::Status unload(cd::Runtime &rt, const char *id = "mytools")
{
  return rt.ext<cd::PluginRegistry>().remove(id);
}
const cd::NodeType *node_type(cd::Runtime &rt, const char *name)
{
  return rt.ext<cd::NodeTypeRegistry>().find(name);
}

bool has(const std::string &text, const std::string &part)
{
  const bool good = text.find(part) != std::string::npos;
  if (!good) {
    fprintf(stderr, "wanted: %s\nis:     %s\n", part.c_str(), text.c_str());
  }
  return good;
}
bool says(const cd::Status &s, cd::StatusCode code, const char *part)
{
  return has(s.toString().c_str(), part) && s.code() == code;
}

/* ---- A document ---- */

const dcc::ProcOps &load_with_plugin(cd::Runtime &rt)
{
  const dcc::ProcOps &ops = load_kits(rt);
  UT_CHECK(ok(load_entry(rt, "mytools", coredcc_plugin_mytools::setup)));
  return ops;
}

Recipe fin_recipe()
{
  Recipe r("fins");
  RecipeDef &root = r.def("fins");
  root.node(kFin, "plugin.mytools.fin", {{"span", lit(5.0)}, {"width", lit(0.5)}},
            {{"material", cd::PropValue::ofString("brick")}});
  Steps s{root};
  root.out(1, "body", "body");
  root.result(1, s.add("body.finish", "body", {{"shape", at(kFin, "shape")}}));
  return r;
}

struct Fins : World {
  dcc::Generators gens;
  Shown s;

  Fins() : World(fin_recipe(), load_with_plugin), gens(lib)
  {
    s = show("Fins", root);
    UT_CHECK(one_run(*this, gens).changed && state(s.block) == State::Ready && size(0) == 5);
  }
  double size(int axis) const
  {
    const MeshPtr m = mesh(s.block);
    return m ? m->hi[axis] - m->lo[axis] : 0;
  }
  std::set<std::string> faces() const
  {
    std::set<std::string> out;
    const MeshPtr m = mesh(s.block);
    for (uint32_t i = 0; m && i < m->faces; i++) {
      const PlacedMesh::Face f = m->face(i);
      out.insert(dcc::generated_face_key(f.placement_id, f.face_id));
    }
    return out;
  }
  bool set_input(const char *name, const cd::PropValue &v)
  {
    return edit(root, "Input", [=](cd::GraphEdit &e) { return e.setLiteral(cd::NodeId{kFin}, name, v); });
  }
  bool set_param(const char *name, const cd::PropValue &v)
  {
    return edit(root, "Parameter", [=](cd::GraphEdit &e) { return e.setParam(cd::NodeId{kFin}, name, v); });
  }
};

/* ---- The function ---- */

/* The one of the example, twice as long. */
void longer(OpCall &call)
{
  proc::string why;
  ubertopo::shape::ShapeMaker maker;
  const proc::PersistentId inside = call.make_id("inside");
  maker.add_space(inside, {}, {.name = "fin"});
  const auto steps = [](double metres) { return int32_t(ubertopo::shape::to_steps(metres)); };
  const double x[3] = {0, call.number(0) * 2, 0}, z[3] = {0, 0, call.number(1)};
  for (int i = 0; i < 6; i++) {
    maker.point(call.make_id("point", i), {steps(x[i % 3]), steps(i < 3 ? 0 : 0.5), steps(z[i % 3])});
  }
  const proc::Vector<int> faces[] = {{0, 1, 2}, {3, 5, 4}, {0, 3, 4, 1}, {1, 4, 5, 2}, {2, 5, 3, 0}};
  for (int i = 0; i < 5; i++) {
    ubertopo::shape::FaceValues values;
    values.name = "side";
    values.side[1] = inside;
    maker.add_face(call.make_id("face", i), {}, values, ubertopo::shape::one_loop(faces[i]));
  }
  call.give(0, maker.finish(why));
}
PluginNode longer_fin()
{
  return PluginNode("mytools.fin", longer)
      .input("span", "float", 4)
      .input("height", "float", 2.5)
      .input("width", "float", 0.3)
      .param("material", "string", "concrete")
      .output("shape", "shape");
}

/* A node that makes a body itself, of the same faces. */
void solid(OpCall &call)
{
  using ubertopo::geom::Lattice;
  ubertopo::shape::BodyParts parts;
  const double x[3] = {0, call.number(0), 0}, z[3] = {0, 0, 2};
  for (int i = 0; i < 6; i++) {
    const auto steps = [](double metres) { return Lattice(ubertopo::shape::to_steps(metres)); };
    parts.vertices.append({call.make_id("point", i), {steps(x[i % 3]), steps(i < 3 ? 0 : 1), steps(z[i % 3])}});
  }
  const proc::PersistentId inside = call.make_id("inside");
  const proc::Vector<uint32_t> faces[] = {{0, 1, 2}, {3, 5, 4}, {0, 3, 4, 1}, {1, 4, 5, 2}, {2, 5, 3, 0}};
  parts.classes.append("side");
  parts.materials.append("steel");
  for (int i = 0; i < 5; i++) {
    ubertopo::shape::BodyParts::Face face;
    face.id = call.make_id("face", i);
    face.side[1] = inside;
    face.loops = 1;
    parts.faces.append(face);
    parts.loop_sizes.append(uint32_t(faces[i].size()));
    for (const uint32_t corner : faces[i]) {
      parts.corners.append(corner);
    }
  }
  parts.inside.append({inside, ubertopo::topo::Occupancy::Solid});
  ubertopo::shape::Body body;
  uint32_t bent = 0;
  ubertopo::shape::BodyFault fault;
  if (!build_body(std::move(parts), body, bent, fault)) {
    return call.fail(proc::string("no body: ") + fault.text);
  }
  call.give(0, proc::make_object(std::move(body)));
}

void test_body()
{
  Recipe r("solids");
  RecipeDef &root = r.def("solids");
  root.node(kFin, "plugin.mytools.solid", {{"span", lit(3.0)}});
  root.out(1, "body", "body");
  root.result(1, at(kFin, "body"));
  World w(r, [](cd::Runtime &rt) -> const dcc::ProcOps & {
    const dcc::ProcOps &ops = load_kits(rt);
    UT_CHECK(ok(load(rt, PluginNode("mytools.solid", solid).input("span", "float", 1).output("body", "body"))));
    return ops;
  });
  dcc::Generators gens(w.lib);
  const World::Shown s = w.show("Solid", w.root);
  UT_CHECK(one_run(w, gens).state == State::Ready && w.list(s, "materials") == "steel");
  const MeshPtr m = w.mesh(s.block);
  UT_CHECK(m && m->faces == 5 && m->hi[0] - m->lo[0] == 3 && m->hi[2] - m->lo[2] == 2);
}

void test_example()
{
  Fins w;
  UT_CHECK(w.size(1) == 0.5 && w.size(2) == 2.5 && w.faces().size() == 5);
  UT_CHECK(w.list(w.s, "materials") == "brick" && w.list(w.s, "warnings").empty());
  const cd::Plugin *plugin = w.rt.ext<cd::PluginRegistry>().find("mytools");
  UT_CHECK(plugin && plugin->parts.size() == 1 && plugin->parts[0].name == "ubertopo.nodes");
  UT_CHECK(plugin->parts[0].items == std::vector<std::string>{kFinType});

  /* an error of the function is at the node */
  UT_CHECK(w.set_input("height", number(0)) && one_run(w, w.gens).state == State::Failed);
  UT_CHECK(has(w.error(w.s.block), "fins/20") && has(w.error(w.s.block), "the sizes of a fin have to be from 0.01"));
}

void test_corrected()
{
  Fins w;
  const std::set<std::string> faces = w.faces();
  const std::vector<uint8_t> file = w.save();
  const cd::NodeType *type = node_type(w.rt, kFinType);
  UT_CHECK(ok(load(w.rt, longer_fin())) && w.state(w.s.block) == State::Stale && node_type(w.rt, kFinType) == type);
  UT_CHECK(one_run(w, w.gens).changed && w.size(0) == 10 && w.faces() == faces && w.save() == file);
}

/* ---- Sockets ---- */

void test_changed_sockets()
{
  Fins w;
  /* the span has another name, the width is a place, and the material is an input */
  const PluginNode changed = PluginNode("mytools.fin", longer)
                                 .input("reach", "float", 3)
                                 .input("height", "float", 2.5)
                                 .input("width", "vec3", {0, 0, 1})
                                 .input("material", "string")
                                 .output("shape", "shape");
  UT_CHECK(ok(load(w.rt, changed)) && one_run(w, w.gens).changed && w.size(0) == 6);
  const std::string warnings = w.list(w.s, "warnings");
  UT_CHECK(has(warnings, "fins/20: the value of input span (5) is ignored: the node has no such input"));
  UT_CHECK(has(warnings, "fins/20: the value of input width (0.5) is ignored: the input has the type vec3 now"));
  UT_CHECK(has(warnings, "fins/20: the value of parameter material (\"brick\") is ignored: it is an input now"));

  /* a new value for the input leaves nothing to say about the old one */
  UT_CHECK(w.set_input("width", cd::PropValue::ofVec3(1, 2, 3)));
  update(w, w.gens);
  UT_CHECK(w.list(w.s, "warnings").find("width") == std::string::npos && has(w.list(w.s, "warnings"), "span"));

  /* the document kept everything */
  UT_CHECK(ok(load_entry(w.rt, "mytools", coredcc_plugin_mytools::setup)) && one_run(w, w.gens).changed);
  UT_CHECK(w.size(0) == 5 && w.size(1) == 0.5 && w.list(w.s, "materials") == "brick");
  UT_CHECK(w.list(w.s, "warnings").empty());

  /* an input became a parameter, and one is gone, with an error in the graph: the warnings are there all the same */
  const PluginNode fewer = PluginNode("mytools.fin", longer)
                               .param("span", "float", 3)
                               .input("height", "float")
                               .param("material", "roof_kind", "gable")
                               .output("shape", "shape");
  UT_CHECK(ok(load(w.rt, fewer)) && one_run(w, w.gens).state == State::Failed);
  UT_CHECK(has(w.error(w.s.block), "parameter material"));
  UT_CHECK(has(w.list(w.s, "warnings"), "the value of input span (5) is ignored: it is a parameter now"));
  UT_CHECK(has(w.list(w.s, "warnings"), "the value of input width (0.5) is ignored: the node has no such input"));
}

/* A parameter that names a block, and that a later version doesn't have. */
void test_block()
{
  Fins w;
  const auto version = [] { return PluginNode("mytools.fin", longer).input("span", "float").input("height", "float"); };
  UT_CHECK(ok(load(w.rt, version().param("ground", "height_grid").output("shape", "shape"))));
  const cd::BlockHandle heights =
      w.handle(w.run(dcc::kNewHeightsCommand, {{"rows", cd::PropValue::ofInt(3)}, {"columns", cd::PropValue::ofInt(2)}})
                   ->get("block"));
  UT_CHECK(w.set_param("ground", w.pointer(w.lib.get(heights)->id(), dcc::kHeightsType)));
  update(w, w.gens);
  UT_CHECK(w.list(w.s, "warnings").find("ground") == std::string::npos);
  UT_CHECK(ok(load(w.rt, version().output("shape", "shape"))));
  update(w, w.gens);
  UT_CHECK(has(w.list(w.s, "warnings"), "the block of parameter ground is ignored: the node has no such parameter"));
  UT_CHECK(ok(load(w.rt, version().input("ground", "float").output("shape", "shape"))));
  update(w, w.gens);
  UT_CHECK(has(w.list(w.s, "warnings"), "the block of parameter ground is ignored: it is an input now"));
}

/* An input with a link that a later version doesn't have. */
void test_links()
{
  Fins w;
  UT_CHECK(w.edit(w.root, "Link", [](cd::GraphEdit &e) {
    const cd::Result<cd::NodeId> sum = e.addNode("proc.math.add");
    CDCC_TRY(sum.status());
    CDCC_TRY(e.setLiteral(*sum, "a", number(7)));
    return e.link({*sum, "value"}, {cd::NodeId{kFin}, "span"}).status();
  }));
  UT_CHECK(one_run(w, w.gens).changed && w.size(0) == 7);
  PluginNode renamed = PluginNode("mytools.fin", longer)
                           .input("reach", "float", 3)
                           .input("height", "float", 2.5)
                           .output("shape", "shape");
  UT_CHECK(ok(load(w.rt, renamed)) && one_run(w, w.gens).changed && w.size(0) == 6);
  UT_CHECK(has(w.list(w.s, "warnings"), "fins/20: the link to input span is ignored: "));
  /* undo and redo of the link while there is no such input */
  UT_CHECK(w.undo());
  update(w, w.gens);
  UT_CHECK(w.list(w.s, "warnings").find("the link") == std::string::npos && w.redo());
  update(w, w.gens);
  UT_CHECK(has(w.list(w.s, "warnings"), "the link to input span"));
  UT_CHECK(ok(load_entry(w.rt, "mytools", coredcc_plugin_mytools::setup)) && one_run(w, w.gens).changed);
  UT_CHECK(w.size(0) == 7 && w.undo() && one_run(w, w.gens).changed && w.size(0) == 5);
}

/* Steps of a value and a parameter that the plugin's change and removal are between. */
void test_undo()
{
  Fins w;
  UT_CHECK(w.set_input("span", number(6)) && w.set_param("material", cd::PropValue::ofString("steel")));
  UT_CHECK(one_run(w, w.gens).changed && w.size(0) == 6 && w.list(w.s, "materials") == "steel");
  UT_CHECK(ok(load(w.rt, PluginNode("mytools.fin", longer).input("a", "float").output("shape", "shape"))));
  UT_CHECK(w.undo() && ok(unload(w.rt)) && w.undo());
  UT_CHECK(ok(load_entry(w.rt, "mytools", coredcc_plugin_mytools::setup)) && one_run(w, w.gens).changed);
  UT_CHECK(w.size(0) == 5 && w.list(w.s, "materials") == "brick");
  UT_CHECK(w.redo() && w.redo() && one_run(w, w.gens).changed && w.size(0) == 6);
  UT_CHECK(w.list(w.s, "materials") == "steel");
}

/* ---- Without the plugin ---- */

void test_removed()
{
  Fins w;
  const std::set<std::string> faces = w.faces();
  const std::vector<uint8_t> file = w.save();
  UT_CHECK(ok(unload(w.rt)) && !node_type(w.rt, kFinType) && w.state(w.s.block) == State::Stale);
  UT_CHECK(one_run(w, w.gens).state == State::Failed && !w.mesh(w.s.block));
  UT_CHECK(w.error(w.s.block) == "fins/20: the node type proc.plugin.mytools.fin isn't registered. It comes from a C++ "
                                 "plugin: load the plugin that has this node");
  UT_CHECK(w.save() == file);

  /* a program that never had it */
  World other(false);
  dcc::Generators gens(other.lib);
  UT_CHECK(other.load(file) && one_run(other, gens).state == State::Failed && other.save() == file);
  UT_CHECK(ok(load_entry(other.rt, "mytools", coredcc_plugin_mytools::setup)));
  UT_CHECK(one_run(other, gens).state == State::Ready && other.save() == file);

  UT_CHECK(ok(load_entry(w.rt, "mytools", coredcc_plugin_mytools::setup)) && one_run(w, w.gens).changed);
  UT_CHECK(w.size(0) == 5 && w.faces() == faces && w.save() == file);
}

/* ---- Errors ---- */

void nothing(OpCall &) {}
PluginNode small(const char *name = "mytools.small")
{
  return PluginNode(name, nothing).output("y", "float");
}

struct Host {
  cd::Runtime rt;
  const dcc::ProcOps &ops = load_kits(rt);

  /* The plugin isn't loaded, with that message, and nothing changes. */
  bool refuses(const Setup &setup, cd::StatusCode code, const char *part)
  {
    const uint64_t revision = ops.revision;
    const int types = rt.ext<cd::NodeTypeRegistry>().size(), plugins = rt.ext<cd::PluginRegistry>().size();
    const cd::Status s = load(rt, setup);
    return says(s, code, part) && has(s.toString().c_str(), "plugin 'mytools': ") && ops.revision == revision &&
           rt.ext<cd::NodeTypeRegistry>().size() == types && rt.ext<cd::PluginRegistry>().size() == plugins;
  }
  bool refuses(const PluginNode &node, const char *part, cd::StatusCode code = cd::StatusCode::InvalidArgument)
  {
    return refuses([&](cd::PluginSetup &p) { return dcc::plugin_node(p, node); }, code, part);
  }
  ~Host()
  {
    UT_CHECK(ok(rt.validateAll()) && !rt.hasStickyError());
  }
};

void test_wrong_names()
{
  Host h;
  UT_CHECK(h.refuses(small("other.small"), "node 'other.small': its name has to start with 'mytools.'"));
  UT_CHECK(h.refuses(small("mytools"), "node 'mytools': its name has to start with 'mytools.'"));
  UT_CHECK(h.refuses(small("mytools.a b"), "node 'mytools.a b': its name can only have letters"));
  UT_CHECK(h.refuses(small("mytools."), "node 'mytools.': its name can only have letters"));
  UT_CHECK(h.refuses(PluginNode("mytools.a", nullptr).output("y", "float"), "node 'mytools.a': it has no function"));
  UT_CHECK(h.refuses(PluginNode("mytools.a", nothing).input("x", "float"), "node 'mytools.a': it has no output"));
  UT_CHECK(h.refuses(small().input("a-b", "float"), "node 'mytools.small', input 'a-b': a name can only have letters"));
  UT_CHECK(h.refuses(small().output("length", "float"), "output 'length': coredcc uses this name itself"));
  UT_CHECK(
      h.refuses(small().input("a", "int").optional_input("a", "float"), "the node has an input of that name already"));
  UT_CHECK(
      h.refuses(small().input("a", "int").param("a", "float"),
                "node 'mytools.small', param 'a': the node has an input of that name already, and inputs and params "
                "share their names"));
  UT_CHECK(
      h.refuses(small().structural_param("a", "int").input("a", "float"), "the node has a param of that name already"));
  UT_CHECK(h.refuses(small().output("y", "int"), "output 'y': the node has an output of that name already"));
  UT_CHECK(h.refuses(small().copies_rows_of("table"), "copies_rows_of names 'table', which isn't an input of it"));
  UT_CHECK(h.refuses(small().input("table", "column").copies_rows_of("table"), "input 'table': copies_rows_of needs"));
  const Setup twice = [](cd::PluginSetup &p) {
    CDCC_TRY(dcc::plugin_node(p, small()));
    return dcc::plugin_node(p, small());
  };
  UT_CHECK(h.refuses(twice, cd::StatusCode::AlreadyExists, "node 'mytools.small': the plugin has it twice"));
  /* an error that the setup function doesn't hand on */
  const Setup ignores = [](cd::PluginSetup &p) {
    dcc::plugin_node(p, small("other.a")).ignore();
    return dcc::plugin_node(p, small());
  };
  UT_CHECK(h.refuses(ignores, cd::StatusCode::InvalidArgument, "node 'other.a'"));
  /* an input and an output may share a name */
  UT_CHECK(ok(load(h.rt, small().input("y", "float"))));
}

void test_wrong_types()
{
  Host h;
  const auto unknown = cd::StatusCode::NotFound;
  UT_CHECK(h.refuses(small().input("a", "profil"),
                     "node 'mytools.small', input 'a': there is no type 'profil'; did you mean: profile", unknown));
  UT_CHECK(
      h.refuses(small().input("a", "xyzxyzxyzxyz"), "; these can be used here: bool, int, float, string", unknown));
  UT_CHECK(h.refuses(small().output("a", "height_grid"),
                     "output 'a': links can't carry the type 'height_grid': only a param can have it"));
  UT_CHECK(h.refuses(small().input("a", "pair"), "the type 'pair' is only for the nodes of a feedback"));
  UT_CHECK(h.refuses(small().param("a", "profile"),
                     "param 'a': a param can't have the type 'profile', whose values come from links: use input"));
  UT_CHECK(h.refuses(small().structural_param("a", "corner"),
                     "structural_param 'a': a structural param can't have the type 'corner': use param"));
  UT_CHECK(ok(load(h.rt, small().param("a", "corner").param("b", "height_grid").optional_input("c", "coll"))));
}

void test_defaults()
{
  Host h;
  const auto unknown = cd::StatusCode::NotFound;
  UT_CHECK(h.refuses(small().input("a", "float", "2"),
                     "input 'a': the default \"2\" doesn't fit the type 'float', which "
                     "takes a number"));
  UT_CHECK(h.refuses(small().input("a", "int", 2.5),
                     "the default 2.5 doesn't fit the type 'int', which takes a whole number"));
  UT_CHECK(
      h.refuses(small().input("a", "bool", 1), "the default 1 doesn't fit the type 'bool', which takes true or false"));
  UT_CHECK(h.refuses(small().param("a", "float", true), "param 'a': the default true doesn't fit"));
  UT_CHECK(h.refuses(small().param("a", "vec3", {1, 2}),
                     "the default {1, 2} doesn't fit the type 'vec3', which takes three"));
  UT_CHECK(
      h.refuses(small().param("a", "string", 3), "the default 3 doesn't fit the type 'string', which takes a text"));
  UT_CHECK(h.refuses(small().param("a", "float", std::numeric_limits<double>::infinity()), "the default infinity"));
  UT_CHECK(h.refuses(small().param("a", "roof_kind", 1),
                     "the default 1 doesn't fit the type 'roof_kind', which takes the "
                     "name of one of its items"));
  UT_CHECK(h.refuses(small().param("a", "roof_kind", "gabel"),
                     "param 'a': the default \"gabel\" isn't an item of the enum 'roof_kind'; did you mean: gable",
                     unknown));
  UT_CHECK(h.refuses(small().param("a", "roof_kind", "xyzxyzxyzxyz"), "; it has: ", unknown));
  UT_CHECK(h.refuses(small().input("a", "profile", 1),
                     "input 'a': it has a default, and the type 'profile' can't have one"));
  UT_CHECK(h.refuses(small().param("a", "corner", 1), "it is empty until entries are added"));
  UT_CHECK(h.refuses(small().param("a", "height_grid", 1), "it names a block"));

  UT_CHECK(ok(load(h.rt, small()
                             .input("b", "bool", true)
                             .input("i", "int", 7)
                             .input("f", "float", 3)
                             .input("s", "string", "text")
                             .input("v", "vec3", {0, 0.5, 1})
                             .input("e", "roof_kind", "gable")
                             .input("none", "float", 0)
                             .param("pf", "float", 2.5f)
                             .structural_param("pe", "roof_kind", "gable")
                             .param("v4", "vec4", {1, 2, 3, 4})
                             .exact())));
  const proc::OpDef *op = h.ops.table.op(h.ops.table.find_op("plugin.mytools.small"));
  UT_CHECK(op && op->inputs.size() == 7 && op->params.size() == 3 && op->version == 1);
  UT_CHECK(op->tier == proc::OpTier::Exact && op->params[1].structural && !op->params[0].structural);
  const auto &in = op->inputs;
  const proc::TypeDef &roofs = *h.ops.table.type(in[5].type);
  UT_CHECK(in[0].default_value.b && in[1].default_value.i == 7 && in[2].default_value.f[0] == 3);
  UT_CHECK(proc::view(in[3].default_value.s) == "text" && in[4].default_value.f[1] == 0.5 &&
           in[4].default_value.f[2] == 1);
  UT_CHECK(proc::view(roofs.items[int(in[5].default_value.i)]) == "gable" && in[6].default_value.f[0] == 0);
  UT_CHECK(op->params[0].default_value.f[0] == 2.5 && op->params[1].default_value.i == in[5].default_value.i);
  UT_CHECK(op->params[2].default_value.f[3] == 4);
}

/* ---- The registry ---- */

void test_names_of_others()
{
  Host h;
  UT_CHECK(ok(load(h.rt, small("my.tools.fin"), "my")));
  UT_CHECK(
      says(load(h.rt, small("my.tools.fin"), "my.tools"), cd::StatusCode::AlreadyExists, "the plugin 'my' has an op"));
  UT_CHECK(ok(unload(h.rt, "my")) && ok(load(h.rt, small("my.tools.fin"), "my.tools")));
  /* the migrations know the ops of today */
  const dcc::detail::Migrations &all = h.rt.ext<dcc::detail::Migrations>();
  UT_CHECK(all.op("plugin.my.tools.fin").def == h.ops.table.op(h.ops.table.find_op("plugin.my.tools.fin")));
  UT_CHECK(all.op("extrude").def && ok(unload(h.rt, "my.tools")) && !all.op("plugin.my.tools.fin").def);

  /* no kit of the product may have such a name */
  proc::OpTable table;
  proc::OpDef op = test::make_op("plugin.mytools.fin", 1, {}, {{"y", proc::kFloat}});
  op.fn = nothing;
  proc::string refused;
  UT_CHECK(table.add_op(std::move(op), refused) >= 0);
  cd::Runtime rt;
  UT_CHECK(ok(cd::registerGraphBlocks(rt)));
  UT_CHECK(says(dcc::register_proc_graphs(rt, table), cd::StatusCode::InvalidArgument, "are for the ops of plugins"));
}

void test_with_commands()
{
  Host h;
  const auto command = [](cd::PluginSetup &p) {
    return p.command<coredcc_plugin_test::Nothing>(cd::CommandDef("mytools.clean"));
  };
  const cd::CommandRegistry &commands = h.rt.ext<cd::CommandRegistry>();
  const Setup wrong = [&](cd::PluginSetup &p) {
    CDCC_TRY(command(p));
    return dcc::plugin_node(p, small().input("a", "nonsense_type"));
  };
  UT_CHECK(h.refuses(wrong, cd::StatusCode::NotFound, "there is no type") && !commands.find("mytools.clean"));
  const Setup both = [&](cd::PluginSetup &p) {
    CDCC_TRY(dcc::plugin_node(p, small()));
    CDCC_TRY(command(p));
    return dcc::plugin_node(p, small("mytools.more"));
  };
  UT_CHECK(ok(load(h.rt, both)) && commands.find("mytools.clean") && node_type(h.rt, "proc.plugin.mytools.more"));
  UT_CHECK(h.refuses(wrong, cd::StatusCode::NotFound, "there is no type") && commands.find("mytools.clean"));
  /* only the command is left */
  UT_CHECK(ok(load(h.rt, command)) && commands.find("mytools.clean") && !node_type(h.rt, "proc.plugin.mytools.more"));
  UT_CHECK(ok(load(h.rt, small())) && !commands.find("mytools.clean") && ok(unload(h.rt)));
  UT_CHECK(!node_type(h.rt, "proc.plugin.mytools.small"));
}

std::function<void()> g_in_run;
void calls_out(OpCall &call)
{
  if (g_in_run) {
    g_in_run();
  }
  longer(call);
}

void test_busy()
{
  Fins w;
  PluginNode node =
      PluginNode("mytools.fin", calls_out).input("span", "float").input("height", "float", 2).output("shape", "shape");
  UT_CHECK(ok(load(w.rt, node)));
  int calls = 0;
  g_in_run = [&] {
    calls++;
    UT_CHECK(says(load(w.rt, longer_fin()), cd::StatusCode::Busy, "a procedural graph is running"));
    UT_CHECK(unload(w.rt).code() == cd::StatusCode::Busy);
  };
  UT_CHECK(one_run(w, w.gens).state == State::Ready && calls == 1 && w.size(0) == 10);
  g_in_run = nullptr;
  UT_CHECK(ok(load(w.rt, longer_fin())) && one_run(w, w.gens).state == State::Ready);
}

void test_without_the_kit()
{
  cd::Runtime rt;
  const cd::Status s = load(rt, small());
  UT_CHECK(says(s, cd::StatusCode::FailedPrecondition, "need the kit ubertopo.procedural"));
  UT_CHECK(rt.ext<cd::PluginRegistry>().size() == 0);
  /* other mistakes don't hide it, and a plugin without nodes doesn't need it */
  UT_CHECK(
      says(load(rt, small().input("a", "nonsense_type")), cd::StatusCode::FailedPrecondition, "ubertopo.procedural"));
  UT_CHECK(ok(load(rt, [](cd::PluginSetup &p) {
    return p.command<coredcc_plugin_test::Nothing>(cd::CommandDef("mytools.clean"));
  })));
}

/* Every type that a socket can have, also those that no op of the product has a socket of, whose socket types are
 * registered with the plugin's node. What was fine when it was checked has to work then. */
void test_all_types()
{
  std::vector<std::string> names;
  {
    Host h;
    for (int i = 0; i < h.ops.table.type_count(); i++) {
      const std::string name(proc::view(h.ops.table.type(i)->name));
      if (name != "pair" && name != "height_grid") {
        names.push_back(name);
      }
    }
    PluginNode all("mytools.all", nothing);
    for (const std::string &type : names) {
      all.input("in_" + type, type).optional_input("maybe_" + type, type).output("out_" + type, type);
    }
    UT_CHECK(names.size() > 40 && ok(load(h.rt, all)) && ok(unload(h.rt)) && ok(load(h.rt, all)));
  }
  Host h; /* one at a time, inputs first */
  for (const std::string &type : names) {
    UT_CHECK(ok(load(h.rt, small().input("a", type))));
  }
}

} // namespace

int main()
{
  test_example();
  test_body();
  test_corrected();
  test_changed_sockets();
  test_block();
  test_links();
  test_undo();
  test_removed();
  test_wrong_names();
  test_wrong_types();
  test_defaults();
  test_names_of_others();
  test_with_commands();
  test_busy();
  test_without_the_kit();
  test_all_types();
  return ut_test_end();
}
