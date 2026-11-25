#pragma once

/* The contract of FaceTess (topo/face_tess.h), checked independently of how
 * the triangles were made. */

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <utility>

#include "ubertopo/topo/face_tess.h"

namespace ubertopo::test {

/** Problems of T(f), 0 if its contract holds. Every triangle winds with the
 * front; every directed edge occurs once; and what is left of the directed
 * edges after opposite ones cancel is exactly the loops'. So the triangles
 * wind around each point as often as the loops do: once inside the face and
 * never outside. */
template <geom::CoordType C> int check_tess(const topo::Complex<C> &k, topo::FaceRef f, topo::Skeleton<C> &sk)
{
  topo::FaceTess<C> tess;
  if (!tess.build(k, f, sk)) {
    return 1;
  }
  int bad = 0;
  const auto v = tess.points().view();
  const int front = geom::face_front_sign<C>(v, tess.axis());
  bad += front == 0;
  std::set<std::pair<uint32_t, uint32_t>> directed;
  std::map<std::pair<uint32_t, uint32_t>, int> net;
  for (const geom::Triangle &t : tess.triangles()) {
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
  for (const auto &[e, n] : net) {
    bad += n != 0;
  }
  bad += tess.triangles().size() != v.pts.size() + 2 * size_t(v.loop_count() - 1) - 2;
  return bad;
}

/** check_tess on every live face. */
template <geom::CoordType C> int check_tess(const topo::Complex<C> &k)
{
  topo::Skeleton<C> sk(k);
  int bad = 0;
  k.faces.for_each_live([&](uint32_t f) { bad += check_tess<C>(k, topo::FaceRef(f), sk); });
  return bad;
}

} // namespace ubertopo::test
