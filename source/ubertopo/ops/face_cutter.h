#pragma once

/** \file
 * Cuts a face into the triangles that cover it (triangulate.h). Included by
 * triangulate.cc only. */

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "ubertopo/ops/cut_search.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/face_geom.h"

namespace ubertopo::ops {

/** A triangle by its corners' vertex rows. */
struct Tri {
  uint32_t v[3];
  uint32_t from(uint32_t i) const
  {
    return v[i];
  }
  uint32_t to(uint32_t i) const
  {
    return v[i == 2 ? 0 : i + 1];
  }
};

/**
 * Splits a face along the sides of its triangles, one cut at a time.
 *
 * - The order of the cuts decides the ids of the triangles, which files keep:
 *   changing it changes what a saved script or file refers to. Each cut is
 *   the most even one that CutSearch finds. The corners are numbered as the
 *   face's loops list them, with the outline first, so neither the rows nor
 *   the order of the triangles matters.
 * - The open pieces are in a list. A face can need as many cuts, one inside
 *   the other, as it has corners, which is far too deep for recursion.
 */
template <geom::CoordType C> class FaceCutter {
public:
  /** The rows of the triangles made. */
  std::vector<topo::FaceRef> done;

  explicit FaceCutter(topo::Editor<C> &ed) : ed_(ed), k_(ed.complex())
  {
  }

  /** Face @p f, which @p tris cover. Vertices aren't made meanwhile. */
  topo::EditCode cut(topo::FaceRef f, const std::vector<Tri> &tris)
  {
    using topo::EditCode;
    tris_ = tris.data();
    const uint32_t n = uint32_t(tris.size());
    corner_.resize(k_.verts.capacity());
    local_.resize(n);
    order_.resize(n);
    for (uint32_t t = 0; t < n; t++) {
      order_[t] = t;
    }
    find_neighbours(n);
    open_.assign(1, {f, 0, n});
    uint32_t outline = outline_of(f); /* of a piece, the first loop */
    while (!open_.empty()) {
      const Piece p = open_.back();
      open_.pop_back();
      if (p.end - p.begin == 1) {
        done.push_back(p.f);
        continue;
      }
      describe(p, outline);
      outline = 0;
      if (!search_.find(path_)) {
        return EditCode::ChainNotSimple;
      }
      cut_.clear();
      for (const uint32_t c : path_) {
        cut_.push_back(topo::VertRef(rows_[c]));
      }
      topo::FaceRef other;
      const EditCode c = cut_.size() == 2 ? ed_.split_face(p.f, cut_[0], cut_[1], &other) :
                                            ed_.connect_loops(p.f, {cut_.data(), cut_.size()}, &other);
      if (c != EditCode::Ok) {
        return c;
      }
      const uint32_t middle = share(p);
      open_.push_back({p.f, p.begin, middle});
      open_.push_back({other, middle, p.end});
    }
    return EditCode::Ok;
  }

private:
  static constexpr uint32_t kNone = ~0u;
  /** A face that the triangles order_[begin .. end) cover. */
  struct Piece {
    topo::FaceRef f;
    uint32_t begin, end;
  };

  uint32_t outline_of(topo::FaceRef f)
  {
    uint32_t loops = 0;
    k_.for_each_loop(f, [&](topo::LoopRef) { loops++; });
    if (loops == 1) {
      return 0;
    }
    topo::FacePoints<C> fp;
    fp.gather(k_, f);
    return geom::outer_loop_proj<C>(fp.view(), geom::project_axis_canonical<C>(fp.view()));
  }

  /** next_: for side i of triangle t, at 3 t + i, the same side of its neighbour. */
  void find_neighbours(uint32_t n)
  {
    by_side_.clear();
    for (uint32_t s = 0; s < 3 * n; s++) {
      const uint32_t a = tris_[s / 3].from(s % 3), b = tris_[s / 3].to(s % 3);
      by_side_.push_back({(uint64_t(std::min(a, b)) << 32) | std::max(a, b), s});
    }
    std::sort(by_side_.begin(), by_side_.end());
    next_.assign(3 * size_t(n), kNone);
    for (size_t i = 0; i + 1 < by_side_.size(); i++) {
      if (by_side_[i].first == by_side_[i + 1].first) {
        next_[by_side_[i].second] = by_side_[i + 1].second;
        next_[by_side_[i + 1].second] = by_side_[i].second;
      }
    }
  }

  /** Writes @p p, whose loop number @p outline is the outline, to search_. */
  void describe(const Piece &p, uint32_t outline)
  {
    rows_.clear();
    search_.start.assign(1, 0);
    for (const bool first : {true, false}) {
      uint32_t ordinal = 0;
      k_.for_each_loop(p.f, [&](topo::LoopRef l) {
        if ((ordinal++ == outline) != first) {
          return;
        }
        k_.for_each_coedge(l, [&](topo::CoedgeRef c) {
          const uint32_t v = k_.start_vert(c).i;
          corner_[v] = uint32_t(rows_.size());
          rows_.push_back(v);
        });
        search_.start.push_back(uint32_t(rows_.size()));
      });
    }
    for (uint32_t i = p.begin; i < p.end; i++) {
      local_[order_[i]] = i - p.begin;
    }
    search_.triangles = p.end - p.begin;
    search_.diagonals.clear();
    for (uint32_t i = p.begin; i < p.end; i++) {
      const uint32_t t = order_[i];
      for (uint32_t s = 3 * t; s < 3 * t + 3; s++) {
        if (next_[s] != kNone && s < next_[s]) {
          const uint32_t a = corner_[tris_[t].from(s % 3)], b = corner_[tris_[t].to(s % 3)];
          search_.diagonals.push_back({std::min(a, b), std::max(a, b), {local_[t], local_[next_[s] / 3]}});
        }
      }
    }
    std::sort(search_.diagonals.begin(), search_.diagonals.end(),
              [](const Diagonal &x, const Diagonal &y) { return x.a != y.a ? x.a < y.a : x.b < y.b; });
  }

  /** Shares out the triangles of @p p after the cut path_: first the ones that
   * its face keeps, up to the result, then the other face's. */
  uint32_t share(const Piece &p)
  {
    uint32_t seed = kNone; /* the triangle along the cut, which the face that stays has (Editor::split_face) */
    for (size_t i = 0; i < path_.size(); i += 2) {
      const uint32_t a = std::min(path_[i], path_[i + 1]), b = std::max(path_[i], path_[i + 1]);
      const auto d = std::lower_bound(search_.diagonals.begin(), search_.diagonals.end(), std::pair(a, b),
                                      [](const Diagonal &x, const std::pair<uint32_t, uint32_t> &y) {
                                        return x.a != y.first ? x.a < y.first : x.b < y.second;
                                      });
      for (const uint32_t l : d->t) {
        const uint32_t t = order_[p.begin + l];
        for (uint32_t j = 0; j < 3; j++) {
          const uint32_t from = corner_[tris_[t].from(j)], to = corner_[tris_[t].to(j)];
          if (std::min(from, to) == a && std::max(from, to) == b) {
            next_[3 * t + j] = kNone;
            seed = from == path_[0] ? t : seed;
          }
        }
      }
    }
    kept_.assign(1, seed);
    local_[seed] = kNone;
    for (size_t q = 0; q < kept_.size(); q++) {
      for (uint32_t s = 3 * kept_[q]; s < 3 * kept_[q] + 3; s++) {
        if (next_[s] != kNone && local_[next_[s] / 3] != kNone) {
          local_[next_[s] / 3] = kNone;
          kept_.push_back(next_[s] / 3);
        }
      }
    }
    const uint32_t middle = uint32_t(kept_.size());
    for (uint32_t i = p.begin; i < p.end; i++) {
      if (local_[order_[i]] != kNone) {
        kept_.push_back(order_[i]);
      }
    }
    std::copy(kept_.begin(), kept_.end(), order_.begin() + p.begin);
    return p.begin + middle;
  }

  topo::Editor<C> &ed_;
  const topo::Complex<C> &k_;
  const Tri *tris_ = nullptr;
  CutSearch search_;
  std::vector<Piece> open_;
  std::vector<uint32_t> corner_, rows_;       /* a vertex row's number in the piece, and back */
  std::vector<uint32_t> order_, local_, next_; /* triangles by piece, their numbers in it, their neighbours */
  std::vector<uint32_t> path_, kept_;
  std::vector<topo::VertRef> cut_;
  std::vector<std::pair<uint64_t, uint32_t>> by_side_;
};

} // namespace ubertopo::ops
