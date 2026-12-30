/* TessCache on the daylit road (plan 2026-12-02-uv-generation W1; the model
 * of plan P4c §6, gen/daylit_road_place.h), in double:
 *  - every face as FaceTess makes it (tess_cache_check.h): all Surfaced
 *    (the road's faces carry its surface), many with curved edges, most
 *    with interior points, and no NoTess;
 *  - the same bytes at 1 and 4 bands;
 *  - an update with every row and nothing changed reports nothing; a
 *    terrain vertex moved by hand reports exactly the faces at it, and the
 *    cache then equals a fresh build;
 *  - refresh (W1b): the first one equals build() byte for byte, at 1 and 4
 *    bands; one with nothing changed does nothing; after a terrain vertex
 *    or a road vertex moved it triangulates exactly the faces at the vertex,
 *    flattens only the curved edges at it, and equals a fresh build.
 *  - FaceBvh built from the cache (W1c) equals one built as before, from
 *    FaceTess face by face (support/bvh_legacy.h), byte for byte.
 * Prints the build, update and refresh times next to FaceBvh::build's, from
 * the built cache and as before W1c; --times takes the best of several rounds. */

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "gen/daylit_road_place.h"
#include "litestl/util/task.h"
#include "support/bvh_legacy.h"
#include "support/tess_cache_check.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/tess_cache.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
namespace dr = ubertopo::test::gen::dr;
namespace util = litestl::util;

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

util::Vector<uint32_t> faces_at(const Complex<double> &k, VertRef v)
{
  util::Vector<uint32_t> out;
  k.faces.for_each_live([&](uint32_t f) {
    bool at = false;
    k.for_each_loop(FaceRef(f), [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef c) { at = at || k.start_vert(c) == v; }); });
    if (at) {
      out.append(f);
    }
  });
  return out;
}

} // namespace

