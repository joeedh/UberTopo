/* The two proof graphs of plan 8 as documents (docs/plans/2026-12-27-vegetation-stand/proof.md).
 *
 * - S9: the document gives the texts of data/proc, and a document, its text, the files run without coredcc, and a
 *   document that was saved and loaded all have the same results.
 * - S12: a block shows every plant as a copy, where the graph has it, and has none in its mesh.
 *
 *   test_dcc_proc_stand          the tile of 600 m and the hedge
 *   test_dcc_proc_stand --large  the tile of 2 km
 *   test_dcc_proc_stand --times  measures updates of a block with the tile of 2 km, and prints the slowest ops */

#include "proc_generated_copies.h"
#include "proc_graph_from_text.h"
#include "proc_terrain_proof.h"

#include "../support/proc_op_costs.h"
#include "../support/shape_lines.h"
#include "../support/stand_bench.h"

#include <cstring>

namespace {

using test::Heights;

/* A graph with one of its files of values. */
struct Files {
  const char *graph, *values;
  /* null for a graph without ground */
  const Heights *ground;
};
Files small_stand()
{
  static const Heights h = test::stand_heights();
  return {"stand", "stand", &h};
}
Files large_stand()
{
  static const Heights h = test::large_heights();
  return {"stand", "stand.large", &h};
}
constexpr Files kHedge = {"hedge", "hedge", nullptr};

struct TextWorld : World {
  std::string graph_text, values_text;

  explicit TextWorld(const Files &files)
      : World(false), graph_text(test::read_file(std::string(files.graph) + ".graph.txt")),
        values_text(test::read_file(std::string(files.values) + ".values.txt"))
  {
    scene = *cd::newScene(lib, "Scene");
    ctx.setScene(scene);
    const TextGraphs graphs = graphs_from_text(*this, graph_text);
    root = graphs.root();
    set_values(*this, graphs, values_text, proc::hash_graph_text(graph_text), cd::BlockId(),
               files.ground ? add_heights_block(*this, *files.ground) : cd::PropValue());
    history.clear();
  }
};

/* ---- S9 ---- */

std::string run_program(const proc::Program &program, const proc::OpTable &table, const proc::Layout &layout,
                        const proc::RunValues &values, const proc::DataSource *data)
{
  proc::Cache cache;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  strict.data = data;
  proc::RunResult r;
  if (!proc::run(program, table, layout, values, proc::State(), cache, strict, r)) {
    fprintf(stderr, "%s\n", r.error.describe().c_str());
    UT_CHECK(false);
  }
  return test::output_hashes(r);
}

/* The hashes of the document's outputs, which its text has to give too. */
std::string run_document(World &w, cd::BlockHandle root, const TextWorld &made, const proc::DataSource *data)
{
  KeptBridge bridge(w);
  if (!bridge.translate(root) || !bridge.good) {
    fprintf(stderr, "%s\n", bridge.b.error().describe().c_str());
    UT_CHECK(false);
    return "";
  }
  const dcc::ProcGraph &g = bridge.b.graph();
  UT_CHECK(bridge.b.warnings().size() == 0);
  UT_CHECK(str(g.graph.text) == made.graph_text && str(g.run) == made.values_text);

  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  proc::Error error;
  UT_CHECK(proc::read_graph(str(g.graph.text), w.table, proc::Limits(), program, layout, error));
  UT_CHECK(proc::read_values(str(g.run), program, w.table, layout, g.graph.hash, proc::Limits(), values, error));
  const std::string out = run_program(g.program, w.table, g.layout, g.values, nullptr);
  UT_CHECK(out == run_program(program, w.table, layout, values, data));
  return out;
}

void test_same_as_without(const Files &files)
{
  TextWorld w(files);
  test::StandBench plain(files.graph, {}, {}, "", "", files.values);
  proc::MemoryData data;
  if (files.ground) {
    plain.set("d9", test::tile::kGrid, test::heights_value(*files.ground, *plain.table));
    data.add(files.ground->grid());
  }
  plain.run_ok();
  const std::string wanted = test::output_hashes(plain.r);
  UT_CHECK(test::is_text(run_document(w, w.root.h, w, &data), wanted.c_str()));

  const cd::BlockId root = w.lib.get(w.root.h)->id();
  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file);
  UT_CHECK(test::is_text(run_document(loaded, loaded.lib.find(root), w, &data), wanted.c_str()));
  printf("  %s: %d outputs, a document of %.0f KB\n", files.values, int(plain.r.outputs.size()), double(file.size()) / 1024);
}

