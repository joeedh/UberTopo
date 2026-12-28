/* RunOptions::each_output on small graphs: an error ends only the outputs that need the value
 * (docs/plans/2026-12-28-failed-outputs.md, section 4). Random graphs are in test_proc_each_output_random.cc. */

#include "support/proc_each_output.h"
#include "support/row_bench.h"

#include <algorithm>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* A root with these nodes, and an output for each source: a type and what it is linked to. */
struct Out {
  const char *type;
  std::string from;
};
std::string root_text(const char *label, const std::string &nodes, const std::vector<Out> &outs)
{
  std::string heads, results;
  for (size_t i = 0; i < outs.size(); i++) {
    const std::string id = std::to_string(901 + int(i));
    heads += "  out " + id + " " + outs[i].type + " \"o\"\n";
    results += "  result " + id + " = " + outs[i].from + "\n";
  }
  return std::string("def ") + label + " root\n" + heads + nodes + results;
}
std::string sum_node(int id, const std::string &a, const char *op = "math.add")
{
  return "  node " + std::to_string(id) + " " + op + "\n    a = " + a + "\n    b = value\n";
}

/* Runs with the option. True if exactly the outputs in @p failed failed, all with @p message in their error, and each
 * output is the same as in a run of its own. */
bool only_these_fail(Bench &b, const std::vector<int> &failed, const std::string &message)
{
  b.options.each_output = true;
  b.cache.clear();
  const bool ok = b.attempt();
  std::string why = wrong_form(b.r, ok, b.program.defs[b.program.root].outs.size(), b.state);
  for (int i = 0; i < int(b.r.errors.size()) && why.empty(); i++) {
    const std::string got = b.r.errors[i].describe().c_str();
    const bool fails = b.r.errors[i].code != ErrorCode::None;
    const bool wanted = std::count(failed.begin(), failed.end(), i) > 0;
    if (fails != wanted || (fails && got.find(message) == std::string::npos)) {
      why = "output " + std::to_string(i) + ": " + (fails ? got : "no error");
    }
  }
  if (why.empty()) {
    Cache warm;
    EachCount count;
    why = compare_outputs(*b.table, runnable(b), b.state, b.options, warm, count);
  }
  if (!why.empty()) {
    fprintf(stderr, "%s\n  wanted: %s\n", why.c_str(), message.c_str());
  }
  return why.empty();
}

/* ---- A node that failed ---- */

/* 1 fails, and 2, 3 and 4 follow it one after the other. 5, 6 and 7 follow 2. 9 is another one. */
void test_middle()
{
  const std::string nodes = sum_node(1, "value", "math.div") + sum_node(2, "1 value") + sum_node(3, "2 value") +
                            sum_node(4, "3 value") + sum_node(5, "2 value") + sum_node(6, "5 value") +
                            sum_node(7, "6 value") + sum_node(9, "value");
  const std::string message = "d1/1 (instance 1): output value isn't a finite number";
  Bench b(graph_text(root_text("d1", nodes, {{"float", "4 value"}, {"float", "9 value"}, {"float", "3 value"},
                                             {"float", "2 value"}, {"float", "7 value"}, {"float", "6 value"},
                                             {"float", "5 value"}, {"float", "1 value"}, {"float", "4 value"}})));
  UT_CHECK(only_these_fail(b, {0, 2, 3, 4, 5, 6, 7, 8}, message));
  b.cache.clear();
  UT_CHECK(!b.attempt() && b.runs("math.div") == 1 && b.r.stats.op_runs == 2); /* the other one is 9 */
  /* 4, 3, 2 and 1, each once on the way down, then 9, and 7, 6 and 5. No step for a task that had failed. */
  UT_CHECK(b.r.stats.steps == 4 + 1 + 3);

  /* the failed node itself first: it may not be called again */
  b.use(graph_text(root_text("d1", nodes, {{"float", "1 value"}, {"float", "1 value"}, {"float", "2 value"}})));
  UT_CHECK(only_these_fail(b, {0, 1, 2}, message));
  b.cache.clear();
  UT_CHECK(!b.attempt() && b.runs("math.div") == 1);

  /* without the option it is as it was */
  b.options.each_output = false;
  UT_CHECK(b.fails(ErrorCode::NotFinite, message.c_str()) && b.r.errors.size() == 0);
}

