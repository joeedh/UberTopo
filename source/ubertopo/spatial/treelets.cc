/* Treelets: the build, the top tree and the checks (plan
 * 2026-11-26-bvh-stage-b W10, §3.1). Updates are in treelets_update.cc.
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
#include <atomic>
#include <cstring>

#include "litestl/util/task.h"
#include "ubertopo/spatial/block.h"

namespace ubertopo::spatial {

namespace util = litestl::util;
namespace task = litestl::task;

namespace {

bool lane_empty(const Node &n, int c)
{
  return n.count[c] == 0 && n.ref[c] == Node::kNone;
}

} // namespace

/* the generations of all treelet sets, so a map can't match another's */
uint64_t next_treelet_generation()
{
  static std::atomic<uint64_t> next{1};
  return next.fetch_add(1);
}

/* ---- OwnerMap ---- */

void OwnerMap::get(uint32_t o, Ids &out) const
{
  out.clear();
  if (o >= uint32_t(first.size()) || first[int(o)] == kNone) {
    return;
  }
  if (first[int(o)] != kMany) {
    out.append(first[int(o)]);
    return;
  }
  for (const uint32_t id : many.lookup(o)) {
    out.append(id);
  }
}

void OwnerMap::set(uint32_t o, std::span<const uint32_t> ids)
{
  while (uint32_t(first.size()) <= o) {
    first.append(kNone);
  }
  if (first[int(o)] == kMany) {
    many.remove(o);
  }
  if (ids.empty()) {
    first[int(o)] = kNone;
  }
  else if (ids.size() == 1) {
    first[int(o)] = ids[0];
  }
  else {
    first[int(o)] = kMany;
    Ids v;
    for (const uint32_t id : ids) {
      v.append(id);
    }
    many.add_overwrite(o, v);
  }
}

void OwnerMap::clear()
{
  generation = 0;
  first.clear();
  many = litestl::util::Map<uint32_t, Ids>();
}

bool OwnerMap::same_as(const OwnerMap &m) const
{
  if (generation != m.generation) {
    return false;
  }
  const uint32_t n = uint32_t(std::max(first.size(), m.first.size()));
  Ids a, b;
  for (uint32_t o = 0; o < n; o++) {
    get(o, a);
    m.get(o, b);
    if (a.size() != b.size()) {
      return false;
    }
    for (int i = 0; i < a.size(); i++) {
      if (a[i] != b[i]) {
        return false;
      }
    }
  }
  return true;
}

/* ---- the cut and the writer ---- */

