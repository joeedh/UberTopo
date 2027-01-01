/* ops::chamfer_corners(): what the corners of a chamfer can be, compared with what ops::chamfer() then makes.
 *
 *   test_ops_chamfer_options */

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>

#include "support/chamfer_values.h"
#include "ubertopo/ops/chamfer/chamfer_corners.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_test;
using geom::Lattice;
using ident::ElemKind;
using ops::ChamferCornerChoice;
using ops::ChamferCorners;
using ops::ChamferCornerStyle;
using ops::CornerMisfit;
using ops::CornerWayName;

namespace {

using Option = ChamferCorners::Option;
constexpr ChamferCornerStyle kStyles[] = {ChamferCornerStyle::Automatic, ChamferCornerStyle::Point, ChamferCornerStyle::Flat,
                                          ChamferCornerStyle::Square};

bool same(const CornerWayName &a, const CornerWayName &b)
{
  return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

/* Plans, and checks that nothing changes and that the answer makes sense by itself. */
template <geom::CoordType C>
ChamferCorners plan(const Body<C> &b, const std::vector<ChamferEdge> &edges, const std::vector<ChamferCornerChoice> &choices = {})
{
  const PersistentId hash = topo::content_hash(b.k);
  const uint64_t version = b.k.version();
  const uint32_t done = b.j.undo_count(), undone = b.j.redo_count();
  ops::ChamferInput in;
  in.edges = edges;
  in.corner_style = b.style;
  in.choices = choices;
  ChamferCorners out;
  const EditCode c = ops::chamfer_corners<C>(*b.ed, in, out);
  UT_CHECK(topo::content_hash(b.k) == hash && b.k.version() == version);
  UT_CHECK(b.j.undo_count() == done && b.j.redo_count() == undone);
  const ops::ChamferResult &r = out.refused;
  UT_CHECK((c == EditCode::Ok) == (r.refusal == ChamferRefusal::None) && r.issue.code == c && b.names_what_exists(r));
  UT_CHECK((out.corners.size() != 0) == (c == EditCode::Ok) && r.message.empty() == (c == EditCode::Ok));
  UT_CHECK(r.refusal != ChamferRefusal::TooLong);
  UT_CHECK((out.scale < 1) == (out.too_long != ident::kNoId));
  UT_CHECK(out.too_long == ident::kNoId || b.exists(ElemKind::Edge, out.too_long));
  for (const ChamferCorners::Corner &x : out.corners) {
    UT_CHECK(b.exists(ElemKind::Vertex, x.vertex) && x.faces.size() != 0 && x.chosen < x.options.size());
    UT_CHECK(x.options[x.chosen].misfit == CornerMisfit::None);
    UT_CHECK(std::all_of(x.faces.begin(), x.faces.end(), [&](PersistentId f) { return b.exists(ElemKind::Face, f); }));
    int last = 0;
    for (const Option &o : x.options) {
      const bool fits = o.misfit == CornerMisfit::None;
      UT_CHECK(o.style != ChamferCornerStyle::Automatic && int(o.style) >= last && fits == (o.way.points.size() != 0));
      UT_CHECK(fits || o.style != ChamferCornerStyle::Point);
      last = int(o.style);
    }
  }
  return out;
}

/* Whether the new vertices are the option's points, and its segments are edges between them. Call it after the chamfer.
 * @p vertex is where the old vertex was. */
template <geom::CoordType C>
bool is_made(const Body<C> &b, const Option &o, const ops::ChamferResult::Corner &made, const litestl::math::double3 &vertex)
{
  if (made.style != o.style || (o.style == ChamferCornerStyle::Point && !same(made.ways[made.used], o.way.name)) ||
      made.verts.size() != o.way.points.size())
  {
    fprintf(stderr, "  another style or way, or %d points instead of %d\n", int(made.verts.size()), int(o.way.points.size()));
    return false;
  }
  std::vector<VertRef> at;
  for (const auto &p : o.way.points) {
    for (const PersistentId id : made.verts) {
      const VertRef v(std::as_const(*b.ed).find_id(Grp::Verts, id).row);
      const litestl::math::double3 q = geom::to_double3<C>(b.k.pos(v));
      double off = 0;
      for (int x = 0; x < 3; x++) {
        off = std::max(off, std::fabs(q[x] - (vertex[x] + p.at[x])));
      }
      if (off <= 1e-12 * unit_of<C>()) {
        at.push_back(v);
        break;
      }
    }
  }
  if (at.size() != o.way.points.size()) {
    fprintf(stderr, "  a point of the option isn't a new vertex\n");
    return false;
  }
  for (const auto &e : o.way.new_edges) {
    bool found = false;
    b.k.for_each_edge_at(at[e.a], [&](EdgeRef x) {
      const auto ends = b.k.edge_verts(x);
      found = found || ends[0] == at[e.b] || ends[1] == at[e.b];
    });
    if (!found) {
      fprintf(stderr, "  a segment of the option isn't an edge\n");
      return false;
    }
  }
  return true;
}

struct Count {
  int chamfers = 0, options = 0, misfits = 0, flat = 0, by_itself[4] = {0, 0, 0, 0};
};

/* Compares the plan with the chamfer, and if @p each, makes each option of each corner. The body is as before afterwards. */
template <geom::CoordType C>
void compare(const char *what, Body<C> &b, const std::vector<ChamferEdge> &edges, std::vector<ChamferCornerChoice> choices,
             bool each, Count &n)
{
  const ChamferCorners q = plan<C>(b, edges, choices);
  const auto row = [&](PersistentId id) { return VertRef(std::as_const(*b.ed).find_id(Grp::Verts, id).row); };
  std::map<PersistentId, litestl::math::double3> places;
  for (const auto &c : q.corners) {
    places[c.vertex] = geom::to_double3<C>(b.k.pos(row(c.vertex)));
  }
  const auto r = b.run(edges, {}, choices);
  if (q.refused.refusal != ChamferRefusal::None) {
    UT_CHECK(r.refusal == q.refused.refusal && r.issue.id == q.refused.issue.id && r.message == q.refused.message);
    return;
  }
  UT_CHECK((q.scale < 1) == (r.refusal == ChamferRefusal::TooLong));
  if (q.scale < 1) {
    UT_CHECK(q.scale == r.scale && q.too_long == r.issue.id);
    return;
  }
  if (r.refusal != ChamferRefusal::None) {
    fprintf(stderr, "  %s: %s\n", what, r.message.c_str());
    UT_CHECK(false);
    return;
  }
  const int fails = ubertopo::test::failures();
  n.chamfers++;
  n.flat += r.flat_for_rounding;
  UT_CHECK(r.corners.size() == q.corners.size());
  for (uint32_t i = 0; i < q.corners.size() && i < r.corners.size() && !r.flat_for_rounding; i++) {
    const auto &c = q.corners[i];
    UT_CHECK(r.corners[i].vertex == c.vertex && r.corners[i].fell_back == c.fell_back && r.corners[i].why == c.why);
    UT_CHECK(is_made<C>(b, c.options[c.chosen], r.corners[i], places.at(c.vertex)));
  }
  UT_CHECK(b.ed->undo() == EditCode::Ok);

  for (uint32_t i = 0; each && i < q.corners.size(); i++) {
    const auto &c = q.corners[i];
    for (const Option &o : c.options) {
      n.misfits += o.misfit != CornerMisfit::None;
      ChamferCornerChoice mine{row(c.vertex), o.style, {}};
      if (o.style == ChamferCornerStyle::Point) {
        mine.way = o.way.name;
      }
      std::vector<ChamferCornerChoice> with = choices;
      std::erase_if(with, [&](const auto &x) { return x.vertex == mine.vertex; });
      with.push_back(mine);
      const auto made = b.run(edges, {}, with);
      if (made.refusal != ChamferRefusal::None) {
        fprintf(stderr, "  %s, an option of style %d: %s\n", what, int(o.style), made.message.c_str());
        UT_CHECK(false);
        continue;
      }
      const auto &m = made.corners[i];
      if (o.misfit != CornerMisfit::None) {
        UT_CHECK(m.style == ChamferCornerStyle::Point && m.fell_back && m.why == o.misfit);
      }
      else if (!made.flat_for_rounding) {
        UT_CHECK(!m.fell_back);
        UT_CHECK(is_made<C>(b, o, m, places.at(c.vertex)));
        n.options++;
        n.by_itself[int(o.style)]++;
      }
      UT_CHECK(b.ed->undo() == EditCode::Ok);
    }
  }
  if (ubertopo::test::failures() != fails) {
    fprintf(stderr, "  in %s, corner style %d\n", what, int(b.style));
  }
}

/* The edges between two faces that aren't in one plane. */
template <geom::CoordType C> std::vector<EdgeRef> sharp(const Body<C> &b)
{
  std::vector<EdgeRef> out;
  for (const EdgeRef e : b.all_edges()) {
    std::vector<D3> normals;
    b.k.for_each_radial(e, [&](topo::CoedgeRef c) { normals.push_back(unit(shape_of<C>(b.k, b.k.face_of(c)).normal)); });
    if (normals.size() == 2 && len(cross(normals[0], normals[1])) > 1e-2) {
      out.push_back(e);
    }
  }
  return out;
}

/* Around the vertex (0, 0, 0), Flat doesn't fit for the edges from there to vertices 1 and 3. */
Shape twisted()
{
  Shape s;
  s.verts = {{0, 0, 0}, {0, 3, 0}, {-3, 3, 0}, {2, -3, 2}, {3, -1, -1}, {0, 0, -6}};
  s.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{0, 3, 4}}, {{0, 4, 1}}, {{5, 2, 1}}, {{5, 3, 2}}, {{5, 4, 3}}, {{5, 1, 4}}};
  return s;
}

