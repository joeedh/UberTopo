/* ops::chamfer on open sheets: chamfers that end where a face is missing. The results are compared with points worked out
 * by hand, with a straight rim at many angles, and with the closed body that the sheet was cut from. checked() looks at
 * every result.
 *
 *   test_ops_chamfer_rim [--long] [--seed n] [--count n] */

#include <cstdlib>
#include <cstring>
#include <numeric>

#include "support/chamfer_values.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCorner;
using ops::ChamferCornerStyle;
using ops::CornerCode;

namespace {

using Ends = std::vector<std::pair<D3, D3>>; /* edges by their ends */
constexpr ChamferCornerStyle kStyles[] = {ChamferCornerStyle::Automatic, ChamferCornerStyle::Point, ChamferCornerStyle::Flat,
                                          ChamferCornerStyle::Square};

double between(std::mt19937 &rng, double a, double b)
{
  return a + (b - a) * double(rng()) / 4294967296.0;
}

/* The largest distance from a point of one set to the nearest one of the other. */
double apart(const std::vector<D3> &a, const std::vector<D3> &b)
{
  double most = 0;
  for (int side = 0; side < 2; side++) {
    for (const D3 &p : side ? b : a) {
      double nearest = INFINITY;
      for (const D3 &q : side ? a : b) {
        nearest = std::min(nearest, len(sub(p, q)));
      }
      most = std::max(most, nearest);
    }
  }
  return most;
}

/* How far a point can be from the exact place. */
template <geom::CoordType C> constexpr double rounding()
{
  return std::is_same_v<C, double> ? 1e-9 : std::is_same_v<C, float> ? 1e-5 : 1.0 / kLatticeUnit;
}

template <geom::CoordType C> std::vector<EdgeRef> edges_of(const Body<C> &b, const Ends &ends, const Map &map = {})
{
  std::vector<EdgeRef> out;
  for (const auto &[p, q] : ends) {
    const EdgeRef e = b.edge(map ? map(p) : p, map ? map(q) : q);
    UT_CHECK(e);
    out.push_back(e);
  }
  return out;
}

const ops::ChamferResult::Corner *corner_named(const ops::ChamferResult &r, PersistentId vertex)
{
  for (const auto &c : r.corners) {
    if (c.vertex == vertex) {
      return &c;
    }
  }
  return nullptr;
}

/* Edges with one face between two of a corner's new vertices: the new rim. */
template <geom::CoordType C> std::vector<PersistentId> new_rim(const Picture &now, const ops::ChamferResult::Corner &c)
{
  std::vector<PersistentId> out;
  for (const auto &[id, e] : now.edges) {
    const auto new_one = [&](PersistentId v) { return std::find(c.verts.begin(), c.verts.end(), v) != c.verts.end(); };
    if (e.faces.size() == 1 && new_one(e.ends[0]) && new_one(e.ends[1])) {
      out.push_back(id);
    }
  }
  return out;
}

/* The edges at a vertex that have two faces. */
template <geom::CoordType C> std::vector<EdgeRef> inner_edges(const Body<C> &b, VertRef v)
{
  std::vector<EdgeRef> out;
  for (const EdgeRef e : b.edges_at(v)) {
    int faces = 0;
    b.k.for_each_radial(e, [&](CoedgeRef) { faces++; });
    if (faces == 2) {
      out.push_back(e);
    }
  }
  return out;
}

/* Cubes on three sides of a corner cube. At (4, 4, 4), six faces lie in three planes, two in each, and the edges point in all
 * directions of the axes. Without one of these faces, the gap lies in one plane with a face that isn't beside it. */
Shape three_steps()
{
  return cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4);
}

/* A sheet, the edges to chamfer, and what the corner at `at` has to be. */
struct Case {
  const char *name;
  Shape shape;
  Ends edges;
  D3 at;
  std::vector<D3> points;
  int rim = 1;    /* new edges with one face */
  int ends = 0;   /* end faces */
  double b = 1;   /* the second distance; the first one is 1 */
};

/* An edge from the origin up to z = 8 and two walls beside it. Their lower rims go to a and b, the upper ones are level. */
Shape walls(const D3 &a, const D3 &b)
{
  Shape s;
  s.verts = {{0, 0, 0}, {0, 0, 8}, {a[0], a[1], 8}, a, {b[0], b[1], 8}, b};
  s.faces = {{{0, 1, 2, 3}}, {{1, 0, 5, 4}}};
  return s;
}

/* Three faces at the origin, whose rim is the x axis: a floor on the right, a slope on the left, one between them. */
Shape straight_rim()
{
  Shape s;
  s.verts = {{0, 0, 0}, {8, 0, 0}, {-8, 0, 0}, {8, 8, 0}, {4, 8, 0}, {-4, 8, 8}, {-8, 8, 8}};
  s.faces = {{{0, 1, 3, 4}}, {{0, 4, 5}}, {{0, 5, 6, 2}}};
  return s;
}

