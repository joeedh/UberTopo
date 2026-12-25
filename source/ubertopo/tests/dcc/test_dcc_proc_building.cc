/* The proof graphs of docs/plans/2026-12-24-simple-building/proof.md in documents: a building, and a house with a
 * pitched roof. test_proc_building_proof runs the same graphs from tests/data/proc/building.* and house.*, without coredcc.
 *
 *   test_dcc_proc_building              all tests
 *   test_dcc_proc_building --write DIR  writes both graphs' texts, their values and their expected hashes */

#include "proc_building_proof.h"

#include "ubertopo/proc/run.h"

#include <cstring>

namespace {

using test::is_text;

/* A document with one of the graphs. */
struct ProofDoc : Doc {
  Recipe recipe;
  Author author;
  Graph root;
  KeptBridge bridge;
  proc::Cache caches[2];
  proc::RunResult r, from_text;

  explicit ProofDoc(Recipe made)
      : Doc(test::make_product_table()), recipe(std::move(made)), author(*this, recipe), root(author.build()),
        bridge(*this)
  {
  }
  std::string graph_text() const
  {
    return str(bridge.b.graph().graph.text);
  }
  std::string values_text() const
  {
    return str(bridge.b.graph().run);
  }
  /* Translates the document, runs it and its text, both strictly, and compares them. */
  bool run()
  {
    if (!bridge.translate(root.h) || !bridge.good) {
      fprintf(stderr, "%s\n", bridge.b.error().describe().c_str());
      UT_CHECK(false);
      return false;
    }
    UT_CHECK(bridge.b.warnings().size() == 0);
    const dcc::ProcGraph &g = bridge.b.graph();
    proc::RunOptions strict;
    strict.tier = proc::RunTier::Strict;
    const bool ran = proc::run(g.program, table, g.layout, g.values, proc::State(), caches[0], strict, r);
    proc::Program program;
    proc::Layout layout;
    proc::RunValues values;
    proc::Error error;
    UT_CHECK(proc::read_graph(graph_text(), table, proc::Limits(), program, layout, error));
    UT_CHECK(proc::read_values(values_text(), program, table, layout, g.graph.hash, proc::Limits(), values, error));
    UT_CHECK(ran == proc::run(program, table, layout, values, proc::State(), caches[1], strict, from_text));
    UT_CHECK(!ran || test::proof_hashes(r) == test::proof_hashes(from_text));
    if (!ran) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      UT_CHECK(false);
    }
    return ran;
  }
  /* Another value for an input of the group. One undo step. */
  bool set(int64_t input, const cd::PropValue &v)
  {
    return edit(root, "Change",
                [=](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{test::kGroupNode}, key(input), v); });
  }
};

bool same_as_file(const std::string &got, const std::string &file)
{
  const bool good = got == test::read_file(file);
  if (!good) {
    fprintf(stderr, "%s is another text; if the graph was changed on purpose, write it with --write\n", file.c_str());
  }
  return good;
}

/* P1: the document gives the texts of the files, and running it gives the results that they give without coredcc. */
void check_p1(ProofDoc &d, const std::string &name)
{
  if (!d.run()) {
    return;
  }
  UT_CHECK(same_as_file(d.graph_text(), name + ".graph.txt") && same_as_file(d.values_text(), name + ".values.txt"));
  UT_CHECK(is_text(test::proof_hashes(d.r), test::read_file(name + ".expected.txt").c_str()));
}

void test_p1_building()
{
  ProofDoc d(building_recipe());
  check_p1(d, "building");
  const std::string first = test::proof_hashes(d.r);
  /* as someone uses the group */
  UT_CHECK(d.set(test::kStoreys, cd::PropValue::ofInt(4)) && d.run());
  UT_CHECK(d.set(test::kDoorCorner, cd::PropValue::ofString("d")) && d.run());
  UT_CHECK(d.set(test::kDetail, cd::PropValue::ofInt(0)) && d.run());
  UT_CHECK(is_text(test::classes_text(test::faces_of(d.r)), "4 floor 6 parapet 1 roof 24 wall"));
  UT_CHECK(d.undo() && d.undo() && d.undo() && d.run());
  UT_CHECK(d.r.stats.op_runs == 0 && test::proof_hashes(d.r) == first);
}

void test_p1_house()
{
  ProofDoc d(house_recipe());
  check_p1(d, "house");
  const std::string first = test::proof_hashes(d.r);
  for (const char *kind : {"hip", "shed"}) {
    UT_CHECK(d.set(test::kRoofKind, cd::PropValue::ofString(kind)) && d.run() && test::proof_hashes(d.r) != first);
  }
  UT_CHECK(d.undo() && d.undo() && d.run() && test::proof_hashes(d.r) == first);
}

/* By hand. */
void write_proof(const std::string &dir, const char *name, Recipe recipe)
{
  ProofDoc d(std::move(recipe));
  if (!d.run()) {
    return;
  }
  const std::pair<const char *, std::string> files[] = {
      {"graph", d.graph_text()}, {"values", d.values_text()}, {"expected", test::proof_hashes(d.r)}};
  for (const auto &[kind, text] : files) {
    FILE *f = fopen((dir + "/" + name + "." + kind + ".txt").c_str(), "wb");
    UT_CHECK(f != nullptr);
    if (f) {
      fwrite(text.data(), 1, text.size(), f);
      fclose(f);
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && !strcmp(argv[1], "--write")) {
    write_proof(argv[2], "building", building_recipe());
    write_proof(argv[2], "house", house_recipe());
    return ut_test_end();
  }
  test_p1_building();
  test_p1_house();
  return ut_test_end();
}
