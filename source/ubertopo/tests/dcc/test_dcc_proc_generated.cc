/* The block `ubertopo.Generated` and Generators (dcc/proc/generated_block.h, generators.h), in a Runtime that refuses
 * registrations outside kits: the table of events in section 4 of docs/plans/2026-12-24-generated-output.md, with the
 * numbers of runs and versions. The building is G1. Commands, files and several documents are in
 * test_dcc_proc_generated_documents.cc.
 *
 * With --times it prints how long updates take. */

#include "proc_generated_rig.h"

#include "coredcc/command/block_snapshot.h"
#include "coredcc/draw/view.h"
#include "coredcc/scene/pick_scene.h"

#include "litestl/math/matrix.h"

#include <chrono>
#include <cstring>

namespace {

constexpr double kTop = test::kGround + 2 * test::kOther + test::kParapetHeight; /* of 3 storeys */

void init(cd::GeometryBuffers &g)
{
  cd::GeometryAttribute a[2];
  a[0].name = "normal", a[0].componentCount = 3;
  a[1].name = "face", a[1].componentCount = 1;
  UT_CHECK(ok(g.init(a)));
}
/* The bounds of an object, as the scene gives them. */
cd::Box3d bounds(World &w, cd::BlockHandle object)
{
  cd::ObjectEval e;
  UT_CHECK(ok(cd::evaluateScene(w.ctx)) && cd::Scene::of(w.lib, w.scene)->evaluated(object, e));
  return e.bounds;
}

/* 800 by 600 pixels, with the whole box in it. */
cd::ViewMath view_of(const cd::Box3d &box)
{
  using litestl::math::double3;
  cd::View view;
  view.viewport[2] = 800, view.viewport[3] = 600;
  view.depthRange = cd::DepthRange::ZeroToOne;
  const double3 middle((box.min[0] + box.max[0]) / 2, (box.min[1] + box.max[1]) / 2, (box.min[2] + box.max[2]) / 2);
  const double far = 30 + 1.5 * (box.max[2] - box.min[2]);
  const double3 eye(middle[0] - 0.6 * far, middle[1] - 0.8 * far, middle[2] + 0.3 * far);
  view.view = litestl::math::lookAt(eye, middle, double3(0, 0, 1));
  view.proj = litestl::math::perspective(0.8, 800.0 / 600.0, 0.1, 1000.0, view.depthRange, false);
  cd::ViewMath math;
  UT_CHECK(ok(math.set(view)));
  return math;
}

/* Whether a click in the middle of a picture of the building finds a face of the object.
 * test_dcc_proc_generated_picking.cc has the rest. */
bool picked(World &w, const cd::Box3d &box, cd::BlockHandle object)
{
  const cd::ViewMath math = view_of(box);
  litestl::util::Vector<cd::PickHit> hits;
  UT_CHECK(ok(cd::evaluateScene(w.ctx)));
  UT_CHECK(ok(cd::pickScene(w.ctx, w.scene, math, 400, 300, cd::PickOptions(), {}, hits)));
  return hits.size() == 1 && hits[0].object == object && hits[0].element >= 0 && hits[0].instance == -1;
}

/* What coredcc gives a renderer, against the bodies. */
void check_buffers(World &w, cd::GeometryBuffers &buf, cd::BlockHandle block)
{
  UT_CHECK(ok(buf.update(w.ctx, block)) && buf.valid() && ok(buf.validate()));
  const MeshPtr mesh = w.mesh(block);
  proc::Vector<ubertopo::shape::PlacedBody, 1> bodies;
  const Text t = w.good(w.root.h);
  proc::Cache cache;
  proc::RunResult r;
  proc::string why;
  UT_CHECK(proc::run(t.all.program, w.table, t.all.layout, t.all.values, proc::State(), cache, proc::RunOptions(), r));
  UT_CHECK(ubertopo::shape::add_bodies(w.table, w.table.find_type(proc::kCollType), r.outputs[0], "items", bodies,
                                       why) == ubertopo::shape::BodyList::Added);
  const std::span<const float> positions(buf.positions().data(), buf.positions().size());
  const std::span<const uint32_t> indices(buf.indices().data(), buf.indices().size());
  const auto name = [&](uint32_t t) { return std::string(buf.materialNames()[int(buf.materials()[int(t)])].c_str()); };
  UT_CHECK(test::same_sums(test::sums_of_triangles(positions, indices, name),
                           test::sums_of_bodies({bodies.data(), bodies.size()})));
  /* each corner has the normal and the number of its triangle's face */
  UT_CHECK(buf.attributeSource(0) == cd::AttributeSource::Given);
  int wrong = 0;
  size_t part = 0;
  for (size_t i = 0; i < indices.size(); i++) {
    part += i >= mesh->index_end(part);
    const auto &p = mesh->parts[part];
    wrong += buf.attribute(1)[int(indices[i])] != float(p.face);
    for (int c = 0; c < 3; c++) {
      wrong += std::fabs(buf.attribute(0)[int(3 * indices[i]) + c] - p.normal[c]) > 1e-6f;
    }
  }
  UT_CHECK(wrong == 0);
}

void test_first()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  cd::GeometryBuffers buf;
  init(buf);
  /* a host that never calls update */
  UT_CHECK(w.state(s.block) == State::NotRun && w.text(s, "state") == "NotRun" && w.version(s.block) == 1);
  UT_CHECK(w.list(s, "outputs").empty() && w.list(s, "materials").empty() && w.text(s, "error").empty());
  UT_CHECK(ok(buf.update(w.ctx, s.block)) && buf.vertexCount() == 0 && bounds(w, s.object).empty());

