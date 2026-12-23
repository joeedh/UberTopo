/* proc/: every check of a graph text, a values text and a program in memory has an input that fails it. */

#include "support/proc_rig.h"

#include <limits>

using namespace ubertopo::test;

static void expect(const char *what, const Error &e, bool ok, ErrorCode code, const char *def, int64_t node)
{
  if (ok || e.code != code || view(e.def_label) != def || e.node != node || e.message.size() == 0) {
    fprintf(stderr, "%s: ok %d, code %d (expected %d), %s\n", what, int(ok), int(e.code), int(code),
            e.describe().c_str());
    UT_CHECK(false);
  }
}

/* The sample with one change, the error, and the definition and node it has to name. */
static void test_graph_text()
{
  using enum ErrorCode;
  const struct {
    const char *what, *from, *to;
    ErrorCode code;
    const char *def;
    int64_t node;
  } cases[] = {
      {"header", "ubertopo-proc 1", "ubertopo-proc 2", Malformed, "", 0},
      {"an op the table doesn't have", "num.scale", "num.skale", Malformed, "d1", 57},
      {"another version", "op num.scale 2", "op num.scale 1", OpVersion, "d1", 57},
      {"an op without its line", "op num.scale 2\n", "", Malformed, "d1", 57},
      {"an op line nothing uses", "op num.scale 2\n", "op num.scale 2\nop zzz 1\n", NotCanonical, "", 0},
      {"ops out of order", "op body.cap 1\nop body.make 1", "op body.make 1\nop body.cap 1", Malformed, "", 0},
      {"an unknown type", "in 811 float", "in 811 flaot", UnknownType, "d1", 0},
      {"a pair in an interface", "in 811 float", "in 811 pair", FeedbackPair, "d1", 0},
      {"a snapshot in an interface", "in 811 float", "in 811 curve", WrongType, "d1", 0},
      {"a missing definition", "node 20 group d1", "node 20 group d9", MissingDefinition, "d3", 20},
      {"a missing node", "size = 57 y", "size = 58 y", MissingNode, "d1", 41},
      {"a missing node of a result", "result 902 = 41 body", "result 902 = 42 body", MissingNode, "d1", 902},
      {"a missing output", "size = 57 y", "size = 57 z", MissingSocket, "d1", 41},
      {"a missing output of a group", "body = 20 902", "body = 20 905", MissingSocket, "d3", 22},
      {"a missing interface input", "x = in 811", "x = in 813", MissingSocket, "d1", 57},
      {"an input the op doesn't have", "    size = 57 y", "    sise = 57 y", MissingSocket, "d1", 41},
      {"an input the group doesn't have", "    811 = in 2", "    813 = in 2", MissingInput, "d3", 20},
      {"one input too many", "    size = 57 y\n", "    size = 57 y\n    size = 57 y\n", MissingSocket, "d1", 41},
      {"an input twice", "    a = 10 value\n", "    a = 10 value\n    a = 10 value\n", DuplicateId, "d2", 11},
      {"an input left out", "    size = 57 y\n", "", MissingInput, "d1", 41},
      {"a parameter the op doesn't have", "param mode up", "param made up", MissingSocket, "d1", 57},
      {"a value parameter in the graph", "param mode up", "param factor 1", MissingSocket, "d1", 57},
      {"a parameter left out", "    param mode up\n", "", MissingInput, "d1", 57},
      {"a parameter twice", "    param mode up\n", "    param mode up\n    param mode up\n", DuplicateId, "d1", 57},
      {"an enum's unknown name", "param mode up", "param mode sideways", WrongType, "d1", 57},
      {"a result left out", "  result 902 = 41 body\n", "", MissingInput, "d1", 902},
      {"a result twice", "  result 902 = 41 body\n", "  result 902 = 41 body\n  result 902 = 41 body\n", DuplicateId,
       "d1", 902},
      {"a result for nothing", "result 904", "result 905", MissingInput, "d1", 904},
      {"wrong type: a face for a body", "body = 20 902", "body = 20 904", NoConversion, "d3", 22},
      {"wrong type: a body for a number", "limit = in 7", "limit = 22 body", NoConversion, "d3", 32},
      {"a conversion other than int and float", "in 811 float", "in 811 bool", NoConversion, "d1", 57},
      {"a vector for a number", "in 811 float", "in 811 vec3", NoConversion, "d1", 57},
      {"a Ref as a literal", "face = 21 904", "face = value", RefLiteral, "d3", 22},
      {"a Ref as a result's literal", "result 904 = 41 top", "result 904 = value", RefLiteral, "d1", 904},
      {"a body as a literal", "body = 20 902", "body = value", NoLiteral, "d3", 22},
      {"a write with none for its read", "pair = 10 pair", "pair = none", FeedbackPair, "d2", 12},
      {"none for an input that needs a value", "x = in 811", "x = none", NoneNotAllowed, "d1", 57},
      {"none into a group that needs a value", "811 = in 2", "811 = none", NoneNotAllowed, "d3", 20},
      {"none as a result", "result 4 = value", "result 4 = none", NoneNotAllowed, "d3", 4},
      {"a node's id twice", "  node 57 num", "  node 41 num", MissingNode, "d1", 41},
      {"a node with an interface's id", "  node 32 num.clamp", "  node 2 num.clamp", DuplicateId, "d3", 2},
      {"an interface id twice", "in 812 float", "in 811 float", DuplicateId, "d1", 811},
      {"id 0", "in 812 float", "in 0 float", Malformed, "d1", 0},
      {"an id over 2^52 - 1", "in 812 float", "in 4503599627370496 float", Malformed, "d1", 0},
      {"a cycle", "x = in 811", "x = 57 y", Cycle, "d1", 57},
      {"a cycle beside a pair", "initial = in 5", "initial = 11 sum", Cycle, "d2", 10},
      {"a group in itself",
       "  node 60 num.clamp\n    x = value\n    limit = in 812\n  result 902 = 41 body\n  result 903 = 60 y\n",
       "  node 60 group d1\n    811 = value\n    812 = value\n  result 902 = 41 body\n  result 903 = 60 903\n", Recursion,
       "d1", 60},
      {"a group in one that it contains",
       "  node 60 num.clamp\n    x = value\n    limit = in 812\n  result 902 = 41 body\n  result 903 = 60 y\n",
       "  node 60 group d3\n  result 902 = 41 body\n  result 903 = 60 4\n", Recursion, "d1", 60},
      {"a write without a read", "pair = 10 pair", "pair = value", FeedbackPair, "d2", 12},
      {"a read without a write", "  node 12 feedback.write.float\n    pair = 10 pair\n    value = 11 sum\n", "",
       FeedbackPair, "d2", 10},
      {"two writes", "  result 6 = 11 sum\n",
       "  node 13 feedback.write.float\n    pair = 10 pair\n    value = 11 sum\n  result 6 = 11 sum\n", FeedbackPair,
       "d2", 13},
      {"labels that skip", "def d2 group", "def d4 group", Malformed, "", 0},
      {"a second root", "def d1 group", "def d1 root", Malformed, "", 0},
      {"no root", "def d3 root", "def d3 group", MissingDefinition, "", 0},
      {"something after the end", "\nend\n", "\nend\n\n", Malformed, "", 0},
      {"two spaces", "op num.add 1", "op  num.add 1", Malformed, "", 0},
      {"a space at the end", "op num.add 1", "op num.add 1 ", Malformed, "", 0},
      {"a tab", "op num.add 1", "op\tnum.add 1", Malformed, "", 0},
      {"a Windows line end", "op num.add 1\n", "op num.add 1\r\n", Malformed, "", 0},
      {"an empty line", "def d2", "\ndef d2", Malformed, "d1", 904},
      {"three spaces of indent", "  node 41", "   node 41", Malformed, "d1", 0},
      {"an open string", "\"height\"", "\"height", Malformed, "d1", 0},
      {"an id with a zero before it", "node 41", "node 041", NotCanonical, "d1", 41},
      {"an escape that isn't needed", "\"height\"", "\"\\x68eight\"", NotCanonical, "d1", 0},
  };
  const OpTable t = make_table();
  for (const auto &c : cases) {
    const std::string text = replaced(kSampleGraph, c.from, c.to);
    Loaded a = load(text, t);
    expect(c.what, a.error, a.ok, c.code, c.def, c.node);
  }

  /* an op that the text declares and uses, but the table lacks */
  std::string text = replaced(kSampleGraph, "op num.scale 2", "op num.skale 2");
  text = replaced(text, "node 57 num.scale", "node 57 num.skale");
  Loaded a = load(text, t);
  expect("an unknown op", a.error, a.ok, ErrorCode::UnknownOp, "d1", 57);

  /* a read of int with a write of float */
  text = replaced(kSampleGraph, "op feedback.read.float 1", "op feedback.read.int 1");
  text = replaced(text, "node 10 feedback.read.float", "node 10 feedback.read.int");
  a = load(text, t);
  expect("a pair of two types", a.error, a.ok, ErrorCode::FeedbackPair, "d2", 12);

  /* nodes and definitions in another order are only that */
  text = replaced(kSampleGraph, "  node 31 doc.curve\n", "");
  text = replaced(text, "  node 30 group d2\n", "  node 31 doc.curve\n  node 30 group d2\n");
  a = load(text, t);
  expect("nodes out of order", a.error, a.ok, ErrorCode::NotCanonical, "d3", 31);
  text = replaced(kSampleGraph, "group d1\n    811 = 30 6\n    812 = value", "num.clamp\n    x = 30 6\n    limit = value");
  text = replaced(text, "node 20 group d1\n    811 = in 2\n    812 = none", "node 20 body.make\n    size = value");
  text = replaced(text, "body = 20 902\n    face = 21 904", "body = 20 body\n    face = 20 top");
  a = load(text, t);
  expect("a definition nothing uses", a.error, a.ok, ErrorCode::NotCanonical, "d1", 0);
}

