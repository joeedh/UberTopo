/* proc/: a program as text and back, the values text, and both hashes. */

#include "support/proc_rig.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <limits>

using namespace ubertopo::test;

/* Through the library: Hash128::hex() is inline and holds a table, and a test may not have data that the
 * shared test library has too (check_shared_symbols). */
static std::string hex(Hash128 h)
{
  string out;
  append_hash(out, h);
  return out.c_str();
}

static std::string text_of(Program &p, const OpTable &t)
{
  Layout layout;
  Error error;
  if (!check(p, t, Limits(), layout, error)) {
    fprintf(stderr, "%s\n", error.describe().c_str());
    UT_CHECK(false);
    return "";
  }
  return std::string(view(write_graph(p, t, layout).text));
}

static void test_sample()
{
  const OpTable t = make_table();
  Loaded a = load(kSampleGraph, t);
  UT_CHECK(a.ok);
  if (!a.ok) {
    fprintf(stderr, "%s\n", a.error.describe().c_str());
    return;
  }
  const GraphText again = write_graph(a.program, t, a.layout);
  UT_CHECK(view(again.text) == kSampleGraph);
  UT_CHECK(again.hash == hash_graph_text(kSampleGraph));
  /* pinned: the values file names this hash */
  if (hex(again.hash) != "efd8d0b881c9bb4c14c049f2421629a2") {
    fprintf(stderr, "the sample's hash is %s\n", hex(again.hash).c_str());
    UT_CHECK(false);
  }

  UT_CHECK(a.program.root == 2 && a.program.defs.size() == 3);
  const Definition &d1 = a.program.defs[0];
  UT_CHECK(view(d1.outs[1].name) == "a \"quoted\"\nname");
  UT_CHECK(find_node(d1, 57) && find_node(d1, 57)->inputs[0].source.kind == Source::Kind::In);
  UT_CHECK(!find_node(d1, 58));
  UT_CHECK(a.layout.root_accepts_none[2] && !a.layout.root_accepts_none[0] && !a.layout.root_accepts_none[1]);

  /* the order in which a table was filled doesn't show */
  const OpTable reversed = make_table(nullptr, 2, true);
  Loaded b = load(kSampleGraph, reversed);
  UT_CHECK(b.ok && text_of(b.program, reversed) == kSampleGraph);
}

static void test_order()
{
  const OpTable t = make_table();
  Random rng(1);
  Loaded a = load(kSampleGraph, t);
  for (int i = 0; i < 50; i++) {
    shuffle_program(a.program, rng);
    UT_CHECK(text_of(a.program, t) == kSampleGraph);
  }
  /* definitions in another order, and one that nothing uses */
  Program p;
  p.defs.append(a.program.defs[2]);
  p.defs.append(a.program.defs[1]);
  p.defs.append(a.program.defs[1]);
  p.defs.append(a.program.defs[0]);
  p.root = 0;
  for (Node &n : p.defs[0].nodes) {
    n.group = n.group == 0 ? 3 : n.group;
  }
  UT_CHECK(text_of(p, t) == kSampleGraph);
  Layout layout;
  Error error;
  UT_CHECK(check(p, t, Limits(), layout, error));
  UT_CHECK(layout.order.size() == 3 && layout.number[2] == 0 && layout.number[3] == 1);
  /* the label is for messages */
  p.defs[3].label = "another name";
  UT_CHECK(text_of(p, t) == kSampleGraph);
}

static void test_random_programs()
{
  const OpTable t = make_table();
  Random rng(2);
  int with_groups = 0, with_values = 0;
  for (int i = 0; i < 2000; i++) {
    Program p = random_program(t, rng);
    const std::string text = text_of(p, t);
    shuffle_program(p, rng);
    UT_CHECK(text_of(p, t) == text);
    Loaded back = load(text, t);
    UT_CHECK(back.ok && text_of(back.program, t) == text);
    if (!back.ok) {
      fprintf(stderr, "%s\n%s", back.error.describe().c_str(), text.c_str());
      return;
    }
    with_groups += back.program.defs.size() > 1;

    Layout layout;
    Error error;
    UT_CHECK(check(p, t, Limits(), layout, error));
    const GraphText graph = write_graph(p, t, layout);
    const RunValues values = random_values(p, t, layout, rng);
    UT_CHECK(check_values(p, t, layout, values, error));
    const string run = write_values(p, t, layout, values, graph.hash);
    RunValues read;
    const bool ok =
        read_values(view(run), back.program, t, back.layout, hash_graph_text(text), Limits(), read, error);
    UT_CHECK(ok && view(write_values(back.program, t, back.layout, read, graph.hash)) == view(run));
    if (!ok) {
      fprintf(stderr, "%s\n%s", error.describe().c_str(), run.c_str());
      return;
    }
    with_values += run.size() > 80;
  }
  UT_CHECK(with_groups > 500 && with_values > 500);
}

