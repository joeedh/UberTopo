/* ops::chamfer at a vertex in the middle of a straight edge. The expected points are worked out by hand, on boxes. Random
 * bodies of this kind are in test_ops_chamfer_in_line_random.cc. */

#include <algorithm>
#include <numeric>

#include "support/chamfer_uv.h"
#include "ubertopo/ops/chamfer/corner_log.h"
#include "ubertopo/topo/edit/journal.h"

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerStyle;
using ops::ChamferMaterial;
using From = ops::ChamferMaterial::From;

namespace {

constexpr ChamferCornerStyle kStyles[] = {ChamferCornerStyle::Automatic, ChamferCornerStyle::Point, ChamferCornerStyle::Flat,
                                          ChamferCornerStyle::Square};
const D3 kLeft{0, 0, 5}, kMiddle{4, 0, 5}, kRight{8, 0, 5}; /* the edge of box_in_line() */

/* Distances on the front and on the top. */
struct Pair {
  double front = 1, top = 1;
};

/* The face beside an edge that looks up, or the other one. */
template <geom::CoordType C> FaceRef beside(const Body<C> &b, EdgeRef e, bool up)
{
  FaceRef out;
  b.k.for_each_radial(e, [&](CoedgeRef c) {
    const FaceRef f = b.k.face_of(c);
    if ((std::fabs(unit(shape_of<C>(b.k, f).normal)[2]) > 0.9) == up) {
      out = f;
    }
  });
  return out;
}

/* An edge with the front as side A. */
template <geom::CoordType C> ChamferEdge named(const Body<C> &b, const D3 &p, const D3 &q, Pair d)
{
  const EdgeRef e = b.edge(p, q);
  UT_CHECK(bool(e));
  return {e, {d.front * unit_of<C>(), d.top * unit_of<C>()}, beside(b, e, false)};
}

/* An edge without a side A. */
template <geom::CoordType C> ChamferEdge plain(const Body<C> &b, const D3 &p, const D3 &q, double x, double y)
{
  const EdgeRef e = b.edge(p, q);
  UT_CHECK(bool(e));
  return {e, {x * unit_of<C>(), y * unit_of<C>()}, {}};
}

const ops::ChamferResult::Corner &corner_at(const ops::ChamferResult &r, PersistentId vertex)
{
  for (const auto &c : r.corners) {
    if (c.vertex == vertex) {
      return c;
    }
  }
  UT_CHECK(false);
  return r.corners[0];
}

bool same_places(std::vector<D3> got, const std::vector<D3> &want, double off)
{
  for (const D3 &p : want) {
    const auto it = std::find_if(got.begin(), got.end(), [&](const D3 &q) { return len(sub(p, q)) <= off; });
    if (it == got.end()) {
      return false;
    }
    got.erase(it);
  }
  return got.empty();
}

/* Chamfers, and checks which points are in place of a vertex, and how many corners the end face there has. */
template <geom::CoordType C>
ops::ChamferResult expect(Body<C> &b, const std::vector<ChamferEdge> &in, const D3 &vertex, const std::vector<D3> &want,
                          size_t end_face, const char *what)
{
  const PersistentId v = b.k.vert_id(b.vert(vertex));
  const auto r = checked<C>(b, in, what);
  if (r.refusal != ChamferRefusal::None) {
    fprintf(stderr, "  %s: %s, %s\n", what, ops::chamfer_refusal_name(r.refusal), r.message.c_str());
    UT_CHECK(false);
    return r;
  }
  const auto &c = corner_at(r, v);
  UT_CHECK(c.style == ChamferCornerStyle::Point && c.why == ops::CornerMisfit::None && !c.fell_back && c.ways.size() == 1);
  const Picture now = picture<C>(b.k);
  std::vector<D3> got;
  for (const PersistentId &id : c.verts) {
    got.push_back(now.verts.at(id));
  }
  const size_t corners = c.closing.size() ? now.faces.at(c.closing[0].face).loops[0].size() : 0;
  if (!same_places(got, want, 2 * slack<C>()) || corners != end_face) {
    fprintf(stderr, "  %s: an end face with %d corners, and\n", what, int(corners));
    for (const D3 &p : got) {
      fprintf(stderr, "    %.5f %.5f %.5f\n", p[0], p[1], p[2]);
    }
    UT_CHECK(false);
  }
  return r;
}

/* The table of the plan, in all styles. They give the same body. */
template <geom::CoordType C> void test_table()
{
  const double t = 1.0 / 3;
  struct Row {
    const char *what;
    std::vector<double> back, bottom;
    std::vector<Pair> parts;
    std::vector<D3> points;
    size_t end_face;
  };
  const std::vector<Row> rows = {
      {"both parts", {}, {}, {{1, 1}, {1, 1}}, {{4, 0, 4}, {4, 1, 5}}, 0},
      {"both, 1 and 2", {}, {}, {{1, 2}, {1, 2}}, {{4, 0, 4}, {4, 2, 5}}, 0},
      {"both, top divided square", {4}, {}, {{1, 1}, {1, 1}}, {{4, 0, 4}, {4, 1, 5}}, 0},
      {"both, top divided at a slant", {6}, {}, {{1, 1}, {1, 1}}, {{4 + t, 0, 4}, {4 + t, 1, 5}}, 0},
      {"both, front and top at a slant", {6}, {2}, {{1, 1}, {1, 1}}, {{3.6, 0, 4}, {4 + t, 1, 5}}, 0},
      {"both, three dividing edges", {2, 4, 6}, {}, {{1, 1}, {1, 1}}, {{4, 0, 4}, {4 - t, 1, 5}, {4, 1, 5}, {4 + t, 1, 5}}, 0},
      {"one part", {}, {}, {{1, 1}}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 5}}, 3},
      {"one part, top divided square", {4}, {}, {{1, 1}}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 5}}, 3},
      {"one part, the divider meets it", {2}, {}, {{1, 1}}, {{4, 0, 4}, {4, 1, 5}, {4 - t, 1, 5}, {4, 0, 5}}, 3},
      {"1 and 1.5", {}, {}, {{1, 1}, {1.5, 1.5}}, {{4, 0, 4}, {4, 1, 5}, {4, 0, 3.5}, {4, 1.5, 5}}, 4},
      {"one distance differs", {}, {}, {{1, 1}, {1, 1.5}}, {{4, 0, 4}, {4, 1, 5}, {4, 1.5, 5}}, 3},
  };
  for (const Row &row : rows) {
    std::set<PersistentId> hashes;
    for (const ChamferCornerStyle style : kStyles) {
      Body<C> b(box_in_line(row.back, row.bottom));
      UT_CHECK(b.built);
      b.style = style;
      std::vector<ChamferEdge> in = {named(b, kLeft, kMiddle, row.parts[0])};
      if (row.parts.size() > 1) {
        in.push_back(named(b, kMiddle, kRight, row.parts[1]));
      }
      const auto r = expect(b, in, kMiddle, row.points, row.end_face, row.what);
      UT_CHECK(!r.flat_for_rounding);
      hashes.insert(content_hash(b.k));
    }
    UT_CHECK(hashes.size() == 1);
  }
}

