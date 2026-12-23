/* The kept bridge (dcc/proc/bridge.h): what each kind of edit makes it do again, always compared with
 * a new bridge; scripts; and paths from the document. Random edits are in test_dcc_proc_random.cc. */

#include "proc_graph_from_text.h"

#include "../support/curve_fixture.h"
#include "../support/topo_fixtures.h"

using namespace ubertopo;

namespace {

using Code = dcc::ProcError::Code;

/* d3 uses d1 and the script d2; the root uses d3, whose limit goes through d1 to an optional input. */
const char *const kNumbers = R"(ubertopo-proc 1
op math.mul 1
op num.add 1
op num.clamp 1
op num.scale 2
def d1 group
  in 1 float "x"
  in 2 float "limit"
  out 3 float "y"
  node 10 num.clamp
    x = in 1
    limit = in 2
  result 3 = 10 y
def d2 script
  in 1 float "height"
  out 2 float "width"
  text "width = height * 2;"
def d3 group
  in 1 float "x"
  in 2 float "limit"
  out 3 float "y"
  node 10 group d1
    1 = in 1
    2 = in 2
  node 11 group d2
    1 = in 1
  node 12 num.add
    a = 10 3
    b = 11 2
  result 3 = 12 sum
def d4 root
  in 1 float "x"
  out 2 float "y"
  node 10 group d3
    1 = in 1
    2 = none
  node 11 num.scale
    param mode up
    x = 10 3
  node 12 num.add
    a = 11 y
    b = value
  result 2 = 12 sum
end
)";

const char *const kPathGraph = R"(ubertopo-proc 1
op curve.stations 1
op doc.curve 1
def d1 root
  out 1 points "points"
  node 10 doc.curve
  node 11 curve.stations
    path = 10 path
    spacing = value
  result 1 = 11 points
end
)";

struct Numbers {
  SpikeDoc d{number_table()};
  TextGraphs t = graphs_from_text(d, kNumbers);
  KeptBridge k{d};
  cd::BlockHandle root = t.root().h;

  Numbers()
  {
    UT_CHECK(k.did_only(root, 4, 4, 4) && k.good);
    UT_CHECK(same(str(k.b.graph().graph.text), kNumbers));
  }
  cd::GraphDef &def(const char *label)
  {
    return *t.at(label).def;
  }
};

/* ---- what each edit makes again ---- */

void test_work()
{
  /* definitions read, texts made, values collected */
  auto one = [](const char *what, int read, int texts, int values, auto &&edit, bool checked = false) {
    Numbers n;
    edit(n);
    const bool right = n.k.did_only(n.root, read, texts, values) && n.k.good &&
                       n.k.did.programs_checked == (texts > 0 || checked);
    printf("work: %-46s %d read, %d texts, %d values\n", what, int(n.k.did.definitions_read), int(n.k.did.texts_made),
           int(n.k.did.values_collected));
    if (!right) {
      fprintf(stderr, "  wrong: %s\n%s", what, n.k.good ? "" : n.k.got.c_str());
    }
    UT_CHECK(right);
    UT_CHECK(n.k.did_only(n.root, 0, 0, 0) && n.k.did.programs_checked == 0);
  };
  const cd::NodeId n10{10}, n11{11}, n12{12};
  one("nothing", 0, 0, 0, [](Numbers &) {});
  one("a value parameter", 0, 0, 1,
      [&](Numbers &n) { UT_CHECK(ok(n.def("d4").setParam(n11, "factor", number(7)))); });
  one("a structural parameter", 1, 1, 1,
      [&](Numbers &n) { UT_CHECK(ok(n.def("d4").setParam(n11, "mode", cd::PropValue::ofEnum(1)))); });
  one("a script's text", 1, 1, 2, [&](Numbers &n) {
    UT_CHECK(ok(n.def("d2").setParam(n10, dcc::kProcScriptText, cd::PropValue::ofString("width = height * 3;"))));
  });
  one("a label and a position", 0, 0, 0, [&](Numbers &n) {
    UT_CHECK(ok(n.def("d4").setLabel(n11, "big")) && ok(n.def("d4").setPosition(n11, 3, 4)));
  });
  one("the literal of an input that needs a value", 0, 0, 1,
      [&](Numbers &n) { UT_CHECK(ok(n.def("d4").setLiteral(n12, "b", number(5)))); });
  one("that literal, back to never set", 0, 0, 1,
      [&](Numbers &n) { UT_CHECK(ok(n.def("d4").setLiteral(n12, "b", cd::PropValue()))); });
  one("the first literal of a group's optional input", 1, 1, 1,
      [&](Numbers &n) { UT_CHECK(ok(n.def("d4").setLiteral(n10, key(2), number(5)))); });
  one("an inner input gets a default", 0, 1, 2,
      [&](Numbers &n) { UT_CHECK(ok(n.def("d3").setInterfaceDefault(2, number(5)))); });
  /* d3, between the two, stays: this is why whether `none` is accepted has to be compared */
  one("two definitions up, none isn't accepted any more", 1, 2, 3, [&](Numbers &n) {
    UT_CHECK(ok(n.def("d1").link({cd::NodeId{kInputNode}, key(2)}, {n10, "x"}).status()));
  });
  one("another block of the document", 0, 0, 0, [](Numbers &n) { n.d.make("other"); });
  one("the name of a block", 0, 0, 0, [](Numbers &n) { UT_CHECK(ok(n.d.lib.rename(n.t.at("d1").h, "clamp"))); });
  one("the name of an inner input", 2, 2, 2, /* it is part of what topology() checks */
      [](Numbers &n) { UT_CHECK(ok(n.def("d1").setInterfaceName(1, "in"))); });
  one("a definition is left out", 1, 1, 2, [&](Numbers &n) { UT_CHECK(ok(n.def("d3").removeNode(n11))); });
}

