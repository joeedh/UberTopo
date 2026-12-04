#pragma once

/* TessCache (topo/tess_cache.h) against FaceTess, face by face: the same
 * status (derived here from the columns, independently of the cache),
 * reason, positions, loop offsets and triangles; the corner-to-coedge map
 * equal to FacePoints::owner, NONE for interior points, and for an Ok face
 * the loops' coedges in walk order, each once; the box (the positions' min
 * and max) and the area-weighted normal (check_head). */

#include <cmath>
#include <cstdint>
#include <cstring>

#include "litestl/util/vector.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::test {

struct TessCounts {
  uint32_t by_status[5] = {};  /* indexed by TessFaceStatus */
  uint32_t by_reason[5] = {};  /* NoTess faces, indexed by TessStatus */
  uint32_t interior_points = 0;
  uint32_t faces_with_interior = 0;
  uint32_t corners = 0, tris = 0;

  uint32_t operator[](topo::TessFaceStatus s) const
  {
    return by_status[int(s)];
  }
};

/** The status a face should have, read from the columns: FaceTess's result,
 * the face's surface, its edges' curves. */
template <geom::CoordType C>
topo::TessFaceStatus expected_status(const topo::Complex<C> &k, topo::FaceRef f, topo::TessStatus r)
{
  using topo::TessFaceStatus;
  if (r != topo::TessStatus::Ok) {
    return TessFaceStatus::NoTess;
  }
  if (!k.faces.template get<".f.surface">()[f.i].none()) {
    return TessFaceStatus::Surfaced;
  }
  bool curved = false;
  k.for_each_loop(f, [&](topo::LoopRef l) {
    k.for_each_coedge(l, [&](topo::CoedgeRef c) {
      curved = curved || !k.edges.template get<".e.curve">()[k.edge_of(c).i].none();
    });
  });
  return curved ? TessFaceStatus::Curved : TessFaceStatus::Ok;
}

/** Problems of an entry's box and normal, 0 if none:
 *  - the box is the positions' min and max, bit for bit;
 *  - the normal is half the sum of the triangles' cross products about the
 *    first position, bit for bit (or without triangles, of the loops':
 *    Newell), summed here in the same order;
 *  - with triangles, it also agrees with the loops' Newell normal to
 *    rounding: a surface's vector area depends only on its boundary, so the
 *    two differ only by rounding when T(f) covers the face. */
template <geom::CoordType C> int check_head(const topo::TessFace<C> &e)
{
  using d3 = litestl::math::double3;
  int bad = 0;
  if (e.pts.empty()) {
    const geom::Point<C> z{};
    bad += memcmp(&e.box_min, &z, sizeof(z)) != 0 || memcmp(&e.box_max, &z, sizeof(z)) != 0;
    bad += e.normal[0] != 0 || e.normal[1] != 0 || e.normal[2] != 0;
    return bad;
  }
  geom::Point<C> lo = e.pts[0], hi = e.pts[0];
  for (const geom::Point<C> &p : e.pts) {
    for (int a = 0; a < 3; a++) {
      if (geom::CoordTraits<C>::compare(p, lo, a) < 0) {
        lo[a] = p[a];
      }
      if (geom::CoordTraits<C>::compare(p, hi, a) > 0) {
        hi[a] = p[a];
      }
    }
  }
  bad += memcmp(&e.box_min, &lo, sizeof(lo)) != 0 || memcmp(&e.box_max, &hi, sizeof(hi)) != 0;
  const d3 o = geom::to_double3<C>(e.pts[0]);
  const auto rel = [&](uint32_t i) {
    const d3 q = geom::to_double3<C>(e.pts[i]);
    return d3(q[0] - o[0], q[1] - o[1], q[2] - o[2]);
  };
  const auto cross_add = [](double *n, const d3 &u, const d3 &v) {
    n[0] += u[1] * v[2] - u[2] * v[1];
    n[1] += u[2] * v[0] - u[0] * v[2];
    n[2] += u[0] * v[1] - u[1] * v[0];
  };
  double tri[3] = {0, 0, 0}, loops[3] = {0, 0, 0};
  for (const geom::Triangle &t : e.tris) {
    const d3 a = rel(t[0]), b = rel(t[1]), c = rel(t[2]);
    cross_add(tri, d3(b[0] - a[0], b[1] - a[1], b[2] - a[2]), d3(c[0] - a[0], c[1] - a[1], c[2] - a[2]));
  }
  for (uint32_t l = 0; l < e.loop_count(); l++) {
    const uint32_t a = e.loop_off[l], b = std::min(e.loop_off[l + 1], e.loop_end());
    for (uint32_t i = a; i < b; i++) {
      cross_add(loops, rel(i), rel(i + 1 < b ? i + 1 : a));
    }
  }
  const double *want = e.tris.empty() ? loops : tri;
  for (int a = 0; a < 3; a++) {
    bad += e.normal[a] != 0.5 * want[a];
  }
  if (!e.tris.empty()) {
    const d3 dl = geom::to_double3<C>(lo), dh = geom::to_double3<C>(hi);
    const double diag2 = (dh[0] - dl[0]) * (dh[0] - dl[0]) + (dh[1] - dl[1]) * (dh[1] - dl[1]) + (dh[2] - dl[2]) * (dh[2] - dl[2]);
    const double tol = 1e-12 * diag2 * double(e.tris.size() + e.pts.size());
    for (int a = 0; a < 3; a++) {
      bad += !(std::fabs(tri[a] - loops[a]) <= tol);
    }
  }
  return bad;
}

