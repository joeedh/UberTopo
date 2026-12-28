/* The fenced site as a document (docs/plans/2026-12-28-small-site.md, stage 5).
 *
 * - F14: the document gives the texts and the hashes of data/proc, also after edits, undo, saving and loading. The links
 *   from a table to a row and from a prototype to a column are never converted.
 * - All six outputs are shown, each by a block. A click on a leaf of the gate, a copied lamp and a camera leads to the
 *   part, and from a copy to the row that it stands on.
 *
 *   test_dcc_proc_site --times  measures updates of the six blocks, and prints the slowest ops */

#include "proc_counted_conversions.h"
#include "proc_generated_picks.h"
#include "proc_graph_from_text.h"
#include "proc_list_edits.h"
#include "proc_terrain_proof.h"
#include "proc_update_times.h"

#include "../support/site_scene.h"

namespace {

using namespace test::small_site;
using test::Piece;
using test::SiteBench;
using test::SitePlan;
using test::SiteScene;

const char *const kOutputs[] = {"tile", "site", "lamps", "trees", "shrubs", "masts"};

struct SiteDoc : World {
  std::string graph_text = test::read_file("small_site.graph.txt");
  std::string values_text = test::read_file("small_site.values.txt");
  Graph compound;
  KeptBridge bridge;
  std::vector<Shown> shown;

  SiteDoc() : World(false, load_counting), bridge(*this)
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const TextGraphs graphs = graphs_from_text(*this, graph_text);
    root = graphs.root();
    compound = graphs.at(kCompound);
    set_values(*this, graphs, values_text, proc::hash_graph_text(graph_text), cd::BlockId(),
               add_heights_block(*this, SitePlan().heights()));
    history.clear();
  }
  /* A block for each output, all in one scene. */
  void show_all()
  {
    for (const char *name : kOutputs) {
      shown.push_back(show(name, root));
      UT_CHECK(set_output(shown.back(), name));
    }
  }
  bool set_gate(double degrees)
  {
    return edit(root, "Gate", [=](cd::GraphEdit &g) {
      return g.setLiteral(cd::NodeId{kCompoundNode}, key(kGateAngle), number(degrees));
    });
  }
  /* A field of a row in a list of the compound. */
  bool set_row(int64_t node, const char *list, int row, const char *field, double value)
  {
    return set_value(*this, compound,
                     "nodes[#" + std::to_string(node) + "].params." + list + "[" + std::to_string(row) + "]." + field,
                     number(value));
  }
};

/* What small_site.expected.txt has, from the graph that a bridge gives. "" if it doesn't run. */
std::string hashes_of(const Doc &d, KeptBridge &bridge, cd::BlockHandle root)
{
  UT_CHECK(bridge.translate(root));
  if (!bridge.good) {
    fprintf(stderr, "%s\n", bridge.b.error().describe().c_str());
    return "";
  }
  const dcc::ProcGraph &g = bridge.b.graph();
  proc::Cache cache;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  proc::RunResult r;
  if (!proc::run(g.program, d.table, g.layout, g.values, proc::State(), cache, strict, r)) {
    fprintf(stderr, "%s\n", r.error.describe().c_str());
    return "";
  }
  UT_CHECK(r.outputs.size() == 6);
  std::string out;
  for (int i = 0; i < int(r.outputs.size()); i++) {
    out += std::string(kOutputs[i]) + " " + test::hash_text(r.outputs[i].content_hash()) + "\n";
  }
  return out;
}

/* ---- F14 ---- */

void test_same_as_text()
{
  const std::string wanted = test::read_file("small_site.expected.txt");
  SiteDoc w;
  const cd::BlockId id = w.root.id;
  UT_CHECK(test::is_text(hashes_of(w, w.bridge, w.root.h), wanted.c_str()));
  UT_CHECK(str(w.bridge.b.graph().graph.text) == w.graph_text && str(w.bridge.b.graph().run) == w.values_text);
  UT_CHECK(w.bridge.b.warnings().size() == 0);

  UT_CHECK(w.set_gate(15) && w.set_row(kWidths, "numbers", 1, "number", 21) &&
           w.set_row(kMasts, "points", 2, "x", 40));
  const std::string changed = hashes_of(w, w.bridge, w.root.h);
  UT_CHECK(changed != wanted && str(w.bridge.b.graph().graph.text) == w.graph_text);

  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file);
  KeptBridge other(loaded);
  UT_CHECK(test::is_text(hashes_of(loaded, other, loaded.lib.find(id)), changed.c_str()));

  UT_CHECK(w.undo() && w.undo() && w.undo());
  UT_CHECK(test::is_text(hashes_of(w, w.bridge, w.root.h), wanted.c_str()));
  UT_CHECK(conversions_called == 0);
}