/* Two walls in the plane x = 0, one above the right half of the y axis and one below its left half, and a wall in y = 0 that
 * joins them. The rim at the origin is the y axis. The walls lie on opposite sides of it, so there is no direction away
 * from both. Triangles stay exactly flat on the lattice, but rounding turns them. */
Shape z_shaped(bool triangles = false)
{
  Shape s;
  s.verts = {{0, 0, 0}, {0, 8, 0}, {0, 8, 8}, {0, 0, 8}, {8, 0, 8}, {8, 0, -8}, {0, 0, -8}, {0, -8, -8}, {0, -8, 0}};
  s.faces = {{{0, 1, 2, 3}}, {{0, 3, 4, 5, 6}}, {{0, 6, 7, 8}}};
  if (triangles) {
    s.faces[0] = {{0, 1, 3}};
    s.faces[2] = {{0, 6, 8}};
    s = only_faces(s, {0, 1, 2}); /* without the vertices that are left over */
  }
  return s;
}

std::vector<Case> table()
{
  const D3 o{0, 0, 0}, top{0, 0, 8};
  const double h = std::sqrt(0.5), r5 = std::sqrt(5.0);
  std::vector<Case> out;
  out.push_back({"level rims", walls({8, 0, 0}, {0, 8, 0}), {{o, top}}, o, {{1, 0, 0}, {0, 1, 0}}});
  out.push_back({"the upper end", walls({8, 0, 0}, {0, 8, 0}), {{o, top}}, top, {{1, 0, 8}, {0, 1, 8}}});
  out.push_back({"slanted rims", walls({8, 0, 2}, {0, 8, -3}), {{o, top}}, o, {{1, 0, 0.25}, {0, 1, -0.375}}});
  out.push_back({"uneven distances", walls({8, 0, 2}, {0, 8, -3}), {{o, top}}, o, {{1, 0, 0.25}, {0, 2, -0.75}}, 1, 0, 2});
  out.push_back({"a wall that turns back", walls({8, 0, 2}, {6, 6, 1}), {{o, top}}, o, {{1, 0, 0.25}, {h, h, h / 6}}});
  /* the first wall goes on below the end of the edge */
  Shape lower;
  lower.verts = {{0, 0, 0}, {0, 0, 8}, {8, 0, 8}, {8, 0, -4}, {0, 0, -4}, {0, 8, 8}, {0, 8, 0}};
  lower.faces = {{{0, 1, 2, 3, 4}}, {{1, 0, 6, 5}}};
  out.push_back({"one wall goes on", lower, {{o, top}}, o, {o, {1, 0, 0}, {0, 1, 0}}, 1, 1});
  const Shape post = without(box(8, 6, 5), {4}); /* no top */
  out.push_back({"a box without a top", post, {{{0, 0, 0}, {0, 0, 5}}}, {0, 0, 5}, {{1, 0, 5}, {0, 1, 5}}});
  out.push_back({"its lower end", post, {{{0, 0, 0}, {0, 0, 5}}}, o, {{1, 0, 0}, {0, 1, 0}}, 0});
  out.push_back({"straight, one of three", straight_rim(), {{o, {4, 8, 0}}}, o, {{r5 / 2, 0, 0}, {-r5 / 6, r5 / 3, r5 / 3}}, 0});
  out.push_back({"the sum is zero", z_shaped(), {{o, top}}, o, {o, {1, 0, 0}, {0, 1, 0}}, 2});
  /* The top is divided, and its right half is missing. The rest of it lies in one plane with the gap, and the line of the front
   * edge goes on past the vertex. */
  Shape half = box_in_line({4});
  for (uint32_t f = 0; f < half.faces.size(); f++) {
    const auto &loop = half.faces[f][0];
    if (std::all_of(loop.begin(), loop.end(), [&](uint32_t v) { return half.verts[v][2] == 5 && half.verts[v][0] >= 4; })) {
      half = without(half, {f});
      break;
    }
  }
  out.push_back({"half of the top", half, {{{0, 0, 5}, {4, 0, 5}}}, {4, 0, 5}, {{4, 0, 5}, {4, 1, 5}, {4, 0, 4}}, 1, 1});
  return out;
}

template <geom::CoordType C> void test_table()
{
  for (const Case &c : table()) {
    for (const ChamferCornerStyle style : kStyles) {
      Body<C> b(c.shape, rounded());
      UT_CHECK(b.built);
      b.style = style;
      auto in = b.input(edges_of(b, c.edges), 1, c.b);
      in[0].side_a = b.face(face_name(0));
      const PersistentId vertex = b.k.vert_id(b.vert(c.at));
      const auto r = checked<C>(b, in, c.name);
      const auto *corner = corner_named(r, vertex);
      if (!corner) {
        fprintf(stderr, "  %s: %s\n", c.name, r.message.c_str());
        UT_CHECK(false);
        continue;
      }
      const Picture now = picture<C>(b.k);
      std::vector<D3> points;
      for (const PersistentId v : corner->verts) {
        points.push_back(now.verts.at(v));
      }
      const double off = c.points.empty() ? 0 : apart(points, c.points);
      const int rim = int(new_rim<C>(now, *corner).size());
      if (!(off <= rounding<C>()) || rim != c.rim || int(corner->closing.size()) != c.ends) {
        fprintf(stderr, "  %s, style %d: %g off, %d new rim edges, %d end faces, points", c.name, int(style), off, rim,
                int(corner->closing.size()));
        for (const D3 &p : points) {
          fprintf(stderr, " (%g %g %g)", p[0], p[1], p[2]);
        }
        fprintf(stderr, "\n");
        UT_CHECK(false);
      }
    }
  }
}

