/* TessCache::refresh against the complex block's Spatial on the daylit road
 * (plan 2026-12-02-uv-generation §4.3, W1b). Spatial keeps its own keyed T(f)
 * copy today; refresh is meant to replace it (W1c), so on the same edits:
 *  - a vertex dragged through the block's editor (two vertices, each moved
 *    and undone): refresh triangulates exactly the faces whose Spatial
 *    entries were made again, and takes no longer than Spatial's refill
 *    plus its T(f) of those faces;
 *  - the first fill: refresh builds every T(f) eagerly, where Spatial fills
 *    T(f) at the first Face query, so both are measured to the end of T(f);
 *  - the cache then equals a fresh build.
 * Prints both times. The best of several rounds is compared, interleaved, as
 * other builds may load the machine. */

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
util::Vector<uint32_t> spatial_rebuilt(const dcc::ComplexBlock<C> &b)
{
  util::Vector<uint32_t> out;
  const auto &fe = b.spatial_cache().face_entries;
  for (int f = 0; f < fe.size(); f++) {
    if (fe[f].live && !fe[f].tess_filled) {
      out.append(uint32_t(f));
    }
  }
  return out;
}

bool same_list(const util::Vector<uint32_t> &a, const util::Vector<uint32_t> &b)
{
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

} // namespace

int main()
{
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

  /* the first fill, both to the end of T(f) */
  double fill_spatial = 1e30, fill_refresh = 1e30;
  topo::TessCache<C> tc;
  for (int round = 0; round < 3; round++) {
    b.spatial_cache().drop();
    clk.lap();
    (void)sd::current_faces(b);
    fill_spatial = std::min(fill_spatial, clk.lap());
    topo::TessCache<C> t;
    clk.lap();
    const topo::TessRefresh r = t.refresh(k);
    fill_refresh = std::min(fill_refresh, clk.lap());
    UT_CHECK(r.full);
    tc = std::move(t);
  }
  printf("first fill: Spatial (refill, then T(f) at the first Face query) %.1f ms; refresh %.1f ms\n",
         1e3 * fill_spatial, 1e3 * fill_refresh);
  UT_CHECK(fill_refresh <= fill_spatial);

  /* drags: each tick moves the vertex, then each cache catches up; the undo
   * likewise */
  for (int which = 0; which < 2; which++) {
    const topo::VertRef v = drag[which];
    const geom::Point<C> p0 = k.pos(v);
    double t_spatial = 1e30, t_refill = 1e30, t_refresh = 1e30;
    size_t faces = 0;
    uint32_t flattened = 0;
    int differ = 0;
    constexpr int kTicks = 6;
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
      clk.lap();
      (void)sd::current(b);
      const double refill = clk.lap();
      const util::Vector<uint32_t> want = spatial_rebuilt(b);
      clk.lap();
      (void)sd::current_faces(b);
      const double tf = clk.lap();
      const topo::TessRefresh r = tc.refresh(k);
      const double tr = clk.lap();
      t_refill = std::min(t_refill, refill);
      t_spatial = std::min(t_spatial, refill + tf);
      t_refresh = std::min(t_refresh, tr);
      differ += !same_list(r.rebuilt, want);
      UT_CHECK(!r.full && r.changed.size() <= r.rebuilt.size() && want.size() > 0);
      faces = want.size();
      flattened = r.flattened;
    }
    UT_CHECK(differ == 0);
    printf("%s vertex (%zu faces, %u curved edges flattened): Spatial %.2f ms (refill %.2f ms, then T(f)); "
           "refresh %.2f ms\n",
           names[which], faces, flattened, 1e3 * t_spatial, 1e3 * t_refill, 1e3 * t_refresh);
    UT_CHECK(t_refresh <= t_spatial);
  }
  topo::TessCache<C> fresh;
  fresh.build(k);
  UT_CHECK(tc.same_entries(fresh) && test::check_cache<C>(k, tc) == 0);
  return ut_test_end();
}
