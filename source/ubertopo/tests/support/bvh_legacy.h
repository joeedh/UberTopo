#pragma once

/* FaceBvh built as before W1c (plan 2026-12-02-uv-generation W1c): T(f)
 * made by FaceTess on one warmed, frozen Skeleton, face by face, then the
 * same pairing into blocks and the same tree. FaceBvh now reads T(f) from a
 * TessCache; a tree built from the cache must equal this one byte for byte
 * (FaceBvh::same_as). */

#include <span>

#include "litestl/util/vector.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::test {

template <geom::CoordType C>
topo::FaceBvh<C> legacy_face_bvh(const topo::Complex<C> &k,
                                 uint32_t treelet_blocks = topo::FaceBvh<C>::Layout::kDefaultBlocks)
{
  using Block = typename topo::FaceBvh<C>::Block;
  (void)topo::tess_stamps(k);
  topo::Skeleton<C> sk(k);
  sk.warm();
  sk.freeze();
  topo::FaceTess<C> tess;
  litestl::util::Vector<Block> all;
  uint32_t bad = 0;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    if (!k.faces.live(f)) {
      continue;
    }
    const bool ok = tess.build(k, topo::FaceRef(f), sk) == topo::TessStatus::Ok;
    bad += !ok;
    const auto &pts = tess.points().pts;
    topo::FaceBvh<C>::append_blocks(f, std::span<const geom::Point<C>>(pts.data(), size_t(pts.size())),
                                    tess.triangles(), ok, all);
  }
  topo::FaceBvh<C> b;
  b.build_from_blocks(k, std::span<const Block>(all.data(), size_t(all.size())), bad, treelet_blocks);
  return b;
}

} // namespace ubertopo::test
