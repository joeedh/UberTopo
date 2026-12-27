/* The proof of the bridge spike (docs/plans/2026-12-23-bridge-spike.md, section 2): the fence, made in a
 * document and run in three frames, with its path moved by an edit before the second and the third.
 *
 *   Run A  the bridge's program, as it is in memory. It has neither of the two texts.
 *   Run B  the same program written as text and read back. Its state goes through text as well.
 *   Run C  test_proc_run, a program without coredcc, from the files in tests/data/proc.
 *
 * Each of them has its own cache and state, and none sees what another one gave. Afterwards A and B are
 * compared with each other and with the files that C reads, and has to agree with too.
 *
 *   test_dcc_proc_runs            the proof, and that a difference would be found
 *   test_dcc_proc_runs --obj DIR  also writes run A's three fences as OBJ files (z is up)
 *   test_dcc_proc_runs --times    measures; nothing is compared with a limit */

#include "proc_fence.h"
#include "proc_times.h"

#include "ubertopo/proc/run/run.h"

#include <cstring>

using namespace ubertopo;

namespace {

constexpr int kFrames = 3;

struct Frame {
  std::string graph, values;
  /* Hashes: topo::content_hash() of the body, and of the state after the run. */
  std::string body, state;
};
using Frames = std::vector<Frame>;

std::string hex(proc::Hash128 h)
{
  proc::string s;
  proc::append_hash(s, h);
  return str(s);
}

/* ---- the runs ---- */

/* What every run has of its own. */
struct Run {
  proc::OpTable table;
  proc::Cache cache;
  proc::State state;
  proc::RunResult r;

  explicit Run(proc::OpTable t) : table(std::move(t)) {}

  bool evaluate(const proc::Program &program, const proc::Layout &layout, const proc::RunValues &values, Frame &out)
  {
    if (!proc::run(program, table, layout, values, state, cache, proc::RunOptions(), r)) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      UT_CHECK(false);
      return false;
    }
    state = r.state;
    out.body = hex(r.outputs[0].content_hash());
    out.state = hex(proc::hash_state(state));
    return true;
  }
  const topo::Complex<double> &body() const
  {
    return static_cast<const spike::Body &>(*r.outputs[0].object()).k;
  }
};

/* Run A. It gets no text, so it can't use one. */
bool run_a(Run &a, const proc::Program &program, const proc::Layout &layout, const proc::RunValues &values, Frame &out)
{
  return a.evaluate(program, layout, values, out);
}

/* Run B. It gets nothing but text. */
bool run_b(Run &b, const std::string &graph, const std::string &values, Frame &out)
{
  proc::Program program;
  proc::Layout layout;
  proc::RunValues run_values;
  proc::Error error;
  if (!proc::read_graph(graph, b.table, proc::Limits(), program, layout, error) ||
      !proc::read_values(values, program, b.table, layout, proc::hash_graph_text(graph), proc::Limits(), run_values, error))
  {
    fprintf(stderr, "%s\n", error.describe().c_str());
    UT_CHECK(false);
    return false;
  }
  /* what it has read, written once more */
  const proc::GraphText again = proc::write_graph(program, b.table, layout);
  out.graph = str(again.text);
  out.values = str(proc::write_values(program, b.table, layout, run_values, again.hash));
  if (!b.evaluate(program, layout, run_values, out)) {
    return false;
  }
  const std::string saved = str(proc::write_state(b.table, b.state));
  b.state = proc::State();
  UT_CHECK(proc::read_state(saved, b.table, proc::Limits(), b.state, error));
  return true;
}

struct Proof {
  Frames a, b;
  /* Also what each run gave besides the body's content: its ids' levels and pairs. */
  bool same_value = true;
};

