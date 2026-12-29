/* Validator: embedding and global layers (design 01 §8, plan P2 W8 and
 * amendment A1 W8). Exact predicates, on stored vertices and on the refined
 * skeleton (face_skeleton.h). */

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <unordered_map>

#include "ubertopo/geom/cdt/cdt.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/spatial/tree.h"
#include "ubertopo/topo/radial.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/face_grid.h"
#include "ubertopo/topo/may_cross.h"
#include "ubertopo/topo/validate.h"
#include "ubertopo/topo/validate_detail.h"

namespace ubertopo::topo {

namespace util = litestl::util;
using ident::ElemKind;
using VC = ValidateCode;

using vdetail::bad_contact;

/* fn(i) for each index in @p list (a filter list), or for every row below
 * @p n without a filter */
template <typename F> void for_rows(const ValidateFilter *flt, const util::Vector<uint32_t> *list, uint32_t n, F &&fn)
{
  if (flt) {
    for (uint32_t i : *list) {
      if (i < n) {
        fn(i);
      }
    }
    return;
  }
  for (uint32_t i = 0; i < n; i++) {
    fn(i);
  }
}

namespace {

/* ContainerGeometry: the listed vertices, and the ends of the listed edges,
 * are in their containers. Regions are tested one after the other, so that
 * each one's sides are gathered once, into one object. */
template <geom::CoordType C>
void check_containers(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *flt, Skeleton<C> &sk)
{
  struct Item {
    ElemKind kind;
    uint32_t elem;
    bool bad;
  };
  struct InRegion {
    uint32_t region, vert, item;
  };
  util::Vector<Item> items;
  util::Vector<InRegion> tests;
  const auto add = [&](VertRef v, ident::ContainerRef c) {
    if (c.kind() == ident::ContainerKind::Face) {
      items.last().bad = items.last().bad || !point_on_face<C>(k, c.as_face(), k.pos(v), sk);
    }
    else if (c.kind() == ident::ContainerKind::Region && !k.regions_dirty) {
      tests.append({c.as_region().i, v.i, uint32_t(items.size()) - 1});
    }
  };
  for_rows(flt, flt ? &flt->verts : nullptr, k.verts.capacity(), [&](uint32_t v) {
    if (k.verts.live(v) && !k.vert_container(VertRef(v)).is_none()) {
      items.append({ElemKind::Vertex, v, false});
      add(VertRef(v), k.vert_container(VertRef(v)));
    }
  });
  for_rows(flt, flt ? &flt->edges : nullptr, k.edges.capacity(), [&](uint32_t e) {
    const ident::ContainerRef c = k.edges.template get<".e.container">()[e];
    if (k.edges.live(e) && !c.is_none()) {
      items.append({ElemKind::Edge, e, false});
      for (const VertRef v : k.edge_verts(EdgeRef(e))) {
        add(v, c);
      }
    }
  });
  std::sort(tests.begin(), tests.end(), [](const InRegion &a, const InRegion &b) { return a.region < b.region; });
  std::optional<vdetail::Region0Winding<C>> outside;
  if (flt && flt->grid) {
    outside.emplace(k, *flt->grid, vdetail::filter_tess<C>(flt));
  }
  SideWinding<C> about;
  FaceTess<C> tess;
  for (size_t i = 0; i < size_t(tests.size()); i++) {
    const InRegion &t = tests[i];
    const geom::Point<C> &p = k.pos(VertRef(t.vert));
    WindingResult w;
    if (t.region == 0 && outside) {
      w = outside->winding(p); /* not O(boundary) (C13) */
    }
    else {
      if (i == 0 || t.region != tests[i - 1].region) {
        about.clear();
        vdetail::add_region_sides<C>(k, RegionRef(t.region), sk, tess, about);
        about.finish();
      }
      w = about.winding(p);
    }
    /* Boundary: on one of the region's faces, so not inside */
    items[t.item].bad = items[t.item].bad || w.status != WindingStatus::Ok || w.winding != (t.region == 0 ? 0 : 1);
  }
  for (const Item &x : items) {
    if (x.bad) {
      rep.add(VC::ContainerGeometry, x.kind, x.elem);
    }
  }
}

} // namespace

template <geom::CoordType C>
void validate_embedding(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *flt)
{
  /* per-call stores are sparse: a filter touches only the faces it lists and
   * their neighbours (plan P3b C13) */
  std::unordered_map<uint32_t, FaceFrame> frames;
  validate_curves(k, rep, flt);
  validate_surfaces(k, rep, flt);
  /* one skeleton table for the pass (plan P4b §4.3): planarity reads the
   * stored vertices, everything else the refined skeleton */
  Skeleton<C> sk(k);
  for_rows(flt, flt ? &flt->faces : nullptr, k.faces.capacity(), [&](uint32_t f) {
    if (!k.faces.live(f)) {
      return;
    }
    const FaceRef fr(f);
    FacePoints<C> fv, fp;
    fv.gather(k, fr);
    fp.gather(k, fr, sk);
    const auto v = fp.view();
    bool degenerate = false;
    const bool planar = face_planar_rule<C>(fv.view(), v, &degenerate) && !degenerate;
    const int pa = k.face_proj_axis(fr);
    if (pa >= 0) {
      /* a planar face on a heightfield can face the side more than z, and needs z (Builder::prefer_axis) */
      const attr::PoolRef sr = k.faces.template get<".f.surface">()[f];
      const curves::SurfaceKindOps *ops = sr.none() ? nullptr : curves::surface_kind_of(k.geom, sr);
      if (pa > 2 || (planar && !(pa == 2 && ops && ops->implicit_pcurves()))) {
        rep.add(VC::SpuriousProjection, ElemKind::Face, f);
      }
      /* without the opt-in: only a face that is flat except for rounding */
      if (!k.allows_projectable() && ((ops && ops->implicit_pcurves()) || !face_flat_enough<C>(fv.view(), v))) {
        rep.add(VC::ProjectionNotAllowed, ElemKind::Face, f);
      }
      util::Vector<geom::Triangle> t;
      if (pa <= 2 && geom::triangulate_poly<C>(v, pa, t) != geom::CdtStatus::Ok) {
        rep.add(VC::NotProjectable, ElemKind::Face, f);
      }
      return;
    }
    if (!planar) {
      rep.add(VC::NonPlanarFace, ElemKind::Face, f);
      return;
    }
    const FaceFrame &fm = frames[f] = face_frame<C>(v);
    const int axis = fm.axis;
    if (axis >= 0) {
      const uint32_t outer = geom::outer_loop_proj<C>(v, axis);
      const int so = geom::loop_orientation_proj<C>(v.loop(outer), axis);
      for (uint32_t l = 0; l < v.loop_count(); l++) {
        if (l != outer && geom::loop_orientation_proj<C>(v.loop(l), axis) == so) {
          rep.add(VC::HoleWinding, ElemKind::Face, f);
        }
      }
    }
  });
  /* curved edges that don't flatten (plan P4b §4.3): read as straight by
   * every test above, so reported here */
  {
    const auto &cv = k.edges.template get<".e.curve">();
    for_rows(flt, flt ? &flt->edges : nullptr, k.edges.capacity(), [&](uint32_t e) {
      if (k.edges.live(e) && !cv[e].none() && sk.edge_failed(EdgeRef(e))) {
        rep.add(VC::SkeletonDegenerate, ElemKind::Edge, e);
      }
    });
  }
  if (!rep.ok()) {
    return;
  }
  /* planar frames, and the third vertices of projected faces' T(f), computed
   * on first use (a filter
   * needs them only for the faces around the listed edges and containers) */
  auto frame_of = [&](uint32_t f) -> const FaceFrame & {
    auto it = frames.find(f);
    if (it == frames.end()) {
      FacePoints<C> fq;
      fq.gather(k, FaceRef(f), sk);
      it = frames.emplace(f, face_frame<C>(fq.view())).first;
    }
    return it->second;
  };
  /* radial order: re-derive from geometry */
  std::unordered_map<uint32_t, geom::Point<C>> third; /* coedge -> T(f) third point (projected faces) */
  std::unordered_map<uint32_t, bool> third_done;
  auto half_plane = [&](CoedgeRef c, geom::HalfPlane<C> &h) {
    const FaceRef f = k.face_of(c);
    if (half_planes_from_tess<C>(k, f, sk)) {
      if (!third_done.count(f.i)) {
        third_done[f.i] = true;
        util::Vector<std::pair<CoedgeRef, geom::Point<C>>> th;
        projected_third_vertices<C>(k, f, th, sk);
        for (auto &x : th) {
          third[x.first.i] = x.second;
        }
      }
      auto it = third.find(c.i);
      if (it == third.end()) {
        return false;
      }
      h.q = it->second;
      h.s = 1;
      return true;
    }
    return coedge_half_plane<C>(k, c, frame_of(f.i), h, &sk);
  };
  util::Vector<uint32_t, 8> in, order;
  for_rows(flt, flt ? &flt->edges : nullptr, k.edges.capacity(), [&](uint32_t e) {
    if (!k.edges.live(e) || !k.edge_coedge(EdgeRef(e))) {
      return;
    }
    in.clear();
    k.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { in.append(c.i); });
    bool tie = false;
    if (!radial_order<C>(k, EdgeRef(e), std::span<const uint32_t>(in.data(), in.size()), half_plane, order, &tie, &sk) ||
        order.size() != in.size())
    {
      rep.add(VC::RadialOrder, ElemKind::Edge, e);
      return;
    }
    /* same cyclic sequence, starting at .e.c */
    bool same = order[0] == k.edge_coedge(EdgeRef(e)).i;
    for (uint32_t i = 0; same && i < in.size(); i++) {
      same = in[i] == order[i];
    }
    if (!same) {
      rep.add(VC::RadialOrder, ElemKind::Edge, e);
    }
  });
  check_containers<C>(k, rep, flt, sk);
}

