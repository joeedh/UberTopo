#pragma once

/* The facade of docs/plans/2026-12-23-evaluator-core/proof.md made in a document, node by node and without
 * reading any file. A node's id is 100 and its number in the plan's tables. */

#include "proc_author.h"

#include "../support/proc_facade.h"

#include "ubertopo/dcc/proc/payload.h"

namespace {

using ubertopo::test::kFacades;

struct Wall {
  int key = 0;
  const char *use = "street";
  double width = 0;
  int storeys = 0;
};

inline cd::PropValue text_value(const char *s)
{
  return cd::PropValue::ofString(s);
}

/* A list from one struct for each entry. */
template <typename T, typename Fields> cd::PropValue list_of(const std::vector<T> &entries, Fields fields_of)
{
  litestl::util::Vector<cd::PropValue> out;
  for (const T &e : entries) {
    litestl::util::Vector<cd::PropValue::Field> fields;
    for (const cd::PropValue::Field &f : std::vector<cd::PropValue::Field>(fields_of(e))) {
      fields.append(f);
    }
    out.append(cd::PropValue::ofStruct(std::move(fields)));
  }
  return cd::PropValue::ofList(std::move(out));
}
inline cd::PropValue wall_list(const std::vector<Wall> &walls)
{
  return list_of(walls, [](const Wall &w) {
    return std::vector<cd::PropValue::Field>{{"key", cd::PropValue::ofInt(w.key)},
                                             {"use", text_value(w.use)},
                                             {"width", cd::PropValue::ofFloat(w.width)},
                                             {"storeys", cd::PropValue::ofInt(w.storeys)}};
  });
}
inline std::vector<Wall> plan_walls()
{
  return {{1, "street", 10, 2}, {2, "party", 8, 2}, {3, "street", 1.2, 3}, {4, "street", 6.8, 1}};
}

inline Recipe facade_recipe(const std::vector<Wall> &walls = plan_walls())
{
  Recipe r("root");

  RecipeDef &grid = r.def("layout.grid");
  grid.in(1, "walls", "coll");
  grid.in(2, "module", "float");
  grid.in(3, "margin", "float");
  grid.in(4, "storey", "float");
  grid.in(5, "sill", "float");
  grid.out(6, "openings", "coll");
  /* the output of the node in row n of the table */
  const auto values = [](int row) { return at(100 + row, "values"); };
  const auto items = [](int row) { return at(100 + row, "items"); };
  const auto math = [&](int row, const char *op, const Arg &a, const char *input, const Arg &b) {
    grid.node(100 + row, "column.math", {{"a", a}, {input, b}}, {{"op", text_value(op)}});
  };
  const auto get = [&](int row, const Arg &from, const char *name) {
    grid.node(100 + row, "attr.get", {{"items", from}}, {{"name", text_value(name)}});
  };
  const auto set = [&](int row, int to, int column, const char *name) {
    const Arg target = to ? items(to) : from_in(1);
    grid.node(100 + row, "attr.set", {{"items", target}, {"values", values(column)}}, {{"name", text_value(name)}});
  };
  const auto each = [&](int row, int parents, int counts) {
    grid.node(100 + row, "series.each", {{"parents", items(parents)}, {"first", lit(0)}, {"counts", values(counts)}});
  };
  const auto join = [&](int row, int to, int from, const char *prefix) {
    grid.node(100 + row, "attr.join", {{"items", items(to)}, {"from", items(from)}},
              {{"by", text_value("parent")}, {"prefix", text_value(prefix)}});
  };
  grid.node(101, "math.mul", {{"a", from_in(3)}, {"b", lit(-2.0)}});
  get(2, from_in(1), "width");
  math(3, "add", values(2), "number", at(101, "value"));
  math(4, "div", values(3), "number", from_in(2));
  math(5, "add", values(4), "number", lit(0.000001));
  math(6, "max", values(5), "number", lit(0.0));
  grid.node(107, "column.floor", {{"a", values(6)}});
  set(8, 0, 7, "bays");
  set(9, 8, 3, "usable");
  each(10, 9, 7);
  join(11, 10, 9, "wall_");
  get(12, items(11), "wall_usable");
  get(13, items(11), "wall_bays");
  math(14, "div", values(12), "b", values(13));
  get(15, items(11), "number");
  math(16, "add", values(15), "number", lit(0.5));
  math(17, "mul", values(16), "b", values(14));
  math(18, "add", values(17), "number", from_in(3));
  set(19, 11, 18, "x");
  get(20, items(19), "wall_storeys");
  each(21, 19, 20);
  join(22, 21, 19, "bay_");
  get(23, items(22), "number");
  math(24, "mul", values(23), "number", from_in(4));
  math(25, "add", values(24), "number", from_in(5));
  set(26, 22, 25, "z");
  grid.result(6, items(26));

  RecipeDef &facade = r.def("facade");
  facade.in(1, "seed", "int");
  facade.in(2, "level", "int");
  facade.out(3, "records", "coll");
  facade.node(101, "wall.rows", {}, {{"items", wall_list(walls)}});
  facade.node(102, "attr.get", {{"items", items(1)}}, {{"name", text_value("use")}});
  facade.node(103, "column.is", {{"a", values(2)}, {"text", lit("street")}});
  facade.node(104, "filter", {{"items", items(1)}, {"flags", at(103, "flags")}});
  facade.group(105, "layout.grid", {{key(1), at(104, "match")}, {key(2), lit(3.0)}, {key(3), lit(0.5)},
                                    {key(4), lit(3.0)}, {key(5), lit(0.9)}});
  const std::vector<std::pair<const char *, double>> windows = {{"plain", 5}, {"tall", 3}, {"bay", 1}};
  facade.node(106, "random.pick", {{"items", at(105, 6)}, {"seed", from_in(1)}},
              {{"name", text_value("window")}, {"choices", list_of(windows, [](const auto &w) {
                  return std::vector<cd::PropValue::Field>{{"item", text_value(w.first)},
                                                           {"weight", cd::PropValue::ofFloat(w.second)}};
                })}});
  facade.node(107, "attr.set", {{"items", at(105, 6)}, {"values", values(6)}}, {{"name", text_value("window")}});
  facade.node(108, "math.compare", {{"a", from_in(2)}, {"b", lit(0.0)}}, {{"op", text_value("greater")}});
  facade.node(109, "switch.coll", {{"choice", at(108, "flag")}, {"no", at(104, "match")}, {"yes", items(7)}});
  facade.result(3, at(109, "value"));

  /* these two are only there for the depth */
  const char *const wrappers[][2] = {{"floor", "facade"}, {"tower", "floor"}};
  for (const auto &w : wrappers) {
    RecipeDef &d = r.def(w[0]);
    d.in(1, "seed", "int");
    d.in(2, "level", "int");
    d.out(3, "records", "coll");
    d.group(101, w[1], {{key(1), from_in(1)}, {key(2), from_in(2)}});
    d.result(3, at(101, 3));
  }

  RecipeDef &root = r.def("root");
  root.in(1, "seed", "int", lit(1));
  root.in(2, "level", "int", lit(1));
  for (int i = 0; i < kFacades; i++) {
    const char *const name = ubertopo::test::kFacadeNames[i];
    root.out(3 + i, name, "coll");
    root.group(101 + i, name, {{key(1), from_in(1)}, {key(2), from_in(2)}});
    root.result(3 + i, at(101 + i, 3));
  }
  return r;
}

/* The facade in a document. */
struct FacadeDoc : Doc {
  Recipe recipe;
  Author author{*this, recipe};
  Graph root;

  explicit FacadeDoc(const std::vector<Wall> &walls = plan_walls(), uint64_t seed = 0)
      : Doc(ubertopo::test::make_facade_table(), dcc::ProcSnapshots(), register_types), recipe(facade_recipe(walls)),
        root(author.build(seed))
  {
  }
  static cd::Status register_types(cd::Runtime &rt)
  {
    return dcc::add_proc_payloads<"coll", "column", "choice", "column_name", "wall">(rt);
  }
  void set_level(int level)
  {
    UT_CHECK(ok(root.def->setInterfaceDefault(2, cd::PropValue::ofInt(level))));
  }
};

} // namespace
