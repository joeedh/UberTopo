/* Treelets::build (plan 2026-11-26-bvh-stage-b W10, §3.1).
 *
 * The cut, from the root: a node whose subtree holds at most max_blocks
 * blocks becomes a treelet, whole. Otherwise its children are taken in
 * order: a child node over max_blocks is cut in turn, and the others are
 * grouped greedily, up to 4 and up to max_blocks between them, each group a
 * treelet under a new root node that has the group's lanes. So the cut leaves
 * few small treelets.
 *
 * A treelet's nodes are copied depth first from its root, with local
 * references; its blocks are laid out in the order its leaves are reached.
 * Sizes are known before anything is written, so the treelets are written in
 * parallel into one buffer, each at its own offset. */

#include "ubertopo/spatial/treelets.h"

#include <algorithm>
#include <cstring>

#include "litestl/util/task.h"
#include "ubertopo/spatial/block.h"

namespace ubertopo::spatial {

namespace util = litestl::util;
namespace task = litestl::task;

namespace {

/* a treelet to be: a whole subtree, or lanes of one node grouped */
struct Group {
  uint32_t whole = Node::kNone; /* a node of the cut tree */
  uint32_t parent = 0;          /* else: lanes of this node */
  uint8_t lanes[4] = {};
  uint8_t nlanes = 0;
  uint32_t nodes = 0, blocks = 0;
};

constexpr uint64_t round128(uint64_t x)
{
  return (x + 127) / 128 * 128;
}

bool lane_empty(const Node &n, int c)
{
  return n.count[c] == 0 && n.ref[c] == Node::kNone;
}

} // namespace

template <typename B> void Treelets<B>::build(const BoxTree &tree, std::span<const B> blocks, uint32_t max_blocks)
{
  *this = Treelets();
  if (tree.empty()) {
    return;
  }
  const uint32_t K = max_blocks < BoxTree::kLeafSize ? BoxTree::kLeafSize : max_blocks;
  const Node *N = tree.nodes();
  const uint32_t nn = tree.node_count();
  /* blocks and nodes below each node: a child node's index is above its
   * parent's (tree.cc appends children after their parent) */
  util::Vector<uint32_t> below_blocks, below_nodes;
  below_blocks.resize(nn);
  below_nodes.resize(nn);
  for (uint32_t i = nn; i-- > 0;) {
    uint32_t b = 0, n = 1;
    for (int c = 0; c < 4; c++) {
      if (lane_empty(N[i], c)) {
        continue;
      }
      if (N[i].count[c]) {
        b += N[i].count[c];
      }
      else {
        b += below_blocks[int(N[i].ref[c])];
        n += below_nodes[int(N[i].ref[c])];
      }
    }
    below_blocks[int(i)] = b;
    below_nodes[int(i)] = n;
  }
  /* the cut */
  util::Vector<Group> groups;
  {
    util::Vector<uint32_t> todo; /* nodes to cut, depth first in child order */
    todo.append(0);
    while (todo.size()) {
      const uint32_t node = todo.pop_back();
      if (below_blocks[int(node)] <= K) {
        Group g;
        g.whole = node;
        g.nodes = below_nodes[int(node)];
        g.blocks = below_blocks[int(node)];
        groups.append(g);
        continue;
      }
      const Node &n = N[node];
      Group g;
      g.parent = node;
      g.nodes = 1;
      util::Vector<uint32_t, 4> deeper;
      const auto flush = [&] {
        if (g.nlanes) {
          groups.append(g);
        }
        g = Group();
        g.parent = node;
        g.nodes = 1;
      };
      for (int c = 0; c < 4; c++) {
        if (lane_empty(n, c)) {
          continue;
        }
        const bool leaf = n.count[c] != 0;
        const uint32_t sb = leaf ? n.count[c] : below_blocks[int(n.ref[c])];
        if (!leaf && sb > K) {
          deeper.append(n.ref[c]);
          continue;
        }
        if (g.nlanes == 4 || g.blocks + sb > K) {
          flush();
        }
        g.lanes[g.nlanes++] = uint8_t(c);
        g.blocks += sb;
        g.nodes += leaf ? 0 : below_nodes[int(n.ref[c])];
      }
      flush();
      for (int j = deeper.size(); j-- > 0;) { /* the first child next */
        todo.append(deeper[j]);
      }
    }
  }
  /* sizes and offsets: one buffer */
  count_ = uint32_t(groups.size());
  table_ = util::RcBuffer<TreeletEntry>::make(count_);
  uint64_t bytes = 0;
  for (uint32_t t = 0; t < count_; t++) {
    TreeletEntry &e = table_.data()[t];
    e = TreeletEntry();
    e.buffer = 0;
    e.nodes = groups[int(t)].nodes;
    e.blocks = groups[int(t)].blocks;
    e.offset = bytes;
    bytes += round128(uint64_t(e.nodes) * sizeof(Node) + uint64_t(e.blocks) * sizeof(B));
    blocks_ += e.blocks;
  }
  buffers_.append(TreeletBuffer::make(uint32_t(bytes / 128)));
  unsigned char *buf = reinterpret_cast<unsigned char *>(buffers_[0].data());
  const auto order = tree.order();
  /* each treelet: nodes depth first with local references, blocks as reached */
  task::parallel_for_chunks(util::IndexRange(0, int(count_)), 64, [&](int, util::IndexRange r) {
    util::Vector<uint32_t, 64> stack;
    for (const int t : r) {
      const Group &g = groups[t];
      TreeletEntry &e = table_.data()[t];
      unsigned char *at = buf + e.offset;
      std::memset(at, 0, size_t(round128(uint64_t(e.nodes) * sizeof(Node) + uint64_t(e.blocks) * sizeof(B))));
      Node *out = reinterpret_cast<Node *>(at);
      B *bout = reinterpret_cast<B *>(at + size_t(e.nodes) * sizeof(Node));
      uint32_t nused = 1, bused = 0;
      Box box;
      /* node `local` is a copy of `src` with global references; make them local */
      const auto localise = [&](uint32_t local) {
        Node &x = out[local];
        for (int c = 0; c < 4; c++) {
          if (lane_empty(x, c)) {
            continue;
          }
          if (x.count[c]) {
            const uint32_t first = x.ref[c];
            x.ref[c] = bused;
            for (uint32_t p = first; p < first + x.count[c]; p++) {
              bout[bused] = blocks[order[p]];
              box.add(bout[bused].box());
              bused++;
            }
          }
          else {
            const uint32_t child = nused++;
            out[child] = N[x.ref[c]];
            x.ref[c] = child;
            stack.append(child);
          }
        }
      };
      if (g.whole != Node::kNone) {
        out[0] = N[g.whole];
      }
      else {
        Node root;
        for (int c = 0; c < 4; c++) {
          for (int i = 0; i < 3; i++) {
            root.lo[i][c] = INFINITY;
            root.hi[i][c] = -INFINITY;
          }
          root.ref[c] = Node::kNone;
          root.count[c] = 0;
        }
        const Node &p = N[g.parent];
        for (int j = 0; j < g.nlanes; j++) {
          const int c = g.lanes[j];
          for (int i = 0; i < 3; i++) {
            root.lo[i][j] = p.lo[i][c];
            root.hi[i][j] = p.hi[i][c];
          }
          root.ref[j] = p.ref[c];
          root.count[j] = p.count[c];
        }
        out[0] = root;
      }
      /* depth first: the first child next */
      stack.clear();
      stack.append(0);
      while (stack.size()) {
        const uint32_t local = stack.pop_back();
        const int first = stack.size();
        localise(local);
        std::reverse(stack.begin() + first, stack.end());
      }
      e.box = box;
    }
  });
  util::Vector<Box> boxes;
  boxes.resize(int(count_));
  for (uint32_t t = 0; t < count_; t++) {
    boxes[int(t)] = entry(t).box;
    bounds_.add(entry(t).box);
  }
  top_.build(std::span<const Box>(boxes.data(), size_t(count_)), 1);
  refs_ = util::RcBuffer<Ref>::make(count_);
  for (uint32_t p = 0; p < count_; p++) {
    const uint32_t id = top_.order()[p];
    refs_.data()[p] = {nodes(id), this->blocks(id)};
  }
}

template <typename B> size_t Treelets<B>::bytes() const
{
  size_t n = size_t(count_) * (sizeof(TreeletEntry) + sizeof(Ref)) + size_t(top_.node_count()) * sizeof(Node);
  for (const TreeletBuffer &b : buffers_) {
    n += size_t(b.capacity()) * 128;
  }
  return n;
}

template <typename B> bool Treelets<B>::same_as(const Treelets &o) const
{
  if (count_ != o.count_ || blocks_ != o.blocks_ || !top_.same_as(o.top_)) {
    return false;
  }
  for (uint32_t t = 0; t < count_; t++) {
    const TreeletEntry &a = entry(t), &b = o.entry(t);
    if (a.nodes != b.nodes || a.blocks != b.blocks || std::memcmp(&a.box, &b.box, sizeof(Box)) != 0) {
      return false;
    }
    const size_t len = size_t(a.nodes) * sizeof(Node) + size_t(a.blocks) * sizeof(B);
    if (std::memcmp(base(a), o.base(b), len) != 0) {
      return false;
    }
  }
  return true;
}

template <typename B> int Treelets<B>::check_invariants(uint32_t max_blocks) const
{
  int bad = 0;
  uint32_t total = 0;
  Box all;
  util::Vector<std::pair<uint64_t, uint64_t>> spans; /* (buffer << 48 | offset, end) */
  const auto contains = [](const Node &n, int c, const Box &b) {
    for (int i = 0; i < 3; i++) {
      if (double(n.lo[i][c]) > b.lo[i] || double(n.hi[i][c]) < b.hi[i]) {
        return false;
      }
    }
    return true;
  };
  for (uint32_t t = 0; t < count_; t++) {
    const TreeletEntry &e = entry(t);
    total += e.blocks;
    bad += e.blocks > max_blocks || e.nodes == 0 || e.offset % 128 != 0 || e.buffer >= uint32_t(buffers_.size());
    if (e.buffer >= uint32_t(buffers_.size())) {
      continue;
    }
    const uint64_t end = e.offset + uint64_t(e.nodes) * sizeof(Node) + uint64_t(e.blocks) * sizeof(B);
    bad += end > uint64_t(buffers_[int(e.buffer)].capacity()) * 128;
    spans.append({uint64_t(e.buffer) << 48 | e.offset, (uint64_t(e.buffer) << 48) + end});
    /* the nodes: references in range, each block reached once, lanes contain
     * what they lead to, depth */
    const Node *n = nodes(t);
    const B *b = blocks(t);
    util::Vector<uint8_t> seen_block, seen_node;
    seen_block.resize(e.blocks);
    seen_node.resize(e.nodes);
    for (uint32_t i = 0; i < e.blocks; i++) {
      seen_block[int(i)] = 0;
    }
    for (uint32_t i = 0; i < e.nodes; i++) {
      seen_node[int(i)] = 0;
    }
    Box box;
    /* (node, depth); returns the exact box below a node */
    util::Vector<std::pair<uint32_t, int>> stack;
    stack.append({0, 0});
    seen_node[0] = 1;
    while (stack.size()) {
      const auto [ni, depth] = stack.pop_back();
      bad += depth >= 64;
      for (int c = 0; c < 4; c++) {
        if (lane_empty(n[ni], c)) {
          continue;
        }
        if (n[ni].count[c]) {
          const uint32_t f = n[ni].ref[c], cnt = n[ni].count[c];
          if (f + cnt > e.blocks || cnt > BoxTree::kLeafSize) {
            bad++;
            continue;
          }
          for (uint32_t j = f; j < f + cnt; j++) {
            bad += seen_block[int(j)]++ != 0;
            const Box bx = b[j].box();
            bad += !contains(n[ni], c, bx);
            box.add(bx);
          }
        }
        else {
          const uint32_t ch = n[ni].ref[c];
          if (ch >= e.nodes || seen_node[int(ch)]) {
            bad++;
            continue;
          }
          seen_node[int(ch)] = 1;
          /* the child's lanes lie inside this lane */
          for (int k = 0; k < 4; k++) {
            if (!lane_empty(n[ch], k)) {
              bad += !contains(n[ni], c, n[ch].box(k));
            }
          }
          stack.append({ch, depth + 1});
        }
      }
    }
    for (uint32_t i = 0; i < e.blocks; i++) {
      bad += seen_block[int(i)] == 0;
    }
    for (uint32_t i = 0; i < e.nodes; i++) {
      bad += seen_node[int(i)] == 0;
    }
    bad += std::memcmp(&box, &e.box, sizeof(Box)) != 0;
    all.add(e.box);
  }
  bad += total != blocks_;
  bad += count_ && std::memcmp(&all, &bounds_, sizeof(Box)) != 0;
  std::sort(spans.begin(), spans.end());
  for (int i = 1; i < spans.size(); i++) {
    bad += spans[i].first < spans[i - 1].second;
  }
  /* the top tree: its leaves name every treelet once, inside their lanes */
  if (count_) {
    util::Vector<uint8_t> named;
    named.resize(count_);
    for (uint32_t t = 0; t < count_; t++) {
      named[int(t)] = 0;
    }
    bad += top_.order().size() != count_;
    const Node *tn = top_.nodes();
    for (uint32_t i = 0; i < top_.node_count(); i++) {
      for (int c = 0; c < 4; c++) {
        if (lane_empty(tn[i], c)) {
          continue;
        }
        if (tn[i].count[c]) {
          bad += tn[i].count[c] != 1;
          for (uint32_t p = tn[i].ref[c]; p < tn[i].ref[c] + tn[i].count[c]; p++) {
            const uint32_t id = top_.order()[p];
            bad += id >= count_ || named[int(id)]++ != 0;
            if (id < count_) {
              bad += !contains(tn[i], c, entry(id).box);
              bad += ref_at(p).nodes != nodes(id) || ref_at(p).blocks != blocks(id);
            }
          }
        }
        else {
          for (int k = 0; k < 4; k++) {
            if (!lane_empty(tn[tn[i].ref[c]], k)) {
              bad += !contains(tn[i], c, tn[tn[i].ref[c]].box(k));
            }
          }
        }
      }
    }
    for (uint32_t t = 0; t < count_; t++) {
      bad += named[int(t)] != 1;
    }
  }
  return bad;
}

template class Treelets<Block<int32_t>>;
template class Treelets<Block<float>>;
template class Treelets<Block<double>>;

} // namespace ubertopo::spatial
