/* proc/: `switch`, feedback behind one, math.compare, and strict runs
 * (docs/plans/2026-12-23-evaluator-core/runner.md). */

#include "support/proc_bench.h"

#include "ubertopo/proc/nodes/columns/compare.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

using Kind = ValueSlot::Kind;

/* ---- The table: proc_elements.h's, and ops that count ---- */

static int fails_called = 0, marks_called = 0;

static const OpTable &switch_table()
{
  static const OpTable table = [] {
    OpTable t = element_table().table;
    string why;
    UT_CHECK(add_compare_op(t, why));
    OpDef fail = make_op("w.fail", 1, {}, {{"value", kFloat}});
    fail.fn = [](OpCall &c) {
      fails_called++;
      c.fail("it always does");
    };
    OpDef mark = make_op("w.mark", 1, {input("x", kFloat)}, {{"value", kFloat}});
    mark.fn = [](OpCall &c) {
      marks_called++;
      c.give_number(0, c.number(0) + 1);
    };
    OpDef blame = make_op("w.blame", 1, {input("x", kFloat)}, {{"value", kFloat}});
    blame.fn = [](OpCall &c) { c.fail("a bad value", 0); };
    UT_CHECK(t.add_op(fail, why) >= 0 && t.add_op(mark, why) >= 0 && t.add_op(blame, why) >= 0);
    return t;
  }();
  return table;
}

struct SwitchBench : Bench {
  explicit SwitchBench(const std::string &defs)
  {
    table = &switch_table();
    use(graph_text(defs));
  }
  void choose(int input, bool yes)
  {
    values.inputs[input].b = yes;
  }
  double n(int i) const
  {
    return r.outputs[i].value().f[0];
  }
};

static ErrorCode refusal(const std::string &defs, int64_t node)
{
  const Loaded g = load(graph_text(defs), switch_table());
  if (g.ok || g.error.node != node) {
    fprintf(stderr, "%s\n", g.error.describe().c_str());
    UT_CHECK(false);
  }
  return g.error.code;
}

/* ---- What runs ---- */

static void test_other_side()
{
  SwitchBench b(R"(def d1 root
  in 101 bool "choice"
  out 201 float "value"
  node 1 math.add
    a = value
    b = value
  node 2 w.fail
  node 3 w.mark
    x = 2 value
  node 4 w.mark
    x = value
  node 5 math.add
    a = 3 value
    b = 4 value
  node 10 switch.float
    choice = in 101
    no = 1 value
    yes = 5 value
  result 201 = 10 value
)");
  b.set("d1", 1, number(4), Kind::Input, 0);
  b.run_ok();
  UT_CHECK(b.n(0) == 4 && b.r.stats.op_runs == 1 && fails_called == 0 && marks_called == 0);
  b.choose(0, true);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "d1/2 (instance 2): it always does"));
  UT_CHECK(fails_called == 1);
}

static void test_change_and_back()
{
  SwitchBench b(R"(def d1 root
  in 101 bool "choice"
  out 201 float "value"
  node 1 math.add
    a = value
    b = value
  node 2 math.mul
    a = value
    b = value
  node 10 switch.float
    choice = in 101
    no = 1 value
    yes = 2 value
  node 11 math.sub
    a = 10 value
    b = value
  result 201 = 11 value
)");
  b.set("d1", 1, number(4), Kind::Input, 0);
  b.set("d1", 2, number(5), Kind::Input, 0);
  b.set("d1", 2, number(6), Kind::Input, 1);
  b.run_ok();
  UT_CHECK(b.n(0) == 4 && b.r.stats.op_runs == 2 && b.runs("math.mul") == 0 && b.hits("math.mul") == 0);
  b.choose(0, true);
  b.run_ok();
  UT_CHECK(b.n(0) == 30 && b.r.stats.op_runs == 2 && b.runs("math.add") == 0 && b.hits("math.add") == 0);
  for (bool yes : {false, true, false}) {
    b.choose(0, yes);
    b.run_ok();
    UT_CHECK(b.n(0) == (yes ? 30 : 4) && b.r.stats.op_runs == 0 && b.r.stats.cache_hits == 2);
  }
  UT_CHECK(b.runs("switch.float") == 0 && b.hits("switch.float") == 0); /* it is no result of its own */

  /* both sides give the same, so what follows is found */
  b.set("d1", 1, number(30), Kind::Input, 0);
  b.run_ok();
  UT_CHECK(b.n(0) == 30 && b.r.stats.op_runs == 1 && b.runs("math.sub") == 0);
}

