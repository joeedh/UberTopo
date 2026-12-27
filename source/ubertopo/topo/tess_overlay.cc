/* TessOverlay and its Lawson flips (tess_overlay.h). Faces flip in parallel
 * over fixed chunks into per-chunk staging; the changed faces are then
 * cloned and written in row order on the calling thread, so the overlay
 * doesn't depend on the number of threads. */

#include "ubertopo/topo/tess_overlay.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "litestl/util/set.h"
#include "litestl/util/task.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/flat_enough.h"

namespace ubertopo::topo {

namespace util = litestl::util;
namespace task = litestl::task;
using litestl::math::double3;

namespace {

/* the dot product and the cross product's length of a - o and b - o */
void angle_parts(const double3 &a, const double3 &b, const double3 &o, double &dot, double &cross)
{
  const double ux = a[0] - o[0], uy = a[1] - o[1], uz = a[2] - o[2];
  const double vx = b[0] - o[0], vy = b[1] - o[1], vz = b[2] - o[2];
  dot = ux * vx + uy * vy + uz * vz;
  const double cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
  cross = std::sqrt(cx * cx + cy * cy + cz * cz);
}

} // namespace

bool delaunay_fails(const double3 &p, const double3 &q, const double3 &r, const double3 &s, double eps)
{
  double dr, cr, ds, cs;
  angle_parts(p, q, r, dr, cr);
  angle_parts(p, q, s, ds, cs);
  if (!(cr > 0.0) || !(cs > 0.0)) {
    /* an angle of 0 (dot > 0) or pi (dot < 0): the sum exceeds pi when one
     * angle is pi and the other isn't 0 */
    const bool pi_r = !(cr > 0.0) && dr < 0.0, pi_s = !(cs > 0.0) && ds < 0.0;
    const bool zero_r = !(cr > 0.0) && dr > 0.0, zero_s = !(cs > 0.0) && ds > 0.0;
    return (pi_r && !zero_s) || (pi_s && !zero_r);
  }
  const double a = dr / cr, b = ds / cs;
  return a + b < -eps * (std::fabs(a) + std::fabs(b));
}

namespace {

/* faces per chunk of the parallel pass: fixed, so the staging doesn't depend
 * on the number of threads */
constexpr int kFlipChunk = 32;

inline uint64_t pair_key(uint32_t a, uint32_t b)
{
  return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a;
}

struct HalfEdgeRec {
  uint64_t key;
  uint32_t he;
  bool operator<(const HalfEdgeRec &o) const
  {
    return key != o.key ? key < o.key : he < o.he;
  }
};

struct QItem {
  uint64_t rank_key;   /* (min rank, max rank): the order */
  uint64_t corner_key; /* (min corner, max corner): the edge */
};

/* per-chunk scratch, reused face after face */
struct Work {
  util::Vector<double3> pos;
  util::Vector<ident::PersistentId> ids;
  util::Vector<uint32_t> order, rank;
  util::Vector<geom::Triangle> tris;
  util::Vector<uint32_t> opp;
  util::Vector<HalfEdgeRec> recs;
  util::Vector<QItem> heap;
  util::Map<uint64_t, uint32_t> he_of; /* interior edge (corner pair) -> one of its half-edges */
  util::Set<uint64_t> queued;
};

/* a face's result, before it is placed */
struct Staged {
  FaceFlips ff;
  uint32_t at = 0; /* first triangle in the chunk's blob, if changed */
  uint8_t ok = 0, projected = 0, tested = 0, changed = 0;
};

template <geom::CoordType C> class FaceFlipper {
public:
  FaceFlipper(const Complex<C> &k, const FlipOptions &opt, Work &w) : k_(k), opt_(opt), w_(w) {}

  /* flips one Ok face, entry @p e, into w_.tris; fills @p st */
  void run(uint32_t f, const TessFace<C> &e, util::Vector<geom::Triangle> &blob, Staged &st)
  {
    st.ff.face = f;
    const int stored = k_.face_proj_axis(FaceRef(f));
    if (stored >= 0 && !flat_enough(f, e)) {
      st.projected = 1;
      return;
    }
    const uint32_t n = uint32_t(e.pts.size()), T = uint32_t(e.tris.size());
    const uint32_t boundary = e.loop_end();
    if (3 * T <= boundary) {
      return; /* no interior edge */
    }
    const int axis = stored >= 0 ? stored : planar_tess_axis<C>(e.view());
    if (axis < 0) {
      return; /* an Ok face always has one */
    }
    st.tested = 1;
    st.ff.interior_edges = (3 * T - boundary) / 2;
    ranks(e, n);
    w_.pos.resize(n);
    for (uint32_t i = 0; i < n; i++) {
      w_.pos[int(i)] = geom::to_double3<C>(e.pts[i]);
    }
    w_.tris.resize(T);
    for (uint32_t t = 0; t < T; t++) {
      w_.tris[int(t)] = e.tris[t];
    }
    twins(T);

    /* the queue: every interior edge, smallest rank key first */
    w_.heap.clear();
    w_.queued.clear();
    for (uint32_t h = 0; h < 3 * T; h++) {
      if (w_.opp[int(h)] != NONE && h < w_.opp[int(h)]) {
        push(corner(h), corner(next(h)));
      }
    }
    const uint64_t cap = uint64_t(std::max(opt_.flips_per_edge, 0)) * st.ff.interior_edges;
    uint64_t flips = 0;
    const auto greater = [](const QItem &a, const QItem &b) { return a.rank_key > b.rank_key; };
    while (w_.heap.size()) {
      std::pop_heap(w_.heap.data(), w_.heap.data() + w_.heap.size(), greater);
      const QItem it = w_.heap.pop_back();
      w_.queued.remove(it.corner_key);
      const uint32_t *hp = w_.he_of.lookup_ptr(it.corner_key);
      if (!hp) {
        continue; /* flipped away since it was queued */
      }
      const uint32_t h = *hp, o = w_.opp[int(h)];
      const uint32_t p = corner(h), q = corner(next(h)), r = corner(prev(h)), s = corner(prev(o));
      if (!delaunay_fails(w_.pos[int(p)], w_.pos[int(q)], w_.pos[int(r)], w_.pos[int(s)], opt_.eps)) {
        continue;
      }
      const int o1 = geom::orient2d_proj<C>(e.pts[r], e.pts[s], e.pts[p], axis);
      const int o2 = geom::orient2d_proj<C>(e.pts[r], e.pts[s], e.pts[q], axis);
      if (o1 == 0 || o2 == 0 || o1 == o2) {
        continue; /* not strictly convex */
      }
      if (flips >= cap) {
        st.ff.capped = 1;
        break;
      }
      flip(h, o, p, q, r, s);
      flips++;
    }
    st.ff.flips = uint32_t(flips);

    /* what still fails, each interior edge once */
    for (uint32_t h = 0; h < 3 * T; h++) {
      const uint32_t o = w_.opp[int(h)];
      if (o != NONE && h < o) {
        st.ff.nondelaunay += delaunay_fails(w_.pos[int(corner(h))], w_.pos[int(corner(next(h)))],
                                            w_.pos[int(corner(prev(h)))], w_.pos[int(corner(prev(o)))], opt_.eps);
      }
    }
    if (flips && memcmp(w_.tris.data(), e.tris.data(), T * sizeof(geom::Triangle)) != 0) {
      st.changed = 1;
      st.at = uint32_t(blob.size());
      for (const geom::Triangle &t : w_.tris) {
        blob.append(t);
      }
    }
  }

private:
  /* a projected face that is flat except for rounding (flat_enough.h) */
  bool flat_enough(uint32_t f, const TessFace<C> &e) const
  {
    return kFlatTolerance<C> && k_.faces.template get<".f.surface">()[f].none() && face_flatness<C>(e.view()).flat();
  }
  static uint32_t next(uint32_t h)
  {
    return h - h % 3 + (h % 3 + 1) % 3;
  }
  static uint32_t prev(uint32_t h)
  {
    return h - h % 3 + (h % 3 + 2) % 3;
  }
  uint32_t corner(uint32_t h) const
  {
    return w_.tris[int(h / 3)][h % 3];
  }
  uint64_t rank_key(uint32_t a, uint32_t b) const
  {
    return pair_key(w_.rank[int(a)], w_.rank[int(b)]);
  }

  /* each corner's place among the face's corners sorted by their vertices'
   * persistent IDs, ties (none on an Ok face) by corner index */
  void ranks(const TessFace<C> &e, uint32_t n)
  {
    w_.ids.resize(n);
    w_.order.resize(n);
    w_.rank.resize(n);
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t c = e.coedges[i];
      w_.ids[int(i)] = c == NONE ? ident::PersistentId{} : k_.vert_id(k_.start_vert(CoedgeRef(c)));
      w_.order[int(i)] = i;
    }
    std::sort(w_.order.data(), w_.order.data() + w_.order.size(), [&](uint32_t a, uint32_t b) {
      const auto c = w_.ids[int(a)] <=> w_.ids[int(b)];
      return c != 0 ? c < 0 : a < b;
    });
    for (uint32_t i = 0; i < n; i++) {
      w_.rank[int(w_.order[int(i)])] = i;
    }
  }