/* ---- Clicks ---- */

/* Whether another part of @p site may be between two points. The fence isn't looked at: its box is the whole compound. */
bool is_covered(const SiteScene &site, const Piece &part, const double3 &from, const double3 &to)
{
  for (const Piece &p : site.parts) {
    for (int i = 0; i <= 8 && p.id != part.id && p.table != "fence"; i++) {
      const double3 at = along(from, i / 8.0, minus(to, from));
      bool inside = true;
      for (int c = 0; c < 3; c++) {
        inside = inside && at[c] > p.box.lo[c] && at[c] < p.box.hi[c];
      }
      if (inside) {
        return true;
      }
    }
  }
  return false;
}

/* A click on the middle of a large triangle of @p part, from 40 cm in front of it. The id of the part that was hit, or
 * "" if it wasn't @p s. */
std::string click(SiteDoc &w, const World::Shown &s, const SiteScene &site, const Piece &part)
{
  const test::Triangle *best = nullptr;
  double most = 0;
  double3 normal, middle;
  for (const test::Triangle &t : part.triangles) {
    const auto corner = [&](int c) { return double3(t.v[c][0], t.v[c][1], t.v[c][2]); };
    const double3 n = cross(minus(corner(1), corner(0)), minus(corner(2), corner(0)));
    /* one that looks to the side: something may stand on top of it */
    const double size = std::sqrt(dot(n, n));
    const double3 at = along(along(along(double3(0, 0, 0), 1 / 3.0, corner(0)), 1 / 3.0, corner(1)), 1 / 3.0, corner(2));
    if (size > most && std::fabs(n[2]) < 0.9 * size && !is_covered(site, part, at, along(at, 0.4, unit(n)))) {
      most = size;
      best = &t;
      normal = unit(n);
      middle = at;
    }
  }
  UT_CHECK(best != nullptr);
  const Hits hits = pick(w, view_from(along(middle, 0.4, normal), middle), 400, 300);
  UT_CHECK(hits.size() > 0);
  if (hits.size() == 0 || hits[0].object != s.object) {
    fprintf(stderr, "a click on %s hits another object\n", part.name().c_str());
    UT_CHECK(false);
    return "";
  }
  const cd::StableRef ref = dcc::generated_hit_ref(w.lib, s.block, w.version(s.block), hits[0]);
  return ref.isNull() ? "" : str(ref.key[1].text).substr(0, 32);
}

/* The key of the row in @p places that the part @p id of the copies @p all belongs to. "" if there is none. */
std::string place_of(const proc::AssemblyTables &all, const proc::Collection &places, const std::string &id)
{
  for (int t = 0; t < all.size(); t++) {
    const proc::Collection &rows = all.items(t);
    for (int row = 0; row < rows.size(); row++) {
      if (test::hash_text((*rows.ids())[row]) != id) {
        continue;
      }
      const proc::PersistentId copy = (*rows.find("copy_of")->refs())[row];
      for (int place = 0; place < places.size(); place++) {
        if ((*places.ids())[place] == copy) {
          return std::string(places.find("key")->text(place));
        }
      }
    }
  }
  return "";
}

/* Clicks on parts of the site @p plan, which the document shows. */
void check_clicks(SiteDoc &w, const SitePlan &plan)
{
  SiteBench plain;
  plain.use_plan(plan);
  plain.run_ok();
  SiteScene s(plain);
  for (const int leaf : {0, 1}) {
    const Piece &p = s.part("gate leaves", leaf);
    UT_CHECK(p.key == (leaf ? "right" : "left") && click(w, w.shown[kParts], s, p) == test::hash_text(p.id));
  }
  /* the lamps' arms and the cameras are in the same order as their places */
  const auto copies = [&](const char *table, Output parts, Output places, const auto &rows) {
    for (int row = 0; row < int(rows.size()); row++) {
      const Piece &p = s.part(table, row);
      const std::string id = click(w, w.shown[size_t(parts)], s, p);
      UT_CHECK(id == test::hash_text(p.id));
      UT_CHECK(test::is_text(place_of(plain.assembly(parts), plain.rows(places), id), rows[size_t(row)].key.c_str()));
    }
  };
  copies("arms", kLampCopies, kLampPlaces, plan.lamps);
  copies("cameras", kMastCopies, kMastPlaces, plan.masts);
}