/* The Library's epoch isn't a reason, though section 3.6 names it. A block that goes and comes back
 * moves it; what a graph refers to is looked up in every translation, so that is seen anyway. */
void test_epoch()
{
  Numbers n;
  const uint64_t epoch = n.d.lib.epoch();
  const Graph other = n.d.make("other");
  UT_CHECK(n.d.lib.epoch() != epoch);
  UT_CHECK(n.k.did_only(n.root, 0, 0, 0) && n.k.good);
  UT_CHECK(ok(n.d.run(cd::kDeleteBlockCommand, {{"block", Doc::pointer(other)}}).status()));
  UT_CHECK(n.k.did_only(n.root, 0, 0, 0) && n.k.good);
}

/* A block's name moves the epoch and no version of its graph, and errors and warnings use it. */
void test_names()
{
  Numbers n;
  UT_CHECK(ok(n.def("d1").removeInterface(2)));
  UT_CHECK(n.k.translate(n.root) && n.k.good && n.k.got.find("d1/10: the link to input limit") != std::string::npos);
  const uint64_t epoch = n.d.lib.epoch(), content = n.def("d1").contentVersion();
  UT_CHECK(ok(n.d.lib.rename(n.t.at("d1").h, "other")));
  printf("names: the epoch %s, contentVersion %s\n", n.d.lib.epoch() == epoch ? "stays" : "moves",
         n.def("d1").contentVersion() == content ? "stays" : "moves");
  UT_CHECK(n.k.did_only(n.root, 0, 0, 0));
  UT_CHECK(n.k.got.find("other/10: the link to input limit") != std::string::npos);
}

/* Another root, an error in between, and definitions that come back. */
void test_roots()
{
  Numbers n;
  UT_CHECK(n.k.did_only(n.t.at("d3").h, 0, 0, 0) && n.k.good && n.k.did.programs_checked == 1);
  UT_CHECK(n.k.did_only(n.root, 1, 1, 1) && n.k.good); /* it was forgotten */
  UT_CHECK(n.k.did_only(n.t.at("d1").h, 0, 0, 0) && n.k.good);
  UT_CHECK(n.k.did_only(n.root, 3, 3, 3) && n.k.good);

  const Graph shader = n.d.make("stranger", "");
  UT_CHECK(n.k.translate(shader.h) && !n.k.good && n.k.b.error().code == Code::WrongKind);
  UT_CHECK(n.k.translate(cd::BlockHandle()) && !n.k.good && n.k.b.error().code == Code::NotAGraph);
  UT_CHECK(n.k.did_only(n.root, 0, 0, 0) && n.k.good); /* an error forgets nothing */

  UT_CHECK(ok(n.d.run(cd::kDeleteBlockCommand, {{"block", Doc::pointer(n.t.at("d1"))}, {"cascade", cd::PropValue::ofBool(true)}}).status()));
  UT_CHECK(n.k.translate(n.root));
  printf("roots: %s", n.k.got.c_str());
  UT_CHECK(n.d.undo());
  UT_CHECK(n.k.translate(n.root) && n.k.good && str(n.k.b.graph().graph.text) == kNumbers);
}

