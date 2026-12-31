/* ops::chamfer: UVs and other corner values on trimmed faces, chamfers and end faces. What is expected is computed from the
 * places of the corners, never with the operator's own sources. */

#include <cstring>

#include "support/chamfer_uv.h"
#include "support/curve_fixture.h"
#include "ubertopo/topo/edit/journal.h"

using namespace chamfer_test;
using geom::Lattice;
using litestl::math::float2;
using ops::ChamferCornerMaterial;
using ops::ChamferInput;
using ops::ChamferMaterial;
using From = ops::ChamferMaterial::From;

namespace {

/* Chamfers a body with a linear map on each face, and checks all corners of the result. */
template <geom::CoordType C>
bool check_linear(const Shape &s, const BuildHow &how, const std::function<std::vector<EdgeRef>(const Body<C> &)> &edges,
                  double a, double b, const char *what, Seen &seen, From end = From::Automatic)
{
  return check_uvs<C>(s, how, ops::ChamferCornerStyle::Automatic, end,
                      [&](const Body<C> &body) { return body.input(edges(body), a, b); }, what, seen);
}

template <geom::CoordType C> std::function<std::vector<EdgeRef>(const Body<C> &)> between(std::vector<std::array<D3, 2>> list)
{
  return [list](const Body<C> &b) {
    std::vector<EdgeRef> out;
    for (const auto &[p, q] : list) {
      const EdgeRef e = b.edge(p, q);
      UT_CHECK(bool(e));
      out.push_back(e);
    }
    return out;
  };
}

template <geom::CoordType C> void test_linear()
{
  Seen seen;
  const auto all = [](const Body<C> &b) { return b.all_edges(); };
  UT_CHECK(check_linear<C>(box(4, 5, 6), rounded(), between<C>({{{{0, 0, 0}, {4, 0, 0}}}}), 1, 0.5, "box, one edge", seen));
  UT_CHECK(check_linear<C>(box(4, 5, 6), rounded(), all, 1, 0, "box, all edges", seen));
  /* the top and bottom are concave: an L and a star */
  const Shape l = prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 5);
  UT_CHECK(check_linear<C>(l, rounded(), all, 0.75, 0, "L, all edges", seen));
  const int before = seen.longer;
  UT_CHECK(check_linear<C>(l, rounded(), between<C>({{{{4, 4, 0}, {4, 4, 5}}}}), 1, 0.5, "L, the inner edge", seen));
  UT_CHECK(check_linear<C>(l, rounded(), between<C>({{{{4, 4, 5}, {8, 4, 5}}}, {{{4, 4, 5}, {4, 8, 5}}}}), 1, 0.5, "L, inner rim", seen));
  std::vector<std::array<double, 2>> star;
  for (int i = 0; i < 10; i++) {
    star.push_back({(i % 2 ? 4 : 8) * std::cos(0.62831853 * i), (i % 2 ? 4 : 8) * std::sin(0.62831853 * i)});
  }
  UT_CHECK(check_linear<C>(prism(star, 5), rounded(), all, 0.25, 0, "star", seen));
  /* a hole, whose rim gets longer */
  const Shape frame = *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4);
  UT_CHECK(check_linear<C>(frame, rounded(), all, 0.75, 0, "frame, all edges", seen));
  UT_CHECK(check_linear<C>(frame, rounded(), between<C>({{{{4, 4, 0}, {4, 4, 4}}}}), 1, 0.5, "frame, in the hole", seen));
  UT_CHECK(check_linear<C>(frame, rounded(), between<C>({{{{4, 4, 4}, {8, 4, 4}}}, {{{0, 0, 4}, {0, 12, 4}}}}), 1, 0.5, "frame, rims", seen));
  UT_CHECK(seen.longer > before);
  UT_CHECK(check_linear<C>(house(), rounded(), all, 0.25, 0, "house", seen));
  /* turned, with faces that aren't exactly flat after rounding */
  for (int i = 0; i < 6; i++) {
    UT_CHECK(check_linear<C>(i % 2 ? l : house(), rounded(turned(0.3 + i)), all, 0.25, 0, "turned", seen));
  }
  /* some faces look inwards */
  BuildHow how = rounded();
  how.inwards = [](uint32_t f) { return f % 3 == 1; };
  UT_CHECK(check_linear<C>(box(4, 5, 6), how, all, 1, 0, "box, some faces turned", seen));
  UT_CHECK(check_linear<C>(roof(), rounded(), between<C>({{{{0, 0, 4}, {4, 0, 4}}}}), 1, 0, "roof", seen));
  UT_CHECK(check_linear<C>(roof(), rounded(), between<C>({{{{0, 0, 4}, {4, 0, 4}}}}), 0.5, 0.25, "roof", seen));
  for (const From side : {From::SideA, From::SideB}) {
    UT_CHECK(check_linear<C>(roof(), rounded(), between<C>({{{{0, 0, 4}, {4, 0, 4}}}}), 0.5, 0.25, "roof, one side", seen, side));
  }
  UT_CHECK(seen.other_side == 1);
  UT_CHECK(seen.ends >= 2 && seen.holes > 0 && seen.longer > 0 && seen.unfolded > 100);
}

