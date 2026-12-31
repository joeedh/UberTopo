/* Enums as sockets (coredcc's docs/plans/2026-12-24-enum-sockets.md, section 6): inputs and outputs of ops and
 * groups, the socket types that register_proc_graphs() makes for them, and stored keys that aren't items. No op of
 * proc/ has such a socket yet, so the ops are the test's own. */

#include "proc_graph_from_text.h"
#include "proc_list_edits.h"

#include "../support/proc/spike_ops.h"

#include "ubertopo/proc/run/run.h"

using namespace ubertopo;

namespace {

using Code = dcc::ProcError::Code;

/* ---- the ops ---- */

/* What a build of the program has. A file from one of them is loaded by another one. */
struct Build {
  proc::Vector<proc::string> sides = {"left", "right", "both"};
  /* side.row, side.name */
  bool ops = true;
};

/* A row of points on one side of the x axis or on both, moved along by the optional turn. */
void make_row(proc::OpCall &c)
{
  const int64_t side = c.input(0).value().i;
  const double along = !c.given(1) ? 0 : c.input(1).value().i == 0 ? 0.25 : 0.5;
  spike::Points out;
  for (int64_t n = 0; n < c.input(2).value().i; n++) {
    for (int64_t s = 0; s < 2; s++) {
      if (side == s || side == 2) {
        out.items.append(spike::PathPoint{c.make_id(n, s), litestl::math::double3(double(n) + along, s ? -1 : 1, 0)});
      }
    }
  }
  c.give(0, proc::make_object(std::move(out)));
  proc::Value other = c.input(0).value();
  other.i = side == 2 ? 2 : 1 - side;
  c.give(1, std::move(other));
}

/* The turn's op has another enum with the same items as a side's first two. */
void turn_number(proc::OpCall &c)
{
  c.give_number(0, double(c.input(0).value().i));
}

proc::OpTable enum_table(const Build &build = {})
{
  using ubertopo::test::input;
  using ubertopo::test::make_op;
  proc::OpTable t = spike_ops_table();
  if (!build.ops) {
    return t;
  }
  proc::string why;
  proc::TypeDef def;
  def.kind = proc::TypeKind::Enum;
  def.name = "side";
  def.items = build.sides;
  const proc::TypeId side = t.add_type(def, why);
  def.name = "turn";
  def.items = proc::Vector<proc::string>{"left", "right"};
  const proc::TypeId turn = t.add_type(def, why);
  proc::InputDef right = input("side", side);
  right.default_value.type = side;
  right.default_value.i = 1;
  proc::OpDef op = make_op("side.row", 1, {right, input("turn", turn, true), input("count", proc::kInt)},
                           {{"points", t.find_type("points")}, {"other", side}});
  op.fn = make_row;
  UT_CHECK(t.add_op(op, why) >= 0);
  op = make_op("turn.number", 1, {input("turn", turn)}, {{"number", proc::kFloat}});
  op.fn = turn_number;
  UT_CHECK(t.add_op(op, why) >= 0);
  return t;
}

struct EnumDoc : SpikeDoc {
  explicit EnumDoc(const Build &build = {}) : SpikeDoc(Table{enum_table(build)}) {}
};

/* ---- the document ---- */

/* The side goes through d2 into d1, and d1's other side into its second instance. */
const char *const kText = R"(ubertopo-proc 1
op side.row 1
def d1 group
  in 1 side "side"
  in 2 turn "turn"
  out 3 points "points"
  out 4 side "other"
  node 10 side.row
    side = in 1
    turn = in 2
    count = value
  result 3 = 10 points
  result 4 = 10 other
def d2 group
  in 1 side "side"
  out 2 points "near"
  out 3 points "far"
  out 4 side "other"
  node 10 group d1
    1 = in 1
    2 = none
  node 11 group d1
    1 = 10 4
    2 = value
  result 2 = 10 3
  result 3 = 11 3
  result 4 = 11 4
def d3 root
  in 1 side "side"
  out 2 points "near"
  out 3 points "far"
  out 4 side "other"
  out 5 side "said"
  out 6 points "own"
  out 7 points "given"
  node 20 group d2
    1 = value
  node 21 side.row
    side = value
    turn = none
    count = value
  node 22 side.row
    side = in 1
    turn = none
    count = value
  result 2 = 20 2
  result 3 = 20 3
  result 4 = 20 4
  result 5 = value
  result 6 = 21 points
  result 7 = 22 points
end
)";

