/* ops::chamfer: every refusal has its name and names the right element, and leaves the body as it was. */

#include "support/chamfer_run.h"
#include "support/curve_fixture.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_test;
using geom::Lattice;
using ident::ElemKind;

namespace {

std::set<int> g_seen;

template <geom::CoordType C>
ops::ChamferResult refused(Body<C> &b, const std::vector<ChamferEdge> &in, ChamferRefusal want, ElemKind kind,
                           PersistentId id, const std::vector<ops::ChamferCornerChoice> &choices = {})
{
  const PersistentId h0 = content_hash(b.k);
  const uint32_t undo = b.j.undo_count();
  const auto r = b.run(in, {}, choices);
  g_seen.insert(int(r.refusal));
  const bool same = content_hash(b.k) == h0 && b.j.undo_count() == undo;
  if (r.refusal != want || !same || r.issue.kind != kind || !(r.issue.id == id)) {
    fprintf(stderr, "  %s instead of %s: %s%s%s\n", ops::chamfer_refusal_name(r.refusal), ops::chamfer_refusal_name(want),
            r.message.c_str(), same ? "" : ", and the body changed",
            r.issue.kind == kind && r.issue.id == id ? "" : ", another element is named");
    UT_CHECK(false);
  }
  return r;
}

template <geom::CoordType C> void test_input()
{
  Body<C> b(box(4, 5, 6));
  const EdgeRef e = b.edge({0, 0, 0}, {4, 0, 0}), other = b.edge({0, 5, 0}, {4, 5, 0});
  const PersistentId id = b.k.edge_id(e);
  const auto one = [&](double x, double y) { return std::vector<ChamferEdge>{{e, {x, y}, {}}}; };
  refused<C>(b, {}, ChamferRefusal::NoEdges, ElemKind::Edge, ident::kNoId);
  refused<C>(b, {{EdgeRef(999), {1, 1}, {}}}, ChamferRefusal::DeadEdge, ElemKind::Edge, ident::kNoId);
  refused<C>(b, {{EdgeRef(), {1, 1}, {}}}, ChamferRefusal::DeadEdge, ElemKind::Edge, ident::kNoId);
  refused<C>(b, b.input({e, other, e}, 1), ChamferRefusal::EdgeTwice, ElemKind::Edge, id);
  refused<C>(b, one(0, 1), ChamferRefusal::BadDistance, ElemKind::Edge, id);
  refused<C>(b, one(1, -1), ChamferRefusal::BadDistance, ElemKind::Edge, id);
  refused<C>(b, one(std::nan(""), 1), ChamferRefusal::BadDistance, ElemKind::Edge, id);
  refused<C>(b, one(1, INFINITY), ChamferRefusal::BadDistance, ElemKind::Edge, id);
  auto in = b.input({e}, 1);
  in[0].side_a = b.face(face_name(4)); /* the top */
  refused<C>(b, in, ChamferRefusal::NotASide, ElemKind::Edge, id);
  in[0].side_a = FaceRef(999);
  refused<C>(b, in, ChamferRefusal::NotASide, ElemKind::Edge, id);
  const VertRef at = b.vert({0, 0, 0}), away = b.vert({0, 5, 0});
  refused<C>(b, b.input({e}, 1), ChamferRefusal::BadChoice, ElemKind::Vertex, b.k.vert_id(away), {{away, {}, {}}});
  refused<C>(b, b.input({e}, 1), ChamferRefusal::BadChoice, ElemKind::Vertex, b.k.vert_id(at), {{at, {}, {}}, {at, {}, {}}});
  refused<C>(b, b.input({e}, 1), ChamferRefusal::BadChoice, ElemKind::Vertex, ident::kNoId, {{VertRef(999), {}, {}}});
  /* a way together with a style that has no ways */
  const ops::CornerWayName way;
  using Style = ops::ChamferCornerStyle;
  for (const Style s : {Style::Automatic, Style::Flat, Style::Square}) {
    refused<C>(b, b.input({e}, 1), ChamferRefusal::BadChoice, ElemKind::Vertex, b.k.vert_id(at), {{at, s, way}});
  }
}

/* What an edge or a face at a corner can be. */
template <geom::CoordType C> void test_kinds()
{
  {
    Body<C> b(box(4, 5, 6));
    const EdgeRef e = b.edge({0, 0, 0}, {4, 0, 0}), beside = b.edge({0, 0, 0}, {0, 5, 0});
    litestl::attr::PoolRef arc;
    double s = 0;
    const auto vs = b.k.edge_verts(beside);
    UT_CHECK(test::arc_carrier<C>(*b.ed, vs[0], vs[1], 0.01, &arc, &s) == EditCode::Ok);
    topo::EditorOptions o;
    o.validate = topo::ValidateMode::None;
    topo::Editor<C> loose(b.k, &b.j, nullptr, o);
    UT_CHECK(loose.set_edge_curve(beside, arc, 0, s) == EditCode::Ok);
    refused<C>(b, b.input({e}, 1), ChamferRefusal::CurvedEdge, ElemKind::Edge, b.k.edge_id(beside));
  }
  {
    Body<C> b(box(4, 5, 6));
    VertRef v;
    EdgeRef wire;
    UT_CHECK(b.ed->make_vertex(to_point<C>({-3, -3, -3}), vert_name(99), &v) == EditCode::Ok);
    UT_CHECK(b.ed->make_edge(b.vert({0, 0, 0}), v, ident::kNoId, &wire) == EditCode::Ok);
    refused<C>(b, b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 1), ChamferRefusal::WireEdge, ElemKind::Edge, b.k.edge_id(wire));
    UT_CHECK(checked<C>(b, b.input({b.edge({4, 5, 0}, {4, 0, 0})}, 1), "far from the wire").refusal ==
             ChamferRefusal::None);
  }
  {
    /* two boxes that share only an edge */
    Body<C> b(cells_of({2, 2, 1}, {{0, 0, 0}, {1, 1, 0}}, 4));
    UT_CHECK(b.built);
    const PersistentId crowded = b.k.edge_id(b.edge({4, 4, 0}, {4, 4, 4}));
    refused<C>(b, b.input({b.edge({4, 4, 0}, {0, 4, 0})}, 1), ChamferRefusal::ManyFaces, ElemKind::Edge, crowded);
  }
  for (const uint8_t flag : {topo::face_flags::Virtual, topo::face_flags::Aperture}) {
    BuildHow how;
    how.flags = [&](uint32_t f) { return f == 0 ? flag : uint8_t(0); };
    Body<C> b(box(4, 5, 6), how);
    UT_CHECK(b.built);
    refused<C>(b, b.input({b.edge({0, 0, 0}, {0, 5, 0})}, 1), ChamferRefusal::VirtualFace, ElemKind::Face, face_name(0));
    UT_CHECK(b.run(b.input({b.edge({0, 5, 0}, {4, 5, 0})}, 1)).refusal == ChamferRefusal::None);
  }
  {
    /* the top is divided along x = 2 */
    Shape s;
    s.verts = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}, {0, 0, 4}, {2, 0, 4}, {4, 0, 4}, {4, 4, 4}, {2, 4, 4}, {0, 4, 4}};
    s.faces = {{{3, 2, 1, 0}}, {{4, 5, 8, 9}}, {{5, 6, 7, 8}}, {{0, 1, 6, 5, 4}}, {{2, 3, 9, 8, 7}},
               {{0, 4, 9, 3}}, {{1, 2, 7, 6}}};
    Body<C> b(s);
    UT_CHECK(b.built);
    const EdgeRef flat = b.edge({2, 0, 4}, {2, 4, 4});
    refused<C>(b, b.input({flat}, 0.5), ChamferRefusal::FlatEdge, ElemKind::Edge, b.k.edge_id(flat));
    UT_CHECK(b.run(b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 0.5)).refusal == ChamferRefusal::None);
  }
  {
    /* an open sheet of two quads with an angle between them */
    Shape s;
    s.verts = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}, {4, 0, 4}, {4, 4, 4}};
    s.faces = {{{0, 1, 2, 3}}, {{1, 4, 5, 2}}};
    Body<C> b(s);
    const EdgeRef e = b.edge({4, 0, 0}, {4, 4, 0}), rim = b.edge({4, 0, 0}, {4, 0, 4});
    refused<C>(b, b.input({rim}, 1), ChamferRefusal::OpenEdge, ElemKind::Edge, b.k.edge_id(rim));
    refused<C>(b, b.input({e, rim}, 1), ChamferRefusal::OpenEdge, ElemKind::Edge, b.k.edge_id(rim));
    UT_CHECK(checked<C>(b, b.input({e}, 1), "an open sheet").refusal == ChamferRefusal::None);
  }
  {
    /* two boxes that touch in a corner */
    const Shape s = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 1, 1}}, 4);
    Body<C> b(s);
    UT_CHECK(b.built);
    const PersistentId corner = b.k.vert_id(b.vert({4, 4, 4}));
    UT_CHECK(checked<C>(b, b.input({b.edge({4, 4, 4}, {0, 4, 4})}, 1), "two boxes that touch").refusal == ChamferRefusal::None);
    UT_CHECK(b.k.vert_id(b.vert({4, 4, 4})) == corner); /* the other box has it */
  }
  {
    /* a box with a vertex in the middle of an edge */
    Shape s = box(4, 5, 6);
    s.verts.push_back({0, 0, 3});
    s.faces[0][0].push_back(8); /* 0 1 5 4 8 */
    s.faces[3][0].push_back(8); /* 3 0 4 7 -> 3 0 8 4 7 */
    std::vector<uint32_t> &l = s.faces[3][0];
    l = {3, 0, 8, 4, 7};
    Body<C> b(s);
    UT_CHECK(b.built);
    const PersistentId v = b.k.vert_id(b.vert({0, 0, 3}));
    const EdgeRef low = b.edge({0, 0, 0}, {0, 0, 3}), high = b.edge({0, 0, 3}, {0, 0, 6});
    /* only distances that cross are refused */
    std::vector<ChamferEdge> crossing = b.input({low, high}, 1);
    for (ChamferEdge &e : crossing) {
      e.side_a = b.face(face_name(0));
    }
    crossing[0].distance[0] *= 1.5;
    crossing[1].distance[1] *= 1.5;
    for (const auto style : {ops::ChamferCornerStyle::Automatic, ops::ChamferCornerStyle::Point, ops::ChamferCornerStyle::Flat,
                             ops::ChamferCornerStyle::Square})
    {
      b.style = style;
      refused<C>(b, crossing, ChamferRefusal::EdgesInLine, ElemKind::Vertex, v);
      for (const auto &in : {b.input({low, high}, 1), b.input({low}, 1), b.input({high}, 1, 0.5)}) {
        UT_CHECK(checked<C>(b, in, "a vertex in an edge").refusal == ChamferRefusal::None);
        UT_CHECK(b.ed->undo() == EditCode::Ok && b.ed->undo() == EditCode::Ok);
      }
    }
  }
  {
    /* the same where the top is divided into two faces: they count as one */
    Shape s;
    s.verts = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}, {0, 0, 4}, {2, 0, 4}, {4, 0, 4}, {4, 4, 4}, {2, 4, 4}, {0, 4, 4}};
    s.faces = {{{3, 2, 1, 0}}, {{4, 5, 8, 9}}, {{5, 6, 7, 8}}, {{0, 1, 6, 5, 4}}, {{2, 3, 9, 8, 7}}, {{0, 4, 9, 3}}, {{1, 2, 7, 6}}};
    Body<C> b(s);
    UT_CHECK(b.built);
    const EdgeRef left = b.edge({0, 0, 4}, {2, 0, 4}), right = b.edge({2, 0, 4}, {4, 0, 4});
    UT_CHECK(checked<C>(b, b.input({left, right}, 1), "a divided top").refusal == ChamferRefusal::None);
  }
}

