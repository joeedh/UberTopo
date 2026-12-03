/* bench_daylight (plan P4c §7, W7): reported, not gated. Not in ctest: run by
 * hand. On the daylit-road tile (gen/daylit_road_place.h), per coordinate
 * type unless noted:
 *  - the plan: both sides' fits alone (double metres), and the whole plan
 *    with its metre-store certification;
 *  - build_terrain, and validate at each level on the terrain alone;
 *  - place_daylit with and without validation (OnCommit), and validate
 *    at each level with the road, with the surface checks alone;
 *  - the skeleton (interior-point selection for every heightfield face),
 *    T(f) of every face;
 *  - rebuild_regions, then the FaceBvh build and 10^4 vertical rays.
 * Each step is one run (they take seconds); the fits are the median of 5. */

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <vector>

#include "gen/daylit_road_place.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/query/face_query.h"
#include "ubertopo/topo/validate.h"

using namespace ubertopo;
using namespace ubertopo::topo;
namespace dr = ubertopo::test::gen::dr;
namespace rt = ubertopo::test::gen::rt;
namespace curves = ubertopo::curves;

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point t0)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

template <typename F> double once_ms(F &&f)
{
  const auto t0 = Clock::now();
  f();
  return ms_since(t0);
}

template <typename F> double median_ms(int n, F &&f)
{
  std::vector<double> t;
  for (int i = 0; i < n; i++) {
    t.push_back(once_ms(f));
  }
  std::sort(t.begin(), t.end());
  return t[t.size() / 2];
}

/* both sides' fits, as plan_daylit makes them, in metres */
double fits_ms(const dr::Plan &plan)
{
  using namespace curves;
  attr::PoolStore st;
  register_pools(st);
  attr::PoolRef ref;
  RoadBuild rb;
  rt::build_road_def(st, store_interner(st), plan.def, 0, ref, rb);
  const Heightfield hf = dr::heightfield(0);
  const HeightfieldView hv(&hf);
  const auto ref_eval = curve2(st, ref);
  const DaylightParams dp = dr::daylight_params(0);
  const int nb = int(rb.borders.size());
  return median_ms(5, [&] {
    for (int side = 0; side < 2; side++) {
      const int hk = side == 0 ? 0 : nb - 1;
      DaylightSide in;
      in.reference = &*ref_eval;
      in.hinge_b = &rb.borders[hk];
      in.hinge_z = &rb.heights[hk];
      in.side = dr::sigma_of(side);
      in.ground = &hv;
      DaylightFit fit;
      fit_daylight(in, dp, fit);
    }
  });
}

template <geom::CoordType C> uint32_t live_faces(const Complex<C> &k)
{
  uint32_t n = 0;
  k.faces.for_each_live([&](uint32_t) { n++; });
  return n;
}