bool has(const std::string &text, const std::string &part)
{
  if (text.find(part) != std::string::npos) {
    return true;
  }
  fprintf(stderr, "--- not there\n%s\n--- in\n%s\n---\n", part.c_str(), text.c_str());
  return false;
}

cd::PropValue text_value(const char *v)
{
  return cd::PropValue::ofString(v);
}

/* The document of kText, and a bridge that is kept. */
struct Rows {
  EnumDoc d;
  TextGraphs t;
  Graph root, outer, inner;
  KeptBridge k{d};

  Rows() : t(graphs_from_text(d, kText)), root(t.root()), outer(t.at("d2")), inner(t.at("d1"))
  {
    UT_CHECK(ok(inner.def->setLiteral(cd::NodeId{10}, "count", cd::PropValue::ofInt(3))));
    set(outer, 11, key(2), "right");
    set(root, 20, key(1), "left");
    set(root, 21, "side", "both");
    UT_CHECK(ok(root.def->setLiteral(cd::NodeId{21}, "count", cd::PropValue::ofInt(1))));
    UT_CHECK(ok(root.def->setLiteral(cd::NodeId{22}, "count", cd::PropValue::ofInt(2))));
    set(root, kOutputNode, key(5), "right");
  }
  /* An undo step. */
  void set(const Graph &g, int64_t node, const std::string &input, const cd::PropValue &v)
  {
    UT_CHECK(d.edit(g, "literal", [&](cd::GraphEdit &e) { return e.setLiteral(cd::NodeId{node}, input, v); }));
  }
  void set(const Graph &g, int64_t node, const std::string &input, const char *item)
  {
    set(g, node, input, text_value(item));
  }
};

/* A literal as a file may have it, without coredcc's checks. */
void store(const Graph &g, int64_t node, const std::string &input, const cd::PropValue &v)
{
  cd::NodeValues values;
  values.append(cd::NodeValue{input.c_str(), v});
  UT_CHECK(ok(g.def->restoreValues(cd::NodeId{node}, false, input, values)));
}

/* The hashes of the root's outputs. */
std::string hashes(const proc::RunResult &r)
{
  proc::string out;
  for (const proc::Datum &o : r.outputs) {
    proc::append_hash(out, o.content_hash());
    out += '\n';
  }
  return str(out);
}

std::string run(const proc::Program &program, const proc::OpTable &table, const proc::Layout &layout,
                const proc::RunValues &values, proc::Cache &cache, proc::RunResult &r)
{
  if (!proc::run(program, table, layout, values, proc::State(), cache, proc::RunOptions(), r)) {
    fprintf(stderr, "%s\n", r.error.describe().c_str());
    UT_CHECK(false);
  }
  return hashes(r);
}

/* Runs a document's program, and what its two texts say with a table that coredcc never saw. */
std::string run_both(const dcc::ProcGraph &g, const proc::OpTable &table)
{
  proc::Cache cache, other_cache;
  proc::RunResult r, other;
  const std::string got = run(g.program, table, g.layout, g.values, cache, r);
  const proc::OpTable plain = enum_table();
  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  proc::Error error;
  if (!proc::read_graph(proc::view(g.graph.text), plain, proc::Limits(), program, layout, error) ||
      !proc::read_values(proc::view(g.run), program, plain, layout, g.graph.hash, proc::Limits(), values, error))
  {
    fprintf(stderr, "%s\n", error.describe().c_str());
    UT_CHECK(false);
    return got;
  }
  UT_CHECK(same(run(program, plain, layout, values, other_cache, other), got));
  return got;
}

