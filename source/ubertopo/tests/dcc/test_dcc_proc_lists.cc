/* Lists of records in a document (dcc/proc/, docs/plans/2026-12-23-evaluator-core/lists.md): a node's
 * parameter that is a list, edited with coredcc's commands, and lists on links. Also stored values that
 * don't fit their parameter's definition (PD-016). proc/ alone is tested in test_proc_lists.cc. */

#include "proc_spike_dcc.h"

#include "ubertopo/dcc/proc/payload.h"
#include "ubertopo/proc/list.h"
#include "ubertopo/proc/run.h"

#include "coredcc/command/list_commands.h"
#include "coredcc/command/set_property.h"

#include <map>

using namespace ubertopo;

namespace {

using Code = dcc::ProcError::Code;

/* ---- the table ---- */

/* What a build of the program has. A file from one of them is loaded by another one. */
struct Build {
  /* The corner has a field "bulge". */
  bool bulge = false;
  /* The items of the enum "style". */
  proc::Vector<proc::string> styles = {"mitre", "round"};
  /* num.pick: "count" is a string, or a block. */
  bool count_is_text = false, count_is_block = false;
};

/* A name for each entry, made from its id: what an op would name its elements by. */
void entry_names(proc::OpCall &c)
{
  const proc::Records r = c.records(0, 0);
  if (!r) {
    return;
  }
  proc::Value out;
  out.type = proc::kString;
  for (int e = 0; e < r.size(); e++) {
    proc::append_hash(out.s, c.make_id(r.names[e]));
    out.s += ' ';
  }
  c.give(0, std::move(out));
}

void echo(proc::OpCall &c)
{
  if (const proc::Records r = c.records(0, 0)) {
    c.give(0, r.list);
  }
}

proc::OpTable list_table(const Build &build = {})
{
  using ubertopo::test::input;
  using ubertopo::test::make_op;
  proc::OpTable t;
  proc::string why;
  UT_CHECK(proc::add_number_ops(t, why)); /* for the script */
  proc::TypeDef style;
  style.name = "style";
  style.kind = proc::TypeKind::Enum;
  style.items = build.styles;
  const proc::TypeId styles = t.add_type(style, why);
  proc::TypeDef block;
  block.name = "sketch";
  block.kind = proc::TypeKind::Snapshot;
  block.row = "point";
  block.columns = 1;
  const proc::TypeId blocks = t.add_type(block, why);
  UT_CHECK(styles >= 0 && blocks >= 0);
  proc::Value half, round;
  half.type = proc::kFloat;
  half.f[0] = 0.5;
  round.type = styles;
  round.i = 1;
  proc::ListDef corner{"corner", {{"at", proc::kVec2, {}}, {"key", proc::kInt, {}}, {"style", styles, round}}, "key"};
  if (build.bulge) {
    corner.fields.append(proc::FieldDef{"bulge", proc::kFloat, half});
  }
  const proc::TypeId corners = t.add_list(corner, why);
  const proc::TypeId widths = t.add_list(proc::ListDef{"width", {{"station", proc::kFloat, {}}, {"width", proc::kFloat, half}}, ""}, why);
  UT_CHECK(corners >= 0 && widths >= 0);

  proc::OpDef op = make_op("corner.names", 1, {input("before", corners, true)}, {{"names", proc::kString}},
                           {{"corners", corners, false, proc::Value()}});
  op.fn = entry_names;
  UT_CHECK(t.add_op(op, why) >= 0);
  op = make_op("corner.echo", 1, {input("before", corners, true)}, {{"items", corners}}, {{"corners", corners, false, proc::Value()}});
  op.fn = echo;
  UT_CHECK(t.add_op(op, why) >= 0);
  op = make_op("width.names", 1, {input("before", widths, true)}, {{"names", proc::kString}}, {{"widths", widths, false, proc::Value()}});
  op.fn = entry_names;
  UT_CHECK(t.add_op(op, why) >= 0);
  const proc::TypeId count = build.count_is_text ? proc::kString : build.count_is_block ? blocks : proc::kInt;
  op = make_op("num.pick", 1, {}, {{"value", proc::kFloat}}, {{"style", styles, true, proc::Value()}, {"count", count, false, proc::Value()}});
  UT_CHECK(t.add_op(op, why) >= 0);
  return t;
}

/* A graph as the block that num.pick points to. */
dcc::ProcSnapshots block_kinds()
{
  dcc::ProcSnapshotKind kind;
  kind.type = "sketch";
  kind.block = cd::kGraphDefType;
  kind.content = [](const void *) { return proc::Hash128{1, 1}; };
  kind.read = [](const void *, proc::Vector<proc::SnapshotRow, 1> &, proc::string &) { return true; };
  dcc::ProcSnapshots kinds;
  kinds.add(kind);
  return kinds;
}

cd::Status add_types(cd::Runtime &rt)
{
  CDCC_TRY((dcc::add_proc_payloads<"corner", "width">(rt)));
  return dcc::add_proc_payloads<"corner">(rt); /* a name twice is fine */
}

cd::PropValue record(std::initializer_list<cd::PropValue::Field> fields)
{
  litestl::util::Vector<cd::PropValue::Field> all;
  for (const cd::PropValue::Field &f : fields) {
    all.append(f);
  }
  return cd::PropValue::ofStruct(std::move(all));
}
cd::PropValue list(const std::vector<cd::PropValue> &items)
{
  litestl::util::Vector<cd::PropValue> all;
  for (const cd::PropValue &v : items) {
    all.append(v);
  }
  return cd::PropValue::ofList(std::move(all));
}
cd::PropValue whole(int64_t v)
{
  return cd::PropValue::ofInt(v);
}
cd::PropValue corner(double x, double y, int64_t key_value, const char *style = "mitre")
{
  return record({{"at", cd::PropValue::ofVec2(x, y)}, {"key", whole(key_value)}, {"style", cd::PropValue::ofString(style)}});
}

/* ---- a document with one op ---- */

/* From the graph's own block. */
const char *const kCorners = "nodes[#10].params.corners";

struct ListDoc : Doc {
  explicit ListDoc(const Build &build = {}) : Doc(list_table(build), block_kinds(), add_types) {}

