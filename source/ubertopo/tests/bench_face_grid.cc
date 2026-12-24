/* bench_face_grid: the editor's face grid with two large faces among 6,000
 * (or a given number of) small ones of side 0.1 (the model of test_topo_validate's sloped case).
 * Reported, not gated; not in ctest. One model per process, since it reports
 * the process's peak memory:
 *   bench_face_grid <side of the large faces> <rise per unit of length> [small faces]
 * It prints the grid's size and build time, then the median time of an edit
 * (split_face with Local validation) of a small face and of a large one. */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "gen/bench_models.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/face_grid.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
static double peak_mb()
{
  PROCESS_MEMORY_COUNTERS c{};
  K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof(c));
  return double(c.PeakPagefileUsage) / (1 << 20);
}
#else
#include <sys/resource.h>
static double peak_mb()
{
  rusage r{};
  getrusage(RUSAGE_SELF, &r);
  return double(r.ru_maxrss) / 1024;
}
#endif

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::bench;

int main(int argc, char **argv)
{
  topo::register_column_types();
  const double side = argc > 1 ? atof(argv[1]) : 10, slope = argc > 2 ? atof(argv[2]) : 0.1;
  const int count = argc > 3 ? std::max(200, atoi(argv[3])) : 6000, row = std::max(80, int(std::sqrt(double(count))));
  constexpr double s = 0.1;
  const double R = side * slope;
  Builder<double> b;
  uint64_t id = 0;
  const auto quad = [&](geom::Point<double> p, geom::Point<double> q, geom::Point<double> r, geom::Point<double> t) {
    uint32_t v[4];
    int i = 0;
    for (const auto &x : {p, q, r, t}) {
      v[i++] = b.vertex(ident::derive(ident::tag::TestOnly, ++id), x);
    }
    b.face(ident::derive(ident::tag::TestOnly, ++id), {{v[0], v[1], v[2], v[3]}});
  };
  quad({0, 0, 0}, {side, 0, R}, {side, side, R}, {0, side, 0});
  quad({0, 0, side}, {side, 0, side + R}, {side, side, side + R}, {0, side, side});
  for (int i = 0; i < count; i++) { /* between the large faces */
    const double x = 2 * s * (i % row), y = 2 * s * (i / row), z = side / 2;
    quad({x, y, z}, {x + s, y, z}, {x + s, y + s, z}, {x, y + s, z});
  }
  Complex<double> k;
  BuildReport br;
  if (!b.build(k, br)) {
    printf("build failed\n");
    return 1;
  }
  const double base = peak_mb();
  {
    TessCache<double> tc;
    tc.build(k);
    FaceGrid g;
    const auto t0 = Clock::now();
    g.build(k, tc);
    const double ms = ms_since(t0);
    uint64_t cells = 0;
    k.faces.for_each_live([&](uint32_t f) { cells += uint64_t(g.face_rec(f)->cells.size()); });
    printf("side %g slope %g: cell %g, %llu face cells, build %.1f ms, peak %.0f MB (model %.0f MB)\n", side, slope, g.cell(),
           (unsigned long long)cells, ms, peak_mb(), base);
    fflush(stdout);
  }
  EditorOptions o{ValidateMode::Local};
  o.verify_redo = false;
  Journal<double> j;
  Editor<double> ed(k, &j, nullptr, o);
  const auto split = [&](uint32_t f) {
    VertRef v[4];
    int i = 0;
    k.for_each_coedge(k.first_loop(FaceRef(f)), [&](CoedgeRef c) { v[i++ & 3] = k.start_vert(c); });
    const auto t0 = Clock::now();
    const EditCode c = ed.split_face(FaceRef(f), v[0], v[2]);
    const double ms = ms_since(t0);
    if (c != EditCode::Ok) {
      printf("  split_face: %s\n", edit_code_name(c));
    }
    return ms;
  };
  std::vector<double> t_small, t_large;
  std::vector<uint32_t> big, few;
  k.faces.for_each_live([&](uint32_t f) {
    const auto p = k.pos(k.start_vert(k.first_coedge(k.first_loop(FaceRef(f)))));
    (p[2] != side / 2 ? big : few).push_back(f);
  });
  const double first = split(few[0]);
  for (int i = 1; i < 200; i++) {
    t_small.push_back(split(few[size_t(i) * size_t(count / 200)]));
  }
  for (uint32_t f : big) {
    t_large.push_back(split(f));
  }
  printf("  first edit %.1f ms, small face %.4f ms, large face %.3f ms, peak %.0f MB\n", first, median(t_small), median(t_large),
         peak_mb());
  return 0;
}