/* All ways at a rim can be chosen by name. The gap is one of the planes in it. */
template <geom::CoordType C> void test_ways()
{
  const Shape steps = without(three_steps(), {1});
  for (const double second : {1.0, 1.4}) {
    Body<C> b(steps, rounded());
    b.style = ChamferCornerStyle::Point;
    const VertRef at = b.vert({4, 4, 4});
    const PersistentId vertex = b.k.vert_id(at);
    const std::vector<EdgeRef> edges = inner_edges(b, at);
    UT_CHECK(edges.size() == 4);
    const auto in = b.input(edges, 1, second);
    const auto r = checked<C>(b, in, "the best way");
    const auto *c = corner_named(r, vertex);
    UT_CHECK(c && c->ways.size() > 3 && c->used == 0);
    if (!c) {
      continue;
    }
    std::set<PersistentId> results;
    for (uint32_t w = 0; w < c->ways.size(); w++) {
      UT_CHECK(b.ed->undo() == EditCode::Ok && b.ed->undo() == EditCode::Ok);
      const auto again = checked<C>(b, in, "a chosen way", {}, {{at, {}, c->ways[w]}});
      const auto *d = corner_named(again, vertex);
      UT_CHECK(d && d->used == w && !d->fell_back && d->ways.size() == c->ways.size());
      results.insert(content_hash(b.k));
      const auto at_gap = [&](const ops::CornerPlane &p) { return p.kind == ops::CornerPlaneKind::Rim && p.id == vertex; };
      UT_CHECK(std::ranges::any_of(c->ways[w], [&](const ops::CornerPlanePair &p) { return at_gap(p.a) || at_gap(p.b); }));
    }
    UT_CHECK(results.size() == c->ways.size());
  }
}

/* All sets of edges at the corner of three_steps(), without one of the faces there. */
template <geom::CoordType C> void test_steps(bool whole)
{
  const Shape s = three_steps();
  const D3 middle{4, 4, 4};
  std::vector<uint32_t> there;
  for (uint32_t f = 0; f < s.faces.size(); f++) {
    const auto &loop = s.faces[f][0];
    if (std::any_of(loop.begin(), loop.end(), [&](uint32_t v) { return s.verts[v] == middle; })) {
      there.push_back(f);
    }
  }
  UT_CHECK(there.size() == 6);
  int done = 0;
  for (size_t f = 0; f < there.size(); f += whole ? 1 : 6) {
    for (const ChamferCornerStyle style : kStyles) {
      Body<C> b(without(s, {there[f]}), rounded());
      UT_CHECK(b.built);
      b.style = style;
      const std::vector<EdgeRef> inner = inner_edges(b, b.vert(middle));
      for (uint32_t set = 1; set < 1u << inner.size(); set++) {
        std::vector<EdgeRef> edges;
        for (size_t i = 0; i < inner.size(); i++) {
          if (set >> i & 1) {
            edges.push_back(inner[i]);
          }
        }
        const auto r = checked<C>(b, b.input(edges, 1), "three steps");
        done += r.refusal == ChamferRefusal::None;
        if (r.refusal != ChamferRefusal::None) {
          fprintf(stderr, "  without face %u, style %d, edges %x: %s\n", there[f], int(style), set, r.message.c_str());
          UT_CHECK(false);
        }
        while (b.j.undo_count() > 0 && b.ed->undo() == EditCode::Ok) {
        }
      }
    }
  }
  printf("  %d times three steps\n", done);
}

/* The new rim edge has the mark of the old one, on the face that the chamfer follows. */
template <geom::CoordType C> void test_marks()
{
  for (const bool wide_first : {false, true}) {
    /* the chamfer follows the wider wall */
    const Shape s = walls({wide_first ? 9.0 : 5.0, 0, 0}, {0, wide_first ? 5.0 : 9.0, 0});
    const auto marks = [](topo::Complex<C> &k) {
      auto &number = column<uint32_t>(k, Grp::Edges, "number", 5u);
      k.edges.for_each_live([&](uint32_t e) { number.set(e, 100 + e); });
    };
    Body<C> b(s, {}, false, marks);
    const auto number = [&](const D3 &p, const D3 &q) {
      return column_of<uint32_t>(b.k, Grp::Edges, "number")[b.edge(p, q).i];
    };
    const uint32_t first = number({0, 0, 0}, s.verts[3]), second = number({0, 0, 0}, s.verts[5]);
    const auto r = checked<C>(b, b.input(edges_of(b, {{{0, 0, 0}, {0, 0, 8}}}), 1), "marks");
    UT_CHECK(r.refusal == ChamferRefusal::None && first != second);
    UT_CHECK(number({1, 0, 0}, {0, 1, 0}) == (wide_first ? first : second));
    UT_CHECK(number({1, 0, 0}, s.verts[3]) == first && number({0, 1, 0}, s.verts[5]) == second);
  }
}

