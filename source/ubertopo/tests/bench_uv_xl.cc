/* The UV stages on Z1's large charts (W9b step 6, plan
 * 2026-12-06-uv-w9b-step6 §6–§7): one stage on Z1's grid or sphere, timed,
 * with what its linear solvers did (uv/param/linear.h, LinearStats).
 *
 * Usage: bench_uv_xl --stage lscm|tutte|abf|arap|sd [--kind grid|sphere]
 *   [--tris N] [--solver supernodal|ldlt] [--ordering auto|amd|nd]
 *   [--threads N] [--kernel auto|portable|sse2|avx2] [--drop-zeros]
 *   [--sd-start lscm|tutte] [--sd-iterations K] [--repeat R]
 *
 *  - The meshes are gen_z1's: a grid of n x n unit quads (n = sqrt(tris / 2))
 *    or a sphere of radius 64 cut pole to pole with nv bands (4 nv (nv - 1)
 *    triangles); 10^6 gives Z1's 707 and 500. Double coordinates.
 *  - The UV vertices are numbered as the stages number them: the complex's
 *    rows are sorted by persistent ID, which the test meshes derive by
 *    hashing their indices, so a chart's numbering is effectively random
 *    whatever the generator's order (litestl's "shuffled" case).
 *  - --sd-iterations caps Tutte+SD's Newton iterations (for §7's matrices).
 *  - --threads 1 runs the whole stage inside a pool task with one band, so
 *    assembly, local steps and reductions are serial too, not only the
 *    factorization; 0 (the default) is the pool's.
 *  - Each repeat rebuilds nothing: the chart set is built once, the stage
 *    runs R times, and the best wall time is reported with that run's stats.
 *  - On the grid LSCM is exact, so ARAP, ABF++ and Tutte+SD from LSCM's
 *    start converge at once: time them on the sphere.
 * Not a ctest. */

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string_view>

#include "gen/uv_cases/shapes.h"
#include "litestl/util/task.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/param/abf.h"
#include "ubertopo/uv/param/arap.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/linear.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/method.h"
#include "ubertopo/uv/param/tutte.h"
#include "ubertopo/uv/param/tutte_sd.h"

using namespace ubertopo;
namespace util = litestl::util;
namespace solve = litestl::solve;
namespace task = litestl::task;
namespace uvcases = test::uvcases;
using litestl::math::double2;
using test::UvTestMesh;

