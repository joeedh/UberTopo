/* The proof graph of the bridge spike, a fence, from the texts in data/proc and without coredcc
 * (docs/plans/2026-12-23-bridge-spike.md, section 2): run C of the three runs that have to agree.
 *
 *   test_proc_run                compares three frames with data/proc/fence.expected.txt, and checks them
 *   test_proc_run --obj DIR      also writes each frame's fence, and one post, as OBJ files (z is up)
 *   test_proc_run --hashes       prints the hashes that the files have to name, after an edit
 *   test_proc_run --times        measures; nothing is compared with a limit */

#include "support/proc/generator_table.h"
#include "support/proc/spike_bench.h"

#include "ubertopo/proc/data_source.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using ident::derive;
using litestl::math::double3;

namespace {

constexpr int kFrames = 3;
/** The path in each frame's values: written here again for the positions worked out by hand. */
constexpr double kPaths[kFrames][4][3] = {{{0, 0, 0}, {12, 0, 0}, {20, 6, 0}, {30, 6, 1}},
                                          {{0, 0, 0}, {12, 0, 0}, {24, 5, 0}, {30, 6, 1}},
                                          {{0, 0, 0}, {12, 2, 0.5}, {24, 6, 0}, {30, 6, 1}}};
PersistentId path_id(int vertex)
{
  return PersistentId{uint64_t(vertex + 1), 0xfce};
}

std::string read_file(const std::string &name)
{
  const std::string path = std::string(UT_PROC_DATA_DIR) + "/" + name;
  std::string out;
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) {
    fprintf(stderr, "can't open %s\n", path.c_str());
    UT_CHECK(false);
    exit(1);
  }
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
    out.append(buffer, n);
  }
  fclose(f);
  return out;
}

std::string values_name(int frame)
{
  return "fence.frame" + std::to_string(frame + 1) + ".values.txt";
}

struct Fence : SpikeBench {
  Hash128 graph;

  Fence() : Fence(read_file("fence.graph.txt")) {}
  explicit Fence(const std::string &text) : SpikeBench(text), graph(hash_graph_text(text)) {}

  /** Takes the values of a frame from its file, and runs. */
  void frame(int i)
  {
    load_values(read_file(values_name(i)));
    run_ok();
  }
  void load_values(const std::string &text)
  {
    Error error;
    if (!read_values(text, program, *table, layout, graph, Limits(), values, error)) {
      fprintf(stderr, "%s (the graph's hash is %s)\n", error.describe().c_str(), hex(graph).c_str());
      UT_CHECK(false);
      exit(1);
    }
  }
  int64_t math_runs() const
  {
    return runs("math.add") + runs("math.mul");
  }
};

/** What the expected hashes are of. */
std::string hash_lines(int frame, const Fence &f)
{
  const std::string start = "frame " + std::to_string(frame + 1);
  return start + " body " + hex(f.r.outputs[0].content_hash()) + "\n" + start + " state " + hex(hash_state(f.state)) +
         "\n";
}

/* ---- The three frames ---- */

/* Posts of rows 1 and 2 have 16 vertices, 28 edges and 14 faces: a box and two extrusions, each with
 * 4, 8 and 4 more. Those of row 3 have a third extrusion. */
bool good_fence(const Complex &k, uint32_t stations)
{
  return good_body(k, stations * (2 * 16 + 20), stations * (2 * 28 + 36), stations * (2 * 14 + 18), 1 + 3 * stations);
}

constexpr uint32_t kStations[kFrames] = {4 + 4 + 4 + 1, 4 + 5 + 2 + 1, 4 + 5 + 2 + 1};

void test_frames()
{
  Fence f;
  std::string got;
  for (int i = 0; i < kFrames; i++) {
    f.frame(i);
    UT_CHECK(good_fence(f.body(0), kStations[i]));
    UT_CHECK(f.state.entries.size() == 2 && f.r.dropped.size() == 0);
    got += hash_lines(i, f);
  }
  const std::string expected = read_file("fence.expected.txt");
  if (got != expected) {
    fprintf(stderr, "wanted:\n%sgot:\n%s", expected.c_str(), got.c_str());
  }
  UT_CHECK(got == expected);

  /* the same without a cache, in a strict run */
  Fence g;
  g.options.tier = RunTier::Strict;
  std::string again;
  for (int i = 0; i < kFrames; i++) {
    g.cache.clear();
    g.frame(i);
    again += hash_lines(i, g);
  }
  UT_CHECK(again == got);
}

