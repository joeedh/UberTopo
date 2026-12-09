#pragma once

/* A small weighted graph and Dijkstra for the cuts, the feedback splits
 * (cut.h, feedback.h; W14) and automatic charting (auto.h, W15). Nodes are
 * 0..n-1; each node has a rank that breaks ties (the caller ranks by
 * persistent ID), so results don't depend on node order. Sequential and
 * deterministic. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

#include "litestl/util/vector.h"

namespace ubertopo::uv::graph {

namespace util = litestl::util;

inline constexpr uint32_t kNone = 0xFFFFFFFFu;

/** Undirected edges in CSR form. Build with add() then finish(). */
struct Graph {
  uint32_t n = 0;
  util::Vector<uint32_t> off;  /* n + 1 */
  util::Vector<uint32_t> to;   /* neighbour */
  util::Vector<double> w;      /* weight */
  util::Vector<uint32_t> link; /* the caller's id of the edge (e.g. an index into its edge list) */

  struct Raw {
    uint32_t a, b, id;
    double w;
  };
  util::Vector<Raw> raw;

  void reset(uint32_t nodes)
  {
    n = nodes;
    raw.clear();
  }
  void add(uint32_t a, uint32_t b, double weight, uint32_t id)
  {
    raw.append({a, b, id, weight});
  }
  void finish()
  {
    off.clear();
    off.resize(int(n) + 1);
    for (const Raw &r : raw) {
      off[int(r.a) + 1]++;
      off[int(r.b) + 1]++;
    }
    for (uint32_t i = 0; i < n; i++) {
      off[int(i) + 1] += off[int(i)];
    }
    const uint32_t m = off[int(n)];
    to.resize(int(m));
    w.resize(int(m));
    link.resize(int(m));
    util::Vector<uint32_t> cur;
    cur.resize(int(n));
    for (uint32_t i = 0; i < n; i++) {
      cur[int(i)] = off[int(i)];
    }
    for (const Raw &r : raw) {
      uint32_t s = cur[int(r.a)]++;
      to[int(s)] = r.b, w[int(s)] = r.w, link[int(s)] = r.id;
      s = cur[int(r.b)]++;
      to[int(s)] = r.a, w[int(s)] = r.w, link[int(s)] = r.id;
    }
  }
};

struct Item {
  double d;
  uint32_t label, rank, node;
};
/* the heap's order: smallest distance first, then label, then rank */
inline bool after(const Item &a, const Item &b)
{
  if (a.d != b.d) {
    return a.d > b.d;
  }
  if (a.label != b.label) {
    return a.label > b.label;
  }
  return a.rank > b.rank;
}

/** Multi-source Dijkstra. sources[i] starts with label i. Fills dist
 * (INFINITY if unreached), pred (kNone at a source), pred_link (the edge's
 * link) and label (kNone if unreached). Ties: distance, then the lower
 * label, then the lower rank. */
inline void dijkstra(const Graph &g, std::span<const uint32_t> rank, std::span<const uint32_t> sources,
                     util::Vector<double> &dist, util::Vector<uint32_t> &pred, util::Vector<uint32_t> &pred_link,
                     util::Vector<uint32_t> &label)
{
  dist.clear();
  pred.clear();
  pred_link.clear();
  label.clear();
  dist.resize(int(g.n));
  pred.resize(int(g.n));
  pred_link.resize(int(g.n));
  label.resize(int(g.n));
  for (uint32_t i = 0; i < g.n; i++) {
    dist[int(i)] = INFINITY;
    pred[int(i)] = kNone;
    pred_link[int(i)] = kNone;
    label[int(i)] = kNone;
  }
  util::Vector<uint8_t> done;
  done.resize(int(g.n));
  util::Vector<Item> heap;
  auto push = [&](const Item &it) {
    heap.append(it);
    std::push_heap(heap.data(), heap.data() + heap.size(), after);
  };
  for (uint32_t i = 0; i < uint32_t(sources.size()); i++) {
    const uint32_t s = sources[i];
    if (label[int(s)] == kNone) {
      dist[int(s)] = 0.0;
      label[int(s)] = i;
      push({0.0, i, rank[s], s});
    }
  }
  while (heap.size()) {
    std::pop_heap(heap.data(), heap.data() + heap.size(), after);
    const Item it = heap[heap.size() - 1];
    heap.resize(heap.size() - 1);
    if (done[int(it.node)] || it.d != dist[int(it.node)] || it.label != label[int(it.node)]) {
      continue;
    }
    done[int(it.node)] = 1;
    for (uint32_t e = g.off[int(it.node)]; e < g.off[int(it.node) + 1]; e++) {
      const uint32_t v = g.to[int(e)];
      if (done[int(v)]) {
        continue;
      }
      const double nd = it.d + g.w[int(e)];
      const bool better = nd < dist[int(v)] || (nd == dist[int(v)] && it.label < label[int(v)]);
      if (better) {
        dist[int(v)] = nd;
        label[int(v)] = it.label;
        pred[int(v)] = it.node;
        pred_link[int(v)] = g.link[int(e)];
        push({nd, it.label, rank[v], v});
      }
    }
  }
}

/** The reached node of @p among (all nodes if empty) with the largest
 * distance, ties to the lower rank; kNone if none is reached. */
inline uint32_t farthest(const util::Vector<double> &dist, std::span<const uint32_t> rank,
                         std::span<const uint32_t> among = {})
{
  uint32_t best = kNone;
  auto consider = [&](uint32_t v) {
    if (!std::isfinite(dist[int(v)])) {
      return;
    }
    if (best == kNone || dist[int(v)] > dist[int(best)] ||
        (dist[int(v)] == dist[int(best)] && rank[v] < rank[best])) {
      best = v;
    }
  };
  if (among.empty()) {
    for (uint32_t v = 0; v < uint32_t(dist.size()); v++) {
      consider(v);
    }
  }
  else {
    for (const uint32_t v : among) {
      consider(v);
    }
  }
  return best;
}

/** Ranks @p n items by @p less (a strict order): rank[i] is i's position. */
template <typename Less> void rank_by(uint32_t n, Less &&less, util::Vector<uint32_t> &rank)
{
  util::Vector<uint32_t> order;
  order.resize(int(n));
  for (uint32_t i = 0; i < n; i++) {
    order[int(i)] = i;
  }
  std::sort(order.data(), order.data() + order.size(), less);
  rank.resize(int(n));
  for (uint32_t i = 0; i < n; i++) {
    rank[int(order[int(i)])] = i;
  }
}

} // namespace ubertopo::uv::graph
