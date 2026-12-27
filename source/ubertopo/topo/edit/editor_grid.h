#pragma once

/* The editor's face-box grid (plan P3b W5, C6, C13): a FaceGrid kept in step
 * with the complex by dirty rows, like EditIndex.
 *
 *  - touch(), alloc() and restore() mark the rows they write, put back or
 *    drop. A flush re-reads, from the current state, the faces and wires
 *    each marked row belongs to (rows_to_faces.h, shared with the face
 *    BVH). Rollback and undo therefore refresh exactly the
 *    faces whose boxes they restore (C6), and a face appended and then
 *    dropped loses its entries.
 *  - The grid is built on first use (the first Local or OnCommit
 *    validation) and kept from then on; compact barriers and stale-stamp
 *    checks rebuild it eagerly when it exists (C13). rebuild_regions leaves
 *    it alone: it holds geometry only, which build_regions doesn't write
 *    (plan 2026-11-22 §2.3).
 *  - The cell size is chosen at each of those builds, and again by the flush
 *    that brings the faces updated since then to half of those there were
 *    then. Up to that point most faces are still the ones it was chosen for.
 *    The grid is built again only if the size, a power of two, is another
 *    one. So cutting a few large faces into thousands of small ones doesn't
 *    leave them all in the same few cells, and a drag that moves every corner
 *    keeps its grid. What a check finds doesn't depend on the size.
 *  - Face boxes and large faces' triangles come from the editor's EditTess
 *    (plan 2026-12-02-uv-generation W1c), flushed first. */

#include <algorithm>
#include <cstdint>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/edit_types.h"
#include "ubertopo/topo/edit/editor_tess.h"
#include "ubertopo/topo/edit/rows_to_faces.h"
#include "ubertopo/topo/face_grid.h"

namespace ubertopo::topo {

template <geom::CoordType C> class EditGrid {
public:
  bool valid() const
  {
    return grid_.valid();
  }
  void invalidate()
  {
    grid_.invalidate();
    clear_marks();
  }
  void mark(Grp g, uint32_t row)
  {
    if (grid_.valid()) {
      dirty_.push_back({uint8_t(g), row});
      if (dirty_.size() >= squeeze_at_) { /* as EditTess: undo and redo mark, and never flush */
        std::sort(dirty_.begin(), dirty_.end());
        dirty_.erase(std::unique(dirty_.begin(), dirty_.end()), dirty_.end());
        squeeze_at_ = std::max<size_t>(kSqueezeMin, 2 * dirty_.size());
      }
    }
  }
  /** Rebuilds now if the grid is in use (barriers, stale stamps). */
  void rebuild_if_used(const Complex<C> &k, EditTess<C> &tess)
  {
    if (grid_.valid()) {
      clear_marks();
      build(k, tess.flush(k));
    }
  }
  /** Brings the grid up to date (builds it on first use), after @p tess. */
  void flush(const Complex<C> &k, EditTess<C> &tess)
  {
    const TessCache<C> &tc = tess.flush(k);
    if (!grid_.valid()) {
      clear_marks();
      build(k, tc);
      return;
    }
    if (dirty_.empty()) {
      return;
    }
    litestl::util::Vector<uint32_t, 32> faces, wires;
    rows_to_faces(k, dirty_, faces, wires);
    clear_marks();
    updated_ += size_t(faces.size());
    if (updated_ >= std::max(kMinUpdated, faces_then_ / 2)) {
      const double cell = FaceGrid::choose_cell(k, tc);
      chosen(k);
      if (cell != grid_.cell()) {
        grid_.build_with_cell(k, tc, cell);
        return;
      }
    }
    for (uint32_t f : faces) {
      grid_.update_face(k, tc, f);
    }
    for (uint32_t e : wires) {
      grid_.update_wire(k, e);
    }
  }
  const FaceGrid &grid() const
  {
    return grid_;
  }
  /** Test hook: the kept grid equals one rebuilt with the same cell size.
   * Flush first. */
  bool same_as_fresh(const Complex<C> &k) const
  {
    if (!grid_.valid()) {
      return true;
    }
    FaceGrid fresh;
    fresh.build_with_cell(k, grid_.cell());
    return grid_.same_as(fresh);
  }

  /** Test hook: the marks waiting for a flush. */
  size_t marks() const
  {
    return dirty_.size();
  }

private:
  static constexpr size_t kSqueezeMin = 4096;
  static constexpr size_t kMinUpdated = 64; /* so few faces in one cell do no harm */
  void build(const Complex<C> &k, const TessCache<C> &tc)
  {
    grid_.build(k, tc);
    chosen(k);
  }
  void chosen(const Complex<C> &k)
  {
    faces_then_ = k.faces.live_count();
    updated_ = 0;
  }
  void clear_marks()
  {
    dirty_.clear();
    squeeze_at_ = kSqueezeMin;
  }

  FaceGrid grid_;
  size_t faces_then_ = 0; /* live faces when the cell size was last chosen */
  size_t updated_ = 0;    /* faces given to update_face since then */
  RowMarks dirty_;
  size_t squeeze_at_ = kSqueezeMin;
};

} // namespace ubertopo::topo
