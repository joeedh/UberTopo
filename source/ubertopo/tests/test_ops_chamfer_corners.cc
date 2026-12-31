/* ops::chamfer with the corner styles Flat and Square: known results, choices and refusals. The solver's own tests are in
 * test_ops_chamfer_style, and random bodies in test_ops_chamfer_sweep. */
#include "support/chamfer_run.h"
#include "ubertopo/ops/chamfer/corner_join.h"
#include "ubertopo/ops/chamfer/corner_log.h"

#include <cstring>
#include <type_traits>

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerStyle;
using ops::CornerMisfit;
using Corner = ops::ChamferResult::Corner;
using Style = ops::ChamferCornerStyle;

namespace {

const D3 kUp{0, 0, 1}, kDown{0, 0, -1}, kLeft{-1, 0, 0}, kRight{1, 0, 0}, kFront{0, -1, 0}, kBack{0, 1, 0};
const D3 kMiddle{4, 4, 4};

/* Three bodies with a corner at kMiddle. The notch is what the slab leaves empty. */
Shape slab()
{
  return cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
}
Shape notch()
{
  return cells_of({2, 2, 2}, {{1, 0, 1}, {0, 1, 1}, {1, 1, 1}}, 4);
}
Shape tower()
{
  return cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4);
}

/* A prism that stands in a hole of a slab's top. */
Shape on_slab(const std::vector<std::array<double, 2>> &polygon, double height, double half, double depth)
{
  Shape s = prism(polygon, height);
  const uint32_t n = uint32_t(polygon.size()), a = 2 * n, b = a + 4;
  for (const double z : {0.0, -depth}) {
    for (const auto &[x, y] : {std::array{-half, -half}, std::array{half, -half}, std::array{half, half}, std::array{-half, half}}) {
      s.verts.push_back({x, y, z});
    }
  }
  const std::vector<uint32_t> hole = s.faces.back()[0]; /* the prism's bottom */
  s.faces.back() = {{a, a + 1, a + 2, a + 3}, hole};
  s.faces.push_back({{b + 3, b + 2, b + 1, b}});
  for (uint32_t i = 0; i < 4; i++) {
    s.faces.push_back({{b + i, b + (i + 1) % 4, a + (i + 1) % 4, a + i}});
  }
  return s;
}

const Corner &corner_at(const ops::ChamferResult &r, PersistentId vertex)
{
  static const Corner none;
  for (const Corner &c : r.corners) {
    if (c.vertex == vertex) {
      return c;
    }
  }
  UT_CHECK(false);
  return none;
}

template <geom::CoordType C> void undo_all(Body<C> &b)
{
  while (b.ed->undo() == EditCode::Ok) {
  }
}

/* The ids of all vertices and faces of a corner. */
std::set<PersistentId> ids_of(const Corner &c)
{
  std::set<PersistentId> out(c.verts.begin(), c.verts.end());
  for (const auto &f : c.closing) {
    out.insert(f.face);
  }
  return out;
}

struct Leg {
  D3 to;
  double distance;
};

/* Chamfers edges at kMiddle. @p points are the vertices that replace it, relative to it. */
template <geom::CoordType C>
void known_corner(const char *what, const Shape &s, Style style, const std::vector<Leg> &legs, const std::vector<D3> &points,
                  int faces)
{
  Body<C> b(s);
  b.style = style;
  UT_CHECK(b.built);
  std::vector<ChamferEdge> in;
  for (const Leg &l : legs) {
    in.push_back(b.input({b.edge(kMiddle, plus(kMiddle, l.to, 4))}, l.distance)[0]);
  }
  const PersistentId v = b.k.vert_id(b.vert(kMiddle));
  const auto r = checked<C>(b, in, what);
  if (r.refusal != ChamferRefusal::None) {
    fprintf(stderr, "  %s: %s %s\n", what, ops::chamfer_refusal_name(r.refusal), r.message.c_str());
    UT_CHECK(false);
    return;
  }
  const Corner &c = corner_at(r, v);
  UT_CHECK(c.style == style && !c.fell_back && c.why == CornerMisfit::None);
  bool good = c.verts.size() == points.size() && int(c.closing.size()) == faces;
  for (const D3 &p : points) {
    good = good && std::any_of(c.verts.begin(), c.verts.end(), [&](const PersistentId &id) {
      const topo::IdLookup l = std::as_const(*b.ed).find_id(topo::Grp::Verts, id);
      return len(sub(sub(place<C>(b.k, VertRef(l.row)), kMiddle), p)) < 1e-6;
    });
  }
  if (!good) {
    fprintf(stderr, "  %s: %d faces, points", what, int(c.closing.size()));
    for (const PersistentId id : c.verts) {
      const topo::IdLookup l = std::as_const(*b.ed).find_id(topo::Grp::Verts, id);
      const D3 p = sub(place<C>(b.k, VertRef(l.row)), kMiddle);
      fprintf(stderr, " (%g %g %g)", p[0], p[1], p[2]);
    }
    fprintf(stderr, "\n");
    UT_CHECK(false);
  }
}