  const uint64_t epoch = w.lib.epoch();
  const int steps = int(w.history.size());
  const std::vector<uint8_t> file = w.save();
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.block == w.lib.get(s.block)->id() && str(run.name) == "House" && run.state == State::Ready);
  UT_CHECK(run.changed && run.op_runs > 0 && run.wires == 0 && run.error.code == dcc::ProcError::Code::None);
  UT_CHECK(run.translate_ms > 0 && run.run_ms > 0 && run.mesh_ms > 0);
  /* it writes nothing that is undone or saved */
  UT_CHECK(w.lib.epoch() == epoch && int(w.history.size()) == steps && w.save() == file);

  UT_CHECK(w.text(s, "state") == "Ready" && w.text(s, "error").empty() && w.list(s, "outputs") == "items");
  UT_CHECK(w.list(s, "materials") == "bitumen,brick,concrete,glass,wood");
  UT_CHECK(w.member(s, "wires").asInt() == 0 && w.member(s, "version").asFloat() == w.version(s.block));
  UT_CHECK(w.version(s.block) > 1 && w.triangles(s.block) == 688);
  check_buffers(w, buf, s.block);
  /* the scene asks for the bounds again, because it was told */
  UT_CHECK(std::fabs(bounds(w, s.object).max[2] - kTop) < 1e-3);
  UT_CHECK(picked(w, bounds(w, s.object), s.object));

  UT_CHECK(update(w, gens).size() == 0);
  const dcc::GeneratorCounts &n = gens.counts();
  UT_CHECK(n.translations == 1 && n.runs == 1 && n.meshes == 1 && n.versions == 1);
}

void test_edits()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  /* a renderer that keeps what it was given */
  const MeshPtr first = w.mesh(s.block);
  const PlacedMesh kept = *first;
  double version = w.version(s.block);

  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(6)));
  UT_CHECK(w.state(s.block) == State::Stale && w.text(s, "state") == "Stale" && w.mesh(s.block) == first);
  dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.changed && run.op_runs > 0 && w.state(s.block) == State::Ready && w.version(s.block) > version);
  UT_CHECK(std::fabs(bounds(w, s.object).max[2] - kTop - 3 * test::kOther) < 1e-3);
  const MeshPtr second = w.mesh(s.block);
  UT_CHECK(second != first && !same_mesh(*second, *first) && same_mesh(*first, kept));

  /* undo and redo find everything in the cache */
  version = w.version(s.block);
  UT_CHECK(w.undo() && w.state(s.block) == State::Stale);
  run = one_run(w, gens);
  UT_CHECK(run.changed && run.op_runs == 0 && run.cache_hits > 0 && w.mesh(s.block) == first);
  UT_CHECK(w.version(s.block) > version); /* not the number that it had before */
  UT_CHECK(w.redo());
  run = one_run(w, gens);
  UT_CHECK(run.changed && run.op_runs == 0 && w.mesh(s.block) == second && gens.counts().meshes == 2);
  UT_CHECK(w.undo());
  update(w, gens);

  /* a moved node isn't even translated */
  const dcc::GeneratorCounts before = gens.counts();
  version = w.version(s.block);
  UT_CHECK(w.edit(w.root, "Move", [](cd::GraphEdit &g) { return g.setPosition(cd::NodeId{test::kGroupNode}, 5, 7); }));
  UT_CHECK(w.state(s.block) == State::Ready && update(w, gens).size() == 0);
  UT_CHECK(gens.counts().translations == before.translations);
  /* a value that is used, but changes nothing that is shown */
  UT_CHECK(w.set(test::kOpenStorey, cd::PropValue::ofInt(-7)) && w.state(s.block) == State::Stale);
  run = one_run(w, gens);
  UT_CHECK(!run.changed && run.state == State::Ready && w.state(s.block) == State::Ready);
  UT_CHECK(w.version(s.block) == version && gens.counts().versions == before.versions && w.mesh(s.block) == first);
  UT_CHECK(gens.counts().runs == before.runs + 1 && gens.counts().meshes == before.meshes);
  /* a value that is changed and changed back between two updates */
  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(9)) && w.undo());
  UT_CHECK(update(w, gens).size() == 0 && w.state(s.block) == State::Ready);
  /* another block in the document doesn't make it stale, and nothing runs */
  w.make("something");
  UT_CHECK(w.state(s.block) == State::Ready && update(w, gens).size() == 0);
  UT_CHECK(gens.counts().runs == before.runs + 1 && w.version(s.block) == version);
  UT_CHECK(gens.bridges() == 1);
}