/* ---- translating and running ---- */

void test_set_run_and_load()
{
  Rows a;
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && a.k.b.warnings().size() == 0);
  const dcc::ProcGraph &g = a.k.b.graph();
  UT_CHECK(same(str(g.graph.text), kText));
  UT_CHECK(has(str(g.run), "value d3/20.1 left\n") && has(str(g.run), "value d3/21.side both\n") &&
           has(str(g.run), "value d2/11.2 right\n") && has(str(g.run), "input 1 left\n"));
  const std::string first = run_both(g, a.d.table);

  /* what the enums say is what was made: near on the left, far on the right and turned */
  proc::Cache cache;
  proc::RunResult r;
  run(g.program, a.d.table, g.layout, g.values, cache, r);
  auto points = [&](int output) { return static_cast<const spike::Points &>(*r.outputs[output].object()).items; };
  UT_CHECK(r.outputs.size() == 6 && points(0).size() == 3 && points(1).size() == 3 && points(4).size() == 2);
  UT_CHECK(points(0)[1].pos[1] == 1 && points(0)[1].pos[0] == 1);
  UT_CHECK(points(1)[1].pos[1] == -1 && points(1)[1].pos[0] == 1.5);
  UT_CHECK(r.outputs[2].value().i == 0 && r.outputs[3].value().i == 1);

  /* the key is what is stored, so a file has it */
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(a.d.lib);
  UT_CHECK(ok(file.status()));
  EnumDoc b;
  UT_CHECK(ok(cd::loadLibrary(b.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
  const Text loaded = b.good(b.named("d3").h);
  UT_CHECK(same(loaded.graph, str(g.graph.text)) && same(loaded.run, str(g.run)));
  UT_CHECK(same(run_both(loaded.all, b.table), first));

  /* the number of an item is as good as its key */
  a.set(a.root, 20, key(1), cd::PropValue::ofEnum(1));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "value d3/20.1 right\n"));
  UT_CHECK(a.d.undo() && a.k.translate(a.root.h) && same(run_both(a.k.b.graph(), a.d.table), first));
}

void test_defaults()
{
  Rows a;
  /* of the op, which isn't the enum's first item */
  a.set(a.root, 21, "side", cd::PropValue());
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "    side = value\n    turn = none\n") &&
           has(a.k.got, "value d3/21.side right\n"));
  /* of a group: the first item, as nothing in it accepts none, and then the interface's default */
  a.set(a.root, 20, key(1), cd::PropValue());
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "value d3/20.1 left\n"));
  auto set_default = [&](const Graph &g, const cd::PropValue &v) {
    UT_CHECK(a.d.edit(g, "default", [&](cd::GraphEdit &e) { return e.setInterfaceDefault(1, v); }));
  };
  set_default(a.outer, text_value("both"));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "value d3/20.1 both\n"));
  /* of the root */
  set_default(a.root, text_value("right"));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "input 1 right\n"));
  /* of a result */
  a.set(a.root, kOutputNode, key(5), cd::PropValue());
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "value d3/5 left\n"));

  /* an optional input: none, until there is a value in use */
  a.set(a.root, 21, "turn", "left");
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "    side = value\n    turn = value\n") &&
           has(a.k.got, "value d3/21.turn left\n"));
  UT_CHECK(ok(a.root.def->useLiteral(cd::NodeId{21}, "turn", false)));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && has(a.k.got, "    side = value\n    turn = none\n"));
}