namespace {

/* Allowed contact between faces f and g: shared vertices, shared edges. */
struct Shared {
  util::Vector<uint32_t, 16> verts;          /* sorted */
  util::Vector<std::pair<uint32_t, uint32_t>, 16> edges; /* sorted vertex pairs (min, max) */
  bool vert(uint32_t v) const
  {
    return std::binary_search(verts.begin(), verts.end(), v);
  }
  bool edge(uint32_t a, uint32_t b) const
  {
    const std::pair<uint32_t, uint32_t> e = {std::min(a, b), std::max(a, b)};
    return std::binary_search(edges.begin(), edges.end(), e);
  }
};

/* a face for the intersection test: its T(f) (face_tess.h), corners and
 * boundary, all in skeleton ids */
template <geom::CoordType C> struct FaceMesh {
  util::Vector<std::array<uint32_t, 3>> tris;
  util::Vector<uint32_t, 16> verts; /* sorted */
  util::Vector<std::pair<uint32_t, uint32_t>, 16> edges; /* boundary edges, sorted */
  /* per triangle: lo xyz, hi xyz of its corners in to_double3. The rounding
   * is monotone, so a contact's closed boxes still overlap after it */
  util::Vector<std::array<double, 6>> tbox;
  double lo[3], hi[3];
};

/* Boxes of faces, and a tree over them. Its memory is linear in the faces; a
 * grid's isn't, as one long sloped face among small ones has a box of millions
 * of cells of their size. */
struct FaceBoxes {
  util::Vector<spatial::Box> boxes;
  util::Vector<uint32_t> face; /* of each box, ascending */
  spatial::BoxTree tree;       /* empty until build() */

