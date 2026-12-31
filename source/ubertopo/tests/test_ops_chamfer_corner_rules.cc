/* The rest of the corner solver of ops/chamfer: known results, which way is chosen, the log, and what is refused. The
 * comparison with an exact solver is in test_ops_chamfer_corner.cc. */

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "support/chamfer_check.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_check;
using ops::ChamferCorner;
using ops::CornerCode;
using ops::CornerPlaneKind;
using ops::CornerSolution;
using ops::CornerWay;
using ops::CornerWayName;

namespace {

using P3 = std::array<double, 3>;

bool near(double a, double b, double off = 1e-9)
{
  return std::fabs(a - b) <= off * std::max({1.0, std::fabs(a), std::fabs(b)});
}

bool same_name(const CornerWayName &a, const CornerWayName &b)
{
  return std::equal(a.begin(), a.end(), b.begin(), b.end());
}

/* A corner of unit cubes in which the edges along @p along are selected, with these distances on both sides. */
ex::Corner cubes(uint32_t full, const std::vector<std::pair<I3, double>> &along)
{
  ex::Corner c = without_flat_edges(*cube_corner(full));
  size_t found = 0;
  for (size_t i = 0; i < c.size(); i++) {
    for (const auto &[ray, d] : along) {
      if (c.ray[i] == ray) {
        c.selected[i] = true;
        c.set_distance(i, 0, d);
        c.set_distance(i, 1, d);
        found++;
      }
    }
  }
  UT_CHECK(found == along.size());
  return c;
}

constexpr uint32_t kBox = 1;     /* a box below the vertex, on the negative side of all axes */
constexpr uint32_t kOnSlab = 31; /* a box on a slab: the slab is below z = 0, the box at x < 0 and y < 0 */
constexpr uint32_t kNotch = 224; /* what the box and the slab leave empty: a notch in the rim of a block */
constexpr uint32_t kTower = 23;  /* a tower on the inner corner of an L */

/* The best way has exactly these points, and new edges of this length. */
CornerSolution expect(const char *what, const ex::Corner &c, const std::vector<P3> &points, double length, int ways,
                      uint32_t joined = 0)
{
  const ChamferCorner in = input_of(c, 7);
  CornerSolution s = ops::solve_corner(in);
  bool good = s.ok() && int(s.ways.size()) == ways && s.ways[0].points.size() == points.size() &&
              near(s.ways[0].length, length) && s.ways[0].joined == joined && s.ways[0].end.size() == 0;
  for (const P3 &p : points) {
    bool found = false;
    for (int i = 0; good && i < int(s.ways[0].points.size()); i++) {
      const double *q = s.ways[0].points[i].at;
      found = found || (near(p[0], q[0]) && near(p[1], q[1]) && near(p[2], q[2]));
    }
    good = good && found;
  }
  if (!good) {
    fprintf(stderr, "  %s: %s, %d ways\n", what, ops::corner_code_name(s.code), int(s.ways.size()));
    for (int i = 0; i < std::min(int(s.ways.size()), 4); i++) {
      const CornerWay &w = s.ways[i];
      fprintf(stderr, "    length %.9g, joined %u, end %d:", w.length, w.joined, int(w.end.size()));
      for (const CornerWay::Point &p : w.points) {
        fprintf(stderr, " (%g %g %g)", p.at[0], p.at[1], p.at[2]);
      }
      fprintf(stderr, "\n");
    }
    UT_CHECK(false);
  }
  same_answer(c, 7, what);
  return s;
}

void test_known()
{
  const I3 up{0, 0, 1}, down{0, 0, -1}, x{1, 0, 0}, left{-1, 0, 0}, y{0, 1, 0}, front{0, -1, 0};
  const double r2 = std::sqrt(2.0), r3 = std::sqrt(3.0);

  expect("box, one edge", cubes(kBox, {{down, 1}}), {{-1, 0, 0}, {0, -1, 0}}, r2, 1);
  expect("box, two edges", cubes(kBox, {{down, 1}, {left, 1}}), {{-1, 0, -1}, {0, -1, 0}}, r3, 1);
  expect("box, all edges", cubes(kBox, {{down, 1}, {left, 1}, {front, 1}}),
         {{0, -1, -1}, {-1, 0, -1}, {-1, -1, 0}, {-0.5, -0.5, -0.5}}, 1.5 * r3, 1);

  /* the slab's face grows into the cut */
  expect("box on a slab, vertical edge", cubes(kOnSlab, {{up, 1}}), {{-1, 0, 0}, {0, -1, 0}}, r2, 1);
  /* both sides alike, also with a narrow and a wide vertical chamfer */
  expect("box on a slab, all edges", cubes(kOnSlab, {{up, 1}, {left, 1}, {front, 1}}),
         {{0, -1, 1}, {-1, 0, 1}, {-0.5, -0.5, 1.5}, {1, 1, 0}}, 2.5 * r3, 4);
  expect("box on a slab, narrow", cubes(kOnSlab, {{up, 0.5}, {left, 1}, {front, 1}}),
         {{0, -0.5, 1}, {-0.5, 0, 1}, {-0.25, -0.25, 1.25}, {1, 1, 0}}, 1.75 * r3, 4);
  expect("box on a slab, wide", cubes(kOnSlab, {{up, 2}, {left, 1}, {front, 1}}),
         {{0, -2, 1}, {-2, 0, 1}, {-1, -1, 2}, {1, 1, 0}}, 4 * r3, 4);

  /* Two ways have equally long edges. With more material, the slab's chamfer runs on under the corner. In the notch, the
   * same faces from the other side, it is the other way. */
  expect("box on a slab, two edges", cubes(kOnSlab, {{up, 1}, {front, 1}}), {{0, -1, 1}, {-1, 0, 2}, {1, 0, 0}},
         r3 + 2 * r2, 2);
  expect("notch, two edges", cubes(kNotch, {{up, 1}, {front, 1}}), {{0, -1, 1}, {1, -2, 0}, {-1, 0, 0}},
         r3 + 2 * r2, 2);
  expect("notch, one edge", cubes(kNotch, {{up, 1}}), {{-1, 0, 0}, {0, -1, 0}}, r2, 1);

  /* The cut lies in the plane of the two faces beside it, so they are joined, and divided along one side of the cut. */
  expect("tower, one edge", cubes(kTower, {{up, 1}}), {{0, 0, 0}, {-1, 0, 0}, {0, -1, 0}}, 1 + r2, 1, 1);
  /* two ways are equally long, and mirror images of each other */
  const ex::Corner tower = cubes(kTower, {{up, 1}, {down, 1}, {x, 1}, {left, 1}, {y, 1}, {front, 1}});
  const CornerSolution s = ops::solve_corner(input_of(tower, 7));
  UT_CHECK(s.ok() && s.ways.size() == 54 && s.ways[0].points.size() == 10);
  UT_CHECK(near(s.ways[0].length, 6 * r3) && near(s.ways[1].length, 6 * r3) && s.ways[2].length > 10.9);

  /* The roof: the chamfer stops at a triangle in the plane of the gable. */
  ex::Corner roof = roof_corner();
  roof.selected[1] = true;
  roof.set_distance(1, 0, 1);
  roof.set_distance(1, 1, 1);
  const ChamferCorner in = input_of(roof, 7);
  const CornerSolution r = ops::solve_corner(in);
  UT_CHECK(r.ok() && r.ways[0].end.size() == 3 && r.ways[0].end_plane.id == in.faces[2].id);
  UT_CHECK(near(std::fabs(r.ways[0].end_normal[0]), 1) && near(r.ways[0].reach, 1));
}

/* Corners that random tests rarely find, each with a mistake that only it shows. */
void test_rare()
{
  using Feet = std::array<int64_t, 2>;
  const auto solve = [](const char *what, std::vector<I3> rays, std::vector<I3> normals, std::vector<int> selected,
                        std::vector<Feet> feet, int ways, int joined) {
    ex::Corner c;
    c.ray = std::move(rays);
    c.normal = std::move(normals);
    c.selected.assign(c.size(), false);
    for (const int i : selected) {
      c.selected[size_t(i)] = true;
    }
    c.foot.assign(feet.begin(), feet.end());
    CornerSolution s;
    same_answer(c, 7, what, nullptr, &s);
    const bool good = s.ok() && int(s.ways.size()) == ways && int(s.ways[0].joined) == joined;
    if (!good) {
      fprintf(stderr, "  %s: %d ways, %d joined\n", what, int(s.ways.size()), s.ok() ? int(s.ways[0].joined) : -1);
    }
    UT_CHECK(good);
  };
  /* Between two joined faces lies a chamfer whose edge runs straight through. It gets a corner, nearest the vertex. */
  solve("a joined face with an edge without a corner", {{0, 1, 0}, {0, -1, 0}, {-1, 0, -1}, {0, -1, -1}, {-1, 1, -1}},
        {{0, 0, -1}, {1, 0, -1}, {-1, -1, 1}, {2, 1, -1}, {1, 0, -1}}, {3},
        {{500434, 1487291}, {1046314, 1147077}, {836392, 472398}, {514790, 425703}, {387126, 356430}}, 1, 1);
  /* The shortest segment between two parts runs outside the face, so a longer one divides it. */
  solve("a joined face whose shortest segment is outside", {{1, -1, 0}, {-1, 1, 0}, {-1, 1, -1}, {-1, 0, 1}, {0, 0, -1}},
        {{-1, -1, 1}, {-1, -1, 0}, {1, 2, 1}, {0, -1, 0}, {-1, -1, 0}}, {0, 1, 4},
        {{524288, 428079}, {428079, 524288}, {428079, 247152}, {302698, 741455}, {1048576, 741455}}, 2, 1);
  /* Two planes are only 0.0016 apart in direction, so where they meet is known less exactly. The solver lost one way. */
  solve("nearly parallel planes", {{-1, -1, -1}, {1, 1, 1}, {1, 1, -1}, {0, 1, 0}, {-1, 0, -1}, {1, 0, -1}},
        {{-1, 0, 1}, {-1, 1, 0}, {1, 0, 1}, {-1, 0, 1}, {0, -1, 0}, {-1, 2, -1}}, {1, 3, 5},
        {{187404, 668259}, {450760, 290802}, {352018, 532268}, {923210, 880516}, {517459, 930754}, {811022, 405981}}, 3, 0);
}

/* Some of each kind of random corner. */
template <typename Fn> void each_random(uint32_t seed, int rounds, const Fn &fn)
{
  std::mt19937 rng(seed);
  for (int round = 0; round < rounds; round++) {
    Wanted w;
    w.faces = 3 + round % 3;
    w.splits = round % 2 == 0;
    ex::Corner c = random_corner(rng, w);
    fn(c, rng);
    for (int tries = 0; tries < 200; tries++) {
      std::optional<ex::Corner> p = round % 3 == 0 ? bent_corner(rng, 4) : plain_corner(rng, 4 + round % 2);
      if (!p) {
        continue;
      }
      p->selected[0] = true;
      p->selected[rng() % p->size()] = true;
      random_distances(rng, *p, round % 3);
      fn(*p, rng);
      break;
    }
  }
}

/* The same solution, with face i there being face @p face(i) here, and edges alike. Exact if @p mirrored is false. */
template <typename Face, typename Edge>
bool same_solution(const CornerSolution &a, const CornerSolution &b, bool mirrored, const Face &face, const Edge &edge)
{
  if (a.code != b.code || a.ways.size() != b.ways.size()) {
    return false;
  }
  for (int w = 0; w < int(a.ways.size()); w++) {
    const CornerWay &x = a.ways[w], &y = b.ways[w];
    if (!same_name(x.name, y.name) || x.joined != y.joined || !(x.end_plane == y.end_plane) ||
        x.points.size() != y.points.size() || x.end.size() != y.end.size() || x.new_edges.size() != y.new_edges.size())
    {
      return false;
    }
    const auto same = [&](double p, double q) { return mirrored ? near(p, q, 1e-7) : p == q; };
    if (!same(x.length, y.length) || !same(x.volume, y.volume) || !same(x.reach, y.reach)) {
      return false;
    }
    const auto same_outline = [&](const auto &p, const auto &q) {
      bool good = p.size() == q.size();
      for (int i = 0; i < int(p.size()) && good; i++) {
        const CornerWay::Point &s = x.points[int(p[i])],
                               &t = y.points[int(q[mirrored ? int(q.size()) - 1 - i : i])];
        good = same(mirrored ? -s.at[0] : s.at[0], t.at[0]) && same(s.at[1], t.at[1]) && same(s.at[2], t.at[2]) &&
               std::equal(s.planes.begin(), s.planes.end(), t.planes.begin(), t.planes.end());
      }
      return good;
    };
    for (int i = 0; i < int(x.faces.size()); i++) {
      if (!same_outline(x.faces[face(i)], y.faces[i]) || !same_outline(x.chamfers[edge(i)], y.chamfers[i])) {
        return false;
      }
    }
    if (!mirrored && !same_outline(x.end, y.end)) {
      return false;
    }
  }
  return true;
}

void test_symmetry()
{
  int solved = 0;
  each_random(31, 60, [&](const ex::Corner &c, std::mt19937 &rng) {
    const int k = int(c.size());
    const ChamferCorner in = input_of(c, rng());
    const CornerSolution s = ops::solve_corner(in);
    solved += s.ok();
    /* another start */
    const int first = whole(rng, 1, k - 1);
    ChamferCorner turn = in, mirror = in;
    for (int i = 0; i < k; i++) {
      turn.faces[i] = in.faces[(i + first) % k];
      turn.edges[i] = in.edges[(i + first) % k];
      mirror.faces[i] = in.faces[k - 1 - i];
      mirror.faces[i].normal[0] *= -1;
      ChamferCorner::Edge &e = mirror.edges[i];
      e = in.edges[(k - i) % k];
      e.direction[0] *= -1;
      std::swap(e.distance[0], e.distance[1]);
    }
    const auto from = [&](int i) { return (i + first) % k; };
    if (!same_solution(s, ops::solve_corner(turn), false, from, from)) {
      print(c);
      UT_CHECK(false);
    }
    if (!same_solution(s, ops::solve_corner(mirror), true, [&](int i) { return k - 1 - i; },
                       [&](int i) { return (k - i) % k; }))
    {
      fprintf(stderr, "  mirrored:\n");
      print(c);
      UT_CHECK(false);
    }
    /* Twice as large. All numbers are powers of two apart, so nothing else may change. */
    ChamferCorner large = in;
    for (ChamferCorner::Edge &e : large.edges) {
      e.distance[0] *= 2;
      e.distance[1] *= 2;
    }
    const CornerSolution l = ops::solve_corner(large);
    UT_CHECK(l.ways.size() == s.ways.size());
    for (int w = 0; w < int(l.ways.size()) && w < int(s.ways.size()); w++) {
      UT_CHECK(same_name(l.ways[w].name, s.ways[w].name) && l.ways[w].length == 2 * s.ways[w].length &&
               l.ways[w].volume == 8 * s.ways[w].volume);
    }
  });
  UT_CHECK(solved > 100);
}

/* Equally long ways: more material wins, and the names if there is nothing to choose by. */
void test_rules()
{
  each_random(32, 60, [&](const ex::Corner &c, std::mt19937 &rng) {
    for (const ops::CornerMaterial m : {ops::CornerMaterial::Behind, ops::CornerMaterial::InFront, ops::CornerMaterial::None})
    {
      ChamferCorner in = input_of(c, rng());
      in.material = m;
      const CornerSolution s = ops::solve_corner(in);
      double cube = largest_distance(c);
      cube = cube * cube * cube;
      for (int i = 1; i < int(s.ways.size()); i++) {
        const CornerWay &a = s.ways[i - 1], &b = s.ways[i];
        if ((a.end.size() > 0) != (b.end.size() > 0)) {
          UT_CHECK(a.end.size() > 0 && a.reach < b.reach && b.reach > ops::kFarReach * largest_distance(c));
          continue;
        }
        if (!near(a.length, b.length, 1e-9)) {
          UT_CHECK(a.length < b.length * (1 + 1e-6));
          continue;
        }
        UT_CHECK(a.volume > b.volume - 1e-6 * cube);
        UT_CHECK(m != ops::CornerMaterial::None || (a.volume == 0 && b.volume == 0));
        if (std::fabs(a.volume - b.volume) < 1e-9 * cube) {
          UT_CHECK(std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end()));
        }
      }
    }
  });