/* Cycles are of sockets: a group's output that doesn't depend on an input may feed it. */
static void test_socket_cycles()
{
  const OpTable t = make_table();
  /* node 1's output 11 depends on nothing, 12 on input 10; the outer group passes both on */
  const char *const text = R"(ubertopo-proc 1
op num.add 1
def d1 group
  in 10 float "in"
  out 11 float "free"
  out 12 float "bound"
  node 1 num.add
    a = value
    b = value
  node 2 num.add
    a = in 10
    b = 1 sum
  result 11 = 1 sum
  result 12 = 2 sum
def d2 group
  in 10 float "in"
  out 11 float "free"
  out 12 float "bound"
  node 5 group d1
    10 = in 10
  result 11 = 5 11
  result 12 = 5 12
def d3 root
  out 3 float "out"
  node 7 group d2
    10 = 7 11
  node 8 group d2
    10 = 7 12
  result 3 = 8 12
end
)";
  Loaded a = load(text, t);
  UT_CHECK(a.ok);
  if (!a.ok) {
    fprintf(stderr, "%s\n", a.error.describe().c_str());
  }
  a = load(replaced(text, "10 = 7 11", "10 = 7 12"), t);
  expect("a cycle through nested groups", a.error, a.ok, ErrorCode::Cycle, "d3", 7);
  a = load(replaced(text, "10 = 7 11", "10 = 8 12"), t);
  expect("a cycle through two groups", a.error, a.ok, ErrorCode::Cycle, "d3", 7);
  a = load(replaced(text, "10 = 7 11", "10 = 8 11"), t);
  UT_CHECK(a.ok);
  /* the inner definition now makes the free output depend on the input: the outer one is wrong */
  a = load(replaced(text, "    a = value\n    b = value", "    a = in 10\n    b = value"), t);
  expect("an inner change that closes a cycle", a.error, a.ok, ErrorCode::Cycle, "d3", 7);

  /* more inputs than one word of bits: output i depends on input i only */
  for (const int n : {64, 65, 200}) {
    Program p;
    p.defs.resize(2);
    p.root = 1;
    Node g;
    g.id = 1;
    g.group = 0;
    for (int i = 0; i < n; i++) {
      p.defs[0].ins.append(InterfaceSocket{1 + i, kFloat, "i"});
      p.defs[0].outs.append(InterfaceSocket{1001 + i, kFloat, "o"});
      p.defs[0].results.append(Input{1001 + i, Source::in(1 + i)});
      g.inputs.append(Input{1 + i, i == 0 ? Source::value() : Source::node(1, 1000 + i)});
    }
    p.defs[1].nodes.append(g);
    Layout layout;
    Error error;
    UT_CHECK(check(p, t, Limits(), layout, error));
    p.defs[1].nodes[0].inputs[0].source = Source::node(1, 1000 + n);
    const bool ok = check(p, t, Limits(), layout, error);
    expect("a long cycle through one node", error, ok, ErrorCode::Cycle, "", 1);
  }
}