/* All styles on these bodies, with all edges and with some. */
template <geom::CoordType C> void test_bodies(const char *type)
{
  Shape divided = box(8, 6, 5);
  cut(divided, {3, 0, 5}, {4.5, 6, 5});
  cut(divided, {0, 0, 2}, {0, 6, 3});
  const std::pair<const char *, Shape> bodies[] = {
      {"box", box(4, 5, 6)},
      {"house", house()},
      {"pyramid", pyramid(4, 5, 6)},
      {"L", prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 4)},
      {"tower", cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4)},
      {"notch", cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 1}, {0, 1, 1}, {1, 1, 1}}, 4)},
      {"divided box", divided},
      {"open box", without(box(4, 5, 6), {1})},
  };
  Count n;
  std::mt19937 rng(7);
  for (const auto &[name, shape] : bodies) {
    for (const bool all : {true, false}) {
      BuildHow how;
      how.projectable = true;
      how.map = all ? Map{} : turned(0.7);
      Body<C> b(shape, how);
      UT_CHECK(b.built);
      std::vector<EdgeRef> edges = sharp<C>(b);
      std::erase_if(edges, [&](EdgeRef) { return !all && rng() % 2; });
      std::vector<ChamferCornerChoice> choices;
      if (!all) {
        choices.push_back({b.k.edge_verts(edges[0])[0], ChamferCornerStyle::Square, {}});
      }
      for (const ChamferCornerStyle style : kStyles) {
        b.style = style;
        /* the options are the same for each style, so one is enough */
        const bool each = style == kStyles[all ? 2 : rng() % 4];
        compare<C>(name, b, b.input(edges, 0.5, std::string_view(name) == "divided box" ? 0 : 0.4), choices, each, n);
      }
    }
  }
  Body<C> b(twisted(), {{}, true});
  UT_CHECK(b.built);
  const auto edges = b.input({b.edge({0, 0, 0}, {0, 3, 0}), b.edge({0, 0, 0}, {2, -3, 2})}, 0.25);
  for (const ChamferCornerStyle style : kStyles) {
    b.style = style;
    compare<C>("twisted", b, edges, {}, true, n);
  }
  printf("  %s: %d chamfers, %d options made (%d Point, %d Flat, %d Square), %d that don't fit, %d flat for rounding\n", type,
         n.chamfers, n.options, n.by_itself[1], n.by_itself[2], n.by_itself[3], n.misfits, n.flat);
  UT_CHECK(n.chamfers == 68 && n.misfits == 4 && n.by_itself[1] > 200 && n.by_itself[2] > 100 && n.by_itself[3] > 100);
}