  /* "main", with the node 10 of an op whose output is the result. */
  Graph make_main(const char *op, const char *output, const char *type)
  {
    const Graph g = make("main");
    UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Output, "result", type, -1, 1).status()));
    UT_CHECK(ok(g.def->insertNode(node_state(10, (std::string("proc.") + op).c_str()))) &&
             ok(g.def->insertNode(node_state(90, cd::kGraphOutputType))));
    UT_CHECK(ok(g.def->link({cd::NodeId{10}, output}, {cd::NodeId{90}, key(1)}).status()));
    lib.setFlag(g.h, cd::BlockFlags::Root, true);
    return g;
  }
  /* corner.names with these corners. */
  Graph make_corners(const std::vector<cd::PropValue> &corners)
  {
    const Graph g = make_main("corner.names", "names", "string");
    UT_CHECK(ok(g.def->setParam(cd::NodeId{10}, "corners", list(corners))));
    return g;
  }
  /* Paths start at the block of @p g. */
  cd::Context inside(const Graph &g)
  {
    cd::PointerRef r;
    r.data = lib.data(g.h);
    r.type = cd::StructId::of(cd::kGraphDefType);
    r.owner = cd::OwnerKey::ofBlock(g.id);
    return cd::Context(&rt, &lib, r);
  }
  /* A command on the corners of the node 10, as one undo step. */
  bool change(const Graph &g, const char *command, std::initializer_list<Arg> args)
  {
    cd::Context c = inside(g);
    c.setExecutor(&executor);
    const cd::CommandDef *def = rt.ext<cd::CommandRegistry>().find(command);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(ok(in.set("path", cd::PropValue::ofString(kCorners))));
    for (const Arg &a : args) {
      UT_CHECK(ok(in.set(a.name, a.value)));
    }
    return ok(executor.run(c, *def, std::move(in)).status());
  }
  bool insert(const Graph &g, int index, int from = -1)
  {
    return change(g, cd::kListInsertCommand, {{"index", whole(index)}, {"from", whole(from)}});
  }
  /* A redo runs the command again, and so looks its path up. */
  bool redo(const Graph &g)
  {
    cd::Context c = inside(g);
    return ok(executor.redo(c));
  }
  bool set(const Graph &g, const std::string &path, const cd::PropValue &v)
  {
    cd::Context c = inside(g);
    c.setExecutor(&executor);
    return ok(cd::setValueUndo(c, path, v));
  }
};

