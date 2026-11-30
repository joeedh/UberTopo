#pragma once

/* A terrain sheet for the heightfield face tests (plan P4c §5.2, §5.6):
 * a 21 x 21 heightfield at 5 m (100 m square) cut into 4 x 4 projected
 * blocks of 25 m. Every block edge is a drape3 segment along a grid line;
 * faces have the heightfield as their surface and no pcurves (D4).
 * Vertex heights are the computed H at their xy. */

#include <cmath>
#include <cstdio>
#include <vector>

#include "edit_fixture.h"
#include "ubertopo/curves/drape.h"
#include "ubertopo/curves/heightfield.h"

namespace ubertopo::test {

struct TerrainSheet {
  static constexpr int kBlocks = 4, kCells = 5, kSamples = kBlocks * kCells + 1;
  static constexpr double kH = 5;

  test::Fixture<double> fx;
  litestl::attr::PoolRef field;
  std::vector<std::vector<VertRef>> v; /* v[i][j]: block corner (i, j) */
  std::vector<std::vector<FaceRef>> f; /* f[i][j]: block (i, j) */

  Complex<double> &k()
  {
    return fx.k;
  }

  /* smooth heights on a 2^-4 grid */
  static double sample(int i, int j)
  {
    const double x = i * kH, y = j * kH;
    return std::round((10 + 3 * std::sin(x / 23) * std::cos(y / 17) + 0.01 * x) * 16) / 16;
  }
  static curves::Heightfield heightfield(double dz = 0, int n = kSamples)
  {
    litestl::util::Vector<double> z;
    for (int j = 0; j < n; j++) {
      for (int i = 0; i < n; i++) {
        z.append(sample(i, j) + dz);
      }
    }
    curves::Heightfield d;
    UT_CHECK(curves::Heightfield::make(0, 0, kH, uint32_t(n), uint32_t(n), z, d) == nullptr);
    return d;
  }
  litestl::attr::PoolRef intern_field(double dz = 0, int n = kSamples)
  {
    return k().geom.intern<curves::HeightfieldPool>(curves::pool_id(curves::heightfield_kind()), heightfield(dz, n));
  }
  /* a drape3 on @p fr from vs[0] to vs[1] of e */
  litestl::attr::PoolRef drape(EdgeRef e, litestl::attr::PoolRef fr)
  {
    const auto vs = k().edge_verts(e);
    const auto a = k().pos(vs[0]), b = k().pos(vs[1]);
    curves::Drape3 d;
    UT_CHECK(curves::Drape3::make(k().geom, fr, a[0], a[1], b[0], b[1], d) == nullptr);
    return k().geom.intern<curves::Drape3Pool>(curves::pool_id(curves::drape3_kind()), std::move(d));
  }
  EdgeRef edge(VertRef a, VertRef b) const
  {
    EdgeRef out;
    fx.k.for_each_edge_at(a, [&](EdgeRef e) {
      const auto vs = fx.k.edge_verts(e);
      if (vs[0] == b || vs[1] == b) {
        out = e;
      }
    });
    return out;
  }
  std::vector<EdgeRef> all_edges() const
  {
    std::vector<EdgeRef> out;
    fx.k.edges.for_each_live([&](uint32_t e) { out.push_back(EdgeRef(e)); });
    return out;
  }
};

/* builds the sheet; @p surfaces false leaves the faces bare and the edges
 * straight */
inline bool build_terrain(TerrainSheet &ts, bool surfaces = true)
{
  using namespace curves;
  using TS = TerrainSheet;
  const Heightfield hf = TS::heightfield();
  const HeightfieldView hv(&hf);
  Builder<double> b;
  std::vector<std::vector<uint32_t>> key(TS::kBlocks + 1, std::vector<uint32_t>(TS::kBlocks + 1));
  for (int i = 0; i <= TS::kBlocks; i++) {
    for (int j = 0; j <= TS::kBlocks; j++) {
      const double x = i * TS::kCells * TS::kH, y = j * TS::kCells * TS::kH;
      key[i][j] = b.vertex(ident::derive_generator(ident::PersistentId{}, "tv", i, j),
                           geom::Point<double>(x, y, hv.height(x, y)));
    }
  }
  for (int i = 0; i < TS::kBlocks; i++) {
    for (int j = 0; j < TS::kBlocks; j++) {
      /* counter-clockwise from above */
      b.face(ident::derive_generator(ident::PersistentId{}, "tf", i, j),
             {{key[i][j], key[i + 1][j], key[i + 1][j + 1], key[i][j + 1]}});
    }
  }
  BuildReport rep;
  BuildPolicy pol;
  pol.allow_projectable_faces = true;
  RegionReport rr;
  if (!b.build(ts.k(), rep, pol) || !build_regions(ts.k(), rr)) {
    fprintf(stderr, "terrain build failed\n");
    return false;
  }
  ts.v.assign(TS::kBlocks + 1, std::vector<VertRef>(TS::kBlocks + 1));
  ts.f.assign(TS::kBlocks, std::vector<FaceRef>(TS::kBlocks));
  ts.k().verts.for_each_live([&](uint32_t x) {
    for (int i = 0; i <= TS::kBlocks; i++) {
      for (int j = 0; j <= TS::kBlocks; j++) {
        if (ts.k().verts.template get<".id">()[x] == ident::derive_generator(ident::PersistentId{}, "tv", i, j)) {
          ts.v[i][j] = VertRef(x);
        }
      }
    }
  });
  ts.k().faces.for_each_live([&](uint32_t x) {
    for (int i = 0; i < TS::kBlocks; i++) {
      for (int j = 0; j < TS::kBlocks; j++) {
        if (ts.k().face_id(FaceRef(x)) == ident::derive_generator(ident::PersistentId{}, "tf", i, j)) {
          ts.f[i][j] = FaceRef(x);
        }
      }
    }
  });
  if (!surfaces) {
    return true;
  }
  ts.field = ts.intern_field();
  Editor<double> ed(ts.k(), &ts.fx.j);
  UT_CHECK(ed.begin() == EditCode::Ok);
  for (const EdgeRef e : ts.all_edges()) {
    EXPECT_EDIT(ed, ed.set_edge_curve(e, ts.drape(e, ts.field), 0, 1), EditCode::Ok);
  }
  for (int i = 0; i < TS::kBlocks; i++) {
    for (int j = 0; j < TS::kBlocks; j++) {
      EXPECT_EDIT(ed, ed.set_face_surface(ts.f[i][j], ts.field, false), EditCode::Ok);
    }
  }
  EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
  return true;
}

} // namespace ubertopo::test
