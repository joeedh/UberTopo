/* `ubertopo.Generated` in documents: its commands, saving, loading and appending, a host without the kit, two documents
 * in one process, and when Generators::update() is refused. What an update does is in test_dcc_proc_generated.cc. */

#include "proc_generated_rig.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/lib/registry.h"

#include "litestl/util/alloc.h"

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
  auto out = w.run(dcc::kNewGeneratedCommand,
                   {{"name", cd::PropValue::ofString("Barn")}, {"location", cd::PropValue::ofVec3(1, 2, 3)}});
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
  /* and both when the group is: a default that nobody uses, and then a part of the shape */
  UT_CHECK(w.edit(group, "Glass",
                  [](cd::GraphEdit &g) { return g.setInterfaceDefault(test::kSeed, cd::PropValue::ofInt(3)); }));
  UT_CHECK(w.state(a.block) == State::Stale && w.state(b.block) == State::Stale);
  UT_CHECK(update(w, gens).size() == 0 && w.state(a.block) == State::Ready && w.state(b.block) == State::Ready);
  cd::NodeId openings;
  group.def->forEachNode([&](const cd::GraphNode &n) {
    openings = std::string_view(n.typeName().c_str()) == "proc.face.openings" ? n.id() : openings;
  });
  const cd::LinkId depth = link_into(group, openings.value, "depth");
  const MeshPtr old_a = w.mesh(a.block), old_b = w.mesh(b.block);
  UT_CHECK(w.edit(group, "Depth", [&](cd::GraphEdit &g) {
    CDCC_TRY(g.unlink(depth));
    return g.setLiteral(openings, "depth", number(0.3));
  }));
  const Runs both = update(w, gens);
  UT_CHECK(both.size() == 2 && both[0].changed && both[1].changed);
  UT_CHECK(!same_mesh(*w.mesh(a.block), *old_a) && !same_mesh(*w.mesh(b.block), *old_b));
  UT_CHECK(w.triangles(a.block) == int(old_a->indices.size() / 3) && w.triangles(b.block) > w.triangles(a.block));
  UT_CHECK(w.undo() && update(w, gens).size() == 2 && w.mesh(a.block) == old_a && w.mesh(b.block) == old_b);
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

/* What a later version writes more is kept: by loading, saving, undo and a copy. */
void test_later_member()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  cd::BlockEntry entry;
  entry.name = "seasons";
  entry.value = cd::PropValue::ofInt(4);
  const_cast<dcc::Generated &>(w.data(s.block)).unread.append(entry);
  const std::vector<uint8_t> file = w.save();

  World l(false);
  UT_CHECK(l.load(file) && l.save() == file);
  const auto kept = [&](cd::BlockHandle h) {
    const auto &unread = l.data(h).unread;
    return unread.size() == 1 && str(unread[0].name) == "seasons" && unread[0].value.asInt() == 4;
  };
  World::Shown at = s;
  at.block = l.lib.find(s.id);
  UT_CHECK(kept(at.block));
  dcc::Generators gens(l.lib);
  UT_CHECK(one_run(l, gens).state == State::Ready && l.set_output(at, "bent") && kept(at.block));
  UT_CHECK(l.undo() && kept(at.block) && l.save() == file);
  auto dup = l.run(cd::kDuplicateBlockCommand, {{"block", l.any(at.block)}});
  UT_CHECK(kept(l.handle(dup->get("block"))));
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

/* A block that calls the host back while the document is saved and loaded. */
struct Probe {
  static inline std::function<void()> call;
  static constexpr const char *kType = "ubertopo.test.Probe";

  void *data(const cd::Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const cd::Datablock &, cd::RefVisitor &) const {}
  void destroy(const cd::Datablock &b)
  {
    litestl::alloc::Delete(static_cast<int *>(b.clientData()));
  }
  cd::Status serialize(const cd::Datablock &, cd::BlockWriter &out) const
  {
    call();
    out.bag(cd::PropertyBag(), cd::BagRefs(), {});
    return cd::Status();
  }
  cd::Status deserialize(const cd::Datablock &, cd::BlockReader &in)
  {
    call();
    in.setData(litestl::alloc::New<int>("Probe"));
    cd::PropertyBag bag;
    cd::BagRefs refs;
    proc::Vector<cd::BlockEntry> unread;
    in.bag(bag, refs, unread);
    return cd::Status();
  }
  cd::BlockId rekey(const cd::Datablock &imported, const cd::RekeyContext &) const
  {
    return imported.id();
  }
  static cd::lbt::Struct<Probe> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<Probe>("ubertopo::test::Probe", sizeof(Probe));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, rekey, MARGS("imported", "context"));
    return st;
  }
  static cd::Status add(cd::Runtime &rt)
  {
    CDCC_TRY((cd::registerImpl<cd::BlockProvider, Probe>(rt, "ubertopo.test.Probe#provider")));
    auto provider = cd::own<cd::BlockProvider>(rt, "ubertopo.test.Probe#provider", litestl::alloc::New<Probe>("Probe"));
    CDCC_TRY(provider.status());
    cd::BlockTypeInfo info;
    info.name = kType;
    info.client = cd::ClientId::of(dcc::kClientName); /* registered already */
    info.storage = cd::BlockStorage::Payload;
    return rt.ext<cd::BlockTypeRegistry>().add(info, std::move(provider).value()).status();
  }
};

cd::KitDef probe_kit()
{
  cd::KitDef def("ubertopo.test");
  def.version(1).dependency("ubertopo", 1).registerFn(Probe::add);
  return def;
}

void test_busy()
{
  World w, l(false);
  for (World *one : {&w, &l}) {
    UT_CHECK(ok(one->rt.kits().add(probe_kit()).status()));
  }
  const World::Shown s = w.show("House", w.root);
  int *data = litestl::alloc::New<int>("Probe");
  const cd::Result<cd::BlockHandle> probe = w.lib.create(cd::TypeId::of(Probe::kType), "Probe", data);
  UT_CHECK(ok(probe.status()));
  w.lib.setFlag(*probe, cd::BlockFlags::Root, true);
  dcc::Generators gens(w.lib), other(l.lib);
  int calls = 0;
  Probe::call = [&] {
    calls++;
    UT_CHECK(gens.update(w.ctx).status().code() == cd::StatusCode::Busy);
  };
  const std::vector<uint8_t> file = w.save();
  const int saving = calls;
  UT_CHECK(saving > 0 && w.state(s.block) == State::NotRun);
  Probe::call = [&] {
    calls++;
    UT_CHECK(other.update(l.ctx).status().code() == cd::StatusCode::Busy);
  };
  UT_CHECK(l.load(file) && calls > saving);
  UT_CHECK(one_run(w, gens).changed && one_run(l, other).changed);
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
  test_later_member();
  test_missing_group();
  test_without_kit();
  test_two_documents();
  test_refused();
  test_busy();
  return ut_test_end();
}