  /* the same points and faces as in test_known, by what they mean */
  const ex::Corner c = cubes(kOnSlab, {{{0, 0, 1}, 1}, {{0, -1, 0}, 1}});
  for (const bool behind : {true, false}) {
    ChamferCorner in = input_of(c, 7);
    in.material = behind ? ops::CornerMaterial::Behind : ops::CornerMaterial::InFront;
    const CornerSolution s = ops::solve_corner(in);
    UT_CHECK(s.ways.size() == 2);
    double top = 0;
    for (const CornerWay::Point &p : s.ways[0].points) {
      top = std::max(top, p.at[2]);
    }
    UT_CHECK(near(top, behind ? 2 : 1));
    /* the ways differ by a tetrahedron with the corners (-1 0 0), (1 0 0), (1 -2 0) and (-1 0 2) */
    UT_CHECK(near(s.ways[0].volume - s.ways[1].volume, 4.0 / 3));
  }
}

void test_chosen()
{
  int kept = 0, fell = 0, extra = 0, extra_ends = 0;
  each_random(33, 80, [&](const ex::Corner &c, std::mt19937 &rng) {
    const uint32_t ids = rng();
    const ChamferCorner in = input_of(c, ids);
    const CornerSolution s = ops::solve_corner(in);
    UT_CHECK(s.chosen == 0 && !s.fell_back);
    ex::Corner d = c;
    random_distances(rng, d, 2);
    const ChamferCorner other = input_of(d, ids);
    const CornerSolution plain = ops::solve_corner(other);
    for (int i = 0; i < int(s.ways.size()); i++) {
      const CornerWayName &name = s.ways[i].name;
      const CornerSolution again = ops::solve_corner(in, &name);
      UT_CHECK(again.ok() && !again.fell_back && int(again.chosen) == i && again.ways.size() == s.ways.size());
      /* the same way with other distances */
      const CornerSolution moved = ops::solve_corner(other, &name);
      UT_CHECK(moved.code == plain.code);
      if (!moved.ok()) {
        continue;
      }
      if (moved.fell_back) {
        fell++;
        UT_CHECK(moved.chosen == 0 && moved.ways.size() == plain.ways.size());
        for (const CornerWay &w : plain.ways) {
          UT_CHECK(!same_name(w.name, name));
        }
        continue;
      }
      kept++;
      const CornerWay &w = moved.ways[int(moved.chosen)];
      UT_CHECK((w.end.size() > 0) == (s.ways[i].end.size() > 0) && w.joined == s.ways[i].joined);
      if (moved.ways.size() > plain.ways.size()) {
        extra++;
        extra_ends += w.end.size() > 0;
        UT_CHECK(moved.chosen == plain.ways.size());
        const char *why = wrong_with(d, other, w);
        if (why) {
          fprintf(stderr, "  a chosen way: %s\n", why);
          print(d);
          UT_CHECK(false);
        }
      }
    }
  });
  printf("  chosen ways with other distances: %d kept, %d of them not in the list (%d with an end face), %d not valid\n", kept,
         extra, extra_ends, fell);
  UT_CHECK(kept > 100 && fell > 10 && extra_ends > 0);

  /* a name with planes that aren't there */
  const ex::Corner c = cubes(kOnSlab, {{{0, 0, 1}, 1}, {{0, -1, 0}, 1}});
  const CornerSolution s = ops::solve_corner(input_of(c, 8));
  const CornerSolution t = ops::solve_corner(input_of(c, 7), &s.ways[1].name);
  UT_CHECK(t.ok() && t.fell_back && t.chosen == 0 && t.ways.size() == 2);
}

