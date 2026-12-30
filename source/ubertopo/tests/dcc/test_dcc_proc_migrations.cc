/* Old nodes that are brought up to date when a document is read (docs/plans/2026-12-30-graph-migrations.md): every
 * example of the plan, on tables that are made for it, and the cases that broke its first draft. */

#include "proc_migration_rig.h"

namespace {

/* The product's ops of the examples, with what they need. */
const std::string kShapes = "type section opaque\ntype curve opaque\ntype shape opaque\n";

/* ---- without a step ---- */

void test_new_input()
{
  const std::string sweep = kShapes + "op sweep 2 exact in section:section in curve:curve in material:string=\"\""
                                      " in fineness:int=12 optional hint:float out shape:shape";
  const File file = document({{1, "sweep", 1, {{"material", "steel"}}}});
  UT_CHECK(same(migrate(sweep, {}, file), "1 sweep 2 material=\"steel\"\n"));
  /* old graphs get another value than new nodes, and one that is linked or set keeps it */
  const StepList steps = {{"sweep", 1, [](OldNode &n) { n.set_input_if_unset("fineness", 8); }}};
  UT_CHECK(same(migrate(sweep, steps, file), "1 sweep 2 fineness=8 material=\"steel\"\n"));
  UT_CHECK(same(migrate(sweep, steps, document({{1, "sweep", 1, {{"fineness", 5}}}})), "1 sweep 2 fineness=5\n"));
}

/* ---- names ---- */

const char *const kTwo = "op two 2 fast in x:float in y:float param size:float param count:int out sum:float";

void test_rename_input()
{
  const StepList steps = {{"two", 1, [](OldNode &n) { n.rename_input("a", "x"); }}};
  UT_CHECK(same(migrate(kTwo, steps, document({{1, "two", 1, {{"a", 3.0}}}})), "1 two 2 x=3\n"));
  UT_CHECK(same(migrate(kTwo, steps, document({{1, "two"}, {2, "two"}}, {{1, "sum", 2, "a"}})),
                "1 two 2\n2 two 2\n1.sum > 2.x\n"));
  /* one that is switched off, below a link */
  const File off = document([](Doc &, const Graph &g) {
    cd::NodeState s = node_state(1, "proc.two");
    s.typeVersion = 1;
    s.literals = values_of({{"a", 3.0}});
    s.literals[0].off = true;
    UT_CHECK(ok(g.def->insertNode(s)));
    put(g, {{2, "two"}}, {{2, "sum", 1, "a"}});
  });
  UT_CHECK(same(migrate(kTwo, steps, off), "1 two 2 x=3 (off)\n2 two 2\n2.sum > 1.x\n"));
  /* something is left over under the new name */
  UT_CHECK(same(migrate(kTwo, steps, document({{1, "two", 1, {{"x", 1.0}, {"a", 3.0}}}})),
                "1 two 2 x=3\n"
                "warning 1: the value of input x (1) was dropped, because another one has the name now\n"));
  UT_CHECK(same(migrate(kTwo, steps,
                        document({{1, "two"}, {2, "two"}, {3, "two"}}, {{1, "sum", 3, "x"}, {2, "sum", 3, "a"}})),
                "1 two 2\n2 two 2\n3 two 2\n2.sum > 3.x\n"
                "warning 3: the link to input x was dropped, because another one has the name now\n"));
}

void test_swap()
{
  const StepList steps = {{"two", 1, [](OldNode &n) { n.swap_inputs("x", "y"); }}};
  UT_CHECK(same(migrate(kTwo, steps, document({{1, "two", 1, {{"x", 3.0}, {"y", 4.0}}}, {2, "two", 1, {{"x", 5.0}}}},
                                              {{1, "sum", 2, "y"}})),
                "1 two 2 x=4 y=3\n2 two 2 y=5\n1.sum > 2.x\n"));
}

void test_other_names()
{
  const StepList steps = {{"two", 1, [](OldNode &n) {
                          n.rename_param("big", "size");
                          n.rename_output("out", "sum");
                          n.param_to_input("shift", "y");
                          n.drop("gone");
                        }}};
  UT_CHECK(same(migrate(kTwo, steps,
                        document({{1, "two", 1, {{"gone", 1.0}}, {{"big", 2.0}, {"shift", 7}, {"gone", 1}}}, {2, "two"}},
                                 {{1, "out", 2, "x"}, {1, "out", 2, "gone"}})),
                "1 two 2 y=7 param size=2\n2 two 2\n1.sum > 2.x\n"));
  /* what nobody dropped is said */
  UT_CHECK(same(migrate(kTwo, {},
                        document({{1, "two", 1, {{"gone", 1.0}}, {{"lost", "a b"}}}, {2, "two"}},
                                 {{1, "out", 2, "x"}, {1, "sum", 2, "y"}, {1, "sum", 2, "gone"}})),
                "1 two 2\n2 two 2\n1.sum > 2.y\n"
                "warning 1: 1 link from output out was dropped, because this version of the op has none of that name\n"
                "warning 1: the value of input gone (1) was dropped, because this version of the op has none of that "
                "name\n"
                "warning 1: the value of parameter lost (\"a b\") was dropped, because this version of the op has none "
                "of that name\n"
                "warning 2: the link to input gone was dropped, because this version of the op has none of that "
                "name\n"));
}

/* An input that was a float is an int now. */
void test_types()
{
  const std::string table = "op pick 2 fast in at:int param scale:float out value:float";
  const File file = document({{1, "pick", 1, {{"at", 2.6}}, {{"scale", 180.0}}}, {2, "pick"}});
  UT_CHECK(same(migrate(table, {}, file),
                "1 pick 2 param scale=180\n2 pick 2\n"
                "warning 1: the value of input at (2.6) was dropped, because the input has another type now\n"));
  const StepList steps = {{"pick", 1, [](OldNode &n) {
                          n.convert("at", [](const cd::PropValue &v) {
                            return cd::PropValue::ofInt(int64_t(v.asFloat() + 0.5));
                          });
                          n.convert("scale", [](const cd::PropValue &v) { return number(v.asFloat() / 180); });
                        }}};
  UT_CHECK(same(migrate(table, steps, file), "1 pick 2 at=3 param scale=1\n2 pick 2\n"));
}

/* ---- another op ---- */

const char *const kMate = "type mate enum fastened revolute slider\n"
                          "op place.mate 2 exact in offset:float structural type:mate out items:float";

void test_become()
{
  const StepList steps = {{"place.joint", 1, [](OldNode &n) {
                          n.become("place.mate", 2);
                          n.set_param_if_unset("type", "revolute");
                        }}};
  const File file = document({{1, "place.joint", 1, {{"offset", 2.0}}},
                              {2, "place.joint", 1, {}, {{"type", "slider"}}},
                              {3, "place.mate", 1}},
                             {{1, "items", 2, "offset"}, {2, "items", 3, "offset"}});
  UT_CHECK(same(migrate(kMate, steps, file),
                "1 place.mate 2 offset=2 param type=\"revolute\"\n2 place.mate 2 param type=\"slider\"\n"
                "3 place.mate 2\n1.items > 2.offset\n2.items > 3.offset\n"));
  /* the later steps of the other op run too */
  const StepList more = {steps[0], {"place.mate", 2, [](OldNode &n) { n.rename_input("offset", "by"); }}};
  UT_CHECK(same(migrate("type mate enum fastened revolute slider\n"
                        "op place.mate 3 exact in by:float structural type:mate out items:float",
                        more, document({{1, "place.joint", 1, {{"offset", 2.0}}}})),
                "1 place.mate 3 by=2 param type=\"revolute\"\n"));
}

void test_fail()
{
  const StepList steps = {{"place.joint", 1, [](OldNode &n) {
                          n.set_input("offset", 9.0);
                          n.fail("place.joint was removed; use place.mate");
                          n.fail("too late");
                        }}};
  const File file = document({{102, "place.joint", 1, {{"offset", 2.0}}}, {3, "place.mate", 1}},
                             {{102, "items", 3, "offset"}});
  const std::string kept = "3 place.mate 2\n102 place.joint 1 offset=2\n102.items > 3.offset\n";
  UT_CHECK(same(migrate(kMate, steps, file), kept + "failed 102: place.joint was removed; use place.mate\n"));
  Program p(kMate, steps, file);
  UT_CHECK(migrated(p.g) == 1);
  UT_CHECK(same(p.says(p.g.h), "g/102: place.joint was removed; use place.mate"));
  /* a program that knows the op again finds it as it was */
  UT_CHECK(same(migrate("op place.joint 1 exact in offset:float out items:float\n" + std::string(kMate), {}, save(p)),
                kept));
}

/* ---- new nodes ---- */

const StepList kSplit = {{"sweep", 3, [](OldNode &n) {
                         NewNode caps = n.add("shape.cap", 1, "caps");
                         n.move_links("shape", caps, "shape");
                         caps.link("shape", n, "shape");
                       }}};
const std::string kSweep4 = kShapes + "op sweep 4 exact in section:section optional before:shape out shape:shape\n";

/* The nodes that migration has added have large ids. They are called A, B and so on here. */
std::string without_ids(std::string text)
{
  char name = 'A';
  for (size_t at = 0; at < text.size(); at++) {
    size_t end = at;
    while (end < text.size() && isdigit(static_cast<unsigned char>(text[end]))) {
      end++;
    }
    if (end - at > 6) {
      const std::string id = text.substr(at, end - at);
      for (size_t i = 0; (i = text.find(id, i)) != std::string::npos;) {
        text.replace(i, id.size(), 1, name);
      }
      name++;
    }
    else if (end > at) {
      at = end - 1;
    }
  }
  return text;
}

void test_split()
{
  const std::string table = kSweep4 + "op shape.cap 1 exact in shape:shape out shape:shape";
  /* two that are linked, and both are split */
  const File file = document({{1, "sweep", 3}, {2, "sweep", 3}, {3, "sweep", 4}},
                             {{1, "shape", 2, "before"}, {2, "shape", 3, "before"}, {1, "shape", 3, "section"}});
  const std::string want = "1 sweep 4\n2 sweep 4\n3 sweep 4\n";
  Program p(table, kSplit, file), q(table, kSplit, file);
  UT_CHECK(migrated(p.g) == 2 && p.graph_text() == q.graph_text() && save(p) == save(q));
  UT_CHECK(migrate(table, kSplit, file) == p.graph_text());
  std::map<int64_t, std::string> made;
  int with_new = 0;
  p.g.def->forEachNode([&](const cd::GraphNode &n) {
    if (n.id().value > 3) {
      made[n.id().value] = str(n.typeName());
      const cd::GraphLink *in = n.linkInto("shape");
      UT_CHECK(in && in->from->id().value <= 2 && in->id.value > 2000);
      with_new += in ? int(in->from->id().value) : 0;
    }
  });
  UT_CHECK(made.size() == 2 && with_new == 3 && p.graph_text().starts_with(want));
  for (const char *input : {"before", "section"}) {
    const cd::GraphLink *l = p.g.def->node(cd::NodeId{3})->linkInto(input);
    UT_CHECK(l && made.contains(l->from->id().value));
  }
  const cd::GraphLink *between = p.g.def->node(cd::NodeId{2})->linkInto("before");
  UT_CHECK(between && made.contains(between->from->id().value));

  /* the id that the new node would get is taken, by a node or by an input of the graph */
  Program one(table, kSplit, document({{1, "sweep", 3}}));
  int64_t id = 0;
  one.g.def->forEachNode([&](const cd::GraphNode &n) { id = std::max(id, n.id().value); });
  Program taken(table, kSplit, document({{1, "sweep", 3}, {id, "sweep", 4}}));
  UT_CHECK(taken.g.def->nodeCount() == 3 && migrated(taken.g) == 1 && notes(taken.g).empty());
  Program socket(table, kSplit, document([&](Doc &, const Graph &g) {
                   UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Input, "in", "float", -1, id).status()));
                   put(g, {{1, "sweep", 3}});
                 }));
  UT_CHECK(socket.g.def->nodeCount() == 2 && !socket.g.def->node(cd::NodeId{id}) && notes(socket.g).empty());
}