/* Several outputs of a group, a second instance of it, and a group around it. */
void test_groups()
{
  const std::string inner = "def d1 group\n  in 101 float \"by\"\n  out 201 float \"far\"\n  out 202 float \"near\"\n"
                            "  out 203 float \"other\"\n  node 1 math.div\n    a = value\n    b = in 101\n" +
                            sum_node(2, "1 value") + sum_node(3, "in 101") +
                            "  result 201 = 2 value\n  result 202 = 1 value\n  result 203 = 3 value\n";
  const std::string outer = "def d2 group\n  out 201 float \"far\"\n  out 202 float \"near\"\n"
                            "  out 203 float \"other\"\n  node 5 group d1\n    101 = value\n  result 201 = 5 201\n  result 202 = 5 202\n"
                            "  result 203 = 5 203\n";
  const std::string nodes = "  node 10 group d2\n  node 11 group d2\n" + sum_node(12, "10 202");
  Bench b(graph_text(inner + outer +
                     root_text("d3", nodes, {{"float", "10 201"}, {"float", "10 203"}, {"float", "12 value"},
                                             {"float", "10 202"}, {"float", "11 203"}})));
  UT_CHECK(only_these_fail(b, {0, 2, 3}, "d1/1 (instance 10/5/1): "));
  b.cache.clear();
  UT_CHECK(!b.attempt() && b.runs("math.div") == 1);

  b.use(graph_text(inner + outer + root_text("d3", nodes, {{"float", "10 201"}, {"float", "11 201"}})));
  UT_CHECK(only_these_fail(b, {0, 1}, "d1/1 (instance 1"));
  UT_CHECK(view(b.r.errors[0].instance) == "10/5/1" && view(b.r.errors[1].instance) == "11/5/1");
}

/* A side that isn't chosen may fail. */
void test_switch()
{
  const std::string nodes = sum_node(1, "value", "math.div") + sum_node(2, "value") +
                            "  node 3 switch.float\n    choice = value\n    no = 1 value\n    yes = 2 value\n"
                            "  node 4 switch.float\n    choice = value\n    no = 2 value\n    yes = 1 value\n" +
                            sum_node(5, "3 value") + sum_node(6, "4 value");
  Bench b(graph_text(root_text(
      "d1", nodes, {{"float", "5 value"}, {"float", "6 value"}, {"float", "3 value"}, {"float", "4 value"}})));
  UT_CHECK(only_these_fail(b, {0, 2}, "d1/1 (instance 1): "));
  for (int node : {3, 4}) {
    b.set("d1", node, flag_value(true), ValueSlot::Kind::Input, 0);
  }
  UT_CHECK(only_these_fail(b, {1, 3}, "d1/1 (instance 1): "));
}

/* A group for each row: the second row divides by zero. */
void test_rows()
{
  DefMaker d1(row_table(), "d1");
  const std::string f = d1.add("row.number", {{"row", d1.in("row")}, {"name", "f"}});
  const std::string bad = d1.add("math.div", {{"a", number(1)}, {"b", f}});
  d1.out("float", d1.add("math.add", {{"a", bad}, {"b", number(1)}}));
  d1.out("float", d1.add("math.mul", {{"a", bad}, {"b", number(2)}}));
  d1.out("float", f);
  DefMaker root(row_table(), "d2");
  const std::string rows = add_rows(root, {{1, 1, "a"}, {2, 0, "b"}, {3, 3, "c"}});
  const std::vector<std::string> columns = root.group("d1", 3, {rows});
  root.out("coll", set_column(root, rows, "g", columns[0]));
  root.out("column", columns[2]);
  root.out("column", columns[1]);
  root.out("column", columns[0]);
  root.out("coll", rows);
  RowBench b({&d1, &root});
  UT_CHECK(only_these_fail(b, {0, 2, 3}, "for row 1 (key \"b\")): output value isn't a finite number"));
  b.cache.clear();
  UT_CHECK(!b.attempt() && b.runs("math.div") == 2); /* rows 0 and 1, once each */
  UT_CHECK(is_text(b.cells(1), "float 1 0 3"));
}

