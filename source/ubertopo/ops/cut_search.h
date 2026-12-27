#pragma once

/** \file
 * Where a face that is covered by triangles can be cut in two (triangulate.h).
 * Only numbers: no geometry, and no editor. Included by face_cutter.h, and by
 * its test. */

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace ubertopo::ops {

/** A side that two of the triangles share: its corners, a < b, and the two
 * triangles. */
struct Diagonal {
  uint32_t a, b;
  uint32_t t[2];
};

/**
 * Finds a cut of a face with holes along sides of its triangles. The cut runs
 * from the outline to the outline. It goes through any number of holes: it
 * enters each at one corner and leaves it at another, and no hole twice. That
 * is what Editor::split_face (no holes) and Editor::connect_loops accept.
 *
 * Nothing here depends on the numbers of the triangles, only on those of the
 * corners. All of it runs in lists, so the stack it needs is always the same.
 */
class CutSearch {
public:
  /** The corners of loop l are start[l] .. start[l + 1] - 1. Loop 0 is the
   * outline. */
  std::vector<uint32_t> start;
  /** Sorted by a, then b. */
  std::vector<Diagonal> diagonals;
  uint32_t triangles = 0;

  /** The cut as the corners where it leaves the outline, enters and leaves
   * each hole, and meets the outline again. False if there is none. */
  bool find(std::vector<uint32_t> &path)
  {
    index();
    return even(path) || any(path);
  }

  /**
   * Of the cuts that a tree gives, the one that divides the triangles most
   * evenly; on a tie, the one with the smallest a, then b. The tree holds the
   * shortest ways from the outline to every hole. Each diagonal outside it
   * closes one cut with the two ways to its ends, and the diagonals outside it
   * also join the triangles to a tree, whose branches are the cuts' sides. So
   * one pass measures them all.
   *
   * It can miss a cut that any() finds, because it knows one way to each hole.
   */
  bool even(std::vector<uint32_t> &path)
  {
    grow();
    measure();
    uint32_t best = kNone, most = 0;
    for (uint32_t d = 0; d < diagonals.size(); d++) {
      const uint32_t less = std::min(below_[d], triangles - below_[d]);
      if (!in_tree_[d] && less > most && closes(diagonals[d])) {
        most = less, best = d;
      }
    }
    path.clear();
    if (best == kNone) {
      return false;
    }
    way(diagonals[best].a, path);
    std::reverse(path.begin(), path.end());
    way(diagonals[best].b, path);
    return true;
  }

  /**
   * Any cut, if there is one at all. A plain search from hole to hole can't
   * promise that, because a cut may not use a hole twice, or enter and leave it
   * at the same corner. But such a cut is an alternating path in a graph with a
   * matching, and Edmonds' blossom algorithm finds one whenever it exists.
   * - Each corner c is two nodes, c and c', which are matched.
   * - Each loop l is two nodes, l and l', which are matched, except for the
   *   outline's.
   * - The other edges join c' to l and l' for each corner c of l, and c to d
   *   for each diagonal between two loops or between corners of the outline.
   *
   * A path from the outline's l to its l' then goes through a hole along the
   * edge l - l', so at most once and with two different corners.
   */
  bool any(std::vector<uint32_t> &path);

  /** The tables of find, from the public members. For tests that call even()
   * or any() alone. */
  void index()
  {
    const uint32_t n = start.back(), m = uint32_t(diagonals.size());
    loop_of_.resize(n);
    for (uint32_t l = 0; l + 1 < start.size(); l++) {
      std::fill(loop_of_.begin() + start[l], loop_of_.begin() + start[l + 1], l);
    }
    first_.assign(n + 1, 0);
    for (const Diagonal &d : diagonals) {
      first_[d.a + 1]++, first_[d.b + 1]++;
    }
    for (uint32_t c = 0; c < n; c++) {
      first_[c + 1] += first_[c];
    }
    fill_.assign(first_.begin(), first_.end() - 1);
    at_.resize(2 * size_t(m));
    for (uint32_t d = 0; d < m; d++) {
      at_[fill_[diagonals[d].a]++] = d, at_[fill_[diagonals[d].b]++] = d;
    }
  }

private:
  static constexpr uint32_t kNone = ~0u;

  /** How the tree reaches a loop: from a corner of another one, at a corner of
   * its own. */
  struct Reached {
    uint32_t from = kNone, in = kNone;
    uint32_t leaves = kNone; /* the outline's corner that the way starts at */
    uint32_t branch = 0;     /* the way's first hole; 0: the outline itself */
    bool usable = false;     /* false: only through a corner that is entered and left */
  };

  std::span<const uint32_t> at(uint32_t corner) const
  {
    return {at_.data() + first_[corner], at_.data() + first_[corner + 1]};
  }
  uint32_t across(uint32_t d, uint32_t corner) const
  {
    return diagonals[d].a == corner ? diagonals[d].b : diagonals[d].a;
  }

  void grow()
  {
    const uint32_t loops = uint32_t(start.size()) - 1;
    tree_.assign(loops, Reached{});
    in_tree_.assign(diagonals.size(), 0);
    tree_[0].usable = true;
    queue_.assign(1, 0);
    /* the second round adds the holes that no usable way reaches, because measure() needs all of them */
    for (const bool usable : {true, false}) {
      for (size_t q = 0; q < queue_.size() && queue_.size() < loops; q++) {
        const uint32_t l = queue_[q];
        for (uint32_t c = start[l]; c < start[l + 1]; c++) {
          if (usable && c == tree_[l].in) {
            continue;
          }
          for (const uint32_t d : at(c)) {
            const uint32_t to = across(d, c), k = loop_of_[to];
            if (k != 0 && tree_[k].in == kNone) {
              tree_[k] = {c, to, l == 0 ? c : tree_[l].leaves, l == 0 ? k : tree_[l].branch, usable};
              in_tree_[d] = 1;
              queue_.push_back(k);
            }
          }
        }
      }
    }
  }

  /** For each diagonal outside the tree, how many triangles are on one side of
   * its cut. */
  void measure()
  {
    sides_.assign(3 * size_t(triangles), kNone);
    for (uint32_t d = 0; d < diagonals.size(); d++) {
      for (const uint32_t t : diagonals[d].t) {
        uint32_t s = 3 * t;
        while (sides_[s] != kNone) {
          s++;
        }
        sides_[s] = d;
      }
    }
    below_.assign(diagonals.size(), 0);
    enter_.assign(triangles, kNone);
    queue_.assign(1, 0);
    for (size_t q = 0; q < queue_.size(); q++) {
      const uint32_t t = queue_[q];
      for (uint32_t s = 3 * t; s < 3 * t + 3; s++) {
        const uint32_t d = sides_[s];
        if (d != kNone && !in_tree_[d] && d != enter_[t]) {
          const uint32_t to = diagonals[d].t[diagonals[d].t[0] == t];
          enter_[to] = d;
          queue_.push_back(to);
        }
      }
    }
    for (size_t q = queue_.size(); q-- > 1;) { /* a triangle's branch is complete before its own turn */
      const uint32_t t = queue_[q];
      uint32_t n = 1;
      for (uint32_t s = 3 * t; s < 3 * t + 3; s++) {
        n += sides_[s] != kNone && sides_[s] != enter_[t] ? below_[sides_[s]] : 0;
      }
      below_[enter_[t]] = n;
    }
  }

  /** Whether the ways to its two ends and @p d are a cut. */
  bool closes(const Diagonal &d) const
  {
    const uint32_t k = loop_of_[d.a], l = loop_of_[d.b];
    const Reached &a = tree_[k], &b = tree_[l];
    if (!a.usable || !b.usable || a.in == d.a || b.in == d.b || (a.branch == b.branch && k != 0)) {
      return false;
    }
    return (k == 0 ? d.a : a.leaves) != (l == 0 ? d.b : b.leaves);
  }
  /** Adds the corners from @p corner back to the outline. */
  void way(uint32_t corner, std::vector<uint32_t> &path) const
  {
    path.push_back(corner);
    for (uint32_t l = loop_of_[corner]; l != 0; l = loop_of_[tree_[l].from]) {
      path.push_back(tree_[l].in);
      path.push_back(tree_[l].from);
    }
  }

  std::vector<uint32_t> loop_of_, first_, fill_, at_; /* a corner's loop, and its diagonals */
  std::vector<Reached> tree_;
  std::vector<uint8_t> in_tree_;
  std::vector<uint32_t> queue_, sides_, enter_, below_;
};

inline bool CutSearch::any(std::vector<uint32_t> &path)
{
  const uint32_t n = start.back(), loops = uint32_t(start.size()) - 1, nodes = 2 * (n + loops);
  const uint32_t root = 2 * n, goal = root + 1; /* c: 2 c, c': 2 c + 1, l: 2 n + 2 l, l': 2 n + 2 l + 1 */
  const auto mate = [&](uint32_t v) { return v == root || v == goal ? kNone : v ^ 1; };
  enum : uint8_t { New, Outer, Inner };
  std::vector<uint8_t> state(nodes, New);
  std::vector<uint32_t> from(nodes, kNone), base(nodes), mark(nodes, 0), todo(1, root);
  for (uint32_t v = 0; v < nodes; v++) {
    base[v] = v;
  }
  const auto base_of = [&](uint32_t v) {
    while (base[v] != v) {
      v = base[v] = base[base[v]];
    }
    return v;
  };
  uint32_t round = 0;
  const auto meeting = [&](uint32_t v, uint32_t u) { /* where the ways from v and u to the root meet */
    round++;
    while (true) {
      if (v != kNone) {
        v = base_of(v);
        if (mark[v] == round) {
          return v;
        }
        mark[v] = round;
        v = mate(v) == kNone ? kNone : from[mate(v)];
      }
      std::swap(v, u);
    }
  };
  const auto shrink = [&](uint32_t v, uint32_t u, uint32_t top) {
    while (base_of(v) != top) {
      from[v] = u;
      u = mate(v);
      if (state[u] == Inner) {
        state[u] = Outer;
        todo.push_back(u);
      }
      for (const uint32_t x : {v, u}) {
        base[x] = base[x] == x ? top : base[x];
      }
      v = from[u];
    }
  };
  state[root] = Outer;
  const auto visit = [&](uint32_t v, uint32_t u) { /* true at the goal */
    if (state[u] == Inner || base_of(u) == base_of(v)) {
      return false;
    }
    if (state[u] == Outer) {
      const uint32_t top = meeting(v, u);
      shrink(v, u, top);
      shrink(u, v, top);
      return false;
    }
    from[u] = v;
    state[u] = Inner;
    if (u == goal) {
      return true;
    }
    state[mate(u)] = Outer;
    todo.push_back(mate(u));
    return false;
  };
  bool found = false;
  for (size_t q = 0; q < todo.size() && !found; q++) {
    const uint32_t v = todo[q];
    if (v >= 2 * n) {
      const uint32_t l = (v - 2 * n) / 2;
      for (uint32_t c = start[l]; c < start[l + 1] && !found; c++) {
        found = visit(v, 2 * c + 1);
      }
    }
    else if (v & 1) {
      const uint32_t l = 2 * n + 2 * loop_of_[v / 2];
      found = visit(v, l) || visit(v, l + 1);
    }
    else {
      const uint32_t c = v / 2;
      for (size_t i = first_[c]; i < first_[c + 1] && !found; i++) {
        const uint32_t to = across(at_[i], c);
        found = (loop_of_[to] != loop_of_[c] || loop_of_[c] == 0) && visit(v, 2 * to);
      }
    }
  }
  path.clear();
  for (uint32_t u = goal; found && u != kNone;) {
    const uint32_t v = from[u];
    for (const uint32_t x : {u, v}) {
      if (x < 2 * n && !(x & 1)) {
        path.push_back(x / 2);
      }
    }
    u = mate(v);
  }
  return found;
}

} // namespace ubertopo::ops
