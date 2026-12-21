/* The time of filling a renderer's buffers from a complex (plan
 * 2026-12-20-b3-render-geometry): sheets of 10^3 to 10^5 faces, two cities and
 * the daylit road. Every new version is a full fill (there is no `changes`
 * slot), so a refill after a write to one attribute value shows what each edit
 * costs beyond its triangulation. Times are the median of several rounds. */

#include "ubertopo/dcc/complex_api.h"

#include "../gen/bench_models.h"
#include "../gen/daylit_road_place.h"
#include "dcc_test_access.h"

#include "coredcc/scene/geometry_buffers.h"

#include <cstdio>
#include <vector>

using namespace ubertopo;
namespace cd = coredcc;
namespace bench = ubertopo::test::bench;
using C = double;

namespace {

void run(const char *name, topo::Complex<C> &&k)
{
  auto *uvs = uv::ensure<"coord">(k, "main");
  k.coedges.for_each_live([&](uint32_t c) { uvs->set(c, uv::float2(0.5f, 0.5f)); });
  cd::Runtime rt;
  cd::Library lib(&rt);
  cd::Context ctx(&rt, &lib, cd::PointerRef());
  if (!dcc::register_complex(rt).ok()) {
    return;
  }
  cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(lib, name, std::move(k));
  if (!h.ok()) {
    return;
  }
  dcc::ComplexBlock<C> &b = *dcc::complex_block<C>(lib, *h);
  cd::GeometryBuffers g;
  cd::GeometryAttribute want[3];
  want[0].name = "normal";
  want[0].componentCount = 3;
  want[1].name = "face";
  want[1].componentCount = 1;
  want[2].name = "uv:main";
  want[2].componentCount = 2;
  if (!g.init(want).ok()) {
    return;
  }
  auto t0 = bench::Clock::now();
  (void)b.tess();
  const double tess = bench::ms_since(t0);
  std::vector<double> fills, idle;
  for (int i = 0; i < 9; i++) {
    {
      auto w = dcc::test_access::mutable_complex(b);
      uv::find<"coord">(*w, "main")->set(0, uv::float2(0.5f, float(i)));
    }
    (void)b.tess();
    t0 = bench::Clock::now();
    const cd::Status s = g.update(ctx, *h);
    fills.push_back(bench::ms_since(t0));
    if (!s.ok()) {
      fprintf(stderr, "%s: %s\n", name, s.message());
      return;
    }
    t0 = bench::Clock::now();
    (void)g.update(ctx, *h);
    idle.push_back(bench::ms_since(t0));
  }
  printf("%-12s %7u faces %8u vertices %8u triangles: triangulating %8.2f ms, a fill %7.3f ms, unchanged %.4f ms\n",
         name, uint32_t(b.complex().faces.live_count()), g.vertexCount(), g.indexCount() / 3, tess, bench::median(fills),
         bench::median(idle));
}

} // namespace

int main()
{
  topo::register_column_types();
  for (const int n : {32, 100, 316}) {
    topo::Complex<C> k;
    if (!bench::build_terrain(k, n)) {
      fprintf(stderr, "build_terrain failed\n");
      return 1;
    }
    char name[32];
    snprintf(name, sizeof(name), "sheet %d", n);
    run(name, std::move(k));
  }
  for (const int n : {12, 38}) {
    topo::Complex<C> k;
    if (!bench::build_city(k, n)) {
      fprintf(stderr, "build_city failed\n");
      return 1;
    }
    char name[32];
    snprintf(name, sizeof(name), "city %d", n);
    run(name, std::move(k));
  }
  namespace dr = ubertopo::test::gen::dr;
  dr::Plan plan;
  dr::Model<C> m;
  if (dr::plan_daylit(plan) || dr::build_terrain(m) != topo::EditCode::Ok) {
    fprintf(stderr, "the daylit road failed\n");
    return 1;
  }
  {
    topo::EditorOptions opt;
    opt.validate = topo::ValidateMode::None;
    topo::Editor<C> ed(m.k, &m.j, nullptr, opt);
    if (dr::place_daylit(ed, m, plan) != topo::EditCode::Ok) {
      fprintf(stderr, "place_daylit failed\n");
      return 1;
    }
  }
  run("daylit road", std::move(m.k));
  return 0;
}
