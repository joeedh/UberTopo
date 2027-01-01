#pragma once

/* Random edits through the Editor for the face BVH's tests (plan
 * 2026-11-26-bvh-stage-b W11a, W11b): vertices moved (a building's, which
 * planarity often refuses, and loose triangles' corners, near or far), faces
 * killed and added, edges split, arcs, undo and redo, sensors, a face
 * attribute, wires and side hints; and a random city to edit. */

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

#include "../gen/buildings.h"
#include "curve_fixture.h"
#include "edit_fixture.h"
#include "locate_oracle.h"
#include "splitmix64.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/regions.h"
#include "../ut_test.h"

namespace ubertopo::test::bvh_edits {

using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::grid_of;
using test::I3;

template <geom::CoordType C> uint32_t random_live(SplitMix64 &r, uint32_t cap, auto &&live)
{
  for (int tries = 0; cap && tries < 64; tries++) {
    const uint32_t i = uint32_t(r.below(cap));
    if (live(i)) {
      return i;
    }
  }
  return 0xffffffffu;
}

/* a loose triangle with a corner at grid point @p c; its face, or none */
template <geom::CoordType C> FaceRef add_triangle(Editor<C> &ed, const I3 &c, uint64_t &next_id)
{
  ed.begin("triangle");
  VertRef v[3];
  const I3 d[3] = {{0, 0, 0}, {6, 0, 0}, {0, 5, 3}};
  bool ok = true;
  for (int i = 0; i < 3 && ok; i++) {
    ok = ed.make_vertex(test::pt<C>({c[0] + d[i][0], c[1] + d[i][1], c[2] + d[i][2]}), test::pid(next_id++), &v[i]) ==
         EditCode::Ok;
  }
  for (int i = 0; i < 3 && ok; i++) {
    ok = ed.make_edge(v[i], v[(i + 1) % 3]) == EditCode::Ok;
  }
  const uint32_t sizes[1] = {3};
  FaceRef f;
  ok = ok && ed.make_face(v, sizes, test::pid(next_id++), 0, ident::kNoId, ident::kNoId, &f) == EditCode::Ok;
  return ed.commit() == EditCode::Ok && ok ? f : FaceRef();
}

/* the vertices of face @p f, once each */
template <geom::CoordType C> std::vector<uint32_t> face_verts(const Complex<C> &k, FaceRef f)
{
  std::vector<uint32_t> vs;
  k.for_each_loop(f, [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef c) { vs.push_back(k.start_vert(c).i); }); });
  std::sort(vs.begin(), vs.end());
  vs.erase(std::unique(vs.begin(), vs.end()), vs.end());
  return vs;
}