/* Only a caller that didn't call check() can have a cycle. */
void test_cycle()
{
  const std::string nodes = sum_node(1, "value") + sum_node(2, "1 value") + sum_node(3, "2 value") +
                            sum_node(4, "value");
  Bench b(graph_text(root_text(
      "d1", nodes, {{"float", "3 value"}, {"float", "4 value"}, {"float", "1 value"}, {"float", "2 value"}})));
  b.program.defs[0].nodes[0].inputs[0].source = Source::node(2, 0);
  b.options.each_output = true;
  const bool ok = b.attempt();
  UT_CHECK(wrong_form(b.r, ok, 4, b.state).empty() && !ok);
  UT_CHECK(b.r.errors[1].code == ErrorCode::None && !b.r.outputs[1].is_none());
  for (int i : {0, 2, 3}) {
    UT_CHECK(b.r.errors[i].code == ErrorCode::Cycle && view(b.r.errors[i].message) == "a value needs itself");
  }
}

/* ---- Limits ---- */

/* The outputs of @p b in every order: with the option all have the error @p message, or if @p needs isn't -1 only the
 * output that is that one in the first order. */
bool in_all_orders(const Bench &b, ErrorCode code, const char *message, int needs = -1)
{
  std::vector<int> order;
  const Definition &from = b.program.defs[b.program.root];
  for (size_t i = 0; i < from.outs.size(); i++) {
    order.push_back(int(i));
  }
  do {
    Bench now = b;
    now.options.each_output = true;
    Definition &root = now.program.defs[now.program.root];
    for (size_t i = 0; i < order.size(); i++) {
      root.outs[i].type = from.outs[order[i]].type;
      root.results[i].source = from.results[order[i]].source;
    }
    const bool ok = now.attempt();
    std::string why = ok ? "no error" : wrong_form(now.r, ok, order.size(), b.state);
    for (size_t i = 0; i < order.size() && why.empty(); i++) {
      const Error &e = now.r.errors[i];
      const bool fails = needs < 0 || order[i] == needs;
      if (fails ? e.code != code || std::string(e.describe().c_str()).find(message) == std::string::npos :
                  e.code != ErrorCode::None) {
        why = "place " + std::to_string(i) + ", output " + std::to_string(order[i]) + ": " + e.describe().c_str();
      }
      else if (needs < 0 && !same_error(e, now.r.error)) {
        why = "the outputs have different errors";
      }
    }
    if (!why.empty()) {
      fprintf(stderr, "%s\n  wanted: %s\n", why.c_str(), message);
      return false;
    }
  } while (std::next_permutation(order.begin(), order.end()));
  return true;
}

/* Whether the output @p output alone is within the limits. */
bool fits_alone(const Bench &b, int output)
{
  const Runnable g = without_writes(*b.table, runnable(b), output);
  Cache cache;
  RunResult r;
  return run(g.program, *b.table, g.layout, g.values, b.state, cache, b.options, r);
}

/* A small body, a large one made in twelve steps, which goes through three feedback reads, and a number that fails. */
Bench small_and_large()
{
  std::string nodes = "  node 1 t.box\n    a = value\n  node 2 math.div\n    a = value\n    b = value\n"
                      "  node 10 t.box\n    a = value\n";
  for (int i = 11; i <= 20; i++) {
    nodes += "  node " + std::to_string(i) + " t.move\n    a = " + std::to_string(i - 1) + " out\n    b = none\n";
  }
  for (int i = 21; i <= 23; i++) {
    nodes += "  node " + std::to_string(i) + " feedback.read.body\n    initial = " + std::to_string(i - 1) +
             (i == 21 ? " out\n" : " value\n");
  }
  for (int i = 24; i <= 26; i++) {
    const std::string read = std::to_string(i - 3);
    nodes += "  node " + std::to_string(i) + " feedback.write.body\n    pair = " + read + " pair\n    value = " + read +
             " value\n";
  }
  Bench b(graph_text(root_text("d1", nodes, {{"body", "1 out"}, {"body", "23 value"}, {"float", "2 value"}})));
  b.set("d1", 10, whole(3));
  return b;
}