/* The same body with its vertices or faces in another order, so with other ids. */
Shape with_order(const Shape &s, const std::vector<uint32_t> &verts, const std::vector<uint32_t> &faces)
{
  Shape out = s;
  for (uint32_t v = 0; v < s.verts.size(); v++) {
    out.verts[verts[v]] = s.verts[v];
  }
  for (uint32_t f = 0; f < s.faces.size(); f++) {
    out.faces[faces[f]] = s.faces[f];
    for (auto &loop : out.faces[faces[f]]) {
      for (uint32_t &v : loop) {
        v = verts[v];
      }
    }
  }
  return out;
}
std::vector<uint32_t> in_order(size_t n)
{
  std::vector<uint32_t> out(n);
  std::iota(out.begin(), out.end(), 0u);
  return out;
}

/* Both parts have the same side A for each order of the three vertices, so 1 and 2 never cross. A part that is chamfered alone
 * has the side A and the followed side that it has together with the other one. */
template <geom::CoordType C> void test_side_a()
{
  const Shape s = box_in_line({6});
  std::vector<uint32_t> three = {4, 5, 8}; /* the edge's vertices in box_in_line() */
  UT_CHECK(s.verts[4] == kLeft && s.verts[5] == kRight && s.verts[8] == kMiddle);
  int front = 0, top = 0;
  std::vector<uint32_t> order = {0, 1, 2};
  do {
    for (uint32_t turn = 0; turn < s.faces.size(); turn++) {
      std::vector<uint32_t> verts = in_order(s.verts.size()), faces = in_order(s.faces.size());
      for (size_t i = 0; i < 3; i++) {
        verts[three[i]] = three[order[i]];
      }
      std::rotate(faces.begin(), faces.begin() + turn, faces.end());
      const Shape shape = with_order(s, verts, faces);
      std::vector<D3> ends[3]; /* the points at the edge's left end or, for the right part, at its right end */
      std::set<bool> up;       /* whether a chamfer follows the top */
      for (int parts = 1; parts <= 3; parts++) {
        Body<C> b(shape);
        UT_CHECK(b.built);
        std::vector<ChamferEdge> in;
        std::map<PersistentId, bool> looks_up;
        for (const auto &[id, f] : picture<C>(b.k).faces) {
          looks_up[id] = unit(f.normal)[2] > 0.9;
        }
        if (parts & 1) {
          in.push_back(plain(b, kLeft, kMiddle, 1, 2));
        }
        if (parts & 2) {
          in.push_back(plain(b, kMiddle, kRight, 1, 2));
        }
        const PersistentId v[2] = {b.k.vert_id(b.vert(kLeft)), b.k.vert_id(b.vert(kRight))};
        const auto r = checked<C>(b, in, "1 and 2 for all orders of ids");
        UT_CHECK(r.refusal == ChamferRefusal::None);
        if (r.refusal != ChamferRefusal::None) {
          return;
        }
        for (const auto &c : r.chamfers) {
          up.insert(looks_up.at(c.follows));
        }
        const Picture now = picture<C>(b.k);
        for (const PersistentId &id : corner_at(r, v[parts == 2]).verts) {
          ends[parts - 1].push_back(now.verts.at(id));
        }
      }
      UT_CHECK(up.size() == 1 && *up.begin()); /* 48 against 40 */
      const bool on_front = same_places(ends[2], {{0, 0, 4}, {0, 2, 5}}, 2 * slack<C>());
      const double y = on_front ? 2 : 1, z = on_front ? 4 : 3;
      (on_front ? front : top)++;
      UT_CHECK(same_places(ends[2], {{0, 0, z}, {0, y, 5}}, 2 * slack<C>()));
      UT_CHECK(same_places(ends[0], {{0, 0, z}, {0, y, 5}}, 2 * slack<C>()));
      UT_CHECK(same_places(ends[1], {{8, 0, z}, {8, y, 5}}, 2 * slack<C>()));
    }
  } while (std::next_permutation(order.begin(), order.end()));
  UT_CHECK(front > 0 && top > 0);

  /* side_a on one of two parts counts for both, also if the other edge has the smaller id */
  for (const bool swap : {false, true}) {
    for (const bool up : {false, true}) {
      Body<C> b(s);
      std::vector<ChamferEdge> in = {plain(b, kLeft, kMiddle, 1, 2), plain(b, kMiddle, kRight, 1, 2)};
      in[swap].side_a = beside(b, in[swap].edge, up);
      const double z = up ? 3 : 4, y = up ? 1 : 2, x = 4 + y / 3; /* the dividing edge ends at the contact line on the top */
      expect(b, in, kMiddle, {{x, 0, z}, {x, y, 5}}, 0, "side_a on one part");
    }
  }
  /* each part keeps its own, so here the distances cross */
  Body<C> b(s);
  std::vector<ChamferEdge> in = {plain(b, kLeft, kMiddle, 1, 2), plain(b, kMiddle, kRight, 1, 2)};
  in[0].side_a = beside(b, in[0].edge, true);
  in[1].side_a = beside(b, in[1].edge, false);
  UT_CHECK(checked<C>(b, in, "two different side_a").refusal == ChamferRefusal::EdgesInLine);

  /* Of three parts, the outer ones have different sides A. The middle one goes with the one that has the smaller edge id, so
   * the distances cross at its other end. */
  Shape long_box = box(8, 6, 5);
  const D3 one{3, 0, 5}, two{5, 0, 5};
  insert(long_box, one);
  insert(long_box, two);
  int which[2] = {0, 0};
  for (uint32_t turn = 0; turn < 10; turn++) { /* edge ids come from those of the vertices */
    std::vector<uint32_t> verts = in_order(long_box.verts.size());
    std::rotate(verts.begin(), verts.begin() + turn, verts.end());
    Body<C> b3(with_order(long_box, verts, in_order(long_box.faces.size())));
    UT_CHECK(b3.built);
    std::vector<ChamferEdge> parts = {plain(b3, kLeft, one, 1, 2), plain(b3, one, two, 1, 2), plain(b3, two, kRight, 1, 2)};
    parts[0].side_a = beside(b3, parts[0].edge, true);
    parts[2].side_a = beside(b3, parts[2].edge, false);
    const bool left = b3.k.edge_id(parts[0].edge) < b3.k.edge_id(parts[2].edge);
    which[left]++;
    const auto r = checked<C>(b3, parts, "a part between two different side_a");
    UT_CHECK(r.refusal == ChamferRefusal::EdgesInLine && r.issue.id == b3.k.vert_id(b3.vert(left ? two : one)));
  }
  UT_CHECK(which[0] > 0 && which[1] > 0);
}