/* Only what depends on the key is made and run again. */
void test_change_key()
{
  Rows a;
  UT_CHECK(a.k.translate(a.root.h) && a.k.good);
  proc::Cache cache;
  const int row = a.d.table.find_op("side.row");
  auto row_runs = [&] {
    proc::RunResult r;
    const dcc::ProcGraph &g = a.k.b.graph();
    run(g.program, a.d.table, g.layout, g.values, cache, r);
    return r.stats.runs_of[row];
  };
  const std::string first = a.k.got;
  UT_CHECK(row_runs() == 4 && row_runs() == 0);
  a.set(a.root, 21, "side", "left");
  UT_CHECK(a.k.did_only(a.root.h, 0, 0, 1) && a.k.good && has(a.k.got, "value d3/21.side left\n") && row_runs() == 1);
  a.set(a.root, 20, key(1), "both"); /* both instances in d2 */
  UT_CHECK(a.k.did_only(a.root.h, 0, 0, 1) && a.k.good && row_runs() == 2);
  a.set(a.outer, 11, key(2), "left"); /* the second one. d3 uses d2, so its values are collected too */
  UT_CHECK(a.k.did_only(a.root.h, 0, 0, 2) && a.k.good && row_runs() == 1);
  UT_CHECK(a.d.undo() && a.d.undo() && a.d.undo());
  UT_CHECK(a.k.translate(a.root.h) && same(a.k.got, first) && row_runs() == 0);
}

/* ---- keys that aren't items ---- */

const char *const kSideItems =
    "a socket of type 'proc.side' can't be 'flat', which isn't one of its items: left, right, both";
const char *const kTurnItems =
    "a socket of type 'proc.turn' can't be 'flat', which isn't one of its items: left, right";

void test_bad_keys()
{
  Rows a;
  UT_CHECK(a.k.translate(a.root.h) && a.k.good);
  const std::string first = run_both(a.k.b.graph(), a.d.table), texts = a.k.got;
  const struct {
    const char *what;
    Graph graph;
    int64_t node;
    std::string input;
    cd::PropValue good;
    std::string want;
  } places[] = {
      {"an input", a.root, 21, "side", text_value("both"), std::string("d3/21: input side: ") + kSideItems},
      {"an optional input", a.root, 21, "turn", cd::PropValue(), std::string("d3/21: input turn: ") + kTurnItems},
      {"a group's input", a.root, 20, key(1), text_value("left"), std::string("d3/20: input 1: ") + kSideItems},
      {"further in", a.outer, 11, key(2), text_value("right"), std::string("d2/11: input 2: ") + kTurnItems},
      {"a result", a.root, kOutputNode, key(5), text_value("right"), std::string("d3/901: result 5: ") + kSideItems}};
  for (const auto &p : places) {
    auto broken = [&] {
      const bool right = a.k.translate(a.root.h) && !a.k.good && a.k.b.error().code == Code::Key &&
                         a.k.b.error().block == p.graph.id && a.k.b.error().node == p.node && has(a.k.got, p.want);
      if (!right) {
        fprintf(stderr, "  wrong: %s\n%s", p.what, a.k.got.c_str());
      }
      UT_CHECK(right);
    };
    store(p.graph, p.node, p.input, text_value("flat"));
    broken();
    broken(); /* nothing changed, and it says so again */
    a.set(p.graph, p.node, p.input, p.good);
    UT_CHECK(a.k.translate(a.root.h) && a.k.good && same(a.k.got, texts));
    UT_CHECK(same(run_both(a.k.b.graph(), a.d.table), first));
  }

  /* one that is out of use, or behind a link, does no harm */
  cd::NodeValues off;
  off.append(cd::NodeValue{"turn", text_value("flat"), 0, true});
  UT_CHECK(ok(a.root.def->restoreValues(cd::NodeId{21}, false, "turn", off)));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && same(a.k.got, texts));
  store(a.outer, 10, key(1), text_value("flat"));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && same(a.k.got, texts));

  /* Of two, the lower node is named. The error moves with the key, though it says the same. */
  store(a.root, 22, "turn", text_value("flat"));
  store(a.root, 21, "turn", text_value("flat"));
  UT_CHECK(a.k.translate(a.root.h) && !a.k.good && a.k.b.error().node == 21);
  store(a.root, 22, "turn", text_value("left"));
  UT_CHECK(a.k.translate(a.root.h) && !a.k.good && a.k.b.error().node == 21);
  store(a.root, 22, "turn", text_value("flat"));
  store(a.root, 21, "turn", text_value("left"));
  UT_CHECK(a.k.translate(a.root.h) && !a.k.good && a.k.b.error().node == 22);
}