/* The states of the six blocks after an update, and what ran for them. */
struct Updated {
  int64_t op_runs = 0;
  std::set<std::string> changed;
};
Updated update_all(SiteDoc &w, dcc::Generators &gens)
{
  Updated out;
  const Runs runs = update(w, gens);
  for (size_t i = 0; i < runs.size(); i++) {
    UT_CHECK(runs[i].state == State::Ready);
    if (runs[i].state != State::Ready) {
      fprintf(stderr, "%s\n", runs[i].error.describe().c_str());
    }
    out.op_runs += runs[i].op_runs;
    if (runs[i].changed) {
      out.changed.insert(str(runs[i].name));
    }
  }
  return out;
}

/* With @p listed, a renderer gets the trees, the shrubs and the lamps as copies. */
void test_shown(bool listed)
{
  SiteDoc w;
  w.show_all();
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(listed);
  UT_CHECK(update_all(w, gens).changed.size() == 6);
  SitePlan plan;
  check_clicks(w, plan);

  /* the gate: only the block with its leaves shows something else */
  plan.gate_angle = -35;
  UT_CHECK(w.set_gate(-35));
  Updated u = update_all(w, gens);
  UT_CHECK(u.op_runs <= 6 && u.changed == std::set<std::string>({"site"}));
  plan.masts[2].pan = 60;
  UT_CHECK(w.set_row(kPan, "numbers", 2, "number", 60));
  u = update_all(w, gens);
  UT_CHECK(u.op_runs <= 10 && u.changed == std::set<std::string>({"masts"}));
  plan.lamps[2].y = 9;
  UT_CHECK(w.set_row(kLamps, "points", 2, "y", 9));
  u = update_all(w, gens);
  UT_CHECK(u.changed.count("lamps") && !u.changed.count("site") && !u.changed.count("tile"));
  check_clicks(w, plan);

  /* a mistake: no block shows anything, also the one with the ground, and each says what is wrong */
  UT_CHECK(w.set_gate(120));
  update(w, gens);
  for (const World::Shown &s : w.shown) {
    UT_CHECK(w.state(s.block) == State::Failed && !w.mesh(s.block));
    UT_CHECK(w.error(s.block).find("its joint \"left\" has the value 120, but -100 to 100 degrees are allowed") !=
             std::string::npos);
  }

  UT_CHECK(w.undo() && w.undo() && w.undo() && w.undo());
  UT_CHECK(update_all(w, gens).op_runs == 0);
  check_clicks(w, SitePlan());
  UT_CHECK(conversions_called == 0);
}

/* ---- Times ---- */

void print_times(bool listed)
{
  printf("%s\n", listed ? "bodies that repeat are copies" : "everything is in the meshes");
  UpdateTimes first;
  std::unique_ptr<SiteDoc> w;
  std::unique_ptr<dcc::Generators> gens;
  for (int i = 0; i < UpdateTimes::kRounds; i++) {
    gens.reset();
    w = std::make_unique<SiteDoc>();
    test::count_ops(const_cast<proc::OpTable &>(w->table));
    w->show_all();
    gens = std::make_unique<dcc::Generators>(w->lib);
    gens->set_list_bodies(listed);
    first.update(*w, *gens);
  }
  first.print("the first update");
  printf("  the cache has %.1f MB\n", double(gens->cache().bytes()) / (1 << 20));
  const auto after = [&](const char *what, const std::function<bool(int)> &change) {
    UpdateTimes t;
    for (int i = 0; i < UpdateTimes::kRounds; i++) {
      UT_CHECK(change(i + 1));
      t.update(*w, *gens);
    }
    t.print(what);
  };
  after("the gate opened", [&](int i) { return w->set_gate(60 - i); });
  after("a mast moved", [&](int i) { return w->set_row(kMasts, "points", 0, "x", -21 + 0.1 * i); });
  after("a camera turned", [&](int i) { return w->set_row(kPan, "numbers", 0, "number", 35 + i); });
  after("the store moved", [&](int i) { return w->set_row(kPlaces, "points", 1, "x", 30 + 0.1 * i); });
  after("the store wider", [&](int i) { return w->set_row(kWidths, "numbers", 1, "number", 20 + 0.1 * i); });
  after("undone", [&](int) { return w->undo(); });
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times(true);
    print_times(false);
    return ut_test_end();
  }
  test_same_as_text();
  test_shown(true);
  test_shown(false);
  return ut_test_end();
}
