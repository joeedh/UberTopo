/* proc's evaluator on small graphs: the cases of the table in section 3.5 of
 * docs/plans/2026-12-23-bridge-spike.md, what the cache runs again, errors and limits, state. */

#include "support/proc_bench.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

/* A body made outside goes through a group; the same inside a group that is used twice. */
static const char *const kThrough = R"(def d1 group
  in 101 body "in"
  out 201 body "out"
  node 1 t.move
    a = in 101
    b = none
  result 201 = 1 out
def d2 group
  out 201 body "out"
  node 1 t.box
    a = value
  node 2 group d1
    101 = 1 out
  result 201 = 2 201
def d3 root
  out 1 body "one"
  out 2 body "two"
  out 3 body "plain"
  out 4 body "through"
  out 5 float "look"
  node 10 group d2
  node 11 group d2
  node 12 t.box
    a = value
  node 13 group d1
    101 = 12 out
  node 14 t.look
    a = 13 201
    b = 12 face
  result 1 = 10 201
  result 2 = 11 201
  result 3 = 12 out
  result 4 = 13 201
  result 5 = 14 out
)";

static void test_through()
{
  Bench b(graph_text(kThrough));
  b.run_ok();
  UT_CHECK(b.ids(3).size() == 2 && b.ids(2) == b.ids(3));
  UT_CHECK(b.out(2).items[0].geo != b.out(3).items[0].geo);
  UT_CHECK(b.out(4).n < 5); /* the ref from before the group finds its element after it */

  /* each instance's ids are completed with its own group node, once */
  const PersistentId none;
  for (int i = 0; i < 2; i++) {
    const PersistentId inner = ident::derive(ident::tag::ProcNode, 1, int64_t(1), "corner", uint64_t(i), none, none);
    UT_CHECK(b.out(0).items[size_t(i)].id == complete_id(10, inner));
    UT_CHECK(b.out(1).items[size_t(i)].id == complete_id(11, inner));
  }
  UT_CHECK(b.out(0).items[1].other == b.out(0).items[0].id);

  /* equal instances run each op once; d1 is used at two depths, which share nothing */
  UT_CHECK(b.runs("t.box") == 2 && b.hits("t.box") == 1);
  UT_CHECK(b.runs("t.move") == 2 && b.hits("t.move") == 1);
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0 && b.r.stats.cache_hits == 7);

  /* one value changes: only what depends on it runs */
  b.set("d3", 12, whole(3));
  b.run_ok();
  UT_CHECK(b.runs("t.box") == 1 && b.runs("t.move") == 1 && b.runs("t.look") == 1);
  UT_CHECK(b.r.stats.op_runs == 3 && b.r.stats.cache_hits == 4);
  b.set("d2", 1, whole(3)); /* in both instances */
  b.run_ok();
  UT_CHECK(b.runs("t.box") == 1 && b.hits("t.box") == 2 && b.runs("t.move") == 1 && b.r.stats.op_runs == 2);
  b.set("d2", 1, whole(0)); /* back to what the cache still has */
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0);
}

