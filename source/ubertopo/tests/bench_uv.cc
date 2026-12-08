/* The UV system against plan 2026-12-02-uv-generation §8.3's wall-time
 * targets (W19, plan docs/plans/2026-12-08-uv-w19.md). Not a ctest: XL runs
 * take minutes and gigabytes.
 *
 * Usage: bench_uv --stages | --charting | --unwrap [options]
 *   --sizes M,L,XL      size classes (10^4, 10^5, 10^6 triangles); default M,L
 *   --kinds grid,sphere Z1's kinds (stages, charting); default both
 *   --methods LIST      stages: lscm,abf,arap,sd (default all)
 *   --threads 1|0|both  1: the measured call inside one pool task with one
 *                       band (every litestl loop serial); 0: the pool's
 *                       default; default both
 *   --repeat R          best of R (default 1)
 *   --kernel K          stages: the supernodal kernel (auto, portable, sse2,
 *                       avx2); W9b judged the XL targets on sse2
 *   --cases LIST        unwrap: case ids (every point of each, default and
 *                       heavy, seed 1); default: Z1, Z2, K1 and the largest
 *                       point of every other group
 *   --all               unwrap: every default-sweep point, in double
 *   --no-pack           unwrap: skip pack()
 *
 * --stages: one stage on Z1's single chart (the chart set built once):
 *   LSCM (assembly, factor, solve), ABF++, ARAP and Tutte+SD to convergence.
 *   ARAP's §8.3 figure, "20 iterations without the initializer", is the
 *   local/global stage's prepare + analysis + factorization + 20 times its
 *   per-iteration time (its solve time less the analysis and factorization,
 *   over its iterations); none when no iteration ran (the grid).
 * --charting: charting from seams (build_chart_set, Seams mode, the cache
 *   built first) and automatic charting (auto_chart, then merge_charts with
 *   the default chain, as unwrap_auto runs them) on Z1 and Z2. Z2 at XL is
 *   its generator at faces = 10^6, outside its sweep.
 * --unwrap: unwrap() (bulk path, Seams mode, double, pack mode None), then
 *   pack() (plain pages, the defaults) on its result. The chain's three
 *   methods are default-constructed stages (as the registry's), each with
 *   LinearOptions::stats on every solver it owns, and wrapped to count calls,
 *   iterations and evaluations; the wrapper changes no result. Each run
 *   builds a fresh complex (unwrap writes seams), and the cache is passed. */

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "support/uv_bench.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/api.h"
#include "ubertopo/uv/chart/auto.h"
#include "ubertopo/uv/chart/merge.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/pack/pack.h"
#include "ubertopo/uv/param/abf.h"
#include "ubertopo/uv/param/arap.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/linear.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/method.h"
#include "ubertopo/uv/param/tutte_sd.h"

using namespace ubertopo;
namespace util = litestl::util;
namespace solve = litestl::solve;
namespace uvbench = test::uvbench;
namespace uvcases = test::uvcases;
using litestl::math::double2;
using litestl::math::float2;
using test::UvTestMesh;
using Clock = std::chrono::steady_clock;