/* Corners that the solver refuses. Such bodies aren't valid, or are extreme. */
template <geom::CoordType C> void test_corners()
{
  {
    /* a tetrahedron without any height: the sides lie on the bottom */
    Shape s;
    s.verts = {{0, 0, 0}, {8, 0, 0}, {0, 8, 0}, {2, 2, 0}};
    s.faces = {{{2, 1, 0}}, {{0, 1, 3}}, {{1, 2, 3}}, {{2, 0, 3}}};
    Body<C> b(s, {}, false);
    const EdgeRef e = b.edge({0, 0, 0}, {8, 0, 0});
    UT_CHECK(e);
    if (e) {
      const auto r = b.run(b.input({e}, 0.5));
      UT_CHECK(r.refusal == ChamferRefusal::FoldedFaces && r.issue.kind == ElemKind::Edge);
      g_seen.insert(int(r.refusal));
    }
  }
  {
    /* a double pyramid over a star with five points that crosses itself */
    Shape s;
    for (int i = 0; i < 5; i++) {
      const double a = 2 * 3.14159265358979 * (2 * i) / 5;
      s.verts.push_back({4 * std::cos(a), 4 * std::sin(a), 0});
    }
    s.verts.push_back({0, 0, 4});
    s.verts.push_back({0, 0, -4});
    for (uint32_t i = 0; i < 5; i++) {
      s.faces.push_back({{i, (i + 1) % 5, 5}});
      s.faces.push_back({{(i + 1) % 5, i, 6}});
    }
    Body<C> b(s, {}, false);
    const EdgeRef e = b.edge(s.verts[0], {0, 0, 4});
    UT_CHECK(e);
    if (e) {
      refused<C>(b, b.input({e}, 0.5), ChamferRefusal::FacesCross, ElemKind::Vertex, b.k.vert_id(b.vert({0, 0, 4})));
    }
  }
  {
    /* a pyramid over a star */
    Shape s;
    std::vector<uint32_t> bottom;
    for (uint32_t i = 0; i < 14; i++) {
      const double a = 2 * 3.14159265358979 * i / 14, r = i % 2 ? 3 : 6;
      s.verts.push_back({r * std::cos(a), r * std::sin(a), 0});
      bottom.push_back(13 - i);
      s.faces.push_back({{i, (i + 1) % 14, 14}});
    }
    s.verts.push_back({0, 0, 6});
    s.faces.push_back({bottom});
    BuildHow how;
    how.projectable = true;
    Body<C> b(s, how);
    UT_CHECK(b.built);
    const VertRef top = b.vert({0, 0, 6});
    const auto in = b.input(b.edges_at(top), 0.25);
    b.style = ops::ChamferCornerStyle::Point;
    refused<C>(b, in, ChamferRefusal::TooManyPlanes, ElemKind::Vertex, b.k.vert_id(top));
    b.style = ops::ChamferCornerStyle::Automatic; /* the patch's points come from one face each, so their number is no limit */
    UT_CHECK(checked<C>(b, in, "14 edges").refusal == ChamferRefusal::None);
  }
  {
    /* far smaller than what the coordinates can tell apart */
    Body<C> b(box(4, 5, 6));
    const EdgeRef e = b.edge({0, 0, 0}, {4, 0, 0});
    const double d = std::is_same_v<C, Lattice> ? 1 : std::is_same_v<C, float> ? 1e-6 : 1e-15;
    const auto r = b.run({{e, {d, d}, {}}});
    if (r.refusal != ChamferRefusal::BadCorner) {
      fprintf(stderr, "  %s: %s\n", ops::chamfer_refusal_name(r.refusal), r.message.c_str());
      UT_CHECK(false);
    }
    g_seen.insert(int(r.refusal));
  }
}

