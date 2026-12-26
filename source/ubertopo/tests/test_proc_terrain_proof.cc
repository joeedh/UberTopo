/* What docs/plans/2026-12-25-terrain-and-road/proof.md promises, P1 to P10, on the graphs of data/proc/terrain_road.*
 * and road_side.*, without coredcc. test_dcc_proc_generators makes the same graphs in documents.
 *
 *   test_proc_terrain_proof              all tests, on the tile of 200 m
 *   test_proc_terrain_proof --large      the tile of 2 km with the full check
 *   test_proc_terrain_proof --times [B]  measures the tile of 2 km, with bumps of up to B metres between neighbouring
 *                                        samples; nothing is compared with a limit
 *   test_proc_terrain_proof --hashes     prints the hashes that every compiler has to give, after a change */

#include "support/placed_ids.h"
#include "support/small_roads.h"
#include "support/tile_bench.h"

#include <cstring>
#include <filesystem>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* Of output_hashes(). Every compiler has to give these bits. */
struct Pinned {
  const char *name, *values, *hash;
};
constexpr Pinned kPinned[] = {{"terrain_road", "terrain_road", "92831d4f6818108898acdd9e68aa9105"},
                              {"road_side", "road_side", "241723e3ccb2bdf0ac931f33795b1578"},
                              {"terrain_road", "terrain_road.large", "26e577481a072302d47490aa7902c9ba"}};
constexpr const Pinned &kLargePinned = kPinned[2];

std::string text_hash(const std::string &text)
{
  return hash_text(ident::derive(ident::tag::TestOnly, std::string_view(text)));
}

/* ---- P1, P2, P3, P10: the graphs as they are ---- */

/* The body passes the full check, is one solid space, and covers the tile exactly once. */
PlacedFacts check_tile(const TileBench &b)
{
  const ObjectPtr body = b.tile_body();
  PlacedFacts facts;
  UT_CHECK(is_text(check_placed(b.ground(), b.corridor(), static_cast<const Body &>(*body), facts), ""));
  UT_CHECK(is_good_ground(static_cast<const Body &>(*body)));
  return facts;
}
/* Saved, loaded, and with other ids and back. */
void check_saved(const TileBench &b)
{
  const ObjectPtr body = b.tile_body();
  const SavedForm form(shape::kBodyType, product_table());
  string why;
  const std::string saved = form.bytes(*body);
  const ObjectPtr again = form.read(saved, why);
  UT_CHECK(again && form.hash(*again) == form.hash(*body) && form.bytes(*again) == saved);
  form.check_rename(*body);
}

/* The texts run without coredcc and give the results of the documents. test_dcc_proc_generators has the other half. */
void check_texts(TileBench &b, const Pinned &want)
{
  b.run_ok();
  const std::string hashes = output_hashes(b.r);
  UT_CHECK(is_text(hashes, read_file(std::string(want.values) + ".expected.txt").c_str()));
  UT_CHECK(is_text(text_hash(hashes), want.hash));
  b.run_ok();
  UT_CHECK(b.r.stats.op_runs == 0);
}

void test_small()
{
  for (int i = 0; i < 2; i++) {
    const std::string name = kPinned[i].name;
    TileBench b(name);
    const std::string graph = read_file(name + ".graph.txt");
    UT_CHECK(view(write_graph(b.program, *b.table, b.layout).text) == graph);
    UT_CHECK(view(write_values(b.program, *b.table, b.layout, b.values, hash_graph_text(graph))) ==
             read_file(name + ".values.txt"));
    check_texts(b, kPinned[i]);
  }
  TileBench b("terrain_road", "", true);
  b.run_ok();
  const PlacedFacts facts = check_tile(b);
  UT_CHECK(facts.blocks > 20 && facts.removed > 20 && facts.pieces > 30);
  check_saved(b);
  const std::string want = read_file("terrain_road.expected.txt");
  UT_CHECK(output_hashes(b.r).compare(0, want.size(), want) == 0);
}

/* The samples of the large tile aren't in the repository, and its text only names them. This writes them into a folder
 * and reads them from there. ctest can run this program with and without --large at the same time, so each of the two
 * has a folder of its own. */
struct GridFolder {
  string path;
  std::error_code error;