void test_limits()
{
  const Bench b = small_and_large();
  UT_CHECK(in_all_orders(b, ErrorCode::NotFinite, "d1/2", 2)); /* no limit is reached */

  const auto fails_all = [](const Bench &now, const char *message) {
    return fits_alone(now, 0) && !fits_alone(now, 1) && in_all_orders(now, ErrorCode::TooLarge, message);
  };
  Bench now = b;
  now.options.limits.max_steps = 6;
  UT_CHECK(fails_all(now, "the run takes too many steps"));
  now = b;
  now.options.limits.max_op_runs = 4;
  UT_CHECK(fails_all(now, "the run calls too many ops"));
  now = b;
  now.options.limits.max_state = 2;
  UT_CHECK(fails_all(now, "the run keeps too much state"));
  now = b;
  const auto bytes_of = [&](int output) {
    const Runnable g = without_writes(*b.table, runnable(b), output);
    Cache cache;
    RunResult r;
    UT_CHECK(run(g.program, *b.table, g.layout, g.values, b.state, cache, b.options, r));
    return r.stats.given_bytes + r.stats.result_bytes + r.stats.renamed_bytes;
  };
  now.options.limits.max_bytes = (bytes_of(0) + bytes_of(1)) / 2;
  UT_CHECK(fails_all(now, "the values of the run take too many bytes"));

  /* what the cache has costs no call */
  now = b;
  now.options.limits.max_op_runs = 4;
  RunResult r;
  UT_CHECK(!run(b.program, *b.table, b.layout, b.values, b.state, now.cache, b.options, r));
  UT_CHECK(in_all_orders(now, ErrorCode::NotFinite, "d1/2", 2));
}

/* The frames of the rows count before the first of them runs. */
void test_limit_of_rows()
{
  DefMaker d1(row_table(), "d1");
  d1.out("int", d1.add("row.seed", {{"row", d1.in("row")}, {"seed", whole(1)}, {"name", "s"}}));
  DefMaker root(row_table(), "d2");
  root.out("float", root.add("math.add", {{"a", number(1)}, {"b", number(1)}}));
  root.out("column", root.group("d1", 1, {root.add("series", {{"first", whole(0)}, {"count", whole(3000)}})})[0]);
  RowBench b({&d1, &root});
  b.options.limits.max_steps = 2900;
  UT_CHECK(fits_alone(b, 0) &&
           in_all_orders(b, ErrorCode::TooLarge, "d2/3 (instance 3): the run takes too many steps"));
}

/* The bytes of a grid that comes from outside. */
void test_limit_of_grids()
{
  OpTable table = element_table().table;
  string why;
  TypeDef def;
  def.name = "samples";
  def.kind = TypeKind::Grid;
  const TypeId samples = table.add_type(def, why);
  OpDef op = make_op("grid.rows", 1, {}, {{"rows", kInt}}, {{"heights", samples, false, Value()}});
  op.fn = [](OpCall &c) { c.give(0, whole(c.grid(0).rows())); };
  UT_CHECK(table.add_op(op, why) >= 0);

  Vector<double, 1> numbers;
  numbers.resize(100 * 100);
  const GridPtr grid = Grid::make(100, 100, std::move(numbers), why);
  MemoryData data;
  data.add(grid);
  Bench b;
  b.table = &table;
  b.use(graph_text(
      root_text("d1", sum_node(1, "value") + "  node 2 grid.rows\n", {{"float", "1 value"}, {"int", "2 rows"}})));
  Value name;
  name.grid = GridName{grid->hash(), 100, 100};
  b.set("d1", 2, name);
  b.options.data = &data;
  UT_CHECK(fits_alone(b, 1));
  b.options.limits.max_bytes = 50'000;
  UT_CHECK(fits_alone(b, 0) &&
           in_all_orders(b, ErrorCode::TooLarge, "d1/2 (instance 2): the values of the run take too many bytes"));
}

/* Limits of one value, and others with the code TooLarge. */
void test_limits_of_a_value()
{
  const std::string nodes = "  node 1 t.box\n    a = value\n  node 2 t.box\n    a = value\n"
                            "  node 3 t.merge\n    a = 1 out\n    b = 2 out\n";
  Bench b(graph_text(root_text("d1", nodes, {{"body", "1 out"}, {"body", "3 out"}, {"body", "2 out"}})));
  b.options.limits.max_ids = 2;
  UT_CHECK(in_all_orders(b, ErrorCode::Ids, "d1/3 (instance 3): ", 1));

  const std::string inner = "def d1 group\n  out 201 float \"out\"\n" + sum_node(1, "value") +
                            "  result 201 = 1 value\n";
  const std::string outer = "def d2 group\n  out 201 float \"out\"\n  node 1 group d1\n  result 201 = 1 201\n";
  Bench deep(graph_text(inner + outer + root_text("d3", "  node 1 group d1\n  node 2 group d2\n",
                                                  {{"float", "1 201"}, {"float", "2 201"}})));
  deep.options.limits.max_depth = 1;
  UT_CHECK(in_all_orders(deep, ErrorCode::TooLarge, "groups are nested too deeply", 1));
}

