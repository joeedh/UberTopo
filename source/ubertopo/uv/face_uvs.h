#pragma once

/* Whether a layout gives every corner of a face's T(f) a UV (plan
 * 2026-12-20-b3-render-geometry). A UV belongs to a coedge's start vertex, so
 * a curved edge's flattening points and a surface's interior points have none. */

#include <cstdint>

#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/layout.h"

namespace ubertopo::uv {

enum class FaceUvs : uint8_t {
  All,
  Unset, /* All points are vertices, but some vertex has no UV (or a fault). */
  Inner, /* a point isn't a vertex */
};

/** @p v must name a layout. Corner i's UV is then v.uv(e.coedges[i]). */
template <geom::CoordType C> FaceUvs face_uvs(const topo::TessFace<C> &e, const LayoutView &v)
{
  bool set = true;
  for (uint32_t i = 0; i < uint32_t(e.pts.size()); i++) {
    if (!e.is_vertex(i)) {
      return FaceUvs::Inner;
    }
    set = set && v.has_uv(e.coedges[i]);
  }
  return set ? FaceUvs::All : FaceUvs::Unset;
}

} // namespace ubertopo::uv
