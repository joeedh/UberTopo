/* A procedural GraphDef as the two texts of proc/ (plan 2026-12-23-bridge-spike, stage 2): equal
 * graphs give equal bytes, what each edit changes, inputs without a link, and what is refused. What
 * editing does to a feedback pair is in test_dcc_proc_pairs.cc. */

#include "proc_graph_rig.h"

#include "coredcc/graph/node_type.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/graph/topology.h"

namespace {

const char *const kGraphText = R"(ubertopo-proc 1
op feedback.read.float 1
op feedback.write.float 1
op num.add 1
op num.clamp 1
op num.scale 2
def d1 group
  in 5 float "target"
  in 8 float "limit"
  out 6 float "value"
  node 10 feedback.read.float
    initial = in 5
  node 11 num.add
    a = 10 value
    b = in 5
  node 12 feedback.write.float
    pair = 10 pair
    value = 11 sum
  node 13 num.clamp
    x = 11 sum
    limit = in 8
  result 6 = 13 y
def d2 root
  in 1 float "spacing"
  out 3 float "total"
  node 20 group d1
    5 = in 1
    8 = none
  node 21 group d1
    5 = 22 y
    8 = value
  node 22 num.scale
    param mode up
    x = 20 6
  node 23 num.add
    a = 20 6
    b = 21 6
  result 3 = 23 sum
end
)";

/* The values text after its `graph` line. */
std::string values_of(const Text &t)
{
  const size_t line = t.run.find("graph ");
  return line == std::string::npos ? t.run : t.run.substr(t.run.find('\n', line) + 1);
}

const char *const kValues = "value d2/21.8 4\nvalue d2/22.factor 2.5\ninput 1 1.5\nend\n";

/* Both texts read back, and write the same bytes again. */
void check_reads_back(const Text &t, const proc::OpTable &table)
{
  proc::Program p;
  proc::Layout layout;
  proc::Error e;
  UT_CHECK(proc::read_graph(t.graph, table, proc::Limits(), p, layout, e));
  const proc::GraphText again = proc::write_graph(p, table, layout);
  UT_CHECK(same(str(again.text), t.graph));
  proc::RunValues v;
  UT_CHECK(proc::read_values(t.run, p, table, layout, again.hash, proc::Limits(), v, e));
  UT_CHECK(same(str(proc::write_values(p, table, layout, v, again.hash)), t.run));
}

void test_same_text()
{
  Doc d;
  const Sample s = make_sample(d);
  const Text first = d.good(s.root.h);
  UT_CHECK(same(first.graph, kGraphText));
  UT_CHECK(same(values_of(first), kValues));
  UT_CHECK(first.all.blocks.size() == 2 && first.all.blocks[0] == s.root.id && first.all.blocks[1] == s.ramp.id);
  check_reads_back(first, d.table);

  /* built in another order, in another document or in this one */
  for (uint64_t seed = 1; seed <= 40; seed++) {
    Doc other;
    const Text t = other.good(make_sample(other, seed).root.h);
    UT_CHECK(t.graph == first.graph && t.run == first.run);
  }
  const Text twin = d.good(make_sample(d, 7).root.h);
  UT_CHECK(twin.graph == first.graph && twin.run == first.run);

  /* labels and positions aren't in it */
  UT_CHECK(ok(s.root.def->setLabel(cd::NodeId{22}, "Wider")) && ok(s.root.def->setPosition(cd::NodeId{22}, 4, 5)));
  UT_CHECK(ok(s.root.def->moveInterface(1, 0)) && ok(s.ramp.def->moveInterface(8, 0)));
  UT_CHECK(d.good(s.root.h).graph == first.graph && d.good(s.root.h).run == first.run);
}