/* A graph or a group that is deleted, and comes back. */
void test_deleted()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const MeshPtr first = w.mesh(s.block);
  const Graph group = w.named("building");

  UT_CHECK(w.remove(group.h, false) && w.state(s.block) == State::Stale);
  dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Failed && run.changed && run.error.code == dcc::ProcError::Code::MissingGroup);
  UT_CHECK(run.error.block == w.root.id && run.error.node == test::kGroupNode && !w.mesh(s.block));
  UT_CHECK(w.text(s, "state") == "Failed" && w.text(s, "error") == str(run.error.describe()));
  UT_CHECK(bounds(w, s.object).empty());
  const double failed = w.version(s.block);
  /* it isn't listed again for the same reason, but it is still Failed */
  w.make("something");
  UT_CHECK(update(w, gens).size() == 0 && w.state(s.block) == State::Failed && w.version(s.block) == failed);
  UT_CHECK(w.undo() && w.state(s.block) == State::Stale);
  run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && run.changed && run.op_runs == 0 && same_mesh(*w.mesh(s.block), *first));
  UT_CHECK(w.version(s.block) > failed);

  UT_CHECK(w.remove(w.root.h, false) && w.state(s.block) == State::Stale);
  run = one_run(w, gens);
  UT_CHECK(run.state == State::NoGraph && run.changed && w.text(s, "state") == "NoGraph" && !w.mesh(s.block));
  UT_CHECK(w.text(s, "error").empty() && w.list(s, "outputs").empty() && gens.bridges() == 1);
  UT_CHECK(update(w, gens).size() == 0);
  UT_CHECK(w.undo());
  run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && run.op_runs == 0 && same_mesh(*w.mesh(s.block), *first));
}

/* A graph that has the wrong kind, no graph, and another output. */
void test_members()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const MeshPtr first = w.mesh(s.block);
  double version = w.version(s.block);

  /* the only output that can be drawn, by its name: the same mesh */
  UT_CHECK(w.set_output(s, "items") && w.state(s.block) == State::Stale && w.text(s, "output") == "items");
  dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && !run.changed && w.version(s.block) == version && w.mesh(s.block) == first);
  UT_CHECK(w.set_output(s, "bent"));
  run = one_run(w, gens);
  UT_CHECK(run.state == State::Failed && run.changed && run.error.code == dcc::ProcError::Code::Output);
  UT_CHECK(w.text(s, "error") == "site: the output \"bent\" can't be drawn; these can be drawn: items");
  UT_CHECK(w.list(s, "outputs") == "items");
  UT_CHECK(w.set_output(s, "roof"));
  one_run(w, gens);
  UT_CHECK(w.text(s, "error") == "site: there is no output \"roof\"; these can be drawn: items");
  UT_CHECK(w.undo() && w.undo() && w.undo() && w.text(s, "output").empty());
  one_run(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && same_mesh(*w.mesh(s.block), *first));

  const Graph plain = w.make("evaluated", "");
  UT_CHECK(w.set_graph(s, plain));
  run = one_run(w, gens);
  UT_CHECK(run.state == State::Failed && run.error.code == dcc::ProcError::Code::WrongKind);
  UT_CHECK(run.error.block == plain.id);
  UT_CHECK(ok(w.set_member(s, "graph", cd::PropValue())));
  run = one_run(w, gens);
  UT_CHECK(run.state == State::NoGraph && !run.changed && gens.bridges() == 0);
  UT_CHECK(w.undo() && w.undo());
  run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && run.op_runs == 0);
  /* read-only members */
  UT_CHECK(!w.set_member(s, "state", cd::PropValue::ofString("Ready")).ok());
}

