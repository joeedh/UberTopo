/* FaceBvh::build (plan 2026-11-24-bvh W5; 2026-11-26-bvh-stage-b W10): T(f)
 * of every live face, read from a TessCache (plan 2026-12-02-uv-generation
 * W1c) in parallel chunks of faces, paired into blocks, then the tree over
 * the blocks' boxes, cut into treelets. FaceBvh::update (W11a): the same for
 * the faces given, then Treelets::update. */

#include "ubertopo/topo/face_bvh.h"

#include <algorithm>
#include <cstring>

#include "litestl/util/map.h"
#include "litestl/util/task.h"
#include "litestl/util/vector.h"

namespace ubertopo::topo {

namespace util = litestl::util;
namespace task = litestl::task;

namespace {

/* faces per chunk: the chunks, and so the blocks' order, don't depend on the
 * number of threads */
constexpr int kFaceChunk = 256;

template <geom::CoordType C> void set_point(spatial::Block<BlockScalar<C>> &b, int i, const geom::Point<C> &p)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    b.x[i] = int32_t(p[0].raw); /* |raw| <= 2^26: lossless */
    b.y[i] = int32_t(p[1].raw);
    b.z[i] = int32_t(p[2].raw);
  }
  else {
    b.x[i] = p[0];
    b.y[i] = p[1];
    b.z[i] = p[2];
  }
}

} // namespace

/* Face f's blocks: T(f)'s triangles paired greedily in their order, each with
 * the first later unpaired one across one of its edges (in edge order). */
template <geom::CoordType C>
void FaceBvh<C>::append_blocks(uint32_t f, std::span<const geom::Point<C>> pts, std::span<const geom::Triangle> tris,
                               bool ok, util::Vector<Block> &out)
{
  if (!ok) {
    /* a bad block: the box of the face's points */
    geom::Point<C> lo = pts.size() ? pts[0] : geom::Point<C>(), hi = lo;
    for (const auto &p : pts) {
      for (int i = 0; i < 3; i++) {
        if (geom::CoordTraits<C>::compare(p, lo, i) < 0) {
          lo[i] = p[i];
        }
        if (geom::CoordTraits<C>::compare(p, hi, i) > 0) {
          hi[i] = p[i];
        }
      }
    }
    Block b;
    std::memset(static_cast<void *>(&b), 0, sizeof(b)); /* padding too: same_as compares bytes */
    set_point<C>(b, 0, lo);
    set_point<C>(b, 1, hi);
    b.face = f;
    b.tri[0] = b.tri[1] = spatial::Node::kNone;
    out.append(b);
    return;
  }
  const uint32_t n = uint32_t(tris.size());
  util::Vector<uint8_t, 32> used;
  used.resize(int(n));
  for (uint32_t t = 0; t < n; t++) {
    used[int(t)] = 0;
  }
  /* directed edge -> triangle, for faces with many triangles */
  util::Map<uint64_t, uint32_t> by_edge;
  const bool mapped = n > 32;
  const auto key = [](uint32_t a, uint32_t b) { return uint64_t(a) << 32 | b; };
  if (mapped) {
    for (uint32_t t = 0; t < n; t++) {
      for (int j = 0; j < 3; j++) {
        by_edge.insert(key(tris[t][j], tris[t][(j + 1) % 3]), t);
      }
    }
  }
  const auto across = [&](uint32_t t, int j) -> uint32_t {
    const uint32_t a = tris[t][j], b = tris[t][(j + 1) % 3];
    if (mapped) {
      const uint32_t *u = by_edge.lookup_ptr(key(b, a));
      return u ? *u : spatial::Node::kNone;
    }
    for (uint32_t u = t + 1; u < n; u++) {
      for (int i = 0; i < 3; i++) {
        if (tris[u][i] == b && tris[u][(i + 1) % 3] == a) {
          return u;
        }
      }
    }
    return spatial::Node::kNone;
  };
  for (uint32_t t = 0; t < n; t++) {
    if (used[int(t)]) {
      continue;
    }
    used[int(t)] = 1;
    Block b;
    std::memset(static_cast<void *>(&b), 0, sizeof(b));
    b.face = f;
    b.tri[0] = t;
    b.tri[1] = spatial::Node::kNone;
    b.count = 1;
    int j = 0; /* the shared edge, (t[j], t[j + 1]) */
    uint32_t u = spatial::Node::kNone;
    for (; j < 3; j++) {
      const uint32_t x = across(t, j);
      if (x != spatial::Node::kNone && !used[int(x)]) { /* earlier ones are used */
        u = x;
        break;
      }
    }
    const geom::Triangle &a = tris[t];
    if (u == spatial::Node::kNone) {
      for (int i = 0; i < 3; i++) {
        set_point<C>(b, i, pts[a[i]]);
      }
      set_point<C>(b, 3, pts[a[2]]);
    }
    else {
      used[int(u)] = 1;
      b.tri[1] = u;
      b.count = 2;
      const uint32_t p1 = a[j], p2 = a[(j + 1) % 3], p0 = a[(j + 2) % 3];
      uint32_t p3 = 0;
      for (int i = 0; i < 3; i++) {
        if (tris[u][i] != p1 && tris[u][i] != p2) {
          p3 = tris[u][i];
        }
      }
      const uint32_t at[4] = {p0, p1, p2, p3};
      for (int i = 0; i < 4; i++) {
        set_point<C>(b, i, pts[at[i]]);
      }
    }
    out.append(b);
  }
}