/* The faces at the two ends of a rim lie in the gap's plane, and only one of them has its front on this side. So the gap can't
 * be one with both. */
template <geom::CoordType C> void test_folded()
{
  Shape s;
  s.verts = {{0, 0, 0}, {8, 0, 0}, {0, 8, 0}, {0, 0, 8}, {-3, -8, 0}, {-8, -4, 0}};
  s.faces = {{{0, 1, 2}}, {{0, 2, 3}}, {{0, 3, 4}}, {{0, 4, 5}}};
  Body<C> b(s, rounded());
  UT_CHECK(b.built);
  const PersistentId vertex = b.k.vert_id(b.vert({0, 0, 0}));
  const auto r = checked<C>(b, b.input({b.edge({0, 0, 0}, {0, 0, 8})}, 0.5), "folded");
  UT_CHECK(r.refusal == ChamferRefusal::FoldedFaces && r.issue.kind == ident::ElemKind::Vertex && r.issue.id == vertex);
}

/* The solver itself, with gaps that make no sense. */
void test_solver()
{
  ChamferCorner c;
  c.vertex = vert_name(0);
  c.faces.resize(3);
  c.edges.resize(3);
  c.open = 2;
  const double normals[3][3] = {{0, 0, -1}, {0, -1, 0}, {0, 0, 0}};
  const double directions[3][3] = {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}};
  for (uint32_t i = 0; i < 3; i++) {
    std::copy(normals[i], normals[i] + 3, c.faces[i].normal);
    std::copy(directions[i], directions[i] + 3, c.edges[i].direction);
    c.faces[i].id = face_name(i);
    c.edges[i].id = vert_name(10 + i);
  }
  c.edges[1].selected = true;
  c.edges[1].distance[0] = c.edges[1].distance[1] = 1;
  const auto with = [&](auto &&change) {
    ChamferCorner d = c;
    change(d);
    return ops::solve_corner(d);
  };
  /* any id and normal of the gap give the same */
  const auto good = with([](ChamferCorner &) {}), other = with([](ChamferCorner &d) {
    d.faces[2].id = face_name(0);
    d.faces[2].normal[0] = 7;
  });
  UT_CHECK(good.ok() && other.ok() && good.ways.size() == other.ways.size());
  UT_CHECK(good.ok() && good.ways[0].points.size() == 2);
  UT_CHECK(good.ok() && other.ok() && std::ranges::equal(good.ways[0].name, other.ways[0].name));
  UT_CHECK(with([](ChamferCorner &d) { d.open = 3; }).code == CornerCode::BadInput);
  UT_CHECK(with([](ChamferCorner &d) { d.open = -2; }).code == CornerCode::BadInput);
  UT_CHECK(with([](ChamferCorner &d) { d.open = 1; }).code == CornerCode::BadInput); /* the selected edge is at the rim */
  UT_CHECK(with([](ChamferCorner &d) { std::copy(d.edges[2].direction, d.edges[2].direction + 3, d.edges[0].direction); }).code !=
           CornerCode::Ok); /* the rim edges lie on each other */

  /* three_steps() as a corner. A sheet has no solid side, whatever the input says */
  const double axes[6][3] = {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
  ChamferCorner steps;
  steps.vertex = vert_name(0);
  for (uint32_t i = 0; i < 6; i++) {
    ChamferCorner::Edge e;
    ChamferCorner::Face f;
    e.id = vert_name(10 + i);
    f.id = face_name(i);
    std::copy(axes[i], axes[i] + 3, e.direction);
    f.normal[(7 - i) % 3] = 1;
    e.selected = i != 2 && i != 3;
    e.distance[0] = 1;
    e.distance[1] = 1.4;
    steps.edges.append(e);
    steps.faces.append(f);
  }
  steps.open = 2;
  const auto none = ops::solve_corner(steps);
  UT_CHECK(none.ok() && none.ways.size() > 1);
  for (const auto material : {ops::CornerMaterial::Behind, ops::CornerMaterial::InFront}) {
    steps.material = material;
    const auto now = ops::solve_corner(steps);
    UT_CHECK(now.ok() && now.ways.size() == none.ways.size());
    for (uint32_t w = 0; now.ok() && w < std::min(now.ways.size(), none.ways.size()); w++) {
      UT_CHECK(std::ranges::equal(now.ways[w].name, none.ways[w].name) && now.ways[w].volume == 0);
    }
  }

  /* z_shaped() with normals that are a little off, as rounding makes them. The gap is in the plane of the two faces. */
  for (const double off : {0.0, 3e-10, -3e-10}) {
    ChamferCorner z;
    z.vertex = vert_name(0);
    const double along[4][3] = {{0, 1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}};
    const double fronts[3][3] = {{1, 0, off}, {0, 1, 0}, {-1, 0, off}};
    for (uint32_t i = 0; i < 4; i++) {
      ChamferCorner::Edge e;
      ChamferCorner::Face f;
      e.id = vert_name(10 + i);
      f.id = face_name(i);
      std::copy(along[i], along[i] + 3, e.direction);
      if (i < 3) {
        std::copy(fronts[i], fronts[i] + 3, f.normal);
      }
      e.selected = i == 1;
      e.distance[0] = e.distance[1] = 1;
      z.edges.append(e);
      z.faces.append(f);
    }
    z.open = 3;
    const auto got = ops::solve_corner(z);
    UT_CHECK(got.ok());
  }

  /* the log has the gap and `square`, and lines without them can still be read */
  for (const int open : {-1, 0, 2}) {
    for (const bool square : {false, true}) {
      ChamferCorner d = c, again;
      d.open = open;
      d.square = square;
      CornerCode code = CornerCode::Ok;
      const std::string line = ops::write_corner(d, CornerCode::NoWay);
      again.open = 7;
      again.square = !square;
      UT_CHECK(ops::read_corner(line, again, code) && code == CornerCode::NoWay);
      UT_CHECK(again.open == open && again.square == square && ops::write_corner(again, code) == line);
      UT_CHECK((line.find(" open ") != std::string::npos) == (open >= 0));
      UT_CHECK((line.find(" square") != std::string::npos) == square);
      UT_CHECK(!ops::read_corner(line + " 1", again, code) && !ops::read_corner(line + " open", again, code));
    }
  }
  const std::string line = ops::write_corner(c, CornerCode::NoWay);
  const std::string stem = line.substr(0, line.find(" open "));
  ChamferCorner again;
  CornerCode code;
  UT_CHECK(ops::read_corner(stem, again, code) && again.open == -1 && !again.square);
  UT_CHECK(!ops::read_corner(stem + " open 3", again, code) && !ops::read_corner(stem + " open -1", again, code));
}

