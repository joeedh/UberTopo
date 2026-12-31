#pragma once

/* For test_dcc_proc*: a document with graphs, the commands on them, a table of number ops, and a
 * graph with one group used twice and one feedback pair, its ids given. */

#include "ubertopo/dcc/proc/bridge.h"
#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/dcc/proc/kit.h"

#include "coredcc/api/context.h"
#include "coredcc/api/library_io.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/library_commands.h"
#include "coredcc/graph/commands.h"
#include "coredcc/graph/kind.h"
#include "coredcc/graph/ops.h"
#include "coredcc/graph/provider.h"

#include "../support/proc_rig.h"

#include "ubertopo/proc/run/op_call.h"

#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace cd = coredcc;
namespace dcc = ubertopo::dcc;
namespace proc = ubertopo::proc;
using ubertopo::test::Random;

namespace {

inline bool ok(const cd::Status &s)
{
  if (!s.ok()) {
    fprintf(stderr, "  %s\n", s.toString().c_str());
  }
  return s.ok();
}

inline std::string str(const proc::string &s)
{
  return std::string(s.c_str(), s.size());
}

inline bool same(const std::string &got, const std::string &want)
{
  if (got != want) {
    fprintf(stderr, "--- got\n%s\n--- expected\n%s\n---\n", got.c_str(), want.c_str());
  }
  return got == want;
}

/* num.add, num.scale (a structural enum, a value), num.clamp (an optional input), feedback. */
inline proc::OpTable number_table(uint32_t scale_version = 2)
{
  using ubertopo::test::input;
  using ubertopo::test::make_op;
  proc::OpTable t;
  proc::string why;
  proc::TypeDef mode;
  mode.name = "mode";
  mode.kind = proc::TypeKind::Enum;
  mode.items = proc::Vector<proc::string>{"up", "down"};
  const proc::TypeId m = t.add_type(mode, why);
  proc::Value two;
  two.type = proc::kFloat;
  two.f[0] = 2;
  const proc::OpDef ops[] = {
      make_op("num.add", 1, {input("a", proc::kFloat), input("b", proc::kFloat)}, {{"sum", proc::kFloat}}),
      make_op("num.scale", scale_version, {input("x", proc::kFloat)}, {{"y", proc::kFloat}},
              {{"mode", m, true, proc::Value()}, {"factor", proc::kFloat, false, two}}),
      make_op("num.clamp", 1, {input("x", proc::kFloat), input("limit", proc::kFloat, true)}, {{"y", proc::kFloat}}),
  };
  for (proc::OpDef op : ops) {
    if (op.params.size() > 0) { /* the only one that a test runs */
      op.fn = [](proc::OpCall &c) { c.give_number(0, c.number(0) * c.param(1).f[0] * (c.param(0).i ? -1 : 1)); };
    }
    UT_CHECK(t.add_op(op, why) >= 0);
  }
  UT_CHECK(t.add_feedback(proc::kFloat, why) >= 0);
  UT_CHECK(t.add_feedback(proc::kInt, why) >= 0);
  return t;
}

/* A block and its graph. */
struct Graph {
  cd::BlockHandle h;
  cd::BlockId id;
  cd::GraphDef *def = nullptr;
};

struct Text {
  bool ok = false;
  std::string graph, run;
  dcc::ProcError error;
  /* One line for each. */
  std::string warnings;
  dcc::ProcGraph all;
};

inline std::string lines(const proc::Vector<dcc::ProcPlace> &places)
{
  std::string out;
  for (const dcc::ProcPlace &p : places) {
    out += str(p.describe()) + "\n";
  }
  return out;
}

/* Declared in the order they must be destroyed in, backwards. */
struct Doc {
  /* Null if the ops are those of the kit. Not a member itself: its 15 kB for each document used up the stack of a test
   * with many of them. */
  std::unique_ptr<dcc::ProcOps> own;
  cd::Runtime rt;
  const dcc::ProcOps &ops;
  const proc::OpTable &table;
  const dcc::ProcSnapshots &snapshots;
  cd::Library lib;
  cd::LinearHistory history;
  cd::CommandExecutor executor;
  cd::Context ctx;