template <geom::CoordType C>
void FaceBvh<C>::build(const Complex<C> &k, const TessCache<C> &tess, uint32_t treelet_blocks)
{
  if (!tess.current(k)) {
    /* not the complex's T(f): a private cache, so the tree is right */
    TessCache<C> own;
    own.build(k);
    build(k, own, treelet_blocks);
    return;
  }
  const int F = int(k.faces.capacity());
  const int nchunks = (F + kFaceChunk - 1) / kFaceChunk;
  util::Vector<util::Vector<Block>> parts;
  util::Vector<uint32_t> bad;
  parts.resize(nchunks);
  bad.resize(nchunks);
  task::parallel_for_chunks(util::IndexRange(0, F), kFaceChunk, [&](int ci, util::IndexRange r) {
    bad[ci] = 0;
    for (const int f : r) {
      if (!k.faces.live(uint32_t(f))) {
        continue;
      }
      const TessFace<C> e = tess.face(uint32_t(f));
      const bool ok = e.status != TessFaceStatus::NoTess;
      bad[ci] += !ok;
      append_blocks(uint32_t(f), e.pts, e.tris, ok, parts[ci]);
    }
  });
  util::Vector<Block> all;
  uint32_t nbad = 0;
  for (int c = 0; c < nchunks; c++) {
    nbad += bad[c];
    for (const Block &x : parts[c]) {
      all.append(x);
    }
  }
  build_from_blocks(k, std::span<const Block>(all.data(), size_t(all.size())), nbad, treelet_blocks);
}

template <geom::CoordType C>
void FaceBvh<C>::build_from_blocks(const Complex<C> &k, std::span<const Block> all, uint32_t bad,
                                   uint32_t treelet_blocks)
{
  *this = FaceBvh();
  treelet_blocks_ = treelet_blocks;
  stamps_ = tess_stamps(k); /* on this thread: version() writes mutable fields */
  built_ = true;
  bad_ = bad;
  util::Vector<spatial::Box> boxes;
  boxes.resize(int(all.size()));
  task::parallel_for_chunks(util::IndexRange(0, int(all.size())), 4096, [&](int, util::IndexRange r) {
    for (const int i : r) {
      boxes[i] = all[size_t(i)].box();
    }
  });
  spatial::BoxTree tree;
  tree.build(std::span<const spatial::Box>(boxes.data(), size_t(boxes.size())));
  tl_.build(tree, all, treelet_blocks);
}

template <geom::CoordType C>
void FaceBvh<C>::build(const Complex<C> &k, const TessCache<C> &tess, uint32_t treelet_blocks, spatial::OwnerMap &map)
{
  build(k, tess, treelet_blocks);
  tl_.fill_map(map, k.faces.capacity());
}

