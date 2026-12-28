/* Blocks `ubertopo.Generated` that show ground: its triangles are kept as long as a block shows the same body, and each
 * mesh is the one of a fresh document to the last bit
 * (docs/plans/2026-12-27-vegetation-stand-outcome/stage-9b-updates.md). test_shape_kept_triangles.cc has the same
 * without documents.
 *
 *   test_dcc_proc_generated_ground             all tests
 *   test_dcc_proc_generated_ground --edits N   this many random edits
 *   test_dcc_proc_generated_ground --memory    what the tile of 2 km keeps */

#include "proc_text_world.h"

#include "../support/same_placed_mesh.h"
#include "../support/shape_lines.h"

#include <cstring>
#include <set>

namespace {

bool set_oaks(World &w, int corners)
{
  return w.edit(w.root, "Oaks", [=](cd::GraphEdit &g) {
    return g.setLiteral(cd::NodeId{test::stand::kOak}, key(8), cd::PropValue::ofInt(corners));
  });
}
/* The third corner of the road. The tile's side is 600 m, and at y = 2000 the road can't be made. */
bool move_road(World &w, double y)
{
  const test::Turns road = {{"a", -360, -130}, {"b", -110, -60, 140, 40}, {"c", 110, y, 140, 40}, {"d", 360, 70}};
  return w.edit(w.root, "Road", [&](cd::GraphEdit &g) {
    return g.setParam(cd::NodeId{test::tile::kLine}, "points", prop_of(test::turn_list(road, w.table), w.table));
  });
}

/* The bodies in the arrays of the blocks' meshes. */
std::set<const proc::Object *> shown_bodies(const World &w)
{
  std::set<const proc::Object *> out;
  w.lib.forEachOfType(cd::TypeId::of(dcc::kGeneratedType), [&](cd::BlockHandle h) {
    if (w.lib.get(h)->state() != cd::BlockState::Live || !w.mesh(h)) {
      return;
    }
    const PlacedMesh &m = *w.mesh(h);
    for (uint32_t i = 0; i < uint32_t(m.placements.size()); i++) {
      if (!m.copy_at(i)) {
        out.insert(m.placements[i].body.get());
      }
    }
  });
  return out;
}

/* A document that is updated, and what has to be true after each update. */
struct Checked {
  TextWorld w{small_stand()};
  dcc::Generators gens{w.lib};
  int fresh_ones = 0;

