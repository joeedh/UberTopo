/* Repeated bodies of the block `ubertopo.Generated` as copies (dcc/proc/generated_copies.h): that a renderer draws the
 * same as without them, the setting of Generators, versions, and the keys of the copies. Which bodies are listed is
 * tested by test_shape_body_kinds.cc, and clicks by test_dcc_proc_generated_copy_picks.cc.
 *
 *   test_dcc_proc_generated_copies          all tests
 *   test_dcc_proc_generated_copies --times  how long updates take with copies and without. By hand only */

#include "proc_generated_copies.h"
#include "proc_times.h"

#include <cstring>

namespace {

using Key = std::pair<uint64_t, uint64_t>;

double list_version(World &w, const World::Shown &s)
{
  return w.data(s.block).instancesVersion();
}
/* The place of each copy, by its key. */
std::map<Key, std::array<double, 3>> places_by_key(World &w, const World::Shown &s)
{
  cd::InstanceBuffers copies;
  UT_CHECK(ok(copies.update(w.ctx, s.block)) && copies.valid());
  std::map<Key, std::array<double, 3>> out;
  for (size_t i = 0; i < copies.list().count(); i++) {
    const cd::mat4d matrix = cd::instanceMatrix(copies.list(), i);
    const double *m = static_cast<const double *>(matrix);
    const cd::Hash128 key = copies.list().keys[i];
    UT_CHECK(out.emplace(Key(key.hi, key.lo), std::array<double, 3>{m[12], m[13], m[14]}).second);
  }
  return out;
}
std::set<Key> keys_of(World &w, const World::Shown &s)
{
  std::set<Key> out;
  for (const auto &[key, place] : places_by_key(w, s)) {
    out.insert(key);
  }
  return out;
}

/* ---- The same picture ---- */

void test_drawn()
{
  {
    Pair p(posts_recipe());
    UT_CHECK(p.copies == 45 && p.wires() == 0 && p.on.triangles(p.b.block) == 3 * 156);
    UT_CHECK(p.off.triangles(p.a.block) == 48 * 156);
    p.compare_drawn();
    /* one mesh for posts of different nodes, and one for the two rows with a material each */
    cd::InstanceBuffers copies;
    UT_CHECK(ok(copies.update(p.on.ctx, p.b.block)) && copies.list().prototypes.size() == 3);
    const auto &prototypes = copies.list().prototypes;
    UT_CHECK(prototypes[1].key == prototypes[2].key && !(prototypes[0].key == prototypes[1].key));
    /* it counts as memory of the block, which has less now */
    UT_CHECK(p.on.lib.byteSize(p.b.block) < p.off.lib.byteSize(p.a.block));
    UT_CHECK(p.on.lib.byteSize(p.b.block) > uint64_t(p.on.mesh(p.b.block)->bytes()));

    /* a copy, and a prototype, that isn't there */
    const dcc::Generated &block = p.on.data(p.b.block);
    for (const int32_t bad : {-1, 45}) {
      UT_CHECK(dcc::generated_copy(block, bad).kind == CopyKind::None && block.instanceKey(bad) == cd::Hash128());
      UT_CHECK(dcc::generated_copy_face(block, block.version(), bad, 0) == PlacedMesh::kNoFace);
    }
    UT_CHECK(dcc::generated_copy_face(block, block.version(), 0, 42) == PlacedMesh::kNoFace);
    UT_CHECK(dcc::generated_copy_face(block, block.version(), 0, -1) == PlacedMesh::kNoFace);
    UT_CHECK(dcc::generated_copy_face(block, block.version() - 1, 0, 0) == PlacedMesh::kNoFace);
    UT_CHECK(dcc::generated_picked_face(block, block.shown->mesh->faces) == dcc::PickedFace());
    cd::GeometryBuffers buf;
    UT_CHECK(ok(buf.init({})));
    for (const int32_t bad : {-1, 3}) {
      cd::GeometrySink sink(buf);
      UT_CHECK(block.fillPrototype(bad, sink).code() == cd::StatusCode::OutOfRange);
    }
  }
  {
    Pair p(posts_recipe(40, false));
    UT_CHECK(p.copies == 45 && p.on.triangles(p.b.block) == 0);
    p.compare_drawn();
  }
  {
    /* wires come first, and the insulators after them */
    Pair p(power_line_recipe());
    UT_CHECK(p.copies == 27 && p.wires() == 32);
    p.compare_drawn();
    UT_CHECK(p.on.member(p.b, "wires").asInt() == 32);
    /* without wires they have an origin of their own */
    p.change([](World &w, const World::Shown &s) { return w.set_output(s, "insulators"); });
    UT_CHECK(p.copies == 27 && p.wires() == 0);
    p.compare_drawn();
    p.change([](World &w, const World::Shown &s) { return w.set_output(s, "conductors"); });
    UT_CHECK(p.copies == 0 && p.wires() == 24);
  }
  {
    Pair p(house_with_posts());
    UT_CHECK(p.copies == 37 && p.on.mesh(p.b.block)->kinds_with_rooms == 0);
    p.compare_drawn();
  }
}

/* The parts of the kept power line get their materials from their placements. */
void test_kept()
{
  std::vector<uint8_t> file;
  FILE *f = fopen(UT_PROC_DATA_DIR "/kept/documents/power-line-1.document", "rb");
  UT_CHECK(f != nullptr);
  uint8_t some[4096];
  for (size_t n = 0; f && (n = fread(some, 1, sizeof(some), f)) > 0;) {
    file.insert(file.end(), some, some + n);
  }
  if (f) {
    fclose(f);
  }
  World off(false), on(false);
  UT_CHECK(off.load(file) && on.load(file));
  dcc::Generators plain(off.lib), listing(on.lib);
  listing.set_list_bodies(true);
  update(off, plain);
  uint64_t copies = 0;
  for (const dcc::GeneratedRun &run : update(on, listing)) {
    World::Shown s;
    s.id = run.block;
    World::Shown other = s;
    s.block = on.lib.find(run.block);
    other.block = off.lib.find(run.block);
    copies += run.body_copies;
    UT_CHECK(test::same_drawn(drawn_by(on, s), drawn_by(off, other), 1e-4));
    UT_CHECK(on.list(s, "materials") == off.list(other, "materials"));
  }
  UT_CHECK(copies == 27);
}

/* Bodies that a graph states to be empty, or says nothing of, aren't listed, and the host hears of it. */
void test_rooms()
{
  for (const char *inside : {"", "empty", "solid"}) {
    World w(one_row(12, 1.0, 0.1, 40, inside));
    w.show("Row", w.root);
    dcc::Generators gens(w.lib);
    dcc::GeneratedRun run = one_run(w, gens);
    UT_CHECK(run.body_copies == 0 && run.kinds_with_rooms == 0);
    gens.set_list_bodies(true);
    run = one_run(w, gens);
    const bool solid = inside[0] == 's';
    UT_CHECK(run.body_copies == (solid ? 12 : 0) && run.kinds_with_rooms == (solid ? 0 : 1));
  }
}

/* ---- The setting ---- */

void test_setting()
{
  World w(posts_recipe());
  const World::Shown a = w.show("A", w.root), b = w.show("B", w.root);
  UT_CHECK(w.set_output(b, "few"));
  dcc::Generators gens(w.lib), other(w.lib);
  UT_CHECK(!gens.list_bodies() && update(w, gens).size() == 2);
  const MeshPtr plain = w.mesh(a.block);
  const double version = w.version(a.block);
  UT_CHECK(plain->copies.size() == 0 && !w.data(a.block).shown->copies);

  /* without an edit, for all blocks, and once */
  gens.set_list_bodies(true);
  UT_CHECK(gens.list_bodies() && w.state(a.block) == State::Ready);
  Runs runs = update(w, gens);
  UT_CHECK(runs.size() == 2 && runs[0].body_copies + runs[1].body_copies == 45 && runs[0].changed);
  UT_CHECK(w.version(a.block) != version && w.triangles(a.block) == 3 * 156 && w.triangles(b.block) == 3 * 156);
  UT_CHECK(update(w, gens).size() == 0);
  const double listed = w.version(a.block), list = list_version(w, a);

  /* a block that comes later gets the same mesh */
  const World::Shown c = w.show("C", w.root);
  UT_CHECK(one_run(w, gens).body_copies == 45 && w.mesh(c.block) == w.mesh(a.block));
  UT_CHECK(keys_of(w, a) == keys_of(w, c) && list_version(w, c) != list);

  /* another Generators that wants none makes everything again, also if a block has both meshes to choose from */
  UT_CHECK(update(w, other).size() == 3 && !w.data(a.block).shown->copies);
  UT_CHECK(same_mesh(*w.mesh(a.block), *plain) && w.mesh(c.block) == w.mesh(a.block));
  UT_CHECK(w.version(a.block) != listed && w.version(a.block) != version);
  UT_CHECK(update(w, other).size() == 0 && update(w, gens).size() == 3 && update(w, other).size() == 3);
  other.set_list_bodies(true);
  UT_CHECK(update(w, other).size() == 3 && update(w, gens).size() == 0);

  /* the setting goes and an output comes in one update */
  gens.set_list_bodies(false);
  UT_CHECK(w.set_output(a, "many") && update(w, gens).size() == 3 && w.triangles(a.block) == 12 * 156);
  gens.set_list_bodies(true);
  UT_CHECK(w.undo() && update(w, gens).size() == 3 && w.triangles(a.block) == 3 * 156);
}

/* ---- Versions and keys ---- */

/* The list of an update that leaves the copies as they are keeps its version, and its keys always. */
void test_changes()
{
  World w(posts_recipe());
  const World::Shown s = w.show("Posts", w.root);
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  update(w, gens);
  const auto first = places_by_key(w, s);
  const double list = list_version(w, s), version = w.version(s.block);
  const auto shown = w.data(s.block).shown->copies;
  UT_CHECK(first.size() == 45);

  /* one more thick post: every copy is another placement now, and the list is the same */
  const int32_t before = dcc::generated_copy(w.data(s.block), 0).placement;
  UT_CHECK(set_spacing(w, kFew, 1.5));
  update(w, gens);
  UT_CHECK(w.version(s.block) != version && list_version(w, s) == list && w.data(s.block).shown->copies == shown);
  UT_CHECK(dcc::generated_copy(w.data(s.block), 0).placement == before + 1);
  UT_CHECK(places_by_key(w, s) == first);

  /* the posts of one row move and get more: those that were there keep their keys */
  UT_CHECK(set_spacing(w, kMany, 1.9));
  update(w, gens);
  const auto moved = places_by_key(w, s);
  int same = 0, elsewhere = 0;
  for (const auto &[key, at] : first) {
    const auto found = moved.find(key);
    same += found != moved.end();
    elsewhere += found != moved.end() && found->second != at;
  }
  UT_CHECK(moved.size() == 46 && same == 45 && elsewhere == 11 && list_version(w, s) != list);

  /* 8 thick ones become copies, and don't take a key from the others; then they are in the mesh again */
  UT_CHECK(set_spacing(w, kFew, 0.65));
  UT_CHECK(one_run(w, gens).body_copies == 54 && w.triangles(s.block) == 0);
  const std::set<Key> most = keys_of(w, s);
  for (const auto &[key, at] : moved) {
    UT_CHECK(most.count(key) == 1);
  }
  UT_CHECK(w.undo() && w.undo() && w.undo());
  update(w, gens);
  UT_CHECK(places_by_key(w, s) == first);

  /* a loaded document */
  World again(false);
  UT_CHECK(again.load(w.save()));
  dcc::Generators others(again.lib);
  others.set_list_bodies(true);
  update(again, others);
  World::Shown loaded = s;
  loaded.block = again.lib.find(s.id);
  UT_CHECK(places_by_key(again, loaded) == first);
}

/* The same graph with an output more, before all others. */
void test_order_of_outputs()
{
  Recipe with_more = posts_recipe();
  RecipeDef &d = with_more.def("site");
  Steps s{d};
  s.last = 50000;
  row_of(d, s, "first", turned_post(s, 0.4, "post", "stone", 40), -3, 5.0, 2.0, 90120);
  /* the outputs of a graph are in the order of their ids */
  d.sockets.back().id = 1;
  d.results.back().name = key(1);
  World w(posts_recipe()), other(with_more);
  const World::Shown a = w.show("Posts", w.root), b = other.show("Posts", other.root);
  dcc::Generators gens(w.lib), others(other.lib);
  gens.set_list_bodies(true);
  others.set_list_bodies(true);
  update(w, gens);
  update(other, others);
  UT_CHECK(str(other.data(b.block).shown->outputs[0]) == "first" && other.triangles(b.block) == 6 * 156);
  UT_CHECK(places_by_key(w, a).size() == 45 && places_by_key(w, a) == places_by_key(other, b));
}

/* One building that 40 outputs give, each moved to another place. All 40 have one id of a placement. */
void test_many_outputs()
{
  Recipe r = building_recipe();
  for (RecipeDef::Node &n : r.def("building").nodes) {
    if (n.op == "body.finish") {
      n.inputs.push_back({"inside", lit("solid")});
    }
  }
  RecipeDef &d = r.def("site");
  Steps s{d};
  s.last = 10000;
  d.sockets.clear();
  d.results.clear();
  for (int k = 0; k < 40; k++) {
    const Arg frame = s.add("frame.make", "frame", {{"at", lit(18.0 * (k / 2), k % 2 ? 24.0 : 0.0, 0.0)}});
    const Arg moved = s.add("place.move", "items", {{"items", at(test::kGroupNode, 31)}, {"by", frame}});
    /* ids that no node of the graph has */
    d.out(20000 + k, ("building" + std::to_string(k)).c_str(), "coll");
    d.result(20000 + k, moved);
  }
  World w(r);
  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(1)));
  const World::Shown all = w.show("Street", w.root);
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  UT_CHECK(one_run(w, gens).body_copies == 40 && w.triangles(all.block) == 0);
  const auto places = places_by_key(w, all);
  UT_CHECK(places.size() == 40);
  std::set<uint32_t> first;
  std::set<std::pair<uint64_t, uint64_t>> ids;
  for (const PlacedMesh::Placement &p : w.mesh(all.block)->placements) {
    ids.insert({p.id.hi, p.id.lo});
    first.insert(p.first_face);
  }
  UT_CHECK(ids.size() == 1 && first.size() == 40);
}