/* Each input of the switch is a link or a literal, and another node's literals come after it. */
static void test_literals()
{
  for (int linked = 0; linked < 8; linked++) {
    auto source = [&](int input, const char *link) { return linked >> input & 1 ? link : "value"; };
    SwitchBench b(std::string(R"(def d1 root
  out 201 float "value"
  out 202 float "literal"
  node 1 t.odd
    a = value
  node 2 math.add
    a = value
    b = value
  node 3 math.add
    a = value
    b = value
  node 10 switch.float
    choice = )") + source(0, "1 out") +
                  "\n    no = " + source(1, "2 value") + "\n    yes = " + source(2, "3 value") + R"(
  node 11 math.add
    a = 10 value
    b = value
  result 201 = 11 value
  result 202 = value
)");
    for (Value &v : b.values.defs[b.program.root]) {
      v.f[0] = 1000; /* what nothing may read by mistake */
    }
    b.set("d1", 2, number(3), Kind::Input, 0);
    b.set("d1", 2, number(0), Kind::Input, 1);
    b.set("d1", 3, number(7), Kind::Input, 0);
    b.set("d1", 3, number(0), Kind::Input, 1);
    b.set("d1", 11, number(0.5), Kind::Input, 1);
    if (!(linked & 2)) {
      b.set("d1", 10, number(3), Kind::Input, 1);
    }
    if (!(linked & 4)) {
      b.set("d1", 10, number(7), Kind::Input, 2);
    }
    for (bool yes : {true, false}) {
      Value choice;
      choice.b = yes;
      if (linked & 1) {
        b.set("d1", 1, number(yes ? 1 : 2), Kind::Input, 0);
      }
      else {
        b.set("d1", 10, choice, Kind::Input, 0);
      }
      b.run_ok();
      UT_CHECK(b.n(0) == (yes ? 7.5 : 3.5) && b.n(1) == 1000);
    }
  }
}

/* An int on a float side, and a switch whose value goes to an int. */
static void test_conversion()
{
  SwitchBench b(R"(def d1 root
  in 101 bool "choice"
  in 102 int "whole"
  in 103 float "number"
  out 201 int "value"
  node 10 switch.float
    choice = in 101
    no = in 102
    yes = in 103
  result 201 = 10 value
)");
  b.values.inputs[1].i = 7;
  b.values.inputs[2].f[0] = 2.75;
  b.run_ok();
  UT_CHECK(b.r.outputs[0].type() == kInt && b.r.outputs[0].value().i == 7);
  b.choose(0, true);
  b.run_ok();
  UT_CHECK(b.r.outputs[0].value().i == 2);
}

/* Three levels of detail: two comparisons of a number, and a chain of two switches. */
static void test_three_choices()
{
  SwitchBench b(R"(def d1 root
  in 101 int "level"
  out 201 float "value"
  node 1 math.compare
    param op equal
    a = in 101
    b = value
  node 2 math.compare
    param op greater
    a = in 101
    b = value
  node 3 math.add
    a = value
    b = value
  node 4 math.sub
    a = value
    b = value
  node 5 math.mul
    a = value
    b = value
  node 10 switch.float
    choice = 1 flag
    no = 3 value
    yes = 4 value
  node 11 switch.float
    choice = 2 flag
    no = 10 value
    yes = 5 value
  result 201 = 11 value
)");
  b.set("d1", 1, number(1), Kind::Input, 1);
  b.set("d1", 2, number(1), Kind::Input, 1);
  b.set("d1", 3, number(10), Kind::Input, 0);
  b.set("d1", 4, number(20), Kind::Input, 0);
  b.set("d1", 5, number(5), Kind::Input, 0);
  b.set("d1", 5, number(6), Kind::Input, 1);
  const char *const ops[] = {"math.add", "math.sub", "math.mul"};
  const double want[] = {10, 20, 30};
  for (int level = 0; level < 3; level++) {
    b.values.inputs[0].i = level;
    b.run_ok();
    UT_CHECK(b.n(0) == want[level]);
    for (int i = 0; i < 3; i++) {
      UT_CHECK(b.runs(ops[i]) + b.hits(ops[i]) == (i == level));
    }
    /* the second comparison is always asked, the first one only if it matters */
    UT_CHECK(b.runs("math.compare") + b.hits("math.compare") == (level == 2 ? 1 : 2));
  }
}