/* The new points at the origin, turned back. Empty if the chamfers were refused. */
template <geom::CoordType C> std::vector<D3> turned_points(const Shape &s, double angle, const Ends &ends, ChamferCornerStyle style)
{
  const Map there = turned(angle), back = turned(-angle);
  const D3 shift = there({0, 0, 0});
  Body<C> b(s, rounded(there));
  UT_CHECK(b.built);
  b.style = style;
  std::vector<EdgeRef> edges;
  for (const auto &[p, q] : ends) {
    /* on the lattice, the ends are rounded */
    for (const EdgeRef e : b.all_edges()) {
      const auto vs = b.k.edge_verts(e);
      const std::vector<D3> now = {place<C>(b.k, vs[0]), place<C>(b.k, vs[1])};
      if (apart(now, {there(p), there(q)}) < 2 * rounding<C>()) {
        edges.push_back(e);
      }
    }
  }
  UT_CHECK(edges.size() == ends.size());
  VertRef at;
  b.k.verts.for_each_live([&](uint32_t v) {
    if (len(sub(place<C>(b.k, VertRef(v)), shift)) < 2 * rounding<C>()) {
      at = VertRef(v);
    }
  });
  const PersistentId vertex = b.k.vert_id(at);
  const auto r = checked<C>(b, b.input(edges, 1), "a straight rim");
  std::vector<D3> out;
  if (const auto *c = corner_named(r, vertex)) {
    for (const PersistentId v : c->verts) {
      const D3 p = sub(place<C>(b.k, VertRef(b.ed->find_id(Grp::Verts, v).row)), shift);
      const D3 origin = back({0, 0, 0}), q = back(p);
      out.push_back(sub(q, origin));
    }
  }
  else {
    fprintf(stderr, "  at the angle %g: %s\n", angle, r.message.c_str());
    UT_CHECK(false);
  }
  return out;
}

/* Rounding to the lattice bends a straight rim. That must not decide where the stand-in plane is: the points are those of
 * `double`, within a few steps. */
void test_angles(bool whole)
{
  struct Rim {
    Shape shape;
    std::vector<Ends> chosen;
  };
  const D3 o{0, 0, 0};
  const D3 up{0, 0, 8}, down{0, 0, -8};
  const Rim rims[] = {{straight_rim(), {{{o, {4, 8, 0}}}, {{o, {4, 8, 0}}, {o, {-4, 8, 8}}}}},
                      {z_shaped(), {{{o, up}}, {{o, up}, {o, down}}}},
                      {z_shaped(true), {{{o, up}}, {{o, up}, {o, down}}}}};
  double worst = 0;
  for (int i = 0; i < 200; i++) {
    const double angle = 0.0137 * i;
    for (int j = 0; j < 24; j++) {
      if (whole || j == i % 24) { /* the short run takes one of the 24 sets at each angle */
        const Rim &rim = rims[j / 8];
        const Ends &ends = rim.chosen[size_t(j) / 4 % 2];
        const double off = apart(turned_points<double>(rim.shape, angle, ends, kStyles[j % 4]),
                                 turned_points<Lattice>(rim.shape, angle, ends, kStyles[j % 4]));
        worst = std::max(worst, off);
        if (!(off <= 5 / kLatticeUnit)) {
          fprintf(stderr, "  angle %d, set %d: %g steps from double\n", i, j, off * kLatticeUnit);
          UT_CHECK(false);
        }
      }
    }
  }
  printf("  a straight rim on the lattice: at most %.2f steps from double\n", worst * kLatticeUnit);
}

