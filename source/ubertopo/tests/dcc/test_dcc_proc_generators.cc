/* Generators G2 (barriers and power lines) and G3 (terrain with a road) as graphs in a document
 * (docs/plans/2026-12-23-bridge-spike.md, section 2). Their ops have no functions yet. The graphs are
 * translated, checked, written and read back, and have to give the texts in tests/data/proc in every order
 * in which they can be made.
 *
 *   test_dcc_proc_generators               the test
 *   test_dcc_proc_generators --write DIR   writes the four texts to DIR, and the values of G3 with a terrain
 *                                          of 1,000 x 1,000 samples (test_dcc_proc_grids, test_proc_run)
 *   test_dcc_proc_generators --count       what the graphs are made of
 *   test_dcc_proc_generators --times       measures; nothing is compared with a limit */

#include "proc_generators.h"
#include "proc_times.h"

#include "ubertopo/proc/run.h"

#include <cstring>

using namespace ubertopo;

namespace {

struct Generator {
  const char *file;
  Recipe (*recipe)();
  /* Points the root's parameters to their blocks. */
  void (*give)(GeneratorDoc &, const Graph &);
  /* The first op of a run that has no function, and where it is. */
  const char *error;
  /* The root's body.finish, and two bodies that it could take. */
  int64_t finish, bodies[2];
};
const Generator kGenerators[] = {
    {"g2", g2_recipe, [](GeneratorDoc &d, const Graph &g) { d.give_path(g, 10); }, "power_line/10 (instance 10): op doc.path has no function", 50, {30, 31}},
    {"g3", g3_recipe, [](GeneratorDoc &d, const Graph &g) { d.give_samples(g, 10); }, "road/10 (instance 10): op terrain.grid has no function", 60, {11, 41}},
};

std::string path_of_text(const std::string &dir, const char *file, const char *part)
{
  return dir + "/" + file + "." + part + ".txt";
}
std::string read_file(const std::string &path)
{
  std::string out;
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) {
    fprintf(stderr, "no file %s\n", path.c_str());
    UT_CHECK(false);
    return out;
  }
  char buffer[4096];
  for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
    out.append(buffer, n);
  }
  fclose(f);
  return out;
}

Text make(GeneratorDoc &d, const Generator &g, uint64_t seed = 0)
{
  const Recipe recipe = g.recipe();
  Author author(d, recipe);
  const Graph root = author.build(seed);
  g.give(d, root);
  return d.good(root.h);
}

void test_texts(const Generator &g)
{
  GeneratorDoc d;
  const Text t = make(d, g);
  UT_CHECK(t.warnings.empty());
  UT_CHECK(same(t.graph, read_file(path_of_text(UT_PROC_DATA_DIR, g.file, "graph"))));
  UT_CHECK(same(t.run, read_file(path_of_text(UT_PROC_DATA_DIR, g.file, "values"))));

  /* read back and written once more */
  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  proc::Error error;
  UT_CHECK(proc::read_graph(t.graph, d.table, proc::Limits(), program, layout, error));
  UT_CHECK(proc::read_values(t.run, program, d.table, layout, proc::hash_graph_text(t.graph), proc::Limits(), values, error));
  const proc::GraphText again = proc::write_graph(program, d.table, layout);
  UT_CHECK(same(str(again.text), t.graph));
  UT_CHECK(same(str(proc::write_values(program, d.table, layout, values, again.hash)), t.run));

  /* the bridge that keeps definitions says the same */
  dcc::ProcBridge bridge(d.lib, d.table, d.snapshots);
  bridge.check_stamps();
  UT_CHECK(bridge.translate(d.named(g.recipe().root.c_str()).h));
  UT_CHECK(str(bridge.graph().graph.text) == t.graph && str(bridge.graph().run) == t.run);

  /* a run stops at the first op without a function and names it */
  proc::Cache cache;
  proc::RunResult result;
  UT_CHECK(!proc::run(t.all.program, d.table, t.all.layout, t.all.values, proc::State(), cache, proc::RunOptions(), result));
  const std::string says = str(result.error.describe());
  UT_CHECK(result.error.code == proc::ErrorCode::NoFunction);
  if (says != g.error) {
    fprintf(stderr, "%s\n", says.c_str());
  }
  UT_CHECK(says == g.error);
}

void test_orders(const Generator &g, const Text &want)
{
  for (uint64_t seed = 1; seed <= 12; seed++) {
    GeneratorDoc d;
    const Text t = make(d, g, seed);
    UT_CHECK(t.graph == want.graph && t.run == want.run);
  }
}

