/* TessCache::refresh (plan 2026-12-02-uv-generation §4.3 "Changes without an
 * editor", W1b): finding the changed faces of a complex that has no row marks,
 * by per-face keys, and keeping each curved edge's flattening between calls.
 *
 * Also the parallel warm-up that build() and refresh share: the curved edges
 * of the live faces flattened in parallel (flattening is what a build costs:
 * 1.49 s of 1.5 s on the daylit road), then given to a Skeleton in a fixed
 * order, so the result doesn't depend on the number of threads. */

#include <algorithm>
#include <cstring>

#include "litestl/util/alloc.h"
#include "litestl/util/map.h"
#include "litestl/util/task.h"
#include "ubertopo/topo/edge_points.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

namespace util = litestl::util;
namespace task = litestl::task;

template <geom::CoordType C> struct TessKeys {
  using Point = geom::Point<C>;

  /** One edge row's flattening, kept while its key (curve ref, .e.range,
   * and for a curved edge its end positions) is unchanged. */
  struct Edge {
    litestl::attr::PoolRef curve;
    double range[2] = {0, 0};
    Point ends[2];
    uint64_t gen = 0;   /* new each time the key changes; 0: a dead row */
    bool flat = false;  /* pts and failed hold the flattening under this key */
    bool failed = false;
    util::Vector<Point> pts;
  };

  enum State : uint8_t {
    kUnknown, /* no key: the row is triangulated again */
    kDead,
    kLive,
    kBroken, /* live, but its loop walk fails */
  };
  /** One face row's key; its per-corner and per-loop parts are runs in Set's
   * arrays. */
  struct Face {
    litestl::attr::PoolRef surface;
    uint32_t corner0 = 0, corners = 0, off0 = 0, offs = 0;
    int32_t axis = -1;
    uint8_t state = kUnknown;
  };
  /** Every face row's key, in row order. */
  struct Set {
    util::Vector<Face> faces;
    util::Vector<Point> pts;       /* the loops' stored points (FacePoints::gather) */
    util::Vector<uint32_t> coedges; /* per corner: its coedge row */
    util::Vector<uint32_t> les;     /* per corner: edge row << 1 | sense */
    util::Vector<uint64_t> gens;    /* per corner: its edge's Edge::gen */
    util::Vector<uint32_t> offs;    /* the loop offsets */
    void clear()
    {
      faces.clear();
      pts.clear();
      coedges.clear();
      les.clear();
      gens.clear();
      offs.clear();
    }
  };

  util::Vector<Edge> edges; /* by edge row */
  uint64_t next_gen = 0;
  Set cur, next; /* the keys as of the last refresh, and those being taken */
  /** update()'s keys of the rows it last wrote, each a Set of one face (W1c):
   * a row given again whose key is unchanged isn't triangulated again. The
   * editor's marks name more faces than change (a vertex move writes its
   * edges' and coedges' other columns too). Refresh forgets the rows it
   * writes; past kMaxRowKeys they are all dropped, which only costs work.
   * The map gives a row's place in a list, not its Set: a map keeps its first
   * slots inline, which for Sets is 34 KiB even when empty. */
  class RowKeys {
  public:
    size_t size() const
    {
      return at_.size();
    }
    const Set *find(uint32_t row) const
    {
      const uint32_t *i = at_.lookup_ptr(row);
      return i ? &sets_[int(*i)] : nullptr;
    }
    /** Room for @p n more rows: exactly, if there are none yet. */
    void reserve(size_t n)
    {
      at_.reserve(at_.size() + n);
      if (sets_.size() == 0) {
        sets_.reserve_exact(n);
      }
      else if (n > free_.size()) {
        sets_.ensure_capacity(sets_.size() + n - free_.size());
      }
    }
    void put(uint32_t row, Set &&s)
    {
      if (const uint32_t *had = at_.lookup_ptr(row)) {
        sets_[int(*had)] = std::move(s);
        return;
      }
      uint32_t i = uint32_t(sets_.size());
      if (free_.size()) { /* a place a removed row left */
        i = free_[int(free_.size()) - 1];
        free_.resize(free_.size() - 1);
        sets_[int(i)] = std::move(s);
      }
      else {
        sets_.append(std::move(s));
      }
      at_.add_overwrite(row, i);
    }
    void remove(uint32_t row)
    {
      uint32_t i = 0;
      if (!at_.remove(row, &i)) {
        return;
      }
      if (at_.size() == 0) { /* the last one: every place is free */
        clear();
        return;
      }
      sets_[int(i)] = Set(); /* frees its arrays */
      free_.append(i);
    }
    void clear()
    {
      *this = RowKeys();
    }

  private:
    util::Map<uint32_t, uint32_t> at_; /* row -> index into sets_ */
    util::Vector<Set> sets_;
    util::Vector<uint32_t> free_; /* places in sets_ not in use */
  };
  RowKeys row_keys;
  static constexpr size_t kMaxRowKeys = size_t(1) << 16;
  bool valid = false; /* cur, the stamps and versions were taken by a refresh */
  TessStamps stamps{};
  uint64_t ref_version = 0, tol_version = 0;

  /** Makes room for @p E edge rows: exactly that many at first, then as a
   * vector grows, so that adding edges one at a time stays cheap. */
  void size_edges(uint32_t E)
  {
    if (edges.size() == 0) {
      edges.reserve_exact(E);
    }
    if (edges.size() < size_t(E)) {
      edges.resize(E);
    }
  }
  /** Brings every edge row's key up to @p k: a changed key gets a new gen
   * and loses its flattening. */
  void key_edges(const Complex<C> &k)
  {
    const uint32_t E = k.edges.capacity();
    size_edges(E);
    edges.resize(E); /* fewer, if rows were given up */
    for (uint32_t e = 0; e < E; e++) {
      key_edge(k, e);
    }
  }
  /** Brings edge row @p e's key up to @p k (edges sized to the capacity). */
  void key_edge(const Complex<C> &k, uint32_t e)
  {
    Edge &en = edges[int(e)];
    if (!k.edges.live(e)) {
      if (en.gen != 0) {
        en = Edge();
      }
      return;
    }
    const litestl::attr::PoolRef cr = k.edges.template get<".e.curve">()[e];
    const auto rg = k.edges.template get<".e.range">()[e];
    const double range[2] = {rg[0], rg[1]};
    bool same = en.gen != 0 && en.curve == cr && memcmp(en.range, range, sizeof(range)) == 0;
    Point ends[2];
    if (!cr.none()) {
      const auto vs = k.edge_verts(EdgeRef(e));
      ends[0] = k.pos(vs[0]);
      ends[1] = k.pos(vs[1]);
      same = same && memcmp(static_cast<const void *>(en.ends), static_cast<const void *>(ends), sizeof(ends)) == 0;
    }
    if (same) {
      return;
    }
    en.curve = cr;
    en.range[0] = range[0];
    en.range[1] = range[1];
    if (!cr.none()) {
      en.ends[0] = ends[0];
      en.ends[1] = ends[1];
    }
    en.gen = ++next_gen;
    en.flat = false;
    en.failed = false;
    en.pts.clear();
  }

  /** Appends row @p f's key to @p out (key_edges first: it reads the gens). */
  void key_face(const Complex<C> &k, uint32_t f, FacePoints<C> &fp, Set &out) const
  {
    Face fk;
    if (!k.faces.live(f)) {
      fk.state = kDead;
      out.faces.append(fk);
      return;
    }
    const bool walked = fp.gather(k, FaceRef(f)); /* stored points only: nothing is flattened for the key */
    fk.state = walked ? kLive : kBroken;
    fk.surface = k.faces.template get<".f.surface">()[f];
    fk.axis = k.face_proj_axis(FaceRef(f));
    fk.corner0 = uint32_t(out.pts.size());
    fk.corners = uint32_t(fp.pts.size());
    fk.off0 = uint32_t(out.offs.size());
    fk.offs = uint32_t(fp.off.size());
    for (int i = 0; i < fp.pts.size(); i++) {
      const CoedgeRef c(fp.owner[i]);
      const uint32_t ed = k.edge_of(c).i;
      out.pts.append(fp.pts[i]);
      out.coedges.append(c.i);
      out.les.append(ed << 1 | uint32_t(k.sense(c)));
      out.gens.append(ed < uint32_t(edges.size()) ? edges[int(ed)].gen : 0);
    }
    for (const uint32_t o : fp.off) {
      out.offs.append(o);
    }
    out.faces.append(fk);
  }

  /** True if row @p f's key in @p a (cur) equals its key in @p b (next). */
  static bool same_key(const Set &a, const Set &b, uint32_t f)
  {
    if (f >= uint32_t(a.faces.size())) {
      return false;
    }
    return same_run(a, f, b, f);
  }
  /** Row @p ib of @p b as a Set of its own. */
  static Set one(const Set &b, uint32_t ib)
  {
    Set o;
    Face y = b.faces[int(ib)];
    for (uint32_t i = 0; i < y.corners; i++) {
      o.pts.append(b.pts[int(y.corner0 + i)]);
      o.coedges.append(b.coedges[int(y.corner0 + i)]);
      o.les.append(b.les[int(y.corner0 + i)]);
      o.gens.append(b.gens[int(y.corner0 + i)]);
    }
    for (uint32_t i = 0; i < y.offs; i++) {
      o.offs.append(b.offs[int(y.off0 + i)]);
    }
    y.corner0 = y.off0 = 0;
    o.faces.append(y);
    return o;
  }
  /** True if key @p ia of @p a equals key @p ib of @p b. */
  static bool same_run(const Set &a, uint32_t ia, const Set &b, uint32_t ib)
  {
    const Face &x = a.faces[int(ia)], &y = b.faces[int(ib)];
    if (x.state == kUnknown || x.state != y.state) {
      return false;
    }
    if (x.state == kDead) {
      return true;
    }
    const auto eq = [](const auto &va, uint32_t ia, const auto &vb, uint32_t ib, uint32_t n) {
      return n == 0 || memcmp(static_cast<const void *>(va.data() + ia), static_cast<const void *>(vb.data() + ib),
                              n * sizeof(va[0])) == 0;
    };
    return x.surface == y.surface && x.axis == y.axis && x.corners == y.corners && x.offs == y.offs &&
           eq(a.pts, x.corner0, b.pts, y.corner0, x.corners) && eq(a.coedges, x.corner0, b.coedges, y.corner0, x.corners) &&
           eq(a.les, x.corner0, b.les, y.corner0, x.corners) && eq(a.gens, x.corner0, b.gens, y.corner0, x.corners) &&
           eq(a.offs, x.off0, b.offs, y.off0, x.offs);
  }

  /** The curved edges of the live faces @p faces in @p s, each once, in
   * first-seen order. */
  void face_edges(const Set &s, std::span<const uint32_t> faces, util::Vector<uint32_t> &out) const
  {
    util::Vector<uint8_t> seen;
    seen.resize(edges.size());
    std::fill(seen.begin(), seen.end(), uint8_t(0));
    for (const uint32_t f : faces) {
      const Face &fk = s.faces[int(f)];
      if (fk.state != kLive && fk.state != kBroken) {
        continue;
      }
      for (uint32_t i = 0; i < fk.corners; i++) {
        const uint32_t ed = s.les[int(fk.corner0 + i)] >> 1;
        if (ed < uint32_t(edges.size()) && !seen[int(ed)] && !edges[int(ed)].curve.none()) {
          seen[int(ed)] = 1;
          out.append(ed);
        }
      }
    }
  }

  /** Flattens, in parallel, the edges of @p list that have no flattening
   * under their key; returns how many. */
  uint32_t flatten(const Complex<C> &k, double tol, const util::Vector<uint32_t> &list)
  {
    util::Vector<uint32_t> todo;
    for (const uint32_t e : list) {
      if (!edges[int(e)].flat) {
        todo.append(e);
      }
    }
    for_each_curved_edge<C>(k, std::span<const uint32_t>(todo.data(), todo.size()),
                            [&](int, EdgeRef e, const curves::Curve3 *c) {
                              Edge &en = edges[int(e.i)]; /* each edge is listed once: one writer */
                              en.failed = !flatten_edge_points_on<C>(k, e, c, tol, en.pts);
                              en.flat = true;
                            });
    return uint32_t(todo.size());
  }

  /** Gives @p sk the kept flattenings of @p list. */
  void seed(Skeleton<C> &sk, const util::Vector<uint32_t> &list) const
  {
    for (const uint32_t e : list) {
      const Edge &en = edges[int(e)];
      sk.set_interior(EdgeRef(e), std::span<const Point>(en.pts.data(), en.pts.size()), en.failed);
    }
  }
};

