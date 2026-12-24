/* The ops on collections and columns as node types: the bridge has them with nothing of its own, once the host has
 * registered a payload for each of their types (docs/plans/2026-12-23-evaluator-core/collections.md). What the ops do is
 * in test_proc_collections.cc and test_proc_columns.cc, without coredcc. */

#include "proc_author.h"
#include "proc_spike_dcc.h"

#include "../support/proc_collections.h"

#include "coredcc/graph/node_type.h"

#include "ubertopo/dcc/proc/payload.h"

namespace {

using ubertopo::test::cells_text, ubertopo::test::is_text, ubertopo::test::names_text;

proc::OpTable wall_table()
{
  proc::OpTable t;
  proc::string why;
  UT_CHECK(proc::add_number_ops(t, why) && proc::add_compare_op(t, why) && proc::add_collection_ops(t, why));
  proc::TypeDef use;
  use.name = "wall_use";
  use.kind = proc::TypeKind::Enum;
  use.items = proc::Vector<proc::string>{"street", "party"};
  const proc::TypeId uses = t.add_type(use, why);
  proc::ListDef wall;
  wall.name = "wall";
  wall.key = "key";
  wall.fields.append(proc::FieldDef{"key", proc::kInt, proc::Value()});
  wall.fields.append(proc::FieldDef{"use", uses, proc::Value()});
  wall.fields.append(proc::FieldDef{"bays", proc::kInt, proc::Value()});
  const proc::TypeId walls = t.add_list(wall, why);
  UT_CHECK(walls >= 0 && proc::add_list_rows(t, walls, why) >= 0);
  UT_CHECK(t.add_switch(t.find_type("coll"), why) >= 0);
  return t;
}

cd::Status register_walls(cd::Runtime &rt)
{
  return dcc::add_proc_payloads<"coll", "column", "choice", "column_name", "wall">(rt);
}

struct WallDoc : Doc {
  WallDoc() : Doc(wall_table(), dcc::ProcSnapshots(), register_walls) {}
};

/* A host that doesn't know the list type of attr.remove yet. */
void test_missing_type()
{
  cd::Runtime rt;
  UT_CHECK(ok(cd::registerGraphBlocks(rt)) && ok(dcc::add_proc_payloads<"coll", "column", "choice", "wall">(rt)));
  const proc::OpTable table = wall_table();
  const cd::Status s = dcc::register_proc_graphs(rt, table, dcc::ProcSnapshots());
  UT_CHECK(s.code() == cd::StatusCode::FailedPrecondition &&
           std::string(s.message()).find("the socket type proc.column_name has to be registered first") != std::string::npos);
  UT_CHECK(ok(dcc::add_proc_payloads<"column_name">(rt)) && ok(dcc::register_proc_graphs(rt, table, dcc::ProcSnapshots())));
}

void test_types()
{
  WallDoc d;
  const cd::NodeTypeRegistry &types = d.rt.ext<cd::NodeTypeRegistry>();
  const struct {
    const char *name;
    int inputs, outputs, params;
  } ops[] = {{"vec.make2", 2, 1, 0},      {"vec.make3", 3, 1, 0},     {"vec.split3", 1, 3, 0},  {"wall.rows", 1, 1, 1},
             {"series", 2, 1, 0},         {"series.each", 3, 1, 0},   {"attr.get", 1, 1, 1},    {"attr.set", 2, 1, 1},
             {"attr.join", 2, 1, 2},      {"column.math", 3, 1, 1},   {"column.floor", 1, 1, 0}, {"column.vec3", 3, 1, 0},
             {"column.compare", 3, 1, 1}, {"column.is", 2, 1, 0},     {"filter", 2, 2, 0},      {"random.pick", 3, 1, 2},
             {"choice.add", 3, 1, 0},     {"switch.coll", 3, 1, 0},   {"attr.remove", 2, 1, 1},  {"column.has_ref", 1, 1, 0},
             {"column_name.add", 2, 1, 0}};
  for (const auto &op : ops) {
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

cd::PropValue entry(std::vector<std::pair<const char *, cd::PropValue>> fields)
{
  litestl::util::Vector<cd::PropValue::Field> out;
  for (auto &f : fields) {
    out.append(cd::PropValue::Field{f.first, f.second});
  }
  return cd::PropValue::ofStruct(std::move(out));
}
cd::PropValue entries(std::vector<cd::PropValue> all)
{
  litestl::util::Vector<cd::PropValue> out;
  for (cd::PropValue &e : all) {
    out.append(std::move(e));
  }
  return cd::PropValue::ofList(std::move(out));
}

/* An opening in each bay of the walls on the street, and what it is. */
Recipe street()
{
  const auto name = [](const char *s) { return cd::PropValue::ofString(s); };
  const auto wall = [&](int key, const char *use, int bays) {
    return entry({{"key", cd::PropValue::ofInt(key)}, {"use", name(use)}, {"bays", cd::PropValue::ofInt(bays)}});
  };
  const auto choice = [&](const char *item, double weight) {
    return entry({{"item", name(item)}, {"weight", cd::PropValue::ofFloat(weight)}});
  };
  Recipe r("street");
  RecipeDef &d = r.def("street");
  d.in(1, "seed", "int", lit(7));
  d.out(2, "openings", "coll");
  d.out(3, "kinds", "column");
  d.out(4, "middle", "column");
  d.out(5, "on a wall", "column");
  d.out(6, "without wall", "coll");
  d.node(10, "wall.rows", {}, {{"items", entries({wall(4, "street", 3), wall(2, "party", 9), wall(1, "street", 0), wall(3, "street", 2)})}});
  d.node(11, "attr.get", {{"items", at(10, "items")}}, {{"name", name("use")}});
  d.node(12, "column.is", {{"a", at(11, "values")}, {"text", lit("street")}});
  d.node(13, "filter", {{"items", at(10, "items")}, {"flags", at(12, "flags")}});
  d.node(14, "attr.get", {{"items", at(13, "match")}}, {{"name", name("bays")}});
  d.node(15, "series.each", {{"parents", at(13, "match")}, {"first", lit(0)}, {"counts", at(14, "values")}});
  d.node(16, "attr.join", {{"items", at(15, "items")}, {"from", at(10, "items")}},
         {{"by", name("parent")}, {"prefix", name("wall_")}});
  d.node(17, "attr.get", {{"items", at(16, "items")}}, {{"name", name("number")}});
  d.node(18, "column.math", {{"a", at(17, "values")}, {"number", lit(0.5)}}, {{"op", name("add")}});
  d.node(19, "random.pick", {{"items", at(16, "items")}, {"seed", from_in(1)}},
         {{"name", name("kind")}, {"choices", entries({choice("window", 3), choice("door", 1), choice("never", 0)})}});
  d.result(2, at(16, "items"));
  d.result(3, at(19, "values"));
  d.result(4, at(18, "values"));
  d.node(20, "attr.get", {{"items", at(16, "items")}}, {{"name", name("parent")}});
  d.node(21, "column.has_ref", {{"a", at(20, "values")}});
  d.node(22, "column_name.add", {{"name", lit("wall_bays")}});
  d.node(23, "attr.remove", {{"items", at(16, "items")}, {"before", at(22, "items")}},
         {{"names", entries({entry({{"name", name("wall_key")}}), entry({{"name", name("parent")}})})}});
  d.result(5, at(21, "flags"));
  d.result(6, at(23, "items"));
  return r;
}

void test_street()
{
  WallDoc d;
  const Recipe recipe = street();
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
    const bool good = bridge.translate(root.h);
    if (!good) {
      fprintf(stderr, "%s\n", bridge.error().describe().c_str());
    }
    UT_CHECK(good);
    const dcc::ProcGraph &g = bridge.graph();
    const bool ran = good && proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, r);
    if (!ran) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
    }
    UT_CHECK(ran);
    return ran;
  };
  const auto column = [&](int output) {
    return cells_text(static_cast<const proc::ColumnValues &>(*r.outputs[output].object()).cells());
  };
  if (!run()) {
    return;
  }
  const proc::Collection &openings = static_cast<const proc::Collection &>(*r.outputs[0].object());
  UT_CHECK(is_text(names_text(openings), "number parent wall_bays wall_key wall_use"));
  UT_CHECK(is_text(cells_text(*openings.find("wall_key")), "int 4 4 4 3 3"));
  UT_CHECK(is_text(cells_text(*openings.find("wall_use")), "string street street street street street"));
  UT_CHECK(is_text(column(2), "float 0.5 1.5 2.5 0.5 1.5"));
  UT_CHECK(is_text(column(3), "bool true true true true true"));
  UT_CHECK(is_text(names_text(static_cast<const proc::Collection &>(*r.outputs[4].object())), "number wall_use"));
  /* some seed picks something else, and the one from before gives the same again */
  const std::string before = column(1);
  std::set<std::string> picks = {before};
  for (int seed = 8; seed < 20; seed++) {
    UT_CHECK(ok(root.def->setInterfaceDefault(1, cd::PropValue::ofInt(seed))) && run());
    UT_CHECK(r.stats.op_runs == 1);
    picks.insert(column(1));
  }
  UT_CHECK(picks.size() > 3 && picks.count("string never never never never never") == 0);
  UT_CHECK(ok(root.def->setInterfaceDefault(1, cd::PropValue::ofInt(7))) && run());
  UT_CHECK(r.stats.op_runs == 0 && column(1) == before);

  /* an op's own error comes back with the node's path */
  UT_CHECK(ok(root.def->setParam(cd::NodeId{17}, "name", cd::PropValue::ofString("place"))) && bridge.translate(root.h));
  const dcc::ProcGraph &g = bridge.graph();
  UT_CHECK(!proc::run(g.program, d.table, g.layout, g.values, state, cache, strict, r));
  UT_CHECK(r.error.node == 17 && std::string(r.error.describe().c_str()).find("attr.get: items has no column \"place\"; it has") !=
                                     std::string::npos);
}

} // namespace

int main()
{
  test_types();
  test_missing_type();
  test_street();
  return ut_test_end();
}