void test_after_split()
{
  /* shape.cap has changed since the step was written, and so has the output that the step linked */
  const std::string table = kShapes + "op sweep 5 exact in section:section optional before:shape out body:shape\n"
                                      "op shape.cap 2 exact in solid:shape in size:float=1 out shape:shape";
  StepList steps = kSplit;
  steps.push_back({"shape.cap", 1, [](OldNode &n) { n.rename_input("shape", "solid"); }});
  steps.push_back({"sweep", 4, [](OldNode &n) { n.rename_output("shape", "body"); }});
  const File file = document({{1, "sweep", 3}, {2, "sweep", 5}}, {{1, "shape", 2, "before"}});
  UT_CHECK(same(without_ids(migrate(table, steps, file)),
                "1 sweep 5\n2 sweep 5\nA shape.cap 2\n1.body > A.solid\nA.shape > 2.before\n"));

  /* two steps that add a node of the same op and name */
  const auto cap = [](OldNode &n) {
    NewNode caps = n.add("shape.cap", 1, "caps");
    caps.link("shape", n, "shape");
    caps.set_input("size", 2);
    caps.set_param_if_unset("kind", "flat");
    caps.set_param_if_unset("kind", "round");
  };
  Program two(kSweep4 + "op shape.cap 1 exact in shape:shape in size:float param kind:string out shape:shape",
              {{"sweep", 2, cap}, {"sweep", 3, cap}}, document({{1, "sweep", 2}}));
  UT_CHECK(notes(two.g).empty() && two.g.def->nodeCount() == 3 && two.g.def->linkCount() == 2);
  UT_CHECK(two.graph_text().find(" shape.cap 1 size=2 param kind=\"flat\"\n") != std::string::npos);
}