/* A complex that takes only exactly flat faces. Where rounding bends a patch, the option has its triangles. */
template <geom::CoordType C> void test_exactly_flat()
{
  constexpr bool rounds = !std::is_same_v<C, double>;
  const Shape tower = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4);
  std::mt19937 rng(6);
  Count n;
  for (int round = 0; round < 8; round++) {
    Body<C> b(tower);
    std::vector<ChamferEdge> edges;
    for (const EdgeRef e : b.all_edges()) {
      const double first = 0.2 + double(rng() % 16) / 15;
      edges.push_back(b.input({e}, first, 0.2 + double(rng() % 16) / 15)[0]);
    }
    b.style = ChamferCornerStyle::Automatic;
    compare<C>("exactly flat", b, edges, {}, false, n);
    b.style = round % 2 ? ChamferCornerStyle::Flat : ChamferCornerStyle::Square;
    compare<C>("exactly flat", b, edges, {}, false, n);
  }
  UT_CHECK(n.chamfers == 16 && (n.flat > 0) == rounds);

  /* All six edges at the middle, with distances for which the patch is flat until it is rounded: its points lie in the plane
   * 7x + 13y + 10z = 0. The distances are for the face that looks along `axis`, and for the other one. */
  const D3 middle{4, 4, 4};
  const struct {
    int along, axis;
    double distance[2];
  } six[] = {{2, 0, {0.5, 0.5}}, {0, 1, {0.35, 0.35 / 1.3}}, {1, 0, {0.65, 0.5}}};
  Body<C> b(tower);
  std::vector<ChamferEdge> edges;
  for (const auto &x : six) {
    for (const double way : {-4.0, 4.0}) {
      D3 far = middle;
      far[x.along] += way;
      ChamferEdge e = b.input({b.edge(middle, far)}, x.distance[0], x.distance[1])[0];
      b.k.for_each_radial(e.edge, [&](topo::CoedgeRef c) {
        const FaceRef f = b.k.face_of(c);
        e.side_a = shape_of<C>(b.k, f).normal[x.axis] != 0 ? f : e.side_a;
      });
      edges.push_back(e);
    }
  }
  b.style = ChamferCornerStyle::Flat;
  compare<C>("a flat patch", b, edges, {}, false, n);
  for (const auto &c : plan<C>(b, edges).corners) {
    UT_CHECK(c.vertex != b.k.vert_id(b.vert(middle)) || c.options[c.chosen].way.patch.size() == (rounds ? 4 : 1));
  }
}