/* A tower without a bottom, chamfered along all its corners down to the rim. */
template <geom::CoordType C> void test_tower()
{
  for (const double taper : {0.7, 1.0, 1.3}) {
    const uint32_t n = 6;
    std::vector<std::array<double, 2>> polygon;
    for (uint32_t i = 0; i < n; i++) {
      polygon.push_back({6 * std::cos(6.283185307179586 * i / n), 6 * std::sin(6.283185307179586 * i / n)});
    }
    const Shape closed = prism(polygon, 8, taper);
    uint32_t bottom = 0;
    for (uint32_t f = 0; f < closed.faces.size(); f++) {
      const auto &loop = closed.faces[f][0];
      if (std::all_of(loop.begin(), loop.end(), [&](uint32_t v) { return closed.verts[v][2] == 0; })) {
        bottom = f;
      }
    }
    const Shape open = without(closed, {bottom});
    for (const ChamferCornerStyle style : kStyles) {
      for (const bool roof : {false, true}) {
        Body<C> b(open, rounded());
        UT_CHECK(b.built);
        b.style = style;
        std::vector<EdgeRef> edges;
        for (const EdgeRef e : b.all_edges()) {
          const auto vs = b.k.edge_verts(e);
          const double z = place<C>(b.k, vs[0])[2] + place<C>(b.k, vs[1])[2];
          if (z == 8 || (roof && z == 16)) {
            edges.push_back(e);
          }
        }
        UT_CHECK(edges.size() == (roof ? 2 * n : n));
        const auto r = checked<C>(b, b.input(edges, 0.6), "a tower");
        UT_CHECK(r.refusal == ChamferRefusal::None);
        /* the rim is still level, and has two edges for each one before */
        uint32_t rim = 0;
        for (const auto &[id, e] : picture<C>(b.k).edges) {
          if (e.faces.size() == 1) {
            rim++;
            UT_CHECK(std::fabs(e.at[0][2]) <= rounding<C>() && std::fabs(e.at[1][2]) <= rounding<C>());
          }
        }
        UT_CHECK(rim == 2 * n);
      }
    }
  }
}

/* The same shape with other ids. */
Shape shuffled(const Shape &s, std::mt19937 &rng)
{
  std::vector<uint32_t> now(s.verts.size());
  std::iota(now.begin(), now.end(), 0);
  Shape out = s;
  for (size_t i = now.size(); i > 1; i--) {
    std::swap(now[i - 1], now[rng() % i]);
  }
  for (size_t i = 0; i < now.size(); i++) {
    out.verts[now[i]] = s.verts[i];
  }
  for (auto &face : out.faces) {
    for (auto &loop : face) {
      for (uint32_t &v : loop) {
        v = now[v];
      }
    }
  }
  for (size_t i = out.faces.size(); i > 1; i--) {
    std::swap(out.faces[i - 1], out.faces[rng() % i]);
  }
  return out;
}

/* A box whose top is divided into four faces side by side, and its front into two. The edge between them has five vertices. */
Shape long_box()
{
  Shape s = box(12, 6, 5);
  for (const double x : {3.0, 6.0, 9.0}) {
    insert(s, {x, 0, 5});
    insert(s, {x, 6, 5});
    cut(s, {x, 0, 5}, {x, 6, 5});
  }
  insert(s, {6, 0, 0});
  cut(s, {6, 0, 5}, {6, 0, 0});
  return s;
}

/* A straight edge in four parts, with faces missing on either side of it. The rules for side A and for the followed face go on
 * behind a rim, and only parts with two faces count for them. checked() knows these rules. */