/* What a text can't say, but a program made in memory can. */
static void test_programs()
{
  const OpTable t = make_table();
  const Loaded good = load(kSampleGraph, t);
  auto check_changed = [&](const char *what, ErrorCode code, const char *def, int64_t node, auto change) {
    Program p = good.program;
    change(p);
    Layout layout;
    Error error;
    const bool ok = check(p, t, Limits(), layout, error);
    expect(what, error, ok, code, def, node);
  };
  using enum ErrorCode;
  check_changed("no root", MissingDefinition, "", 0, [](Program &p) { p.root = 7; });
  check_changed("a node that is nothing", UnknownOp, "d1", 57, [](Program &p) { p.defs[0].nodes[1].op = -1; });
  check_changed("an op out of range", UnknownOp, "d1", 57, [](Program &p) { p.defs[0].nodes[1].op = 1000; });
  check_changed("an op and a group", MissingDefinition, "d1", 57, [](Program &p) { p.defs[0].nodes[1].group = 1; });
  check_changed("a group with a parameter", MissingSocket, "d3", 20,
                [](Program &p) { p.defs[2].nodes[0].params.append(Param()); });
  check_changed("a parameter out of range", DuplicateId, "d1", 57,
                [](Program &p) { p.defs[0].nodes[1].params.append(Param{9, Value()}); });
  check_changed("an enum's item out of range", WrongType, "d1", 57,
                [](Program &p) { p.defs[0].nodes[1].params[0].value.i = 2; });
  check_changed("an output out of range", MissingSocket, "d1", 41,
                [](Program &p) { p.defs[0].nodes[0].inputs[0].source.output = -1; });
  check_changed("a type out of range", UnknownType, "d1", 0, [](Program &p) { p.defs[0].ins[0].type = 99; });
  check_changed("a node without an id", Malformed, "d1", 0, [](Program &p) { p.defs[0].nodes[0].id = 0; });
  check_changed("two nodes with one id", DuplicateId, "d1", 57, [](Program &p) { p.defs[0].nodes[2].id = 57; });
  check_changed("an input before the first", MissingSocket, "d1", 41,
                [](Program &p) { p.defs[0].nodes[0].inputs[0].key = -1; });

  /* NaN in a structural parameter */
  Program p;
  p.root = 0;
  p.defs.resize(1);
  Node n;
  n.id = 1;
  n.op = t.find_op("num.pick");
  for (int i = 0; i < 3; i++) {
    n.inputs.append(Input{i, Source::value()});
    n.params.append(Param{i, Value()});
  }
  n.params[0].value.type = kString;
  n.params[1].value.type = kVec2;
  n.params[2].value.type = kBool;
  p.defs[0].nodes.append(n);
  Layout layout;
  Error error;
  UT_CHECK(check(p, t, Limits(), layout, error));
  UT_CHECK(load(view(write_graph(p, t, layout).text), t).ok);
  p.defs[0].nodes[0].params[1].value.f[1] = std::numeric_limits<double>::quiet_NaN();
  const bool ok = check(p, t, Limits(), layout, error);
  expect("NaN in a parameter", error, ok, NotFinite, "", 1);

  for (const char *bad : {"nan", "inf", "1e999"}) {
    const Loaded a = load(std::string("ubertopo-proc 1\nop num.pick 1\ndef d1 root\n  node 1 num.pick\n"
                                      "    param name \"\"\n    param size 1 ") + bad + "\nend\n", t);
    expect("not a finite number", a.error, a.ok, NotFinite, "d1", 1);
  }
}