template <geom::CoordType C> void FaceBvh<C>::build(const Complex<C> &k, uint32_t treelet_blocks)
{
  TessCache<C> own;
  own.build(k);
  build(k, own, treelet_blocks);
}

template <geom::CoordType C> void FaceBvh<C>::build(const Complex<C> &k, uint32_t treelet_blocks, spatial::OwnerMap &map)
{
  build(k, treelet_blocks);
  tl_.fill_map(map, k.faces.capacity());
}

template <geom::CoordType C>
BvhUpdate FaceBvh<C>::update(const Complex<C> &k, const TessCache<C> &tess, std::span<const uint32_t> faces,
                             spatial::OwnerMap &map, const BvhUpdateOptions &opt)
{
  BvhUpdate rep;
  if (!built_ || map.generation != tl_.generation() || !tess.current(k)) {
    rep.refused = true;
    return rep;
  }
  const spatial::Box before = tl_.bounds();
  const auto moved = [&] {
    const spatial::Box &now = tl_.bounds();
    if (now.empty() || before.empty()) {
      return now.empty() != before.empty();
    }
    for (int i = 0; i < 3; i++) {
      if (now.lo[i] != before.lo[i] || now.hi[i] != before.hi[i]) {
        return true;
      }
    }
    return false;
  };
  if (opt.global) {
    build(k, tess, treelet_blocks_, map);
    rep.full = true;
    rep.bounds_changed = moved();
    return rep;
  }
  util::Vector<uint32_t> fs;
  for (const uint32_t f : faces) {
    fs.append(f);
  }
  std::sort(fs.begin(), fs.end());
  int n = 0;
  for (int i = 0; i < fs.size(); i++) {
    if (n == 0 || fs[n - 1] != fs[i]) {
      fs[n++] = fs[i];
    }
  }
  fs.resize(n);
  const double live_faces = double(k.faces.live_count());
  stamps_ = tess_stamps(k); /* on this thread: version() writes mutable fields */
  util::Vector<util::Vector<Block>> parts;
  parts.resize(n);
  task::parallel_for_chunks(util::IndexRange(0, n), 64, [&](int, util::IndexRange r) {
    for (const int i : r) {
      const TessFace<C> e = tess.face(fs[i]);
      if (e.status != TessFaceStatus::Unbuilt) {
        append_blocks(fs[i], e.pts, e.tris, e.status != TessFaceStatus::NoTess, parts[i]);
      }
    }
  });
  util::Vector<typename Layout::Change> changes;
  for (int i = 0; i < n; i++) {
    changes.append({fs[i], std::span<const Block>(parts[i].data(), size_t(parts[i].size()))});
  }
  /* the threshold counts faces whose blocks changed: attribute writes are free */
  const double limit = opt.full_above * live_faces;
  const uint32_t max_changed = limit >= double(0xffffffffu) ? 0xffffffffu : uint32_t(limit);
  util::Vector<Block> old;
  uint32_t old_bad = 0;
  for (int i = 0; i < n; i++) { /* bad faces: the old blocks' out (read before the update moves them) */
    old.clear();
    tl_.owner_blocks(fs[i], map, old);
    for (const Block &b : old) {
      old_bad += b.bad();
    }
  }
  rep.treelets = tl_.update(std::span<const typename Layout::Change>(changes.data(), size_t(changes.size())), map,
                            treelet_blocks_, max_changed);
  if (rep.treelets.over) {
    build(k, tess, treelet_blocks_, map); /* recounts bad_ */
    rep.full = true;
    rep.bounds_changed = moved();
    return rep;
  }
  bad_ -= old_bad;
  for (int i = 0; i < n; i++) { /* and the new ones' in */
    for (const Block &b : parts[i]) {
      bad_ += b.bad();
    }
  }
  rep.bounds_changed = rep.treelets.bounds_changed;
  return rep;
}

template <geom::CoordType C> bool FaceBvh<C>::same_as(const FaceBvh &o) const
{
  return built_ == o.built_ && bad_ == o.bad_ && treelet_blocks_ == o.treelet_blocks_ && tl_.same_as(o.tl_);
}

template class FaceBvh<double>;
template class FaceBvh<float>;
template class FaceBvh<geom::Lattice>;

} // namespace ubertopo::topo