/* Two edges of a box: with equal distances the new edge between their chamfers ends at both faces, in two points. With
 * other distances it is cut off by a short third edge. */
ChamferCorner two_edges(double more)
{
  ChamferCorner in = input_of(cubes(kBox, {{{0, 0, -1}, 1}, {{-1, 0, 0}, 1}}), 7);
  for (ChamferCorner::Edge &e : in.edges) {
    if (e.selected && e.direction[0] < 0) {
      e.distance[0] = e.distance[1] = 1 + more;
    }
  }
  return in;
}

void test_merging()
{
  const auto points = [](double more, double step, double grid) {
    ChamferCorner in = two_edges(more);
    in.step = step;
    in.grid = grid;
    const CornerSolution s = ops::solve_corner(in);
    UT_CHECK(s.ok());
    return s.ok() ? int(s.ways[0].points.size()) : 0;
  };
  /* a billionth of the largest distance */
  UT_CHECK(points(0, 0, 0) == 2);
  UT_CHECK(points(1e-10, 0, 0) == 2 && points(-1e-10, 0, 0) == 2);
  UT_CHECK(points(1e-7, 0, 0) == 3 && points(-1e-7, 0, 0) == 3);
  /* 16 rounding steps */
  UT_CHECK(points(1e-4, 1e-5, 0) == 2 && points(-1e-4, 1e-5, 0) == 2);
  UT_CHECK(points(1e-4, 1e-6, 0) == 3 && points(-1e-4, 1e-6, 0) == 3);
  /* the same place on a lattice */
  UT_CHECK(points(0.05, 0, 0.25) == 2 && points(-0.05, 0, 0.25) == 2);
  UT_CHECK(points(0.25, 0, 0.25) == 3 && points(-0.25, 0, 0.25) == 3);
  UT_CHECK(points(0.05, 0, 0.01) == 3 && points(-0.05, 0, 0.01) == 3);
}

