/* ops::chamfer against the Booleans of csg/: a convex body with chamfers is the body minus one wedge for each edge. */

#include "support/chamfer_run.h"
#include "ubertopo/csg/evaluate.h"

using namespace chamfer_test;
using geom::Lattice;

namespace {

/* What a chamfer takes away and more: a prism with a triangle as its cross-section, twice as long as the edge at both
 * ends. In lattice steps; @p along is a vector of the lattice, so that the prism's sides are exactly flat. */
Shape wedge(const D3 &from, const D3 &along, const D3 &a, const D3 &b, const D3 &out)
{
  Shape s;
  const D3 across = sub(b, a);
  D3 tri[3] = {plus(a, across, -20), plus(b, across, 20), plus(from, out, 20 * len(across))};
  for (D3 &p : tri) {
    p = plus(p, along, -2);
    for (double &x : p) {
      x = std::round(x);
    }
  }
  if (dot(cross(sub(tri[1], tri[0]), sub(tri[2], tri[0])), along) < 0) {
    std::swap(tri[0], tri[1]);
  }
  for (const double far : {0.0, 5.0}) {
    for (const D3 &p : tri) {
      const D3 q = plus(p, along, far);
      s.verts.push_back({q[0] / kLatticeUnit, q[1] / kLatticeUnit, q[2] / kLatticeUnit});
    }
  }
  s.faces = {{{2, 1, 0}}, {{3, 4, 5}}, {{0, 1, 4, 3}}, {{1, 2, 5, 4}}, {{2, 0, 3, 5}}};
  return s;
}

PersistentId node(uint32_t i)
{
  return ident::derive(ident::tag::TestOnly, std::string_view("node"), i);
}

/* The largest distance from a vertex of one to the nearest vertex of the other. */
double apart(const Picture &a, const Picture &b)
{
  double worst = 0;
  for (const auto &[id, p] : a.verts) {
    double best = 1e30;
    for (const auto &[other, q] : b.verts) {
      best = std::min(best, len(sub(p, q)));
    }
    worst = std::max(worst, best);
  }
  return worst;
}

/* All that lies outside of the plane through three points, near them. */
Shape beyond(const D3 (&at)[3], const D3 &outside)
{
  const D3 middle = plus({0, 0, 0}, plus(plus(at[0], at[1]), at[2]), 1.0 / 3);
  D3 tri[3];
  for (int i = 0; i < 3; i++) {
    tri[i] = plus(middle, sub(at[i], middle), 6);
  }
  D3 out = unit(cross(sub(tri[1], tri[0]), sub(tri[2], tri[0])));
  if (dot(out, sub(outside, middle)) < 0) {
    std::swap(tri[1], tri[2]);
    out = plus({0, 0, 0}, out, -1);
  }
  out = plus({0, 0, 0}, out, 8 * kLatticeUnit);
  for (D3 *p : {&tri[0], &tri[1], &tri[2], &out}) { /* so that the prism's sides are exactly flat */
    for (double &x : *p) {
      x = std::round(x);
    }
  }
  Shape s;
  for (const double far : {0.0, 1.0}) {
    for (const D3 &p : tri) {
      const D3 q = plus(p, out, far);
      s.verts.push_back({q[0] / kLatticeUnit, q[1] / kLatticeUnit, q[2] / kLatticeUnit});
    }
  }
  s.faces = {{{2, 1, 0}}, {{3, 4, 5}}, {{0, 1, 4, 3}}, {{1, 2, 5, 4}}, {{2, 0, 3, 5}}};
  return s;
}

/* Two normals, which name an edge of a convex body. The parts of a divided edge have the same. */
using Line = std::array<int64_t, 6>;

Line line_of(D3 a, D3 b)
{
  if (b < a) {
    std::swap(a, b);
  }
  Line out;
  for (size_t i = 0; i < 3; i++) {
    out[i] = std::llround(a[i] * 1e6);
    out[i + 3] = std::llround(b[i] * 1e6);
  }
  return out;
}

/* True if it was chamfered. If @p flat isn't null, it is the corner of a box, the three edges there are the chosen ones, and
 * the style is Flat. If @p whole isn't null, it is the same body without the edges and vertices that divide @p shape's faces
 * and edges, and the Booleans get that one. */
bool compare(const char *what, const Shape &shape, const std::function<bool(uint32_t)> &chosen, double most, std::mt19937 &rng,
             const D3 *flat = nullptr, const Shape *whole = nullptr)
{
  BuildHow how;
  how.projectable = true;
  Body<Lattice> b(shape, how);
  topo::Complex<Lattice> body;
  UT_CHECK(b.built && build<Lattice>(whole ? *whole : shape, body));
  const Picture before = picture<Lattice>(b.k);

  csg::OperandStore store;
  csg::CsgTree tree;
  UT_CHECK(tree.add_op(node(0), {}, csg::Op::Difference) == csg::CsgCode::Ok);
  csg::CsgLeaf leaf;
  leaf.operand = store.add(std::move(body));
  UT_CHECK(tree.add_leaf(node(1), node(0), leaf) == csg::CsgCode::Ok);

  std::vector<ChamferEdge> in;
  std::map<PersistentId, D3> meeting; /* of the contact lines at the flat corner, by face */
  double area = 0;
  uint32_t count = 0;
  /* all parts of a divided edge are chosen or none, and they have the same distances */
  std::map<Line, bool> lines;
  std::map<std::pair<Line, D3>, double> distances;
  /* One wedge for the whole edge. Rounding would tilt those of its parts against each other, and slivers would be left. */
  std::map<Line, EdgeShape> whole_edges;
  if (whole) {
    Body<Lattice> w(*whole, how);
    const Picture all = picture<Lattice>(w.k);
    for (const auto &[id, e] : all.edges) {
      whole_edges.emplace(line_of(unit(all.faces.at(e.faces[0]).normal), unit(all.faces.at(e.faces[1]).normal)), e);
    }
  }
  for (const EdgeRef e : b.all_edges()) {
    const EdgeShape &s = before.edges.at(b.k.edge_id(e));
    const D3 sides[2] = {unit(before.faces.at(s.faces[0]).normal), unit(before.faces.at(s.faces[1]).normal)};
    const Line line = line_of(sides[0], sides[1]);
    count++;
    if (len(sub(sides[0], sides[1])) < 1e-9) {
      UT_CHECK(whole);
      continue; /* it divides a face */
    }
    const auto known = lines.find(line);
    const bool first = known == lines.end();
    UT_CHECK(whole || first);
    if (!(first ? lines.emplace(line, chosen(count - 1)).first->second : known->second)) {
      continue;
    }
    ChamferEdge c{e, {}, {}};
    D3 foot[2], normals{0, 0, 0};
    const EdgeShape &cut_here = whole ? whole_edges.at(line) : s;
    const D3 from = cut_here.at[0], along = sub(cut_here.at[1], from);
    for (size_t f = 0; f < 2; f++) {
      const FaceRef face = b.face(s.faces[f]);
      const D3 n = sides[f];
      D3 in_face = unit(cross(n, along));
      /* a convex body: towards the middle of the face */
      D3 middle{0, 0, 0};
      const auto &loop = before.faces.at(s.faces[f]).loops[0];
      for (const D3 &p : loop) {
        middle = plus(middle, p, 1.0 / double(loop.size()));
      }
      if (dot(in_face, sub(middle, s.at[0])) < 0) {
        in_face = plus({0, 0, 0}, in_face, -1);
      }
      const auto other_part = distances.find({line, n});
      if (other_part != distances.end()) {
        c.distance[f] = other_part->second;
      }
      else {
        const double part = double(rng() % 1000) / 1000;
        c.distance[f] = std::round(most * kLatticeUnit * (flat ? 0.7 + 0.3 * part : 0.4 + 0.6 * part));
        distances[{line, n}] = c.distance[f];
      }
      foot[f] = plus(plus({0, 0, 0}, from, kLatticeUnit), in_face, c.distance[f]);
      normals = plus(normals, n);
      if (f == 0) {
        c.side_a = face;
      }
      if (flat) {
        D3 &m = meeting.emplace(s.faces[f], plus({0, 0, 0}, *flat, kLatticeUnit)).first->second;
        m = plus(m, in_face, c.distance[f]); /* the faces of a box have right angles */
      }
    }
    in.push_back(c);
    if (!first) {
      continue;
    }
    topo::Complex<Lattice> k;
    UT_CHECK(build<Lattice>(wedge(plus({0, 0, 0}, from, kLatticeUnit), plus({0, 0, 0}, along, kLatticeUnit), foot[0], foot[1],
                                  unit(normals)), k));
    leaf.operand = store.add(std::move(k));
    UT_CHECK(tree.add_leaf(node(100 + count), node(0), leaf) == csg::CsgCode::Ok);
  }
  for (const auto &[id, f] : before.faces) {
    area += len(f.normal) / 2;
  }
  if (in.empty()) {
    return false;
  }
  if (flat) {
    D3 at[3];
    UT_CHECK(meeting.size() == 3);
    size_t i = 0;
    for (const auto &[id, p] : meeting) {
      at[i++] = p;
    }
    topo::Complex<Lattice> k;
    UT_CHECK(build<Lattice>(beyond(at, plus({0, 0, 0}, *flat, kLatticeUnit)), k));
    leaf.operand = store.add(std::move(k));
    UT_CHECK(tree.add_leaf(node(99), node(0), leaf) == csg::CsgCode::Ok);
    b.style = ops::ChamferCornerStyle::Flat;
  }
  const auto r = checked<Lattice>(b, in, what);
  if (r.refusal != ChamferRefusal::None) {
    UT_CHECK(r.refusal == ChamferRefusal::TooLong);
    return false;
  }
  topo::Complex<Lattice> cut;
  csg::BoolReport report;
  const csg::CsgCode code = csg::evaluate(tree, store, {}, cut, report);
  if (code != csg::CsgCode::Ok) {
    fprintf(stderr, "  %s: evaluate: %d\n", what, int(code));
    UT_CHECK(false);
    return false;
  }
  const Picture p = picture<Lattice>(b.k), q = picture<Lattice>(cut);
  const double off = 1 / kLatticeUnit, volume = p.volume() - q.volume();
  /* a divided body has more points than the whole one */
  const double there = whole ? 0 : apart(p, q), back = apart(q, p);
  if (std::fabs(volume) > 2 * off * area || there > 8 * off || back > 8 * off) {
    fprintf(stderr, "  %s, %d edges: volumes %g and %g, points %g and %g steps apart, %d and %d faces\n", what, int(in.size()),
            p.volume(), q.volume(), there / off, back / off, int(p.faces.size()), int(q.faces.size()));
    UT_CHECK(false);
  }
  return true;
}

} // namespace