/* A run that fails inside the group. */
void test_errors()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  const Graph group = w.named("building");
  UT_CHECK(w.set(test::kStoreyHeight, number(-1)));
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Failed && !run.changed && run.error.code == dcc::ProcError::Code::Run);
  UT_CHECK(run.error.block == group.id && str(run.error.graph) == "building" && run.error.message.size() > 0);
  /* the node is one of the group, and one that can fail for a height */
  const cd::GraphNode *node = group.def->node(cd::NodeId{run.error.node});
  UT_CHECK(node != nullptr && std::strncmp(node->typeName().c_str(), "proc.", 5) == 0);
  printf("a wrong height: %s (%s)\n", w.error(s.block).c_str(), node ? node->typeName().c_str() : "no node");
  UT_CHECK(w.text(s, "error").rfind("building/" + std::to_string(run.error.node) + ": ", 0) == 0);
  /* the present name of the graph, though a rename makes nothing stale */
  UT_CHECK(ok(w.lib.rename(group.h, "tower")) && w.state(s.block) == State::Failed);
  UT_CHECK(w.text(s, "error").rfind("tower/", 0) == 0);
  /* the message has names too, which the next update makes again */
  UT_CHECK(str(one_run(w, gens).error.message).find("building") == std::string::npos && update(w, gens).size() == 0);
  UT_CHECK(w.undo() && one_run(w, gens).state == State::Ready && w.text(s, "error").empty());
  const double version = w.version(s.block);
  UT_CHECK(ok(w.lib.rename(group.h, "house")) && w.state(s.block) == State::Ready);
  update(w, gens);
  UT_CHECK(w.version(s.block) == version && w.state(s.block) == State::Ready);
}

/* A script with an error in its text, and one whose results can't be drawn. */
void test_script()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const Graph script = w.make("numbers");
  constexpr int64_t kNode = 10;
  UT_CHECK(ok(script.def->addInterface(cd::SocketSide::Output, "width", "float", -1, 2).status()));
  UT_CHECK(ok(script.def->insertNode(node_state(kNode, dcc::kProcScript))));
  const auto write = [&](const char *text) {
    return w.edit(script, "Script", [&](cd::GraphEdit &g) {
      return g.setParam(cd::NodeId{kNode}, dcc::kProcScriptText, cd::PropValue::ofString(text));
    });
  };
  const Graph root = w.make("sum");
  UT_CHECK(ok(root.def->addInterface(cd::SocketSide::Output, "width", "float", -1, 1).status()));
  UT_CHECK(ok(root.def->insertNode(node_state(20, cd::kGraphGroupType))));
  UT_CHECK(ok(root.def->insertNode(node_state(21, cd::kGraphOutputType))));
  UT_CHECK(ok(root.def->setGroup(cd::NodeId{20}, script.id)));
  UT_CHECK(ok(root.def->link({cd::NodeId{20}, key(2)}, {cd::NodeId{21}, key(1)}).status()));
  UT_CHECK(write("width = 2 +;") && w.set_graph(s, root));
  dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Failed && run.changed && run.error.ir == proc::ErrorCode::Script);
  UT_CHECK(run.error.block == script.id && run.error.node == kNode && !w.mesh(s.block));
  printf("a script with an error: %s\n", w.text(s, "error").c_str());
  UT_CHECK(write("width = 2;") && w.state(s.block) == State::Stale);
  run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && w.triangles(s.block) == 0 && w.list(s, "outputs").empty());
  UT_CHECK(w.undo() && one_run(w, gens).state == State::Failed);
}