template <geom::CoordType C> TessKeys<C> &TessKeysHolder<C>::make()
{
  if (!p_) {
    p_ = litestl::alloc::New<TessKeys<C>>("topo::TessKeys");
  }
  return *p_;
}

template <geom::CoordType C> void TessKeysHolder<C>::reset()
{
  litestl::alloc::Delete(p_);
  p_ = nullptr;
}

template <geom::CoordType C>
void TessCache<C>::warm_faces(const Complex<C> &k, Skeleton<C> &sk, std::span<const uint32_t> rows, bool all)
{
  const auto &cv = k.edges.template get<".e.curve">();
  const auto &sv = k.faces.template get<".f.surface">();
  const uint32_t E = k.edges.capacity();
  const auto for_faces = [&](auto &&fn) {
    if (all) {
      k.faces.for_each_live(fn);
      return;
    }
    for (const uint32_t f : rows) {
      if (k.faces.live(f)) {
        fn(f);
      }
    }
  };
  util::Vector<uint8_t> seen;
  seen.resize(int(E));
  std::fill(seen.begin(), seen.end(), uint8_t(0));
  util::Vector<uint32_t> list;
  for_faces([&](uint32_t f) {
    k.for_each_loop(FaceRef(f), [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        const uint32_t e = k.edge_of(c).i;
        if (e < E && !seen[int(e)] && !cv[e].none()) {
          seen[int(e)] = 1;
          list.append(e);
        }
      });
    });
  });
  const double tol = sk.tolerance();
  if (all) {
    sk.flatten_all(std::span<const uint32_t>(list.data(), list.size()));
  }
  else {
    /* an update: the edges keep their flattenings under refresh's per-edge
     * keys (W1c), so a drag flattens only the edges whose curve, range or
     * ends moved, not every curved edge of the faces it touches. The keys
     * go with a collect or a tolerance change, as refresh's do */
    TessKeys<C> &ks = edge_keys(k);
    ks.size_edges(E);
    for (const uint32_t e : list) {
      ks.key_edge(k, e);
    }
    (void)ks.flatten(k, tol, list);
    ks.seed(sk, list);
  }
  /* the faces' interior points, here, so threads only read them */
  util::Vector<uint32_t> surfaced;
  for_faces([&](uint32_t f) {
    if (!sv[f].none()) {
      surfaced.append(f);
    }
  });
  sk.prepare_face_points(std::span<const uint32_t>(surfaced.data(), surfaced.size()));
  sk.freeze();
}