  int size() const
  {
    return int(boxes.size());
  }
  void add(const spatial::Box &b, uint32_t f)
  {
    boxes.append(b);
    face.append(f);
  }
  void build()
  {
    if (size()) {
      tree.build(std::span<const spatial::Box>(boxes.data(), size_t(boxes.size())));
    }
  }
  /* appends the faces whose closed box meets b, in no order; returns how many it looked at */
  uint64_t near(const spatial::Box &b, util::Vector<uint32_t, 16> &out) const
  {
    uint64_t looked_at = 0;
    tree.for_each_leaf(b, [&](uint32_t first, uint32_t count) {
      looked_at += count;
      for (const uint32_t i : tree.order().subspan(first, count)) {
        if (boxes[i].overlaps(b)) {
          out.append(face[i]);
        }
      }
    });
    return looked_at;
  }
};

/* closed boxes (lo xyz, hi xyz) overlap */
inline bool boxes_meet(const double *a, const double *b)
{
  return a[0] <= b[3] && b[0] <= a[3] && a[1] <= b[4] && b[1] <= a[4] && a[2] <= b[5] && b[2] <= a[5];
}

} // namespace

template <geom::CoordType C>
void validate_global(const Complex<C> &k, ValidationReport &rep, const ValidateFilter *flt, CrossingRule rule,
                     AllowedCrossings *allowed, CrossingWork *work)
{
  if (flt) {
    /* filtered: through the face-box grid (validate_grid.cc); a caller
     * without one (not the editor) pays for a grid of its own */
    if (flt->grid) {
      validate_global_grid<C>(k, rep, *flt, *flt->grid, rule);
    }
    else {
      TessCache<C> tess;
      tess.build(k);
      FaceGrid g;
      g.build(k, tess);
      ValidateFilter with = *flt;
      with.tess = &tess;
      validate_global_grid<C>(k, rep, with, g, rule);
    }
    return;
  }
  using P = geom::Point<C>;
  const uint32_t F = k.faces.capacity();
  Skeleton<C> sk(k); /* one table: faces sharing a curved edge share its ids */
  util::Vector<FaceMesh<C>> mesh;
  util::Vector<uint8_t> built; /* 0: not yet, 1: built, 2: failed */
  mesh.resize(F);
  built.resize(F);
  for (uint32_t f = 0; f < F; f++) {
    built[f] = 0;
  }
  /* loop checks (with checks set) and T(f) of face f */
  auto build = [&](uint32_t f, bool checks) -> bool {
      FaceMesh<C> &fm = mesh[f];
      if (!vdetail::face_checks_and_tris<C>(k, f, checks, rep, fm.tris, sk)) {
        return false;
      }
      /* skeleton ids: a curved edge's segments are shared like edges */
      FacePoints<C> fp;
      fp.gather(k, FaceRef(f), sk);
      const auto &corner_v = fp.ids;
      const auto &off = fp.off;
      for (uint32_t cv : corner_v) {
        fm.verts.append(cv);
      }
      std::sort(fm.verts.begin(), fm.verts.end());
      for (uint32_t l = 0; l + 1 < off.size(); l++) {
        const uint32_t b = off[l], m = off[l + 1] - b;
        for (uint32_t j = 0; j < m; j++) {
          const uint32_t a = corner_v[b + j], c = corner_v[b + (j + 1) % m];
          fm.edges.append({std::min(a, c), std::max(a, c)});
        }
      }
      std::sort(fm.edges.begin(), fm.edges.end());
      for (int i = 0; i < 3; i++) {
        fm.lo[i] = INFINITY;
        fm.hi[i] = -INFINITY;
      }
      for (uint32_t cv : corner_v) {
        const auto d = geom::to_double3<C>(sk.pos(cv));
        for (int i = 0; i < 3; i++) {
          fm.lo[i] = std::min(fm.lo[i], d[i]);
          fm.hi[i] = std::max(fm.hi[i], d[i]);
        }
      }
      fm.tbox.resize(fm.tris.size());
      for (uint32_t t = 0; t < fm.tris.size(); t++) {
        std::array<double, 6> &b = fm.tbox[t];
        b = {INFINITY, INFINITY, INFINITY, -INFINITY, -INFINITY, -INFINITY};
        for (uint32_t cv : fm.tris[t]) {
          const auto d = geom::to_double3<C>(sk.pos(cv));
          for (int i = 0; i < 3; i++) {
            b[i] = std::min(b[i], d[i]);
            b[3 + i] = std::max(b[3 + i], d[i]);
          }
        }
      }
    return true;
  };
  auto ensure = [&](uint32_t f, bool checks) {
    if (!built[f]) {
      built[f] = build(f, checks) ? 1 : 2;
    }
    return built[f] == 1;
  };
  for (uint32_t f = 0; f < F; f++) {
    if (k.faces.live(f) && (!flt || flt->face(f))) {
      ensure(f, true);
    }
  }
  if (!rep.ok()) {
    return;
  }
  /* bounding boxes of the other faces: a filter triangulates them only when
   * a listed face comes near */
  for (uint32_t f = 0; f < F; f++) {
    if (!k.faces.live(f) || built[f] == 1) {
      continue;
    }
    FaceMesh<C> &fm = mesh[f];
    for (int i = 0; i < 3; i++) {
      fm.lo[i] = INFINITY;
      fm.hi[i] = -INFINITY;
    }
    FacePoints<C> fp;
    fp.gather(k, FaceRef(f), sk);
    for (const P &x : fp.pts) {
      const auto d = geom::to_double3<C>(x);
      for (int i = 0; i < 3; i++) {
        fm.lo[i] = std::min(fm.lo[i], d[i]);
        fm.hi[i] = std::max(fm.hi[i], d[i]);
      }
    }
  }

  util::Vector<uint32_t> wires; /* edges without faces */
  {
    const auto &ec = k.edges.template get<".e.c">();
    for (uint32_t w = 0; w < k.edges.capacity(); w++) {
      if (k.edges.live(w) && ec[w] == NONE) {
        wires.append(w);
      }
    }
  }
  /* Candidate faces: those that may cross each other in one tree, all others in
   * a second. A face that may cross asks only the second, so permitted pairs
   * are never found, however dense they lie. Without marks all are in `fixed`. */
  FaceBoxes fixed, may;
  for (uint32_t f = 0; f < F; f++) {
    if (!k.faces.live(f)) {
      continue;
    }
    spatial::Box b;
    std::copy_n(mesh[f].lo, 3, b.lo);
    std::copy_n(mesh[f].hi, 3, b.hi);
    if (b.lo[0] <= b.hi[0] && b.lo[1] <= b.hi[1] && b.lo[2] <= b.hi[2]) { /* else it has no points */
      (rule == CrossingRule::Marked && may_cross<C>(k, FaceRef(f)) ? may : fixed).add(b, f);
    }
  }
  if (fixed.size() + may.size() == 0) {
    return;
  }
  fixed.build();
  if (fixed.size() || wires.size() || allowed) { /* else nothing asks it */
    may.build();
  }
  /* the faces whose closed box meets b, ascending; with those that may cross, or without */
  auto faces_near = [&](const spatial::Box &b, bool with_may, util::Vector<uint32_t, 16> &out) {
    out.clear();
    uint64_t looked_at = fixed.near(b, out);
    if (with_may) {
      looked_at += may.near(b, out);
    }
    std::sort(out.begin(), out.end());
    if (work) {
      work->candidates += looked_at;
    }
  };
  auto pos = [&](uint32_t v) -> const P & { return sk.pos(v); };

  CrossingWork *counted = work; /* null while the permitted pairs are listed */
  /* does segment (p, q) of face f meet triangle t of face g other than at
   * shared vertices and along shared edges? */
  auto bad_contact = [&](uint32_t p, uint32_t q, bool pq_boundary, const std::array<uint32_t, 3> &t, const Shared &sh) {
    if (counted) {
      counted->full++;
    }
    return vdetail::bad_contact<C>(
        sk, p, q, pq_boundary, t, [&](uint32_t v) { return sh.vert(v); }, [&](uint32_t a, uint32_t b) { return sh.edge(a, b); });
  };

  /* do faces f and g meet away from what they share? */
  auto faces_meet = [&](uint32_t f, uint32_t g) {
    if (!ensure(f, false) || !ensure(g, false)) {
      return false;
    }
    const FaceMesh<C> &a = mesh[f], &b = mesh[g];
    Shared sh;
    for (uint32_t v : a.verts) {
      if (std::binary_search(b.verts.begin(), b.verts.end(), v)) {
        sh.verts.append(v);
      }
    }
    for (const auto &e : a.edges) {
      if (std::binary_search(b.edges.begin(), b.edges.end(), e)) {
        sh.edges.append(e);
      }
    }
    bool bad = false;
    for (int dir = 0; dir < 2 && !bad; dir++) {
      const FaceMesh<C> &x = dir ? b : a, &y = dir ? a : b;
      for (uint32_t i = 0; i < x.tris.size() && !bad; i++) {
        for (int s = 0; s < 3 && !bad; s++) {
          const uint32_t p = x.tris[i][s], q = x.tris[i][(s + 1) % 3];
          /* a contact needs the segment's box to meet the triangle's */
          const auto dp = geom::to_double3<C>(pos(p)), dq = geom::to_double3<C>(pos(q));
          const double sb[6] = {std::min(dp[0], dq[0]), std::min(dp[1], dq[1]), std::min(dp[2], dq[2]),
                                std::max(dp[0], dq[0]), std::max(dp[1], dq[1]), std::max(dp[2], dq[2])};
          const double yb[6] = {y.lo[0], y.lo[1], y.lo[2], y.hi[0], y.hi[1], y.hi[2]};
          if (!boxes_meet(sb, yb)) {
            continue;
          }
          const std::pair<uint32_t, uint32_t> pe = {std::min(p, q), std::max(p, q)};
          const bool boundary = std::binary_search(x.edges.begin(), x.edges.end(), pe);
          for (uint32_t j = 0; j < y.tris.size() && !bad; j++) {
            if (boxes_meet(sb, y.tbox[j].data())) {
              bad = bad_contact(p, q, boundary, y.tris[j], sh);
            }
          }
        }
      }
    }
    return bad;
  };
  util::Vector<uint32_t, 16> cand;
  /* all faces in ascending order, from both lists, so the reports come in the
   * same order as from one. If all may cross, there is nothing to look for */
  for (int i = 0, j = 0; fixed.size() && (i < fixed.size() || j < may.size());) {
    const bool f_may = i == fixed.size() || (j < may.size() && may.face[j] < fixed.face[i]);
    const FaceBoxes &from = f_may ? may : fixed;
    const int at = f_may ? j++ : i++;
    const uint32_t f = from.face[at];
    faces_near(from.boxes[at], !f_may, cand);
    if (work) {
      work->faces++;
    }
    for (const uint32_t g : cand) {
      if (g <= f) {
        continue;
      }
      if (work) {
        work->pairs++;
      }
      if (faces_meet(f, g)) {
        rep.add(VC::FaceIntersection, ElemKind::Face, f, g, crossing_note<C>(k, FaceRef(f), FaceRef(g)));
      }
    }
  }
  /* the crossings that the rule allows, in the same order. One face's
   * neighbours at a time, so that a full list ends it early in a dense mesh */
  counted = nullptr;
  for (int i = 0; allowed && !allowed->more && i < may.size(); i++) {
    const uint32_t f = may.face[i];
    allowed->searched++;
    cand.clear();
    may.near(may.boxes[i], cand);
    std::sort(cand.begin(), cand.end());
    for (const uint32_t g : cand) {
      if (g <= f) {
        continue;
      }
      allowed->tested++;
      if (faces_meet(f, g)) {
        allowed->add(f, g);
        if (allowed->more) {
          break;
        }
      }
    }
  }

  counted = work;

  /* wires against faces (plan P3b W8, C5) */
  {
    const auto &econt = k.edges.template get<".e.container">();
    const auto &vcont = k.verts.template get<".v.container">();
    for (const uint32_t w : wires) {
      const auto wv = k.edge_verts(EdgeRef(w));
      const uint32_t p = wv[0].i, q = wv[1].i;
      /* the wire's skeleton chain p, interior points, q (plan P4b §12 E) */
      util::Vector<uint32_t, 16> chain;
      chain.append(p);
      for (uint32_t id : sk.interior(EdgeRef(w))) {
        chain.append(id);
      }
      chain.append(q);
      spatial::Box box;
      for (uint32_t id : chain) {
        const auto a = geom::to_double3<C>(pos(id));
        const double d[3] = {a[0], a[1], a[2]};
        box.add(d);
      }
      faces_near(box, true, cand); /* a mark lets no wire through */
      const ident::ContainerRef wc = econt[w];
      for (uint32_t f : cand) {
        if (!ensure(f, false)) {
          continue;
        }
        const FaceMesh<C> &m = mesh[f];
        bool bad = false;
        if (wc.kind() == ident::ContainerKind::Face && wc.index() == f) {
          for (uint32_t i = 0; i + 1 < chain.size() && !bad; i++) {
            bad = !vdetail::embedded_wire_ok<C>(k, chain[i], chain[i + 1], f, sk);
          }
        }
        else {
          /* elsewhere: only shared endpoints, or endpoints embedded in f */
          Shared sh;
          for (const uint32_t e : {std::min(p, q), std::max(p, q)}) {
            const ident::ContainerRef c = vcont[e];
            if (std::binary_search(m.verts.begin(), m.verts.end(), e) ||
                (c.kind() == ident::ContainerKind::Face && c.index() == f))
            {
              sh.verts.append(e);
            }
          }
          std::sort(sh.verts.begin(), sh.verts.end());
          for (uint32_t i = 0; i + 1 < chain.size() && !bad; i++) {
            for (uint32_t j = 0; j < m.tris.size() && !bad; j++) {
              bad = bad_contact(chain[i], chain[i + 1], false, m.tris[j], sh);
            }
            const auto on_f = [&](uint32_t v) { return std::binary_search(sh.verts.begin(), sh.verts.end(), v); };
            bad = bad && !vdetail::wire_leaves_face<C>(k, FaceRef(f), chain[i], chain[i + 1], on_f, sk);
          }
        }
        if (bad) {
          rep.add(VC::WireCrossesFace, ElemKind::Edge, w, f);
          break;
        }
      }
    }
  }

  /* stored regions agree with a fresh build */
  if (!k.regions_dirty) {
    vdetail::check_regions_fresh<C>(k, rep);
  }
}

template void validate_embedding<double>(const Complex<double> &, ValidationReport &, const ValidateFilter *);
template void validate_embedding<float>(const Complex<float> &, ValidationReport &, const ValidateFilter *);
template void validate_embedding<geom::Lattice>(const Complex<geom::Lattice> &, ValidationReport &, const ValidateFilter *);
template void validate_global<double>(const Complex<double> &, ValidationReport &, const ValidateFilter *, CrossingRule, AllowedCrossings *,
                                      CrossingWork *);
template void validate_global<float>(const Complex<float> &, ValidationReport &, const ValidateFilter *, CrossingRule, AllowedCrossings *,
                                     CrossingWork *);
template void validate_global<geom::Lattice>(const Complex<geom::Lattice> &, ValidationReport &, const ValidateFilter *, CrossingRule, AllowedCrossings *,
                                             CrossingWork *);

} // namespace ubertopo::topo
