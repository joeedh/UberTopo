/* The proof graph of the bridge spike, a fence, from the texts in data/proc and without coredcc
 * (docs/plans/2026-12-23-bridge-spike.md, section 2): run C of the three runs that have to agree.
 *
 *   test_proc_run                compares three frames with data/proc/fence.expected.txt, and checks them
 *   test_proc_run --obj DIR      also writes each frame's fence, and one post, as OBJ files (z is up)
 *   test_proc_run --hashes       prints the hashes that the files have to name, after an edit
 *   test_proc_run --times        measures; nothing is compared with a limit */

#include "support/proc/spike_bench.h"

#include <chrono>
#include <cstring>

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

  /* the same without a cache */
  Fence g;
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
  test_frames();
  test_paths();
  test_post_by_hand();
  test_sharing();
  test_change();
  test_any_number();
  test_state_as_text();
  if (argc == 3 && !strcmp(argv[1], "--obj")) {
    write_objs(argv[2]);
  }
  return ut_test_end();
}