  explicit GridFolder(const char *name) : path(string(UT_PROC_GRID_DIR "_") + name)
  {
    std::filesystem::remove_all(path.c_str(), error);
    UT_CHECK(std::filesystem::create_directories(path.c_str(), error));
    string why;
    UT_CHECK(write_grid(path, *large_heights().grid(), why));
  }
  ~GridFolder()
  {
    std::filesystem::remove_all(path.c_str(), error);
    UT_CHECK(!error && !std::filesystem::exists(path.c_str()));
  }
};
void test_samples_in_a_file()
{
  const GridFolder folder("small");
  TileBench b("terrain_road", kLargePinned.values);
  const std::string graph = read_file("terrain_road.graph.txt");
  UT_CHECK(view(write_values(b.program, *b.table, b.layout, b.values, hash_graph_text(graph))) ==
           read_file("terrain_road.large.values.txt"));
  UT_CHECK(b.fails(ErrorCode::Data, "(instance 16): parameter heights: no data for the grid "));
  int grids = 0;
  for (const auto &list : b.values.defs) {
    for (const Value &v : list) {
      if (b.table->type(v.type)->kind != TypeKind::Grid) {
        continue;
      }
      grids++;
      string why;
      const GridPtr grid = FolderData(folder.path).find(v.grid.hash, why);
      UT_CHECK(!v.object && grid && grid->hash() == v.grid.hash);
      UT_CHECK(grid && grid->rows() == kLargeSide && grid->columns() == kLargeSide);
      UT_CHECK(grid && grid->at(7, 419) == large_height(7, 419));
    }
  }
  UT_CHECK(grids == 1);
}

void test_large()
{
  const GridFolder folder("large");
  const FolderData data(folder.path);
  TileBench b("terrain_road", kLargePinned.values);
  b.options.data = &data;
  check_texts(b, kLargePinned);
  TileBench parts("terrain_road", kLargePinned.values, true);
  parts.options.data = &data;
  parts.run_ok();
  const auto start = std::chrono::steady_clock::now();
  const PlacedFacts facts = check_tile(parts);
  printf("%d pieces of road, %d blocks stay, %d are gone; the checks took %.0f s\n", facts.pieces, facts.blocks,
         facts.removed, ms_since(start) / 1000);
  check_saved(parts);
}

/* ---- P7: what runs again ---- */

/* The ops that the last run called: `corridor.fit corridor.place 2 place.at`. */
std::string ops_run(const TileBench &b)
{
  std::string out;
  for (int i = 0; i < b.table->op_count(); i++) {
    if (const int64_t n = b.r.stats.runs_of[i]) {
      out +=
          (out.empty() ? "" : " ") + (n > 1 ? std::to_string(n) + " " : std::string()) + b.table->op(i)->name.c_str();
    }
  }
  return out;
}

struct Change {
  const char *name;
  std::function<void(TileBench &)> change;
  /* All ops that run after it, and no others. */
  const char *ops;
};
void check_changes(const char *graph, const std::vector<Change> &changes)
{
  TileBench kept(graph);
  kept.run_ok();
  const RunValues plain = kept.values;
  const std::string first = output_hashes(kept.r);
  for (const Change &c : changes) {
    c.change(kept);
    kept.run_ok();
    if (!is_text(ops_run(kept), c.ops)) {
      fprintf(stderr, "  after: %s, %s\n", graph, c.name);
      UT_CHECK(false);
    }
    TileBench fresh(graph);
    c.change(fresh);
    fresh.run_ok();
    UT_CHECK(output_hashes(kept.r) == output_hashes(fresh.r) && output_hashes(kept.r) != first);
    /* back, and nothing runs */
    kept.values = plain;
    kept.run_ok();
    UT_CHECK(kept.r.stats.op_runs == 0 && output_hashes(kept.r) == first);
  }
}

