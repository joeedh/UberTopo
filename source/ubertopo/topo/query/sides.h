#pragma once

/* The two kinds of input side the read-only queries traverse (plan
 * 2026-12-22-clearance-overlap-thickness, stage 0), shared by clearance
 * (clearance_impl.h) and nearest points (nearest.h):
 *  - BvhSide: a surface set read from its complex's FaceBvh, in the
 *    complex's own frame (tile-local metres), filtered to the set;
 *  - PlacedSide: a surface set placed into another frame (PlacedTree).
 * Both give node sources for spatial/near_pairs.h and nearest.h, the
 * triangles of a leaf (tris), every triangle (all_tris) and the faces whose
 * boxes may meet a box (faces_in). */

#include <algorithm>
#include <cstdint>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/spatial/near_pairs.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/placed.h"
#include "ubertopo/topo/query/shape.h"

namespace ubertopo::topo::sides {

using litestl::math::double3;
/** A triangle in the work frame. */
struct Tri {
  double3 p[3];
  uint32_t side = 0, tri = 0;

  uint32_t face() const
  {
    return side / 2;
  }
  spatial::Box box() const
  {
    spatial::Box b;
    for (int i = 0; i < 3; i++) {
      const double x[3] = {p[i][0], p[i][1], p[i][2]};
      b.add(x);
    }
    return b;
  }
};

/** Per face, in the work frame: its box and one corner. */
struct FaceInfo {
  spatial::Box box;
  double3 corner;
};

/** A side read from its complex's FaceBvh, in its own frame (metres). */
template <geom::CoordType C> struct BvhSide {
  using Block = typename FaceBvh<C>::Block;
  const SurfaceSet<C> *set = nullptr;
  const FaceBvh<C> *bvh = nullptr;
  double unit = 1;
  double eps = 0;
  double stretch = 1; /* the work frame is its own */
  spatial::TreeletSource<Block> src;

  BvhSide(const SurfaceSet<C> &s, const FaceBvh<C> &t) : set(&s), bvh(&t), unit(metres_per_unit<C>(*s.k))
  {
    src.tl = &t.treelets();
    src.scale = unit;
  }
  /** fn(const Tri &) for each triangle of the set in leaf @p leaf. */
  template <typename Fn> void tris(const spatial::NearItem &leaf, Fn &&fn) const
  {
    const Block *b = src.blocks(leaf);
    for (uint32_t i = 0; i < leaf.count; i++) {
      const Block &bl = b[i];
      if (bl.bad() || !set->has(bl.face)) {
        continue;
      }
      double3 q[4];
      for (int j = 0; j < bl.count + 2; j++) {
        q[j] = to_metres<C>(*set->k, FaceBvh<C>::point(bl, j));
      }
      for (int t = 0; t < bl.count; t++) {
        Tri x;
        /* the corners as FaceBvh pairs them */
        x.p[0] = q[t == 0 ? 0 : 2];
        x.p[1] = q[1];
        x.p[2] = q[t == 0 ? 2 : 3];
        x.side = 2 * bl.face + uint32_t(set->in[bl.face] - 1);
        x.tri = bl.tri[t];
        fn(x);
      }
    }
  }
  /** fn(const Tri &) for every triangle of the set. */
  template <typename Fn> void all_tris(Fn &&fn) const
  {
    for (const uint32_t side : set->sides) {
      const TessFace<C> e = set->tess->face(side / 2);
      for (uint32_t t = 0; t < uint32_t(e.tris.size()); t++) {
        Tri x;
        for (int c = 0; c < 3; c++) {
          x.p[c] = to_metres<C>(*set->k, e.pts[e.tris[t][c]]);
        }
        x.side = side;
        x.tri = t;
        fn(x);
      }
    }
  }
  /** The set's faces that may lie in box @p bx (work frame), with their
   * FaceInfo: fn(face, info). */
  template <typename Fn> void faces_in(const spatial::Box &bx, Fn &&fn) const
  {
    spatial::Box raw;
    for (int i = 0; i < 3; i++) {
      raw.lo[i] = bx.lo[i] / unit;
      raw.hi[i] = bx.hi[i] / unit;
    }
    litestl::util::Vector<uint32_t> faces;
    bvh->treelets().for_each_leaf(raw, [&](const Block *first, uint32_t count) {
      for (uint32_t i = 0; i < count; i++) {
        if (!first[i].bad() && set->has(first[i].face)) {
          faces.append(first[i].face);
        }
      }
    });
    std::sort(faces.begin(), faces.end());
    faces.resize(size_t(std::unique(faces.begin(), faces.end()) - faces.begin()));
    for (const uint32_t f : faces) {
      fn(f, info(f));
    }
  }
  FaceInfo info(uint32_t f) const
  {
    const TessFace<C> e = set->tess->face(f);
    FaceInfo fi;
    const double3 lo = to_metres<C>(*set->k, e.box_min), hi = to_metres<C>(*set->k, e.box_max);
    const double l[3] = {lo[0], lo[1], lo[2]}, h[3] = {hi[0], hi[1], hi[2]};
    fi.box.add(l);
    fi.box.add(h);
    fi.corner = to_metres<C>(*set->k, e.pts[e.tris[0][0]]);
    return fi;
  }
};

/** A side placed into the work frame (PlacedTree). */
template <geom::CoordType C> struct PlacedSide {
  const SurfaceSet<C> *set = nullptr;
  const PlacedTree *pt = nullptr;
  double eps = 0;
  double stretch = 1; /* its gaps, in its own metres, times this: the work frame's */
  spatial::BoxTreeSource src;
  /* per face row: its FaceInfo's index, made on demand */
  mutable litestl::util::Vector<uint32_t> slot;
  mutable litestl::util::Vector<FaceInfo> infos;
  mutable litestl::util::Vector<uint32_t> order; /* faces with infos */

  PlacedSide(const SurfaceSet<C> &s, const PlacedTree &t) : set(&s), pt(&t), eps(t.eps), stretch(t.stretch)
  {
    src.tree = &t.tree;
  }
  template <typename Fn> void tris(const spatial::NearItem &leaf, Fn &&fn) const
  {
    const auto order_ = pt->tree.order();
    for (uint32_t i = leaf.ref; i < leaf.ref + leaf.count; i++) {
      const PlacedTri &t = pt->tris[int(order_[i])];
      Tri x;
      x.p[0] = t.p[0];
      x.p[1] = t.p[1];
      x.p[2] = t.p[2];
      x.side = t.side;
      x.tri = t.tri;
      fn(x);
    }
  }
  template <typename Fn> void all_tris(Fn &&fn) const
  {
    for (const PlacedTri &t : pt->tris) {
      Tri x;
      x.p[0] = t.p[0];
      x.p[1] = t.p[1];
      x.p[2] = t.p[2];
      x.side = t.side;
      x.tri = t.tri;
      fn(x);
    }
  }
  void make_infos() const
  {
    if (!slot.isEmpty() || pt->tris.isEmpty()) {
      return;
    }
    slot.resize(set->k->faces.capacity());
    std::fill(slot.begin(), slot.end(), NONE);
    for (const PlacedTri &t : pt->tris) {
      uint32_t &s = slot[int(t.face())];
      if (s == NONE) {
        s = uint32_t(infos.size());
        FaceInfo fi;
        fi.corner = t.p[0];
        infos.append(fi);
        order.append(t.face());
      }
      infos[int(s)].box.add(t.box());
    }
  }
  template <typename Fn> void faces_in(const spatial::Box &bx, Fn &&fn) const
  {
    make_infos();
    for (const uint32_t f : order) {
      const FaceInfo &fi = infos[int(slot[int(f)])];
      if (fi.box.overlaps(bx)) {
        fn(f, fi);
      }
    }
  }
  FaceInfo info(uint32_t f) const
  {
    make_infos();
    return infos[int(slot[int(f)])];
  }
};

} // namespace ubertopo::topo::sides