template <geom::CoordType C> void test_known()
{
  constexpr Style flat = Style::Flat, square = Style::Square;
  for (const bool inside : {false, true}) {
    const Shape s = inside ? notch() : slab();
    const std::vector<Leg> all = {{kUp, 1}, {kLeft, 1}, {kFront, 1}}, two = {{kUp, 1}, {kFront, 1}},
                           foot = {{kLeft, 1}, {kFront, 1}}, wide = {{kUp, 1.75}, {kLeft, 0.75}, {kFront, 0.75}},
                           uneven = {{kUp, 1}, {kLeft, 0.625}, {kFront, 1.375}};
    known_corner<C>("flat, all edges", s, flat, all, {{-1, 0, 1}, {0, -1, 1}, {1, 1, 0}}, 1);
    known_corner<C>("square, all edges", s, square, all, {{-1, 0, 1}, {0, -1, 1}, {1, -1, 0}, {-1, 1, 0}}, 1);
    known_corner<C>("flat, two edges", s, flat, two, {{0, -1, 1}, {-1, 0, 0}, {1, -1, 0}}, 1);
    known_corner<C>("square, two edges", s, square, two, {{0, -1, 1}, {-1, 0, 1}, {-1, 0, 0}, {1, -1, 0}}, 2);
    known_corner<C>("flat, foot edges", s, flat, foot, {{0, 0, 1}, {1, 1, 0}}, 0);
    known_corner<C>("square, foot edges", s, square, foot, {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}}, 1);
    known_corner<C>("flat, wide upright", s, flat, wide, {{-1.75, 0, 0.75}, {0, -1.75, 0.75}, {0.75, 0.75, 0}}, 1);
    known_corner<C>("square, wide upright", s, square, wide,
                    {{-1.75, 0, 0.75}, {0, -1.75, 0.75}, {0.75, -1.75, 0}, {-1.75, 0.75, 0}}, 1);
    known_corner<C>("flat, uneven", s, flat, uneven, {{-1, 0, 0.625}, {0, -1, 1.375}, {1.375, 0.625, 0}}, 1);
  }
  const std::vector<Leg> six = {{kUp, 1}, {kDown, 1}, {kLeft, 1}, {kRight, 1}, {kFront, 1}, {kBack, 1}};
  known_corner<C>("tower, six edges", tower(), flat, six,
                  {{0, -1, 1}, {-1, 0, 1}, {1, -1, 0}, {-1, 1, 0}, {0, 1, -1}, {1, 0, -1}}, 1);
}

/* Usual bodies with all edges chamfered, in each style. Everything that must be true of any result is in checked(). */
template <geom::CoordType C> void test_bodies()
{
  std::vector<std::array<double, 2>> star;
  for (int i = 0; i < 16; i++) {
    const double a = 0.39269908 * i, r = i % 2 ? 8 : 14;
    star.push_back({r * std::cos(a), r * std::sin(a)});
  }
  Shape hill; /* low, with eight ridges and eight valleys */
  hill.verts.push_back({0, 0, 3});
  std::vector<uint32_t> bottom;
  for (uint32_t i = 0; i < 8; i++) {
    hill.verts.push_back({star[2 * i][0], star[2 * i][1], 0});
    bottom.push_back(8 - i);
    hill.faces.push_back({{0, 1 + i, 1 + (i + 1) % 8}});
  }
  for (uint32_t i = 1; i <= 8; i += 2) {
    hill.verts[i] = plus({0, 0, 0}, hill.verts[i], 0.55);
  }
  hill.faces.push_back({bottom});

  struct Case {
    const char *name;
    Shape shape;
    int mixed; /* corners with convex and concave edges */
  };
  const std::vector<Case> list = {
      {"box", box(4, 5, 6), 0},
      {"slab", slab(), 3},
      {"notch", notch(), 2},
      {"tower", tower(), 4},
      {"L", *cells({2, 2, 1}, [](int x, int y, int) { return !(x && y); }, 4), 2},
      {"steps", *cells({3, 1, 3}, [](int x, int, int z) { return z <= x; }, 4), 4},
      {"steps to a corner", *cells({3, 3, 3}, [](int x, int y, int z) { return x + y + z < 3; }, 4), 9},
      {"frame", *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4), 8},
      {"box in the middle of a slab", *cells({3, 3, 2}, [](int x, int y, int z) { return !z || (x == 1 && y == 1); }, 4), 4},
      {"house", house(), 0},
      {"star", prism(star, 6), 16},
      {"hill", hill, 5},
  };
  for (const Case &c : list) {
    for (const Style style : {Style::Automatic, Style::Flat, Style::Square}) {
      BuildHow how;
      how.projectable = true;
      Body<C> b(c.shape, how);
      b.style = style;
      UT_CHECK(b.built);
      const auto r = checked<C>(b, b.input(b.all_edges(), 0.375), c.name);
      int patches = 0, other = 0;
      for (const Corner &x : r.corners) {
        patches += x.closing.size() != 0 && x.style != Style::Point;
        other += x.style != (style == Style::Automatic ? (x.style == Style::Flat ? Style::Flat : Style::Point) : style);
        other += x.fell_back;
      }
      const int want = style == Style::Automatic ? c.mixed : int(r.corners.size());
      if (r.refusal != ChamferRefusal::None || patches != want || other != 0) {
        fprintf(stderr, "  %s, style %d: %d patches instead of %d, %d other; %s %s\n", c.name, int(style), patches, want, other,
                ops::chamfer_refusal_name(r.refusal), r.message.c_str());
        UT_CHECK(false);
      }
    }
  }
}

