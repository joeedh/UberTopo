#pragma once

/* A document with a proof graph of a plan: it is translated and run, its texts are run too, and all of it is compared
 * with the files in data/proc. The test needs the compile definition UT_PROC_DATA_DIR. */

#include "proc_kits.h"
#include "proc_spike_dcc.h"
#include "proc_steps.h"

#include "../support/proc_building_proof.h"

#include "ubertopo/proc/run/run.h"
#include "ubertopo/proc/value/data_source.h"

namespace {

namespace test = ubertopo::test;
using test::is_text;

/* A document with one of the graphs. */
struct ProofDoc : Doc {
  Recipe recipe;
  Author author;
  Graph root;
  KeptBridge bridge;
  proc::Cache caches[2];
  proc::RunResult r, from_text;

  /* The text of the results that is compared. */
  std::string (*hashes)(const proc::RunResult &);
  /* Where the run of the text gets grids that are too large for it. */
  const proc::DataSource *data = nullptr;

  /* @p seed and @p undoable: see Author::build(). */
  explicit ProofDoc(Recipe made, std::string (*hashes)(const proc::RunResult &) = test::proof_hashes, uint64_t seed = 0,
                    bool undoable = false)
      : ProofDoc(load_kits, std::move(made), hashes, seed, undoable)
  {
  }
  /* @p ops is what Doc takes: a table, or a function that loads a kit. */
  template <typename Ops>
  ProofDoc(Ops ops, Recipe made, std::string (*hashes)(const proc::RunResult &) = test::proof_hashes, uint64_t seed = 0,
           bool undoable = false)
      : Doc(std::move(ops)), recipe(std::move(made)), author(*this, recipe), root(author.build(seed, undoable)),
        bridge(*this), hashes(hashes)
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
    strict.data = data;
    proc::Program program;
    proc::Layout layout;
    proc::RunValues values;
    proc::Error error;
    UT_CHECK(proc::read_graph(graph_text(), table, proc::Limits(), program, layout, error));
    UT_CHECK(proc::read_values(values_text(), program, table, layout, g.graph.hash, proc::Limits(), values, error));
    UT_CHECK(ran == proc::run(program, table, layout, values, proc::State(), caches[1], strict, from_text));
    UT_CHECK(!ran || hashes(r) == hashes(from_text));
    if (!ran) {
      fprintf(stderr, "%s\n", r.error.describe().c_str());
      UT_CHECK(false);
    }
    return ran;
  }
  /* Another value for an input of the group. One undo step. */
  bool set(int64_t input, const cd::PropValue &v, int64_t node = test::kGroupNode)
  {
    return edit(root, "Change", [=](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{node}, key(input), v); });
  }
};

inline bool same_as_file(const std::string &got, const std::string &file)
{
  const bool good = got == test::read_file(file);
  if (!good) {
    fprintf(stderr, "%s is another text; if the graph was changed on purpose, write it with --write\n", file.c_str());
  }
  return good;
}

/* P1: the document gives the texts of the files, and running it gives the results that they give without coredcc. */
inline void check_p1(ProofDoc &d, const std::string &name)
{
  if (!d.run()) {
    return;
  }
  UT_CHECK(same_as_file(d.graph_text(), name + ".graph.txt") && same_as_file(d.values_text(), name + ".values.txt"));
  UT_CHECK(is_text(d.hashes(d.r), test::read_file(name + ".expected.txt").c_str()));
}

/* By hand: writes the texts, their values and the expected hashes. */
inline void write_proof(const std::string &dir, const std::string &name, ProofDoc &d)
{
  if (!d.run()) {
    return;
  }
  const std::pair<const char *, std::string> files[] = {
      {"graph", d.graph_text()}, {"values", d.values_text()}, {"expected", d.hashes(d.r)}};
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
