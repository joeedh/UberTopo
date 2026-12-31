/* ops::chamfer: known results. */
#include "litestl/attr/column.h"
#include "support/chamfer_run.h"

#include <type_traits>

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerStyle;

namespace {

bool near(double a, double b, double off)
{
  return std::fabs(a - b) <= off;
}

/* The vertices that replaced the one at @p at are at these places relative to it. */
template <geom::CoordType C>
void expect_corner(const Body<C> &b, const ops::ChamferResult &r, PersistentId vertex, const D3 &at,
                   const std::vector<D3> &points, const char *what)
{
  std::vector<D3> found;
  for (const auto &c : r.corners) {
    if (c.vertex == vertex) {
      for (const PersistentId id : c.verts) {
        const topo::IdLookup l = std::as_const(*b.ed).find_id(topo::Grp::Verts, id);
        found.push_back(sub(place<C>(b.k, VertRef(l.row)), at));
      }
    }
  }
  bool good = found.size() == points.size();
  for (const D3 &p : points) {
    good = good && std::any_of(found.begin(), found.end(), [&](const D3 &q) { return len(sub(p, q)) < 1e-6; });
  }
  if (!good) {
    fprintf(stderr, "  %s:", what);
    for (const D3 &p : found) {
      fprintf(stderr, " (%g %g %g)", p[0], p[1], p[2]);
    }
    fprintf(stderr, "\n");
    UT_CHECK(false);
  }
}

template <geom::CoordType C> void known_corner(const char *what, const Shape &s, const std::vector<D3> &to, double d,
                                               const std::vector<D3> &points,
                                               ChamferCornerStyle style = ChamferCornerStyle::Point)
{
  Body<C> b(s);
  b.style = style;
  UT_CHECK(b.built);
  const D3 at{4, 4, 4};
  std::vector<EdgeRef> edges;
  for (const D3 &dir : to) {
    edges.push_back(b.edge(at, plus(at, dir, 4)));
    UT_CHECK(edges.back());
  }
  const PersistentId v = b.k.vert_id(b.vert(at));
  const auto r = checked<C>(b, b.input(edges, d), what);
  if (r.refusal != ChamferRefusal::None) {
    fprintf(stderr, "  %s: %s %s\n", what, ops::chamfer_refusal_name(r.refusal), r.message.c_str());
    UT_CHECK(false);
    return;
  }
  expect_corner<C>(b, r, v, at, points, what);
}

template <geom::CoordType C> void test_known()
{
  {
    Body<C> b(box(4, 5, 6));
    const auto r = checked<C>(b, b.input({b.edge({0, 0, 0}, {0, 0, 6})}, 1), "box, one edge");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    UT_CHECK(near(picture<C>(b.k).volume(), 120 - 0.5 * 6, 1e-5));
    UT_CHECK(b.k.faces.live_count() == 7 && b.k.verts.live_count() == 10);
  }
  {
    Body<C> b(box(4, 5, 6));
    const auto r = checked<C>(b, b.input(b.all_edges(), 1), "box, all edges");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    UT_CHECK(b.k.faces.live_count() == 18 && b.k.verts.live_count() == 32);
  }
  const Shape slab = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
  const Shape notch = cells_of({2, 2, 2}, {{1, 0, 1}, {0, 1, 1}, {1, 1, 1}}, 4);
  const Shape tower = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4);
  const D3 up{0, 0, 1}, left{-1, 0, 0}, front{0, -1, 0};
  known_corner<C>("box on a slab, vertical edge", slab, {up}, 1, {{-1, 0, 0}, {0, -1, 0}});
  known_corner<C>("box on a slab, all edges", slab, {up, left, front}, 1,
                  {{0, -1, 1}, {-1, 0, 1}, {-0.5, -0.5, 1.5}, {1, 1, 0}});
  known_corner<C>("box on a slab, two edges", slab, {up, front}, 1, {{0, -1, 1}, {-1, 0, 2}, {1, 0, 0}});
  known_corner<C>("notch, two edges", notch, {up, front}, 1, {{0, -1, 1}, {1, -2, 0}, {-1, 0, 0}});
  known_corner<C>("tower, one edge", tower, {up}, 1, {{0, 0, 0}, {-1, 0, 0}, {0, -1, 0}});
}

/* Boxes with all kinds of values on their elements: a number for each element, made from its row. */
using Number = litestl::attr::Column<float>;