Value flag(bool v)
{
  Value out;
  out.type = kBool;
  out.b = v;
  return out;
}
Heights raised(double by)
{
  Heights h = small_heights();
  h.at(30, 30) += by;
  return h;
}
void test_changes()
{
  check_changes("terrain_road",
                {{"steeper cuts", [](TileBench &b) { b.give(tile::kFit, "cut", number(1.2)); },
                  "place.set proto.make.body corridor.fit corridor.place"},
                 {"a wider lane", [](TileBench &b) { b.param(tile::kLeft, "widths", width_list({{0, 4}}, *b.table)); },
                  "place.set proto.make.body 4 road.lane corridor.fit corridor.place"},
                 {"a material", [](TileBench &b) { b.give(tile::kRight, "material", text_value("concrete")); },
                  "place.set proto.make.body 2 road.lane corridor.fit corridor.place"},
                 {"higher", [](TileBench &b) { b.give(tile::kGrades, tile::kStart, number(103.5)); },
                  "column.math place.set proto.make.body curve.profile corridor.fit corridor.place"},
                 {"the depth", [](TileBench &b) { b.give(tile::kGround, "depth", number(25)); },
                  "place.set proto.make.body terrain.body corridor.place"},
                 {"one sample", [](TileBench &b) { b.heights(raised(0.5)); },
                  "place.set proto.make.body terrain.grid terrain.body corridor.fit corridor.place"},
                 {"along the ground", [](TileBench &b) { b.give(tile::kCurve, "choice", flag(true)); },
                  "place.set proto.make.body ground.follow corridor.fit corridor.place"}});
  check_changes("road_side",
                {{"higher poles", [](TileBench &b) { b.give(tile::kPowerLine, kPoleHeight, number(11)); },
                  "2 math.sub 5 attr.get 2 attr.set 2 attr.join 5 filter 2 vec.make3 random.pick 2 connector.add 3 "
                  "place.at 4 place.connectors 2 place.mate column.text body.finish proto.make.body 2 "
                  "section_corner.add section.make revolve 2 wire.span"},
                 {"higher posts", [](TileBench &b) { b.give(tile::kLeftPosts, tile::kHeight, number(1.2)); },
                  "place.at body.finish proto.make.body 2 section_corner.add section.make revolve"},
                 {"steeper cuts", [](TileBench &b) { b.give(tile::kFit, "cut", number(1.2)); },
                  "place.set proto.make.body corridor.fit corridor.place"},
                 {"one sample", [](TileBench &b) { b.heights(raised(0.5)); },
                  "place.set proto.make.body terrain.grid terrain.body 2 ground.height corridor.fit corridor.place"}});
}

/* ---- P4 on a road along an edge ---- */

/* Two gentle bends, with the northern edge on the right, so that a change that moves the road to its left moves it
 * into the tile. No block is left between the road and that edge. */
void test_ids_along_an_edge()
{
  PlaceCase c;
  c.road.ground = hills();
  c.road.points = {{"a", 160, 76}, {"b", 50, 66, 300, 10}, {"c", -45, 75, 250, 10}, {"d", -160, 70}};
  c.road.follow = 60;
  PlacedBench b(c);
  b.run_ok();
  PlacedFacts facts;
  UT_CHECK(is_text(check_placed(b.body(2), b.corridor(), b.body(), facts), ""));
  /* two rows of 8 blocks */
  UT_CHECK(facts.blocks == 48 && facts.removed == 16);
  const PlacedNames before(b);
  for (const PlacedChange &change : placed_changes(c)) {
    bool made = false;
    const std::string wrong = check_change(c, before, change, 0, made);
    if (!made || !wrong.empty()) {
      fprintf(stderr, "%s: %s\n", change.name, made ? wrong.c_str() : "refused");
    }
    UT_CHECK(made && wrong.empty());
  }
}

/* ---- Beside the road ---- */

void test_road_side()
{
  TileBench b("road_side");
  b.run_ok();
  const shape::PlacedMesh m = mesh_of(b.tile_body());
  const auto stand = [&](int output, const char *material, double most, int least) {
    const Placements p = b.placed(output);
    UT_CHECK(p.size() >= least);
    for (int i = 0; i < p.size(); i++) {
      const Frame f = p.frame(i);
      const OnTop under = top_at(m, f.at[0], f.at[1]);
      const bool good = under.material == material && std::fabs(f.at[2] - under.z) < most;
      if (!good) {
        fprintf(stderr, "output %d, row %d: at %g %g %g, on %s at %g\n", output + 1, i, f.at[0], f.at[1], f.at[2],
                under.material.c_str(), under.z);
      }
      UT_CHECK(good);
    }
  };
  /* the triangles are up to a few centimetres away from the surfaces */
  stand(tile::kPoles, "grass", 0.05, 5);
  stand(tile::kPostsLeft, "gravel", 0.02, 15);
  stand(tile::kPostsRight, "gravel", 0.02, 15);

  /* The building stands on the ground below its middle, and its corners are above it or in it. */
  const Placements house = b.placed(tile::kHouse);
  UT_CHECK(house.size() == 1);
  double at[3], low = 1e30, high = -1e30;
  const FrameMatrix matrix = house.matrix(0);
  const double middle[3] = {6, 5.5, 0};
  matrix.point(middle, at);
  UT_CHECK(std::fabs(top_at(m, at[0], at[1]).z - at[2]) < 0.05);
  for (const auto &corner : {std::pair(0, 0), {12, 0}, {12, 5}, {5, 5}, {5, 11}, {0, 11}}) {
    const double p[3] = {double(corner.first), double(corner.second), 0};
    matrix.point(p, at);
    const OnTop under = top_at(m, at[0], at[1]);
    UT_CHECK(under.material == "grass");
    low = std::min(low, at[2] - under.z);
    high = std::max(high, at[2] - under.z);
  }
  printf("the building's corners are %.2f to %.2f m above the ground\n", low, high);
  UT_CHECK(low > -1.5 && high < 1.5);
}