/* The document of @p from, as a program of another build loads it. */
void load(const Doc &from, Doc &to)
{
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(from.lib);
  UT_CHECK(ok(file.status()));
  UT_CHECK(ok(cd::loadLibrary(to.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
}

bool has(const std::string &text, const std::string &part)
{
  if (text.find(part) != std::string::npos) {
    return true;
  }
  fprintf(stderr, "--- not there\n%s\n--- in\n%s\n---\n", part.c_str(), text.c_str());
  return false;
}

/* What the root's string output is, split at the spaces. */
std::vector<std::string> run_names(const dcc::ProcGraph &g, const proc::OpTable &table)
{
  proc::Cache cache;
  proc::RunResult r;
  std::vector<std::string> out;
  if (!proc::run(g.program, table, g.layout, g.values, proc::State(), cache, proc::RunOptions(), r)) {
    fprintf(stderr, "%s\n", r.error.describe().c_str());
    UT_CHECK(false);
    return out;
  }
  const std::string all = str(r.outputs[0].value().s);
  for (size_t at = 0, end; (end = all.find(' ', at)) != std::string::npos; at = end + 1) {
    out.push_back(all.substr(at, end - at));
  }
  return out;
}

/* ---- the texts ---- */

void test_texts()
{
  ListDoc d;
  const Graph g = d.make_corners({});
  const Text empty = d.good(g.h);
  UT_CHECK(has(empty.graph, "  node 10 corner.names\n    before = none\n"));
  UT_CHECK(has(empty.run, "\nlist d1/10.corners corner 0 at key style\n"));

  UT_CHECK(ok(g.def->setParam(cd::NodeId{10}, "corners", list({corner(0, 0.5, 1), corner(2, 3, 2, "round")}))));
  const Text two = d.good(g.h);
  UT_CHECK(two.graph == empty.graph && two.warnings.empty());
  UT_CHECK(has(two.run, "\nlist d1/10.corners corner 2 at key style\n  row 0 0.5 1 mitre\n  row 2 3 2 round\n"));

  /* saved, an enum is stored by its name */
  ListDoc e;
  load(d, e);
  const Text loaded = e.good(e.named("main").h);
  UT_CHECK(same(loaded.graph, two.graph) && same(loaded.run, two.run));

  /* read back */
  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  proc::Error error;
  UT_CHECK(proc::read_graph(two.graph, d.table, proc::Limits(), program, layout, error) &&
           proc::read_values(two.run, program, d.table, layout, proc::hash_graph_text(two.graph), proc::Limits(), values, error));
  UT_CHECK(same(str(proc::write_values(program, d.table, layout, values, two.all.graph.hash)), two.run));

  /* a default that the op table gives */
  proc::OpTable more = list_table();
  const proc::TypeId type = more.find_type("corner");
  proc::ListBuilder b(more.type(type)->list);
  proc::Value entry[3];
  for (int f = 0; f < 3; f++) {
    entry[f].type = more.type(type)->list->fields[f].type;
  }
  entry[0].f[1] = 7;
  entry[1].i = 5;
  b.append(entry);
  proc::string why;
  proc::OpDef op = ubertopo::test::make_op("corner.given", 1, {}, {{"names", proc::kString}},
                                           {{"corners", type, false, proc::list_value(type, b.finish())}});
  UT_CHECK(more.add_op(op, why) >= 0);
  Doc f(more, block_kinds(), add_types);
  const Graph given = f.make("main");
  UT_CHECK(ok(given.def->insertNode(node_state(10, "proc.corner.given"))));
  UT_CHECK(has(f.good(given.h).run, "corner 1 at key style\n  row 0 7 5 mitre\n"));
}

/* ---- the commands ---- */

/* Every step is one undo step and changes the values only. */
void test_commands()
{
  ListDoc d;
  const Graph g = d.make_corners({corner(0, 0, 7), corner(1, 0, 3), corner(2, 0, 9)});
  KeptBridge k(d);
  UT_CHECK(k.translate(g.h) && k.good);
  const std::string graph = str(k.b.graph().graph.text);
  const uint64_t serial = g.def->topology()->serial;

  /* by key */
  auto names = [&] {
    std::map<int64_t, std::string> out;
    const std::vector<std::string> all = run_names(k.b.graph(), d.table);
    const cd::PropValue now = g.def->paramValue(*g.def->node(cd::NodeId{10}), "corners");
    UT_CHECK(all.size() == now.listSize());
    for (size_t i = 0; i < all.size() && i < now.listSize(); i++) {
      out[now.listItem(i).field("key")->asInt()] = all[i];
    }
    return out;
  };
  const std::map<int64_t, std::string> first = names();
  UT_CHECK(first.size() == 3);

  auto step = [&](const char *what, auto &&edit, const std::vector<int64_t> &keys) {
    const std::string before = str(k.b.graph().run);
    UT_CHECK(edit());
    auto check = [&](const char *when) {
      const bool right = k.did_only(g.h, 0, 0, 1) && k.good && str(k.b.graph().graph.text) == graph &&
                         g.def->topology()->serial == serial;
      if (!right) {
        fprintf(stderr, "  wrong: %s, %s\n%s", what, when, k.got.c_str());
      }
      UT_CHECK(right);
    };
    check("done");
    const std::string after = str(k.b.graph().run);
    UT_CHECK(after != before);
    const std::map<int64_t, std::string> now = names();
    UT_CHECK(now.size() == keys.size());
    for (int64_t id : keys) {
      /* an entry that was there at the start has the names it had */
      UT_CHECK(now.count(id) && (!first.count(id) || now.at(id) == first.at(id)));
    }
    UT_CHECK(d.undo());
    check("undone");
    UT_CHECK(str(k.b.graph().run) == before);
    UT_CHECK(d.redo(g));
    check("done again");
    UT_CHECK(str(k.b.graph().run) == after);
  };

  step("insert", [&] { return d.insert(g, 1); }, {7, 0, 3, 9});
  UT_CHECK(has(str(k.b.graph().run), "  row 0 0 7 mitre\n  row 0 0 0 round\n  row 1 0 3 mitre\n")); /* the defaults */
  step("set a key", [&] { return d.set(g, std::string(kCorners) + "[1].key", whole(4)); }, {7, 4, 3, 9});
  step("set a point", [&] { return d.set(g, std::string(kCorners) + "[2].at", cd::PropValue::ofVec2(1, 5)); }, {7, 4, 3, 9});
  UT_CHECK(has(str(k.b.graph().run), "  row 1 5 3 mitre\n"));
  step("set an enum", [&] { return d.set(g, std::string(kCorners) + "[0].style", cd::PropValue::ofString("round")); }, {7, 4, 3, 9});
  step("move", [&] {
    return d.change(g, cd::kListMoveCommand, {{"from", whole(3)}, {"to", whole(0)}});
  }, {9, 7, 4, 3});
  step("remove", [&] {
    return d.change(g, cd::kListRemoveCommand, {{"index", whole(1)}});
  }, {9, 4, 3});

  /* a copy has the key of the entry it was made from, until someone gives it another one */
  UT_CHECK(d.insert(g, 3, 0) && k.translate(g.h) && !k.good);
  UT_CHECK(k.b.error().code == Code::Ir && k.b.error().node == 10 && has(k.got, "main/10: ") &&
           has(k.got, "entries 0 and 3 have the key 9"));
  UT_CHECK(d.set(g, std::string(kCorners) + "[3].key", whole(11)) && k.translate(g.h) && k.good);
  UT_CHECK(d.undo() && k.translate(g.h) && !k.good && d.undo() && k.translate(g.h) && k.good);
}

/* ---- entries without a key ---- */

void test_no_key()
{
  ListDoc d;
  const Graph g = d.make_corners({corner(0, 0, 1)});
  KeptBridge k(d);
  auto warns = [&](const std::string &want) {
    UT_CHECK(k.translate(g.h) && k.good);
    UT_CHECK(same(lines(k.b.warnings()), want));
    /* and in a translation that finds nothing changed */
    UT_CHECK(k.did_only(g.h, 0, 0, 0));
    UT_CHECK(same(lines(k.b.warnings()), want));
  };
  warns("");
  UT_CHECK(d.insert(g, 0));
  warns("main/10: parameter corners: entry 0 has no key, so its ids and random picks depend on its place in the list\n");
  for (int i = 0; i < 6; i++) {
    UT_CHECK(d.insert(g, i == 0 ? 2 : 0));
  }
  warns("main/10: parameter corners: entries 0, 1, 2, 3, 4 and 2 more have no key, so their ids and random picks "
        "depend on their place in the list\n");
  UT_CHECK(ok(g.def->setParam(cd::NodeId{10}, "corners", list({corner(0, 0, 1)}))));
  warns("");

  /* an entry that is a node: its key as a literal, and then from a link */
  UT_CHECK(ok(g.def->insertNode(node_state(5, "proc.corner.add"))));
  UT_CHECK(ok(g.def->link({cd::NodeId{5}, "items"}, {cd::NodeId{10}, "before"}).status()));
  warns("main/5: input key: the entry has no key, so its ids and random picks depend on its place in the list\n");
  UT_CHECK(ok(g.def->setLiteral(cd::NodeId{5}, "key", whole(2))));
  warns("");
  UT_CHECK(ok(g.def->setLiteral(cd::NodeId{5}, "key", whole(0))));
  UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Input, "key", "int", -1, 3).status()) &&
           ok(g.def->insertNode(node_state(80, cd::kGraphInputType))) &&
           ok(g.def->link({cd::NodeId{80}, key(3)}, {cd::NodeId{5}, "key"}).status()));
  warns("");

  /* a type without a key: nobody could give its entries one */
  ListDoc e;
  const Graph w = e.make_main("width.names", "names", "string");
  UT_CHECK(ok(w.def->setParam(cd::NodeId{10}, "widths", list({record({{"station", number(1)}}), record({{"width", number(2)}})}))));
  const Text t = e.good(w.h);
  UT_CHECK(t.warnings.empty() && has(t.run, "list d1/10.widths width 2 station width\n  row 1 0.5\n  row 0 2\n"));
}