template <geom::CoordType C> litestl::attr::AttrGroup &group(topo::Complex<C> &k, int g)
{
  switch (g) {
    case 0:
      return k.verts.group();
    case 1:
      return k.edges.group();
    case 2:
      return k.faces.group();
    case 3:
      return k.faces.sides().group();
    case 4:
      return k.loops.group();
    default:
      return k.coedges.group();
  }
}

/* A shape with a hole in a face: a frame. Everything that isn't at a chamfer keeps all, and remade faces keep theirs. */
template <geom::CoordType C> void test_kept()
{
  const Shape frame = *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4);
  BuildHow how;
  how.flags = [](uint32_t f) { return f % 2 ? topo::face_flags::MayCross : uint8_t(0); };
  how.hints = {ident::derive(ident::tag::TestOnly, "outside"), ident::derive(ident::tag::TestOnly, "inside")};
  how.inwards = [](uint32_t f) { return f % 3 == 1; };
  Body<C> b(frame, how, true, [](topo::Complex<C> &k) {
    for (int g = 0; g < 6; g++) {
      auto &col = *group(k, g).template ensure<Number>("number", 0.0f);
      for (uint32_t i = 0; i < col.size(); i++) {
        col.set(i, float(1000 * (g + 1) + int(i)));
      }
    }
  });
  UT_CHECK(b.built);
  /* the numbers by the element's id; loops by their face and size, corners by their face and vertex */
  const auto numbers = [&] {
    std::map<std::pair<PersistentId, PersistentId>, float> out;
    const auto of = [&](int g, uint32_t i) { return (*group(b.k, g).template find<Number>("number"))[i]; };
    b.k.verts.for_each_live([&](uint32_t v) { out[{b.k.vert_id(VertRef(v)), {}}] = of(0, v); });
    b.k.edges.for_each_live([&](uint32_t e) { out[{b.k.edge_id(EdgeRef(e)), {}}] = of(1, e); });
    b.k.faces.for_each_live([&](uint32_t i) {
      const FaceRef f(i);
      const PersistentId id = b.k.face_id(f);
      out[{id, {}}] = of(2, i);
      out[{id, face_name(1000)}] = of(3, topo::face_side_index(f, 0));
      out[{id, face_name(1001)}] = of(3, topo::face_side_index(f, 1));
      uint32_t n = 0;
      b.k.for_each_loop(f, [&](topo::LoopRef l) {
        out[{id, face_name(1002 + n++)}] = of(4, l.i);
        b.k.for_each_coedge(l, [&](topo::CoedgeRef c) { out[{id, b.k.vert_id(b.k.start_vert(c))}] = of(5, c.i); });
      });
    });
    return out;
  };
  const auto before = numbers();
  std::map<PersistentId, std::pair<uint8_t, std::array<PersistentId, 2>>> faces;
  b.k.faces.for_each_live([&](uint32_t f) {
    faces[b.k.face_id(FaceRef(f))] = {b.k.face_flags(FaceRef(f)), {b.k.side_hint(FaceRef(f), 0), b.k.side_hint(FaceRef(f), 1)}};
  });
  /* one edge of the hole, and one outside */
  std::vector<ChamferEdge> in = b.input({b.edge({4, 4, 4}, {8, 4, 4}), b.edge({0, 0, 4}, {0, 12, 4})}, 1, 0.5);
  for (ChamferEdge &e : in) {
    b.k.for_each_radial(e.edge, [&](topo::CoedgeRef c) { e.side_a = b.k.face_of(c); });
  }
  const std::set<PersistentId> gone = {b.k.edge_id(in[0].edge), b.k.edge_id(in[1].edge)};
  const auto r = checked<C>(b, in, "frame");
  UT_CHECK(r.refusal == ChamferRefusal::None);
  const auto after = numbers();
  int moved = 0, missing = 0;
  for (const auto &[key, x] : before) {
    const auto it = after.find(key);
    const bool corner = std::any_of(r.corners.begin(), r.corners.end(),
                                    [&](const auto &c) { return c.vertex == key.first || c.vertex == key.second; });
    if (gone.count(key.first) || corner) {
      continue;
    }
    if (it == after.end()) {
      missing++;
    }
    else {
      moved += it->second != x;
    }
  }
  UT_CHECK(missing == 0 && moved == 0);
  for (const auto &c : r.corners) {
    for (const PersistentId v : c.verts) {
      UT_CHECK((after.at({v, {}}) == before.at({c.vertex, {}})));
    }
  }
  for (const auto &[id, f] : faces) {
    const FaceRef now = b.face(id);
    UT_CHECK(b.k.face_flags(now) == f.first);
    UT_CHECK(b.k.side_hint(now, 0) == f.second[0] && b.k.side_hint(now, 1) == f.second[1]);
  }
  for (const auto &c : r.chamfers) {
    const FaceRef now = b.face(c.face);
    UT_CHECK((b.k.face_flags(now) & topo::face_flags::MayCross) == (faces.at(c.follows).first & topo::face_flags::MayCross));
    for (uint32_t s = 0; s < 2; s++) {
      UT_CHECK(b.k.side_hint(now, s) == faces.at(c.follows).second[s]);
    }
  }
}