/* The value keeps its ids and their levels, in the root and when it goes in and out of groups. */
static void test_ids()
{
  SwitchBench b(R"(def d1 group
  in 101 bool "choice"
  in 102 body "in"
  out 201 body "out"
  out 202 float "found"
  node 1 t.box
    a = value
  node 2 switch.body
    choice = in 101
    no = in 102
    yes = 1 out
  node 3 switch.ref
    choice = in 101
    no = 4 out
    yes = 1 face
  node 4 t.pick
    a = in 102
  node 5 t.look
    a = 2 value
    b = 3 value
  result 201 = 2 value
  result 202 = 5 out
def d2 root
  in 101 bool "choice"
  out 201 body "switched"
  out 202 body "plain"
  out 203 body "through"
  out 204 float "found"
  node 1 t.box
    a = value
  node 2 group d1
    101 = in 101
    102 = 1 out
  node 3 switch.body
    choice = in 101
    no = 1 out
    yes = 2 201
  result 201 = 3 value
  result 202 = 1 out
  result 203 = 2 201
  result 204 = 2 202
)");
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == b.r.outputs[1].hash() && b.ids(2) == b.ids(1) && b.ids(1).size() == 2);
  UT_CHECK(b.n(3) < 5); /* the ref finds its element */
  b.choose(0, true);
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == b.r.outputs[2].hash() && b.ids(2) != b.ids(1) && b.ids(2).size() == 2);
  UT_CHECK(b.n(3) < 5);
}

/* ---- What is refused, and errors ---- */

static void test_refused()
{
  auto graph = [](const char *no, const char *yes) {
    return std::string(R"(def d1 root
  out 201 float "value"
  node 1 math.add
    a = 10 value
    b = value
  node 2 t.box
    a = value
  node 10 switch.float
    choice = value
    no = )") + no +
           "\n    yes = " + yes + "\n  result 201 = 10 value\n";
  };
  /* the choice is a literal, and check() doesn't look at it */
  UT_CHECK(refusal(graph("value", "1 value"), 1) == ErrorCode::Cycle);
  UT_CHECK(refusal(graph("1 value", "value"), 1) == ErrorCode::Cycle);
  UT_CHECK(refusal(graph("value", "2 out"), 10) == ErrorCode::NoConversion);
  UT_CHECK(refusal(graph("2 out", "value"), 10) == ErrorCode::NoConversion);
  UT_CHECK(refusal(graph("value", "none"), 10) == ErrorCode::NoneNotAllowed);
  UT_CHECK(refusal(graph("none", "value"), 10) == ErrorCode::NoneNotAllowed);
}

/* The op behind a bad value is named through switches and groups, along the chosen side. */
static void test_blame()
{
  SwitchBench b(R"(def d1 group
  in 101 bool "choice"
  in 102 body "no"
  out 201 body "out"
  node 5 t.box
    a = value
  node 6 switch.body
    choice = in 101
    no = in 102
    yes = 5 out
  result 201 = 6 value
def d2 root
  in 101 bool "inner"
  in 102 bool "outer"
  out 201 body "out"
  node 1 t.box
    a = value
  node 2 group d1
    101 = in 101
    102 = 1 out
  node 3 switch.body
    choice = in 102
    no = 2 201
    yes = 1 out
  node 4 t.merge
    a = 3 value
    b = 3 value
  result 201 = 4 out
)");
  UT_CHECK(b.fails(ErrorCode::OpFailed, "input b is from d2/1 (instance 1)"));
  b.choose(0, true);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "input b is from d1/5 (instance 2/5)"));
  b.choose(1, true);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "input b is from d2/1 (instance 1)"));

  /* a literal has no op */
  SwitchBench c(R"(def d1 root
  out 201 float "value"
  node 1 switch.float
    choice = value
    no = value
    yes = value
  node 2 w.blame
    x = 1 value
  result 201 = 2 value
)");
  UT_CHECK(c.fails(ErrorCode::OpFailed, "input x isn't linked to a node"));
}