/* ---- Times ---- */

struct Timed {
  const char *name;
  Recipe recipe;
  /* An edit for each round. */
  std::function<bool(World &, int)> edit;
};
void times()
{
  const std::vector<Waypoint> far = {
      {"a", 0, 0, 0}, {"b", 10000, 3000, 0}, {"c", 20000, 0, 0}, {"d", 30000, 3000, 0}, {"e", 40000, 0, 0}};
  Recipe line_recipe = power_line_recipe();
  RecipeDef &site = line_recipe.def("site");
  for (size_t i = 0; i < site.nodes.size(); i++) {
    if (site.nodes[i].id == test::kPathNode) {
      site.nodes.erase(site.nodes.begin() + i);
      break;
    }
  }
  path(site, test::kPathNode, far, false);
  std::vector<Timed> all;
  all.push_back({"line of 40 km", line_recipe, [](World &w, int i) {
                   return w.edit(w.root, "Rise", [=](cd::GraphEdit &g) {
                     return g.setLiteral(cd::NodeId{test::kHillsNode}, key(test::kRiseInput), number(1e-6 * (i + 2)));
                   });
                 }});
  all.push_back({"2,000 bodies of 1,020 triangles", one_row(2000, 0.5, 0.1, 256),
                 [](World &w, int i) { return set_spacing(w, kMany, 0.5 + 1e-5 * (i + 1)); }});
  all.push_back({"building", building_recipe(),
                 [](World &w, int i) { return w.set(test::kSeed, cd::PropValue::ofInt(i + 2)); }});
  for (Timed &t : all) {
    World w(t.recipe);
    const World::Shown s = w.show("Shown", w.root);
    dcc::Generators gens(w.lib);
    printf("%s\n", t.name);
    int edit = 0;
    for (int side = 0; side < 8; side++) {
      const bool on = side % 2;
      gens.set_list_bodies(on);
      update(w, gens);
      std::vector<double> whole, runs, meshes;
      uint64_t copies = 0;
      for (int i = 0; i < 9; i++) {
        UT_CHECK(t.edit(w, edit++));
        dcc::GeneratedRun run;
        whole.push_back(median_ms(1, [&] { run = one_run(w, gens); }));
        runs.push_back(run.run_ms);
        meshes.push_back(run.mesh_ms);
        copies = run.body_copies;
        if (run.state != State::Ready) {
          printf("%s\n", w.error(s.block).c_str());
          return;
        }
      }
      std::sort(whole.begin(), whole.end());
      std::sort(runs.begin(), runs.end());
      std::sort(meshes.begin(), meshes.end());
      const double kept = w.lib.byteSize(s.block) / 1024.0;
      const cd::Box3d box = w.data(s.block).localBounds();
      const double3 middle = along(along(double3(0, 0, 0), 0.5, box.min), 0.5, box.max);
      const cd::ViewMath view = view_from(along(middle, 30, double3(0.1, 0.2, 1)), middle);
      const double click = median_ms(1, [&] { pick(w, view, 400, 300); });
      const double again = median_ms(9, [&] { pick(w, view, 400, 300); });
      printf("  %-3s update %8.3f ms, of which run %8.3f, mesh and lists %8.3f; %d copies, %d triangles in the mesh, "
             "block %.0f KB; first click %.2f ms, then %.3f\n",
             on ? "on" : "off", whole[4], runs[4], meshes[4], int(copies), w.triangles(s.block), kept, click, again);
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    times();
    return ut_test_end();
  }
  test_drawn();
  test_kept();
  test_rooms();
  test_setting();
  test_changes();
  test_order_of_outputs();
  test_many_outputs();
  return ut_test_end();
}
