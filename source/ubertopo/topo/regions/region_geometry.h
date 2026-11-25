#pragma once

/* What a region build keeps of a face. */

#include "ubertopo/topo/face_volume.h"

namespace ubertopo::topo::region_detail {

/** What a build keeps of one live face. */
template <geom::CoordType C> struct FaceSummary {
  SignedVolume<C> vol; /* front winding */
  BBox box;            /* its points, flattening points included */
  bool ok = true;      /* false: a projected face that doesn't triangulate */
};

} // namespace ubertopo::topo::region_detail