/* Which side each chamfer follows, as "top" or "front" for each edge of the line from left to right. */
template <geom::CoordType C>
std::string followed(const Shape &s, const std::vector<D3> &line, const std::vector<bool> &selected,
                     const std::vector<From> &from = {})
{
  Body<C> b(s);
  UT_CHECK(b.built);
  std::map<PersistentId, bool> up;
  std::map<PersistentId, std::set<PersistentId>> own;
  for (const auto &[id, f] : picture<C>(b.k).faces) {
    up[id] = unit(f.normal)[2] > 0.9;
  }
  for (const auto &[id, e] : picture<C>(b.k).edges) {
    own[id].insert(e.faces.begin(), e.faces.end());
  }
  std::vector<ChamferEdge> in;
  for (size_t i = 0; i + 1 < line.size(); i++) {
    if (selected[i]) {
      in.push_back(named(b, line[i], line[i + 1], {0.5, 0.5}));
      if (!from.empty()) {
        in.back().material = ChamferMaterial{from[i], {}};
      }
    }
  }
  const auto r = checked<C>(b, in, "followed faces");
  UT_CHECK(r.refusal == ChamferRefusal::None);
  std::string out;
  for (const auto &c : r.chamfers) {
    UT_CHECK(own.at(c.edge).count(c.follows)); /* its own face, not another one on that side */
    out += up.at(c.follows) ? "top " : "front ";
  }
  return out;
}

