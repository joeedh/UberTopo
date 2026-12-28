/* A gate whose leaves are on joints, in a document (docs/plans/2026-12-28-small-site.md, stage 3): the angle is edited,
 * undone, redone, saved and loaded. Only what hangs on the leaves moves, and no body is made again. */

#include "proc_generated_rig.h"
#include "proc_graph_from_text.h"
#include "proc_list_edits.h"

#include "../support/proc_barriers_proof.h"
#include "../support/proc_gate.h"

#include <map>

namespace {

using Placed = std::map<std::pair<uint64_t, uint64_t>, std::pair<const proc::Object *, ubertopo::proc::FrameMatrix>>;

/* The body and the matrix of everything that a block shows, by the id of its placement. */
Placed placed_in(World &w, const World::Shown &s)
{
  Placed out;
  const MeshPtr mesh = w.mesh(s.block);
  UT_CHECK(mesh != nullptr);
  for (int i = 0; mesh && i < int(mesh->placements.size()); i++) {
    const PlacedMesh::Placement &p = mesh->placements[i];
    out.insert_or_assign({p.id.hi, p.id.lo}, std::pair(p.body.get(), p.matrix));
  }
  UT_CHECK(mesh && out.size() == size_t(mesh->placements.size()));
  return out;
}
bool same_matrix(const ubertopo::proc::FrameMatrix &a, const ubertopo::proc::FrameMatrix &b)
{
  return std::equal(&a.m[0][0], &a.m[0][0] + 12, &b.m[0][0]);
}
/* How many of @p after moved. All have to be there with the same body. */
int count_moved(const Placed &before, const Placed &after)
{
  UT_CHECK(before.size() == after.size());
  int moved = 0;
  for (const auto &[id, now] : after) {
    const auto old = before.find(id);
    UT_CHECK(old != before.end());
    if (old != before.end()) {
      UT_CHECK(old->second.first == now.first);
      moved += !same_matrix(old->second.second, now.second);
    }
  }
  return moved;
}

struct GateWorld : World {
  cd::NodeId open;

  GateWorld() : World(false)
  {
    test::PlaceBench plain;
    plain.table = &test::product_table();
    test::DefMaker d(*plain.table, "d1");
    open = cd::NodeId{test::add_gate(d, 0).open};
    test::use_defs(plain, {&d});
    /* the outputs have the ids 901 to 908, which the document needs for a node */
    std::string text = str(proc::write_graph(plain.program, *plain.table, plain.layout).text);
    for (const char *line : {"\n  out 90", "\n  result 90"}) {
      for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) {
        text[text.find('9', at)] = '7';
      }
    }
    const proc::Hash128 hash = proc::hash_graph_text(text);
    const std::string values = str(proc::write_values(plain.program, *plain.table, plain.layout, plain.values, hash));
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const TextGraphs graphs = graphs_from_text(*this, text);
    root = graphs.root();
    set_values(*this, graphs, values, hash, cd::BlockId());
  }
  bool set_open(double degrees)
  {
    return edit(root, "Open", [&](cd::GraphEdit &g) { return g.setLiteral(open, "number", number(degrees)); });
  }
};

void test_gate()
{
  /* the leaves, their pales and their top rails */
  constexpr int kMoving = 2 * (1 + test::gate::kPalesOfLeaf + 1);
  GateWorld w;
  const World::Shown s = w.show("Gate", w.root);
  dcc::Generators gens(w.lib);
  w.history.clear();
  UT_CHECK(one_run(w, gens).state == State::Ready);
  const Placed closed = placed_in(w, s);
  UT_CHECK(closed.size() == 2 + kMoving + 4 + 4 * 10);
  const MeshPtr shut = w.mesh(s.block);

  UT_CHECK(w.set_open(45));
  const dcc::GeneratedRun run = one_run(w, gens);
  UT_CHECK(run.state == State::Ready && run.changed);
  const Placed half = placed_in(w, s);
  UT_CHECK(count_moved(closed, half) == kMoving);
  UT_CHECK(w.triangles(s.block) == int(shut->indices.size() / 3));

  UT_CHECK(w.undo());
  const dcc::GeneratedRun back = one_run(w, gens);
  UT_CHECK(back.op_runs == 0 && back.cache_hits > 0 && same_mesh(*w.mesh(s.block), *shut));
  UT_CHECK(redo_inside(w, w.root) && one_run(w, gens).op_runs == 0);
  UT_CHECK(count_moved(half, placed_in(w, s)) == 0);
  const MeshPtr open = w.mesh(s.block);

  /* a file, and another edit in the loaded document */
  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file);
  dcc::Generators others(loaded.lib);
  UT_CHECK(one_run(loaded, others).state == State::Ready);
  UT_CHECK(same_mesh(*loaded.mesh(loaded.lib.find(s.id)), *open));

  /* beyond the limit: the node says which joint, and what was shown is gone or stays as for any other error */
  UT_CHECK(w.set_open(101));
  UT_CHECK(one_run(w, gens).state == State::Failed);
  const std::string error = w.error(s.block);
  UT_CHECK(error.find("place.joint: ") != std::string::npos);
  UT_CHECK(error.find("joint \"left\" has the value 101, but 0 to 100 degrees are allowed") != std::string::npos);
  UT_CHECK(w.undo() && one_run(w, gens).state == State::Ready && same_mesh(*w.mesh(s.block), *open));
}

/* The same graph without a document: where the leaves end, and that everything meets. */
void test_places()
{
  for (const double open : {0.0, 45.0, 90.0}) {
    test::PlaceBench b;
    b.table = &test::product_table();
    test::DefMaker d(*b.table, "d1");
    test::add_gate(d, open);
    test::use_defs(b, {&d});
    b.run_ok();
    std::vector<const proc::Collection *> tables;
    for (int i = 0; i < test::gate::kOutputs; i++) {
      tables.push_back(&b.coll(i));
    }
    UT_CHECK(test::is_text(test::reports_text(tables), ""));
    const double turn = open * 3.14159265358979323846 / 180, length = test::gate::kLeaf;
    const double end[3] = {length, 0.03, 0.1};
    double left[3], right[3];
    b.placements(test::gate::kLeaves).matrix(0).point(end, left);
    b.placements(test::gate::kLeaves).matrix(1).point(end, right);
    /* both open to the same side */
    const double want_left[3] = {0.25 + length * std::cos(turn), 0.1 + length * std::sin(turn), 0.1};
    const double want_right[3] = {4.25 - length * std::cos(turn), 0.1 + length * std::sin(turn), 0.1};
    UT_CHECK(test::is_near(left, want_left, 1e-12) && test::is_near(right, want_right, 1e-12));
  }
}

} // namespace

int main()
{
  test_places();
  test_gate();
  return ut_test_end();
}