template <geom::CoordType C> void test_too_long()
{
  Body<C> b(box(4, 5, 6));
  const std::vector<EdgeRef> two = {b.edge({0, 0, 0}, {0, 5, 0}), b.edge({4, 0, 0}, {4, 5, 0})};
  const PersistentId start = content_hash(b.k);
  /* the edges between these two are 4 long and lose 2.5 at each end */
  std::vector<ChamferEdge> in = b.input(two, 2.5);
  const auto r = b.run(in);
  UT_CHECK(r.refusal == ChamferRefusal::TooLong && r.issue.kind == ElemKind::Edge && content_hash(b.k) == start);
  UT_CHECK(r.issue.id == b.k.edge_id(b.edge({0, 0, 0}, {4, 0, 0})) || r.issue.id == b.k.edge_id(b.edge({0, 5, 0}, {4, 5, 0})));
  UT_CHECK(std::fabs(r.scale - 0.8) < 0.001 && r.scale < 0.8);
  UT_CHECK(b.run(b.input(two, 2.5 * r.scale * 0.9999)).refusal == ChamferRefusal::None);
  UT_CHECK(b.ed->undo() == EditCode::Ok);
  UT_CHECK(b.run(b.input(two, 2.5 * r.scale * 1.001)).refusal == ChamferRefusal::TooLong);
  g_seen.insert(int(r.refusal));

  /* a third one makes the edge at y = 0 lose more, so that it is the one: 3 at one end and 2.5 at the other */
  in.push_back(b.input({b.edge({0, 0, 0}, {0, 0, 6})}, 3)[0]);
  const auto t = refused<C>(b, in, ChamferRefusal::TooLong, ElemKind::Edge, b.k.edge_id(b.edge({0, 0, 0}, {4, 0, 0})));
  UT_CHECK(std::fabs(t.scale - 4 / 5.5) < 0.001);

  /* Only one of a chamfer's two long sides vanishes, the one on the bottom: the front's other edges are chamfered
   * little, and the bottom's edge at the back is long. */
  for (const bool bottom_is_a : {false, true}) {
    Body<C> w(prism({{0, 0}, {4, 0}, {6, 5}, {-2, 5}}, 6));
    const EdgeRef front = w.edge({0, 0, 0}, {4, 0, 0});
    std::vector<ChamferEdge> edges = w.input({front, w.edge({0, 0, 0}, {-2, 5, 0}), w.edge({4, 0, 0}, {6, 5, 0})}, 2.5, 0.25);
    const FaceRef bottom = w.face(face_name(5));
    edges[1].side_a = edges[2].side_a = bottom;
    edges[0].side_a = bottom_is_a ? bottom : w.face(face_name(0));
    edges[0].distance[0] = edges[0].distance[1] = 0.25 * unit_of<C>();
    refused<C>(w, edges, ChamferRefusal::TooLong, ElemKind::Edge, w.k.edge_id(front));
  }
}

