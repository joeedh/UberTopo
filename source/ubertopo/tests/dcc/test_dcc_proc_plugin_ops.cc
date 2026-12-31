/* dcc/proc/plugin_ops.h: ops of plugins come, change and go while documents are open, and what the blocks that show their
 * graphs do then (docs/design/procedural-plugin-ops.md). The plugins here are kits of the test, without a file. */

#include "proc_generated_rig.h"

#include "ubertopo/dcc/proc/generated_faces.h"
#include "ubertopo/dcc/proc/plugin_ops.h"
#include "ubertopo/shape/profile/profile.h"

#include "coredcc/api/change_bus.h"

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace {

using proc::OpCall;
using proc::OpDef;
using ubertopo::shape::Corner;
using Ops = std::vector<OpDef>;
constexpr const char *kPlugin = "test.plugin", *kOther = "test.other";
/* The node of the graph that has the op. */
constexpr int64_t kOutline = 20;

/* ---- Ops of a plugin ---- */

/* An outline with four corners, whose keys are always the same. */
void give_rectangle(OpCall &call, double width, double depth)
{
  const double at[4][2] = {{0, 0}, {width, 0}, {width, depth}, {0, depth}};
  const char *const keys[4] = {"a", "b", "c", "d"};
  proc::Vector<Corner> corners;
  for (int i = 0; i < 4; i++) {
    corners.append(Corner{keys[i], call.make_id(keys[i]), at[i][0], at[i][1], 0});
  }
  proc::string why;
  call.give(0, ubertopo::shape::make_profile(std::move(corners), why));
}
void plain(OpCall &call)
{
  give_rectangle(call, call.number(0), 4);
}
/* Another function with the same result. It has to be other code, as a linker may keep one of two equal functions. */
void plain_again(OpCall &call)
{
  give_rectangle(call, call.number(0), call.number(0) > 0 ? 4 : 3);
}
/* The corrected one. */
void wider(OpCall &call)
{
  give_rectangle(call, call.number(0) * 2, 4);
}
/* The second input is the depth. */
void deep(OpCall &call)
{
  give_rectangle(call, call.number(0), call.number(1));
}
void nothing(OpCall &) {}

/* Something that an op does while a graph runs. */
std::function<void()> g_in_run;
void calls_out(OpCall &call)
{
  if (g_in_run) {
    g_in_run();
  }
  plain(call);
}

OpDef outline(const proc::OpTable &table, proc::OpFn fn, uint64_t build = 0)
{
  OpDef op = test::make_op("plug.outline", 1, {test::input("width", proc::kFloat)},
                           {{"profile", table.find_type(ubertopo::shape::kProfileType)}});
  op.fn = fn;
  op.build = build;
  return op;
}
OpDef small_op(const char *name)
{
  OpDef op = test::make_op(name, 1, {test::input("x", proc::kFloat)}, {{"y", proc::kFloat}});
  op.fn = nothing;
  return op;
}

/* The plugin's kit, which is loaded without anything in it when it is first needed. */
const cd::Kit *kit_of(cd::Runtime &rt, const char *id)
{
  if (!rt.kits().find(id)) {
    cd::KitDef def(id);
    def.registerFn([](cd::Runtime &) { return cd::Status(); });
    UT_CHECK(ok(rt.kits().add(std::move(def)).status()));
  }
  return rt.kits().find(id);
}
cd::Status set(cd::Runtime &rt, const Ops &ops, const char *plugin = kPlugin)
{
  const cd::KitScope scope(rt, kit_of(rt, plugin));
  return dcc::detail::set_plugin_ops(rt, plugin, ops);
}
cd::Status check(cd::Runtime &rt, const Ops &ops, const char *plugin = kPlugin)
{
  const cd::KitScope scope(rt, kit_of(rt, plugin));
  return dcc::detail::check_plugin_ops(rt, plugin, ops);
}
bool has(cd::Runtime &rt, const Ops &ops, const char *plugin = kPlugin)
{
  const cd::KitScope scope(rt, kit_of(rt, plugin));
  return dcc::detail::has_plugin_ops(rt, plugin, ops);
}
const cd::NodeType *node_type(cd::Runtime &rt, const char *name)
{
  return rt.ext<cd::NodeTypeRegistry>().find(name);
}

/* ---- A document ---- */

const dcc::ProcOps &load_with_plugin(cd::Runtime &rt)
{
  const dcc::ProcOps &ops = load_kits(rt);
  UT_CHECK(ops.revision == 0 && ok(set(rt, {outline(ops.table, plain)})) && ops.revision == 1);
  return ops;
}

/* Walls around an outline that the plugin's op makes. */
Recipe walls_recipe()
{
  Recipe r("walls");
  RecipeDef &root = r.def("walls");
  root.node(kOutline, "plug.outline", {{"width", lit(5.0)}});
  Steps s{root};
  const Arg storeys = add_storeys(s, lit(2), lit(3.0), lit(3.0));
  const Arg shape = s.add("extrude", "shape", {{"profile", at(kOutline, "profile")}, {"storeys", storeys}});
  root.out(1, "body", "body");
  root.result(1, s.add("body.finish", "body", {{"shape", shape}}));
  return r;
}

struct Walls : World {
  dcc::Generators gens;
  Shown s;

  Walls() : World(walls_recipe(), load_with_plugin), gens(lib)
  {
    s = show("Walls", root);
    UT_CHECK(one_run(*this, gens).changed && state(s.block) == State::Ready && width() == 5);
  }
  cd::Status set(const Ops &ops_of_plugin)
  {
    return ::set(rt, ops_of_plugin);
  }
  double width() const
  {
    const MeshPtr m = mesh(s.block);
    return m ? m->hi[0] - m->lo[0] : 0;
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
};

/* ---- Blocks ---- */

/* A corrected function: a new shape from the same graph. */
void test_corrected()
{
  Walls w;
  const std::set<std::string> faces = w.faces();
  const double version = w.version(w.s.block);
  const cd::NodeType *type = node_type(w.rt, "proc.plug.outline");
  const std::vector<uint8_t> file = w.save();
  const dcc::ProcOps *kit = dcc::kit_ops(w.rt);
  UT_CHECK(faces.size() > 8); /* four walls for each storey, and what lies flat */

  UT_CHECK(ok(w.set({outline(w.table, wider)})) && dcc::kit_ops(w.rt) == kit && kit->revision == 2);
  UT_CHECK(w.state(w.s.block) == State::Stale && w.width() == 5);
  UT_CHECK(node_type(w.rt, "proc.plug.outline") == type); /* its sockets are the same */
  const dcc::GeneratedRun run = one_run(w, w.gens);
  UT_CHECK(run.changed && run.op_runs == 3 && run.cache_hits > 0); /* the outline, extrude and body.finish */
  UT_CHECK(w.state(w.s.block) == State::Ready && w.width() == 10 && w.version(w.s.block) > version);
  UT_CHECK(w.faces() == faces && w.save() == file);
  UT_CHECK(update(w, w.gens).size() == 0);

  /* back to the first function, whose results are still there */
  UT_CHECK(ok(w.set({outline(w.table, plain)})) && kit->revision == 3);
  const dcc::GeneratedRun back = one_run(w, w.gens);
  UT_CHECK(back.changed && back.op_runs == 0 && w.width() == 5 && w.faces() == faces);
}

/* The same address can have other code, if a file is unloaded and another one loaded there. */
void test_build()
{
  Walls w;
  UT_CHECK(ok(w.set({outline(w.table, plain, 77)})) && w.ops.revision == 2 && one_run(w, w.gens).op_runs == 1);
  UT_CHECK(ok(w.set({outline(w.table, plain, 77)})) && w.ops.revision == 2 && w.state(w.s.block) == State::Ready);
  UT_CHECK(ok(w.set({outline(w.table, plain, 78)})) && w.ops.revision == 3 && one_run(w, w.gens).op_runs == 1);
}

/* Another function that makes the same: the block keeps its version. */
void test_same_content()
{
  Walls w;
  const double version = w.version(w.s.block);
  const MeshPtr mesh = w.mesh(w.s.block);
  UT_CHECK(ok(w.set({outline(w.table, plain_again)})) && w.state(w.s.block) == State::Stale);
  const dcc::GeneratedRun run = one_run(w, w.gens);
  UT_CHECK(!run.changed && run.op_runs == 1 && run.cache_hits > 0 && run.state == State::Ready);
  UT_CHECK(w.version(w.s.block) == version && w.mesh(w.s.block) == mesh && w.state(w.s.block) == State::Ready);
}

/* The same ops once more, and what doesn't concern the graph. */
void test_nothing_changed()
{
  Walls w;
  const Ops ops = {outline(w.table, plain)};
  const double version = w.version(w.s.block);
  UT_CHECK(has(w.rt, ops) && !has(w.rt, {}) && !has(w.rt, {outline(w.table, wider)}));
  UT_CHECK(ok(w.set(ops)) && w.ops.revision == 1 && w.state(w.s.block) == State::Ready);
  UT_CHECK(update(w, w.gens).size() == 0);

  /* another op of the plugin, which no graph has */
  UT_CHECK(ok(w.set({outline(w.table, plain), small_op("plug.small")})) && w.ops.revision == 2);
  UT_CHECK(w.state(w.s.block) == State::Stale);
  const dcc::GeneratedRun run = one_run(w, w.gens);
  UT_CHECK(!run.changed && run.op_runs == 0 && w.version(w.s.block) == version && w.state(w.s.block) == State::Ready);
}

void test_changed_inputs()
{
  Walls w;
  const std::set<std::string> faces = w.faces();
  proc::Value six;
  six.type = proc::kFloat;
  six.f[0] = 6;
  OpDef op = outline(w.table, deep);
  op.inputs.append(proc::InputDef{"depth", proc::kFloat, false, six});
  const cd::NodeType *type = node_type(w.rt, "proc.plug.outline");
  UT_CHECK(ok(w.set({op})) && node_type(w.rt, "proc.plug.outline") != type);
  UT_CHECK(w.state(w.s.block) == State::Stale && one_run(w, w.gens).changed);
  const MeshPtr m = w.mesh(w.s.block);
  UT_CHECK(m && w.width() == 5 && m->hi[1] - m->lo[1] == 6 && w.faces() == faces);
  UT_CHECK(w.edit(w.root, "Depth",
                  [](cd::GraphEdit &e) { return e.setLiteral(cd::NodeId{kOutline}, "depth", number(7)); }));
  UT_CHECK(one_run(w, w.gens).changed && w.mesh(w.s.block)->hi[1] - w.mesh(w.s.block)->lo[1] == 7);

  /* only another default is another node type too */
  op.inputs[1].default_value.f[0] = 8;
  type = node_type(w.rt, "proc.plug.outline");
  UT_CHECK(ok(w.set({op})) && node_type(w.rt, "proc.plug.outline") != type);
  UT_CHECK(one_run(w, w.gens).state == State::Ready && w.mesh(w.s.block)->hi[1] - w.mesh(w.s.block)->lo[1] == 7);
  UT_CHECK(w.undo() && one_run(w, w.gens).changed);
  UT_CHECK(w.mesh(w.s.block)->hi[1] - w.mesh(w.s.block)->lo[1] == 8);
}

void test_removed()
{
  Walls w;
  const std::set<std::string> faces = w.faces();
  const std::vector<uint8_t> file = w.save();
  UT_CHECK(ok(w.set({})) && w.ops.revision == 2 && !node_type(w.rt, "proc.plug.outline"));
  UT_CHECK(w.table.find_op("plug.outline") < 0 && w.state(w.s.block) == State::Stale);
  UT_CHECK(one_run(w, w.gens).state == State::Failed && !w.mesh(w.s.block));
  const std::string error = w.error(w.s.block);
  UT_CHECK(error.find("proc.plug.outline isn't registered") != std::string::npos);
  UT_CHECK(ok(w.set({})) && w.ops.revision == 2); /* nothing is there to remove */

  UT_CHECK(ok(w.set({outline(w.table, plain)})) && one_run(w, w.gens).state == State::Ready);
  UT_CHECK(w.width() == 5 && w.faces() == faces && w.save() == file);
}

/* Two documents of one Runtime, each with its own Generators. */
void test_two_documents()
{
  Walls w;
  cd::Library lib(&w.rt);
  cd::Context ctx(&w.rt, &lib, cd::PointerRef());
  const std::vector<uint8_t> file = w.save();
  UT_CHECK(ok(cd::loadLibrary(ctx, std::span<const uint8_t>(file)).status()));
  dcc::Generators gens(lib);
  const auto changes = [&] {
    cd::Result<Runs> r = gens.update(ctx);
    return ok(r.status()) && r->size() == 1 && (*r)[0].changed;
  };
  UT_CHECK(changes() && ok(w.set({outline(w.table, wider)})) && changes());
  UT_CHECK(w.state(w.s.block) == State::Stale && one_run(w, w.gens).changed && w.width() == 10);
}

/* ---- Busy ---- */

bool busy(const cd::Status &s, const char *part = "")
{
  return s.code() == cd::StatusCode::Busy && std::string(s.toString().c_str()).find(part) != std::string::npos;
}

void test_busy()
{
  Walls w;
  const Ops other = {outline(w.table, wider)}, calling = {outline(w.table, calls_out)};
  int calls = 0;
  const auto refused = [&] {
    calls++;
    UT_CHECK(busy(check(w.rt, other), "a procedural graph is running") && busy(set(w.rt, other)) && busy(set(w.rt, {})));
  };
  /* by an op */
  UT_CHECK(ok(w.set(calling)));
  g_in_run = refused;
  UT_CHECK(one_run(w, w.gens).state == State::Ready && calls == 1);
  g_in_run = nullptr;
  UT_CHECK(w.edit(w.root, "Width", [](cd::GraphEdit &e) { return e.setLiteral(cd::NodeId{kOutline}, "width", number(6)); }));
  /* by whoever hears of a new shape */
  {
    calls = 0;
    const cd::ScopedConnection hears =
        w.rt.ext<cd::ChangeBus>().addListener([&](const cd::OwnerKey *) { refused(); });
    UT_CHECK(one_run(w, w.gens).changed && calls > 0);
  }
  UT_CHECK(w.ops.revision == 2 && w.width() == 6);
  /* by a host that runs graphs itself, also twice at once */
  {
    const dcc::ProcOpsInUse first(w.rt);
    {
      const dcc::ProcOpsInUse second(w.rt);
    }
    refused();
    UT_CHECK(ok(set(w.rt, calling)) && has(w.rt, calling)); /* nothing would change */
  }
  {
    const cd::EvaluationScope evaluating(w.rt);
    UT_CHECK(busy(check(w.rt, other)) && busy(set(w.rt, other)));
  }
  UT_CHECK(ok(check(w.rt, other)) && w.ops.revision == 2 && ok(set(w.rt, other)) && one_run(w, w.gens).changed);
  cd::Runtime without;
  const dcc::ProcOpsInUse no_kit(without);
}

/* ---- The table and coredcc ---- */

struct Host {
  cd::Runtime rt;
  const dcc::ProcOps &ops = load_kits(rt);
  int product = ops.table.op_count();
  int types = ops.table.type_count();

  /* check and set say the same, and change nothing. */
  bool refuses(const Ops &wanted, cd::StatusCode code, const char *part, const char *plugin = kPlugin)
  {
    const uint64_t revision = ops.revision;
    const int count = ops.table.op_count(), registered = rt.ext<cd::NodeTypeRegistry>().size();
    const cd::Status a = check(rt, wanted, plugin), b = set(rt, wanted, plugin);
    const std::string text = a.toString().c_str();
    const bool good = a.code() == code && text == b.toString().c_str() && text.find(part) != std::string::npos &&
                      ops.revision == revision && ops.table.op_count() == count &&
                      rt.ext<cd::NodeTypeRegistry>().size() == registered;
    if (!good) {
      fprintf(stderr, "check: %s\nset: %s\nwanted: %s\n", text.c_str(), b.toString().c_str(), part);
    }
    return good;
  }
  ~Host()
  {
    UT_CHECK(ok(rt.validateAll()) && !rt.hasStickyError());
  }
};

void test_two_plugins()
{
  Host h;
  const proc::string last = h.ops.table.op(h.product - 1)->name;
  UT_CHECK(ok(set(h.rt, {small_op("plug.a"), small_op("plug.b")})) && ok(set(h.rt, {small_op("more.a")}, kOther)));
  UT_CHECK(h.ops.table.op_count() == h.product + 3 && h.ops.table.type_count() == h.types);
  UT_CHECK(h.ops.table.op(h.product - 1)->name == last && h.ops.table.find_op("more.a") == h.product + 2);
  UT_CHECK(h.refuses({small_op("plug.b")}, cd::StatusCode::AlreadyExists, "the plugin 'test.plugin' has an op", kOther));

  /* the first plugin has another op instead of one */
  UT_CHECK(ok(set(h.rt, {small_op("plug.b"), small_op("plug.c")})));
  UT_CHECK(h.ops.table.find_op("plug.b") == h.product && h.ops.table.find_op("plug.c") == h.product + 1);
  UT_CHECK(h.ops.table.find_op("more.a") == h.product + 2 && !node_type(h.rt, "proc.plug.a"));
  /* and the name that it gave up is free */
  UT_CHECK(ok(set(h.rt, {small_op("more.a"), small_op("plug.a")}, kOther)));

  UT_CHECK(ok(set(h.rt, {})) && h.ops.table.op_count() == h.product + 2 && h.ops.table.find_op("more.a") == h.product);
  UT_CHECK(node_type(h.rt, "proc.more.a") && !node_type(h.rt, "proc.plug.b") && h.ops.revision == 5);
  UT_CHECK(ok(set(h.rt, {}, kOther)) && h.ops.table.op_count() == h.product && h.ops.revision == 6);
  for (int i = 0; i < h.product; i++) {
    UT_CHECK(h.ops.table.op(i)->build == 0);
  }
}

void test_refused()
{
  Host h;
  UT_CHECK(ok(set(h.rt, {small_op("plug.a")})));
  OpDef bad = small_op("plug.b");
  bad.fn = nullptr;
  UT_CHECK(h.refuses({small_op("plug.a"), bad}, cd::StatusCode::InvalidArgument,
                     "op plug.b of the plugin 'test.plugin' has no function"));
  UT_CHECK(h.refuses({small_op("extrude")}, cd::StatusCode::AlreadyExists, "UberTopo has an op"));
  UT_CHECK(h.refuses({small_op("plug.b"), small_op("plug.b")}, cd::StatusCode::InvalidArgument, "plug.b"));
  bad = small_op("plug.b");
  bad.inputs[0].type = h.types;
  UT_CHECK(h.refuses({bad}, cd::StatusCode::InvalidArgument, "plug.b"));
  for (int i = 0; i < h.types; i++) {
    if (h.ops.table.type(i)->kind == proc::TypeKind::Snapshot) {
      bad.inputs[0].type = i;
      UT_CHECK(ok(check(h.rt, {})));
      UT_CHECK(!check(h.rt, {bad}).ok() && h.refuses({bad}, check(h.rt, {bad}).code(), "plug.b"));
      break;
    }
  }

  /* another kit has the node type */
  cd::KitDef def("test.node");
  def.registerFn([](cd::Runtime &rt) {
    cd::NodeTypeDef type("proc.plug.taken");
    type.kind(dcc::kProcKind).output("y", "float");
    return rt.ext<cd::NodeTypeRegistry>().add(std::move(type)).status();
  });
  UT_CHECK(ok(h.rt.kits().add(std::move(def)).status()));
  UT_CHECK(h.refuses({small_op("plug.taken")}, cd::StatusCode::AlreadyExists, "the kit 'test.node' has the node type"));

  /* a plugin is checked for the first time before it has a kit */
  {
    const cd::KitScope scope(h.rt, nullptr, true);
    const Ops ops = {small_op("new.a")};
    UT_CHECK(ok(dcc::detail::check_plugin_ops(h.rt, "test.new", ops)) && !node_type(h.rt, "proc.new.a"));
    UT_CHECK(!dcc::detail::has_plugin_ops(h.rt, "test.new", ops));
    UT_CHECK(dcc::detail::set_plugin_ops(h.rt, "test.new", ops).code() == cd::StatusCode::FailedPrecondition);
    const Ops taken = {small_op("plug.a")};
    UT_CHECK(dcc::detail::check_plugin_ops(h.rt, "test.new", taken).code() == cd::StatusCode::AlreadyExists);
  }
  UT_CHECK(h.ops.revision == 1 && has(h.rt, {small_op("plug.a")}));

  /* the kit of the graphs isn't there */
  cd::Runtime bare;
  UT_CHECK(ok(set(bare, {})) && has(bare, {}) && !has(bare, {small_op("plug.a")}));
  const cd::Status needs = check(bare, {small_op("plug.a")});
  UT_CHECK(needs.code() == cd::StatusCode::FailedPrecondition && set(bare, {small_op("plug.a")}).code() == needs.code());
  UT_CHECK(std::string(needs.toString().c_str()).find("ubertopo.procedural") != std::string::npos);
}

/* Someone removed the node type. The next change passes over it or makes it again. */
void test_type_gone()
{
  Host h;
  const Ops ops = {small_op("plug.a")};
  const auto take = [&] {
    const cd::KitScope scope(h.rt, kit_of(h.rt, kPlugin));
    return ok(h.rt.ext<cd::NodeTypeRegistry>().remove("proc.plug.a"));
  };
  UT_CHECK(ok(set(h.rt, ops)) && take() && !has(h.rt, ops));
  UT_CHECK(ok(set(h.rt, ops)) && has(h.rt, ops) && node_type(h.rt, "proc.plug.a"));
  UT_CHECK(take() && ok(set(h.rt, {})) && h.ops.table.op_count() == h.product);
}

/* A type of the product that no op of it has a socket of: the first plugin that uses it doesn't own it. */
void test_first_use_of_a_type()
{
  Host h;
  const cd::SocketTypeRegistry &sockets = h.rt.ext<cd::SocketTypeRegistry>();
  int found = 0;
  for (int i = 0; i < h.types; i++) {
    const proc::string socket = dcc::proc_socket_name(*h.ops.table.type(i));
    if (socket.size() == 0 || h.ops.table.type(i)->kind == proc::TypeKind::Pair || sockets.find(proc::view(socket))) {
      continue;
    }
    found++;
    OpDef op = small_op("plug.first");
    op.outputs[0].type = i;
    UT_CHECK(ok(check(h.rt, {op})) && !sockets.find(proc::view(socket)));
    UT_CHECK(ok(set(h.rt, {op})) && sockets.find(proc::view(socket)));
    const cd::Kit *owner = h.rt.kits().ownerOf<cd::SocketTypeRegistry>(proc::view(socket));
    UT_CHECK(owner && owner == h.rt.kits().find(dcc::kProcKit));
    UT_CHECK(ok(set(h.rt, {})) && sockets.find(proc::view(socket)));
  }
  printf("%d types without a socket in the product\n", found);
  UT_CHECK(found > 0);
}

} // namespace

int main()
{
  test_corrected();
  test_build();
  test_same_content();
  test_nothing_changed();
  test_changed_inputs();
  test_removed();
  test_two_documents();
  test_busy();
  test_two_plugins();
  test_refused();
  test_type_gone();
  test_first_use_of_a_type();
  return ut_test_end();
}
