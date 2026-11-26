/* FaceBvh::build (plan 2026-11-24-bvh W5): T(f) of every live face in
 * parallel chunks of faces, paired into blocks, then the tree over the
 * blocks' boxes. */

#include "ubertopo/topo/face_bvh.h"

#include <cstring>

#include "litestl/util/map.h"
#include "litestl/util/task.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/face_tess.h"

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

/* Face f's blocks: T(f)'s triangles paired greedily in their order, each with
 * the first later unpaired one across one of its edges (in edge order). */
template <geom::CoordType C>
void face_blocks(uint32_t f, const FaceTess<C> &tess, bool ok, util::Vector<spatial::Block<BlockScalar<C>>> &out)
{
  using Block = spatial::Block<BlockScalar<C>>;
  if (!ok) {
    /* a bad block: the box of the face's points */
    const auto &pts = tess.points().pts;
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
  const auto tris = tess.triangles();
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
        set_point<C>(b, i, tess.points().pts[a[i]]);
      }
      set_point<C>(b, 3, tess.points().pts[a[2]]);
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
        set_point<C>(b, i, tess.points().pts[at[i]]);
      }
    }
    out.append(b);
  }
}

} // namespace

template <geom::CoordType C> void FaceBvh<C>::build(const Complex<C> &k)
{
  *this = FaceBvh();
  stamps_ = bvh_stamps(k); /* first, on this thread: version() writes mutable fields */
  built_ = true;
  Skeleton<C> sk(k);
  sk.warm(); /* then threads only read it */
  const int F = int(k.faces.capacity());
  const int nchunks = (F + kFaceChunk - 1) / kFaceChunk;
  util::Vector<util::Vector<Block>> parts;
  util::Vector<uint32_t> bad;
  parts.resize(nchunks);
  bad.resize(nchunks);
  task::parallel_for_chunks(util::IndexRange(0, F), kFaceChunk, [&](int ci, util::IndexRange r) {
    FaceTess<C> tess;
    bad[ci] = 0;
    for (const int f : r) {
      if (!k.faces.live(uint32_t(f))) {
        continue;
      }
      const bool ok = tess.build(k, FaceRef(uint32_t(f)), sk);
      bad[ci] += !ok;
      face_blocks<C>(uint32_t(f), tess, ok, parts[ci]);
    }
  });
  util::Vector<Block> all;
  for (int c = 0; c < nchunks; c++) {
    bad_ += bad[c];
    for (const Block &b : parts[c]) {
      all.append(b);
    }
  }
  util::Vector<spatial::Box> boxes;
  boxes.resize(all.size());
  task::parallel_for_chunks(util::IndexRange(0, all.size()), 4096, [&](int, util::IndexRange r) {
    for (const int i : r) {
      boxes[i] = all[i].box();
    }
  });
  tree_.build(std::span<const spatial::Box>(boxes.data(), size_t(boxes.size())));
  count_ = uint32_t(all.size());
  blocks_ = util::RcBuffer<spatial::Aligned<Block, Block::kAlign>>::make(count_);
  const auto order = tree_.order();
  task::parallel_for_chunks(util::IndexRange(0, int(count_)), 4096, [&](int, util::IndexRange r) {
    for (const int i : r) {
      blocks_.data()[i].v = all[int(order[size_t(i)])];
    }
  });
}

template <geom::CoordType C> bool FaceBvh<C>::same_as(const FaceBvh &o) const
{
  return built_ == o.built_ && count_ == o.count_ && bad_ == o.bad_ && tree_.same_as(o.tree_) &&
         (count_ == 0 || std::memcmp(blocks_.data(), o.blocks_.data(), size_t(count_) * sizeof(Block)) == 0);
}

template class FaceBvh<double>;
template class FaceBvh<float>;
template class FaceBvh<geom::Lattice>;

} // namespace ubertopo::topo
