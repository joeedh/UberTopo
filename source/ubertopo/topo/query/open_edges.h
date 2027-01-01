#pragma once

/* The open edges of a complex, and the loops they form (plan 2026-12-24-open-edges-add-face).
 *
 *  - An edge with exactly one coedge is open: one face ends there. open_edges() counts coedges and follows no link, so a
 *    complex with broken links is safe to ask, though its answer may be wrong.
 *  - open_loops() walks from open edge to open edge, and needs sound links. Where the path meets itself, a loop is cut
 *    off and the walk goes on. At a vertex with several open edges it takes, in this order:
 *     1. one that the faces at the vertex don't join to the edge it came by, so that it goes round a hole and not
 *        round the faces beside it, where holes touch in a corner;
 *     2. one that closes a loop;
 *     3. of those by rule 1, one that its face runs the same way along the path as the edge it came by. Only if the
 *        complex's faces are wound alike, which every edge with two coedges shows;
 *     4. one that turns the way the path last turned, as round a front beside another missing front;
 *     5. the one with the smallest angle to the edge it came by.
 *  - A face missing beside a partition leaves a path and no loop, since the edge that it shared with the partition still
 *    has two faces. So other edges may close loops too:
 *     - a flat piece of a path or a loop is cut off by an edge between its ends, unless faces lie there: two holes that
 *       meet at a corner of the partition leave one path, and two holes side by side one loop round both;
 *     - then a path is closed by the edge between its ends, or, for a room between two others, by another path that has
 *       the same ends or that edges join to them;
 *     - from each edge that is left, the tightest turns in a plane lead round a hole, over edges that other holes have
 *       too: the open edge between two missing fronts borders both.
 *    What is left is dropped: a missing face with two edges that aren't open, side by side, isn't found.
 *  - The outline of a face that exists isn't given as a loop. A hole in a face is.
 *
 * open_loops() does not judge which loops are holes. The outer border of a sheet also forms a loop, and loops need not
 * be flat. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/radial.h"

namespace ubertopo::topo {

/** The rows of the live edges that exactly one live coedge names, in row order. */
template <geom::CoordType C> std::vector<uint32_t> open_edges(const Complex<C> &k)
{
  std::vector<uint8_t> uses(k.edges.capacity(), 0);
  k.coedges.for_each_live([&](uint32_t c) {
    const uint32_t e = k.edge_of(CoedgeRef(c)).i;
    if (e < uses.size() && uses[e] < 2) {
      uses[e]++;
    }
  });
  std::vector<uint32_t> out;
  k.edges.for_each_live([&](uint32_t e) {
    if (uses[e] == 1) {
      out.push_back(e);
    }
  });
  return out;
}

