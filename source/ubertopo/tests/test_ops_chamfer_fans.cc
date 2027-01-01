/* ops::chamfer where several groups of faces ("fans") touch only in a vertex. Each fan has to get the chamfers that it would
 * get without the others, and the vertex stays as long as something uses it. checked() looks at every result.
 *
 *   test_ops_chamfer_fans [--long] [--seed n] [--count n] */

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <random>
#include <set>

#include "support/chamfer_values.h"
#include "support/curve_fixture.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerChoice;
using ops::ChamferCornerStyle;
using ops::ChamferMaterial;
using Corner = ops::ChamferResult::Corner;

namespace {

using Ends = std::vector<std::pair<D3, D3>>; /* edges by their ends */
constexpr ChamferCornerStyle kStyles[] = {ChamferCornerStyle::Automatic, ChamferCornerStyle::Point, ChamferCornerStyle::Flat,
                                          ChamferCornerStyle::Square};

double between(std::mt19937 &rng, double a, double b)
{
  return a + (b - a) * double(rng()) / 4294967296.0;
}

template <geom::CoordType C> std::vector<EdgeRef> edges_of(const Body<C> &b, const Ends &ends)
{
  std::vector<EdgeRef> out;
  for (const auto &[p, q] : ends) {
    out.push_back(b.edge(p, q));
    UT_CHECK(out.back());
  }
  return out;
}

std::vector<const Corner *> corners_at(const ops::ChamferResult &r, PersistentId vertex)
{
  std::vector<const Corner *> out;
  for (const Corner &c : r.corners) {
    if (c.vertex == vertex) {
      out.push_back(&c);
    }
  }
  return out;
}

/* The corners of each face, each loop from its smallest corner on. Sorted, so that ids don't matter. */
template <geom::CoordType C> std::vector<std::vector<std::vector<D3>>> faces_of(const topo::Complex<C> &k)
{
  std::vector<std::vector<std::vector<D3>>> out;
  for (const auto &[id, f] : picture<C>(k).faces) {
    out.push_back(f.loops);
    for (std::vector<D3> &loop : out.back()) {
      std::rotate(loop.begin(), std::min_element(loop.begin(), loop.end()), loop.end());
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

/* No two elements have the same id. picture() wouldn't show that. */
template <geom::CoordType C> bool ids_differ(const topo::Complex<C> &k)
{
  const Picture p = picture<C>(k);
  return p.faces.size() == k.faces.live_count() && p.edges.size() == k.edges.live_count() &&
         p.verts.size() == k.verts.live_count();
}

const D3 kMiddle{4, 4, 4};
const D3 kLow[3] = {{0, 4, 4}, {4, 0, 4}, {4, 4, 0}}, kHigh[3] = {{8, 4, 4}, {4, 8, 4}, {4, 4, 8}};

Shape cube(double from)
{
  Shape s = box(4, 4, 4);
  for (D3 &v : s.verts) {
    v = plus(v, {from, from, from});
  }
  return s;
}

/* Two cubes that touch in (4, 4, 4), closed or each without a face there. All sets of edges at that vertex. Each cube has to
 * look as if it were alone. The short run has one style for most sets, and for all sets of open cubes. */
template <geom::CoordType C> void test_cubes(bool low_open, bool high_open, bool whole)
{
  /* a face at the vertex, by the three corners next to it */
  const auto open = [](const Shape &s, const D3 &a, const D3 &b) {
    for (uint32_t f = 0; f < s.faces.size(); f++) {
      int found = 0;
      for (const uint32_t v : s.faces[f][0]) {
        found += s.verts[v] == a || s.verts[v] == b || s.verts[v] == kMiddle;
      }
      if (found == 3) {
        return without(s, {f});
      }
    }
    UT_CHECK(false);
    return s;
  };
  const Shape low = low_open ? open(cube(0), kLow[0], kLow[1]) : cube(0);
  const Shape high = high_open ? open(cube(4), kHigh[1], kHigh[2]) : cube(4);
  const Shape both = joined(low, high);
  for (const ChamferCornerStyle style : kStyles) {
    for (int set = 1; set < 64; set++) {
      /* one, two or three edges of a cube, one of each, all */
      const bool listed = set == 1 || set == 3 || set == 7 || set == 9 || set == 63;
      if (!whole && (!listed || low_open || high_open) && style != kStyles[(set + set / 4) % 4]) {
        continue;
      }
      Ends ends[2];
      for (int i = 0; i < 3; i++) {
        if (set >> i & 1 && !(low_open && i < 2)) {
          ends[0].push_back({kMiddle, kLow[i]});
        }
        if (set >> (3 + i) & 1 && !(high_open && i > 0)) {
          ends[1].push_back({kMiddle, kHigh[i]});
        }
      }
      if (ends[0].empty() && ends[1].empty()) {
        continue;
      }
      Body<C> b(both);
      b.style = style;
      const PersistentId vertex = b.k.vert_id(b.vert(kMiddle));
      Ends all = ends[0];
      all.insert(all.end(), ends[1].begin(), ends[1].end());
      const auto r = checked<C>(b, b.input(edges_of(b, all), 1), "two cubes that touch");
      UT_CHECK(r.refusal == ChamferRefusal::None && ids_differ(b.k));
      if (r.refusal != ChamferRefusal::None) {
        fprintf(stderr, "  cubes, set %d: %s\n", set, r.message.c_str());
        continue;
      }
      const auto corners = corners_at(r, vertex);
      UT_CHECK(corners.size() == size_t(!ends[0].empty()) + size_t(!ends[1].empty()));
      const bool stays = ends[0].empty() || ends[1].empty();
      UT_CHECK(bool(b.vert(kMiddle)) == stays);
      for (const Corner *c : corners) {
        UT_CHECK(c->vertex_stays == stays && !c->fell_back);
      }
      std::vector<std::vector<std::vector<D3>>> want;
      for (int part = 0; part < 2; part++) {
        Body<C> alone(part ? high : low);
        alone.style = style;
        if (!ends[part].empty()) {
          UT_CHECK(alone.run(alone.input(edges_of(alone, ends[part]), 1)).refusal == ChamferRefusal::None);
        }
        const auto faces = faces_of(alone.k);
        want.insert(want.end(), faces.begin(), faces.end());
      }
      std::sort(want.begin(), want.end());
      UT_CHECK(faces_of(b.k) == want);
    }
  }
}

/* A pyramid of three sides that stands on its tip. */
Shape cone(const D3 &tip)
{
  Shape s;
  s.verts = {{0, 0, 0}, {-1, -1, 3}, {1, -1, 3}, {0, 1, 3}};
  for (D3 &v : s.verts) {
    v = plus(v, tip);
  }
  s.faces = {{{0, 2, 1}}, {{0, 3, 2}}, {{0, 1, 3}}, {{1, 2, 3}}};
  return s;
}

/* A cone on the middle of a box's edge. The edge is a line of two parts there, whether the cone is there or not. If only one
 * part is chamfered, its end face has a point where the vertex was, and that point is the vertex itself. */
template <geom::CoordType C> void test_line()
{
  const D3 left{0, 0, 5}, middle{4, 0, 5}, right{8, 0, 5}, top{4, 1, 8};
  const Shape line = box_in_line({2}), both = joined(line, cone(middle));
  struct Case {
    const char *name;
    Ends box, cone;
    bool stays;
  };
  for (const Case &x : std::vector<Case>{{"a part", {{left, middle}}, {}, true},
                                         {"both parts", {{left, middle}, {middle, right}}, {}, true},
                                         {"an edge of the cone", {}, {{middle, top}}, true},
                                         {"a part and an edge of the cone", {{left, middle}}, {{middle, top}}, true},
                                         {"both parts and an edge of it", {{left, middle}, {middle, right}}, {{middle, top}}, false}})
  {
    for (const ChamferCornerStyle style : kStyles) {
      Body<C> b(both, rounded()), alone(line, rounded());
      b.style = alone.style = style;
      const PersistentId vertex = b.k.vert_id(b.vert(middle));
      UT_CHECK(alone.k.vert_id(alone.vert(middle)) == vertex);
      Ends all = x.box;
      all.insert(all.end(), x.cone.begin(), x.cone.end());
      const auto r = checked<C>(b, b.input(edges_of(b, all), 0.5, 0.3), x.name);
      UT_CHECK(r.refusal == ChamferRefusal::None);
      if (r.refusal != ChamferRefusal::None) {
        fprintf(stderr, "  %s: %s\n", x.name, r.message.c_str());
        continue;
      }
      const auto corners = corners_at(r, vertex);
      UT_CHECK(corners.size() == size_t(!x.box.empty()) + size_t(!x.cone.empty()) && bool(b.vert(middle)) == x.stays);
      int points_there = 0;
      for (const Corner *c : corners) {
        UT_CHECK(c->vertex_stays == x.stays && c->style == ChamferCornerStyle::Point && c->ways.size() == 1);
        points_there += std::ranges::any_of(c->verts, [&](PersistentId v) { return v == vertex; });
      }
      UT_CHECK(points_there == (x.box.size() == 1));
      /* The box's chamfers have the same sides, follow the same faces and have the same ids as without the cone. */
      if (!x.box.empty()) {
        UT_CHECK(alone.run(alone.input(edges_of(alone, x.box), 0.5, 0.3)).refusal == ChamferRefusal::None);
      }
      const Picture with = picture<C>(b.k), without_cone = picture<C>(alone.k);
      for (const auto &[id, f] : without_cone.faces) {
        const auto it = with.faces.find(id);
        UT_CHECK(it != with.faces.end() && it->second.loops == f.loops);
      }
    }
  }
}

/* A cone stands on a vertex in the middle of a line, and chamfers are only on parts that don't end there. The line stops there,
 * as it did before several fans could be chamfered. */
template <geom::CoordType C> void test_line_stops()
{
  for (const bool with_cone : {false, true}) {
    /* The top is large beside the left part and small beside the right ones. */
    Shape s = box(8, 6, 5);
    for (const double x : {2.0, 4.0}) {
      insert(s, {x, 0, 5});
    }
    cut(s, {4, 0, 5}, {1, 6, 5});
    cut(s, {4, 0, 5}, {3.5, 0, 0});
    Body<C> b(with_cone ? joined(s, cone({4, 0, 5})) : s, rounded());
    UT_CHECK(b.built);
    const auto r = checked<C>(b, b.input(edges_of(b, {{{0, 0, 5}, {2, 0, 5}}}), 0.5), "a line that stops");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    const Picture p = picture<C>(b.k);
    /* The whole top is larger than the whole front, but beside the left part the front is larger. */
    const D3 n = unit(p.faces.at(r.chamfers[0].follows).normal);
    UT_CHECK(with_cone ? std::fabs(n[1]) > 0.99 : std::fabs(n[2]) > 0.99);
  }
}

template <geom::CoordType C> bool is_line(const topo::Complex<C> &k, EdgeRef e)
{
  return k.edges.template get<".e.curve">()[e.i].none();
}

/* The fan that isn't chamfered can have what a fan with a chamfer can't have, and keeps it. */
template <geom::CoordType C> void test_untouched()
{
  {
    /* a triangle with a curved edge */
    Shape sheet;
    sheet.verts = {kMiddle, {8, 4, 4}, {8, 8, 4}};
    sheet.faces = {{{0, 1, 2}}};
    Body<C> b(joined(cube(0), sheet), rounded());
    UT_CHECK(b.built);
    const EdgeRef e = b.edge(kMiddle, {8, 4, 4});
    const PersistentId curved = b.k.edge_id(e);
    litestl::attr::PoolRef arc;
    double length = 0;
    const auto vs = b.k.edge_verts(e);
    UT_CHECK(test::arc_carrier<C>(*b.ed, vs[0], vs[1], 0.2, &arc, &length) == EditCode::Ok);
    UT_CHECK(b.ed->set_edge_curve(e, arc, 0, length) == EditCode::Ok);
    UT_CHECK(!is_line(b.k, e) && b.valid()); /* valid() also finds the regions again, which checked() counts */
    const auto r = checked<C>(b, b.input(edges_of(b, {{kMiddle, kLow[0]}, {kMiddle, kLow[1]}}), 1), "beside a curved edge");
    UT_CHECK(r.refusal == ChamferRefusal::None);
    const topo::IdLookup now = std::as_const(*b.ed).find_id(topo::Grp::Edges, curved);
    UT_CHECK(now.count == 1 && !is_line(b.k, EdgeRef(now.row)));
  }
  {
    /* three triangles that share an edge */
    Shape fin;
    fin.verts = {kMiddle, {7, 7, 7}, {7, 4, 5}, {5, 7, 4}, {4, 5, 7}};
    fin.faces = {{{0, 1, 2}}, {{0, 1, 3}}, {{0, 1, 4}}};
    Body<C> b(joined(cube(0), fin), rounded());
    UT_CHECK(b.built);
    UT_CHECK(checked<C>(b, b.input(edges_of(b, {{kMiddle, kLow[0]}}), 1), "three triangles").refusal == ChamferRefusal::None);
  }
}

/* Four cubes around the corner at (4, 4, 4), which has several ways, and a pyramid in the notch. */
template <geom::CoordType C> void test_settings()
{
  const Shape steps = cells_of({2, 2, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, 4);
  Shape tip;
  tip.verts = {kMiddle, {6, 5.5, 5.5}, {5.5, 6, 5.5}, {5.5, 5.5, 6}};
  tip.faces = {{{0, 2, 1}}, {{0, 3, 2}}, {{0, 1, 3}}, {{1, 2, 3}}};
  const Shape both = joined(steps, tip);
  const auto body = [&](ChamferCornerStyle style) {
    auto b = std::make_unique<Body<C>>(both, rounded(), true,
                                       [](topo::Complex<C> &k) { column<uint32_t>(k, topo::Grp::Faces, "mat", 1u); });
    UT_CHECK(b->built);
    b->style = style;
    return b;
  };
  const auto edges = [&](const Body<C> &b) {
    /* three edges of the steps that end at the vertex, and one of the pyramid */
    const Ends of_cube = {{kMiddle, {8, 4, 4}}, {kMiddle, {4, 8, 4}}, {kMiddle, {4, 4, 8}}};
    std::vector<ChamferEdge> in = b.input(edges_of(b, of_cube), 0.5, 0.4);
    for (ChamferEdge &e : b.input(edges_of(b, {{kMiddle, tip.verts[1]}}), 0.05)) {
      in.push_back(e);
    }
    return in;
  };
  auto first = body(ChamferCornerStyle::Point);
  const PersistentId vertex = first->k.vert_id(first->vert(kMiddle));
  const auto r = checked<C>(*first, edges(*first), "the best ways");
  const auto best = corners_at(r, vertex);
  UT_CHECK(best.size() == 2);
  if (best.size() != 2) {
    return;
  }
  /* the steps' fan has several ways, the pyramid's has one */
  const Corner &notch = *best[best[0]->ways.size() > 1 ? 0 : 1], &point = *best[best[0]->ways.size() > 1 ? 1 : 0];
  UT_CHECK(notch.ways.size() > 1 && point.ways.size() == 1 && !notch.fell_back && !point.fell_back);

  /* A way is for the fan that has its planes. The other one uses its best way and doesn't report anything. */
  std::set<PersistentId> results;
  for (uint32_t w = 0; w < notch.ways.size() + 1; w++) {
    const bool other = w == notch.ways.size();
    auto b = body(ChamferCornerStyle::Flat);
    const ChamferCornerChoice choice{b->vert(kMiddle), {}, other ? point.ways[0] : notch.ways[w]};
    const auto again = checked<C>(*b, edges(*b), "a way for one of two fans", {}, {choice});
    UT_CHECK(again.refusal == ChamferRefusal::None);
    for (const Corner *c : corners_at(again, vertex)) {
      UT_CHECK(!c->fell_back && c->style == ChamferCornerStyle::Point);
      UT_CHECK(c->ways.size() == 1 || c->used == (other ? 0 : w));
    }
    if (!other) {
      results.insert(content_hash(b->k));
    }
  }
  UT_CHECK(results.size() == notch.ways.size());
  {
    /* two ways at once, which no fan has; only the fan with these planes reports it */
    auto b = body(ChamferCornerStyle::Point);
    ops::CornerWayName name = notch.ways[0];
    for (const auto &pair : notch.ways[1]) {
      name.append(pair);
    }
    const auto again = checked<C>(*b, edges(*b), "not a way", {}, {{b->vert(kMiddle), {}, name}});
    const auto corners = corners_at(again, vertex);
    UT_CHECK(corners.size() == 2);
    for (const Corner *c : corners) {
      UT_CHECK(c->fell_back == (c->ways.size() > 1));
    }
    UT_CHECK(content_hash(b->k) == content_hash(first->k));
  }
  {
    /* a way with planes that neither fan has */
    auto b = body(ChamferCornerStyle::Point);
    ops::CornerWayName name = notch.ways[0];
    name[0].a.id = face_name(1000);
    const auto again = checked<C>(*b, edges(*b), "a way of no fan", {}, {{b->vert(kMiddle), {}, name}});
    const auto corners = corners_at(again, vertex);
    UT_CHECK(corners.size() == 2 && corners[0]->fell_back && corners[1]->fell_back);
    UT_CHECK(content_hash(b->k) == content_hash(first->k));
  }
  /* A style and a material are for all fans at the vertex. */
  for (const ChamferCornerStyle style : {ChamferCornerStyle::Flat, ChamferCornerStyle::Square}) {
    auto b = body(ChamferCornerStyle::Point);
    std::vector<ChamferEdge> in = edges(*b);
    in.push_back(b->input(edges_of(*b, {{kMiddle, tip.verts[2]}}), 0.05)[0]);
    const uint8_t nine[4] = {9, 0, 0, 0};
    const ChamferCornerChoice choice{b->vert(kMiddle), style, {}};
    const ops::ChamferCornerMaterial material{b->vert(kMiddle), {ChamferMaterial::From::Custom, nine}};
    ops::ChamferInput input;
    input.edges = in;
    input.corner_style = ChamferCornerStyle::Point;
    input.choices = {&choice, 1};
    input.corner_materials = {&material, 1};
    input.material_column = "mat";
    const auto again = run_input<C>(*b, input);
    UT_CHECK(again.refusal == ChamferRefusal::None && b->valid());
    const auto mat = face_values<uint32_t>(b->k, "mat");
    int fans = 0, faces = 0;
    for (const Corner &c : again.corners) {
      const bool here = c.vertex == vertex;
      fans += here && c.style == style;
      for (const auto &x : c.closing) {
        faces += here;
        UT_CHECK(mat.at(x.face) == (here ? 9u : 1u));
      }
    }
    UT_CHECK(fans == 2 && faces >= 2);
  }
}

/* Chamfers that are right for each fan alone but would touch the other one are refused, and nothing changes. */
template <geom::CoordType C> void test_in_the_way()
{
  /* The cone stands in the inner corner of two cubes, where a chamfer adds material. */
  const Shape steps = cells_of({2, 1, 2}, {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, 4);
  Shape thin;
  thin.verts = {{4, 4, 4}, {5, 1, 5}, {5, 2, 5.5}, {5.5, 2, 5}};
  thin.faces = {{{0, 2, 1}}, {{0, 3, 2}}, {{0, 1, 3}}, {{1, 2, 3}}};
  Body<C> alone(steps), b(joined(steps, thin), rounded());
  UT_CHECK(b.built);
  const Ends inner = {{{4, 0, 4}, kMiddle}};
  UT_CHECK(checked<C>(alone, alone.input(edges_of(alone, inner), 2.5), "an inner corner").refusal == ChamferRefusal::None);
  const auto r = checked<C>(b, b.input(edges_of(b, inner), 2.5), "a cone in the way");
  UT_CHECK(r.refusal == ChamferRefusal::Edit && r.issue.code == EditCode::Invalid);
}

/* A hull with a vertex at the origin, and a pyramid that stands on its tip there, at a random angle. */
Shape random_body(std::mt19937 &rng, bool spike)
{
  Shape s;
  size_t at = 0;
  if (spike) {
    s = pyramid(3 + int(rng() % 4), 1, 1);
    for (size_t i = 0; i < s.verts.size(); i++) {
      at = s.verts[i][2] > s.verts[at][2] ? i : at;
    }
  }
  else {
    s = random_hull(rng, 6 + int(rng() % 8));
    at = rng() % s.verts.size();
  }
  const D3 from = s.verts[at], z = unit({between(rng, -1, 1), between(rng, -1, 1), between(rng, -1, 1) + 1e-3});
  const D3 x = unit(cross(std::fabs(z[2]) < 0.9 ? D3{0, 0, 1} : D3{1, 0, 0}, z)), y = cross(z, x);
  const double wide = between(rng, 0.5, 2.5), high = between(rng, 2, 5);
  for (D3 &v : s.verts) {
    v = sub(v, from);
    if (spike) {
      v = plus(plus(plus({0, 0, 0}, x, v[0] * wide), y, v[1] * wide), z, v[2] * high);
    }
  }
  return s;
}

/* Two random bodies, open or closed, that touch in a vertex. Each gets the same chamfers as alone, bit for bit. Ids can decide
 * between ways that are equally good. So each body is once the first one, which keeps its ids.
 *
 * On the lattice, a chamfer that fails because new points are too close together is made again with such points merged, and that
 * is for the whole body. So a few results in a thousand can differ there. */
template <geom::CoordType C> void test_like_alone(const char *type, uint32_t seed, int count)
{
  int same = 0, merged = 0, refused = 0, both = 0, open = 0;
  for (int i = 0; i < count; i++) {
    std::mt19937 rng(seed + uint32_t(i));
    const BuildHow how = rounded(turned(between(rng, 0, 6)));
    const D3 touch = how.map({0, 0, 0});
    const auto good = [&](const Shape &s) {
      Body<C> b(s, how);
      return b.built && topo::validate(b.k, topo::ValidateLevel::Global).ok() && b.vert(touch);
    };
    Shape parts[2];
    bool rim = false;
    do {
      rim = false;
      for (int p = 0; p < 2; p++) {
        do {
          parts[p] = random_body(rng, p == 1);
          if (rng() % 3 == 0) {
            parts[p] = without(parts[p], {uint32_t(rng() % parts[p].faces.size())});
            rim = true;
          }
        } while (!good(parts[p]));
      }
    } while (!good(joined(parts[0], parts[1])));
    const ChamferCornerStyle style = kStyles[rng() % 4];
    const double d = between(rng, 0.05, 0.25);
    Ends ends[2]; /* on the bodies as they were built */
    for (int p = 0; p < 2; p++) {
      const Body<C> b(parts[p], how);
      for (const EdgeRef e : b.edges_at(b.vert(touch))) {
        int faces = 0;
        b.k.for_each_radial(e, [&](CoedgeRef) { faces++; });
        const auto vs = b.k.edge_verts(e);
        const D3 from = place<C>(b.k, vs[0]), to = place<C>(b.k, vs[1]);
        if (faces == 2 && len(sub(from, to)) > 1 && rng() % 4) {
          ends[p].push_back({from, to});
        }
      }
    }
    if (ends[0].empty() && ends[1].empty()) {
      continue;
    }
    for (int p = 0; p < 2; p++) {
      Body<C> b(joined(parts[p], parts[1 - p]), how), alone(parts[p], how), other(parts[1 - p], how);
      b.style = alone.style = other.style = style;
      const PersistentId vertex = b.k.vert_id(b.vert(touch));
      Ends all = ends[p];
      all.insert(all.end(), ends[1 - p].begin(), ends[1 - p].end());
      const std::string what = std::string(type) + ", seed " + std::to_string(seed + uint32_t(i));
      const auto r = checked<C>(b, b.input(edges_of(b, all), d), what.c_str());
      const auto fits = [&](Body<C> &x, const Ends &e) {
        return e.empty() || checked<C>(x, x.input(edges_of(x, e), d), "alone").refusal == ChamferRefusal::None;
      };
      const bool both_fit = fits(alone, ends[p]) & fits(other, ends[1 - p]);
      if (r.refusal != ChamferRefusal::None) {
        /* either it doesn't fit alone as well, or the two would touch each other */
        UT_CHECK(!both_fit || (r.refusal == ChamferRefusal::Edit && r.issue.code == EditCode::Invalid));
        refused++;
        continue;
      }
      const auto now = faces_of(b.k), want = faces_of(alone.k);
      UT_CHECK(both_fit && ids_differ(b.k));
      UT_CHECK(corners_at(r, vertex).size() == size_t(!ends[0].empty()) + size_t(!ends[1].empty()));
      if (!std::includes(now.begin(), now.end(), want.begin(), want.end()) ||
          now.size() != want.size() + other.k.faces.live_count())
      {
        fprintf(stderr, "  %s, body %d: not as alone\n", what.c_str(), p);
        merged++;
        continue;
      }
      same++;
      both += !ends[0].empty() && !ends[1].empty();
      open += rim;
    }
  }
  printf("  %s: %d as alone, %d of them with chamfers on both bodies, %d open; %d refused, %d not as alone\n", type, same, both, open,
         refused, merged);
  UT_CHECK(merged <= (std::is_same_v<C, Lattice> ? count / 200 : 0));
  UT_CHECK(same > count * 16 / 10 && both > count && open > count / 2);
}

template <geom::CoordType C> void test_all(const char *type, uint32_t seed, int count, bool whole)
{
  test_cubes<C>(false, false, whole);
  test_cubes<C>(false, true, whole);
  test_cubes<C>(true, true, whole);
  test_line<C>();
  test_line_stops<C>();
  test_untouched<C>();
  test_settings<C>();
  test_in_the_way<C>();
  test_like_alone<C>(type, seed, count);
}

} // namespace

int main(int argc, char **argv)
{
  uint32_t seed = 1;
  int count = 20;
  bool whole = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--long")) {
      whole = true;
      count = 500;
    }
    if (i + 1 < argc && !strcmp(argv[i], "--seed")) {
      seed = uint32_t(atoi(argv[i + 1]));
    }
    if (i + 1 < argc && !strcmp(argv[i], "--count")) {
      count = atoi(argv[i + 1]);
    }
  }
  ops::set_corner_log([](std::string_view) {}); /* a style that doesn't fit isn't a mistake */
  test_all<double>("double", seed, count, whole);
  test_all<float>("float", seed, count, whole);
  test_all<Lattice>("lattice", seed, count, whole);
  return ut_test_end();
}