namespace {

double since(Clock::time_point t0)
{
  return std::chrono::duration<double>(Clock::now() - t0).count();
}

struct Size {
  const char *name;
  double tris;
};
const Size kSizes[] = {{"M", 1e4}, {"L", 1e5}, {"XL", 1e6}};

struct Args {
  enum class Mode { None, Stages, Charting, Unwrap } mode = Mode::None;
  bool size[3] = {true, true, false};
  bool grid = true, sphere = true;
  util::Vector<std::string_view> methods;
  bool t1 = true, tn = true;
  int repeat = 1;
  util::Vector<std::string_view> cases;
  bool all = false;
  bool pack = true;
  solve::SupernodalKernel kernel = solve::SupernodalKernel::Auto;
};

util::Vector<std::string_view> split(std::string_view s)
{
  util::Vector<std::string_view> out;
  while (!s.empty()) {
    const size_t c = s.find(',');
    out.append(s.substr(0, c));
    if (c == std::string_view::npos) {
      break;
    }
    s.remove_prefix(c + 1);
  }
  return out;
}

bool has(const util::Vector<std::string_view> &v, std::string_view s)
{
  return v.size() == 0 || std::find(v.begin(), v.end(), s) != v.end();
}

bool parse(int argc, char **argv, Args &a)
{
  for (int i = 1; i < argc; i++) {
    const std::string_view s(argv[i]);
    const std::string_view v = i + 1 < argc ? std::string_view(argv[i + 1]) : std::string_view();
    if (s == "--stages") {
      a.mode = Args::Mode::Stages;
    }
    else if (s == "--charting") {
      a.mode = Args::Mode::Charting;
    }
    else if (s == "--unwrap") {
      a.mode = Args::Mode::Unwrap;
    }
    else if (s == "--all") {
      a.all = true;
    }
    else if (s == "--no-pack") {
      a.pack = false;
    }
    else if (s == "--sizes") {
      const auto l = split(v);
      for (int k = 0; k < 3; k++) {
        a.size[k] = std::find(l.begin(), l.end(), std::string_view(kSizes[k].name)) != l.end();
      }
      i++;
    }
    else if (s == "--kinds") {
      a.grid = v.find("grid") != std::string_view::npos;
      a.sphere = v.find("sphere") != std::string_view::npos;
      i++;
    }
    else if (s == "--methods") {
      a.methods = split(v);
      i++;
    }
    else if (s == "--cases") {
      a.cases = split(v);
      i++;
    }
    else if (s == "--threads") {
      a.t1 = v == "1" || v == "both";
      a.tn = v == "0" || v == "both";
      i++;
    }
    else if (s == "--kernel") {
      a.kernel = v == "portable" ? solve::SupernodalKernel::Portable :
                 v == "sse2"     ? solve::SupernodalKernel::Sse2 :
                 v == "avx2"     ? solve::SupernodalKernel::Avx2 :
                                   solve::SupernodalKernel::Auto;
      i++;
    }
    else if (s == "--repeat") {
      a.repeat = std::max(1, atoi(std::string(v).c_str()));
      i++;
    }
    else {
      fprintf(stderr, "unknown argument %s\n", argv[i]);
      return false;
    }
  }
  if (a.mode == Args::Mode::None) {
    fprintf(stderr, "usage: bench_uv --stages | --charting | --unwrap [options] (see the source's header)\n");
    return false;
  }
  return true;
}

util::Vector<int> thread_modes(const Args &a)
{
  util::Vector<int> t;
  if (a.t1) {
    t.append(1);
  }
  if (a.tn) {
    t.append(0);
  }
  return t;
}

template <geom::CoordType C> bool build(const UvTestMesh &m, topo::Complex<C> &k, geom::TileFrame frame = {})
{
  test::UvBuildReport br;
  return test::build_complex(m, k, br, frame);
}

uint64_t triangles(const uv::ChartSet &cs)
{
  uint64_t t = 0;
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    t += cs.chart(c).op_end - cs.chart(c).op_begin;
  }
  return t;
}

/* ---------------- --stages ---------------- */

struct StageRun {
  double secs = 0.0;
  bool ok = false;
  uv::ChartReport cr;
  uv::LinearStats main, lscm, tutte, recon, newton;
  uv::ArapTrail atr;
  uv::TutteSdTrail str;
};