/* Equal chamfers on a regular pyramid meet in one point. Its corners are rounded to the lattice, so here they meet in
 * several points close together, more or less by chance. */
void test_lattice_pyramids()
{
  std::mt19937 rng(35);
  int solved = 0;
  for (int round = 0; round < 3000; round++) {
    const int k = 4 + round % 9;
    const double turn = double(rng() % 1000) / 1000, radius = 3000 + double(rng() % 5000), up = 3000 + double(rng() % 5000);
    const double lean = double(rng() % 1000) / 1000;
    std::vector<P3> ribs;
    for (int i = 0; i < k; i++) {
      const double a = 2 * 3.14159265358979 * i / k + turn;
      const P3 p{radius * std::cos(a), radius * std::sin(a), -up};
      ribs.push_back({std::round(p[0]), std::round(p[1] * std::cos(lean) - p[2] * std::sin(lean)),
                      std::round(p[1] * std::sin(lean) + p[2] * std::cos(lean))});
    }
    ChamferCorner c;
    c.vertex = id_of("top", round, 1);
    c.grid = 1;
    const double d = 20 + double(rng() % 2000);
    for (int i = 0; i < k; i++) {
      const P3 &a = ribs[size_t(i)], &b = ribs[size_t((i + 1) % k)];
      ChamferCorner::Face f;
      ChamferCorner::Edge e;
      f.id = id_of("side", i, 1);
      e.id = id_of("rib", i, 1);
      for (size_t x = 0; x < 3; x++) {
        f.normal[x] = a[(x + 1) % 3] * b[(x + 2) % 3] - a[(x + 2) % 3] * b[(x + 1) % 3];
        e.direction[x] = a[x];
      }
      e.selected = true;
      e.distance[0] = e.distance[1] = d;
      c.faces.append(f);
      c.edges.append(e);
    }
    const CornerSolution s = ops::solve_corner(c);
    const bool good = s.ok() && s.ways.size() == 1 && s.ways[0].joined == 0 && s.ways[0].end.size() == 0;
    solved += good;
    if (!good && round - solved < 5) {
      fprintf(stderr, "  %d sides, distance %g: %s, %d ways\n", k, d, ops::corner_code_name(s.code), int(s.ways.size()));
    }
  }
  if (solved != 3000) {
    fprintf(stderr, "  %d of 3000 pyramids\n", solved);
    UT_CHECK(false);
  }
}

