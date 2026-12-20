#pragma once

/* .f.region of faces that are split, joined and flipped (occupancy.h). It is
 * the region a side was in at the last rebuild, and the next rebuild reads each
 * region's occupancy from it. Included only by editor.cc.
 *
 * These write only if the complex has the occupancy column: any other keeps
 * its bytes, also while its regions are dirty. A column added while they are
 * dirty holds nothing but Unknown until the rebuild. */

#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/occupancy.h"

namespace ubertopo::topo {

/* @p to is a piece of @p from */
template <geom::CoordType C> void Editor<C>::copy_side_regions(FaceRef from, FaceRef to)
{
  if (occupancy_column(k_)) {
    const U32x2 r = k_.faces.template get<".f.region">()[from.i];
    setF<".f.region">(to, r);
  }
}

/* @p absorbed becomes part of @p survivor. A side can name only one region, so
 * one that was in two with different values takes region 0, whose vote is
 * Unknown. NONE (a face made since the rebuild) doesn't count. */
template <geom::CoordType C> void Editor<C>::join_side_regions(FaceRef survivor, FaceRef absorbed)
{
  const auto *c = occupancy_column(k_);
  if (!c) {
    return;
  }
  auto value = [&](uint32_t r) {
    return r == 0 || r >= c->size() ? Occupancy::Unknown : occupancy_value((*c)[r]);
  };
  const auto &col = k_.faces.template get<".f.region">();
  U32x2 r = col[survivor.i];
  const U32x2 b = col[absorbed.i];
  for (int side = 0; side < 2; side++) {
    if (r[side] == NONE) {
      r[side] = b[side];
    }
    else if (b[side] != NONE && value(r[side]) != value(b[side])) {
      r[side] = 0;
    }
  }
  setF<".f.region">(survivor, r);
}

template <geom::CoordType C> void Editor<C>::swap_side_regions(FaceRef f)
{
  if (occupancy_column(k_)) {
    const U32x2 r = k_.faces.template get<".f.region">()[f.i];
    setF<".f.region">(f, U32x2{r[1], r[0]});
  }
}

} // namespace ubertopo::topo