/* 2000 storeys at each of 5001 stations have more faces than a picture can number. Nothing is made of them. */
void test_too_large()
{
  Recipe r("site");
  RecipeDef &d = r.def("site");
  Steps s{d};
  const auto rows = [&](int count) { return s.add("series", "items", {{"first", lit(1)}, {"count", lit(count)}}); };
  const Arg numbers = rows(2000);
  const Arg heights = s.add("column.math", "values", {{"a", s.get(numbers, "number")}, {"number", lit(0.0)}},
                            {Steps::text("op", "mul")});
  const Arg three = s.add("column.math", "values", {{"a", heights}, {"number", lit(3.0)}}, {Steps::text("op", "add")});
  const Arg tower =
      s.add("extrude", "shape",
            {{"profile", s.add("profile.rect", "profile", {})}, {"storeys", s.set(numbers, "height", three)}});
  const Arg body = s.add("body.finish", "body", {{"shape", tower}}, {Steps::text("check", "quick")});
  const Arg part = s.add("proto.make.body", "prototype", {{"content", body}});
  const EntryList points = entry_list(d, 0, "waypoint", "points",
                                      {{{"key", lit("a")}, {"x", lit(0.0)}, {"y", lit(0.0)}, {"z", lit(0.0)}},
                                       {{"key", lit("b")}, {"x", lit(5000.0)}, {"y", lit(0.0)}, {"z", lit(0.0)}}});
  const Arg curve = s.add("curve.polyline", "curve", {}, {points.rest});
  d.node(201, "curve.stations", {{"curve", curve}, {"spacing", lit(1.0)}});
  d.out(1, "towers", "coll");
  d.result(1, s.add("place.at", "items", {{"frames", at(201, "items")}, {"prototype", part}}));

  World w(r);
  const World::Shown shown = w.show("Towers", w.root);
  dcc::Generators gens(w.lib);
  dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Failed && run.error.code == dcc::ProcError::Code::Output && !w.mesh(shown.block));
  UT_CHECK(run.error.block == w.root.id);
  printf("too large: %s\n", w.text(shown, "error").c_str());
  UT_CHECK(w.text(shown, "error").find("the mesh is too large") != std::string::npos);
  /* fewer of them can be drawn */
  UT_CHECK(w.edit(w.root, "Spacing",
                  [](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{201}, "spacing", number(1000)); }));
  run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && run.changed && w.mesh(shown.block)->placements.size() == 6);
}

/* Copies of a block share the mesh, and keep it only while they exist. */
void test_sharing()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  auto dup = w.run(cd::kDuplicateBlockCommand, {{"block", w.any(s.block)}});
  const cd::BlockHandle copy = w.handle(dup->get("block"));
  UT_CHECK(w.state(copy) == State::NotRun && w.version(copy) == 1 && w.data(copy).graph() == w.root.id);
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.changed && run.op_runs == 0 && gens.counts().meshes == 1 && gens.bridges() == 1);
  UT_CHECK(w.mesh(copy) == w.mesh(s.block) && w.version(copy) > w.version(s.block));
  /* both follow the one graph */
  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(2)) && update(w, gens).size() == 2);
  UT_CHECK(w.mesh(copy) == w.mesh(s.block) && gens.counts().meshes == 2);

  /* a deleted block shows its mesh again after an undo, and lets go when the history does */
  const std::weak_ptr<const PlacedMesh> mesh = w.mesh(s.block);
  const double version = w.version(s.block);
  UT_CHECK(w.remove(copy, false) && w.remove(s.object, false) && w.remove(s.block, false));
  UT_CHECK(update(w, gens).size() == 0 && gens.bridges() == 0 && !mesh.expired());
  UT_CHECK(w.undo() && w.state(s.block) == State::Ready && w.version(s.block) == version);
  UT_CHECK(update(w, gens).size() == 0 && w.redo());
  w.history.clear();
  UT_CHECK(w.run(cd::kPurgeBlockCommand, {}).ok());
  UT_CHECK(mesh.expired() && w.count(dcc::kGeneratedType) == 0);
}

/* Undo of a script's command writes a block's saved form into it (BlockSnapshot). */
void test_snapshot()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const MeshPtr first = w.mesh(s.block);
  cd::BlockSnapshot snapshot;
  UT_CHECK(ok(snapshot.willChange(w.ctx, s.block)));
  UT_CHECK(ok(w.set_member(s, "output", cd::PropValue::ofString("bent"), false)));
  UT_CHECK(ok(snapshot.end(w.ctx)));
  one_run(w, gens);
  UT_CHECK(w.state(s.block) == State::Failed);
  snapshot.undo(w.ctx);
  UT_CHECK(!w.rt.hasStickyError() && w.text(s, "output").empty() && w.data(s.block).graph() == w.root.id);
  UT_CHECK(w.state(s.block) == State::Stale);
  one_run(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && same_mesh(*w.mesh(s.block), *first));
  UT_CHECK(ok(snapshot.redo(w.ctx)) && w.text(s, "output") == "bent" && w.state(s.block) == State::Stale);
}

/* ---- by hand ---- */