template <geom::CoordType C> TessKeys<C> &TessCache<C>::edge_keys(const Complex<C> &k)
{
  const uint64_t rv = k.geom.ref_version();
  const uint64_t tv = k.global.template get<".g.skeleton_tol">().version();
  TessKeys<C> *had = keys_.get();
  if (had && (had->ref_version != rv || had->tol_version != tv)) {
    keys_.reset();
    had = nullptr;
  }
  TessKeys<C> &ks = keys_.make();
  if (!had) {
    ks.ref_version = rv;
    ks.tol_version = tv;
  }
  return ks;
}

template <geom::CoordType C>
TessUpdate TessCache<C>::update_rows(const Complex<C> &k, std::span<const uint32_t> fs)
{
  using Keys = TessKeys<C>;
  (void)tess_stamps(k); /* first, on this thread: version() writes mutable fields */
  Keys &ks = edge_keys(k);
  const uint32_t E = k.edges.capacity(), F = k.faces.capacity();
  ks.size_edges(E);
  /* the given faces' edges keyed first: a face's key holds their gens */
  FacePoints<C> fp;
  for (const uint32_t f : fs) {
    if (f < F && k.faces.live(f)) {
      (void)fp.gather(k, FaceRef(f));
      for (const uint32_t c : fp.owner) {
        const uint32_t e = k.edge_of(CoedgeRef(c)).i;
        if (e < E) {
          ks.key_edge(k, e);
        }
      }
    }
  }
  /* the rows whose key differs from the one their entry was written under */
  typename Keys::Set now;
  util::Vector<uint32_t> todo, at;
  for (const uint32_t f : fs) {
    if (f >= F) {
      todo.append(f); /* beyond the faces: update_from drops what it had */
      at.append(UINT32_MAX);
      continue;
    }
    const uint32_t i = uint32_t(now.faces.size());
    ks.key_face(k, f, fp, now);
    const typename Keys::Set *old = ks.row_keys.find(f);
    if (!old || !Keys::same_run(*old, 0, now, i)) {
      todo.append(f);
      at.append(i);
    }
  }
  const std::span<const uint32_t> rows(todo.data(), size_t(todo.size()));
  forget_keys(rows);
  /* their edges flattened (in parallel, reusing kept flattenings) and
   * interior points found here, so threads only read */
  Skeleton<C> sk(k);
  warm_faces(k, sk, rows, false);
  TessUpdate u = update_from(k, rows, sk);
  if (ks.row_keys.size() + size_t(todo.size()) > Keys::kMaxRowKeys) {
    ks.row_keys.clear();
  }
  ks.row_keys.reserve(size_t(todo.size()));
  for (int i = 0; i < todo.size(); i++) {
    if (at[i] != UINT32_MAX) {
      ks.row_keys.put(todo[i], Keys::one(now, at[i]));
    }
  }
  return u;
}

