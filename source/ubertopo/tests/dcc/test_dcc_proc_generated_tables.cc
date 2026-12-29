/* The names of the tables of what a generated block shows (dcc/proc/generated_tables.h;
 * docs/plans/2026-12-29-parts-in-each-other.md, stage 1). */

#include "proc_maker_document.h"
#include "proc_site_document.h"

#include "../support/proc_gate.h"
#include "../support/site_scene.h"

namespace {

namespace shape = ubertopo::shape;
using proc::Datum;
using proc::Value;
using test::DefMaker;

/* The tables of all placements in their order, such as "posts posts rails". */
std::string all_tables(World &w, const World::Shown &s)
{
  const auto &shown = w.data(s.block).shown;
  std::string out;
  UT_CHECK(shown && !shown->mesh == !shown->tables);
  if (shown && shown->mesh && shown->tables) {
    const size_t count = shown->mesh->placements.size();
    for (size_t i = 0; i < count; i++) {
      out += (i ? " " : "") + std::string(shown->tables->table(i));
    }
    UT_CHECK(shown->tables->table(count).empty());
  }
  return out;
}

struct TableDoc : MakerDoc {
  using MakerDoc::MakerDoc;
  std::string updated(const Shown &s)
  {
    update(*this, gens);
    UT_CHECK(state(s.block) == State::Ready);
    return all_tables(*this, s);
  }
};

std::string add_boxes(DefMaker &d, const std::vector<const char *> &keys, double y = 0)
{
  return test::add_instances(d, keyed_rows(d, keys, y), test::add_box_part(d, {1, 1, 1}, 0, {}));
}
/* A body that isn't placed: a cube. */
std::string add_cube(DefMaker &d, double size)
{
  const std::string plan = d.add("profile.rect", {{"width", test::number(size)}, {"depth", test::number(size)}});
  const std::string rows = d.add("series", {{"first", test::whole(0)}, {"count", test::whole(1)}});
  const std::string height = d.add(
      "column.math", {{"a", test::get_column(d, rows, "number")}, {"op", "add"}, {"number", test::number(size)}});
  const std::string shape = d.add("extrude", {{"profile", plan},
                                              {"storeys", test::set_column(d, rows, "height", height)},
                                              {"base", test::number(0)}});
  Value solid, quick;
  solid.i = 1;
  return d.add("body.finish", {{"shape", shape}, {"inside", solid}, {"check", quick}});
}

void test_names()
{
  TableDoc w([](DefMaker &d) {
    const std::string posts = add_boxes(d, {"a", "b"}), rails = add_boxes(d, {"c"}, 5);
    d.out("assembly", test::add_tables(d, {{"posts", posts}, {"rails", rails}}));
    d.out("coll", add_boxes(d, {"d"}, 10));
    d.out("coll", posts); /* drawn already, so the first name counts */
  });
  const World::Shown all = w.show_output(w.root), one = w.show_output(w.root, "902"), again = w.show_output(w.root, "903");
  UT_CHECK(w.updated(all) == "posts posts rails 902");
  UT_CHECK(all_tables(w, one) == "902" && all_tables(w, again) == "903 903");
  UT_CHECK(w.gens.counts().runs == 1);
  /* each name once in the memory */
  const auto &tables = *w.data(all.block).shown->tables;
  UT_CHECK(tables.bytes() == int64_t(sizeof(tables) + 4 * sizeof(int) + 4 * sizeof(proc::string) + 5 + 5 + 3 + 3));

  /* two tables of one assembly with the same rows */
  TableDoc twice([](DefMaker &d) {
    const std::string boxes = add_boxes(d, {"a"});
    d.out("assembly", test::add_tables(d, {{"first", boxes}, {"second", boxes}}));
  });
  UT_CHECK(twice.updated(twice.show_output(twice.root)) == "first");
}

/* Bodies that aren't placed have the null id and one matrix, so only the body tells them apart. */
void test_single_bodies()
{
  TableDoc w([](DefMaker &d) {
    const std::string small = add_cube(d, 1), large = add_cube(d, 3);
    d.out("body", small);
    d.out("body", large);
    d.out("body", small);
    d.out("coll", add_boxes(d, {"a"}, 9));
  });
  const World::Shown all = w.show_output(w.root), first = w.show_output(w.root, "901"),
                     large = w.show_output(w.root, "902"), third = w.show_output(w.root, "903");
  UT_CHECK(w.updated(all) == "901 902 904");
  UT_CHECK(all_tables(w, first) == "901" && all_tables(w, large) == "902" && all_tables(w, third) == "903");
  /* one mesh, and each block has the name of its own output */
  UT_CHECK(w.mesh(first.block) == w.mesh(third.block) && w.mesh(first.block) != w.mesh(large.block));

  /* only the name changes: the mesh and its version stay */
  const double version = w.version(first.block);
  UT_CHECK(w.set_output(first, "903"));
  update(w, w.gens);
  UT_CHECK(all_tables(w, first) == "903" && w.version(first.block) == version);
  UT_CHECK(w.set_output(first, "904"));
  update(w, w.gens);
  UT_CHECK(all_tables(w, first) == "904" && w.version(first.block) != version);
}

/* A mesh that another run made has other objects for equal bodies. */
void test_other_run()
{
  struct Run {
    test::PlaceBench bench;
    proc::Vector<shape::PlacedBody, 1> bodies;
    explicit Run(std::initializer_list<const char *> names)
    {
      bench.table = &test::product_table();
      DefMaker d(*bench.table, "d1");
      d.out("body", add_cube(d, 1));
      d.out("body", add_cube(d, 3));
      d.out("coll", add_boxes(d, {"a", "b"}, 5));
      test::use_defs(bench, {&d});
      bench.run_ok();
      int output = 0;
      for (const char *name : names) {
        const Datum &value = bench.r.outputs[output++];
        proc::string why;
        UT_CHECK(shape::add_bodies(*bench.table, value.type(), value, name, bodies, why) == shape::BodyList::Added);
      }
    }
    std::span<const shape::PlacedBody> all() const { return {bodies.data(), bodies.size()}; }
  };
  const Run a({"small", "large", "boxes"}), b({"other small", "other large", "other boxes"});
  UT_CHECK(a.bodies[0].body.get() != b.bodies[0].body.get());
  shape::PlacedMesh mesh;
  proc::string why;
  UT_CHECK(shape::build_placed_mesh(b.all(), shape::MeshLimits(), mesh, why));
  const auto names = [&](std::span<const shape::PlacedBody> bodies) {
    const dcc::GeneratedTables tables(bodies, mesh);
    std::string out;
    for (size_t i = 0; i < mesh.placements.size(); i++) {
      out += (i ? ", " : "") + std::string(tables.table(i));
    }
    return out;
  };
  UT_CHECK(names(b.all()) == "other small, other large, other boxes, other boxes");
  UT_CHECK(names(a.all()) == "small, large, boxes, boxes");
  /* the order of the bodies doesn't matter, and what isn't among them has no name */
  std::vector<shape::PlacedBody> turned(a.all().rbegin(), a.all().rend());
  UT_CHECK(names(turned) == "small, large, boxes, boxes");
  UT_CHECK(names(a.all().subspan(1, 2)) == "large, large, boxes, ");
  UT_CHECK(names({}) == ", , , ");
}

/* The fenced site: every part, wires too, says the table that the lists of the site have for its id. */
void test_site(bool listed)
{
  std::map<PersistentId, std::string> want;
  test::SiteBench plain;
  plain.use_plan(SitePlan());
  plain.run_ok();
  const test::SiteScene scene(plain);
  want[scene.ground.piece().id] = "tile";
  for (const test::Piece &p : scene.parts) {
    want[p.id] = p.table;
  }
  for (const test::Piece &p : scene.trees) {
    want[p.id] = "trees";
  }
  for (const test::Piece &p : scene.shrubs) {
    want[p.id] = "shrubs";
  }
  SiteDoc w;
  w.show_all();
  w.shown.push_back(w.show("all", w.root));
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(listed);
  update(w, gens);
  size_t parts = 0;
  for (const World::Shown &s : w.shown) {
    const MeshPtr mesh = w.mesh(s.block);
    const auto &tables = w.data(s.block).shown->tables;
    UT_CHECK(mesh && tables);
    for (size_t i = 0; mesh && tables && i < mesh->placements.size(); i++, parts++) {
      const auto found = want.find(mesh->placements[int(i)].id);
      UT_CHECK(found != want.end() && tables->table(i) == found->second);
    }
  }
  UT_CHECK(parts == 2 * want.size());
}

} // namespace

int main()
{
  test_names();
  test_single_bodies();
  test_other_run();
  test_site(false);
  test_site(true);
  return ut_test_end();
}
