/* The search for a few crossing faces of a new mesh (first_crossings.h). */

#include "ubertopo/topo/first_crossings.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

#include "litestl/util/task.h"
#include "ubertopo/topo/may_cross.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/topo/triangle_apart.h"
#include "ubertopo/topo/triangle_pair.h"
#include "ubertopo/topo/triangle_tree.h"

namespace ubertopo::topo {

namespace {

using litestl::task::parallel_for_chunks;
using litestl::util::IndexRange;
using vdetail::QuickTri;

/* Triangles searched for at once, and how many such parts run before the search
 * looks whether it is done. Neither depends on the number of threads. */
constexpr int kPart = 512, kRound = 32;
/* What a pair of triangles costs, in entries of the tree looked at (measured) */
constexpr uint64_t kQuickCost = 2, kExactCost = 200;

/** The triangles, and trees over them. One tree takes longer to build than all the rest, so a large mesh has several, built
 * at once: it is halved a few times across its widest side, as the top of a single tree would halve it. */
struct Mesh {
  static constexpr int kTreeOf = 4096, kTrees = 16;

  std::vector<QuickTri> tris; /* by face, ascending */
  std::vector<uint32_t> face;
  std::vector<TriangleTree::Box> boxes;
  std::vector<TriangleTree> trees; /* an entry's tri is the index in tris */
  std::vector<TriangleTree::Box> around;

  double middle(uint32_t t, int axis) const
  {
    return boxes[t].lo[axis] / 2 + boxes[t].hi[axis] / 2;
  }
  void build_trees()
  {
    std::vector<uint32_t> order(tris.size());
    std::iota(order.begin(), order.end(), 0u);
    std::vector<std::span<uint32_t>> parts{order};
    while (parts.size() < size_t(kTrees) && tris.size() / parts.size() > size_t(kTreeOf)) {
      std::vector<std::span<uint32_t>> halves(2 * parts.size());
      parallel_for_chunks(IndexRange(0, int(parts.size())), 1, [&](int p, IndexRange) {
        const std::span<uint32_t> s = parts[size_t(p)];
        halve(s);
        halves[size_t(2 * p)] = s.first(s.size() / 2);
        halves[size_t(2 * p) + 1] = s.subspan(s.size() / 2);
      });
      parts = std::move(halves);
    }
    trees.resize(parts.size());
    around.resize(parts.size());
    parallel_for_chunks(IndexRange(0, int(parts.size())), 1, [&](int p, IndexRange) {
      TriangleTree &tree = trees[size_t(p)];
      TriangleTree::Box all;
      for (int a = 0; a < 3; a++) {
        all.lo[a] = INFINITY;
        all.hi[a] = -INFINITY;
      }
      tree.reserve(parts[size_t(p)].size());
      for (const uint32_t t : parts[size_t(p)]) {
        tree.add(boxes[t], face[t], t);
        for (int a = 0; a < 3; a++) {
          all.lo[a] = std::min(all.lo[a], boxes[t].lo[a]);
          all.hi[a] = std::max(all.hi[a], boxes[t].hi[a]);
        }
      }
      tree.build();
      around[size_t(p)] = all;
    });
  }
  /** As TriangleTree::query, in all trees. */
  template <typename F> uint64_t query(const TriangleTree::Box &box, uint32_t except, F &&fn) const
  {
    uint64_t looked_at = 0;
    for (size_t p = 0; p < trees.size(); p++) {
      if (around[p].overlaps(box)) {
        looked_at += trees[p].query(box, except, fn);
      }
    }
    return looked_at;
  }

private:
  void halve(std::span<uint32_t> s) const
  {
    double wide = -1;
    int axis = 0;
    for (int a = 0; a < 3; a++) {
      double lo = INFINITY, hi = -INFINITY;
      for (const uint32_t t : s) {
        lo = std::min(lo, middle(t, a));
        hi = std::max(hi, middle(t, a));
      }
      if (hi - lo > wide) {
        wide = hi - lo;
        axis = a;
      }
    }
    std::nth_element(s.begin(), s.begin() + ptrdiff_t(s.size() / 2), s.end(), [&](uint32_t x, uint32_t y) {
      const double mx = middle(x, axis), my = middle(y, axis);
      return mx < my || (mx == my && x < y); /* the same halves with every library */
    });
  }
};

template <geom::CoordType C> void gather(const Complex<C> &k, Mesh &m, std::vector<uint32_t> &left_out)
{
  TessCache<C> tess;
  tess.build(k);
  std::vector<uint32_t> faces, first; /* and each one's first triangle */
  uint32_t n = 0;
  k.faces.for_each_live([&](uint32_t f) {
    const uint32_t tris = tess.slot(f).tris;
    if (tris == 0) {
      left_out.push_back(f);
      return;
    }
    faces.push_back(f);
    first.push_back(n);
    n += tris;
  });
  m.tris.resize(n);
  m.face.resize(n);
  m.boxes.resize(n);
  parallel_for_chunks(IndexRange(0, int(faces.size())), kPart, [&](int, IndexRange r) {
    for (const int i : r) {
      const TessFace<C> e = tess.face(faces[size_t(i)]);
      uint32_t at = first[size_t(i)];
      for (const geom::Triangle &x : e.tris) {
        QuickTri &t = m.tris[at];
        TriangleTree::Box &b = m.boxes[at];
        for (int j = 0; j < 3; j++) {
          const CoedgeRef c(e.coedges[x[j]]), d(e.coedges[x[(j + 1) % 3]]);
          const auto p = geom::to_double3<C>(e.pts[x[j]]);
          for (int a = 0; a < 3; a++) {
            t.p[j][a] = p[a];
            b.lo[a] = j ? std::min(b.lo[a], p[a]) : p[a];
            b.hi[a] = j ? std::max(b.hi[a], p[a]) : p[a];
          }
          t.v[j] = k.start_vert(c).i;
          t.side[j] = k.next(c) == d ? k.edge_of(c).i : k.next(d) == c ? k.edge_of(d).i : NONE;
        }
        t.set_normal();
        m.face[at++] = faces[size_t(i)];
      }
    }
  });
  m.build_trees();
}

/** The faces at the edges in @p tied, as (face, edge), sorted. */
template <geom::CoordType C>
std::vector<std::pair<uint32_t, uint32_t>> faces_at(const Complex<C> &k, std::span<const uint32_t> tied)
{
  std::vector<std::pair<uint32_t, uint32_t>> out;
  for (const uint32_t e : tied) {
    k.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { out.push_back({k.face_of(c).i, e}); });
  }
  std::sort(out.begin(), out.end());
  return out;
}

/** What one part of the triangles found. */
struct Part {
  std::vector<std::pair<uint32_t, uint32_t>> pairs;
  uint64_t spent = 0, tested = 0, exact = 0;
  uint32_t searched = 0;
  bool gave_up = false;
};

} // namespace

