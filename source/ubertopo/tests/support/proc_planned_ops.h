#pragma once

/* The ops of plan 8 that aren't built yet, as docs/plans/2026-12-27-vegetation-stand/ops.md has them, so that graphs
 * with them can be read, checked and written. They are only in the tables of tests: every run of one fails.
 *
 * **When an op is built,** its declaration here is compared with it (add_planned_ops()), and a graph gets the real one.
 * Correct whichever of the two is wrong, and then delete the declaration. When the last one is gone, this file goes too,
 * and its users take product_table(). */

#include "op_lines.h"
#include "proc_building_proof.h"

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/path/path.h"
#include "ubertopo/shape/profile/profile.h"

namespace ubertopo::test {

/** What the test says of the declarations. */
struct PlannedOps {
  /** A line for each op or type that is built and differs from its declaration. */
  std::string differences;
  /** Those that are built as they are declared, so that the declaration can go. */
  std::vector<std::string> built;
  /** Those that a run fails with. */
  std::vector<std::string> missing;
};

inline void planned_op_fails(OpCall &call)
{
  call.fail(op_says(call) + "isn't built yet");
}

/** The entries of `column.by_text`. */
inline ListDef planned_text_numbers()
{
  ListDef def;
  def.name = "text_number";
  def.fields.append(FieldDef{"text", kString, Value()});
  def.fields.append(FieldDef{"number", kFloat, Value()});
  def.key = "text";
  return def;
}

/** The types have to be in @p t. */
inline std::vector<OpDef> planned_ops(const OpTable &t)
{
  const auto type = [&](const char *name) {
    const TypeId id = t.find_type(name);
    UT_CHECK(id >= 0);
    return id;
  };
  const TypeId coll = type(kCollType), column = type(kColumnType), names = type(kColumnNameType);
  const TypeId profile = type(shape::kProfileType), curve = type(shape::kCurveType);
  const TypeId corridor = type(road::kCorridorType), numbers = type("text_number");

  const auto in = [](const char *name, TypeId of, Value value = Value()) {
    return InputDef{name, of, false, std::move(value)};
  };
  const auto optional = [](const char *name, TypeId of) { return InputDef{name, of, true, Value()}; };
  const auto real = [](double v) {
    Value value;
    value.type = kFloat;
    value.f[0] = v;
    return value;
  };
  Value one;
  one.type = kInt;
  one.i = 1;
  Value crown;
  crown.type = kString;
  crown.s = "crown";
  const ParamDef name{"name", kString, true, Value()};

  std::vector<OpDef> ops;
  const auto add = [&](const char *op_name, Vector<InputDef> inputs, Vector<OutputDef> outputs,
                       Vector<ParamDef> params = {}) {
    OpDef op;
    op.name = op_name;
    op.inputs = std::move(inputs);
    op.outputs = std::move(outputs);
    op.params = std::move(params);
    op.fn = planned_op_fails;
    op.tier = OpTier::Exact;
    ops.push_back(std::move(op));
  };
  /* stage 5 of the plan */
  add("sample.lattice", {in("area", profile), in("spacing", kFloat), in("seed", kInt)}, {{"items", coll}});
  add("field.noise", {in("points", coll), in("seed", kInt), in("size", kFloat), in("octaves", kInt, one)},
      {{"values", column}});
  add("random.value", {in("items", coll), in("seed", kInt), in("from", kFloat), in("to", kFloat, real(1))},
      {{"values", column}}, {name});
  add("random.direction", {in("items", coll), in("seed", kInt)}, {{"values", column}}, {name});
  add("column.by_text", {in("keys", column), optional("before", numbers)}, {{"values", column}},
      {{"numbers", numbers, false, Value()}});
  add("profile.area", {in("profile", profile)}, {{"area", kFloat}});
  /* stage 6 */
  add("prune.spacing",
      {in("items", coll), in("radius", kFloat, real(1)), optional("radii", column), optional("priority", column),
       in("seed", kInt)},
      {{"match", coll}, {"rest", coll}});
  /* stage 7 */
  add("query.inside", {in("points", coll), in("area", profile)}, {{"flags", column}});
  add("query.distance",
      {in("points", coll), optional("curve", curve), optional("area", profile), optional("places", coll),
       in("farthest", kFloat, real(50))},
      {{"values", column}});
  add("corridor.clearance", {in("points", coll), in("corridor", corridor), in("farthest", kFloat, real(50))},
      {{"values", column}});
  /* stage 8 */
  add("aggregate", {in("items", coll), optional("before", names)}, {{"items", coll}},
      {{"by", kString, true, Value()}, {"columns", names, false, Value()}});
  add("stand.measure", {in("items", coll), in("crown", kString, crown)}, {{"items", coll}});
  add("stand.layers",
      {in("items", coll), in("area", kFloat), in("layer", kFloat, real(1)), in("leaf_density", kFloat),
       optional("leaf_densities", column), in("crown", kString, crown)},
      {{"items", coll}});
  return ops;
}

/** Adds the declared op to @p table if it isn't there, and compares the two if it is. */
inline void add_planned_op(OpTable &table, const OpDef &op, PlannedOps &out)
{
  const std::string name = op.name.c_str();
  const int at = table.find_op(view(op.name));
  if (at < 0) {
    string why;
    if (table.add_op(op, why) < 0) {
      out.differences += name + " can't be added: " + why.c_str() + "\n";
    }
    out.missing.push_back(name);
    return;
  }
  const std::string declared = op_line(table, op), built = op_line(table, *table.op(at));
  if (declared != built) {
    out.differences += "declared: " + declared + "\nbuilt:    " + built + "\n";
    return;
  }
  out.built.push_back(name);
}

inline PlannedOps add_planned_ops(OpTable &table)
{
  PlannedOps out;
  OpTable alone;
  string why;
  const TypeId declared = alone.add_list(planned_text_numbers(), why), built = table.find_type("text_number");
  UT_CHECK(declared >= 0);
  if (built < 0) {
    UT_CHECK(table.add_list(planned_text_numbers(), why) >= 0);
    out.missing.push_back("type text_number");
  }
  else if (type_line(alone, declared) != type_line(table, built)) {
    out.differences += "declared: " + type_line(alone, declared) + "\nbuilt:    " + type_line(table, built) + "\n";
  }
  else {
    out.built.push_back("type text_number");
  }
  for (const OpDef &op : planned_ops(table)) {
    add_planned_op(table, op, out);
  }
  return out;
}

/** product_table() with the ops that it doesn't have yet. */
inline const OpTable &table_with_planned_ops()
{
  static const OpTable table = [] {
    OpTable t = make_product_table();
    add_planned_ops(t);
    return t;
  }();
  return table;
}

} // namespace ubertopo::test
