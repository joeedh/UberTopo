/* The kit `ubertopo.procedural` (dcc/proc/kit.h), as a host like forgedcc loads it: into a Runtime that refuses
 * registrations outside kits. The ops themselves are in the table's test, test_shape_all_ops.cc. */

#include "proc_building_proof.h"
#include "proc_proof_doc.h"

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/shape/all_ops.h"

#include "coredcc/base/kit.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/socket_type.h"

#include <memory>

namespace {

const dcc::ProcOps &load_kits(cd::Runtime &rt)
{
  rt.kits().setStrict();
  const bool good = ok(rt.kits().add(dcc::ubertopo_kit()).status()) &&
                    ok(rt.kits().add(dcc::ubertopo_procedural_kit()).status()) && dcc::kit_ops(rt);
  if (!good) {
    UT_CHECK(false);
    exit(1);
  }
  return *dcc::kit_ops(rt);
}

bool has_nothing(cd::Runtime &rt)
{
  return !dcc::kit_ops(rt) && !rt.ext<cd::GraphKindRegistry>().has(dcc::kProcKind) &&
         !rt.ext<cd::NodeTypeRegistry>().find("proc.extrude") && !rt.ext<cd::SocketTypeRegistry>().find("proc.body");
}

void test_refused()
{
  cd::Runtime rt;
  rt.kits().setStrict();
  /* it needs the kit `ubertopo` */
  UT_CHECK(rt.kits().add(dcc::ubertopo_procedural_kit()).status().code() == cd::StatusCode::FailedPrecondition);
  UT_CHECK(has_nothing(rt) && !rt.kits().find(dcc::kProcKit));
  UT_CHECK(ok(rt.kits().add(dcc::ubertopo_kit()).status()));
  UT_CHECK(has_nothing(rt));
  /* this Runtime really refuses the same things outside a kit */
  UT_CHECK(dcc::register_proc_graphs(rt, test::product_table()).code() == cd::StatusCode::FailedPrecondition);
  UT_CHECK(has_nothing(rt));
  /* the refusals before don't stop it from loading */
  UT_CHECK(ok(rt.kits().add(dcc::ubertopo_procedural_kit()).status()));
  const dcc::ProcOps *ops = dcc::kit_ops(rt);
  UT_CHECK(ops != nullptr && !has_nothing(rt));
  /* twice */
  UT_CHECK(rt.kits().add(dcc::ubertopo_procedural_kit()).status().code() == cd::StatusCode::AlreadyExists);
  UT_CHECK(dcc::kit_ops(rt) == ops && ok(rt.validateAll()));
}

/* A host that has registered another version of an op itself. */
void test_failed()
{
  proc::OpTable table;
  proc::string why;
  proc::OpDef add = *test::product_table().op(test::product_table().find_op("math.add"));
  add.version++;
  UT_CHECK(table.add_op(add, why) >= 0);
  cd::Runtime rt;
  UT_CHECK(ok(rt.kits().add(dcc::ubertopo_kit()).status()) && ok(dcc::register_proc_graphs(rt, table)));
  UT_CHECK(rt.kits().add(dcc::ubertopo_procedural_kit()).status().code() == cd::StatusCode::AlreadyExists);
  UT_CHECK(rt.kits().find(dcc::kProcKit)->state() == cd::KitState::Failed);
  UT_CHECK(!dcc::kit_ops(rt) && !rt.validateAll().ok());
}

void test_owned()
{
  cd::Runtime rt;
  const proc::OpTable &table = load_kits(rt).table;
  const cd::KitRegistry &kits = rt.kits();
  const cd::Kit *kit = kits.find(dcc::kProcKit), *complexes = kits.find("ubertopo");
  UT_CHECK(kit && kit->state() == cd::KitState::Loaded && kit->def().versionNumber() == 1);
  UT_CHECK(kits.ownerOf<cd::GraphKindRegistry>(dcc::kProcKind) == kit);
  /* a node type for each op, and that of scripts */
  const cd::NodeTypeRegistry &types = rt.ext<cd::NodeTypeRegistry>();
  UT_CHECK(table.op_count() == test::product_table().op_count());
  for (int i = 0; i < table.op_count(); i++) {
    const std::string name = dcc::kProcPrefix + str(table.op(i)->name);
    const cd::NodeType *type = types.find(name.c_str());
    const bool good = type && type->version == table.op(i)->version && type->belongsTo(dcc::kProcKind) &&
                      kits.ownerOf<cd::NodeTypeRegistry>(name) == kit;
    if (!good) {
      fprintf(stderr, "%s\n", name.c_str());
    }
    UT_CHECK(good);
  }
  UT_CHECK(kits.ownerOf<cd::NodeTypeRegistry>(dcc::kProcScript) == kit);
  for (const char *name : {"proc.body", "proc.corner", "proc.roof_kind", "proc.assembly"}) {
    UT_CHECK(rt.ext<cd::SocketTypeRegistry>().find(name) && kits.ownerOf<cd::SocketTypeRegistry>(name) == kit);
  }
  /* the others' things stay theirs */
  UT_CHECK(kits.ownerOf<cd::BlockTypeRegistry>(dcc::complex_type_name<double>()) == complexes);
  UT_CHECK(kits.ownerOf<cd::CommandRegistry>(cd::kNewGraphCommand) == kits.core());
  UT_CHECK(kits.unownedCount() == 0 && ok(rt.validateAll()));
}

/* A graph that adds two numbers, made with coredcc's commands. It ends with an undo and a redo of its last step. */
struct Sum : Doc {
  Graph g;
  proc::Cache cache;

