/* The complex block's one TessCache (plan 2026-12-02-uv-generation §4.3,
 * W1c) on the daylit road: Spatial reads a copy of the block's editor's
 * EditTess, and TessCache::refresh (W1b) on a cache of its own stands as the
 * oracle for what changed. On the same edits:
 *  - a vertex dragged through the block's editor (two vertices, each moved
 *    and undone): the editor's flush makes again exactly the faces whose
 *    entries refresh finds changed, and Spatial's copy then equals the
 *    editor's cache;
 *  - the first fill: Spatial's first refill, which builds the editor's cache,
 *    against refresh's first fill;
 *  - the caches then equal a fresh build.
 * Prints the times (W1b printed Spatial's own keyed refill and T(f) here,
 * 1.8-1.9 ms and 3.2-3.3 ms a tick). With --times the best of several rounds
 * is taken, as other builds may load the machine. */

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/topo/tess_cache.h"

#include "../gen/daylit_road_place.h"
#include "../support/tess_cache_check.h"
#include "../ut_test.h"
#include "dcc_test_access.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

using namespace ubertopo;
namespace cd = coredcc;
namespace dr = ubertopo::test::gen::dr;
namespace sd = ubertopo::dcc::spatial_detail;
namespace util = litestl::util;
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

/* the live faces whose Spatial entry was made again by the last refill:
 * their T(f) isn't filled yet */
bool same_list(const util::Vector<uint32_t> &a, const util::Vector<uint32_t> &b)
{
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

} // namespace

int main(int argc, char **)
{
  const int rounds = argc > 1 ? 3 : 1;
  topo::register_column_types();
  litestl::task::ScopedBandCount bands(4);
  dr::Plan plan;
  if (const char *e = dr::plan_daylit(plan)) {
    fprintf(stderr, "plan_daylit: %s\n", e);
    UT_CHECK(false);
    return ut_test_end();
  }
  dr::Model<C> m;
  UT_CHECK(dr::build_terrain(m) == topo::EditCode::Ok);
  {
    topo::EditorOptions opt;
    opt.validate = topo::ValidateMode::None;
    topo::Editor<C> ed(m.k, &m.j, nullptr, opt);
    UT_CHECK(dr::place_daylit(ed, m, plan) == topo::EditCode::Ok);
  }
  /* the vertices dragged: the bench's (the middle live row) and a terrain
   * grid vertex */
  uint32_t nv = 0;
  m.k.verts.for_each_live([&](uint32_t) { nv++; });
  uint32_t mid = 0, seen = 0;
  m.k.verts.for_each_live([&](uint32_t v) {
    if (seen++ == nv / 2) {
      mid = v;
    }
  });
  const topo::VertRef drag[2] = {topo::VertRef(mid), m.grid(2, 2)};
  const char *names[2] = {"middle", "terrain"};

  cd::Runtime rt;
  cd::Library lib(&rt);
  UT_CHECK(dcc::register_complex(rt).ok());
  cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(lib, "road", std::move(m.k));
  UT_CHECK(h.ok());
  if (!h.ok()) {
    return ut_test_end();
  }
  dcc::ComplexBlock<C> &b = *dcc::complex_block<C>(lib, *h);
  const topo::Complex<C> &k = b.complex();
  Clock clk;

  /* the first fill: Spatial's first refill builds the editor's cache */
  clk.lap();
  (void)b.tess();
  const double fill_cache = clk.lap();
  (void)sd::current(b);
  const double fill_spatial = fill_cache + clk.lap();
  UT_CHECK(b.editor().tess_builds() == 1);
  double fill_refresh = 1e30;
  topo::TessCache<C> tc;
  for (int round = 0; round < rounds; round++) {
    topo::TessCache<C> t;
    clk.lap();
    const topo::TessRefresh r = t.refresh(k);
    fill_refresh = std::min(fill_refresh, clk.lap());
    UT_CHECK(r.full);
    tc = std::move(t);
  }
  printf("first fill: Spatial %.1f ms (the editor's cache built %.1f ms, then the refill); refresh %.1f ms\n",
         1e3 * fill_spatial, 1e3 * fill_cache, 1e3 * fill_refresh);

  /* drags: each tick moves the vertex, then Spatial refills (flushing the
   * editor's cache) and the oracle refreshes; the undo likewise */
  for (int which = 0; which < 2; which++) {
    const topo::VertRef v = drag[which];
    const geom::Point<C> p0 = k.pos(v);
    double t_spatial = 1e30, t_refresh = 1e30, t_flush = 0;
    size_t faces = 0;
    int differ = 0;
    const int kTicks = 2 * rounds;
    for (int i = 0; i < 2 * kTicks; i++) {
      {
        auto ed = dcc::test_access::mutable_editor(b);
        ed->options().validate = topo::ValidateMode::None;
        topo::EditCode c = topo::EditCode::Ok;
        if (i % 2 == 0) {
          geom::Point<C> p = p0;
          p[2] += 0.01 * (i / 2 + 1);
          c = ed->begin("tick");
          if (c == topo::EditCode::Ok) {
            c = ed->set_position(v, p);
            if (c == topo::EditCode::Ok) {
              c = ed->commit();
            }
            else {
              (void)ed->rollback();
            }
          }
        }
        else {
          c = ed->undo();
        }
        if (c != topo::EditCode::Ok) {
          fprintf(stderr, "the %s vertex's %s failed: %s\n", names[which], i % 2 ? "undo" : "move",
                  topo::edit_code_name(c));
          UT_CHECK(false);
          return ut_test_end();
        }
      }
      /* the editor's flush first, timed apart; Spatial's refill then finds
       * the cache flushed, so the sum is a refill's cost */
      clk.lap();
      (void)b.tess();
      const double tf = clk.lap();
      const dcc::SpatialCache<C> &sc = sd::current(b);
      const double ts = tf + clk.lap();
      const topo::TessRefresh r = tc.refresh(k);
      const double tr = clk.lap();
      if (ts < t_spatial) {
        t_flush = tf;
      }
      t_spatial = std::min(t_spatial, ts);
      t_refresh = std::min(t_refresh, tr);
      const topo::TessUpdate &u = b.editor().tess_last_update();
      differ += !same_list(u.changed, r.changed) || u.full || r.full;
      differ += !sc.tess.same_as(b.tess()); /* the copy is the editor's cache */
      faces = u.changed.size();
    }
    UT_CHECK(differ == 0);
    printf("%s vertex (%zu faces made again): Spatial %.2f ms (the editor's flush %.2f ms, then the refill); "
           "refresh %.2f ms\n",
           names[which], faces, 1e3 * t_spatial, 1e3 * t_flush, 1e3 * t_refresh);
  }
  topo::TessCache<C> fresh;
  fresh.build(k);
  UT_CHECK(tc.same_entries(fresh) && b.tess().same_entries(fresh) && test::check_cache<C>(k, b.tess()) == 0);
  UT_CHECK(b.editor().tess_builds() == 1 && b.editor().face_bvh_stale_rebuilds() == 0);
  return ut_test_end();
}