/* Side A: on the left from the smaller end, or named; also where faces look inwards. */
template <geom::CoordType C> void test_sides()
{
  for (const bool inwards : {false, true}) {
    for (int named = 0; named < 3; named++) {
      BuildHow how;
      how.inwards = [&](uint32_t) { return inwards; };
      Body<C> b(box(4, 5, 6), how);
      const VertRef lo = b.vert({0, 0, 0}), hi = b.vert({0, 0, 6});
      const bool up = b.k.vert_id(lo) < b.k.vert_id(hi);
      const FaceRef front = b.face(face_name(0)), left = b.face(face_name(3)); /* y = 0 and x = 0 */
      std::vector<ChamferEdge> in = b.input({b.edge({0, 0, 0}, {0, 0, 6})}, 1, 0.5);
      /* seen from outside with z up, the face at y = 0 is on the right */
      const bool front_is_a = named == 0 ? !up : named == 1;
      if (named) {
        in[0].side_a = named == 1 ? front : left;
      }
      UT_CHECK(b.run(in).refusal == ChamferRefusal::None);
      UT_CHECK(b.vert({front_is_a ? 1.0 : 0.5, 0, 0}) && b.vert({0, front_is_a ? 0.5 : 1.0, 0}));
      UT_CHECK(b.valid() && b.solids() == 1);
    }
  }
}

/* The result doesn't depend on the order of the input, and new ids on the seed. */
template <geom::CoordType C> void test_order()
{
  std::mt19937 rng(3);
  PersistentId first;
  std::set<PersistentId> ids;
  for (int round = 0; round < 8; round++) {
    BuildHow how;
    how.projectable = true;
    Body<C> b(house(), how);
    std::vector<ChamferEdge> in;
    for (const EdgeRef e : b.all_edges()) {
      if (!(b.k.edge_id(e) == b.k.edge_id(b.edge({0, 0, 0}, {8, 0, 0})))) {
        in.push_back(b.input({e}, 0.25 + 0.0625 * double(b.k.edge_id(e).lo % 5))[0]);
      }
    }
    if (round < 6) {
      std::shuffle(in.begin(), in.end(), rng);
    }
    const auto r = b.run(in, round < 6 ? "" : round < 7 ? "one" : "two");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    for (size_t i = 0; i < r.chamfers.size() && round < 6; i++) {
      UT_CHECK(r.chamfers[i].edge.lo != 0);
    }
    if (round == 0) {
      first = content_hash(b.k);
    }
    UT_CHECK((content_hash(b.k) == first) == (round < 6));
    if (round >= 5) {
      for (const auto &c : r.chamfers) {
        UT_CHECK(ids.insert(c.face).second);
      }
      for (const auto &c : r.corners) {
        for (const PersistentId v : c.verts) {
          UT_CHECK(ids.insert(v).second);
        }
      }
    }
  }
}

/* A chamfer looks like the larger one of its two faces, or the one with the smaller id if they are equal. */
template <geom::CoordType C> void test_follows()
{
  Body<C> b(box(4, 5, 6));
  const auto in = b.input({b.edge({0, 0, 0}, {4, 0, 0}), b.edge({0, 0, 0}, {0, 5, 0}), b.edge({0, 0, 0}, {0, 0, 6})}, 1);
  const auto r = b.run(in);
  /* 0: y = 0, 24 large; 3: x = 0, 30 large; 5: z = 0, 20 large */
  UT_CHECK(r.chamfers.size() == 3 && r.chamfers[0].follows == face_name(0) && r.chamfers[1].follows == face_name(3) &&
           r.chamfers[2].follows == face_name(3));
  Body<C> even(box(4, 4, 4));
  const auto s = even.run(even.input({even.edge({0, 0, 0}, {4, 0, 0})}, 1));
  UT_CHECK(s.chamfers.size() == 1 && s.chamfers[0].follows == std::min(face_name(0), face_name(5)));
}