template <geom::CoordType C> void TessCache<C>::forget_keys(std::span<const uint32_t> rows)
{
  TessKeys<C> *ks = keys_.get();
  if (!ks) {
    return;
  }
  for (const uint32_t f : rows) {
    if (f < uint32_t(ks->cur.faces.size())) {
      ks->cur.faces[int(f)].state = TessKeys<C>::kUnknown;
    }
    ks->row_keys.remove(f);
  }
}

template <geom::CoordType C> TessRefresh TessCache<C>::refresh(const Complex<C> &k)
{
  using Keys = TessKeys<C>;
  TessRefresh out;
  const TessStamps st = tess_stamps(k); /* first, on this thread: version() writes mutable fields */
  const uint64_t rv = k.geom.ref_version();
  const uint64_t tv = k.global.template get<".g.skeleton_tol">().version();
  Keys *had = keys_.get();
  const bool keyed = had && had->valid;
  if (built_ && keyed && had->stamps == st && had->ref_version == rv && had->tol_version == tv) {
    return out;
  }
  /* the edge keys may also come from update() (valid false): a collect or a
   * tolerance change drops them too, but only refresh's own keys make a
   * drop "all" */
  const bool moved = had && (had->ref_version != rv || had->tol_version != tv);
  out.dropped = built_ && keyed && moved;
  out.full = !built_ || out.dropped;
  if (out.full || moved) {
    keys_.reset();
  }
  Keys &ks = keys_.make();
  ks.key_edges(k);
  const uint32_t F = k.faces.capacity();
  const uint32_t R = std::max({F, rows_, uint32_t(ks.cur.faces.size())});
  ks.next.clear();
  FacePoints<C> fp;
  for (uint32_t f = 0; f < R; f++) {
    ks.key_face(k, f, fp, ks.next);
  }
  util::Vector<uint32_t> rows; /* the rows to triangulate again */
  if (!out.full) {
    for (uint32_t f = 0; f < R; f++) {
      if (!Keys::same_key(ks.cur, ks.next, f)) {
        rows.append(f);
      }
    }
  }
  else {
    for (uint32_t f = 0; f < R; f++) {
      rows.append(f);
    }
  }
  /* the curved edges those faces read, flattened (in parallel) if their key
   * changed, then given to a skeleton with the faces' interior points, so
   * threads only read it */
  util::Vector<uint32_t> list;
  ks.face_edges(ks.next, std::span<const uint32_t>(rows.data(), rows.size()), list);
  Skeleton<C> sk(k);
  out.flattened = ks.flatten(k, sk.tolerance(), list);
  ks.seed(sk, list);
  util::Vector<uint32_t> live;
  for (const uint32_t f : rows) {
    if (k.faces.live(f)) {
      sk.prepare_edges(FaceRef(f)); /* flattens nothing now, unless a loop is broken */
      live.append(f);
    }
  }
  sk.prepare_face_points(std::span<const uint32_t>(live.data(), live.size()));
  sk.freeze();
  if (out.full) {
    build_from(k, sk);
  }
  else {
    for (const uint32_t f : rows) {
      ks.row_keys.remove(f); /* update's key no longer says what the entry holds */
    }
    TessUpdate up = update_from(k, std::span<const uint32_t>(rows.data(), rows.size()), sk);
    out.changed = std::move(up.changed);
    out.compacted = up.compacted;
    out.rebuilt = std::move(rows);
  }
  std::swap(ks.cur, ks.next);
  ks.valid = true;
  ks.stamps = st;
  ks.ref_version = rv;
  ks.tol_version = tv;
  return out;
}

#define UT_TESS_REFRESH(C)                                                                                         \
  template struct TessKeys<C>;                                                                                     \
  template class TessKeysHolder<C>;                                                                                \
  template TessRefresh TessCache<C>::refresh(const Complex<C> &);                                                  \
  template void TessCache<C>::warm_faces(const Complex<C> &, Skeleton<C> &, std::span<const uint32_t>, bool);      \
  template void TessCache<C>::forget_keys(std::span<const uint32_t>);                                              \
  template TessKeys<C> &TessCache<C>::edge_keys(const Complex<C> &);                                              \
  template TessUpdate TessCache<C>::update_rows(const Complex<C> &, std::span<const uint32_t>);
UT_TESS_REFRESH(double)
UT_TESS_REFRESH(float)
UT_TESS_REFRESH(geom::Lattice)
#undef UT_TESS_REFRESH

} // namespace ubertopo::topo