void run_stage(std::string_view stage, solve::SupernodalKernel kern, const uv::ChartSet &cs, std::span<const uv::TriClass> ops,
               std::span<const uv::TriClass> js, int threads, StageRun &r)
{
  const uv::Factorization f = uv::Factorization::Supernodal;
  const solve::Ordering ord = solve::Ordering::Auto;
  util::Vector<double2> out;
  const char *reason = nullptr;
  uvbench::run_threads(threads, [&]() {
    const auto t0 = Clock::now();
    if (stage == "lscm") {
      uv::LscmOptions o;
      uvbench::set_linear(o.linear, f, ord, threads, kern, &r.main);
      r.ok = uv::lscm_chart(cs, 0, ops, o, out, r.cr, reason);
    }
    else if (stage == "abf") {
      uv::AbfOptions o;
      uvbench::set_linear(o.linear, f, o.linear.ordering, threads, kern, &r.main);
      o.linear.auto_nd_min_nnz = uv::defaults::kAutoNdMinNnzNewton;
      uvbench::set_linear(o.recon.linear, f, ord, threads, kern, &r.recon);
      r.ok = uv::abf_chart(cs, 0, ops, o, out, r.cr, reason);
    }
    else if (stage == "arap") {
      uv::ArapOptions o;
      uvbench::set_linear(o.linear, f, ord, threads, kern, &r.main);
      uvbench::set_linear(o.newton_linear, f, ord, threads, kern, &r.newton);
      o.newton_linear.auto_nd_min_nnz = uv::defaults::kAutoNdMinNnzNewton;
      uvbench::set_linear(o.lscm.linear, f, ord, threads, kern, &r.lscm);
      uvbench::set_linear(o.tutte.linear, f, ord, threads, kern, &r.tutte);
      r.ok = uv::arap_chart(cs, 0, ops, js, o, out, r.cr, reason, &r.atr);
    }
    else if (stage == "sd") {
      uv::TutteSdOptions o;
      uvbench::set_linear(o.linear, f, ord, threads, kern, &r.main);
      o.linear.auto_nd_min_nnz = uv::defaults::kAutoNdMinNnzNewton;
      uvbench::set_linear(o.lscm.linear, f, ord, threads, kern, &r.lscm);
      uvbench::set_linear(o.tutte.linear, f, ord, threads, kern, &r.tutte);
      r.ok = uv::tutte_sd_chart(cs, 0, ops, js, o, out, r.cr, reason, &r.str);
    }
    r.secs = since(t0);
  });
}