/* ---- S12 ---- */

bool set_noise(World &w, double limit)
{
  return w.edit(w.root, "Noise", [=](cd::GraphEdit &g) {
    return g.setLiteral(cd::NodeId{test::stand::kMasks}, key(6), number(limit));
  });
}

/* Each copy of the block is where the graph has the plant of the same row, in its size. coredcc's lists have floats. */
void check_places(World &w, const World::Shown &s, const test::StandBench &plain, int output)
{
  const ubertopo::proc::Placements plants = plain.placed(output);
  cd::InstanceBuffers copies;
  UT_CHECK(ok(copies.update(w.ctx, s.block)) && copies.valid() && int(copies.list().count()) == plants.size());
  int wrong = 0;
  double farthest = 0;
  for (int i = 0; i < std::min(int(copies.list().count()), plants.size()); i++) {
    const dcc::GeneratedCopy copy = dcc::generated_copy(w.data(s.block), i);
    const cd::mat4d matrix = cd::instanceMatrix(copies.list(), size_t(i));
    const double *m = static_cast<const double *>(matrix);
    const ubertopo::proc::FrameMatrix want = plants.matrix(copy.placement);
    for (const std::array<double, 3> &own : {std::array<double, 3>{0, 0, 0}, {5, 0, 0}, {0, 5, 0}, {0, 0, 20}}) {
      double at[3];
      want.point(own.data(), at);
      for (int c = 0; c < 3; c++) {
        const double got = m[c] * own[0] + m[4 + c] * own[1] + m[8 + c] * own[2] + m[12 + c];
        farthest = std::max(farthest, std::fabs(got - at[c]));
      }
    }
    wrong += copy.kind != CopyKind::Body;
  }
  UT_CHECK(wrong == 0 && farthest < 2e-4);
}

void test_copies(const Files &files)
{
  TextWorld w(files);
  const bool is_stand = files.ground != nullptr;
  test::StandBench plain(files.graph, {}, {}, "", "", files.values);
  if (is_stand) {
    plain.set("d9", test::tile::kGrid, test::heights_value(*files.ground, *plain.table));
  }
  plain.run_ok();
  const int output = is_stand ? int(test::stand::kPlants) : int(test::hedge::kPlants);
  const uint64_t count = uint64_t(plain.rows(output).size());
  const size_t kinds = is_stand ? test::stand::kKinds : 1;

  const World::Shown s = w.show("Shown", w.root);
  UT_CHECK(w.set_output(s, is_stand ? "plants" : "shrubs"));
  dcc::Generators gens(w.lib);
  gens.set_list_bodies(true);
  const dcc::GeneratedRun alone = one_run(w, gens);
  UT_CHECK(alone.state == State::Ready && alone.body_copies == count && alone.kinds_with_rooms == 0);
  if (!w.mesh(s.block)) {
    fprintf(stderr, "%s\n", w.error(s.block).c_str());
    exit(1);
  }
  UT_CHECK(w.triangles(s.block) == 0 && w.mesh(s.block)->kinds.size() == kinds);
  check_places(w, s, plain, output);

  /* everything: the mesh has what the graph shows without its plants */
  UT_CHECK(w.set_output(s, ""));
  const dcc::GeneratedRun all = one_run(w, gens);
  UT_CHECK(all.state == State::Ready && all.body_copies >= count && all.op_runs == 0);
  const MeshPtr whole = w.mesh(s.block);
  UT_CHECK(w.set_output(s, is_stand ? "tile" : "boxes"));
  const dcc::GeneratedRun rest = one_run(w, gens);
  UT_CHECK(rest.body_copies + count == all.body_copies);
  UT_CHECK(w.triangles(s.block) > 0 && whole->indices.size() == w.mesh(s.block)->indices.size());
  printf("  %s: %d copies of plants, and a mesh with %d triangles without any\n", files.values, int(count),
         w.triangles(s.block));

  /* the same from a file */
  UT_CHECK(w.set_output(s, ""));
  update(w, gens);
  World loaded(false);
  UT_CHECK(loaded.load(w.save()));
  dcc::Generators other(loaded.lib);
  other.set_list_bodies(true);
  const dcc::GeneratedRun again = one_run(loaded, other);
  const cd::BlockHandle block = loaded.lib.find(s.id);
  UT_CHECK(again.body_copies == all.body_copies && same_mesh(*loaded.mesh(block), *w.mesh(s.block)));

  if (is_stand) {
    /* more plants, and back */
    const MeshPtr before = w.mesh(s.block);
    UT_CHECK(set_noise(w, -0.3));
    const dcc::GeneratedRun more = one_run(w, gens);
    UT_CHECK(more.body_copies > count && w.mesh(s.block)->indices.size() == before->indices.size());
    UT_CHECK(w.undo() && one_run(w, gens).body_copies == count);
  }
}

