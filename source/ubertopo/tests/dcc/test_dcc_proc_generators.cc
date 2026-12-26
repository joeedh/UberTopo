/* The proof graphs of docs/plans/2026-12-25-terrain-and-road/proof.md in documents: a tile of ground with a road, small
 * and large, and the small tile with a power line, posts and a building beside the road. test_proc_terrain_proof runs
 * the same graphs from tests/data/proc, without coredcc. test_dcc_proc_barriers and test_dcc_proc_building have the
 * proof graphs of the other two generators.
 *
 *   test_dcc_proc_generators              all tests, on the tile of 200 m
 *   test_dcc_proc_generators --large      the tile of 2 km gives the results of its texts
 *   test_dcc_proc_generators --write DIR  writes the graphs' texts, their values and their expected hashes
 *   test_dcc_proc_generators --documents DIR  writes the documents that forgedcc draws for the pictures
 *   test_dcc_proc_generators --times [B]  measures the tile of 2 km, with bumps of up to B metres between neighbouring
 *                                         samples; nothing is compared with a limit */

#include "proc_generated_rig.h"
#include "proc_terrain_proof.h"
#include "proc_times.h"

#include <cstring>

using namespace ubertopo;

namespace {

struct Proof {
  const char *name;
  Recipe (*recipe)();
};
constexpr Proof kProofs[] = {{"terrain_road", [] { return tile_recipe(small_tile()); }},
                             {"road_side", road_side_recipe}};

cd::PropValue text(const char *v)
{
  return cd::PropValue::ofString(v);
}

/* P1 of both graphs: the document gives the texts and the hashes of the files. The texts are read and written once
 * more, and the graph is changed as someone uses it. */
void test_p1()
{
  struct Change {
    int64_t node;
    std::string input;
    cd::PropValue value;
  };
  const std::vector<Change> changes[2] = {{{tile::kFit, "cut", number(1.2)},
                                           {tile::kRight, "material", text("concrete \"new\"")},
                                           {tile::kGrades, key(tile::kStart), number(103.5)}},
                                          {{tile::kPowerLine, key(test::kPoleHeight), number(11)},
                                           {tile::kLeftPosts, key(tile::kHeight), number(1.2)},
                                           {tile::kBuilding, key(test::kStoreys), cd::PropValue::ofInt(2)}}};
  for (int i = 0; i < 2; i++) {
    TileDoc d(kProofs[i].recipe(), test::small_heights());
    check_p1(d, kProofs[i].name);
    const std::string first = d.hashes(d.r);
    std::set<std::string> seen = {first};
    for (const Change &c : changes[i]) {
      UT_CHECK(d.give(c.node, c.input.c_str(), c.value) && d.run() && seen.insert(d.hashes(d.r)).second);
    }
    proc::Program program;
    proc::Layout layout;
    proc::RunValues values;
    proc::Error error;
    UT_CHECK(proc::read_graph(d.graph_text(), d.table, proc::Limits(), program, layout, error));
    const proc::GraphText again = proc::write_graph(program, d.table, layout);
    UT_CHECK(same(str(again.text), d.graph_text()));
    UT_CHECK(proc::read_values(d.values_text(), program, d.table, layout, again.hash, proc::Limits(), values, error));
    UT_CHECK(same(str(proc::write_values(program, d.table, layout, values, again.hash)), d.values_text()));

    UT_CHECK(d.undo() && d.undo() && d.undo() && d.run() && d.r.stats.op_runs == 0 && d.hashes(d.r) == first);
  }
}

/* In whichever order an author makes the nodes and links, the texts are the same. */
void test_orders()
{
  for (const Proof &p : kProofs) {
    for (uint64_t seed = 1; seed <= 12; seed++) {
      TileDoc d(p.recipe(), test::small_heights(), seed);
      const Text t = d.good(d.root.h);
      UT_CHECK(t.warnings.empty());
      UT_CHECK(same_as_file(t.graph, std::string(p.name) + ".graph.txt") &&
               same_as_file(t.run, std::string(p.name) + ".values.txt"));
    }
  }
}

/* Every edit is a command. All of them are undone and done again, and the document is saved and loaded with its
 * heights. */
void test_undo_and_files()
{
  for (const Proof &p : kProofs) {
    TileDoc d(p.recipe(), test::small_heights(), 77, true);
    /* two more for the heights */
    const int steps = d.author.commands + 2;
    for (int i = 0; i < steps; i++) {
      UT_CHECK(d.undo());
    }
    UT_CHECK(steps > 50 && d.root.def->node(cd::NodeId{tile::kGrid}) == nullptr);
    for (int i = 0; i < steps; i++) {
      UT_CHECK(d.redo());
    }
    check_p1(d, p.name);

    cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.lib);
    UT_CHECK(ok(file.status()));
    Doc e(load_kits);
    UT_CHECK(ok(cd::loadLibrary(e.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
    const Text t = e.good(e.named(d.recipe.root.c_str()).h);
    UT_CHECK(same(t.graph, d.graph_text()) && same(t.run, d.values_text()));
  }
}

/* Another height for one sample. One undo step. */
bool set_sample(Doc &d, const cd::PropValue &block, int row, int column, double z)
{
  const auto bytes = std::span(reinterpret_cast<const uint8_t *>(&z), sizeof(z));
  const cd::PropValue one = cd::PropValue::ofInt(1);
  return d
      .run(dcc::kSetHeightsCommand, {{"block", block},
                                     {"row", cd::PropValue::ofInt(row)},
                                     {"column", cd::PropValue::ofInt(column)},
                                     {"rows", one},
                                     {"columns", one},
                                     {"values", cd::PropValue::ofBytes(bytes)}})
      .ok();
}

/* One sample changes its line of the values and the grid's hash. The road, the ground and the hashes follow. */
void test_samples()
{
  TileDoc d(tile_recipe(small_tile()), test::small_heights());
  UT_CHECK(d.run());
  const auto lines = [&] {
    std::vector<std::string> out;
    const std::string all = d.values_text();
    for (size_t at = 0, end; (end = all.find('\n', at)) != std::string::npos; at = end + 1) {
      out.push_back(all.substr(at, end - at));
    }
    return out;
  };
  const std::vector<std::string> before = lines();
  const std::string graph = d.graph_text(), hashes = d.hashes(d.r);
  UT_CHECK(set_sample(d, d.heights, 30, 30, test::small_height(30, 30) + 0.5));
  UT_CHECK(d.run() && d.graph_text() == graph && d.hashes(d.r) != hashes);
  const std::vector<std::string> after = lines();
  int changed = 0;
  UT_CHECK(before.size() == after.size());
  for (size_t i = 0; i < before.size() && i < after.size(); i++) {
    changed += before[i] != after[i];
  }
  UT_CHECK(changed == 2);
  UT_CHECK(d.undo() && d.run() && d.hashes(d.r) == hashes && lines() == before);
}

/* Names that the op table takes and coredcc doesn't. */
void test_names()
{
  for (const char *name : {"length", "active"}) {
    Doc d;
    proc::OpTable more = number_table();
    proc::string why;
    UT_CHECK(more.add_op(test::make_op("test.named", 1, {test::input(name, proc::kFloat)}, {{"value", proc::kFloat}}),
                         why) >= 0);
    const cd::Status s = dcc::register_proc_graphs(d.rt, more, d.snapshots);
    UT_CHECK(s.code() == cd::StatusCode::InvalidArgument);
    UT_CHECK(std::string(s.message()).find("is reserved") != std::string::npos);
  }
}

/* The tile of 2 km. Its samples aren't in the text, so the run of the text gets them from somewhere else. */
struct LargeDoc : TileDoc {
  proc::MemoryData samples;

  LargeDoc() : TileDoc(tile_recipe(large_tile()), test::large_heights())
  {
    samples.add(test::large_heights().grid());
    data = &samples;
  }
};
void test_large()
{
  LargeDoc d;
  UT_CHECK(d.run());
  UT_CHECK(same_as_file(d.graph_text(), "terrain_road.graph.txt"));
  UT_CHECK(same_as_file(d.values_text(), "terrain_road.large.values.txt"));
  UT_CHECK(is_text(d.hashes(d.r), test::read_file("terrain_road.large.expected.txt").c_str()));
}

/* ---- by hand ---- */

void write_texts(const std::string &dir)
{
  for (const Proof &p : kProofs) {
    TileDoc d(p.recipe(), test::small_heights());
    write_proof(dir, p.name, d);
  }
  /* the graph's text is that of the small tile */
  LargeDoc d;
  write_proof(dir, "terrain_road.large", d);
  UT_CHECK(remove((dir + "/terrain_road.large.graph.txt").c_str()) == 0);
}

/* A document with an object for each output, for the pictures. */
void write_document(const std::string &path, const Recipe &recipe, const test::Heights &ground,
                    std::initializer_list<const char *> outputs)
{
  World w(recipe);
  UT_CHECK(use_heights(w, w.root, add_heights_block(w, ground)));
  for (const char *output : outputs) {
    UT_CHECK(w.set_output(w.show(output, w.root), output));
  }
  const std::vector<uint8_t> bytes = w.save();
  FILE *f = fopen(path.c_str(), "wb");
  UT_CHECK(f && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && fclose(f) == 0);
}

/* What someone waits for in a document: from a change to the finished mesh, which ubertopo.Generated holds. */
void times(double bump)
{
  constexpr int kRounds = 5;
  World w(tile_recipe(large_tile()));
  const cd::PropValue block = add_heights_block(w, test::large_heights(bump));
  UT_CHECK(use_heights(w, w.root, block));
  const World::Shown shown = w.show("Tile", w.root);
  UT_CHECK(w.set_output(shown, "tile"));
  printf("the tile of 2 km, bumps of %.2f m, medians of %d rounds: translate, run, mesh, all\n", bump, kRounds);
  const auto measure = [&](const char *what, const std::function<void(int)> &change, bool fresh) {
    std::vector<std::array<double, 4>> all;
    dcc::Generators kept(w.lib);
    if (!fresh) {
      update(w, kept);
    }
    for (int i = 0; i < kRounds; i++) {
      change(i);
      dcc::Generators cold(w.lib);
      const auto start = std::chrono::steady_clock::now();
      const dcc::GeneratedRun r = one_run(w, fresh ? cold : kept);
      all.push_back({test::ms_since(start), r.translate_ms, r.run_ms, r.mesh_ms});
      UT_CHECK(r.state == State::Ready);
    }
    std::sort(all.begin(), all.end());
    const auto &m = all[kRounds / 2];
    printf("  %-28s %6.0f %6.0f %6.0f %6.0f ms, all from %.0f to %.0f\n", what, m[1], m[2], m[3], m[0], all.front()[0],
           all.back()[0]);
  };
  const auto cut = [&](int i) {
    UT_CHECK(w.edit(w.root, "Cut", [=](cd::GraphEdit &g) {
      return g.setLiteral(cd::NodeId{tile::kFit}, "cut", number(1.51 + 0.01 * i));
    }));
  };
  measure("the first time", cut, true);
  measure("a number of the road", cut, false);
  /* a sample in a corner of the tile, far from the road */
  measure("the ground", [&](int i) { UT_CHECK(set_sample(w, block, 20, 400, 200 + 0.1 * i)); }, false);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_texts(argv[2]);
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--documents")) {
    const std::string dir = argv[2];
    write_document(dir + "/tile_2km.document", tile_recipe(large_tile()), test::large_heights(), {"tile"});
    write_document(dir + "/road_side.document", road_side_recipe(), test::small_heights(),
                   {"tile", "poles", "arms", "insulators", "conductors", "earth_wires", "posts_left", "posts_right",
                    "building"});
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--large")) {
    test_large();
    return ut_test_end();
  }
  if (argc >= 2 && !strcmp(argv[1], "--times")) {
    times(argc == 3 ? atof(argv[2]) : 0);
    return ut_test_end();
  }
  test_p1();
  test_orders();
  test_undo_and_files();
  test_samples();
  test_names();
  return ut_test_end();
}
