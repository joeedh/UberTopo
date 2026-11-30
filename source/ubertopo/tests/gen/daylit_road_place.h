#pragma once

/* The daylit-road model (plan P4c §6): the terrain and the placement, in any
 * coordinate type, from a Plan decided in metres (daylit_road.h).
 *
 * build_terrain: the 40 x 40 blocks (P4b's builder), then one transaction
 * gives every edge its drape3 on the heightfield and every block the
 * heightfield as its surface. Lattice sets the frame, skeleton_tol and
 * .g.max_edge_tol in quanta.
 *
 * place_daylit, in one editor transaction:
 *  1. the road (build_road_def) and both sides' daylight (build_daylight),
 *     from the plan's certified fits scaled exactly to frame units;
 *  2. the band of killed blocks, with the edges and vertices only killed
 *     blocks use (a block outside the tile counts as killed);
 *  3. the road's faces, as P4b's;
 *  4. per side, the daylight vertices (round_C of the carrier; the hinge
 *     vertex at a switch, the pinch), the daylight edges with their .e.tol,
 *     the straight cross edges, and one slope face per station interval
 *     (a triangle where it pinches);
 *  5. the tile-edge drape3 pieces (along x = 0 in the west, slanted in the
 *     east) and the north and south conforming faces: the band's staircase
 *     of block edges, the pieces and the daylight edges, on the heightfield.
 * Every face's front is up (counter-clockwise from above, Reversed unset).
 *
 * replace_daylit (edit E2): one transaction that kills what steps 3-5 made
 * and runs them again from another plan, into the same band. */

#include <algorithm>

#include "daylit_road.h"
#include "ubertopo/curves/drape.h"
#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/curve_geom.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/regions.h"

