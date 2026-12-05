/* Treelets::update and the owner map (plan 2026-11-26-bvh-stage-b W11a,
 * §3.2).
 *
 * An update, in order:
 *  0. drops the owners whose new blocks equal their stored ones (sorted by
 *     tri[0], byte for byte);
 *  1. takes every treelet holding a changed owner's blocks as a working set,
 *     without those blocks;
 *  2. places each live changed owner, in ascending order, into the old
 *     treelet whose box grows least, if by at most kGrow, else into the one
 *     the top tree's least growth leads to (or a new one if there are none);
 *  3. merges each working set under max_blocks / 4 into a partner's, if they
 *     fit: the partner is the first treelet that fits in a depth-first walk
 *     of the top tree, children by least growth, over at most kMergeLeaves
 *     leaves. Sets are taken in ID order (new ones last) and merge at most
 *     once each, into the lower ID;
 *  4. rebuilds every non-empty set in parallel (build_serial, then the cut,
 *     which splits a set over max_blocks);
 *  5. frees the IDs of empty sets, gives every piece an ID (a set keeps its
 *     own for its first piece; others come from the free list, lowest
 *     first) and writes the pieces into one new buffer, in parallel;
 *  6. compacts if dead bytes outweigh live ones or there are more than
 *     kMaxBuffers buffers;
 *  7. refits the top tree if no treelet was added, dropped, merged or split,
 *     else rebuilds it; Refs, bounds, counts and quality are taken again;
 *  8. moves the owner map to the new generation: every owner of a rebuilt
 *     piece, and every changed owner, gets its treelets again.
 * Every choice is serial and in a fixed order, and parallel work writes by
 * index, so the result doesn't depend on the band count. */

#include <algorithm>
#include <cstring>

#include "litestl/util/task.h"
#include "ubertopo/spatial/block.h"
#include "ubertopo/spatial/treelets.h"