/* ---- One post by hand ---- */

/* The post of row 2 at station 2 after the path's second vertex. Its corners go round the z axis as
 * box_arrays() numbers them: x by the lowest bit, y by the next. */
struct Post {
  std::map<PersistentId, double3> verts;
  std::set<PersistentId> faces;
};

/* Node ids of fence.graph.txt. The depth of a node is how many groups it is in: in the root 0, in
 * capped_post (d5) 1, in post (d3) and cap (d4) 2. */
Post post_by_hand(double x, double y, double z)
{
  const auto node = [](int depth, int64_t id, const auto &...what) {
    return derive(ident::tag::ProcNode, depth, id, what...);
  };
  const auto leave = [](int64_t group, PersistentId id) { return derive(ident::tag::ProcGroup, group, id); };

  const PersistentId station = node(0, 11, path_id(1), 2);
  const PersistentId point = node(0, 13, station); /* follow (22) gives the same points */
  /* out of capped_post by node 32, then placed by node 42 */
  const auto placed = [&](PersistentId id) { return node(0, 42, point, leave(32, id)); };

  const double height = 1.2, half = 0.5 * (height * 0.1 + 0.05);
  const double level[4] = {0, height, height + 0.1, height + 0.1 + 0.05};
  /* round the top face, as seen from above */
  const int ring[4] = {0, 1, 3, 2};

  Post post;
  PersistentId corner[4][4]; /* by level and corner, in capped_post */
  for (int c = 0; c < 4; c++) {
    corner[0][c] = leave(10, node(2, 11, "corner", c));
    corner[1][c] = leave(10, node(2, 11, "corner", c + 4));
  }
  const PersistentId top_in_post = node(2, 11, "face", 1);
  const PersistentId top = leave(10, top_in_post);
  for (int c = 0; c < 4; c++) {
    corner[2][c] = leave(10, node(2, 12, "vertex", top_in_post, node(2, 11, "corner", c + 4)));
    corner[3][c] = leave(11, node(2, 10, "vertex", top, corner[2][c]));
  }
  for (int l = 0; l < 4; l++) {
    for (int c = 0; c < 4; c++) {
      post.verts[placed(corner[l][c])] = double3(x + (c & 1 ? half : -half), y + (c & 2 ? half : -half), z + level[l]);
    }
  }
  for (int i = 0; i < 6; i++) {
    post.faces.insert(placed(leave(10, node(2, 11, "face", i))));
  }
  for (int i = 0; i < 4; i++) {
    const int a = ring[i], b = ring[(i + 1) % 4];
    post.faces.insert(placed(leave(
        10, node(2, 12, "side", top_in_post, node(2, 11, "corner", a + 4), node(2, 11, "corner", b + 4)))));
    post.faces.insert(placed(leave(11, node(2, 10, "side", top, corner[2][a], corner[2][b]))));
  }
  return post;
}

void check_post(const Complex &k, const Post &post)
{
  UT_CHECK(post.verts.size() == 16 && post.faces.size() == 14);
  const std::map<PersistentId, double3> at = positions(k);
  int found = 0, near = 0;
  for (const auto &[id, p] : post.verts) {
    const auto it = at.find(id);
    if (it != at.end()) {
      found++;
      near += std::fabs(it->second[0] - p[0]) < 1e-12 && std::fabs(it->second[1] - p[1]) < 1e-12 &&
              std::fabs(it->second[2] - p[2]) < 1e-12;
    }
  }
  UT_CHECK(found == 16 && near == 16);
  int faces = 0;
  k.faces.for_each_live([&](uint32_t i) {
    if (post.faces.count(k.face_id(topo::FaceRef(i)))) {
      faces++;
      /* only this post's vertices */
      k.for_each_loop(topo::FaceRef(i), [&](topo::LoopRef l) {
        k.for_each_coedge(l, [&](topo::CoedgeRef c) { UT_CHECK(post.verts.count(k.vert_id(k.start_vert(c)))); });
      });
    }
  });
  UT_CHECK(faces == 14);
}