/* ---- lists on links ---- */

/* A group that takes a list and gives it on, with its own corner after it. */
void test_groups()
{
  ListDoc d;
  const Graph inner = d.make("more");
  UT_CHECK(ok(inner.def->addInterface(cd::SocketSide::Input, "corners", "proc.corner", -1, 1).status()) &&
           ok(inner.def->addInterface(cd::SocketSide::Output, "corners", "proc.corner", -1, 2).status()));
  UT_CHECK(ok(inner.def->insertNode(node_state(80, cd::kGraphInputType))) &&
           ok(inner.def->insertNode(node_state(10, "proc.corner.echo"))) &&
           ok(inner.def->insertNode(node_state(90, cd::kGraphOutputType))));
  UT_CHECK(ok(inner.def->link({cd::NodeId{80}, key(1)}, {cd::NodeId{10}, "before"}).status()) &&
           ok(inner.def->link({cd::NodeId{10}, "items"}, {cd::NodeId{90}, key(2)}).status()));
  UT_CHECK(ok(inner.def->setParam(cd::NodeId{10}, "corners", list({corner(5, 5, 50)}))));

  const Graph g = d.make_corners({corner(9, 9, 90)});
  UT_CHECK(ok(g.def->insertNode(node_state(20, cd::kGraphGroupType))) && ok(g.def->setGroup(cd::NodeId{20}, inner.id)));
  UT_CHECK(ok(g.def->link({cd::NodeId{20}, key(2)}, {cd::NodeId{10}, "before"}).status()));
  KeptBridge k(d);
  UT_CHECK(k.translate(g.h) && k.good);
  UT_CHECK(has(k.got, "  in 1 corner \"corners\"\n  out 2 corner \"corners\"\n") && has(k.got, "  node 20 group d1\n    1 = none\n"));
  const std::vector<std::string> two = run_names(k.b.graph(), d.table);
  UT_CHECK(two.size() == 2);

  UT_CHECK(ok(g.def->insertNode(node_state(15, "proc.corner.add"))) && ok(g.def->setLiteral(cd::NodeId{15}, "key", whole(1))) &&
           ok(g.def->link({cd::NodeId{15}, "items"}, {cd::NodeId{20}, key(1)}).status()));
  UT_CHECK(k.translate(g.h) && k.good && has(k.got, "    1 = 15 items\n"));
  const std::vector<std::string> three = run_names(k.b.graph(), d.table);
  UT_CHECK(three.size() == 3 && two.size() == 2 && three[1] == two[0] && three[2] == two[1]);

  /* the root's own input and output: none, and an output needs a list */
  UT_CHECK(k.translate(inner.h) && k.good && has(k.got, "    before = in 1\n"));
  UT_CHECK(k.b.graph().values.inputs.size() == 1 && k.b.graph().values.inputs[0].is_none());
  UT_CHECK(ok(inner.def->unlink(link_into(inner, 90, key(2)))));
  UT_CHECK(k.translate(inner.h) && !k.good && k.b.error().ir == proc::ErrorCode::NoneNotAllowed);

  /* a list of one type isn't one of another */
  UT_CHECK(ok(g.def->insertNode(node_state(16, "proc.width.add"))));
  UT_CHECK(!g.def->link({cd::NodeId{16}, "items"}, {cd::NodeId{10}, "before"}).ok());
}