/* Two instances read state with the same relative ids. */
static void test_state_in_instances()
{
  Bench b(graph_text(R"(def d1 group
  out 201 points "out"
  node 1 t.points
    a = value
  node 2 feedback.read.points
    initial = 1 out
  node 3 t.follow
    a = 2 value
    b = 1 out
  node 4 feedback.write.points
    pair = 2 pair
    value = 3 out
  result 201 = 3 out
def d2 root
  out 1 points "one"
  out 2 points "two"
  node 10 group d1
  node 11 group d1
  result 1 = 10 201
  result 2 = 11 201
)"));
  b.set("d1", 1, whole(2));
  b.run_ok();
  const auto one = b.ids(0), two = b.ids(1);
  const uint64_t geo = b.out(0).items[0].geo;
  UT_CHECK(one.size() == 3 && two.size() == 3 && b.out(1).items[0].geo == geo);
  for (PersistentId id : one) {
    UT_CHECK(!two.count(id));
  }
  UT_CHECK(b.state.entries.size() == 2 && view(path_text(b.state.entries[0].path)) == "10/2");
  UT_CHECK(b.runs("t.follow") == 1 && b.hits("t.follow") == 1);
  b.run_ok();
  UT_CHECK(b.ids(0) == one && b.ids(1) == two);
  UT_CHECK(b.out(0).items[0].geo == mix(1, geo, 8));
  UT_CHECK(b.r.stats.state_reads == 2 && b.runs("t.follow") == 1 && b.hits("t.follow") == 1);
}

/* A group with feedback inside a loop of its user: 20's output 2 is what the group gave last time, so it
 * may feed 20's own input. 22 is the same group outside the loop. */
static void test_feedback_in_a_loop()
{
  Bench b(graph_text(R"(def d1 group
  in 1 float "in"
  out 2 float "last"
  out 3 float "sum"
  node 10 feedback.read.float
    initial = value
  node 11 math.add
    a = 10 value
    b = in 1
  node 12 feedback.write.float
    pair = 10 pair
    value = 11 value
  result 2 = 10 value
  result 3 = 11 value
def d2 root
  out 1 float "last"
  out 2 float "sum"
  out 3 float "outside"
  node 20 group d1
    1 = 21 value
  node 21 math.add
    a = 20 2
    b = value
  node 22 group d1
    1 = value
  result 1 = 20 2
  result 2 = 20 3
  result 3 = 22 3
)"));
  b.set("d2", 21, number(1), ValueSlot::Kind::Input, 1);
  b.set("d2", 22, number(1), ValueSlot::Kind::Input, 1);
  auto got = [&](int i) { return b.r.outputs[i].value().f[0]; };
  double last = 0;
  for (int run = 1; run <= 5; run++) { /* 0 1 3 7 15 */
    b.run_ok();
    UT_CHECK(got(0) == last && got(1) == 2 * last + 1 && got(2) == run);
    last = got(1);
  }
  UT_CHECK(last == 31 && b.state.entries.size() == 2);
}

static const char *const kKeep = R"(def d1 group
  in 101 body "in"
  out 201 body "out"
  node 1 feedback.read.body
    initial = in 101
  node 2 feedback.write.body
    pair = 1 pair
    value = 1 value
  result 201 = 1 value
def d2 root
  out 1 body "out"
  node 3 t.box
    a = value
  node 4 group d1
    101 = 3 out
  result 1 = 4 201
)";

/* State holds an id from an input that is gone; then the read goes too. */
static void test_state_of_the_past()
{
  Bench b(graph_text(kKeep));
  b.run_ok();
  const auto ids = b.ids(0);
  UT_CHECK(b.state.entries.size() == 1 && b.state.entries[0].value.book().others.size() == 2);
  std::string gone = replaced(graph_text(kKeep), "  node 3 t.box\n    a = value\n", "");
  gone = replaced(gone, "101 = 3 out", "101 = 5 out");
  b.use(replaced(gone, "  result 1 =", "  node 5 t.box\n    a = value\n  result 1 ="));
  b.run_ok();
  UT_CHECK(b.ids(0) == ids && ids.size() == 2);

  const char *const other = R"(def d1 group
  out 201 float "out"
  node 1 feedback.read.float
    initial = value
  node 2 feedback.write.float
    pair = 1 pair
    value = 1 value
  result 201 = 1 value
def d2 root
  out 1 float "out"
  node 4 group d1
  result 1 = 4 201
)";
  const State before = b.state;
  b.use(graph_text(other));
  b.run_ok();
  UT_CHECK(b.r.dropped.size() == 1 && view(path_text(b.r.dropped[0].path)) == "4/1");
  UT_CHECK(view(b.r.dropped[0].why) == "the feedback read has another type now");
  UT_CHECK(b.state.entries.size() == 1 && b.state.entries[0].value.type() == kFloat);
  b.state = before;
  b.use(replaced(replaced(graph_text(other), "node 4 group", "node 5 group"), "1 = 4 201", "1 = 5 201"));
  b.run_ok();
  UT_CHECK(b.r.dropped.size() == 1 && view(b.r.dropped[0].why) == "there is no such feedback read any more");

  /* a read that exists and that nothing pulls keeps its state */
  b.state = before;
  b.use(replaced(graph_text(kKeep), "result 1 = 4 201", "result 1 = 3 out"));
  b.run_ok();
  UT_CHECK(b.r.dropped.size() == 0 && hash_state(b.state) == hash_state(before));
}

