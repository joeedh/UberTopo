/* Spatial's Face queries by scanning every face and through the editor's
 * face BVH (plan 2026-12-20-spatial-face-bvh §2.3), on sheets of 64 to 10^5
 * faces, two cities and the daylit road (one terrain face holds most of its
 * triangles): warm picks, regions and nearest queries, what taking the tree
 * costs first and after one vertex moved, and the number of queries after
 * which it pays. kTreeFaces and kScansFirst (dcc/face_rows.h) come from this.
 * Times are the fastest of several rounds. */

#include "ubertopo/dcc/complex_api.h"

#include "../gen/bench_models.h"
#include "../gen/daylit_road_place.h"
#include "dcc_test_access.h"

#include "coredcc/draw/view.h"
#include "coredcc/scene/pick.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <vector>

using namespace ubertopo;
namespace cd = coredcc;
namespace sd = ubertopo::dcc::spatial_detail;
namespace bench = ubertopo::test::bench;
using C = double;
using litestl::math::double3;

namespace {

constexpr int kRounds = 7;

double best_ms(int queries, const std::function<void(int)> &query)
{
  double best = 1e30;
  for (int r = 0; r < kRounds; r++) {
    const auto t0 = bench::Clock::now();
    for (int i = 0; i < queries; i++) {
      query(i);
    }
    best = std::min(best, bench::ms_since(t0) / queries);
  }
  return best;
}

/** @p movable: a vertex can move up without its faces refusing; @p also: one
 * more vertex to move, whose edit is timed alone. */
void run(const char *name, topo::Complex<C> &&k, bool movable, topo::VertRef also = {})
{
  cd::Runtime rt;
  cd::Library lib(&rt);
  if (!dcc::register_complex(rt).ok()) {
    return;
  }
  cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(lib, name, std::move(k));
  if (!h.ok()) {
    return;
  }
  dcc::ComplexBlock<C> &b = *dcc::complex_block<C>(lib, *h);
  dcc::SpatialCache<C> &sc = sd::current(b);
  const cd::Box3d box = sc.box;
  auto t0 = bench::Clock::now();
  (void)b.face_bvh();
  const double build = bench::ms_since(t0);
  printf("%s: %u face rows, %u blocks; the tree's first build %.3f ms\n", name, sc.tess.rows(),
         b.face_bvh().block_count(), build);

  /* a view from above and to the side */
  const double3 c((box.min[0] + box.max[0]) / 2, (box.min[1] + box.max[1]) / 2, (box.min[2] + box.max[2]) / 2);
  const double size = std::max({box.max[0] - box.min[0], box.max[1] - box.min[1], box.max[2] - box.min[2]});
  cd::View v;
  v.viewport[2] = 800;
  v.viewport[3] = 600;
  v.depthRange = cd::DepthRange::ZeroToOne;
  v.view = litestl::math::lookAt(double3(c[0] + 0.3 * size, c[1] - 0.5 * size, box.max[2] + size), c, double3(0, 0, 1));
  v.proj = litestl::math::perspective(1.0, 800.0 / 600.0, size * 1e-3, size * 10, v.depthRange, false);
  cd::ViewMath view;
  if (!view.set(v).ok()) {
    return;
  }
  cd::mat4d w;
  w.identity();
  cd::PickOptions po;
  po.radius = 4;

  const auto pick = [&](int i) {
    const cd::PickCursor cur(view, 250 + 37 * (i % 9), 180 + 41 * (i % 7), po);
    const cd::PickQuery q(cur, w);
    cd::PickSink s(q);
    sd::pick(b, q, s);
  };
  const auto region = [&](double half) {
    return [&, half](int i) {
      const double x = 250 + 37 * (i % 9), y = 180 + 41 * (i % 7);
      const cd::RegionQuery q(view.regionFromRect(x - half, y - half, x + half, y + half), w);
      (void)sd::elements_in_region(b, q, cd::ElementDomain::Face);
    };
  };
  const auto everything = [&](int) {
    const cd::RegionQuery q(view.regionFromRect(-400, -300, 1200, 900), w);
    (void)sd::elements_in_region(b, q, cd::ElementDomain::Face);
  };
  const auto nearest = [&](double radius) {
    return [&, radius](int i) {
      cd::NearestOptions o;
      o.domain = cd::ElementDomain::Face;
      const double3 p(box.min[0] + (0.1 + 0.09 * (i % 9)) * (box.max[0] - box.min[0]),
                      box.min[1] + (0.1 + 0.11 * (i % 7)) * (box.max[1] - box.min[1]), c[2]);
      const cd::NearQuery q(p, radius, o, w);
      cd::NearSink s(q);
      sd::closest_elements(b, q, s);
    };
  };

  /* taking the tree after one vertex moved, from a flushed TessCache: what
   * the tree adds to the refill */
  uint32_t vert = 0, seen = 0;
  const uint32_t live = b.complex().verts.live_count();
  b.complex().verts.for_each_live([&](uint32_t x) {
    if (seen++ == live / 2) {
      vert = x;
    }
  });
  std::vector<double> takes, refills;
  const auto move = [&](uint32_t vert) {
  takes.clear();
  refills.clear();
  const geom::Point<C> p0 = b.complex().pos(topo::VertRef(vert));
  for (int i = 0; i < 12; i++) {
    {
      auto ed = dcc::test_access::mutable_editor(b);
      ed->options().validate = topo::ValidateMode::None;
      geom::Point<C> p = p0;
      p[2] += i % 2 ? 0 : 1;
      if (!movable) {
        break;
      }
      if (ed->begin("move") != topo::EditCode::Ok || ed->set_position(topo::VertRef(vert), p) != topo::EditCode::Ok ||
          ed->commit() != topo::EditCode::Ok)
      {
        fprintf(stderr, "the move failed\n");
        return;
      }
    }
    t0 = bench::Clock::now();
    (void)sd::current(b);
    refills.push_back(bench::ms_since(t0));
    t0 = bench::Clock::now();
    (void)b.face_bvh();
    takes.push_back(bench::ms_since(t0));
  }
  };
  if (!also.is_none()) {
    move(also.i);
    printf("  after the large face's vertex moved: the refill %.3f ms, then the tree %.4f ms\n",
           bench::median(refills), bench::median(takes));
  }
  move(vert);
  const double take = movable ? bench::median(takes) : 0;
  printf("  after one vertex moved: the refill %.3f ms, then the tree %.4f ms\n", bench::median(refills), take);

  struct Row {
    const char *name;
    std::function<void(int)> query;
    int queries;
  };
  const Row rows[] = {{"pick", pick, 63},
                      {"region, 20 px", region(10), 63},
                      {"region, 200 px", region(100), 63},
                      {"region, everything", everything, 3},
                      {"nearest, 1 % radius", nearest(0.01 * size), 63},
                      {"nearest, 10 x radius", nearest(10 * size), 63},
                      {"nearest, unbounded", nearest(INFINITY), 3}};
  for (const Row &r : rows) {
    sc.face_search = dcc::FaceSearch::Scan;
    const double scan = best_ms(r.queries, r.query);
    sc.face_search = dcc::FaceSearch::Tree;
    r.query(0);
    const double tree = best_ms(r.queries, r.query);
    sc.face_search = dcc::FaceSearch::Auto; /* the tree is there: with the budget */
    const double both = best_ms(r.queries, r.query);
    printf("  %-22s scan %9.4f ms, tree %9.4f ms, with the budget %9.4f ms", r.name, scan, tree, both);
    if (movable && both < scan) {
      printf(" (pays after %.1f queries)", take / (scan - both));
    }
    printf("\n");
  }
  sc.face_search = dcc::FaceSearch::Auto;
}

} // namespace

int main()
{
  topo::register_column_types();
  for (const int n : {8, 11, 16, 23, 32, 45, 100, 316}) {
    topo::Complex<C> k;
    if (!bench::build_terrain(k, n)) {
      fprintf(stderr, "build_terrain failed\n");
      return 1;
    }
    char name[32];
    snprintf(name, sizeof(name), "sheet %d", n);
    run(name, std::move(k), true);
  }
  for (const int n : {12, 38}) {
    topo::Complex<C> k;
    if (!bench::build_city(k, n)) {
      fprintf(stderr, "build_city failed\n");
      return 1;
    }
    char name[32];
    snprintf(name, sizeof(name), "city %d", n);
    run(name, std::move(k), false); /* its faces are planar */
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
  const topo::VertRef grid = m.grid(2, 2);
  run("daylit road", std::move(m.k), true, grid);
  return 0;
}