int bench_stages(const Args &a)
{
  const char *const stages[] = {"lscm", "abf", "arap", "sd"};
  printf("stage kind size threads | secs iterations evaluations ok | factorizations n nnz(A) nnz(L) analyze_s "
         "factor_s | extra\n");
  for (int si = 0; si < 3; si++) {
    if (!a.size[si]) {
      continue;
    }
    for (int kind = 0; kind < 2; kind++) {
      if ((kind == 0 && !a.grid) || (kind == 1 && !a.sphere)) {
        continue;
      }
      UvTestMesh m;
      uvbench::z1_mesh(kind == 1, kSizes[si].tris, m);
      topo::Complex<double> k;
      if (!build(m, k)) {
        fprintf(stderr, "build failed\n");
        return 1;
      }
      topo::TessCache<double> tc;
      tc.build(k);
      uv::LscmMethod chart_method;
      uv::ChartSet cs;
      if (uv::build_method_chart_set(chart_method, k, "main", tc, cs) != uv::ChartBuildCode::Ok ||
          cs.chart_count() != 1) {
        fprintf(stderr, "chart set failed\n");
        return 1;
      }
      util::Vector<uv::TriClass> op_cls, judge_cls;
      uv::classify_tris(cs, cs.op, op_cls);
      uv::classify_tris(cs, cs.judge, judge_cls);
      const std::span<const uv::TriClass> ops(op_cls.data(), op_cls.size()), js(judge_cls.data(), judge_cls.size());
      const char *kn = kind ? "sphere" : "grid";
      for (const char *stage : stages) {
        if (!has(a.methods, stage)) {
          continue;
        }
        for (const int threads : thread_modes(a)) {
          StageRun best;
          best.secs = 1e300;
          for (int rep = 0; rep < a.repeat; rep++) {
            StageRun r;
            run_stage(stage, a.kernel, cs, ops, js, threads, r);
            if (r.secs < best.secs) {
              best = r;
            }
          }
          const uv::LinearStats &s = best.main;
          printf("%-4s %-6s %-2s %s | %8.3f %5d %5d %d | %3d %8d %10lld %11lld %7.3f %7.3f |", stage, kn,
                 kSizes[si].name, threads == 1 ? "1t" : "Nt", best.secs, best.cr.iterations, best.cr.evaluations,
                 int(best.ok), s.factorizations, s.n, (long long)s.nnz_a, (long long)s.nnz_l, s.analyze_seconds,
                 s.factorize_seconds);
          if (std::string_view(stage) == "arap") {
            /* the local/global stage's own solver (s): its analysis and
             * factorization are once; the rest of its time is per iteration */
            const uv::ArapTrail &t = best.atr;
            const double once = s.analyze_seconds + s.factorize_seconds;
            const int it = t.local_global_iterations;
            printf(" lg prepare %.3f s, analysis+factor %.3f s, %d iterations %.3f s", t.local_global_prepare_seconds,
                   once, it, t.local_global_seconds);
            if (it > 0) {
              const double per = (t.local_global_seconds - once) / it;
              printf(", %.4f s each, 20 iterations %.3f s", per, t.local_global_prepare_seconds + once + 20 * per);
            }
            printf("; newton %d (%d factorizations)", t.newton_iterations, best.newton.factorizations);
          }
          if (std::string_view(stage) == "sd") {
            printf(" start %s", best.str.start == uv::StartKind::Lscm ? "lscm" : "tutte");
          }
          if (best.lscm.factorizations) {
            printf(" lscm %.3f s", best.lscm.analyze_seconds + best.lscm.factorize_seconds);
          }
          if (best.recon.factorizations) {
            printf(" recon %.3f s", best.recon.analyze_seconds + best.recon.factorize_seconds);
          }
          printf("  (%llu tris, best of %d)\n", (unsigned long long)triangles(cs), a.repeat);
        }
      }
    }
  }
  return 0;
}

/* ---------------- --charting ---------------- */