namespace ubertopo::spatial {

namespace util = litestl::util;
namespace task = litestl::task;

namespace {

/* the most top-tree leaves a merge looks at */
constexpr uint32_t kMergeLeaves = 64;

bool lane_empty(const Node &n, int c)
{
  return n.count[c] == 0 && n.ref[c] == Node::kNone;
}

} // namespace

template <typename B> void Treelets<B>::owner_blocks(uint32_t o, const OwnerMap &map, util::Vector<B> &out) const
{
  OwnerMap::Ids ids;
  map.get(o, ids);
  for (const uint32_t id : ids) {
    if (id >= count_ || entry(id).free()) {
      continue;
    }
    const B *b = blocks(id);
    for (uint32_t j = 0; j < entry(id).blocks; j++) {
      if (b[j].face == o) {
        out.append(b[j]);
      }
    }
  }
}

template <typename B> void Treelets<B>::fill_map(OwnerMap &map, uint32_t owners) const
{
  map.clear();
  map.generation = generation_;
  map.first.resize(int(owners));
  for (uint32_t o = 0; o < owners; o++) {
    map.first[int(o)] = OwnerMap::kNone;
  }
  util::Vector<uint64_t> pairs; /* owner << 32 | id */
  for (uint32_t id = 0; id < count_; id++) {
    if (entry(id).free()) {
      continue;
    }
    const B *b = blocks(id);
    for (uint32_t j = 0; j < entry(id).blocks; j++) {
      pairs.append(uint64_t(b[j].face) << 32 | id);
    }
  }
  std::sort(pairs.begin(), pairs.end());
  util::Vector<uint32_t, 4> ids;
  for (int i = 0; i < pairs.size();) {
    const uint32_t o = uint32_t(pairs[i] >> 32);
    ids.clear();
    for (; i < pairs.size() && uint32_t(pairs[i] >> 32) == o; i++) {
      const uint32_t id = uint32_t(pairs[i]);
      if (ids.size() == 0 || ids[ids.size() - 1] != id) {
        ids.append(id);
      }
    }
    map.set(o, std::span<const uint32_t>(ids.data(), size_t(ids.size())));
  }
}

template <typename B> void Treelets<B>::compact(TreeletEntry *tab, uint32_t count)
{
  uint64_t total = 0;
  for (uint32_t i = 0; i < count; i++) {
    if (!tab[i].free()) {
      total += group_bytes(tab[i].nodes, tab[i].blocks);
    }
  }
  util::Vector<TreeletBuffer, 1> bufs;
  if (total) {
    bufs.append(TreeletBuffer::make(uint32_t(total / 128)));
  }
  unsigned char *to = total ? reinterpret_cast<unsigned char *>(bufs[0].data()) : nullptr;
  uint64_t off = 0;
  for (uint32_t i = 0; i < count; i++) {
    TreeletEntry &e = tab[i];
    if (e.free()) {
      continue;
    }
    const uint64_t n = group_bytes(e.nodes, e.blocks);
    std::memcpy(to + off, base(e), size_t(n));
    e.buffer = 0;
    e.offset = off;
    off += n;
  }
  buffers_ = bufs;
  live_bytes_.clear();
  if (total) {
    live_bytes_.append(total);
  }
}

template <typename B>
TreeletUpdate Treelets<B>::update(std::span<const Change> changes, OwnerMap &map, uint32_t max_blocks,
                                  uint32_t max_changed)
{
  TreeletUpdate rep;
  rep.owners = uint32_t(changes.size());
  if (map.generation != generation_) {
    rep.refused = true;
    return rep;
  }
  const uint32_t K = max_blocks < BoxTree::kLeafSize ? BoxTree::kLeafSize : max_blocks;
  const auto by_tri = [](const B &a, const B &b) { return a.tri[0] < b.tri[0]; };

  /* 0. the changes that change something, by owner */
  util::Vector<uint32_t> order;
  for (uint32_t i = 0; i < uint32_t(changes.size()); i++) {
    order.append(i);
  }
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return changes[a].owner < changes[b].owner; });
  util::Vector<uint32_t> kept;      /* indices into changes */
  util::Map<uint32_t, int> changed; /* owner -> index into kept */
  {
    util::Vector<B> a, b;
    for (const uint32_t i : order) {
      const Change &c = changes[i];
      a.clear();
      owner_blocks(c.owner, map, a);
      b.clear();
      for (const B &x : c.blocks) {
        b.append(x);
      }
      std::sort(a.begin(), a.end(), by_tri);
      std::sort(b.begin(), b.end(), by_tri);
      if (a.size() == b.size() && (a.size() == 0 || std::memcmp(a.data(), b.data(), size_t(a.size()) * sizeof(B)) == 0)) {
        rep.unchanged++;
        continue;
      }
      changed.add(c.owner, kept.size());
      kept.append(i);
    }
  }
  if (kept.size() == 0) {
    return rep;
  }
  if (uint32_t(kept.size()) > max_changed) {
    rep.over = true;
    return rep;
  }

  /* 1. working sets: the treelets holding changed owners, without them */
  struct Work {
    uint32_t id = OwnerMap::kNone; /* kNone: a new treelet */
    util::Vector<B> blocks;
    Box box;
    bool merged = false;
    BoxTree tree;
    util::Vector<Group> groups;
  };
  util::Vector<Work> work;
  util::Map<uint32_t, int> slot_of; /* treelet ID -> working set */
  const auto ensure = [&](uint32_t id) -> int {
    if (const int *p = slot_of.lookup_ptr(id)) {
      return *p;
    }
    const int s = work.size();
    work.append(Work());
    work[s].id = id;
    const B *b = blocks(id);
    for (uint32_t j = 0; j < entry(id).blocks; j++) {
      if (!changed.contains(b[j].face)) {
        work[s].blocks.append(b[j]);
        work[s].box.add(b[j].box());
      }
    }
    slot_of.add(id, s);
    return s;
  };
  util::Vector<OwnerMap::Ids> olds;
  olds.resize(kept.size());
  for (int k = 0; k < kept.size(); k++) {
    map.get(changes[kept[k]].owner, olds[k]);
    for (const uint32_t id : olds[k]) {
      ensure(id);
    }
  }

  /* 2. placement, owner by owner */
  int fresh = -1;
  for (int k = 0; k < kept.size(); k++) {
    const Change &c = changes[kept[k]];
    if (c.blocks.empty()) {
      continue;
    }
    Box fb;
    for (const B &x : c.blocks) {
      fb.add(x.box());
    }
    int best = -1;
    double bg = INFINITY;
    for (const uint32_t id : olds[k]) { /* ascending: ties go to the lowest ID */
      const int s = slot_of.lookup(id);
      Box u = work[s].box;
      const double before = u.half_area();
      u.add(fb);
      const double g = u.half_area() / std::max(std::max(before, fb.half_area()), 1e-300);
      if (g < bg) {
        bg = g;
        best = s;
      }
    }
    if (best < 0 || bg > kGrow) {
      const uint32_t id = descend(fb);
      if (id != OwnerMap::kNone) {
        best = ensure(id);
      }
      else {
        if (fresh < 0) {
          fresh = work.size();
          work.append(Work());
        }
        best = fresh;
      }
    }
    for (const B &x : c.blocks) {
      work[best].blocks.append(x);
    }
    work[best].box.add(fb);
  }

  /* 3. merges: small sets in ID order, new ones last */
  {
    const uint32_t small = K / 4;
    const auto size_of = [&](uint32_t id) -> uint32_t {
      const int *p = slot_of.lookup_ptr(id);
      return p ? uint32_t(work[*p].blocks.size()) : entry(id).blocks;
    };
    const auto merged_id = [&](uint32_t id) {
      const int *p = slot_of.lookup_ptr(id);
      return p && work[*p].merged;
    };
    util::Vector<int> sets;
    for (int s = 0; s < work.size(); s++) {
      sets.append(s);
    }
    std::sort(sets.begin(), sets.end(), [&](int a, int b) { return work[a].id < work[b].id; }); /* kNone is largest */
    const Node *N = top_.empty() ? nullptr : top_.nodes();
    for (const int s : sets) {
      const uint32_t n = uint32_t(work[s].blocks.size());
      if (n == 0 || n >= small || work[s].merged || !N) {
        continue;
      }
      const Box sb = work[s].box;
      /* depth first over the top tree, children by least growth */
      struct Item {
        uint32_t ref;
        bool leaf;
      };
      util::Vector<Item, 64> stack;
      stack.append({0, false});
      uint32_t leaves = 0, partner = OwnerMap::kNone;
      while (stack.size() && partner == OwnerMap::kNone && leaves < kMergeLeaves) {
        const Item it = stack.pop_back();
        if (it.leaf) {
          leaves++;
          const uint32_t id = id_at(it.ref);
          const uint32_t m = size_of(id);
          if (id != work[s].id && m > 0 && m + n <= K && !merged_id(id)) {
            partner = id;
          }
          continue;
        }
        const Node &nd = N[it.ref];
        double g[4];
        int lanes[4], nl = 0;
        for (int c = 0; c < 4; c++) {
          if (lane_empty(nd, c)) {
            continue;
          }
          Box u = nd.box(c);
          const double before = u.half_area();
          u.add(sb);
          g[c] = u.half_area() - before;
          int j = nl++;
          for (; j > 0 && g[lanes[j - 1]] > g[c]; j--) {
            lanes[j] = lanes[j - 1];
          }
          lanes[j] = c;
        }
        for (int j = nl; j-- > 0;) { /* the least growth on top */
          stack.append({nd.ref[lanes[j]], nd.count[lanes[j]] != 0});
        }
      }
      if (partner == OwnerMap::kNone) {
        continue;
      }
      const int p = ensure(partner);
      /* into the lower ID; a new set has none */
      const bool into_p = work[s].id == OwnerMap::kNone || partner < work[s].id;
      const int to = into_p ? p : s, from = into_p ? s : p;
      for (const B &x : work[from].blocks) {
        work[to].blocks.append(x);
      }
      work[to].box.add(work[from].box);
      work[from].blocks.clear();
      work[from].box = Box();
      work[s].merged = work[p].merged = true;
      rep.merges++;
    }
  }

  /* 4. rebuilds, in parallel */
  task::parallel_for_chunks(util::IndexRange(0, work.size()), 1, [&](int, util::IndexRange r) {
    for (const int s : r) {
      Work &w = work[s];
      if (w.blocks.size() == 0) {
        continue;
      }
      util::Vector<Box> boxes;
      boxes.resize(w.blocks.size());
      for (int i = 0; i < w.blocks.size(); i++) {
        boxes[i] = w.blocks[i].box();
      }
      w.tree.build_serial(std::span<const Box>(boxes.data(), size_t(boxes.size())));
      cut(w.tree, K, w.groups);
    }
  });

  /* the old boxes of the sets' treelets, and the old bounds: what moved */
  util::Vector<Box> old_box;
  for (const Work &w : work) {
    old_box.append(w.id == OwnerMap::kNone ? Box() : entry(w.id).box);
  }
  const Box old_bounds = bounds_;

  /* 5. IDs and the new buffer. The new table is the one copy of the old,
   * with room to grow, edited in place */
  uint32_t nt = count_, cap = count_ + count_ / 16 + 16;
  util::RcBuffer<TreeletEntry> table = util::RcBuffer<TreeletEntry>::make(cap);
  TreeletEntry *tab = table.data();
  if (count_) {
    std::memcpy(static_cast<void *>(tab), table_.data(), size_t(count_) * sizeof(TreeletEntry));
  }
  for (const Work &w : work) {
    if (w.id == OwnerMap::kNone) {
      continue;
    }
    const TreeletEntry &e = tab[w.id];
    live_bytes_[int(e.buffer)] -= group_bytes(e.nodes, e.blocks);
    if (w.blocks.size() == 0) {
      tab[w.id] = TreeletEntry();
      free_.append(w.id);
      rep.dropped++;
    }
  }
  std::sort(free_.begin(), free_.end(), [](uint32_t a, uint32_t b) { return a > b; });
  const auto alloc = [&]() -> uint32_t {
    if (free_.size()) {
      return free_.pop_back();
    }
    if (nt == cap) {
      cap *= 2;
      table = util::RcBuffer<TreeletEntry>::copy_of(tab, nt, cap);
      tab = table.data();
    }
    tab[nt] = TreeletEntry();
    return nt++;
  };
  struct Piece {
    int work, group;
    uint32_t id;
    uint64_t offset;
  };
  util::Vector<Piece> pieces;
  uint64_t total = 0;
  for (int s = 0; s < work.size(); s++) {
    const Work &w = work[s];
    if (w.blocks.size() == 0) {
      continue;
    }
    rep.rebuilt++;
    for (int gi = 0; gi < w.groups.size(); gi++) {
      const uint32_t id = gi == 0 && w.id != OwnerMap::kNone ? w.id : alloc();
      rep.splits += gi > 0;
      rep.added += gi == 0 && w.id == OwnerMap::kNone;
      pieces.append({s, gi, id, total});
      total += group_bytes(w.groups[gi].nodes, w.groups[gi].blocks);
    }
  }
  if (total) {
    const uint32_t nb = uint32_t(buffers_.size());
    buffers_.append(TreeletBuffer::make(uint32_t(total / 128)));
    live_bytes_.append(total);
    unsigned char *buf = reinterpret_cast<unsigned char *>(buffers_[int(nb)].data());
    task::parallel_for_chunks(util::IndexRange(0, pieces.size()), 16, [&](int, util::IndexRange r) {
      for (const int i : r) {
        const Piece &p = pieces[i];
        const Work &w = work[p.work];
        TreeletEntry &e = tab[p.id];
        e = TreeletEntry();
        e.buffer = nb;
        e.offset = p.offset;
        write(w.tree, std::span<const B>(w.blocks.data(), size_t(w.blocks.size())), w.groups[p.group], buf + p.offset, e);
      }
    });
  }

  /* 6. compaction */
  {
    uint64_t live = 0, all = 0;
    for (const uint64_t b : live_bytes_) {
      live += b;
    }
    for (const TreeletBuffer &b : buffers_) {
      all += uint64_t(b.capacity()) * 128;
    }
    if (all - live > live || buffers_.size() > int(kMaxBuffers)) {
      compact(tab, nt);
      rep.compacted = true;
    }
  }

  /* 7. the table, the top tree, Refs and measures */
  count_ = nt;
  table_ = table;
  const bool same_set = rep.dropped == 0 && rep.splits == 0 && rep.added == 0 && rep.merges == 0 && !top_.empty();
  if (same_set) {
    util::Vector<uint32_t> ids;
    for (const Piece &p : pieces) {
      ids.append(p.id);
    }
    refit_top(std::span<const uint32_t>(ids.data(), size_t(ids.size())));
    if (rep.compacted) {
      make_refs(); /* every treelet moved */
    }
    rep.refit = true;
  }
  else {
    rebuild_top();
  }
  measure();
  generation_ = next_treelet_generation();
  {
    const auto same_box = [](const Box &a, const Box &b) {
      if (a.empty() || b.empty()) {
        return a.empty() == b.empty();
      }
      for (int i = 0; i < 3; i++) {
        if (a.lo[i] != b.lo[i] || a.hi[i] != b.hi[i]) {
          return false;
        }
      }
      return true;
    };
    for (int s = 0; s < work.size(); s++) {
      const uint32_t id = work[s].id;
      if (id != OwnerMap::kNone && (entry(id).free() || !same_box(entry(id).box, old_box[s]))) {
        rep.moved.append(id); /* dropped, or rebuilt with another box */
      }
    }
    for (const Piece &p : pieces) {
      if (p.group > 0 || work[p.work].id == OwnerMap::kNone) {
        rep.moved.append(p.id); /* added: a split's piece or a new set */
      }
    }
    std::sort(rep.moved.begin(), rep.moved.end());
    rep.moved.resize(int(std::unique(rep.moved.begin(), rep.moved.end()) - rep.moved.begin()));
    rep.bounds_changed = !same_box(bounds_, old_bounds);
  }

  /* 8. the owner map */
  {
    util::Map<uint32_t, uint8_t> affected; /* old IDs whose content changed */
    for (const Work &w : work) {
      if (w.id != OwnerMap::kNone) {
        affected.add(w.id, 1);
      }
    }
    util::Map<uint32_t, OwnerMap::Ids> now; /* owner -> its rebuilt pieces */
    for (const Piece &p : pieces) {
      const B *b = blocks(p.id);
      for (uint32_t j = 0; j < entry(p.id).blocks; j++) {
        OwnerMap::Ids &v = now[b[j].face];
        if (v.size() == 0 || v[v.size() - 1] != p.id) {
          v.append(p.id);
        }
      }
    }
    util::Vector<uint32_t> owners;
    for (const uint32_t o : now.keys()) {
      owners.append(o);
    }
    for (const uint32_t i : kept) {
      if (!now.contains(changes[i].owner)) {
        owners.append(changes[i].owner);
      }
    }
    OwnerMap::Ids old, res;
    for (const uint32_t o : owners) {
      map.get(o, old);
      res.clear();
      for (const uint32_t id : old) {
        if (!affected.contains(id)) {
          res.append(id);
        }
      }
      if (const OwnerMap::Ids *v = now.lookup_ptr(o)) {
        for (const uint32_t id : *v) {
          res.append(id);
        }
      }
      std::sort(res.begin(), res.end());
      int n = 0;
      for (int i = 0; i < res.size(); i++) {
        if (n == 0 || res[n - 1] != res[i]) {
          res[n++] = res[i];
        }
      }
      map.set(o, std::span<const uint32_t>(res.data(), size_t(n)));
    }
    map.generation = generation_;
  }
  return rep;
}

#define UT_TREELETS_UPDATE(S)                                                                                         \
  template TreeletUpdate Treelets<Block<S>>::update(std::span<const Change>, OwnerMap &, uint32_t, uint32_t);         \
  template void Treelets<Block<S>>::fill_map(OwnerMap &, uint32_t) const;                                             \
  template void Treelets<Block<S>>::owner_blocks(uint32_t, const OwnerMap &, util::Vector<Block<S>> &) const;         \
  template void Treelets<Block<S>>::compact(TreeletEntry *, uint32_t);
UT_TREELETS_UPDATE(int32_t)
UT_TREELETS_UPDATE(float)
UT_TREELETS_UPDATE(double)
#undef UT_TREELETS_UPDATE

} // namespace ubertopo::spatial