/* A group finds the last positions by id, with the feedback pair outside it. */
static void test_pair_outside()
{
  Bench b(graph_text(R"(def d1 group
  in 101 points "last"
  out 201 points "out"
  node 1 t.points
    a = value
  node 2 t.follow
    a = in 101
    b = 1 out
  result 201 = 2 out
def d2 root
  out 9 points "out"
  node 1 t.points
    a = value
  node 2 feedback.read.points
    initial = 1 out
  node 3 group d1
    101 = 2 value
  node 4 feedback.write.points
    pair = 2 pair
    value = 3 201
  result 9 = 3 201
)"));
  b.run_ok();
  const auto ids = b.ids(0);
  UT_CHECK(b.out(0).items[0].geo == mix(1, 0, 8)); /* the root's point 1 isn't the group's */
  b.run_ok();
  UT_CHECK(b.ids(0) == ids && b.out(0).items[0].geo == mix(1, mix(1, 0, 8), 8));
  UT_CHECK(b.r.stats.renames.changed_back == 1);
  b.options.rule.change_back = false;
  b.run_ok();
  UT_CHECK(b.out(0).items[0].geo == mix(1, 0, 8));
}

/* A duplicated definition has the same NodeIds, and one copy's body goes into the other; also into an
 * instance of the copy inside the first. */
static void test_duplicate()
{
  const std::string text = graph_text(R"(def d1 group
  in 101 body "in"
  out 201 body "out"
  node 1 t.box
    a = value
  node 2 t.merge
    a = in 101
    b = 1 out
  result 201 = 2 out
def d2 group
  in 101 body "in"
  out 201 body "out"
  node 1 t.box
    a = value
  node 2 t.merge
    a = in 101
    b = 1 out
  node 3 group d1
    101 = 2 out
  result 201 = 3 201
def d3 root
  out 9 body "out"
  node 1 t.box
    a = value
  node 10 group d1
    101 = 1 out
  node 11 group d2
    101 = 10 201
  result 9 = 11 201
)");
  Bench b(text);
  b.run_ok();
  UT_CHECK(b.ids(0).size() == 8);
  Bench without(text);
  without.options.rule.depth_in_id = false;
  UT_CHECK(!without.attempt());
}

/* Two place nodes on the same points; one body by two routes. */
static void test_two_places()
{
  const std::string text = graph_text(R"(def d1 root
  out 9 body "out"
  node 1 t.box
    a = value
  node 2 t.points
    a = value
  node 3 t.place
    a = 1 out
    b = 2 out
  node 4 t.place
    a = 1 out
    b = 2 out
  node 5 t.merge
    a = 3 out
    b = 4 out
  result 9 = 5 out
)");
  Bench b(text);
  b.run_ok();
  UT_CHECK(b.ids(0).size() == 4);
  UT_CHECK(b.out(0).items[1].other == b.out(0).items[0].id);
  Bench without(text);
  without.options.rule.node_in_key = false; /* node 4 gets node 3's elements */
  UT_CHECK(!without.attempt());
  b.use(replaced(text, "b = 4 out", "b = 3 out"));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "both bodies have an element; input b is from d1/3 (instance 3)"));
  UT_CHECK(b.r.error.node == 5 && view(b.r.error.instance) == "5");
}

/* Two values with equal content whose ids have other levels: node 10's points, and the same ones as a
 * document has them that they were once copied to. */
static const char *const kCopied = R"(def d1 group
  in 101 points "in"
  out 201 points "out"
  node 1 t.offset
    a = in 101
    b = none
  result 201 = 1 out
def d2 group
  in 101 points "in"
  out 201 points "made"
  out 202 points "followed"
  node 1 t.points
    a = value
  node 2 t.follow
    a = 1 out
    b = in 101
  result 201 = 1 out
  result 202 = 2 out
def d3 root
  out 1 points "moved document"
  out 2 points "followed"
  out 3 points "made"
  out 4 points "document"
  node 7 t.document
  node 8 group d1
    101 = 7 out
  node 9 group d1
    101 = 10 201
  node 10 group d2
    101 = 9 201
  result 1 = 8 201
  result 2 = 10 202
  result 3 = 10 201
  result 4 = 7 out
)";