template <typename B> void Treelets<B>::cut(const BoxTree &tree, uint32_t K, util::Vector<Group> &groups)
{
  groups.clear();
  if (tree.empty()) {
    return;
  }
  const Node *N = tree.nodes();
  const uint32_t nn = tree.node_count();
  /* blocks and nodes below each node: a child node's index is above its
   * parent's (tree.cc appends children after their parent) */
  util::Vector<uint32_t> below_blocks, below_nodes;
  below_blocks.resize(int(nn));
  below_nodes.resize(int(nn));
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

template <typename B>
void Treelets<B>::write(const BoxTree &tree, std::span<const B> blocks, const Group &g, unsigned char *at, TreeletEntry &e)
{
  const Node *N = tree.nodes();
  const auto order = tree.order();
  e.nodes = g.nodes;
  e.blocks = g.blocks;
  std::memset(at, 0, size_t(group_bytes(g.nodes, g.blocks)));
  Node *out = reinterpret_cast<Node *>(at);
  B *bout = reinterpret_cast<B *>(at + size_t(g.nodes) * sizeof(Node));
  uint32_t nused = 1, bused = 0;
  Box box;
  double area = 0;
  util::Vector<uint32_t, 64> stack;
  /* node `local` is a copy with the cut tree's references; make them local */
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
  stack.append(0);
  while (stack.size()) {
    const uint32_t local = stack.pop_back();
    const int first = stack.size();
    localise(local);
    std::reverse(stack.begin() + first, stack.end());
  }
  e.box = box;
  /* in block order, as check_invariants sums them */
  for (uint32_t i = 0; i < bused; i++) {
    area += bout[i].box().half_area();
  }
  e.block_area = area;
}

/* ---- build ---- */

template <typename B> void Treelets<B>::build(const BoxTree &tree, std::span<const B> blocks, uint32_t max_blocks)
{
  *this = Treelets();
  generation_ = next_treelet_generation();
  if (tree.empty()) {
    return;
  }
  const uint32_t K = max_blocks < BoxTree::kLeafSize ? BoxTree::kLeafSize : max_blocks;
  util::Vector<Group> groups;
  cut(tree, K, groups);
  /* sizes and offsets: one buffer */
  count_ = uint32_t(groups.size());
  table_ = util::RcBuffer<TreeletEntry>::make(count_);
  uint64_t bytes = 0;
  for (uint32_t t = 0; t < count_; t++) {
    TreeletEntry &e = table_.data()[t];
    e = TreeletEntry();
    e.offset = bytes;
    bytes += group_bytes(groups[int(t)].nodes, groups[int(t)].blocks);
  }
  buffers_.append(TreeletBuffer::make(uint32_t(bytes / 128)));
  live_bytes_.append(bytes);
  unsigned char *buf = reinterpret_cast<unsigned char *>(buffers_[0].data());
  task::parallel_for_chunks(util::IndexRange(0, int(count_)), 64, [&](int, util::IndexRange r) {
    for (const int t : r) {
      TreeletEntry &e = table_.data()[t];
      write(tree, blocks, groups[t], buf + e.offset, e);
    }
  });
  rebuild_top();
  measure();
  r0_ = r_;
}

/* ---- the top tree ---- */

template <typename B> void Treelets<B>::rebuild_top()
{
  util::Vector<Box> boxes;
  util::Vector<uint32_t> ids;
  for (uint32_t id = 0; id < count_; id++) {
    if (!entry(id).free()) {
      boxes.append(entry(id).box);
      ids.append(id);
    }
  }
  top_ = BoxTree();
  top_input_ = util::RcBuffer<uint32_t>();
  leaf_id_ = util::RcBuffer<uint32_t>();
  refs_ = util::RcBuffer<Ref>();
  const uint32_t n = uint32_t(ids.size());
  if (n == 0) {
    return;
  }
  top_.build(std::span<const Box>(boxes.data(), size_t(n)), 1);
  top_input_ = util::RcBuffer<uint32_t>::copy_of(ids.data(), n, n);
  leaf_id_ = util::RcBuffer<uint32_t>::make(n);
  pos_of_ = util::RcBuffer<uint32_t>::make(count_);
  for (uint32_t id = 0; id < count_; id++) {
    pos_of_.data()[id] = OwnerMap::kNone;
  }
  for (uint32_t p = 0; p < n; p++) {
    leaf_id_.data()[p] = ids[int(top_.order()[p])];
    pos_of_.data()[leaf_id_.data()[p]] = p;
  }
  make_refs();
}

template <typename B> void Treelets<B>::refit_top(std::span<const uint32_t> changed)
{
  /* the set of treelets is the one the top tree was built over */
  util::Vector<uint32_t> pos;
  util::Vector<Box> boxes;
  Box bounds;
  for (uint32_t id = 0; id < count_; id++) {
    if (!entry(id).free()) {
      bounds.add(entry(id).box);
    }
  }
  for (const uint32_t id : changed) {
    pos.append(pos_of_.data()[id]);
    boxes.append(entry(id).box);
  }
  top_.refit(std::span<const uint32_t>(pos.data(), size_t(pos.size())), std::span<const Box>(boxes.data(), size_t(boxes.size())),
             bounds);
  /* Refs: the others' addresses are as they were */
  const uint32_t n = uint32_t(top_.order().size());
  refs_ = util::RcBuffer<Ref>::copy_of(refs_.data(), n, n);
  for (const uint32_t id : changed) {
    refs_.data()[pos_of_.data()[id]] = {nodes(id), this->blocks(id)};
  }
}

template <typename B> void Treelets<B>::make_refs()
{
  const uint32_t n = uint32_t(top_.order().size());
  refs_ = util::RcBuffer<Ref>::make(n);
  for (uint32_t p = 0; p < n; p++) {
    const uint32_t id = id_at(p);
    refs_.data()[p] = {nodes(id), this->blocks(id)};
  }
}

template <typename B> uint32_t Treelets<B>::descend(const Box &b) const
{
  if (top_.empty()) {
    return OwnerMap::kNone;
  }
  const Node *N = top_.nodes();
  uint32_t ni = 0;
  for (;;) {
    const Node &n = N[ni];
    int best = -1;
    double bg = INFINITY;
    for (int c = 0; c < 4; c++) {
      if (lane_empty(n, c)) {
        continue;
      }
      Box u = n.box(c);
      const double before = u.half_area();
      u.add(b);
      const double g = u.half_area() - before;
      if (g < bg) { /* ties: the first lane */
        bg = g;
        best = c;
      }
    }
    if (n.count[best]) {
      return id_at(n.ref[best]);
    }
    ni = n.ref[best];
  }
}

template <typename B> void Treelets<B>::measure()
{
  live_ = 0;
  blocks_ = 0;
  bounds_ = Box();
  double c = 0, area = 0;
  for (uint32_t id = 0; id < count_; id++) {
    const TreeletEntry &e = entry(id);
    if (e.free()) {
      continue;
    }
    live_++;
    blocks_ += e.blocks;
    bounds_.add(e.box);
    c += e.box.half_area() * double(e.blocks);
    area += e.block_area;
  }
  /* the top tree: each node's box times the blocks below it */
  if (!top_.empty()) {
    const Node *N = top_.nodes();
    const uint32_t nn = top_.node_count();
    util::Vector<double> below;
    below.resize(int(nn));
    for (uint32_t i = nn; i-- > 0;) {
      double b = 0;
      Box box;
      for (int k = 0; k < 4; k++) {
        if (lane_empty(N[i], k)) {
          continue;
        }
        box.add(N[i].box(k));
        if (N[i].count[k]) {
          for (uint32_t p = N[i].ref[k]; p < N[i].ref[k] + N[i].count[k]; p++) {
            b += double(entry(id_at(p)).blocks);
          }
        }
        else {
          b += below[int(N[i].ref[k])];
        }
      }
      below[int(i)] = b;
      c += box.half_area() * b;
    }
  }
  r_ = blocks_ == 0 ? 0 : c / (area > 0 ? area : double(blocks_));
}

template <typename B> uint64_t Treelets<B>::live_bytes() const
{
  uint64_t n = 0;
  for (const uint64_t b : live_bytes_) {
    n += b;
  }
  return n;
}

template <typename B> uint64_t Treelets<B>::dead_bytes() const
{
  uint64_t n = 0;
  for (const TreeletBuffer &b : buffers_) {
    n += uint64_t(b.capacity()) * 128;
  }
  return n - live_bytes();
}

template <typename B> size_t Treelets<B>::bytes() const
{
  size_t n = size_t(count_) * sizeof(TreeletEntry) + size_t(top_.order().size()) * (sizeof(Ref) + 2 * sizeof(uint32_t)) +
             size_t(top_.node_count()) * sizeof(Node);
  for (const TreeletBuffer &b : buffers_) {
    n += size_t(b.capacity()) * 128;
  }
  return n;
}

template <typename B> bool Treelets<B>::same_as(const Treelets &o) const
{
  if (count_ != o.count_ || live_ != o.live_ || blocks_ != o.blocks_ || free_.size() != o.free_.size() ||
      !top_.same_as(o.top_)) {
    return false;
  }
  for (int i = 0; i < free_.size(); i++) {
    if (free_[i] != o.free_[i]) {
      return false;
    }
  }
  for (uint32_t p = 0; p < uint32_t(top_.order().size()); p++) {
    if (id_at(p) != o.id_at(p)) {
      return false;
    }
  }
  for (uint32_t t = 0; t < count_; t++) {
    const TreeletEntry &a = entry(t), &b = o.entry(t);
    if (a.nodes != b.nodes || a.blocks != b.blocks || std::memcmp(&a.box, &b.box, sizeof(Box)) != 0) {
      return false;
    }
    if (a.free()) {
      continue;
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
  uint32_t total = 0, live = 0;
  Box all;
  util::Vector<std::pair<uint64_t, uint64_t>> spans; /* (buffer << 48 | offset, end) */
  util::Vector<uint64_t> live_bytes;
  live_bytes.resize(buffers_.size());
  for (int i = 0; i < buffers_.size(); i++) {
    live_bytes[i] = 0;
  }
  util::Vector<uint8_t> is_free;
  is_free.resize(int(count_));
  for (uint32_t t = 0; t < count_; t++) {
    is_free[int(t)] = 0;
  }
  for (const uint32_t id : free_) {
    bad += id >= count_ || is_free[int(id)]++ != 0;
  }
  for (int i = 1; i < free_.size(); i++) {
    bad += free_[i] >= free_[i - 1]; /* descending */
  }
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
    if (e.free()) {
      bad += e.blocks != 0 || !is_free[int(t)];
      continue;
    }
    bad += is_free[int(t)] != 0;
    live++;
    total += e.blocks;
    bad += e.blocks > max_blocks || e.blocks == 0 || e.offset % 128 != 0 || e.buffer >= uint32_t(buffers_.size());
    if (e.buffer >= uint32_t(buffers_.size())) {
      continue;
    }
    const uint64_t end = e.offset + uint64_t(e.nodes) * sizeof(Node) + uint64_t(e.blocks) * sizeof(B);
    bad += end > uint64_t(buffers_[int(e.buffer)].capacity()) * 128;
    spans.append({uint64_t(e.buffer) << 48 | e.offset, (uint64_t(e.buffer) << 48) + end});
    live_bytes[int(e.buffer)] += group_bytes(e.nodes, e.blocks);
    /* the nodes: references in range, each block reached once, lanes contain
     * what they lead to, depth */
    const Node *n = nodes(t);
    const B *b = blocks(t);
    util::Vector<uint8_t> seen_block, seen_node;
    seen_block.resize(int(e.blocks));
    seen_node.resize(int(e.nodes));
    for (uint32_t i = 0; i < e.blocks; i++) {
      seen_block[int(i)] = 0;
    }
    for (uint32_t i = 0; i < e.nodes; i++) {
      seen_node[int(i)] = 0;
    }
    Box box;
    double area = 0;
    util::Vector<std::pair<uint32_t, int>> stack; /* (node, depth) */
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
    for (uint32_t i = 0; i < e.blocks; i++) {
      area += b[i].box().half_area();
    }
    bad += area != e.block_area; /* the same sum, in the same order */
    all.add(e.box);
  }
  bad += total != blocks_ || live != live_;
  bad += std::memcmp(&all, &bounds_, sizeof(Box)) != 0;
  std::sort(spans.begin(), spans.end());
  for (int i = 1; i < spans.size(); i++) {
    bad += spans[i].first < spans[i - 1].second;
  }
  for (int i = 0; i < buffers_.size(); i++) {
    bad += live_bytes[i] != live_bytes_[i];
  }
  bad += live_bytes_.size() != buffers_.size();
  /* the top tree: one live treelet per leaf, each once, inside its lane; Refs */
  bad += uint32_t(top_.order().size()) != live;
  if (!top_.empty()) {
    util::Vector<uint8_t> named;
    named.resize(int(count_));
    for (uint32_t t = 0; t < count_; t++) {
      named[int(t)] = 0;
    }
    const Node *tn = top_.nodes();
    for (uint32_t i = 0; i < top_.node_count(); i++) {
      for (int c = 0; c < 4; c++) {
        if (lane_empty(tn[i], c)) {
          continue;
        }
        if (tn[i].count[c]) {
          bad += tn[i].count[c] != 1;
          for (uint32_t p = tn[i].ref[c]; p < tn[i].ref[c] + tn[i].count[c]; p++) {
            const uint32_t id = id_at(p);
            bad += id >= count_ || named[int(id)]++ != 0;
            if (id < count_) {
              bad += entry(id).free();
              bad += !entry(id).free() && !contains(tn[i], c, entry(id).box);
              bad += !entry(id).free() && (ref_at(p).nodes != nodes(id) || ref_at(p).blocks != blocks(id));
              bad += top_input_.data()[top_.order()[p]] != id || pos_of_.data()[id] != p;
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
  }
  return bad;
}

/* member by member: update and the map are instantiated in
 * treelets_update.cc (a class instantiation here would name them too, MSVC
 * C4661) */
#define UT_TREELETS(S)                                                                                                  template void Treelets<Block<S>>::build(const BoxTree &, std::span<const Block<S>>, uint32_t);                        template void Treelets<Block<S>>::cut(const BoxTree &, uint32_t, util::Vector<Group> &);                              template void Treelets<Block<S>>::write(const BoxTree &, std::span<const Block<S>>, const Group &, unsigned char *,                                           TreeletEntry &);                                                              template void Treelets<Block<S>>::rebuild_top();                                                                      template void Treelets<Block<S>>::refit_top(std::span<const uint32_t>);                                               template void Treelets<Block<S>>::make_refs();                                                                        template void Treelets<Block<S>>::measure();                                                                          template uint32_t Treelets<Block<S>>::descend(const Box &) const;                                                     template uint64_t Treelets<Block<S>>::live_bytes() const;                                                             template uint64_t Treelets<Block<S>>::dead_bytes() const;                                                             template size_t Treelets<Block<S>>::bytes() const;                                                                    template bool Treelets<Block<S>>::same_as(const Treelets &) const;                                                    template int Treelets<Block<S>>::check_invariants(uint32_t) const;
UT_TREELETS(int32_t)
UT_TREELETS(float)
UT_TREELETS(double)
#undef UT_TREELETS

} // namespace ubertopo::spatial