/* An interface's default counts where it is used. */
void test_bad_defaults()
{
  Rows a;
  UT_CHECK(a.k.translate(a.root.h) && a.k.good);
  const std::string texts = a.k.got;
  const std::string want = std::string(": the default of input side: ") + kSideItems;
  auto broken = [&](const Graph &g, const char *name) {
    for (int i = 0; i < 2; i++) {
      UT_CHECK(a.k.translate(a.root.h) && !a.k.good && a.k.b.error().code == Code::Key && a.k.b.error().block == g.id &&
               a.k.b.error().node == 1 && has(a.k.got, name + want));
    }
  };
  UT_CHECK(ok(a.outer.def->restoreInterfaceDefault(1, text_value("flat"))));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && same(a.k.got, texts)); /* node 20 has a literal */
  a.set(a.root, 20, key(1), cd::PropValue());
  broken(a.outer, "d2/1");
  UT_CHECK(ok(a.outer.def->setInterfaceDefault(1, text_value("left"))));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && same(a.k.got, texts));

  UT_CHECK(ok(a.root.def->restoreInterfaceDefault(1, text_value("flat"))));
  broken(a.root, "d3/1");
  UT_CHECK(ok(a.root.def->setInterfaceDefault(1, cd::PropValue())));
  UT_CHECK(a.k.translate(a.root.h) && a.k.good && same(a.k.got, texts));

  /* an input that accepts none: not silently none */
  UT_CHECK(ok(a.inner.def->restoreInterfaceDefault(2, text_value("flat"))));
  UT_CHECK(a.k.translate(a.root.h) && !a.k.good &&
           has(a.k.got, std::string("d1/2: the default of input turn: ") + kTurnItems));
}

/* A file from a build whose enum had one more item. */
void test_item_gone()
{
  Build old;
  old.sides = {"left", "right", "both", "flat"};
  EnumDoc a(old);
  const TextGraphs t = graphs_from_text(a, kText);
  UT_CHECK(ok(t.root().def->setLiteral(cd::NodeId{21}, "side", text_value("flat"))));
  const Text before = a.good(t.root().h);
  UT_CHECK(has(before.run, "value d3/21.side flat\n"));
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(a.lib);
  UT_CHECK(ok(file.status()));
  auto load = [&](Doc &d, const std::vector<uint8_t> &bytes) {
    UT_CHECK(ok(cd::loadLibrary(d.ctx, std::span<const uint8_t>(bytes.data(), bytes.size())).status()));
  };
  const std::vector<uint8_t> bytes(file->data(), file->data() + file->size());

  /* its build, and one that registers the ops when the document is there already */
  for (const bool late : {false, true}) {
    Build now;
    now.ops = !late;
    EnumDoc d(now);
    load(d, bytes);
    const Graph root = d.named("d3");
    KeptBridge k(d);
    if (late) {
      UT_CHECK(k.translate(root.h) && !k.good && k.b.error().code == Code::UnknownType);
      d.own->table = enum_table();
      UT_CHECK(ok(dcc::register_proc_graphs(d.rt, d.table, d.snapshots)));
    }
    UT_CHECK(k.translate(root.h) && !k.good && k.b.error().code == Code::Key &&
             has(k.got, std::string("d3/21: input side: ") + kSideItems));
    UT_CHECK(ok(root.def->setLiteral(cd::NodeId{21}, "side", text_value("both"))));
    UT_CHECK(k.translate(root.h) && k.good && same(str(k.b.graph().graph.text), before.graph));
    UT_CHECK(has(k.got, "value d3/21.side both\n"));
  }
  /* the document kept the key */
  EnumDoc again(old);
  load(again, bytes);
  UT_CHECK(same(again.good(again.named("d3").h).run, before.run));
}