/* ---- versions ---- */

/* From each of four versions to the fifth. */
void test_several_versions()
{
  const StepList steps = {
      {"num.scale", 1, [](OldNode &n) { n.rename_input("x", "size"); }},
      {"num.scale", 2, [](OldNode &n) { n.rename_param("factor", "times"); }},
      {"num.scale", 4, [](OldNode &n) { n.set_param("times", n.param("times", 2.0).asFloat() * 10); }}};
  const char *const table = "op num.scale 5 fast in size:float param times:float=20 out y:float";
  UT_CHECK(same(migrate(table, steps,
                        document({{1, "num.scale", 1, {{"x", 3.0}}, {{"factor", 5.0}}},
                                  {2, "num.scale", 2, {{"size", 3.0}}, {{"factor", 5.0}}},
                                  {3, "num.scale", 3, {{"size", 3.0}}, {{"times", 5.0}}},
                                  {4, "num.scale", 4, {{"size", 3.0}}},
                                  {5, "num.scale", 5, {{"size", 3.0}}, {{"times", 5.0}}}})),
                "1 num.scale 5 size=3 param times=50\n2 num.scale 5 size=3 param times=50\n"
                "3 num.scale 5 size=3 param times=50\n4 num.scale 5 size=3 param times=20\n"
                "5 num.scale 5 size=3 param times=5\n"));
}

