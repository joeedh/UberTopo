/* The proof graph of plan 3 (docs/plans/2026-12-23-evaluator-core/proof.md), the openings of a facade, made in a
 * document, translated and run. test_proc_facade runs the same graph from tests/data/proc/facade.*, without
 * coredcc, and has to agree with the same hashes.
 *
 *   test_dcc_proc_facade              the proof, and the edits of a document
 *   test_dcc_proc_facade --write DIR  writes facade.graph.txt, facade.values.txt and facade.expected.txt
 *   test_dcc_proc_facade --times      measures; nothing is compared with a limit */

#include "proc_facade.h"
#include "proc_list_edits.h"
#include "proc_spike_dcc.h"
#include "proc_times.h"

#include "ubertopo/proc/run.h"

#include <cstring>

using namespace ubertopo;
namespace test = ubertopo::test;

namespace {

constexpr const char *kWalls = "nodes[#101].params.items";

/* Runs a graph with a cache of its own. */
struct Runner {
  const proc::OpTable &table;
  proc::RunOptions options;
  proc::Cache cache;
  proc::State state;
  proc::RunResult r;

  explicit Runner(const proc::OpTable &t) : table(t) {}

  bool run(const proc::Program &program, const proc::Layout &layout, const proc::RunValues &values)
  {
    if (!proc::run(program, table, layout, values, state, cache, options, r)) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      return false;
    }
    state = r.state;
    return true;
  }
  /* What the bridge has in memory. */
  bool run(const dcc::ProcGraph &g)
  {
    return run(g.program, g.layout, g.values);
  }
  /* The same from its two texts. */
  bool run_texts(const dcc::ProcGraph &g)
  {
    proc::Program program;
    proc::Layout layout;
    proc::RunValues values;
    proc::Error error;
    if (!proc::read_graph(proc::view(g.graph.text), table, proc::Limits(), program, layout, error) ||
        !proc::read_values(proc::view(g.run), program, table, layout, g.graph.hash, proc::Limits(), values, error))
    {
      fprintf(stderr, "%s\n", error.describe().c_str());
      return false;
    }
    return run(program, layout, values);
  }
};

/* What test_proc_facade gets, and what it has to give. */
struct Files {
  std::string graph, values, expected;
};
Files read_files()
{
  return {test::read_file("facade.graph.txt"), test::read_file("facade.values.txt"), test::read_file("facade.expected.txt")};
}

/* The document's graph with both levels, run from memory and from text. The level of the document is 1
 * before and after. */
Files prove(FacadeDoc &d, proc::RunTier tier)
{
  Files out;
  KeptBridge k(d);
  Runner a(d.table), b(d.table);
  a.options.tier = b.options.tier = tier;
  for (int level : {1, 0}) {
    d.set_level(level);
    UT_CHECK(k.translate(d.root.h) && k.good && k.b.warnings().size() == 0);
    UT_CHECK(a.run(k.b.graph()) && b.run_texts(k.b.graph()));
    if (level == 1) {
      out.graph = str(k.b.graph().graph.text);
      out.values = str(k.b.graph().run);
      test::check_openings(a.r);
    }
    else {
      UT_CHECK(str(k.b.graph().graph.text) == out.graph);
      test::check_walls(a.r);
      UT_CHECK(a.r.stats.runs_of[d.table.find_op("random.pick")] == 0);
    }
    const std::string hashes = test::facade_hashes(a.r, level);
    UT_CHECK(same(test::facade_hashes(b.r, level), hashes));
    out.expected += hashes;
  }
  d.set_level(1);
  return out;
}

void test_files()
{
  const Files files = read_files();
  for (proc::RunTier tier : {proc::RunTier::Fast, proc::RunTier::Strict}) {
    FacadeDoc d;
    const Files got = prove(d, tier);
    UT_CHECK(same(got.graph, files.graph) && same(got.values, files.values) && same(got.expected, files.expected));
  }
}