  explicit Checked(bool list_bodies)
  {
    gens.set_list_bodies(list_bodies);
  }
  ubertopo::shape::KeptTriangles &kept()
  {
    return gens.kept_triangles();
  }
  /* The ground of a block, or null. It is the only large body. */
  const proc::Object *ground(const World::Shown &s) const
  {
    const MeshPtr m = w.mesh(s.block);
    return m && m->placements.size() > 0 ? m->placements[0].body.get() : nullptr;
  }
  /* Nothing is kept for a body that no block shows. */
  bool light()
  {
    update(w, gens);
    const std::set<const proc::Object *> shown = shown_bodies(w);
    size_t kept_and_shown = 0;
    for (const proc::Object *body : shown) {
      kept_and_shown += kept().has(body);
    }
    if (kept_and_shown != kept().size()) {
      fprintf(stderr, "a body is kept that no block shows\n");
    }
    return kept_and_shown == kept().size();
  }
  /* And every block shows what it does in a document that was loaded from the file of this one. */
  bool good()
  {
    if (!light()) {
      return false;
    }
    World fresh(false);
    UT_CHECK(fresh.load(w.save()));
    dcc::Generators other(fresh.lib);
    other.set_list_bodies(gens.list_bodies());
    update(fresh, other);
    fresh_ones++;
    bool same = true;
    w.lib.forEachOfType(cd::TypeId::of(dcc::kGeneratedType), [&](cd::BlockHandle h) {
      const cd::BlockHandle twin = fresh.lib.find(w.lib.get(h)->id());
      if (w.lib.get(h)->state() != cd::BlockState::Live || !twin) {
        return;
      }
      const MeshPtr a = w.mesh(h), b = fresh.mesh(twin);
      const std::string wrong = !a != !b                          ? "whether there is a mesh" :
                                w.error(h) != fresh.error(twin) ? "the error" :
                                a                               ? test::mesh_difference(*a, *b, w.table) :
                                                                  "";
      if (!wrong.empty()) {
        fprintf(stderr, "different from a fresh document: %s\n", wrong.c_str());
      }
      same = same && wrong.empty();
    });
    return same;
  }
};

void test_steps()
{
  Checked c(true);
  TextWorld &w = c.w;
  const World::Shown s = w.show("Shown", w.root);
  UT_CHECK(c.good() && c.kept().size() == 1 && c.kept().taken() == 0 && w.state(s.block) == State::Ready);
  const proc::Object *ground = c.ground(s);
  UT_CHECK(c.kept().has(ground));

  /* other plants on the same ground */
  UT_CHECK(set_noise(w, -0.3) && c.good() && c.kept().taken() == 1 && c.ground(s) == ground);
  UT_CHECK(set_oaks(w, 12) && c.good() && c.kept().taken() == 2 && c.kept().size() == 1);

  /* another ground, and back. The old one isn't kept meanwhile. */
  UT_CHECK(move_road(w, 100) && c.good() && c.kept().taken() == 2 && c.kept().size() == 1);
  UT_CHECK(c.ground(s) != ground && !c.kept().has(ground) && c.kept().has(c.ground(s)));
  UT_CHECK(w.undo() && c.good() && c.kept().size() == 1 && c.kept().has(c.ground(s)));
  UT_CHECK(w.redo() && c.good() && c.kept().size() == 1 && c.kept().has(c.ground(s)));

  /* nothing is kept while the block shows nothing: an output that isn't there, a road that can't be made, no graph */
  const auto nothing = [&](State state) {
    const bool empty = c.good() && w.state(s.block) == state && !w.mesh(s.block) && c.kept().size() == 0;
    return empty && c.kept().bytes() == 0;
  };
  UT_CHECK(w.set_output(s, "no such output") && nothing(State::Failed));
  UT_CHECK(w.set_output(s, "") && c.good() && c.kept().size() == 1);
  UT_CHECK(move_road(w, 2000) && nothing(State::Failed));
  UT_CHECK(w.undo() && c.light() && c.kept().size() == 1);
  UT_CHECK(ok(w.set_member(s, "graph", cd::PropValue())) && nothing(State::NoGraph));
  UT_CHECK(w.undo() && c.light() && c.kept().size() == 1);

  /* only plants, which are copies */
  UT_CHECK(w.set_output(s, "plants") && c.good() && w.mesh(s.block)->copies.size() > 0 && c.kept().size() == 0);
  UT_CHECK(w.set_output(s, "") && c.light() && c.kept().size() == 1);

  /* A second block with the same graph shares the mesh. With another output it has a mesh of its own, and takes the
   * ground over. */
  int64_t taken = c.kept().taken();
  const World::Shown second = w.show("Second", w.root);
  UT_CHECK(c.light() && w.mesh(second.block) == w.mesh(s.block) && c.kept().taken() == taken);
  UT_CHECK(w.set_output(second, "tile") && c.good() && w.mesh(second.block) != w.mesh(s.block));
  UT_CHECK(c.ground(second) == c.ground(s) && c.kept().size() == 1 && c.kept().taken() == taken + 1);
  /* a change reaches both, and the ground is made once */
  UT_CHECK(move_road(w, 120) && c.good() && c.kept().size() == 1 && c.kept().taken() == taken + 2);
  /* one of them goes, then the other */
  UT_CHECK(w.remove(s.block, true) && c.good() && c.kept().size() == 1 && c.kept().has(c.ground(second)));
  UT_CHECK(w.remove(second.block, true) && c.light() && c.kept().size() == 0);
  UT_CHECK(w.undo() && c.good() && c.kept().size() <= 1);
  UT_CHECK(set_noise(w, -0.1) && c.good() && c.kept().size() <= 1);

  /* without copies every plant is in the mesh, and only the ground is large */
  c.gens.set_list_bodies(false);
  UT_CHECK(c.good() && w.mesh(second.block)->copies.size() == 0 && c.kept().size() == 1);
  printf("  %d updates compared with a fresh document\n", c.fresh_ones);
}

void test_random(int edits, uint64_t seed)
{
  Checked c(true);
  TextWorld &w = c.w;
  Random rng(seed);
  std::vector<World::Shown> blocks = {w.show("First", w.root), w.show("Second", w.root)};
  UT_CHECK(c.good());
  int done = 0;
  bool good = true;
  for (int i = 0; good && i < edits; i++) {
    /* sometimes several edits before an update */
    for (int more = 1 + rng.below(2); more > 0; more--) {
      const World::Shown &s = blocks[size_t(rng.below(2))];
      const char *const outputs[] = {"", "tile", "plants", "nothing"};
      switch (rng.below(8)) {
      case 0:
        done += set_noise(w, -0.3 + 0.1 * rng.below(3));
        break;
      case 1:
        done += set_oaks(w, 10 + rng.below(3));
        break;
      case 2:
      case 3:
        done += move_road(w, rng.below(6) == 0 ? 2000 : 80 + 20 * rng.below(3));
        break;
      case 4:
        done += w.set_output(s, outputs[rng.below(4)]);
        break;
      case 5:
        c.gens.set_list_bodies(!c.gens.list_bodies());
        break;
      case 6:
        done += w.history.canRedo() && w.redo();
        break;
      default:
        done += w.history.canUndo() && w.undo();
        break;
      }
    }
    good = c.good();
  }
  UT_CHECK(good);
  printf("  %d edits, %d updates compared with a fresh document, the ground taken over %d times\n", done, c.fresh_ones,
         int(c.kept().taken()));
}

/* What an update leaves behind. The document, the cache and the meshes are the same with and without what is kept. */
void show_memory()
{
  TextWorld w(large_stand());
  const World::Shown s = w.show("Shown", w.root);
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  one_run(w, gens);
  const size_t with = litestl::alloc::getMemorySize();
  const double estimate = double(gens.kept_triangles().bytes());
  gens.kept_triangles().keep_only({});
  printf("  %.1f MB are kept, %.1f MB by the estimate. The mesh has %.1f MB, and the cache %.1f MB\n",
         double(with - litestl::alloc::getMemorySize()) / (1 << 20), estimate / (1 << 20),
         double(w.mesh(s.block)->array_bytes()) / (1 << 20), double(gens.cache().bytes()) / (1 << 20));
}

} // namespace

int main(int argc, char **argv)
{
  int edits = 9;
  if (argc == 2 && !strcmp(argv[1], "--memory")) {
    show_memory();
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--edits")) {
    edits = atoi(argv[2]);
  }
  test_steps();
  test_random(edits, 1);
  return ut_test_end();
}