  /* twin half-edges by sorting the directed edges by their corner pairs;
   * the interior edges into he_of */
  void twins(uint32_t T)
  {
    w_.recs.clear();
    for (uint32_t h = 0; h < 3 * T; h++) {
      w_.recs.append(HalfEdgeRec{pair_key(corner(h), corner(next(h))), h});
    }
    std::sort(w_.recs.data(), w_.recs.data() + w_.recs.size());
    w_.opp.resize(3 * T);
    for (uint32_t h = 0; h < 3 * T; h++) {
      w_.opp[int(h)] = NONE;
    }
    w_.he_of.clear();
    for (int i = 0; i + 1 < w_.recs.size(); i++) {
      if (w_.recs[i].key == w_.recs[i + 1].key) {
        const uint32_t a = w_.recs[i].he, b = w_.recs[i + 1].he;
        w_.opp[int(a)] = b;
        w_.opp[int(b)] = a;
        w_.he_of.add_overwrite(w_.recs[i].key, a);
        i++;
      }
    }
  }

  void push(uint32_t a, uint32_t b)
  {
    const uint64_t ck = pair_key(a, b);
    if (!w_.queued.add(ck)) {
      return; /* already queued */
    }
    w_.heap.append(QItem{rank_key(a, b), ck});
    std::push_heap(w_.heap.data(), w_.heap.data() + w_.heap.size(),
                   [](const QItem &x, const QItem &y) { return x.rank_key > y.rank_key; });
  }

