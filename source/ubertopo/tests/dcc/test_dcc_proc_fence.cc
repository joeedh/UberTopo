/* The spike's fence (tests/data/proc) as coredcc graphs: the bridge gives the same bytes as the files,
 * and a change of a value translates nothing and runs only what depends on it (question 4 of plan
 * 2026-12-23-bridge-spike, section 5). */

#include "proc_graph_from_text.h"

#include "ubertopo/proc/run/run.h"

using namespace ubertopo;

namespace {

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

struct Fence {
  SpikeDoc d{number_table()};
  std::string text = read_file("fence.graph.txt");
  std::string values = read_file("fence.frame1.values.txt");
  TextGraphs t = graphs_from_text(d, text);
  cd::BlockId path = d.add_path("path", fence_path());
  Fence()
  {
    set_values(d, t, values, proc::hash_graph_text(text), path);
  }
};

void test_same_bytes()
{
  Fence f;
  KeptBridge k(f.d);
  UT_CHECK(k.did_only(f.t.root().h, 6, 6, 6, 1));
  if (!k.good) {
    fprintf(stderr, "%s", k.got.c_str());
    exit(1);
  }
  UT_CHECK(same(str(k.b.graph().graph.text), f.text));
  UT_CHECK(same(str(k.b.graph().run), f.values));
}

/* Runs what the bridge gives. The state stays that of the start, so that only a change of a value makes
 * an op run again. */
struct Runner {
  proc::State state;
  proc::Cache cache;
  proc::RunResult r;

  std::map<std::string, int64_t> run(const proc::OpTable &table, const dcc::ProcGraph &g)
  {
    if (!proc::run(g.program, table, g.layout, g.values, state, cache, proc::RunOptions(), r)) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      UT_CHECK(false);
    }
    std::map<std::string, int64_t> runs;
    for (int i = 0; i < int(r.stats.runs_of.size()); i++) {
      if (r.stats.runs_of[i] > 0) {
        runs[str(table.op(i)->name)] = r.stats.runs_of[i];
      }
    }
    return runs;
  }
};

void test_changes_of_values()
{
  Fence f;
  KeptBridge k(f.d);
  UT_CHECK(k.did_only(f.t.root().h, 6, 6, 6, 1) && k.good);
  Runner runner;
  runner.run(f.d.table, k.b.graph());
  std::string text = str(k.b.graph().graph.text);

  using Runs = std::map<std::string, int64_t>;
  auto change = [&](const char *what, const Runs &expected, auto &&set) {
    bool only_these = true, results = true;
    proc::Hash128 before = runner.r.outputs[0].content_hash();
    for (int i = 0; i < 100; i++) {
      set(1.003 + 0.01 * i); /* none of them has been used before: the cache would have its results */
      UT_CHECK(k.did_only(f.t.root().h, 0, 0, 1) && k.did.programs_checked == 0 && k.good);
      only_these = runner.run(f.d.table, k.b.graph()) == expected && only_these;
      const proc::Hash128 now = runner.r.outputs[0].content_hash();
      results = results && !(now == before);
      before = now;
    }
    UT_CHECK(only_these && results && str(k.b.graph().graph.text) == text);
    printf("100 changes of %s: nothing translated; ops run each time:", what);
    for (const auto &[op, n] : expected) {
      printf(" %s %d", op.c_str(), int(n));
    }
    printf("\n");
  };
  /* node 35 feeds the place 43, and that the merge 52 */
  change("the literal d6/35.distance", Runs{{"body.extrude", 1}, {"body.merge", 1}, {"body.place", 1}}, [&](double v) {
    UT_CHECK(ok(f.t.root().def->setLiteral(cd::NodeId{35}, "distance", number(v))));
  });
  /* one of the two equal posts, 31 and 32, runs: the script's two ops, the box and two extrusions */
  change("the root input height",
         Runs{{"body.box", 1}, {"body.extrude", 2}, {"body.merge", 2}, {"body.place", 2}, {"math.add", 1}, {"math.mul", 1}},
         [&](double v) { UT_CHECK(ok(f.t.root().def->setInterfaceDefault(1, number(v)))); });

  /* The spike's ops have no number that is a parameter, so one that has feeds the distance. */
  cd::GraphDef &root = *f.t.root().def;
  UT_CHECK(ok(root.insertNode(node_state(36, "proc.num.scale"))) &&
           ok(root.setLiteral(cd::NodeId{36}, "x", number(2))) &&
           ok(root.link({cd::NodeId{36}, "y"}, {cd::NodeId{35}, "distance"}).status()));
  UT_CHECK(k.did_only(f.t.root().h, 1, 1, 1) && k.good);
  runner.run(f.d.table, k.b.graph());
  text = str(k.b.graph().graph.text);
  change("the parameter d6/36.factor",
         Runs{{"body.extrude", 1}, {"body.merge", 1}, {"body.place", 1}, {"num.scale", 1}},
         [&](double v) { UT_CHECK(ok(root.setParam(cd::NodeId{36}, "factor", number(v)))); });
}

} // namespace

int main()
{
  test_same_bytes();
  test_changes_of_values();
  return ut_test_end();
}