template <geom::CoordType C> void test_followed()
{
  const std::vector<D3> line = {kLeft, kMiddle, kRight};
  /* 48 on the top, 40 in front */
  UT_CHECK(followed<C>(box_in_line(), line, {true, true}) == "top top ");
  UT_CHECK(followed<C>(box_in_line({4}), line, {true, true}) == "top top ");
  UT_CHECK(followed<C>(box_in_line({4}), line, {true, false}) == "top ");
  UT_CHECK(followed<C>(box_in_line({4}), line, {false, true}) == "top ");
  UT_CHECK(followed<C>(box_in_line({4}, {4}), line, {true, true}) == "top top ");
  /* a setting of one part changes nothing for the other */
  UT_CHECK(followed<C>(box_in_line({4}), line, {true, true}, {From::SideA, From::Automatic}) == "front top ");
  UT_CHECK(followed<C>(box_in_line({4}), line, {true, true}, {From::Automatic, From::SideB}) == "top top ");
  /* the top has 36 and 12, the front 32 */
  Shape s = box(8, 6, 4);
  cut(s, {6, 0, 4}, {6, 6, 4});
  UT_CHECK(followed<C>(s, {{0, 0, 4}, {6, 0, 4}, {8, 0, 4}}, {true, true}) == "top top ");
  UT_CHECK(followed<C>(s, {{0, 0, 4}, {6, 0, 4}, {8, 0, 4}}, {false, true}) == "top ");
  /* The top has 12, 12 and a wedge of 24 between them, the front 40. The wedge touches the line in one vertex only. */
  s = box_in_line({0, 8});
  UT_CHECK(followed<C>(s, line, {true, true}) == "top top ");
  UT_CHECK(followed<C>(s, line, {true, false}) == "top ");

  /* Both sides have 48, so the smallest face id of a side decides. It can be that of a face beside only one of the parts. */
  s = box_in_line({4}, {}, 6);
  int ups = 0;
  for (uint32_t turn = 0; turn < 2 * s.faces.size(); turn++) {
    std::vector<uint32_t> faces = in_order(s.faces.size());
    std::rotate(faces.begin(), faces.begin() + turn % s.faces.size(), faces.end());
    if (turn >= s.faces.size()) {
      std::reverse(faces.begin(), faces.end());
    }
    const std::string got = followed<C>(with_order(s, in_order(s.verts.size()), faces), {{0, 0, 6}, {4, 0, 6}, {8, 0, 6}}, {true, true});
    UT_CHECK(got == "top top " || got == "front front ");
    ups += got == "top top ";
  }
  UT_CHECK(ups > 0 && ups < int(2 * s.faces.size()));

  /* three parts, all combinations: the top is divided at both vertices, 12, 30 and 6 against 40 */
  s = box(8, 6, 5);
  cut(s, {2, 0, 5}, {2, 6, 5});
  cut(s, {7, 0, 5}, {7, 6, 5});
  const std::vector<D3> three = {kLeft, {2, 0, 5}, {7, 0, 5}, kRight};
  for (int set = 1; set < 8; set++) {
    std::string want;
    for (int i = 0; i < 3; i++) {
      want += set >> i & 1 ? "top " : "";
    }
    UT_CHECK(followed<C>(s, three, {(set & 1) != 0, (set & 2) != 0, (set & 4) != 0}) == want);
  }
  /* three parts with other distances each: two end faces */
  Body<C> b(s);
  const std::vector<ChamferEdge> in = {named(b, three[0], three[1], {1, 1}), named(b, three[1], three[2], {0.5, 0.5}),
                                       named(b, three[2], three[3], {1, 0.5})};
  const auto r = expect(b, in, three[1], {{2, 0, 4}, {2, 1, 5}, {2, 0, 4.5}, {2, 0.5, 5}}, 4, "three parts");
  UT_CHECK(r.refusal == ChamferRefusal::None && r.corners.size() == 4);
}