/* The registries can change under a kept definition too. */
void test_late_type()
{
  Numbers n;
  UT_CHECK(ok(n.def("d4").insertNode(node_state(50, "proc.late"))));
  UT_CHECK(n.k.translate(n.root) && !n.k.good && n.k.b.error().code == Code::UnknownType);
  const std::string before = n.k.got;
  cd::NodeTypeDef def("proc.late");
  def.kind(dcc::kProcKind).output("x", "float");
  UT_CHECK(ok(n.d.rt.ext<cd::NodeTypeRegistry>().add(std::move(def)).status()));
  UT_CHECK(n.k.translate(n.root) && !n.k.good && n.k.got != before);
  printf("late type: %slate type: %s", before.c_str(), n.k.got.c_str());
}

/* ---- scripts ---- */

void test_scripts()
{
  Numbers n;
  const Graph &script = n.t.at("d2");
  const cd::NodeId node{10};
  auto text = [&](const char *t) {
    UT_CHECK(ok(script.def->setParam(node, dcc::kProcScriptText, cd::PropValue::ofString(t))));
  };
  auto fails = [&](Code code, const char *start) {
    const bool equal = n.k.translate(n.root);
    printf("script: %s", n.k.got.c_str());
    return equal && !n.k.good && n.k.b.error().code == code &&
           str(n.k.b.error().describe()).compare(0, strlen(start), start) == 0;
  };
  text("width = height * ;");
  UT_CHECK(fails(Code::Ir, "d2/10: "));
  text("width = height; height = 2;");
  UT_CHECK(fails(Code::Ir, "d2/10: "));
  text("");
  UT_CHECK(fails(Code::Ir, "d2/10: "));
  text("a = height * 2; width = a + 1;");
  UT_CHECK(n.k.translate(n.root) && n.k.good);
  /* the ops that a script stands for are in the text */
  UT_CHECK(str(n.k.b.graph().graph.text).find("op math.add 1\n") != std::string::npos);

  /* names of sockets are the script's variables */
  UT_CHECK(ok(script.def->setInterfaceName(1, "h")));
  UT_CHECK(fails(Code::Ir, "d2/10: "));
  UT_CHECK(ok(script.def->setInterfaceName(1, "height")));

  /* beside another node, whichever has the smaller id, also a graph's own input */
  for (const auto &[id, type] : {std::pair<int64_t, const char *>{5, "proc.num.add"},
                                 {20, cd::kGraphInputType},
                                 {21, dcc::kProcScript}})
  {
    UT_CHECK(ok(script.def->insertNode(node_state(id, type))));
    UT_CHECK(fails(Code::Script, "d2/10: "));
    UT_CHECK(ok(script.def->removeNode(cd::NodeId{id})));
  }
  UT_CHECK(n.k.translate(n.root) && n.k.good);
  cd::NodeState old = node_state(10, dcc::kProcScript);
  old.typeVersion = 7;
  UT_CHECK(ok(script.def->removeNode(node)) && ok(script.def->insertNode(old)));
  UT_CHECK(fails(Code::OpVersion, "d2/10"));

  /* a script can't be the root */
  Numbers m;
  UT_CHECK(m.k.translate(m.t.at("d2").h) && !m.k.good && m.k.b.error().code == Code::Ir);
  printf("script: %s", m.k.got.c_str());
}

/* ---- paths ---- */

struct PathDoc {
  SpikeDoc d;
  TextGraphs t = graphs_from_text(d, kPathGraph);
  KeptBridge k{d};
  cd::BlockHandle root = t.root().h;

  void use(cd::BlockId id)
  {
    UT_CHECK(ok(t.root().def->setParam(cd::NodeId{10}, "block", SpikeDoc::path_pointer(id))));
  }
  /* The ids of the snapshot's rows, as numbers. */
  std::vector<uint64_t> order()
  {
    std::vector<uint64_t> out;
    UT_CHECK(k.translate(root) && k.good);
    if (!k.good) {
      fprintf(stderr, "%s", k.got.c_str());
      return out;
    }
    const dcc::ProcGraph &g = k.b.graph();
    for (const proc::SnapshotRow &r : g.values.defs[g.program.root][0].rows) {
      out.push_back(r.id.lo);
    }
    return out;
  }
};