template <geom::CoordType C> void test_ids()
{
  Body<C> a(box(4, 5, 6)), b(box(4, 5, 6));
  const EdgeRef e = a.edge({0, 0, 0}, {4, 0, 0});
  const PersistentId id = a.k.edge_id(e);
  const auto r = a.run(a.input({e}, 1));
  UT_CHECK(r.refusal == ChamferRefusal::None);
  UT_CHECK(b.ed->make_vertex(to_point<C>({20, 20, 20}), r.corners[0].verts[0]) == EditCode::Ok);
  refused<C>(b, b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 1), ChamferRefusal::IdTaken, ElemKind::Vertex, r.corners[0].vertex);
  UT_CHECK(b.ed->undo() == EditCode::Ok);
  b.take_face_id(r.chamfers[0].face);
  refused<C>(b, b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 1), ChamferRefusal::IdTaken, ElemKind::Edge, id);
  UT_CHECK(b.run(b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 1), "another").refusal == ChamferRefusal::None);
}

struct Named {
  ElemKind kind;
  PersistentId id; /* or none, for any */
};

/* Whether a refusal is about these two, in any order, because they would cross. Body::run() checks that they exist. */
template <geom::CoordType C>
bool crossing(const Body<C> &b, const ops::ChamferResult &r, const Named &x, const Named &y)
{
  const auto is = [](const Named &want, ElemKind kind, PersistentId id) {
    return want.kind == kind && id != ident::kNoId && (want.id == ident::kNoId || want.id == id);
  };
  const bool good = r.refusal == ChamferRefusal::Edit && r.issue.code == EditCode::Invalid &&
                    r.message == "a chamfer would make two faces cross or touch" && r.other != r.issue.id &&
                    ((is(x, r.issue.kind, r.issue.id) && is(y, r.other_kind, r.other)) ||
                     (is(y, r.issue.kind, r.issue.id) && is(x, r.other_kind, r.other)));
  if (!good) {
    fprintf(stderr, "  %s, kinds %d and %d: %s\n", ops::chamfer_refusal_name(r.refusal), int(r.issue.kind), int(r.other_kind),
            r.message.c_str());
  }
  return good;
}