/* Ways with strips narrower than a step of the lattice are avoided. Here there is no other, so they are used all the same. */
void test_narrow_strips()
{
  const auto solved = [](const char *what, std::string_view line, bool plain) {
    ChamferCorner c;
    CornerCode code;
    UT_CHECK(ops::read_corner(line, c, code));
    const CornerSolution s = ops::solve_corner(c);
    if (!s.ok() || (plain && (s.ways[0].joined != 0 || !s.ways[0].end.isEmpty()))) {
      fprintf(stderr, "  %s: %s\n", what, ops::corner_code_name(s.code));
      UT_CHECK(false);
    }
  };
  solved("the edge of a thin wedge",
         "ubertopo chamfer corner refused: no-way vertex 687f1fe9ed8835cfcbd76ce33b7f63c2 material behind"
         " step 0 grid 1 flat 1e-09 faces 3 | 0e93209c5fd105747efb9c257f67387d -0.550213242034946 "
         "-0.3160732579987389 0.7728926729290791 | 6f9914cec2659dc22fe2bf5c002dc04b -0.5586854102491484 "
         "-0.3191311061207244 0.7655233173985647 | 7832cbe0e66a5f3fe7eb245547a06dc6 0.5512635164153802 "
         "0.3147102965942149 -0.7727004365774173 edges 3 | e355ae3b919d1e51a4d60c8344ce8810 "
         "0.5733342627183211 0.5299344579707191 0.6248658203554738 selected 512 512 | "
         "32f29d5210a9406592ac4ae367db5c82 -0.4032355452010039 0.9110903676339748 0.08553032848667166 "
         "kept | 0d2b7f34653b79e1e595abafb31ab226 -0.5052693458134999 0.8629145717776464 "
         "-0.009018314421176796 selected 474 474",
         true);
  solved("a corner with convex and concave edges",
         "ubertopo chamfer corner refused: no-way vertex 80c27170ad14893c58abada8625f7712 material behind"
         " step 0 grid 1 flat 1e-09 faces 4 | 4945917bad65d13806c23b273c017afc 1 1 1 | "
         "c15c6f2ca4741e08a10bbb006cb7c91d -1 0 0 | 64e75468c8479a84eee5a0f972016781 1 0 -1 | "
         "c52eec9797356f436066f8edf4d79f9f 0 1 1 edges 4 | 9fb087cb7dcb5e5957f12ea9ec2e4cbb 0 1 -1 "
         "selected 99.78300337154711 130 | 33fea7a786c28676ad38b2b000d3e199 0 -1 1 selected "
         "128.21824967043307 96.44876095363672 | f6e5f6853e3058d0affa9796a724c691 0 1 0 kept | "
         "89746ee0cdf56bba265683b05539ca36 1 -1 1 kept",
         false);
}