static void test_other_levels()
{
  Bench b(graph_text(kCopied));
  b.set("d2", 1, whole(1));
  b.run_ok();
  Value rows;
  for (const Element &e : b.out(2).items) {
    rows.rows.append(SnapshotRow{e.id, {double(e.geo) / 8, 0, 0, 0}});
  }
  UT_CHECK(rows.rows.size() == 2);
  b.set("d3", 7, rows);
  for (bool levels : {true, false}) {
    b.options.rule.levels_in_hash = levels;
    b.cache.clear();
    b.run_ok();
    UT_CHECK(b.r.outputs[2].content_hash() == b.r.outputs[3].content_hash());
    UT_CHECK((b.r.outputs[2].hash() == b.r.outputs[3].hash()) == !levels);
    /* on their way back into node 10 its points get their first ids, and it finds them; the
     * document's don't, and node 9 must not have been given those */
    const uint64_t moved = mix(1, 99, 0);
    UT_CHECK(b.out(1).items[0].geo == mix(moved, levels ? 1 : 0, 8));
    UT_CHECK(b.runs("t.offset") == (levels ? 2 : 1));
  }

  /* An op that gets both sees one element, with the graph's level and pair, whichever comes first.
   * So the points it gives get their first ids on the way back into node 10, also those that it took
   * from the document. */
  b.options.rule.levels_in_hash = true;
  const std::string text = graph_text(kCopied);
  for (bool document_first : {true, false}) {
    std::string both = replaced(text, "    101 = 7 out", "    101 = 11 out");
    both = replaced(both, "  node 10 group d2\n    101 = 9 201\n",
                    std::string("  node 10 group d2\n    101 = 11 out\n  node 11 t.join_points\n") +
                        (document_first ? "    a = 7 out\n    b = 10 201\n" : "    a = 10 201\n    b = 7 out\n"));
    both = replaced(both, "op t.offset 1\n", "op t.join_points 1\nop t.offset 1\n");
    b.use(both);
    b.set("d2", 1, whole(1));
    b.set("d3", 7, rows);
    b.run_ok();
    UT_CHECK(b.ids(1) == b.ids(2) && b.ids(2) == b.ids(3) && b.ids(0) == b.ids(2));
    const uint64_t geo = b.out(2).items[0].geo;
    UT_CHECK(b.out(1).items[0].geo == mix(geo, geo, 8));
  }

  /* The copy alone has no pairs. In the root its ids are those of the graph's points, but inside
   * node 10 those have their short ids, so nothing is found there. */
  b.use(replaced(text, "    101 = 9 201", "    101 = 7 out"));
  b.set("d2", 1, whole(1));
  b.set("d3", 7, rows);
  b.run_ok();
  UT_CHECK(b.ids(1) == b.ids(2) && b.ids(2) == b.ids(3));
  UT_CHECK(b.out(1).items[0].geo == mix(b.out(3).items[0].geo, 0, 8));
}

/* A graph whose text is short and which has 2^40 instances. */
static std::string doubled(int levels)
{
  std::string defs = "def d1 group\n  out 201 float \"out\"\n  node 1 t.num\n  result 201 = 1 out\n";
  for (int i = 2; i <= levels; i++) {
    const std::string inner = "group d" + std::to_string(i - 1);
    defs += "def d" + std::to_string(i) + (i == levels ? " root" : " group") + "\n  out 201 float \"out\"\n  node 1 " +
            inner + "\n  node 2 " + inner + "\n  node 3 t.add\n    a = 1 201\n    b = 2 201\n  result 201 = 3 out\n";
  }
  return graph_text(defs);
}

static void test_limits()
{
  Bench b(doubled(6));
  b.set("d1", 1, whole(3));
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 6 && b.r.stats.cache_hits == 31 + 32 - 6);
  b.use(doubled(40));
  b.options.limits.max_steps = 200'000;
  UT_CHECK(b.fails(ErrorCode::TooLarge, "too many steps"));
  b.options.limits.max_depth = 20;
  UT_CHECK(b.fails(ErrorCode::TooLarge, "nested too deeply"));

  Bench few(graph_text(kThrough));
  few.options.limits.max_op_runs = 2;
  UT_CHECK(few.fails(ErrorCode::TooLarge, "calls too many ops"));
  few.options.limits = RunLimits();
  few.cache.clear();
  few.options.limits.max_ids = 1;
  UT_CHECK(few.fails(ErrorCode::Ids, "d2/1 (instance 10/1)"));

  /* the state of reads that nothing pulled counts too */
  Bench state(graph_text(kKeep));
  state.run_ok();
  state.options.limits.max_state = 0;
  UT_CHECK(state.fails(ErrorCode::TooLarge, "too much state"));
  UT_CHECK(hash_state(state.r.state) == hash_state(state.state) && state.r.state.entries.size() == 1);
  state.use(replaced(graph_text(kKeep), "result 1 = 4 201", "result 1 = 3 out"));
  UT_CHECK(state.fails(ErrorCode::TooLarge, "too much state"));
}