/* ---- Feedback (PD-013) ---- */

/* Counts the runs in which its side is chosen. */
static const char *const kCounter = R"(def d1 group
  in 101 bool "on"
  out 201 float "count"
  node 1 feedback.read.float
    initial = value
  node 2 math.add
    a = 1 value
    b = value
  node 3 feedback.write.float
    pair = 1 pair
    value = 2 value
  node 4 switch.float
    choice = in 101
    no = value
    yes = 2 value
  result 201 = 4 value
def d2 root
  in 101 bool "first"
  in 102 bool "second"
  out 201 float "one"
  out 202 float "two"
  node 7 group d1
    101 = in 101
  node 8 group d1
    101 = in 102
  result 201 = 7 201
  result 202 = 8 201
)";

static void test_frozen()
{
  SwitchBench b(kCounter);
  b.set("d1", 1, number(100), Kind::Input, 0);
  b.set("d1", 2, number(1), Kind::Input, 1);
  b.set("d1", 4, number(-1), Kind::Input, 1);
  /* the state of an instance, or 0 if it has none */
  auto state = [&](int64_t group) {
    NodePath path;
    path.append(group);
    path.append(1);
    const Datum *kept = b.state.find(path);
    return kept ? kept->value().f[0] : 0;
  };
  double count = 100;
  Hash128 frozen;
  for (int run = 0; run < 15; run++) {
    const bool on = run < 5 || run >= 10;
    b.choose(0, on);
    b.run_ok();
    count += on;
    UT_CHECK(b.n(0) == (on ? count : -1) && state(7) == count);
    UT_CHECK(b.n(1) == -1 && state(8) == 0 && b.state.entries.size() == 1 && b.r.dropped.size() == 0);
    if (!on) {
      UT_CHECK(run == 5 || hash_state(b.state) == frozen);
      UT_CHECK(b.r.stats.state_reads == 0);
      frozen = hash_state(b.state);
    }
  }
  UT_CHECK(count == 110);

  /* the other instance starts at its initial value, and has a state of its own */
  b.choose(0, false);
  b.choose(1, true);
  b.run_ok();
  UT_CHECK(b.n(1) == 101 && state(7) == 110 && state(8) == 101 && b.state.entries.size() == 2);

  /* the same through the state's text */
  Error error;
  State read;
  UT_CHECK(read_state(view(write_state(*b.table, b.state)), *b.table, Limits(), read, error));
  b.state = read;
  b.choose(0, true);
  b.run_ok();
  UT_CHECK(b.n(0) == 111 && b.n(1) == 102);
}

/* ---- math.compare ---- */

static void test_compare()
{
  const char *const names[] = {"less", "equal", "greater"};
  const double pairs[][2] = {{1, 2}, {2, 2}, {3, 2}, {-0.0, 0.0}, {0.1 + 0.2, 0.3}, {-1e300, 1e300}};
  for (int op = 0; op < 3; op++) {
    SwitchBench b(std::string(R"(def d1 root
  in 101 float "a"
  in 102 float "b"
  out 201 bool "flag"
  node 1 math.compare
    param op )") + names[op] +
                  "\n    a = in 101\n    b = in 102\n  result 201 = 1 flag\n");
    for (const double *p : pairs) {
      b.values.inputs[0].f[0] = p[0];
      b.values.inputs[1].f[0] = p[1];
      b.run_ok();
      UT_CHECK(b.r.outputs[0].type() == kBool);
      UT_CHECK(b.r.outputs[0].value().b == (op == 0 ? p[0] < p[1] : op == 1 ? p[0] == p[1] : p[0] > p[1]));
    }
  }
}

/* ---- Strict runs ---- */