/* ---- registering ---- */

void test_missing_types()
{
  cd::Runtime rt;
  UT_CHECK(ok(cd::registerGraphBlocks(rt)));
  const proc::OpTable table = list_table();
  auto refuses = [&](const char *name) {
    const cd::Status s = dcc::register_proc_graphs(rt, table, block_kinds());
    return s.code() == cd::StatusCode::FailedPrecondition && has(s.message(), std::string("the socket type ") + name + " has to be registered first");
  };
  UT_CHECK(refuses("proc.corner"));
  UT_CHECK(ok(dcc::add_proc_payloads<"corner">(rt)) && refuses("proc.width"));
  UT_CHECK(ok(dcc::add_proc_payloads<"width">(rt)) && ok(dcc::register_proc_graphs(rt, table, block_kinds())));

  /* two names, two types; one name, one type */
  UT_CHECK((!std::is_same_v<dcc::ProcPayloadOf<"corner">, dcc::ProcPayloadOf<"width">>));
  UT_CHECK(litestl::binding::types::typeKeyOf<dcc::ProcPayloadOf<"corner">>() != litestl::binding::types::typeKeyOf<dcc::ProcPayloadOf<"corneR">>());
  UT_CHECK(std::string_view(cd::PayloadTraits<dcc::ProcPayloadOf<"ref.face">>::name) == "proc.ref.face");
}