static void test_values_text()
{
  RigTypes r;
  const OpTable t = make_table(&r);
  const Loaded a = load(kSampleGraph, t);
  const Hash128 hash = hash_graph_text(kSampleGraph);
  Random rng(5);
  RunValues values = random_values(a.program, t, a.layout, rng);
  Value &curve = values.defs[2][1];
  curve.rows.clear();
  curve.rows.append(SnapshotRow{PersistentId{1, 0}, {1, 2, 3, 0}});
  curve.rows.append(SnapshotRow{PersistentId{2, 0}, {4, 5, 6, 0}});
  values.defs[0][0].f[0] = 1.5;
  values.inputs[1].i = 12;
  values.inputs[2] = Value();
  Error error;
  UT_CHECK(check_values(a.program, t, a.layout, values, error));
  const std::string good(view(write_values(a.program, t, a.layout, values, hash)));

  using enum ErrorCode;
  const struct {
    const char *what, *from, *to;
    ErrorCode code;
    const char *def;
    int64_t node;
  } cases[] = {
      {"header", "ubertopo-run 1", "ubertopo-run one", Malformed, "", 0},
      {"another graph", "graph ", "graph 0", Malformed, "", 0},
      {"NaN", "d1/57.factor 1.5", "d1/57.factor nan", NotFinite, "d1", 57},
      {"infinity", "d1/57.factor 1.5", "d1/57.factor -inf", NotFinite, "d1", 57},
      {"a word for a number", "d1/57.factor 1.5", "d1/57.factor fast", WrongType, "d1", 57},
      {"two numbers for one", "d1/57.factor 1.5", "d1/57.factor 1.5 2", WrongType, "d1", 57},
      {"no number", "d1/57.factor 1.5", "d1/57.factor", MissingInput, "d1", 57},
      {"another form of the number", "d1/57.factor 1.5", "d1/57.factor 1.50", NotCanonical, "", 0},
      {"another node", "d1/57.factor", "d1/58.factor", MissingInput, "d1", 57},
      {"another parameter", "d1/57.factor", "d1/57.fact", MissingInput, "d1", 57},
      {"a fraction for an int", "input 2 12", "input 2 12.5", WrongType, "d3", 0},
      {"none for a number", "input 2 12", "input 2 none", NoneNotAllowed, "d3", 0},
      {"another input", "input 2 12", "input 3 12", MissingInput, "d3", 0},
      {"a row that was changed", " 4 5 6", " 4 5 7", WrongType, "d3", 31},
      {"a row with NaN", " 4 5 6", " 4 nan 6", NotFinite, "d3", 31},
      {"a row that is too short", " 4 5 6", " 4 5", Malformed, "d3", 31},
      {"something after the end", "\nend\n", "\nend\nend\n", Malformed, "", 0},
      {"a value too many", "\nend\n", "\nvalue d3/4 1\nend\n", Malformed, "", 0},
  };
  auto read = [&](const std::string &text, Hash128 graph) {
    RunValues v;
    return read_values(text, a.program, t, a.layout, graph, Limits(), v, error);
  };
  UT_CHECK(read(good, hash));
  for (const auto &c : cases) {
    const bool ok = read(replaced(good, c.from, c.to), hash);
    expect(c.what, error, ok, c.code, c.def, c.node);
  }
  bool ok = read(good, hash_graph_text("something else"));
  expect("the values of another graph", error, ok, WrongGraph, "", 0);

  /* in memory */
  auto changed = [&](const char *what, ErrorCode code, const char *def, int64_t node, auto change) {
    RunValues v = values;
    change(v);
    const bool fine = check_values(a.program, t, a.layout, v, error);
    expect(what, error, fine, code, def, node);
  };
  changed("a value of another type", WrongType, "d1", 57, [](RunValues &v) { v.defs[0][0].type = kInt; });
  changed("infinity", NotFinite, "d1", 60,
          [](RunValues &v) { v.defs[0][1].f[0] = std::numeric_limits<double>::infinity(); });
  changed("a value too few", MissingInput, "d1", 0, [](RunValues &v) { v.defs[0].resize(1); });
  changed("no inputs", MissingInput, "d3", 0, [](RunValues &v) { v.inputs.clear(); });
  changed("no definitions", MissingInput, "d3", 0, [](RunValues &v) { v.defs.clear(); });
  changed("none for a number", NoneNotAllowed, "d3", 0, [](RunValues &v) { v.inputs[0] = Value(); });
  changed("two rows with one id", DuplicateId, "d3", 31,
          [](RunValues &v) { v.defs[2][1].rows[1].id = v.defs[2][1].rows[0].id; });
}

int main()
{
  test_graph_text();
  test_socket_cycles();
  test_programs();
  test_values_text();
  return ut_test_end();
}