void test_post_by_hand()
{
  Fence f;
  f.frame(0);
  /* from (12, 0) to (20, 6) it is 10 long: 4 steps of 2.5, and the station is half way */
  check_post(f.body(0), post_by_hand(16, 3, 0));
  f.frame(1);
  /* to (24, 5) it is 13 long: 5 steps, and the station is 2 of them on, at (16.8, 2). The row
   * follows, so the post is half way there from (16, 3) */
  check_post(f.body(0), post_by_hand((16 + 16.8) / 2, (3 + 2) / 2.0, 0));
  f.frame(2);
  /* from (12, 2, 0.5) to (24, 6, 0) it is sqrt(160.25) = 12.7 long: 5 steps, and the target is (16.8, 3.6, 0.3) */
  check_post(f.body(0), post_by_hand((16.4 + 16.8) / 2, (2.5 + 3.6) / 2, 0.3 / 2));
}

/* ---- The path in the files is the one above ---- */

void test_paths()
{
  Fence f;
  for (int i = 0; i < kFrames; i++) {
    f.frame(i);
    int rows = 0;
    for (const Vector<Value, 1> &def : f.values.defs) {
      for (const Value &v : def) {
        for (const SnapshotRow &row : v.rows) {
          UT_CHECK(rows < 4 && row.id == path_id(rows) && memcmp(row.v, kPaths[i][rows], 3 * sizeof(double)) == 0);
          rows++;
        }
      }
    }
    UT_CHECK(rows == 4);
  }
}

/* ---- What runs, and what the cache has ---- */

void test_sharing()
{
  Fence f;
  f.frame(0);
  /* Rows 1 and 2 are equal instances of capped_post: one box and two extrusions for both. Row 3 has
   * its own height: a box and three extrusions. */
  UT_CHECK(f.runs("body.box") == 2 && f.hits("body.box") == 1);
  UT_CHECK(f.runs("body.extrude") == 5 && f.hits("body.extrude") == 2);
  UT_CHECK(f.math_runs() == 4 && f.hits("math.mul") == 1 && f.hits("math.add") == 1);
  UT_CHECK(f.runs("body.place") == 3 && f.runs("body.merge") == 2);
  UT_CHECK(f.runs("doc.curve") == 1 && f.runs("curve.stations") == 1 && f.runs("points.offset") == 3);
  UT_CHECK(f.runs("points.follow") == 2);

  /* nothing changed */
  const Hash128 before = f.r.outputs[0].hash();
  f.run_ok();
  UT_CHECK(f.r.stats.op_runs == 0 && f.r.outputs[0].hash() == before);
  /* nor is a body that leaves a group renamed again */
  UT_CHECK(f.r.stats.renames.values == 0 && f.r.stats.rename_hits > 0);
}

void test_change()
{
  Fence f;
  f.frame(0);
  const Hash128 before = f.r.outputs[0].hash();
  auto changed = [&] { return !(f.r.outputs[0].hash() == before); };

  /* the last extrusion of row 3 */
  f.set("d6", 35, number(0.25), ValueSlot::Kind::Input, 2);
  f.run_ok();
  UT_CHECK(changed() && f.r.stats.op_runs == 3);
  UT_CHECK(f.runs("body.extrude") == 1 && f.runs("body.place") == 1 && f.runs("body.merge") == 1);

  /* back: the cache has it all */
  f.frame(0);
  UT_CHECK(!changed() && f.r.stats.op_runs == 0);

  /* row 3 moves aside: its points, its posts, the merge */
  f.set("d6", 14, number(-2.5), ValueSlot::Kind::Input, 1);
  f.run_ok();
  UT_CHECK(changed() && f.r.stats.op_runs == 3 && f.runs("points.offset") == 1);
  f.frame(0);

  /* the height of rows 1 and 2: one post for both, two rows, two merges */
  f.values.inputs[0] = number(1.25);
  f.run_ok();
  UT_CHECK(changed() && f.math_runs() == 2 && f.runs("body.box") == 1 && f.runs("body.extrude") == 2);
  UT_CHECK(f.runs("body.place") == 2 && f.runs("body.merge") == 2 && f.r.stats.op_runs == 9);
  UT_CHECK(good_fence(f.body(0), kStations[0]));
  f.frame(0);

  /* the thickness of every cap */
  f.set("d4", 10, number(0.0625), ValueSlot::Kind::Input, 2);
  f.run_ok();
  UT_CHECK(changed() && f.runs("body.box") == 0 && f.runs("body.extrude") == 3 && f.runs("body.place") == 3);
}

/* One number in a text, changed a little, changes the hash of the body. The three that are added to a
 * height of about 1 change by more than their last digit, which the sum would round away. */