template <geom::CoordType C> void tile_case(const dr::Plan &plan)
{
  const char *key = geom::CoordTraits<C>::key;
  dr::Model<C> base;
  const double t_terrain = once_ms([&] { dr::build_terrain(base); });
  const double v0c = once_ms([&] { validate(base.k, ValidateLevel::Combinatorial); });
  const double v0e = once_ms([&] { validate(base.k, ValidateLevel::Embedding); });
  const double v0g = once_ms([&] { validate(base.k, ValidateLevel::Global); });
  const double v0s = once_ms([&] {
    ValidationReport rep;
    validate_surfaces(base.k, rep);
  });
  printf("%s: build_terrain %.0f ms; validate on the terrain (%u faces): Combinatorial %.0f, Embedding %.0f, "
         "Global %.0f ms; the surface checks alone %.0f ms\n",
         key, t_terrain, live_faces(base.k), v0c, v0e, v0g, v0s);
  /* place_daylit without validation (into m), then with OnCommit (into base) */
  double place[2] = {0, 0};
  dr::Model<C> m;
  dr::build_terrain(m);
  for (int mode = 0; mode < 2; mode++) {
    dr::Model<C> &mm = mode == 0 ? m : base;
    EditorOptions opt;
    opt.validate = mode == 0 ? ValidateMode::None : ValidateMode::OnCommit;
    Editor<C> ed(mm.k, &mm.j, nullptr, opt);
    EditCode c = EditCode::Ok;
    place[mode] = once_ms([&] { c = dr::place_daylit(ed, mm, plan); });
    if (c != EditCode::Ok) {
      printf("%s: place_daylit failed: %s\n", key, edit_code_name(c));
      return;
    }
  }
  printf("%s: place_daylit %.0f ms without validation, %.0f ms with OnCommit\n", key, place[0], place[1]);
  const double v1c = once_ms([&] { validate(m.k, ValidateLevel::Combinatorial); });
  const double v1e = once_ms([&] { validate(m.k, ValidateLevel::Embedding); });
  const double v1g = once_ms([&] { validate(m.k, ValidateLevel::Global); });
  const double v1s = once_ms([&] {
    ValidationReport rep;
    validate_surfaces(m.k, rep);
  });
  printf("%s: validate with the road (%u faces): Combinatorial %.0f, Embedding %.0f, Global %.0f ms; the surface "
         "checks alone %.0f ms\n",
         key, live_faces(m.k), v1c, v1e, v1g, v1s);
  /* the skeleton, with every heightfield face's interior points, and T(f) */
  {
    Skeleton<C> sk(m.k);
    const double t_skel = once_ms([&] { sk.warm(); });
    size_t face_points = 0;
    m.k.faces.for_each_live([&](uint32_t f) { face_points += sk.face_points(FaceRef(f)).size(); });
    size_t tris = 0;
    FaceTess<C> ft;
    const double t_tess = once_ms([&] {
      m.k.faces.for_each_live([&](uint32_t f) {
        if (ft.build(m.k, FaceRef(f), sk) == TessStatus::Ok) {
          tris += ft.triangles().size();
        }
      });
    });
    printf("%s: skeleton warm %.0f ms (%zu interior points); T(f) of every face %.0f ms (%zu triangles)\n", key,
           t_skel, face_points, t_tess, tris);
  }
  /* regions first: queries on dirty regions return no hits */
  {
    EditorOptions opt;
    opt.validate = ValidateMode::None;
    Editor<C> ed(m.k, &m.j, nullptr, opt);
    const double t_regions = once_ms([&] { ed.rebuild_regions(); });
    printf("%s: rebuild_regions %.0f ms\n", key, t_regions);
  }
  /* the BVH and vertical rays */
  {
    FaceBvh<C> bvh;
    const double t_bvh = once_ms([&] { bvh.build(m.k); });
    const FaceQuery<C> fq(m.k, bvh);
    litestl::test::SplitMix64 r(3);
    const double u = std::ldexp(1.0, dr::Model<C>::ul2);
    const int N = 10000;
    std::vector<std::array<geom::Point<C>, 2>> rays(N);
    for (auto &ray : rays) {
      const double x = (1 + r.unit() * 1990) * u, y = (1 + r.unit() * 1998) * u;
      round_point<C>(litestl::math::double3(x, y, 400 * u), ray[0]);
      round_point<C>(litestl::math::double3(x, y, -100 * u), ray[1]);
    }
    size_t hits = 0, bad = 0;
    const double t_rays = once_ms([&] {
      for (const auto &ray : rays) {
        litestl::util::Vector<Hit, 16> hs;
        bad += fq.ordered_hits(ray[0], ray[1], RegionRef(), hs).status != SegmentStatus::Ok;
        hits += hs.size();
      }
    });
    printf("%s: FaceBvh build %.0f ms; %d vertical rays %.1f ms (%.2f us each, %zu hits, %zu not Ok)\n", key, t_bvh, N,
           t_rays, 1e3 * t_rays / N, hits, bad);
  }
}

} // namespace

int main()
{
  dr::Plan plan;
  const char *e = nullptr;
  const double t_plan = once_ms([&] { e = dr::plan_daylit(plan); });
  if (e) {
    printf("plan_daylit: %s\n", e);
    return 1;
  }
  printf("plan: %zu stations, %d blocks killed; both fits %.1f ms (median of 5), the whole plan %.0f ms\n",
         plan.stations.size(), plan.n_killed, fits_ms(plan), t_plan);
  tile_case<double>(plan);
  tile_case<geom::Lattice>(plan);
  return 0;
}