namespace {

struct Args {
  const char *stage = "lscm";
  bool sphere = false;
  double tris = 1e6;
  uv::Factorization solver = uv::Factorization::Supernodal;
  solve::Ordering ordering = solve::Ordering::Auto;
  int threads = 0;
  solve::SupernodalKernel kernel = solve::SupernodalKernel::Auto;
  bool drop_zeros = false;
  bool sd_lscm_start = true;
  int sd_iterations = -1;
  int repeat = 1;
};

bool parse(int argc, char **argv, Args &a)
{
  for (int i = 1; i < argc; i++) {
    const std::string_view s(argv[i]);
    const char *v = i + 1 < argc ? argv[i + 1] : "";
    const std::string_view sv(v);
    bool used = true;
    if (s == "--stage") {
      a.stage = v;
    }
    else if (s == "--kind") {
      a.sphere = sv == "sphere";
    }
    else if (s == "--tris") {
      a.tris = atof(v);
    }
    else if (s == "--solver") {
      a.solver = sv == "ldlt" ? uv::Factorization::Ldlt : uv::Factorization::Supernodal;
    }
    else if (s == "--ordering") {
      a.ordering = sv == "amd" ? solve::Ordering::Amd :
                   sv == "nd"  ? solve::Ordering::NestedDissection :
                                 solve::Ordering::Auto;
    }
    else if (s == "--threads") {
      a.threads = atoi(v);
    }
    else if (s == "--kernel") {
      a.kernel = sv == "portable" ? solve::SupernodalKernel::Portable :
                 sv == "sse2"     ? solve::SupernodalKernel::Sse2 :
                 sv == "avx2"     ? solve::SupernodalKernel::Avx2 :
                                    solve::SupernodalKernel::Auto;
    }
    else if (s == "--sd-start") {
      a.sd_lscm_start = sv != "tutte";
    }
    else if (s == "--sd-iterations") {
      a.sd_iterations = atoi(v);
    }
    else if (s == "--repeat") {
      a.repeat = std::max(1, atoi(v));
    }
    else {
      used = false;
      if (s == "--drop-zeros") {
        a.drop_zeros = true;
      }
      else {
        fprintf(stderr, "unknown argument %s\n", argv[i]);
        return false;
      }
    }
    i += used;
  }
  return true;
}

void z1_mesh(const Args &a, UvTestMesh &m)
{
  if (!a.sphere) {
    const uint32_t n = uint32_t(std::lround(std::sqrt(a.tris / 2.0)));
    uvcases::flat_grid(m, n, n);
    m.layout("main");
  }
  else {
    /* 4 nv (nv - 1) = tris */
    const uint32_t nv = uint32_t(std::lround(0.5 + std::sqrt(0.25 + a.tris / 4.0)));
    util::Vector<double2> prof;
    uvcases::sphere_profile(nv, 64.0, prof);
    const uvcases::RevIdx r = uvcases::revolve(m, std::span<const double2>(prof.data(), prof.size()), 2 * nv);
    uvcases::meridian_seam(r, m.layout("main"), 0, r.rings() - 1);
  }
}

/* Runs fn on a pool worker with one band, so every litestl loop in it is
 * serial; waits for it. */
template <typename Fn> void run_serial(Fn &&fn)
{
  std::mutex mu;
  std::condition_variable cv;
  bool done = false;
  task::run([&]() {
    {
      task::ScopedBandCount one(1);
      fn();
    }
    const std::lock_guard<std::mutex> lock(mu);
    done = true;
    cv.notify_one();
  });
  std::unique_lock<std::mutex> lock(mu);
  cv.wait(lock, [&] { return done; });
}

void set_linear(uv::LinearOptions &o, const Args &a, uv::LinearStats *st)
{
  o.kind = a.solver;
  o.ordering = a.ordering;
  o.max_threads = a.threads == 1 ? 1 : 0;
  o.kernel = a.kernel;
  o.stats = st;
}

void print_stats(const char *what, const uv::LinearStats &s)
{
  if (s.analyses == 0 && s.factorizations == 0) {
    return;
  }
  printf("  %-12s n %d, nnz(A) %lld, nnz(L) %lld; %d analyses %.3f s, %d factorizations %.3f s (%.3f s each), "
         "%d solves %.3f s; scalar %d, fallbacks %d\n",
         what, s.n, (long long)s.nnz_a, (long long)s.nnz_l, s.analyses, s.analyze_seconds, s.factorizations,
         s.factorize_seconds, s.factorizations ? s.factorize_seconds / s.factorizations : 0.0, s.solves,
         s.solve_seconds, s.scalar, s.scalar_fallbacks);
}

} // namespace