/* ---- stored values that don't fit (PD-016) ---- */

/* A field is gone: the error, and what an edit does. */
void test_lost_field()
{
  Build old;
  old.bulge = true;
  ListDoc before(old);
  const Graph saved = before.make_corners({corner(0, 0, 1), corner(1, 0, 2)});
  UT_CHECK(has(before.good(saved.h).run, "corner 2 at key style bulge\n  row 0 0 1 mitre 0.5\n"));

  ListDoc d;
  load(before, d);
  const Graph g = d.named("main");
  KeptBridge k(d);
  const cd::PropValue stored = g.def->node(cd::NodeId{10})->param("corners")->value;
  UT_CHECK(stored.listSize() == 2);
  auto broken = [&] {
    UT_CHECK(k.translate(g.h) && !k.good && k.b.error().code == Code::Param && k.b.error().node == 10);
    UT_CHECK(has(k.got, "main/10: parameter corners: the stored list doesn't fit the type corner; editing it here "
                        "replaces the stored value (corners[0]: no field \"bulge\")"));
    UT_CHECK(g.def->node(cd::NodeId{10})->param("corners")->value == stored);
  };
  broken();
  broken(); /* nothing changed, and it says so again */

  /* what coredcc's command does: the two entries are gone */
  UT_CHECK(d.insert(g, 0));
  UT_CHECK(k.translate(g.h) && k.good && has(k.got, "list d1/10.corners corner 1 at key style\n  row 0 0 0 round\n"));
  UT_CHECK(d.undo());
  broken();
  UT_CHECK(d.redo(g));
  UT_CHECK(k.translate(g.h) && k.good);
  UT_CHECK(d.undo());
  broken();

  /* a file keeps the value too */
  ListDoc again(old);
  load(d, again);
  UT_CHECK(has(again.good(again.named("main").h).run, "  row 1 0 2 mitre 0.5\n"));
}

