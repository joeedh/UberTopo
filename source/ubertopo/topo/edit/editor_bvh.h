#pragma once

/* The editor's face BVH (plan 2026-11-26-bvh-stage-b W11b, §3.3): a FaceBvh
 * kept in step with the complex by the rows the editor marks, like EditGrid.
 *
 *  - touch(), alloc() and restore() mark the rows they write, put back or
 *    drop. A flush maps them to faces (rows_to_faces.h): a face row that is
 *    dead or beyond the faces' capacity, an append undone or rolled back,
 *    stays in the list, so its blocks go. FaceBvh::update then drops the
 *    faces whose blocks didn't change, rebuilds the rest and restamps. A
 *    vertex with no edges (a sensor) maps to no face: its flush only
 *    restamps. A Global mark builds in full.
 *  - Marks wait for the next flush. Past a threshold, which doubles, they
 *    are sorted and made unique, so many writes between flushes hold at
 *    most twice the rows they touched.
 *  - Built on first use and kept from then on. Where the grid rebuilds
 *    (rebuild_if_used: compact, its undo, a barrier's failed rollback) it
 *    rebuilds too; a write from outside the editor invalidates both
 *    (Editor::check_index_stamp). rebuild_regions writes no column the tree
 *    reads and marks no row, so it costs nothing here.
 *  - The OwnerMap (face rows -> treelets) lives here, not in the tree, and
 *    isn't copied with it: Editor::face_bvh() hands out copies of the tree,
 *    which later flushes never change.
 *  - A flush with nothing marked whose tree is stale builds in full and
 *    counts it (stale_rebuilds()): the marks and the stamp check should make
 *    that impossible, so the tests require none.
 *  - Quality: with rebuild_degraded a flush that leaves the tree degraded()
 *    builds it in full, and counts it (quality_rebuilds()), so the pause is
 *    visible. */

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/spatial/treelets.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/edit_types.h"
#include "ubertopo/topo/edit/rows_to_faces.h"
#include "ubertopo/topo/face_bvh.h"

namespace ubertopo::topo {

template <geom::CoordType C> class EditBvh {
public:
  bool valid() const
  {
    return valid_;
  }
  void invalidate()
  {
    valid_ = false;
    dirty_.clear();
    bvh_ = FaceBvh<C>();
    map_.clear();
  }
  void mark(Grp g, uint32_t row)
  {
    if (valid_) {
      dirty_.push_back({uint8_t(g), row});
      if (dirty_.size() >= squeeze_at_) {
        /* many writes between flushes: keep each row once, so the marks
         * stay within the rows touched */
        std::sort(dirty_.begin(), dirty_.end());
        dirty_.erase(std::unique(dirty_.begin(), dirty_.end()), dirty_.end());
        squeeze_at_ = std::max<size_t>(kSqueezeMin, 2 * dirty_.size());
      }
    }
  }
  /** Test hook: the marks waiting for a flush. */
  size_t marks() const
  {
    return dirty_.size();
  }
  /** Rebuilds now if the tree is in use (barriers). */
  void rebuild_if_used(const Complex<C> &k)
  {
    if (valid_) {
      build(k);
    }
  }
  /** Builds in full. */
  void build(const Complex<C> &k)
  {
    dirty_.clear();
    bvh_.build(k, FaceBvh<C>::Layout::kDefaultBlocks, map_);
    valid_ = true;
    builds_++;
  }
  /** Brings the tree up to date (builds it on first use). */
  void flush(const Complex<C> &k, bool rebuild_degraded)
  {
    if (!valid_) {
      build(k);
      return;
    }
    if (dirty_.empty()) {
      if (!bvh_.current(k)) {
        /* nothing marked, yet stale: a write that neither marked rows nor
         * moved the version past the editor's stamp. No editor path does
         * this; the tests require stale_rebuilds() == 0 */
        build(k);
        stale_rebuilds_++;
      }
      return;
    }
    litestl::util::Vector<uint32_t, 32> faces, wires;
    bool global = false;
    rows_to_faces(k, dirty_, faces, wires, &global);
    dirty_.clear();
    squeeze_at_ = kSqueezeMin;
    last_faces_ = uint32_t(faces.size());
    BvhUpdateOptions opt;
    opt.global = global;
    const BvhUpdate u = bvh_.update(k, std::span<const uint32_t>(faces.data(), size_t(faces.size())), map_, opt);
    if (u.refused) {
      build(k);
      return;
    }
    builds_ += u.full;
    if (rebuild_degraded && bvh_.degraded()) {
      build(k);
      quality_rebuilds_++;
    }
  }
  const FaceBvh<C> &bvh() const
  {
    return bvh_;
  }
  /** Full builds so far: the first, barriers, global marks, updates over
   * the threshold, quality rebuilds. */
  uint32_t builds() const
  {
    return builds_;
  }
  uint32_t quality_rebuilds() const
  {
    return quality_rebuilds_;
  }
  /** Full builds because the tree was stale with nothing marked: 0 unless
   * something wrote around the editor's marks and stamp. */
  uint32_t stale_rebuilds() const
  {
    return stale_rebuilds_;
  }
  /** The faces the last update was given. */
  uint32_t last_faces() const
  {
    return last_faces_;
  }
  /** Test hook: the kept tree equals a fresh build in what it holds (the
   * blocks, sorted; bounds; bad faces), its invariants hold, the map equals
   * one refilled from it, and it is current. Flush first. */
  bool same_as_fresh(const Complex<C> &k) const
  {
    if (!valid_) {
      return true;
    }
    using Block = typename FaceBvh<C>::Block;
    FaceBvh<C> fresh;
    fresh.build(k);
    const auto sorted = [](const FaceBvh<C> &b) {
      std::vector<Block> v;
      b.for_each_block([&](const Block &x) { v.push_back(x); });
      std::sort(v.begin(), v.end(), [](const Block &x, const Block &y) {
        return x.face != y.face ? x.face < y.face : x.tri[0] < y.tri[0];
      });
      return v;
    };
    const std::vector<Block> a = sorted(bvh_), b = sorted(fresh);
    spatial::OwnerMap m;
    bvh_.treelets().fill_map(m, k.faces.capacity());
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(Block)) == 0) &&
           bvh_.lo() == fresh.lo() && bvh_.hi() == fresh.hi() && bvh_.bad_faces() == fresh.bad_faces() &&
           bvh_.treelets().check_invariants(bvh_.treelet_blocks()) == 0 && m.same_as(map_) && bvh_.current(k);
  }

private:
  FaceBvh<C> bvh_;
  spatial::OwnerMap map_;
  static constexpr size_t kSqueezeMin = 4096;
  RowMarks dirty_;
  size_t squeeze_at_ = kSqueezeMin;
  bool valid_ = false;
  uint32_t builds_ = 0, quality_rebuilds_ = 0, stale_rebuilds_ = 0, last_faces_ = 0;
};

} // namespace ubertopo::topo
