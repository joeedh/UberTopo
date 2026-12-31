#pragma once

/** \file
 * Inside the corner solver: writes the outlines that were found as a CornerWay. */

#include <algorithm>

#include "ubertopo/ops/chamfer/corner_divide.h"

namespace ubertopo::ops::corner_detail {

inline CornerPlanePair pair_of(CornerPlane a, CornerPlane b)
{
  return a < b ? CornerPlanePair{a, b} : CornerPlanePair{b, a};
}

template <typename T, int N> void sort_unique(Vector<T, N> &v)
{
  std::sort(v.data(), v.data() + v.size());
  v.resize(size_t(std::unique(v.data(), v.data() + v.size()) - v.data()));
}

/** The name of face @p i of the input, or of the gap at a rim. */
CornerPlane plane_of_face(const ChamferCorner &corner, int i);

/** A side of a region between two points, once for each face beside it. */
struct Half {
  int a, b;
  int face;

  int low() const
  {
    return std::min(a, b);
  }
  int high() const
  {
    return std::max(a, b);
  }
  friend bool operator<(const Half &x, const Half &y)
  {
    return x.low() != y.low() ? x.low() < y.low() : x.high() != y.high() ? x.high() < y.high() : x.a < y.a;
  }
};

/** The halves of all chains in order, so that the two of an edge follow each other. @p each calls what it is given with
 * every chain and its face's number. */
template <typename Each> Vector<Half> list_halves(const Each &each)
{
  Vector<Half> out;
  each([&](int face, const Chain &c) {
    for (int i = 0; i < c.sides(); i++) {
      out.append({c.pts[i], c.after(i), face});
    }
  });
  std::sort(out.data(), out.data() + out.size());
  return out;
}

/** True if every edge has a face on both sides. */
bool pairs_match(const Vector<Half> &halves);

/**
 * Fills the points, all outlines and the new edges of @p way. The points are in the order in which the pieces come to
 * them. If there are pieces of a patch, the list of its faces must already have its length.
 *
 * False if the pieces don't fit together, which would be a mistake in the solver.
 *
 * @param numbers gets the new number of each of @p points, or -1 for those that no piece has.
 */
bool write_pieces(const ChamferCorner &corner, const Ring &ring, const Points &points, const Vector<Piece> &pieces,
                  CornerWay &way, Vector<int> *numbers = nullptr);

} // namespace ubertopo::ops::corner_detail