/* What only the editor and the validation find. */
template <geom::CoordType C> void test_edit()
{
  {
    /* a room behind the edge: its walls start 4 behind the body's */
    const Shape room = *cells({3, 3, 3}, [](int x, int y, int z) { return x != 1 || y != 1 || z != 1; }, 4);
    Body<C> b(room);
    const EdgeRef e = b.edge({0, 0, 0}, {0, 0, 12});
    UT_CHECK(b.run(b.input({e}, 7)).refusal == ChamferRefusal::None);
    UT_CHECK(b.valid() && b.ed->undo() == EditCode::Ok);
    if (b.k.regions_dirty) {
      UT_CHECK(b.ed->undo() == EditCode::Ok);
    }
    const auto r = b.run(b.input({b.edge({0, 0, 0}, {0, 0, 12})}, 9));
    g_seen.insert(int(r.refusal));
    /* one of the two is a wall of the room, and the other the chamfer */
    UT_CHECK(crossing<C>(b, r, {ElemKind::Edge, b.k.edge_id(b.edge({0, 0, 0}, {0, 0, 12}))}, {ElemKind::Face, ident::kNoId}));

    /* the patch at a corner reaches the room before the chamfers do */
    b.style = ops::ChamferCornerStyle::Flat;
    const VertRef corner = b.vert({0, 0, 0});
    const auto p = b.run(b.input(b.edges_at(corner), 7));
    UT_CHECK(crossing<C>(b, p, {ElemKind::Vertex, b.k.vert_id(corner)}, {ElemKind::Face, ident::kNoId}));
    b.style = ops::ChamferCornerStyle::Point; /* the point (3.5, 3.5, 3.5) is in front of the room's corner */
    UT_CHECK(b.run(b.input(b.edges_at(corner), 7)).refusal == ChamferRefusal::None);
  }
  {
    /* Two angles that face each other, along y. The chamfers cross, but don't reach the other angle's faces. */
    Shape s;
    for (const double y : {0., 4.}) {
      for (const auto &[x, z] : {std::array{0., 8.}, {0., 0.}, {8., 0.}, {5., 1.375}, {5., 5.}, {1.375, 5.}}) {
        s.verts.push_back({x, y, z});
      }
    }
    for (const uint32_t i : {0u, 1u, 3u, 4u}) {
      s.faces.push_back({{i, i + 1, i + 7, i + 6}});
    }
    Body<C> b(s, {}, false);
    UT_CHECK(b.built);
    const EdgeRef low = b.edge({0, 0, 0}, {0, 4, 0}), high = b.edge({5, 0, 5}, {5, 4, 5});
    auto in = b.input({low, high}, 3.5);
    in[0].side_a = b.face(face_name(1));
    in[0].distance[0] = 7 * unit_of<C>();
    in[0].distance[1] = 6 * unit_of<C>();
    UT_CHECK(crossing<C>(b, b.run(in), {ElemKind::Edge, b.k.edge_id(low)}, {ElemKind::Edge, b.k.edge_id(high)}));
    UT_CHECK(b.run({in[1]}).refusal == ChamferRefusal::None);
  }
  {
    /* a wire in front of a concave edge, which the chamfer fills */
    Body<C> b(prism({{0, 0}, {8, 0}, {8, 4}, {4, 4}, {4, 8}, {0, 8}}, 4));
    VertRef v[2];
    EdgeRef wire;
    UT_CHECK(b.ed->make_vertex(to_point<C>({4.25, 4.25, 1}), vert_name(50), &v[0]) == EditCode::Ok);
    UT_CHECK(b.ed->make_vertex(to_point<C>({6, 6, 3}), vert_name(51), &v[1]) == EditCode::Ok);
    UT_CHECK(b.ed->make_edge(v[0], v[1], ident::kNoId, &wire) == EditCode::Ok);
    const EdgeRef e = b.edge({4, 4, 0}, {4, 4, 4});
    const auto r = refused<C>(b, b.input({e}, 1), ChamferRefusal::Edit, ElemKind::Edge, b.k.edge_id(wire));
    UT_CHECK(r.other == b.k.edge_id(e) && r.other_kind == ElemKind::Edge);
    UT_CHECK(r.message == "a chamfer would make a wire cross or touch a face");
  }
  {
    /* a contact line through a hole: the top of a frame is 4 wide */
    const Shape frame = *cells({3, 3, 1}, [](int x, int y, int) { return x != 1 || y != 1; }, 4);
    Body<C> b(frame);
    ChamferEdge e = b.input({b.edge({0, 0, 4}, {0, 12, 4})}, 1)[0];
    const FaceRef top = b.k.face_of([&] {
      topo::CoedgeRef out;
      b.k.for_each_radial(e.edge, [&](topo::CoedgeRef c) {
        out = std::fabs(shape_of<C>(b.k, b.k.face_of(c)).normal[2]) > 1 ? c : out;
      });
      return out;
    }());
    e.side_a = top;
    e.distance[0] = 5 * unit_of<C>();
    const auto r = refused<C>(b, {e}, ChamferRefusal::Edit, ElemKind::Face, b.k.face_id(top));
    UT_CHECK(r.message == "a chamfer doesn't fit on this face" && r.other == ident::kNoId);
    e.distance[0] = 3 * unit_of<C>();
    UT_CHECK(b.run({e}).refusal == ChamferRefusal::None && b.valid());
  }
  {
    /* a point on the face */
    Body<C> b(box(4, 5, 6));
    VertRef v;
    const FaceRef top = b.face(face_name(4));
    UT_CHECK(b.ed->make_vertex(to_point<C>({2, 2, 6}), vert_name(50), &v) == EditCode::Ok);
    UT_CHECK(b.ed->embed_vertex(v, topo::EmbedTarget::face(top)) == EditCode::Ok);
    const auto r = refused<C>(b, b.input({b.edge({0, 0, 6}, {4, 0, 6})}, 1), ChamferRefusal::Edit, ElemKind::Face, face_name(4));
    UT_CHECK(r.issue.code == EditCode::FaceHasInclusions);
  }
}