template <geom::CoordType C> void test_lines(int count)
{
  std::mt19937 rng(5);
  int done = 0;
  for (int i = 0; i < count; i++) {
    const Shape s = shuffled(long_box(), rng);
    std::vector<uint32_t> beside, missing;
    for (uint32_t f = 0; f < s.faces.size(); f++) {
      const auto &loop = s.faces[f][0];
      if (std::count_if(loop.begin(), loop.end(), [&](uint32_t v) { return s.verts[v][1] == 0 && s.verts[v][2] == 5; }) > 1) {
        beside.push_back(f);
      }
    }
    UT_CHECK(beside.size() == 6);
    for (const uint32_t f : beside) {
      if (rng() % 3 == 0) {
        missing.push_back(f);
      }
    }
    Body<C> b(without(s, missing));
    if (!b.built) {
      continue; /* a loose edge */
    }
    std::vector<EdgeRef> parts;
    for (const EdgeRef e : b.all_edges()) {
      const auto vs = b.k.edge_verts(e);
      const D3 p = place<C>(b.k, vs[0]), q = place<C>(b.k, vs[1]);
      int faces = 0;
      b.k.for_each_radial(e, [&](CoedgeRef) { faces++; });
      if (faces == 2 && p[1] == 0 && q[1] == 0 && p[2] == 5 && q[2] == 5) {
        parts.push_back(e);
      }
    }
    for (uint32_t set = 1; set < 1u << parts.size(); set++) {
      std::vector<EdgeRef> edges;
      for (size_t j = 0; j < parts.size(); j++) {
        if (set >> j & 1) {
          edges.push_back(parts[j]);
        }
      }
      const auto r = checked<C>(b, b.input(edges, 0.5, 0.8), "a line at a rim");
      done += r.refusal == ChamferRefusal::None;
      if (r.refusal != ChamferRefusal::None) {
        fprintf(stderr, "  body %d, parts %x: %s\n", i, set, r.message.c_str());
        UT_CHECK(false);
      }
      while (b.j.undo_count() > 0 && b.ed->undo() == EditCode::Ok) {
      }
    }
  }
  printf("  %d lines at a rim\n", done);
  UT_CHECK(done > 3 * count);
}

/* A rim that looked straight, between two opposite faces that are nearly parallel. All faces are exactly flat on the lattice,
 * so the solver takes no bend for rounding. The directions into the two faces add up to nearly nothing, and what is left of
 * the sum is only rounding. */
void test_nearly_parallel()
{
  Shape s;
  s.verts = {{3177, 0, 11912}, {2439, -3810, 10602}, {3915, 3810, 13222}, {7063, 4096, 10616}, {5587, -3524, 7996},
             {5692, -1476, 14788}, {6430, 2334, 16098}, {662, 1476, 9035}, {-76, -2334, 7725}};
  for (D3 &p : s.verts) {
    p = {p[0] / kLatticeUnit, p[1] / kLatticeUnit, p[2] / kLatticeUnit};
  }
  s.faces = {{{1, 0, 2, 3, 4}}, {{0, 5, 6, 2}}, {{7, 0, 1, 8}}};
  Body<Lattice> b(s, rounded());
  UT_CHECK(b.built);
  for (const ChamferCornerStyle style : kStyles) {
    b.style = style;
    const auto r = checked<Lattice>(b, b.input({b.edge(s.verts[0], s.verts[2])}, 0.2), "nearly parallel");
    if (r.refusal != ChamferRefusal::None) {
      fprintf(stderr, "  nearly parallel: %s\n", r.message.c_str());
      UT_CHECK(false);
    }
    while (b.j.undo_count() > 0 && b.ed->undo() == EditCode::Ok) {
    }
  }
}

Shape random_closed(std::mt19937 &rng, int kind)
{
  if (kind == 0) {
    return random_hull(rng, 8 + int(rng() % 8));
  }
  if (kind == 1) {
    std::vector<double> back = {between(rng, 1, 7)}, bottom;
    if (rng() % 2) {
      bottom.push_back(between(rng, 1, 7));
    }
    return box_in_line(back, bottom);
  }
  std::vector<std::array<double, 2>> polygon;
  const int n = 5 + int(rng() % 4);
  for (int i = 0; i < n; i++) {
    const double a = 6.283185307179586 * i / n, r = between(rng, 4, 7);
    polygon.push_back({r * std::cos(a), r * std::sin(a)});
  }
  return prism(polygon, 5, between(rng, 0.6, 1.3));
}

struct Counts {
  int same = 0, at_rim = 0, refused = 0;
};

/* A sheet made by leaving faces out of a closed body. No chamfered edge is on a missing face, and no two missing faces touch.
 * Then the plane through the two rim edges is that of the missing face, and all other faces have to come out as on the closed
 * body, whose chamfers other tests check. */