/* New ids stay the same with other distances, and trimmed edges keep their own tolerance. */
template <geom::CoordType C> void test_stable()
{
  std::set<PersistentId> first;
  for (const double d : {1.0, 0.5}) {
    Body<C> b(box(4, 5, 6), {}, true, [](topo::Complex<C> &k) {
      k.global.template get<".g.max_edge_tol">().set(0, 0.5);
      k.edges.for_each_live([&](uint32_t e) { k.edges.template get<".e.tol">().set(e, 0.001 * (e + 1)); });
    });
    std::map<PersistentId, double> tol;
    const auto each = [&](const auto &fn) {
      b.k.edges.for_each_live([&](uint32_t e) { fn(b.k.edge_id(EdgeRef(e)), b.k.edges.template get<".e.tol">()[e]); });
    };
    each([&](PersistentId id, double t) { tol[id] = t; });
    const auto r = b.run(b.input({b.edge({0, 0, 0}, {4, 0, 0}), b.edge({0, 0, 0}, {0, 5, 0})}, d));
    UT_CHECK(r.refusal == ChamferRefusal::None);
    int kept = 0;
    each([&](PersistentId id, double t) { kept += tol.count(id) && tol[id] == t; });
    UT_CHECK(kept == 10);
    std::set<PersistentId> ids;
    for (const auto &[id, p] : picture<C>(b.k).verts) {
      ids.insert(id);
    }
    UT_CHECK(first.empty() || ids == first);
    first = ids;
  }
}

/* What was exactly parallel to an axis or a coordinate plane still is, although no coordinate is a round number. */
template <geom::CoordType C> void test_exact()
{
  std::mt19937 rng(8);
  for (int round = 0; round < 60; round++) {
    /* a box anywhere, or a prism turned about an upright axis, with its bottom at 0, where even the smallest error stays */
    const bool turn = round % 2;
    Shape s = turn ? prism({{0, 0}, {6, 0}, {7, 4}, {2, 5}}, 5) : box(4.1, 5.3, 6.7);
    const D3 shift{double(rng() % 1000) / 77, double(rng() % 1000) / 77, turn ? 0 : double(rng() % 1000) / 77};
    const double angle = turn ? double(rng() % 1000) / 160 : 0, c = std::cos(angle), n = std::sin(angle);
    for (D3 &p : s.verts) {
      p = plus({p[0] * c - p[1] * n, p[0] * n + p[1] * c, p[2]}, shift);
      for (double &x : p) {
        x = double(C(x));
      }
    }
    BuildHow how;
    how.projectable = true;
    Body<C> b(s, how);
    b.style = std::array{ChamferCornerStyle::Point, ChamferCornerStyle::Flat, ChamferCornerStyle::Square}[size_t(round / 2 % 3)];
    std::vector<ChamferEdge> in;
    for (const EdgeRef e : b.all_edges()) {
      if (round < 6 || rng() % 3 == 0) {
        /* not inside the call: compilers evaluate arguments in different orders */
        const double first = 0.3 + double(rng() % 5) / 7, second = 0.2 + double(rng() % 5) / 11;
        in.push_back(b.input({e}, first, second)[0]);
      }
    }
    if (in.empty()) {
      continue;
    }
    const auto r = b.run(in);
    UT_CHECK(r.refusal == ChamferRefusal::None);
    std::set<PersistentId> patches;
    for (const auto &c : r.corners) {
      for (const auto &f : c.closing) {
        patches.insert(f.face);
      }
    }
    /* No more than rounding can make: a turned prism also has new edges that are short and really lean this little. */
    const double rounding = std::is_same_v<C, float> ? 1e-5 : 1e-9;
    int crooked = 0;
    for (const auto &[id, e] : picture<C>(b.k).edges) {
      /* A side of a patch can be level only because two distances are equal. Nothing makes that exact. */
      if (std::any_of(e.faces.begin(), e.faces.end(), [&](const PersistentId &f) { return patches.count(f) > 0; })) {
        continue;
      }
      for (size_t x = 0; x < 3; x++) {
        const double off = std::fabs(e.at[0][x] - e.at[1][x]);
        crooked += off > 0 && off < rounding;
      }
    }
    UT_CHECK(crooked == 0);
  }
}

