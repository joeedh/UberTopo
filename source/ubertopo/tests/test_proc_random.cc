/* proc's evaluator against a reference without a cache and without levels, on random graphs that run
 * several times with changing values and links (docs/plans/2026-12-23-bridge-spike.md, section 5).
 *
 *   test_proc_random [--long] [--graphs N] [--first SEED] [--print] */

#include "support/proc_graphs.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr int kRuns = 5;

struct Tally {
  int graphs = 0;
  int failed = 0;
  int64_t op_runs = 0, cache_hits = 0, completed = 0, changed_back = 0;
  std::map<std::string, int> features;
  uint64_t first_failed = 0;
  std::string first_why;
};

std::string run_graph(uint64_t seed, const RuleSwitches &rule, Tally &tally, bool print = false)
{
  Random rng(seed);
  RandomGraph g;
  g.options.rule = rule;
  GraphMaker maker(g, rng);
  maker.make();
  std::string why;
  for (int run = 0; run < kRuns && why.empty(); run++) {
    if (run > 0 && rng.below(4) != 0) {
      maker.change_values(6);
    }
    if (run > 0 && rng.below(3) == 0) {
      maker.change_graph();
    }
    if (print) {
      printf("--- run %d\n%s", run, write_graph(g.program, element_table().table, g.layout).text.c_str());
    }
    why = g.run();
    if (!why.empty()) {
      why = "run " + std::to_string(run) + ": " + why;
    }
  }
  tally.graphs++;
  tally.op_runs += g.stats.op_runs;
  tally.cache_hits += g.stats.cache_hits;
  tally.completed += g.stats.renames.completed;
  tally.changed_back += g.stats.renames.changed_back;
  for (const std::string &f : g.features) {
    tally.features[f]++;
  }
  if (!why.empty() && tally.failed++ == 0) {
    tally.first_failed = seed;
    tally.first_why = why;
  }
  return why;
}

} // namespace

int main(int argc, char **argv)
{
  int graphs = 1500, switched = 2000;
  uint64_t first = 1;
  bool print = false, count_all = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--long")) {
      graphs = 60000;
      switched = 5000;
      count_all = true;
    }
    else if (!strcmp(argv[i], "--print")) {
      print = true;
    }
    else if (i + 1 < argc && !strcmp(argv[i], "--graphs")) {
      graphs = atoi(argv[++i]);
      switched = 0;
    }
    else if (i + 1 < argc && !strcmp(argv[i], "--first")) {
      first = uint64_t(atoll(argv[++i]));
    }
  }
  const auto start = std::chrono::steady_clock::now();
  Tally tally;
  for (int i = 0; i < graphs; i++) {
    const std::string why = run_graph(first + uint64_t(i), RuleSwitches(), tally, print);
    if (!why.empty() && tally.failed <= 10) {
      fprintf(stderr, "graph %d: %s\n", int(first) + i, why.c_str());
    }
  }
  printf("%d graphs, %d runs each: %d differ from the reference\n", graphs, kRuns, tally.failed);
  printf("%lld ops run, %lld found in the cache, %lld ids completed, %lld changed back\n", (long long)tally.op_runs,
         (long long)tally.cache_hits, (long long)tally.completed, (long long)tally.changed_back);
  UT_CHECK(tally.failed == 0);
  for (const auto &[feature, count] : tally.features) {
    printf("%7d  %s\n", count, feature.c_str());
  }
  if (switched > 0) {
    UT_CHECK(tally.features.size() == 31);
    for (const auto &[feature, count] : tally.features) {
      UT_CHECK(count >= graphs / 100);
    }
  }

  /* Without any one part of the rule or the key the test has to fail. The short run is content with
   * one graph for each; the long one counts them. */
  const struct {
    const char *name;
    bool RuleSwitches::*part;
  } parts[] = {{"depth in the id", &RuleSwitches::depth_in_id},
               {"completing", &RuleSwitches::complete},
               {"changing back", &RuleSwitches::change_back},
               {"levels in the state", &RuleSwitches::levels_in_state},
               {"NodeId in the key", &RuleSwitches::node_in_key},
               {"depth in the key", &RuleSwitches::depth_in_key}};
  for (const auto &part : parts) {
    RuleSwitches rule;
    rule.*part.part = false;
    Tally t;
    for (int i = 0; i < switched && (count_all || t.failed == 0); i++) {
      run_graph(first + uint64_t(i), rule, t);
    }
    if (switched > 0) {
      printf("without %s: %d of %d graphs differ; first graph %llu, %s\n", part.name, t.failed, t.graphs,
             (unsigned long long)t.first_failed, t.first_why.c_str());
      UT_CHECK(t.failed > 0);
    }
  }
  printf("%.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  return ut_test_end();
}