/* Where a style doesn't fit, the corner is a point, and the result and the log say why. */
template <geom::CoordType C> void test_fallback()
{
  Shape s;
  s.verts = {{0, 0, 0}, {0, 3, 0}, {-3, 3, 0}, {2, -3, 2}, {3, -1, -1}, {0, 0, -6}};
  s.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{0, 3, 4}}, {{0, 4, 1}}, {{5, 2, 1}}, {{5, 3, 2}}, {{5, 4, 3}}, {{5, 1, 4}}};
  BuildHow how;
  how.projectable = true;
  Body<C> b(s, how);
  UT_CHECK(b.built);
  const auto in = b.input({b.edge(s.verts[0], s.verts[1]), b.edge(s.verts[0], s.verts[3])}, 0.25);
  std::vector<std::string> lines;
  ops::set_corner_log([&](std::string_view line) { lines.emplace_back(line); });
  b.style = Style::Point;
  const Corner point = corner_at(checked<C>(b, in, "point"), vert_name(0));
  const PersistentId hash = content_hash(b.k);
  UT_CHECK(point.style == Style::Point && !point.fell_back && point.why == CornerMisfit::None && lines.empty());
  for (const Style style : {Style::Automatic, Style::Flat}) {
    undo_all(b);
    lines.clear();
    ops::forget_logged_corners();
    b.style = style;
    const Corner c = corner_at(checked<C>(b, in, "fallback"), vert_name(0));
    UT_CHECK(c.style == Style::Point && c.fell_back && c.why == CornerMisfit::FacesCross && c.ways.size() == point.ways.size());
    UT_CHECK(content_hash(b.k) == hash);
    ops::ChamferCorner corner;
    ops::CornerPatchStyle tried;
    CornerMisfit why;
    UT_CHECK(lines.size() == 1 && ops::read_corner(lines[0], corner, tried, why) && corner.vertex == vert_name(0) &&
             tried == ops::CornerPatchStyle::Flat && why == CornerMisfit::FacesCross);
  }
  undo_all(b);
  lines.clear();
  b.style = Style::Square;
  const Corner square = corner_at(checked<C>(b, in, "square"), vert_name(0));
  UT_CHECK(square.style == Style::Square && !square.fell_back && square.ways.size() == 0 && lines.empty());
  ops::set_corner_log([](std::string_view) {});
}