int main(int argc, char **argv)
{
  Args a;
  if (!parse(argc, argv, a)) {
    return 2;
  }
  setvbuf(stdout, nullptr, _IONBF, 0);
  UvTestMesh m;
  z1_mesh(a, m);
  topo::Complex<double> k;
  test::UvBuildReport br;
  if (!test::build_complex(m, k, br)) {
    fprintf(stderr, "build_complex failed\n");
    return 1;
  }
  topo::TessCache<double> tc;
  tc.build(k);
  uv::LscmMethod chart_method; /* the chart set is the same for every stage here */
  uv::ChartSet cs;
  if (uv::build_method_chart_set(chart_method, k, "main", tc, cs) != uv::ChartBuildCode::Ok || cs.chart_count() != 1) {
    fprintf(stderr, "chart set failed\n");
    return 1;
  }
  util::Vector<uv::TriClass> op_cls, judge_cls;
  uv::classify_tris(cs, cs.op, op_cls);
  uv::classify_tris(cs, cs.judge, judge_cls);
  const std::span<const uv::TriClass> ops(op_cls.data(), op_cls.size()), js(judge_cls.data(), judge_cls.size());
  printf("Z1 %s, %u triangles, %u UV vertices; stage %s, solver %s, ordering %d, threads %d, kernel %d%s\n",
         a.sphere ? "sphere" : "grid", cs.chart(0).op_end - cs.chart(0).op_begin, cs.chart(0).uv_count(), a.stage,
         a.solver == uv::Factorization::Ldlt ? "ldlt" : "supernodal", int(a.ordering), a.threads, int(a.kernel),
         a.drop_zeros ? ", drop zeros" : "");

  const std::string_view stage(a.stage);
  double best = 1e300;
  for (int rep = 0; rep < a.repeat; rep++) {
    uv::LinearStats st_main, st_lscm, st_tutte, st_recon;
    uv::ArapTrail atr;
    uv::TutteSdTrail str;
    bool ok = false;
    const char *reason = nullptr;
    uv::ChartReport cr;
    util::Vector<double2> out;
    double secs = 0.0;
    auto body = [&]() {
      const auto t0 = std::chrono::steady_clock::now();
      if (stage == "lscm") {
        uv::LscmOptions o;
        set_linear(o.linear, a, &st_main);
        o.linear.drop_zeros = a.drop_zeros;
        ok = uv::lscm_chart(cs, 0, ops, o, out, cr, reason);
      }
      else if (stage == "tutte") {
        uv::TutteOptions o;
        set_linear(o.linear, a, &st_main);
        ok = uv::tutte_chart(cs, 0, ops, o, out, cr, reason);
      }
      else if (stage == "abf") {
        uv::AbfOptions o;
        set_linear(o.linear, a, &st_main);
        set_linear(o.recon.linear, a, &st_recon);
        o.recon.linear.drop_zeros = a.drop_zeros;
        ok = uv::abf_chart(cs, 0, ops, o, out, cr, reason);
      }
      else if (stage == "arap") {
        uv::ArapOptions o;
        set_linear(o.linear, a, &st_main);
        set_linear(o.newton_linear, a, &st_main);
        set_linear(o.lscm.linear, a, &st_lscm);
        set_linear(o.tutte.linear, a, &st_tutte);
        o.lscm.linear.drop_zeros = a.drop_zeros;
        ok = uv::arap_chart(cs, 0, ops, js, o, out, cr, reason, &atr);
      }
      else if (stage == "sd") {
        uv::TutteSdOptions o;
        o.lscm_start = a.sd_lscm_start;
        if (a.sd_iterations >= 0) {
          o.newton.iterations = a.sd_iterations;
        }
        set_linear(o.linear, a, &st_main);
        set_linear(o.lscm.linear, a, &st_lscm);
        set_linear(o.tutte.linear, a, &st_tutte);
        o.lscm.linear.drop_zeros = a.drop_zeros;
        ok = uv::tutte_sd_chart(cs, 0, ops, js, o, out, cr, reason, &str);
      }
      secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    };
    if (a.threads == 1) {
      run_serial(body);
    }
    else {
      body();
    }
    printf("run %d: %.3f s, %s, iterations %d, converged %d%s%s\n", rep + 1, secs, ok ? "solved" : "FAILED",
           cr.iterations, int(cr.converged), reason ? ": " : "", reason ? reason : "");
    print_stats(stage == "abf" ? "angles" : stage.data(), st_main);
    print_stats("lscm", st_lscm);
    print_stats("tutte", st_tutte);
    print_stats("recon", st_recon);
    if (stage == "arap") {
      printf("  local/global: prepare %.3f s, solve %.3f s, %d iterations, scalar %d; newton %s (%d iterations)\n",
             atr.local_global_prepare_seconds, atr.local_global_seconds, atr.local_global_iterations,
             int(atr.local_global_scalar), atr.newton ? "ran" : "skipped", atr.newton_iterations);
    }
    if (stage == "sd") {
      printf("  start %s, %d iterations, strategy %d\n", str.start == uv::StartKind::Lscm ? "lscm" : "tutte",
             str.iterations, str.strategy);
    }
    best = std::min(best, secs);
  }
  printf("best %.3f s\n", best);
  return 0;
}