void test_undo_and_files()
{
  Doc d;
  const Sample s = make_sample(d);
  const Text first = d.good(s.root.h);

  UT_CHECK(d.edit(s.ramp, "Edit", [&](cd::GraphEdit &e) {
    CDCC_TRY(e.removeNode(cd::NodeId{11}));
    CDCC_TRY(e.removeNode(cd::NodeId{13}));
    return e.insertNode(node_state(40, "proc.num.add"));
  }));
  UT_CHECK(d.remove(s.root, 21));
  UT_CHECK(d.edit(s.root, "Param", [&](cd::GraphEdit &e) {
    CDCC_TRY(e.setParam(cd::NodeId{22}, "factor", number(9)));
    return e.setParam(cd::NodeId{22}, "mode", cd::PropValue::ofEnum(1));
  }));
  const Text edited = d.good(s.root.h);
  UT_CHECK(edited.graph != first.graph && edited.run != first.run);
  UT_CHECK(d.undo() && d.undo() && d.undo());
  UT_CHECK(d.good(s.root.h).graph == first.graph && d.good(s.root.h).run == first.run);
  UT_CHECK(d.redo() && d.redo() && d.redo());
  UT_CHECK(d.good(s.root.h).graph == edited.graph && d.good(s.root.h).run == edited.run);
  UT_CHECK(d.undo() && d.undo() && d.undo());

  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.lib);
  UT_CHECK(ok(file.status()));
  Doc e;
  UT_CHECK(ok(cd::loadLibrary(e.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
  const Text loaded = e.good(e.named("main").h);
  UT_CHECK(same(loaded.graph, first.graph) && same(loaded.run, first.run));
}

void test_links()
{
  Doc d;
  const Sample s = make_sample(d);
  const Text first = d.good(s.root.h);
  const cd::LinkId was = link_into(s.root, 23, "a");
  UT_CHECK(ok(s.root.def->unlink(was)));
  const Text without = d.good(s.root.h);
  UT_CHECK(without.graph != first.graph && without.graph.find("    a = value\n") != std::string::npos);
  UT_CHECK(ok(s.root.def->link({cd::NodeId{20}, key(6)}, {cd::NodeId{23}, "a"}).status()));
  UT_CHECK(link_into(s.root, 23, "a") != was);
  UT_CHECK(d.good(s.root.h).graph == first.graph && d.good(s.root.h).run == first.run);

  /* the same nodes, linked otherwise */
  UT_CHECK(ok(s.root.def->link({cd::NodeId{21}, key(6)}, {cd::NodeId{23}, "a"}).status()));
  UT_CHECK(ok(s.root.def->link({cd::NodeId{20}, key(6)}, {cd::NodeId{23}, "b"}).status()));
  const Text swapped = d.good(s.root.h);
  UT_CHECK(swapped.graph != first.graph && swapped.graph.size() == first.graph.size());
}

/* What moves a version and what changes a text (plan §3.6). */
void test_versions()
{
  struct Seen {
    uint64_t structure, content, topology;
    std::string graph, values;
  };
  Doc d;
  const Sample s = make_sample(d);
  auto see = [&](const Graph &g) {
    const Text t = d.good(s.root.h);
    return Seen{g.def->structureVersion(), g.def->contentVersion(), g.def->topology()->serial, t.graph, values_of(t)};
  };
  /* does it, and says what moved */
  auto moved = [&](const Graph &g, const char *what, auto edit) {
    const Seen a = see(g);
    UT_CHECK(ok(edit(*g.def)));
    const Seen b = see(g);
    std::string out;
    out += a.structure != b.structure ? "structure " : "";
    out += a.content != b.content ? "content " : "";
    out += a.topology != b.topology ? "topology " : "";
    out += a.graph != b.graph ? "GRAPH " : "";
    out += a.values != b.values ? "VALUES " : "";
    printf("versions: %-44s %s\n", what, out.c_str());
    return out;
  };
  const cd::NodeId scale{22}, second{21}, clamp{13};
  UT_CHECK(moved(s.root, "structural parameter, setParam", [&](cd::GraphDef &g) {
             return g.setParam(scale, "mode", cd::PropValue::ofEnum(1));
           }) == "content GRAPH ");
  UT_CHECK(moved(s.root, "value parameter, setParam", [&](cd::GraphDef &g) {
             return g.setParam(scale, "factor", number(3));
           }) == "content VALUES ");
  UT_CHECK(moved(s.root, "literal of a group input, setLiteral", [&](cd::GraphDef &g) {
             return g.setLiteral(second, key(8), number(5));
           }) == "content VALUES ");
  /* The literal of an optional input is in the graph text as well, by being there or not. */
  UT_CHECK(moved(s.root, "optional literal out of use, useLiteral", [&](cd::GraphDef &g) {
             return g.useLiteral(second, key(8), false);
           }) == "content GRAPH VALUES ");
  UT_CHECK(moved(s.root, "optional literal in use again", [&](cd::GraphDef &g) {
             return g.useLiteral(second, key(8), true);
           }) == "content GRAPH VALUES ");
  /* The inner interface's default says a value for group node 20, in the outer graph. */
  UT_CHECK(moved(s.ramp, "default of an inner optional input", [&](cd::GraphDef &g) {
             return g.setInterfaceDefault(8, number(7));
           }) == "content GRAPH VALUES ");
  UT_CHECK(d.good(s.root.h).graph.find("    8 = none") == std::string::npos);
  UT_CHECK(moved(s.ramp, "default of an inner optional input, reset", [&](cd::GraphDef &g) {
             return g.setInterfaceDefault(8, cd::PropValue());
           }) == "content GRAPH VALUES ");
  UT_CHECK(moved(s.root, "label", [&](cd::GraphDef &g) { return g.setLabel(scale, "x"); }) == "");
  UT_CHECK(moved(s.ramp, "link removed", [&](cd::GraphDef &g) {
             return g.unlink(link_into(s.ramp, clamp.value, "limit"));
           }) == "structure content topology GRAPH ");
}

/* What an input without a link means. */
void test_unlinked()
{
  Doc d;
  const Graph g = d.make("solo");
  UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Input, "free", "float", -1, 1).status()));
  UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Output, "out", "float", -1, 2).status()));
  UT_CHECK(ok(g.def->insertNode(node_state(10, "proc.num.clamp"))) &&
           ok(g.def->insertNode(node_state(11, cd::kGraphInputType))));
  const cd::NodeId clamp{10};
  auto has = [&](const char *graph, const char *values) {
    const Text t = d.good(g.h);
    const bool found = t.graph.find(graph) != std::string::npos && t.run.find(values) != std::string::npos;
    if (!found) {
      fprintf(stderr, "%s%s", t.graph.c_str(), t.run.c_str());
    }
    return found;
  };
  /* an optional input: none until a literal is set, also when it is the default */
  UT_CHECK(has("    x = value\n    limit = none\n", "value d1/10.x 0\n"));
  UT_CHECK(ok(g.def->setLiteral(clamp, "limit", number(0))));
  UT_CHECK(has("    limit = value\n", "value d1/10.limit 0\n"));
  UT_CHECK(ok(g.def->useLiteral(clamp, "limit", false)));
  UT_CHECK(has("    limit = none\n", ""));
  UT_CHECK(ok(g.def->setLiteral(clamp, "limit", cd::PropValue())));
  UT_CHECK(has("    limit = none\n", ""));
  /* the graph has no output node, so its result is the type's zero */
  UT_CHECK(has("  result 2 = value\n", "value d1/2 0\n"));
  /* a root input that nothing needs takes none; one that x needs takes its default, or zero */
  UT_CHECK(has("", "input 1 none\n"));
  UT_CHECK(ok(g.def->link({cd::NodeId{11}, key(1)}, {clamp, "limit"}).status()));
  UT_CHECK(has("    limit = in 1\n", "input 1 none\n"));
  UT_CHECK(ok(g.def->link({cd::NodeId{11}, key(1)}, {clamp, "x"}).status()));
  UT_CHECK(has("    x = in 1\n", "input 1 0\n"));
  UT_CHECK(ok(g.def->setInterfaceDefault(1, number(6))));
  UT_CHECK(has("    x = in 1\n", "input 1 6\n"));
  check_reads_back(d.good(g.h), d.table);

  /* From two groups further out: none goes through while everything inside takes it. */
  const Graph mid = d.make("mid"), top = d.make("top");
  UT_CHECK(ok(g.def->setInterfaceDefault(1, cd::PropValue())));
  UT_CHECK(ok(g.def->unlink(link_into(g, 10, "x"))));
  UT_CHECK(ok(mid.def->addInterface(cd::SocketSide::Input, "free", "float", -1, 1).status()));
  cd::NodeState group = node_state(20, cd::kGraphGroupType);
  group.group = g.id;
  UT_CHECK(ok(mid.def->insertNode(group)) && ok(mid.def->insertNode(node_state(11, cd::kGraphInputType))));
  UT_CHECK(ok(mid.def->link({cd::NodeId{11}, key(1)}, {cd::NodeId{20}, key(1)}).status()));
  group.id = cd::NodeId{30};
  group.group = mid.id;
  UT_CHECK(ok(top.def->insertNode(group)));
  UT_CHECK(d.good(top.h).graph.find("  node 30 group d2\n    1 = none\n") != std::string::npos);
  /* An edit two levels in changes the outer text: x needs a number. */
  const uint64_t before = top.def->contentVersion();
  UT_CHECK(ok(g.def->link({cd::NodeId{11}, key(1)}, {clamp, "x"}).status()));
  UT_CHECK(d.good(top.h).graph.find("  node 30 group d2\n    1 = value\n") != std::string::npos);
  UT_CHECK(top.def->contentVersion() == before);
}

