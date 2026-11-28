/* BoxTree::build (plan 2026-11-24-bvh W5, §4.4): binned SAH over the boxes'
 * centres, 16 bins per axis, ties by axis then bin; below depth 48, or where
 * all centres agree on an axis, splits by count. Each node splits its range
 * in two, and each half in two again, for up to four children.
 *
 * The top of the tree is built breadth first, its large ranges binned in
 * parallel chunks, until there are 64 subtrees; those are then built depth
 * first, in parallel, and appended in order. Every chunking is fixed, so the
 * tree doesn't depend on the number of threads. */

#include "ubertopo/spatial/tree.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "litestl/util/task.h"

namespace ubertopo::spatial {

namespace util = litestl::util;
namespace task = litestl::task;

namespace {

constexpr uint32_t kBins = BoxTree::kBins;
constexpr uint32_t kSubtrees = 64;
constexpr uint32_t kParallel = 1u << 14; /* ranges binned in parallel chunks */
constexpr int kChunk = 4096;

struct Job {
  uint32_t b, e, node;
  int depth;
};

struct Bins {
  uint32_t n[3][kBins] = {};
  Box box[3][kBins];
};

Box combine(Box a, const Box &b)
{
  a.add(b);
  return a;
}

/* the boxes' centres, by axis and input index */
struct Centres {
  util::Vector<double> c[3];
  explicit Centres(std::span<const Box> boxes)
  {
    for (int i = 0; i < 3; i++) {
      c[i].resize(int(boxes.size()));
    }
    task::parallel_for_chunks(util::IndexRange(0, int(boxes.size())), kChunk, [&](int, util::IndexRange r) {
      for (const int j : r) {
        for (int i = 0; i < 3; i++) {
          c[i][j] = 0.5 * boxes[size_t(j)].lo[i] + 0.5 * boxes[size_t(j)].hi[i];
        }
      }
    });
  }
};

/* one thread's builder: the inputs are shared, the scratch is its own */
class Build {
public:
  /* @p parallel: bin large ranges in parallel chunks (the top only; the
   * subtrees are already built in parallel) */
  Build(std::span<const Box> boxes, const Centres &cen, uint32_t *order, bool parallel, uint32_t leaf)
      : boxes_(boxes), cen_(cen.c), order_(order), parallel_(parallel), leaf_(leaf)
  {
  }

  /** Fills node @p ni of @p out for positions [b, e); its child nodes are
   * appended to @p out, adjacent, and their ranges to @p jobs. */
  void fill(util::Vector<Node> &out, uint32_t ni, const Job &job, util::Vector<Job> &jobs)
  {
    /* the traversal stacks hold 64 levels (tree.h). The SAH stops at
     * kMaxSahDepth (48); below it, count splits quarter a range per level,
     * so 16 more levels hold any 32-bit count. Checked in every build: a
     * deeper tree would overflow those stacks */
    if (job.depth >= 64) {
      fprintf(stderr, "ubertopo::BoxTree: depth %u at build, over the 64 the traversals hold\n", uint32_t(job.depth));
      abort();
    }
    const bool par = big(job.b, job.e);
    uint32_t cut[5] = {job.b, job.e, 0, 0, 0};
    int nr = 1;
    if (job.e - job.b > leaf_) {
      const uint32_t m = split(job.b, job.e, job.depth, par);
      uint32_t c = 0;
      cut[c++] = job.b;
      for (const auto [b, e] : {std::pair{job.b, m}, std::pair{m, job.e}}) {
        if (e - b > leaf_) {
          cut[c++] = split(b, e, job.depth, big(b, e));
        }
        cut[c++] = e;
      }
      nr = int(c) - 1;
    }
    Node node;
    for (int c = 0; c < 4; c++) {
      for (int i = 0; i < 3; i++) {
        node.lo[i][c] = INFINITY;
        node.hi[i][c] = -INFINITY;
      }
      node.ref[c] = Node::kNone;
      node.count[c] = 0;
    }
    for (int c = 0; c < nr; c++) {
      const uint32_t b = cut[c], e = cut[c + 1];
      const Box bx = box_of(b, e, big(b, e));
      for (int i = 0; i < 3; i++) {
        node.lo[i][c] = float_below(bx.lo[i]);
        node.hi[i][c] = float_above(bx.hi[i]);
      }
      if (e - b <= leaf_) {
        node.ref[c] = b;
        node.count[c] = e - b;
      }
      else {
        node.ref[c] = uint32_t(out.size());
        out.append(Node());
        jobs.append({b, e, node.ref[c], job.depth + 1});
      }
    }
    out[int(ni)] = node;
  }