void test_any_number()
{
  const char *const changes[][2] = {
      {"d3/12.distance 0.1\n", "d3/12.distance 0.1000000000000004\n"},
      {"d4/10.distance 0.05\n", "d4/10.distance 0.0500000000000004\n"},
      {"d6/12.distance 2\n", "d6/12.distance 2.0000000000000004\n"},
      {"d6/33.1 0.8\n", "d6/33.1 0.8000000000000002\n"},
      {"d6/35.distance 0.2\n", "d6/35.distance 0.2000000000000004\n"},
      {"input 1 1.2\n", "input 1 1.2000000000000002\n"},
      {"input 2 2.5\n", "input 2 2.4\n"}, /* 5 posts on the first piece instead of 4 */
  };
  Fence f;
  f.frame(0);
  std::set<PersistentId> hashes = {f.r.outputs[0].content_hash()};
  const std::string text = read_file(values_name(0));
  for (const auto &change : changes) {
    f.state = State();
    f.load_values(replaced(text, change[0], change[1]));
    f.run_ok();
    UT_CHECK(hashes.insert(f.r.outputs[0].content_hash()).second);
  }
}

/* ---- The generators' graphs, whose ops have no functions ---- */

/* Written by test_dcc_proc_generators from documents. Here they are read without coredcc. */
void test_generator_texts()
{
  const OpTable table = proc_generators::make_table();
  for (const std::string name : {"g2", "g3"}) {
    const std::string graph = read_file(name + ".graph.txt"), text = read_file(name + ".values.txt");
    const Loaded g = load(graph, table);
    RunValues values;
    Error error;
    UT_CHECK(g.ok && read_values(text, g.program, table, g.layout, hash_graph_text(graph), Limits(), values, error));
    const GraphText again = write_graph(g.program, table, g.layout);
    UT_CHECK(view(again.text) == graph && view(write_values(g.program, table, g.layout, values, again.hash)) == text);
    Cache cache;
    RunResult r;
    UT_CHECK(!run(g.program, table, g.layout, values, State(), cache, RunOptions(), r) && r.error.code == ErrorCode::NoFunction);
  }
}

/* G3 with a terrain of 1,000 x 1,000 samples, from its two texts and a folder of grids. The samples aren't in
 * the repository: this makes them again and writes the file, which has to have the hash that the text names. */
void test_large_terrain()
{
  constexpr int kSide = 1000;
  std::error_code file_error;
  std::filesystem::remove_all(UT_PROC_GRID_DIR, file_error);
  UT_CHECK(std::filesystem::create_directories(UT_PROC_GRID_DIR, file_error));
  Vector<double, 1> samples;
  samples.resize(size_t(kSide) * kSide);
  for (int i = 0; i < kSide * kSide; i++) {
    samples[i] = proc_generators::terrain_height(i / kSide, i % kSide);
  }
  string why;
  UT_CHECK(write_grid(UT_PROC_GRID_DIR, *Grid::make(kSide, kSide, std::move(samples), why), why));

  const OpTable table = proc_generators::make_table();
  const std::string graph = read_file("g3.graph.txt"), text = read_file("g3.large.values.txt");
  const Loaded g = load(graph, table);
  RunValues values;
  Error error;
  UT_CHECK(g.ok && read_values(text, g.program, table, g.layout, hash_graph_text(graph), Limits(), values, error));
  UT_CHECK(view(write_values(g.program, table, g.layout, values, hash_graph_text(graph))) == text);
  int grids = 0;
  for (const auto &list : values.defs) {
    for (const Value &v : list) {
      if (table.type(v.type)->kind != TypeKind::Grid) {
        continue;
      }
      grids++;
      const GridPtr grid = FolderData(UT_PROC_GRID_DIR).find(v.grid.hash, why);
      UT_CHECK(grid && grid->hash() == v.grid.hash && grid->rows() == v.grid.rows && grid->columns() == v.grid.columns);
      UT_CHECK(grid && grid->rows() == kSide && grid->at(7, 999) == proc_generators::terrain_height(7, 999));
    }
  }
  UT_CHECK(grids == 1);
  std::filesystem::remove_all(UT_PROC_GRID_DIR, file_error);
  UT_CHECK(!file_error && !std::filesystem::exists(UT_PROC_GRID_DIR));
}

/* ---- State ---- */