void test_errors()
{
  using Code = dcc::ProcError::Code;
  /* one edit of the sample, and the error it gives: in which graph, at which node */
  auto expect = [](const char *what, Code code, proc::ErrorCode ir, const char *graph, int64_t node, auto change) {
    Doc d;
    const Sample s = make_sample(d);
    change(d, s);
    const Text t = d.text(s.root.h);
    const bool right = !t.ok && t.error.code == code && t.error.ir == ir && str(t.error.graph) == graph &&
                       t.error.node == node && t.error.message.size() > 0;
    printf("error: %-34s %s\n", what, t.ok ? "(none)" : t.error.describe().c_str());
    UT_CHECK(right);
    UT_CHECK(t.error.block == (std::string_view(graph) == "ramp" ? s.ramp.id : s.root.id));
  };
  constexpr proc::ErrorCode kNone = proc::ErrorCode::None;

  expect("a type nobody registered", Code::UnknownType, kNone, "ramp", 50, [](Doc &, const Sample &s) {
    UT_CHECK(ok(s.ramp.def->insertNode(node_state(50, "other.node"))));
  });
  expect("a type that isn't in the table", Code::UnknownType, kNone, "ramp", 50, [](Doc &d, const Sample &s) {
    cd::NodeTypeDef def("proc.extra");
    def.kind(dcc::kProcKind).output("x", "float");
    UT_CHECK(ok(d.rt.ext<cd::NodeTypeRegistry>().add(std::move(def)).status()));
    UT_CHECK(ok(s.ramp.def->insertNode(node_state(50, "proc.extra"))));
  });
  expect("a node of another kind", Code::WrongKind, kNone, "ramp", 50, [](Doc &d, const Sample &s) {
    /* coredcc refuses one whose type it knows, so the type comes later */
    UT_CHECK(ok(s.ramp.def->insertNode(node_state(50, "shader.mix"))));
    UT_CHECK(ok(d.rt.ext<cd::GraphKindRegistry>().add("test.shader")));
    cd::NodeTypeDef def("shader.mix");
    def.kind("test.shader").output("x", "float");
    UT_CHECK(ok(d.rt.ext<cd::NodeTypeRegistry>().add(std::move(def)).status()));
  });
  expect("a group without a graph", Code::MissingGroup, kNone, "main", 21, [](Doc &, const Sample &s) {
    UT_CHECK(ok(s.root.def->setGroup(cd::NodeId{21}, cd::BlockId())));
  });
  expect("a group of another kind", Code::WrongKind, kNone, "main", 50, [](Doc &d, const Sample &s) {
    cd::NodeState n = node_state(50, cd::kGraphGroupType);
    n.group = d.make("plain", "").id;
    UT_CHECK(!s.root.def->insertNode(n).ok());
    UT_CHECK(ok(s.root.def->restoreNode(n))); /* as a file may have it */
  });
  expect("a group in itself", Code::Ir, proc::ErrorCode::Recursion, "ramp", 50, [](Doc &, const Sample &s) {
    cd::NodeState n = node_state(50, cd::kGraphGroupType);
    n.group = s.ramp.id;
    UT_CHECK(!s.ramp.def->insertNode(n).ok());
    UT_CHECK(ok(s.ramp.def->restoreNode(n)));
  });
  expect("a node of an older version", Code::OpVersion, kNone, "main", 50, [](Doc &, const Sample &s) {
    cd::NodeState n = node_state(50, "proc.num.scale");
    n.typeVersion = 1;
    UT_CHECK(ok(s.root.def->insertNode(n)));
  });
  expect("a feedback read without a write", Code::Ir, proc::ErrorCode::FeedbackPair, "ramp", 10,
         [](Doc &, const Sample &s) { UT_CHECK(ok(s.ramp.def->removeNode(cd::NodeId{12}))); });
  expect("a cycle", Code::Ir, proc::ErrorCode::Cycle, "ramp", 11, [](Doc &, const Sample &s) {
    UT_CHECK(ok(s.ramp.def->insertNode(node_state(50, "proc.num.add"))));
    UT_CHECK(ok(s.ramp.def->link({cd::NodeId{50}, "sum"}, {cd::NodeId{11}, "b"}).status()));
    cd::LinkState l; /* link() refuses it */
    l.id = cd::LinkId{s.ramp.def->newId()};
    l.from = cd::NodeId{11};
    l.fromKey = "sum";
    l.to = cd::NodeId{50};
    l.toKey = "a";
    UT_CHECK(ok(s.ramp.def->insertLink(l)));
  });
  expect("a link into a group", Code::InteriorLink, kNone, "main", 23, [](Doc &, const Sample &s) {
    UT_CHECK(ok(s.root.def->link({cd::NodeId{20}, "@11.sum"}, {cd::NodeId{23}, "a"}).status()));
  });
  expect("a vector to a number", Code::Ir, proc::ErrorCode::NoConversion, "main", 23, [](Doc &, const Sample &s) {
    UT_CHECK(ok(s.root.def->addInterface(cd::SocketSide::Input, "v", "vec3", -1, 60).status()));
    UT_CHECK(ok(s.root.def->link({cd::NodeId{15}, key(60)}, {cd::NodeId{23}, "a"}).status()));
  });
  expect("an interface type we don't have", Code::UnknownType, kNone, "main", 60, [](Doc &, const Sample &s) {
    UT_CHECK(ok(s.root.def->addInterface(cd::SocketSide::Input, "m", "mat4", -1, 60).status()));
  });

  /* the root itself */
  Doc d;
  UT_CHECK(d.text(d.make("plain", "").h).error.code == Code::WrongKind);
  UT_CHECK(d.text(cd::BlockHandle()).error.code == Code::NotAGraph);
  /* an op of another version than the node type was made from */
  const Sample s = make_sample(d);
  d.table = number_table(3);
  UT_CHECK(d.text(s.root.h).error.code == Code::OpVersion && d.text(s.root.h).error.node == 22);
}