namespace ubertopo::test::gen::dr {

template <geom::CoordType C> struct Model {
  topo::Complex<C> k;
  topo::Journal<C> j;
  std::vector<topo::VertRef> tv; /* block corner (i, j): [j * (kBlocks + 1) + i] */
  std::vector<topo::FaceRef> tf; /* block (i, j): [j * kBlocks + i] */
  PoolRef field;
  /* set by place_daylit */
  PoolRef ref;
  curves::RoadBuild rb;
  curves::DaylightFit fit[2];
  curves::DaylightBuild dl[2];
  std::vector<double> s;                          /* stations, frame units */
  std::vector<std::vector<topo::VertRef>> rv;     /* [station][border] */
  std::vector<std::vector<topo::EdgeRef>> along;  /* [interval][border] */
  std::vector<std::vector<topo::EdgeRef>> across; /* [station][link] */
  std::vector<std::vector<topo::FaceRef>> rf;     /* [interval][link] */
  std::vector<topo::VertRef> dv[2];               /* [side][station] */
  std::vector<topo::EdgeRef> de[2];               /* [side][interval]: daylight edges */
  std::vector<topo::EdgeRef> ce[2];               /* [side][station]: cross edges, none at a pinch */
  std::vector<topo::FaceRef> sf[2];               /* [side][interval]: slope faces */
  topo::EdgeRef west[2], east[2];                 /* [side]: tile-edge pieces */
  topo::FaceRef conform[2];                       /* [side]: 0 south, 1 north */

  static constexpr int ul2 = scale_log2<C>();
  topo::VertRef grid(int i, int j) const
  {
    return tv[j * (kBlocks + 1) + i];
  }
};

namespace place_detail {

/** f in frame units: coefficient k of a quantity of length dimension dim
 * scales by u^(dim - k), the breaks by u. Exact. */
inline curves::Fn1D scale_fn(const curves::Fn1D &f, int ul2, int dim)
{
  util::Vector<double, 2> br;
  util::Vector<curves::Poly, 1> ps;
  for (double b : f.breaks) {
    br.append(std::ldexp(b, ul2));
  }
  for (const curves::Poly &p : f.pieces) {
    util::Vector<double, 8> c;
    for (int k = 0; k < p.size(); k++) {
      c.append(std::ldexp(p.c[k], ul2 * (dim - k)));
    }
    ps.append(curves::Poly::exact(c.data(), c.size()));
  }
  curves::Fn1D out;
  curves::Fn1D::make(br, ps, out);
  return out;
}

inline curves::DaylightFit scale_fit(const curves::DaylightFit &f, int ul2)
{
  curves::DaylightFit o = f;
  o.d = scale_fn(f.d, ul2, 1);
  o.g = scale_fn(f.g, ul2, 0);
  o.switches.clear();
  for (double s : f.switches) {
    o.switches.append(std::ldexp(s, ul2));
  }
  o.knots.clear();
  for (double s : f.knots) {
    o.knots.append(std::ldexp(s, ul2));
  }
  return o;
}

/* a drape3 on @p field from vs[0] to vs[1] of e */
template <geom::CoordType C>
const char *drape_of(const topo::Complex<C> &k, PoolRef field, topo::EdgeRef e, curves::Drape3 &out)
{
  const auto vs = k.edge_verts(e);
  const auto a = geom::to_double3<C>(k.pos(vs[0])), b = geom::to_double3<C>(k.pos(vs[1]));
  return curves::Drape3::make(k.geom, field, a[0], a[1], b[0], b[1], out);
}

} // namespace place_detail

/** The terrain (see the header comment). Ok on success. */
template <geom::CoordType C> topo::EditCode build_terrain(Model<C> &m)
{
  using namespace topo;
  using EC = EditCode;
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    m.k.frame.quantum_log2 = kLatticeQuantumLog2;
  }
  const int ul2 = Model<C>::ul2;
  const PersistentId root = root_id();
  Builder<C> b;
  std::vector<uint32_t> key((kBlocks + 1) * (kBlocks + 1));
  for (int j = 0; j <= kBlocks; j++) {
    for (int i = 0; i <= kBlocks; i++) {
      geom::Point<C> p;
      const double z = std::ldexp(double(terrain_h16(10 * i, 10 * j)), ul2 - 4);
      if (!round_point<C>(litestl::math::double3(std::ldexp(i * kBlock, ul2), std::ldexp(j * kBlock, ul2), z), p)) {
        return EC::BadArgument;
      }
      key[j * (kBlocks + 1) + i] = b.vertex(ident::derive_generator(root, "tv", i, j), p);
    }
  }
  for (int j = 0; j < kBlocks; j++) {
    for (int i = 0; i < kBlocks; i++) {
      const auto g = [&](int a, int c) { return key[c * (kBlocks + 1) + a]; };
      b.face(ident::derive_generator(root, "tf", i, j), {{g(i, j), g(i + 1, j), g(i + 1, j + 1), g(i, j + 1)}});
    }
  }
  BuildReport rep;
  BuildPolicy pol;
  pol.allow_projectable_faces = true;
  RegionReport rr;
  if (!b.build(m.k, rep, pol) || !build_regions(m.k, rr)) {
    return EC::BadArgument;
  }
  m.k.global.template get<".g.skeleton_tol">().set(0, std::ldexp(1.0, kSkeletonTolLog2 + ul2));
  m.k.global.template get<".g.max_edge_tol">().set(0, std::ldexp(1.0, kMaxEdgeTolLog2 + ul2));
  m.tv.assign((kBlocks + 1) * (kBlocks + 1), VertRef());
  m.tf.assign(kBlocks * kBlocks, FaceRef());
  m.k.verts.for_each_live([&](uint32_t x) {
    const PersistentId id = m.k.verts.template get<".id">()[x];
    for (int j = 0; j <= kBlocks; j++) {
      for (int i = 0; i <= kBlocks; i++) {
        if (id == ident::derive_generator(root, "tv", i, j)) {
          m.tv[j * (kBlocks + 1) + i] = VertRef(x);
        }
      }
    }
  });
  m.k.faces.for_each_live([&](uint32_t x) {
    const PersistentId id = m.k.face_id(FaceRef(x));
    for (int j = 0; j < kBlocks; j++) {
      for (int i = 0; i < kBlocks; i++) {
        if (id == ident::derive_generator(root, "tf", i, j)) {
          m.tf[j * kBlocks + i] = FaceRef(x);
        }
      }
    }
  });
  /* the heightfield, the drapes and the surfaces: one transaction */
  EditorOptions opt;
  opt.validate = ValidateMode::None; /* the caller validates */
  Editor<C> ed(m.k, &m.j, nullptr, opt);
  EC c = ed.begin("terrain surfaces");
  if (c != EC::Ok) {
    return c;
  }
  const curves::Heightfield hf = heightfield(ul2);
  if ((c = ed.intern_geom(curves::heightfield_kind(), hf, &m.field)) != EC::Ok) {
    return c;
  }
  std::vector<EdgeRef> es;
  m.k.edges.for_each_live([&](uint32_t e) { es.push_back(EdgeRef(e)); });
  for (const EdgeRef e : es) {
    curves::Drape3 d;
    PoolRef r;
    if (place_detail::drape_of(m.k, m.field, e, d) || (c = ed.intern_geom(curves::drape3_kind(), d, &r)) != EC::Ok ||
        (c = ed.set_edge_curve(e, r, 0, 1)) != EC::Ok)
    {
      ed.rollback();
      return c == EC::Ok ? EC::BadArgument : c;
    }
  }
  for (const FaceRef f : m.tf) {
    if ((c = ed.set_face_surface(f, m.field, false)) != EC::Ok) {
      fprintf(stderr, "build_terrain: %s (%s)\n", edit_code_name(c), ed.report().detail ? ed.report().detail : "");
      ed.rollback();
      return c;
    }
  }
  return ed.commit();
}