/* A corner can have a style of its own. */
template <geom::CoordType C> void test_choices()
{
  BuildHow how;
  how.projectable = true;
  Body<C> b(slab(), how);
  const VertRef at = b.vert(kMiddle);
  const PersistentId v = b.k.vert_id(at);
  const auto in = b.input({b.edge(kMiddle, {4, 4, 8}), b.edge(kMiddle, {4, 0, 4}), b.edge({4, 4, 8}, {0, 4, 8})}, 0.5);
  const auto run = [&](Style all, const std::vector<ops::ChamferCornerChoice> &choices) {
    undo_all(b);
    b.style = all;
    const auto r = checked<C>(b, in, "a choice", {}, choices);
    UT_CHECK(r.refusal == ChamferRefusal::None);
    return r;
  };
  const auto same = [](const ops::ChamferResult &x, const ops::ChamferResult &y, PersistentId id) {
    return ids_of(corner_at(x, id)) == ids_of(corner_at(y, id));
  };
  const auto point = run(Style::Point, {}), flat = run(Style::Flat, {}), square = run(Style::Square, {}),
             automatic = run(Style::Automatic, {});
  UT_CHECK(corner_at(automatic, v).style == Style::Flat && same(automatic, flat, v));
  const auto one = run(Style::Point, {{at, Style::Square, {}}});
  int others = 0;
  for (const Corner &c : one.corners) {
    UT_CHECK(c.style == (c.vertex == v ? Style::Square : Style::Point));
    UT_CHECK(same(one, c.vertex == v ? square : point, c.vertex));
    others += !(c.vertex == v);
  }
  UT_CHECK(others == 3);
  UT_CHECK(same(run(Style::Point, {{at, Style::Automatic, {}}}), flat, v));
  UT_CHECK(same(run(Style::Square, {{at, Style::Point, {}}}), point, v));
  /* nothing chosen, and a way, which needs a point */
  UT_CHECK(same(run(Style::Square, {{at, {}, {}}}), square, v));
  const auto &ways = corner_at(point, v).ways;
  UT_CHECK(ways.size() == 2);
  if (ways.size() == 2) {
    for (const std::optional<Style> style : {std::optional<Style>(), std::optional<Style>(Style::Point)}) {
      const auto way = run(Style::Flat, {{at, style, ways[1]}});
      UT_CHECK(corner_at(way, v).style == Style::Point && corner_at(way, v).used == 1 && !corner_at(way, v).fell_back);
    }
  }
}

/* The new elements of a corner keep their ids when a distance changes, and get others in another style. The chamfers keep
 * theirs in every style. */
template <geom::CoordType C> void test_ids()
{
  BuildHow how;
  how.projectable = true;
  for (const bool two : {false, true}) {
    std::map<Style, std::set<PersistentId>> first;
    std::set<PersistentId> chamfers;
    for (const Style style : {Style::Point, Style::Flat, Style::Square}) {
      for (const double d : {0.375, 0.5, 1.0, 1.0625}) {
        Body<C> b(slab(), how);
        b.style = style;
        const PersistentId v = b.k.vert_id(b.vert(kMiddle));
        std::vector<ChamferEdge> in = b.input({b.edge(kMiddle, {4, 4, 8}), b.edge(kMiddle, {4, 0, 4})}, d, 1.25 * d);
        if (!two) {
          in.push_back(b.input({b.edge(kMiddle, {0, 4, 4})}, d, 1.5 * d)[0]);
        }
        const auto r = checked<C>(b, in, "ids");
        const std::set<PersistentId> own = ids_of(corner_at(r, v));
        std::set<PersistentId> faces;
        for (const auto &x : r.chamfers) {
          faces.insert(x.face);
        }
        UT_CHECK(chamfers.empty() || chamfers == faces);
        chamfers = faces;
        UT_CHECK(first.emplace(style, own).first->second == own);
      }
    }
    UT_CHECK(first[Style::Flat].size() == 4 && first[Style::Square].size() == (two ? 6 : 8));
    for (const PersistentId id : first[Style::Flat]) {
      UT_CHECK(!first[Style::Square].count(id) && !first[Style::Point].count(id));
    }
  }
}

/* The result doesn't depend on the order of the input. */
template <geom::CoordType C> void test_order()
{
  std::mt19937 rng(4);
  for (const Style style : {Style::Flat, Style::Square}) {
    PersistentId first;
    for (int round = 0; round < 5; round++) {
      BuildHow how;
      how.projectable = true;
      Body<C> b(tower(), how);
      b.style = style;
      std::vector<ChamferEdge> in;
      for (const EdgeRef e : b.all_edges()) {
        in.push_back(b.input({e}, 0.25 + 0.0625 * double(b.k.edge_id(e).lo % 5))[0]);
      }
      std::shuffle(in.begin(), in.end(), rng);
      UT_CHECK(b.run(in).refusal == ChamferRefusal::None);
      first = round == 0 ? content_hash(b.k) : first;
      UT_CHECK(content_hash(b.k) == first);
    }
  }
}

/* A complex that takes only faces that are exactly flat. A patch that rounding has bent consists of triangles there. Only
 * double allows for rounding. */