/* A chosen way is still the same one when an edge of its name has shrunk to a point. */
void test_chosen_shrunk()
{
  const CornerSolution even = ops::solve_corner(two_edges(0));
  UT_CHECK(even.ok() && even.ways.size() == 1);
  for (const double more : {0.5, -0.5}) {
    const CornerSolution s = ops::solve_corner(two_edges(more));
    UT_CHECK(s.ok() && !same_name(s.ways[0].name, even.ways[0].name));
    const CornerSolution t = ops::solve_corner(two_edges(0), &s.ways[0].name);
    UT_CHECK(t.ok() && !t.fell_back && t.chosen == 0 && t.ways.size() == 1);
  }
}

void test_limit()
{
  std::mt19937 rng(34);
  ex::Corner c = star_corner(rng);
  const auto select = [&](size_t count) {
    for (size_t i = 0; i < 9; i++) {
      c.selected[i] = i < count;
    }
    random_distances(rng, c, 0);
    return ops::solve_corner(input_of(c, 1));
  };
  UT_CHECK(select(3).ok());
  const CornerSolution s = select(4);
  UT_CHECK(s.code == CornerCode::TooManyPlanes && s.id == input_of(c, 1).vertex);
  UT_CHECK(s.message.find("13") != std::string::npos && s.message.find("12") != std::string::npos);

  /* a pyramid with 40 sides, all edges selected: there is no limit if all edges are convex */
  ChamferCorner p;
  const int k = 40;
  for (int i = 0; i < k; i++) {
    const double a = 2 * 3.14159265358979 * i / k, b = a + 3.14159265358979 / k, tilt = std::cos(3.14159265358979 / k);
    ChamferCorner::Face f;
    ChamferCorner::Edge e;
    f.id = id_of("side", i, 1);
    e.id = id_of("rib", i, 1);
    f.normal[0] = std::cos(b), f.normal[1] = std::sin(b), f.normal[2] = tilt;
    e.direction[0] = std::cos(a), e.direction[1] = std::sin(a), e.direction[2] = -1;
    e.selected = true;
    e.distance[0] = e.distance[1] = 1 + 0.01 * (i % 3);
    p.faces.append(f);
    p.edges.append(e);
  }
  /* and the same faces from the other side, a funnel */
  ChamferCorner funnel = p;
  for (int i = 0; i < k; i++) {
    funnel.faces[i] = p.faces[k - 1 - i];
    funnel.edges[i] = p.edges[(k - i) % k];
    for (double &x : funnel.faces[i].normal) {
      x = -x;
    }
  }
  const CornerSolution many = ops::solve_corner(p), hollow = ops::solve_corner(funnel);
  UT_CHECK(many.ok() && many.ways.size() == 1 && many.ways[0].points.size() == 68);
  UT_CHECK(hollow.ok() && hollow.ways.size() == 1 && hollow.ways[0].points.size() == 68);
  UT_CHECK(near(hollow.ways[0].length, many.ways[0].length, 1e-7));
}

