#pragma once

/* A stretch of a segment in one region (plan 2026-11-24-bvh W7, §4.8):
 * FaceQuery::spans makes them, merge_spans combines lists of them. */

#include <cstdint>

#include "ubertopo/ident/id.h"
#include "ubertopo/ident/ref.h"

namespace ubertopo::topo {

using ident::FaceRef;
using ident::RegionRef;

/** A stretch of the segment in one region. A sheet splits a span in two. */
struct Span {
  RegionRef region;
  ident::PersistentId region_id;
  double t0 = 0, t1 = 1;
  /** The face side the stretch is entered through, facing its region; none
   * (side -1) for the first. */
  FaceRef entry;
  int8_t entry_side = -1;
};

} // namespace ubertopo::topo