template <geom::CoordType C> void test_exactly_flat()
{
  /* The six edges of the tower's corner, with distances for which the patch's points lie in the plane 7x + 13y + 10z = 0:
   * the distance on the face that looks along the first axis, and on the one that looks along the second. */
  struct Six {
    D3 to;
    size_t axis[2];
    double distance[2];
  };
  const Six six[] = {{kUp, {0, 1}, {0.5, 0.5}},          {kDown, {0, 1}, {0.5, 0.5}},
                     {kLeft, {1, 2}, {0.35, 0.35 / 1.3}}, {kRight, {1, 2}, {0.35, 0.35 / 1.3}},
                     {kFront, {0, 2}, {0.65, 0.5}},       {kBack, {0, 2}, {0.65, 0.5}}};
  for (const bool projectable : {false, true}) {
    BuildHow how;
    how.projectable = projectable;
    Body<C> b(tower(), how);
    std::vector<ChamferEdge> in;
    for (const Six &x : six) {
      ChamferEdge e = b.input({b.edge(kMiddle, plus(kMiddle, x.to, 4))}, x.distance[0], x.distance[1])[0];
      b.k.for_each_radial(e.edge, [&](topo::CoedgeRef c) {
        const FaceRef f = b.k.face_of(c);
        e.side_a = shape_of<C>(b.k, f).normal[x.axis[0]] != 0 ? f : e.side_a;
      });
      in.push_back(e);
    }
    const PersistentId v = b.k.vert_id(b.vert(kMiddle));
    const auto r = checked<C>(b, in, "tower");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    const Corner &c = corner_at(r, v);
    constexpr bool exact = !std::is_same_v<C, double>;
    UT_CHECK(c.style == Style::Flat && c.verts.size() == 6 && c.closing.size() == (exact && !projectable ? 4 : 1));
  }

  std::mt19937 rng(6);
  for (int round = 0; round < 60; round++) {
    const Shape s = round % 3 == 0 ? slab() : round % 3 == 1 ? notch() : tower();
    Body<C> b(s);
    b.style = round % 2 ? Style::Flat : Style::Square;
    std::vector<ChamferEdge> in;
    for (const EdgeRef e : b.all_edges()) {
      /* No two are almost the same: the solver makes one point of points closer than a step, and then a chamfer can be bent. */
      const double first = 0.2 + double(rng() % 16) / 15, second = 0.2 + double(rng() % 16) / 15;
      if (round % 4 < 2 || rng() % 2) {
        in.push_back(b.input({e}, first, second)[0]);
      }
    }
    const auto r = checked<C>(b, in, "exactly flat");
    if (r.refusal != ChamferRefusal::None) {
      fprintf(stderr, "  round %d: %s %s\n", round, ops::chamfer_refusal_name(r.refusal), r.message.c_str());
      UT_CHECK(false);
    }
  }
}

/* Automatic uses Flat at all its corners if rounding would bend a face otherwise, and says so. */
template <geom::CoordType C> void test_flat_for_rounding()
{
  constexpr bool rounds = !std::is_same_v<C, double>;
  std::mt19937 rng(11);
  int switched = 0;
  const int count = 60;
  for (int round = 0; round < count; round++) {
    const Shape s = round % 4 == 0 ? box(4, 5, 6) : round % 4 == 1 ? slab() : round % 4 == 2 ? notch() : tower();
    std::array<double, 24> distance;
    for (double &d : distance) {
      d = 0.2 + double(rng() % 16) / 15;
    }
    const auto run = [&](Style style, bool projectable, bool even) {
      BuildHow how;
      how.projectable = projectable;
      Body<C> b(s, how);
      b.style = style;
      std::vector<ChamferEdge> in;
      for (const EdgeRef e : b.all_edges()) {
        const size_t i = b.k.edge_id(e).lo % 12;
        in.push_back(b.input({e}, even ? 0.5 : distance[2 * i], even ? 0.5 : distance[2 * i + 1])[0]);
      }
      const PersistentId before = content_hash(b.k);
      const auto r = b.run(in);
      UT_CHECK(r.refusal == ChamferRefusal::None ? b.valid() : content_hash(b.k) == before);
      return r;
    };
    UT_CHECK(!run(Style::Automatic, false, true).flat_for_rounding);
    UT_CHECK(!run(Style::Automatic, true, false).flat_for_rounding);
    const auto point = run(Style::Point, false, false), r = run(Style::Automatic, false, false);
    UT_CHECK(!point.flat_for_rounding && (rounds || point.refusal == ChamferRefusal::None));
    UT_CHECK(r.refusal == ChamferRefusal::None);
    UT_CHECK(rounds || !r.flat_for_rounding);
    switched += r.flat_for_rounding;
    for (const Corner &c : r.corners) {
      UT_CHECK(!r.flat_for_rounding || (c.style == Style::Flat && !c.fell_back));
    }
  }
  UT_CHECK(rounds ? switched > count * 9 / 10 : switched == 0);

  /* Three chamfers at one corner and two at the next. The style is given for the first one. */
  const auto given_at_one = [&](std::optional<Style> given) {
    Body<C> b(box(4, 5, 6));
    const std::vector<ChamferEdge> in = {b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 0.977, 0.683)[0],
                                         b.input({b.edge({0, 0, 0}, {0, 5, 0})}, 0.489, 0.791)[0],
                                         b.input({b.edge({0, 0, 0}, {0, 0, 6})}, 0.293, 0.759)[0],
                                         b.input({b.edge({4, 0, 0}, {4, 5, 0})}, 0.979, 0.491)[0]};
    std::vector<ops::ChamferCornerChoice> choices;
    if (given) {
      choices.push_back({b.vert({0, 0, 0}), given, {}});
    }
    const PersistentId v = b.k.vert_id(b.vert({0, 0, 0})), next = b.k.vert_id(b.vert({4, 0, 0}));
    ops::ChamferInput input;
    input.edges = in;
    input.choices = choices;
    ops::ChamferResult r;
    ops::chamfer(*b.ed, input, r);
    UT_CHECK(r.flat_for_rounding == (rounds && given != Style::Point));
    if (rounds && given == Style::Point) {
      UT_CHECK(r.refusal == ChamferRefusal::Edit && r.issue.code == EditCode::NonPlanarFace);
      return;
    }
    UT_CHECK(r.refusal == ChamferRefusal::None);
    for (const Corner &c : r.corners) {
      const bool flat = c.vertex == v ? rounds || given == Style::Flat : c.vertex == next && rounds;
      UT_CHECK(c.style == (flat ? Style::Flat : Style::Point) && !c.fell_back);
    }
  };
  given_at_one({});
  given_at_one(Style::Point);
  given_at_one(Style::Flat);

  /* Other refusals stay, also where Flat would fit. */
  int fits = 0;
  for (int round = 0; round < 200; round++) {
    std::array<double, 24> distance;
    for (double &d : distance) {
      d = 0.5 + double(rng() % 16) / 6;
    }
    const auto run = [&](Style style) {
      Body<C> b(box(4, 5, 6));
      b.style = style;
      std::vector<ChamferEdge> in;
      for (const EdgeRef e : b.all_edges()) {
        const size_t i = b.k.edge_id(e).lo % 12;
        if (i < 4) {
          in.push_back(b.input({e}, distance[2 * i], distance[2 * i + 1])[0]);
        }
      }
      return b.run(in).refusal;
    };
    if (run(Style::Point) == ChamferRefusal::TooLong) {
      UT_CHECK(run(Style::Automatic) == ChamferRefusal::TooLong);
      fits += run(Style::Flat) == ChamferRefusal::None;
    }
  }
  UT_CHECK(fits > 0);
}