void test_path_order()
{
  using Ids = std::vector<uint64_t>;
  const std::vector<Point> p = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 1, 0}};
  PathDoc doc;
  auto order = [&](const std::vector<Wire> &wires) {
    doc.use(doc.d.add_path("path", make_path(p, wires)));
    return doc.order();
  };
  /* the end with the smaller id is first, however the wires are drawn */
  UT_CHECK((order({{1, 2}, {2, 3}, {3, 4}}) == Ids{1, 2, 3, 4}));
  UT_CHECK((order({{4, 3}, {3, 2}, {2, 1}}) == Ids{1, 2, 3, 4}));
  UT_CHECK((order({{3, 1}, {1, 4}, {4, 2}}) == Ids{2, 4, 1, 3}));
  UT_CHECK((order({{4, 1}, {3, 2}, {2, 1}}) == Ids{3, 2, 1, 4}));
}

void test_path_refusals()
{
  PathDoc doc;
  auto refused = [&](const char *why) {
    const bool equal = doc.k.translate(doc.root);
    const std::string wanted = std::string("d1/10: parameter block: ") + why;
    const bool right = equal && !doc.k.good && doc.k.b.error().code == Code::Snapshot &&
                       str(doc.k.b.error().describe()) == wanted;
    if (!right) {
      fprintf(stderr, "wanted %s\ngot %s", wanted.c_str(), doc.k.got.c_str());
    }
    printf("path: %s\n", wanted.c_str());
    return right;
  };
  UT_CHECK(refused("no block is set"));
  const std::vector<Point> p = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {2, 1, 0}, {5, 5, 0}, {6, 5, 0}, {6, 6, 0}};
  auto with = [&](size_t points, const std::vector<Wire> &wires) {
    doc.use(doc.d.add_path("path", make_path({p.begin(), p.begin() + long(points)}, wires)));
  };
  with(0, {});
  UT_CHECK(refused("the path is empty"));
  with(2, {});
  UT_CHECK(refused("the path has no edge"));
  with(4, {{1, 2}, {2, 3}, {2, 4}});
  UT_CHECK(refused("the path branches"));
  with(4, {{1, 2}, {2, 3}, {3, 4}, {4, 1}});
  UT_CHECK(refused("the path is closed"));
  with(6, {{1, 2}, {2, 3}, {3, 4}, {5, 6}});
  UT_CHECK(refused("the path is in several pieces"));
  with(7, {{1, 2}, {2, 3}, {3, 4}, {5, 6}, {6, 7}, {7, 5}}); /* one of them closed: two ends in all */
  UT_CHECK(refused("the path is in several pieces"));
  with(3, {{1, 2}});
  UT_CHECK(refused("the path has a vertex without an edge"));

  Path curved = make_path({p.begin(), p.begin() + 2}, {{1, 2}});
  {
    topo::Editor<double> ed(curved, nullptr);
    litestl::attr::PoolRef arc;
    double length = 0;
    uint32_t edge = 0, v[2] = {0, 0};
    curved.edges.for_each_live([&](uint32_t e) { edge = e; });
    const auto vs = curved.edge_verts(topo::EdgeRef(edge));
    v[0] = vs[0].i, v[1] = vs[1].i;
    UT_CHECK(test::arc_carrier(ed, topo::VertRef(v[0]), topo::VertRef(v[1]), 0.3, &arc, &length) ==
             topo::EditCode::Ok);
    UT_CHECK(ed.set_edge_curve(topo::EdgeRef(edge), arc, 0, length) == topo::EditCode::Ok);
  }
  doc.use(doc.d.add_path("arc", std::move(curved)));
  UT_CHECK(refused("the path has a curved edge"));

  test::GridBuilder<double> box;
  box.face({{{0, 0, 0}, {256, 0, 0}, {0, 256, 0}}});
  Path sheet;
  topo::BuildReport report;
  UT_CHECK(box.b.build(sheet, report));
  doc.use(doc.d.add_path("sheet", std::move(sheet)));
  UT_CHECK(refused("the path has faces"));

  /* a block of another type: coredcc refuses the pointer first */
  const cd::Status wrong =
      doc.t.root().def->setParam(cd::NodeId{10}, "block", Doc::pointer(doc.d.make("graph")));
  printf("path: a pointer to a graph: %s\n", wrong.ok() ? "taken" : wrong.toString().c_str());

  const cd::BlockId gone = doc.d.add_path("gone", fence_path());
  doc.use(gone);
  UT_CHECK(doc.k.translate(doc.root) && doc.k.good);
  UT_CHECK(ok(doc.d.run(cd::kDeleteBlockCommand, {{"block", SpikeDoc::path_pointer(gone)}, {"cascade", cd::PropValue::ofBool(true)}}).status()));
  UT_CHECK(doc.k.translate(doc.root) && !doc.k.good && doc.k.b.error().code == Code::Snapshot);
  printf("path: %s", doc.k.got.c_str());
  UT_CHECK(doc.d.undo());
  UT_CHECK(doc.k.translate(doc.root) && doc.k.good);
}