template <geom::CoordType C> void like_closed(uint32_t seed, Counts &counts)
{
  std::mt19937 rng(seed);
  const Shape s = random_closed(rng, int(seed % 3));
  std::vector<uint32_t> missing, order;
  const size_t want = 1 + rng() % 3;
  for (int tries = 0; tries < 12 && missing.size() < want; tries++) {
    const uint32_t f = uint32_t(rng() % s.faces.size());
    const auto &loop = s.faces[f][0];
    const bool touches = std::any_of(missing.begin(), missing.end(), [&](uint32_t g) {
      const auto &other = s.faces[g][0];
      return std::any_of(loop.begin(), loop.end(),
                         [&](uint32_t v) { return std::find(other.begin(), other.end(), v) != other.end(); });
    });
    if (!touches) {
      missing.push_back(f);
    }
  }
  for (uint32_t f = 0; f < s.faces.size(); f++) {
    if (std::find(missing.begin(), missing.end(), f) == missing.end()) {
      order.push_back(f);
    }
  }
  const Shape open_shape = only_faces(s, order);
  order.insert(order.end(), missing.begin(), missing.end());
  const BuildHow how = rounded(rng() % 3 ? turned(between(rng, 0, 6)) : Map());
  Body<C> open(open_shape, how), closed(only_faces(s, order), how);
  UT_CHECK(open.built && closed.built);

  const auto faces_of = [](const Body<C> &b, EdgeRef e) {
    std::vector<FaceRef> out;
    b.k.for_each_radial(e, [&](CoedgeRef c) { out.push_back(b.k.face_of(c)); });
    return out;
  };
  std::vector<EdgeRef> a, b;
  bool at_rim = false;
  for (const EdgeRef e : open.all_edges()) {
    const auto faces = faces_of(open, e);
    const auto vs = open.k.edge_verts(e);
    const D3 p = place<C>(open.k, vs[0]), q = place<C>(open.k, vs[1]);
    if (faces.size() != 2 || len(sub(p, q)) < 1.2) {
      continue;
    }
    const D3 n = unit(shape_of<C>(open.k, faces[0]).normal), m = unit(shape_of<C>(open.k, faces[1]).normal);
    if (len(cross(n, m)) < 0.05 || rng() % 3 == 0) {
      continue;
    }
    b.push_back(e);
    a.push_back(closed.edge(p, q));
    for (const VertRef v : vs) {
      open.k.for_each_edge_at(v, [&](EdgeRef x) { at_rim = at_rim || faces_of(open, x).size() == 1; });
    }
  }
  if (b.empty()) {
    return;
  }
  open.style = closed.style = kStyles[rng() % 4];
  const double d = between(rng, 0.1, 0.25);
  const auto ra = checked<C>(closed, closed.input(a, d), "the closed body");
  const auto rb = checked<C>(open, open.input(b, d), "the open body");
  if (ra.refusal != rb.refusal) {
    fprintf(stderr, "  seed %u: closed %s %s, open %s %s\n", seed, ops::chamfer_refusal_name(ra.refusal), ra.message.c_str(),
            ops::chamfer_refusal_name(rb.refusal), rb.message.c_str());
    UT_CHECK(false);
    return;
  }
  if (ra.refusal != ChamferRefusal::None) {
    counts.refused++;
    return;
  }
  counts.same++;
  counts.at_rim += at_rim;
  const auto corners_of = [](const FaceShape &f) {
    std::vector<D3> out;
    for (const auto &loop : f.loops) {
      out.insert(out.end(), loop.begin(), loop.end());
    }
    return out;
  };
  const Picture now = picture<C>(closed.k), sheet = picture<C>(open.k);
  double worst = 0;
  for (const auto &[id, f] : sheet.faces) {
    double nearest = INFINITY;
    for (const auto &[other, g] : now.faces) {
      nearest = std::min(nearest, apart(corners_of(f), corners_of(g)));
    }
    worst = std::max(worst, nearest);
  }
  if (worst > 8 * rounding<C>() || now.faces.size() != sheet.faces.size() + missing.size()) {
    fprintf(stderr, "  seed %u, style %d: a face is %g off, %d faces and %d missing ones instead of %d\n", seed, int(open.style),
            worst, int(sheet.faces.size()), int(missing.size()), int(now.faces.size()));
    UT_CHECK(false);
  }
}

template <geom::CoordType C> void test_like_closed(const char *type, uint32_t seed, int count)
{
  Counts c;
  for (int i = 0; i < count; i++) {
    like_closed<C>(seed + uint32_t(i), c);
  }
  printf("  %s: %d like the closed body, %d of them with a corner at the rim; %d refused by both\n", type, c.same, c.at_rim,
         c.refused);
  UT_CHECK(c.same > count * 9 / 10 && c.at_rim > count / 2);
}

template <geom::CoordType C> void test_all(bool whole)
{
  test_table<C>();
  test_ways<C>();
  test_steps<C>(whole);
  test_marks<C>();
  test_folded<C>();
  test_tower<C>();
  test_lines<C>(whole ? 300 : 12);
}

} // namespace

int main(int argc, char **argv)
{
  bool whole = false;
  uint32_t seed = 1;
  int count = 24;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--long")) {
      whole = true;
      count = 300;
    }
    if (i + 1 < argc && !strcmp(argv[i], "--seed")) {
      seed = uint32_t(atoi(argv[i + 1]));
    }
    if (i + 1 < argc && !strcmp(argv[i], "--count")) {
      count = atoi(argv[i + 1]);
    }
  }
  ops::set_corner_log([](std::string_view) {}); /* a style that doesn't fit isn't a mistake */
  test_solver();
  test_all<double>(whole);
  test_all<float>(whole);
  test_all<Lattice>(whole);
  test_nearly_parallel();
  test_angles(whole);
  test_like_closed<double>("double", seed, count);
  test_like_closed<float>("float", seed, count);
  test_like_closed<Lattice>("lattice", seed, count);
  return ut_test_end();
}
