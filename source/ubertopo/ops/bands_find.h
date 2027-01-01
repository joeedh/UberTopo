#pragma once

/** \file
 * Where parallel cuts go through one flat face (bands.h): from the outline, the
 * holes and the cuts that their corners lie on, to the pairs of corners to
 * connect. It needs no editor and changes nothing. Included by bands.cc, and by
 * shape/deform/ for shapes.
 *
 * Every corner has a level: 2 k + 1 on cut k, 2 k between the cuts k - 1 and k.
 * The levels are given, not computed from the coordinates, so a new corner is on
 * its cut even where rounding put it beside it. No edge of the face crosses a
 * cut: the edges were split first. */

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <tuple>
#include <vector>

#include "ubertopo/geom/predicates.h"
#include "ubertopo/ident/id.h"

namespace ubertopo::ops::bands_detail {

using litestl::math::double3;

inline double dot(const double3 &a, const double3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline double3 cross(const double3 &a, const double3 &b)
{
  return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
}
inline double3 minus(const double3 &a, const double3 &b)
{
  return double3(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

inline bool on_cut(uint32_t level)
{
  return level & 1;
}
/** Whether a cut goes between the levels, or between their corners if both are on cuts. */
inline bool cut_between(uint32_t a, uint32_t b)
{
  const uint32_t lo = std::min(a, b), hi = std::max(a, b);
  return (on_cut(lo) ? lo + 2 : lo + 1) < hi;
}

/** A face: its loops back to back, and a level and an id for each corner. */
template <geom::CoordType C> struct FaceView {
  geom::PolyView<C> loops;
  std::span<const uint32_t> level;
  std::span<const ident::PersistentId> ids;
};

enum class Found : uint8_t {
  Nothing, /* no cut crosses the face */
  Path,    /* a way through the face, from its outline to its outline */
  Stuck,   /* a cut crosses it, and no way was found */
};

/**
 * Finds the next cut of a face. A path has two corners, both on the outline, or
 * also two corners of each hole that it goes through: where it enters the hole
 * and where it leaves it. Every part of it lies on a cut or between two
 * neighboring cuts. After splitting the face along the path, both pieces are
 * looked at again.
 *
 * - The parts on cuts ("links") come from sorting the corners along each cut and
 *   counting which of them the face's edges leave upwards and downwards. A link
 *   is a stretch between neighbors with the face on both of its sides.
 * - A link between two corners of the outline is taken first, the one that
 *   divides the outline most evenly. Otherwise the way follows one cut from the
 *   outline through the holes on it, on a cut near the middle one.
 * - A cut can touch a hole at a single corner, and a loop may not touch itself.
 *   Then the way leaves the hole at another corner, by a diagonal between two
 *   neighboring cuts. After that the hole is part of the outline.
 *
 * Every choice is made by position, and ties by id, so the result doesn't depend
 * on the order of the loops, on their first corners or on the platform.
 */
template <geom::CoordType C> class PathFinder {
public:
  /** @p along: the direction square to the cuts, in which their levels rise. */
  PathFinder(const FaceView<C> &f, const double3 &along) : f_(f), pts_(f.loops.pts), off_(f.loops.off)
  {
    axis_ = geom::project_axis_canonical<C>(f.loops);
    if (axis_ < 0) {
      return;
    }
    outer_ = geom::outer_loop_proj<C>(f.loops, axis_);
    front_ = geom::loop_orientation_proj<C>(f.loops.loop(outer_), axis_);
    loop_.resize(pts_.size());
    for (uint32_t l = 0; l + 1 < off_.size(); l++) {
      std::fill(loop_.begin() + off_[l], loop_.begin() + off_[l + 1], l);
    }
    find_links(along);
  }

  /** The corners of the path, as indices of the face's points. */
  Found find(std::vector<uint32_t> &path)
  {
    path.clear();
    if (links_.empty()) {
      const auto [lo, hi] = std::minmax_element(f_.level.begin(), f_.level.end());
      return cut_between(*lo, *hi) ? Found::Stuck : Found::Nothing;
    }
    return across_outline(path) || along_a_cut(path) || round_a_hole(path) ? Found::Path : Found::Stuck;
  }

private:
  /** Two neighbors on a cut, @p a before @p b in the cut's direction. */
  struct Link {
    uint32_t a, b;
  };
  /** A hole that the search has reached. */
  struct Reached {
    uint32_t in;    /* the corner where it is entered */
    uint32_t from;  /* the corner that the way there leaves, on the outline or on the hole before */
    int before;     /* that hole's place in the list, -1: the outline */
  };
  struct Diagonal {
    double length; /* squared */
    uint32_t from, to;
  };

  uint32_t next(uint32_t i) const
  {
    return i + 1 < off_[loop_[i] + 1] ? i + 1 : off_[loop_[i]];
  }
  uint32_t prev(uint32_t i) const
  {
    return i > off_[loop_[i]] ? i - 1 : off_[loop_[i] + 1] - 1;
  }
  bool outline(uint32_t i) const
  {
    return loop_[i] == outer_;
  }

  void find_links(const double3 &along)
  {
    const auto loop = f_.loops.loop(outer_);
    const double3 o = geom::to_double3<C>(loop[0]);
    double3 normal(0, 0, 0);
    for (size_t i = 1; i + 1 < loop.size(); i++) {
      const double3 n = cross(minus(geom::to_double3<C>(loop[i]), o), minus(geom::to_double3<C>(loop[i + 1]), o));
      normal = double3(normal[0] + n[0], normal[1] + n[1], normal[2] + n[2]);
    }
    const double3 dir = cross(along, normal); /* the face above a cut is on the left */
    struct On {
      uint32_t level;
      double at;
      uint32_t i;
    };
    std::vector<On> on;
    for (uint32_t i = 0; i < pts_.size(); i++) {
      if (on_cut(f_.level[i])) {
        on.push_back({f_.level[i], dot(minus(geom::to_double3<C>(pts_[i]), o), dir), i});
      }
    }
    std::sort(on.begin(), on.end(), [&](const On &x, const On &y) {
      return std::tie(x.level, x.at, f_.ids[x.i]) < std::tie(y.level, y.at, f_.ids[y.i]);
    });
    bool above = false, below = false; /* whether the face is there, just after the corner */
    for (size_t j = 0; j < on.size(); j++) {
      const uint32_t i = on[j].i;
      if (j == 0 || on[j - 1].level != on[j].level) {
        above = below = false;
        cut_begin_.push_back(uint32_t(links_.size()));
      }
      for (const uint32_t n : {prev(i), next(i)}) {
        above ^= f_.level[n] > f_.level[i];
        below ^= f_.level[n] < f_.level[i];
      }
      if (above && below && j + 1 < on.size() && on[j + 1].level == on[j].level) {
        links_.push_back({i, on[j + 1].i});
      }
    }
    /* the cuts that have links */
    cut_begin_.erase(std::unique(cut_begin_.begin(), cut_begin_.end()), cut_begin_.end());
    if (cut_begin_.empty() || cut_begin_.back() != links_.size()) {
      cut_begin_.push_back(uint32_t(links_.size()));
    }
  }

  bool across_outline(std::vector<uint32_t> &path) const
  {
    const int64_t n = off_[outer_ + 1] - off_[outer_];
    int64_t best = n + 1;
    for (const Link &l : links_) {
      if (outline(l.a) && outline(l.b)) {
        const int64_t uneven = std::abs(2 * ((int64_t(l.b) - int64_t(l.a) + n) % n) - n);
        if (uneven < best) {
          best = uneven;
          path = {l.a, l.b};
        }
      }
    }
    return !path.empty();
  }

  /** The cuts, the middle one first. */
  std::vector<std::span<const Link>> from_middle() const
  {
    std::vector<std::span<const Link>> out;
    const int n = int(cut_begin_.size()) - 1;
    for (int d = 0; d <= n; d++) {
      const int at = n / 2 + (d % 2 ? -(d + 1) / 2 : d / 2);
      if (at >= 0 && at < n) {
        out.push_back(std::span<const Link>(links_).subspan(cut_begin_[at], cut_begin_[at + 1] - cut_begin_[at]));
      }
    }
    return out;
  }

  bool along_a_cut(std::vector<uint32_t> &path) const
  {
    for (const std::span<const Link> cut : from_middle()) {
      for (size_t first = 0; first < cut.size(); first++) {
        if (!outline(cut[first].a) || outline(cut[first].b)) {
          continue;
        }
        path = {cut[first].a};
        size_t at = first;
        while (!outline(cut[at].b)) {
          const uint32_t in = cut[at].b;
          size_t out = 0; /* the last link that leaves the hole */
          for (size_t j = at + 1; j < cut.size(); j++) {
            out = loop_[cut[j].a] == loop_[in] ? j : out;
          }
          if (out == 0 || cut[out].a == in) {
            break; /* only touched */
          }
          path.push_back(in);
          path.push_back(cut[out].a);
          at = out;
        }
        if (outline(cut[at].b)) {
          path.push_back(cut[at].b);
          return true;
        }
      }
    }
    path.clear();
    return false;
  }

  /** A search over the holes, breadth first, from the links that leave the outline. */
  bool round_a_hole(std::vector<uint32_t> &path) const
  {
    std::vector<Reached> holes;
    std::vector<uint8_t> seen(pts_.size(), 0); /* the corners where a hole was entered */
    const auto reach = [&](uint32_t from, uint32_t in, int before) {
      for (int i = before; i >= 0; i = holes[i].before) {
        if (loop_[holes[i].in] == loop_[in]) {
          return;
        }
      }
      if (!seen[in]) {
        seen[in] = 1;
        holes.push_back({in, from, before});
      }
    };
    for (const std::span<const Link> cut : from_middle()) {
      for (const Link &l : cut) {
        if (outline(l.a) != outline(l.b)) {
          outline(l.a) ? reach(l.a, l.b, -1) : reach(l.b, l.a, -1);
        }
      }
    }
    size_t diagonals = 0; /* the holes whose diagonals to other holes were followed */
    for (size_t at = 0; at < holes.size() || diagonals < holes.size(); at++) {
      if (at == holes.size()) {
        to_other_holes(holes, int(diagonals++), reach);
        at--;
        continue;
      }
      if (finish(holes, int(at), path)) {
        return true;
      }
      for (const Link &l : links_) {
        for (const auto &[u, w] : {std::pair(l.a, l.b), std::pair(l.b, l.a)}) {
          if (loop_[u] == loop_[holes[at].in] && u != holes[at].in && !outline(w) && loop_[w] != loop_[u]) {
            reach(u, w, int(at));
          }
        }
      }
    }
    return false;
  }

  /** From the hole holes[@p at] to a corner of the outline other than the one where the way began. */
  bool finish(const std::vector<Reached> &holes, int at, std::vector<uint32_t> &path) const
  {
    uint32_t start = 0;
    for (int i = at; i >= 0; i = holes[i].before) {
      start = holes[i].from;
    }
    const uint32_t in = holes[at].in;
    uint32_t from = 0, to = 0;
    bool found = false;
    for (const Link &l : links_) {
      for (const auto &[u, w] : {std::pair(l.a, l.b), std::pair(l.b, l.a)}) {
        if (!found && loop_[u] == loop_[in] && u != in && outline(w) && w != start) {
          from = u, to = w, found = true;
        }
      }
    }
    if (!found) {
      for (const Diagonal &d : diagonals_from(in, outer_)) {
        if (d.to != start && visible(d.from, d.to) && clear_of_way(holes, at, d.from, d.to)) {
          from = d.from, to = d.to, found = true;
          break;
        }
      }
    }
    if (!found) {
      return false;
    }
    path = {to, from};
    for (int i = at; i >= 0; i = holes[i].before) {
      path.push_back(holes[i].in);
      path.push_back(holes[i].from);
    }
    std::reverse(path.begin(), path.end());
    return true;
  }

  template <typename Fn> void to_other_holes(const std::vector<Reached> &holes, int at, Fn &&reach) const
  {
    std::vector<Diagonal> found;
    for (uint32_t l = 0; l + 1 < off_.size(); l++) {
      if (l == outer_ || l == loop_[holes[at].in]) {
        continue;
      }
      for (const Diagonal &d : diagonals_from(holes[at].in, l)) {
        if (visible(d.from, d.to) && clear_of_way(holes, at, d.from, d.to)) {
          found.push_back(d);
          break;
        }
      }
    }
    sort(found);
    for (const Diagonal &d : found) {
      reach(d.from, d.to, at);
    }
  }

  void sort(std::vector<Diagonal> &d) const
  {
    std::sort(d.begin(), d.end(), [&](const Diagonal &x, const Diagonal &y) {
      return std::tie(x.length, f_.ids[x.from], f_.ids[x.to]) < std::tie(y.length, f_.ids[y.from], f_.ids[y.to]);
    });
  }

  /** From the corners of @p in's loop but @p in to those of loop @p to, without
   * a cut between them, shortest first. The function links two corners on the
   * same cut if the segment between the corners is unobstructed. */
  std::vector<Diagonal> diagonals_from(uint32_t in, uint32_t to) const
  {
    std::vector<Diagonal> out;
    for (uint32_t u = off_[loop_[in]]; u < off_[loop_[in] + 1]; u++) {
      const double3 p = geom::to_double3<C>(pts_[u]);
      for (uint32_t w = off_[to]; u != in && w < off_[to + 1]; w++) {
        if (!cut_between(f_.level[u], f_.level[w]) && !(on_cut(f_.level[u]) && f_.level[u] == f_.level[w])) {
          const double3 d = minus(geom::to_double3<C>(pts_[w]), p);
          out.push_back({dot(d, d), u, w});
        }
      }
    }
    sort(out);
    return out;
  }

  /** +1: @p c is on the left of the way from @p a to @p b, seen from the face's front. */
  int side(uint32_t a, uint32_t b, uint32_t c) const
  {
    return front_ * geom::orient2d_proj<C>(pts_[a], pts_[b], pts_[c], axis_);
  }
  /** The segments cross between their ends. */
  bool crosses(uint32_t a, uint32_t b, uint32_t p, uint32_t q) const
  {
    if (a == p || a == q || b == p || b == q) {
      return false; /* on_segment finds a corner on the other segment */
    }
    return side(a, b, p) * side(a, b, q) < 0 && side(p, q, a) * side(p, q, b) < 0;
  }
  /** Corner @p c is on the segment from @p a to @p b, between its ends, seen along the face's axis. */
  bool on_segment(uint32_t a, uint32_t b, uint32_t c) const
  {
    if (c == a || c == b || side(a, b, c) != 0) {
      return false;
    }
    /* The first test is the right one: it leaves out the coordinate along the axis, as side() does. The second doesn't.
     * On a face square to x its answer can depend on rounding in x, and a corner beyond the ends can count as between
     * them. It stays because it only rules out a diagonal, and without it many meshes would be cut along other
     * diagonals than before, with other keys. */
    const auto between = [](int from_a, int to_b) { return from_a != 0 && from_a == to_b; };
    const auto &p = pts_[a], &q = pts_[b], &u = pts_[c];
    return between(geom::lex_compare_proj<C>(p, u, axis_), geom::lex_compare_proj<C>(u, q, axis_)) ||
           between(geom::lex_compare<C>(p, u), geom::lex_compare<C>(u, q));
  }
  /** The way from corner @p u to @p w starts into the face, meets no corner and crosses no edge. */
  bool visible(uint32_t u, uint32_t w) const
  {
    const uint32_t p = prev(u), n = next(u);
    const bool convex = side(p, u, n) > 0;
    const bool inside = convex ? side(u, n, w) > 0 && side(p, u, w) > 0 : side(u, n, w) > 0 || side(p, u, w) > 0;
    if (!inside) {
      return false;
    }
    for (uint32_t i = 0; i < pts_.size(); i++) {
      if (on_segment(u, w, i) || crosses(u, w, i, next(i))) {
        return false;
      }
    }
    return true;
  }
  /** The diagonal doesn't cross the way to holes[@p at], which can have diagonals too. */
  bool clear_of_way(const std::vector<Reached> &holes, int at, uint32_t u, uint32_t w) const
  {
    for (int i = at; i >= 0; i = holes[i].before) {
      if (crosses(u, w, holes[i].from, holes[i].in)) {
        return false;
      }
    }
    return true;
  }

  FaceView<C> f_;
  std::span<const geom::Point<C>> pts_;
  std::span<const uint32_t> off_;
  int axis_ = -1, front_ = 0;
  uint32_t outer_ = 0;
  std::vector<uint32_t> loop_;
  std::vector<Link> links_;          /* cut by cut, each in the cut's direction */
  std::vector<uint32_t> cut_begin_{}; /* where each cut's links begin, and the end */
};

} // namespace ubertopo::ops::bands_detail