/* Chosen ways: the plan has to see them as the chamfer does, also the second best and one that isn't possible. */
template <geom::CoordType C> void test_ways()
{
  const Shape steps = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0, 0, 1}}, 4);
  Body<C> b(steps, {{}, true});
  const D3 at{4, 4, 4};
  const VertRef top = b.vert(at);
  const auto edges = b.input({b.edge(at, {4, 4, 8}), b.edge(at, {4, 0, 4})}, 1);
  b.style = ChamferCornerStyle::Flat;
  const auto at_top = [&](const ChamferCorners &q) {
    for (const auto &c : q.corners) {
      if (c.vertex == b.k.vert_id(top)) {
        return c;
      }
    }
    UT_CHECK(false);
    return ChamferCorners::Corner{};
  };
  const auto c = at_top(plan<C>(b, edges));
  const int ways = int(std::count_if(c.options.begin(), c.options.end(),
                                     [](const Option &o) { return o.style == ChamferCornerStyle::Point; }));
  UT_CHECK(ways >= 2 && c.options[c.chosen].style == ChamferCornerStyle::Flat && !c.fell_back);
  for (int i = 0; i < ways; i++) {
    const auto d = at_top(plan<C>(b, edges, {{top, {}, c.options[i].way.name}}));
    UT_CHECK(int(d.chosen) == i && !d.fell_back && d.options.size() == c.options.size());
  }
  CornerWayName none = c.options[0].way.name;
  none.append(none[0]);
  none[none.size() - 1].a.kind = ops::CornerPlaneKind::EndAlongEdge;
  const auto d = at_top(plan<C>(b, edges, {{top, {}, none}}));
  UT_CHECK(d.chosen == 0 && d.fell_back && d.why == CornerMisfit::None);
}