/* One change gives another text, another hash of it, and another hash of the definition. */
static void test_differences()
{
  const OpTable t = make_table();
  Loaded a = load(kSampleGraph, t);
  const GraphText before = write_graph(a.program, t, a.layout);
  const struct {
    const char *what, *from, *to;
    bool inner; /* the change is in d1 */
  } changes[] = {
      {"a link", "    b = in 5", "    b = 10 value", false},
      {"a structural parameter", "param mode up", "param mode down", true},
      {"a literal in place of a link", "    x = in 811", "    x = value", true},
      {"none in place of a literal", "    811 = 30 6\n    812 = value", "    811 = 30 6\n    812 = none", false},
      {"a name", "\"height\"", "\"width\"", true},
      {"an interface type", "in 811 float", "in 811 int", true},
      {"a node's id", "  node 32 num", "  node 33 num", false},
      {"which output", "result 903 = 60 y", "result 903 = 57 y", true},
  };
  for (const auto &c : changes) {
    const std::string text = replaced(kSampleGraph, c.from, c.to);
    Loaded b = load(text, t);
    if (!b.ok) {
      fprintf(stderr, "%s: %s\n", c.what, b.error.describe().c_str());
      UT_CHECK(false);
      continue;
    }
    const GraphText after = write_graph(b.program, t, b.layout);
    UT_CHECK(view(after.text) == text && after.hash != before.hash);
    UT_CHECK((after.defs[0] != before.defs[0]) == c.inner);
    UT_CHECK(after.defs[2] != before.defs[2]); /* the root's hash covers its groups */
  }

  /* another version of an op, which only d1 uses */
  const OpTable newer = make_table(nullptr, 3);
  Loaded b = load(replaced(kSampleGraph, "op num.scale 2", "op num.scale 3"), newer);
  UT_CHECK(b.ok);
  const GraphText after = write_graph(b.program, newer, b.layout);
  UT_CHECK(after.hash != before.hash && after.defs[0] != before.defs[0] && after.defs[1] == before.defs[1]);
  UT_CHECK(after.defs[2] != before.defs[2]);
}

/* A definition keeps its text and its hash when the numbering shifts. */
static void test_labels()
{
  const OpTable t = make_table();
  Loaded a = load(kSampleGraph, t);
  const GraphText before = write_graph(a.program, t, a.layout);
  const DefinitionText text = write_definition(a.program.defs[2], t);

  Program p = a.program;
  /* node 1 of the root now uses d2 before anything uses d1 */
  Node extra;
  extra.id = 9;
  extra.group = 1;
  extra.inputs.append(Input{5, Source::value()});
  p.defs[2].nodes.append(extra);
  Layout layout;
  Error error;
  UT_CHECK(check(p, t, Limits(), layout, error));
  UT_CHECK(layout.number[0] == 2 && layout.number[1] == 1);
  GraphText after = write_graph(p, t, layout);
  UT_CHECK(after.defs[0] == before.defs[0] && after.defs[1] == before.defs[1] && after.defs[2] != before.defs[2]);
  UT_CHECK(load(view(after.text), t).ok);

  /* the kept texts, put together again */
  Vector<DefinitionText> texts;
  texts.append(write_definition(p.defs[0], t));
  texts.append(write_definition(p.defs[1], t));
  texts.append(text);
  const GraphText again = assemble(a.program, t, a.layout, texts);
  UT_CHECK(view(again.text) == kSampleGraph && again.defs[2] == before.defs[2]);
}

static void number(double v, const char *text)
{
  string s;
  append_float(s, v);
  if (view(s) != text) {
    fprintf(stderr, "%a is written %s, not %s\n", v, s.c_str(), text);
    UT_CHECK(false);
  }
}

