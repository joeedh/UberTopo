#pragma once

/* Oracles for queries through the face BVH, independent of the tree (plan
 * 2026-11-24-bvh W6, W7): T(f) of every face; a point's region from one
 * SideWinding per bounded region; touching faces and crossings by brute
 * force over every triangle. Used by test_locate and test_spans. */

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <vector>

#include "topo_fixtures.h"
#include "ubertopo/geom/segment_tri.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/side_winding.h"
#include "ubertopo/topo/validate_detail.h"

namespace ubertopo::test {

using namespace ubertopo::topo;

template <geom::CoordType C> double unit()
{
  return geom::CoordTraits<C>::to_double(test::pt<C>({1, 0, 0})[0]);
}

template <geom::CoordType C> I3 grid_of(const geom::Point<C> &p)
{
  const double u = unit<C>();
  I3 g;
  for (int i = 0; i < 3; i++) {
    g[size_t(i)] = std::llround(geom::CoordTraits<C>::to_double(p[i]) / u);
  }
  return g;
}

/* everything the oracles need, made once per complex */
template <geom::CoordType C> struct Oracle {
  using P = geom::Point<C>;
  const Complex<C> &k;
  std::vector<std::vector<std::array<P, 3>>> tris; /* per face: T(f) */
  std::vector<uint32_t> regions;                   /* bounded */
  std::vector<SideWinding<C>> about;               /* per bounded region */
  I3 lo{}, hi{};

  explicit Oracle(const Complex<C> &kk) : k(kk)
  {
    Skeleton<C> sk(k);
    FaceTess<C> tess;
    tris.resize(k.faces.capacity());
    k.faces.for_each_live([&](uint32_t f) {
      if (tess.build(k, FaceRef(f), sk) == topo::TessStatus::Ok) {
        for (const auto &t : tess.triangles()) {
          tris[f].push_back({tess.corner(t, 0), tess.corner(t, 1), tess.corner(t, 2)});
        }
      }
    });
    k.regions.for_each_live([&](uint32_t r) {
      if (r != 0) {
        regions.push_back(r);
        about.emplace_back();
        vdetail::add_region_sides<C>(k, RegionRef(r), sk, tess, about.back());
        about.back().finish();
      }
    });
    bool first = true;
    k.verts.for_each_live([&](uint32_t v) {
      const I3 g = grid_of<C>(k.pos(VertRef(v)));
      for (size_t i = 0; i < 3; i++) {
        lo[i] = first ? g[i] : std::min(lo[i], g[i]);
        hi[i] = first ? g[i] : std::max(hi[i], g[i]);
      }
      first = false;
    });
  }

  /* the faces p lies on, by persistent ID */
  std::vector<uint32_t> touching(const P &p) const
  {
    std::vector<uint32_t> out;
    for (uint32_t f = 0; f < tris.size(); f++) {
      for (const auto &t : tris[f]) {
        if (geom::vol3_ext<C>(t[0], t[1], t[2], p) == 0 && geom::in_coplanar_triangle_ext<C>(p, t[0], t[1], t[2])) {
          out.push_back(f);
          break;
        }
      }
    }
    std::sort(out.begin(), out.end(), [&](uint32_t a, uint32_t b) { return k.face_id(FaceRef(a)) < k.face_id(FaceRef(b)); });
    return out;
  }
  /* p's region, p on no face; NONE if two regions claim it */
  uint32_t region(const P &p) const
  {
    uint32_t r = 0;
    int n = 0;
    for (size_t i = 0; i < regions.size(); i++) {
      const WindingResult w = about[i].winding(p);
      if (w.status == WindingStatus::Ok && w.winding == 1) {
        r = regions[i];
        n++;
      }
    }
    return n <= 1 ? r : NONE;
  }
  /* (face, tri, kind, sign, at_end) of every triangle the segment meets */
  std::vector<std::tuple<uint32_t, uint32_t, int, int, int>> crossings(const P &p, const P &q) const
  {
    std::vector<std::tuple<uint32_t, uint32_t, int, int, int>> out;
    for (uint32_t f = 0; f < tris.size(); f++) {
      for (uint32_t t = 0; t < tris[f].size(); t++) {
        const geom::SegTri x = geom::segment_tri<C>(p, q, tris[f][t][0], tris[f][t][1], tris[f][t][2]);
        if (x.kind != geom::SegTriKind::Miss) {
          out.emplace_back(f, t, int(x.kind), int(x.sign), int(x.at_end));
        }
      }
    }
    std::sort(out.begin(), out.end());
    return out;
  }
};

/** The first live face whose outer loop's vertices all satisfy @p pred (on
 * grid coordinates), or NONE. */
template <geom::CoordType C> uint32_t face_where(const topo::Complex<C> &k, bool (*pred)(const I3 &))
{
  using namespace topo;
  uint32_t out = NONE;
  k.faces.for_each_live([&](uint32_t f) {
    bool all = true;
    const CoedgeRef c0 = k.first_coedge(k.first_loop(FaceRef(f)));
    CoedgeRef c = c0;
    do {
      all = all && pred(grid_of<C>(k.pos(k.start_vert(c))));
      c = k.next(c);
    } while (c != c0);
    out = all && out == NONE ? f : out;
  });
  return out;
}

} // namespace ubertopo::test