/* The facade made in other orders, and from a saved document. */
void test_orders_and_files()
{
  const Files files = read_files();
  for (uint64_t seed = 1; seed <= 10; seed++) {
    FacadeDoc d(plan_walls(), seed);
    const Text t = d.good(d.root.h);
    UT_CHECK(t.graph == files.graph && t.run == files.values);
  }
  FacadeDoc d;
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.lib);
  UT_CHECK(ok(file.status()));
  Doc e(test::make_facade_table(), dcc::ProcSnapshots(), FacadeDoc::register_types);
  UT_CHECK(ok(cd::loadLibrary(e.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
  const Text t = e.good(e.named("root").h);
  UT_CHECK(same(t.graph, files.graph) && same(t.run, files.values));
}

/* A wall inserted before the first one by core.list.insert, and given its key and its values. The bridge
 * reads no graph again and makes no text of one: it collects the values of the facade and of the two graphs that
 * contain it, `floor` and the root. The other walls' openings stay as they are. */
void test_insert()
{
  FacadeDoc d;
  const Graph facade = d.author.graph("facade");
  KeptBridge k(d);
  Runner a(d.table);
  UT_CHECK(k.translate(d.root.h) && k.good && a.run(k.b.graph()));
  const std::string graph = str(k.b.graph().graph.text), values = str(k.b.graph().run);
  std::vector<std::map<proc::PersistentId, std::string>> before;
  for (int i = 0; i < kFacades; i++) {
    before.push_back(test::windows_by_id(test::records_of(a.r, i)));
  }
  const auto check = [&](int openings) {
    UT_CHECK(k.did_only(d.root.h, 0, 0, 3) && k.good && a.run(k.b.graph()));
    UT_CHECK(str(k.b.graph().graph.text) == graph);
    for (int i = 0; i < kFacades; i++) {
      const proc::Collection &records = test::records_of(a.r, i);
      UT_CHECK(records.size() == openings && test::keeps_windows(before[i], test::windows_by_id(records)));
    }
  };

  /* the new entry has the key 0, the first use and no storeys */
  UT_CHECK(edit_list(d, facade, kWalls, cd::kListInsertCommand,
                     {{"index", cd::PropValue::ofInt(0)}, {"from", cd::PropValue::ofInt(-1)}}));
  check(7);
  const std::string entry = std::string(kWalls) + "[0].";
  const Doc::Arg fields[] = {{"key", cd::PropValue::ofInt(9)},
                             {"use", cd::PropValue::ofString("street")},
                             {"width", number(7.5)},
                             {"storeys", cd::PropValue::ofInt(2)}};
  int edits = 1;
  for (const Doc::Arg &f : fields) {
    UT_CHECK(set_value(d, facade, entry + f.name, f.value));
    edits++;
  }
  check(11); /* 2 bays with 2 storeys */
  const std::string changed = str(k.b.graph().run);

  /* back, and forth again */
  while (d.history.canUndo()) {
    UT_CHECK(d.undo());
    edits--;
  }
  UT_CHECK(edits == 0);
  UT_CHECK(k.translate(d.root.h) && k.good && a.run(k.b.graph()) && str(k.b.graph().run) == values);
  UT_CHECK(a.r.stats.op_runs == 0); /* the cache still has the first run */
  test::check_openings(a.r);
  while (d.history.canRedo()) {
    UT_CHECK(redo_inside(d, facade));
  }
  UT_CHECK(k.translate(d.root.h) && k.good && a.run(k.b.graph()) && str(k.b.graph().run) == changed);
  UT_CHECK(a.r.stats.op_runs == 0 && test::records_of(a.r, 0).size() == 11);
}

/* ---- by hand ---- */

void write_file(const std::string &path, const std::string &text)
{
  FILE *f = fopen(path.c_str(), "wb");
  UT_CHECK(f != nullptr);
  if (f) {
    fwrite(text.data(), 1, text.size(), f);
    fclose(f);
  }
}
void write_files(const std::string &dir)
{
  FacadeDoc d;
  const Files files = prove(d, proc::RunTier::Fast);
  write_file(dir + "/facade.graph.txt", files.graph);
  write_file(dir + "/facade.values.txt", files.values);
  write_file(dir + "/facade.expected.txt", files.expected);
}

void times(int count, int rounds)
{
  std::vector<Wall> walls;
  const std::vector<Wall> plan = plan_walls();
  for (int i = 0; i < count; i++) {
    walls.push_back(plan[size_t(i % 4)]);
    walls.back().key = i + 1;
  }
  printf("%d walls\n", count);
  FacadeDoc d(walls);
  const Graph facade = d.author.graph("facade");
  bridge_times(
      d, d.root.h, rounds,
      [&](int i) { UT_CHECK(ok(facade.def->setLiteral(cd::NodeId{105}, key(3), number(i % 2 ? 0.5 : 0.25)))); },
      [&](int i) { UT_CHECK(ok(facade.def->setParam(cd::NodeId{107}, "name", text_value(i % 2 ? "window" : "kind")))); });

  /* what an author waits for after a change of one number: the translation and the run */
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  Runner a(d.table);
  const auto whole_way = [&] { UT_CHECK(bridge.translate(d.root.h) && a.run(bridge.graph())); };
  whole_way();
  int n = 0;
  line("translate and run, a wall's width changed", median_ms(rounds, [&](int) {
         UT_CHECK(set_value(d, facade, std::string(kWalls) + "[0].width", number(13 + 1e-3 * ++n)));
       }, whole_way));
  line("translate and run, nothing changed", median_ms(rounds, whole_way));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_files(argv[2]);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    times(4, 101);
    times(1000, 11);
    return ut_test_end();
  }
  test_files();
  test_orders_and_files();
  test_insert();
  return ut_test_end();
}