/* On the lattice, tips where the plan has to be made again with joined points. */
void test_joined_points()
{
  Seen seen;
  int done = 0;
  for (int i = 0; i < 40; i++) {
    const int sides = 5 + i % 5;
    const Shape s = pyramid(sides, 6, 7);
    const BuildHow how = rounded(turned(0.1 + 0.075 * i));
    const D3 tip = how.map(s.verts[size_t(sides)]);
    done += check_linear<Lattice>(s, how, [&](const Body<Lattice> &b) { return b.edges_at(b.vert(tip)); }, 0.1 + 0.02 * i, 0,
                                  "tip", seen);
  }
  UT_CHECK(done == 40);
}

/* Values that are the same on both sides of an edge stay the same to the last bit, so UV islands stay in one piece. Other
 * corners aren't touched, and a corner without values doesn't spoil those of others. */
template <geom::CoordType C> void test_shared()
{
  const Shape frame = *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4);
  int compared = 0;
  for (int round = 0; round < 12; round++) {
    std::mt19937 rng(uint32_t(100 + round));
    const BuildHow how = rounded(round % 2 ? turned(0.2 * round) : Map());
    std::map<PersistentId, float2> of_vert;
    std::set<PersistentId> unset;
    Body<C> b(round % 3 ? frame : house(), how, true, [&](topo::Complex<C> &k) {
      k.verts.for_each_live([&](uint32_t v) {
        of_vert[k.vert_id(VertRef(v))] = float2(float(rng() % 100000) / 977, float(rng() % 100000) / 3331);
      });
      k.faces.for_each_live([&](uint32_t f) {
        if (rng() % 5 == 0) {
          unset.insert(k.face_id(FaceRef(f)));
        }
      });
      auto &uv = column<float2>(k, Grp::Coedges, "uv", float2(NAN, NAN));
      each_corner(k, [&](PersistentId f, PersistentId v, CoedgeRef c) {
        if (!unset.count(f)) {
          uv.set(c.i, of_vert.at(v));
        }
      });
    });
    std::vector<EdgeRef> edges;
    for (const EdgeRef e : b.all_edges()) {
      if (rng() % 3 == 0) {
        edges.push_back(e);
      }
    }
    const auto old = corner_values<float2>(b.k, "uv");
    const Picture before = picture<C>(b.k);
    const auto r = checked<C>(b, b.input(edges, 0.5, 0.3), "shared");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    const auto now = corner_values<float2>(b.k, "uv");
    int apart = 0, touched = 0, holes = 0, outside = 0;
    for (const auto &[id, e] : picture<C>(b.k).edges) {
      if (!before.edges.count(id) || unset.count(e.faces[0]) || unset.count(e.faces[1])) {
        continue;
      }
      for (const PersistentId v : e.ends) {
        const float2 x = now.at({e.faces[0], v}), y = now.at({e.faces[1], v});
        apart += std::memcmp(&x, &y, sizeof x) != 0;
        compared++;
      }
    }
    for (const auto &[key, x] : now) {
      const auto it = old.find(key);
      touched += it != old.end() && std::memcmp(&it->second, &x, sizeof x) != 0;
      if (before.faces.count(key.first)) {
        holes += std::isnan(x[0]) != (unset.count(key.first) > 0);
        /* The house is convex, so new corners lie inside the old faces, and their values between those of the old corners. */
        float least = INFINITY, most = -INFINITY;
        for (auto o = old.lower_bound({key.first, {}}); o != old.end() && o->first.first == key.first; ++o) {
          least = std::min(least, o->second[0]);
          most = std::max(most, o->second[0]);
        }
        outside += round % 3 == 0 && (x[0] < least - 0.01f || x[0] > most + 0.01f);
      }
    }
    UT_CHECK(apart == 0 && touched == 0 && holes == 0 && outside == 0);
  }
  UT_CHECK(compared > 150);

  /* One corner has no values. The new corner on an edge that doesn't end there has. */
  Body<C> b(box(4, 5, 6), {}, true, [](topo::Complex<C> &k) {
    auto &uv = column<float2>(k, Grp::Coedges, "uv", float2(1, 2));
    each_corner(k, [&](PersistentId f, PersistentId v, CoedgeRef c) {
      if (f == face_name(4) && v == vert_name(6)) {
        uv.set(c.i, float2(NAN, NAN));
      }
    });
  });
  UT_CHECK(b.run(b.input({b.edge({0, 0, 6}, {4, 0, 6}), b.edge({0, 0, 6}, {0, 5, 6})}, 1)).refusal == ChamferRefusal::None);
  const Picture p = picture<C>(b.k);
  int seen = 0;
  for (const auto &[key, x] : corner_values<float2>(b.k, "uv")) {
    if (key.first == face_name(4) && len(sub(p.verts.at(key.second), {0, 0, 6})) > 2) {
      const D3 at = p.verts.at(key.second);
      const bool on_y = std::fabs(at[1] - 5) < 0.01, corner = on_y && std::fabs(at[0] - 4) < 0.01;
      const bool on_x = std::fabs(at[0] - 4) < 0.01;
      seen++;
      /* both edges beside the chamfers end in the corner without values */
      UT_CHECK(std::isnan(x[0]) == (corner || on_x || on_y));
    }
    else if (!std::isnan(x[0])) {
      UT_CHECK(std::fabs(x[0] - 1) < 1e-6 && std::fabs(x[1] - 2) < 1e-6);
    }
  }
  UT_CHECK(seen == 3);

  /* All edges of a cube: the new corners of its top lie on the diagonals, one of which divides it into two triangles. A
   * corner that isn't on that diagonal counts only for the new corner next to it. */
  std::multiset<int> without;
  for (const D3 &empty : {D3{0, 0, 4}, D3{4, 0, 4}, D3{4, 4, 4}, D3{0, 4, 4}}) {
    Body<C> cube(box(4, 4, 4), {}, true, [&](topo::Complex<C> &k) {
      auto &x = column<double>(k, Grp::Coedges, "x", 1.0);
      each_corner(k, [&](PersistentId, PersistentId, CoedgeRef c) {
        x.set(c.i, len(sub(place<C>(k, k.start_vert(c)), empty)) < 0.01 ? double(NAN) : 1.0);
      });
    });
    UT_CHECK(cube.run(cube.input(cube.all_edges(), 1)).refusal == ChamferRefusal::None);
    int n = 0;
    for (const auto &[key, x] : corner_values<double>(cube.k, "x")) {
      n += key.first == face_name(4) && std::isnan(x);
    }
    without.insert(n);
  }
  UT_CHECK((without == std::multiset<int>{1, 1, 4, 4}));
}