/* Inputs of other types have no such error: a literal of another kind of value isn't in use. A warning says so. */
void test_other_types()
{
  Rows a;
  const Graph &g = a.root;
  UT_CHECK(ok(g.def->insertNode(node_state(30, "proc.body.box"))));
  UT_CHECK(a.k.translate(g.h) && a.k.good);
  const std::string texts = a.k.got;
  for (const cd::PropValue &v : {text_value("flat"), cd::PropValue::ofBool(true), cd::PropValue::ofVec3(1, 2, 3)}) {
    store(g, 30, "size_x", v);
    UT_CHECK(ok(g.def->checkLiteral(*g.def->node(cd::NodeId{30}), "size_x")));
    UT_CHECK(a.k.translate(g.h) && a.k.good && a.k.b.warnings().size() == 1);
    const std::string warning = lines(a.k.b.warnings());
    UT_CHECK(has(warning, "d3/30: the value of input size_x (") && has(warning, "the input has the type float now"));
    UT_CHECK(same(a.k.got, warning + texts));
  }
  store(g, 21, "side", cd::PropValue::ofInt(7)); /* also at an enum: a number isn't a key */
  UT_CHECK(ok(g.def->checkLiteral(*g.def->node(cd::NodeId{21}), "side")));
  UT_CHECK(a.k.translate(g.h) && a.k.good && has(a.k.got, "value d3/21.side right\n"));
}

/* ---- links ---- */

void test_links()
{
  Rows a;
  const Graph &g = a.root;
  UT_CHECK(ok(g.def->insertNode(node_state(30, "proc.turn.number"))));
  UT_CHECK(ok(g.def->link({cd::NodeId{21}, "other"}, {cd::NodeId{22}, "side"}).status()));
  UT_CHECK(a.k.translate(g.h) && a.k.good && has(a.k.got, "    side = 21 other\n"));
  /* the keys "left" and "right" are in both */
  const cd::Status s = g.def->link({cd::NodeId{21}, "other"}, {cd::NodeId{30}, "turn"}).status();
  UT_CHECK(s.code() == cd::StatusCode::TypeMismatch);
  UT_CHECK(!g.def->link({cd::NodeId{21}, "other"}, {cd::NodeId{30}, "number"}).ok());
  UT_CHECK(!g.def->link({cd::NodeId{21}, "other"}, {cd::NodeId{21}, "count"}).ok());
  /* one that a file has */
  cd::LinkState l;
  l.id = cd::LinkId{77};
  l.from = cd::NodeId{21};
  l.fromKey = "other";
  l.to = cd::NodeId{30};
  l.toKey = "turn";
  UT_CHECK(ok(g.def->insertLink(l)));
  UT_CHECK(a.k.translate(g.h) && !a.k.good && a.k.b.error().ir == proc::ErrorCode::NoConversion &&
           a.k.b.error().node == 30);
}

/* ---- registering ---- */