/* The op that isn't exact is in a group, on the side that isn't chosen. */
static const char *const kNotExact = R"(def d1 group
  in 101 float "x"
  out 201 float "value"
  node 3 w.mark
    x = in 101
  node 4 switch.float
    choice = value
    no = in 101
    yes = 3 value
  result 201 = 4 value
def d2 root
  in 101 float "x"
  out 201 float "value"
  node 1 math.add
    a = in 101
    b = value
  node 2 group d1
    101 = 1 value
  result 201 = 2 201
)";

static void test_strict_after_fast()
{
  SwitchBench b(kNotExact);
  Value yes;
  yes.b = true;
  for (int chosen = 0; chosen < 2; chosen++) {
    if (chosen) {
      b.set("d1", 4, yes, Kind::Input, 0);
    }
    b.options.tier = RunTier::Fast;
    b.run_ok();
    const int called = marks_called;
    const size_t cached = b.cache.size();
    UT_CHECK(cached > 0);
    b.options.tier = RunTier::Strict;
    UT_CHECK(b.fails(ErrorCode::NotStrict, "d1/3: op w.mark isn't exact"));
    UT_CHECK(b.r.error.node == 3 && marks_called == called && b.cache.size() == cached);
    UT_CHECK(b.r.stats.steps == 0 && b.r.stats.op_runs == 0 && b.r.stats.cache_hits == 0);
  }

  /* a definition that the root doesn't use doesn't count */
  Program &p = b.program;
  Definition &root = p.defs[p.root];
  root.results[0].source = Source::node(1, 0);
  root.nodes.resize(1);
  Error error;
  b.layout = Layout();
  UT_CHECK(check(p, *b.table, Limits(), b.layout, error) && b.layout.order.size() == 1);
  UT_CHECK(b.attempt());

  /* a state that was given comes back */
  SwitchBench c(kCounter);
  c.choose(0, true);
  c.run_ok();
  c.options.tier = RunTier::Strict;
  c.run_ok(); /* feedback, switches and math are exact */
  UT_CHECK(c.state.entries.size() == 1);
}

/* Only exact ops: a strict run gives what a fast one gives, and takes it from the same cache. */
static void test_strict_and_exact()
{
  const char *const graph = R"(def d1 script
  in 101 float "x"
  out 202 float "y"
  text "y = x * 0.1 + 0.2;"
def d2 root
  in 101 float "x"
  out 201 float "value"
  node 1 math.compare
    param op less
    a = in 101
    b = value
  node 2 group d1
    101 = in 101
  node 3 switch.float
    choice = 1 flag
    no = 2 202
    yes = value
  result 201 = 3 value
)";
  const std::string text = graph_text(graph, {"math.add", "math.mul"});
  Bench b;
  b.table = &switch_table();
  b.use(text);
  b.values.inputs[0].f[0] = 0.7;
  b.run_ok();
  const Hash128 fast = b.r.outputs[0].hash();
  b.options.tier = RunTier::Strict;
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == fast && b.r.stats.op_runs == 0 && b.r.stats.cache_hits == 3);
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() == fast && b.r.stats.op_runs == 3);

  /* a script is refused as a whole */
  OpTable loose;
  string why;
  for (int i = 0; i < b.table->op_count(); i++) {
    OpDef op = *b.table->op(i);
    if (view(op.name) == "math.mul") {
      op.tier = OpTier::FastOnly;
      UT_CHECK(loose.add_op(op, why) >= 0);
    }
    else if (view(op.name) == "math.add") {
      UT_CHECK(loose.add_op(op, why) >= 0);
    }
  }
  UT_CHECK(add_compare_op(loose, why) && loose.add_switch(kFloat, why) >= 0);
  Bench s;
  s.table = &loose;
  s.use(text);
  s.run_ok();
  s.options.tier = RunTier::Strict;
  UT_CHECK(s.fails(ErrorCode::NotStrict, "d1: op math.mul isn't exact") && s.r.error.node == 0);
}

int main()
{
  test_other_side();
  test_change_and_back();
  test_literals();
  test_conversion();
  test_three_choices();
  test_ids();
  test_refused();
  test_blame();
  test_frozen();
  test_compare();
  test_strict_after_fast();
  test_strict_and_exact();
  return ut_test_end();
}
