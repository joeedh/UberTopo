/* What a complex block's Spatial costs on the daylit road (plan
 * 2026-12-01-complex-spatial §2.3, §5): a refill of the bounds, the lazy face
 * fill, a cached localBounds, and nearest queries per domain. A drag refills
 * once per evaluated tick, so the refill is the number that matters. */

#include "ubertopo/dcc/complex_api.h"

#include "../gen/daylit_road_place.h"
#include "dcc_test_access.h"

#include <chrono>
#include <cstdio>

using namespace ubertopo;
namespace cd = coredcc;
namespace dr = ubertopo::test::gen::dr;
using C = double;

namespace {

struct Clock {
  std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  double lap()
  {
    const auto t = std::chrono::steady_clock::now();
    const double s = std::chrono::duration<double>(t - t0).count();
    t0 = t;
    return s;
  }
};

} // namespace

int main()
{
  topo::register_column_types();
  dr::Plan plan;
  if (const char *e = dr::plan_daylit(plan)) {
    fprintf(stderr, "plan_daylit: %s\n", e);
    return 1;
  }
  dr::Model<C> m;
  if (dr::build_terrain(m) != topo::EditCode::Ok) {
    fprintf(stderr, "build_terrain failed\n");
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
  uint32_t nv = 0, ne = 0, nf = 0;
  m.k.verts.for_each_live([&](uint32_t) { nv++; });
  m.k.edges.for_each_live([&](uint32_t) { ne++; });
  m.k.faces.for_each_live([&](uint32_t) { nf++; });

  { /* the refill's floor: a warm Skeleton, which FaceBvh::build pays too */
    Clock c0;
    for (int i = 0; i < 3; i++) {
      topo::Skeleton<C> sk(m.k);
      sk.warm();
    }
    printf("Skeleton warm alone: %.3f ms\n", 1e3 * c0.lap() / 3);
  }
  { /* a full refill's parts, on a bare skeleton */
    Clock c0;
    topo::Skeleton<C> sk(m.k);
    const double t_new = c0.lap();
    const auto &cv = m.k.edges.template get<".e.curve">();
    uint32_t curved = 0;
    m.k.edges.for_each_live([&](uint32_t e) {
      if (!cv[e].none()) {
        curved++;
        (void)sk.interior(topo::EdgeRef(e));
      }
    });
    const double t_edges = c0.lap();
    const uint32_t after_edges = sk.extra_count();
    topo::FacePoints<C> fp;
    m.k.faces.for_each_live([&](uint32_t f) { (void)fp.gather(m.k, topo::FaceRef(f), sk); });
    const double t_gather = c0.lap();
    m.k.faces.for_each_live([&](uint32_t f) { (void)sk.face_points(topo::FaceRef(f)); });
    const double t_samples = c0.lap();
    printf("phases: skeleton %.1f ms, %u curved edges %.1f ms (%u points), gather %.1f ms, samples %.1f ms (%u points)\n", 1e3 * t_new, curved,
           1e3 * t_edges, after_edges, 1e3 * t_gather, 1e3 * t_samples, sk.extra_count() - after_edges);
  }
  cd::Runtime rt;
  cd::Library lib(&rt);
  if (!dcc::register_complex(rt).ok()) {
    fprintf(stderr, "register_complex failed\n");
    return 1;
  }
  cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(lib, "road", std::move(m.k));
  if (!h.ok()) {
    return 1;
  }
  cd::Spatial sp = lib.query<cd::Spatial>(*h);
  cd::Invalidation inv = lib.query<cd::Invalidation>(*h);
  const dcc::ComplexBlock<C> &b = *dcc::complex_block<C>(lib, *h);

  constexpr int kRounds = 20;
  Clock clk;
  double refill = 0, faces = 0, cached = 0;
  cd::Box3d box;
  for (int i = 0; i < kRounds; i++) {
    inv.invalidate(0);
    clk.lap();
    box = sp.localBounds();
    refill += clk.lap();
    box = sp.localBounds();
    cached += clk.lap();
    cd::NearestOptions o;
    o.domain = cd::ElementDomain::Face;
    const cd::NearQuery q(litestl::math::double3(0, 0, 0), 1.0, o, [] {
      cd::mat4d w;
      w.identity();
      return w;
    }());
    cd::NearSink s(q);
    clk.lap();
    sp.closestElements(q, s);
    faces += clk.lap();
  }
  printf("daylit road: %u verts, %u edges, %u faces\n", nv, ne, nf);
  printf("box: (%.1f %.1f %.1f) - (%.1f %.1f %.1f)\n", box.min[0], box.min[1], box.min[2], box.max[0], box.max[1],
         box.max[2]);
  printf("full refill (everything flattened and sampled): %.3f ms\n", 1e3 * refill / kRounds);
  printf("first Face query after it (T(f) of every face): %.3f ms\n", 1e3 * faces / kRounds);
  printf("cached localBounds (stamp check): %.4f ms\n", 1e3 * cached / kRounds);

  /* a drag tick: one vertex moved through the editor, then the refill, which
   * samples only the faces around it again; and the same after its undo */
  {
    dcc::ComplexBlock<C> &mb = *dcc::complex_block<C>(lib, *h);
    uint32_t mid = 0, seen = 0;
    b.complex().verts.for_each_live([&](uint32_t v) {
      if (seen++ == nv / 2) {
        mid = v;
      }
    });
    const geom::Point<C> p0 = b.complex().pos(topo::VertRef(mid));
    const uint64_t s0 = b.spatial_cache().face_samples, e0 = b.spatial_cache().edge_flattens;
    double tick = 0, undo = 0;
    constexpr int kTicks = 10;
    for (int i = 0; i < kTicks; i++) {
      auto ed = dcc::test_access::mutable_editor(mb);
      ed->options().validate = topo::ValidateMode::None; /* as placed; a tick measures the refill */
      geom::Point<C> p = p0;
      p[2] += 0.01 * (i + 1);
      topo::EditCode c = ed->begin("tick");
      if (c == topo::EditCode::Ok) {
        c = ed->set_position(topo::VertRef(mid), p);
        if (c == topo::EditCode::Ok) {
          c = ed->commit();
        }
        else {
          (void)ed->rollback();
        }
      }
      if (c != topo::EditCode::Ok) {
        fprintf(stderr, "the vertex move failed: %s (%s)\n", topo::edit_code_name(c),
                ed->report().detail ? ed->report().detail : "");
        return 1;
      }
      clk.lap();
      box = sp.localBounds();
      tick += clk.lap();
      if (ed->undo() != topo::EditCode::Ok) {
        fprintf(stderr, "the undo failed\n");
        return 1;
      }
      clk.lap();
      box = sp.localBounds();
      undo += clk.lap();
    }
    printf("refill after moving one vertex: %.3f ms (per refill: %.1f edges flattened, %.1f faces sampled)\n",
           1e3 * tick / kTicks, double(b.spatial_cache().edge_flattens - e0) / (2 * kTicks),
           double(b.spatial_cache().face_samples - s0) / (2 * kTicks));
    printf("refill after its undo: %.3f ms\n", 1e3 * undo / kTicks);
  }

  /* nearest queries on a filled cache, per domain */
  const cd::ElementDomain doms[3] = {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face};
  const char *names[3] = {"Point", "Edge", "Face"};
  for (int d = 0; d < 3; d++) {
    constexpr int kQueries = 200;
    clk.lap();
    for (int i = 0; i < kQueries; i++) {
      cd::NearestOptions o;
      o.domain = doms[d];
      const double t = double(i) / kQueries;
      const litestl::math::double3 p(box.min[0] + t * (box.max[0] - box.min[0]),
                                     box.min[1] + (1 - t) * (box.max[1] - box.min[1]), (box.min[2] + box.max[2]) / 2);
      cd::mat4d w;
      w.identity();
      const cd::NearQuery q(p, INFINITY, o, w);
      cd::NearSink s(q);
      sp.closestElements(q, s);
    }
    printf("nearest %s, unbounded radius: %.3f ms per query\n", names[d], 1e3 * clk.lap() / kQueries);
  }
  return 0;
}