/* A field is new: its default, and no error. */
void test_new_field()
{
  ListDoc before;
  before.make_corners({corner(3, 0, 1)});
  Build later;
  later.bulge = true;
  ListDoc d(later);
  load(before, d);
  const Text t = d.good(d.named("main").h);
  UT_CHECK(t.warnings.empty() && has(t.run, "corner 1 at key style bulge\n  row 3 0 1 mitre 0.5\n"));
}

/* An item of an enum is gone, in a list and as a structural parameter; and a value of another type. */
void test_other_misfits()
{
  Build old;
  old.styles = {"mitre", "round", "flat"};
  ListDoc a(old);
  a.make_corners({corner(0, 0, 1), corner(1, 0, 2, "flat")});
  ListDoc b;
  load(a, b);
  UT_CHECK(has(b.says(b.named("main").h), "main/10: parameter corners: the stored list doesn't fit the type corner; editing it "
                                          "here replaces the stored value (corners[1].style: no item 'flat')"));

  ListDoc c(old);
  const Graph saved = c.make_main("num.pick", "value", "float");
  UT_CHECK(ok(saved.def->setParam(cd::NodeId{10}, "style", cd::PropValue::ofString("flat"))) &&
           ok(saved.def->setParam(cd::NodeId{10}, "count", whole(3))));
  Build other;
  other.count_is_text = true;
  ListDoc d(other);
  load(c, d);
  const Graph g = d.named("main");
  KeptBridge k(d);
  auto says = [&](const char *want) {
    UT_CHECK(k.translate(g.h) && !k.good && k.b.error().code == Code::Param && has(k.got, want));
    UT_CHECK(k.translate(g.h) && !k.good && has(k.got, want));
  };
  const char *const style = "main/10: parameter style: the stored value doesn't fit its definition (";
  const char *const count = "main/10: parameter count: the stored value doesn't fit its definition (";
  says(style);
  UT_CHECK(d.set(g, "nodes[#10].params.style", cd::PropValue::ofString("round")));
  says(count);
  UT_CHECK(d.set(g, "nodes[#10].params.count", cd::PropValue::ofString("3")));
  UT_CHECK(k.translate(g.h) && k.good && has(k.got, "param style round\n") && has(k.got, "value d1/10.count \"3\"\n"));
  UT_CHECK(d.undo());
  says(count);
  UT_CHECK(d.undo());
  says(style);
}

/* A block where a value is wanted now, and a value where a block is. */
void test_blocks_and_values()
{
  Build with_block;
  with_block.count_is_block = true;
  ListDoc a(with_block);
  const Graph saved = a.make_main("num.pick", "value", "float");
  const Graph target = a.make("other");
  UT_CHECK(ok(saved.def->setParam(cd::NodeId{10}, "count", Doc::pointer(target))));
  a.good(saved.h);
  ListDoc b;
  load(a, b);
  const Graph g = b.named("main");
  UT_CHECK(has(b.says(g.h), "main/10: parameter count: it holds a block, and its definition is a value now"));
  UT_CHECK(ok(g.def->setParam(cd::NodeId{10}, "count", whole(2))));
  UT_CHECK(has(b.good(g.h).run, "value d1/10.count 2\n"));

  ListDoc c(with_block);
  ListDoc e;
  const Graph number_saved = e.make_main("num.pick", "value", "float");
  UT_CHECK(ok(number_saved.def->setParam(cd::NodeId{10}, "count", whole(2))));
  load(e, c);
  UT_CHECK(has(c.says(c.named("main").h), "main/10: parameter count: no block is set"));
}