template <geom::CoordType C> void first_crossings(const Complex<C> &k, FirstCrossings &out)
{
  Mesh m;
  gather<C>(k, m, out.left_out);
  out.triangles = uint32_t(m.tris.size());
  const uint64_t effort = out.effort ? out.effort : crossing_effort(out.triangles);
  const auto at_tie = faces_at<C>(k, out.tied);
  const auto tied = [&](uint32_t f, uint32_t g) {
    for (auto i = std::lower_bound(at_tie.begin(), at_tie.end(), std::pair(f, 0u)); i != at_tie.end() && i->first == f; ++i) {
      if (std::binary_search(at_tie.begin(), at_tie.end(), std::pair(g, i->second))) {
        return true;
      }
    }
    return false;
  };

  const auto search = [&](IndexRange range, uint64_t share, Part &part) {
    Skeleton<C> sk(k); /* without curved edges it holds nothing */
    std::vector<uint32_t> met; /* the faces that this one crosses, also tied ones */
    uint32_t last = NONE;
    for (const int i : range) {
      const uint32_t f = m.face[size_t(i)];
      if (f != last) {
        met.clear();
        last = f;
      }
      const QuickTri &a = m.tris[size_t(i)];
      const auto done = [&] { return part.pairs.size() > out.most || part.spent > share; };
      part.searched++;
      part.spent += m.query(m.boxes[size_t(i)], f, [&](uint32_t g, uint32_t j) {
        if (g < f || done() || std::find(met.begin(), met.end(), g) != met.end()) {
          return; /* from the other side it is the same */
        }
        const QuickTri &b = m.tris[j];
        part.tested++;
        part.spent += kQuickCost;
        if (vdetail::surely_apart(a, b)) {
          return;
        }
        part.exact++;
        part.spent += kExactCost;
        if (vdetail::triangles_cross<C>(k, sk, f, {a.v[0], a.v[1], a.v[2]}, g, {b.v[0], b.v[1], b.v[2]})) {
          met.push_back(g);
          if (!tied(f, g)) {
            part.pairs.push_back({f, g});
          }
        }
      });
      if (done()) {
        part.gave_up = part.pairs.size() <= out.most;
        return;
      }
    }
  };

  const int n = int(m.tris.size());
  for (int from = 0; from < n && !out.more; from += kPart * kRound) {
    if (out.spent >= effort) {
      out.gave_up = true;
      break;
    }
    const int size = std::min(n - from, kPart * kRound), count = (size + kPart - 1) / kPart;
    Part parts[kRound];
    const uint64_t share = (effort - out.spent) / uint64_t(count);
    parallel_for_chunks(IndexRange(from, size), kPart,
                        [&](int p, IndexRange r) { search(r, share, parts[p]); });
    for (int p = 0; p < count; p++) {
      const Part &x = parts[p];
      out.spent += x.spent;
      out.searched += x.searched;
      out.tested += x.tested;
      out.exact += x.exact;
      out.gave_up = out.gave_up || x.gave_up;
      for (const auto &[f, g] : x.pairs) {
        /* a face's triangles can be in several parts */
        const auto same = [&, f = f, g = g](const FirstCrossings::Pair &q) { return q.face == f && q.other == g; };
        if (std::any_of(out.pairs.begin(), out.pairs.end(), same)) {
          continue;
        }
        if (out.pairs.size() == out.most) {
          out.more = true;
          break;
        }
        out.pairs.push_back({f, g, crossing_note<C>(k, FaceRef(f), FaceRef(g))});
      }
    }
  }
}

template void first_crossings<double>(const Complex<double> &, FirstCrossings &);
template void first_crossings<float>(const Complex<float> &, FirstCrossings &);
template void first_crossings<geom::Lattice>(const Complex<geom::Lattice> &, FirstCrossings &);

} // namespace ubertopo::topo