void test_path_changes()
{
  PathDoc doc;
  const cd::BlockId id = doc.d.add_path("path", fence_path());
  doc.use(id);
  UT_CHECK(doc.k.did_only(doc.root, 1, 1, 1, 1) && doc.k.good);
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 0, 0));

  /* moving a vertex makes the snapshot again and nothing else; so does undo */
  const std::string before = doc.k.got;
  UT_CHECK(doc.d.edit_path(id, PathEdit::Move, 5));
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 0, 1) && doc.k.good && doc.k.got != before);
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 0, 0));
  UT_CHECK(doc.d.undo());
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 0, 1) && doc.k.got == before);

  /* a value beside it: the definition's values are collected, and the snapshot stays */
  UT_CHECK(ok(doc.t.root().def->setLiteral(cd::NodeId{11}, "spacing", number(3))));
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 1, 0) && doc.k.good);

  /* an error of the path and back */
  UT_CHECK(doc.d.edit_path(id, PathEdit::Loose, 5));
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 0, 1) && !doc.k.good);
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 0, 0) && !doc.k.good);
  UT_CHECK(doc.d.undo());
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 0, 1) && doc.k.good);

  /* another block with the same content */
  doc.use(doc.d.add_path("copy", fence_path()));
  UT_CHECK(doc.k.did_only(doc.root, 0, 0, 1, 1) && doc.k.good);

  /* two nodes with one block have one snapshot */
  UT_CHECK(ok(doc.t.root().def->insertNode(node_state(12, "proc.doc.curve"))) &&
           ok(doc.t.root().def->setParam(cd::NodeId{12}, "block", SpikeDoc::path_pointer(id))));
  doc.use(id);
  UT_CHECK(doc.k.did_only(doc.root, 1, 1, 1, 1) && doc.k.good);
}

/* Equal by content, whatever object holds it. */
void test_payloads()
{
  using Face = spike::Payload<spike::FaceName>;
  auto face = [](uint64_t id) {
    spike::FaceName f;
    f.id = PersistentId{id, 1};
    return Face{proc::Shared<const spike::FaceName>(litestl::alloc::New<spike::FaceName>("face", f))};
  };
  using Traits = cd::PayloadTraits<Face>;
  const Face a = face(1);
  UT_CHECK(Traits::equal(a, a) && Traits::equal(a, face(1)) && !Traits::equal(a, face(2)) && !Traits::equal(a, Face()));

  SpikeDoc d;
  cd::SocketTypeRegistry &sockets = d.rt.ext<cd::SocketTypeRegistry>();
  for (const char *name : {"proc.body", "proc.points", "proc.ref.face"}) {
    UT_CHECK(sockets.find(name) != nullptr);
  }
  const cd::NodeType *extrude = d.rt.ext<cd::NodeTypeRegistry>().find("proc.body.extrude");
  UT_CHECK(extrude && extrude->inputs.size() == 3 && extrude->outputs.size() == 2);
}

} // namespace

int main()
{
  test_work();
  test_epoch();
  test_names();
  test_roots();
  test_late_type();
  test_scripts();
  test_path_order();
  test_path_refusals();
  test_path_changes();
  test_payloads();
  return ut_test_end();
}
