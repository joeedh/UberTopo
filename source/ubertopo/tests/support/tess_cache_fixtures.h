#pragma once

/* Fixtures and helpers shared by the TessCache tests (test_tess_cache,
 * test_tess_refresh): rooms with windows, a terrain of projected quads, a
 * box with a strip whose one edge is an arc, and row helpers. */

#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include "../gen/bench_models.h"
#include "litestl/util/vector.h"
#include "curve_fixture.h"
#include "edit_fixture.h"
#include "splitmix64.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::test {

/** Every face row of @p k, live or not. */
template <geom::CoordType C> litestl::util::Vector<uint32_t> all_rows(const topo::Complex<C> &k)
{
  litestl::util::Vector<uint32_t> out;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    out.append(f);
  }
  return out;
}

inline std::span<const uint32_t> sp(const litestl::util::Vector<uint32_t> &v)
{
  return std::span<const uint32_t>(v.data(), v.size());
}

/** Rooms with windows (model 0), or a terrain of 20 x 20 projected quads
 * (model 1). */
template <geom::CoordType C> bool build_model(topo::Complex<C> &k, int model)
{
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("tess-cache")));
  if (model == 0) {
    test::gen::GridOpts g;
    g.nx = 6;
    g.ny = 5;
    g.windows = 1;
    test::gen::room_grid(m, {0, 0, 0}, g);
  }
  else {
    m.policy.allow_projectable_faces = true;
    litestl::test::SplitMix64 r(7);
    std::vector<int64_t> h(21 * 21);
    for (int64_t &z : h) {
      z = int64_t(r.below(40));
    }
    for (int j = 0; j < 20; j++) {
      for (int i = 0; i < 20; i++) {
        const auto p = [&](int a, int b) { return I3{a * 100, b * 100, h[size_t(b) * 21 + a]}; };
        m.face({{p(i, j), p(i + 1, j), p(i + 1, j + 1), p(i, j + 1)}}, m.outside(), m.outside());
      }
    }
  }
  topo::BuildReport br;
  topo::RegionReport rr;
  return m.b.build(k, br, m.policy) && topo::build_regions(k, rr);
}

/** What build_strip made. */
struct Strip {
  topo::FaceRef face;
  topo::EdgeRef arc;      /* v[0] -> v[1], an arc of curve ref ref over [0, length] */
  topo::VertRef v[4];
  litestl::attr::PoolRef ref;
  double length = 0;
};

/** A box, and a strip with an arc (bulge @p alpha) on one edge: the strip
 * is Curved. */
template <geom::CoordType C> bool build_strip(test::Fixture<C> &fx, Strip *out, double alpha = 1.2)
{
  using namespace topo;
  if (!fx.box({0, 0, 0}, {256, 256, 256})) {
    return false;
  }
  Editor<C> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  const double xy[4][2] = {{600, 0}, {900, 0}, {900, 40}, {600, 40}};
  for (int i = 0; i < 4; i++) {
    EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], 500), test::pid(7800 + uint64_t(i)), &out->v[i]),
                EditCode::Ok);
  }
  ed.begin("strip");
  EXPECT_EDIT(ed, ed.make_edge(out->v[0], out->v[1], ident::kNoId, &out->arc), EditCode::Ok);
  for (int i = 1; i < 4; i++) {
    EXPECT_EDIT(ed, ed.make_edge(out->v[i], out->v[(i + 1) % 4]), EditCode::Ok);
  }
  const uint32_t sizes[1] = {4};
  EXPECT_EDIT(ed, ed.make_face(out->v, sizes, test::pid(7900), 0, ident::kNoId, ident::kNoId, &out->face),
              EditCode::Ok);
  UT_CHECK(ed.commit() == EditCode::Ok);
  EXPECT_EDIT(ed, test::arc_carrier(ed, out->v[0], out->v[1], alpha, &out->ref, &out->length), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(out->arc, out->ref, 0, out->length), EditCode::Ok);
  return true;
}

/** The live faces with a corner at @p v, ascending. */
template <geom::CoordType C> litestl::util::Vector<uint32_t> faces_at(const topo::Complex<C> &k, topo::VertRef v)
{
  using namespace topo;
  litestl::util::Vector<uint32_t> out;
  k.faces.for_each_live([&](uint32_t f) {
    bool at = false;
    k.for_each_loop(FaceRef(f), [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef c) { at = at || k.start_vert(c) == v; }); });
    if (at) {
      out.append(f);
    }
  });
  return out;
}

/** Face @p f has the same entry (status, reason, contents, box and normal)
 * in both caches. */
template <geom::CoordType C> bool same_face(const topo::TessCache<C> &a, const topo::TessCache<C> &b, uint32_t f)
{
  const topo::TessFace<C> x = a.face(f), y = b.face(f);
  const auto eq = [](auto s, auto t) {
    return s.size() == t.size() && (s.empty() || memcmp(s.data(), t.data(), s.size_bytes()) == 0);
  };
  return x.status == y.status && x.reason == y.reason && eq(x.pts, y.pts) && eq(x.tris, y.tris) &&
         eq(x.coedges, y.coedges) && eq(x.loop_off, y.loop_off) && memcmp(&x.box_min, &y.box_min, sizeof(x.box_min)) == 0 &&
         memcmp(&x.box_max, &y.box_max, sizeof(x.box_max)) == 0 && memcmp(&x.normal, &y.normal, sizeof(x.normal)) == 0;
}

} // namespace ubertopo::test
