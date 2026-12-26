/* Picking on the block `ubertopo.Generated` (dcc/proc/generated_picking.h), against rays through every triangle that is
 * drawn: coredcc's pickScene has to name the nearest face or wire, at the same distance. And pickRegion has to give the
 * faces and the wires with a triangle in a rectangle. test_dcc_proc_generated_wires.cc has more about wires. */

#include "proc_barriers_proof.h"
#include "proc_generated_picks.h"
#include "proc_yards_recipe.h"

namespace {

double3 middle_of_g1()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  const PlacedMesh &m = *w.mesh(s.block);
  return double3((m.lo[0] + m.hi[0]) / 2, (m.lo[1] + m.hi[1]) / 2, (m.lo[2] + m.hi[2]) / 2);
}

void test_building()
{
  World w;
  const World::Shown s = w.show("House", w.root);
  dcc::Generators gens(w.lib);
  /* nothing is shown yet, so there is nothing to hit: not even the bounds */
  const double3 middle = middle_of_g1();
  const cd::ViewMath view = view_from(along(middle, 1, double3(-25, -30, 12)), middle);
  UT_CHECK(pick(w, view, 400, 300).size() == 0 && faces_in(w, s, view.regionFromRect(0, 0, 800, 600)).empty());
  update(w, gens);

  /* only a pick makes the search structures */
  const std::shared_ptr<const dcc::GeneratedPicking> first = w.data(s.block).shown->picking;
  UT_CHECK(first && &first->mesh() == w.mesh(s.block).get() && !first->built() && first->bytes() == 0);
  UT_CHECK(ok(cd::evaluateScene(w.ctx)) && !first->built());
  check("G1", w, s, 600, 1);
  UT_CHECK(first->built() && first->bytes() > 0);
  UT_CHECK(faces_in(w, s, view.regionFromRect(0, 0, 800, 600)).size() == w.mesh(s.block)->parts.size());

  /* edges and corners can't be picked, and faces aren't given for them */
  cd::PickOptions points;
  points.domains = cd::domainBit(cd::ElementDomain::Point) | cd::domainBit(cd::ElementDomain::Edge);
  points.radius = 10;
  UT_CHECK(pick(w, view, 400, 300).size() == 1 && pick(w, view, 400, 300, points).size() == 0);

  /* a pick answers with what is shown: the old building until the update, and the new one after it */
  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(5)) && w.state(s.block) == State::Stale);
  check("G1, stale", w, s, 100, 2);
  update(w, gens);
  UT_CHECK(w.data(s.block).shown->picking != first && !w.data(s.block).shown->picking->built());
  check("G1 with 5 storeys", w, s, 300, 3);
  UT_CHECK(w.undo());
  update(w, gens);
  UT_CHECK(w.data(s.block).shown->picking == first);
  check("G1 again", w, s, 100, 4);

  /* stretched and mirrored as an object */
  put(w, s, double3(0, 2, 0), double3(1, 0, 0), double3(0, 0, 0.5), double3(100, -7, 3));
  check("G1, stretched and mirrored", w, s, 300, 5);

  UT_CHECK(w.set(test::kStoreyHeight, number(-1)) && one_run(w, gens).state == State::Failed);
  UT_CHECK(pick(w, view, 400, 300).size() == 0);
}

void test_placements()
{
  World w(courtyard_recipe());
  const World::Shown s = w.show("Yards", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.state(s.block) == State::Ready && w.mesh(s.block)->placements.size() == 3);
  check("Three courtyards", w, s, 900, 6);
  /* one body has one search structure, and another placement only takes a few numbers */
  const int64_t three = w.data(s.block).shown->picking->bytes();
  UT_CHECK(w.set_output(s, "mirrored"));
  update(w, gens);
  check("The mirrored one", w, s, 300, 7);
  const int64_t two = three - w.data(s.block).shown->picking->bytes();
  UT_CHECK(two > 0 && two < 700);
  put(w, s, double3(-1, 0, 0), double3(0, 1, 0), double3(0, 0, 1), double3(0, 0, 0));
  check("Mirrored twice", w, s, 300, 8);
}

void test_lines()
{
  {
    World w(power_line_recipe());
    const World::Shown s = w.show("Line", w.root);
    dcc::Generators gens(w.lib);
    update(w, gens);
    /* 45 parts and 32 wires */
    UT_CHECK(w.state(s.block) == State::Ready && w.mesh(s.block)->placements.size() == 77);
    check("Power line", w, s, 600, 9);
  }
  {
    /* a sheet, which is drawn from its front, is hit from both sides */
    World w(barriers_recipe());
    const World::Shown s = w.show("Fence", w.root);
    dcc::Generators gens(w.lib);
    UT_CHECK(w.set_output(s, "fence"));
    update(w, gens);
    UT_CHECK(w.state(s.block) == State::Ready);
    check("Fence", w, s, 300, 10);
    UT_CHECK(w.set_output(s, "posts"));
    update(w, gens);
    check("Posts", w, s, 200, 11);
  }
}

/* Blocks that show one mesh share what finds its faces. */
void test_sharing()
{
  World w;
  const World::Shown a = w.show("A", w.root), b = w.show("B", w.root);
  dcc::Generators gens(w.lib);
  update(w, gens);
  UT_CHECK(w.data(a.block).shown->picking == w.data(b.block).shown->picking && gens.counts().meshes == 1);
  put(w, b, double3(1, 0, 0), double3(0, 1, 0), double3(0, 0, 1), double3(40, 0, 0));
  const double3 middle = along(middle_of_g1(), 40, double3(1, 0, 0));
  const cd::ViewMath view = view_from(along(middle, 1, double3(5, -40, 12)), middle);
  const Hits hits = pick(w, view, 400, 300);
  UT_CHECK(hits.size() == 1 && hits[0].object == b.object);

  /* another object with the same block, which runs once and is hit at both places */
  auto dup = w.run(cd::kDuplicateObjectCommand,
                   {{"objects", cd::PropValue::ofList({w.any(b.object)})}, {"linkData", cd::PropValue::ofBool(true)}});
  UT_CHECK(ok(dup.status()) && w.count(dcc::kGeneratedType) == 2 && w.objects() == 3);
  cd::BlockHandle copy;
  for (const cd::BlockHandle h : cd::Scene::of(w.lib, w.scene)->objects(w.lib)) {
    copy = h == a.object || h == b.object ? copy : h;
  }
  put(w, World::Shown{copy, b.block, b.graph, b.id}, double3(1, 0, 0), double3(0, 1, 0), double3(0, 0, 1),
      double3(80, 0, 0));
  UT_CHECK(update(w, gens).size() == 0);
  check("B", w, b, 60, 12);
  const cd::ViewMath farther = view_from(along(middle, 1, double3(45, -40, 12)), along(middle, 40, double3(1, 0, 0)));
  const Hits second = pick(w, farther, 400, 300);
  UT_CHECK(second.size() == 1 && second[0].object == copy);
  UT_CHECK(second[0].instance == -1 && second[0].element >= 0);
  UT_CHECK(w.set(test::kStoreys, cd::PropValue::ofInt(1)) && update(w, gens).size() == 2);
  UT_CHECK(pick(w, farther, 400, 300).size() <= 1 && gens.counts().meshes == 2);
}

} // namespace

int main()
{
  test_building();
  test_placements();
  test_lines();
  test_sharing();
  return ut_test_end();
}