/* Every edit as a command, all of them undone and done again, and the document saved and loaded. */
void test_undo_and_files(const Generator &g, const Text &want)
{
  GeneratorDoc d;
  const Recipe recipe = g.recipe();
  Author author(d, recipe);
  const Graph root = author.build(77, true);
  for (int i = 0; i < author.commands; i++) {
    UT_CHECK(d.undo());
  }
  UT_CHECK(root.def->node(cd::NodeId{10}) == nullptr);
  for (int i = 0; i < author.commands; i++) {
    UT_CHECK(d.redo());
  }
  g.give(d, root);
  Text t = d.good(root.h);
  UT_CHECK(t.graph == want.graph && t.run == want.run);

  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.lib);
  UT_CHECK(ok(file.status()));
  GeneratorDoc e;
  UT_CHECK(ok(cd::loadLibrary(e.ctx, std::span<const uint8_t>(file->data(), file->size())).status()));
  t = e.good(e.named(recipe.root.c_str()).h);
  UT_CHECK(same(t.graph, want.graph) && same(t.run, want.run));
}

/* One sample changes one line of the values and the grid's hash. */
void test_samples()
{
  GeneratorDoc d;
  const Recipe recipe = g3_recipe();
  Author author(d, recipe);
  const Graph root = author.build();
  gen::HeightGrid &grid = heights_of(d, d.give_samples(root, 10));
  const Text first = d.good(root.h);
  grid.heights[12] += 0.5;
  grid.changed();
  const Text second = d.good(root.h);
  UT_CHECK(second.graph == first.graph && second.run != first.run);
  const auto split = [](const std::string &text) {
    std::vector<std::string> out;
    for (size_t at = 0, end; (end = text.find('\n', at)) != std::string::npos; at = end + 1) {
      out.push_back(text.substr(at, end - at));
    }
    return out;
  };
  const std::vector<std::string> a = split(first.run), b = split(second.run);
  int changed = 0;
  UT_CHECK(a.size() == b.size());
  for (size_t i = 0; i < a.size() && i < b.size(); i++) {
    changed += a[i] != b[i];
  }
  UT_CHECK(changed == 2);
}