/* With one chamfer at a corner, and in the middle of a straight edge, there is only Point. */
template <geom::CoordType C> void test_only_point()
{
  Body<C> b(box_in_line({3, 6}, {5}), {{}, true});
  UT_CHECK(b.built);
  b.style = ChamferCornerStyle::Square;
  const VertRef middle = b.vert({4, 0, 5});
  const auto q = plan<C>(b, b.input({b.edge({0, 0, 5}, {4, 0, 5}), b.edge({4, 0, 5}, {8, 0, 5}), b.edge({8, 0, 5}, {8, 6, 5})}, 0.5));
  UT_CHECK(q.corners.size() == 4);
  for (const auto &c : q.corners) {
    const bool both = c.vertex == b.k.vert_id(b.vert({8, 0, 5}));
    UT_CHECK((c.options[c.options.size() - 1].style != ChamferCornerStyle::Point) == both);
    UT_CHECK(c.options[c.chosen].style == (both ? ChamferCornerStyle::Square : ChamferCornerStyle::Point) && !c.fell_back);
    UT_CHECK(c.faces.size() == (c.vertex == b.k.vert_id(middle) ? 5 : 3));
  }
}

/* Two cubes that touch in a vertex: a corner for each, which the faces tell apart. */
template <geom::CoordType C> void test_fans()
{
  Shape other = box(4, 4, 4);
  for (D3 &p : other.verts) {
    p = plus(p, {4, 4, 4});
  }
  Body<C> b(joined(box(4, 4, 4), other), {{}, true});
  UT_CHECK(b.built);
  const VertRef middle = b.vert({4, 4, 4});
  const auto edges = b.input(b.edges_at(middle), 0.5);
  const auto q = plan<C>(b, edges);
  const auto r = b.run(edges);
  UT_CHECK(r.refusal == ChamferRefusal::None && r.corners.size() == q.corners.size());
  std::vector<std::set<PersistentId>> faces;
  for (uint32_t i = 0; i < q.corners.size() && i < r.corners.size(); i++) {
    UT_CHECK(q.corners[i].vertex == r.corners[i].vertex);
    if (q.corners[i].vertex == r.corners[i].vertex && q.corners[i].options.size() == 3) {
      faces.push_back({q.corners[i].faces.begin(), q.corners[i].faces.end()});
    }
  }
  UT_CHECK(faces.size() == 2);
  if (faces.size() == 2) {
    /* in the order of the smallest face */
    UT_CHECK(faces[0].size() == 3 && faces[1].size() == 3 && *faces[0].begin() < *faces[1].begin());
    UT_CHECK(std::none_of(faces[0].begin(), faces[0].end(), [&](PersistentId f) { return faces[1].count(f); }));
  }
}

/* In the middle of a straight edge, the way has an empty name. If that is chosen and another fan touches there, it isn't a
 * mistake that the other fan doesn't have it. */
template <geom::CoordType C> void test_empty_name()
{
  const D3 middle{4, 0, 5};
  Body<C> b(joined(box_in_line(), hull({middle, {5, -2, 7}, {3, -2, 7}, {4, -3, 5.5}})), {{}, true});
  UT_CHECK(b.built);
  auto edges = b.input({b.edge({0, 0, 5}, middle), b.edge(middle, {8, 0, 5})}, 0.5);
  edges.push_back(b.input({b.edge(middle, {5, -2, 7})}, 0.05)[0]);
  const std::vector<ChamferCornerChoice> choices = {{b.vert(middle), {}, CornerWayName{}}};
  Count n;
  compare<C>("an empty name", b, edges, choices, false, n);
  int here = 0;
  for (const auto &c : plan<C>(b, edges, choices).corners) {
    here += c.vertex == b.k.vert_id(b.vert(middle));
    UT_CHECK(!c.fell_back);
  }
  UT_CHECK(n.chamfers == 1 && here == 2);
}

