/* switch.TYPE and math.compare as node types: the bridge has them for the types that the host's op table has
 * them for, with nothing of its own (docs/plans/2026-12-23-evaluator-core/runner.md). The rules of a switch
 * itself are in test_proc_switch.cc, without coredcc. */

#include "proc_author.h"
#include "proc_spike_dcc.h"

#include "coredcc/graph/node_type.h"

#include "ubertopo/proc/nodes/columns/compare.h"
#include "ubertopo/proc/run/run.h"

namespace {

constexpr int64_t kDetail = 1, kCompare = 10, kBox = 11, kExtrude = 12, kSwitch = 13, kLength = 14;

SpikeDoc::Table switch_table()
{
  proc::OpTable t = spike_ops_table();
  proc::string why;
  UT_CHECK(proc::add_compare_op(t, why));
  UT_CHECK(t.add_switch(t.find_type("body"), why) >= 0 && t.add_switch(proc::kFloat, why) >= 0);
  return {std::move(t)};
}

/* A box for detail 0, and one with a second box on it above that. */
Recipe house()
{
  Recipe r("house");
  RecipeDef &h = r.def("house");
  h.in(kDetail, "detail", "int", lit(0));
  h.out(2, "body", "body");
  h.node(kCompare, "math.compare", {{"a", from_in(kDetail)}, {"b", lit(0.0)}},
         {{"op", cd::PropValue::ofString("greater")}});
  h.node(kBox, "body.box", {{"size_x", lit(4.0)}, {"size_y", lit(3.0)}, {"size_z", lit(2.5)}});
  h.node(kLength, "switch.float", {{"choice", lit(false)}, {"no", lit(1.5)}, {"yes", lit(3.0)}});
  h.node(kExtrude, "body.extrude",
         {{"body", at(kBox, "body")}, {"face", at(kBox, "top")},
          {"distance", at(kLength, "value")}});
  h.node(kSwitch, "switch.body",
         {{"choice", at(kCompare, "flag")}, {"no", at(kBox, "body")},
          {"yes", at(kExtrude, "body")}});
  h.result(2, at(kSwitch, "value"));
  return r;
}

const char *const kHouseText = R"(def d1 root
  in 1 int "detail"
  out 2 body "body"
  node 10 math.compare
    param op greater
    a = in 1
    b = value
  node 11 body.box
    size_x = value
    size_y = value
    size_z = value
  node 12 body.extrude
    body = 11 body
    face = 11 top
    distance = 14 value
  node 13 switch.body
    choice = 10 flag
    no = 11 body
    yes = 12 body
  node 14 switch.float
    choice = value
    no = value
    yes = value
  result 2 = 13 value
end
)";

void test_types()
{
  SpikeDoc with(switch_table());
  const cd::NodeType *type = with.rt.ext<cd::NodeTypeRegistry>().find("proc.switch.body");
  UT_CHECK(type && type->inputs.size() == 3 && type->outputs.size() == 1 && type->params.size() == 0);
  UT_CHECK(with.rt.ext<cd::NodeTypeRegistry>().find("proc.switch.float"));
  UT_CHECK(with.rt.ext<cd::NodeTypeRegistry>().find("proc.math.compare"));
  /* only for the types that were asked for */
  UT_CHECK(!with.rt.ext<cd::NodeTypeRegistry>().find("proc.switch.points"));
  SpikeDoc without;
  UT_CHECK(!without.rt.ext<cd::NodeTypeRegistry>().find("proc.switch.body"));
}

void test_house()
{
  SpikeDoc d(switch_table());
  const Recipe recipe = house();
  Author author(d, recipe);
  const Graph root = author.build();
  const Text t = d.good(root.h);
  const size_t defs = t.graph.find("def d1");
  UT_CHECK(defs != std::string::npos && same(t.graph.substr(defs), kHouseText));

  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  proc::Cache cache;
  proc::State state;
  proc::RunResult r;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  /* the number of faces, or -1 */
  auto faces = [&]() {
    if (!bridge.translate(root.h)) {
      fprintf(stderr, "%s\n", bridge.error().describe().c_str());
      return -1;
    }
    const dcc::ProcGraph &g = bridge.graph();
    if (!proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, r)) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      return -1;
    }
    return int(static_cast<const spike::Body &>(*r.outputs[0].object()).k.faces.live_count());
  };
  const int box = faces();
  UT_CHECK(box == 6 && r.stats.op_runs == 2); /* the comparison and the box */
  UT_CHECK(ok(root.def->setInterfaceDefault(kDetail, cd::PropValue::ofInt(1))));
  const int both = faces();
  UT_CHECK(both > box && r.stats.op_runs == 2 && r.stats.cache_hits == 1);
  const proc::Hash128 low = r.outputs[0].content_hash();
  UT_CHECK(ok(root.def->setLiteral(cd::NodeId{kLength}, "choice", cd::PropValue::ofBool(true))));
  UT_CHECK(faces() == both && r.stats.op_runs == 1 && !(r.outputs[0].content_hash() == low));
  UT_CHECK(ok(root.def->setInterfaceDefault(kDetail, cd::PropValue::ofInt(0))));
  UT_CHECK(faces() == box && r.stats.op_runs == 0);

  /* A side that nothing is linked to is an error if the type has no literals, also if it isn't chosen. */
  UT_CHECK(ok(root.def->unlink(link_into(root, kSwitch, "yes"))));
  const Text open = d.text(root.h);
  UT_CHECK(!open.ok && open.error.code == dcc::ProcError::Code::Ir && open.error.ir == proc::ErrorCode::NoneNotAllowed);
  UT_CHECK(open.error.node == kSwitch);
}

} // namespace

int main()
{
  test_types();
  test_house();
  return ut_test_end();
}
