/* Different buildings from one table as a document (docs/plans/2026-12-28-small-site.md, stage 1): the links into and out
 * of a group that runs once for each row, which need conversions in coredcc.
 *
 * - F14: the document gives the texts of data/proc and the results of a run without coredcc, also after edits, undo,
 *   redo, saving and loading. The conversions are never called.
 * - Wrong links: which ones coredcc refuses, and what is said about the others. */

#include "proc_generated_rig.h"
#include "proc_graph_from_text.h"
#include "proc_list_edits.h"

#include "../support/buildings_bench.h"
#include "../support/proc_barriers_proof.h"

#include "coredcc/graph/socket_type.h"
#include "coredcc/graph/value.h"

namespace {

namespace lots = test::lots;

constexpr const char *kCells[] = {"bool", "int", "float", "string", "vec3", "proc.frame", "proc.proto"};

int conversions_called = 0;
cd::Status count_call(const cd::GraphValue &, cd::GraphValue &)
{
  conversions_called++;
  return cd::Status();
}

/* The product's kits, with this test's conversions: the kit leaves those that are there. */
const dcc::ProcOps &load_counting(cd::Runtime &rt)
{
  cd::SocketTypeRegistry &sockets = rt.ext<cd::SocketTypeRegistry>();
  for (const char *name : {"proc.coll", "proc.row", "proc.column", "proc.frame", "proc.proto"}) {
    UT_CHECK(ok(sockets.addNamedPayloadType(name).status()));
  }
  UT_CHECK(ok(sockets.addConversion("proc.coll", "proc.row", count_call)));
  for (const char *cell : kCells) {
    UT_CHECK(ok(sockets.addConversion(cell, "proc.column", count_call)));
  }
  UT_CHECK(ok(rt.kits().add(dcc::ubertopo_kit()).status()) &&
           ok(rt.kits().add(dcc::ubertopo_procedural_kit()).status()));
  return *dcc::kit_ops(rt);
}

struct Buildings : World {
  std::string graph_text = test::read_file("buildings.graph.txt");
  std::string values_text = test::read_file("buildings.values.txt");
  KeptBridge bridge;

  Buildings() : World(false, load_counting), bridge(*this)
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const TextGraphs graphs = graphs_from_text(*this, graph_text);
    root = graphs.root();
    set_values(*this, graphs, values_text, proc::hash_graph_text(graph_text), cd::BlockId());
    history.clear();
  }
  /* "ok", or the error, from a kept bridge and a new one. */
  std::string says()
  {
    UT_CHECK(bridge.translate(root.h));
    return bridge.good ? "ok" : str(bridge.b.error().describe());
  }
  /* Whether the document has these texts. */
  bool has_texts(const std::string &graph, const std::string &values)
  {
    return test::is_text(says(), "ok") && str(bridge.b.graph().graph.text) == graph &&
           str(bridge.b.graph().run) == values;
  }
  /* The number of a row in one of the columns of the table. */
  bool set_number(int64_t column, int row, double value)
  {
    const std::string path = "nodes[#" + std::to_string(column) + "].params.numbers[" + std::to_string(row) + "].number";
    return set_value(*this, root, path, number(value));
  }
  bool unlink(int64_t node, const std::string &input)
  {
    const cd::LinkId link = link_into(root, node, input);
    return edit(root, "Unlink", [=](cd::GraphEdit &g) { return g.unlink(link); });
  }
  bool link(int64_t from, const std::string &out, int64_t to, const std::string &in)
  {
    return edit(root, "Link", [=](cd::GraphEdit &g) {
      return g.link({cd::NodeId{from}, out}, {cd::NodeId{to}, in}).status();
    });
  }
};

/* The hashes of the outputs of the graph that the bridge has. */
std::string run_kept(const Doc &d, const dcc::ProcGraph &g)
{
  proc::Cache cache;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  proc::RunResult r;
  if (!proc::run(g.program, d.table, g.layout, g.values, proc::State(), cache, strict, r)) {
    fprintf(stderr, "%s\n", r.error.describe().c_str());
    UT_CHECK(false);
  }
  return test::output_hashes(r);
}