/* A second call that chamfers other edges of the same faces, and edges that the first one trimmed. */
template <geom::CoordType C> void test_twice()
{
  BuildHow how;
  how.projectable = true;
  Body<C> b(box(4, 5, 6), how);
  const PersistentId start = content_hash(b.k);
  UT_CHECK(checked<C>(b, b.input({b.edge({0, 0, 6}, {4, 0, 6})}, 1), "first").refusal == ChamferRefusal::None);
  UT_CHECK(checked<C>(b, b.input({b.edge({0, 5, 6}, {4, 5, 6})}, 1), "second").refusal == ChamferRefusal::None);
  /* the edge between both, which is shorter now, and one of the first chamfer's own */
  UT_CHECK(checked<C>(b, b.input({b.edge({0, 1, 6}, {0, 4, 6}), b.edge({0, 0, 5}, {4, 0, 5})}, 0.25), "third").refusal ==
           ChamferRefusal::None);
  UT_CHECK(near(picture<C>(b.k).volume(), 120 - 4, 0.6));
  while (b.ed->undo() == EditCode::Ok) {
  }
  UT_CHECK(content_hash(b.k) == start);

  /* as a part of a larger step */
  UT_CHECK(b.ed->begin("outer") == EditCode::Ok);
  UT_CHECK(b.run(b.input({b.edge({0, 0, 6}, {4, 0, 6})}, 1)).refusal == ChamferRefusal::None);
  UT_CHECK(b.run(b.input({b.edge({0, 5, 6}, {4, 5, 6})}, 1)).refusal == ChamferRefusal::None);
  UT_CHECK(b.ed->commit() == EditCode::Ok);
  UT_CHECK(b.j.undo_count() == 1 && b.valid());
}

/* Where several ways are possible, the caller can choose one, and gets it again with other distances. */
template <geom::CoordType C> void test_choice()
{
  const Shape slab = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
  BuildHow how;
  how.projectable = true;
  Body<C> b(slab, how);
  b.style = ChamferCornerStyle::Point;
  const D3 at{4, 4, 4};
  const std::vector<EdgeRef> edges = {b.edge(at, {4, 4, 8}), b.edge(at, {4, 0, 4})};
  const PersistentId v = b.k.vert_id(b.vert(at));
  const auto corner = [&](const ops::ChamferResult &r) {
    for (const auto &c : r.corners) {
      if (c.vertex == v) {
        return c;
      }
    }
    UT_CHECK(false);
    return ops::ChamferResult::Corner{};
  };
  const PersistentId start = content_hash(b.k);
  const auto best = corner(b.run(b.input(edges, 1)));
  UT_CHECK(best.ways.size() == 2 && best.used == 0 && !best.fell_back);
  if (best.ways.size() != 2) {
    return;
  }
  const PersistentId h0 = content_hash(b.k);
  const double v0 = picture<C>(b.k).volume();
  UT_CHECK(b.ed->undo() == EditCode::Ok && content_hash(b.k) == start);
  const auto choose = [&](const ops::CornerWayName &way, double d) {
    const std::vector<ops::ChamferCornerChoice> c = {{b.vert(at), {}, way}};
    return corner(checked<C>(b, b.input(edges, d), "chosen way", {}, c));
  };
  const auto undo = [&] {
    while (!(content_hash(b.k) == start) && b.ed->undo() == EditCode::Ok) {
    }
  };
  auto other = choose(best.ways[1], 1);
  UT_CHECK(other.used == 1 && !other.fell_back);
  UT_CHECK(near(std::fabs(picture<C>(b.k).volume() - v0), 4.0 / 3, 1e-4));
  undo();
  other = choose(best.ways[1], 0.5);
  UT_CHECK(other.used == 1 && !other.fell_back);
  undo();
  const auto same = choose(best.ways[0], 1);
  UT_CHECK(same.used == 0 && !same.fell_back);
  undo();
  /* a way of another corner */
  ops::CornerWayName wrong = best.ways[1];
  for (auto &p : wrong) {
    p.a.id = face_name(99);
  }
  const auto fell = corner(b.run(b.input(edges, 1), {}, {{b.vert(at), {}, wrong}}));
  UT_CHECK(fell.fell_back && fell.used == 0 && content_hash(b.k) == h0);
}

/* A box whose top is divided along its diagonal. The two halves count as one face, also where rounding has turned them a
 * little against each other. */