  void link(uint32_t a, uint32_t b)
  {
    w_.opp[int(a)] = b;
    if (b != NONE) {
      w_.opp[int(b)] = a;
    }
  }

  /* edge p -> q (half-edge h, triangle p q r) and q -> p (o, triangle q p s)
   * become r - s: the quad p s q r is split into s r p and r s q, which wind
   * the same way */
  void flip(uint32_t h, uint32_t o, uint32_t p, uint32_t q, uint32_t r, uint32_t s)
  {
    const uint32_t a = w_.opp[int(next(h))], b = w_.opp[int(prev(h))]; /* q -> r, r -> p */
    const uint32_t c = w_.opp[int(next(o))], d = w_.opp[int(prev(o))]; /* p -> s, s -> q */
    const uint32_t t1 = h / 3, i = h % 3, t2 = o / 3, j = o % 3;
    w_.tris[int(t1)][i] = s;
    w_.tris[int(t1)][(i + 1) % 3] = r;
    w_.tris[int(t1)][(i + 2) % 3] = p;
    w_.tris[int(t2)][j] = r;
    w_.tris[int(t2)][(j + 1) % 3] = s;
    w_.tris[int(t2)][(j + 2) % 3] = q;
    const uint32_t h_sr = h, h_rp = next(h), h_ps = prev(h);
    const uint32_t h_rs = o, h_sq = next(o), h_qr = prev(o);
    link(h_sr, h_rs);
    link(h_rp, b);
    link(h_ps, c);
    link(h_sq, d);
    link(h_qr, a);
    w_.he_of.remove(pair_key(p, q));
    w_.he_of.add_overwrite(pair_key(r, s), h_sr);
    const uint32_t outer[4][3] = {{q, r, h_qr}, {r, p, h_rp}, {p, s, h_ps}, {s, q, h_sq}};
    for (const auto &e : outer) {
      if (w_.opp[int(e[2])] != NONE) {
        w_.he_of.add_overwrite(pair_key(e[0], e[1]), e[2]);
        push(e[0], e[1]);
      }
    }
  }

  const Complex<C> &k_;
  const FlipOptions &opt_;
  Work &w_;
};

} // namespace

template <geom::CoordType C> void TessOverlay<C>::reset(const TessCache<C> &base)
{
  base_ = base;
  clone_.clear();
  tris_.clear();
}

template <geom::CoordType C> std::span<const geom::Triangle> TessOverlay<C>::triangles(uint32_t f) const
{
  if (const uint32_t *at = clone_.lookup_ptr(f)) {
    return {tris_.data() + *at, base_.slot(f).tris};
  }
  return base_.triangles(f);
}