/* A node from a newer program stays as it is, with a message, and so does an op that nobody knows. */
void test_newer()
{
  const char *const table = "op sweep 2 exact in a:float out b:float";
  const File file = document({{102, "sweep", 3, {{"what", 1.0}}}, {2, "sweep", 1, {{"a", 1.0}}}});
  UT_CHECK(same(migrate(table, {}, file), "2 sweep 2 a=1\n102 sweep 3 what=1\n"));
  Program p(table, {}, file);
  UT_CHECK(same(p.says(p.g.h), "g/102: the node is from version 3 of proc.sweep, and this program only knows version 2"));
  Program q(table, {}, document({{102, "shape.cap", 1, {{"a", 1.0}}}}));
  UT_CHECK(notes(q.g).empty() && same(q.graph_text(), "102 shape.cap 1 a=1\n"));
  UT_CHECK(q.says(q.g.h).find("proc.shape.cap isn't registered") != std::string::npos);
}

/* ---- steps that are wrong ---- */

void test_wrong_steps()
{
  const char *const table = "type mode enum up down\n"
                            "op a 3 fast in x:float in mode:mode param size:int param how:mode out y:float";
  const File file = document({{1, "a", 1, {{"x", 1.0}}}, {2, "a", 3}}, {{1, "y", 2, "x"}});
  const auto said = [&](void (*step)(OldNode &)) {
    const std::string kept = "1 a 1 x=1\n2 a 3\n1.y > 2.x\n", text = migrate(table, {{"a", 1, step}}, file);
    UT_CHECK(text.starts_with(kept + "failed 1: the node couldn't be brought up to date: "));
    fprintf(stderr, "%s", text.substr(std::min(text.size(), kept.size())).c_str());
    return text;
  };
  const auto has = [&](void (*step)(OldNode &), const char *what) {
    const bool good = said(step).find(what) != std::string::npos;
    UT_CHECK(good);
  };
  has([](OldNode &n) { n.become("a", 1); }, "don't come to an end");
  has([](OldNode &n) { n.add("a", 1, "more"); }, "don't come to an end");
  has([](OldNode &n) { n.become("b", 1); }, "makes a node of version 1 of b, which this program doesn't have");
  has([](OldNode &n) { n.become("a", 4); }, "version 4 of a");
  has([](OldNode &n) { n.add("b", 1, "more"); }, "version 1 of b");
  has([](OldNode &n) { n.set_input("mode", "side"); }, "side");
  has([](OldNode &n) { n.set_param("how", "side"); }, "side");
  has([](OldNode &n) { n.set_param("size", "large"); }, "size");
}