/* Distances that cross are refused by name in all styles. If they cross by less than rounding, they are taken as equal. */
template <geom::CoordType C> void test_crossing()
{
  for (const ChamferCornerStyle style : kStyles) {
    Body<C> b(box_in_line({6}));
    b.style = style;
    const std::vector<ChamferEdge> in = {named(b, kLeft, kMiddle, {1, 1.5}), named(b, kMiddle, kRight, {1.5, 1})};
    const auto r = checked<C>(b, in, "distances that cross");
    UT_CHECK(r.refusal == ChamferRefusal::EdgesInLine && r.issue.kind == ident::ElemKind::Vertex);
    UT_CHECK(r.issue.id == b.k.vert_id(b.vert(kMiddle)));
    UT_CHECK(r.message == "two parts of a straight edge have distances that cross; give both parts the same distances");
  }
  const double little = std::is_same_v<C, Lattice> ? 0.75 / 1024 : std::is_same_v<C, float> ? 1e-6 : 1e-10;
  Body<C> b(box_in_line());
  expect(b, {named(b, kLeft, kMiddle, {1, 1 + little}), named(b, kMiddle, kRight, {1 + little, 1})}, kMiddle,
         {{4, 0, 4}, {4, 1, 5}}, 0, "distances that nearly cross");
  Body<C> b2(box_in_line());
  const auto r = checked<C>(b2, {named(b2, kLeft, kMiddle, {1, 1.01}), named(b2, kMiddle, kRight, {1.01, 1})}, "cross a little");
  UT_CHECK(r.refusal == ChamferRefusal::EdgesInLine);
}