namespace place_detail {

/** The placement's steps (see the header comment) inside the caller's
 * transaction; step 2 only if @p kill_band (else the band is already
 * gone). The caller rolls back on failure. */
template <geom::CoordType C> topo::EditCode place_body(topo::Editor<C> &ed, Model<C> &m, const Plan &plan, bool kill_band)
{
  using namespace topo;
  using namespace curves;
  using EC = EditCode;
  const int ul2 = Model<C>::ul2;
  const PersistentId root = root_id();
  auto ok = [](EC c) { return c == EC::Ok; };
  EC c = EC::Ok;
  auto fail = [&](EC code) { return code == EC::Ok ? EC::BadArgument : code; };
  EC ic = EC::Ok;
  auto intern = [&](const KindOps &kind, const auto &def) -> PoolRef {
    PoolRef r;
    const EC e = ed.intern_geom(kind, def, &r);
    if (e != EC::Ok) {
      ic = e;
      return PoolRef{};
    }
    return r;
  };
  /* 1. the road and the daylight */
  if (rt::build_road_def(m.k.geom, intern, plan.def, ul2, m.ref, m.rb) != nullptr) {
    return fail(ic);
  }
  const int nb = int(m.rb.borders.size()), nl = nb - 1;
  m.s.clear();
  for (double s : plan.stations) {
    m.s.push_back(std::ldexp(s, ul2));
  }
  const int ns = int(m.s.size());
  const DaylightParams dp = daylight_params(ul2);
  for (int side = 0; side < 2; side++) {
    const int hk = side == 0 ? 0 : nb - 1;
    m.fit[side] = place_detail::scale_fit(plan.fit[side], ul2);
    if (build_daylight(m.k.geom, intern, m.ref, m.rb.borders[hk], m.rb.heights[hk], sigma_of(side), m.field, dp,
                       std::span<const double>(m.s.data(), m.s.size()), m.fit[side], m.dl[side]) != nullptr)
    {
      return fail(ic);
    }
  }
  /* 2. the band */
  const std::vector<uint8_t> &K = plan.killed;
  auto killed = [&](int i, int j) {
    return i < 0 || j < 0 || i >= kBlocks || j >= kBlocks || K[j * kBlocks + i]; /* outside: killed */
  };
  for (int x = 0; x < kBlocks * kBlocks && kill_band; x++) {
    if (K[x] && !ok(c = ed.kill_face(m.tf[x]))) {
      return fail(c);
    }
  }
  for (int j = 0; j <= kBlocks && kill_band; j++) {
    for (int i = 0; i <= kBlocks; i++) {
      if (i < kBlocks && killed(i, j - 1) && killed(i, j)) {
        if (!ok(c = ed.kill_edge(ed.find_edge(m.grid(i, j), m.grid(i + 1, j))))) {
          return fail(c);
        }
      }
      if (j < kBlocks && killed(i - 1, j) && killed(i, j)) {
        if (!ok(c = ed.kill_edge(ed.find_edge(m.grid(i, j), m.grid(i, j + 1))))) {
          return fail(c);
        }
      }
    }
  }
  for (int j = 0; j <= kBlocks && kill_band; j++) {
    for (int i = 0; i <= kBlocks; i++) {
      if (killed(i - 1, j - 1) && killed(i, j - 1) && killed(i - 1, j) && killed(i, j)) {
        if (!ok(c = ed.kill_vertex(m.grid(i, j)))) {
          return fail(c);
        }
      }
    }
  }
  /* 3. the road, as P4b's */
  auto vertex_at = [&](PoolRef carrier, double s, PersistentId id, VertRef *out) {
    const auto car = curve3(m.k.geom, carrier);
    Vec<3> p;
    car->eval(s, 0, &p);
    geom::Point<C> q;
    if (!round_point<C>(litestl::math::double3(p[0], p[1], p[2]), q)) {
      return EC::BadArgument;
    }
    return ed.make_vertex(q, id, out);
  };
  m.rv.assign(ns, std::vector<VertRef>(nb));
  for (int k = 0; k < nb; k++) {
    for (int i = 0; i < ns; i++) {
      if (!ok(c = vertex_at(m.rb.carriers[k], m.s[i], ident::derive_generator(root, "rv", i, k), &m.rv[i][k]))) {
        return fail(c);
      }
    }
  }
  auto curved_edge = [&](VertRef a, VertRef b, PoolRef carrier, double sa, double sb, EdgeRef *out) {
    EdgeRef e;
    EC r = ed.make_edge(a, b, ident::kNoId, &e);
    if (!ok(r)) {
      return r;
    }
    const bool fwd = m.k.edge_verts(e)[0] == a;
    *out = e;
    return ed.set_edge_curve(e, carrier, fwd ? sa : sb, fwd ? sb : sa);
  };
  m.along.assign(ns - 1, std::vector<EdgeRef>(nb));
  m.across.assign(ns, std::vector<EdgeRef>(nl));
  for (int i = 0; i < ns; i++) {
    for (int k = 0; k < nb; k++) {
      if (i + 1 < ns && !ok(c = curved_edge(m.rv[i][k], m.rv[i + 1][k], m.rb.carriers[k], m.s[i], m.s[i + 1],
                                            &m.along[i][k])))
      {
        return fail(c);
      }
      if (k + 1 < nb && !ok(c = ed.make_edge(m.rv[i][k], m.rv[i][k + 1], ident::kNoId, &m.across[i][k]))) {
        return fail(c);
      }
    }
  }
  auto coedge_in = [&](EdgeRef e, FaceRef f) {
    CoedgeRef out;
    m.k.for_each_radial(e, [&](CoedgeRef x) {
      if (m.k.face_of(x) == f) {
        out = x;
      }
    });
    return out;
  };
  m.rf.assign(ns - 1, std::vector<FaceRef>(nl));
  {
    util::Vector<PoolRef> cross_pc; /* [station * nl + link] */
    for (int i = 0; i < ns; i++) {
      for (int k = 0; k < nl; k++) {
        Segment2 sg;
        const bool fwd = m.k.edge_verts(m.across[i][k])[0] == m.rv[i][k];
        const double t0 = m.rb.borders[k].eval(m.s[i]), t1 = m.rb.borders[k + 1].eval(m.s[i]);
        if (Segment2::make(m.s[i], fwd ? t0 : t1, m.s[i], fwd ? t1 : t0, sg) != nullptr) {
          return fail(EC::BadArgument);
        }
        cross_pc.append(intern(segment2_kind(), sg));
        if (cross_pc[cross_pc.size() - 1].none()) {
          return fail(ic);
        }
      }
    }
    for (int i = 0; i + 1 < ns; i++) {
      for (int k = 0; k < nl; k++) {
        const VertRef loop[4] = {m.rv[i][k], m.rv[i + 1][k], m.rv[i + 1][k + 1], m.rv[i][k + 1]};
        const uint32_t sizes[1] = {4};
        FaceRef f;
        if (!ok(c = ed.make_face(loop, sizes, ident::derive_generator(root, "rf", i, k), 0, ident::kNoId, ident::kNoId,
                                 &f)))
        {
          return fail(c);
        }
        m.rf[i][k] = f;
        const std::pair<CoedgeRef, PoolRef> pcs[4] = {
            {coedge_in(m.along[i][k], f), m.rb.pcurves[k]},
            {coedge_in(m.along[i][k + 1], f), m.rb.pcurves[k + 1]},
            {coedge_in(m.across[i][k], f), cross_pc[i * nl + k]},
            {coedge_in(m.across[i + 1][k], f), cross_pc[(i + 1) * nl + k]},
        };
        if (!ok(c = ed.set_face_surface(f, m.rb.road, false, pcs))) {
          return fail(c);
        }
      }
    }
  }
  /* 4. the daylight and the slopes */
  for (int side = 0; side < 2; side++) {
    const int hk = side == 0 ? 0 : nb - 1;
    const DaylightBuild &dl = m.dl[side];
    auto pinch = [&](int i) { return m.fit[side].d.eval(m.s[i]) == 0; };
    m.dv[side].assign(ns, VertRef());
    m.de[side].assign(ns - 1, EdgeRef());
    m.ce[side].assign(ns, EdgeRef());
    m.sf[side].assign(ns - 1, FaceRef());
    for (int i = 0; i < ns; i++) {
      if (pinch(i)) {
        m.dv[side][i] = m.rv[i][hk];
        continue;
      }
      if (!ok(c = vertex_at(dl.carrier, m.s[i], ident::derive_generator(root, "dv", i, side), &m.dv[side][i])) ||
          !ok(c = ed.make_edge(m.rv[i][hk], m.dv[side][i], ident::kNoId, &m.ce[side][i])))
      {
        return fail(c);
      }
    }
    for (int i = 0; i + 1 < ns; i++) {
      if (!ok(c = curved_edge(m.dv[side][i], m.dv[side][i + 1], dl.carrier, m.s[i], m.s[i + 1], &m.de[side][i])) ||
          !ok(c = ed.set_edge_tol(m.de[side][i], dl.edge_tol[i])))
      {
        return fail(c);
      }
    }
    /* the cross edges' pcurves, from vs[0] to vs[1] (build_daylight's run
     * from the hinge to the daylight) */
    std::vector<PoolRef> cross_pc(ns);
    for (int i = 0; i < ns; i++) {
      if (!m.ce[side][i]) {
        continue;
      }
      cross_pc[i] = dl.cross[i];
      if (m.k.edge_verts(m.ce[side][i])[0] != m.rv[i][hk]) {
        const Segment2 *sg = m.k.geom.template try_get<Segment2Pool>(dl.cross[i]);
        Segment2 rs;
        if (!sg || Segment2::make(sg->p[2], sg->p[3], sg->p[0], sg->p[1], rs) != nullptr) {
          return fail(EC::BadArgument);
        }
        cross_pc[i] = intern(segment2_kind(), rs);
        if (cross_pc[i].none()) {
          return fail(ic);
        }
      }
    }
    for (int i = 0; i + 1 < ns; i++) {
      const VertRef h0 = m.rv[i][hk], h1 = m.rv[i + 1][hk], d0 = m.dv[side][i], d1 = m.dv[side][i + 1];
      std::vector<VertRef> loop;
      if (side == 1) { /* left: hinge forward, out, daylight back */
        loop = {h0, h1, d1, d0};
      }
      else { /* right: daylight forward, in, hinge back */
        loop = {d0, d1, h1, h0};
      }
      loop.erase(std::unique(loop.begin(), loop.end()), loop.end());
      if (loop.size() > 1 && loop.back() == loop.front()) {
        loop.pop_back(); /* a pinch at the loop's start: the duplicate wraps */
      }
      if (loop.size() < 3) {
        return fail(EC::BadArgument);
      }
      const uint32_t sizes[1] = {uint32_t(loop.size())};
      FaceRef f;
      if (!ok(c = ed.make_face(loop, sizes, ident::derive_generator(root, "sf", i, side), 0, ident::kNoId,
                               ident::kNoId, &f)))
      {
        return fail(c);
      }
      m.sf[side][i] = f;
      util::Vector<std::pair<CoedgeRef, PoolRef>, 4> pcs;
      pcs.append({coedge_in(m.along[i][hk], f), m.rb.pcurves[hk]});
      pcs.append({coedge_in(m.de[side][i], f), dl.pcurve});
      for (int q : {i, i + 1}) {
        if (m.ce[side][q]) {
          pcs.append({coedge_in(m.ce[side][q], f), cross_pc[q]});
        }
      }
      if (!ok(c = ed.set_face_surface(f, dl.slope, false, std::span(pcs.data(), pcs.size())))) {
        return fail(c);
      }
    }
  }
  /* 5. the tile-edge pieces and the conforming faces */
  {
    /* the band's boundary, killed blocks on the left (counter-clockwise) */
    auto gid = [](int i, int j) { return j * (kBlocks + 1) + i; };
    std::vector<int> next((kBlocks + 1) * (kBlocks + 1), -1), into((kBlocks + 1) * (kBlocks + 1), 0);
    for (int j = 0; j < kBlocks; j++) {
      for (int i = 0; i < kBlocks; i++) {
        if (!killed(i, j)) {
          continue;
        }
        const int corner[4] = {gid(i, j), gid(i + 1, j), gid(i + 1, j + 1), gid(i, j + 1)};
        const bool kept[4] = {!killed(i, j - 1), !killed(i + 1, j), !killed(i, j + 1), !killed(i - 1, j)};
        for (int e = 0; e < 4; e++) {
          if (kept[e]) {
            next[corner[e]] = corner[(e + 1) % 4];
            into[corner[(e + 1) % 4]]++;
          }
        }
      }
    }
    /* two open paths: the south one from the west edge, the north one from the east */
    std::vector<int> path[2];
    for (int g = 0; g < (kBlocks + 1) * (kBlocks + 1); g++) {
      if (next[g] >= 0 && into[g] == 0) {
        const int i = g % (kBlocks + 1);
        std::vector<int> &p = path[i == 0 ? 0 : 1];
        if (!p.empty() || (i != 0 && i != kBlocks)) {
          return fail(EC::BadArgument);
        }
        for (int x = g, n = 0; x >= 0; x = next[x], n++) {
          if (n > 4 * kBlocks * kBlocks) {
            return fail(EC::BadArgument);
          }
          p.push_back(x);
        }
      }
    }
    if (path[0].empty() || path[1].empty()) {
      return fail(EC::BadArgument);
    }
    auto gv = [&](int g) { return m.tv[g]; };
    auto piece = [&](VertRef a, VertRef b, EdgeRef *out) {
      EC r = ed.make_edge(a, b, ident::kNoId, out);
      Drape3 d;
      PoolRef pr;
      if (!ok(r) || place_detail::drape_of(m.k, m.field, *out, d)) {
        return ok(r) ? EC::BadArgument : r;
      }
      if (!ok(r = ed.intern_geom(drape3_kind(), d, &pr))) {
        return r;
      }
      return ed.set_edge_curve(*out, pr, 0, 1);
    };
    /* south (side 0): the path west to east, up the east piece, the right
     * daylight line east to west, down the west piece */
    {
      const VertRef w = gv(path[0].front()), e = gv(path[0].back());
      if (!ok(c = piece(m.dv[0][0], w, &m.west[0])) || !ok(c = piece(e, m.dv[0][ns - 1], &m.east[0]))) {
        return fail(c);
      }
      std::vector<VertRef> loop;
      for (int g : path[0]) {
        loop.push_back(gv(g));
      }
      for (int i = ns - 1; i >= 0; i--) {
        loop.push_back(m.dv[0][i]);
      }
      const uint32_t sizes[1] = {uint32_t(loop.size())};
      if (!ok(c = ed.make_face(loop, sizes, ident::derive_generator(root, "conform", 0), 0, ident::kNoId, ident::kNoId,
                               &m.conform[0])) ||
          !ok(c = ed.set_face_surface(m.conform[0], m.field, false)))
      {
        return fail(c);
      }
    }
    /* north (side 1): the left daylight line west to east, the east piece,
     * the path east to west, the west piece */
    {
      const VertRef e = gv(path[1].front()), w = gv(path[1].back());
      if (!ok(c = piece(m.dv[1][ns - 1], e, &m.east[1])) || !ok(c = piece(w, m.dv[1][0], &m.west[1]))) {
        return fail(c);
      }
      std::vector<VertRef> loop;
      for (int i = 0; i < ns; i++) {
        loop.push_back(m.dv[1][i]);
      }
      for (int g : path[1]) {
        loop.push_back(gv(g));
      }
      const uint32_t sizes[1] = {uint32_t(loop.size())};
      if (!ok(c = ed.make_face(loop, sizes, ident::derive_generator(root, "conform", 1), 0, ident::kNoId, ident::kNoId,
                               &m.conform[1])) ||
          !ok(c = ed.set_face_surface(m.conform[1], m.field, false)))
      {
        return fail(c);
      }
    }
  }
  return EC::Ok;
}

/** Kills everything place_body made: faces, then edges, then vertices
 * (a daylight vertex at a switch is the hinge vertex, killed once). */
template <geom::CoordType C> topo::EditCode kill_corridor(topo::Editor<C> &ed, Model<C> &m)
{
  using namespace topo;
  using EC = EditCode;
  EC c = EC::Ok;
  auto kill_f = [&](FaceRef f) { return !f || (c = ed.kill_face(f)) == EC::Ok; };
  auto kill_e = [&](EdgeRef e) { return !e || (c = ed.kill_edge(e)) == EC::Ok; };
  std::vector<FaceRef> fs;
  std::vector<EdgeRef> es;
  std::vector<VertRef> vs;
  for (const auto &row : m.rf) {
    fs.insert(fs.end(), row.begin(), row.end());
  }
  for (const auto &row : m.along) {
    es.insert(es.end(), row.begin(), row.end());
  }
  for (const auto &row : m.across) {
    es.insert(es.end(), row.begin(), row.end());
  }
  for (const auto &row : m.rv) {
    vs.insert(vs.end(), row.begin(), row.end());
  }
  for (int side = 0; side < 2; side++) {
    fs.insert(fs.end(), m.sf[side].begin(), m.sf[side].end());
    fs.push_back(m.conform[side]);
    es.insert(es.end(), m.de[side].begin(), m.de[side].end());
    es.insert(es.end(), m.ce[side].begin(), m.ce[side].end());
    es.push_back(m.west[side]);
    es.push_back(m.east[side]);
    for (const VertRef v : m.dv[side]) {
      if (std::find(vs.begin(), vs.end(), v) == vs.end()) {
        vs.push_back(v);
      }
    }
  }
  for (const FaceRef f : fs) {
    if (!kill_f(f)) {
      return c;
    }
  }
  for (const EdgeRef e : es) {
    if (!kill_e(e)) {
      return c;
    }
  }
  for (const VertRef v : vs) {
    if ((c = ed.kill_vertex(v)) != EC::Ok) {
      return c;
    }
  }
  return EC::Ok;
}

template <geom::CoordType C> topo::EditCode in_transaction(topo::Editor<C> &ed, const char *name, auto &&body)
{
  topo::EditCode c = ed.begin(name);
  if (c != topo::EditCode::Ok) {
    return c;
  }
  c = body();
  if (c != topo::EditCode::Ok) {
    ed.rollback();
    return c;
  }
  return ed.commit();
}

} // namespace place_detail

/** The placement (see the header comment), in one transaction; the
 * editor's report says why on failure. */
template <geom::CoordType C> topo::EditCode place_daylit(topo::Editor<C> &ed, Model<C> &m, const Plan &plan)
{
  return place_detail::in_transaction(ed, "place_daylit", [&] { return place_detail::place_body(ed, m, plan, true); });
}

/** Re-places the road from @p plan, in one transaction: kills the corridor
 * and the conforming faces, then places again into the band already
 * killed. @p plan's band must be the one placed (Plan::killed); the caller
 * checks that its footprint fits (footprint_within). */
template <geom::CoordType C> topo::EditCode replace_daylit(topo::Editor<C> &ed, Model<C> &m, const Plan &plan)
{
  return place_detail::in_transaction(ed, "replace_daylit", [&] {
    const topo::EditCode c = place_detail::kill_corridor(ed, m);
    return c != topo::EditCode::Ok ? c : place_detail::place_body(ed, m, plan, false);
  });
}

} // namespace ubertopo::test::gen::dr