void test_registering()
{
  const auto run = [](OldNode &) {};
  const auto other = [](OldNode &n) { n.drop("x"); };
  const auto registered = [](cd::Runtime &rt, const proc::OpTable &t, const StepList &steps) {
    return dcc::register_proc_graphs(rt, t, {}, std::span<const dcc::MigrationStep>(steps.data(), steps.size()));
  };
  const proc::OpTable t = table_of("op a 3 fast in x:float out y:float");
  const StepList wrong[] = {{{"a", 0, run}},
                         {{"a", 1, nullptr}},
                         {{"a", 3, run}},
                         {{"a", 1, run}, {"a", 1, other}}};
  for (const StepList &steps : wrong) {
    cd::Runtime rt;
    UT_CHECK(ok(cd::registerGraphBlocks(rt)));
    UT_CHECK(registered(rt, t, steps).code() == cd::StatusCode::InvalidArgument);
    UT_CHECK(!rt.ext<cd::GraphKindRegistry>().has(dcc::kProcKind)); /* nothing was registered */
    UT_CHECK(ok(registered(rt, t, {{"a", 2, run}, {"gone", 7, run}})));
    UT_CHECK(ok(registered(rt, t, {{"a", 2, run}, {"a", 1, run}}))); /* the same one again */
    UT_CHECK(!registered(rt, t, {{"a", 2, other}}).ok());
  }
}

/* ---- documents ---- */

/* Appending from an old file is one undo step, with the migration. A copy of a graph has nothing more to migrate. */
void test_append_and_copy()
{
  const std::string table = kSweep4 + "op shape.cap 1 exact in shape:shape out shape:shape";
  const File file = document({{1, "sweep", 3}, {2, "sweep", 4}}, {{1, "shape", 2, "before"}});
  Program want(table, kSplit, file);
  Doc d(table_of(table), {}, nullptr, kSplit);
  UT_CHECK(ok(cd::appendUndo(d.ctx, std::span<const uint8_t>(file), {}).status()));
  Graph g = d.named("g");
  UT_CHECK(migrated(g) == 1 && same(graph_text(*g.def), want.graph_text()));
  UT_CHECK(d.undo() && d.redo());
  g = d.named("g");
  UT_CHECK(same(graph_text(*g.def), want.graph_text()) && notes(g).empty());
  UT_CHECK(d.run(cd::kDuplicateBlockCommand, {{"block", Doc::pointer(g)}}).ok());
  int graphs = 0;
  d.lib.forEach([&](cd::BlockHandle h, const cd::Datablock &b) {
    if (b.state() == cd::BlockState::Live) {
      const cd::GraphDef *def = cd::graphDefOf(d.lib, h);
      graphs++;
      UT_CHECK(def && def->upgradeReport().nodes == (h == g.h ? migrated(g) : 0));
      UT_CHECK(def && same(graph_text(*def), want.graph_text()));
    }
  });
  UT_CHECK(graphs == 2);
}

/* A warning reaches the graph's text. The other nodes work. */
void test_messages()
{
  const char *const table = "op a 2 fast in x:float out y:float";
  Program p(table, {}, document([](Doc &, const Graph &g) {
              UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Output, "o", "float", -1, 5).status()));
              put(g, {{1, "a", 1, {{"x", 1.0}, {"lost", 2.0}}}, {2, cd::kGraphOutputType}}, {{1, "y", 2, key(5)}});
            }));
  const Text t = p.good(p.g.h);
  UT_CHECK(same(t.warnings, "g/1: the value of input lost (2) was dropped, because this version of the op has none of "
                            "that name\n"));
}

} // namespace

int main()
{
  test_new_input();
  test_rename_input();
  test_swap();
  test_other_names();
  test_types();
  test_become();
  test_fail();
  test_split();
  test_after_split();
  test_several_versions();
  test_newer();
  test_wrong_steps();
  test_registering();
  test_append_and_copy();
  test_messages();
  return ut_test_end();
}