/* The edge across follows a dividing edge up to the largest distance. If a part is too short for that, it goes square across. */
template <geom::CoordType C> void test_short_part()
{
  Shape s = prism({{0, 0}, {4.875, 0}, {9.875, 5}, {0, 5}}, 5);
  UT_CHECK(cut(s, kMiddle, {9, 5, 5}));
  {
    Body<C> b(s);
    UT_CHECK(b.built);
    const std::vector<ChamferEdge> in = {named(b, kLeft, kMiddle, {1, 1}), named(b, kMiddle, {4.875, 0, 5}, {1, 1})};
    expect(b, in, kMiddle, {{4, 0, 4}, {4, 1, 5}, {5, 1, 5}}, 0, "a short part");
  }
  /* with a longer part, it goes to the dividing edge's end */
  for (D3 &p : s.verts) {
    p[0] += p[0] > 4.5 ? 1 : 0;
  }
  s.verts.back()[0] = 9; /* the dividing edge's end stays */
  Body<C> b(s);
  UT_CHECK(b.built);
  const std::vector<ChamferEdge> in = {named(b, kLeft, kMiddle, {1, 1}), named(b, kMiddle, {5.875, 0, 5}, {1, 1})};
  expect(b, in, kMiddle, {{5, 0, 4}, {5, 1, 5}}, 0, "a longer part");
}

/* The result doesn't depend on the order of the edges, and new ids come from the seed. */
template <geom::CoordType C> void test_order()
{
  Shape s = box(8, 6, 5);
  cut(s, {2, 0, 5}, {3, 6, 5});
  cut(s, {5, 0, 5}, {4, 6, 5});
  std::set<PersistentId> hashes, seeds, ids;
  std::mt19937 rng(7);
  for (int i = 0; i < 6; i++) {
    Body<C> b(s);
    UT_CHECK(b.built);
    std::vector<ChamferEdge> in = {plain(b, kLeft, {2, 0, 5}, 0.5, 1), plain(b, {2, 0, 5}, {5, 0, 5}, 0.5, 0.75),
                                   plain(b, {5, 0, 5}, kRight, 0.5, 0.75), plain(b, {0, 0, 0}, kLeft, 0.25, 0.5)};
    std::shuffle(in.begin(), in.end(), rng);
    const auto r = checked<C>(b, in, "any order", i < 5 ? "one" : "two");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    (i < 5 ? hashes : seeds).insert(content_hash(b.k));
    for (const auto &c : r.chamfers) {
      ids.insert(c.face);
    }
  }
  UT_CHECK(hashes.size() == 1 && !hashes.count(*seeds.begin()) && ids.size() == 8);
}