/* Makes one random edit, picked from the first @p kinds kinds, and returns which kind it was. */
constexpr int kEditKinds = 12;
template <geom::CoordType C> int random_edit(Editor<C> &ed, SplitMix64 &r, uint64_t &next_id, int kinds = kEditKinds)
{
  Complex<C> &k = ed.complex();
  const int kind = int(r.below(uint64_t(kinds)));
  const auto vlive = [&](uint32_t v) { return k.verts.live(v); };
  const auto flive = [&](uint32_t f) { return k.faces.live(f); };
  const auto elive = [&](uint32_t e) { return k.edges.live(e); };
  switch (kind) {
    case 0: { /* move a vertex a little (a building's: planarity often refuses) */
      const uint32_t v = random_live<C>(r, k.verts.capacity(), vlive);
      if (v != 0xffffffffu) {
        I3 g = grid_of<C>(k.pos(VertRef(v)));
        for (size_t i = 0; i < 3; i++) {
          g[i] += r.range(-3, 3);
        }
        (void)ed.set_position(VertRef(v), test::pt<C>(g));
      }
      break;
    }
    case 1: { /* move a loose triangle's corner, near or far */
      const uint32_t f = random_live<C>(r, k.faces.capacity(), flive);
      if (f != 0xffffffffu) {
        const std::vector<uint32_t> vs = face_verts<C>(k, FaceRef(f));
        if (vs.size() == 3) {
          const int64_t far = r.below(3) == 0 ? 400 : 4;
          I3 g = grid_of<C>(k.pos(VertRef(vs[size_t(r.below(3))])));
          for (size_t i = 0; i < 3; i++) {
            g[i] += r.range(-far, far);
          }
          (void)ed.set_position(VertRef(vs[0]), test::pt<C>(g));
        }
      }
      break;
    }
    case 2: { /* kill a face */
      const uint32_t f = random_live<C>(r, k.faces.capacity(), flive);
      if (f != 0xffffffffu) {
        (void)ed.kill_face(FaceRef(f));
      }
      break;
    }
    case 3: { /* split an edge at its middle, when that is a grid point */
      const uint32_t e = random_live<C>(r, k.edges.capacity(), elive);
      if (e != 0xffffffffu && k.edges.template get<".e.curve">()[e].none()) {
        const auto vs = k.edge_verts(EdgeRef(e));
        const I3 a = grid_of<C>(k.pos(vs[0])), b = grid_of<C>(k.pos(vs[1]));
        I3 m;
        bool ok = true;
        for (size_t i = 0; i < 3; i++) {
          ok = ok && (a[i] + b[i]) % 2 == 0;
          m[i] = (a[i] + b[i]) / 2;
        }
        if (ok) {
          (void)ed.split_edge(EdgeRef(e), test::pt<C>(m));
        }
      }
      break;
    }
    case 4: { /* an arc on an edge */
      const uint32_t e = random_live<C>(r, k.edges.capacity(), elive);
      if (e != 0xffffffffu) {
        const auto vs = k.edge_verts(EdgeRef(e));
        litestl::attr::PoolRef a;
        double s = 0;
        if (test::arc_carrier(ed, vs[0], vs[1], 0.2 + 0.1 * double(r.below(5)), &a, &s) == EditCode::Ok) {
          (void)ed.set_edge_curve(EdgeRef(e), a, 0, s);
        }
      }
      break;
    }
    case 5:
      (void)ed.undo();
      break;
    case 6:
      (void)ed.redo();
      break;
    case 7: { /* a new triangle somewhere */
      I3 c;
      for (size_t i = 0; i < 3; i++) {
        c[i] = r.range(-40, 400);
      }
      (void)add_triangle<C>(ed, c, next_id);
      break;
    }
    case 8: { /* a lone vertex (a sensor), moved */
      VertRef v;
      if (ed.make_vertex(test::pt<C>({r.range(0, 300), r.range(0, 300), 900}), test::pid(next_id++), &v) == EditCode::Ok) {
        (void)ed.set_position(v, test::pt<C>({r.range(0, 300), r.range(0, 300), 901}));
      }
      break;
    }
    case 9: { /* a face attribute that T(f) doesn't read */
      const int ci = k.faces.group().index_of("tag");
      const uint32_t f = random_live<C>(r, k.faces.capacity(), flive);
      if (ci >= 0 && f != 0xffffffffu) {
        const int32_t v = int32_t(r.below(1000));
        uint8_t bytes[sizeof(v)];
        std::memcpy(bytes, &v, sizeof(v));
        (void)ed.set_attr(Grp::Faces, f, uint32_t(ci), bytes);
      }
      break;
    }
    case 10: { /* a wire between two new vertices */
      ed.begin("wire");
      VertRef a, b;
      const I3 p = {r.range(0, 300), r.range(0, 300), 700};
      if (ed.make_vertex(test::pt<C>(p), test::pid(next_id++), &a) == EditCode::Ok &&
          ed.make_vertex(test::pt<C>({p[0] + 9, p[1] + 2, 703}), test::pid(next_id++), &b) == EditCode::Ok) {
        (void)ed.make_edge(a, b);
      }
      (void)ed.commit();
      break;
    }
    case 11: { /* a side hint: the face's side, not its geometry */
      const uint32_t f = random_live<C>(r, k.faces.capacity(), flive);
      if (f != 0xffffffffu) {
        (void)ed.set_side_hint(FaceRef(f), int(r.below(2)), test::pid(next_id++));
      }
      break;
    }
  }
  return kind;
}

/* a random city with a face column "tag", and an editor that doesn't
 * validate (the edits are random) */
template <geom::CoordType C> struct City {
  test::Fixture<C> fx;
  uint64_t next_id = 1u << 20;
  bool built; /* before the editor: it reads the schema */
  Editor<C> ed;
  City(uint64_t seed, int buildings) : built(build(seed, buildings)), ed(fx.k, &fx.j)
  {
    UT_CHECK(built);
    ed.options().validate = ValidateMode::None;
  }
  bool build(uint64_t seed, int buildings)
  {
    test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("bvh update")));
    test::gen::random_city(m, seed, buildings);
    BuildReport br;
    RegionReport rr;
    const bool ok = m.b.build(fx.k, br, m.policy) && build_regions(fx.k, rr);
    fx.k.faces.group().template ensure<litestl::attr::Column<int32_t>>("tag");
    return ok;
  }
};

} // namespace ubertopo::test::bvh_edits