  Doc() : Doc(number_table()) {}
  /* @p setup registers what the table's types need. */
  explicit Doc(proc::OpTable t, dcc::ProcSnapshots kinds = {}, cd::Status (*setup)(cd::Runtime &) = nullptr,
               std::span<const dcc::MigrationStep> steps = {})
      : own(new dcc::ProcOps{std::move(t), std::move(kinds)}), ops(*own), table(ops.table), snapshots(ops.snapshots), lib(&rt),
        executor(&rt, &history), ctx(&rt, &lib, cd::PointerRef())
  {
    prepare();
    UT_CHECK(ok(cd::registerGraphBlocks(rt)) && ok(cd::registerGraphCommands(rt)) &&
             ok(cd::registerBlockCommands(rt)));
    UT_CHECK(!setup || ok(setup(rt)));
    UT_CHECK(ok(dcc::register_proc_graphs(rt, table, snapshots, steps)));
  }
  /* @p load registers everything, and returns ops that the Runtime keeps. */
  explicit Doc(const dcc::ProcOps &(*load)(cd::Runtime &))
      : ops(load(rt)), table(ops.table), snapshots(ops.snapshots), lib(&rt), executor(&rt, &history),
        ctx(&rt, &lib, cd::PointerRef())
  {
    prepare();
  }
  ~Doc()
  {
    UT_CHECK(ok(rt.validateAll()) && ok(lib.validate()) && ok(history.validate()));
    UT_CHECK(!rt.hasStickyError());
    history.clear();
  }

  Graph graph(cd::BlockHandle h)
  {
    return Graph{h, lib.get(h)->id(), cd::graphDefOf(lib, h)};
  }
  Graph make(const char *name, const char *kind = dcc::kProcKind)
  {
    cd::Result<cd::BlockHandle> h = cd::newGraph(lib, name, kind);
    UT_CHECK(ok(h.status()));
    return graph(*h);
  }
  Graph named(const char *name)
  {
    Graph found;
    lib.forEach([&](cd::BlockHandle h, const cd::Datablock &b) {
      if (b.state() == cd::BlockState::Live && std::string_view(b.name().c_str()) == name) {
        found = graph(h);
      }
    });
    UT_CHECK(found.def != nullptr);
    return found;
  }

  bool undo()
  {
    return ok(executor.undo(ctx));
  }
  bool redo()
  {
    return ok(executor.redo(ctx));
  }
  /* One undo step. */
  bool edit(const Graph &g, const char *name, cd::GraphEditFn fn)
  {
    return ok(cd::runGraphEdit(ctx, g.id, name, std::move(fn)));
  }

  struct Arg {
    const char *name;
    cd::PropValue value;
  };
  cd::Result<cd::PropertyBag> run(const char *command, std::initializer_list<Arg> args)
  {
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(command);
    UT_CHECK(def != nullptr);
    cd::PropertyBag in = def->newInputs();
    for (const Arg &a : args) {
      UT_CHECK(ok(in.set(a.name, a.value)));
    }
    cd::Result<cd::PropertyBag> out = executor.run(ctx, *def, std::move(in));
    UT_CHECK(ok(out.status()));
    return out;
  }
  static cd::PropValue pointer(cd::BlockId id, const char *type)
  {
    cd::StableRef r;
    r.owner = cd::OwnerKey::ofBlock(id);
    r.type = cd::StructId::of(type);
    return cd::PropValue::ofPointer(r);
  }
  static cd::PropValue pointer(const Graph &g)
  {
    return pointer(g.id, cd::kGraphDefType);
  }
  bool remove(const Graph &g, int64_t node)
  {
    return run(cd::kRemoveGraphNodeCommand, {{"graph", pointer(g)}, {"node", cd::PropValue::ofInt(node)}}).ok();
  }