/* ---- Errors before the first output ---- */

void test_before_the_outputs()
{
  const auto all_fail = [](Bench &b, ErrorCode code, const char *part) {
    const size_t entries = b.cache.size();
    b.options.each_output = true;
    const bool ok = b.attempt();
    const std::string why = wrong_form(b.r, ok, 2, b.state);
    if (!why.empty() || b.r.errors.size() != 2) {
      fprintf(stderr, "%s\n", why.c_str());
      return false;
    }
    return !ok && same_error(b.r.errors[1], b.r.error) && b.r.error.code == code && b.cache.size() == entries &&
           std::string(b.r.error.describe().c_str()).find(part) != std::string::npos;
  };
  const std::string two = root_text("d1", sum_node(1, "value") + "  node 2 t.box\n    a = value\n",
                                    {{"float", "1 value"}, {"body", "2 out"}});
  Bench b(graph_text(two));
  b.options.tier = RunTier::Strict;
  UT_CHECK(all_fail(b, ErrorCode::NotStrict, "t.box isn't exact"));
  b.options.tier = RunTier::Fast;
  b.options.limits.max_bytes = 1;
  UT_CHECK(all_fail(b, ErrorCode::TooLarge, "too many bytes"));

  const std::string script = "def d1 script\n  in 1 float \"a\"\n  out 2 float \"b\"\n  text \"b = a * 2;\"\n";
  Bench s(graph_text(script + root_text("d2", sum_node(1, "value") + "  node 2 group d1\n    1 = value\n",
                                        {{"float", "1 value"}, {"float", "2 2"}}),
                     {"math.mul"}));
  s.program.defs[0].script = "b = c;"; /* check() would refuse it */
  UT_CHECK(all_fail(s, ErrorCode::Script, "d1: script line 1"));
}

/* ---- Feedback ---- */

/* The value for the next run is 1 divided by what node 4 gets. */
void test_writes()
{
  const std::string nodes = "  node 1 feedback.read.float\n    initial = value\n"
                            "  node 2 feedback.write.float\n    pair = 1 pair\n    value = 4 value\n"
                            "  node 3 math.add\n    a = 1 value\n    b = value\n"
                            "  node 4 math.div\n    a = value\n    b = value\n" +
                            sum_node(5, "4 value");
  const std::vector<Out> outs = {{"float", "3 value"}, {"float", "1 value"}};
  Bench b(graph_text(root_text("d1", nodes, outs)));
  b.set("d1", 4, number(1), ValueSlot::Kind::Input, 0);
  b.set("d1", 4, number(4), ValueSlot::Kind::Input, 1);
  b.run_ok();
  UT_CHECK(b.state.entries.size() == 1 && b.state.entries[0].value.value().f[0] == 0.25);

  /* a write that would work: the state is still the one that was given */
  b.set("d1", 4, number(2), ValueSlot::Kind::Input, 1);
  UT_CHECK(only_these_fail(b, {}, ""));
  b.cache.clear();
  UT_CHECK(b.attempt() && b.runs("math.div") == 0 && b.r.outputs[0].value().f[0] == 0.25 && b.r.stats.state_reads == 1);

  /* one that fails */
  b.set("d1", 4, number(0), ValueSlot::Kind::Input, 1);
  UT_CHECK(only_these_fail(b, {}, ""));
  b.options.each_output = false;
  UT_CHECK(b.fails(ErrorCode::NotFinite, "d1/4 (instance 4): "));
  UT_CHECK(hash_state(b.r.state) == hash_state(b.state) && b.r.errors.size() == 0);

  /* state that the graph has no use for: not taken over, and not dropped */
  Bench other(graph_text(root_text("d1", sum_node(1, "value"), {{"float", "1 value"}})));
  other.state = b.state;
  UT_CHECK(only_these_fail(other, {}, ""));

  /* an output needs the same node as the write */
  std::vector<Out> more = outs;
  more.push_back({"float", "5 value"});
  Bench both(graph_text(root_text("d1", nodes, more)));
  UT_CHECK(only_these_fail(both, {2}, "d1/4 (instance 4): "));
}

} // namespace

int main()
{
  test_middle();
  test_groups();
  test_switch();
  test_rows();
  test_cycle();
  test_limits();
  test_limit_of_rows();
  test_limit_of_grids();
  test_limits_of_a_value();
  test_before_the_outputs();
  test_writes();
  return ut_test_end();
}
