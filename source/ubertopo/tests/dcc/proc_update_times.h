#pragma once

/* Measures updates of the blocks of a document, and which ops take the time. By hand only. */

#include "proc_generated_rig.h"

#include "../support/proc_op_costs.h"

namespace {

/* Medians of five updates, each after an edit. An update brings all blocks over. */
struct UpdateTimes {
  static constexpr int kRounds = 5;
  std::vector<double> all, translate, run, mesh;
  std::map<std::string, std::vector<double>> ops;
  /* Of the last one. */
  int64_t op_runs = 0;

  void update(World &w, dcc::Generators &gens)
  {
    test::costs.start();
    const auto start = test::OpTimer::Clock::now();
    const Runs runs = ::update(w, gens);
    all.push_back(test::OpTimer::ms_since(start));
    dcc::GeneratedRun sum;
    for (size_t i = 0; i < runs.size(); i++) {
      UT_CHECK(runs[i].state == State::Ready);
      sum.translate_ms += runs[i].translate_ms;
      sum.run_ms += runs[i].run_ms;
      sum.mesh_ms += runs[i].mesh_ms;
      sum.op_runs += runs[i].op_runs;
    }
    translate.push_back(sum.translate_ms);
    run.push_back(sum.run_ms);
    mesh.push_back(sum.mesh_ms);
    op_runs = sum.op_runs;
    for (const auto &[name, ms] : test::costs.ms) {
      ops[name].push_back(ms);
    }
  }
  void print(const char *what) const
  {
    using test::OpTimer;
    std::vector<std::pair<double, std::string>> slowest;
    double sum = 0;
    for (auto [name, ms] : ops) {
      ms.resize(all.size()); /* 0 for an update that didn't need it */
      slowest.push_back({OpTimer::median(ms), name});
      sum += slowest.back().first;
    }
    std::sort(slowest.rbegin(), slowest.rend());
    const double total = OpTimer::median(all), ran = OpTimer::median(run);
    printf("%s: %.0f ms. Translating %.1f, the run %.0f with %.0f outside the ops, the mesh and the copies %.0f; %d ops "
           "run\n",
           what, total, OpTimer::median(translate), ran, ran - sum, OpTimer::median(mesh), int(op_runs));
    for (const auto &[ms, name] : slowest) {
      if (ms >= 0.01 * total) {
        printf("    %-18s %7.1f ms\n", name.c_str(), ms);
      }
    }
  }
};

} // namespace
