/* proc's scripts (docs/plans/2026-12-23-bridge-spike.md, section 3.8): the text form, the same values
 * as a formula in nodes, and errors. */

#include "support/proc_bench.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

static const std::set<std::string> kMath = {"math.add", "math.div", "math.mul", "math.sub"};

static const char *const kScript = R"(def d1 script
  in 1 float "width"
  in 2 int "count"
  out 8 float "gap"
  out 9 int "whole"
  text "gap = width / (count + 1) - 0.5 * 2;\nx = -gap;\nwhole = x * x + -3;"
def d2 root
  in 1 float "width"
  in 2 float "count"
  out 3 float "gap"
  out 4 float "whole"
  node 7 group d1
    1 = in 1
    2 = in 2
  result 3 = 7 8
  result 4 = 7 9
)";

/* The same as nodes. Without the subtraction of 1 in a node, as 0.5 * 2 is one too. */
static const char *const kNodes = R"(def d1 group
  in 1 float "width"
  in 2 int "count"
  out 8 float "gap"
  out 9 int "whole"
  node 20 math.add
    a = in 2
    b = value
  node 21 math.div
    a = in 1
    b = 20 value
  node 22 math.sub
    a = 21 value
    b = value
  node 23 math.mul
    a = 22 value
    b = 22 value
  node 24 math.sub
    a = 23 value
    b = value
  result 8 = 22 value
  result 9 = 24 value
def d2 root
  in 1 float "width"
  in 2 float "count"
  out 3 float "gap"
  out 4 float "whole"
  node 7 group d1
    1 = in 1
    2 = in 2
  result 3 = 7 8
  result 4 = 7 9
)";

static void test_values()
{
  Bench script(graph_text(kScript, kMath)), nodes(graph_text(kNodes));
  nodes.set("d1", 20, number(1), ValueSlot::Kind::Input, 1);
  nodes.set("d1", 22, number(1), ValueSlot::Kind::Input, 1);
  nodes.set("d1", 24, number(3), ValueSlot::Kind::Input, 1);
  Random rng(3);
  for (int i = 0; i < 200; i++) {
    const double width = double(rng.below(2000)) / 7, count = double(rng.below(90)) / 4;
    for (Bench *b : {&script, &nodes}) {
      b->values.inputs[0] = number(width);
      b->values.inputs[1] = number(count);
      b->run_ok();
    }
    const double gap = width / (std::trunc(count) + 1) - 1;
    UT_CHECK(script.out(0).n == gap && nodes.out(0).n == gap);
    UT_CHECK(script.out(1).n == std::trunc(gap * gap - 3) && nodes.out(1).n == script.out(1).n);
  }
  script.values.inputs[1] = number(-1);
  UT_CHECK(script.fails(ErrorCode::NotFinite, "d1/"));
  UT_CHECK(script.r.error.instance.size() > 2 && std::string(script.r.error.instance.c_str()).substr(0, 2) == "7/");
}