/* ---- Times ---- */

/* Medians of five updates, each after an edit. */
struct UpdateTimes {
  static constexpr int kRounds = 5;
  std::vector<double> all, translate, run, mesh;
  std::map<std::string, std::vector<double>> ops;

  void update(World &w, dcc::Generators &gens)
  {
    test::costs.start();
    const auto start = test::OpTimer::Clock::now();
    const dcc::GeneratedRun r = one_run(w, gens);
    all.push_back(test::OpTimer::ms_since(start));
    UT_CHECK(r.state == State::Ready);
    translate.push_back(r.translate_ms);
    run.push_back(r.run_ms);
    mesh.push_back(r.mesh_ms);
    for (const auto &[name, ms] : test::costs.ms) {
      ops[name].push_back(ms);
    }
  }
  void print(const char *what) const
  {
    using test::OpTimer;
    std::vector<std::pair<double, std::string>> slowest;
    double sum = 0;
    for (const auto &[name, ms] : ops) {
      slowest.push_back({OpTimer::median(ms), name});
      sum += slowest.back().first;
    }
    std::sort(slowest.rbegin(), slowest.rend());
    const double total = OpTimer::median(all), ran = OpTimer::median(run);
    printf("%s: %.0f ms. Translating %.1f, the run %.0f with %.0f outside the ops, the mesh and the copies %.0f\n", what,
           total, OpTimer::median(translate), ran, ran - sum, OpTimer::median(mesh));
    for (const auto &[ms, name] : slowest) {
      if (ms >= 0.01 * total) {
        printf("    %-18s %7.1f ms\n", name.c_str(), ms);
      }
    }
  }
};

void print_times()
{
  UpdateTimes first;
  std::unique_ptr<TextWorld> w;
  std::unique_ptr<dcc::Generators> gens;
  for (int i = 0; i < UpdateTimes::kRounds; i++) {
    gens.reset();
    w = std::make_unique<TextWorld>(large_stand());
    test::count_ops(const_cast<proc::OpTable &>(w->table));
    w->show("Shown", w->root);
    gens = std::make_unique<dcc::Generators>(w->lib);
    gens->set_list_bodies(true);
    first.update(*w, *gens);
  }
  first.print("the first update");
  printf("  the cache has %.1f MB\n", double(gens->cache().bytes()) / (1 << 20));

  const auto after = [&](const char *what, const std::function<cd::Status(cd::GraphEdit &, int)> &change) {
    UpdateTimes t;
    for (int i = 0; i < UpdateTimes::kRounds; i++) {
      UT_CHECK(w->edit(w->root, "Change", [&](cd::GraphEdit &g) { return change(g, i); }));
      t.update(*w, *gens);
    }
    t.print(what);
  };
  after("another limit of the noise", [](cd::GraphEdit &g, int i) {
    return g.setLiteral(cd::NodeId{test::stand::kMasks}, key(6), number(-0.2 + 0.001 * (i + 1)));
  });
  after("another shape of the oaks", [](cd::GraphEdit &g, int i) {
    return g.setLiteral(cd::NodeId{test::stand::kOak}, key(8), cd::PropValue::ofInt(17 + i));
  });
  after("the road moved", [&](cd::GraphEdit &g, int i) {
    const test::Turns road = {
        {"a", -1060, -400}, {"b", -350, -150, 350, 80}, {"c", 300, 350.0 + 5 * (i + 1), 300, 80}, {"d", 1060, 250}};
    return g.setParam(cd::NodeId{test::tile::kLine}, "points", prop_of(test::turn_list(road, w->table), w->table));
  });
}

} // namespace

int main(int argc, char **argv)
{
  const std::string mode = argc == 2 ? argv[1] : "";
  if (mode == "--large") {
    test_same_as_without(large_stand());
    test_copies(large_stand());
    return ut_test_end();
  }
  if (mode == "--times") {
    print_times();
    return ut_test_end();
  }
  for (const Files &files : {small_stand(), kHedge}) {
    test_same_as_without(files);
    test_copies(files);
  }
  return ut_test_end();
}