void test_registering()
{
  using ubertopo::test::input;
  using ubertopo::test::make_op;
  Rows a;
  cd::Runtime &rt = a.d.rt;
  const cd::NodeTypeRegistry &types = rt.ext<cd::NodeTypeRegistry>();
  const cd::SocketTypeRegistry &sockets = rt.ext<cd::SocketTypeRegistry>();
  const cd::SocketType *side = sockets.find("proc.side");
  UT_CHECK(side && side->enumMeta() && side->enumMeta()->items.size() == 3 && side->enumMeta()->items[2].value == 2);
  const cd::NodeType *row = types.find("proc.side.row");
  UT_CHECK(row && row->inputs[0].type == side && row->outputs[1].type == side &&
           same(str(row->inputs[0].defaultValue.asString()), "right"));
  const int count = types.size();

  /* the same table, and another one with the same type and an op of its own */
  const dcc::ProcSnapshots &paths = a.d.snapshots;
  UT_CHECK(ok(dcc::register_proc_graphs(rt, a.d.table, paths)) && types.size() == count);
  proc::string why;
  proc::OpTable more = enum_table();
  const proc::OpDef name = make_op("side.name", 1, {input("side", more.find_type("side"))}, {{"name", proc::kString}});
  UT_CHECK(more.add_op(name, why) >= 0);
  UT_CHECK(ok(dcc::register_proc_graphs(rt, more, paths)) && types.size() == count + 1);
  UT_CHECK(types.find("proc.side.name")->inputs[0].type == side);

  /* other items, another order, fewer */
  const proc::Vector<proc::string> others[] = {
      {"left", "right", "none_of_them"}, {"right", "left", "both"}, {"left", "right"}};
  for (const proc::Vector<proc::string> &items : others) {
    Build build;
    build.sides = items;
    proc::OpTable t = enum_table(build);
    UT_CHECK(t.add_op(make_op("side.fresh", 1, {}, {{"side", t.find_type("side")}}), why) >= 0);
    const cd::Status s = dcc::register_proc_graphs(rt, t, paths);
    UT_CHECK(s.code() == cd::StatusCode::AlreadyExists &&
             has(s.message(), "the socket type proc.side is registered with other items"));
    UT_CHECK(types.size() == count + 1);
  }
  UT_CHECK(a.k.translate(a.root.h) && a.k.good);
}

/* What can be known before leaves nothing registered. */
void test_refused_registering()
{
  using ubertopo::test::input;
  using ubertopo::test::make_op;
  proc::string why;
  auto refused = [&](cd::Runtime &rt, const proc::OpTable &t, cd::StatusCode code, const char *want) {
    const cd::Status s = dcc::register_proc_graphs(rt, t, path_snapshots());
    UT_CHECK(s.code() == code && has(s.message(), want));
    const cd::SocketTypeRegistry &sockets = rt.ext<cd::SocketTypeRegistry>();
    UT_CHECK(!sockets.find("proc.turn") && !sockets.find("proc.points"));
    UT_CHECK(!rt.ext<cd::GraphKindRegistry>().has(dcc::kProcKind));
    UT_CHECK(!rt.ext<cd::NodeTypeRegistry>().find("proc.body.box"));
  };
  {
    cd::Runtime rt;
    UT_CHECK(ok(cd::registerGraphBlocks(rt)));
    proc::OpTable t = enum_table();
    UT_CHECK(t.add_op(make_op("test.sink", 1, {input("length", t.find_type("side"))}, {}), why) >= 0);
    refused(rt, t, cd::StatusCode::InvalidArgument, "is reserved");
    UT_CHECK(ok(dcc::register_proc_graphs(rt, enum_table(), path_snapshots())));
  }
  {
    /* the names are taken by types of another sort */
    cd::Runtime rt;
    UT_CHECK(ok(cd::registerGraphBlocks(rt)));
    UT_CHECK(ok(rt.ext<cd::SocketTypeRegistry>().addNamedPayloadType("proc.side").status()));
    refused(rt, enum_table(), cd::StatusCode::AlreadyExists,
            "the socket type proc.side is registered, and isn't an enum");
  }
  {
    cd::Runtime rt;
    UT_CHECK(ok(cd::registerGraphBlocks(rt)));
    UT_CHECK(ok(rt.ext<cd::SocketTypeRegistry>()
                    .addEnumType("proc.body", cd::PropertyDef::enumProp("item").item("one", 0))
                    .status()));
    refused(rt, enum_table(), cd::StatusCode::AlreadyExists, "the socket type proc.body is registered with a literal");
  }
}

} // namespace

int main()
{
  test_set_run_and_load();
  test_defaults();
  test_change_key();
  test_bad_keys();
  test_bad_defaults();
  test_item_gone();
  test_other_types();
  test_links();
  test_registering();
  test_refused_registering();
  return ut_test_end();
}