static void test_text()
{
  const OpTable &t = element_table().table;
  const std::string text = graph_text(kScript, kMath);
  Bench b(text);
  UT_CHECK(b.program.defs[0].is_script && b.program.defs[0].nodes.size() == 0);
  const GraphText again = write_graph(b.program, t, b.layout);
  UT_CHECK(view(again.text) == text);
  /* the text counts, also where it changes no value */
  Bench other(replaced(text, "x = -gap", "x =  -gap"));
  const GraphText changed = write_graph(other.program, t, other.layout);
  UT_CHECK(!(changed.hash == again.hash) && !(changed.defs[0] == again.defs[0]) && !(changed.defs[1] == again.defs[1]));

  auto refused = [&](const std::string &bad, ErrorCode code, const char *part) {
    Loaded l = load(bad, t);
    if (l.ok || l.error.code != code || std::string(l.error.describe().c_str()).find(part) == std::string::npos) {
      fprintf(stderr, "%s\n  wanted: %s\n", l.ok ? "accepted" : l.error.describe().c_str(), part);
      return false;
    }
    return true;
  };
  UT_CHECK(refused(replaced(text, "in 2 int \"count\"", "in 2 int \"the count\""), ErrorCode::Script, "name"));
  UT_CHECK(refused(replaced(text, "in 2 int \"count\"", "in 2 int \"gap\""), ErrorCode::Script, "\"gap\""));
  UT_CHECK(refused(replaced(text, "in 2 int \"count\"", "in 2 bool \"count\""), ErrorCode::Script, "count"));
  UT_CHECK(refused(replaced(text, "  text", "  node 20 math.add\n  text"), ErrorCode::Script, "nodes"));
  UT_CHECK(refused(replaced(text, "op math.sub 1\n", ""), ErrorCode::NotCanonical, ""));
  UT_CHECK(refused("ubertopo-proc 1\ndef d1 root\n  text \"\"\nend\n", ErrorCode::Malformed, ""));
  UT_CHECK(refused("ubertopo-proc 1\ndef d1 script\n  text \"\"\nend\n", ErrorCode::MissingDefinition, ""));

  /* definition, line and column of what is wrong in a script */
  const std::string at = "gap = width / (count + 1) - 0.5 * 2;\\nx = -gap;\\nwhole = x * x + -3;";
  auto script = [&](const std::string &s, const char *part) {
    return refused(replaced(text, at, s), ErrorCode::Script, part);
  };
  UT_CHECK(script("gap = 1;\\nwhole = 2 * width2;",
                  "d1: script line 2, column 13: there is no input or earlier variable \"width2\""));
  UT_CHECK(script("gap = 1;", "column 9: the output \"whole\" isn't assigned"));
  UT_CHECK(script("gap = 1; gap = 2; whole = 1;", "column 10: the name is assigned a second time"));
  UT_CHECK(script("width = 1;", "column 1: an input can't be assigned"));
  UT_CHECK(script("gap = whole; whole = 1;", "\"whole\""));
  UT_CHECK(script("gap = (1 + 2;", "expected `)`, found \";\""));
  UT_CHECK(script("gap = 1 2;", "expected an operator or `;`, found \"2\""));
  UT_CHECK(script("gap = 1", "found the end"));
  UT_CHECK(script("gap 1;", "expected `=`"));
  UT_CHECK(script("3 = 1;", "expected a name to assign to"));
  UT_CHECK(script("gap = 1 % 2;", "column 9: a character"));
  UT_CHECK(script("gap = 1.2.3;", "expected a number"));
  UT_CHECK(script("gap = 1e999;", "range"));
  UT_CHECK(script("gap = " + std::string(10000, '(') + "1;", "nested too deeply"));
  UT_CHECK(script("gap = " + std::string(10000, '-') + "1;", "nested too deeply"));
  UT_CHECK(refused(replaced(text, at, std::string(20000, ' ')), ErrorCode::TooLarge, "too long"));

  /* an output that is an input or a number */
  b.use(graph_text(replaced(kScript, at, "gap = width; whole = 7.9;")));
  b.values.inputs[0] = number(2.5);
  b.run_ok();
  UT_CHECK(b.out(0).n == 2.5 && b.out(1).n == 7 && b.r.stats.op_runs == 0);

  /* as a program that nobody wrote as text */
  Program p = other.program;
  p.root = 0;
  Layout layout;
  Error error;
  UT_CHECK(!check(p, t, Limits(), layout, error) && error.code == ErrorCode::Script);
}

/* Scripts of random pieces: each is read or refused, and one that is read runs. */
static void test_random()
{
  Random rng(11);
  const char *const pieces[] = {"gap", "whole", "width", "count", "x", "=", "=", ";", ";", "+", "-", "*", "/",
                                "(",   ")",     "1",     "2.5",   "e", " ", ".", "1e", "\\n", "\\\"", "0"};
  int read = 0;
  for (int i = 0; i < 20000; i++) {
    std::string s = rng.below(2) ? "gap = 1; whole = " : "whole = width; gap = ";
    for (int n = rng.below(8); n > 0; n--) {
      s += pieces[rng.below(int(std::size(pieces)))];
    }
    s += rng.below(3) ? ";" : "";
    Program p;
    Error error;
    Layout layout;
    Bench base(graph_text(kScript, kMath));
    p = base.program;
    string unquoted;
    UT_CHECK(parse_quoted("\"" + s + "\"", unquoted));
    p.defs[0].script = unquoted;
    if (check(p, element_table().table, Limits(), layout, error)) {
      read++;
      base.program = p;
      base.layout = layout;
      base.attempt();
      UT_CHECK(load(view(write_graph(p, element_table().table, layout).text), element_table().table).ok);
    }
    else {
      UT_CHECK(error.code == ErrorCode::Script && error.def == 0);
    }
  }
  printf("%d of 20000 random scripts can be read\n", read);
  UT_CHECK(read > 200);
}

int main()
{
  test_values();
  test_text();
  test_random();
  return ut_test_end();
}