/* A chain of 200,000 nodes, which is no trouble for the program's stack. */
static void test_long_chain()
{
  const OpTable &t = element_table().table;
  Bench b;
  Definition d;
  d.label = "root";
  const int count = 200'000;
  for (int i = 1; i <= count; i++) {
    Node n;
    n.id = i;
    n.op = t.find_op("t.add");
    n.inputs.append(Input{0, i > 1 ? Source::node(i - 1, 0) : Source::value()});
    n.inputs.append(Input{1, Source::value()});
    d.nodes.append(std::move(n));
  }
  d.outs.append(InterfaceSocket{count + 1, kFloat, "out"});
  d.results.append(Input{count + 1, Source::node(count, 0)});
  b.program.defs.append(std::move(d));
  b.program.root = 0;
  Error error;
  UT_CHECK(check(b.program, t, Limits(), b.layout, error));
  Vector<ValueSlot> slots;
  value_slots(b.program, t, 0, slots);
  b.values.defs.resize(1);
  double want = 1;
  for (size_t i = 0; i < slots.size(); i++) {
    b.values.defs[0].append(slots[i].type == kInt ? whole(0) : number(1));
  }
  for (int i = 0; i < count; i++) {
    want = std::fmod(2 * want + 1, 7);
  }
  b.run_ok();
  UT_CHECK(b.out(0).n == want && b.r.stats.op_runs == count);
}

static const char *const kDivide = R"(def d1 group
  in 101 float "by"
  out 201 float "out"
  node 1 math.div
    a = value
    b = in 101
  result 201 = 1 value
def d2 root
  in 1 float "by"
  out 2 float "out"
  node 3 group d1
    101 = in 1
  result 2 = 3 201
)";

/* What a wrong op may do. */
static void test_errors()
{
  Bench b(graph_text(kDivide));
  b.set("d1", 1, number(1), ValueSlot::Kind::Input, 0);
  b.values.inputs[0] = number(4);
  b.run_ok();
  UT_CHECK(b.out(0).n == 0.25);
  b.values.inputs[0] = number(0);
  for (int i = 0; i < 2; i++) { /* an error isn't cached */
    UT_CHECK(b.fails(ErrorCode::NotFinite, "d1/1 (instance 3/1): output value isn't a finite number"));
    UT_CHECK(b.r.stats.op_runs == 1 && b.r.error.def == 0);
  }

  OpTable t;
  string why;
  TypeDef body;
  body.name = "body";
  body.fns = test::detail::element_fns();
  const TypeId type = t.add_type(body, why);
  body.name = "same";
  body.fns.rename = [](const Object &o, const IdMap &, string &) {
    Elements v = static_cast<const Elements &>(o);
    for (Element &e : v.items) {
      e.id = document_id(1);
    }
    return make_object(std::move(v));
  };
  const TypeId same = t.add_type(body, why);
  auto one = [](OpCall &c, PersistentId a, PersistentId b) {
    Elements e;
    e.items = {Element{a, {}, 1}, Element{b, {}, 1}};
    c.give(0, make_object(std::move(e)));
  };
  static auto give = one;
  const struct {
    const char *name;
    TypeId type;
    OpFn fn;
    ErrorCode code;
    const char *message;
  } ops[] = {
      {"bad.foreign", type, [](OpCall &c) { give(c, c.make_id(1), document_id(1)); }, ErrorCode::Ids, "id"},
      {"bad.twice", type, [](OpCall &c) { PersistentId id = c.make_id(1); give(c, id, id); }, ErrorCode::Ids, "id"},
      {"bad.nothing", type, [](OpCall &) {}, ErrorCode::OpFailed, "wasn't given"},
      {"bad.none", type, nullptr, ErrorCode::NoFunction, "bad.none has no function"},
      {"bad.rename", same, [](OpCall &c) { give(c, c.make_id(1), c.make_id(2)); }, ErrorCode::Ids, "leaves the group"},
      {"good.make", type, [](OpCall &c) { give(c, c.make_id(1), c.make_id(2)); }, ErrorCode::None, ""},
  };
  for (const auto &op : ops) {
    UT_CHECK(t.add_op(make_op(op.name, 1, {}, {{"out", op.type}}), why) >= 0);
    const_cast<OpDef *>(t.op(t.find_op(op.name)))->fn = op.fn;
  }
  for (const auto &op : ops) {
    const std::string name = op.type == same ? "same" : "body";
    Bench bad;
    bad.table = &t;
    bad.use(graph_text("def d1 group\n  out 201 " + name + " \"out\"\n  node 1 " + op.name +
                       "\n  result 201 = 1 out\ndef d2 root\n  out 1 " + name +
                       " \"out\"\n  node 2 group d1\n  result 1 = 2 201\n"));
    UT_CHECK(op.code == ErrorCode::None ? bad.attempt() : bad.fails(op.code, op.message));
  }
}