/** Problems of @p tc against FaceTess on every row of @p k, 0 if none. */
template <geom::CoordType C>
int check_cache(const topo::Complex<C> &k, const topo::TessCache<C> &tc, TessCounts *counts = nullptr)
{
  using namespace topo;
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  int bad = 0;
  const uint32_t rows = tc.rows() > k.faces.capacity() ? tc.rows() : k.faces.capacity();
  for (uint32_t f = 0; f < rows; f++) {
    const TessFace<C> e = tc.face(f);
    if (!k.faces.live(f)) {
      bad += e.status != TessFaceStatus::Unbuilt || !e.pts.empty() || !e.loop_off.empty();
      continue;
    }
    const int before = bad;
    const TessStatus r = tess.build(k, FaceRef(f), sk);
    const FacePoints<C> &fp = tess.points();
    const TessFaceStatus want = expected_status<C>(k, FaceRef(f), r);
    bad += e.status != want;
    bad += e.reason != r;
    if (counts) {
      counts->by_status[int(e.status)]++;
      counts->by_reason[int(r)] += r != TessStatus::Ok;
      const uint32_t in = uint32_t(fp.pts.size()) - fp.loop_end();
      counts->interior_points += in;
      counts->faces_with_interior += in > 0;
      counts->corners += uint32_t(e.pts.size());
      counts->tris += uint32_t(e.tris.size());
    }
    bad += e.pts.size() != size_t(fp.pts.size()) || e.loop_off.size() != size_t(fp.off.size()) ||
           e.tris.size() != tess.triangles().size() || e.coedges.size() != size_t(fp.owner.size());
    if (bad != before) {
      continue;
    }
    for (size_t i = 0; i < e.pts.size(); i++) {
      bad += memcmp(&e.pts[i], &fp.pts[int(i)], sizeof(geom::Point<C>)) != 0;
      bad += e.coedges[i] != fp.owner[int(i)];
      bad += i >= e.loop_end() && e.coedges[i] != NONE;
    }
    for (size_t i = 0; i < e.loop_off.size(); i++) {
      bad += e.loop_off[i] != fp.off[int(i)];
    }
    for (size_t i = 0; i < e.tris.size(); i++) {
      bad += e.tris[i] != tess.triangles()[i];
    }
    bad += e.loop_end() != fp.loop_end();
    bad += check_head<C>(e);
    if (want == TessFaceStatus::Ok) {
      /* one corner per coedge, in walk order, and no interior points */
      bad += e.loop_end() != e.pts.size();
      uint32_t l = 0;
      k.for_each_loop(FaceRef(f), [&](LoopRef lr) {
        uint32_t at = l < e.loop_count() ? e.loop_off[l] : 0;
        k.for_each_coedge(lr, [&](CoedgeRef c) { bad += at >= e.pts.size() || e.coedges[at++] != c.i; });
        bad += l >= e.loop_count() || at != e.loop_off[l + 1];
        l++;
      });
      bad += l != e.loop_count();
    }
  }
  return bad;
}

/** A 64-bit FNV-1a digest of every entry (status, reason, generation and
 * contents), for comparing what readers of a copy see. */
template <geom::CoordType C> uint64_t cache_digest(const topo::TessCache<C> &tc)
{
  uint64_t h = 1469598103934665603ull;
  const auto mix = [&](const void *p, size_t n) {
    const auto *b = static_cast<const unsigned char *>(p);
    for (size_t i = 0; i < n; i++) {
      h = (h ^ b[i]) * 1099511628211ull;
    }
  };
  for (uint32_t f = 0; f < tc.rows(); f++) {
    const topo::TessFace<C> e = tc.face(f);
    const uint64_t head[3] = {uint64_t(e.status) | uint64_t(e.reason) << 8, e.generation, e.pts.size()};
    mix(head, sizeof(head));
    mix(e.pts.data(), e.pts.size_bytes());
    mix(e.tris.data(), e.tris.size_bytes());
    mix(e.coedges.data(), e.coedges.size_bytes());
    mix(e.loop_off.data(), e.loop_off.size_bytes());
  }
  return h;
}

} // namespace ubertopo::test