/* A dividing edge's values go on along the edge across, if the chamfers follow the two faces that it divides. */
template <geom::CoordType C> void test_marks()
{
  for (const bool front : {false, true}) {
    Body<C> b(box_in_line({6}), {}, true, [&](topo::Complex<C> &k) {
      auto &number = column<uint32_t>(k, topo::Grp::Edges, "number", 5u);
      k.edges.for_each_live([&](uint32_t e) { number.set(e, 100 + e); });
    });
    UT_CHECK(b.built);
    const uint32_t divider = 100 + b.edge(kMiddle, {6, 6, 5}).i;
    std::vector<ChamferEdge> in = {named(b, kLeft, kMiddle, {1, 1}), named(b, kMiddle, kRight, {1, 1})};
    for (ChamferEdge &e : in) {
      e.material = ChamferMaterial{front ? From::SideA : From::SideB, {}};
    }
    UT_CHECK(checked<C>(b, in, "marks").refusal == ChamferRefusal::None);
    const auto &number = column_of<uint32_t>(b.k, topo::Grp::Edges, "number");
    const double x = 4 + 1.0 / 3;
    const EdgeRef across = b.edge({x, 0, 4}, {x, 1, 5}), rest = b.edge({x, 1, 5}, {6, 6, 5});
    UT_CHECK(across && rest);
    if (!across || !rest) {
      continue;
    }
    UT_CHECK(number[rest.i] == divider);
    UT_CHECK(number[across.i] == (front ? 5 : divider)); /* both follow the front, which isn't divided */
  }
}

/* UVs and other values at corners, on bodies that are turned. */
template <geom::CoordType C> void test_uvs()
{
  Seen seen;
  struct Case {
    const char *what;
    std::vector<double> back, bottom;
    std::vector<Pair> parts;
  };
  const std::vector<Case> cases = {
      {"UVs, both", {}, {}, {{1, 1}, {1, 1}}},
      {"UVs, top divided square", {4}, {}, {{1, 0.5}, {1, 0.5}}},
      {"UVs, both divided at a slant", {6}, {2}, {{1, 1}, {1, 1}}},
      {"UVs, a wedge", {1, 6}, {}, {{1, 1}, {1, 1}}},
      {"UVs, one part", {2}, {5}, {{1, 1}}},
      {"UVs, a step", {6}, {2}, {{1, 1}, {1.5, 1.25}}},
      {"UVs, a step on one side", {}, {3, 4}, {{1, 1}, {1, 1.5}}},
  };
  for (const Case &c : cases) {
    for (const From end : {From::Automatic, From::SideA, From::SideB}) {
      for (const BuildHow &how : {BuildHow{}, rounded()}) {
        const auto place_of = [&](const D3 &p) { return how.map ? how.map(p) : p; };
        const Shape s = box_in_line(c.back, c.bottom);
        const auto edges = [&](const Body<C> &b) {
          std::vector<ChamferEdge> in;
          for (size_t i = 0; i < c.parts.size(); i++) {
            const EdgeRef e = b.edge(place_of(i ? kMiddle : kLeft), place_of(i ? kRight : kMiddle));
            UT_CHECK(bool(e));
            /* the front is side A, also in a turned body: its loop has the edge's old lower corners */
            FaceRef front;
            const D3 up = sub(place_of({4, 3, 5}), place_of({4, 3, 0}));
            b.k.for_each_radial(e, [&](CoedgeRef x) {
              if (std::fabs(dot(unit(shape_of<C>(b.k, b.k.face_of(x)).normal), unit(up))) < 0.5) {
                front = b.k.face_of(x);
              }
            });
            in.push_back({e, {c.parts[i].front * unit_of<C>(), c.parts[i].top * unit_of<C>()}, front});
          }
          return in;
        };
        UT_CHECK(check_uvs<C>(s, how, ChamferCornerStyle::Automatic, end, edges, c.what, seen));
      }
    }
  }
  UT_CHECK(seen.ends > 0 && seen.unfolded > 0);
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view s) {
    fprintf(stderr, "%.*s\n", int(s.size()), s.data());
    UT_CHECK(false);
  });
  const auto all = []<typename C>(C) {
    test_table<C>();
    test_side_a<C>();
    test_followed<C>();
    test_crossing<C>();
    test_short_part<C>();
    test_order<C>();
    test_marks<C>();
    test_uvs<C>();
  };
  all(double());
  all(float());
  all(Lattice());
  return ut_test_end();
}
