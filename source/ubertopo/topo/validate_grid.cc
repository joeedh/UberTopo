/* Validator: the filtered global layer over the persistent face-box grid,
 * and region-0 containment by one short segment through the grid (plan P3b
 * W5, §3.5, C7, C13). The unfiltered layer in validate_geom.cc stays the oracle.
 *
 * Every per-call store is sparse (keyed by the faces met), and shared
 * vertices and edges are found by disk and radial walks, so the cost of a
 * call depends on the listed elements and their neighbours, not on the
 * size of the complex or of a large neighbouring face. */

#include <algorithm>
#include <set>
#include <unordered_map>
#include <vector>

#include "ubertopo/topo/face_grid.h"
#include "ubertopo/topo/may_cross.h"
#include "ubertopo/topo/triangle_pair.h"
#include "ubertopo/topo/triangle_tree.h"
#include "ubertopo/topo/validate.h"
#include "ubertopo/topo/validate_detail.h"

namespace ubertopo::topo {

namespace util = litestl::util;
using ident::ElemKind;
using VC = ValidateCode;

namespace {

using Tri = vdetail::SkelTri;
using Box = FaceGrid::Box;

template <geom::CoordType C> Box box_of(const geom::Point<C> &p, const geom::Point<C> &q, const geom::Point<C> &r)
{
  Box b;
  for (int i = 0; i < 3; i++) {
    b.lo[i] = INFINITY;
    b.hi[i] = -INFINITY;
  }
  for (const geom::Point<C> *x : {&p, &q, &r}) {
    const auto d = geom::to_double3<C>(*x);
    for (int i = 0; i < 3; i++) {
      b.lo[i] = std::min(b.lo[i], d[i]);
      b.hi[i] = std::max(b.hi[i], d[i]);
    }
  }
  return b;
}

template <geom::CoordType C> Box tri_box(const Skeleton<C> &k, const Tri &t)
{
  return box_of<C>(k.pos(t[0]), k.pos(t[1]), k.pos(t[2]));
}

/** The tree is used if at least one in kTreeShare of the mesh's triangles is
 * searched for, and at least kTreeLeast of them. Where faces are short and
 * wide, building it pays only from about a half (bench_crossing_tree.cc). */
constexpr uint64_t kTreeShare = 2, kTreeLeast = 64;
/** If only faces that may cross are searched for: the most faces that the mesh
 * has for each such triangle, or counting them would take too long. */
constexpr uint64_t kCountShare = 64;

template <geom::CoordType C> bool may_cross_by(const Complex<C> &k, uint32_t f, CrossingRule rule)
{
  return rule == CrossingRule::Marked && may_cross<C>(k, FaceRef(f));
}

/** Whether a tree over the whole mesh pays when @p searched triangles are
 * searched for, @p largest of them in one face. Counted in triangles, as one
 * face can have thousands; a wire counts as one. Stops counting once the mesh
 * has too many, and a mesh with that many faces isn't counted at all, so a
 * small edit is settled at once. A face isn't tested against itself, so there
 * must also be enough beside the largest.
 *
 * Without @p with_may the faces that may cross get no tree (TwoTrees::fill).
 * Then only the others count, and what is searched for isn't among them. */
template <geom::CoordType C>
bool tree_pays(const Complex<C> &k, const TessCache<C> &tc, const FaceGrid &grid, uint64_t searched, uint64_t largest,
               bool with_may)
{
  const uint64_t most = searched * kTreeShare;
  uint64_t all = grid.wire_count();
  if (!with_may) {
    if (searched < kTreeLeast || k.faces.live_count() > searched * kCountShare) {
      return false;
    }
    for (uint32_t f = 0; f < k.faces.capacity() && all <= most; f++) {
      all += k.faces.live(f) && !may_cross_by<C>(k, f, CrossingRule::Marked) ? tc.slot(f).tris : 0;
    }
    return all <= most;
  }
  if (searched < kTreeLeast || all + k.faces.live_count() > most) {
    return false;
  }
  for (uint32_t f = 0; f < k.faces.capacity() && all <= most; f++) {
    all += k.faces.live(f) ? tc.slot(f).tris : 0;
  }
  return all <= most && all >= largest + kTreeLeast;
}

/** The mesh's triangles in two trees: those of the faces that may cross each
 * other, and all others. A face that may cross asks only the second, so what it
 * may cross is never found. */
struct TwoTrees {
  TriangleTree fixed, may;

