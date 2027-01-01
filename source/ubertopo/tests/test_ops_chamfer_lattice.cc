/* ops::chamfer where coordinates are rounded: on a lattice and with float. A new vertex that ends an old edge between two
 * faces that are nearly one plane has to be in the chamfer's plane all the same, and so does one that stands for several
 * points of a corner. checked() has the check, "a chamfer isn't in its plane": 4 steps of the lattice.
 *
 *   test_ops_chamfer_lattice [--long] [--seed n] */

#include "support/chamfer_run.h"
#include "ubertopo/ops/chamfer/corner_log.h"

#include <cstdlib>
#include <cstring>

using namespace chamfer_test;
using geom::Lattice;
using ops::ChamferCornerStyle;

namespace {

/* Divides the face with the index @p f from its corner @p from to the one that is @p along corners further. */
void divide_face(Shape &s, size_t f, size_t from, size_t along)
{
  const std::vector<uint32_t> loop = s.faces[f][0];
  std::vector<uint32_t> half[2];
  for (size_t i = 0; i <= along; i++) {
    half[0].push_back(loop[(from + i) % loop.size()]);
  }
  for (size_t i = along; i <= loop.size(); i++) {
    half[1].push_back(loop[(from + i) % loop.size()]);
  }
  s.faces[f] = {half[0]};
  s.faces.push_back({half[1]});
}

/* A prism of six sides whose top is divided from its first corner to its fourth. Turned, both halves are rounded, so they
 * aren't in one plane, and the line where their planes meet isn't the edge between them. */
void test_divided_top()
{
  Shape s = prism({{4, 0}, {2, 3.5}, {-2, 3.5}, {-4, 0}, {-2, -3.5}, {2, -3.5}}, 5);
  divide_face(s, 6, 0, 3);
  /* at these angles the chamfer was 5 to 16 steps out of its plane */
  for (const double angle : {5.891, 0.313, 0.35, 0.36, 0.379}) {
    for (const double distance : {1.0, 2.0}) {
      BuildHow how;
      how.projectable = true;
      how.map = turned(angle);
      Body<Lattice> b(s, how);
      const EdgeRef e = b.edge(how.map(s.verts[6]), how.map(s.verts[7]));
      UT_CHECK(b.built && e);
      const auto r = checked<Lattice>(b, b.input({e}, distance), ("angle " + std::to_string(angle)).c_str());
      UT_CHECK(r.refusal == ChamferRefusal::None);
    }
  }
}

/* A corner of a turned prism where the exact points don't fit. The solver joined points up to 16 steps apart, and then the
 * chamfer was 11.65 steps out of its plane. */
void test_joined_points()
{
  const int verts[12][3] = {{7093, -6678, 9350}, {5359, -1437, 5778}, {5493, 3339, 3264},   {1790, -572, 3771},
                            {-3289, -3747, 3289}, {1758, -4973, 6128}, {5103, -4213, 13384}, {3442, 806, 9964},
                            {3570, 5380, 7557},   {25, 1635, 8042},    {-4838, -1406, 7580}, {-6, -2580, 10299}};
  Shape s = prism({{4, 0}, {2, 3.5}, {-2, 3.5}, {-4, 0}, {-2, -3.5}, {2, -3.5}}, 5);
  for (size_t i = 0; i < 12; i++) {
    s.verts[i] = {verts[i][0] / kLatticeUnit, verts[i][1] / kLatticeUnit, verts[i][2] / kLatticeUnit};
  }
  BuildHow how;
  how.projectable = true;
  for (const ChamferCornerStyle style : {ChamferCornerStyle::Automatic, ChamferCornerStyle::Point, ChamferCornerStyle::Flat,
                                         ChamferCornerStyle::Square})
  {
    Body<Lattice> b(s, how);
    UT_CHECK(b.built);
    b.style = style;
    std::vector<ChamferEdge> in;
    for (const EdgeRef e : b.edges_at(b.vert(s.verts[5]))) {
      in.push_back({e, {204.8, 322.0}, {}});
    }
    UT_CHECK(in.size() == 3);
    UT_CHECK(checked<Lattice>(b, in, "joined points").refusal == ChamferRefusal::None);
  }
}

/* All edges at a vertex that aren't between two faces in nearly one plane. */
template <geom::CoordType C> std::vector<EdgeRef> bent_edges_at(const Body<C> &b, VertRef v)
{
  const Picture p = picture<C>(b.k);
  std::vector<EdgeRef> out;
  for (const EdgeRef e : b.edges_at(v)) {
    const EdgeShape &x = p.edges.at(b.k.edge_id(e));
    if (len(cross(unit(p.faces.at(x.faces[0]).normal), unit(p.faces.at(x.faces[1]).normal))) > 0.05) {
      out.push_back(e);
    }
  }
  return out;
}

/* Hulls where two triangles at a corner are nearly one plane: the angle between them is 2e-5 and 5e-5. The solver gave two
 * edges the same end, which was up to 0.075 units out of the chamfer. */
void test_float_hulls()
{
  const auto triangles = [](std::vector<D3> verts, const std::vector<std::array<uint32_t, 3>> &list) {
    Shape s;
    s.verts = std::move(verts);
    for (const auto &t : list) {
      s.faces.push_back({{t[0], t[1], t[2]}});
    }
    return s;
  };
  const Shape hulls[2] = {
    triangles({{-3.92194724, -2.10392475, 9.00908566}, {-0.775136471, -6.92549133, 10.0485506},
               {7.93402624, 0.378065944, 10.8314705}, {0.908655226, 4.75010586, 8.75043011},
               {-4.18856907, -1.46366513, 1.52951849}, {-1.53836393, -8.21939278, 2.82669282},
               {-3.32089114, 0.161538333, 0.597904265}, {10.2448683, -3.42276311, 8.07977676},
               {9.72390366, 2.16370201, 3.79311872}, {-3.74912453, -1.44570589, 0.740204751},
               {10.495575, -3.65158963, 2.74478745}, {10.1313629, -4.30174541, 2.19969368},
               {1.95200753, 5.57044744, 2.63537359}},
              {{0, 1, 2}, {0, 2, 3}, {0, 4, 5}, {0, 6, 4}, {0, 5, 1}, {0, 3, 6}, {2, 1, 7}, {2, 7, 8}, {2, 8, 3}, {4, 9, 5},
               {4, 6, 9}, {7, 1, 5}, {7, 10, 8}, {7, 5, 11}, {7, 11, 10}, {9, 11, 5}, {9, 6, 11}, {8, 12, 3}, {8, 11, 12},
               {8, 10, 11}, {3, 12, 6}, {12, 11, 6}}),
    triangles({{9.30567646, -0.618728757, 9.72530746}, {5.81685257, 3.77940917, 0.239359632},
               {5.40598345, 4.32095957, 9.27244377}, {2.24211645, -9.15863323, 8.49054527},
               {6.33429623, -1.31692946, 12.2391768}, {-1.59728849, -6.13697815, -0.0744938105},
               {-3.99674368, 1.7595489, 4.04235315}, {-1.35119867, -7.657691, 8.61346912}},
              {{0, 1, 2}, {0, 3, 1}, {0, 2, 4}, {0, 4, 3}, {1, 5, 6}, {1, 3, 5}, {1, 6, 2}, {5, 7, 6}, {5, 3, 7}, {6, 7, 4},
               {6, 4, 2}, {7, 3, 4}})};
  BuildHow how;
  how.projectable = true;
  for (int h = 0; h < 2; h++) {
    for (size_t v = 0; v < hulls[h].verts.size(); v++) {
      for (const double other : {0.1, 0.3}) {
        Body<float> b(hulls[h], how);
        UT_CHECK(b.built);
        const std::string name = "hull " + std::to_string(h) + ", vertex " + std::to_string(v);
        const auto edges = bent_edges_at<float>(b, b.vert(hulls[h].verts[v]));
        const auto r = checked<float>(b, b.input(edges, 0.2, other), name.c_str());
        /* the short edges at one vertex have no room */
        UT_CHECK(r.refusal == ChamferRefusal::None || r.refusal == ChamferRefusal::TooLong);
        Body<float> one(hulls[h], how); /* and the first of them alone */
        const EdgeRef first = bent_edges_at<float>(one, one.vert(hulls[h].verts[v]))[0];
        UT_CHECK(checked<float>(one, one.input({first}, 0.2, other), name.c_str()).refusal == ChamferRefusal::None);
      }
    }
  }
}

/* Chamfers a random prism with a divided top. `NoEdges` if it can't be built, for example because its sides cross. */
template <geom::CoordType C> ChamferRefusal random_prism(uint32_t seed)
{
  std::mt19937 rng(seed);
  const auto between = [&](double a, double b) { return a + (b - a) * (double(rng()) / 4294967296.0); };
  const int n = 5 + int(rng() % 4);
  std::vector<std::array<double, 2>> polygon;
  for (int i = 0; i < n; i++) {
    const double angle = 2 * 3.14159265358979 * i / n, radius = between(2, 8);
    polygon.push_back({radius * std::cos(angle), radius * std::sin(angle)});
  }
  Shape s = prism(polygon, 5, between(0.6, 1.3));
  const size_t from = rng() % n, along = 2 + rng() % (n - 3);
  divide_face(s, size_t(n), from, along);
  BuildHow how;
  how.projectable = true;
  how.map = turned(between(0, 6));
  Body<C> b(s, how);
  if (!b.built) {
    return ChamferRefusal::NoEdges;
  }
  b.style = ChamferCornerStyle(rng() % 4);
  /* All good edges at a vertex, or a random part of the body's. An edge between two halves isn't a good one. */
  const uint32_t at = rng() % 3 ? rng() % uint32_t(2 * n) : uint32_t(2 * n);
  const double size = rng() % 3 ? 1 : 0.2, d = between(0.1, 0.4) * size, other = between(0.1, 0.4) * size;
  const Picture p = picture<C>(b.k);
  std::vector<EdgeRef> edges;
  for (const EdgeRef e : b.all_edges()) {
    const EdgeShape &x = p.edges.at(b.k.edge_id(e));
    const bool chosen = at == uint32_t(2 * n) ? rng() % 3 != 0 : x.ends[0] == vert_name(at) || x.ends[1] == vert_name(at);
    if (chosen && len(sub(x.at[1], x.at[0])) > 1.2 &&
        len(cross(unit(p.faces.at(x.faces[0]).normal), unit(p.faces.at(x.faces[1]).normal))) > 0.05)
    {
      edges.push_back(e);
    }
  }
  const std::string name = std::string(std::is_same_v<C, Lattice> ? "lattice" : "float") + " prism " + std::to_string(seed);
  return checked<C>(b, b.input(edges, d, other), name.c_str()).refusal;
}

/* @p known are seeds whose chamfers were wrong or refused without need. */
template <geom::CoordType C> void test_random_prisms(uint32_t first, uint32_t count, std::initializer_list<uint32_t> known)
{
  for (const uint32_t seed : known) {
    const ChamferRefusal r = random_prism<C>(seed);
    if (r != ChamferRefusal::None) {
      fprintf(stderr, "  prism %u: %s\n", seed, ops::chamfer_refusal_name(r));
      UT_CHECK(false);
    }
  }
  uint32_t done = 0, unbuilt = 0;
  for (uint32_t seed = first; seed < first + count; seed++) {
    const ChamferRefusal r = random_prism<C>(seed);
    done += r == ChamferRefusal::None;
    unbuilt += r == ChamferRefusal::NoEdges;
  }
  printf("  random prisms, %s: %u of %u chamfered, %u without edges\n", std::is_same_v<C, Lattice> ? "lattice" : "float", done,
         count, unbuilt);
  UT_CHECK(10 * done > 8 * count);
}

} // namespace

int main(int argc, char **argv)
{
  uint32_t seed = 1, count = 150;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--long")) {
      count = 10000;
    }
    if (i + 1 < argc && !strcmp(argv[i], "--seed")) {
      seed = uint32_t(atoi(argv[i + 1]));
    }
  }
  ops::set_corner_log([](std::string_view) {}); /* a style that doesn't fit isn't a mistake */
  test_divided_top();
  test_joined_points();
  test_float_hulls();
  test_random_prisms<Lattice>(seed, count, {179, 213, 340, 360, 397, 567, 808, 1688, 2523, 6278, 7762});
  for (const uint32_t narrow : {564, 1050, 1710, 2539, 3985}) {
    random_prism<Lattice>(narrow); /* right, but the checks once took them for wrong ones, because of a narrow face */
  }
  for (const uint32_t refused : {953, 1619, 8209}) {
    random_prism<Lattice>(refused); /* the points can only be joined out of their places */
  }
  test_random_prisms<float>(seed, count, {207, 769, 948, 1092, 1858, 2657, 2691, 5550, 5875});
  return ut_test_end();
}