  Text text(cd::BlockHandle root)
  {
    Text t;
    proc::Vector<dcc::ProcPlace> warnings;
    t.ok = dcc::translate_proc_graph(lib, root, table, proc::Limits(), t.all, t.error, snapshots, &warnings);
    t.warnings = lines(warnings);
    if (t.ok) {
      t.graph = str(t.all.graph.text);
      t.run = str(t.all.run);
    }
    return t;
  }
  /* The text of a graph that must have one. */
  Text good(cd::BlockHandle root)
  {
    Text t = text(root);
    if (!t.ok) {
      fprintf(stderr, "  %s\n", t.error.describe().c_str());
    }
    UT_CHECK(t.ok);
    return t;
  }
  /* "ok", or the error. */
  std::string says(cd::BlockHandle root)
  {
    Text t = text(root);
    return t.ok ? "ok" : str(t.error.describe());
  }

private:
  void prepare()
  {
    ctx.setExecutor(&executor);
    lib.setAuditRelations(true);
  }
};

inline cd::NodeState node_state(int64_t id, const char *type)
{
  cd::NodeState s;
  s.id = cd::NodeId{id};
  s.typeName = type;
  return s;
}

inline std::string key(int64_t id)
{
  return cd::interfaceKey(id).c_str();
}

inline cd::PropValue number(double v)
{
  return cd::PropValue::ofFloat(v);
}

/* The LinkId of the link into an input; null if it has none. */
inline cd::LinkId link_into(const Graph &g, int64_t node, const std::string &input)
{
  const cd::GraphNode *n = g.def->node(cd::NodeId{node});
  const cd::GraphLink *l = n ? n->linkInto(input) : nullptr;
  return l ? l->id : cd::LinkId();
}

/*
 * ramp: target (#5) and limit (#8) into value (#6). A feedback read 10 starts with target; add 11
 * gives the read's value plus target, which goes to the write 12, and through clamp 13 to value.
 * main: spacing (#1), 1.5 unless given, into total (#3). The ramp 20 takes spacing; the scale 22 its
 * value times 2.5; the ramp 21 that, with a limit of 4; add 23 adds both ramps.
 */
struct Sample {
  Graph root, ramp;
};

/* With @p seed, everything that has no meaning in another order: nodes, links, interface sockets,
 * and which of the two graphs comes first. Link ids are random in any case. */
inline Sample make_sample(Doc &d, uint64_t seed = 0)
{
  struct Link {
    int64_t from;
    std::string out;
    int64_t to;
    std::string in;
  };
  struct Socket {
    cd::SocketSide side;
    int64_t id;
    const char *name;
  };
  Random rng(seed);
  auto mix = [&](auto &items) {
    if (seed) {
      ubertopo::test::shuffle(items, rng);
    }
  };
  auto fill = [&](const Graph &g, std::vector<Socket> sockets, std::vector<cd::NodeState> nodes,
                  std::vector<Link> links) {
    mix(sockets);
    mix(nodes);
    mix(links);
    for (const Socket &s : sockets) {
      UT_CHECK(ok(g.def->addInterface(s.side, s.name, "float", -1, s.id).status()));
    }
    for (const cd::NodeState &n : nodes) {
      UT_CHECK(ok(g.def->insertNode(n)));
    }
    return links;
  };
  auto connect = [&](const Graph &g, const std::vector<Link> &links) {
    for (const Link &l : links) {
      UT_CHECK(ok(g.def->link({cd::NodeId{l.from}, l.out}, {cd::NodeId{l.to}, l.in}).status()));
    }
  };

  Sample s;
  const bool root_first = seed % 2 != 0;
  if (root_first) {
    s.root = d.make("main");
  }
  s.ramp = d.make("ramp");
  if (!root_first) {
    s.root = d.make("main");
  }
  d.lib.setFlag(s.root.h, cd::BlockFlags::Root, true);

  auto fill_ramp = [&]() {
    connect(s.ramp, fill(s.ramp,
                         {{cd::SocketSide::Input, 5, "target"},
                          {cd::SocketSide::Input, 8, "limit"},
                          {cd::SocketSide::Output, 6, "value"}},
                         {node_state(9, cd::kGraphInputType), node_state(10, "proc.feedback.read.float"),
                          node_state(11, "proc.num.add"), node_state(12, "proc.feedback.write.float"),
                          node_state(13, "proc.num.clamp"), node_state(14, cd::kGraphOutputType)},
                         {{9, key(5), 10, "initial"},
                          {10, "value", 11, "a"},
                          {9, key(5), 11, "b"},
                          {10, "pair", 12, "pair"},
                          {11, "sum", 12, "value"},
                          {11, "sum", 13, "x"},
                          {9, key(8), 13, "limit"},
                          {13, "y", 14, key(6)}}));
  };
  if (!root_first) {
    fill_ramp();
  }
  std::vector<Link> links = fill(s.root,
                                 {{cd::SocketSide::Input, 1, "spacing"}, {cd::SocketSide::Output, 3, "total"}},
                                 {node_state(15, cd::kGraphInputType), node_state(20, cd::kGraphGroupType),
                                  node_state(21, cd::kGraphGroupType), node_state(22, "proc.num.scale"),
                                  node_state(23, "proc.num.add"), node_state(24, cd::kGraphOutputType)},
                                 {{15, key(1), 20, key(5)},
                                  {20, key(6), 22, "x"},
                                  {22, "y", 21, key(5)},
                                  {20, key(6), 23, "a"},
                                  {21, key(6), 23, "b"},
                                  {23, "sum", 24, key(3)}});
  if (root_first) {
    fill_ramp();
  }
  UT_CHECK(ok(s.root.def->setGroup(cd::NodeId{20}, s.ramp.id)) && ok(s.root.def->setGroup(cd::NodeId{21}, s.ramp.id)));
  connect(s.root, links);
  UT_CHECK(ok(s.root.def->setInterfaceDefault(1, number(1.5))));
  UT_CHECK(ok(s.root.def->setParam(cd::NodeId{22}, "factor", number(2.5))));
  UT_CHECK(ok(s.root.def->setLiteral(cd::NodeId{21}, key(8), number(4))));
  return s;
}

} // namespace
