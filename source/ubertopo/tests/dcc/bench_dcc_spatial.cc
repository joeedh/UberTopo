/* What a complex block's Spatial costs on the daylit road (plan
 * 2026-12-01-complex-spatial §2.3, §5): a refill of the bounds, the lazy face
 * fill, a cached localBounds, and nearest queries per domain. A drag refills
 * once per evaluated tick, so the refill is the number that matters. */

#include "ubertopo/dcc/complex_api.h"

#include "../gen/daylit_road_place.h"
#include "dcc_test_access.h"

#include "coredcc/draw/view.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/io/load.h"
#include "coredcc/scene/pick.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

using namespace ubertopo;
namespace cd = coredcc;
namespace dr = ubertopo::test::gen::dr;
using C = double;
using double3 = litestl::math::double3;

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

  /* a drag tick: one vertex moved through the editor, then the refill, whose
   * flush of the editor's TessCache triangulates only the faces around it
   * again; and the same after its undo */
  {
    dcc::ComplexBlock<C> &mb = *dcc::complex_block<C>(lib, *h);
    uint32_t mid = 0, seen = 0;
    b.complex().verts.for_each_live([&](uint32_t v) {
      if (seen++ == nv / 2) {
        mid = v;
      }
    });
    const geom::Point<C> p0 = b.complex().pos(topo::VertRef(mid));
    const uint64_t e0 = b.spatial_cache().edge_flattens;
    uint64_t retess = 0; /* faces the editor's TessCache made again (W1c) */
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
      retess += b.editor().tess_last_update().changed.size();
      if (ed->undo() != topo::EditCode::Ok) {
        fprintf(stderr, "the undo failed\n");
        return 1;
      }
      clk.lap();
      box = sp.localBounds();
      undo += clk.lap();
      retess += b.editor().tess_last_update().changed.size();
    }
    printf("refill after moving one vertex: %.3f ms (per refill: %.1f edges flattened, %.1f faces triangulated "
           "again)\n",
           1e3 * tick / kTicks, double(b.spatial_cache().edge_flattens - e0) / (2 * kTicks),
           double(retess) / (2 * kTicks));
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

  /* picks (plan 2026-12-02-complex-pick §3): a view from above; the first
   * pick after a refill, which fills T(f); picks over the road's middle and
   * over the terrain alone; and culled against unculled sinks */
  {
    const double3 c((box.min[0] + box.max[0]) / 2, (box.min[1] + box.max[1]) / 2, (box.min[2] + box.max[2]) / 2);
    const double size = std::max(box.max[0] - box.min[0], box.max[1] - box.min[1]);
    cd::View v;
    v.viewport[2] = 800;
    v.viewport[3] = 600;
    v.depthRange = cd::DepthRange::ZeroToOne;
    v.view = litestl::math::lookAt(double3(c[0], c[1], box.max[2] + size), c, double3(0, 1, 0));
    v.proj = litestl::math::perspective(1.0, 800.0 / 600.0, size * 1e-3, size * 10, v.depthRange, false);
    cd::ViewMath view;
    if (!view.set(v).ok()) {
      fprintf(stderr, "view failed\n");
      return 1;
    }
    cd::mat4d w;
    w.identity();
    cd::PickOptions o;
    o.radius = 4;
    inv.invalidate(0);
    (void)sp.localBounds();
    clk.lap();
    {
      const cd::PickCursor cur(view, 400, 300, o);
      const cd::PickQuery q(cur, w);
      cd::PickSink s(q);
      sp.pick(q, s);
    }
    printf("first pick after a refill (fills T(f)): %.3f ms\n", 1e3 * clk.lap());
    constexpr int kPicks = 100;
    const double xs[2] = {400, 150}, ys[2] = {300, 50}; /* the terrain spans about x 126-674, y 26-574 */
    const char *where[2] = {"the middle (road)", "a corner (terrain)"};
    for (int i = 0; i < 2; i++) {
      size_t kept = 0;
      clk.lap();
      for (int n = 0; n < kPicks; n++) {
        const cd::PickCursor cur(view, xs[i] + n % 10, ys[i] + n / 10, o);
        const cd::PickQuery q(cur, w);
        cd::PickSink s(q);
        sp.pick(q, s);
        kept += s.kept().size();
      }
      printf("pick over %s, cache warm: %.3f ms (%.1f kept)\n", where[i], 1e3 * clk.lap() / kPicks,
             double(kept) / kPicks);
    }
    /* culling against no culling, on a grid of cursors */
    int same = 0, with_hits = 0, total = 0;
    double t_all = 0;
    cd::PickOptions wide;
    wide.radius = 6;
    for (int gy = 0; gy < 6; gy++) {
      for (int gx = 0; gx < 8; gx++) {
        const cd::PickCursor cur(view, 50 + 100 * gx, 50 + 100 * gy, wide);
        const cd::PickQuery q(cur, w);
        cd::PickSink a(q), all(q);
        dcc::spatial_detail::pick(b, q, a, true);
        clk.lap();
        dcc::spatial_detail::pick(b, q, all, false);
        t_all += clk.lap();
        bool eq = a.kept().size() == all.kept().size();
        for (int i = 0; eq && i < a.kept().size(); i++) {
          const cd::PickHit &x = a.kept()[i].hit, &y = all.kept()[i].hit;
          eq = x.domain == y.domain && x.element == y.element && x.distance == y.distance &&
               x.viewDistance == y.viewDistance;
        }
        same += eq;
        with_hits += a.kept().size() > 0;
        total++;
      }
    }
    printf("culled == unculled: %d of %d cursors (%d with hits); an unculled pick: %.3f ms\n", same, total, with_hits,
           1e3 * t_all / total);
    if (same != total) {
      fprintf(stderr, "culling changed what the sink keeps\n");
      return 1;
    }

    /* regions (plan 2026-12-03-complex-region §3): the first after a refill,
     * then warm boxes over half the image (the road), over a corner (terrain)
     * and over everything, through the slot; and culled against unculled */
    const cd::ElementDomain doms[3] = {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face};
    const char *dnames[3] = {"Point", "Edge", "Face"};
    inv.invalidate(0);
    (void)sp.localBounds();
    clk.lap();
    {
      const cd::RegionQuery q(view.regionFromRect(200, 150, 600, 450), w);
      (void)sp.elementsInRegion(q, cd::ElementDomain::Face);
    }
    printf("first Face region after a refill (fills T(f)): %.3f ms\n", 1e3 * clk.lap());
    const double rects[3][4] = {{200, 150, 600, 450}, {130, 30, 230, 130}, {0, 0, 800, 600}};
    const char *rnames[3] = {"half the image (road)", "a corner (terrain)", "everything"};
    for (int i = 0; i < 3; i++) {
      const cd::RegionQuery q(view.regionFromRect(rects[i][0], rects[i][1], rects[i][2], rects[i][3]), w);
      for (int d = 0; d < 3; d++) {
        constexpr int kRegions = 20;
        size_t found = 0;
        clk.lap();
        for (int n = 0; n < kRegions; n++) {
          found = sp.elementsInRegion(q, doms[d]).size();
        }
        printf("region over %s, %s: %.3f ms (%zu found)\n", rnames[i], dnames[d], 1e3 * clk.lap() / kRegions, found);
      }
    }
    int rsame = 0, rtotal = 0;
    double r_all = 0;
    for (int gy = 0; gy < 6; gy++) {
      for (int gx = 0; gx < 8; gx++) {
        const double x = 50 + 100 * gx, y = 50 + 100 * gy, hw = 10 + 15 * gx, hh = 10 + 10 * gy;
        const cd::RegionQuery q(view.regionFromRect(x - hw, y - hh, x + hw, y + hh), w);
        for (int d = 0; d < 3; d++) {
          const auto a = dcc::spatial_detail::elements_in_region(b, q, doms[d], true);
          clk.lap();
          const auto all = dcc::spatial_detail::elements_in_region(b, q, doms[d], false);
          r_all += clk.lap();
          bool eq = a.size() == all.size();
          for (int k = 0; eq && k < a.size(); k++) {
            eq = a[k] == all[k];
          }
          rsame += eq;
          rtotal++;
        }
      }
    }
    printf("region culled == unculled: %d of %d; an unculled region: %.3f ms\n", rsame, rtotal, 1e3 * r_all / rtotal);
    if (rsame != rtotal) {
      fprintf(stderr, "culling changed a region's answer\n");
      return 1;
    }
  }

  /* saving and loading (plan 2026-12-03-complex-serialize §3): the payload,
   * serialize and deserialize with and without validation, and a whole
   * saveLibrary / loadLibrary */
  {
    constexpr int kIo = 5;
    cd::Result<cd::BlockPayload> p = cd::writePayload(lib, *h);
    if (!p.ok()) {
      fprintf(stderr, "writePayload: %s\n", p.status().message());
      return 1;
    }
    printf("payload: %.2f MB; the complex in memory: %.2f MB\n", double(p->bytes.size()) / 1e6,
           double(dcc::complex_bytes(b.complex())) / 1e6);
    clk.lap();
    for (int i = 0; i < kIo; i++) {
      (void)cd::writePayload(lib, *h);
    }
    printf("serialize: %.1f ms\n", 1e3 * clk.lap() / kIo);
    double t_load = 0;
    for (int i = 0; i < kIo; i++) {
      cd::Result<cd::BlockHandle> e = lib.create(dcc::complex_type<C>(), "loaded", nullptr);
      clk.lap();
      const cd::Status s = cd::readPayload(lib, *e, *p);
      t_load += clk.lap();
      if (!s.ok()) {
        fprintf(stderr, "readPayload: %s\n", s.message());
        return 1;
      }
    }
    printf("deserialize (with validation): %.1f ms\n", 1e3 * t_load / kIo);
    {
      const std::span<const uint8_t> stream(p->bytes.data() + 4, p->bytes.size() - 4);
      topo::ReadOptions o = dcc::ComplexProvider<C>::read_options();
      double t[2] = {0, 0};
      for (int v = 0; v < 2; v++) {
        o.validate = v == 1;
        for (int i = 0; i < kIo; i++) {
          topo::Complex<C> k;
          litestl::io::ByteReader r(stream.data(), stream.size());
          clk.lap();
          if (!topo::read(k, r, o)) {
            fprintf(stderr, "topo::read failed\n");
            return 1;
          }
          t[v] += clk.lap();
        }
      }
      printf("topo::read: %.1f ms; with validation %.1f ms\n", 1e3 * t[0] / kIo, 1e3 * t[1] / kIo);
    }
    cd::Library one(&rt);
    cd::Result<cd::BlockHandle> h1 = dcc::create_complex_block<C>(one, "road", topo::Complex<C>(b.complex()));
    one.setFlag(*h1, cd::BlockFlags::FakeUser, true);
    clk.lap();
    cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(one);
    const double t_save = clk.lap();
    if (!file.ok()) {
      fprintf(stderr, "saveLibrary: %s\n", file.status().message());
      return 1;
    }
    cd::Library two(&rt);
    clk.lap();
    cd::Result<cd::LoadReport> lr =
        cd::detail::loadLibrary(two, std::span<const uint8_t>(file->data(), file->size()), {});
    const double t_loadlib = clk.lap();
    if (!lr.ok() || lr->missingType != 0) {
      fprintf(stderr, "loadLibrary failed\n");
      return 1;
    }
    printf("saveLibrary: %.1f ms (%.2f MB file); loadLibrary: %.1f ms\n", 1e3 * t_save, double(file->size()) / 1e6,
           1e3 * t_loadlib);
  }
  return 0;
}
