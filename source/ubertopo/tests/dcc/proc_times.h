#pragma once

/* What the --times options of test_dcc_proc_runs and test_dcc_proc_generators measure. By hand only:
 * nothing is compared with a limit. */

#include "proc_graph_rig.h"

#include <algorithm>
#include <chrono>
#include <functional>

namespace {

inline void line(const char *what, double ms)
{
  printf("  %-58s %10.4f ms\n", what, ms);
}

/* The median time of @p rounds calls. */
template <typename F> double median_ms(int rounds, F &&f)
{
  std::vector<double> times;
  for (int i = 0; i < rounds; i++) {
    const auto start = std::chrono::steady_clock::now();
    f();
    times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }
  std::sort(times.begin(), times.end());
  return times[times.size() / 2];
}
/* The same, with @p before called before each round and not measured. */
template <typename Before, typename F> double median_ms(int rounds, Before &&before, F &&f)
{
  std::vector<double> times;
  for (int i = 0; i < rounds; i++) {
    before(i);
    times.push_back(median_ms(1, f));
  }
  std::sort(times.begin(), times.end());
  return times[times.size() / 2];
}

/* Translations of a graph and the way through text. @p value changes one literal, and @p structure
 * something that is in the graph's text; both get the number of the round, and use it to differ from the
 * round before. */
inline void bridge_times(Doc &d, cd::BlockHandle root, int rounds, const std::function<void(int)> &value,
                         const std::function<void(int)> &structure)
{
  auto must = [](const dcc::ProcBridge &b, bool good) {
    if (!good) {
      fprintf(stderr, "%s\n", b.error().describe().c_str());
      UT_CHECK(false);
      exit(1);
    }
  };
  line("translate, the first time", median_ms(rounds, [&] {
         dcc::ProcBridge fresh(d.lib, d.table, d.snapshots);
         must(fresh, fresh.translate(root));
       }));
  dcc::ProcBridge kept(d.lib, d.table, d.snapshots);
  must(kept, kept.translate(root));
  line("translate, nothing changed", median_ms(rounds, [&] { must(kept, kept.translate(root)); }));
  line("translate, after a value change", median_ms(rounds, value, [&] { must(kept, kept.translate(root)); }));
  line("translate, after a structural change", median_ms(rounds, structure, [&] { must(kept, kept.translate(root)); }));

  const std::string graph = str(kept.graph().graph.text), values = str(kept.graph().run);
  proc::Program program;
  proc::Layout layout;
  proc::RunValues run_values;
  proc::Error error;
  line("read the graph text", median_ms(rounds, [&] {
         program = proc::Program();
         UT_CHECK(proc::read_graph(graph, d.table, proc::Limits(), program, layout, error));
       }));
  line("read the values text", median_ms(rounds, [&] {
         run_values = proc::RunValues();
         UT_CHECK(proc::read_values(values, program, d.table, layout, kept.graph().graph.hash, proc::Limits(), run_values, error));
       }));
  printf("  graph text %d bytes, values text %d bytes\n", int(graph.size()), int(values.size()));
}

} // namespace