  /** Without marks, or if @p rule allows nothing, all are in `fixed`. `may`
   * stays empty unless it is @p wanted. */
  template <geom::CoordType C> void fill(const Complex<C> &k, const TessCache<C> &tc, CrossingRule rule, bool wanted)
  {
    size_t all = 0, crossing = 0;
    k.faces.for_each_live([&](uint32_t f) { (may_cross_by<C>(k, f, rule) ? crossing : all) += tc.slot(f).tris; });
    fixed.reserve(all);
    may.reserve(wanted ? crossing : 0);
    k.faces.for_each_live([&](uint32_t f) {
      const bool m = may_cross_by<C>(k, f, rule);
      if (m && !wanted) {
        return;
      }
      const TessFace<C> e = tc.face(f);
      for (uint32_t t = 0; t < uint32_t(e.tris.size()); t++) {
        const geom::Triangle &x = e.tris[t];
        (m ? may : fixed).add(box_of<C>(e.pts[x[0]], e.pts[x[1]], e.pts[x[2]]), f, t);
      }
    });
    fixed.build();
    may.build();
  }
  /** TriangleTree::query, with the faces that may cross or without. */
  template <typename F> uint64_t query(const Box &b, uint32_t except, bool with_may, F &&fn) const
  {
    const uint64_t looked_at = fixed.query(b, except, fn);
    return with_may ? looked_at + may.query(b, except, fn) : looked_at;
  }
  int built() const
  {
    return int(fixed.size() > 0) + int(may.size() > 0);
  }
};

/** Candidates from grid entries: whole faces, single triangles of large
 * faces, wires. Sorted and unique after finish(). */
struct Candidates {
  util::Vector<uint32_t, 16> faces, wires;
  util::Vector<std::pair<uint32_t, uint32_t>, 16> tris; /* (face, tri) */
  void add(const FaceGrid::Entry &x)
  {
    switch (x.kind) {
      case FaceGrid::Kind::Face:
        faces.append(x.elem);
        break;
      case FaceGrid::Kind::FaceTri:
        tris.append({x.elem, x.tri});
        break;
      case FaceGrid::Kind::Wire:
        wires.append(x.elem);
        break;
    }
  }
  template <typename V> static void uniq(V &v)
  {
    std::sort(v.begin(), v.end());
    v.resize(int(std::unique(v.begin(), v.end()) - v.begin()));
  }
  /** Leaves out the faces that @p out holds for, and their triangles. */
  template <typename F> void drop_faces(F &&out)
  {
    faces.resize(int(std::remove_if(faces.begin(), faces.end(), out) - faces.begin()));
    const auto of_face = [&](const std::pair<uint32_t, uint32_t> &t) { return out(t.first); };
    tris.resize(int(std::remove_if(tris.begin(), tris.end(), of_face) - tris.begin()));
  }
  void finish()
  {
    uniq(faces);
    uniq(wires);
    uniq(tris);
  }
  void clear()
  {
    faces.clear();
    wires.clear();
    tris.clear();
  }
};

} // namespace

template <geom::CoordType C>
void validate_global_grid(const Complex<C> &k, ValidationReport &rep, const ValidateFilter &flt, const FaceGrid &grid,
                          CrossingRule rule)
{
  /* T(f) from the editor's cache (plan 2026-12-02-uv-generation W1c): the
   * grid's large faces' triangles are read from it by index. A caller
   * without one (not the editor) pays for a private cache */
  const TessCache<C> *tc = vdetail::filter_tess<C>(&flt);
  TessCache<C> own;
  if (!tc || !tc->current(k)) {
    own.build(k);
    tc = &own;
  }
  /* 1. the listed faces: loop checks and T(f); triangles in skeleton ids of
   * this pass's table (plan P4b §4.3) */
  Skeleton<C> sk(k);
  struct Triangles {
    util::Vector<Tri> list;
    bool ok = false;   /* the face triangulates */
    bool done = false; /* tested against everything around it */
  };
  std::unordered_map<uint32_t, Triangles> tris; /* its nodes don't move, so pointers to them stay valid */
  for (uint32_t f : flt.faces) {
    if (!k.faces.live(f)) {
      continue;
    }
    Triangles &t = tris[f];
    t.ok = vdetail::face_checks_and_tris<C>(k, f, true, rep, t.list, sk, tc);
  }
  if (!rep.ok()) {
    return;
  }
  auto tris_of = [&](uint32_t g) -> Triangles * {
    const auto [it, fresh] = tris.try_emplace(g);
    Triangles &t = it->second;
    if (fresh) {
      /* an unlisted face that doesn't triangulate isn't this edit's problem */
      ValidationReport dummy;
      t.ok = vdetail::face_checks_and_tris<C>(k, g, false, dummy, t.list, sk, tc);
    }
    return t.ok ? &t : nullptr;
  };
  /* triangle ti of a face that is known by index (a large face of the grid,
   * any face of the tree), in this pass's ids: read from the cache's T(g).
   * Every corner of a face that isn't curved is a vertex, its coedge's start;
   * a curved face's are mapped through this pass's T(g), which reads the same
   * entry */
  Tri one_buf;
  auto one_tri = [&](uint32_t g, const FaceGrid::Rec &r, uint32_t ti) -> const Tri * {
    if (r.curved) {
      const Triangles *t = tris_of(g);
      return t && ti < uint32_t(t->list.size()) ? &t->list[ti] : nullptr;
    }
    const TessFace<C> e = tc->face(g);
    if (ti >= uint32_t(e.tris.size())) {
      return nullptr;
    }
    for (int i = 0; i < 3; i++) {
      one_buf[size_t(i)] = k.start_vert(CoedgeRef(e.coedges[e.tris[ti][i]])).i;
    }
    return &one_buf;
  };

  /* 2. face-face contact around each listed face. A pair of two listed faces
   * is tested from the first of them: from the other side it is the same */
  std::set<std::pair<uint32_t, uint32_t>> bad_pairs;
  util::Vector<uint32_t, 16> near_wires, crossed;
  Candidates cand;
  auto wire_near = [&](uint32_t w, const Box &b) {
    if (!k.edges.live(w) || k.edge_coedge(EdgeRef(w))) {
      return false;
    }
    const auto chain = wire_chain<C>(k, sk, w);
    for (int i = 0; i + 1 < chain.size(); i++) {
      if (b.overlaps(tri_box<C>(sk, {chain[i], chain[i + 1], chain[i + 1]}))) {
        return true;
      }
    }
    return false;
  };
  uint64_t searched = 0, largest = 0; /* triangles: of all these faces, of one */
  struct From {
    uint32_t f;
    bool may; /* cross others that may */
    Triangles *tris;
  };
  util::Vector<From> from;
  bool all_may = true;
  for (uint32_t f : flt.faces) {
    if (!k.faces.live(f) || ValidateFilter::has(flt.kept, f)) {
      continue;
    }
    if (Triangles *t = tris_of(f)) {
      from.append({f, may_cross_by<C>(k, f, rule), t});
      all_may = all_may && from.last().may;
      searched += uint64_t(t->list.size());
      largest = std::max(largest, uint64_t(t->list.size()));
    }
  }
  /* who asks for the faces that may cross: those that may not, and wires */
  const bool with_may = !all_may || grid.wire_count() > 0;
  const bool by_tree = flt.search == CrossingSearch::Auto ? tree_pays<C>(k, *tc, grid, searched, largest, with_may) :
                                                            flt.search == CrossingSearch::Tree;
  TwoTrees trees;
  std::vector<const Triangles *> listed; /* by face, only with the tree: what `tris` has */
  if (by_tree) {
    trees.fill<C>(k, *tc, rule, with_may);
    listed.resize(k.faces.capacity());
    for (const auto &[f, t] : tris) {
      listed[f] = &t;
    }
  }
  uint64_t candidates = 0;
  for (const auto &[f, f_may, tf_list] : from) {
    if (by_tree && f_may && trees.fixed.size() == 0) {
      tf_list->done = true; /* it may cross all there is */
      continue;
    }
    if (flt.work) {
      flt.work->faces++;
    }
    for (const Tri &tf : tf_list->list) {
      const Box b = tri_box<C>(sk, tf);
      cand.clear();
      if (by_tree) {
        candidates += trees.query(b, f, !f_may, [&](uint32_t g, uint32_t ti) {
          if (!listed[g] || !listed[g]->done) {
            cand.tris.append({g, ti});
          }
        });
      }
      else {
        grid.query(b, [&, f = f](const FaceGrid::Entry &x) {
          candidates++;
          if (x.kind != FaceGrid::Kind::Wire && x.elem == f) {
            return;
          }
          if (x.kind == FaceGrid::Kind::FaceTri) {
            /* reported from as far as a cell of its level */
            const FaceGrid::Rec *r = grid.face_rec(x.elem);
            if (!r || x.tri >= uint32_t(r->tri_boxes.size()) || !b.overlaps(r->tri_boxes[x.tri])) {
              return;
            }
          }
          cand.add(x);
        });
        if (f_may) {
          cand.drop_faces([&](uint32_t g) { return may_cross<C>(k, FaceRef(g)); });
        }
      }
      cand.finish();
      for (uint32_t w : cand.wires) {
        /* a wire taken here is checked along its whole length, so take only
         * those that can meet tf: a fault far along a wire that merely passes
         * nearby isn't this edit's */
        if (wire_near(w, b)) {
          near_wires.append(w);
        }
      }
      crossed.clear();
      auto report = [&, f = f](uint32_t g) {
        if (bad_pairs.insert({std::min(f, g), std::max(f, g)}).second) {
          crossed.append(g);
        }
      };
      auto known_bad = [&, f = f](uint32_t g) { return bad_pairs.count({std::min(f, g), std::max(f, g)}) != 0; };
      for (uint32_t g : cand.faces) {
        if (known_bad(g) || !k.faces.live(g)) {
          continue;
        }
        const Triangles *tg_list = tris_of(g);
        if (!tg_list || tg_list->done) {
          continue;
        }
        for (const Tri &tg : tg_list->list) {
          if (b.overlaps(tri_box<C>(sk, tg)) && vdetail::triangles_cross<C>(k, sk, f, tf, g, tg, flt.work)) {
            report(g);
            break;
          }
        }
      }
      /* single triangles, whose boxes meet tf's */
      for (const auto &[g, ti] : cand.tris) {
        if (known_bad(g)) {
          continue;
        }
        const Triangles *t = by_tree ? listed[g] : nullptr;
        if (!by_tree) {
          const auto it = tris.find(g);
          t = it != tris.end() ? &it->second : nullptr;
        }
        const Tri *tg = nullptr;
        if (t) {
          tg = t->ok && !t->done && ti < uint32_t(t->list.size()) ? &t->list[ti] : nullptr;
        }
        else if (const FaceGrid::Rec *r = grid.face_rec(g)) {
          tg = one_tri(g, *r, ti);
        }
        if (tg && vdetail::triangles_cross<C>(k, sk, f, tf, g, *tg, flt.work)) {
          report(g);
        }
      }
      /* by face: which faces are entered by triangles depends on the cell size */
      Candidates::uniq(crossed);
      for (uint32_t g : crossed) {
        const uint32_t a = std::min(f, g), b = std::max(f, g);
        rep.add(VC::FaceIntersection, ElemKind::Face, a, b, crossing_note<C>(k, FaceRef(a), FaceRef(b)));
      }
    }
    tf_list->done = true;
  }
  if (by_tree) {
    /* the wires near a triangle that was searched for, from the wires' side */
    util::Vector<uint32_t> wires;
    grid.for_each_wire([&](uint32_t w, const FaceGrid::Rec &) { wires.append(w); });
    std::sort(wires.begin(), wires.end());
    for (uint32_t w : wires) {
      if (!k.edges.live(w) || k.edge_coedge(EdgeRef(w)) || ValidateFilter::has(flt.edges, w)) {
        continue; /* a listed wire is checked in any case */
      }
      const auto chain = wire_chain<C>(k, sk, w);
      bool near = false;
      for (int i = 0; i + 1 < chain.size() && !near; i++) {
        candidates += trees.query(tri_box<C>(sk, {chain[i], chain[i + 1], chain[i + 1]}), NONE, true, [&](uint32_t g, uint32_t) {
          near = near || (listed[g] && listed[g]->done);
        });
      }
      if (near) {
        near_wires.append(w);
      }
    }
  }
  if (flt.work) {
    flt.work->trees += uint64_t(trees.built());
    flt.work->candidates += candidates;
  }

  /* 3. wires: the listed ones and those near a listed face (C5) */
  const auto &econt = k.edges.template get<".e.container">();
  const auto &vcont = k.verts.template get<".v.container">();
  for (uint32_t e : flt.edges) {
    near_wires.append(e);
  }
  Candidates::uniq(near_wires);
  for (uint32_t w : near_wires) {
    if (!k.edges.live(w) || k.edge_coedge(EdgeRef(w))) {
      continue;
    }
    const auto wv = k.edge_verts(EdgeRef(w));
    const uint32_t p = wv[0].i, q = wv[1].i;
    /* the wire's skeleton chain (plan P4b §12 E): each segment is queried
     * and tested; only the true endpoints may be shared */
    const auto chain = wire_chain<C>(k, sk, w);
    const ident::ContainerRef wc = econt[w];
    bool bad = false;
    uint32_t bad_face = NONE;
    for (int si = 0; si + 1 < chain.size() && !bad; si++) {
      const uint32_t a = chain[si], b = chain[si + 1];
      const auto pd3 = geom::to_double3<C>(sk.pos(a)), qd3 = geom::to_double3<C>(sk.pos(b));
      const double pd[3] = {pd3[0], pd3[1], pd3[2]}, qd[3] = {qd3[0], qd3[1], qd3[2]};
      Box wb;
      for (int i = 0; i < 3; i++) {
        wb.lo[i] = std::min(pd[i], qd[i]);
        wb.hi[i] = std::max(pd[i], qd[i]);
      }
      cand.clear();
      grid.query_segment(pd, qd, [&](const FaceGrid::Entry &x) {
        if (x.kind != FaceGrid::Kind::Wire) {
          cand.add(x);
        }
      });
      cand.finish();
      /* the faces met, each with the triangles to test (all of T(g) for a
       * whole entry, the listed ones for a large face) */
      util::Vector<uint32_t, 16> gs;
      for (uint32_t g : cand.faces) {
        gs.append(g);
      }
      for (const auto &pr : cand.tris) {
        gs.append(pr.first);
      }
      Candidates::uniq(gs);
      for (uint32_t g : gs) {
        if (bad) {
          break;
        }
        if (!k.faces.live(g)) {
          continue;
        }
        bad_face = g; /* the last one tested: the face crossed, once bad is set */
        const FaceGrid::Rec *r = grid.face_rec(g);
        const bool large = r && r->tri_boxes.size() > 0;
        const Triangles *tg_list = large ? nullptr : tris_of(g);
        if (!large && !tg_list) {
          continue;
        }
        if (wc.kind() == ident::ContainerKind::Face && wc.index() == g) {
          bad = !vdetail::embedded_wire_ok<C>(k, a, b, g, sk);
          continue;
        }
        /* elsewhere: only shared endpoints, or endpoints embedded in g */
        auto sv = [&](uint32_t v) {
          if (v != p && v != q) {
            return false;
          }
          const ident::ContainerRef c = vcont[v];
          return (c.kind() == ident::ContainerKind::Face && c.index() == g) || vdetail::vertex_on_face<C>(k, v, g);
        };
        auto se = [](uint32_t, uint32_t) { return false; };
        auto test = [&](const Tri &t, const Box &tb) {
          return wb.overlaps(tb) && vdetail::bad_contact<C>(sk, a, b, false, t, sv, se);
        };
        if (large) {
          for (const auto &[g2, ti] : cand.tris) {
            if (g2 != g || ti >= uint32_t(r->tri_boxes.size())) {
              continue;
            }
            const Tri *t = one_tri(g, *r, ti);
            if (t && test(*t, r->tri_boxes[ti])) {
              bad = true;
              break;
            }
          }
        }
        else {
          for (const Tri &t : tg_list->list) {
            if (test(t, tri_box<C>(sk, t))) {
              bad = true;
              break;
            }
          }
        }
        bad = bad && !vdetail::wire_leaves_face<C>(k, FaceRef(g), a, b, sv, sk);
      }
    }
    if (bad) {
      rep.add(VC::WireCrossesFace, ElemKind::Edge, w, bad_face);
    }
  }

  /* 4. stored regions against a fresh build, O(N), when a caller sets
   * flt.regions (no editor path does: barriers build them fresh) */
  if (flt.regions && !k.regions_dirty) {
    vdetail::check_regions_fresh<C>(k, rep);
  }
}

namespace vdetail {

template <geom::CoordType C> WindingResult Region0Winding<C>::winding(const geom::Point<C> &p)
{
  WindingResult none;
  none.status = WindingStatus::Ok;
  /* the bounds are coordinates of points, so they convert exactly */
  const auto coord = [](double d) {
    if constexpr (geom::ExactCoord<C>) {
      return geom::CoordTraits<C>::from_int(int64_t(d));
    }
    else {
      return C(d);
    }
  };
  const Box &bb = grid_.bounds();
  const auto pd3 = geom::to_double3<C>(p);
  geom::Point<C> lo, hi, q;
  for (int i = 0; i < 3; i++) {
    if (pd3[i] < bb.lo[i] || pd3[i] > bb.hi[i]) {
      return none; /* beside every face */
    }
    lo[i] = coord(bb.lo[i]);
    hi[i] = coord(bb.hi[i]);
  }
  if (!geom::exit_point<C>(p, lo, hi, q)) {
    return {};
  }
  const auto qd3 = geom::to_double3<C>(q);
  const double pd[3] = {pd3[0], pd3[1], pd3[2]}, qd[3] = {qd3[0], qd3[1], qd3[2]};
  Candidates cand;
  grid_.query_segment(pd, qd, [&](const FaceGrid::Entry &x) {
    if (x.kind != FaceGrid::Kind::Wire) {
      cand.add(x);
    }
  });
  cand.finish();
  about_.clear();
  const TessCache<C> *tc = tess_;
  if (!tc || !tc->current(k_)) {
    if (!own_.current(k_)) {
      own_.build(k_);
    }
    tc = &own_;
  }
  for (uint32_t g : cand.faces) {
    const FaceGrid::Rec *r = grid_.face_rec(g);
    if (!r || !k_.faces.live(g) || (k_.region(FaceRef(g), 0).i != 0 && k_.region(FaceRef(g), 1).i != 0)) {
      continue;
    }
    const TessFace<C> e = tc->face(g);
    for (uint32_t s = 0; s < 2; s++) {
      if (k_.region(FaceRef(g), s).i == 0) {
        about_.add(k_, 2 * g + s, e);
      }
    }
  }
  for (const auto &[g, ti] : cand.tris) {
    const FaceGrid::Rec *r = grid_.face_rec(g);
    if (!r || ti >= uint32_t(r->tri_boxes.size()) || !k_.faces.live(g)) {
      continue;
    }
    /* the grid's triangle ti is the cache's (the same T(g), by index) */
    const TessFace<C> e = tc->face(g);
    if (ti >= uint32_t(e.tris.size())) {
      continue;
    }
    const geom::Triangle &t = e.tris[ti];
    for (uint32_t s = 0; s < 2; s++) {
      if (k_.region(FaceRef(g), s).i == 0) {
        about_.add_triangle(2 * g + s, e.pts[t[0]], e.pts[t[1]], e.pts[t[2]]);
      }
    }
  }
  about_.finish();
  return about_.crossings(p, q);
}

template class Region0Winding<double>;
template class Region0Winding<float>;
template class Region0Winding<geom::Lattice>;

} // namespace vdetail

#define UT_VGRID_INST(C)                                                                                              \
  template void validate_global_grid<C>(const Complex<C> &, ValidationReport &, const ValidateFilter &, const FaceGrid &, \
                                        CrossingRule);
UT_VGRID_INST(double)
UT_VGRID_INST(float)
UT_VGRID_INST(geom::Lattice)
#undef UT_VGRID_INST

} // namespace ubertopo::topo