template <geom::CoordType C> void test_divided(bool turn)
{
  Shape s;
  s.verts = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}, {0, 0, 4}, {4, 0, 4}, {4, 4, 4}, {0, 4, 4}};
  s.faces = {{{3, 2, 1, 0}}, {{4, 5, 6}}, {{4, 6, 7}}, {{0, 1, 5, 4}}, {{1, 2, 6, 5}}, {{2, 3, 7, 6}}, {{3, 0, 4, 7}}};
  for (int round = 0; round < (turn ? 40 : 1); round++) {
    for (int set = 1; set < 4; set++) {
      BuildHow how;
      how.projectable = true;
      how.map = turn ? turned(0.1 + 0.07 * round) : Map();
      Body<C> b(s, how);
      UT_CHECK(b.built);
      const auto at = [&](const D3 &p) { return how.map ? how.map(p) : p; };
      std::vector<EdgeRef> edges;
      if (set & 1) {
        edges.push_back(b.edge(at({0, 0, 4}), at({4, 0, 4})));
      }
      if (set & 2) {
        edges.push_back(b.edge(at({0, 0, 4}), at({0, 4, 4})));
      }
      const auto r = checked<C>(b, b.input(edges, 1), "divided top");
      if (r.refusal != ChamferRefusal::None) {
        fprintf(stderr, "  round %d, set %d: %s %s\n", round, set, ops::chamfer_refusal_name(r.refusal), r.message.c_str());
        UT_CHECK(false);
      }
    }
  }
}

/* Two equal chamfers and the edge between their other faces meet in one point. After rounding there can be two points in
 * its place, less than a step apart or exactly in the same place. */
template <geom::CoordType C> void test_one_point()
{
  const Shape star = prism({{6, 0}, {2, 2}, {0, 6}, {-2, 2}, {-6, 0}, {-2, -2}, {0, -6}, {2, -2}}, 4, 0.7);
  std::mt19937 rng(17);
  int refused = 0, joined = 0;
  std::map<uint32_t, std::set<PersistentId>> ids; /* of the new vertices at one place, if there is one point */
  for (int turn = 0; turn < 20; turn++) {
    BuildHow how;
    how.projectable = true;
    how.map = turned(0.1 + 0.07 * turn);
    Body<C> b(star, how);
    UT_CHECK(b.built);
    const PersistentId h0 = content_hash(b.k);
    for (int round = 0; round < (std::is_same_v<C, Lattice> ? 25 : 5); round++) {
      /* two edges of one face, at a tip or between two arms */
      const uint32_t i = rng() % 8;
      std::vector<EdgeRef> edges;
      for (const uint32_t to : {(i + 1) % 8, (i + 7) % 8}) {
        edges.push_back(b.edge(how.map(star.verts[i]), how.map(star.verts[to])));
      }
      const double d = 0.02 + double(rng() % 1000) / 2500;
      const auto r = b.run(b.input(edges, d));
      if (r.refusal != ChamferRefusal::None) {
        refused++;
        fprintf(stderr, "  turn %d, distance %g: %s %s\n", turn, d, ops::chamfer_refusal_name(r.refusal), r.message.c_str());
      }
      for (const auto &c : r.corners) {
        if (c.vertex == vert_name(i) && c.verts.size() == 2) {
          joined++;
          const std::set<PersistentId> now(c.verts.begin(), c.verts.end());
          UT_CHECK(ids.emplace(i, now).first->second == now);
        }
      }
      while (!(content_hash(b.k) == h0) && b.ed->undo() == EditCode::Ok) {
      }
    }
  }
  UT_CHECK(refused == 0 && joined > 50);
}

/* Equal chamfers on all edges at the tip of a tilted pyramid. They meet in points so close together that the lattice can
 * change their order, whatever its step is. */
void test_tilted_pyramids()
{
  std::mt19937 rng(23);
  int refused = 0;
  for (int i = 0; i < 400; i++) {
    const int sides = 5 + i % 5;
    const Shape s = pyramid(sides, 6, 7);
    BuildHow how;
    how.projectable = true;
    how.map = turned(0.1 + 0.0075 * i);
    Body<Lattice> b(s, how);
    UT_CHECK(b.built);
    const double d = 0.1 + double(rng() % 1200) / 1000;
    const auto r = b.run(b.input(b.edges_at(b.vert(how.map(s.verts[size_t(sides)]))), d));
    if (r.refusal != ChamferRefusal::None) {
      refused++;
      fprintf(stderr, "  %d sides, turn %d, distance %g: %s %s\n", sides, i, d, ops::chamfer_refusal_name(r.refusal),
              r.message.c_str());
    }
  }
  UT_CHECK(refused == 0);
}