/* ---- The conversions ---- */

void test_conversions()
{
  World w(false); /* with those of the kit */
  const cd::SocketTypeRegistry &sockets = w.rt.ext<cd::SocketTypeRegistry>();
  const auto can = [&](const char *from, const char *to) {
    return sockets.canConvert(*sockets.find(from), *sockets.find(to));
  };
  UT_CHECK(can("proc.coll", "proc.row"));
  for (const char *cell : kCells) {
    UT_CHECK(can(cell, "proc.column") && !can("proc.column", cell) && !can(cell, "proc.row") && !can(cell, "proc.coll"));
  }
  for (const char *other : {"proc.row", "proc.coll", "proc.body", "proc.assembly", "vec2", "vec4"}) {
    UT_CHECK(!can(other, "proc.column"));
  }
  UT_CHECK(!can("proc.row", "proc.coll") && !can("proc.column", "proc.row"));

  cd::GraphValue out;
  const cd::Status s = sockets.convert(*sockets.find("float"), *sockets.find("proc.column"), cd::GraphValue::ofFloat(1), out);
  UT_CHECK(s.code() == cd::StatusCode::Unsupported &&
           std::string_view(s.message()).find("for each row of a table") != std::string_view::npos);

  /* the ops can be registered again, and those of a table without rows need no conversions */
  Buildings again;
  UT_CHECK(ok(dcc::register_proc_graphs(again.rt, again.table, again.snapshots)));
  Doc numbers;
  UT_CHECK(numbers.rt.ext<cd::SocketTypeRegistry>().find("proc.column") == nullptr);
}

/* ---- F14 ---- */

void test_same_as_text()
{
  test::BuildingsBench plain;
  plain.run_ok();
  const std::string first = test::output_hashes(plain.r);

  Buildings w;
  const cd::BlockId id = w.root.id;
  UT_CHECK(w.has_texts(w.graph_text, w.values_text));
  UT_CHECK(test::is_text(run_kept(w, w.bridge.b.graph()), first.c_str()));

  /* one building wider: only the values are another text */
  UT_CHECK(w.set_number(lots::kWidths, 2, 9.5));
  UT_CHECK(w.says() == "ok" && str(w.bridge.b.graph().graph.text) == w.graph_text);
  UT_CHECK(w.bridge.did.definitions_read == 0 && w.bridge.did.texts_made == 0);
  const std::string wider_values = str(w.bridge.b.graph().run), wider = run_kept(w, w.bridge.b.graph());
  UT_CHECK(wider_values != w.values_text && wider != first);

  UT_CHECK(w.undo() && w.has_texts(w.graph_text, w.values_text));
  UT_CHECK(run_kept(w, w.bridge.b.graph()) == first);
  UT_CHECK(redo_inside(w, w.root) && w.has_texts(w.graph_text, wider_values));

  /* the table's link removed, and back */
  UT_CHECK(w.unlink(lots::kGroup, key(1)));
  UT_CHECK(test::is_text(w.says(), "d3/28: input 1 needs a value"));
  UT_CHECK(w.link(19, "items", lots::kGroup, key(1)) && w.has_texts(w.graph_text, wider_values));
  UT_CHECK(w.undo() && w.says() != "ok" && w.undo() && w.has_texts(w.graph_text, wider_values));
  /* the column's */
  UT_CHECK(w.unlink(30, "values") && w.says() != "ok" && w.undo() && w.has_texts(w.graph_text, wider_values));

  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file);
  KeptBridge bridge(loaded);
  UT_CHECK(bridge.translate(loaded.lib.find(id)) && bridge.good);
  UT_CHECK(str(bridge.b.graph().graph.text) == w.graph_text && str(bridge.b.graph().run) == wider_values);
  UT_CHECK(run_kept(loaded, bridge.b.graph()) == wider);

  UT_CHECK(conversions_called == 0);
}

