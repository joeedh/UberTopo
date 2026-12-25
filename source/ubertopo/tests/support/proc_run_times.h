#pragma once

/* Measures runs of a proof graph with the product's table, and which ops take the time. */

#include "proc_building_proof.h"

namespace ubertopo::test {

/* The product's table, whose ops add up their times by name. */
inline std::map<std::string, double> op_ms;
inline const OpTable &timed_table()
{
  static const OpTable table = [] {
    OpTable t = make_product_table();
    for (int i = 0; i < t.op_count(); i++) {
      const_cast<OpDef *>(t.op(i))->fn = [](OpCall &call) {
        const OpTable &plain = product_table();
        const auto start = std::chrono::steady_clock::now();
        plain.op(plain.find_op(view(call.op().name)))->fn(call);
        op_ms[call.op().name.c_str()] += ms_since(start);
      };
    }
    return t;
  }();
  return table;
}

/* The median of @p rounds runs, each after @p change, and what the slowest ops took in that run. */
template <typename F> void print_run(const char *what, Bench &f, int rounds, F &&change)
{
  std::vector<std::pair<double, std::map<std::string, double>>> runs;
  for (int i = 0; i < rounds; i++) {
    change(i);
    op_ms.clear();
    const auto start = std::chrono::steady_clock::now();
    f.run_ok();
    runs.push_back({ms_since(start), op_ms});
  }
  std::sort(runs.begin(), runs.end());
  const auto &[ms, ops] = runs[runs.size() / 2];
  printf("  %-26s %9.3f ms, %3d ops run, %3d found", what, ms, int(f.r.stats.op_runs), int(f.r.stats.cache_hits));
  std::vector<std::pair<double, std::string>> slow;
  double sum = 0;
  for (const auto &[name, op] : ops) {
    slow.push_back({op, name});
    sum += op;
  }
  std::sort(slow.rbegin(), slow.rend());
  printf(slow.empty() ? "\n" : "; in ops %.3f:", sum);
  for (size_t i = 0; i < slow.size() && i < 4; i++) {
    printf(" %s %.3f%s", slow[i].second.c_str(), slow[i].first, i + 1 < slow.size() && i < 3 ? "," : "\n");
  }
}

} // namespace ubertopo::test