/* A chamfer with four corners off the lattice isn't flat. The body has to allow such faces. */
void test_flatness()
{
  for (const bool allowed : {false, true}) {
    BuildHow how;
    how.projectable = allowed;
    Body<Lattice> b(box(4, 5, 6), how);
    b.style = ops::ChamferCornerStyle::Point;
    const std::vector<ChamferEdge> in = {{b.edge({0, 0, 0}, {4, 0, 0}), {1000, 700}, {}},
                                         {b.edge({0, 0, 0}, {0, 5, 0}), {500, 811}, {}},
                                         {b.edge({0, 0, 0}, {0, 0, 6}), {300, 777}, {}},
                                         {b.edge({4, 0, 0}, {4, 5, 0}), {1001, 501}, {}}};
    const auto r = b.run(in);
    UT_CHECK(r.refusal == (allowed ? ChamferRefusal::None : ChamferRefusal::Edit));
    UT_CHECK(allowed || (r.issue.code == EditCode::NonPlanarFace && r.issue.off > 0 && r.issue.kind == ElemKind::Edge &&
                         r.message == "the chamfer of this edge wouldn't be flat after rounding"));
  }
  /* a face that is already bent */
  Shape s = box(4, 5, 6);
  s.verts[6][2] = 7;
  BuildHow how;
  how.projectable = true;
  Body<Lattice> b(s, how);
  UT_CHECK(b.built);
  refused<Lattice>(b, b.input({b.edge({0, 0, 0}, {0, 0, 6})}, 1), ChamferRefusal::BentFace, ElemKind::Face, face_name(4));
  UT_CHECK(b.run(b.input({b.edge({0, 0, 0}, {4, 0, 0})}, 1)).refusal == ChamferRefusal::None);
}

/* Every refusal has a name, and those that no body here has are listed. test_ops_chamfer_values has those about the
 * material. */
void test_names()
{
  std::set<std::string> names;
  for (int i = 0; i <= int(ChamferRefusal::Edit); i++) {
    UT_CHECK(names.insert(ops::chamfer_refusal_name(ChamferRefusal(i))).second);
    const bool here = i == 0 || g_seen.count(i);
    const auto r = ChamferRefusal(i);
    const bool elsewhere = r >= ChamferRefusal::NoColumn && r <= ChamferRefusal::BadOverride;
    if (here == (elsewhere || r == ChamferRefusal::NoWay || r == ChamferRefusal::SurfacedFace)) {
      fprintf(stderr, "  %s: %s\n", ops::chamfer_refusal_name(r), here ? "is tested now" : "isn't tested");
      UT_CHECK(false);
    }
  }
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view) {});
  const auto all = []<typename C>(C) {
    test_input<C>();
    test_kinds<C>();
    test_corners<C>();
    test_too_long<C>();
    test_ids<C>();
    test_edit<C>();
  };
  all(double());
  all(float());
  all(Lattice());
  test_flatness();
  test_names();
  return ut_test_end();
}