/* A saved state is read back as it was, and nothing that isn't one is accepted. */
static void test_state_text()
{
  Bench b(graph_text(R"(def d1 group
  out 201 body "out"
  node 1 t.box
    a = value
  result 201 = 1 out
def d2 group
  in 101 body "in"
  out 201 body "out"
  node 1 feedback.read.body
    initial = in 101
  node 2 feedback.write.body
    pair = 1 pair
    value = 1 value
  result 201 = 1 value
def d3 root
  out 1 body "out"
  node 3 group d1
  node 4 group d2
    101 = 3 201
  result 1 = 4 201
)"));
  b.run_ok();
  const OpTable &t = element_table().table;
  const string saved = write_state(t, b.state);
  UT_CHECK(b.state.entries[0].value.book().pairs.size() == 2);
  State back;
  Error error;
  UT_CHECK(read_state(view(saved), t, Limits(), back, error));
  UT_CHECK(hash_state(back) == hash_state(b.state) && write_state(t, back) == saved);
  back = State();
  UT_CHECK(!(hash_state(back) == hash_state(b.state)));
  UT_CHECK(read_state(view(write_state(t, back)), t, Limits(), back, error) && back.entries.size() == 0);

  Random rng(5);
  int accepted = 0;
  for (int i = 0; i < 20000; i++) {
    std::string bad(view(saved));
    for (int n = 1 + rng.below(3); n > 0; n--) {
      const size_t at = size_t(rng.below(int(bad.size())));
      switch (rng.below(4)) {
      case 0:
        bad[at] = char(rng.below(256));
        break;
      case 1:
        bad[at] = "0123456789abcdef/ \"\n"[rng.below(20)];
        break;
      case 2:
        bad.erase(at, size_t(1 + rng.below(40)));
        break;
      default:
        bad.insert(at, bad.substr(size_t(rng.below(int(bad.size()))), size_t(rng.below(80))));
        break;
      }
      if (bad.empty()) {
        bad = " ";
      }
    }
    State read;
    if (bad != view(saved) && read_state(bad, t, Limits(), read, error)) {
      UT_CHECK(view(write_state(t, read)) == bad);
      b.state = read; /* it can still be run */
      b.attempt();
      accepted++;
    }
  }
  printf("%d of 20000 damaged states are still states\n", accepted);
}

static void test_convert()
{
  auto to_int = [](double v) { return convert(number(v), kInt).i; };
  UT_CHECK(to_int(2.9) == 2 && to_int(-2.9) == -2 && to_int(1e300) == INT64_MAX && to_int(-1e300) == INT64_MIN);
  UT_CHECK(to_int(0x1p63) == INT64_MAX && to_int(-0x1p63) == INT64_MIN && to_int(0x1p62) == (int64_t(1) << 62));
  UT_CHECK(convert(whole(-3), kFloat).f[0] == -3 && convert(Value(), kInt).is_none());
}

int main()
{
  test_through();
  test_state_in_instances();
  test_feedback_in_a_loop();
  test_state_of_the_past();
  test_pair_outside();
  test_duplicate();
  test_two_places();
  test_other_levels();
  test_limits();
  test_long_chain();
  test_errors();
  test_state_text();
  test_convert();
  return ut_test_end();
}
