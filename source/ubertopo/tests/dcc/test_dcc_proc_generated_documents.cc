/* `ubertopo.Generated` in documents: its commands, saving, loading and appending, a host without the kit, two documents
 * in one process, and when Generators::update() is refused. What an update does is in test_dcc_proc_generated.cc. */

#include "proc_generated_rig.h"

namespace {

int graphs(const World &w)
{
  return w.count(cd::kGraphDefType);
}

void test_new()
{
  World w;
  dcc::Generators gens(w.lib);
  const int steps = int(w.history.size()), made = graphs(w);
  auto out = w.run(dcc::kNewGeneratedCommand, {{"name", cd::PropValue::ofString("Barn")},
                                               {"location", cd::PropValue::ofVec3(1, 2, 3)}});
  const World::Shown s = w.outputs(out);
  UT_CHECK(int(w.history.size()) == steps + 1 && graphs(w) == made + 1 && w.objects() == 1);
  UT_CHECK(str(w.lib.get(s.object)->name()) == "Barn" && str(w.lib.get(s.block)->name()) == "Barn");
  UT_CHECK(cd::Scene::of(w.lib, w.scene)->active(w.lib) == s.object);
  const Graph g = w.graph(s.graph);
  UT_CHECK(g.def && std::string_view(g.def->kind().c_str()) == dcc::kProcKind && w.data(s.block).graph() == g.id);
  UT_CHECK(cd::readObject(w.lib, s.object)->info.data == w.lib.get(s.block)->id());
  /* an empty graph has no outputs, and that is no error */
  UT_CHECK(one_run(w, gens).state == State::Ready && w.triangles(s.block) == 0 && w.text(s, "error").empty());

  /* one undo step, and the same blocks again */
  const cd::BlockId block = w.lib.get(s.block)->id();
  UT_CHECK(w.undo() && w.objects() == 0 && w.count(dcc::kGeneratedType) == 0 && graphs(w) == made);
  UT_CHECK(w.redo() && w.objects() == 1 && w.count(dcc::kGeneratedType) == 1 && graphs(w) == made + 1);
  UT_CHECK(w.lib.find(block) == s.block && w.data(s.block).graph() == g.id);
}

void test_copy()
{
  World w;
  const World::Shown a = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const int steps = int(w.history.size()), made = graphs(w);
  const World::Shown b = w.outputs(w.run(dcc::kCopyGeneratedCommand, {{"object", w.any(a.object)}}));
  UT_CHECK(int(w.history.size()) == steps + 1 && w.objects() == 2 && b.graph);
  /* the root is another one, and the group is shared */
  UT_CHECK(graphs(w) == made + 1 && b.graph != a.graph && b.block != a.block && b.object != a.object);
  const Graph copy = w.graph(b.graph), group = w.named("building");
  UT_CHECK(copy.def->node(cd::NodeId{test::kGroupNode})->group().target == group.id);
  UT_CHECK(w.data(b.block).graph() == copy.id && w.data(a.block).graph() == w.root.id);
  UT_CHECK(cd::readObject(w.lib, b.object)->info.data == w.lib.get(b.block)->id());
  UT_CHECK(cd::Scene::of(w.lib, w.scene)->active(w.lib) == b.object);
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.op_runs == 0 && w.mesh(b.block) == w.mesh(a.block) && gens.bridges() == 2);
  /* each is changed alone */
  UT_CHECK(w.set(copy, test::kStoreys, cd::PropValue::ofInt(5)) && w.state(a.block) == State::Ready);
  UT_CHECK(one_run(w, gens).block == w.lib.get(b.block)->id() && w.mesh(b.block) != w.mesh(a.block));
  /* and both when the group is */
  UT_CHECK(w.edit(group, "Glass", [](cd::GraphEdit &g) {
    return g.setInterfaceDefault(test::kSeed, cd::PropValue::ofInt(3));
  }));
  UT_CHECK(w.state(a.block) == State::Stale && w.state(b.block) == State::Stale);
  UT_CHECK(w.undo() && w.undo() && w.undo());
  UT_CHECK(w.objects() == 1 && graphs(w) == made && w.count(dcc::kGeneratedType) == 1);
  UT_CHECK(update(w, gens).size() == 0 && gens.bridges() == 1);
  UT_CHECK(w.redo() && w.objects() == 2 && graphs(w) == made + 1 && w.data(b.block).graph() == copy.id);

  /* coredcc's own command copies the object and the block, and the graph is shared */
  UT_CHECK(w.undo());
  UT_CHECK(w.run(cd::kDuplicateObjectCommand, {{"linkData", cd::PropValue::ofBool(false)}}).ok());
  UT_CHECK(w.count(dcc::kGeneratedType) == 2 && graphs(w) == made);

  /* without a graph */
  UT_CHECK(ok(w.set_member(a, "graph", cd::PropValue())));
  const World::Shown c = w.outputs(w.run(dcc::kCopyGeneratedCommand, {{"object", w.any(a.object)}}));
  UT_CHECK(!c.graph && w.data(c.block).graph().isNull());

  /* an object with other data, and with none */
  const cd::CommandDef *def = w.rt.ext<cd::CommandRegistry>().find(dcc::kCopyGeneratedCommand);
  const cd::BlockHandle empty = *cd::newObject(w.lib, "Empty", cd::kTrsTransform);
  cd::PropertyBag in = def->newInputs();
  UT_CHECK(ok(in.set("object", w.any(empty))));
  UT_CHECK(w.executor.run(w.ctx, *def, std::move(in)).status().code() == cd::StatusCode::FailedPrecondition);
}