int main(int argc, char **argv)
{
  const int rounds = argc > 1 && std::string_view(argv[1]) == "--long" ? 60 : 4;
  std::mt19937 rng(11);
  const std::pair<const char *, Shape> bodies[] = {
      {"box", box(4, 5, 6)},
      {"prism of three sides", prism({{0, 0}, {6, 0}, {2, 5}}, 5)},
      {"prism of six sides", prism({{4, 0}, {2, 3.5}, {-2, 3.5}, {-4, 0}, {-2, -3.5}, {2, -3.5}}, 5)},
      {"cut pyramid", prism({{4, 4}, {-4, 4}, {-4, -4}, {4, -4}}, 5, 0.5)},
      {"house", house()},
  };
  int done = 0, tried = 0;
  for (const auto &[name, shape] : bodies) {
    for (int round = 0; round < rounds; round++) {
      const uint32_t part = 1 + uint32_t(round % 4), pick = rng();
      std::mt19937 choose(pick);
      done += compare(name, shape, [&](uint32_t) { return choose() % 4 < part; }, round % 2 ? 0.5 : 1.2, rng);
      tried++;
    }
  }
  printf("  %d of %d compared\n", done, tried);
  /* a flat corner is one more cut */
  const Shape cube = box(6, 7, 8);
  for (int round = 0; round < rounds; round++) {
    const D3 at = cube.verts[size_t(round % 8)];
    Body<Lattice> b(cube);
    std::set<EdgeRef> three;
    for (const EdgeRef e : b.edges_at(b.vert(at))) {
      three.insert(e);
    }
    const std::vector<EdgeRef> all = b.all_edges();
    UT_CHECK(compare("flat corner", cube, [&](uint32_t i) { return three.count(all[i]) > 0; }, 1.5, rng, &at));
  }
  /* Divided edges and faces don't change what the chamfers take away. First all edges, then some. */
  for (int round = 0; round < rounds; round++) {
    const auto place = [&](double from) { return from + double(rng() % 1000) / 1000; };
    std::vector<double> back, bottom;
    for (const double from : {2.5, 4.5}) {
      if (rng() % 2) {
        back.push_back(place(from));
      }
      if (rng() % 2) {
        bottom.push_back(place(from));
      }
    }
    const Shape whole = box(8, 6, 5);
    std::mt19937 choose(rng());
    UT_CHECK(compare("divided box", box_in_line(back, bottom), [&](uint32_t) { return round % 2 == 0 || choose() % 3 > 0; }, 1.2,
                     rng, nullptr, &whole));
  }
  UT_CHECK(done * 2 > tried);
  return ut_test_end();
}