/* Columns of corners that can't be interpolated copy the nearest corner: along the edge, or of the whole face. */
template <geom::CoordType C> void test_nearest()
{
  Body<C> b(box(4, 5, 6), {}, true, [](topo::Complex<C> &k) {
    auto &number = column<uint32_t>(k, Grp::Coedges, "number");
    auto &half = column<float>(k, Grp::Coedges, "half");
    each_corner(k, [&](PersistentId, PersistentId, CoedgeRef c) {
      number.set(c.i, 10 + c.i);
      half.set(c.i, float(c.i));
    });
  });
  const Picture before = picture<C>(b.k);
  const auto old = corner_values<uint32_t>(b.k, "number");
  /* once a distance is over half of an edge, its far end is nearer */
  std::vector<ChamferEdge> in = b.input({b.edge({0, 0, 0}, {0, 5, 0})}, 3);
  in.push_back(b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 1)[0]);
  const auto r = checked<C>(b, in, "nearest");
  UT_CHECK(r.refusal == ChamferRefusal::None);
  const Picture now = picture<C>(b.k);
  int far = 0, made = 0;
  for (const auto &[key, x] : corner_values<uint32_t>(b.k, "number")) {
    if (!before.faces.count(key.first)) {
      continue;
    }
    const D3 at = now.verts.at(key.second);
    double least = 1e30;
    PersistentId nearest, start;
    for (const auto &[k, y] : old) {
      const double d = len(sub(before.verts.at(k.second), at));
      if (k.first == key.first && d < least - 1e-3) {
        least = d;
        nearest = k.second;
      }
    }
    made += !before.verts.count(key.second);
    for (const auto &c : r.corners) {
      for (const PersistentId v : c.verts) {
        start = v == key.second ? c.vertex : start;
      }
    }
    far += !(start == ident::kNoId) && !(nearest == start);
    UT_CHECK(x == old.at({key.first, nearest}));
  }
  UT_CHECK(made > 6 && far > 0);
}