/* A and B over three frames. @p change edits the document before frame @p at. @p show gets A's fences. */
Proof prove(FenceDoc &d, int at = 0, const std::function<void(FenceDoc &)> &change = {},
            const std::function<void(int, const topo::Complex<double> &)> &show = {})
{
  Proof out;
  Run a(d.table), b(d.table);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  bridge.check_stamps();
  for (int i = 1; i <= kFrames; i++) {
    d.before_frame(i);
    if (i == at) {
      change(d);
    }
    if (!bridge.translate(d.root.h)) {
      fprintf(stderr, "%s\n", bridge.error().describe().c_str());
      UT_CHECK(false);
      return out;
    }
    const dcc::ProcGraph &g = bridge.graph();
    Frame fa, fb;
    if (!run_a(a, g.program, g.layout, g.values, fa)) {
      return out;
    }
    const proc::GraphText text = proc::write_graph(g.program, d.table, g.layout);
    if (!run_b(b, str(text.text), str(proc::write_values(g.program, d.table, g.layout, g.values, text.hash)), fb)) {
      return out;
    }
    /* the bridge's own texts, which neither run had */
    fa.graph = str(g.graph.text);
    fa.values = str(g.run);
    out.same_value = out.same_value && a.r.outputs[0].hash() == b.r.outputs[0].hash();
    if (show) {
      show(i, a.body());
    }
    out.a.push_back(std::move(fa));
    out.b.push_back(std::move(fb));
  }
  return out;
}

/* ---- the comparison ---- */