static void test_numbers()
{
  number(0.0, "0");
  number(-0.0, "-0");
  number(1.2, "1.2");
  number(-2.5, "-2.5");
  number(0.1 + 0.2, "0.30000000000000004");
  number(100000.0, "1e+05");
  number(123456.0, "123456");
  number(1e22, "1e+22");
  number(1e23, "1e+23");
  number(std::ldexp(1.0, 70), "1180591620717411303424");
  number(0.001, "0.001");
  number(0.0001, "1e-04");
  number(0.00001, "1e-05");
  number(5e-324, "5e-324");
  number(std::numeric_limits<double>::max(), "1.7976931348623157e+308");

  Random rng(3);
  int64_t i = 0;
  UT_CHECK(parse_int("-9223372036854775808", i) && i == INT64_MIN);
  UT_CHECK(!parse_int("9223372036854775808", i) && !parse_int("", i) && !parse_int("+1", i) && !parse_int("1x", i));
  for (int n = 0; n < 200000; n++) {
    const double v = std::bit_cast<double>(rng.next());
    if (!std::isfinite(v)) {
      continue;
    }
    string s;
    append_float(s, v);
    double back = 0;
    UT_CHECK(parse_float(view(s), back) == NumberResult::Ok);
    UT_CHECK(std::bit_cast<uint64_t>(back) == std::bit_cast<uint64_t>(v));
  }
  double v = 0;
  for (const char *bad : {"nan", "NaN", "-nan", "inf", "-inf", "infinity", "nan(1)", "1e999", "-1e999"}) {
    UT_CHECK(parse_float(bad, v) == NumberResult::NotFinite);
  }
  for (const char *bad : {"", "-", "+1", ".5", "1.5x", "0x10", "1e", "--1", "1,5", "e5"}) {
    UT_CHECK(parse_float(bad, v) == NumberResult::Malformed);
  }
}

static void test_strings()
{
  Random rng(4);
  for (int n = 0; n < 20000; n++) {
    string s;
    for (int i = rng.below(12); i > 0; i--) {
      s += char(rng.below(256)); /* zero bytes too */
    }
    string quoted, back;
    append_quoted(quoted, view(s));
    UT_CHECK(view(quoted).find('\n') == std::string_view::npos);
    UT_CHECK(parse_quoted(view(quoted), back) && view(back) == view(s));
  }
  string quoted, back;
  append_quoted(quoted, "a\x01\x7f\t\\ \xc3\xa9");
  UT_CHECK(view(quoted) == "\"a\\x01\\x7f\\t\\\\ \xc3\xa9\"");
  for (const char *bad : {"", "\"", "abc", "\"abc", "\"a\"b\"", "\"\\\"", "\"\\q\"", "\"\\x1\"", "\"\\xg0\""}) {
    UT_CHECK(!parse_quoted(bad, back));
  }
}

static const char *const kSampleValues = R"(value d1/57.factor 1.5
value d1/60.x -0
value d3/21.812 0.1
value d3/4 3
input 1 2.5
input 2 4
input 7 none
curve d3/31.block @SNAP@
  point 00000000000000010000000000000002 0 0 0
  point 00000000000000010000000000000003 4 0.5 -1e-09
end
)";

static void test_values()
{
  RigTypes r;
  const OpTable t = make_table(&r);
  Loaded a = load(kSampleGraph, t);
  const Hash128 hash = hash_graph_text(kSampleGraph);
  auto number_of = [](double v) {
    Value out;
    out.type = kFloat;
    out.f[0] = v;
    return out;
  };
  Value count, curve;
  count.type = kInt;
  count.i = 4;
  curve.type = r.curve;
  curve.rows.append(SnapshotRow{PersistentId{2, 1}, {0, 0, 0, 0}});
  curve.rows.append(SnapshotRow{PersistentId{3, 1}, {4, 0.5, -1e-9, 0}});
  RunValues v;
  v.defs.resize(3);
  v.defs[0].append(number_of(1.5));
  v.defs[0].append(number_of(-0.0));
  v.defs[2].append(number_of(0.1));
  v.defs[2].append(curve);
  v.defs[2].append(number_of(3));
  v.inputs.append(number_of(2.5));
  v.inputs.append(count);
  v.inputs.append(Value());
  Error error;
  UT_CHECK(check_values(a.program, t, a.layout, v, error));

  std::string expected = std::string("ubertopo-run 1\ngraph ") + hex(hash) + "\n" + kSampleValues;
  expected = replaced(expected, "@SNAP@", hex(snapshot_hash(*t.type(r.curve), curve)));
  const string text = write_values(a.program, t, a.layout, v, hash);
  UT_CHECK(view(text) == expected);
  if (view(text) != expected) {
    fprintf(stderr, "%s", text.c_str());
  }

  RunValues back;
  UT_CHECK(read_values(expected, a.program, t, a.layout, hash, Limits(), back, error));
  UT_CHECK(std::signbit(back.defs[0][1].f[0]) && back.defs[2][1].rows.size() == 2 && back.inputs[2].is_none());
  UT_CHECK(view(write_values(a.program, t, a.layout, back, hash)) == expected);
}

int main()
{
  test_sample();
  test_order();
  test_random_programs();
  test_differences();
  test_labels();
  test_numbers();
  test_strings();
  test_values();
  return ut_test_end();
}