  Sum() : Doc(load_kits)
  {
    UT_CHECK(ok(run(cd::kNewGraphCommand, {{"name", cd::PropValue::ofString("sum")},
                                           {"kind", cd::PropValue::ofString(dcc::kProcKind)}}).status()));
    g = named("sum");
    const int64_t socket = get("socket", cd::kAddGraphInterfaceCommand,
                               {{"graph", pointer(g)},
                                {"side", cd::PropValue::ofEnum(1)},
                                {"name", cd::PropValue::ofString("total")},
                                {"type", cd::PropValue::ofString("float")}});
    const int64_t add = node("proc.math.add"), out = node(cd::kGraphOutputType);
    get("link", cd::kAddGraphLinkCommand,
        {{"graph", pointer(g)},
         {"from", cd::PropValue::ofInt(add)},
         {"fromSocket", cd::PropValue::ofString("value")},
         {"to", cd::PropValue::ofInt(out)},
         {"toSocket", cd::PropValue::ofString(key(socket))}});
    UT_CHECK(edit(g, "Numbers", [&](cd::GraphEdit &e) {
      CDCC_TRY(e.setLiteral(cd::NodeId{add}, "a", number(2.5)));
      return e.setLiteral(cd::NodeId{add}, "b", number(4));
    }));
    UT_CHECK(is(6.5) && undo() && is(0) && redo() && is(6.5));
  }
  int64_t get(const char *output, const char *command, std::initializer_list<Arg> args)
  {
    cd::Result<cd::PropertyBag> r = run(command, args);
    const cd::PropValue *v = r.ok() ? r->get(output) : nullptr;
    UT_CHECK(v != nullptr);
    return v ? v->asInt() : 0;
  }
  int64_t node(const char *type)
  {
    return get("node", cd::kAddGraphNodeCommand, {{"graph", pointer(g)}, {"type", cd::PropValue::ofString(type)}});
  }
  /* Translated and run with the kit's ops. */
  bool is(double want)
  {
    const dcc::ProcOps &kit = *dcc::kit_ops(rt);
    dcc::ProcBridge bridge(lib, kit.table, kit.snapshots);
    if (!bridge.translate(g.h)) {
      fprintf(stderr, "%s\n", bridge.error().describe().c_str());
      return false;
    }
    const dcc::ProcGraph &made = bridge.graph();
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    proc::RunResult r;
    return proc::run(made.program, kit.table, made.layout, made.values, proc::State(), cache, strict, r) &&
           r.outputs[0].value().f[0] == want;
  }
};

void test_two_runtimes()
{
  auto a = std::make_unique<Sum>();
  Sum b;
  UT_CHECK(&a->ops != &b.ops && a->is(6.5) && b.is(6.5));
  a.reset();
  UT_CHECK(b.is(6.5) && dcc::kit_ops(b.rt) == &b.ops);
}

/* G1, made with undoable edits, gives the texts and the building of test_dcc_proc_building. */
void test_building()
{
  ProofDoc d(load_kits, building_recipe(), test::proof_hashes, 0, true);
  UT_CHECK(&d.table == &dcc::kit_ops(d.rt)->table && d.author.commands > 300);
  check_p1(d, "building");
  UT_CHECK(d.set(test::kStoreys, cd::PropValue::ofInt(4)) && d.run() && d.undo() && d.run());
  UT_CHECK(d.r.stats.op_runs == 0 && d.rt.kits().unownedCount() == 0);
}

} // namespace

int main()
{
  test_refused();
  test_failed();
  test_owned();
  test_two_runtimes();
  test_building();
  return ut_test_end();
}