/* A script's text is a parameter too. */
void test_script_text()
{
  ListDoc d;
  const Graph script = d.make("script");
  auto text = [&](const char *t) {
    UT_CHECK(ok(script.def->setParam(cd::NodeId{10}, dcc::kProcScriptText, cd::PropValue::ofString(t))));
  };
  UT_CHECK(ok(script.def->addInterface(cd::SocketSide::Output, "width", "float", -1, 1).status()) &&
           ok(script.def->insertNode(node_state(10, dcc::kProcScript))));
  text("width = 1 + 2;");
  const Graph g = d.make("main");
  UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Output, "result", "float", -1, 1).status()) &&
           ok(g.def->insertNode(node_state(10, cd::kGraphGroupType))) && ok(g.def->setGroup(cd::NodeId{10}, script.id)) &&
           ok(g.def->insertNode(node_state(90, cd::kGraphOutputType))) &&
           ok(g.def->link({cd::NodeId{10}, key(1)}, {cd::NodeId{90}, key(1)}).status()));
  KeptBridge k(d);
  UT_CHECK(k.translate(g.h) && k.good && has(k.got, "text \"width = 1 + 2;\"\n"));
  cd::NodeValues wrong;
  wrong.append(cd::NodeValue{dcc::kProcScriptText, whole(4)});
  UT_CHECK(ok(script.def->restoreValues(cd::NodeId{10}, true, dcc::kProcScriptText, wrong)));
  UT_CHECK(k.translate(g.h) && !k.good && k.b.error().code == Code::Param &&
           has(k.got, "script/10: parameter text: the stored value doesn't fit its definition ("));
  text("width = 1 + 3;");
  UT_CHECK(k.translate(g.h) && k.good && has(k.got, "text \"width = 1 + 3;\"\n"));
}

/* Several at once: a new bridge and a kept one name the same, whichever was broken first. */
void test_which_is_named()
{
  ListDoc d;
  const Graph g = d.make_corners({corner(0, 0, 1)});
  UT_CHECK(ok(g.def->insertNode(node_state(20, "proc.corner.names"))) && ok(g.def->insertNode(node_state(30, "proc.num.pick"))));
  KeptBridge k(d);
  UT_CHECK(k.translate(g.h) && k.good);
  auto put = [&](int64_t node, const char *name, const cd::PropValue &v) {
    cd::NodeValues values;
    values.append(cd::NodeValue{name, v});
    UT_CHECK(ok(g.def->restoreValues(cd::NodeId{node}, true, name, values)));
    UT_CHECK(k.translate(g.h) && !k.good && k.b.error().code == Code::Param);
    return k.b.error().node;
  };
  const cd::PropValue wrong = list({record({{"gone", whole(1)}})});
  UT_CHECK(put(20, "corners", wrong) == 20);
  UT_CHECK(put(10, "corners", wrong) == 10);
  UT_CHECK(put(30, "style", whole(9)) == 30); /* what is in the graph's text comes first */
  UT_CHECK(ok(g.def->setParam(cd::NodeId{10}, "corners", cd::PropValue())));
  UT_CHECK(ok(g.def->setParam(cd::NodeId{30}, "style", cd::PropValue())));
  UT_CHECK(k.translate(g.h) && !k.good && k.b.error().node == 20);
  UT_CHECK(ok(g.def->setParam(cd::NodeId{20}, "corners", cd::PropValue())));
  UT_CHECK(k.translate(g.h) && k.good);
}

} // namespace

int main()
{
  test_texts();
  test_commands();
  test_no_key();
  test_groups();
  test_missing_types();
  test_lost_field();
  test_new_field();
  test_other_misfits();
  test_blocks_and_values();
  test_script_text();
  test_which_is_named();
  return ut_test_end();
}