void test_state_as_text()
{
  Fence f;
  f.frame(0);
  const string saved = write_state(*f.table, f.state);
  f.frame(1);

  Fence g; /* another program: no cache, and the state from the text */
  Error error;
  UT_CHECK(read_state(view(saved), *g.table, Limits(), g.state, error));
  UT_CHECK(view(write_state(*g.table, g.state)) == view(saved));
  g.frame(1);
  UT_CHECK(g.r.outputs[0].hash() == f.r.outputs[0].hash() && hash_state(g.state) == hash_state(f.state));

  Fence h; /* without it the second frame is another one */
  h.frame(1);
  UT_CHECK(!(h.r.outputs[0].hash() == f.r.outputs[0].hash()));
}

/* ---- The order of ids ---- */

/* The faces of a body by the positions of their corners, each loop from its least corner. */
std::multiset<std::vector<std::array<double, 3>>> shape_of(const Complex &k)
{
  std::multiset<std::vector<std::array<double, 3>>> out;
  k.faces.for_each_live([&](uint32_t i) {
    std::vector<std::array<double, 3>> loop;
    k.for_each_coedge(k.first_loop(topo::FaceRef(i)), [&](topo::CoedgeRef c) {
      const double3 p = k.pos(k.start_vert(c));
      loop.push_back({p[0], p[1], p[2]});
    });
    std::rotate(loop.begin(), std::min_element(loop.begin(), loop.end()), loop.end());
    out.insert(loop);
  });
  return out;
}

/* With other ids in the document, in another order, all ids are others and the shape is the same to
 * the last bit. */
void test_order_of_ids()
{
  Fence f;
  for (int salt = 1; salt <= 5; salt++) {
    Fence g;
    for (int i = 0; i < 2; i++) {
      f.frame(i);
      g.load_values(read_file(values_name(i)));
      for (Vector<Value, 1> &def : g.values.defs) {
        for (Value &v : def) {
          for (SnapshotRow &row : v.rows) {
            row.id = derive(ident::tag::TestOnly, salt, row.id);
          }
        }
      }
      g.run_ok();
      UT_CHECK(good_fence(g.body(0), kStations[i]));
      UT_CHECK(shape_of(g.body(0)) == shape_of(f.body(0)));
      UT_CHECK(!(g.r.outputs[0].hash() == f.r.outputs[0].hash()));
    }
    f.state = State();
  }
}

/* ---- Times ---- */