/* The scale is the largest at which the edges are long enough, for distances that fit and for others. */
template <geom::CoordType C> void test_scale()
{
  const auto fits = [](const Body<C> &b, std::vector<ChamferEdge> edges, double by) {
    for (ChamferEdge &e : edges) {
      e.distance[0] *= by;
      e.distance[1] *= by;
    }
    return plan<C>(b, edges).too_long == ident::kNoId;
  };
  const auto exact = [&](const char *what, const Body<C> &b, const std::vector<EdgeRef> &edges) {
    for (const double distance : {0.25, 20.0}) {
      const auto in = b.input(edges, distance);
      const ChamferCorners q = plan<C>(b, in);
      UT_CHECK(q.refused.refusal == ChamferRefusal::None && (q.scale < 1) == (distance > 1));
      if (!fits(b, in, q.scale * 0.999) || fits(b, in, q.scale * 1.01)) {
        fprintf(stderr, "  %s, distance %g: the scale isn't %g\n", what, distance, q.scale);
        UT_CHECK(false);
      }
      /* corners are described also if they don't fit */
      UT_CHECK(q.corners.size() != 0);
    }
  };
  BuildHow how;
  how.projectable = true;
  Body<C> b(box(4, 5, 6), how);
  for (const ChamferCornerStyle style : kStyles) {
    b.style = style;
    exact("box", b, b.all_edges());
    exact("three edges", b, b.edges_at(b.vert({0, 0, 0})));
  }
  /* The edge that is too short is the shortest one. */
  const auto q = plan<C>(b, b.input(b.all_edges(), 2.5));
  const auto ends = b.k.edge_verts(EdgeRef(std::as_const(*b.ed).find_id(Grp::Edges, q.too_long).row));
  UT_CHECK(std::fabs(len(sub(place<C>(b.k, ends[0]), place<C>(b.k, ends[1]))) - 4) < 0.01);
  Body<C> l(prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 4), how);
  exact("L", l, l.all_edges());
  /* A straight edge with a short part in the middle. The edges across at its ends go to edges that divide the top and the front,
   * and come closer to each other if the distances grow. Then the corners become square, and there is room for more. */
  Shape s = box(8, 6, 5);
  const D3 first{3.8, 0, 5}, second{4.2, 0, 5};
  insert(s, first);
  insert(s, second);
  cut(s, first, {7, 6, 5});
  cut(s, second, {1, 0, 0});
  Body<C> line(s, how);
  UT_CHECK(line.built);
  exact("a straight edge", line, {line.edge({0, 0, 5}, first), line.edge(first, second), line.edge(second, {8, 0, 5})});
}

/* Refusals are those of the chamfer. Ids that are taken are left to the chamfer. */
template <geom::CoordType C> void test_refused()
{
  Body<C> b(box_in_line(), {{}, true});
  const EdgeRef e = b.edge({0, 0, 5}, {4, 0, 5});
  const auto same_refusal = [&](const std::vector<ChamferEdge> &edges, const std::vector<ChamferCornerChoice> &choices,
                                ChamferRefusal why) {
    const auto q = plan<C>(b, edges, choices);
    const auto r = b.run(edges, {}, choices);
    UT_CHECK(q.refused.refusal == why && r.refusal == why && q.refused.issue.kind == r.issue.kind &&
             q.refused.issue.id == r.issue.id && q.refused.message == r.message);
  };
  same_refusal({}, {}, ChamferRefusal::NoEdges);
  same_refusal(b.input({e}, -1), {}, ChamferRefusal::BadDistance);
  same_refusal(b.input({e}, 1), {{b.vert({8, 6, 0}), ChamferCornerStyle::Flat, {}}}, ChamferRefusal::BadChoice);
  /* each part of a straight edge is wider on another side */
  auto wider = b.input({e, b.edge({4, 0, 5}, {8, 0, 5})}, 1);
  b.k.for_each_radial(e, [&](topo::CoedgeRef c) { wider[0].side_a = b.k.face_of(c); });
  wider[0].distance[0] *= 2;
  wider[1].distance[1] *= 2;
  same_refusal(wider, {}, ChamferRefusal::EdgesInLine);

  const auto r = b.run(b.input({e}, 1), "taken");
  UT_CHECK(r.refusal == ChamferRefusal::None && b.ed->undo() == EditCode::Ok);
  const PersistentId face = r.chamfers[0].face;
  b.take_face_id(face);
  UT_CHECK(b.run(b.input({e}, 1), "taken").refusal == ChamferRefusal::IdTaken);
  ops::ChamferInput in;
  const auto edges = b.input({e}, 1);
  in.edges = edges;
  in.seed = "taken";
  ChamferCorners q;
  UT_CHECK(ops::chamfer_corners<C>(*b.ed, in, q) == EditCode::Ok && q.corners.size() == 2);
}