/* Names that the op table takes and coredcc doesn't. The road's segments want one of them. */
void test_names()
{
  for (const char *name : {"length", "active"}) {
    GeneratorDoc d;
    proc::OpTable more = gen::make_table();
    proc::string why;
    UT_CHECK(more.add_op(ubertopo::test::make_op("test.named", 1, {ubertopo::test::input(name, proc::kFloat)}, {{"value", proc::kFloat}}), why) >= 0);
    const cd::Status s = dcc::register_proc_graphs(d.rt, more, d.snapshots);
    UT_CHECK(s.code() == cd::StatusCode::InvalidArgument && std::string(s.message()).find("is reserved") != std::string::npos);
  }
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

void write_texts(const std::string &dir)
{
  for (const Generator &g : kGenerators) {
    GeneratorDoc d;
    const Text t = make(d, g);
    write_file(path_of_text(dir, g.file, "graph"), t.graph);
    write_file(path_of_text(dir, g.file, "values"), t.run);
  }
  GeneratorDoc d;
  const Recipe recipe = g3_recipe();
  Author author(d, recipe);
  const Graph root = author.build();
  d.give_samples(root, 10, 1000, 1000);
  write_file(path_of_text(dir, "g3.large", "values"), d.good(root.h).run);
}

void count()
{
  for (const Generator &g : kGenerators) {
    GeneratorDoc d;
    const Text t = make(d, g);
    std::map<std::string, int> ops;
    int nodes = 0, groups = 0, links = 0;
    for (const proc::Definition &def : t.all.program.defs) {
      printf("%s, %s: %d nodes\n", g.file, def.label.c_str(), int(def.nodes.size()));
      nodes += int(def.nodes.size());
      for (const proc::Node &n : def.nodes) {
        if (n.group >= 0) {
          groups++;
        }
        else {
          ops[str(d.table.op(n.op)->name)]++;
        }
        for (const proc::Input &in : n.inputs) {
          links += in.source.kind == proc::Source::Kind::Node || in.source.kind == proc::Source::Kind::In;
        }
      }
    }
    printf("%s: %d definitions, %d nodes (%d groups), %d links, graph text %d bytes, values text %d bytes\n", g.file,
           int(t.all.program.defs.size()), nodes, groups, links, int(t.graph.size()), int(t.run.size()));
    for (const auto &[name, n] : ops) {
      printf("  %3d %s\n", n, name.c_str());
    }
  }
}

void times()
{
  for (const Generator &g : kGenerators) {
    GeneratorDoc d;
    const Recipe recipe = g.recipe();
    Author author(d, recipe);
    const Graph root = author.build();
    g.give(d, root);
    printf("%s\n", g.file);
    const cd::NodeId finish{g.finish};
    const cd::PropValue rules = root.def->paramValue(*root.def->node(finish), "rules");
    const cd::PropValue one = cd::PropValue::ofList({rules.listItem(0)});
    bridge_times(
        d, root.h, 51, [&](int i) { UT_CHECK(ok(root.def->setParam(finish, "rules", i % 2 ? rules : one))); },
        [&](int i) { UT_CHECK(ok(root.def->link({cd::NodeId{g.bodies[i % 2]}, "body"}, {finish, "body"}).status())); });
  }

  /* one definition that is a chain of additions */
  for (int nodes : {100, 1000, 10000}) {
    GeneratorDoc d;
    const Graph g = d.make("chain");
    UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Output, "sum", "float", -1, 900002).status()));
    UT_CHECK(ok(g.def->insertNode(node_state(900001, cd::kGraphOutputType))));
    for (int i = 1; i <= nodes; i++) {
      UT_CHECK(ok(g.def->insertNode(node_state(i, "proc.math.add"))));
    }
    litestl::util::Vector<cd::LinkId> ids;
    std::vector<cd::LinkSpec> links;
    for (int i = 1; i <= nodes; i++) {
      links.push_back({{cd::NodeId{i}, "value"}, i < nodes ? cd::SocketRef{cd::NodeId{i + 1}, "a"} : cd::SocketRef{cd::NodeId{900001}, key(900002)}});
    }
    UT_CHECK(ok(g.def->linkAll(links, ids)));
    d.lib.setFlag(g.h, cd::BlockFlags::Root, true);
    printf("a chain of %d nodes\n", nodes);
    bridge_times(
        d, g.h, nodes > 1000 ? 5 : 21, [&](int i) { UT_CHECK(ok(g.def->setLiteral(cd::NodeId{5}, "b", number(i + 1)))); },
        [&](int i) { UT_CHECK(ok(g.def->link({cd::NodeId{i % 2 ? 1 : 2}, "value"}, {cd::NodeId{3}, "a"}).status())); });
  }

  /* a grid of heights */
  for (int side : {500, 1000, 2000}) {
    GeneratorDoc d;
    const Recipe recipe = g3_recipe();
    Author author(d, recipe);
    const Graph root = author.build();
    gen::HeightGrid &grid = heights_of(d, d.give_samples(root, 10, side, side));
    printf("g3 with %d x %d samples\n", side, side);
    auto must = [&](dcc::ProcBridge &b) { UT_CHECK(b.translate(root.h)); };
    line("translate, the first time", median_ms(5, [&] {
           dcc::ProcBridge fresh(d.lib, d.table, d.snapshots);
           must(fresh);
         }));
    line("  of that, the block's hash", median_ms(5, [&] { UT_CHECK(gen::height_content(&grid) != proc::Hash128()); }));
    line("  and the grid", median_ms(5, [&] {
           proc::string why;
           UT_CHECK(bool(gen::read_heights(&grid, why)));
         }));
    dcc::ProcBridge kept(d.lib, d.table, d.snapshots);
    must(kept);
    line("translate, nothing changed", median_ms(101, [&] { must(kept); }));
    line("translate, one sample changed", median_ms(
                                              5,
                                              [&](int i) {
                                                grid.heights[size_t(i)] += 1;
                                                grid.changed();
                                              },
                                              [&] { must(kept); }));
    line("translate, a new stamp and the same samples", median_ms(5, [&](int) { grid.changed(); }, [&] { must(kept); }));
    dcc::ProcSnapshots kinds = d.snapshots;
    dcc::ProcSnapshotKind plain = *kinds.find("samples");
    plain.stamp = nullptr;
    kinds.add(plain);
    dcc::ProcBridge without(d.lib, d.table, kinds);
    must(without);
    line("translate, nothing changed, a kind without a stamp", median_ms(5, [&] { must(without); }));
    printf("  values text %d bytes\n", int(kept.graph().run.size()));
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    times();
    return ut_test_end();
  }
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_texts(argv[2]);
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--count")) {
    count();
    return ut_test_end();
  }
  for (const Generator &g : kGenerators) {
    test_texts(g);
    GeneratorDoc d;
    const Text want = make(d, g);
    test_orders(g, want);
    test_undo_and_files(g, want);
  }
  test_samples();
  test_names();
  return ut_test_end();
}