/* Faces divided in their plane. The edge between two such halves can end in the middle of a side of the patch. */
template <geom::CoordType C> void test_divided()
{
  Shape s = slab();
  UT_CHECK(divide(s, kMiddle, {8, 8, 4})); /* the slab's top */
  UT_CHECK(divide(s, kMiddle, {4, 0, 8})); /* a side of the box */
  for (int round = 0; round < 24; round++) {
    BuildHow how;
    how.projectable = round >= 4;
    how.map = round >= 4 ? turned(0.1 + 0.17 * round) : Map();
    Body<C> b(s, how);
    b.style = round % 2 ? Style::Flat : Style::Square;
    UT_CHECK(b.built);
    const auto at = [&](const D3 &p) { return how.map ? how.map(p) : p; };
    const double d = round % 4 < 2 ? 1 : 0.625;
    std::vector<ChamferEdge> in = b.input({b.edge(at(kMiddle), at({4, 4, 8}))}, 1);
    in.push_back(b.input({b.edge(at(kMiddle), at({0, 4, 4}))}, d)[0]);
    in.push_back(b.input({b.edge(at(kMiddle), at({4, 0, 4}))}, 1)[0]);
    const PersistentId v = b.k.vert_id(b.vert(at(kMiddle)));
    const auto r = checked<C>(b, in, "divided faces");
    if (r.refusal != ChamferRefusal::None || corner_at(r, v).closing.size() == 0) {
      fprintf(stderr, "  round %d: %s %s\n", round, ops::chamfer_refusal_name(r.refusal), r.message.c_str());
      UT_CHECK(false);
    }
  }
}

/* If the chamfers don't fit, those with 0.99 times the stated scale do, and larger ones don't. */
template <geom::CoordType C> bool scale_is_right(Body<C> &b, const std::vector<ChamferEdge> &edges, const char *what)
{
  const auto r = checked<C>(b, edges, what);
  if (r.refusal == ChamferRefusal::None) {
    undo_all(b);
    return false;
  }
  UT_CHECK(r.refusal == ChamferRefusal::TooLong && r.scale > 0 && r.scale < 1);
  for (const double more : {0.99, 1.01}) {
    std::vector<ChamferEdge> in = edges;
    for (ChamferEdge &e : in) {
      e.distance[0] *= more * r.scale;
      e.distance[1] *= more * r.scale;
    }
    const auto again = checked<C>(b, in, what);
    if (again.refusal != (more < 1 ? ChamferRefusal::None : ChamferRefusal::TooLong)) {
      fprintf(stderr, "  %s, %g times the scale %g: %s\n", what, more, r.scale, ops::chamfer_refusal_name(again.refusal));
      UT_CHECK(false);
    }
    undo_all(b);
  }
  return true;
}