/* The rare sizes for which rounding puts two points of a corner in exactly the same place. A search found them. */
void test_same_place()
{
  struct Case {
    int sides; /* 0 for the star */
    double taper, turn;
    int steps;
  };
  for (const Case &t : {Case{4, 0.5, 1.61, 143}, Case{4, 0.5, 2.36, 163}, Case{4, 0.3, 0.71, 483}, Case{6, 0.8, 1.83, 379},
                        Case{7, 0.4, 2.9, 388}, Case{0, 0.5, 2.68, 53}}) {
    std::vector<std::array<double, 2>> polygon;
    for (int i = 0; i < t.sides; i++) {
      polygon.push_back({6 * std::cos(6.283185307 * i / t.sides), 6 * std::sin(6.283185307 * i / t.sides)});
    }
    if (t.sides == 0) {
      polygon = {{6, 0}, {3.5, 3.5}, {0, 6}, {-3.5, 3.5}, {-6, 0}, {-3.5, -3.5}, {0, -6}, {3.5, -3.5}};
    }
    const Shape s = prism(polygon, 4, t.taper);
    BuildHow how;
    how.projectable = true;
    how.map = turned(t.turn);
    Body<Lattice> b(s, how);
    UT_CHECK(b.built);
    const PersistentId h0 = content_hash(b.k);
    for (const auto &at : s.verts) {
      const std::vector<EdgeRef> edges = b.edges_at(b.vert(how.map(at)));
      UT_CHECK(edges.size() == 3);
      for (size_t i = 0; i < edges.size(); i++) {
        const std::vector<EdgeRef> two = {edges[i], edges[(i + 1) % edges.size()]};
        const auto run = [&](int steps) {
          const auto r = b.run(b.input(two, steps / kLatticeUnit));
          std::set<PersistentId> all;
          for (const auto &c : r.corners) {
            all.insert(c.verts.begin(), c.verts.end());
          }
          return std::make_pair(r, all);
        };
        const auto back = [&] {
          while (!(content_hash(b.k) == h0) && b.ed->undo() == EditCode::Ok) {
          }
        };
        const auto [r, ids] = run(t.steps);
        if (r.refusal != ChamferRefusal::None) {
          fprintf(stderr, "  %d sides, turn %g, distance %d / 1024: %s %s\n", t.sides, t.turn, t.steps,
                  ops::chamfer_refusal_name(r.refusal), r.message.c_str());
          UT_CHECK(false);
        }
        UT_CHECK(b.valid());
        back();
        /* One point made of two has the id that it has at other sizes, where the solver found only one. At some sizes there are
         * two points a step apart instead, so only sizes with as many points are compared. */
        bool same = false, other = false;
        for (int more = 1; more <= 12 && !same; more++) {
          const std::set<PersistentId> now = run(t.steps + more).second;
          same = now == ids;
          other |= now.size() == ids.size();
          back();
        }
        UT_CHECK(same || !other);
      }
    }
  }
}

/* At the inner corner of a tower on an L, opposite faces lie in one plane. Rounding turns them a little against each other. In
 * these two turns that left a strip of a face far narrower than a step, which rounding then turned inside out. */
template <geom::CoordType C> void test_opposite_faces()
{
  const Shape tower = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4);
  for (const double angle : {0.45, 1.22}) {
    BuildHow how;
    how.projectable = true;
    how.map = turned(angle);
    Body<C> b(tower, how);
    UT_CHECK(b.built);
    const PersistentId h0 = content_hash(b.k);
    const std::vector<EdgeRef> edges = b.edges_at(b.vert(how.map({4, 4, 4})));
    UT_CHECK(edges.size() == 6);
    for (const EdgeRef e : edges) {
      for (int steps = 15; steps < 200; steps += 15) {
        const auto r = b.run(b.input({e}, steps / kLatticeUnit));
        if (r.refusal != ChamferRefusal::None) {
          fprintf(stderr, "  angle %g, distance %d / 1024: %s %s\n", angle, steps, ops::chamfer_refusal_name(r.refusal),
                  r.message.c_str());
          UT_CHECK(false);
        }
        while (!(content_hash(b.k) == h0) && b.ed->undo() == EditCode::Ok) {
        }
      }
    }
  }
}