void test_files()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  UT_CHECK(w.set_output(s, "items"));
  const std::vector<uint8_t> file = w.save();
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.save() == file); /* the mesh isn't in it */

  World l(false);
  UT_CHECK(l.load(file));
  UT_CHECK(l.text(s, "state") == "NotRun" && l.text(s, "output") == "items");
  dcc::Generators lg(l.lib);
  const dcc::GeneratedRun run = one_run(l, lg);
  const cd::BlockHandle block = l.lib.find(w.lib.get(s.block)->id());
  UT_CHECK(run.state == State::Ready && run.changed && same_mesh(*l.mesh(block), *w.mesh(s.block)));
  UT_CHECK(l.version(block) != w.version(s.block));

  /* appended to the document that it is from: the blocks get other ids */
  auto added = cd::appendLibrary(w.ctx, std::span<const uint8_t>(file));
  UT_CHECK(ok(added.status()) && w.count(dcc::kGeneratedType) == 2);
  const dcc::GeneratedRun more = one_run(w, gens);
  UT_CHECK(more.state == State::Ready && more.op_runs == 0 && more.block != w.lib.get(s.block)->id());
  UT_CHECK(w.mesh(w.lib.find(more.block)) == w.mesh(s.block) && gens.bridges() == 2);
}

/* A file whose group is missing. */
void test_missing_group()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  UT_CHECK(w.remove(w.named("building").h, false));
  World l(false);
  UT_CHECK(l.load(w.save()));
  dcc::Generators gens(l.lib);
  const dcc::GeneratedRun run = one_run(l, gens);
  UT_CHECK(run.state == State::Failed && run.error.code == dcc::ProcError::Code::MissingGroup);
  UT_CHECK(run.block == s.id && run.error.block == w.root.id && run.error.node == test::kGroupNode);
  UT_CHECK(update(l, gens).size() == 0 && l.text(s, "state") == "Failed");
}

/* A host that has only the kit `ubertopo` keeps what it can't read. */
void test_without_kit()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  const std::vector<uint8_t> file = w.save();
  std::vector<uint8_t> again;
  {
    cd::Runtime rt;
    UT_CHECK(ok(rt.kits().add(dcc::ubertopo_kit()).status()) && ok(cd::registerSceneCommands(rt)));
    cd::Library lib(&rt);
    cd::Context ctx(&rt, &lib, cd::PointerRef());
    cd::LoadReport report;
    auto loaded = cd::loadLibrary(ctx, std::span<const uint8_t>(file));
    UT_CHECK(ok(loaded.status()));
    const cd::Datablock *b = lib.get(lib.find(w.lib.get(s.block)->id()));
    UT_CHECK(b && b->state() == cd::BlockState::Placeholder);
    UT_CHECK(dcc::generated_of(lib, lib.find(b->id())) == nullptr);
    /* and update says that the kit isn't there */
    dcc::Generators gens(lib);
    UT_CHECK(gens.update(ctx).status().code() == cd::StatusCode::FailedPrecondition);
    auto saved = cd::saveLibrary(lib);
    UT_CHECK(ok(saved.status()));
    again.assign(saved->begin(), saved->end());
  }
  World l(false);
  UT_CHECK(l.load(again) && l.save() == file);
  dcc::Generators gens(l.lib);
  UT_CHECK(one_run(l, gens).state == State::Ready);
}

void test_two_documents()
{
  World a, b;
  const World::Shown sa = a.show("House", a.root), sb = b.show("House", b.root);
  dcc::Generators ga(a.lib), gb(b.lib);
  UT_CHECK(ga.update(b.ctx).status().code() == cd::StatusCode::FailedPrecondition);
  UT_CHECK(b.state(sb.block) == State::NotRun);
  one_run(a, ga);
  one_run(b, gb);
  UT_CHECK(a.version(sa.block) != b.version(sb.block) && a.mesh(sa.block) != b.mesh(sb.block));
  UT_CHECK(a.set(test::kStoreys, cd::PropValue::ofInt(2)));
  UT_CHECK(a.state(sa.block) == State::Stale && b.state(sb.block) == State::Ready);
  UT_CHECK(update(b, gb).size() == 0 && one_run(a, ga).changed);

  /* another Generators for the same document has nothing to do, and never gives an old number */
  const double version = a.version(sa.block);
  dcc::Generators other(a.lib);
  UT_CHECK(update(a, other).size() == 0 && a.version(sa.block) == version);
  UT_CHECK(a.undo() && one_run(a, other).changed && a.version(sa.block) > version);
  UT_CHECK(update(a, ga).size() == 0);
}

void test_refused()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  {
    const cd::EvaluationScope evaluating(w.rt);
    UT_CHECK(gens.update(w.ctx).status().code() == cd::StatusCode::Busy);
  }
  UT_CHECK(w.state(s.block) == State::NotRun && one_run(w, gens).changed);
}

} // namespace

int main()
{
  test_new();
  test_copy();
  test_files();
  test_missing_group();
  test_without_kit();
  test_two_documents();
  test_refused();
  return ut_test_end();
}