int bench_charting(const Args &a)
{
  printf("mesh size threads | tris faces | seams_s charts | auto_s auto_charts | merge_s merged attempts\n");
  for (int si = 0; si < 3; si++) {
    if (!a.size[si]) {
      continue;
    }
    for (int mesh = 0; mesh < 3; mesh++) {
      if ((mesh == 0 && !a.grid) || (mesh == 1 && !a.sphere)) {
        continue;
      }
      UvTestMesh m;
      const char *name = mesh == 0 ? "Z1-grid" : mesh == 1 ? "Z1-sphere" : "Z2";
      if (mesh < 2) {
        uvbench::z1_mesh(mesh == 1, kSizes[si].tris, m);
      }
      else {
        /* Z2's faces are mixed n-gons, about 2 triangles a face: its
         * points are faces, so tris / 2 faces keeps the size class.
         * generate() refuses a point outside the sweep (XL), so the
         * generator is called directly */
        uvcases::Point p;
        p.v[0] = kSizes[si].tris / 2.0;
        uvcases::CaseOut o;
        uvcases::find_case("Z2")->gen(p, 1, o);
        m = std::move(o.mesh);
      }
      const std::string_view layout(m.layouts[0].name.c_str());
      topo::Complex<double> k;
      if (!build(m, k)) {
        fprintf(stderr, "build failed\n");
        return 1;
      }
      topo::TessCache<double> tc;
      tc.build(k);
      for (const int threads : thread_modes(a)) {
        double t_seams = 1e300, t_auto = 1e300, t_merge = 1e300;
        uv::ChartSet base;
        uv::AutoChartReport rep;
        for (int rep_i = 0; rep_i < a.repeat; rep_i++) {
          uvbench::run_threads(threads, [&]() {
            uv::ChartOptions co;
            co.mode = uv::ChartMode::Seams;
            co.exclude_near_degenerate = true;
            auto t0 = Clock::now();
            uv::ChartSet cs;
            uv::build_chart_set(k, layout, co, cs, {}, &tc);
            t_seams = std::min(t_seams, since(t0));
            /* Auto mode: the layout's seams ignored */
            co.ignore_layout_seams = true;
            uv::ChartSet b2;
            uv::build_chart_set(k, layout, co, b2, {}, &tc);
            uv::LayoutView view = uv::LayoutView::of(k, layout);
            view.seam = nullptr;
            util::Vector<uint8_t> seams;
            uv::AutoChartReport r;
            uv::AutoOptions ao;
            t0 = Clock::now();
            uv::auto_chart(k, view, b2, ao.charting, seams, r);
            t_auto = std::min(t_auto, since(t0));
            t0 = Clock::now();
            uv::merge_charts(k, layout, tc, view, co, b2, {}, ao.seam.chain, ao.merge, seams, r);
            t_merge = std::min(t_merge, since(t0));
            base = std::move(cs);
            rep = std::move(r);
          });
        }
        printf("%-9s %-2s %s | %8llu %8u | %7.3f %6u | %7.3f %6u | %7.3f %6u %6u\n", name, kSizes[si].name,
               threads == 1 ? "1t" : "Nt", (unsigned long long)triangles(base), uint32_t(m.polygons.size()), t_seams,
               base.chart_count(), t_auto, rep.merge.before, t_merge, rep.merge.after, rep.merge.attempts);
      }
    }
  }
  return 0;
}

/* ---------------- --unwrap ---------------- */

struct Counts {
  std::mutex mu;
  uint32_t calls = 0, charts = 0;
  int64_t iterations = 0, evaluations = 0;
  double secs = 0.0;
  uv::LinearStats lin;
};

/** Forwards to a real stage, summing what its charts report. Changes no
 * result: run() is the stage's own, and traits and name are forwarded. */
class CountingMethod final : public uv::Method {
public:
  CountingMethod(const uv::Method &inner, Counts &c) : inner_(inner), c_(c) {}
  const char *name() const override
  {
    return inner_.name();
  }
  const char *description() const override
  {
    return inner_.description();
  }
  uv::MethodTraits traits() const override
  {
    return inner_.traits();
  }
  void run(const uv::MethodInput &in, uv::MethodOutput &out) const override
  {
    const auto t0 = Clock::now();
    inner_.run(in, out);
    const double s = since(t0);
    const std::lock_guard<std::mutex> lock(c_.mu);
    c_.calls++;
    c_.secs += s;
    for (const uv::ChartReport &r : out.report) {
      c_.charts += r.solved;
      c_.iterations += r.iterations;
      c_.evaluations += r.evaluations;
    }
  }

private:
  const uv::Method &inner_;
  Counts &c_;
};

struct UnwrapRow {
  util::string label;
  uint32_t polys = 0;
  uint64_t tris = 0;
  int threads = 0;
  double unwrap_s = 0.0, pack_s = 0.0;
  uint32_t charts = 0, roots = 0;
  std::array<uint32_t, uv::kChainSteps> ended{};
  bool ok = false;
};

void print_counts(const char *what, Counts &c)
{
  if (c.calls == 0) {
    return;
  }
  printf("    %-8s calls %u, charts solved %u, %.3f s; iterations %lld, evaluations %lld; factorizations %d (%.3f s, "
         "analyses %d %.3f s), last nnz(L) %lld\n",
         what, c.calls, c.charts, c.secs, (long long)c.iterations, (long long)c.evaluations, c.lin.factorizations,
         c.lin.factorize_seconds, c.lin.analyses, c.lin.analyze_seconds, (long long)c.lin.nnz_l);
}

