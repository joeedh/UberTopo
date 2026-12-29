#pragma once

/** \file
 * Which faces are joined to each other by edges. */

#include "ubertopo/topo/complex.h"

#include <cstdint>
#include <vector>

namespace ubertopo::topo {

/** For the row of each live face a number that it shares with exactly the faces it is joined to: those that a path from
 * face to face over shared edges leads to. It is the smallest row among them. NONE for a row without a live face.
 *
 * A corner that two faces share doesn't join them. It follows no link from element to element, so a complex with broken
 * links is safe to ask, though its answer may be wrong. */
template <geom::CoordType C> std::vector<uint32_t> joined_faces(const Complex<C> &k)
{
  std::vector<uint32_t> up(k.faces.capacity(), NONE);
  k.faces.for_each_live([&](uint32_t f) { up[f] = f; });
  const auto root = [&](uint32_t f) {
    while (up[f] != f) {
      up[f] = up[up[f]];
      f = up[f];
    }
    return f;
  };
  std::vector<uint32_t> face_at(k.edges.capacity(), NONE);
  k.coedges.for_each_live([&](uint32_t c) {
    const uint32_t e = k.edge_of(CoedgeRef(c)).i, l = k.loop_of(CoedgeRef(c)).i;
    if (e >= face_at.size() || l >= k.loops.capacity() || !k.loops.live(l)) {
      return;
    }
    const uint32_t f = k.face_of(LoopRef(l)).i;
    if (f >= up.size() || up[f] == NONE) {
      return;
    }
    if (face_at[e] == NONE) {
      face_at[e] = f;
      return;
    }
    const uint32_t a = root(f), b = root(face_at[e]);
    up[a < b ? b : a] = a < b ? a : b;
  });
  for (uint32_t f = 0; f < up.size(); f++) {
    if (up[f] != NONE) {
      up[f] = root(f);
    }
  }
  return up;
}

} // namespace ubertopo::topo