void test_refusals()
{
  const ChamferCorner good = input_of(cubes(kBox, {{{0, 0, -1}, 1}}), 1);
  UT_CHECK(ops::solve_corner(good).ok());
  int chosen = 0;
  while (!good.edges[chosen].selected) {
    chosen++;
  }
  const auto refused = [&](CornerCode code, ident::PersistentId id, const auto &change) {
    ChamferCorner c = good;
    change(c);
    const CornerSolution s = ops::solve_corner(c);
    if (s.code != code || !(s.id == id) || s.message.empty() || s.ways.size() > 0) {
      fprintf(stderr, "  %s instead of %s: %s\n", ops::corner_code_name(s.code), ops::corner_code_name(code),
              s.message.c_str());
      UT_CHECK(false);
    }
  };
  const auto none = ident::kNoId;
  const auto bad = CornerCode::BadInput;
  const auto edge = good.edges[chosen].id, face = good.faces[1].id;
  refused(bad, none, [](ChamferCorner &c) { c = ChamferCorner(); });
  refused(bad, none, [](ChamferCorner &c) { c.edges.pop_back(); });
  refused(bad, none, [](ChamferCorner &c) { c.step = -1; });
  refused(bad, none, [](ChamferCorner &c) { c.flat = std::nan(""); });
  refused(bad, none, [](ChamferCorner &c) { c.step = 0.01; });
  refused(bad, none, [](ChamferCorner &c) { c.grid = 3; });
  refused(bad, face, [](ChamferCorner &c) { c.faces[1].normal[0] = c.faces[1].normal[1] = c.faces[1].normal[2] = 0; });
  refused(bad, face, [](ChamferCorner &c) { c.faces[1].normal[0] = INFINITY; });
  refused(bad, edge, [&](ChamferCorner &c) { c.edges[chosen].direction[2] = 0; });
  refused(bad, edge, [&](ChamferCorner &c) { c.edges[chosen].distance[1] = 0; });
  refused(bad, edge, [&](ChamferCorner &c) { c.edges[chosen].distance[0] = std::nan(""); });
  refused(bad, edge, [&](ChamferCorner &c) { c.edges[chosen].direction[0] = 1; });
  refused(bad, good.edges[0].id, [](ChamferCorner &c) { c.edges[1].id = c.edges[0].id; });
  refused(CornerCode::FaceTwice, good.faces[0].id, [](ChamferCorner &c) { c.faces[2].id = c.faces[0].id; });
  refused(CornerCode::NothingSelected, none, [&](ChamferCorner &c) { c.edges[chosen].selected = false; });
  refused(CornerCode::FoldedFaces, edge, [&](ChamferCorner &c) {
    for (int i = 0; i < 3; i++) {
      c.faces[chosen].normal[i] = -c.faces[(chosen + 2) % 3].normal[i];
    }
  });
  refused(CornerCode::FlatEdge, edge, [&](ChamferCorner &c) {
    for (int i = 0; i < 3; i++) {
      c.faces[chosen].normal[i] = c.faces[(chosen + 2) % 3].normal[i];
    }
  });
  /* the middle of a straight edge, where each part is wider on one side */
  refused(CornerCode::EdgesInLine, good.vertex, [](ChamferCorner &c) {
    c.faces.pop_back();
    c.edges.pop_back();
    const double n[2][3] = {{0, 0, 1}, {0, 1, 0}};
    for (int i = 0; i < 2; i++) {
      std::copy(n[i], n[i] + 3, c.faces[i].normal);
      c.edges[i].direction[0] = i ? -1 : 1;
      c.edges[i].direction[1] = c.edges[i].direction[2] = 0;
      c.edges[i].selected = true;
      c.edges[i].distance[0] = 2;
      c.edges[i].distance[1] = 1;
    }
  });
  /* the third face goes through the first */
  ex::Corner crossed = corner_of({{4, 0, 1}, {0, 4, 1}, {-4, 0, 1}, {1, 1, 1}, {2, 2, -3}});
  crossed.selected[0] = true;
  crossed.set_distance(0, 0, 1);
  crossed.set_distance(0, 1, 1);
  UT_CHECK(!ex::original_valid(crossed));
  refused(CornerCode::FacesCross, input_of(crossed, 1).vertex, [&](ChamferCorner &c) { c = input_of(crossed, 1); });
}