bool unwrap_one(const util::string &label, const UvTestMesh &mesh, geom::TileFrame frame, int threads, bool do_pack,
                bool verbose, UnwrapRow &row)
{
  topo::Complex<double> k;
  if (!build(mesh, k, frame)) {
    return false;
  }
  const std::string_view layout = mesh.layouts.size() ? std::string_view(mesh.layouts[0].name.c_str()) : "main";
  if (!uv::has_layout(k, layout)) {
    return false;
  }
  topo::TessCache<double> tc;
  tc.build(k);
  Counts c_abf, c_lscm, c_sd;
  uv::AbfMethod abf;
  uv::LscmMethod lscm;
  uv::TutteSdMethod sd;
  abf.opt.linear.stats = &c_abf.lin;
  abf.opt.recon.linear.stats = &c_abf.lin;
  lscm.opt.linear.stats = &c_lscm.lin;
  sd.opt.linear.stats = &c_sd.lin;
  sd.opt.lscm.linear.stats = &c_sd.lin;
  sd.opt.tutte.linear.stats = &c_sd.lin;
  const CountingMethod w_abf(abf, c_abf), w_lscm(lscm, c_lscm), w_sd(sd, c_sd);
  uv::UnwrapOptions opt;
  opt.layout = layout;
  opt.pack.mode = uv::PackMode::None;
  opt.charting.seam.chain.requested = &w_abf;
  opt.charting.seam.chain.lscm = &w_lscm;
  opt.charting.seam.chain.tutte_sd = &w_sd;
  uv::UnwrapReport rep;
  uv::UnwrapResult res;
  uv::UnwrapCode code = uv::UnwrapCode::Internal;
  uv::PackResult pr;
  uvbench::run_threads(threads, [&]() {
    auto t0 = Clock::now();
    code = uv::unwrap(k, opt, rep, {}, &tc, &res);
    row.unwrap_s = since(t0);
    if (do_pack && code == uv::UnwrapCode::Ok) {
      uv::PackOptions po;
      po.pages = uv::PageKind::Plain;
      t0 = Clock::now();
      uv::pack(res.seam.charts, std::span<const float2>(res.seam.uv.data(), res.seam.uv.size()), po, pr);
      row.pack_s = since(t0);
    }
  });
  row.label = label;
  row.polys = uint32_t(mesh.polygons.size());
  row.tris = triangles(res.seam.charts);
  row.threads = threads;
  row.ok = code == uv::UnwrapCode::Ok;
  row.charts = rep.charts;
  row.roots = uint32_t(rep.seam.root.size());
  row.ended = rep.seam.ended_at;
  printf("%-34s %s | %7u polys %8llu tris | unwrap %8.3f s  pack %8.3f s | roots %u, charts %u, ended at "
         "%u/%u/%u/%u/%u, splits %u, cuts %u%s\n",
         label.c_str(), threads == 1 ? "1t" : "Nt", row.polys, (unsigned long long)row.tris, row.unwrap_s,
         row.pack_s, row.roots, row.charts, row.ended[0], row.ended[1], row.ended[2], row.ended[3], row.ended[4],
         rep.seam.splits, rep.seam.cuts, row.ok ? "" : "  FAILED");
  if (do_pack && row.ok) {
    printf("    pack: %u placed, %zu pages, %u trials, waste %.3f\n", pr.report.placed, size_t(pr.report.page.size()),
           pr.report.trials, pr.report.waste);
  }
  if (verbose) {
    print_counts("abf", c_abf);
    print_counts("lscm", c_lscm);
    print_counts("tutte-sd", c_sd);
  }
  return row.ok;
}