/* Which way is the best depends on where the solid is, not on where the faces' fronts are. */
void test_inwards(ChamferCornerStyle style)
{
  const Shape tower = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4);
  const Shape slab = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
  const Shape notch = cells_of({2, 2, 2}, {{1, 0, 1}, {0, 1, 1}, {1, 1, 1}}, 4);
  int several = 0;
  for (const Shape &s : {tower, slab, notch}) {
    for (uint32_t set = 1; set < 64; set++) {
      double volume[3] = {0, 0, 0};
      for (int kind = 0; kind < 3; kind++) {
        BuildHow how;
        how.inwards = [&](uint32_t f) { return kind == 1 || (kind == 2 && f % 2); };
        Body<double> b(s, how);
        b.style = style;
        const D3 at{4, 4, 4};
        const D3 to[6] = {{0, 0, 1}, {0, 0, -1}, {0, 1, 0}, {0, -1, 0}, {1, 0, 0}, {-1, 0, 0}};
        std::vector<EdgeRef> edges;
        for (size_t i = 0; i < 6; i++) {
          const EdgeRef e = set >> i & 1 ? b.edge(at, plus(at, to[i], 4)) : EdgeRef();
          if (e) {
            edges.push_back(e);
          }
        }
        if (edges.empty()) {
          continue;
        }
        const auto r = b.run(b.input(edges, 1));
        UT_CHECK(r.refusal == ChamferRefusal::None);
        for (const auto &c : r.corners) {
          several += c.ways.size() > 1 || c.closing.size() != 0;
        }
        UT_CHECK(b.valid());
        const auto front_is_solid = [&](PersistentId id) {
          return topo::occupancy(b.k, b.k.region(b.face(id), 0)) == topo::Occupancy::Solid;
        };
        for (const auto &c : r.corners) {
          for (const auto &f : c.closing) {
            UT_CHECK(front_is_solid(f.face) == front_is_solid(f.follows));
          }
        }
        for (const auto &[id, f] : picture<double>(b.k).faces) {
          volume[kind] += (front_is_solid(id) ? -1 : 1) * dot(f.normal, f.point) / 6;
        }
      }
      UT_CHECK(near(volume[0], volume[1], 1e-9) && near(volume[0], volume[2], 1e-9));
    }
  }
  UT_CHECK(several > 100);
}

/* A wall with a flat roof on its left half and a roof that falls away from the wall on the right, with a gable between
 * them. The chamfer along the left half has to stop at the vertex with an end face. */
template <geom::CoordType C> void test_end_face()
{
  Shape s;
  s.verts = {{0, 0, 0}, {8, 0, 0}, {8, 6, 0}, {0, 6, 0}, {0, 0, 4}, {4, 0, 4},
             {8, 0, 4}, {0, 6, 4}, {4, 6, 4}, {4, 6, 1}, {8, 6, 1}};
  s.faces = {{{0, 1, 6, 5, 4}}, {{3, 2, 1, 0}}, {{4, 5, 8, 7}}, {{5, 6, 10, 9}}, {{5, 9, 8}},
             {{0, 4, 7, 3}}, {{1, 2, 10, 6}}, {{2, 3, 7, 8, 9, 10}}};
  for (const double d : {1.0, 0.25}) {
    for (const bool left : {true, false}) {
      BuildHow how;
      how.projectable = true;
      Body<C> b(s, how);
      UT_CHECK(b.built);
      const D3 far{left ? 0.0 : 8.0, 0, 4};
      const auto r = checked<C>(b, b.input({b.edge(far, {4, 0, 4})}, d), "roof");
      UT_CHECK(r.refusal == ChamferRefusal::None);
      int ends = 0;
      for (const auto &c : r.corners) {
        if (!(end_face(c).face == ident::kNoId)) {
          ends++;
          Body<C> taken(s, how);
          taken.take_face_id(end_face(c).face);
          const auto t = taken.run(taken.input({taken.edge(far, {4, 0, 4})}, d));
          UT_CHECK(t.refusal == ChamferRefusal::IdTaken && t.issue.id == c.vertex);
        }
      }
      if (ends != int(left)) {
        fprintf(stderr, "  %d end faces, %s\n", ends, r.message.c_str());
        UT_CHECK(false);
      }
    }
  }
}

} // namespace

int main()
{
  const auto all = []<typename C>(C) {
    test_known<C>();
    test_kept<C>();
    test_sides<C>();
    test_order<C>();
    test_follows<C>();
    test_stable<C>();
    test_twice<C>();
    test_choice<C>();
    test_end_face<C>();
  };
  test_one_point<double>();
  test_one_point<float>();
  test_one_point<Lattice>();
  test_same_place();
  test_tilted_pyramids();
  test_opposite_faces<Lattice>();
  for (const ChamferCornerStyle s : {ChamferCornerStyle::Point, ChamferCornerStyle::Flat, ChamferCornerStyle::Square}) {
    test_inwards(s);
  }
  test_exact<double>();
  test_exact<float>();
  test_divided<double>(false);
  test_divided<double>(true);
  test_divided<float>(true);
  test_divided<Lattice>(true);
  all(double());
  all(float());
  all(Lattice());
  return ut_test_end();
}
