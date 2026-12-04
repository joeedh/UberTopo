#pragma once

/* The contract of FaceTess (topo/face_tess.h), checked independently of how
 * the triangles were made, and volumes (topo/face_volume.h) against it. */

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <utility>

#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/face_volume.h"

namespace ubertopo::test {

/** Problems of triangles @p tris over face @p f's T(f) corners (FaceTess's
 * points, which a TessCache entry and a TessOverlay's flipped triangles
 * index), 0 if T(f)'s contract holds for them. Every triangle winds with the
 * front; every directed edge occurs once; and what is left of the directed
 * edges after opposite ones cancel is exactly the loops'. So the triangles
 * wind around each point as often as the loops do: once inside the face and
 * never outside. */
template <geom::CoordType C>
int check_tess_tris(const topo::Complex<C> &k, topo::FaceRef f, topo::Skeleton<C> &sk,
                    std::span<const geom::Triangle> tris)
{
  topo::FaceTess<C> tess;
  if (tess.build(k, f, sk) != topo::TessStatus::Ok) {
    return 1;
  }
  int bad = 0;
  const auto v = tess.points().view();
  const int front = geom::face_front_sign<C>(v, tess.axis());
  bad += front == 0;
  std::set<std::pair<uint32_t, uint32_t>> directed;
  std::map<std::pair<uint32_t, uint32_t>, int> net;
  const uint32_t n = uint32_t(tess.points().pts.size());
  for (const geom::Triangle &t : tris) {
    if (t[0] >= n || t[1] >= n || t[2] >= n) {
      bad++;
      continue;
    }
    bad += geom::orient2d_proj<C>(tess.corner(t, 0), tess.corner(t, 1), tess.corner(t, 2), tess.axis()) != front;
    const geom::Triangle id = tess.ids(t);
    for (int i = 0; i < 3; i++) {
      const uint32_t a = id[i], b = id[(i + 1) % 3];
      bad += geom::lex_compare<C>(sk.pos(a), tess.corner(t, i)) != 0;
      bad += !directed.insert({a, b}).second;
      net[{a, b}]++;
      net[{b, a}]--;
    }
  }
  for (uint32_t l = 0; l < v.loop_count(); l++) {
    for (uint32_t i = v.off[l]; i < v.off[l + 1]; i++) {
      const uint32_t a = tess.points().ids[i], b = tess.points().ids[i + 1 < v.off[l + 1] ? i + 1 : v.off[l]];
      net[{a, b}]--;
      net[{b, a}]++;
    }
  }
  for (const auto &[e, c] : net) {
    bad += c != 0;
  }
  bad += tris.size() != v.pts.size() + 2 * size_t(v.loop_count() - 1) - 2;
  return bad;
}

/** Problems of T(f), 0 if its contract holds (check_tess_tris on FaceTess's
 * own triangles). */
template <geom::CoordType C> int check_tess(const topo::Complex<C> &k, topo::FaceRef f, topo::Skeleton<C> &sk)
{
  topo::FaceTess<C> tess;
  if (tess.build(k, f, sk) != topo::TessStatus::Ok) {
    return 1;
  }
  return check_tess_tris<C>(k, f, sk, tess.triangles());
}

/** check_tess on every live face. */
template <geom::CoordType C> int check_tess(const topo::Complex<C> &k)
{
  topo::Skeleton<C> sk(k);
  int bad = 0;
  k.faces.for_each_live([&](uint32_t f) { bad += check_tess<C>(k, topo::FaceRef(f), sk); });
  return bad;
}

/** Faces whose volume isn't T(f)'s: exactly in Lattice, else to rounding. */
template <geom::CoordType C> int check_volumes(const topo::Complex<C> &k)
{
  topo::Skeleton<C> sk(k);
  topo::FaceTess<C> tess;
  int bad = 0;
  k.faces.for_each_live([&](uint32_t f) {
    topo::SignedVolume<C> got, want;
    topo::BBox box;
    bad += !topo::add_face_volume<C>(k, topo::FaceRef(f), sk, tess, got, box);
    bad += tess.build(k, topo::FaceRef(f), sk) != topo::TessStatus::Ok;
    for (const geom::Triangle &t : tess.triangles()) {
      want.add(tess.corner(t, 0), tess.corner(t, 1), tess.corner(t, 2));
    }
    want.add(got, -1);
    if constexpr (geom::ExactCoord<C>) {
      bad += want.sign() != 0;
    }
    else {
      bad += std::fabs(want.approx) > 1e-14 * want.perm_sum;
    }
  });
  return bad;
}

} // namespace ubertopo::test