/* A link that doesn't work counts as no link, and is reported. */
void test_broken_links()
{
  Doc d;
  const Sample s = make_sample(d);
  UT_CHECK(d.good(s.root.h).warnings.empty());
  UT_CHECK(ok(s.ramp.def->unlink(link_into(s.ramp, 11, "a"))));
  const Text without = d.good(s.root.h);
  UT_CHECK(without.graph.find("  node 11 num.add\n    a = value\n") != std::string::npos);
  cd::LinkState l;
  l.id = cd::LinkId{s.ramp.def->newId()};
  l.from = cd::NodeId{10};
  l.fromKey = "gone";
  l.to = cd::NodeId{11};
  l.toKey = "a";
  UT_CHECK(ok(s.ramp.def->insertLink(l)));
  Text t = d.good(s.root.h);
  UT_CHECK(t.graph == without.graph && t.run == without.run);
  UT_CHECK(same(t.warnings, "ramp/11: the link to input a is ignored: node 10 (proc.feedback.read.float) has no output "
                            "'gone'\n"));

  /* The interface input that the clamp's limit is linked to. The link from outside goes too, as the
   * group node has no such input any more. */
  UT_CHECK(ok(s.ramp.def->removeInterface(8)));
  t = d.good(s.root.h);
  UT_CHECK(t.graph.find("    limit = none\n") != std::string::npos);
  UT_CHECK(t.warnings.find("ramp/13: the link to input limit is ignored: ") != std::string::npos);
  printf("%s", t.warnings.c_str());

  /* An output that a group has lost, two definitions of warnings: the root's come first. */
  UT_CHECK(ok(s.ramp.def->removeInterface(6)));
  t = d.good(s.root.h);
  UT_CHECK(t.warnings.compare(0, 5, "main/") == 0 && t.warnings.find("\nramp/") != std::string::npos);
  printf("%s", t.warnings.c_str());
}

