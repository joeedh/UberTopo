#pragma once

/* The filtered check for crossing faces and wires as it was before the cheap
 * pair test (plan 2026-12-28-faster-set-positions): every pair of triangles
 * whose boxes meet gets the full test, from both of its faces. Slow, and kept
 * as it was, so that validate_global_grid can be compared with it. It leaves
 * out the last step, the stored regions. */

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <unordered_map>

#include "ubertopo/topo/face_grid.h"
#include "ubertopo/topo/validate.h"
#include "ubertopo/topo/validate_detail.h"

namespace ubertopo::test::crossing_reference {

using namespace ubertopo::topo;
namespace util = litestl::util;
using ident::ElemKind;
using VC = ValidateCode;

using Tri = std::array<uint32_t, 3>;
using Box = FaceGrid::Box;

template <geom::CoordType C> Box tri_box(const Skeleton<C> &k, const Tri &t)
{
  Box b;
  for (int i = 0; i < 3; i++) {
    b.lo[i] = INFINITY;
    b.hi[i] = -INFINITY;
  }
  for (uint32_t v : t) {
    const auto d = geom::to_double3<C>(k.pos(v));
    for (int i = 0; i < 3; i++) {
      b.lo[i] = std::min(b.lo[i], d[i]);
      b.hi[i] = std::max(b.hi[i], d[i]);
    }
  }
  return b;
}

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

template <geom::CoordType C>
void crossings_by_reference(const Complex<C> &k, ValidationReport &rep, const ValidateFilter &flt, const FaceGrid &grid)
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
  std::unordered_map<uint32_t, util::Vector<Tri>> tris;
  std::unordered_map<uint32_t, bool> fails; /* faces that don't triangulate */
  for (uint32_t f : flt.faces) {
    if (!k.faces.live(f)) {
      continue;
    }
    if (!vdetail::face_checks_and_tris<C>(k, f, true, rep, tris[f], sk, tc)) {
      fails[f] = true;
    }
  }
  if (!rep.ok()) {
    return;
  }
  auto tris_of = [&](uint32_t g) -> const util::Vector<Tri> * {
    if (fails.count(g)) {
      return nullptr;
    }
    auto it = tris.find(g);
    if (it != tris.end()) {
      return &it->second;
    }
    ValidationReport dummy;
    util::Vector<Tri> &slot = tris[g]; /* map nodes don't move: the pointer stays valid */
    if (!vdetail::face_checks_and_tris<C>(k, g, false, dummy, slot, sk, tc)) {
      tris.erase(g);
      fails[g] = true; /* an unlisted face that doesn't triangulate isn't this edit's problem */
      return nullptr;
    }
    return &slot;
  };
  /* triangle ti of a large face (its grid record has only the boxes), in
   * this pass's ids: read by index from the cache's T(g). Every corner of a
   * face that isn't curved is a vertex, its coedge's start; a curved face's
   * are mapped through this pass's T(g), which reads the same entry */
  Tri large_buf;
  auto large_tri = [&](uint32_t g, const FaceGrid::Rec &r, uint32_t ti) -> const Tri * {
    if (r.curved) {
      const util::Vector<Tri> *t = tris_of(g);
      return t && ti < uint32_t(t->size()) ? &(*t)[ti] : nullptr;
    }
    const TessFace<C> e = tc->face(g);
    if (ti >= uint32_t(e.tris.size())) {
      return nullptr;
    }
    for (int i = 0; i < 3; i++) {
      large_buf[size_t(i)] = k.start_vert(CoedgeRef(e.coedges[e.tris[ti][i]])).i;
    }
    return &large_buf;
  };
  /* does triangle tf of face f meet triangle tg of face g away from shared
   * vertices and edges? (each triangle's edges against the other) */
  auto tri_pair_bad = [&](uint32_t f, const Tri &tf, uint32_t g, const Tri &tg) {
    auto sv = [&](uint32_t v) {
      return vdetail::skel_point_on_face<C>(k, sk, v, f) && vdetail::skel_point_on_face<C>(k, sk, v, g);
    };
    auto se = [&](uint32_t a, uint32_t b) {
      return vdetail::skel_segment_on_face<C>(k, sk, a, b, f) && vdetail::skel_segment_on_face<C>(k, sk, a, b, g);
    };
    for (int dir = 0; dir < 2; dir++) {
      const Tri &x = dir ? tg : tf, &y = dir ? tf : tg;
      const uint32_t xf = dir ? g : f;
      for (int s = 0; s < 3; s++) {
        const uint32_t p = x[s], q = x[(s + 1) % 3];
        if (vdetail::bad_contact<C>(sk, p, q, vdetail::skel_segment_on_face<C>(k, sk, p, q, xf), y, sv, se)) {
          return true;
        }
      }
    }
    return false;
  };

  /* 2. face-face contact around each listed face */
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
  for (uint32_t f : flt.faces) {
    if (!k.faces.live(f) || ValidateFilter::has(flt.kept, f)) {
      continue;
    }
    const util::Vector<Tri> *tf_list = tris_of(f);
    if (!tf_list) {
      continue;
    }
    for (const Tri &tf : *tf_list) {
      const Box b = tri_box<C>(sk, tf);
      cand.clear();
      grid.query(b, [&](const FaceGrid::Entry &x) {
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
      auto report = [&](uint32_t g) {
        if (bad_pairs.insert({std::min(f, g), std::max(f, g)}).second) {
          crossed.append(g);
        }
      };
      auto known_bad = [&](uint32_t g) { return bad_pairs.count({std::min(f, g), std::max(f, g)}) != 0; };
      for (uint32_t g : cand.faces) {
        if (known_bad(g) || !k.faces.live(g)) {
          continue;
        }
        const util::Vector<Tri> *tg_list = tris_of(g);
        if (!tg_list) {
          continue;
        }
        for (const Tri &tg : *tg_list) {
          if (b.overlaps(tri_box<C>(sk, tg)) && tri_pair_bad(f, tf, g, tg)) {
            report(g);
            break;
          }
        }
      }
      for (const auto &[g, ti] : cand.tris) {
        const FaceGrid::Rec *r = grid.face_rec(g);
        if (known_bad(g) || !r || ti >= uint32_t(r->tri_boxes.size())) {
          continue;
        }
        const Tri *tg = large_tri(g, *r, ti);
        if (tg && b.overlaps(r->tri_boxes[ti]) && tri_pair_bad(f, tf, g, *tg)) {
          report(g);
        }
      }
      /* by face: which faces are entered by triangles depends on the cell size */
      Candidates::uniq(crossed);
      for (uint32_t g : crossed) {
        rep.add(VC::FaceIntersection, ElemKind::Face, std::min(f, g), std::max(f, g));
      }
    }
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
        const util::Vector<Tri> *tg_list = large ? nullptr : tris_of(g);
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
            const Tri *t = large_tri(g, *r, ti);
            if (t && test(*t, r->tri_boxes[ti])) {
              bad = true;
              break;
            }
          }
        }
        else {
          for (const Tri &t : *tg_list) {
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
}

} // namespace ubertopo::test::crossing_reference