/* The editor's rules for corners between others apply: a default, a function, and one that fails. */
bool any_of(litestl::attr::ColumnBase &col, const litestl::attr::MixBatch &m, const topo::PropEventInfo &info)
{
  UT_CHECK(info.event == topo::PropEvent::Interp && info.group == Grp::Coedges);
  for (uint32_t t = 0; t < m.targets.size(); t++) {
    uint8_t out = 0;
    for (uint32_t s = m.offsets[t]; s < m.offsets[t + 1]; s++) {
      uint8_t x = 0;
      col.get_bytes(m.sources[s], &x);
      out |= x;
    }
    col.set_bytes(m.targets[t], &out);
  }
  return true;
}
bool fails(litestl::attr::ColumnBase &, const litestl::attr::MixBatch &, const topo::PropEventInfo &)
{
  return false;
}
template <geom::CoordType C> void test_rules()
{
  for (const bool bad : {false, true}) {
    Body<C> b(box(4, 5, 6), {}, true, [](topo::Complex<C> &k) {
      auto &pin = column<uint8_t>(k, Grp::Coedges, "pin");
      auto &bits = column<uint8_t>(k, Grp::Coedges, "bits");
      each_corner(k, [&](PersistentId, PersistentId v, CoedgeRef c) {
        pin.set(c.i, 1);
        bits.set(c.i, v == vert_name(0) ? 1 : v == vert_name(1) ? 2 : 4);
      });
    });
    topo::PropagationRules rules;
    topo::ColumnRule pin, bits;
    pin.group = bits.group = Grp::Coedges;
    pin.name = "pin";
    pin.interp = litestl::attr::MixPolicy::SetDefault;
    bits.name = "bits";
    bits.interp = litestl::attr::MixPolicy::Custom;
    bits.custom = bad ? fails : any_of;
    rules.add(pin);
    rules.add(bits);
    topo::EditorOptions o;
    o.validate = topo::ValidateMode::OnCommit;
    b.ed = std::make_unique<topo::Editor<C>>(b.k, &b.j, &rules, o);
    const PersistentId h0 = content_hash(b.k);
    const auto r = b.run(b.input({b.edge({0, 0, 0}, {0, 5, 0})}, 1));
    if (bad) {
      UT_CHECK(r.refusal == ChamferRefusal::Edit && r.issue.code == EditCode::PropagationFailed && content_hash(b.k) == h0 &&
               b.j.undo_count() == 0);
      continue;
    }
    UT_CHECK(r.refusal == ChamferRefusal::None);
    const auto pins = corner_values<uint8_t>(b.k, "pin"), masks = corner_values<uint8_t>(b.k, "bits");
    const Picture now = picture<C>(b.k);
    int between = 0;
    for (const auto &[key, x] : pins) {
      const bool made = std::none_of(r.corners.begin(), r.corners.end(), [&](const auto &c) { return c.vertex == key.second; }) &&
                        std::any_of(r.corners.begin(), r.corners.end(), [&](const auto &c) {
                          return std::find(c.verts.begin(), c.verts.end(), key.second) != c.verts.end();
                        });
      UT_CHECK(x == (made ? 0 : 1));
      const D3 at = now.verts.at(key.second);
      if (made && std::fabs(at[1]) < 0.01 && std::fabs(at[2]) < 0.01 && !(key.first == r.chamfers[0].face)) {
        between++; /* on the edge from vertex 0 to vertex 1 */
        UT_CHECK(masks.at(key) == 3);
      }
    }
    UT_CHECK(between == 2);
  }
}