/** The point of @p def with the most polygons (heavy points too), or -1. */
int largest_point(const uvcases::CaseDef &def, uint32_t &polys)
{
  int best = -1;
  polys = 0;
  for (uint32_t p = 0; p < uint32_t(def.sweep.size()); p++) {
    uvcases::CaseRun run{&def, p, def.seeded ? uvcases::kSeeds[0] : 0};
    uvcases::CaseOut o;
    if (!uvcases::generate(run, o) || !(o.coords & uvcases::kDouble)) {
      continue;
    }
    if (best < 0 || uint32_t(o.mesh.polygons.size()) > polys) {
      best = int(p);
      polys = uint32_t(o.mesh.polygons.size());
    }
  }
  return best;
}

int bench_unwrap(const Args &a)
{
  util::Vector<uvcases::CaseRun> runs;
  auto every_point = [&](const uvcases::CaseDef &def) {
    for (uint32_t p = 0; p < uint32_t(def.sweep.size()); p++) {
      runs.append({&def, p, def.seeded ? uvcases::kSeeds[0] : 0});
    }
  };
  if (a.all) {
    for (const uvcases::CaseRun &r : uvcases::enumerate(uvcases::Sweep::Default)) {
      if (r.seed <= 1) {
        runs.append(r);
      }
    }
  }
  else if (a.cases.size()) {
    for (const std::string_view id : a.cases) {
      const uvcases::CaseDef *def = uvcases::find_case(id);
      if (!def) {
        fprintf(stderr, "no case %.*s\n", int(id.size()), id.data());
        return 2;
      }
      every_point(*def);
    }
  }
  else {
    /* Z1, Z2 and K1 (10^4 charts at n=100) whole; then the largest point of
     * every other group, by polygons */
    every_point(*uvcases::find_case("Z1"));
    every_point(*uvcases::find_case("Z2"));
    every_point(*uvcases::find_case("K1"));
    struct Best {
      const uvcases::CaseDef *def = nullptr;
      int point = -1;
      uint32_t polys = 0;
    } best[16];
    for (const uvcases::CaseDef &def : uvcases::all_cases()) {
      if (def.group == uvcases::Group::Z || std::string_view(def.id) == "K1") {
        continue;
      }
      uint32_t polys = 0;
      const int p = largest_point(def, polys);
      Best &b = best[int(def.group)];
      if (p >= 0 && (!b.def || polys > b.polys)) {
        b = {&def, p, polys};
      }
    }
    for (const Best &b : best) {
      if (b.def) {
        runs.append({b.def, uint32_t(b.point), b.def->seeded ? uvcases::kSeeds[0] : 0});
      }
    }
  }
  const bool verbose = !a.all;
  uint32_t over10 = 0, n = 0;
  double total = 0.0;
  for (const uvcases::CaseRun &r : runs) {
    uvcases::CaseOut o;
    if (!uvcases::generate(r, o) || !(o.coords & uvcases::kDouble)) {
      continue;
    }
    const util::string lab = uvcases::label(r);
    for (const int threads : thread_modes(a)) {
      UnwrapRow row;
      unwrap_one(lab, o.mesh, o.frame(uvcases::Coord::Double), threads, a.pack, verbose, row);
      n++;
      total += row.unwrap_s + row.pack_s;
      if (row.unwrap_s + row.pack_s > 10.0) {
        over10++;
        printf("    OVER 10 s: %s (%s)\n", row.label.c_str(), threads == 1 ? "1t" : "Nt");
      }
    }
  }
  printf("%u runs, %.1f s in all, %u over 10 s\n", n, total, over10);
  return 0;
}

} // namespace

int main(int argc, char **argv)
{
  Args a;
  if (!parse(argc, argv, a)) {
    return 2;
  }
  setvbuf(stdout, nullptr, _IONBF, 0);
  switch (a.mode) {
    case Args::Mode::Stages: return bench_stages(a);
    case Args::Mode::Charting: return bench_charting(a);
    case Args::Mode::Unwrap: return bench_unwrap(a);
    default: return 2;
  }
}