/* ---- Wrong links ---- */

void test_wrong_links()
{
  Buildings w;
  cd::GraphDef &g = *w.root.def;
  UT_CHECK(ok(g.insertNode(node_state(50, "proc.math.compare"))) && ok(g.insertNode(node_state(51, "proc.filter"))) &&
           ok(g.insertNode(node_state(52, "proc.row.number"))) && ok(g.insertNode(node_state(53, "proc.attr.get"))));
  UT_CHECK(ok(g.link({cd::NodeId{19}, "items"}, {cd::NodeId{51}, "items"}).status()) &&
           ok(g.link({cd::NodeId{19}, "items"}, {cd::NodeId{53}, "items"}).status()));
  /* coredcc refuses these */
  const auto refused = [&](int64_t from, const std::string &out, int64_t to, const std::string &in) {
    return g.link({cd::NodeId{from}, out}, {cd::NodeId{to}, in}).status().code() == cd::StatusCode::TypeMismatch;
  };
  UT_CHECK(refused(50, "flag", 53, "items") && refused(50, "flag", lots::kGroup, key(1)));
  UT_CHECK(refused(53, "values", lots::kGroup, key(1)) && refused(53, "values", lots::kGroup, key(3)));
  UT_CHECK(refused(19, "items", 51, "flags"));

  /* and these only the checker */
  UT_CHECK(ok(g.link({cd::NodeId{50}, "flag"}, {cd::NodeId{51}, "flags"}).status()));
  UT_CHECK(test::is_text(w.says(), "d3/51: input flags is a column and is linked to a bool"));
  UT_CHECK(ok(g.unlink(link_into(w.root, 51, "flags"))));
  UT_CHECK(ok(g.link({cd::NodeId{53}, "values"}, {cd::NodeId{51}, "flags"}).status()));
  UT_CHECK(ok(g.link({cd::NodeId{19}, "items"}, {cd::NodeId{52}, "row"}).status()));
  UT_CHECK(test::is_text(w.says(), "d3/52: input row is a row and is linked to a coll"));
  UT_CHECK(conversions_called == 0);
}

/* ---- Shown in a scene ---- */

void test_shown()
{
  Buildings w;
  const World::Shown s = w.show("Buildings", w.root);
  dcc::Generators gens(w.lib);
  UT_CHECK(one_run(w, gens).state == State::Ready);
  const MeshPtr first = w.mesh(s.block);
  UT_CHECK(first && w.triangles(s.block) > 1000);

  /* one building: the others aren't made again */
  UT_CHECK(w.set_number(lots::kStoreys, 1, 2));
  const dcc::GeneratedRun change = one_run(w, gens);
  UT_CHECK(change.state == State::Ready && change.op_runs < 90 && !same_mesh(*w.mesh(s.block), *first));

  /* a row that can't be built: the message names it, also when only the row changes */
  const char *const wrong = "profile.make: the side from \"a\" to \"b\" is 0 m long, which is less than 1 cm";
  UT_CHECK(w.set_number(lots::kWidths, 1, 0) && one_run(w, gens).state == State::Failed);
  UT_CHECK(test::is_text(w.error(s.block), ("d1/101 (for row 1 (key \"store\")): " + std::string(wrong)).c_str()));
  UT_CHECK(w.undo() && w.set_number(lots::kWidths, 2, 0) && one_run(w, gens).state == State::Failed);
  UT_CHECK(test::is_text(w.error(s.block), ("d1/101 (for row 2 (key \"annex\")): " + std::string(wrong)).c_str()));
  UT_CHECK(w.undo() && w.undo());
  UT_CHECK(one_run(w, gens).state == State::Ready && same_mesh(*w.mesh(s.block), *first));
  UT_CHECK(conversions_called == 0);
}

} // namespace

int main()
{
  test_conversions();
  test_same_as_text();
  test_wrong_links();
  test_shown();
  return ut_test_end();
}