/* The hidden corner that has no way. */
ChamferCorner hidden(uint32_t ids)
{
  ex::Corner c = corner_of({{2, -2, -2}, {5, 6, 8}, {6, -5, -7}, {-4, -8, 0}, {-1, 1, -3}, {1, 4, 7}});
  for (const size_t i : {size_t(2), size_t(5)}) {
    c.selected[i] = true;
    c.set_distance(i, 0, 16);
    c.set_distance(i, 1, 16);
  }
  return input_of(c, ids);
}

void test_log()
{
  std::mutex lock;
  std::vector<std::string> lines;
  ops::set_corner_log([&](std::string_view line) {
    const std::lock_guard<std::mutex> hold(lock);
    lines.emplace_back(line);
  });
  ops::forget_logged_corners();

  /* once, and the line has everything */
  ChamferCorner c = hidden(1);
  c.step = 1e-13;
  c.material = ops::CornerMaterial::InFront;
  UT_CHECK(ops::solve_corner(c).code == CornerCode::NoWay && ops::solve_corner(c).code == CornerCode::NoWay);
  UT_CHECK(lines.size() == 1);
  if (lines.empty()) {
    return;
  }
  ChamferCorner again;
  CornerCode code = CornerCode::Ok;
  UT_CHECK(ops::read_corner("12:00 [warn] " + lines[0] + "\r\n", again, code) && code == CornerCode::NoWay);
  UT_CHECK(ops::write_corner(again, code) == lines[0]);
  UT_CHECK(again.vertex == c.vertex && again.step == c.step && again.material == c.material);
  UT_CHECK(ops::solve_corner(again).code == CornerCode::NoWay && lines.size() == 1);
  ops::forget_logged_corners();
  UT_CHECK(ops::solve_corner(again).code == CornerCode::NoWay && lines.size() == 2 && lines[1] == lines[0]);
  /* a line that ends too early, or has more */
  for (size_t at = lines[0].find(' '); at != std::string::npos; at = lines[0].find(' ', at + 1)) {
    UT_CHECK(!ops::read_corner(std::string_view(lines[0]).substr(0, at), again, code));
  }
  UT_CHECK(!ops::read_corner(lines[0] + " 1", again, code) && !ops::read_corner("", again, code));

  /* the same vertex for another reason; corners without a vertex id */
  lines.clear();
  std::mt19937 rng(35);
  ex::Corner star = star_corner(rng);
  star.selected.assign(9, true);
  ChamferCorner large = input_of(star, 1);
  UT_CHECK(ops::solve_corner(large).code == CornerCode::TooManyPlanes && lines.size() == 1);
  for (uint32_t ids = 2; ids < 5; ids++) {
    ChamferCorner n = hidden(ids);
    n.vertex = ident::kNoId;
    UT_CHECK(ops::solve_corner(n).code == CornerCode::NoWay && ops::solve_corner(n).code == CornerCode::NoWay);
  }
  UT_CHECK(lines.size() == 4);

  /* refusals of the input, and corners that work, write nothing */
  ChamferCorner bad = hidden(9);
  bad.edges[2].distance[0] = -1;
  UT_CHECK(ops::solve_corner(bad).code == CornerCode::BadInput && lines.size() == 4);

  /* from several threads */
  lines.clear();
  ops::forget_logged_corners();
  std::atomic<int> refused = 0;
  std::vector<std::thread> threads;
  for (int t = 0; t < 8; t++) {
    threads.emplace_back([&, t]() {
      for (uint32_t i = 0; i < 20; i++) {
        refused += ops::solve_corner(hidden(100 + (i * 7 + uint32_t(t)) % 20)).code == CornerCode::NoWay;
      }
    });
  }
  for (std::thread &t : threads) {
    t.join();
  }
  UT_CHECK(refused == 160 && lines.size() == 20);
  std::sort(lines.begin(), lines.end());
  UT_CHECK(std::unique(lines.begin(), lines.end()) == lines.end());
  for (const std::string &l : lines) {
    UT_CHECK(ops::read_corner(l, again, code) && ops::solve_corner(again).code == CornerCode::NoWay);
  }
  UT_CHECK(lines.size() == 20);
  ops::set_corner_log([](std::string_view) {});
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view) {});
  test_known();
  test_rare();
  test_symmetry();
  test_rules();
  test_chosen();
  test_merging();
  test_lattice_pyramids();
  test_narrow_strips();
  test_chosen_shrunk();
  test_limit();
  test_refusals();
  test_log();
  return ut_test_end();
}