  Box box_of(uint32_t b, uint32_t e, bool par) const
  {
    if (!par) {
      Box bx;
      for (uint32_t j = b; j < e; j++) {
        bx.add(boxes_[order_[j]]);
      }
      return bx;
    }
    return task::parallel_reduce(util::IndexRange(int(b), int(e - b)), kChunk, Box(), [&](util::IndexRange r) {
      Box bx;
      for (const int j : r) {
        bx.add(boxes_[order_[j]]);
      }
      return bx;
    }, combine);
  }

private:
  std::span<const Box> boxes_;
  const util::Vector<double> *cen_;
  uint32_t *order_;
  bool parallel_;
  uint32_t leaf_;
  util::Vector<uint32_t> scratch_;

  bool big(uint32_t b, uint32_t e) const
  {
    return parallel_ && e - b > kParallel;
  }

  double cen(int axis, uint32_t pos) const
  {
    return cen_[axis][int(order_[pos])];
  }

  /** Splits [b, e) (at least 2 long) and returns the cut: [b, m), [m, e),
   * both non-empty. Reorders the positions in between. */
  uint32_t split(uint32_t b, uint32_t e, int depth, bool par)
  {
    Box cb; /* the centres' box */
    {
      const auto map = [&](util::IndexRange r) {
        Box x;
        for (const int j : r) {
          const double c[3] = {cen(0, uint32_t(j)), cen(1, uint32_t(j)), cen(2, uint32_t(j))};
          x.add(c);
        }
        return x;
      };
      cb = par ? task::parallel_reduce(util::IndexRange(int(b), int(e - b)), kChunk, Box(), map, combine) :
                 map(util::IndexRange(int(b), int(e - b)));
    }
    double scale[3];
    for (int i = 0; i < 3; i++) {
      const double ext = cb.hi[i] - cb.lo[i];
      scale[i] = ext > 0 ? double(kBins) / ext : 0;
    }
    const auto bin = [&](int axis, double c) {
      return std::min(kBins - 1, uint32_t((c - cb.lo[axis]) * scale[axis]));
    };
    if (depth < BoxTree::kMaxSahDepth && (scale[0] > 0 || scale[1] > 0 || scale[2] > 0)) {
      const auto map = [&](util::IndexRange r) {
        Bins x;
        for (const int j : r) {
          const Box &bx = boxes_[order_[j]];
          for (int i = 0; i < 3; i++) {
            if (scale[i] > 0) {
              const uint32_t k = bin(i, cen(i, uint32_t(j)));
              x.n[i][k]++;
              x.box[i][k].add(bx);
            }
          }
        }
        return x;
      };
      const auto add = [](Bins a, const Bins &c) {
        for (int i = 0; i < 3; i++) {
          for (uint32_t k = 0; k < kBins; k++) {
            a.n[i][k] += c.n[i][k];
            a.box[i][k].add(c.box[i][k]);
          }
        }
        return a;
      };
      const Bins bins = par ? task::parallel_reduce(util::IndexRange(int(b), int(e - b)), kChunk, Bins(), map, add) :
                              map(util::IndexRange(int(b), int(e - b)));
      double best = INFINITY;
      int axis = -1;
      uint32_t at = 0;
      for (int i = 0; i < 3; i++) {
        if (scale[i] == 0) {
          continue;
        }
        Box right[kBins];
        uint32_t nright[kBins];
        Box acc;
        uint32_t n = 0;
        for (uint32_t k = kBins; k-- > 0;) {
          acc.add(bins.box[i][k]);
          n += bins.n[i][k];
          right[k] = acc;
          nright[k] = n;
        }
        Box left;
        uint32_t nl = 0;
        for (uint32_t k = 0; k + 1 < kBins; k++) {
          left.add(bins.box[i][k]);
          nl += bins.n[i][k];
          if (nl == 0 || nright[k + 1] == 0) {
            continue;
          }
          const double cost = left.half_area() * nl + right[k + 1].half_area() * nright[k + 1];
          if (cost < best) {
            best = cost;
            axis = i;
            at = k;
          }
        }
      }
      if (axis >= 0) {
        /* stable, so the order inside each side stays the input's */
        scratch_.clear();
        uint32_t m = b;
        for (uint32_t j = b; j < e; j++) {
          if (bin(axis, cen(axis, j)) <= at) {
            order_[m++] = order_[j];
          }
          else {
            scratch_.append(order_[j]);
          }
        }
        std::memcpy(order_ + m, scratch_.data(), size_t(scratch_.size()) * sizeof(uint32_t));
        return m;
      }
    }
    /* by count, along the longest axis of the centres, ties by input index */
    int axis = 0;
    for (int i = 1; i < 3; i++) {
      if (cb.hi[i] - cb.lo[i] > cb.hi[axis] - cb.lo[axis]) {
        axis = i;
      }
    }
    std::sort(order_ + b, order_ + e, [&](uint32_t x, uint32_t y) {
      const double cx = cen_[axis][int(x)], cy = cen_[axis][int(y)];
      return cx != cy ? cx < cy : x < y;
    });
    return b + (e - b) / 2;
  }
};

} // namespace

void BoxTree::build(std::span<const Box> boxes, uint32_t leaf_size)
{
  build_impl(boxes, leaf_size, true);
}

void BoxTree::build_serial(std::span<const Box> boxes, uint32_t leaf_size)
{
  build_impl(boxes, leaf_size, false);
}

void BoxTree::build_impl(std::span<const Box> boxes, uint32_t leaf_size, bool parallel)
{
  const uint32_t leaf = leaf_size < 1 ? 1 : leaf_size > kLeafSize ? kLeafSize : leaf_size;
  const uint32_t n = uint32_t(boxes.size());
  *this = BoxTree();
  if (n == 0) {
    return;
  }
  order_ = util::RcBuffer<uint32_t>::make(n);
  order_count_ = n;
  uint32_t *order = order_.data();
  for (uint32_t i = 0; i < n; i++) {
    order[i] = i;
    bounds_.add(boxes[i]);
  }
  const Centres cen(boxes);
  Build b(boxes, cen, order, parallel, leaf);
  util::Vector<Node> nodes;
  nodes.append(Node());
  /* the top, breadth first */
  util::Vector<Job> jobs;
  jobs.append({0, n, 0, 0});
  int head = 0;
  while (parallel && head < jobs.size() && jobs.size() - head < int(kSubtrees)) {
    const Job job = jobs[head++];
    b.fill(nodes, job.node, job, jobs);
  }
  /* the subtrees, depth first, each into its own array */
  const int nsub = jobs.size() - head;
  util::Vector<util::Vector<Node>> sub;
  sub.resize(nsub);
  const auto subtrees = [&](util::IndexRange r) {
    for (const int s : r) {
      Build local(boxes, cen, order, false, leaf);
      util::Vector<Node> &out = sub[s];
      util::Vector<Job> stack;
      Job root = jobs[head + s];
      root.node = 0;
      out.append(Node());
      stack.append(root);
      while (stack.size()) {
        const Job job = stack.pop_back();
        const int first = stack.size();
        local.fill(out, job.node, job, stack);
        std::reverse(stack.begin() + first, stack.end()); /* the first child next */
      }
    }
  };
  if (parallel) {
    task::parallel_for_chunks(util::IndexRange(0, nsub), 1, [&](int, util::IndexRange r) { subtrees(r); });
  }
  else {
    subtrees(util::IndexRange(0, nsub));
  }
  for (int s = 0; s < nsub; s++) {
    const uint32_t base = uint32_t(nodes.size());
    const auto global = [&](uint32_t local) { return local == 0 ? jobs[head + s].node : base + local - 1; };
    for (int j = 0; j < sub[s].size(); j++) {
      Node x = sub[s][j];
      for (int c = 0; c < 4; c++) {
        if (x.count[c] == 0 && x.ref[c] != Node::kNone) {
          x.ref[c] = global(x.ref[c]);
        }
      }
      if (j == 0) {
        nodes[int(jobs[head + s].node)] = x;
      }
      else {
        nodes.append(x);
      }
    }
  }
  node_count_ = uint32_t(nodes.size());
  nodes_ = util::RcBuffer<Aligned<Node, 64>>::make(node_count_);
  std::memcpy(static_cast<void *>(nodes_.data()), nodes.data(), size_t(node_count_) * sizeof(Node));
}

void BoxTree::refit(std::span<const uint32_t> positions, std::span<const Box> boxes, const Box &bounds)
{
  bounds_ = bounds;
  if (empty() || positions.empty()) {
    return;
  }
  const uint32_t nn = node_count_, np = order_count_;
  if (!links_) {
    /* the leaf lane of each position, then the parent lane of each node
     * (node << 2 | lane): the shape never changes, so once is enough */
    links_ = util::RcBuffer<uint32_t>::make(np + nn);
    uint32_t *leaf_lane = links_.data(), *parent = leaf_lane + np;
    const Node *N = nodes();
    for (uint32_t i = 0; i < nn; i++) {
      parent[i] = Node::kNone;
    }
    for (uint32_t i = 0; i < nn; i++) {
      for (int c = 0; c < 4; c++) {
        if (N[i].count[c]) {
          for (uint32_t p = N[i].ref[c]; p < N[i].ref[c] + N[i].count[c]; p++) {
            leaf_lane[p] = i << 2 | uint32_t(c);
          }
        }
        else if (N[i].ref[c] != Node::kNone) {
          parent[N[i].ref[c]] = i << 2 | uint32_t(c);
        }
      }
    }
  }
  nodes_ = util::RcBuffer<Aligned<Node, 64>>::copy_of(nodes_.data(), node_count_, node_count_);
  Node *N = reinterpret_cast<Node *>(nodes_.data());
  const uint32_t *leaf_lane = links_.data(), *parent = leaf_lane + np;
  const auto set_lane = [](Node &n, int c, const Box &b) {
    for (int i = 0; i < 3; i++) {
      n.lo[i][c] = float_below(b.lo[i]);
      n.hi[i][c] = float_above(b.hi[i]);
    }
  };
  /* each leaf, then up its path: the last walk through a node comes after
   * every changed child of it is final */
  for (size_t j = 0; j < positions.size(); j++) {
    const uint32_t l = leaf_lane[positions[j]];
    uint32_t ni = l >> 2;
    assert(N[ni].count[l & 3] == 1); /* a leaf of one box */
    set_lane(N[ni], int(l & 3), boxes[j]);
    while (parent[ni] != Node::kNone) {
      Box u;
      for (int c = 0; c < 4; c++) {
        if (N[ni].count[c] || N[ni].ref[c] != Node::kNone) {
          u.add(N[ni].box(c));
        }
      }
      const uint32_t pl = parent[ni];
      set_lane(N[pl >> 2], int(pl & 3), u);
      ni = pl >> 2;
    }
  }
}

bool BoxTree::same_as(const BoxTree &o) const
{
  if (node_count_ != o.node_count_ || order_count_ != o.order_count_) {
    return false;
  }
  return node_count_ == 0 || (std::memcmp(nodes(), o.nodes(), size_t(node_count_) * sizeof(Node)) == 0 &&
                              std::memcmp(order_.data(), o.order_.data(), size_t(order_count_) * sizeof(uint32_t)) == 0);
}

} // namespace ubertopo::spatial
