/* The corner styles flat and square of ops/chamfer: known results, symmetry, what doesn't fit, and what is refused. Random
 * corners are compared with an exact check in test_ops_chamfer_style_random.cc. */

#include <string>

#include "support/chamfer_style_check.h"
#include "support/chamfer_surface.h"
#include "ubertopo/ops/chamfer/corner_log.h"

using namespace chamfer_check;
using ops::ChamferCorner;
using ops::CornerCode;
using ops::CornerMisfit;
using ops::CornerStyleSolution;
using ops::CornerWay;
using chamfer_surface::surface_of;

namespace {

using P3 = std::array<double, 3>;

bool near(const P3 &a, const double *b, double off = 1e-9)
{
  return std::fabs(a[0] - b[0]) <= off && std::fabs(a[1] - b[1]) <= off && std::fabs(a[2] - b[2]) <= off;
}

void show(const CornerStyleSolution &s)
{
  fprintf(stderr, "    %s, %s, %d faces in the patch:", ops::corner_code_name(s.code), ops::corner_misfit_name(s.misfit),
          int(s.way.patch.size()));
  for (const CornerWay::Point &p : s.way.points) {
    fprintf(stderr, " (%g %g %g)", p.at[0], p.at[1], p.at[2]);
  }
  fprintf(stderr, "\n");
}

/* The corner has these points and no others, all of them in the patch, and a patch with this many faces. The exact
 * corners' distances are multiples of 2^-16, so 0.7 is only that close. */
void expect(const std::string &what, const ex::Corner &c, Style style, const std::vector<P3> &points, int faces)
{
  const CornerStyleSolution s = ops::solve_corner_style(input_of(c, 7), style);
  bool good = s.fits() && s.way.points.size() == points.size() && int(s.way.patch.size()) == faces;
  for (const P3 &p : points) {
    good = good && std::any_of(s.way.points.begin(), s.way.points.end(),
                               [&](const auto &q) { return near(p, q.at, 2e-5); });
  }
  for (const CornerWay::Point &p : s.way.points) {
    good = good && (faces == 0 ||
                    std::any_of(p.planes.begin(), p.planes.end(), [](const auto &q) { return q.is_patch(); }));
  }
  if (!good) {
    fprintf(stderr, "  %s, %s:\n", what.c_str(), style == Style::Flat ? "flat" : "square");
    show(s);
    UT_CHECK(false);
  }
  same_style(c, 7, style, what.c_str());
}

ex::Corner corner(std::vector<I3> rays, std::vector<I3> normals, const std::vector<double> &distances)
{
  ex::Corner c;
  c.ray = std::move(rays);
  c.normal = std::move(normals);
  c.foot.assign(c.size(), {1, 1});
  for (size_t i = 0; i < c.size(); i++) {
    c.selected.push_back(distances[i] > 0);
    c.set_distance(i, 0, distances[i]);
    c.set_distance(i, 1, distances[i]);
  }
  return c;
}

/* The table in the plan, relative to the vertex. */
void test_known()
{
  const I3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
  struct Row {
    const char *what;
    double up, along_x, along_y; /* the distances; 0 for a kept edge */
    std::vector<P3> flat, square;
    int flat_faces, square_faces;
  };
  const Row rows[] = {
      {"all three", 1, 1, 1, {{1, 0, 1}, {0, 1, 1}, {-1, -1, 0}}, {{1, 0, 1}, {0, 1, 1}, {-1, 1, 0}, {1, -1, 0}}, 1, 1},
      {"upright and one foot",
       1,
       1,
       0,
       {{1, 0, 1}, {0, 1, 0}, {1, -1, 0}},
       {{1, 0, 1}, {0, 1, 1}, {0, 1, 0}, {1, -1, 0}},
       1,
       2},
      {"upright and the other foot",
       1,
       0,
       1,
       {{0, 1, 1}, {1, 0, 0}, {-1, 1, 0}},
       {{0, 1, 1}, {1, 0, 1}, {1, 0, 0}, {-1, 1, 0}},
       1,
       2},
      {"the two feet", 0, 1, 1, {{0, 0, 1}, {-1, -1, 0}}, {{0, 0, 1}, {-1, 0, 0}, {0, -1, 0}}, 0, 1},
      {"upright 1.7, feet 0.7",
       1.7,
       0.7,
       0.7,
       {{1.7, 0, 0.7}, {0, 1.7, 0.7}, {-0.7, -0.7, 0}},
       {{1.7, 0, 0.7}, {0, 1.7, 0.7}, {-0.7, 1.7, 0}, {1.7, -0.7, 0}},
       1,
       1},
      {"upright 1, feet 0.6 and 1.4",
       1,
       1.4,
       0.6,
       {{1, 0, 1.4}, {0, 1, 0.6}, {-0.6, -1.4, 0}},
       {{1, 0, 1.4}, {0, 1, 1.4}, {0, 1, 0.6}, {-0.6, 1, 0}, {1, -1.4, 0}},
       1,
       3},
  };
  for (const Row &r : rows) {
    /* the box is at x > 0 and y > 0, the slab below z = 0; the L has solid and empty swapped */
    const ex::Corner slab = corner({z, y, x}, {ex::neg(x), z, ex::neg(y)}, {r.up, r.along_y, r.along_x});
    const ex::Corner notch = corner({z, x, y}, {y, ex::neg(z), x}, {r.up, r.along_x, r.along_y});
    for (const auto &[body, c] : {std::pair("box on a slab", &slab), std::pair("L", &notch)}) {
      const std::string what = std::string(body) + ", " + r.what;
      expect(what, *c, Style::Flat, r.flat, r.flat_faces);
      expect(what, *c, Style::Square, r.square, r.square_faces);
    }
  }

  const auto box = [&](double up, double along_y, double along_x) {
    return corner({z, y, x}, {ex::neg(x), ex::neg(z), ex::neg(y)}, {up, along_y, along_x});
  };
  for (const Style s : {Style::Flat, Style::Square}) {
    expect("box, three edges", box(1, 1, 1), s, {{0, 1, 1}, {1, 0, 1}, {1, 1, 0}}, 1);
  }
  expect("box, distances 1, 3 and 1", box(1, 3, 1), Style::Flat, {{0, 1, 3}, {3, 1, 0}, {1, 0, 1}}, 1);
  expect("box, two edges", box(1, 1, 0), Style::Flat, {{0, 1, 1}, {1, 0, 0}}, 0);
  expect("box, two edges", box(1, 1, 0), Style::Square, {{0, 1, 1}, {1, 0, 1}, {1, 0, 0}, {1, 1, 0}}, 2);
}

/* The outlines of @p a, with face i of @p b being face face(i) there, and edges alike. The points may be @p off apart. */
template <typename Face, typename Edge>
bool same_way(const CornerStyleSolution &a, const CornerStyleSolution &b, bool mirrored, double off, const Face &face,
              const Edge &edge)
{
  if (a.code != b.code || a.misfit != b.misfit || a.way.points.size() != b.way.points.size() ||
      a.way.patch.size() != b.way.patch.size() || a.way.new_edges.size() != b.way.new_edges.size())
  {
    return false;
  }
  const auto point = [&](uint32_t p) {
    const double *x = a.way.points[int(p)].at;
    return P3{mirrored ? -x[0] : x[0], x[1], x[2]};
  };
  const auto same = [&](const auto &p, const auto &q) {
    bool good = p.size() == q.size();
    for (int i = 0; i < int(p.size()) && good; i++) {
      good = near(point(p[i]), b.way.points[int(q[mirrored ? int(q.size()) - 1 - i : i])].at, off);
    }
    return good;
  };
  for (int i = 0; i < int(a.way.faces.size()); i++) {
    if (!same(a.way.faces[face(i)], b.way.faces[i]) || !same(a.way.chamfers[edge(i)], b.way.chamfers[i])) {
      return false;
    }
  }
  return true;
}

/* The faces of the patch, each as a set of corners, and a corner as the planes beside the lines that end there. */
using Corners = std::set<std::vector<ops::CornerPlane>>;

std::set<Corners> patch_names(const CornerStyleSolution &s)
{
  std::set<Corners> out;
  for (const CornerWay::PatchFace &f : s.way.patch) {
    Corners corners;
    for (const uint32_t p : f.outline) {
      std::vector<ops::CornerPlane> name;
      for (const ops::CornerPlanePair &r : s.way.points[int(p)].rays) {
        name.push_back(r.a);
        name.push_back(r.b);
      }
      corners.insert(name);
    }
    out.insert(corners);
  }
  return out;
}

/* True if each face of one patch has the corners of a face of the other. */
bool same_patch(const CornerStyleSolution &a, const CornerStyleSolution &b, double off)
{
  const auto has = [&](const CornerWay::PatchFace &f, const double *x) {
    return std::any_of(f.outline.begin(), f.outline.end(), [&](uint32_t p) {
      const double *y = b.way.points[int(p)].at;
      return near({x[0], x[1], x[2]}, y, off);
    });
  };
  return std::all_of(a.way.patch.begin(), a.way.patch.end(), [&](const CornerWay::PatchFace &f) {
    return std::any_of(b.way.patch.begin(), b.way.patch.end(), [&](const CornerWay::PatchFace &g) {
      return std::all_of(f.outline.begin(), f.outline.end(), [&](uint32_t p) { return has(g, a.way.points[int(p)].at); });
    });
  });
}

void test_symmetry()
{
  std::mt19937 rng(41);
  int fits = 0, other_diagonals = 0;
  for (int round = 0; round < 240; round++) {
    std::optional<ex::Corner> c;
    while (!c || c->size() < 3) {
      c = round % 4 == 0 ? cube_corner(rng() % 256) :
          round % 4 == 1 ? bent_corner(rng, 4) :
                           mixed_corner(rng, 3 + round / 4 % 4);
    }
    int bent = 0;
    for (size_t i = 0; i < c->size(); i++) {
      bent += c->bend(i) != 0;
    }
    if (bent < 3) {
      continue;
    }
    select_edges(rng, *c, round % 8 < 4, round % 3);
    const int k = int(c->size());
    const uint32_t ids = rng(), other_ids = rng();
    const int first = whole(rng, 1, k - 1);
    const ChamferCorner in = input_of(*c, ids), other = input_of(*c, other_ids);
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
    for (const Style style : {Style::Flat, Style::Square}) {
      const CornerStyleSolution s = ops::solve_corner_style(in, style), t = ops::solve_corner_style(turn, style),
                                m = ops::solve_corner_style(mirror, style), o = ops::solve_corner_style(other, style);
      fits += s.fits();
      const double off = 1e-7 * largest_distance(*c);
      const auto from = [&](int i) { return (i + first) % k; };
      const auto here = [](int i) { return i; };
      const bool turned_ok = same_way(s, t, false, 0, from, from) && patch_names(s) == patch_names(t);
      const auto back = [&](int i) { return k - 1 - i; };
      const auto edge_back = [&](int i) { return (k - i) % k; };
      const bool mirrored_ok = same_way(s, m, true, off, back, edge_back) &&
                               patch_names(s) == patch_names(m);
      if (!turned_ok || !mirrored_ok || !same_way(s, o, false, off, here, here)) {
        fprintf(stderr, "  another start %d, mirrored %d, or other ids\n", turned_ok, mirrored_ok);
        print(*c);
        UT_CHECK(false);
      }
      /* With other ids, another division can be chosen if it is just as short. The exact check compares the lengths. */
      same_style(*c, ids, style, "symmetry");
      same_style(*c, other_ids, style, "symmetry, other ids");
      other_diagonals += !same_patch(s, o, off);
    }
  }
  printf("  symmetry: %d patches fit, %d are divided in another way with other ids\n", fits, other_diagonals);
  UT_CHECK(fits > 400);
}

/* A tent whose eight ribs are ridges and valleys in turn. Without a patch it has too many planes. */
void test_tent()
{
  ex::Corner c = corner_of({{4, 0, -3}, {1, 1, -3}, {0, 4, -3}, {-1, 1, -3}, {-4, 0, -3}, {-1, -1, -3}, {0, -4, -3},
                            {1, -1, -3}});
  c.selected.assign(8, true);
  UT_CHECK(is_mixed(c));
  std::mt19937 rng(44);
  for (const bool even : {true, false}) {
    for (size_t i = 0; i < 8; i++) {
      const double d = even ? 1 : 1 + 0.1 * double(i * i % 5);
      c.set_distance(i, 0, d);
      c.set_distance(i, 1, d);
    }
    const ChamferCorner in = input_of(c, 1);
    UT_CHECK(ops::solve_corner(in).code == CornerCode::TooManyPlanes);
    const CornerStyleSolution s = ops::solve_corner_style(in, Style::Flat), q = ops::solve_corner_style(in, Style::Square);
    if (!s.fits() || s.way.points.size() != 8 || s.way.patch.size() != (even ? 1 : 6)) {
      show(s);
      UT_CHECK(false);
    }
    UT_CHECK(q.ok());
    same_style(c, 1, Style::Flat, "tent");
    /* Many divisions of this patch are equally short. Rounding must not choose between them. */
    for (int round = 0; round < 20; round++) {
      ChamferCorner moved = in;
      for (auto &f : moved.faces) { /* the lengths follow from the normals */
        for (double &x : f.normal) {
          x += 1e-13 * whole(rng, -9, 9);
        }
      }
      const CornerStyleSolution m = ops::solve_corner_style(moved, Style::Flat);
      UT_CHECK(m.fits() && patch_names(m) == patch_names(s));
    }
  }
}

/* Corners where a style doesn't fit, although there is a way without a patch. */
void test_misfits()
{
  const auto check = [](const char *what, const ex::Corner &c, Style style, CornerMisfit why) {
    const ChamferCorner in = input_of(c, 1);
    const CornerStyleSolution s = ops::solve_corner_style(in, style);
    if (!s.ok() || s.misfit != why || s.message.size() || s.way.points.size() || s.way.faces.size() || s.way.patch.size()) {
      fprintf(stderr, "  %s:\n", what);
      show(s);
      UT_CHECK(false);
    }
    UT_CHECK(ops::solve_corner(in).ok());
    same_style(c, 1, style, what);
  };
  const ex::Corner twisted = corner({{-1, -1, 1}, {1, 1, -1}, {-1, 1, -1}, {1, 0, 1}},
                                    {{-2, 1, -1}, {0, 1, 1}, {-1, 0, 1}, {1, -2, -1}}, {1, 0, 0, 1});
  UT_CHECK(is_mixed(twisted));
  check("a face between two kept edges", twisted, Style::Flat, CornerMisfit::FaceNotSimple);
  check("a face between two kept edges", twisted, Style::Square, CornerMisfit::FaceNotSimple);
  const ex::Corner hollow = corner({{-1, -1, 1}, {-1, 0, 1}, {1, -1, 1}, {-1, 1, 0}},
                                   {{-1, 0, -1}, {1, 2, 1}, {-1, -1, 0}, {1, 1, 2}}, {0, 0, 1, 1});
  check("four edges", hollow, Style::Flat, CornerMisfit::FacesCross);
  check("four edges", hollow, Style::Square, CornerMisfit::FacesCross);
  /* the shortest division crosses itself */
  ex::Corner five = corner({{1, 1, 1}, {0, 1, 1}, {1, 1, -1}, {1, 1, 0}, {-1, 1, -1}},
                           {{0, -1, 1}, {2, -1, 1}, {1, -1, 0}, {-1, 1, 2}, {1, 0, -1}}, {1, 1, 1, 1, 1});
  five.foot = {{442365, 442365}, {919931, 531122}, {226006, 391454}, {629606, 363503}, {231971, 401786}};
  check("five edges", five, Style::Square, CornerMisfit::PatchCrosses);
}

/* Points that are almost in one place or in one plane. */
void test_nearly()
{
  const I3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
  const auto solve = [](const ex::Corner &c, Style style, double more, double step, double grid) {
    ChamferCorner in = input_of(c, 7);
    in.edges[0].distance[0] += more;
    in.edges[0].distance[1] += more;
    in.step = step;
    in.grid = grid;
    const CornerStyleSolution s = ops::solve_corner_style(in, style);
    UT_CHECK(s.fits());
    return std::pair(int(s.way.points.size()), int(s.way.patch.size()));
  };
  /* square ends at a box corner: pairs of points come together if the distances are equal */
  const ex::Corner box = corner({z, y, x}, {ex::neg(x), ex::neg(z), ex::neg(y)}, {1, 1, 1});
  using Counts = std::pair<int, int>;
  UT_CHECK(solve(box, Style::Square, 0, 0, 0) == Counts(3, 1));
  UT_CHECK(solve(box, Style::Square, 1e-10, 0, 0) == Counts(3, 1));
  UT_CHECK(solve(box, Style::Square, 1e-4, 1e-5, 0) == Counts(3, 1));
  UT_CHECK(solve(box, Style::Square, 0.05, 0, 0.25) == Counts(3, 1));
  UT_CHECK(solve(box, Style::Square, 1e-4, 0, 0).first > 3);
  /* four points in one plane, or almost. On a lattice, faces that aren't flat are divided. */
  const ex::Corner slab = corner({z, y, x}, {ex::neg(x), z, ex::neg(y)}, {1.7, 0.7, 0.7});
  ex::Corner lower = slab;
  lower.foot[1] = {slab.foot[1][0], slab.foot[1][1] + 1}; /* 2^-16 */
  UT_CHECK(solve(slab, Style::Square, 0, 0, 0) == Counts(4, 1));
  UT_CHECK(solve(lower, Style::Square, 0, 0, 0) == Counts(4, 2));
  UT_CHECK(solve(lower, Style::Square, 0, 1e-5, 0) == Counts(4, 1));
  UT_CHECK(solve(lower, Style::Square, 0, 1e-5, 1e-3) == Counts(4, 2));
}

void test_refusals()
{
  int lines = 0;
  ops::set_corner_log([&](std::string_view) { lines++; });
  const I3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
  const std::vector<I3> rays{z, y, x}, normals{ex::neg(x), z, ex::neg(y)};
  const ChamferCorner good = input_of(corner(rays, normals, {1, 1, 1}), 1);
  const auto refused = [&](CornerCode code, ident::PersistentId id, const ChamferCorner &c) {
    for (const Style style : {Style::Flat, Style::Square}) {
      const CornerStyleSolution s = ops::solve_corner_style(c, style);
      if (s.ok() || s.fits() || s.code != code || !(s.id == id) || s.message.empty() || s.misfit != CornerMisfit::None ||
          s.way.points.size())
      {
        fprintf(stderr, "  instead of %s: %s\n", ops::corner_code_name(code), s.message.c_str());
        show(s);
        UT_CHECK(false);
      }
    }
  };
  refused(CornerCode::BadInput, good.vertex, input_of(corner(rays, normals, {1, 0, 0}), 1));
  ChamferCorner c = good;
  c.edges[1].distance[0] = -1;
  refused(CornerCode::BadInput, good.edges[1].id, c);
  c = good;
  c.faces[2].id = c.faces[0].id;
  refused(CornerCode::FaceTwice, good.faces[0].id, c);
  /* the third face goes through the first */
  ex::Corner crossed = corner_of({{4, 0, 1}, {0, 4, 1}, {-4, 0, 1}, {1, 1, 1}, {2, 2, -3}});
  for (const size_t i : {size_t(0), size_t(2)}) {
    crossed.selected[i] = true;
    crossed.set_distance(i, 0, 1);
    crossed.set_distance(i, 1, 1);
  }
  UT_CHECK(!ex::original_valid(crossed));
  refused(CornerCode::FacesCross, input_of(crossed, 1).vertex, input_of(crossed, 1));
  /* and with random edges */
  std::mt19937 rng(43);
  int crossing = 0;
  while (crossing < 100) {
    std::vector<I3> random;
    for (int i = 0; i < 5; i++) {
      random.push_back({whole(rng, -9, 9), whole(rng, -9, 9), whole(rng, -9, 9)});
    }
    bool flat = false;
    for (size_t i = 0; i < 5; i++) {
      flat = flat || ex::cross(random[i], random[(i + 1) % 5]) == I3{0, 0, 0};
    }
    ex::Corner r = flat ? crossed : corner_of(random);
    for (size_t i = 0; i < 5; i++) {
      flat = flat || r.bend(i) == 0;
    }
    if (flat || ex::original_valid(r)) {
      continue;
    }
    crossing++;
    r.selected.assign(5, true);
    r.foot.assign(5, {1 << 16, 1 << 16});
    const CornerCode a = ops::solve_corner(input_of(r, 1)).code;
    const CornerStyleSolution s = ops::solve_corner_style(input_of(r, 1), Style::Flat);
    UT_CHECK(!s.ok() && s.code == a && s.message.size() > 0);
  }
  UT_CHECK(lines == 0);
  ops::set_corner_log([](std::string_view) {});
}

/* If all selected edges are convex, the new surface must stay inside the old body, and outside if all are concave. At
 * corners with three edges flat keeps to that. With four edges and some kept it doesn't always, which shows that the
 * test can see it. */
void test_material()
{
  std::mt19937 rng(42);
  int count[2] = {0, 0}, bad[2] = {0, 0}, unclear = 0, samples = 0;
  while (count[0] < 300 || count[1] < 300) {
    const int four = count[0] < 300 ? 0 : 1;
    ex::Corner c = mixed_corner(rng, 3 + four);
    const bool all = rng() % 3 == 0;
    select_edges(rng, c, all, count[four] % 3);
    if (is_mixed(c)) {
      continue;
    }
    size_t any = 0;
    while (!c.selected[any]) {
      any++;
    }
    const int behind = c.bend(any); /* +1 if the new faces have to be in the old material */
    const ChamferCorner in = input_of(c, 1);
    const CornerStyleSolution s = ops::solve_corner_style(in, Style::Flat);
    if (!s.fits()) {
      UT_CHECK(four);
      continue;
    }
    count[four]++;
    const chamfer_surface::Surface old = surface_of(in, nullptr), now = surface_of(in, &s.way);
    bool wrong = false;
    for (const chamfer_surface::V3 &p : now.samples) {
      if (old.distance(p) < 1e-6 * largest_distance(c)) {
        continue;
      }
      const int side = old.inside(p);
      samples++;
      unclear += side == 0;
      wrong = wrong || side == -behind;
    }
    bad[four] += wrong;
    if (wrong && !four) {
      fprintf(stderr, "  flat is on the wrong side of the old faces\n");
      print(c);
      UT_CHECK(false);
    }
  }
  printf("  one kind of edge selected, flat on the wrong side: %d of %d with 3 edges, %d of %d with 4; "
         "%d of %d points unclear\n",
         bad[0], count[0], bad[1], count[1], unclear, samples);
  UT_CHECK(bad[1] > 0 && unclear * 100 < samples);
}

} // namespace

int main()
{
  ops::set_corner_log([](std::string_view) {});
  test_known();
  test_symmetry();
  test_tent();
  test_misfits();
  test_nearly();
  test_refusals();
  test_material();
  return ut_test_end();
}
