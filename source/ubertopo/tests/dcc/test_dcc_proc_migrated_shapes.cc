/* Old documents with real geometry, in a program where an op of the product has changed since: the same bodies, places
 * and ids come out, and a terrain keeps its block of heights. */

#include "proc_barriers_proof.h"
#include "proc_kits.h"
#include "proc_migration_rig.h"
#include "proc_terrain_proof.h"

#include "ubertopo/dcc/proc/height_block.h"
#include "ubertopo/gen/all_ops.h"

namespace {

/* What the next program does differently. A Doc registers its ops with a plain function. */
void (*g_change)(proc::OpTable &) = nullptr;
StepList g_steps;

proc::OpDef &op_in(proc::OpTable &t, const char *name)
{
  const proc::OpDef *op = t.op(t.find_op(name));
  UT_CHECK(op != nullptr);
  return const_cast<proc::OpDef &>(*op); /* the table isn't const */
}

/* The product's ops with a change, as the kit registers them. */
const dcc::ProcOps &load_changed(cd::Runtime &rt)
{
  static std::vector<std::unique_ptr<dcc::ProcOps>> all; /* a Doc keeps a reference */
  all.push_back(std::make_unique<dcc::ProcOps>());
  dcc::ProcOps &ops = *all.back();
  proc::string why;
  UT_CHECK(ubertopo::generators::add_all_ops(ops.table, why));
  g_change(ops.table);
  UT_CHECK(ok(rt.kits().add(dcc::ubertopo_kit()).status()) && ok(cd::registerGraphCommands(rt)) &&
           ok(dcc::register_heights(rt)));
  ops.snapshots.add(dcc::heights_kind());
  UT_CHECK(ok(dcc::register_proc_graphs(rt, ops.table, ops.snapshots, g_steps)));
  return ops;
}

/* The hashes of what the graph gives, or the error. */
std::string outputs_of(Doc &d, const Graph &root)
{
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  if (!bridge.translate(root.h)) {
    return bridge.error().describe().c_str();
  }
  UT_CHECK(bridge.warnings().size() == 0);
  const dcc::ProcGraph &g = bridge.graph();
  proc::Cache cache;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  proc::RunResult r;
  if (!proc::run(g.program, d.table, g.layout, g.values, proc::State(), cache, strict, r)) {
    return r.error.describe().c_str();
  }
  return test::output_hashes(r);
}

int nodes_migrated(Doc &d)
{
  int out = 0;
  d.lib.forEach([&](cd::BlockHandle h, const cd::Datablock &) {
    const cd::GraphDef *def = cd::graphDefOf(d.lib, h);
    out += def ? int(def->upgradeReport().nodes) : 0;
  });
  return out;
}

/* Reads the file twice, with saving between, and once by appending it, which is undone and done again. */
void check(const File &file, const std::string &root, const std::string &want, int nodes)
{
  Doc d(load_changed);
  UT_CHECK(load(d, file) && nodes_migrated(d) == nodes);
  UT_CHECK(same(outputs_of(d, d.named(root.c_str())), want));
  const File saved = save(d);
  Doc e(load_changed);
  UT_CHECK(load(e, saved) && nodes_migrated(e) == 0 && save(e) == saved);
  UT_CHECK(same(outputs_of(e, e.named(root.c_str())), want));
  Doc f(load_changed);
  UT_CHECK(ok(cd::appendUndo(f.ctx, std::span<const uint8_t>(file), {}).status()) && nodes_migrated(f) == nodes);
  UT_CHECK(f.undo() && f.redo() && same(outputs_of(f, f.named(root.c_str())), want));
}

void add_fineness(proc::OpTable &t)
{
  proc::OpDef &op = op_in(t, "sweep");
  proc::Value twelve;
  twelve.type = proc::kInt;
  twelve.i = 12;
  op.version = 2;
  op.inputs.append(proc::InputDef{"fineness", proc::kInt, false, twelve});
}
void rename_op(proc::OpTable &t)
{
  proc::OpDef &op = op_in(t, "sweep");
  op.name = "shape.sweep";
  op.inputs[1].name = "path";
}
void split(proc::OpTable &t)
{
  op_in(t, "sweep").version = 2;
  const proc::TypeId shape = t.find_type("shape");
  proc::OpDef op = test::make_op("shape.same", 1, {test::input("shape", shape)}, {{"shape", shape}});
  op.tier = proc::OpTier::Exact;
  op.fn = [](proc::OpCall &c) { c.give(0, proc::ObjectPtr(c.input(0).object())); };
  proc::string why;
  UT_CHECK(t.add_op(op, why) >= 0);
}

/* The faces of the barriers have the ids that they had, since the nodes keep theirs. */
void test_barriers()
{
  ProofDoc old(barriers_recipe(), test::output_hashes);
  const File file = save(old);
  const std::string root = old.recipe.root.c_str(), want = outputs_of(old, old.root);
  g_change = add_fineness;
  g_steps = {};
  check(file, root, want, 2);
  g_change = rename_op;
  g_steps = {{"sweep", 1, [](OldNode &n) {
                n.become("shape.sweep", 1);
                n.rename_input("curve", "path");
              }}};
  check(file, root, want, 2);
  g_change = split;
  g_steps = {{"sweep", 1, [](OldNode &n) {
                NewNode after = n.add("shape.same", 1, "after");
                n.move_links("shape", after, "shape");
                after.link("shape", n, "shape");
              }}};
  check(file, root, want, 2);
}

/* A parameter that points to a block, which may not be loaded yet when the node is migrated. */
void test_heights()
{
  TileDoc old(tile_recipe(small_tile()), test::small_heights());
  const File file = save(old);
  const std::string root = old.recipe.root.c_str(), want = outputs_of(old, old.root);
  g_change = [](proc::OpTable &t) {
    op_in(t, "terrain.grid").version = 2;
    op_in(t, "terrain.grid").params[0].name = "ground";
  };
  g_steps = {{"terrain.grid", 1, [](OldNode &n) { n.rename_param("heights", "ground"); }}};
  check(file, root, want, 1);
}

} // namespace

int main()
{
  test_barriers();
  test_heights();
  return ut_test_end();
}