std::string read_file(const std::string &name)
{
  std::string out;
  FILE *f = fopen((std::string(UT_PROC_DATA_DIR) + "/" + name).c_str(), "rb");
  UT_CHECK(f != nullptr);
  char buffer[4096];
  for (size_t n; f && (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
    out.append(buffer, n);
  }
  if (f) {
    fclose(f);
  }
  return out;
}

/* What run C reads, and what it has to give. */
Frames read_files()
{
  Frames out(kFrames);
  const std::string hashes = read_file("fence.expected.txt");
  auto hash_of = [&](const std::string &what) {
    const size_t start = hashes.find(what + " ");
    UT_CHECK(start != std::string::npos);
    return start == std::string::npos ? "" : hashes.substr(start + what.size() + 1, 32);
  };
  for (int i = 1; i <= kFrames; i++) {
    const std::string frame = "frame " + std::to_string(i);
    out[size_t(i - 1)] = Frame{read_file("fence.graph.txt"), read_file("fence.frame" + std::to_string(i) + ".values.txt"),
                               hash_of(frame + " body"), hash_of(frame + " state")};
  }
  return out;
}

/* The lines that differ, as "graph 3: got | want" for line 3. */
std::string text_difference(const char *name, const std::string &got, const std::string &want)
{
  std::string out;
  size_t g = 0, w = 0;
  for (int line = 1; g < got.size() || w < want.size(); line++) {
    const auto next = [](const std::string &text, size_t &from) {
      const size_t end = from < text.size() ? text.find('\n', from) : std::string::npos;
      const std::string s = from < text.size() ? text.substr(from, end - from) : "(the end)";
      from = end == std::string::npos ? text.size() : end + 1;
      return s;
    };
    const std::string a = next(got, g), b = next(want, w);
    if (a != b) {
      out += std::string(name) + " " + std::to_string(line) + ": " + a + " | " + b + "\n";
    }
  }
  /* bytes that aren't in a line of their own, such as a missing last newline */
  return out.empty() && got != want ? std::string(name) + ": the ends differ\n" : out;
}

/* What differs, frame by frame. The graph hash in the values texts follows from the graph, so `graph` in
 * a values text says no more than that the graph differs. */
std::vector<std::string> differences(const Frames &got, const Frames &want)
{
  std::vector<std::string> out;
  for (size_t i = 0; i < want.size(); i++) {
    std::string d = got.size() <= i ? "not there\n" : "";
    if (d.empty()) {
      d = text_difference("graph", got[i].graph, want[i].graph) + text_difference("values", got[i].values, want[i].values);
      d += got[i].body == want[i].body ? "" : "body\n";
      d += got[i].state == want[i].state ? "" : "state\n";
    }
    out.push_back(d);
  }
  return out;
}

bool agree(const char *what, const Frames &got, const Frames &want)
{
  bool same = got.size() == size_t(kFrames);
  const std::vector<std::string> all = differences(got, want);
  for (size_t i = 0; i < all.size(); i++) {
    if (!all[i].empty()) {
      fprintf(stderr, "%s, frame %d:\n%s", what, int(i + 1), all[i].c_str());
      same = false;
    }
  }
  return same;
}

/* ---- the tests ---- */

void write_obj(const std::string &path, const topo::Complex<double> &k)
{
  FILE *f = fopen(path.c_str(), "wb");
  UT_CHECK(f != nullptr);
  if (!f) {
    return;
  }
  std::map<uint32_t, int> number;
  k.verts.for_each_live([&](uint32_t i) {
    const Point p = k.pos(topo::VertRef(i));
    fprintf(f, "v %.17g %.17g %.17g\n", p[0], p[1], p[2]);
    number.emplace(i, int(number.size()) + 1);
  });
  k.faces.for_each_live([&](uint32_t i) { /* the spike's faces have one loop each */
    fprintf(f, "f");
    k.for_each_coedge(k.first_loop(topo::FaceRef(i)),
                      [&](topo::CoedgeRef c) { fprintf(f, " %d", number[k.start_vert(c).i]); });
    fprintf(f, "\n");
  });
  fclose(f);
  printf("%s\n", path.c_str());
}

void test_runs(const char *obj_dir)
{
  FenceDoc d;
  const Proof p = prove(d, 0, {}, [&](int frame, const topo::Complex<double> &k) {
    if (obj_dir) {
      write_obj(std::string(obj_dir) + "/fence_a_frame" + std::to_string(frame) + ".obj", k);
    }
  });
  UT_CHECK(agree("A against B", p.a, p.b) && p.same_value);
  const Frames files = read_files();
  UT_CHECK(agree("A against the files of C", p.a, files));
  UT_CHECK(agree("B against the files of C", p.b, files));
  /* three different fences: nothing is compared with itself */
  UT_CHECK(p.a[0].body != p.a[1].body && p.a[1].body != p.a[2].body && p.a[0].body != p.a[2].body);
  UT_CHECK(p.a[0].state != p.a[1].state && p.a[1].state != p.a[2].state);
  for (size_t i = 0; i < p.a.size(); i++) {
    printf("frame %d: body %s, state %s\n", int(i + 1), p.a[i].body.c_str(), p.a[i].state.c_str());
  }
}

/* The fence made in other orders. */
void test_orders()
{
  const Frames files = read_files();
  for (uint64_t seed = 1; seed <= 10; seed++) {
    FenceDoc d(seed);
    const Text t = d.good(d.root.h);
    UT_CHECK(t.graph == files[0].graph && t.run == files[0].values);
  }
}

/* The table with another version of one op. */
proc::OpTable with_version(const proc::OpTable &from, const char *name, uint32_t version)
{
  proc::OpTable out;
  proc::string why;
  for (int t = out.type_count(); t < from.type_count(); t++) {
    UT_CHECK(out.add_type(*from.type(t), why) == t);
  }
  for (int i = 0; i < from.op_count(); i++) {
    proc::OpDef op = *from.op(i);
    if (op.role == proc::OpRole::FeedbackWrite) {
      continue; /* comes with its read */
    }
    if (op.role == proc::OpRole::FeedbackRead) {
      UT_CHECK(out.add_feedback(op.inputs[0].type, why) >= 0);
      continue;
    }
    if (proc::view(op.name) == name) {
      op.version = version;
    }
    UT_CHECK(out.add_op(op, why) >= 0);
  }
  return out;
}

/* A difference in the document shows, in A and in B, exactly where it has to. */
void test_differences()
{
  const Frames files = read_files();
  auto expect = [&](const char *what, const Proof &p, const std::vector<std::string> &want) {
    UT_CHECK(agree(what, p.a, p.b) && p.same_value); /* they still agree with each other */
    for (const Frames *run : {&p.a, &p.b}) {
      const std::vector<std::string> got = differences(*run, files);
      if (got != want) {
        for (size_t i = 0; i < got.size(); i++) {
          fprintf(stderr, "%s, frame %d:\n%swanted:\n%s", what, int(i + 1), got[i].c_str(), i < want.size() ? want[i].c_str() : "");
        }
      }
      UT_CHECK(got == want);
    }
    printf("found: %s\n", what);
  };

  { /* one number */
    FenceDoc d;
    const std::string line = "values 9: value d6/35.distance 0.25 | value d6/35.distance 0.2\n";
    expect("a number", prove(d, 1, [](FenceDoc &f) {
             UT_CHECK(ok(f.root.def->setLiteral(cd::NodeId{35}, "distance", number(0.25))));
           }),
           {line + "body\n", line + "body\n", line + "body\n"});
  }
  { /* one point of the path in frame 2. Frame 3 has the right path again, and still the wrong state. */
    FenceDoc d;
    Proof p = prove(d, 2, [](FenceDoc &f) { UT_CHECK(f.move_point(f.path, 3, {24, 5.5, 0})); });
    const std::vector<std::string> got = differences(p.a, files);
    UT_CHECK(got.size() == 3 && got[0].empty() && got[2] == "body\nstate\n");
    UT_CHECK(got[1].find("values 12: curve d6/10.block ") == 0 &&
             got[1].find("values 15:   point 0000000000000fce0000000000000003 24 5.5 0 | "
                         "  point 0000000000000fce0000000000000003 24 5 0\nbody\nstate\n") != std::string::npos);
    expect("a point of the path in one frame", p, got);
  }
  { /* one link: the third row's posts come from node 34, without what node 35 adds on top */
    FenceDoc d;
    Proof p = prove(d, 1, [](FenceDoc &f) {
      UT_CHECK(ok(f.root.def->unlink(link_into(f.root, 43, "body"))) &&
               ok(f.root.def->link({cd::NodeId{34}, key(3)}, {cd::NodeId{43}, "body"}).status()));
    });
    const std::vector<std::string> got = differences(p.a, files);
    for (const std::string &frame : got) {
      UT_CHECK(frame.find("graph 107:     body = 34 3 |     body = 35 body\nvalues 2: graph ") == 0);
      UT_CHECK(frame.size() > 6 && frame.substr(frame.size() - 6) == "\nbody\n");
    }
    expect("a link", p, got);
  }
  { /* one op version: the op still does the same, so only the texts differ */
    const proc::OpTable newer = with_version(spike_ops_table(), "body.extrude", 2);
    FenceDoc d{SpikeDoc::Table{newer}};
    Proof p = prove(d);
    const std::vector<std::string> got = differences(p.a, files);
    for (size_t i = 0; i < got.size(); i++) {
      UT_CHECK(got[i].find("graph 3: op body.extrude 2 | op body.extrude 1\nvalues 2: graph ") == 0);
      UT_CHECK(p.a[i].body == files[i].body && p.a[i].state == files[i].state);
    }
    expect("an op version", p, got);

    /* and neither side takes the other's text */
    proc::Program program;
    proc::Layout layout;
    proc::Error error;
    UT_CHECK(!proc::read_graph(files[0].graph, newer, proc::Limits(), program, layout, error));
    UT_CHECK(error.code == proc::ErrorCode::OpVersion);
    UT_CHECK(!proc::read_graph(p.a[0].graph, spike_ops_table(), proc::Limits(), program, layout, error));
    UT_CHECK(error.code == proc::ErrorCode::OpVersion);
    printf("  %s\n", error.describe().c_str());
  }
}

/* ---- by hand ---- */

/* Translating, reading and evaluating a fence with this many stations, as run A does. */
void fence_times(int stations, int rounds)
{
  printf("the fence with %d stations\n", stations);
  FenceDoc d;
  const cd::BlockId path = d.add_path("straight", make_path({{0, 0, 0}, {2.5 * (stations - 1), 0, 0}}, {{1, 2}}));
  UT_CHECK(ok(d.root.def->setParam(cd::NodeId{10}, "block", d.path_pointer(path))));
  /* a little less than 2.5, so that no rounding costs a step */
  UT_CHECK(ok(d.root.def->setInterfaceDefault(2, number(2.5 * (1 - 1e-9)))));

  bridge_times(
      d, d.root.h, 101, [&](int i) { UT_CHECK(ok(d.root.def->setLiteral(cd::NodeId{35}, "distance", number(i % 2 ? 0.2 : 0.21)))); },
      [&](int i) {
        const Graph post = d.author.graph("post_width");
        UT_CHECK(ok(post.def->setParam(cd::NodeId{10}, dcc::kProcScriptText,
                                       cd::PropValue::ofString(i % 2 ? "width = height * 0.1 + 0.05;" : "width = height * 0.2;"))));
      });

  Run a(d.table);
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  Frame out;
  auto run = [&] {
    const dcc::ProcGraph &g = bridge.graph();
    if (!proc::run(g.program, a.table, g.layout, g.values, a.state, a.cache, proc::RunOptions(), a.r)) {
      fprintf(stderr, "%s\n", a.r.error.describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
    a.state = a.r.state;
  };
  UT_CHECK(bridge.translate(d.root.h));
  line("evaluate, the first time", median_ms(rounds, [&](int) {
         a.cache.clear();
         a.state = proc::State();
       }, run));
  UT_CHECK(a.body().faces.live_count() == uint32_t(stations * 46));
  run(); /* the state has settled */
  line("evaluate, nothing changed", median_ms(rounds, run));
  line("evaluate, after a change of the third row", median_ms(rounds, [&](int i) {
         UT_CHECK(ok(d.root.def->setLiteral(cd::NodeId{35}, "distance", number(0.3 + 0.001 * i))) && bridge.translate(d.root.h));
       }, run));
  line("evaluate, after a change of the height", median_ms(rounds, [&](int i) {
         UT_CHECK(ok(d.root.def->setInterfaceDefault(1, number(1.3 + 0.001 * i))) && bridge.translate(d.root.h));
       }, run));
  line("evaluate, after the end of the path moved", median_ms(rounds, [&](int i) {
         UT_CHECK(d.move_point(path, 2, {2.5 * (stations - 1), 0.001 * (i + 1), 0}) && bridge.translate(d.root.h));
       }, run));
}

/* Every translation hashes the blocks that the graph points to. */
void hash_times()
{
  printf("content_hash of a path\n");
  for (int vertices : {4, 1000, 100000}) {
    std::vector<Point> points;
    std::vector<Wire> wires;
    for (int i = 0; i < vertices; i++) {
      points.push_back({double(i), 0, 0});
      if (i > 0) {
        wires.push_back({uint64_t(i), uint64_t(i) + 1});
      }
    }
    const Path k = make_path(points, wires);
    line((std::to_string(vertices) + " vertices").c_str(),
         median_ms(vertices > 1000 ? 11 : 101, [&] { UT_CHECK(!(topo::content_hash(k) == proc::Hash128())); }));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    fence_times(10, 21);
    fence_times(1000, 5);
    hash_times();
    return ut_test_end();
  }
  test_runs(argc == 3 && !strcmp(argv[1], "--obj") ? argv[2] : nullptr);
  test_orders();
  test_differences();
  return ut_test_end();
}