int main(int argc, char **)
{
  const int rounds = argc > 1 ? 3 : 1;
  topo::register_column_types();
  litestl::task::ScopedBandCount bands(4);
  Clock clk;
  dr::Plan plan;
  if (const char *e = dr::plan_daylit(plan)) {
    fprintf(stderr, "plan_daylit: %s\n", e);
    UT_CHECK(false);
    return ut_test_end();
  }
  dr::Model<double> m;
  UT_CHECK(dr::build_terrain(m) == EditCode::Ok);
  {
    EditorOptions opt;
    opt.validate = ValidateMode::None;
    Editor<double> ed(m.k, &m.j, nullptr, opt);
    UT_CHECK(dr::place_daylit(ed, m, plan) == EditCode::Ok);
  }
  Complex<double> &k = m.k;
  printf("model: %u faces, %.1f s\n", k.faces.live_count(), clk.lap());

  TessCache<double> tc;
  double t_build = 1e30, t_bvh = 1e30, t_legacy = 1e30;
  bool same_bvh = true;
  for (int i = 0; i < rounds; i++) {
    clk.lap();
    tc.build(k);
    t_build = std::min(t_build, clk.lap());
    FaceBvh<double> b;
    b.build(k, tc);
    t_bvh = std::min(t_bvh, clk.lap());
    const FaceBvh<double> legacy = test::legacy_face_bvh<double>(k);
    t_legacy = std::min(t_legacy, clk.lap());
    same_bvh = same_bvh && b.same_as(legacy);
  }
  UT_CHECK(same_bvh);
  printf("FaceBvh from the cache %.1f ms; as before W1c (FaceTess, one thread) %.1f ms; the same tree: %d\n",
         1e3 * t_bvh, 1e3 * t_legacy, int(same_bvh));
  test::TessCounts n;
  UT_CHECK(test::check_cache<double>(k, tc, &n) == 0);
  printf("statuses: Ok %u, Curved %u, Surfaced %u, NoTess %u; %u corners (%u interior, on %u faces), %u triangles\n",
         n[TessFaceStatus::Ok], n[TessFaceStatus::Curved], n[TessFaceStatus::Surfaced], n[TessFaceStatus::NoTess],
         n.corners, n.interior_points, n.faces_with_interior, n.tris);
  printf("pages: %u (%llu bytes), slot pages %u\n", tc.page_count(), (unsigned long long)tc.live_bytes(),
         tc.slot_page_count());
  /* every face has a surface (the road's too), so none is Curved, though many have curved edges */
  uint32_t curved_edges = 0;
  const auto &cv = k.edges.template get<".e.curve">();
  k.faces.for_each_live([&](uint32_t f) {
    bool any = false;
    for (const uint32_t c : tc.coedges(f).first(tc.loop_end(f))) {
      any = any || !cv[k.edge_of(CoedgeRef(c)).i].none();
    }
    curved_edges += any;
  });
  printf("faces with a curved edge: %u\n", curved_edges);
  UT_CHECK(n[TessFaceStatus::Surfaced] == k.faces.live_count() && n[TessFaceStatus::NoTess] == 0 && curved_edges > 0);
  UT_CHECK(n.faces_with_interior > 0 && n.interior_points > 0);
  /* the same bytes at one band and at four */
  {
    TessCache<double> t1, t4;
    {
      litestl::task::ScopedBandCount one(1);
      t1.build(k);
    }
    t4.build(k);
    UT_CHECK(t1.same_as(t4) && t1.same_entries(tc));
  }
  /* nothing changed: nothing reported */
  util::Vector<uint32_t> rows;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    rows.append(f);
  }
  const TessCache<double> before = tc;
  clk.lap();
  const TessUpdate same = tc.update(k, std::span<const uint32_t>(rows.data(), rows.size()));
  const double t_same = clk.lap();
  UT_CHECK(same.changed.size() == 0 && tc.same_as(before));
  /* a terrain vertex moved by hand */
  const VertRef v = m.grid(1, 1);
  const util::Vector<uint32_t> at = faces_at(k, v);
  auto p = k.pos(v);
  p[2] += 0.25;
  k.verts.template get<"pos">().set(v.i, p);
  clk.lap();
  const TessUpdate up = tc.update(k, std::span<const uint32_t>(at.data(), at.size()));
  const double t_up = clk.lap();
  UT_CHECK(at.size() >= 2 && up.changed.size() == at.size() && std::equal(at.begin(), at.end(), up.changed.begin()));
  TessCache<double> fresh;
  fresh.build(k);
  UT_CHECK(tc.current(k) && tc.same_entries(fresh));
  printf("TessCache::build %.1f ms (FaceBvh::build from it %.1f ms); update of every row, unchanged, %.1f ms; of the %zu "
         "faces at a vertex %.2f ms\n",
         1e3 * t_build, 1e3 * t_bvh, 1e3 * t_same, size_t(at.size()), 1e3 * t_up);

  /* refresh: the first fill, as build() makes it */
  TessCache<double> rc;
  double t_first = 1e30;
  for (int i = 0; i < rounds; i++) {
    TessCache<double> t;
    clk.lap();
    const TessRefresh r = t.refresh(k);
    t_first = std::min(t_first, clk.lap());
    UT_CHECK(r.full && t.same_as(fresh));
    rc = std::move(t);
  }
  {
    litestl::task::ScopedBandCount one(1);
    TessCache<double> t1;
    t1.refresh(k);
    UT_CHECK(t1.same_as(rc));
  }
  clk.lap();
  const TessRefresh none = rc.refresh(k);
  const double t_none = clk.lap();
  UT_CHECK(!none.full && none.rebuilt.size() == 0 && none.changed.size() == 0);
  /* a terrain vertex, then a vertex on a curved edge, each moved up and back */
  const auto &ecv = k.edges.template get<".e.curve">();
  VertRef road;
  for (uint32_t e = 0; e < k.edges.capacity() && road.i == NONE; e++) {
    if (k.edges.live(e) && !ecv[e].none()) {
      road = k.edge_verts(EdgeRef(e))[0];
    }
  }
  const VertRef moved[2] = {m.grid(2, 2), road};
  const char *names[2] = {"terrain", "road"};
  for (int which = 0; which < 2; which++) {
    const VertRef w = moved[which];
    const util::Vector<uint32_t> fw = faces_at(k, w);
    uint32_t curved_at = 0;
    for (uint32_t e = 0; e < k.edges.capacity(); e++) {
      if (k.edges.live(e) && !ecv[e].none()) {
        const auto vs = k.edge_verts(EdgeRef(e));
        curved_at += vs[0] == w || vs[1] == w;
      }
    }
    double t_drag = 1e30;
    uint32_t flattened = 0;
    for (int step = 0; step < 2 * rounds; step++) {
      auto q = k.pos(w);
      q[2] += step % 2 == 0 ? 0.25 : -0.25;
      k.verts.template get<"pos">().set(w.i, q);
      clk.lap();
      const TessRefresh r = rc.refresh(k);
      t_drag = std::min(t_drag, clk.lap());
      UT_CHECK(!r.full && r.rebuilt.size() == fw.size() && std::equal(fw.begin(), fw.end(), r.rebuilt.begin()));
      UT_CHECK(r.changed.size() == fw.size() && r.flattened == curved_at);
      flattened = r.flattened;
    }
    TessCache<double> f2;
    f2.build(k);
    UT_CHECK(rc.same_entries(f2) && test::check_cache<double>(k, rc) == 0);
    printf("refresh after a %s vertex moved: %.2f ms (%zu faces, %u curved edges flattened)\n", names[which],
           1e3 * t_drag, size_t(fw.size()), flattened);
  }
  printf("refresh: first fill %.1f ms; nothing changed %.3f ms\n", 1e3 * t_first, 1e3 * t_none);
  return ut_test_end();
}
