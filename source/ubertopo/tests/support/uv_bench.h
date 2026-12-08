#pragma once

/* Shared by the UV benchmarks (bench_uv_xl, bench_uv): Z1's mesh at any
 * size, running a call with every litestl loop serial, and a stage's linear
 * solver options. Benchmarks only; no test reads it. */

#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <span>

#include "gen/uv_cases/shapes.h"
#include "litestl/util/task.h"
#include "support/uv_mesh.h"
#include "ubertopo/uv/param/linear.h"

namespace ubertopo::test::uvbench {

/** gen_z1's mesh: a grid of n x n unit quads (n = sqrt(tris / 2)) or a
 * sphere of radius 64 cut pole to pole with nv bands (4 nv (nv - 1)
 * triangles), one layout "main". 10^6 gives Z1's 707 and 500. */
inline void z1_mesh(bool sphere, double tris, UvTestMesh &m)
{
  namespace uvcases = test::uvcases;
  if (!sphere) {
    const uint32_t n = uint32_t(std::lround(std::sqrt(tris / 2.0)));
    uvcases::flat_grid(m, n, n);
    m.layout("main");
  }
  else {
    /* 4 nv (nv - 1) = tris */
    const uint32_t nv = uint32_t(std::lround(0.5 + std::sqrt(0.25 + tris / 4.0)));
    litestl::util::Vector<litestl::math::double2> prof;
    uvcases::sphere_profile(nv, 64.0, prof);
    const uvcases::RevIdx r =
        uvcases::revolve(m, std::span<const litestl::math::double2>(prof.data(), prof.size()), 2 * nv);
    uvcases::meridian_seam(r, m.layout("main"), 0, r.rings() - 1);
  }
}

/** Runs fn on a pool worker with one band, so every litestl loop in it is
 * serial; waits for it. */
template <typename Fn> void run_serial(Fn &&fn)
{
  namespace task = litestl::task;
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

/** Runs fn serially (run_serial) if @p threads is 1, else on the caller. */
template <typename Fn> void run_threads(int threads, Fn &&fn)
{
  if (threads == 1) {
    run_serial(fn);
  }
  else {
    fn();
  }
}

/** A stage's linear options for a benchmark: the solver, the ordering, one
 * thread or the pool's, the kernel, and where to add the stats. */
inline void set_linear(uv::LinearOptions &o, uv::Factorization kind, litestl::solve::Ordering ordering, int threads,
                       litestl::solve::SupernodalKernel kernel, uv::LinearStats *st)
{
  o.kind = kind;
  o.ordering = ordering;
  o.max_threads = threads == 1 ? 1 : 0;
  o.kernel = kernel;
  o.stats = st;
}

} // namespace ubertopo::test::uvbench
