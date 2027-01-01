#pragma once

/** \file
 * Whether faces of a new mesh cross, and which ones: a search that ends early,
 * for a warning (plan 2026-12-28-crossing-sheets, question 3). It isn't a check
 * of the complex: validate() reports every fault, and this search takes no part
 * in it.
 *
 * - It ends once a few pairs are known. A mesh in which much crosses is as cheap
 *   as one in which nothing does.
 * - It has a budget, counted in work and not in time. The search gives up early when
 *   very many triangles lie close together and none of them cross.
 * - Both ends (and therefore the results) are identical on every machine for any
 *   number of threads.
 * - Each pair gets the same answer as in validate(): triangle_pair.h's exact test decides,
 *   on the same triangles, after a quick test has settled the clear cases
 *   (triangle_apart.h). */

#include <cstdint>
#include <span>
#include <vector>

#include "ubertopo/topo/validate.h"

namespace ubertopo::topo {

struct FirstCrossings {
  /* ---- what to look for ---- */

  /** The search ends once this many pairs are listed and one more is known. */
  uint32_t most = 4;
  /** The work after which it gives up; 0 takes crossing_effort(). */
  uint64_t effort = 0;
  /** Edges at which faces are known to lie on each other (BuildCode::RadialTie): two faces at the same one aren't listed. */
  std::span<const uint32_t> tied;

  /* ---- what was found ---- */

  struct Pair {
    uint32_t face, other; /* rows, the smaller first */
    CrossingNote note;
  };
  std::vector<Pair> pairs;
  /** There is at least one more pair than @p most. */
  bool more = false;
  /** The work was used up, so pairs may be missing. */
  bool gave_up = false;
  /** Faces that have no triangles to compare, as their loops cross or touch themselves or each other. */
  std::vector<uint32_t> left_out;

  /* ---- for tests and measurements ---- */

  uint64_t spent = 0;     /* of the effort */
  uint32_t triangles = 0; /* of the mesh */
  uint32_t searched = 0;  /* triangles whose surroundings were looked at */
  uint64_t tested = 0;    /* pairs of triangles with boxes that meet */
  uint64_t exact = 0;     /* the pairs of these that needed the exact test */
};

/** The effort for a mesh of @p triangles. A mesh of ordinary shapes needs less than half of it, and a million
 * takes roughly 20 to 50 ms on one thread. */
constexpr uint64_t crossing_effort(uint64_t triangles)
{
  return 1000000 + 80 * triangles;
}

/** Looks for faces of @p k that cross, touch or lie on each other away from what they share. The regions are current. Only
 * for faces without curved edges and surfaces, as arrays give them, and without marks (may_cross.h). Wires aren't looked at. */
template <geom::CoordType C> void first_crossings(const Complex<C> &k, FirstCrossings &out);

extern template void first_crossings<double>(const Complex<double> &, FirstCrossings &);
extern template void first_crossings<float>(const Complex<float> &, FirstCrossings &);
extern template void first_crossings<geom::Lattice>(const Complex<geom::Lattice> &, FirstCrossings &);

} // namespace ubertopo::topo