/* A style that only the plan tries isn't logged, but one that the input asks for is, as by the chamfer. */
template <geom::CoordType C> void test_log()
{
  int lines = 0;
  ops::set_corner_log([&](std::string_view) { lines++; });
  Body<C> b(twisted(), {{}, true});
  const auto edges = b.input({b.edge({0, 0, 0}, {0, 3, 0}), b.edge({0, 0, 0}, {2, -3, 2})}, 0.25);
  for (const ChamferCornerStyle style : kStyles) {
    const bool wanted = style == ChamferCornerStyle::Automatic || style == ChamferCornerStyle::Flat;
    b.style = style;
    ops::forget_logged_corners();
    lines = 0;
    const auto q = plan<C>(b, edges);
    UT_CHECK(lines == int(wanted));
    for (const auto &c : q.corners) {
      if (c.vertex == b.k.vert_id(b.vert({0, 0, 0}))) {
        UT_CHECK(c.fell_back == wanted && (c.why == CornerMisfit::FacesCross) == wanted);
        UT_CHECK(std::ranges::any_of(c.options, [](const Option &o) { return o.misfit == CornerMisfit::FacesCross; }));
      }
    }
  }
  ops::set_corner_log([](std::string_view) {});
}

/* A spike with 8 faces, whose edges are convex and concave in turn. With its 8 chamfers that is too much for Point. */
template <geom::CoordType C> void test_no_way()
{
  Shape s = prism({{6, 0}, {2, 2}, {0, 6}, {-2, 2}, {-6, 0}, {-2, -2}, {0, -6}, {2, -2}}, 1);
  s.verts.resize(8);
  for (D3 &p : s.verts) {
    p[2] = 0;
  }
  s.verts.push_back({0, 0, 6});
  s.faces = {{{7, 6, 5, 4, 3, 2, 1, 0}}};
  for (uint32_t i = 0; i < 8; i++) {
    s.faces.push_back({{i, (i + 1) % 8, 8}});
  }
  Body<C> b(s, {{}, true});
  UT_CHECK(b.built);
  const VertRef tip = b.vert({0, 0, 6});
  const auto edges = b.input(b.edges_at(tip), 0.125);
  int lines = 0;
  ops::set_corner_log([&](std::string_view) { lines++; });
  for (const ChamferCornerStyle style : {ChamferCornerStyle::Flat, ChamferCornerStyle::Square}) {
    b.style = style;
    ops::forget_logged_corners();
    lines = 0;
    const auto q = plan<C>(b, edges);
    UT_CHECK(q.refused.refusal == ChamferRefusal::None && lines == 1);
    for (const auto &c : q.corners) {
      if (c.vertex == b.k.vert_id(tip)) {
        UT_CHECK(c.faces.size() == 8 && c.options.size() == 2 && c.options[0].style == ChamferCornerStyle::Flat);
        UT_CHECK(c.options[c.chosen].style == style && !c.fell_back);
      }
    }
  }
  ops::set_corner_log([](std::string_view) {});
  b.style = ChamferCornerStyle::Point;
  const auto q = plan<C>(b, edges);
  const auto r = b.run(edges);
  UT_CHECK(q.refused.refusal == ChamferRefusal::TooManyPlanes && r.refusal == q.refused.refusal);
  UT_CHECK(q.refused.issue.id == b.k.vert_id(tip) && q.refused.message == r.message);
}

template <geom::CoordType C> void test_all(const char *type)
{
  test_bodies<C>(type);
  test_exactly_flat<C>();
  test_ways<C>();
  test_only_point<C>();
  test_fans<C>();
  test_empty_name<C>();
  test_scale<C>();
  test_refused<C>();
  test_log<C>();
  test_no_way<C>();
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view) {});
  test_all<double>("double");
  test_all<float>("float");
  test_all<Lattice>("lattice");
  return ut_test_end();
}
