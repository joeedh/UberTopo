#pragma once

/* The editor's face BVH (plan 2026-11-26-bvh-stage-b W11b, §3.3): a FaceBvh
 * kept in step with the editor's TessCache (EditTess, editor_tess.h; plan
 * 2026-12-02-uv-generation W1c).
 *
 *  - It keeps no marks and makes no T(f). A flush flushes EditTess first,
 *    then asks its cache what changed since the generation the tree last
 *    read (TessCache::changed_since) and gives FaceBvh::update exactly those
 *    rows: an attribute write, which changes no entry, costs nothing. A row
 *    without an entry (a dead face, an append undone or rolled back) loses
 *    its blocks. "All" (a Global mark, a barrier that rebuilt the cache, a
 *    drop) builds in full.
 *  - With no changed rows but a stale tree (a lone vertex moved: pos is a
 *    whole column) the update only restamps.
 *  - Built on first use and kept from then on. Where the grid rebuilds
 *    (rebuild_if_used: compact, its undo, a barrier's failed rollback) it
 *    rebuilds too; a write from outside the editor invalidates both
 *    (Editor::check_index_stamp).
 *  - The OwnerMap (face rows -> treelets) lives here, not in the tree, and
 *    isn't copied with it: Editor::face_bvh() hands out copies of the tree,
 *    which later flushes never change.
 *  - bounds_version() moves whenever a build or update changes the tree's
 *    bounds: coredcc's per-tree "bounds changed" signal, for a reader that
 *    keeps the version it last saw.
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
#include "ubertopo/topo/edit/editor_tess.h"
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
    bvh_ = FaceBvh<C>();
    map_.clear();
  }
  /** Rebuilds now if the tree is in use (barriers): after @p tess. */
  void rebuild_if_used(const Complex<C> &k, EditTess<C> &tess)
  {
    if (valid_) {
      build(k, tess);
    }
  }
  /** Builds in full, from @p tess (flushed first). */
  void build(const Complex<C> &k, EditTess<C> &tess)
  {
    build_from(k, tess.flush(k));
  }
  /** Brings the tree up to date (builds it on first use), after @p tess. */
  void flush(const Complex<C> &k, EditTess<C> &tess, bool rebuild_degraded)
  {
    const TessCache<C> &tc = tess.flush(k);
    if (!valid_) {
      build_from(k, tc);
      return;
    }
    const TessChanges ch = tc.changed_since(seen_);
    if (ch.all) {
      build_from(k, tc);
      return;
    }
    litestl::util::Vector<uint32_t> rows;
    for (const auto *v : {&ch.changed, &ch.added, &ch.deleted}) {
      for (const uint32_t f : *v) {
        rows.append(f);
      }
    }
    last_faces_ = uint32_t(rows.size());
    seen_ = ch.generation;
    last_ = BvhUpdate();
    if (rows.size() == 0 && bvh_.current(k)) {
      return;
    }
    const BvhUpdate u = bvh_.update(k, tc, std::span<const uint32_t>(rows.data(), size_t(rows.size())), map_);
    if (u.refused) {
      build_from(k, tc);
      return;
    }
    last_ = u;
    builds_ += u.full;
    bounds_version_ += u.bounds_changed;
    if (rebuild_degraded && bvh_.degraded()) {
      build_from(k, tc);
      quality_rebuilds_++;
    }
  }
  const FaceBvh<C> &bvh() const
  {
    return bvh_;
  }
  /** Full builds so far: the first, barriers, "all" from the cache, updates
   * over the threshold, quality rebuilds. */
  uint32_t builds() const
  {
    return builds_;
  }
  uint32_t quality_rebuilds() const
  {
    return quality_rebuilds_;
  }
  /** The faces the last flush found changed (and gave update, if any). */
  uint32_t last_faces() const
  {
    return last_faces_;
  }
  /** What the last flush's update did (default if it updated nothing or
   * built in full). */
  const BvhUpdate &last_update() const
  {
    return last_;
  }
  /** Moves whenever a build or update changes bounds() (a build after
   * invalidate() always moves it): a reader that kept an older one refits
   * this tree. */
  uint64_t bounds_version() const
  {
    return bounds_version_;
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
  void build_from(const Complex<C> &k, const TessCache<C> &tc)
  {
    const spatial::Box before = bvh_.bounds();
    const bool had = valid_;
    bvh_.build(k, tc, FaceBvh<C>::Layout::kDefaultBlocks, map_);
    seen_ = tc.generation();
    valid_ = true;
    builds_++;
    last_ = BvhUpdate();
    const spatial::Box &now = bvh_.bounds();
    bool same = had && now.empty() == before.empty();
    for (int i = 0; same && !now.empty() && i < 3; i++) {
      same = now.lo[i] == before.lo[i] && now.hi[i] == before.hi[i];
    }
    bounds_version_ += !same;
  }

  FaceBvh<C> bvh_;
  spatial::OwnerMap map_;
  uint64_t seen_ = 0; /* the cache generation the tree was last brought to */
  BvhUpdate last_;
  bool valid_ = false;
  uint32_t builds_ = 0, quality_rebuilds_ = 0, last_faces_ = 0;
  uint64_t bounds_version_ = 0;
};

} // namespace ubertopo::topo