/* Edges that aren't long enough. */
template <geom::CoordType C> void test_lengths()
{
  BuildHow how;
  how.projectable = true;
  const char *hint = "; the corner style Point may fit";
  /* two corners at one edge of length 1, which is shorter than the one above it */
  for (const Style style : {Style::Automatic, Style::Flat, Style::Square}) {
    Shape s = on_slab({{-0.5, 0}, {0.5, 0}, {0.5, 6}, {-0.5, 6}}, 6, 12, 4);
    for (size_t i = 4; i < 8; i++) {
      s.verts[i][0] *= 1.5;
    }
    Body<C> b(s, how);
    b.style = style;
    std::vector<EdgeRef> edges;
    for (const double x : {-0.5, 0.5}) {
      edges.push_back(b.edge({x, 0, 0}, {1.5 * x, 0, 6}));
      edges.push_back(b.edge({x, 0, 0}, {x, 6, 0}));
    }
    edges.push_back(b.edge({-0.5, 0, 0}, {0.5, 0, 0}));
    UT_CHECK(checked<C>(b, b.input(edges, 0.4), "a short edge").refusal == ChamferRefusal::None);
    undo_all(b);
    UT_CHECK(scale_is_right<C>(b, b.input(edges, 0.6), "a short edge"));
    const std::string message = b.run(b.input(edges, 0.6)).message;
    UT_CHECK(message.size() > strlen(hint) && message.ends_with(hint));
    b.style = Style::Point;
    const auto r = b.run(b.input(edges, 0.6));
    UT_CHECK(r.refusal == ChamferRefusal::TooLong && !r.message.ends_with(hint));
  }
  /* where the hint is right */
  Shape s;
  s.verts = {{0, 0, 0}, {4, -3, -4}, {-4, 3, 3}, {-2, -3, -4}, {-1, -3, 0}, {0, 0, -8}};
  s.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{0, 3, 4}}, {{0, 4, 1}}, {{5, 2, 1}}, {{5, 3, 2}}, {{5, 4, 3}}, {{5, 1, 4}}};
  Body<C> b(s, how);
  const auto in = b.input({b.edge(s.verts[0], s.verts[1]), b.edge(s.verts[0], s.verts[3])}, 0.75);
  UT_CHECK(scale_is_right<C>(b, in, "a short edge at a tip") && b.run(in).message.ends_with(hint));
  b.style = Style::Point;
  UT_CHECK(checked<C>(b, in, "a short edge at a tip").refusal == ChamferRefusal::None);

  /* Between walls that are almost one plane, contact lines meet far away. Only the lengths stop that. */
  int fits = 0, long_ones = 0;
  for (const double depth : {4.0, 1.0, 0.5, 0.25, -0.25, -0.5, -1.0, -4.0}) {
    const D3 at{0, -depth, 0};
    for (int set = 3; set < 8; set++) {
      const Style style = set % 2 ? Style::Flat : Style::Square;
      Body<C> far(on_slab({{-8, 0}, {0, -depth}, {8, 0}, {8, 8}, {-8, 8}}, 8, 24, 4), how);
      far.style = style;
      const EdgeRef edges[3] = {far.edge(at, {0, -depth, 8}), far.edge(at, {8, 0, 0}), far.edge(at, {-8, 0, 0})};
      const double d[3] = {0.5, 2, 1};
      std::vector<ChamferEdge> some;
      for (int i = 0; i < 3; i++) {
        if (set >> i & 1) {
          some.push_back(far.input({edges[i]}, d[i])[0]);
        }
      }
      if (some.size() > 1) {
        (scale_is_right<C>(far, some, "a blunt wall") ? long_ones : fits)++;
      }
    }
  }
  UT_CHECK(fits > 10 && long_ones > 5);
}

/* True if the lists of a way agree with each other: which planes meet at a point, which edges there are, and what is beside
 * them. @p corner is only needed for the names. */