double ms_since(std::chrono::steady_clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
/** The median time of @p rounds calls. */
template <typename F> double median_ms(int rounds, F &&f)
{
  std::vector<double> times;
  for (int i = 0; i < rounds; i++) {
    const auto start = std::chrono::steady_clock::now();
    f();
    times.push_back(ms_since(start));
  }
  std::sort(times.begin(), times.end());
  return times[times.size() / 2];
}

/** Gives the fence a straight path with this many stations. */
void straight(Fence &f, int stations, double end_y = 0)
{
  f.load_values(read_file(values_name(0)));
  for (Vector<Value, 1> &def : f.values.defs) {
    for (Value &v : def) {
      if (v.rows.size() > 0) {
        v.rows.resize(2);
        v.rows[1].v[0] = 2.5 * (stations - 1);
        v.rows[1].v[1] = end_y;
      }
    }
  }
  /* a little less than 2.5, so that no rounding costs a step */
  f.values.inputs[1] = number(2.5 * (1 - 1e-9));
}

/** The fence's root as a group in another root, so that the whole fence leaves a group. */
std::string wrapped(std::string text)
{
  text.replace(text.find("def d6 root"), 11, "def d6 group");
  text.replace(text.rfind("end\n"), 4, R"(def d7 root
  in 1 float "height"
  in 2 float "spacing"
  out 3 body "body"
  node 10 group d6
    1 = in 1
    2 = in 2
  result 3 = 10 3
end
)");
  return text;
}

/* A Fence of the wrapped text with the values of the plain one. */
void copy_values(const Fence &from, Fence &to)
{
  for (size_t d = 0; d < from.values.defs.size(); d++) {
    for (size_t e = 0; e < to.program.defs.size(); e++) {
      if (view(to.program.defs[e].label) == view(from.program.defs[d].label)) {
        to.values.defs[e] = from.values.defs[d];
      }
    }
  }
  to.values.inputs = from.values.inputs;
}

void fence_times(int stations, int rounds)
{
  Fence f;
  auto line = [](const char *what, double ms) { printf("  %-58s %10.3f ms\n", what, ms); };
  printf("%d stations\n", stations);
  straight(f, stations);
  const State none;
  line("first run", median_ms(rounds, [&] {
         f.cache.clear();
         f.state = none;
         f.run_ok();
       }));
  UT_CHECK(good_fence(f.body(0), uint32_t(stations)));
  f.run_ok(); /* the state has settled */
  line("nothing changed", median_ms(rounds, [&] { f.run_ok(); }));
  UT_CHECK(f.r.stats.op_runs == 0);
  double y = 0;
  line("the end of the path moved", median_ms(rounds, [&] {
         straight(f, stations, y += 1e-3);
         f.run_ok();
       }));

  Fence g(wrapped(read_file("fence.graph.txt")));
  straight(f, stations);
  copy_values(f, g);
  line("in a group: first run", median_ms(rounds, [&] {
         g.cache.clear();
         g.state = none;
         g.run_ok();
       }));
  g.run_ok();
  line("in a group: nothing changed", median_ms(rounds, [&] { g.run_ok(); }));
  UT_CHECK(g.r.stats.op_runs == 0);

  /* the parts of a rename, on the whole fence */
  const Complex &k = f.body(0);
  proc_spike::BodyArrays a;
  string why;
  Complex out;
  IdMap map;
  auto add = [&](PersistentId id) { map.set(id, derive(ident::tag::TestOnly, id)); };
  k.verts.for_each_live([&](uint32_t i) { add(k.vert_id(topo::VertRef(i))); });
  k.faces.for_each_live([&](uint32_t i) { add(k.face_id(topo::FaceRef(i))); });
  line("the fence's rename", median_ms(rounds, [&] {
         out = Complex();
         UT_CHECK(proc_spike::rename_body(k, map, out, why));
       }));
  line("  of it read_body", median_ms(rounds, [&] { UT_CHECK(proc_spike::read_body(k, a, why)); }));
  line("  of it build_body, which also makes the fence", median_ms(rounds, [&] {
         out = Complex();
         UT_CHECK(proc_spike::build_body(a, out, why));
       }));
  line("content_hash of the fence", median_ms(rounds, [&] { UT_CHECK(!(topo::content_hash(k) == Hash128())); }));
}

/** The time that each op adds to a first run, against the time to rename what it makes. */
void op_times(int stations, int rounds)
{
  const char *const lines[] = {
      "  node 5 body.box\n    size_x = value\n    size_y = value\n    size_z = value\n",
      "  node 6 body.extrude\n    body = 5 body\n    face = 5 top\n    distance = value\n",
      "  node 7 doc.curve\n  node 8 curve.stations\n    path = 7 path\n    spacing = value\n"
      "  node 9 points.offset\n    points = 8 points\n    distance = value\n",
      "  node 10 body.place\n    body = 6 body\n    points = 8 points\n",
      "  node 11 body.place\n    body = 6 body\n    points = 9 points\n",
      "  node 12 body.merge\n    a = 10 body\n    b = 11 body\n"};
  const char *const results[] = {"5 body", "6 body", "6 body", "10 body", "11 body", "12 body"};
  const char *const names[] = {"body.box", "body.extrude of a box", nullptr, "body.place of 8+4 vertices", nullptr,
                               "body.merge of two rows"};
  std::string nodes;
  double before = 0;
  for (int n = 0; n < 6; n++) {
    nodes += lines[n];
    SpikeBench b(graph_text("def d1 root\n  out 1 body \"body\"\n" + nodes + "  result 1 = " + results[n] + "\n", {}));
    for (int c = 0; c < 3; c++) {
      b.set("d1", 5, number(1), ValueSlot::Kind::Input, c);
    }
    if (n >= 1) {
      b.set("d1", 6, number(0.5), ValueSlot::Kind::Input, 2);
    }
    if (n >= 2) {
      Value path;
      path.rows.append(SnapshotRow{path_id(0), {0, 0, 0, 0}});
      path.rows.append(SnapshotRow{path_id(1), {2.5 * (stations - 1), 0, 0, 0}});
      b.set("d1", 7, path);
      b.set("d1", 8, number(2.5 * (1 - 1e-9)), ValueSlot::Kind::Input, 1);
      b.set("d1", 9, number(3), ValueSlot::Kind::Input, 1);
    }
    const double all = median_ms(rounds, [&] {
      b.cache.clear();
      b.run_ok();
    });
    if (names[n]) {
      const Complex &k = b.body(0);
      const IdMap map;
      Complex out;
      string why;
      const double rename = median_ms(rounds, [&] {
        out = Complex();
        UT_CHECK(proc_spike::rename_body(k, map, out, why));
      });
      printf("  %-30s %8u vertices: made in %8.3f ms, renamed in %8.3f ms (%.2f)\n", names[n], k.verts.live_count(),
             all - before, rename, rename / (all - before));
    }
    before = all;
  }
}

void print_times()
{
  const std::string graph = read_file("fence.graph.txt"), text = read_file(values_name(0));
  printf("reading the texts: %.3f ms\n", median_ms(101, [&] {
           Fence f(graph);
           f.load_values(text);
         }));
  fence_times(10, 51);
  fence_times(1000, 7);
  for (int stations : {10, 1000}) {
    printf("each op, at %d stations\n", stations);
    op_times(stations, stations == 10 ? 101 : 9);
  }
}

/* ---- For people ---- */

void write_obj(const std::string &path, const char *name, const Complex &k)
{
  FILE *f = fopen(path.c_str(), "wb");
  if (!f) {
    fprintf(stderr, "can't write %s\n", path.c_str());
    UT_CHECK(false);
    return;
  }
  fprintf(f, "o %s\n", name);
  std::map<uint32_t, int> number;
  k.verts.for_each_live([&](uint32_t i) {
    const double3 p = k.pos(topo::VertRef(i));
    fprintf(f, "v %.17g %.17g %.17g\n", p[0], p[1], p[2]);
    number.emplace(i, int(number.size()) + 1);
  });
  /* the spike's faces have one loop each */
  k.faces.for_each_live([&](uint32_t i) {
    fprintf(f, "f");
    k.for_each_coedge(k.first_loop(topo::FaceRef(i)),
                      [&](topo::CoedgeRef c) { fprintf(f, " %d", number[k.start_vert(c).i]); });
    fprintf(f, "\n");
  });
  fclose(f);
  printf("%s\n", path.c_str());
}

void write_objs(const std::string &dir)
{
  Fence f;
  for (int i = 0; i < kFrames; i++) {
    f.frame(i);
    write_obj(dir + "/fence_frame" + std::to_string(i + 1) + ".obj", "fence", f.body(0));
  }
  /* the post of rows 1 and 2, which is the whole of this graph */
  std::string text = read_file("fence.graph.txt");
  text = text.substr(text.find("def d2 script"), text.find("def d6 root") - text.find("def d2 script"));
  for (int d = 2; d <= 5; d++) {
    for (const char *before : {"def d", "group d"}) {
      const std::string from = before + std::to_string(d), to = before + std::to_string(d - 1);
      for (size_t at; (at = text.find(from)) != std::string::npos;) {
        text.replace(at, from.size(), to);
      }
    }
  }
  SpikeBench post(graph_text(text + R"(def d5 root
  out 1 body "body"
  node 2 group d4
    1 = value
  result 1 = 2 2
)",
                             {"math.add", "math.mul"}));
  post.set("d2", 12, number(0.1), ValueSlot::Kind::Input, 2);
  post.set("d3", 10, number(0.05), ValueSlot::Kind::Input, 2);
  post.set("d5", 2, number(1.2), ValueSlot::Kind::Input, 1);
  post.run_ok();
  UT_CHECK(good_body(post.body(0), 16, 28, 14, 2));
  write_obj(dir + "/post.obj", "post", post.body(0));
}

void print_hashes()
{
  Fence f;
  printf("graph %s\n", hex(f.graph).c_str());
  const TypeId curve = spike_table().types.curve;
  for (const auto &path : kPaths) {
    Value v;
    v.type = curve;
    for (int i = 0; i < 4; i++) {
      v.rows.append(SnapshotRow{path_id(i), {path[i][0], path[i][1], path[i][2], 0}});
    }
    printf("curve %s\n", hex(snapshot_hash(*f.table->type(curve), v)).c_str());
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    print_hashes();
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return ut_test_end();
  }
  test_frames();
  test_paths();
  test_post_by_hand();
  test_sharing();
  test_change();
  test_any_number();
  test_state_as_text();
  test_order_of_ids();
  test_generator_texts();
  test_large_terrain();
  if (argc == 3 && !strcmp(argv[1], "--obj")) {
    write_objs(argv[2]);
  }
  return ut_test_end();
}