template <geom::CoordType C> TessFace<C> TessOverlay<C>::face(uint32_t f) const
{
  TessFace<C> e = base_.face(f);
  if (const uint32_t *at = clone_.lookup_ptr(f)) {
    e.tris = std::span<const geom::Triangle>(tris_.data() + *at, e.tris.size());
  }
  return e;
}

template <geom::CoordType C> void TessOverlay<C>::cloned_faces(util::Vector<uint32_t> &out) const
{
  out.clear();
  for (const uint32_t f : clone_.keys()) {
    out.append(f);
  }
  std::sort(out.data(), out.data() + out.size());
}

template <geom::CoordType C> std::span<geom::Triangle> TessOverlay<C>::write(uint32_t f)
{
  const TessSlot s = base_.slot(f);
  if (s.page == NONE) {
    return {};
  }
  if (const uint32_t *at = clone_.lookup_ptr(f)) {
    return {tris_.data() + *at, s.tris};
  }
  const uint32_t at = uint32_t(tris_.size());
  for (const geom::Triangle &t : base_.triangles(f)) {
    tris_.append(t);
  }
  clone_.add(f, at);
  return {tris_.data() + at, s.tris};
}

template <geom::CoordType C>
FlipReport TessOverlay<C>::flip(const Complex<C> &k, std::span<const uint32_t> faces, const FlipOptions &opt)
{
  FlipReport rep;
  if (!base_.current(k)) {
    rep.code = FlipCode::Stale;
    return rep;
  }
  util::Vector<uint32_t> rows;
  if (faces.empty()) {
    for (uint32_t f = 0; f < base_.rows(); f++) {
      rows.append(f);
    }
  }
  else {
    for (const uint32_t f : faces) {
      rows.append(f);
    }
    std::sort(rows.data(), rows.data() + rows.size());
    rows.resize(int(std::unique(rows.data(), rows.data() + rows.size()) - rows.data()));
  }
  {
    int m = 0;
    for (int i = 0; i < rows.size(); i++) {
      if (base_.status(rows[i]) == TessFaceStatus::Ok) {
        rows[m++] = rows[i];
      }
    }
    rows.resize(m);
  }
  const int n = rows.size();
  rep.faces_ok = uint32_t(n);
  util::Vector<util::Vector<geom::Triangle>> blobs;
  util::Vector<Staged> staged;
  blobs.resize((n + kFlipChunk - 1) / kFlipChunk);
  staged.resize(n);
  task::parallel_for_chunks(util::IndexRange(0, n), kFlipChunk, [&](int ci, util::IndexRange r) {
    Work w;
    FaceFlipper<C> ff(k, opt, w);
    for (const int i : r) {
      const uint32_t f = rows[i];
      ff.run(f, face(f), blobs[ci], staged[i]);
    }
  });
  /* in row order, on this thread */
  for (int i = 0; i < n; i++) {
    const Staged &st = staged[i];
    rep.faces_projected += st.projected;
    if (!st.tested) {
      continue;
    }
    rep.faces_tested++;
    rep.interior_edges += st.ff.interior_edges;
    rep.flips += st.ff.flips;
    rep.nondelaunay += st.ff.nondelaunay;
    rep.faces_capped += st.ff.capped;
    rep.max_face_flips = std::max(rep.max_face_flips, st.ff.flips);
    if (st.ff.flips || st.ff.capped || st.ff.nondelaunay) {
      rep.faces.append(st.ff);
    }
    if (st.changed) {
      rep.faces_flipped++;
      const std::span<geom::Triangle> dst = write(st.ff.face);
      const geom::Triangle *src = blobs[i / kFlipChunk].data() + st.at;
      for (size_t t = 0; t < dst.size(); t++) {
        dst[t] = src[t];
      }
    }
  }
  return rep;
}

template <geom::CoordType C> bool TessOverlay<C>::same_as(const TessOverlay &o) const
{
  if (!base_.same_entries(o.base_) || clone_.size() != o.clone_.size()) {
    return false;
  }
  for (const uint32_t f : clone_.keys()) {
    if (!o.cloned(f)) {
      return false;
    }
    const auto a = triangles(f), b = o.triangles(f);
    if (a.size() != b.size() || memcmp(a.data(), b.data(), a.size() * sizeof(geom::Triangle)) != 0) {
      return false;
    }
  }
  return true;
}

template class TessOverlay<double>;
template class TessOverlay<float>;
template class TessOverlay<geom::Lattice>;

} // namespace ubertopo::topo