/* ---- Times ---- */

/* The large tile without a document. Each number of the plan's table (section 7) includes the triangles, as they are
 * what someone waits for. */
void times(double bump)
{
  constexpr int kRounds = 5;
  const Heights ground = large_heights(bump);
  const auto median = [](std::vector<double> &ms) {
    std::sort(ms.begin(), ms.end());
    return ms[ms.size() / 2];
  };
  printf("bumps of %.2f m between neighbours, medians of %d rounds in ms\n", bump, kRounds);
  const auto measure = [&](const char *what, bool fresh, const std::function<void(TileBench &, int)> &change) {
    std::vector<double> all, runs, meshes;
    std::map<std::string, std::vector<double>> ops;
    TileBench kept("terrain_road", kLargePinned.values, false, timed_table());
    kept.heights(ground);
    if (!fresh) {
      kept.run_ok();
    }
    for (int i = 0; i < kRounds; i++) {
      if (fresh) {
        kept.cache = Cache();
        kept.state = State();
      }
      change(kept, i);
      op_ms.clear();
      auto start = std::chrono::steady_clock::now();
      kept.run_ok();
      runs.push_back(ms_since(start));
      for (const auto &[name, ms] : op_ms) {
        ops[name].push_back(ms);
      }
      start = std::chrono::steady_clock::now();
      mesh_of(kept.tile_body());
      meshes.push_back(ms_since(start));
      all.push_back(runs.back() + meshes.back());
    }
    const double middle = median(all);
    printf("  %-22s %5.0f (%.0f to %.0f): run %.0f, triangles %.0f;", what, middle, all.front(), all.back(),
           median(runs), median(meshes));
    for (auto &[name, ms] : ops) {
      if (median(ms) > 5) {
        printf(" %s %.0f", name.c_str(), median(ms));
      }
    }
    printf("\n");
    return kept.tile_body();
  };
  measure("the first run", true, [](TileBench &, int) {});
  const ObjectPtr body = measure("a number of the road", false,
                                 [](TileBench &b, int i) { b.give(tile::kFit, "cut", number(1.51 + 0.01 * i)); });
  measure("the ground", false, [&](TileBench &b, int i) {
    Heights other = ground;
    other.at(20, 400) += 0.1 * (i + 1);
    b.heights(other);
  });
  const SavedForm form(shape::kBodyType, product_table());
  const std::string saved = form.bytes(*body);
  std::vector<double> loads;
  for (int i = 0; i < kRounds; i++) {
    string why;
    const auto start = std::chrono::steady_clock::now();
    UT_CHECK(form.read(saved, why));
    loads.push_back(ms_since(start));
  }
  const shape::PlacedMesh mesh = mesh_of(body);
  printf("  loading %.0f, saved %.2f MB, %d triangles with normals %.1f MB\n", median(loads),
         double(saved.size()) * 1e-6, int(mesh.indices.size() / 3),
         double(mesh.bytes() - shape::body_fns().bytes(*body)) * 1e-6);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const Pinned &p : kPinned) {
      printf("%s %s\n", p.values, text_hash(read_file(std::string(p.values) + ".expected.txt")).c_str());
    }
    return ut_test_end();
  }
  if (argc >= 2 && !strcmp(argv[1], "--times")) {
    times(argc == 3 ? atof(argv[2]) : 0);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--large")) {
    test_large();
    return ut_test_end();
  }
  test_small();
  test_samples_in_a_file();
  test_changes();
  test_ids_along_an_edge();
  test_road_side();
  return ut_test_end();
}