double megabytes(int64_t bytes)
{
  return double(bytes) / (1 << 20);
}
template <typename Fn> double ms_of(int times, Fn &&fn)
{
  const auto t = std::chrono::steady_clock::now();
  for (int i = 0; i < times; i++) {
    fn();
  }
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() / times;
}
void print_times()
{
  for (int count : {1, 100}) {
    World w;
    for (int i = 0; i < count; i++) {
      w.show(("House " + std::to_string(i)).c_str(), w.root);
    }
    dcc::Generators gens(w.lib);
    cd::GeometryBuffers buf;
    init(buf);
    const cd::BlockHandle b = w.handle(nullptr) ? cd::BlockHandle() : w.lib.find(update(w, gens)[0].block);
    const double unchanged = ms_of(1000, [&] { update(w, gens); });
    w.make("something");
    const double epoch = ms_of(1, [&] { update(w, gens); });
    w.set(test::kDoorAt, number(0.3));
    const double edit = ms_of(1, [&] { update(w, gens); });
    const double fill = ms_of(1, [&] { UT_CHECK(ok(buf.update(w.ctx, b))); });
    printf("%3d blocks: unchanged %.5f ms, after a change elsewhere %.3f ms, door moved %.2f ms, one fill %.3f ms\n",
           count, unchanged, epoch, edit, fill);
  }
}

/* What one building costs, by the number of its storeys. */
void print_building(int storeys)
{
  World w;
  const World::Shown s = w.show("House", w.root);
  w.set(test::kStoreys, cd::PropValue::ofInt(storeys));
  dcc::Generators gens(w.lib);
  cd::GeometryBuffers buf;
  init(buf);
  const auto step = [&](const char *what) {
    const dcc::GeneratedRun run = one_run(w, gens);
    const double fill = ms_of(1, [&] { UT_CHECK(ok(buf.update(w.ctx, s.block))); });
    printf("  %-22s translate %.2f, run %.2f (%d ops, %d from the cache), mesh %.2f, fill %.2f: %.2f ms\n", what,
           run.translate_ms, run.run_ms, int(run.op_runs), int(run.cache_hits), run.mesh_ms, fill,
           run.translate_ms + run.run_ms + run.mesh_ms + fill);
  };
  printf("%d storeys\n", storeys);
  step("first picture");
  w.set(test::kDoorAt, number(0.3));
  step("door moved");
  w.set(test::kStoreyHeight, number(3.1));
  step("other storey height");
  w.set(test::kWallMaterial, cd::PropValue::ofString("stone"));
  step("other material");
  const dcc::GeneratedPicking &picking = *w.data(s.block).shown->picking;
  const PlacedMesh &m = picking.mesh();
  const cd::Box3d box = w.data(s.block).localBounds();
  const cd::ViewMath view = view_of(box);
  Random rng(1);
  int hits = 0;
  litestl::util::Vector<cd::PickHit> found;
  UT_CHECK(ok(cd::evaluateScene(w.ctx)));
  const auto pick_at = [&](double x, double y) {
    UT_CHECK(ok(cd::pickScene(w.ctx, w.scene, view, x, y, cd::PickOptions(), {}, found)));
    hits += int(found.size());
  };
  const auto pick = [&] { pick_at(250 + rng.below(300), 150 + rng.below(300)); };
  const double first = ms_of(1, [&] { pick_at(400, 300); }), more = ms_of(10000, pick);
  printf("  %d triangles, %.2f MB; first pick %.2f ms, search structures %.2f MB, another pick %.4f ms (%d of 10001 "
         "hit)\n",
         int(m.indices.size() / 3), megabytes(m.bytes()), first, megabytes(picking.bytes()), more, hits);
  const double region = ms_of(100, [&] {
    litestl::util::Vector<cd::RegionHit> in;
    UT_CHECK(
        ok(cd::pickRegion(w.ctx, w.scene, view.regionFromRect(300, 200, 500, 400), cd::ElementDomain::Face, {}, in)));
  });
  const double unchanged = ms_of(10000, [&] { update(w, gens); });
  printf("  a rectangle %.3f ms, update with nothing changed %.5f ms\n", region, unchanged);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 1 && std::strcmp(argv[1], "--times") == 0) {
    print_building(3);
    print_building(30);
    print_times();
    return ut_test_end();
  }
  test_first();
  test_edits();
  test_deleted();
  test_members();
  test_errors();
  test_script();
  test_too_large();
  test_sharing();
  test_snapshot();
  return ut_test_end();
}