bool agrees(const ops::CornerWay &way, const ops::ChamferCorner &corner)
{
  using ops::CornerPlane;
  using ops::CornerPlaneKind;
  std::vector<std::set<CornerPlane>> planes(way.points.size());
  std::map<std::pair<uint32_t, uint32_t>, CornerPlane> left; /* by the edge's direction along the face beside it */
  const auto outline = [&](const auto &list, const CornerPlane &plane, bool closed) {
    for (uint32_t i = 0; i < list.size(); i++) {
      planes[list[i]].insert(plane);
      if (closed || i + 1 < list.size()) {
        if (!left.emplace(std::pair(list[i], list[(i + 1) % list.size()]), plane).second) {
          return false;
        }
      }
    }
    return true;
  };
  bool good = true;
  for (uint32_t i = 0; i < way.faces.size(); i++) {
    good = outline(way.faces[i], {corner.faces[i].id, CornerPlaneKind::Face}, false) && good;
    good = outline(way.chamfers[i], {corner.edges[i].id, CornerPlaneKind::Chamfer}, false) && good;
  }
  for (uint32_t i = 0; i < way.patch.size(); i++) {
    good = good && way.patch[i].outline.size() > 2;
    good = outline(way.patch[i].outline, {ident::kNoId, CornerPlaneKind::Patch, i}, true) && good;
  }
  for (uint32_t i = 0; i < way.points.size(); i++) {
    const auto &has = way.points[i].planes;
    good = good && std::vector(has.begin(), has.end()) == std::vector(planes[i].begin(), planes[i].end());
  }
  for (const ops::CornerWay::Edge &e : way.new_edges) {
    const auto l = left.find({e.a, e.b}), r = left.find({e.b, e.a});
    good = good && l != left.end() && r != left.end() && l->second == e.left && r->second == e.right;
  }
  return good && left.size() == 2 * way.new_edges.size();
}

/* Rounding can put the two ends of an edge in one place. Whatever edge it is, what is left has to fit together, and no ray
 * is lost. */
void test_join()
{
  std::mt19937 rng(9);
  int joined = 0, faces_gone = 0;
  for (int round = 0; round < 60; round++) {
    ops::ChamferCorner c;
    c.vertex = vert_name(0);
    const D3 to[3] = {kUp, kBack, kRight}, normal[3] = {kLeft, round % 2 ? kUp : kDown, kFront};
    for (uint32_t i = 0; i < 3; i++) {
      ops::ChamferCorner::Face f;
      ops::ChamferCorner::Edge e;
      f.id = face_name(i);
      e.id = vert_name(10 + i);
      e.selected = true;
      for (size_t x = 0; x < 3; x++) {
        f.normal[x] = normal[i][x];
        e.direction[x] = to[i][x];
      }
      for (double &d : e.distance) {
        d = double(100 + rng() % 300);
      }
      c.faces.append(f);
      c.edges.append(e);
    }
    const ops::CornerStyleSolution s = ops::solve_corner_style(c, ops::CornerPatchStyle::Square);
    UT_CHECK(s.fits() && agrees(s.way, c));
    size_t rays = 0;
    for (const auto &p : s.way.points) {
      rays += p.rays.size();
    }
    for (const ops::CornerWay::Edge &e : s.way.new_edges) {
      ops::CornerWay way = s.way;
      std::vector<uint32_t> place, now;
      for (uint32_t i = 0; i < way.points.size(); i++) {
        place.push_back(i == e.b ? e.a : i);
      }
      if (!ops::chamfer_detail::join_points(way, place, now)) {
        continue; /* the patch would touch itself */
      }
      joined++;
      faces_gone += way.patch.size() < s.way.patch.size();
      size_t left = 0;
      for (const auto &p : way.points) {
        left += p.rays.size();
      }
      UT_CHECK(way.points.size() + 1 == s.way.points.size() && left == rays && now[e.a] == now[e.b]);
      UT_CHECK(agrees(way, c));
    }
  }
  UT_CHECK(joined > 200 && faces_gone > 100);
}

/* A slab with many boxes on it, all edges at once. */
template <geom::CoordType C> void test_many()
{
  const Shape s = *cells({13, 13, 2}, [](int x, int y, int z) { return !z || (x % 2 && y % 2); }, 4);
  for (const Style style : {Style::Automatic, Style::Square}) {
    BuildHow how;
    how.projectable = true;
    Body<C> b(s, how);
    b.style = style;
    const auto r = checked<C>(b, b.input(b.all_edges(), 0.5), "many boxes");
    int patches = 0;
    for (const Corner &c : r.corners) {
      patches += c.closing.size() != 0;
    }
    UT_CHECK(r.refusal == ChamferRefusal::None && r.chamfers.size() == 36 * 12 + 12);
    UT_CHECK(patches == (style == Style::Automatic ? 36 * 4 : 36 * 8 + 8));
  }
}

} // namespace

int main()
{
  const auto all = []<typename C>(C) {
    test_known<C>();
    test_bodies<C>();
    test_fallback<C>();
    test_choices<C>();
    test_ids<C>();
    test_order<C>();
    test_exactly_flat<C>();
    test_flat_for_rounding<C>();
    test_divided<C>();
    test_lengths<C>();
  };
  all(double());
  all(float());
  all(Lattice());
  test_many<double>();
  test_join();
  return ut_test_end();
}