/* A face with a curved edge that no chamfer touches: some corners of its triangles are on the curve. */
template <geom::CoordType C> void test_curved()
{
  const std::vector<D3> top = {{0, 0, 4}, {8, 0, 4}, {8, 6, 4}, {6, 8, 4}, {0, 8, 4}};
  Shape s;
  s.verts = top;
  for (D3 p : top) {
    p[2] = 0;
    s.verts.push_back(p);
  }
  /* a prism without the side below the curved edge, and without a bottom */
  s.faces = {{{0, 1, 2, 3, 4}}, {{5, 6, 1, 0}}, {{6, 7, 2, 1}}, {{8, 9, 4, 3}}, {{9, 5, 0, 4}}};
  Body<C> b(s, rounded(), false, [&](topo::Complex<C> &k) {
    auto &one = column<double>(k, Grp::Coedges, "one", 1.0);
    auto &at = column<double2>(k, Grp::Coedges, "at");
    each_corner(k, [&](PersistentId, PersistentId, CoedgeRef c) {
      const D3 p = place<C>(k, k.start_vert(c));
      one.set(c.i, 1);
      at.set(c.i, double2(p[0], p[1]));
    });
  });
  UT_CHECK(b.built);
  litestl::attr::PoolRef arc;
  double length = 0;
  const EdgeRef e = b.edge(top[2], top[3]);
  const auto vs = b.k.edge_verts(e);
  UT_CHECK(test::arc_carrier<C>(*b.ed, vs[0], vs[1], 0.4, &arc, &length) == EditCode::Ok);
  topo::EditorOptions o;
  o.validate = topo::ValidateMode::OnCommit;
  topo::Editor<C> &ed = *b.ed;
  const EditCode set = ed.set_edge_curve(e, arc, 0, length);
  UT_CHECK(set == EditCode::Ok);
  if (set != EditCode::Ok) {
    fprintf(stderr, "  set_edge_curve: %s\n", topo::edit_code_name(set));
    return;
  }
  UT_CHECK(ed.tess().face(b.face(face_name(0)).i).pts.size() > 5);
  /* the corner between both chamfers moves far inside, close to the curve */
  std::vector<ChamferEdge> in = b.input({b.edge(top[0], top[1]), b.edge(top[4], top[0])}, 5.5, 1);
  for (ChamferEdge &c : in) {
    c.side_a = b.face(face_name(0));
  }
  const auto r = b.run(in);
  UT_CHECK(r.refusal == ChamferRefusal::None);
  if (r.refusal != ChamferRefusal::None) {
    fprintf(stderr, "  curved: %s\n", r.message.c_str());
    return;
  }
  const Picture now = picture<C>(b.k);
  for (const auto &[key, x] : corner_values<double>(b.k, "one")) {
    UT_CHECK(std::fabs(x - 1) < 1e-12);
  }
  int inside = 0;
  for (const auto &[key, x] : corner_values<double2>(b.k, "at")) {
    const D3 at = now.verts.at(key.second);
    if (key.first == face_name(0) && at[0] > 0.5 && at[1] > 0.5 && at[0] < 5.9 && at[1] < 5.9) {
      inside++;
      /* The curve's points have values from the straight line, so they are off by how far the curve bulges out. */
      UT_CHECK(std::fabs(x[0] - at[0]) < 0.3 && std::fabs(x[1] - at[1]) < 0.3);
    }
  }
  UT_CHECK(inside == 1);
}

/* The same values for any order of the edges. */
template <geom::CoordType C> void test_order()
{
  std::mt19937 rng(77);
  std::map<Key, float2> uv;
  std::map<PersistentId, uint32_t> mat;
  PersistentId hash;
  for (int round = 0; round < 6; round++) {
    const BuildHow how = rounded(turned(0.7));
    Body<C> b(house(), how, true, [&](topo::Complex<C> &k) {
      std::mt19937 values(3);
      auto &m = column<uint32_t>(k, Grp::Faces, "mat");
      auto &x = column<float2>(k, Grp::Coedges, "uv");
      k.faces.for_each_live([&](uint32_t f) { m.set(f, values() % 3); });
      each_corner(k, [&](PersistentId, PersistentId, CoedgeRef c) {
        x.set(c.i, float2(float(values() % 1000) / 37, float(values() % 1000) / 41));
      });
    });
    std::vector<EdgeRef> edges = b.all_edges();
    std::sort(edges.begin(), edges.end(), [](EdgeRef p, EdgeRef q) { return p.i < q.i; });
    if (round) {
      std::shuffle(edges.begin(), edges.end(), rng);
    }
    const auto list = b.input(edges, 0.4);
    ChamferInput in;
    in.edges = list;
    in.material_column = "mat";
    UT_CHECK(run_input(b, in).refusal == ChamferRefusal::None);
    const auto now = corner_values<float2>(b.k, "uv");
    if (round) {
      UT_CHECK(now.size() == uv.size() && mat == face_values<uint32_t>(b.k, "mat") && hash == content_hash(b.k));
      for (const auto &[key, x] : now) {
        UT_CHECK(uv.count(key) && std::memcmp(&uv.at(key), &x, sizeof x) == 0);
      }
    }
    uv = now;
    mat = face_values<uint32_t>(b.k, "mat");
    hash = content_hash(b.k);
  }
}

} // namespace

int main()
{
  const auto all = []<typename C>(C) {
    test_linear<C>();
    test_shared<C>();
    test_nearest<C>();
    test_rules<C>();
    test_curved<C>();
    test_order<C>();
  };
  all(double());
  all(float());
  all(Lattice());
  test_joined_points();
  return ut_test_end();
}