namespace open_detail {

template <geom::CoordType C> class LoopWalk {
public:
  using Loop = std::vector<uint32_t>; /* vertex rows */

  LoopWalk(const Complex<C> &k, std::span<const uint32_t> open) : k_(k), open_(open)
  {
    unused_.assign(k.edges.capacity(), 0);
    place_.assign(k.verts.capacity(), -1);
    ends_.reserve(2 * open.size());
    for (const uint32_t e : open) {
      const auto vs = k.edge_verts(EdgeRef(e));
      unused_[e] = 1;
      ends_.emplace_back(vs[0].i, e);
      ends_.emplace_back(vs[1].i, e);
    }
    std::sort(ends_.begin(), ends_.end());
    k.edges.for_each_live([&](uint32_t e) {
      const CoedgeRef c = k.edge_coedge(EdgeRef(e)), d = c ? k.radial_next(c) : c;
      if (c && d != c && k.radial_next(d) == c && k.start_vert(c) == k.start_vert(d)) {
        wound_alike_ = false;
      }
    });
  }

  std::vector<Loop> run()
  {
    /* from the ends of paths first: a start at the wall between two missing fronts could go either way */
    for (const auto &[v, e] : ends_) {
      if (unused_[e] && unused_at(v).size() == 1) {
        walk(e, v);
      }
    }
    for (const uint32_t e : open_) {
      while (unused_[e]) {
        const auto [first, v] = start(e);
        walk(first, v);
      }
    }
    for (Loop &l : rings_) {
      if (!split(l, true)) {
        add_loop(std::move(l));
      }
    }
    for (size_t i = 0; i < paths_.size(); i++) { /* split adds paths */
      Loop p = std::move(paths_[i]);
      paths_[i].clear();
      if (!split(p, false)) {
        paths_[i] = std::move(p);
      }
    }
    std::erase_if(paths_, [](const Loop &p) { return p.empty(); });
    close_paths();
    /* one loop can be found twice, from both sides of a piece */
    std::set<Loop> known;
    std::erase_if(loops_, [&](Loop l) {
      std::sort(l.begin(), l.end());
      return !known.insert(std::move(l)).second;
    });
    /* the shortest first: holes before the outside of a sheet */
    std::stable_sort(loops_.begin(), loops_.end(), [](const Loop &a, const Loop &b) { return a.size() < b.size(); });
    return std::move(loops_);
  }

private:
  const Complex<C> &k_;
  std::span<const uint32_t> open_;
  std::vector<uint8_t> unused_;                      /* by edge: open, and in no path yet */
  std::vector<int> place_;                           /* by vertex: where on the current path, or -1 */
  std::vector<std::pair<uint32_t, uint32_t>> ends_;  /* (vertex, open edge), sorted */
  std::vector<Loop> loops_, rings_, paths_; /* rings_: closed by open edges alone */
  bool wound_alike_ = true;

  uint32_t other(uint32_t e, uint32_t v) const
  {
    const auto vs = k_.edge_verts(EdgeRef(e));
    return vs[0].i == v ? vs[1].i : vs[0].i;
  }
  /* the open edges at v that are in no path yet */
  std::vector<uint32_t> unused_at(uint32_t v) const
  {
    std::vector<uint32_t> out;
    for (auto it = std::lower_bound(ends_.begin(), ends_.end(), std::pair(v, 0u)); it != ends_.end() && it->first == v; ++it)
    {
      if (unused_[it->second]) {
        out.push_back(it->second);
      }
    }
    return out;
  }
  EdgeRef edge_between(uint32_t a, uint32_t b) const
  {
    EdgeRef found;
    k_.for_each_edge_at(VertRef(a), [&](EdgeRef e) { found = other(e.i, a) == b ? e : found; });
    return found;
  }
  /* whether e's one face runs it from v on */
  bool from(uint32_t e, uint32_t v) const
  {
    return k_.start_vert(k_.edge_coedge(EdgeRef(e))).i == v;
  }
  /* the edges that faces at v join to e, with e, sorted */
  std::vector<uint32_t> joined(uint32_t e, uint32_t v) const
  {
    std::vector<uint32_t> seen{e};
    for (size_t i = 0; i < seen.size(); i++) {
      k_.for_each_radial(EdgeRef(seen[i]), [&](CoedgeRef c) {
        const uint32_t x = k_.edge_of(k_.start_vert(c).i == v ? k_.prev(c) : k_.next(c)).i;
        if (std::find(seen.begin(), seen.end(), x) == seen.end()) {
          seen.push_back(x);
        }
      });
    }
    std::sort(seen.begin(), seen.end());
    return seen;
  }
  using D3 = std::array<double, 3>;
  D3 difference(uint32_t a, uint32_t b) const
  {
    D3 d;
    for (int i = 0; i < 3; i++) {
      d[i] = geom::CoordTraits<C>::to_double(k_.pos(VertRef(b))[i]) - geom::CoordTraits<C>::to_double(k_.pos(VertRef(a))[i]);
    }
    return d;
  }
  /* the direction from vertex a to b, of length 1 */
  D3 direction(uint32_t a, uint32_t b) const
  {
    D3 d = difference(a, b);
    const double s = dot(d, d);
    for (double &x : d) {
      x = s > 0 ? x / std::sqrt(s) : 0;
    }
    return d;
  }
  static double dot(const D3 &a, const D3 &b)
  {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  }
  static D3 cross(const D3 &a, const D3 &b)
  {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  }
  /* the axis of the path's last turn; 0 if it has gone straight so far */
  D3 last_turn(const Loop &vs) const
  {
    for (size_t i = vs.size(); i > 2; i--) {
      const D3 t = cross(direction(vs[i - 3], vs[i - 2]), direction(vs[i - 2], vs[i - 1]));
      if (dot(t, t) > 1e-12) {
        return t;
      }
    }
    return {0, 0, 0};
  }

  /* the edge to go on by from the end of path vs, reached by edge e; NONE if there is none */
  uint32_t next(uint32_t e, const Loop &vs) const
  {
    const uint32_t v = vs.back();
    const std::vector<uint32_t> at = unused_at(v);
    if (at.size() < 2) {
      return at.empty() ? NONE : at[0];
    }
    const std::vector<uint32_t> fan = joined(e, v);
    const D3 came = direction(other(e, v), v), turn = last_turn(vs);
    uint32_t best = NONE;
    std::tuple<bool, bool, bool, bool, double> top;
    for (const uint32_t x : at) {
      const bool across = !std::binary_search(fan.begin(), fan.end(), x);
      const D3 go = direction(v, other(x, v));
      const std::tuple rank(across, place_[other(x, v)] >= 0, wound_alike_ && across && from(x, v) != from(e, v),
                            dot(cross(came, go), turn) > 1e-9, -dot(came, go));
      if (best == NONE || rank > top) {
        best = x, top = rank;
      }
    }
    return best;
  }

  /* where to start so that e's path is walked from its end, if it has one: an edge, and the vertex to leave by it */
  std::pair<uint32_t, uint32_t> start(uint32_t e) const
  {
    std::pair<uint32_t, uint32_t> found(e, k_.edge_verts(EdgeRef(e))[0].i);
    for (const VertRef side : k_.edge_verts(EdgeRef(e))) {
      uint32_t x = e, v = side.i;
      std::vector<uint32_t> at = unused_at(v);
      while (at.size() == 2) {
        x = at[0] == x ? at[1] : at[0];
        if (x == e) {
          return found; /* a loop by itself */
        }
        v = other(x, v);
        at = unused_at(v);
      }
      if (at.size() == 1) {
        return {x, v};
      }
      if (at.size() % 2 == 1) {
        found = {x, v};
      }
    }
    return found;
  }

  /* one path, from vertex v by edge e */
  void walk(uint32_t e, uint32_t v)
  {
    Loop vs{v};
    std::vector<uint32_t> es;
    place_[v] = 0;
    while (e != NONE) {
      unused_[e] = 0;
      es.push_back(e);
      v = other(e, v);
      if (const int p = place_[v]; p >= 0) {
        rings_.emplace_back(vs.begin() + p, vs.end());
        for (size_t i = size_t(p) + 1; i < vs.size(); i++) {
          place_[vs[i]] = -1;
        }
        vs.resize(size_t(p) + 1);
        es.resize(size_t(p));
        if (es.empty()) {
          break;
        }
      }
      else {
        place_[v] = int(vs.size());
        vs.push_back(v);
      }
      e = next(es.back(), vs);
    }
    for (const uint32_t x : vs) {
      place_[x] = -1;
    }
    if (!es.empty()) {
      paths_.push_back(std::move(vs));
    }
  }

  bool flat(const Loop &vs) const
  {
    bool degenerate = false;
    return planar(vs, degenerate) && !degenerate;
  }
  /* false also for corners on one line */
  bool bent(const Loop &vs) const
  {
    bool degenerate = false;
    return !planar(vs, degenerate) && !degenerate;
  }
  /* in one plane; with double coordinates, except for rounding (flat_enough.h) */
  bool planar(const Loop &vs, bool &degenerate) const
  {
    std::vector<geom::Point<C>> pts;
    for (const uint32_t v : vs) {
      pts.push_back(k_.pos(VertRef(v)));
    }
    const uint32_t off[2] = {0, uint32_t(pts.size())};
    return face_points_planar<C>({std::span<const geom::Point<C>>(pts.data(), pts.size()), off}, &degenerate) || near_plane(vs);
  }
  bool near_plane(const Loop &vs) const
  {
    if constexpr (kFlatTolerance<C>) {
      std::vector<litestl::math::double3> pts;
      for (const uint32_t v : vs) {
        pts.push_back(k_.pos(VertRef(v)));
      }
      return points_flatness(pts).flat();
    }
    return false;
  }

  /* twice the area that vs encloses, as a vector across it */
  D3 area(const Loop &vs) const
  {
    D3 sum{0, 0, 0};
    for (size_t i = 2; i < vs.size(); i++) {
      add(sum, cross(difference(vs[0], vs[i - 1]), difference(vs[0], vs[i])));
    }
    return sum;
  }
  static void add(D3 &a, const D3 &b)
  {
    for (int i = 0; i < 3; i++) {
      a[i] += b[i];
    }
  }
  bool outer_loop(LoopRef l) const
  {
    const FaceRef f = k_.face_of(l);
    LoopRef x = k_.first_loop(f);
    for (uint32_t i = k_.next_loop(x) ? outer_loop_index<C>(k_, f) : 0; i > 0 && x; i--) {
      x = k_.next_loop(x);
    }
    return x == l;
  }
  /* Whether a face lies on the piece's side of the edge that closes it, in its plane: then faces are there, and no hole.
   * @p some: corners of the piece that span its plane, its first and last ones first. @p normal: of the piece. */
  bool covered(const Loop &some, const D3 &normal) const
  {
    bool found = false;
    k_.for_each_radial(edge_between(some[1], some[0]), [&](CoedgeRef c) {
      Loop face, all(some);
      k_.for_each_coedge(k_.loop_of(c), [&](CoedgeRef x) { face.push_back(k_.start_vert(x).i); });
      all.insert(all.end(), face.begin(), face.end());
      if (!found && flat(all)) {
        /* a face lies on the other side of its holes' edges */
        const bool along = (k_.start_vert(c).i == some[1]) == outer_loop(k_.loop_of(c));
        found = (dot(area(face), normal) > 0) == along;
      }
    });
    return found;
  }

  /* Cuts the shortest flat piece off vs that an edge between two of its vertices closes and that no face fills; the rest
   * becomes paths. False if there is none. */
  bool split(const Loop &vs, bool closed)
  {
    const size_t n = vs.size();
    for (size_t i = 0; i < n; i++) {
      place_[vs[i]] = int(i);
    }
    std::vector<std::pair<size_t, size_t>> chords; /* (length, start) of the piece, in corners */
    for (size_t i = 0; i < n; i++) {
      k_.for_each_edge_at(VertRef(vs[i]), [&](EdgeRef e) {
        const int j = place_[other(e.i, vs[i])];
        if (j >= 0 && (closed || size_t(j) > i)) {
          const size_t length = (size_t(j) + n - i) % n + 1;
          if (length > 2 && !(closed && length == n)) {
            chords.emplace_back(length, i);
          }
        }
      });
    }
    for (const uint32_t v : vs) {
      place_[v] = -1;
    }
    if (chords.empty()) {
      return false;
    }
    std::sort(chords.begin(), chords.end());
    /* sums[i]: the area between vs[0] and the path from there to corner i, so that a piece's takes no walk over it */
    std::vector<D3> sums(n + 1, D3{0, 0, 0});
    for (size_t i = 1; i <= n; i++) {
      sums[i] = sums[i - 1];
      add(sums[i], cross(difference(vs[0], vs[i - 1]), difference(vs[0], vs[i % n])));
    }
    for (const auto &[length, i] : chords) {
      const auto at = [&, i = i](size_t x) { return vs[(i + x) % n]; };
      const size_t end = i + length - 1;
      D3 normal = cross(difference(vs[0], at(length - 1)), difference(vs[0], at(0)));
      for (int x = 0; x < 3; x++) {
        normal[x] += (end < n ? sums[end][x] : sums[n][x] + sums[end - n][x]) - sums[i][x];
      }
      /* corners from the closing edge inwards, more each time: most pieces of a long outline end after a few */
      bool no = false, seen = false;
      for (size_t part = 3; 2 * part < length && !no; part *= 2) {
        Loop some;
        for (size_t x = 0; x < part; x++) {
          some.push_back(at(x));
          some.push_back(at(length - 1 - x));
        }
        const bool spans = flat(some);
        no = (!spans && bent(some)) || (spans && !seen && covered(some, normal));
        seen = seen || spans;
      }
      if (no) {
        continue;
      }
      Loop piece{at(0), at(length - 1)};
      for (size_t x = 1; x + 1 < length; x++) {
        piece.push_back(at(x));
      }
      if (!flat(piece) || (!seen && covered(piece, normal))) {
        continue;
      }
      std::rotate(piece.begin() + 1, piece.begin() + 2, piece.end());
      add_loop(std::move(piece));
      if (closed) {
        Loop rest;
        for (size_t x = length - 1; x <= n; x++) {
          rest.push_back(at(x));
        }
        paths_.push_back(std::move(rest));
      }
      else {
        if (i > 0) {
          paths_.emplace_back(vs.begin(), vs.begin() + i + 1);
        }
        if (i + length < n) {
          paths_.emplace_back(vs.begin() + i + length - 1, vs.end());
        }
      }
      return true;
    }
    return false;
  }

  void close_paths()
  {
    std::vector<std::pair<uint32_t, uint32_t>> ends; /* (end vertex, path), sorted */
    std::vector<uint8_t> done(paths_.size(), 0);
    for (uint32_t i = 0; i < paths_.size(); i++) {
      Loop &p = paths_[i];
      if (p.size() > 2 && edge_between(p.front(), p.back())) {
        add_loop(p);
        done[i] = 1;
      }
      else {
        ends.emplace_back(p.front(), i);
        ends.emplace_back(p.back(), i);
      }
    }
    std::sort(ends.begin(), ends.end());
    for (uint32_t i = 0; i < paths_.size(); i++) {
      if (done[i]) {
        continue;
      }
      const Loop &p = paths_[i];
      /* another path from w on, which is p's last corner or one that an edge joins to it, and back to p's first the same way */
      const auto join = [&](uint32_t w) {
        for (auto it = std::lower_bound(ends.begin(), ends.end(), std::pair(w, 0u)); it != ends.end() && it->first == w; ++it)
        {
          const uint32_t j = it->second;
          if (done[i] || done[j] || i == j) {
            continue;
          }
          Loop q = paths_[j];
          if (q.front() != w) {
            std::reverse(q.begin(), q.end());
          }
          const bool meet = q.back() == p.front();
          if (!meet && !edge_between(q.back(), p.front())) {
            continue;
          }
          Loop both(p);
          both.insert(both.end(), q.begin() + (w == p.back() ? 1 : 0), q.end() - (meet ? 1 : 0));
          Loop sorted(both);
          std::sort(sorted.begin(), sorted.end());
          if (both.size() > 2 && std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end()) {
            add_loop(std::move(both));
            done[i] = done[j] = 1;
          }
        }
      };
      join(p.back());
      k_.for_each_edge_at(VertRef(p.back()), [&](EdgeRef e) { join(other(e.i, p.back())); });
    }
    std::set<Corner> seen;
    for (uint32_t i = 0; i < paths_.size(); i++) {
      const Loop &p = paths_[i];
      for (size_t x = 0; !done[i] && x + 1 < p.size(); x++) {
        go_round(p[x], p[x + 1], seen);
        go_round(p[x + 1], p[x], seen);
      }
    }
  }

  using Corner = std::array<uint32_t, 3>;
  bool is_open(EdgeRef e) const
  {
    const CoedgeRef c = k_.edge_coedge(e);
    return c && k_.radial_next(c) == c;
  }
  /* the holes at the edge from a to b, one for each plane that an edge at b spans with it. @p seen: corners passed before */
  void go_round(uint32_t a, uint32_t b, std::set<Corner> &seen)
  {
    std::vector<uint32_t> to;
    k_.for_each_edge_at(VertRef(b), [&](EdgeRef e) { to.push_back(other(e.i, b)); });
    for (const uint32_t c : to) {
      const D3 n = cross(direction(a, b), direction(b, c));
      if (c == a || dot(n, n) < 1e-12) {
        continue;
      }
      Loop vs{a, b};
      uint32_t others = 0; /* edges that aren't open */
      bool closed = false, no = false;
      while (!closed && !no) {
        const uint32_t from = vs[vs.size() - 2], at = vs.back();
        const D3 came = direction(from, at);
        uint32_t best = NONE;
        EdgeRef by;
        double top = 0;
        k_.for_each_edge_at(VertRef(at), [&](EdgeRef e) {
          const uint32_t x = other(e.i, at);
          const auto &pos = [&](uint32_t v) -> decltype(auto) { return k_.pos(VertRef(v)); };
          if (x == from || (geom::CoordTraits<C>::orient3d(pos(a), pos(b), pos(c), pos(x)) != 0 && !near_plane({a, b, c, x}))) {
            return;
          }
          const D3 go = direction(at, x);
          const double turn = std::atan2(dot(cross(came, go), n), std::sqrt(dot(n, n)) * dot(came, go));
          if (best == NONE || turn > top) {
            best = x, by = e, top = turn;
          }
        });
        /* a corner passed before led round the same hole, or to none */
        no = best == NONE || (top > 1e-9 && !seen.insert({from, at, best}).second);
        others += !no && !is_open(by);
        closed = best == a;
        no = no || others > 1 || (!closed && std::find(vs.begin(), vs.end(), best) != vs.end());
        if (!no && !closed) {
          vs.push_back(best);
        }
      }
      if (no || vs.size() < 3) {
        continue;
      }
      const D3 normal = area(vs);
      no = dot(normal, n) <= 0; /* round the outside */
      for (size_t i = 0; i < vs.size() && !no; i++) {
        no = covered({vs[(i + 1) % vs.size()], vs[i], a, b, c}, normal);
      }
      if (!no) {
        add_loop(std::move(vs));
      }
    }
  }

  /* whether one face has exactly this outline; the edge of a hole in a face isn't its outline */
  bool is_face(const Loop &vs) const
  {
    bool found = false;
    k_.for_each_radial(edge_between(vs[0], vs[1]), [&](CoedgeRef c) {
      const LoopRef l = k_.loop_of(c);
      if (k_.loop_size(l) != vs.size() || !outer_loop(l)) {
        return;
      }
      std::vector<uint32_t> a, b(vs);
      k_.for_each_coedge(l, [&](CoedgeRef x) { a.push_back(k_.start_vert(x).i); });
      std::sort(a.begin(), a.end());
      std::sort(b.begin(), b.end());
      found = found || a == b;
    });
    return found;
  }

  void add_loop(Loop vs)
  {
    if (vs.size() < 3 || is_face(vs)) {
      return;
    }
    /* against the faces of its open edges, or of most of them */
    int along = 0;
    for (size_t i = 0; i < vs.size(); i++) {
      const EdgeRef e = edge_between(vs[i], vs[(i + 1) % vs.size()]);
      if (is_open(e)) {
        along += from(e.i, vs[i]) ? 1 : -1;
      }
    }
    if (along > 0) {
      std::reverse(vs.begin(), vs.end());
    }
    loops_.push_back(std::move(vs));
  }
};

} // namespace open_detail

/** The loops that the open edges @p open (open_edges' answer) form, each as vertex rows in order, the shortest first (see
 * the header comment). A face over a loop in this order fits most of its neighbours. */
template <geom::CoordType C>
std::vector<std::vector<uint32_t>> open_loops(const Complex<C> &k, std::span<const uint32_t> open)
{
  return open_detail::LoopWalk<C>(k, open).run();
}

} // namespace ubertopo::topo
