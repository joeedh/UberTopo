#pragma once

/* A fresh scan of a complex's bounds, by other routes than the Spatial
 * cache's (plan 2026-12-01-complex-spatial §2.2): every live vertex, every
 * live edge's skeleton chain, and every live face's gathered points (loops
 * and heightfield interior points). Test-only. */

#include "ubertopo/dcc/complex_spatial.h"

namespace ubertopo::test {

template <geom::CoordType C> coredcc::Box3d fresh_bounds(const topo::Complex<C> &k)
{
  topo::Skeleton<C> sk(k);
  coredcc::Box3d b;
  auto add = [&](const geom::Point<C> &p) {
    const litestl::math::double3 q = geom::to_double3<C>(p);
    b.include(q[0], q[1], q[2]);
  };
  k.verts.for_each_live([&](uint32_t v) { add(k.pos(topo::VertRef(v))); });
  k.edges.for_each_live([&](uint32_t e) {
    for (uint32_t id : topo::wire_chain(k, sk, e)) {
      add(sk.pos(id));
    }
  });
  k.faces.for_each_live([&](uint32_t f) {
    topo::FacePoints<C> fp;
    fp.gather_all(k, topo::FaceRef(f), sk);
    for (const auto &p : fp.pts) {
      add(p);
    }
  });
  return b;
}

/** Equal boxes; any two empty boxes are equal. */
inline bool same_box(const coredcc::Box3d &a, const coredcc::Box3d &b)
{
  if (a.empty() || b.empty()) {
    return a.empty() == b.empty();
  }
  for (int i = 0; i < 3; i++) {
    if (a.min[i] != b.min[i] || a.max[i] != b.max[i]) {
      return false;
    }
  }
  return true;
}

/** True if every entry the block's SpatialCache keeps across refills equals
 * what a fresh skeleton makes now: each live edge's flattening points and
 * each live face's interior-point box (plan 2026-12-01-complex-spatial
 * §2.3). A kept entry whose key missed a change fails here even when the
 * bounds as a whole still match. Call it on a filled cache. */
template <geom::CoordType C> bool entries_fresh(const dcc::ComplexBlock<C> &b)
{
  const dcc::SpatialCache<C> &sc = b.spatial_cache();
  const topo::Complex<C> &k = b.complex();
  topo::Skeleton<C> sk(k);
  bool ok = sc.filled;
  k.edges.for_each_live([&](uint32_t e) {
    if (e >= sc.edge_entries.size() || !sc.edge_entries[e].live) {
      ok = false;
      return;
    }
    const auto &in = sc.edge_entries[e].interior;
    const auto ids = sk.interior(topo::EdgeRef(e));
    if (in.size() != ids.size()) {
      ok = false;
      return;
    }
    for (size_t i = 0; i < ids.size(); i++) {
      const litestl::math::double3 p = geom::to_double3<C>(sk.pos(ids[i]));
      for (int j = 0; j < 3; j++) {
        ok = ok && in[i][j] == p[j];
      }
    }
  });
  k.faces.for_each_live([&](uint32_t f) {
    if (f >= sc.face_entries.size() || !sc.face_entries[f].live) {
      ok = false;
      return;
    }
    coredcc::Box3d box;
    for (uint32_t id : sk.face_points(topo::FaceRef(f))) {
      const litestl::math::double3 p = geom::to_double3<C>(sk.pos(id));
      box.include(p[0], p[1], p[2]);
    }
    ok = ok && same_box(box, sc.face_entries[f].sample_box);
  });
  return ok;
}

} // namespace ubertopo::test