struct Body {
};
struct Face {
};

} // namespace

template <> struct coredcc::PayloadTraits<Body> {
  static constexpr const char *name = "proc.body";
};
template <> struct coredcc::PayloadTraits<Face> {
  static constexpr const char *name = "proc.ref.face";
};

namespace {

void test_registration()
{
  using ubertopo::test::input;
  using ubertopo::test::make_op;
  Doc d;
  const cd::NodeTypeRegistry &types = d.rt.ext<cd::NodeTypeRegistry>();
  const cd::NodeType *scale = types.find("proc.num.scale");
  UT_CHECK(scale && scale->version == 2 && scale->inputs.size() == 1 && scale->outputs.size() == 1);
  UT_CHECK(scale && scale->params.size() == 2 && !scale->params[0].value && scale->params[1].value);
  const cd::NodeType *write = types.find("proc.feedback.write.float");
  const cd::NodeType *of_int = types.find("proc.feedback.write.int");
  UT_CHECK(write && of_int && write->outputs.size() == 0 && write->inputs[0].type == of_int->inputs[0].type);
  const int count = types.size();
  const cd::NodeType *script = types.find(dcc::kProcScript);
  UT_CHECK(script && script->inputs.size() == 0 && script->outputs.size() == 0 && script->params.size() == 1);
  UT_CHECK(ok(dcc::register_proc_graphs(d.rt, d.table)) && types.size() == count);
  UT_CHECK(dcc::register_proc_graphs(d.rt, number_table(3)).code() == cd::StatusCode::AlreadyExists);

  /* A type without literals needs a C++ type in coredcc before its ops can be registered. */
  proc::OpTable table = number_table();
  proc::string why;
  proc::TypeDef def;
  def.name = "body";
  const proc::TypeId body = table.add_type(def, why);
  def.name = "ref.face";
  def.kind = proc::TypeKind::Ref;
  const proc::TypeId face = table.add_type(def, why);
  const proc::OpDef make = make_op("body.make", 1, {input("size", proc::kFloat)}, {{"body", body}, {"top", face}});
  const proc::OpDef cap = make_op("body.cap", 1, {input("body", body), input("face", face, true)}, {{"body", body}});
  UT_CHECK(table.add_op(make, why) >= 0 && table.add_op(cap, why) >= 0);
  UT_CHECK(dcc::register_proc_graphs(d.rt, table).code() == cd::StatusCode::FailedPrecondition);
  UT_CHECK(types.size() == count);
  UT_CHECK(ok(d.rt.ext<cd::SocketTypeRegistry>().addPayloadType<Body>().status()));
  UT_CHECK(ok(d.rt.ext<cd::SocketTypeRegistry>().addPayloadType<Face>().status()));
  UT_CHECK(ok(dcc::register_proc_graphs(d.rt, table)) && types.size() == count + 2);
  d.table = table;
  const Graph g = d.make("bodies");
  UT_CHECK(ok(g.def->insertNode(node_state(1, "proc.body.make"))));
  UT_CHECK(ok(g.def->insertNode(node_state(2, "proc.body.cap"))));
  UT_CHECK(same(d.says(g.h), "bodies/2: input body needs a value"));
  UT_CHECK(ok(g.def->link({cd::NodeId{1}, "body"}, {cd::NodeId{2}, "body"}).status()));
  UT_CHECK(d.good(g.h).graph.find("    body = 1 body\n    face = none\n") != std::string::npos);

  /* What coredcc's sockets can't say: an enum that is an input. */
  const proc::TypeId mode = table.find_type("mode");
  UT_CHECK(table.add_op(make_op("num.pick", 1, {input("mode", mode)}, {{"x", proc::kFloat}}), why) >= 0);
  const cd::Status refused = dcc::register_proc_graphs(d.rt, table);
  UT_CHECK(refused.code() == cd::StatusCode::Unsupported && types.size() == count + 2);
  printf("registration: %s\n", refused.message());

  /* A snapshot parameter needs a kind of snapshot. An op can't be named as a script's node is. */
  proc::OpTable other;
  def = proc::TypeDef();
  def.name = "path";
  def.kind = proc::TypeKind::Snapshot;
  def.row = "point";
  def.columns = 3;
  const proc::TypeId path = other.add_type(def, why);
  UT_CHECK(other.add_op(make_op("doc.path", 1, {}, {{"x", proc::kFloat}}, {{"block", path, false, {}}}), why) >= 0);
  UT_CHECK(dcc::register_proc_graphs(d.rt, other).code() == cd::StatusCode::Unsupported);
  /* The same for a grid, and a kind that makes rows doesn't help. Nor does one without a content hash. */
  proc::OpTable grids;
  def = proc::TypeDef();
  def.name = "samples";
  def.kind = proc::TypeKind::Grid;
  const proc::TypeId samples = grids.add_type(def, why);
  UT_CHECK(grids.add_op(make_op("doc.grid", 1, {}, {{"x", proc::kFloat}}, {{"heights", samples, false, {}}}), why) >= 0);
  UT_CHECK(dcc::register_proc_graphs(d.rt, grids).code() == cd::StatusCode::Unsupported);
  dcc::ProcSnapshotKind kind;
  kind.block = cd::kGraphDefType;
  kind.content = [](const void *) { return proc::Hash128{1, 1}; };
  auto refuses = [&](const proc::OpTable &t, const dcc::ProcSnapshotKind &with) {
    dcc::ProcSnapshots kinds;
    kinds.add(with);
    return dcc::register_proc_graphs(d.rt, t, kinds).code() == cd::StatusCode::Unsupported;
  };
  dcc::ProcSnapshotKind rows = kind, grid = kind;
  rows.read = [](const void *, proc::Vector<proc::SnapshotRow, 1> &, proc::string &) { return true; };
  grid.read_grid = [](const void *, proc::string &why) { return proc::Grid::make(0, 0, {}, why); };
  rows.type = grid.type = "samples";
  UT_CHECK(refuses(grids, rows));
  rows.type = grid.type = "path";
  UT_CHECK(refuses(other, grid));
  rows.content = grid.content = nullptr;
  UT_CHECK(refuses(other, rows));
  grid.type = "samples";
  UT_CHECK(refuses(grids, grid));
  proc::OpTable script_op;
  UT_CHECK(script_op.add_op(make_op("script", 1, {}, {{"x", proc::kFloat}}), why) >= 0);
  UT_CHECK(dcc::register_proc_graphs(d.rt, script_op).code() == cd::StatusCode::AlreadyExists);
  UT_CHECK(types.size() == count + 2);
}

} // namespace

int main()
{
  test_same_text();
  test_undo_and_files();
  test_links();
  test_versions();
  test_unlinked();
  test_errors();
  test_broken_links();
  test_registration();
  return ut_test_end();
}
