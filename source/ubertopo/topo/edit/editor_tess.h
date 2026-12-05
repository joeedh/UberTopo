#pragma once

/* The editor's TessCache (plan 2026-12-02-uv-generation §4.3, W1c): T(f) of
 * every live face, kept in step with the complex by the rows the editor
 * marks, like EditBvh. It is the editor's one cache and its only updater
 * (OI-UV-5): the face BVH, the face grid, filtered validation and dcc's
 * Spatial read it, and keep no T(f) of their own.
 *
 *  - touch(), alloc() and restore() mark the rows they write, put back or
 *    drop. A flush maps them to faces (rows_to_faces.h) and gives those to
 *    TessCache::update, which compares each new entry with the old one, so
 *    only real changes move generations: an attribute write changes nothing.
 *  - "All" (TessCache::changed_since) after: a Global mark (build), a
 *    barrier that rebuilds (rebuild_if_used: compact, its undo, a barrier's
 *    failed rollback), and invalidate() (check_index_stamp: a write from
 *    outside the editor), which drops the cache until the next flush.
 *  - Built on first use and kept from then on.
 *  - A flush with nothing marked whose cache is stale builds in full and
 *    counts it (stale_rebuilds()): the marks and the stamp check should make
 *    that impossible, so the tests require none.
 *  - Readers that must learn what changed keep the cache generation they
 *    last read and ask changed_since. Readers on other threads take copies
 *    (O(pages)) on the owning thread. */

#include <algorithm>
#include <cstdint>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/edit_types.h"
#include "ubertopo/topo/edit/rows_to_faces.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

template <geom::CoordType C> class EditTess {
public:
  /** Built, and kept by the marks from now on. */
  bool valid() const
  {
    return cache_.built();
  }
  /** Drops the cache: readers' changed_since answers "all", and the next
   * flush builds. */
  void invalidate()
  {
    dirty_.clear();
    squeeze_at_ = kSqueezeMin;
    cache_.drop();
  }
  void mark(Grp g, uint32_t row)
  {
    if (valid()) {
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
  /** Rebuilds now if the cache is in use (barriers). */
  void rebuild_if_used(const Complex<C> &k)
  {
    if (valid()) {
      build(k);
    }
  }
  /** Builds in full. */
  void build(const Complex<C> &k)
  {
    dirty_.clear();
    squeeze_at_ = kSqueezeMin;
    cache_.build(k);
    last_ = TessUpdate();
    last_.full = true;
    builds_++;
  }
  /** Brings the cache up to date (builds it on first use) and returns it. */
  const TessCache<C> &flush(const Complex<C> &k)
  {
    if (!valid()) {
      build(k);
      return cache_;
    }
    if (dirty_.empty()) {
      if (!cache_.current(k)) {
        /* nothing marked, yet stale: a write that neither marked rows nor
         * moved the version past the editor's stamp. No editor path does
         * this; the tests require stale_rebuilds() == 0 */
        build(k);
        stale_rebuilds_++;
      }
      return cache_;
    }
    litestl::util::Vector<uint32_t, 32> faces, wires;
    bool global = false;
    rows_to_faces(k, dirty_, faces, wires, &global);
    dirty_.clear();
    squeeze_at_ = kSqueezeMin;
    if (global) {
      /* a Global row: .g.skeleton_tol may have moved, which every curved
       * face reads */
      build(k);
      return cache_;
    }
    last_faces_ = uint32_t(faces.size());
    last_ = cache_.update(k, std::span<const uint32_t>(faces.data(), size_t(faces.size())));
    return cache_;
  }
  /** The cache as of the last flush (flush first to read it current). */
  const TessCache<C> &cache() const
  {
    return cache_;
  }
  /** Full builds so far: the first, barriers, Global marks, stale ones. */
  uint32_t builds() const
  {
    return builds_;
  }
  /** Full builds because the cache was stale with nothing marked. */
  uint32_t stale_rebuilds() const
  {
    return stale_rebuilds_;
  }
  /** The faces the last update was given, and what it did. */
  uint32_t last_faces() const
  {
    return last_faces_;
  }
  const TessUpdate &last_update() const
  {
    return last_;
  }

private:
  TessCache<C> cache_;
  static constexpr size_t kSqueezeMin = 4096;
  RowMarks dirty_;
  size_t squeeze_at_ = kSqueezeMin;
  TessUpdate last_;
  uint32_t builds_ = 0, stale_rebuilds_ = 0, last_faces_ = 0;
};

} // namespace ubertopo::topo
